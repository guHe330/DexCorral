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
 * CorralWindowCommands.cpp - Context menu handling and animation
 *
 * Implements right-click context menu and associated file operations (open, rename,
 * delete, properties, move to tab/corral). Handles command execution, undo/redo,
 * and smooth animations for adding/removing items and tab transitions.
 */

#include "CorralWindow.h"
#include "ModernMenu.h"
#include "App.h"
#include "DesktopIcons.h"
#include "FolderWatcher.h"
#include "IconUtils.h"
#include "Strings.h"
#include <shobjidl.h>
#include <Shlwapi.h>
#include <algorithm>

// ============================================================================
// Folder browsing (also used by App for New Virtual Corral)
// ============================================================================

std::wstring CorralWindow::BrowseForLocalFolder(HWND hwndOwner, const wchar_t *title, const std::wstring &startFolder)
{
    std::wstring result;

    IFileDialog *pfd = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&pfd));
    if (SUCCEEDED(hr))
    {
        DWORD dwOptions;
        hr = pfd->GetOptions(&dwOptions);
        if (SUCCEEDED(hr))
        {
            hr = pfd->SetOptions(dwOptions | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        }

        if (SUCCEEDED(hr))
        {
            pfd->SetTitle(title);
        }

        IShellItem *start = nullptr;
        if (!startFolder.empty() && SUCCEEDED(SHCreateItemFromParsingName(startFolder.c_str(), nullptr, IID_PPV_ARGS(&start))))
        {
            pfd->SetFolder(start);
            start->Release();
        }

        hr = pfd->Show(hwndOwner);
        if (SUCCEEDED(hr))
        {
            IShellItem *psi = nullptr;
            hr = pfd->GetResult(&psi);
            if (SUCCEEDED(hr))
            {
                PWSTR pszPath = nullptr;
                hr = psi->GetDisplayName(SIGDN_FILESYSPATH, &pszPath);
                if (SUCCEEDED(hr))
                {
                    result = pszPath;
                    CoTaskMemFree(pszPath);
                }
                psi->Release();
            }
        }
        pfd->Release();
    }

    return result;
}

bool CorralWindow::ValidateLocalFolder(const std::wstring &path, std::wstring &errorMsg)
{
    DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES)
    {
        errorMsg = Tr(Str::Err_FolderNotExist);
        return false;
    }

    if (!(attrs & FILE_ATTRIBUTE_DIRECTORY))
    {
        errorMsg = Tr(Str::Err_PathNotFolder);
        return false;
    }

    return true;
}

// ============================================================================
// Context menu
// ============================================================================

