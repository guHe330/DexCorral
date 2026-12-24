/**
 * DexCorral - a free and open source Windows desktop icon organizer
 * Copyright (C) 2026 Gunter Heiss
 *
 * For more information see: https://dexcorral.com
 * The DexCorral project is hosted on GitHub: https://github.com/guHe330/DexCorral
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

/**
 * CorralWindowIcons.cpp - Icon loading, caching, layout, and rendering
 *
 * Manages icon extraction from files, caching for performance, grid layout calculation,
 * hit testing for mouse interactions, and per-icon rendering. Detects icon content
 * (full vs padded), handles special cases like shortcuts and OneDrive cloud files,
 * and provides visual selection/hover states.
 */

#include "CorralWindow.h"
#include "App.h"
#include "ChromeAlpha.h"
#include "Constants.h"
#include "ExtensionList.h"
#include "FolderWatcher.h"
#include "IconUtils.h"
#include "LayoutMath.h"
#include "Strings.h"
#include <shellapi.h>
#include <ShlObj.h>
#include <commoncontrols.h>
#include <algorithm>
#include <thread>

// Debug log (dllmain.cpp); a no-op unless DebugLogging is on
void DllLog(const wchar_t *format, ...);

// Cloud file attributes (missing from older Windows SDK headers, provide fallbacks)
#ifndef FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS
#define FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS 0x00400000
#endif
#ifndef FILE_ATTRIBUTE_RECALL_ON_OPEN
#define FILE_ATTRIBUTE_RECALL_ON_OPEN 0x00040000
#endif
#ifndef FILE_ATTRIBUTE_PINNED
#define FILE_ATTRIBUTE_PINNED 0x00080000
#endif
#ifndef FILE_ATTRIBUTE_UNPINNED
#define FILE_ATTRIBUTE_UNPINNED 0x00100000
#endif

// ============================================================================
// High-resolution icon extraction via system image list
// ============================================================================

// Get the appropriate SHIL_ constant for a given icon size
static int GetImageListType(int iconSize)
{
    if (iconSize <= 16)
        return SHIL_SMALL; // 16x16
    if (iconSize <= 32)
        return SHIL_LARGE; // 32x32
    if (iconSize <= 48)
        return SHIL_EXTRALARGE; // 48x48
    return SHIL_JUMBO;          // 256x256
}

/**
 * Checks if an icon has actual content filling its canvas.
 *
 * Some applications only provide 32x32 icons, so requesting larger sizes (SHIL_EXTRALARGE,
 * SHIL_JUMBO) returns a canvas with the small icon centered and surrounded by transparent
 * padding. This function detects padded icons by checking if the non-transparent pixels
 * fill at least 70% of both dimensions.
 *
 * Returns true if the icon content fills at least 70% threshold in both dimensions,
 * false if padding is detected (meaning we should fall back to a smaller icon).
 */
static bool IconHasFullContent(HICON hIcon, int expectedSize)
{
    if (!hIcon || expectedSize <= 32)
        return true; // No need to check small icons

    HDC screenDC = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(screenDC);

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = expectedSize;
    bmi.bmiHeader.biHeight = -expectedSize;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    DWORD *pixels = nullptr;
    HBITMAP hBmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, (void **)&pixels, nullptr, 0);
    if (!hBmp)
    {
        DeleteDC(memDC);
        ReleaseDC(nullptr, screenDC);
        return true;
    }

    HBITMAP oldBmp = (HBITMAP)SelectObject(memDC, hBmp);
    memset(pixels, 0, expectedSize * expectedSize * 4);
    DrawIconEx(memDC, 0, 0, hIcon, expectedSize, expectedSize, 0, nullptr, DI_NORMAL);
    GdiFlush(); // before reading the DIB bits

    // Find bounding box of non-transparent pixels
    int minX = expectedSize, minY = expectedSize, maxX = 0, maxY = 0;
    for (int y = 0; y < expectedSize; y++)
    {
        for (int x = 0; x < expectedSize; x++)
        {
            BYTE alpha = (pixels[y * expectedSize + x] >> 24) & 0xFF;
            if (alpha > 10)
            {
                if (x < minX)
                    minX = x;
                if (x > maxX)
                    maxX = x;
                if (y < minY)
                    minY = y;
                if (y > maxY)
                    maxY = y;
            }
        }
    }

    SelectObject(memDC, oldBmp);
    DeleteObject(hBmp);
    DeleteDC(memDC);
    ReleaseDC(nullptr, screenDC);

    if (maxX <= minX || maxY <= minY)
        return false; // Empty icon

    int contentW = maxX - minX + 1;
    int contentH = maxY - minY + 1;
    // Content should fill at least 70% of the canvas
    return (contentW >= (int)(expectedSize * ICON_CONTENT_THRESHOLD) && contentH >= (int)(expectedSize * ICON_CONTENT_THRESHOLD));
}