void CorralWindow::ShowContextMenu(int x, int y)
{
    // One menu per click target. The tabs fill the whole title bar, and a
    // rolled-up Corral is nothing but its title bar, so the title bar holds the
    // tab and the Corral settings; the free space holds what acts on its content.
    const bool onTitleBar = y < GetTitleBarHeight();
    if (onTitleBar)
    {
        const int tab = HitTestTab(x, y);
        if (tab >= 0 && tab != config.ActiveTabIndex)
            SetActiveTab(tab); // The menu acts on the tab that was clicked
    }

    HMENU menu = CreatePopupMenu();
    std::vector<SpecialDesktopIcon> specialIcons;
    App *menuApp = App::GetInstance();

    if (onTitleBar)
    {
        // The tab
        AppendMenuW(menu, MF_STRING, 15, Tr(Str::Menu_AddTab));
        AppendMenuW(menu, MF_STRING, 1, Tr(Str::Menu_RenameTab));
        if (config.Tabs.size() > 1)
            AppendMenuW(menu, MF_STRING, 14, Tr(Str::Menu_DetachTab));
        if (GetActiveTab().IsVirtual)
            AppendMenuW(menu, MF_STRING, 7, Tr(Str::Menu_ChangeFolder));
        if (config.Tabs.size() > 1)
            AppendMenuW(menu, MF_STRING, 4, Tr(Str::Menu_CloseTab));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

        // Its file rules
        if (!GetActiveTab().IsVirtual)
        {
            UINT catchAllFlags = MF_STRING | (GetActiveTab().IsCatchAll ? MF_CHECKED : MF_UNCHECKED);
            AppendMenuW(menu, catchAllFlags, 3, Tr(Str::Menu_CatchAll));
        }
        // The same list: new desktop files on a normal tab, a filter on a virtual one
        UINT extensionFlags = MF_STRING | (GetActiveTab().Extensions.empty() ? MF_UNCHECKED : MF_CHECKED);
        AppendMenuW(menu, extensionFlags, 19,
                    Tr(GetActiveTab().IsVirtual ? Str::Menu_FilterByExtension : Str::Menu_NewFilesByExtension));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

        // The Corral
        AppendMenuW(menu, MF_STRING, 2, Tr(Str::Menu_Appearance));
        // Style Brush: this Corral's look onto others, one click each; checked while it is on
        const bool brushing = menuApp && menuApp->IsStyleBrushSource(this);
        const bool others = menuApp && menuApp->GetCorrals().size() > 1;
        AppendMenuW(menu, MF_STRING | (brushing ? MF_CHECKED : 0) | (others ? 0 : MF_GRAYED), 70,
                    Tr(Str::Menu_StyleBrush));
        // Lock Position (blocks mouse move/resize; roll-up and system repositioning still work)
        AppendMenuW(menu, MF_STRING | (config.IsLocked ? MF_CHECKED : MF_UNCHECKED), 16,
                    Tr(Str::Menu_LockPosition));
        // Quick-hide exclusion (corral stays visible when double-clicking the desktop)
        AppendMenuW(menu, MF_STRING | (config.ExcludeFromQuickHide ? MF_CHECKED : MF_UNCHECKED), 9,
                    Tr(Str::Menu_ExcludeFromQuickHide));
        // Expand on Hover (a rolled-up corral unrolls under a resting mouse)
        AppendMenuW(menu, MF_STRING | (config.ExpandOnHover ? MF_CHECKED : MF_UNCHECKED), 17,
                    Tr(Str::Menu_ExpandOnHover));
        // Undo Last Move: the newest move or resize of any Corral, up to ten steps back
        const bool canUndoMove = menuApp && menuApp->CanUndoMove();
        AppendMenuW(menu, MF_STRING | (canUndoMove ? 0 : MF_GRAYED), 18, Tr(Str::Menu_UndoMove));
        // Undo Look Change: a look last given to all Corrals, one step
        const bool canUndoLook = menuApp && menuApp->CanUndoLook();
        AppendMenuW(menu, MF_STRING | (canUndoLook ? 0 : MF_GRAYED), 69, Tr(Str::Menu_UndoLook));
        if (config.Tabs.size() == 1) // With more tabs, Close Tab comes first
        {
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, 4, Tr(Str::Menu_DeleteCorral));
        }
    }
    else
    {
        // View submenu
        HMENU viewMenu = CreatePopupMenu();
        ViewMode currentMode = GetActiveTab().GetViewMode();
        AppendMenuW(viewMenu, MF_STRING | (currentMode == ViewMode::SmallIcons ? MF_CHECKED : 0), 10, Tr(Str::Menu_SmallIcons));
        AppendMenuW(viewMenu, MF_STRING | (currentMode == ViewMode::MediumIcons ? MF_CHECKED : 0), 11, Tr(Str::Menu_MediumIcons));
        AppendMenuW(viewMenu, MF_STRING | (currentMode == ViewMode::LargeIcons ? MF_CHECKED : 0), 12, Tr(Str::Menu_LargeIcons));
        AppendMenuW(viewMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(viewMenu, MF_STRING | (currentMode == ViewMode::Details ? MF_CHECKED : 0), 13, Tr(Str::Menu_Details));
        AppendMenuW(menu, MF_POPUP, (UINT_PTR)viewMenu, Tr(Str::Menu_View));

        // Sort By submenu. A virtual tab has a standing sort (column + direction,
        // Explorer-style) in every view; a normal tab is sorted once, on request,
        // because its order is otherwise the user's own arrangement.
        if (!GetActiveTab().IsVirtual)
        {
            HMENU sortMenu = CreatePopupMenu();
            AppendMenuW(sortMenu, MF_STRING, 66, Tr(Str::Col_Name));
            AppendMenuW(sortMenu, MF_STRING, 67, Tr(Str::Col_Type));
            AppendMenuW(menu, MF_POPUP, (UINT_PTR)sortMenu, Tr(Str::Menu_SortBy));
        }
        else
        {
            int sortCol = GetActiveTab().DetailsSortColumn;
            bool asc = GetActiveTab().DetailsSortAscending;
            HMENU sortMenu = CreatePopupMenu();
            AppendMenuW(sortMenu, MF_STRING | (sortCol == 0 ? MF_CHECKED : 0), 60, Tr(Str::Col_Name));
            AppendMenuW(sortMenu, MF_STRING | (sortCol == 1 ? MF_CHECKED : 0), 61, Tr(Str::Col_Type));
            AppendMenuW(sortMenu, MF_STRING | (sortCol == 2 ? MF_CHECKED : 0), 62, Tr(Str::Col_Size));
            AppendMenuW(sortMenu, MF_STRING | (sortCol == 3 ? MF_CHECKED : 0), 63, Tr(Str::Col_DateModified));
            AppendMenuW(sortMenu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(sortMenu, MF_STRING | (asc ? MF_CHECKED : 0), 64, Tr(Str::Menu_SortAscending));
            AppendMenuW(sortMenu, MF_STRING | (!asc ? MF_CHECKED : 0), 65, Tr(Str::Menu_SortDescending));
            AppendMenuW(menu, MF_POPUP, (UINT_PTR)sortMenu, Tr(Str::Menu_SortBy));
        }

        // Paste, as Ctrl+V: only while the clipboard holds files
        if (IsClipboardFormatAvailable(CF_HDROP))
            AppendMenuW(menu, MF_STRING, 68, Tr(Str::Menu_Paste));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

        // Show Desktop Icons with checkmark; greyed during quick-hide, as in the tray menu
        // (a Corral excluded from quick-hide is still there to right-click)
        UINT iconFlags = MF_STRING;
        if (menuApp)
            iconFlags |= (menuApp->DesktopIconsShownSetting() ? MF_CHECKED : MF_UNCHECKED) |
                         (menuApp->IsQuickHideActive() ? MF_GRAYED : 0);
        else
            iconFlags |= DesktopIcons::AreIconsVisible() ? MF_CHECKED : MF_UNCHECKED;
        AppendMenuW(menu, iconFlags, 5, Tr(Str::Menu_ShowDesktopIcons));

        // Add Special Icons submenu - only for non-virtual tabs
        if (!GetActiveTab().IsVirtual)
        {
            specialIcons = DesktopIcons::GetSpecialDesktopIcons();
            if (!specialIcons.empty())
            {
                HMENU specialMenu = CreatePopupMenu();
                for (int i = 0; i < (int)specialIcons.size() && i < 20; i++)
                {
                    // Check if already in this corral
                    std::string shellEntry = "shell:" + WideToUtf8(specialIcons[i].clsid);
                    bool alreadyAdded = std::find(GetActiveTab().Files.begin(), GetActiveTab().Files.end(),
                                                  shellEntry) != GetActiveTab().Files.end();
                    UINT flags = MF_STRING | (alreadyAdded ? (MF_CHECKED | MF_GRAYED) : 0);
                    AppendMenuW(specialMenu, flags, 20 + i, specialIcons[i].displayName.c_str());
                }
                AppendMenuW(menu, MF_POPUP, (UINT_PTR)specialMenu, Tr(Str::Menu_AddSpecialIcon));
            }
        }
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 6, Tr(Str::Menu_CreateNewCorral));
        AppendMenuW(menu, MF_STRING, 8, Tr(Str::Menu_NewVirtualCorral));
    }

    POINT pt = {x, y};
    ClientToScreen(hwnd, &pt);

    ActivateInPlace(true); // Foreground, so the menu closes on a click elsewhere
    int cmd = ModernMenu::Track(menu, TPM_RIGHTBUTTON, pt.x, pt.y, hwnd);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    PinToBandTop();

    DestroyMenu(menu);

    switch (cmd)
    {
    case 1:
        ShowRenameDialog();
        break;
    case 2:
        ShowAppearanceDialog();
        break;
    case 70:
        if (App *app = App::GetInstance())
        {
            if (app->IsStyleBrushSource(this))
                app->EndStyleBrush();
            else
                app->StartStyleBrush(this);
        }
        break;
    case 3:
        ToggleCatchAll();
        break;
    case 19:
        ShowExtensionsDialog();
        break;
    case 4:
        DeleteCorral();
        break;
    case 5:
        if (App::GetInstance())
        {
            App::GetInstance()->ToggleDesktopIcons();
        }
        break;
    case 6:
        if (App::GetInstance())
        {
            // Seed just right of this corral and let App place it
            RECT currentRect;
            GetWindowRect(hwnd, &currentRect);

            const int gap = 20;
            SIZE size = App::DefaultCorralSize({currentRect.right, currentRect.top});
            POINT desiredCenter = {currentRect.right + gap + size.cx / 2,
                                   currentRect.top + size.cy / 2};

            App::GetInstance()->CreateCorralAt(desiredCenter, true);
        }
        break;
    case 7:
        // Change Folder (virtual corrals only)
        ChangeFolderPath();
        break;
    case 9:
        config.ExcludeFromQuickHide = !config.ExcludeFromQuickHide;
        if (App::GetInstance())
        {
            // If quick-hide is active right now, apply the new setting immediately
            if (App::GetInstance()->IsQuickHideActive())
            {
                if (config.ExcludeFromQuickHide)
                    StartQuickShow();
                else
                    StartQuickHide();
            }
            App::GetInstance()->SaveConfig();
        }
        break;
    case 8:
        // New Virtual Corral
        if (App::GetInstance())
        {
            RECT currentRect;
            GetWindowRect(hwnd, &currentRect);

            const int gap = 20;
            SIZE size = App::DefaultCorralSize({currentRect.right, currentRect.top});
            POINT desiredCenter = {currentRect.right + gap + size.cx / 2,
                                   currentRect.top + size.cy / 2};

            App::GetInstance()->CreateVirtualCorralAt(desiredCenter);
        }
        break;
    case 10:
        SetViewMode(ViewMode::SmallIcons);
        break;
    case 11:
        SetViewMode(ViewMode::MediumIcons);
        break;
    case 12:
        SetViewMode(ViewMode::LargeIcons);
        break;
    case 13:
        SetViewMode(ViewMode::Details);
        break;
    case 14:
        DetachTab(config.ActiveTabIndex);
        break;
    case 60:
    case 61:
    case 62:
    case 63:
        // Sort By column
        GetActiveTab().DetailsSortColumn = cmd - 60;
        SortVirtualIcons();
        CalculateIconLayout();
        UpdateLayeredContent();
        if (App::GetInstance())
            App::GetInstance()->SaveConfig();
        break;
    case 66:
    case 67:
        // One-off sort of a normal tab (66 = by name, 67 = by type)
        SortEntries(cmd == 67);
        break;
    case 64:
    case 65:
        // Sort direction (64 = Ascending, 65 = Descending)
        GetActiveTab().DetailsSortAscending = (cmd == 64);
        SortVirtualIcons();
        CalculateIconLayout();
        UpdateLayeredContent();
        if (App::GetInstance())
            App::GetInstance()->SaveConfig();
        break;
    default:
        // Handle special icon additions (IDs 20-39)
        if (cmd >= 20 && cmd < 40)
        {
            int idx = cmd - 20;
            if (idx < (int)specialIcons.size())
            {
                std::string shellEntry = "shell:" + WideToUtf8(specialIcons[idx].clsid);
                auto it = std::find(GetActiveTab().Files.begin(), GetActiveTab().Files.end(), shellEntry);
                if (it == GetActiveTab().Files.end())
                {
                    GetActiveTab().Files.push_back(shellEntry);
                    LoadFiles();
                    if (App::GetInstance())
                    {
                        App::GetInstance()->SaveConfig();
                    }
                }
            }
        }
        break;
    case 16:
        // Lock Position
        config.IsLocked = !config.IsLocked;
        if (App::GetInstance())
        {
            App::GetInstance()->SaveConfig();
        }
        UpdateLayeredContent(); // Show/hide the lock glyph
        break;
    case 18:
        // Undo Last Move
        if (App::GetInstance())
            App::GetInstance()->UndoLastMove();
        break;
    case 17:
        // Expand on Hover
        config.ExpandOnHover = !config.ExpandOnHover;
        if (!config.ExpandOnHover && isHoverExpanded && !isAnimating)
            StartHoverCollapse(); // It was opened by the very hover being switched off
        if (App::GetInstance())
        {
            App::GetInstance()->SaveConfig();
        }
        break;
    case 15:
        AddTabAndName();
        break;
    case 68:
        InvokeVerbOnFolder("paste");
        break;
    case 69:
        if (App::GetInstance())
            App::GetInstance()->UndoLookChange();
        break;
    }
}

// ============================================================================
// Command handlers
// ============================================================================

void CorralWindow::AddTabAndName()
{
    // Add new empty tab
    CorralTabConfig newTab;
    newTab.Title = WideToUtf8(Tr(Str::Name_NewTab));
    newTab.ColorHex = GetActiveTab().ColorHex;             // Inherit color from current tab
    newTab.UseAccentColor = GetActiveTab().UseAccentColor;
    newTab.HeaderFontName = GetActiveTab().HeaderFontName;  // Inherit font from current tab
    newTab.HeaderFontSize = GetActiveTab().HeaderFontSize;
    newTab.HeaderFontColor = GetActiveTab().HeaderFontColor;
    newTab.HeaderFontOpacity = GetActiveTab().HeaderFontOpacity;
    AddTab(newTab);
    if (App::GetInstance())
    {
        App::GetInstance()->SaveConfig();
    }
    ShowRenameDialog(); // Name it now; Esc keeps "New Tab"
}

void CorralWindow::SetViewMode(ViewMode mode)
{
    if (GetActiveTab().GetViewMode() == mode)
        return;

    GetActiveTab().SetViewMode(mode);
    iconSize = GetIconSizeForViewMode();
    UpdateIconSpacingForViewMode();

    // Reload icons to get appropriate size (uses LoadFiles which handles both normal and virtual corrals)
    scrollPosition = 0; // Reset scroll when changing view
    LoadFiles();

    if (App::GetInstance())
    {
        App::GetInstance()->SaveConfig();
    }
}