// A legacy icon (colour bitmap without alpha, plus an AND mask) comes back as a
// 32-bit icon whose alpha is built from the mask, so its black pixels stay opaque
// in every render path. Any other icon, or any failure, returns `hIcon` unchanged.
static HICON WithAlphaFromMask(HICON hIcon)
{
    ICONINFO ii = {};
    if (!hIcon || !GetIconInfo(hIcon, &ii))
        return hIcon;
    HICON result = hIcon;
    BITMAP bm = {};
    // No hbmColor: a monochrome icon, left to DrawIconEx as before
    if (ii.hbmColor && GetObject(ii.hbmColor, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight > 0)
    {
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = bm.bmWidth;
        bmi.bmiHeader.biHeight = -bm.bmHeight;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        const size_t count = (size_t)bm.bmWidth * bm.bmHeight;
        std::vector<DWORD> mask(count);
        DWORD *bits = nullptr;
        HDC screenDC = GetDC(nullptr);
        BITMAPINFO maskBmi = bmi; // GetDIBits may write to the header it is given
        HBITMAP hColor = CreateDIBSection(screenDC, &bmi, DIB_RGB_COLORS, (void **)&bits, nullptr, 0);
        if (hColor && GetDIBits(screenDC, ii.hbmColor, 0, bm.bmHeight, bits, &bmi, DIB_RGB_COLORS) == bm.bmHeight &&
            GetDIBits(screenDC, ii.hbmMask, 0, bm.bmHeight, mask.data(), &maskBmi, DIB_RGB_COLORS) == bm.bmHeight &&
            ChromeAlpha::AlphaFromMask(bits, mask.data(), count))
        {
            ICONINFO out = {TRUE, 0, 0, ii.hbmMask, hColor};
            if (HICON converted = CreateIconIndirect(&out))
            {
                DestroyIcon(hIcon);
                result = converted;
            }
        }
        ReleaseDC(nullptr, screenDC);
        if (hColor)
            DeleteObject(hColor);
    }
    if (ii.hbmColor)
        DeleteObject(ii.hbmColor);
    if (ii.hbmMask)
        DeleteObject(ii.hbmMask);
    return result;
}

// Extract icon from system image list at a given index and size.
// If the icon has too much padding (app lacks that size), steps down from
// SHIL_JUMBO (256) to SHIL_EXTRALARGE (48) to SHIL_LARGE (32), whichever is the
// first with real content; DrawIconEx scales it up.
static HICON ExtractFromImageList(int iconIndex, int iconSize)
{
    for (int imageListType = GetImageListType(iconSize);;
         imageListType = (imageListType == SHIL_JUMBO) ? SHIL_EXTRALARGE : SHIL_LARGE)
    {
        IImageList *pImageList = nullptr;
        if (FAILED(SHGetImageList(imageListType, IID_PPV_ARGS(&pImageList))))
            return nullptr;

        HICON hIcon = nullptr;
        pImageList->GetIcon(iconIndex, ILD_TRANSPARENT, &hIcon);
        pImageList->Release();

        // Check if the high-res icon actually has content or is just a small icon
        // centered in a larger canvas with transparent padding
        if (!hIcon || (imageListType != SHIL_JUMBO && imageListType != SHIL_EXTRALARGE) ||
            IconHasFullContent(hIcon, iconSize))
            return hIcon;
        DestroyIcon(hIcon);
    }
}

// Extract a high-resolution icon from the system image list using a file path.
// Returns the icon handle, or nullptr on failure.
static HICON ExtractHighResIcon(const std::wstring &path, int iconSize, DWORD fileAttributes = 0)
{
    SHFILEINFOW sfi = {};
    UINT flags = SHGFI_SYSICONINDEX;
    if (fileAttributes != 0)
    {
        flags |= SHGFI_USEFILEATTRIBUTES;
    }
    if (!SHGetFileInfoW(path.c_str(), fileAttributes, &sfi, sizeof(sfi), flags))
    {
        return nullptr;
    }
    return ExtractFromImageList(sfi.iIcon, iconSize);
}

// Extract a high-resolution icon from the system image list using a PIDL (for special shell items).
static HICON ExtractHighResIconFromPidl(LPCITEMIDLIST pidl, int iconSize)
{
    SHFILEINFOW sfi = {};
    if (!SHGetFileInfoW((LPCWSTR)pidl, 0, &sfi, sizeof(sfi), SHGFI_PIDL | SHGFI_SYSICONINDEX))
    {
        return nullptr;
    }
    return ExtractFromImageList(sfi.iIcon, iconSize);
}

// ============================================================================
// Icon clearing and loading
// ============================================================================

void CorralWindow::ClearIcons()
{
    for (auto &icon : icons)
    {
        if (icon.hIcon)
        {
            DestroyIcon(icon.hIcon);
            icon.hIcon = nullptr;
        }
        if (icon.hIconSmall)
        {
            DestroyIcon(icon.hIconSmall);
            icon.hIconSmall = nullptr;
        }
    }
    icons.clear();
    ClearSelection();
}

void CorralWindow::LoadFileDetails(CorralIcon &icon)
{
    // Get file type description
    SHFILEINFOW sfi = {};
    if (SHGetFileInfoW(icon.fullPath.c_str(), 0, &sfi, sizeof(sfi), SHGFI_TYPENAME))
    {
        icon.fileType = sfi.szTypeName;
    }

    // Get file size and modified time
    WIN32_FILE_ATTRIBUTE_DATA fileData = {};
    if (GetFileAttributesExW(icon.fullPath.c_str(), GetFileExInfoStandard, &fileData))
    {
        icon.fileSize = ((ULONGLONG)fileData.nFileSizeHigh << 32) | fileData.nFileSizeLow;
        icon.modifiedTime = fileData.ftLastWriteTime;
    }

    // Get sync status
    icon.syncStatus = GetSyncStatus(icon.fullPath);
}

SyncStatus CorralWindow::GetSyncStatus(const std::wstring &path)
{
    // Detect cloud files by their attributes and reparse tags, not by path names.
    // This works for OneDrive, Dropbox, Google Drive, iCloud, and other cloud providers.

    DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES)
    {
        return SyncStatus::None;
    }

    // Check Windows cloud file attributes (most reliable method)
    // These attributes are set by cloud sync providers like OneDrive

    // Cloud-only files: not locally available, will download on access
    if (attrs & FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS ||
        attrs & FILE_ATTRIBUTE_RECALL_ON_OPEN ||
        attrs & FILE_ATTRIBUTE_UNPINNED)
    {
        return SyncStatus::CloudOnly;
    }

    // Pinned files: "Always keep on this device" - fully synced locally
    if (attrs & FILE_ATTRIBUTE_PINNED)
    {
        return SyncStatus::Synced;
    }

    // Check for cloud reparse point (OneDrive uses 0x9000xxxx tags)
    // Files synced by OneDrive have reparse points even when locally available
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT)
    {
        WIN32_FIND_DATAW findData;
        HANDLE hFind = FindFirstFileW(path.c_str(), &findData);
        if (hFind != INVALID_HANDLE_VALUE)
        {
            FindClose(hFind);
            /// OneDrive cloud tags: 0x9000001A through 0x9000F01A
            /// Check if high word matches 0x9000 (cloud files filter)
            DWORD tag = findData.dwReserved0;
            if ((tag & ONEDRIVE_CLOUD_TAG_MASK) == ONEDRIVE_CLOUD_TAG_MASK)
            {
                return SyncStatus::Synced;
            }
        }
    }

    // Not a cloud-managed file - show nothing
    return SyncStatus::None;
}

bool CorralWindow::IsSpecialIconEntry(const std::string &fileName)
{
    return IconUtils::IsSpecialIconEntry(fileName);
}

std::wstring CorralWindow::GetSpecialIconClsid(const std::string &fileName)
{
    return IconUtils::GetSpecialIconClsid(fileName);
}