void CorralWindow::SortEntries(bool byType)
{
    if (GetActiveTab().IsVirtual)
        return;

    struct Entry
    {
        std::string configName;
        std::wstring name;
        std::wstring type;
    };

    std::vector<Entry> entries;
    for (const CorralIcon &icon : icons)
    {
        Entry e;
        e.configName = icon.fileName;
        e.name = icon.displayName;
        // The extension stands in for the type: the type description is only
        // loaded for the details view. Folders and special icons have none and
        // so come first.
        if (!icon.isSpecialIcon && !icon.isFolder)
            e.type = PathFindExtensionW(icon.wFileName.c_str());
        entries.push_back(std::move(e));
    }

    std::stable_sort(entries.begin(), entries.end(),
                     [byType](const Entry &a, const Entry &b)
                     {
                         if (byType)
                         {
                             int cmp = lstrcmpiW(a.type.c_str(), b.type.c_str());
                             if (cmp != 0)
                                 return cmp < 0;
                         }
                         // Natural order, as Explorer sorts names ("File 2" before "File 10")
                         return StrCmpLogicalW(a.name.c_str(), b.name.c_str()) < 0;
                     });

    // Entries whose file is currently missing have no icon; keep them, at the end.
    auto &files = GetActiveTab().Files;
    std::vector<std::string> sorted;
    for (const Entry &e : entries)
        sorted.push_back(e.configName);
    for (const std::string &name : files)
    {
        if (std::find(sorted.begin(), sorted.end(), name) == sorted.end())
            sorted.push_back(name);
    }

    if (sorted == files)
        return;

    files = std::move(sorted);
    ClearSelection();
    LoadFiles();
    if (App::GetInstance())
        App::GetInstance()->SaveConfig();
}

void CorralWindow::DeleteCorral()
{
    // If there are multiple tabs, just close the active tab
    if (config.Tabs.size() > 1)
    {
        // Say what happens to the contents: "close" must not read as "delete my files"
        std::wstring body = TrFmt(GetActiveTab().IsVirtual ? Str::Confirm_CloseVirtualTabBody : Str::Confirm_CloseTabBody,
                                  Utf8ToWide(GetActiveTab().Title));
        if (MessageBoxBehind(body.c_str(), Tr(Str::Confirm_CloseTabTitle), MB_YESNO | MB_ICONQUESTION) == IDYES)
        {
            config.Tabs.erase(config.Tabs.begin() + config.ActiveTabIndex);
            if (config.ActiveTabIndex >= (int)config.Tabs.size())
            {
                config.ActiveTabIndex = (int)config.Tabs.size() - 1;
            }
            // Not SetActiveTab: the index is the same as before (or already
            // corrected), so it would do nothing and the closed tab's icons stayed
            ReloadActiveTab();
            if (App::GetInstance())
            {
                App::GetInstance()->SaveConfig();
            }
        }
    }
    else
    {
        // Only one tab - delete the entire window
        const wchar_t *body = Tr(GetActiveTab().IsVirtual ? Str::Confirm_DeleteVirtualCorralBody : Str::Confirm_DeleteCorralBody);
        if (MessageBoxBehind(body, Tr(Str::Confirm_DeleteCorralTitle), MB_YESNO | MB_ICONQUESTION) == IDYES)
        {
            if (App::GetInstance())
            {
                App::GetInstance()->RemoveCorral(&config);
            }
        }
    }
}