bool CorralWindow::LoadSpecialIcon(CorralIcon &ci, const std::string &fileName, UINT iconFlag, bool isDetailsView)
{
    ci.isSpecialIcon = true;
    ci.fileName = fileName;
    ci.clsid = GetSpecialIconClsid(fileName);

    // Resolve CLSID to display name via shell namespace
    ci.displayName = DesktopIcons::GetSpecialIconDisplayName(ci.clsid);
    if (ci.displayName.empty())
        return false;

    ci.wFileName = ci.displayName;

    // Build parsing name "::{CLSID}" and get PIDL for icon extraction
    std::wstring parseName = L"::" + ci.clsid;
    LPITEMIDLIST pidl = nullptr;
    if (FAILED(SHParseDisplayName(parseName.c_str(), nullptr, &pidl, 0, nullptr)) || !pidl)
    {
        return false;
    }

    // Load icon via system image list for proper resolution
    ci.hIcon = ExtractHighResIconFromPidl(pidl, iconSize);
    if (!ci.hIcon)
    {
        // Fallback to SHGetFileInfo
        SHFILEINFOW sfi = {};
        if (SHGetFileInfoW((LPCWSTR)pidl, 0, &sfi, sizeof(sfi), SHGFI_PIDL | SHGFI_ICON | iconFlag))
        {
            ci.hIcon = sfi.hIcon;
        }
    }

    // Load small icon for details view
    if (isDetailsView || iconSize > 16)
    {
        SHFILEINFOW sfiSmall = {};
        if (SHGetFileInfoW((LPCWSTR)pidl, 0, &sfiSmall, sizeof(sfiSmall),
                           SHGFI_PIDL | SHGFI_ICON | SHGFI_SMALLICON))
        {
            ci.hIconSmall = sfiSmall.hIcon;
        }
    }

    // Load type name for details view
    if (isDetailsView)
    {
        SHFILEINFOW sfiType = {};
        if (SHGetFileInfoW((LPCWSTR)pidl, 0, &sfiType, sizeof(sfiType), SHGFI_PIDL | SHGFI_TYPENAME))
        {
            ci.fileType = sfiType.szTypeName;
        }
    }

    CoTaskMemFree(pidl);

    // The caller discards `ci` when this fails, and CorralIcon does not own its
    // handles: a small icon loaded without a large one would be leaked.
    if (!ci.hIcon && ci.hIconSmall)
    {
        DestroyIcon(ci.hIconSmall);
        ci.hIconSmall = nullptr;
    }
    ci.hIcon = WithAlphaFromMask(ci.hIcon);
    ci.hIconSmall = WithAlphaFromMask(ci.hIconSmall);
    return ci.hIcon != nullptr;
}

void CorralWindow::LoadIconImages()
{
    ClearIcons();

    std::wstring desktopPath = GetDesktopPath();
    std::wstring publicDesktopPath = GetPublicDesktopPath();

    // Determine which icon flag to use based on view mode
    iconSize = GetIconSizeForViewMode();
    UINT iconFlag = (iconSize <= 16) ? SHGFI_SMALLICON : SHGFI_LARGEICON;
    bool isDetailsView = (GetActiveTab().GetViewMode() == ViewMode::Details);

    // Entries whose backing file no longer exists on disk — pruned after the loop so we
    // don't show a permanently blank "ghost" icon that has no way to be removed via the UI.
    std::vector<std::string> staleFiles;

    // "Not found" only means "deleted" while the desktop folder itself answers.
    // A desktop on a share or drive that is not there yet (sign-in) would
    // otherwise empty every tab, and the empty tabs would be saved.
    const DWORD desktopAttributes = GetFileAttributesW(desktopPath.c_str());
    const bool desktopReachable =
        desktopAttributes != INVALID_FILE_ATTRIBUTES && (desktopAttributes & FILE_ATTRIBUTE_DIRECTORY);
    if (desktopReachable)
    {
        desktopRetryMs = 0;
    }
    else if (hwnd && !GetActiveTab().Files.empty())
    {
        // Nothing reloads the tab when the folder comes back, so look again later
        desktopRetryMs = desktopRetryMs ? (std::min)(desktopRetryMs * 2, 60000u) : 5000u;
        SetTimer(hwnd, DESKTOP_RETRY_TIMER_ID, desktopRetryMs, nullptr);
    }

    for (const auto &fileName : GetActiveTab().Files)
    {
        // Guard against empty entries — they would resolve to the desktop
        // folder itself and render as a ghost "Desktop" icon
        if (fileName.empty())
            continue;

        CorralIcon ci;

        // Check if this is a special shell icon (e.g. "shell:{645FF040-...}")
        if (IsSpecialIconEntry(fileName))
        {
            if (LoadSpecialIcon(ci, fileName, iconFlag, isDetailsView))
            {
                icons.push_back(std::move(ci));
            }
            continue;
        }

        ci.fileName = fileName;
        ci.wFileName = Utf8ToWide(fileName);

        // Try user desktop first, then public desktop
        std::wstring userPath = desktopPath + L"\\" + ci.wFileName;
        std::wstring pubPath = publicDesktopPath + L"\\" + ci.wFileName;

        DWORD attrs = GetFileAttributesW(userPath.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES)
        {
            ci.fullPath = userPath;
        }
        else if ((attrs = GetFileAttributesW(pubPath.c_str())) != INVALID_FILE_ATTRIBUTES)
        {
            ci.fullPath = pubPath;
        }
        else
        {
            // Backing file is gone (renamed/deleted/moved outside our watcher's notice).
            // Drop it instead of pushing a permanently blank icon.
            if (desktopReachable)
                staleFiles.push_back(fileName);
            continue;
        }
        ci.isFolder = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;

        // Display name exactly as Explorer shows it — respects "Hide extensions
        // for known file types" and strips .lnk
        ci.displayName = DesktopIcons::GetShellDisplayName(ci.fullPath);

        // Load the shell icon at proper resolution
        ci.hIcon = ExtractHighResIcon(ci.fullPath, iconSize);
        if (!ci.hIcon)
        {
            // Fallback: try SHGetFileInfo
            SHFILEINFOW sfi = {};
            if (SHGetFileInfoW(ci.fullPath.c_str(), 0, &sfi, sizeof(sfi),
                               SHGFI_ICON | iconFlag))
            {
                ci.hIcon = sfi.hIcon;
            }
            else
            {
                // Fallback: try by file extension
                DWORD fileAttribs = GetFileAttributesW(ci.fullPath.c_str());
                if (fileAttribs == INVALID_FILE_ATTRIBUTES)
                {
                    fileAttribs = FILE_ATTRIBUTE_NORMAL;
                }
                ci.hIcon = ExtractHighResIcon(ci.fullPath, iconSize, fileAttribs);
                if (!ci.hIcon)
                {
                    if (SHGetFileInfoW(ci.fullPath.c_str(), fileAttribs, &sfi, sizeof(sfi),
                                       SHGFI_ICON | iconFlag | SHGFI_USEFILEATTRIBUTES))
                    {
                        ci.hIcon = sfi.hIcon;
                    }
                }
            }
        }

        // Always load small icon for details view
        if (isDetailsView || iconSize > 16)
        {
            SHFILEINFOW sfiSmall = {};
            if (SHGetFileInfoW(ci.fullPath.c_str(), 0, &sfiSmall, sizeof(sfiSmall),
                               SHGFI_ICON | SHGFI_SMALLICON))
            {
                ci.hIconSmall = sfiSmall.hIcon;
            }
            else
            {
                // Fallback for small icon as well
                DWORD fileAttribs = GetFileAttributesW(ci.fullPath.c_str());
                if (fileAttribs == INVALID_FILE_ATTRIBUTES)
                {
                    fileAttribs = FILE_ATTRIBUTE_NORMAL;
                }
                if (SHGetFileInfoW(ci.fullPath.c_str(), fileAttribs, &sfiSmall, sizeof(sfiSmall),
                                   SHGFI_ICON | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES))
                {
                    ci.hIconSmall = sfiSmall.hIcon;
                }
            }
        }

        // Load file details for details view
        if (isDetailsView)
        {
            LoadFileDetails(ci);
        }

        ci.hIcon = WithAlphaFromMask(ci.hIcon);
        ci.hIconSmall = WithAlphaFromMask(ci.hIconSmall);
        icons.push_back(std::move(ci));
    }

    if (!staleFiles.empty())
    {
        auto &files = GetActiveTab().Files;
        for (const auto &stale : staleFiles)
        {
            files.erase(std::remove(files.begin(), files.end(), stale), files.end());
        }
        if (App *app = App::GetInstance())
        {
            // The desktop may still show the gone file — keep it hidden until
            // the shell catches up, instead of letting a ghost icon appear
            for (const auto &stale : staleFiles)
                app->HideDeletedDesktopFile(Utf8ToWide(stale));
            app->SaveConfig();
        }
    }
}