void CorralWindow::ToggleRollUp()
{
    // Cancel any hover animation in progress
    isHoverExpanded = false;
    isAnimating = false;
    KillTimer(hwnd, ANIMATION_TIMER_ID);
    KillTimer(hwnd, HOVER_CHECK_TIMER_ID);
    KillTimer(hwnd, HOVER_DWELL_TIMER_ID);
    if (App::GetInstance())
        App::GetInstance()->EndHoverExpand(this);

    config.IsRolledUp = !config.IsRolledUp;

    if (config.IsRolledUp)
    {
        // Save current height before rolling up
        savedHeight = config.Height;
        SetWindowPos(hwnd, nullptr, 0, 0, (int)config.Width, GetTitleBarHeight(),
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    else
    {
        // Restore to saved height
        SetWindowPos(hwnd, nullptr, 0, 0, (int)config.Width, (int)savedHeight,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        config.Height = savedHeight;
    }

    SyncConfigFromWindow();
    CalculateIconLayout();
    UpdateLayeredContent();

    if (App::GetInstance())
    {
        App::GetInstance()->SaveConfig();
    }
}

void CorralWindow::ToggleCatchAll()
{
    App *app = App::GetInstance();
    if (!app)
        return;

    if (GetActiveTab().IsCatchAll)
    {
        // Already catch-all - toggle it off (catch-all can be disabled entirely)
        GetActiveTab().IsCatchAll = false;
        UpdateLayeredContent(); // Remove symbol
        app->SaveConfig();
        return;
    }

    // Set this tab as catch-all and remove from all others
    for (const auto &corral : app->GetCorrals())
    {
        for (auto &tab : corral->GetConfig().Tabs)
        {
            if (&tab != &GetActiveTab() && tab.IsCatchAll)
            {
                tab.IsCatchAll = false;
            }
        }
        if (corral.get() != this)
        {
            corral->UpdateLayeredContent(); // Remove symbol
        }
    }

    GetActiveTab().IsCatchAll = true;
    UpdateLayeredContent(); // Show symbol
    app->SaveConfig();
}

void CorralWindow::ChangeFolderPath()
{
    if (!GetActiveTab().IsVirtual)
        return;

    // Open the picker where the tab is now. Not on a share that may not answer:
    // looking it up would hang this thread.
    const std::wstring oldPath = Utf8ToWide(GetActiveTab().VirtualFolderPath);
    blockRaise++; // The picker is owned by this corral: see MessageBoxBehind
    std::wstring newPath = BrowseForLocalFolder(hwnd, Tr(Str::Dlg_SelectVirtualFolder),
                                                FolderAnswers() ? oldPath : std::wstring());
    blockRaise--;
    PinToBandTop();
    if (newPath.empty())
        return;

    std::wstring errorMsg;
    if (!ValidateLocalFolder(newPath, errorMsg))
    {
        MessageBoxBehind(errorMsg.c_str(), Tr(Str::Title_InvalidFolder), MB_OK | MB_ICONWARNING);
        return;
    }
    if (IsNetworkFolder(newPath))
        MessageBoxBehind(Tr(Str::Info_NetworkFolder), Tr(Str::App_Name), MB_OK | MB_ICONINFORMATION);

    // Stop existing watcher
    if (folderWatcher)
    {
        folderWatcher->Stop();
        folderWatcher.reset();
    }

    // Update active tab config — new root resets any in-folder navigation
    GetActiveTab().VirtualFolderPath = WideToUtf8(newPath);
    GetActiveTab().CurrentSubPath.clear();

    // The title follows the folder, unless the user gave the tab a name of their own
    // (an empty title is what older versions gave a drive root)
    if (GetActiveTab().Title.empty() || GetActiveTab().Title == WideToUtf8(IconUtils::FolderTitleFromPath(oldPath)))
    {
        std::wstring folderName = IconUtils::FolderTitleFromPath(newPath);
        GetActiveTab().Title = WideToUtf8(folderName);
        SetWindowTextW(hwnd, folderName.c_str());
    }

    // Restart watcher with new path
    InitializeFolderWatcher();

    // Reload icons
    LoadFiles();

    PinToBandTop();

    // Save config
    if (App::GetInstance())
    {
        App::GetInstance()->SaveConfig();
    }
}

// ============================================================================
// Hover-expand animation for rolled-up corrals
// ============================================================================

void CorralWindow::StartHoverExpand(bool spring)
{
    if (!config.IsRolledUp || (!config.ExpandOnHover && !spring) || isHoverExpanded || isAnimating)
        return;

    // Only one corral may be hover-expanded at a time — otherwise a sliver of a
    // neighbour poking out beside this one expands too and the two fight.
    if (App::GetInstance() && !App::GetInstance()->BeginHoverExpand(this))
        return;

    RECT rect;
    GetWindowRect(hwnd, &rect);
    // Expand upward when downward would leave the work area of the Corral's
    // own monitor (which already excludes the taskbar)
    MONITORINFO mi = {sizeof(mi)};
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
    int expandedHeight = (int)savedHeight;
    expandUpward = rect.top + expandedHeight > mi.rcWork.bottom;

    animationStartHeight = rect.bottom - rect.top;
    animationTargetHeight = expandedHeight;
    animationStartTop = rect.top;

    if (expandUpward)
    {
        // Move window up while expanding
        animationTargetTop = rect.top - (expandedHeight - animationStartHeight);
    }
    else
    {
        animationTargetTop = rect.top; // Stay in place
    }

    animationStartTime = GetTickCount();
    isAnimating = true;
    isHoverExpanded = true;

    // Start animation timer (60 FPS)
    SetTimer(hwnd, ANIMATION_TIMER_ID, 16, nullptr);
}

void CorralWindow::StartHoverCollapse()
{
    if (!isHoverExpanded || isAnimating)
        return;

    if (App::GetInstance())
        App::GetInstance()->EndHoverExpand(this);

    RECT rect;
    GetWindowRect(hwnd, &rect);

    animationStartHeight = rect.bottom - rect.top;
    animationTargetHeight = GetTitleBarHeight();
    animationStartTop = rect.top;

    if (expandUpward)
    {
        // Move window back down while collapsing
        animationTargetTop = rect.top + (animationStartHeight - GetTitleBarHeight());
    }
    else
    {
        animationTargetTop = rect.top; // Stay in place
    }

    animationStartTime = GetTickCount();
    isAnimating = true;

    SetTimer(hwnd, ANIMATION_TIMER_ID, 16, nullptr);
}

bool CorralWindow::AnimationsEnabled()
{
    // Settings > Accessibility > Visual effects > Animation effects. Asked every
    // time rather than cached: it is one cheap call, and the user can flip the
    // switch while DexCorral is running.
    BOOL enabled = TRUE;
    if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0))
        return true;
    return enabled != FALSE;
}

void CorralWindow::OnAnimationTimer()
{
    DWORD elapsed = GetTickCount() - animationStartTime;
    // With animations off in Windows the first tick lands on the end state
    float progress = AnimationsEnabled() ? (float)elapsed / ANIMATION_DURATION : 1.0f;

    if (progress >= 1.0f)
    {
        progress = 1.0f;
        isAnimating = false;
        KillTimer(hwnd, ANIMATION_TIMER_ID);

        // If we just collapsed, mark as not hover-expanded
        if (animationTargetHeight == GetTitleBarHeight())
        {
            isHoverExpanded = false;
        }

        // Start hover check timer to detect when mouse leaves
        if (isHoverExpanded)
        {
            SetTimer(hwnd, HOVER_CHECK_TIMER_ID, 100, nullptr);
        }
        else
        {
            KillTimer(hwnd, HOVER_CHECK_TIMER_ID);
        }
    }

    // Ease-out interpolation for smoother animation
    float easedProgress = 1.0f - (1.0f - progress) * (1.0f - progress);

    int currentHeight = animationStartHeight + (int)((animationTargetHeight - animationStartHeight) * easedProgress);
    int currentTop = animationStartTop + (int)((animationTargetTop - animationStartTop) * easedProgress);

    // A size change already lays out and renders through WM_SIZE (OnSize).
    // Only do it here when that did not happen, so a tick renders once, not twice.
    unsigned rendersBefore = renderCount;
    SetWindowPos(hwnd, nullptr, (int)config.Left, currentTop, (int)config.Width, currentHeight,
                 SWP_NOZORDER | SWP_NOACTIVATE);

    if (renderCount == rendersBefore)
    {
        CalculateIconLayout();
        UpdateLayeredContent();
    }
}

void CorralWindow::OnHoverCheckTimer()
{
    // Check if mouse is still inside the window
    POINT pt;
    GetCursorPos(&pt);

    RECT rect;
    GetWindowRect(hwnd, &rect);

    if (!PtInRect(&rect, pt))
    {
        // Mouse has left - collapse
        mouseInsideWindow = false;
        KillTimer(hwnd, HOVER_CHECK_TIMER_ID);
        if (isHoverExpanded && !isAnimating)
        {
            StartHoverCollapse();
        }
    }
}

void CorralWindow::StartHoverFade(bool hoverIn)
{
    // Hovering brings everything to full; leaving returns to the configured look.
    int iconTarget = hoverIn ? 255 : ((config.IconOpacity < 5) ? 5 : config.IconOpacity);
    int tintTargetVal = hoverIn ? 0 : config.IconTintStrength;
    int headerTarget = hoverIn ? 255 : ChromeAlpha::ClampHeaderOpacity(config.HeaderOpacity);
    int borderTarget = hoverIn ? 255 : ChromeAlpha::ClampBorderOpacity(config.BorderOpacity);
    // Text rides the same fade as a 0..255 progress rather than a value, so the
    // per-tab title opacities can all be carried by one animation.
    int textHoverTargetVal = hoverIn ? 255 : 0;

    StartOpacityAnimation(iconTarget, tintTargetVal, headerTarget, borderTarget, textHoverTargetVal,
                          hoverIn ? OPACITY_FADE_IN_DURATION : OPACITY_FADE_OUT_DURATION);
}

void CorralWindow::StartOpacityAnimation(int target, int tintTargetVal, int headerTarget, int borderTarget,
                                         int textHoverTargetVal, int durationMs)
{
    bool opacityChanged = (currentOpacity != target);
    bool tintChanged = (currentTintStrength != tintTargetVal);
    bool headerChanged = (currentHeaderOpacity != headerTarget);
    bool borderChanged = (currentBorderOpacity != borderTarget);
    bool textChanged = (currentTextHover != textHoverTargetVal);
    if (!opacityChanged && !tintChanged && !headerChanged && !borderChanged && !textChanged)
        return; // Already at target
    opacityStart = currentOpacity;
    opacityTarget = target;
    tintStart = currentTintStrength;
    tintTarget = tintTargetVal;
    headerOpacityStart = currentHeaderOpacity;
    headerOpacityTarget = headerTarget;
    borderOpacityStart = currentBorderOpacity;
    borderOpacityTarget = borderTarget;
    textHoverStart = currentTextHover;
    textHoverTarget = textHoverTargetVal;
    opacityAnimationDuration = (durationMs > 0) ? durationMs : OPACITY_FADE_IN_DURATION;
    opacityAnimationStartTime = GetTickCount();
    isOpacityAnimating = true;
    SetTimer(hwnd, OPACITY_TIMER_ID, 16, nullptr); // ~60fps
}

void CorralWindow::OnOpacityAnimationTimer()
{
    DWORD elapsed = GetTickCount() - opacityAnimationStartTime;
    float progress = AnimationsEnabled() ? (float)elapsed / opacityAnimationDuration : 1.0f;

    if (progress >= 1.0f)
    {
        progress = 1.0f;
        isOpacityAnimating = false;
        KillTimer(hwnd, OPACITY_TIMER_ID);
    }

    // Ease-out quadratic
    float easedProgress = 1.0f - (1.0f - progress) * (1.0f - progress);

    currentOpacity = opacityStart + (int)((opacityTarget - opacityStart) * easedProgress);
    if (currentOpacity < 0)
        currentOpacity = 0;
    if (currentOpacity > 255)
        currentOpacity = 255;

    currentTintStrength = tintStart + (int)((tintTarget - tintStart) * easedProgress);
    if (currentTintStrength < 0)
        currentTintStrength = 0;
    if (currentTintStrength > 255)
        currentTintStrength = 255;

    currentHeaderOpacity = headerOpacityStart + (int)((headerOpacityTarget - headerOpacityStart) * easedProgress);
    if (currentHeaderOpacity < 0)
        currentHeaderOpacity = 0;
    if (currentHeaderOpacity > 255)
        currentHeaderOpacity = 255;

    currentBorderOpacity = borderOpacityStart + (int)((borderOpacityTarget - borderOpacityStart) * easedProgress);
    if (currentBorderOpacity < 0)
        currentBorderOpacity = 0;
    if (currentBorderOpacity > 255)
        currentBorderOpacity = 255;

    currentTextHover = textHoverStart + (int)((textHoverTarget - textHoverStart) * easedProgress);
    if (currentTextHover < 0)
        currentTextHover = 0;
    if (currentTextHover > 255)
        currentTextHover = 255;

    UpdateLayeredContent();
}

// ============================================================================
// Quick-hide (double-click empty desktop hides/shows everything)
// ============================================================================

void CorralWindow::StartQuickHide()
{
    if (!hwnd || (isQuickHidden && !isQuickHideAnimating))
        return;

    isQuickHidden = true;
    quickHideStartAlpha = quickHideAlpha;
    quickHideAnimationStartTime = GetTickCount();
    isQuickHideAnimating = true;
    SetTimer(hwnd, QUICKHIDE_TIMER_ID, 16, nullptr); // ~60fps
}

void CorralWindow::StartQuickShow()
{
    if (!hwnd || (!isQuickHidden && !isQuickHideAnimating))
        return;

    isQuickHidden = false;
    if (!IsWindowVisible(hwnd))
    {
        // Window already faded out completely — bring it back invisible and fade in.
        // Plain ShowWindow (not Show()) so files are not reloaded on every toggle.
        quickHideAlpha = 0;
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        // Re-pin without promoting: quick-show restores every corral at once and
        // must not decide which of them ends up on top.
        if (App::GetInstance())
            App::GetInstance()->RepinBand();
    }
    quickHideStartAlpha = quickHideAlpha;
    quickHideAnimationStartTime = GetTickCount();
    isQuickHideAnimating = true;
    SetTimer(hwnd, QUICKHIDE_TIMER_ID, 16, nullptr);
    UpdateLayeredContent();
}

void CorralWindow::OnQuickHideAnimationTimer()
{
    DWORD elapsed = GetTickCount() - quickHideAnimationStartTime;
    float progress = AnimationsEnabled() ? (float)elapsed / QUICKHIDE_ANIMATION_DURATION : 1.0f;
    if (progress >= 1.0f)
        progress = 1.0f;

    // Ease-out quadratic (same curve as the opacity hover animation)
    float easedProgress = 1.0f - (1.0f - progress) * (1.0f - progress);

    int target = isQuickHidden ? 0 : 255;
    quickHideAlpha = quickHideStartAlpha + (int)((target - quickHideStartAlpha) * easedProgress);
    if (quickHideAlpha < 0)
        quickHideAlpha = 0;
    if (quickHideAlpha > 255)
        quickHideAlpha = 255;

    if (progress >= 1.0f)
    {
        isQuickHideAnimating = false;
        KillTimer(hwnd, QUICKHIDE_TIMER_ID);
        if (isQuickHidden)
        {
            Hide();
            return; // Window hidden — no need to repaint
        }
    }

    // Only the whole-window alpha changes during the fade, so hand Windows the
    // new alpha and keep the bitmap it already has instead of rebuilding it.
    BLENDFUNCTION blend = {};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = (BYTE)quickHideAlpha;
    blend.AlphaFormat = AC_SRC_ALPHA;
    if (!UpdateLayeredWindow(hwnd, nullptr, nullptr, nullptr, nullptr, nullptr, 0, &blend, ULW_ALPHA))
        UpdateLayeredContent();
}