// True if path exists and is a directory.
static bool IsExistingDirectory(const std::wstring &p)
{
    if (p.empty())
        return false;
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

bool CorralWindow::FolderAnswers() const
{
    if (!GetActiveTab().IsVirtual)
        return true;
    const std::wstring root = Utf8ToWide(GetActiveTab().VirtualFolderPath);
    if (!IsNetworkFolder(root))
        return true;
    return netProbeRoot == root && netState == NetState::Reachable && !NetworkProbeOverdue();
}

bool CorralWindow::FolderKnownDead() const
{
    if (!GetActiveTab().IsVirtual)
        return false;
    const std::wstring root = Utf8ToWide(GetActiveTab().VirtualFolderPath);
    return IsNetworkFolder(root) && netProbeRoot == root &&
           (netState == NetState::Unreachable || NetworkProbeOverdue());
}

bool CorralWindow::ShareJustAnswered() const
{
    if (!GetActiveTab().IsVirtual)
        return true;
    const std::wstring root = Utf8ToWide(GetActiveTab().VirtualFolderPath);
    if (!IsNetworkFolder(root))
        return true;
    return netProbeRoot == root && netState == NetState::Reachable &&
           GetTickCount64() - netAnsweredAt < NET_FRESH_MS;
}

void CorralWindow::WhenShareAnswers(std::function<void()> action)
{
    netPending.Set(std::move(action), GetTickCount64());
    StartNetworkProbe(); // One already on its way answers just as well
}

int CorralWindow::IconIndexByPath(const std::wstring &path) const
{
    for (size_t i = 0; i < icons.size(); i++)
    {
        if (!path.empty() && _wcsicmp(icons[i].fullPath.c_str(), path.c_str()) == 0)
            return (int)i;
    }
    return -1;
}

void CorralWindow::LoadVirtualFolderIcons()
{
    // The share said yes, but not just now: it may be gone since, and listing
    // it would block this thread. Ask first and keep what is shown; the answer
    // loads. (A probe that is overdue is handled below: "connecting".)
    {
        const std::wstring shownRoot = Utf8ToWide(GetActiveTab().VirtualFolderPath);
        if (IsNetworkFolder(shownRoot) && netProbeRoot == shownRoot && netState == NetState::Reachable &&
            !NetworkProbeOverdue() && !ShareJustAnswered())
        {
            reloadWhenReachable = true;
            StartNetworkProbe();
            return;
        }
    }

    // Set the loaded entries aside, by path. Whatever is not taken back in
    // the loop below is destroyed when this function returns.
    struct SetAside
    {
        std::map<std::wstring, CorralIcon> byPath;
        ~SetAside()
        {
            for (auto &entry : byPath)
            {
                if (entry.second.hIcon)
                    DestroyIcon(entry.second.hIcon);
                if (entry.second.hIconSmall)
                    DestroyIcon(entry.second.hIconSmall);
            }
        }
    } previous;
    if (reuseUnchangedIcons)
    {
        for (auto &icon : icons)
        {
            if (previous.byPath.try_emplace(icon.fullPath, icon).second)
            {
                // The handles now belong to the copy; ClearIcons must not destroy them
                icon.hIcon = nullptr;
                icon.hIconSmall = nullptr;
            }
        }
    }

    ClearIcons();
    const bool wasMissing = virtualFolderMissing;
    virtualFolderMissing = false;
    virtualFolderConnecting = false;

    CorralTabConfig &tab = GetActiveTab();
    if (tab.VirtualFolderPath.empty())
        return;

    // A network folder is only touched while its share is known to answer
    // (see netState). Until then: "connecting", and "unavailable" once the answer is no.
    const std::wstring root = Utf8ToWide(tab.VirtualFolderPath);
    const bool isNetwork = IsNetworkFolder(root);
    if (isNetwork)
    {
        if (netProbeRoot != root)
        {
            netProbeRoot = root;
            netState = NetState::Unknown;
        }
        // Reachable, but the probe that is asking now gets no answer: the share
        // has most likely just gone away. Not touched either; the answer re-lists.
        const bool waiting = netState == NetState::Reachable && NetworkProbeOverdue();
        if (netState != NetState::Reachable || waiting)
        {
            virtualFolderMissing = (netState == NetState::Unreachable);
            virtualFolderConnecting = (netState == NetState::Unknown) || waiting;
            relistWhenReachable = waiting;
            StartNetworkProbe();
            return;
        }
    }

    // Root folder gone (deleted/renamed/moved): show the unavailable state.
    if (!IsExistingDirectory(root))
    {
        virtualFolderMissing = true;
        // Nothing reports a drive plugged in or a folder made again: look later
        // (a share has its own probe)
        if (hwnd && !isNetwork)
        {
            desktopRetryMs = desktopRetryMs ? (std::min)(desktopRetryMs * 2, 60000u) : 5000u;
            SetTimer(hwnd, DESKTOP_RETRY_TIMER_ID, desktopRetryMs, nullptr);
        }
        return;
    }
    if (!isNetwork)
        desktopRetryMs = 0;
    // The watchers on a folder that was gone have ended. A share gets here only
    // while it is known to answer, so starting them is safe there too; its
    // probe restarts them itself when the share comes back.
    if (folderWatchEnded || (wasMissing && !isNetwork))
        InitializeFolderWatcher();

    // Current sub-folder gone: auto-navigate up to the nearest existing ancestor.
    std::string origSub = tab.CurrentSubPath;
    while (!tab.CurrentSubPath.empty() && !IsExistingDirectory(GetVirtualCurrentPath()))
    {
        std::string sub = tab.CurrentSubPath;
        while (!sub.empty() && (sub.back() == '\\' || sub.back() == '/'))
            sub.pop_back();
        size_t slash = sub.find_last_of("\\/");
        tab.CurrentSubPath = (slash == std::string::npos) ? std::string() : sub.substr(0, slash);
    }
    if (tab.CurrentSubPath != origSub)
    {
        // Path changed under us: re-point the folder watchers and persist.
        InitializeFolderWatcher();
        scrollPosition = 0;
        ClearSelection();
        if (App::GetInstance())
            App::GetInstance()->SaveConfig();
    }

    std::wstring folderPath = GetVirtualCurrentPath();

    // Enumerate folder contents
    WIN32_FIND_DATAW findData;
    std::wstring searchPath = folderPath + L"\\*";
    HANDLE hFind = FindFirstFileW(searchPath.c_str(), &findData);

    if (hFind == INVALID_HANDLE_VALUE)
        return;

    iconSize = GetIconSizeForViewMode();
    UINT iconFlag = (iconSize <= 16) ? SHGFI_SMALLICON : SHGFI_LARGEICON;
    bool isDetailsView = (GetActiveTab().GetViewMode() == ViewMode::Details);
    const std::vector<std::wstring> filter = ExtensionList::Parse(Utf8ToWide(tab.Extensions));

    do
    {
        // Skip . and ..
        if (wcscmp(findData.cFileName, L".") == 0 || wcscmp(findData.cFileName, L"..") == 0)
        {
            continue;
        }

        // Skip hidden files
        if (findData.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)
        {
            continue;
        }

        const bool isDir = (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (!ExtensionList::Shows(filter, findData.cFileName, isDir))
            continue;

        CorralIcon ci;
        ci.wFileName = findData.cFileName;
        ci.fileName = WideToUtf8(ci.wFileName);
        ci.fullPath = folderPath + L"\\" + ci.wFileName;
        ci.isFolder = (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;

        IconStamp stamp;
        stamp.writeTime = findData.ftLastWriteTime;
        stamp.size = ((ULONGLONG)findData.nFileSizeHigh << 32) | findData.nFileSizeLow;
        stamp.attributes = findData.dwFileAttributes;
        stamp.iconSize = iconSize;
        stamp.details = isDetailsView;

        // Unchanged since the last load: take the entry back as it is
        auto kept = previous.byPath.find(ci.fullPath);
        if (kept != previous.byPath.end() && kept->second.stamp == stamp)
        {
            icons.push_back(std::move(kept->second));
            previous.byPath.erase(kept);
            continue;
        }
        ci.stamp = stamp;
        // Sort By Size and Date need these in every view, not only in Details
        ci.fileSize = stamp.size;
        ci.modifiedTime = stamp.writeTime;

        // Display name exactly as Explorer shows it — respects "Hide extensions
        // for known file types" and strips .lnk
        ci.displayName = DesktopIcons::GetShellDisplayName(ci.fullPath);

        // Load shell icon at proper resolution
        ci.hIcon = ExtractHighResIcon(ci.fullPath, iconSize);
        if (!ci.hIcon)
        {
            SHFILEINFOW sfi = {};
            if (SHGetFileInfoW(ci.fullPath.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | iconFlag))
            {
                ci.hIcon = sfi.hIcon;
            }
            else
            {
                DWORD fileAttribs = findData.dwFileAttributes;
                ci.hIcon = ExtractHighResIcon(ci.fullPath, iconSize, fileAttribs);
                if (!ci.hIcon)
                {
                    if (SHGetFileInfoW(ci.fullPath.c_str(), fileAttribs, &sfi, sizeof(sfi),
                                       SHGFI_ICON | iconFlag | SHGFI_USEFILEATTRIBUTES))
                    {
                        ci.hIcon = sfi.hIcon;
                    }
                }
            }
        }

        // Load small icon for details view
        if (isDetailsView || iconSize > 16)
        {
            SHFILEINFOW sfiSmall = {};
            if (SHGetFileInfoW(ci.fullPath.c_str(), 0, &sfiSmall, sizeof(sfiSmall),
                               SHGFI_ICON | SHGFI_SMALLICON))
            {
                ci.hIconSmall = sfiSmall.hIcon;
            }
            else
            {
                // Fallback for small icon as well
                DWORD fileAttribs = findData.dwFileAttributes;
                if (SHGetFileInfoW(ci.fullPath.c_str(), fileAttribs, &sfiSmall, sizeof(sfiSmall),
                                   SHGFI_ICON | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES))
                {
                    ci.hIconSmall = sfiSmall.hIcon;
                }
            }
        }

        if (isDetailsView)
        {
            LoadFileDetails(ci);
        }

        ci.hIcon = WithAlphaFromMask(ci.hIcon);
        ci.hIconSmall = WithAlphaFromMask(ci.hIconSmall);
        icons.push_back(std::move(ci));
    } while (FindNextFileW(hFind, &findData));

    FindClose(hFind);

    SortVirtualIcons();
}

// ============================================================================
// Details-view sorting (virtual corrals)
// ============================================================================

void CorralWindow::SortVirtualIcons()
{
    const CorralTabConfig &tab = GetActiveTab();
    int col = tab.DetailsSortColumn;
    bool asc = tab.DetailsSortAscending;

    // Only Details loads the type names: fetch them when another view sorts by type
    if (col == 1)
    {
        for (auto &icon : icons)
        {
            SHFILEINFOW sfi = {};
            // From the listing's attributes, never the file: the share may have gone
            if (icon.fileType.empty() &&
                SHGetFileInfoW(icon.fullPath.c_str(), icon.stamp.attributes, &sfi, sizeof(sfi),
                               SHGFI_TYPENAME | SHGFI_USEFILEATTRIBUTES))
                icon.fileType = sfi.szTypeName;
        }
    }

    // The selection is held as indices: it moves with its files
    const SelectionByFile selected = SaveSelectionByFile();

    std::stable_sort(icons.begin(), icons.end(),
                     [col, asc](const CorralIcon &a, const CorralIcon &b)
                     {
                         // Folders always come before files, regardless of direction.
                         if (a.isFolder != b.isFolder)
                             return a.isFolder;

                         int cmp = 0;
                         switch (col)
                         {
                         case 1: // Type
                             cmp = lstrcmpiW(a.fileType.c_str(), b.fileType.c_str());
                             break;
                         case 2: // Size
                             cmp = (a.fileSize < b.fileSize) ? -1 : (a.fileSize > b.fileSize) ? 1
                                                                                              : 0;
                             break;
                         case 3: // Modified date
                             cmp = CompareFileTime(&a.modifiedTime, &b.modifiedTime);
                             break;
                         case 0: // Name
                         default:
                             cmp = 0;
                             break;
                         }

                         // Tie-break (and primary for Name) by display name, case-insensitive.
                         if (cmp == 0)
                             cmp = lstrcmpiW(a.displayName.c_str(), b.displayName.c_str());

                         return asc ? (cmp < 0) : (cmp > 0);
                     });

    RestoreSelectionByFile(selected);
}

// ============================================================================
// Details-view column geometry
// ============================================================================

std::vector<CorralWindow::DetailsColumn> CorralWindow::GetDetailsColumns() const
{
    RECT clientRect;
    GetClientRect(hwnd, &clientRect);
    int clientWidth = clientRect.right;

    int leftPadding = Dpi(ICON_PADDING_LEFT);
    int rightPadding = leftPadding;
    if (NeedsScrollbar())
        rightPadding = leftPadding + Dpi(SCROLLBAR_WIDTH) + Dpi(SCROLLBAR_MARGIN) * 2;

    // Name column begins after the row's small icon indent (icon is at leftPadding + 2).
    int firstLeft = leftPadding + 2 + Dpi(ICON_SIZE_DETAILS) + Dpi(4);
    int syncWidth = Dpi(DETAILS_SYNC_WIDTH);
    int available = clientWidth - rightPadding - firstLeft - syncWidth;
    if (available < Dpi(DETAILS_MIN_COL_WIDTH) * 4)
        available = Dpi(DETAILS_MIN_COL_WIDTH) * 4;

    // Resolve the 4 resizable widths, seeding from default proportions when unset.
    const CorralTabConfig &tab = GetActiveTab();
    int widths[4];
    if ((int)tab.DetailsColumnWidths.size() >= 4)
    {
        for (int i = 0; i < 4; i++)
            widths[i] = Dpi(tab.DetailsColumnWidths[i] < DETAILS_MIN_COL_WIDTH ? DETAILS_MIN_COL_WIDTH
                                                                               : tab.DetailsColumnWidths[i]);
    }
    else
    {
        // Defaults proportional to the prior fixed layout (Name .40, Type .20, Size .15, Date .15
        // of content; remaining absorbed by Name so the row fills the width).
        widths[1] = (int)(available * 0.22);
        widths[2] = (int)(available * 0.16);
        widths[3] = (int)(available * 0.22);
        widths[0] = available - widths[1] - widths[2] - widths[3];
        int minW = Dpi(DETAILS_MIN_COL_WIDTH);
        for (int i = 0; i < 4; i++)
            if (widths[i] < minW)
                widths[i] = minW;
    }

    const wchar_t *labels[4] = {Tr(Str::Col_Name), Tr(Str::Col_Type), Tr(Str::Col_Size), Tr(Str::Col_DateModified)};
    std::vector<DetailsColumn> cols;
    cols.reserve(4);
    int x = firstLeft;
    for (int i = 0; i < 4; i++)
    {
        DetailsColumn c;
        c.left = x;
        c.right = x + widths[i];
        c.label = labels[i];
        cols.push_back(c);
        x = c.right;
    }
    return cols;
}

int CorralWindow::HitTestDetailsHeader(int x, int y) const
{
    if (GetDetailsHeaderHeight() == 0)
        return -1;
    int headerTop = GetTitleBarHeight();
    int headerBottom = headerTop + GetDetailsHeaderHeight();
    if (y < headerTop || y >= headerBottom)
        return -1;

    auto cols = GetDetailsColumns();
    for (int i = 0; i < (int)cols.size(); i++)
    {
        if (x >= cols[i].left && x < cols[i].right)
            return i;
    }
    return -1;
}

int CorralWindow::HitTestColumnGrip(int x, int y) const
{
    if (GetDetailsHeaderHeight() == 0)
        return -1;
    int headerTop = GetTitleBarHeight();
    int headerBottom = headerTop + GetDetailsHeaderHeight();
    if (y < headerTop || y >= headerBottom)
        return -1;

    int tol = Dpi(COLUMN_GRIP_TOLERANCE);
    auto cols = GetDetailsColumns();
    for (int i = 0; i < (int)cols.size(); i++)
    {
        if (x >= cols[i].right - tol && x <= cols[i].right + tol)
            return i;
    }
    return -1;
}

// ============================================================================
// Folder watching for virtual corrals
// ============================================================================

void CorralWindow::InitializeFolderWatcher()
{
    folderWatcher.reset();
    parentWatcher.reset();
    folderWatchEnded = false;

    if (!GetActiveTab().IsVirtual || GetActiveTab().VirtualFolderPath.empty())
        return;

    // A watcher opens its folder on its own thread, but stopping it waits for
    // that thread: no watcher on a share that may not answer. The probe result
    // calls back here once it does.
    const std::wstring root = Utf8ToWide(GetActiveTab().VirtualFolderPath);
    if (IsNetworkFolder(root) && !(netProbeRoot == root && netState == NetState::Reachable))
        return;

    // By value: the watch thread may outlive this window (see FolderWatcher.h),
    // and a message to a window that is gone fails harmlessly
    auto notify = [target = hwnd](bool ended)
    {
        if (target)
            PostMessageW(target, WM_FOLDER_CHANGED, ended, 0);
    };

    std::wstring folderPath = GetVirtualCurrentPath();

    // Watch the current folder for content changes.
    folderWatcher = std::make_unique<FolderWatcher>();
    folderWatcher->SetPath(folderPath);
    folderWatcher->SetChangeCallback(notify);
    folderWatcher->Start();

    // Watch the parent folder too: a rename/delete of the current folder itself is
    // reported to its parent, not to the folder we are viewing.
    size_t slash = folderPath.find_last_of(L"\\/");
    // A drive root itself ("D:\") has no parent to watch.
    if (slash != std::wstring::npos && slash > 0 && slash + 1 < folderPath.size())
    {
        std::wstring parentPath = folderPath.substr(0, slash);
        // A folder right on a drive: its parent is the root "D:\", not "D:"
        if (parentPath.size() == 2 && parentPath[1] == L':')
            parentPath += L'\\';
        if (parentPath.size() > 2)
        {
            parentWatcher = std::make_unique<FolderWatcher>();
            parentWatcher->SetPath(parentPath);
            parentWatcher->SetChangeCallback(notify);
            parentWatcher->Start();
        }
    }
}

bool CorralWindow::IsNetworkFolder(const std::wstring &path)
{
    if (path.length() >= 2 && path[0] == L'\\' && path[1] == L'\\')
        return true;
    if (path.length() >= 2 && path[1] == L':')
    {
        const wchar_t drive[4] = {path[0], L':', L'\\', L'\0'};
        return GetDriveTypeW(drive) == DRIVE_REMOTE;
    }
    return false;
}

void CorralWindow::StartNetworkProbe()
{
    if (!hwnd || netProbeInFlight || netProbeRoot.empty())
        return;
    netProbeInFlight = true;
    netProbeStarted = GetTickCount64();
    netProbeAsked = netProbeRoot;
    const LONG seq = ++netProbeSeq;
    SetTimer(hwnd, NET_PROBE_TIMER_ID, NET_PROBE_MS, nullptr);

    // The thread owns nothing of this window: it gets the path and the window
    // handle by value and answers with two numbers in a message, which fails
    // harmlessly when the window is gone. It may sit in the call for as long
    // as SMB takes.
    try
    {
        std::thread([target = hwnd, root = netProbeRoot, seq]()
                    {
                        const DWORD attrs = GetFileAttributesW(root.c_str());
                        const bool reachable = attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY);
                        PostMessageW(target, WM_NET_PROBE_DONE, reachable ? 1 : 0, (LPARAM)seq);
                    })
            .detach();
    }
    catch (const std::exception &)
    {
        netProbeInFlight = false; // No thread to be had: the timer tries again
    }
}

void CorralWindow::OnNetworkProbeDone(LONG seq, bool reachable)
{
    if (!netProbeInFlight || seq != netProbeSeq)
        return; // Not the answer being waited for
    netProbeInFlight = false;
    const std::wstring root = netProbeAsked;
    // Taken out here: an answer that turns out to be about another folder drops it
    const std::function<void()> asked = netPending.Take(GetTickCount64(), NET_ACTION_WAIT_MS);

    const bool onNetworkTab = GetActiveTab().IsVirtual && IsNetworkFolder(Utf8ToWide(GetActiveTab().VirtualFolderPath));
    if (!onNetworkTab)
        return; // The timer notices too, and forgets the state
    if (root != netProbeRoot || root != Utf8ToWide(GetActiveTab().VirtualFolderPath))
    {
        LoadFiles(); // An answer about a folder since left: ask about the current one
        return;
    }

    const NetState answer = reachable ? NetState::Reachable : NetState::Unreachable;
    if (reachable)
    {
        // No schedule for a share that answers: it is asked when something is wanted from it
        netAnsweredAt = GetTickCount64();
        netRetryMs = NET_PROBE_MS;
        KillTimer(hwnd, NET_PROBE_TIMER_ID);
    }
    else
    {
        SetTimer(hwnd, NET_PROBE_TIMER_ID, netRetryMs, nullptr);
        netRetryMs = netRetryMs * 2 < NET_PROBE_MAX_MS ? netRetryMs * 2 : NET_PROBE_MAX_MS;
    }
    if (answer != netState)
    {
        reloadWhenReachable = false;
        DllLog(L"Network folder '%s': %s", root.c_str(), reachable ? L"reachable" : L"not reachable");
        netState = answer;
        relistWhenReachable = false;
        InitializeFolderWatcher(); // Starts the watchers when reachable, drops them when not
        LoadFiles();
    }
    else if (reachable)
    {
        if (reloadWhenReachable)
        {
            reloadWhenReachable = false;
            relistWhenReachable = false;
            LoadFiles();
        }
        else if (relistWhenReachable)
        {
            relistWhenReachable = false;
            ReloadFolderContents();
        }
    }
    if (reachable && asked)
        asked(); // What the user asked for while the answer was outstanding
}

void CorralWindow::OnPointerEntered()
{
    if (!GetActiveTab().IsVirtual)
        return;
    const std::wstring root = Utf8ToWide(GetActiveTab().VirtualFolderPath);
    if (!IsNetworkFolder(root) || netProbeRoot != root)
        return;
    if (netState != NetState::Reachable)
    {
        netRetryMs = NET_PROBE_MS; // Somebody is looking: do not make them wait out a long pause
        StartNetworkProbe();
    }
    else if (GetTickCount64() - netAnsweredAt > NET_RELIST_MS)
    {
        relistWhenReachable = true;
        StartNetworkProbe();
    }
}

void CorralWindow::OnFolderContentsChanged()
{
    // A network folder also reports "changed" when its share goes away, and
    // listing it then blocks every Corral for as long as SMB waits. So ask
    // first, off this thread; the answer re-lists (OnNetworkProbeDone).
    if (GetActiveTab().IsVirtual && IsNetworkFolder(Utf8ToWide(GetActiveTab().VirtualFolderPath)))
    {
        relistWhenReachable = true;
        StartNetworkProbe();
        return;
    }
    ReloadFolderContents();
}

void CorralWindow::ReloadFolderContents()
{
    // Usually one file changed: the others keep their icons. Every other
    // reload (view mode, navigation, shell icon change) loads everything.
    reuseUnchangedIcons = true;
    LoadFiles();
    reuseUnchangedIcons = false;
}

// ============================================================================
// Layout calculation
// ============================================================================

void CorralWindow::CalculateIconLayout()
{
    if (GetActiveTab().GetViewMode() == ViewMode::Details)
    {
        CalculateIconLayoutDetails();
    }
    else
    {
        CalculateIconLayoutGrid();
    }
    // Clamp scroll position after layout change
    ClampScrollPosition();
}

void CorralWindow::RecalculateLayout()
{
    if (!isHoverExpanded && !isAnimating)
        FitRolledUpHeight(); // The header height may have changed
    UpdateIconSpacingForViewMode();
    CalculateIconLayout();
    UpdateLayeredContent();
}

void CorralWindow::CalculateIconLayoutGrid()
{
    // Use actual window dimensions, not config (which may differ when rolled up/animating)
    RECT clientRect;
    GetClientRect(hwnd, &clientRect);
    int clientWidth = clientRect.right;

    int leftPadding = Dpi(ICON_PADDING_LEFT);
    int rightPadding = leftPadding;

    // Pass 1: layout without scrollbar
    auto cells = LayoutMath::ComputeGridLayout(
        (int)icons.size(), clientWidth, GetIconAreaTop(),
        iconSize, iconSpacingX, iconSpacingY,
        leftPadding, rightPadding, contentHeight);

    // Pass 2: if scrollbar needed, redo with narrower right edge
    if (NeedsScrollbar())
    {
        rightPadding = leftPadding + Dpi(SCROLLBAR_WIDTH) + Dpi(SCROLLBAR_MARGIN) * 2;
        cells = LayoutMath::ComputeGridLayout(
            (int)icons.size(), clientWidth, GetIconAreaTop(),
            iconSize, iconSpacingX, iconSpacingY,
            leftPadding, rightPadding, contentHeight);
    }

    for (size_t i = 0; i < icons.size(); i++)
    {
        icons[i].rect = cells[i].rect;
        icons[i].iconRect = cells[i].iconRect;
    }
}

void CorralWindow::CalculateIconLayoutDetails()
{
    // Details view: list layout with rows
    // Each row has: [icon 16px] [name] [type] [size] [date] [sync status]

    // Use actual window dimensions, not config (which may differ when rolled up/animating)
    RECT clientRect;
    GetClientRect(hwnd, &clientRect);
    int clientWidth = clientRect.right;

    int leftPadding = Dpi(ICON_PADDING_LEFT);
    int rightPadding = leftPadding;
    int detailsRow = Dpi(DETAILS_ROW_HEIGHT);
    int detailsIcon = Dpi(ICON_SIZE_DETAILS);

    // Determine if scrollbar is needed before layout
    int estimatedHeight = GetIconAreaTop() + (int)icons.size() * detailsRow + leftPadding;
    if (estimatedHeight > clientRect.bottom)
    {
        rightPadding = leftPadding + Dpi(SCROLLBAR_WIDTH) + Dpi(SCROLLBAR_MARGIN) * 2;
    }

    auto cells = LayoutMath::ComputeDetailsLayout(
        (int)icons.size(), clientWidth, GetIconAreaTop(),
        detailsRow, detailsIcon,
        leftPadding, rightPadding, contentHeight);

    for (size_t i = 0; i < icons.size(); i++)
    {
        icons[i].rect = cells[i].rect;
        icons[i].iconRect = cells[i].iconRect;
    }
}

// ============================================================================
// Hit testing
// ============================================================================

int CorralWindow::HitTestIcon(int x, int y)
{
    // Icons scrolled out under the header are not there to be hit
    if (y < GetIconAreaTop())
        return -1;

    // Adjust for scroll offset
    int adjustedY = y + scrollPosition;
    POINT pt = {x, adjustedY};

    for (int i = 0; i < (int)icons.size(); i++)
    {
        if (PtInRect(&icons[i].rect, pt))
        {
            return i;
        }
    }
    return -1;
}

int CorralWindow::HitTestDropIcon(int x, int y)
{
    // A file must not be dropped onto itself: a click that moves a few pixels
    // would start a program with itself as argument, or move a selection into
    // one of its own folders.
    int hit = HitTestIcon(x, y);
    if (hit >= 0 && IconUtils::ContainsPath(shellDragPaths, icons[hit].fullPath))
        return -1;
    return hit;
}

RECT CorralWindow::GetIconLabelRect(int iconIndex) const
{
    if (iconIndex < 0 || iconIndex >= (int)icons.size())
    {
        return {0, 0, 0, 0};
    }

    const CorralIcon &icon = icons[iconIndex];

    // For details view, label is in the name column
    if (GetActiveTab().GetViewMode() == ViewMode::Details)
    {
        auto cols = GetDetailsColumns();
        if (!cols.empty())
            return {cols[0].left, icon.rect.top, cols[0].right - Dpi(4), icon.rect.bottom};
    }

    // For icon views, label is below the icon
    int labelTop = icon.iconRect.bottom + Dpi(2);
    return {icon.rect.left, labelTop, icon.rect.right, icon.rect.bottom};
}

bool CorralWindow::HitTestIconLabel(int x, int y, int iconIndex) const
{
    if (iconIndex < 0 || iconIndex >= (int)icons.size())
    {
        return false;
    }

    // Get label rect in content coordinates and convert to screen coordinates
    RECT labelRect = GetIconLabelRect(iconIndex);
    labelRect.top -= scrollPosition;
    labelRect.bottom -= scrollPosition;

    POINT pt = {x, y};
    return PtInRect(&labelRect, pt) != FALSE;
}

// ============================================================================
// Per-icon screen position calculation for desktop icon sync
// ============================================================================

std::vector<IconPositionRequest> CorralWindow::GetIconScreenPositions() const
{
    std::vector<IconPositionRequest> result;
    if (icons.empty() || !hwnd)
        return result;

    RECT windowRect;
    if (!GetWindowRect(hwnd, &windowRect))
        return result;

    // Get the desktop ListView for coordinate conversion
    HWND hListView = DesktopIcons::GetDesktopListView();

    int visibleTop = GetIconAreaTop();
    int visibleBottom = GetVisibleHeight();

    for (const auto &icon : icons)
    {
        // Calculate screen-space position of this icon's center (accounting for scroll)
        int iconCenterX = (icon.iconRect.left + icon.iconRect.right) / 2;
        int iconCenterY = (icon.iconRect.top + icon.iconRect.bottom) / 2 - scrollPosition;

        // Check if icon is within the visible viewport
        bool inViewport = (icon.rect.bottom - scrollPosition > visibleTop) &&
                          (icon.rect.top - scrollPosition < visibleBottom);

        POINT screenPt;
        if (inViewport)
        {
            // Icon is visible: position at its actual screen location
            screenPt = {windowRect.left + iconCenterX, windowRect.top + iconCenterY};
        }
        else
        {
            // Icon is scrolled out: position just outside the corral edge
            screenPt.x = windowRect.left + iconCenterX;
            if (icon.rect.top - scrollPosition >= visibleBottom)
            {
                // Below viewport: place just below corral bottom
                screenPt.y = windowRect.bottom + 10;
            }
            else
            {
                // Above viewport: place just above corral top
                screenPt.y = windowRect.top - 10;
            }
        }

        // Convert screen coords to ListView client coords
        if (hListView)
        {
            ScreenToClient(hListView, &screenPt);
        }

        // Identify the icon canonically (parsing name) with display fallback
        IconPositionRequest req;
        req.displayName = icon.displayName;
        req.parsingName = icon.isSpecialIcon ? (L"::" + icon.clsid) : icon.fullPath;
        req.pt = {screenPt.x, screenPt.y};
        if (!req.displayName.empty() || !req.parsingName.empty())
        {
            result.push_back(std::move(req));
        }
    }

    return result;
}

// ============================================================================
// View mode support
// ============================================================================

int CorralWindow::GetIconSizeForViewMode() const
{
    int desktopSize = GetDesktopIconSize(); // logical pixels from registry
    int size;

    switch (GetActiveTab().GetViewMode())
    {
    case ViewMode::SmallIcons:
        size = 32;
        break;
    case ViewMode::MediumIcons:
        // Medium = desktop icon size, but at least 48 so it differs from small
        size = (desktopSize <= 32) ? 48 : desktopSize;
        break;
    case ViewMode::LargeIcons:
    {
        // Large = 2x desktop icon size, minimum 96
        int largeSize = desktopSize * 2;
        size = (largeSize < 96) ? 96 : largeSize;
        break;
    }
    case ViewMode::Details:
        size = ICON_SIZE_DETAILS;
        break;
    default:
        size = desktopSize;
        break;
    }

    return Dpi(size);
}

void CorralWindow::UpdateIconSpacingForViewMode()
{
    if (GetActiveTab().GetViewMode() == ViewMode::Details)
    {
        iconSpacingX = Dpi(72);
        iconSpacingY = Dpi(DETAILS_ROW_HEIGHT);
        return;
    }

    // Use desktop-like grid spacing (queries desktop ListView)
    GetDesktopIconSpacing(iconSpacingX, iconSpacingY);

    // Apply user's per-corral spacing multiplier
    iconSpacingX = iconSpacingX * config.IconSpacingXPercent / 100;
    iconSpacingY = iconSpacingY * config.IconSpacingYPercent / 100;

    // Ensure icons don't overlap (minimum = icon size + small label space)
    LayoutMath::EnforceSpacingMinimums(iconSpacingX, iconSpacingY, iconSize, Dpi(16), Dpi(20));
}
