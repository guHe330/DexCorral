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
 * App.cpp - Main application controller and message pump
 *
 * Manages application initialization, shutdown, and the main message loop.
 * Handles corral window creation/destruction, application-wide settings,
 * appearance synchronization, and desktop icon management (pushing icons
 * out of the way when they overlap with corrals).
 */

#include "App.h"
#include "CorralWindow.h"
#include "DesktopIcons.h"
#include "IconUtils.h"
#include "DesktopMonitor.h"
#include "HookBridge.h"
#include "AppMessages.h"
#include "CorralHook.h"
#include "Version.h"
#include "../resources/resource.h"
#include "UpdateChecker.h"
#include "UpdateLogic.h"
#include "Strings.h"
#include "LayoutMath.h"
#include "Presets.h"
#include "UndoMove.h"
#include "AccentColor.h"
#include "Constants.h"
#include "Hotkey.h"
#include "DialogTemplate.h"
#include "DialogSkin.h"
#include "ModernMenu.h"
#include "Conflicts.h"
#include "ExtensionList.h"
#include "AppearanceTools.h"
#include <CommCtrl.h>
#include <commdlg.h>
#include <ShlObj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <Psapi.h>
#include <cstdlib>
#include <ctime>
#include <algorithm>
#include <stdexcept>
#include <utility>

// Debug log defined in dllmain.cpp (same DLL) — gated by the DebugLogging
// config flag (bootstrapped from config.json before the App loads it).
void DllLog(const wchar_t* format, ...);

// Timer ID for retrying Shell_NotifyIconW(NIM_ADD) when the shell isn't ready at startup.
static const UINT_PTR TRAY_RETRY_TIMER = 1;

// Timer for deferred catch-all adoption of new desktop files. Periodic: keeps
// firing while Explorer's inline rename edit box is open, killed once the
// pending files have been adopted.
static const UINT_PTR ADOPTION_TIMER = 2;

// While active: watch for conflicting software being started in this Explorer
// (see Conflicts.h). A module-handle lookup per tick, nothing more.
static const UINT_PTR CONFLICT_POLL_TIMER = 4;

// Settling time after WM_DISPLAYCHANGE before corrals are repositioned
static const UINT_PTR DISPLAY_CHANGE_TIMER = 6;
// The accent colour is read a moment after Windows reports a change: one
// change comes as two messages, and the registry value may trail them
static const UINT_PTR ACCENT_CHANGE_TIMER = 8;
static const UINT ACCENT_CHANGE_SETTLE_MS = 300;
static const UINT DISPLAY_CHANGE_SETTLE_MS = 1500;

// Coalesces a burst of SaveConfig calls into one write of config.json
static const UINT_PTR CONFIG_WRITE_TIMER = 7;
static const UINT CONFIG_WRITE_DELAY_MS = 500;

// The next queued tray notice goes up when the shell reports the balloon on
// screen gone, or after this long if it never does
static const UINT_PTR NOTICE_TIMER = 9;
static const UINT NOTICE_FALLBACK_MS = 30000;

// One retry of a failed automatic update check
static const UINT_PTR UPDATE_RETRY_TIMER = 5;
static const UINT UPDATE_RETRY_MS = 5 * 60 * 1000;
// Hourly look at whether the automatic update check is due again (once a day):
// Explorer, and with it DexCorral, can run for weeks across sleep and resume
static const UINT_PTR UPDATE_DAILY_TIMER = 10;
static const UINT UPDATE_DAILY_POLL_MS = 60 * 60 * 1000;
static const UINT CONFLICT_POLL_MS = 15000;
static const UINT ADOPTION_POLL_MS = 800;

// Fires when the next transient hidden identity expires, so the hook's hidden
// list is refreshed then instead of whenever the next unrelated update happens.
static const UINT_PTR TRANSIENT_HIDDEN_TIMER = 3;

// Posted by the mouse hook on a desktop double-click; handled on the app
// thread (hit-testing the desktop ListView is too slow for a WH_MOUSE_LL
// callback). lParam carries the click point as POINTS.
static const UINT WM_QUICKHIDE_DBLCLK = WM_APP + 102;

// Posted by the async update checker when a GitHub Releases query finishes.
// lParam = UpdateCheckResult* (the handler takes ownership and deletes it).
static const UINT WM_UPDATE_CHECK_DONE = WM_APP + 103;

// DesktopMonitor's FileRenamed/FileDeleted callbacks fire on its own background
// ReadDirectoryChangesW threads (see MonitorThread in DesktopMonitor.cpp) — unlike
// FileAdded (deferred through the locked pendingAdoptions queue), these two still need
// to run promptly, not wait out ADOPTION_POLL_MS. Post them here instead of mutating
// corrals/tab.Files directly from that thread: corrals, icons, and Files vectors are
// only ever safe to touch from the thread that owns messageWindow's message loop.
// lParam owns a heap-allocated payload that the handler in MessageWindowProc must free.
static const UINT WM_DESKTOP_FILE_RENAMED = WM_APP + 104;
static const UINT WM_DESKTOP_FILE_DELETED = WM_APP + 105;

// DexCorralShellExt::InvokeCommand (ShellExtension.cpp) runs on EXPLORER'S OWN UI
// thread — Explorer calls IContextMenu::InvokeCommand directly when the user picks
// "Create New Corral"/"New Virtual Corral..." from the desktop's native right-click menu.
// It must not call CreateCorralAt/CreateVirtualCorralAt itself: those read/mutate
// App::corrals (and create a new window), which belong to this thread. The click
// point rides along as (wParam, lParam) so the corral appears where the user asked.
// WM_CREATE_CORRAL_AT / WM_CREATE_VIRTUAL_CORRAL_AT are defined in AppMessages.h.

// Posted by WinEventProc (the system-wide EVENT_SYSTEM_FOREGROUND hook) to re-pin
// every corral to the bottom of the z-order. The hook callback must NOT do this
// work itself: an out-of-context WinEvent callback is delivered like a sent message,
// so it can arrive while this thread is blocked inside a cross-thread SendMessage
// (e.g. DesktopIcons::PositionIconsByPath waiting on Explorer's UI thread). Calling
// SetWindowPos on corrals from there re-enters USER32 on windows owned by Progman —
// which belongs to Explorer's UI thread — and deadlocks both threads, hanging Explorer.
// s_RepinPending coalesces bursts of foreground changes into a single repin.
static const UINT WM_REPIN_CORRALS = WM_APP + 108;

// Posted to self at the start that enters crash-guard standby: show the
// explanation once the message loop is running, not from inside Initialize.
static const UINT WM_STANDBY_DIALOG = WM_APP + 109;
static volatile LONG s_RepinPending = 0;

// Id of the one global hotkey the message window registers (quick-hide toggle)
static const int QUICK_HIDE_HOTKEY_ID = 1;
static const int STYLE_BRUSH_HOTKEY_ID = 2; // Esc, only while the Style Brush is on

// Stop event — signaled by DLL_PROCESS_DETACH to tell the App message loop to quit
static HANDLE g_AppStopEvent = nullptr;

// Safe-mode tray notice — armed when the hook refused to install (safe mode)
// and shown as soon as the tray icon is actually visible (the icon may only
// get added after retries during early Explorer startup).
static bool s_SafeModeNoticePending = false;

static bool ShowSafeModeNoticeIfPending(TrayIcon *tray)
{
    if (!s_SafeModeNoticePending || !tray || !tray->IsVisible())
        return false;
    const bool conflict = (GetCorralHookStandbyReason() == HookStandbyReason::Conflict);
    if (tray->ShowBalloon(Tr(Str::SafeMode_Title), Tr(conflict ? Str::Conflict_StandbyBalloon : Str::SafeMode_Body),
                         NIIF_WARNING))
    {
        s_SafeModeNoticePending = false;
        DllLog(L"App: safe mode tray notice shown");
        return true;
    }
    return false;
}

// Unreadable-config tray notice — armed by LoadConfig when config.json could not
// be parsed, and shown the same way: once the tray icon is actually visible.
static ConfigLoadStatus s_ConfigNoticePending = ConfigLoadStatus::Ok;

static bool ShowConfigNoticeIfPending(TrayIcon *tray)
{
    if (s_ConfigNoticePending == ConfigLoadStatus::Ok || !tray || !tray->IsVisible())
        return false;
    bool restored = (s_ConfigNoticePending == ConfigLoadStatus::RestoredFromBackup);
    bool notKept = (s_ConfigNoticePending == ConfigLoadStatus::NotKept);
    if (tray->ShowBalloon(Tr(notKept ? Str::Config_NotKeptTitle : restored ? Str::Config_RestoredTitle : Str::Config_ResetTitle),
                          Tr(notKept ? Str::Config_NotKeptBody : restored ? Str::Config_RestoredBody : Str::Config_ResetBody),
                          restored ? NIIF_INFO : NIIF_WARNING))
    {
        s_ConfigNoticePending = ConfigLoadStatus::Ok;
        DllLog(L"App: unreadable-config tray notice shown (restored=%d, notKept=%d)", restored ? 1 : 0, notKept ? 1 : 0);
        return true;
    }
    return false;
}

// Every other balloon, oldest first: one on screen replaces the one before,
// so all of them wait their turn here
struct TrayNotice
{
    std::wstring title, text;
    DWORD icon;
    std::wstring clickUrl;
};
static std::vector<TrayNotice> s_Notices;
static bool s_NoticeOnScreen = false;

// Shows the next waiting notice once the tray icon is visible. One at a time:
// a balloon replaces the one on screen, so the next waits until the shell
// reports it gone (NIN_BALLOONTIMEOUT and the like) or NOTICE_TIMER fires.
static void ShowNextNotice(TrayIcon *tray, HWND hwnd)
{
    if (s_NoticeOnScreen || !tray || !tray->IsVisible())
        return;
    bool shown = ShowSafeModeNoticeIfPending(tray) || ShowConfigNoticeIfPending(tray);
    if (!shown && !s_Notices.empty() &&
        tray->ShowBalloon(s_Notices.front().title, s_Notices.front().text, s_Notices.front().icon,
                          s_Notices.front().clickUrl))
    {
        s_Notices.erase(s_Notices.begin());
        shown = true;
    }
    if (shown)
    {
        s_NoticeOnScreen = true;
        SetTimer(hwnd, NOTICE_TIMER, NOTICE_FALLBACK_MS, nullptr);
    }
}

static void NoticeGone(TrayIcon *tray, HWND hwnd)
{
    KillTimer(hwnd, NOTICE_TIMER);
    s_NoticeOnScreen = false;
    ShowNextNotice(tray, hwnd);
}

static void QueueNotice(TrayIcon *tray, HWND hwnd, Str title, const std::wstring &text, DWORD icon,
                        const std::wstring &clickUrl = std::wstring())
{
    s_Notices.push_back({Tr(title), text, icon, clickUrl});
    ShowNextNotice(tray, hwnd);
}

// Entry point called from the DLL worker thread
extern "C" int RunApp(HANDLE hStopEvent)
{
    g_AppStopEvent = hStopEvent;
    try {
        App app;
        return app.Run();
    } catch (const std::exception& e) {
        DllLog(L"RunApp: EXCEPTION — %S", e.what());
        return -1;
    } catch (...) {
        DllLog(L"RunApp: UNKNOWN EXCEPTION");
        return -1;
    }
}

App *App::instance = nullptr;

static const wchar_t *MESSAGE_WINDOW_CLASS = L"DexCorralMessageWindow";
App::App() : messageWindow(nullptr)
{
    instance = this;
}

App::~App()
{
    Shutdown();
    instance = nullptr;
}

void App::Initialize()
{
    DllLog(L"App::Initialize: starting");
    RefreshAccentColor();

    // Register message window class
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = MessageWindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = MESSAGE_WINDOW_CLASS;
    RegisterClassExW(&wc);

    // Create the hidden message window. A top-level window that is never shown,
    // not a message-only one (HWND_MESSAGE): message-only windows are left out
    // of broadcasts, so WM_DISPLAYCHANGE, "TaskbarCreated" and WM_QUERYENDSESSION,
    // all handled below, never arrived.
    messageWindow = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        MESSAGE_WINDOW_CLASS,
        L"DexCorral Message Window",
        WS_POPUP,
        0, 0, 0, 0,
        nullptr, nullptr,
        GetModuleHandleW(nullptr), this);

    // Register with HookBridge so the hook can post notifications here
    HookBridge::SetAppMessageWindow(messageWindow);

    // Register for Explorer restart so we can re-add the tray icon
    wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    // Register for shell image-list changes (e.g. Recycle Bin full→empty)
    SHChangeNotifyEntry shcnentry = {};
    shcnentry.pidl = nullptr; // all items
    shcnentry.fRecursive = TRUE;
    shellNotifyId = SHChangeNotifyRegister(
        messageWindow,
        SHCNRF_ShellLevel | SHCNRF_NewDelivery,
        SHCNE_UPDATEIMAGE,
        WM_SHELL_IMAGE_CHANGED,
        1, &shcnentry);

    // Load configuration
    LoadConfig();
    DialogSkin::forceTheme = DialogSkin::ThemeOverride(config.Theme);

    // Select UI language before any user-visible string is built:
    // config.json "Language" wins; else the installer's choice; else English.
    std::wstring lang = CorralWindow::Utf8ToWide(config.Language);
    if (lang.empty())
        lang = GetInstallerLanguage();
    SetLanguage(lang);

    HookBridge::SetDebugLogging(config.DebugLogging);
    DllLog(L"App::Initialize: config loaded — %zu corrals, DebugLogging=%d",
           config.Corrals.size(), config.DebugLogging ? 1 : 0);

    // Create monitor manager (before corrals)
    monitorManager = std::make_unique<MonitorManager>();

    // Create tray icon. HookBridge::GetDllModule() is this DLL's own module handle —
    // GetModuleHandleW(nullptr) would resolve to explorer.exe here since this code runs
    // injected into Explorer's process. Loaded at the small-icon size the tray
    // shows: LoadIconW gives the 32 px one, which the shell scales down blurry.
    // Not LR_SHARED, whose cache hands back whichever size was loaded first;
    // the icon lives as long as the tray icon, for the whole session.
    HICON icon = (HICON)LoadImageW(HookBridge::GetDllModule(), MAKEINTRESOURCE(IDI_APPICON), IMAGE_ICON,
                                   GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    if (!icon)
        icon = LoadIconW(nullptr, IDI_APPLICATION);
    // Standby was decided by the hook before this thread started
    standbyReason = GetCorralHookStandbyReason();
    trayIcon = std::make_unique<TrayIcon>(messageWindow, icon, TrayTooltip());
    if (!trayIcon->IsVisible()) {
        // Shell notification area not ready yet (we're loaded very early in Explorer startup).
        // Start a retry timer; WM_TASKBARCREATED will also retry when Explorer is fully up.
        DllLog(L"App::Initialize: tray NIM_ADD pending — starting retry timer");
        SetTimer(messageWindow, TRAY_RETRY_TIMER, 500, nullptr);
    } else {
        DllLog(L"App::Initialize: tray icon added successfully");
    }

    // Standby after repeated Explorer deaths: tell the user why there are no
    // corrals and how to get them back
    if (standbyReason == HookStandbyReason::Conflict) {
        DllLog(L"App::Initialize: STANDBY (conflict with %s) — no hook, no corrals, desktop icons stay visible",
               GetCorralHookConflictProduct());
        DWORD noticed = 0;
        DWORD size = sizeof(noticed);
        RegGetValueW(HKEY_CURRENT_USER, CONFLICT_REGKEY, CONFLICT_REGVAL_NOTICED, RRF_RT_REG_DWORD,
                     nullptr, &noticed, &size);
        if (!noticed) {
            // First start with the conflict: explain it properly, once
            PostMessageW(messageWindow, WM_STANDBY_DIALOG, 0, 0);
            noticed = 1;
            RegSetKeyValueW(HKEY_CURRENT_USER, CONFLICT_REGKEY, CONFLICT_REGVAL_NOTICED, REG_DWORD,
                            &noticed, sizeof(noticed));
        } else {
            s_SafeModeNoticePending = true;
        }
    }

    if (standbyReason == HookStandbyReason::CrashGuard) {
        DllLog(L"App::Initialize: STANDBY (crash guard) — no hook, no corrals, desktop icons stay visible");
        if (WasCorralHookStandbyEnteredNow()) {
            // The moment it happens deserves more than a balloon that is gone in seconds
            PostMessageW(messageWindow, WM_STANDBY_DIALOG, 0, 0);
        } else {
            // Carried over from an earlier start: a reminder is enough
            s_SafeModeNoticePending = true;
        }
    }

    // The reminder above, and config.json was unreadable: say so rather than
    // leaving the user to wonder where their corrals went
    ShowNextNotice(trayIcon.get(), messageWindow);

    SetTimer(messageWindow, UPDATE_DAILY_TIMER, UPDATE_DAILY_POLL_MS, nullptr);
    if (standbyReason != HookStandbyReason::None)
    {
        // Nothing that shows a corral, hides an icon or touches the desktop
        // runs in standby. The tray icon, the config and the update check do.
        StartUpdateCheck(false);
        DllLog(L"App::Initialize: done (standby, reason %d)", (int)standbyReason);
        return;
    }

    ActivateDesktop();

    // Opt-in update check (no-op unless CheckForUpdates is enabled and the 24h
    // throttle has elapsed). Async — never blocks startup.
    StartUpdateCheck(false);

    DllLog(L"App::Initialize: done");
}

const wchar_t *App::TrayTooltip() const
{
    return Tr(standbyReason != HookStandbyReason::None || config.Paused ? Str::Tray_TooltipPaused : Str::Tray_Tooltip);
}

static void AppendInactiveTabIcons(const CorralWindow &corral, std::vector<IconPositionRequest> &out);

void App::SetPaused(bool pause)
{
    if (!desktopActive || config.Paused == pause)
        return;

    // Quick-hide hid the desktop's own icons; give them back before standing down
    if (pause && quickHideActive)
        ToggleQuickHide();

    EndStyleBrush();
    config.Paused = pause;
    HookBridge::SetUserPaused(pause);
    DllLog(L"App::SetPaused: %s", pause ? L"paused" : L"resumed");

    if (pause)
    {
        ClearMoveUndo(); // The icons are about to be laid out as a plain desktop

        // The icons of the tabs not showing are all parked on their Corral's
        // centre: move them out beside it onto free cells, the way icons make
        // room for a new Corral. Un-pause parks them again.
        CacheDesktopIconPositions(); // The free icons, which they must not land on
        // Active-tab icons scrolled out of view sit just outside their Corral,
        // where the pushed icons would land: obstacles, but not icons to push
        // (a virtual tab's files are no desktop icons)
        HWND hListView = DesktopIcons::GetDesktopListView();
        for (auto &corral : corrals)
        {
            RECT r;
            if (!hListView || corral->GetActiveTab().IsVirtual || !GetWindowRect(corral->GetHWND(), &r))
                continue;
            MapWindowPoints(nullptr, hListView, (POINT *)&r, 2);
            for (const auto &icon : corral->GetIconScreenPositions())
            {
                POINT pt = {icon.pt.x, icon.pt.y};
                if (!PtInRect(&r, pt))
                    pushObstacles.push_back({icon.displayName, icon.parsingName, icon.pt});
            }
        }
        std::vector<IconPositionRequest> parked;
        for (auto &corral : corrals)
            AppendInactiveTabIcons(*corral, parked);
        for (auto &icon : parked)
            cachedDesktopIconPositions.push_back({icon.displayName, icon.parsingName, icon.pt});
        PushDesktopIconsFromCorrals();
        pushObstacles.clear();
        InvalidateDesktopIconCache();

        for (auto &corral : corrals)
            corral->Hide();
    }
    else
    {
        // Show() promotes each corral in turn; put back the one that was on top
        CorralWindow *top = topCorral;
        for (auto &corral : corrals)
            corral->Show();
        RepinBand(top);
    }

    if (trayIcon)
        trayIcon->UpdateTooltip(TrayTooltip());
    SaveConfig(); // Also pushes the hidden-icon list: empty while paused
}

void App::ActivateDesktop()
{
    desktopActive = true;
    HookBridge::SetUserPaused(config.Paused); // Before any corral is shown

    // Setup mouse hook
    mouseHook = std::make_unique<MouseHook>();
    mouseHook->SetLeftButtonDownCallback([this](POINT pt)
                                         { OnLeftButtonDown(pt); });
    // Note: Mousewheel events are NOT hooked - they pass through naturally to windows
    mouseHook->Start();

    // Corrals are pinned to the bottom of the z-order via SetWindowPos(HWND_BOTTOM),
    // but that's a one-time placement, not a persistent style — ordinary activation
    // of some other window can leave a corral sitting above other apps again. Listen
    // for foreground changes anywhere on the desktop and re-pin.
    // Include our own process: dismissing a shell dialog can activate its
    // corral owner after InvokeCommand has already returned.
    foregroundHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
                                     nullptr, WinEventProc, 0, 0,
                                     WINEVENT_OUTOFCONTEXT);

    // Optional global quick-hide hotkey, set as QuickHideHotkey in config.json
    // and off without it. A combination that is not valid, or that Windows or
    // another program already holds, is worth a notice: the user typed it into
    // a file and would otherwise just find that nothing happens.
    // Queued: at sign-in the tray icon may not be there yet, and a config
    // notice may be on screen.
    if (!ApplyQuickHideHotkey())
    {
        QueueNotice(trayIcon.get(), messageWindow, Str::Hotkey_FailedTitle,
                    TrFmt(Str::Hotkey_FailedBody, CorralWindow::Utf8ToWide(config.QuickHideHotkey)), NIIF_WARNING);
    }

    // Restore corrals
    RestoreCorrals();
    DllLog(L"App::Initialize: %zu corrals restored", corrals.size());

    // Restore desktop icons state
    // Default to true if not specified (backward compatibility)
    DesktopIcons::SetIconsVisible(config.DesktopIconsVisible);
    iconVisibilityApplied = DesktopIcons::GetDesktopListView() != nullptr;

    if (corrals.empty() && !config.FirstCorralSeeded)
    {
        // First run: a default corral in the centre of the primary
        // monitor's work area (work area, not screen: it must clear the taskbar).
        RECT work;
        if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0))
        {
            work.left = 0;
            work.top = 0;
            work.right = GetSystemMetrics(SM_CXSCREEN);
            work.bottom = GetSystemMetrics(SM_CYSCREEN);
        }
        POINT centerPt = {(work.left + work.right) / 2, (work.top + work.bottom) / 2};

        CorralWindowConfig defaultConfig = MakeDefaultCorralConfig();
        defaultConfig.Tabs.push_back(MakeDefaultTabConfig(CorralWindow::WideToUtf8(Tr(Str::Name_Desktop))));

        SIZE size = DefaultCorralSize(centerPt);
        defaultConfig.Left = (double)(centerPt.x - size.cx / 2);
        defaultConfig.Top = (double)(centerPt.y - size.cy / 2);
        defaultConfig.Width = size.cx;
        defaultConfig.Height = size.cy;

        auto corral = std::make_unique<CorralWindow>(defaultConfig);
        corral->Show();
        corrals.push_back(std::move(corral));
        // A new corral must not sit on the desktop icons beneath it
        CacheDesktopIconPositions();
        PushDesktopIconsFromCorrals();
        InvalidateDesktopIconCache();

        config.FirstCorralSeeded = true;
        SaveConfig();
    }

    // Enforce at most one catch-all corral (catch-all is optional)
    EnsureCatchAllCorral();

    // Start desktop monitoring
    // NOTE: FileRenamed/FileDeleted fire on DesktopMonitor's own background threads —
    // post across to the app thread instead of calling App::OnDesktopFile* directly (see
    // WM_DESKTOP_FILE_RENAMED comment above). FileAdded is safe to call directly: it only
    // pushes into the mutex-guarded pendingAdoptions queue and arms a timer.
    desktopMonitor = std::make_unique<DesktopMonitor>();
    desktopMonitor->SetFileAddedCallback([this](const std::wstring &fileName)
                                         { OnDesktopFileAdded(fileName); });
    desktopMonitor->SetFileRenamedCallback([this](const std::wstring &oldName, const std::wstring &newName)
                                           {
                                               auto *names = new std::pair<std::wstring, std::wstring>(oldName, newName);
                                               PostMessageW(messageWindow, WM_DESKTOP_FILE_RENAMED, 0, (LPARAM)names);
                                           });
    desktopMonitor->SetFileDeletedCallback([this](const std::wstring &fileName)
                                           {
                                               auto *name = new std::wstring(fileName);
                                               PostMessageW(messageWindow, WM_DESKTOP_FILE_DELETED, 0, (LPARAM)name);
                                           });
    desktopMonitor->Start();

    // Hook is in-process (shell extension) — just update hidden icon list
    UpdateHookHiddenIcons();
    PositionHiddenIconsUnderCorrals();
    HookBridge::RefreshDesktop();

    SetTimer(messageWindow, CONFLICT_POLL_TIMER, CONFLICT_POLL_MS, nullptr);
}

void App::ShowStandbyExplanation()
{
    if (standbyReason == HookStandbyReason::Conflict)
    {
        MessageBoxW(nullptr, TrFmt(Str::Conflict_StandbyBody, GetCorralHookConflictProduct()).c_str(),
                    Tr(Str::SafeMode_Title), MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
    }
    else if (standbyReason == HookStandbyReason::CrashGuard)
    {
        MessageBoxW(nullptr, Tr(Str::Standby_CrashDialogBody), Tr(Str::SafeMode_Title),
                    MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
    }
}

void App::ResumeFromStandby()
{
    // Only the crash guard can be resumed by hand; a conflict ends by itself
    if (desktopActive || standbyReason != HookStandbyReason::CrashGuard)
        return;

    if (!ResumeCorralHook())
    {
        // The recorded failures are cleared either way, so the next start is a normal one
        QueueNotice(trayIcon.get(), messageWindow, Str::Resume_FailedTitle, Tr(Str::Resume_FailedBody), NIIF_WARNING);
        return;
    }

    DllLog(L"App::ResumeFromStandby: hook installed, activating the desktop");
    standbyReason = HookStandbyReason::None;
    s_SafeModeNoticePending = false;
    if (trayIcon)
        trayIcon->UpdateTooltip(TrayTooltip());
    ActivateDesktop();
}

void App::Shutdown()
{
    EndStyleBrush();
    if (quickHideHotkeyRegistered)
    {
        UnregisterHotKey(messageWindow, QUICK_HIDE_HOTKEY_ID);
        quickHideHotkeyRegistered = false;
    }

    // Unregister shell change notifications
    if (shellNotifyId)
    {
        SHChangeNotifyDeregister(shellNotifyId);
        shellNotifyId = 0;
    }

    if (foregroundHook)
    {
        UnhookWinEvent(foregroundHook);
        foregroundHook = nullptr;
    }

    // Stop desktop monitor first
    if (desktopMonitor)
    {
        desktopMonitor->Stop();
    }

    // Save config before exit
    SaveConfig();
    FlushConfigWrite();

    // Clear hidden icons so hook stops hiding them
    HookBridge::ClearHiddenIcons();
    HookBridge::RefreshDesktop();

    // IMPORTANT: Show desktop icons before exit so user isn't stuck
    DesktopIcons::SetIconsVisible(true);

    // Clean up corrals
    topCorral = nullptr;
    hoverExpandedCorral = nullptr;
    corrals.clear();

    // Stop mouse hook
    if (mouseHook)
    {
        mouseHook->Stop();
    }
}

void App::LoadConfig()
{
    ConfigLoadStatus status = ConfigLoadStatus::Ok;
    config = Config::Load(&status);
    if (status != ConfigLoadStatus::Ok && status != ConfigLoadStatus::Missing)
    {
        DllLog(L"App::LoadConfig: config.json unreadable (%s)",
               status == ConfigLoadStatus::RestoredFromBackup ? L"restored from config.bak"
               : status == ConfigLoadStatus::Reset            ? L"no usable backup, defaults"
                                                              : L"no copy kept, saves held");
        s_ConfigNoticePending = status;
    }
}

void App::SaveConfig()
{
    // Standby: there are no corral windows, so syncing from them would write an
    // empty layout over the user's. Persist the settings that can still change
    // (language, update check) and leave the corrals exactly as loaded.
    if (!desktopActive)
    {
        ScheduleConfigWrite();
        return;
    }
    if (restoringCorrals)
    {
        saveAfterRestore = true;
        return;
    }

    // Update desktop icons state. Quick-hide is a transient state — persist
    // the visibility the user will get back when quick-hide ends.
    if (iconVisibilityApplied)
        config.DesktopIconsVisible = quickHideActive ? desktopIconsVisibleBeforeQuickHide
                                                     : DesktopIcons::AreIconsVisible();

    // Sync all corral configs from their current window states
    config.Corrals.clear();
    for (auto &corral : corrals)
    {
        corral->SyncConfigFromWindow();
        config.Corrals.push_back(corral->GetConfig());
    }
    ScheduleConfigWrite();

    // Update hook hidden icons (hook is always active in shell extension mode)
    UpdateHookHiddenIcons();
    PositionHiddenIconsUnderCorrals();
    HookBridge::RefreshDesktop();
}

void App::ScheduleConfigWrite()
{
    // The hidden-icon sync in SaveConfig stays immediate; only the file write
    // waits, so a column drag or a run of tab switches costs one write.
    configWritePending = true;
    if (!messageWindow || !SetTimer(messageWindow, CONFIG_WRITE_TIMER, CONFIG_WRITE_DELAY_MS, nullptr))
        FlushConfigWrite();
}

void App::FlushConfigWrite()
{
    if (!configWritePending)
        return;
    configWritePending = false;
    if (messageWindow)
        KillTimer(messageWindow, CONFIG_WRITE_TIMER);
    if (!Config::Save(config))
    {
        DllLog(L"App: config.json could not be written (error %lu); the change is not saved", GetLastError());
        if (Config::SavesHeld())
            return; // The NotKept notice already said so
        // Once a session: every later change fails the same way
        static bool told = false;
        if (!told)
        {
            told = true;
            QueueNotice(trayIcon.get(), messageWindow, Str::Save_FailedTitle, Tr(Str::Save_FailedBody), NIIF_WARNING);
        }
    }
}

void App::RestoreCorrals()
{
    restoringCorrals = true; // Showing a Corral can ask for a save (a file of it is gone)
    for (auto &corralConfig : config.Corrals)
    {
        // Skip corrals with invalid dimensions (corrupted config)
        if (corralConfig.Width < 50 || corralConfig.Height < 50)
        {
            corralConfig.Width = 300;
            corralConfig.Height = 200;
        }
        // Off every connected monitor (its monitor is gone, or a corrupt value
        // like a minimized window's -32000): the middle of the primary work
        // area. Negative coordinates alone are fine, a monitor can sit left of
        // or above the primary. A stored layout below still wins.
        RECT rc = {(LONG)corralConfig.Left, (LONG)corralConfig.Top,
                   (LONG)(corralConfig.Left + corralConfig.Width), (LONG)(corralConfig.Top + corralConfig.Height)};
        if (!MonitorFromRect(&rc, MONITOR_DEFAULTTONULL))
        {
            RECT work = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
            if (const MonitorInfo *primary = monitorManager ? monitorManager->GetPrimaryMonitor() : nullptr)
                work = primary->workArea;
            corralConfig.Left = (work.left + work.right - corralConfig.Width) / 2;
            corralConfig.Top = (work.top + work.bottom - corralConfig.Height) / 2;
        }

        // A config from 1.1.x: per-monitor positions become layouts. They
        // carry no DPI; for a monitor that is connected it is the current one.
        if (monitorManager)
        {
            Config::MigrateLayouts(corralConfig, monitorManager->GetTopologyKey());
            for (auto &layout : corralConfig.Layouts)
            {
                const MonitorInfo *mon = monitorManager->FindMonitor(layout.second.MonitorId);
                if (mon && layout.second.Dpi <= 0)
                    layout.second.Dpi = (int)DpiForPoint({mon->bounds.left, mon->bounds.top});
            }
        }

        corrals.push_back(std::make_unique<CorralWindow>(corralConfig));
    }

    // The arrangement saved for the monitors connected now, as after a display
    // change, before any Corral is seen at its last pixel position
    UpdateCorralPositions();
    for (auto &corral : corrals)
        corral->Show();
    restoringCorrals = false;
    if (saveAfterRestore)
    {
        saveAfterRestore = false;
        SaveConfig();
    }
}

void App::RemoveCorral(CorralWindowConfig *configToRemove)
{
    for (auto it = corrals.begin(); it != corrals.end(); ++it)
    {
        if (&(*it)->GetConfig() == configToRemove)
        {
            ForgetCorral(it->get());
            corrals.erase(it);
            break;
        }
    }
    SaveConfig();
}

void App::RepinBand(CorralWindow *newTop)
{
    if (newTop)
        topCorral = newTop;

    // Corrals stay collectively below ordinary windows; this only fixes their
    // order *within* that band. SetWindowPos(HWND_BOTTOM) sinks a window below
    // everything, so sending them bottom-ward in top-to-bottom order leaves the
    // first one processed on top.
    auto sink = [](CorralWindow *c)
    {
        // A Corral with a dialog of its own open (Windows disables the owner of
        // a modal one) stays put: sinking it would pull the dialog down with it,
        // behind every window, and take its place in front away. It cannot rise
        // meanwhile (blockRaise), and it is pinned again once the dialog closes
        if (c && c->GetHWND() && IsWindowEnabled(c->GetHWND()))
            SetWindowPos(c->GetHWND(), HWND_BOTTOM, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    };

    if (topCorral)
        sink(topCorral);

    // The rest newest-first, so a corral created earlier never buries a newer one.
    for (auto it = corrals.rbegin(); it != corrals.rend(); ++it)
    {
        if (it->get() != topCorral)
            sink(it->get());
    }
}

void App::ForgetCorral(CorralWindow *corral)
{
    if (brushHover == corral)
        brushHover = nullptr;
    if (brushSource == corral)
        EndStyleBrush();
    if (topCorral == corral)
        topCorral = nullptr;
    if (hoverExpandedCorral == corral)
        hoverExpandedCorral = nullptr;
    auto &saved = lookUndo.corrals;
    saved.erase(std::remove_if(saved.begin(), saved.end(), [corral](const auto &s) { return s.first == corral; }),
                saved.end());
    lookPreview.erase(std::remove_if(lookPreview.begin(), lookPreview.end(),
                                     [corral](const auto &s) { return s.first == corral; }),
                      lookPreview.end());

    // Its undo steps go with it. The other steps stay valid: an icon is only
    // ever put back if it still lies where its own step left it.
    if (pendingMoveUndo.corral == corral)
        pendingMoveUndo = {};
    moveUndoStack.erase(std::remove_if(moveUndoStack.begin(), moveUndoStack.end(),
                                       [corral](const MoveUndoRecord &r) { return r.corral == corral; }),
                        moveUndoStack.end());
}

bool App::RefreshAccentColor()
{
    DWORD abgr = 0, size = sizeof(abgr);
    unsigned rgb = AccentColor::FALLBACK_RGB;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"AccentColor",
                     RRF_RT_REG_DWORD, nullptr, &abgr, &size) == ERROR_SUCCESS)
        rgb = AccentColor::RgbFromRegistry(abgr);

    const bool changed = rgb != accentRgb;
    accentRgb = rgb;
    return changed;
}

void App::ClearMoveUndo()
{
    pendingMoveUndo = {};
    moveUndoStack.clear();
}

void App::BeginMoveUndo(CorralWindow *corral)
{
    if (!corral)
        return;
    if (!desktopIconCacheValid)
        CacheDesktopIconPositions();

    const CorralWindow::Placement place = corral->GetPlacement();
    pendingMoveUndo = {corral, place.left, place.top, place.width, place.height, cachedDesktopIconPositions, {}};
}

unsigned App::CommitMoveUndo(CorralWindow *corral, bool moved)
{
    MoveUndoRecord record = std::move(pendingMoveUndo);
    pendingMoveUndo = {};

    // A click that never became a move leaves the earlier steps as they are
    if (!moved || !corral || record.corral != corral)
        return 0;

    // Read the positions back instead of trusting the ones the push asked
    // for: Explorer may have snapped an icon to its own grid
    CacheDesktopIconPositions();
    record.iconsAfter = cachedDesktopIconPositions;
    const unsigned serial = record.serial = ++moveUndoSerial; // From 1: 0 means no step
    UndoMove::PushCapped(moveUndoStack, std::move(record), MOVE_UNDO_DEPTH);
    return serial;
}

bool App::UndoLastMove(CorralWindow *only, unsigned serial)
{
    if (moveUndoStack.empty() || (only && moveUndoStack.back().corral != only) ||
        (serial && moveUndoStack.back().serial != serial))
        return false;
    MoveUndoRecord record = std::move(moveUndoStack.back());
    moveUndoStack.pop_back();
    pendingMoveUndo = {};

    // Decide which icons go back before anything moves
    CacheDesktopIconPositions();
    const std::vector<IconPositionRequest> requests =
        UndoMove::IconsToRestore(record.iconsBefore, record.iconsAfter, cachedDesktopIconPositions);
    DllLog(L"App::UndoLastMove: corral back to %d,%d %dx%d, %zu icons return, %zu steps left",
           record.left, record.top, record.width, record.height, requests.size(), moveUndoStack.size());

    record.corral->MoveTo(record.left, record.top, record.width, record.height);
    record.corral->SyncConfigFromWindow(true); // Counts as placed by the user

    if (!requests.empty())
        DesktopIcons::PositionIconsByPath(requests);

    // As at the end of a drag: an icon that has taken an old place since must
    // not be left under the Corral
    CacheDesktopIconPositions();
    PushDesktopIconsFromCorrals();
    InvalidateDesktopIconCache();
    PositionHiddenIconsUnderCorrals();
    SaveConfig();
    return true;
}

bool App::BeginHoverExpand(CorralWindow *corral)
{
    if (!corral)
        return false;
    // Suppress outright rather than queueing: a sliver of a neighbour peeking
    // out beside the expanded corral must stay inert. (ForgetCorral clears the
    // owner when its window goes away, so a stale pointer can't wedge this.)
    if (hoverExpandedCorral && hoverExpandedCorral != corral)
        return false;
    hoverExpandedCorral = corral;
    return true;
}

void App::EndHoverExpand(CorralWindow *corral)
{
    if (hoverExpandedCorral == corral)
        hoverExpandedCorral = nullptr;
}

void App::RemoveFilesFromOtherCorrals(const std::vector<std::string> &fileNames, CorralTabConfig *exceptTab)
{
    // All names in one pass: one save and one reload, not one per dropped item
    bool changed = false;
    for (auto &corral : corrals)
    {
        auto &corralConfig = corral->GetConfig();
        for (auto &tab : corralConfig.Tabs)
        {
            if (&tab == exceptTab)
                continue;
            for (const std::string &fileName : fileNames)
            {
                auto it = std::find(tab.Files.begin(), tab.Files.end(), fileName);
                if (it != tab.Files.end())
                {
                    tab.Files.erase(it);
                    changed = true;
                }
            }
        }
    }

    if (changed)
    {
        SaveConfig();
        RefreshAllCorrals();
    }
}

void App::RefreshAllCorrals()
{
    for (auto &corral : corrals)
    {
        corral->LoadFiles();
    }
}

void App::RefreshAllCorralBackgrounds()
{
    for (auto &corral : corrals)
    {
        corral->RecalculateLayout();
    }
}

void App::SetDefaultColorHex(const std::string &colorHex)
{
    config.DefaultColorHex = colorHex;
}

void App::SetDefaultAppearance(const AppearanceSettings &settings)
{
    config.DefaultUseAccentColor = settings.UseAccentColor;
    config.DefaultTitleBarHeight = settings.TitleBarHeight;
    config.DefaultHeaderFontName = settings.HeaderFontName;
    config.DefaultHeaderFontSize = settings.HeaderFontSize;
    config.DefaultHeaderFontColor = settings.HeaderFontColor;
    config.DefaultHeaderFontOpacity = ChromeAlpha::ClampTextOpacity(settings.HeaderFontOpacity);
    config.DefaultHeaderOpacity = ChromeAlpha::ClampHeaderOpacity(settings.HeaderOpacity);
    config.DefaultBorderOpacity = ChromeAlpha::ClampBorderOpacity(settings.BorderOpacity);
    config.DefaultIconOpacity = settings.IconOpacity;
    config.DefaultIconLabelOpacity = ChromeAlpha::ClampTextOpacity(settings.IconLabelOpacity);
    config.DefaultIconTintColor = settings.IconTintColor;
    config.DefaultIconTintStrength = settings.IconTintStrength;
    config.DefaultIconSpacingXPercent = settings.IconSpacingXPercent;
    config.DefaultIconSpacingYPercent = settings.IconSpacingYPercent;
}

/// Writes the parts of `settings` marked in `apply` into one Corral's config
static void ApplyAppearanceFields(CorralWindowConfig &cfg, const AppearanceSettings &settings,
                                  const AppearanceApplyFlags &apply)
{
    if (apply.Color)
    {
        for (auto &tab : cfg.Tabs)
        {
            tab.ColorHex = settings.ColorHex;
            tab.UseAccentColor = settings.UseAccentColor;
        }
    }
    if (apply.TitleBarHeight)
    {
        cfg.TitleBarHeight = settings.TitleBarHeight;
    }
    if (apply.HeaderOpacity)
    {
        cfg.HeaderOpacity = ChromeAlpha::ClampHeaderOpacity(settings.HeaderOpacity);
    }
    if (apply.BorderOpacity)
    {
        cfg.BorderOpacity = ChromeAlpha::ClampBorderOpacity(settings.BorderOpacity);
    }
    if (apply.Font || apply.FontColor || apply.FontOpacity)
    {
        // Font settings are per tab; like the colour, they go to every tab
        for (auto &tab : cfg.Tabs)
        {
            if (apply.Font)
            {
                tab.HeaderFontName = settings.HeaderFontName;
                tab.HeaderFontSize = settings.HeaderFontSize;
            }
            if (apply.FontColor)
                tab.HeaderFontColor = settings.HeaderFontColor;
            if (apply.FontOpacity)
                tab.HeaderFontOpacity = ChromeAlpha::ClampTextOpacity(settings.HeaderFontOpacity);
        }
    }
    if (apply.IconOpacity)
    {
        cfg.IconOpacity = settings.IconOpacity;
    }
    if (apply.IconLabelOpacity)
    {
        cfg.IconLabelOpacity = ChromeAlpha::ClampTextOpacity(settings.IconLabelOpacity);
    }
    if (apply.Tint)
    {
        cfg.IconTintColor = settings.IconTintColor;
        cfg.IconTintStrength = settings.IconTintStrength;
    }
    if (apply.Spacing)
    {
        cfg.IconSpacingXPercent = settings.IconSpacingXPercent;
        cfg.IconSpacingYPercent = settings.IconSpacingYPercent;
    }
}

void App::ApplyAppearanceToAllCorrals(const AppearanceSettings &settings,
                                      const AppearanceApplyFlags &apply)
{
    for (auto &corral : corrals)
    {
        ApplyAppearanceFields(corral->GetConfig(), settings, apply);
        // What is drawn right now follows the hover fade: start the changed parts from the new look
        const auto &cfg = corral->GetConfig();
        if (apply.HeaderOpacity)
            corral->SetCurrentHeaderOpacity(cfg.HeaderOpacity);
        if (apply.BorderOpacity)
            corral->SetCurrentBorderOpacity(cfg.BorderOpacity);
        if (apply.IconOpacity)
            corral->SetCurrentOpacity(cfg.IconOpacity);
        if (apply.Tint)
            corral->SetCurrentTintStrength(cfg.IconTintStrength);

        // Every branch above changes something the layout or the paint depends
        // on, so this is unconditional.
        corral->RecalculateLayout();
    }
}

void App::PreviewLookOnOthers(const CorralWindow *self, const AppearanceSettings *look,
                              const AppearanceApplyFlags &apply)
{
    if (!desktopActive)
        return;
    if (lookPreview.empty())
    {
        if (!look)
            return; // Nothing previewed yet: they already show their own look
        for (auto &corral : corrals)
            if (corral.get() != self)
                lookPreview.emplace_back(corral.get(), corral->GetConfig());
    }
    for (auto &[corral, before] : lookPreview)
    {
        // Always from the look before, so "only what I changed" never piles up
        Presets::CopyLook(corral->GetConfig(), before);
        if (look)
            ApplyAppearanceFields(corral->GetConfig(), *look, apply);
        corral->RefreshLook();
    }
}

void App::EndLookPreview(bool refresh)
{
    for (auto &[corral, before] : lookPreview)
    {
        Presets::CopyLook(corral->GetConfig(), before);
        if (refresh)
            corral->RefreshLook();
    }
    lookPreview.clear();
}

void App::SaveLookUndo(const CorralWindow *self, const CorralWindowConfig *selfBefore)
{
    lookUndo = {};
    for (auto &corral : corrals)
        lookUndo.corrals.emplace_back(corral.get(), (corral.get() == self && selfBefore) ? *selfBefore
                                                                                         : corral->GetConfig());
    lookUndo.defaultLook = GetDefaultAppearance();
    lookUndo.defaultColorHex = config.DefaultColorHex;
    lookUndo.saved = !lookUndo.corrals.empty();
}

void App::UndoLookChange()
{
    if (!lookUndo.saved)
        return;
    for (auto &[corral, before] : lookUndo.corrals)
    {
        // A Corral removed since is forgotten (ForgetCorral); only those still here
        Presets::CopyLook(corral->GetConfig(), before);
        corral->RefreshLook();
    }
    SetDefaultAppearance(lookUndo.defaultLook);
    SetDefaultColorHex(lookUndo.defaultColorHex);
    lookUndo = {};
    SaveConfig();
}

void App::StartStyleBrush(CorralWindow *source)
{
    EndStyleBrush();
    if (!source || !desktopActive || corrals.size() < 2)
        return;
    brushSource = source;
    const CorralWindowConfig &cfg = source->GetConfig();
    brushLook = Presets::LookOf(cfg, cfg.ActiveTabIndex);
    brushUndoSaved = false;
    // A global hot key, as no Corral has the keyboard: it is given back when the brush ends
    brushEscRegistered = RegisterHotKey(messageWindow, STYLE_BRUSH_HOTKEY_ID, MOD_NOREPEAT, VK_ESCAPE) != FALSE;
    const std::string tip =
        brushLook.UseAccentColor ? AccentColor::Background(brushLook.ColorHex, accentRgb) : brushLook.ColorHex;
    unsigned argb = 0xFF0078D4;
    if (tip.size() >= 7 && tip[0] == '#')
        sscanf_s(tip.c_str() + 1, "%x", &argb);
    brushCursor = AppearanceTools::MakeStyleBrushCursor(argb & 0xFFFFFF);
    source->SetStyleBrushMark(true);
    DllLog(L"App: Style Brush on");
}

void App::EndStyleBrush()
{
    if (!brushSource)
        return;
    StyleBrushHover(nullptr); // The Corral under the brush gets its own look back
    if (brushEscRegistered)
        UnregisterHotKey(messageWindow, STYLE_BRUSH_HOTKEY_ID);
    brushEscRegistered = false;
    brushSource->SetStyleBrushMark(false);
    brushSource = nullptr;
    if (brushCursor)
    {
        if (GetCursor() == brushCursor)
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        DestroyCursor(brushCursor);
        brushCursor = nullptr;
    }
    DllLog(L"App: Style Brush off");
}

void App::StyleBrushHover(CorralWindow *over)
{
    if (over == brushHover)
        return;
    if (brushHover)
    {
        Presets::CopyLook(brushHover->GetConfig(), brushHoverBefore);
        brushHover->RefreshLook();
        brushHover = nullptr;
    }
    if (over && brushSource && over != brushSource)
    {
        brushHoverBefore = over->GetConfig();
        brushHover = over;
        over->ApplyLook(brushLook);
    }
}

void App::StyleBrushClick(CorralWindow *target)
{
    if (!brushSource)
        return;
    if (!target || target == brushSource)
    {
        EndStyleBrush();
        return;
    }
    StyleBrushHover(target); // Clicked before the brush moved over it
    if (!brushUndoSaved)
    {
        SaveLookUndo(target, &brushHoverBefore);
        brushUndoSaved = true;
    }
    brushHover = nullptr; // The look stays; the next move over it starts from it
    SaveConfig();
}

void App::ApplyLookToAllCorrals(const AppearanceSettings &look)
{
    if (desktopActive)
    {
        for (auto &corral : corrals)
            corral->ApplyLook(look);
    }
    else
    {
        // Standby: there are no windows, the Corrals exist as loaded
        for (auto &corralConfig : config.Corrals)
            Presets::ApplyLook(corralConfig, look);
    }
    config.DefaultColorHex = look.ColorHex;
    SetDefaultAppearance(look);
}

bool App::DesktopIconsShownSetting() const
{
    return quickHideActive ? desktopIconsVisibleBeforeQuickHide : DesktopIcons::AreIconsVisible();
}

void App::ToggleDesktopIcons()
{
    // Quick-hide hid the icons and puts back the earlier state when it ends,
    // which would undo a toggle now (the menu entries are greyed then)
    if (quickHideActive)
        return;
    bool currentlyVisible = DesktopIcons::AreIconsVisible();
    DesktopIcons::SetIconsVisible(!currentlyVisible);
    SaveConfig();
}

bool App::ApplyQuickHideHotkey()
{
    if (quickHideHotkeyRegistered)
    {
        UnregisterHotKey(messageWindow, QUICK_HIDE_HOTKEY_ID);
        quickHideHotkeyRegistered = false;
    }

    if (config.QuickHideHotkey.empty())
        return true;

    HotkeySpec spec;
    if (!ParseHotkey(config.QuickHideHotkey, spec))
    {
        DllLog(L"App: QuickHideHotkey '%s' is not a valid hotkey",
               CorralWindow::Utf8ToWide(config.QuickHideHotkey).c_str());
        return false;
    }

    // MOD_NOREPEAT: holding the keys down must not flip quick-hide back and forth
    if (!RegisterHotKey(messageWindow, QUICK_HIDE_HOTKEY_ID, spec.modifiers | MOD_NOREPEAT, spec.vk))
    {
        DllLog(L"App: RegisterHotKey failed for '%s' (error %lu)",
               CorralWindow::Utf8ToWide(config.QuickHideHotkey).c_str(), GetLastError());
        return false;
    }

    quickHideHotkeyRegistered = true;
    quickHideHotkeySpec = spec;
    return true;
}

void App::ToggleQuickHide()
{
    if (config.Paused)
        return; // Nothing of DexCorral's is on screen to hide

    quickHideActive = !quickHideActive;

    if (quickHideActive)
    {
        // Remember the native-icon state so the restore puts back exactly
        // what the user had (icons may already be hidden via the tray toggle)
        desktopIconsVisibleBeforeQuickHide = DesktopIcons::AreIconsVisible();
        if (desktopIconsVisibleBeforeQuickHide)
        {
            DesktopIcons::SetIconsVisible(false);
        }
        for (auto &corral : corrals)
        {
            if (!corral->GetConfig().ExcludeFromQuickHide)
            {
                corral->StartQuickHide();
            }
        }
        DllLog(L"App::ToggleQuickHide: hidden (icons were %s)",
               desktopIconsVisibleBeforeQuickHide ? L"visible" : L"hidden");
    }
    else
    {
        if (desktopIconsVisibleBeforeQuickHide)
        {
            DesktopIcons::SetIconsVisible(true);
        }
        for (auto &corral : corrals)
        {
            corral->StartQuickShow(); // No-op for corrals that were not hidden
        }
        DllLog(L"App::ToggleQuickHide: restored");
    }
}

bool App::IsPointOnEmptyDesktop(POINT pt, bool checkIcons)
{
    HWND hwnd = WindowFromPoint(pt);
    if (!hwnd)
        return false;

    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, _countof(cls));

    bool onDesktop = false;
    if (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0)
    {
        // Wallpaper layer — hit directly when the icon ListView is hidden
        onDesktop = true;
    }
    else if (wcscmp(cls, L"SysListView32") == 0 || wcscmp(cls, L"SHELLDLL_DefView") == 0)
    {
        // Must be Explorer's desktop view, not some other app's ListView.
        // (Deliberately not a GetParent walk: GetParent returns the owner for
        // popups, and corral windows are owned by Progman.)
        HWND root = GetAncestor(hwnd, GA_ROOT);
        wchar_t rootCls[64] = {};
        GetClassNameW(root, rootCls, _countof(rootCls));
        onDesktop = (root == GetShellWindow() ||
                     wcscmp(rootCls, L"Progman") == 0 || wcscmp(rootCls, L"WorkerW") == 0);
    }
    if (!onDesktop)
        return false;

    // The hook filters LVM_HITTEST, so corral-owned (parked) icons never count
    return !checkIcons || !DesktopIcons::IsPointOnIcon(pt.x, pt.y);
}

bool App::IsPointOnCorralOrDesktop(POINT pt)
{
    HWND root = GetAncestor(WindowFromPoint(pt), GA_ROOT);
    for (const auto &corral : corrals)
    {
        if (corral->GetHWND() == root)
            return true;
    }
    return IsPointOnEmptyDesktop(pt, false);
}

// Resolve a desktop file name to its full path (user desktop first, then
// public desktop; defaults to the user desktop path if neither exists)
static std::wstring ResolveDesktopFilePath(const std::wstring &fileName)
{
    if (fileName.empty())
        return L""; // never resolve to the desktop folder itself

    wchar_t buf[MAX_PATH];
    std::wstring userPath, pubPath;
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, 0, buf)))
        userPath = std::wstring(buf) + L"\\" + fileName;
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_COMMON_DESKTOPDIRECTORY, NULL, 0, buf)))
        pubPath = std::wstring(buf) + L"\\" + fileName;

    if (!userPath.empty() && GetFileAttributesW(userPath.c_str()) != INVALID_FILE_ATTRIBUTES)
        return userPath;
    if (!pubPath.empty() && GetFileAttributesW(pubPath.c_str()) != INVALID_FILE_ATTRIBUTES)
        return pubPath;
    return userPath.empty() ? fileName : userPath;
}

std::vector<HiddenIconInfo> App::CollectCorralIconIdentities() const
{
    // Collect all icons across all corrals and ALL tabs (not just active tab -
    // inactive tab icons count too). Each entry carries the display name plus
    // the canonical parsing name (full path or ::{CLSID}) so consumers can
    // match items unambiguously even when display names collide.
    std::vector<HiddenIconInfo> result;
    for (const auto &corral : corrals)
    {
        for (const auto &tab : corral->GetConfig().Tabs)
        {
            if (tab.IsVirtual)
                continue; // Virtual tabs don't own desktop icons

            for (const auto &fileUtf8 : tab.Files)
            {
                if (fileUtf8.empty())
                    continue;

                HiddenIconInfo info;

                // Special icon: resolve CLSID to display name; parsing name is ::{CLSID}
                if (CorralWindow::IsSpecialIconEntry(fileUtf8))
                {
                    std::wstring clsid = CorralWindow::GetSpecialIconClsid(fileUtf8);
                    info.displayName = DesktopIcons::GetSpecialIconDisplayName(clsid);
                    info.parsingName = L"::" + clsid;
                    result.push_back(std::move(info));
                    continue;
                }

                info.parsingName = ResolveDesktopFilePath(IconUtils::Utf8ToWide(fileUtf8));

                // Shell display name matches the desktop ListView's item text
                // (respects "Hide extensions for known file types")
                info.displayName = DesktopIcons::GetShellDisplayName(info.parsingName);
                result.push_back(std::move(info));
            }
        }
    }
    return result;
}

// How long a deleted corral file's identity stays hidden. Longer than the
// rename window (the default duration): a deleted item's removal from the
// desktop view has been seen to lag well beyond it on OneDrive-backed desktops.
static const DWORD DELETED_HIDDEN_MS = 60000;

void App::AddTransientHiddenIcon(const std::wstring &displayName, const std::wstring &parsingName,
                                 DWORD durationMs)
{
    if (displayName.empty() && parsingName.empty())
        return;

    std::lock_guard<std::mutex> lock(transientHiddenLock);
    transientHiddenIcons.push_back({{displayName, parsingName}, GetTickCount() + durationMs});
}

void App::HideDeletedDesktopFile(const std::wstring &fileName)
{
    if (fileName.empty())
        return;

    // The file may have lived on the user or the public desktop; it no longer
    // exists, so which one can't be resolved. Cover both.
    for (int csidl : {CSIDL_DESKTOPDIRECTORY, CSIDL_COMMON_DESKTOPDIRECTORY})
    {
        wchar_t buf[MAX_PATH];
        if (FAILED(SHGetFolderPathW(NULL, csidl, NULL, 0, buf)))
            continue;
        std::wstring path = std::wstring(buf) + L"\\" + fileName;
        if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
            continue; // Still there — a real item, not a ghost

        AddTransientHiddenIcon(DesktopIcons::GetShellDisplayName(path), path, DELETED_HIDDEN_MS);

        // Nudge the desktop view to drop its item. Redundant when the shell
        // already noticed; without it a stale item has been seen to linger.
        SHChangeNotify(SHCNE_DELETE, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, path.c_str(), nullptr);
    }
}

void App::UpdateHookHiddenIcons()
{
    // Paused: nothing is hidden. Every push of the list comes through here.
    // Not ClearHiddenIcons: that bumps the version on every call (see UpdateHiddenIcons).
    if (config.Paused)
    {
        if (messageWindow)
            KillTimer(messageWindow, TRANSIENT_HIDDEN_TIMER);
        HookBridge::UpdateHiddenIcons({});
        return;
    }

    auto icons = CollectCorralIconIdentities();

    // Append unexpired transient identities (old names of just-renamed icons,
    // just-deleted files) so a desktop item the shell hasn't updated yet
    // stays hidden
    DWORD nextExpiryMs = 0;
    {
        std::lock_guard<std::mutex> lock(transientHiddenLock);
        DWORD now = GetTickCount();
        transientHiddenIcons.erase(
            std::remove_if(transientHiddenIcons.begin(), transientHiddenIcons.end(),
                           [now](const TransientHiddenIcon &t)
                           {
                               if ((LONG)(t.expiresAtTick - now) <= 0)
                                   return true;
                               // A file exists at that path again: it's a real item
                               // now, not a stale one, and must not stay hidden
                               const std::wstring &p = t.icon.parsingName;
                               return !p.empty() && p.compare(0, 2, L"::") != 0 &&
                                      GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
                           }),
            transientHiddenIcons.end());
        for (const auto &t : transientHiddenIcons)
        {
            icons.push_back(t.icon);
            DWORD remaining = t.expiresAtTick - now;
            if (nextExpiryMs == 0 || remaining < nextExpiryMs)
                nextExpiryMs = remaining;
        }
    }

    // Re-run when the next identity expires so it is released on time
    if (messageWindow)
    {
        if (nextExpiryMs)
            SetTimer(messageWindow, TRANSIENT_HIDDEN_TIMER, nextExpiryMs + 50, nullptr);
        else
            KillTimer(messageWindow, TRANSIENT_HIDDEN_TIMER);
    }

    HookBridge::UpdateHiddenIcons(icons);
}

// Where the icons of a Corral's other tabs are parked: all at its centre
// (they are not rendered), in desktop ListView client coords
static void AppendInactiveTabIcons(const CorralWindow &corral, std::vector<IconPositionRequest> &out)
{
    RECT r;
    if (!GetWindowRect(corral.GetHWND(), &r))
        return;
    HWND hListView = DesktopIcons::GetDesktopListView();
    POINT center = {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    if (hListView)
    {
        ScreenToClient(hListView, &center);
    }

    int activeTabIndex = corral.GetConfig().ActiveTabIndex;
    for (int t = 0; t < (int)corral.GetConfig().Tabs.size(); t++)
    {
        if (t == activeTabIndex)
            continue; // Already handled by GetIconScreenPositions
        const auto &tab = corral.GetConfig().Tabs[t];
        if (tab.IsVirtual)
            continue;
        for (const auto &fileUtf8 : tab.Files)
        {
            IconPositionRequest req;
            if (CorralWindow::IsSpecialIconEntry(fileUtf8))
            {
                std::wstring clsid = CorralWindow::GetSpecialIconClsid(fileUtf8);
                req.displayName = DesktopIcons::GetSpecialIconDisplayName(clsid);
                req.parsingName = L"::" + clsid;
            }
            else
            {
                req.parsingName = ResolveDesktopFilePath(IconUtils::Utf8ToWide(fileUtf8));
                req.displayName = DesktopIcons::GetShellDisplayName(req.parsingName);
            }
            if (!req.displayName.empty() || !req.parsingName.empty())
            {
                req.pt = {center.x, center.y};
                out.push_back(std::move(req));
            }
        }
    }
}

void App::PositionHiddenIconsUnderCorrals()
{
    // Position hidden icons at per-icon screen positions matching their visual
    // location in the corral. Icons visible in the corral viewport get positioned
    // at their actual screen coords (under the corral window). Icons scrolled out
    // of view get positioned just outside the corral edge. If DexCorral crashes,
    // icons reappear near where the corral was.
    if (config.Paused)
        return; // The icons are the user's to arrange while paused

    std::vector<IconPositionRequest> requests;

    for (const auto &corral : corrals)
    {
        // Get per-icon positions from the active tab (already in ListView client coords)
        auto iconPositions = corral->GetIconScreenPositions();
        requests.insert(requests.end(), iconPositions.begin(), iconPositions.end());

        AppendInactiveTabIcons(*corral, requests);
    }

    if (!requests.empty())
    {
        DesktopIcons::PositionIconsByPath(requests);
    }
}

// ============================================================================
// Desktop icon push-out-of-way support
// ============================================================================

void App::CacheDesktopIconPositions()
{
    cachedDesktopIconPositions = DesktopIcons::GetAllIconsWithIdentity();

    // Remove icons that belong to corrals (they're managed, not free).
    // Compare canonically (parsing name) when both sides have one, so a free
    // name-twin of a corral-owned icon is not filtered out by mistake.
    auto corralIcons = CollectCorralIconIdentities();
    auto isCorralOwned = [&corralIcons](const DesktopIconInfo &icon)
    {
        for (const auto &owned : corralIcons)
        {
            if (!icon.parsingName.empty() && !owned.parsingName.empty())
            {
                if (_wcsicmp(owned.parsingName.c_str(), icon.parsingName.c_str()) == 0)
                    return true;
            }
            else if (!icon.displayName.empty() && !owned.displayName.empty() &&
                     _wcsicmp(owned.displayName.c_str(), icon.displayName.c_str()) == 0)
            {
                return true;
            }
        }
        return false;
    };
    cachedDesktopIconPositions.erase(
        std::remove_if(cachedDesktopIconPositions.begin(), cachedDesktopIconPositions.end(), isCorralOwned),
        cachedDesktopIconPositions.end());

    desktopIconCacheValid = true;
}

void App::InvalidateDesktopIconCache()
{
    desktopIconCacheValid = false;
    cachedDesktopIconPositions.clear();
}

std::vector<RECT> App::GetAllCorralRects() const
{
    // Returns corral rects in desktop ListView client coordinates
    // (LVM_GETITEMPOSITION returns client coords, so we need to match)
    HWND hListView = DesktopIcons::GetDesktopListView();
    std::vector<RECT> rects;
    for (const auto &corral : corrals)
    {
        RECT r;
        if (GetWindowRect(corral->GetHWND(), &r))
        {
            if (hListView)
            {
                // Convert screen coords to ListView client coords
                POINT topLeft = {r.left, r.top};
                POINT bottomRight = {r.right, r.bottom};
                ScreenToClient(hListView, &topLeft);
                ScreenToClient(hListView, &bottomRight);
                r.left = topLeft.x;
                r.top = topLeft.y;
                r.right = bottomRight.x;
                r.bottom = bottomRight.y;
            }
            rects.push_back(r);
        }
    }
    return rects;
}

static bool RectsOverlap(const RECT &a, const RECT &b)
{
    return a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
}

/**
 * Pushes desktop icons out of the way if they overlap with corral windows.
 *
 * Algorithm:
 * 1. Cache current desktop icon positions if not already cached
 * 2. For each cached icon that overlaps with a corral:
 *    - Calculate distance from icon center to each edge of the overlapping corral
 *    - Try pushing the icon out from the nearest edge first (shortest distance)
 *    - Search for a free position one grid step away (75px increments)
 *    - Continue stepping outward until a free position is found
 * 3. Update Explorer with new positions for moved icons
 *
 * Uses a 75x75px icon footprint for collision detection (standard desktop icon size).
 * Icons already off-screen (< -1000) are skipped. Icons are pushed to the nearest
 * free grid position rather than to arbitrary coordinates, maintaining alignment.
 */
void App::PushDesktopIconsFromCorrals()
{
    if (!desktopIconCacheValid)
    {
        CacheDesktopIconPositions();
    }

    auto corralRects = GetAllCorralRects();
    if (corralRects.empty())
        return;

    /// Icon bounding box size (approximate desktop icon footprint)
    const int ICON_W = 75;
    const int ICON_H = 75;
    const int STEP = 75; /// Push step size (one grid jump)

    // Get screen bounds in ListView client coordinates
    HWND hListView = DesktopIcons::GetDesktopListView();
    int screenLeft = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int screenTop = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int screenRight = screenLeft + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int screenBottom = screenTop + GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (hListView)
    {
        POINT tl = {screenLeft, screenTop};
        POINT br = {screenRight, screenBottom};
        ScreenToClient(hListView, &tl);
        ScreenToClient(hListView, &br);
        screenLeft = tl.x;
        screenTop = tl.y;
        screenRight = br.x;
        screenBottom = br.y;
    }

    // Helper: check if a position is free (no corral overlap, no icon overlap, on screen)
    auto isPositionFree = [&](int x, int y, const DesktopIconInfo *skip) -> bool
    {
        if (x < screenLeft || y < screenTop ||
            x + ICON_W > screenRight || y + ICON_H > screenBottom)
            return false;
        RECT r = {x, y, x + ICON_W, y + ICON_H};
        for (const auto &cr : corralRects)
        {
            if (RectsOverlap(r, cr))
                return false;
        }
        for (const auto *list : {&cachedDesktopIconPositions, &pushObstacles})
        {
            for (const auto &other : *list)
            {
                if (&other == skip)
                    continue;
                if (other.pt.x < -1000 || other.pt.y < -1000)
                    continue;
                RECT otherRect = {other.pt.x, other.pt.y, other.pt.x + ICON_W, other.pt.y + ICON_H};
                if (RectsOverlap(r, otherRect))
                    return false;
            }
        }
        return true;
    };

    bool anyMoved = false;
    std::vector<IconPositionRequest> toMove;

    for (auto &icon : cachedDesktopIconPositions)
    {
        POINT2D &pos = icon.pt;

        // Skip icons far off-screen (already hidden)
        if (pos.x < -1000 || pos.y < -1000)
            continue;

        RECT iconRect = {pos.x, pos.y, pos.x + ICON_W, pos.y + ICON_H};

        // Find which corral this icon overlaps (if any)
        const RECT *overlappingCorral = nullptr;
        for (const auto &cr : corralRects)
        {
            if (RectsOverlap(iconRect, cr))
            {
                overlappingCorral = &cr;
                break;
            }
        }
        if (!overlappingCorral)
            continue;

        // Find nearest edge of the overlapping corral and push one step past it
        // Calculate distance to each edge from icon center
        int iconCenterX = pos.x + ICON_W / 2;
        int iconCenterY = pos.y + ICON_H / 2;
        int distLeft = iconCenterX - overlappingCorral->left;
        int distRight = overlappingCorral->right - iconCenterX;
        int distTop = iconCenterY - overlappingCorral->top;
        int distBottom = overlappingCorral->bottom - iconCenterY;

        // Try each direction, ordered by shortest distance to edge
        struct PushDir
        {
            int dx;
            int dy;
            int dist;
        };
        PushDir dirs[4] = {
            {-1, 0, distLeft},
            {1, 0, distRight},
            {0, -1, distTop},
            {0, 1, distBottom}};
        // Sort by distance (nearest edge first)
        for (int i = 0; i < 3; i++)
            for (int j = i + 1; j < 4; j++)
                if (dirs[j].dist < dirs[i].dist)
                    std::swap(dirs[i], dirs[j]);

        bool found = false;
        int newX = pos.x, newY = pos.y;

        for (const auto &dir : dirs)
        {
            for (int step = 1; step <= 40; step++)
            {
                int candidateX = pos.x + dir.dx * STEP * step;
                int candidateY = pos.y + dir.dy * STEP * step;

                if (isPositionFree(candidateX, candidateY, &icon))
                {
                    newX = candidateX;
                    newY = candidateY;
                    found = true;
                    break;
                }
            }
            if (found)
                break;
        }

        if (newX != pos.x || newY != pos.y)
        {
            // The snapshot carries each icon's identity, so the move targets
            // exactly this icon even if another shares its display name
            toMove.push_back({icon.displayName, icon.parsingName, {newX, newY}});
            // Update cache so subsequent icons see the new position
            pos.x = newX;
            pos.y = newY;
            anyMoved = true;
        }
    }

    // Apply all moves
    DesktopIcons::PositionIconsByPath(toMove);
    if (anyMoved)
    {
        HookBridge::RefreshDesktop();
    }
}

void App::OnLeftButtonDown(POINT pt)
{
    // Runs inside the WH_MOUSE_LL callback, on the mouse hook's own thread —
    // keep it cheap, and touch nothing but lastClickTick/lastClickPt/lastClickRoot
    // (used only here) and messageWindow (set before the hook starts). Pair consecutive
    // clicks into a double-click here; the expensive empty-desktop validation
    // happens on the app thread (WM_QUICKHIDE_DBLCLK handler).
    DWORD now = GetTickCount();
    // Both clicks must hit the same top-level window. A double-click on the
    // close button of a window above the desktop is not one on the desktop,
    // although its second click lands there.
    HWND root = GetAncestor(WindowFromPoint(pt), GA_ROOT);
    bool isDoubleClick =
        lastClickTick != 0 &&
        root == lastClickRoot &&
        (now - lastClickTick) <= GetDoubleClickTime() &&
        abs(pt.x - lastClickPt.x) <= GetSystemMetrics(SM_CXDOUBLECLK) &&
        abs(pt.y - lastClickPt.y) <= GetSystemMetrics(SM_CYDOUBLECLK);

    if (isDoubleClick)
    {
        lastClickTick = 0; // A triple-click must not toggle twice
        POINTS pts = {(SHORT)pt.x, (SHORT)pt.y};
        PostMessageW(messageWindow, WM_QUICKHIDE_DBLCLK, 0, MAKELPARAM(pts.x, pts.y));
    }
    else
    {
        lastClickTick = now;
        lastClickPt = pt;
        lastClickRoot = root;
    }
}

void CALLBACK App::WinEventProc(HWINEVENTHOOK hook, DWORD event, HWND hwnd,
                                LONG idObject, LONG idChild, DWORD idEventThread, DWORD idEventTime)
{
    if (event != EVENT_SYSTEM_FOREGROUND || idObject != OBJID_WINDOW || idChild != CHILDID_SELF || !hwnd)
        return;

    App *app = App::instance;
    if (!app || !app->messageWindow)
        return;

    // Post, never act: see WM_REPIN_CORRALS. Doing SetWindowPos here would run
    // inside the callback's (possibly re-entrant, possibly SendMessage-blocked)
    // context and can wedge Explorer.
    if (InterlockedCompareExchange(&s_RepinPending, 1, 0) == 0)
    {
        if (!PostMessageW(app->messageWindow, WM_REPIN_CORRALS, 0, 0))
            InterlockedExchange(&s_RepinPending, 0);
    }
}

void App::ShowTrayMenu()
{
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 3, Tr(Str::Menu_About));
    AppendMenuW(menu, MF_STRING, 12, Tr(Str::Menu_UserManual));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    if (!desktopActive)
    {
        // Standby: say why, offer the way out where there is one, and leave out
        // everything that needs corrals or the hook
        if (standbyReason == HookStandbyReason::CrashGuard)
        {
            AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, Tr(Str::Standby_CrashStatus));
            AppendMenuW(menu, MF_STRING, 15, Tr(Str::Menu_WhyPaused));
            AppendMenuW(menu, MF_STRING, 14, Tr(Str::Menu_Resume));
        }
        else if (standbyReason == HookStandbyReason::Conflict)
        {
            // No Resume: this ends by itself once the other program is uninstalled
            AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, Tr(Str::Standby_ConflictStatus));
            AppendMenuW(menu, MF_STRING, 15, Tr(Str::Menu_WhyPaused));
        }
    }
    else if (config.Paused)
    {
        AppendMenuW(menu, MF_STRING | MF_CHECKED, 16, Tr(Str::Menu_Pause));
        // Stays reachable: icons hidden before the pause would otherwise be stuck hidden
        AppendMenuW(menu, MF_STRING | (DesktopIcons::AreIconsVisible() ? MF_CHECKED : MF_UNCHECKED), 2,
                    Tr(Str::Menu_ShowDesktopIcons));
    }
    else
    {
    AppendMenuW(menu, MF_STRING, 16, Tr(Str::Menu_Pause));
    AppendMenuW(menu, MF_STRING, 1, Tr(Str::Menu_CreateNewCorral));
    AppendMenuW(menu, MF_STRING, 5, Tr(Str::Menu_NewVirtualCorral));

    // Icon visibility toggle. Not during quick-hide: it hid the icons and puts
    // back the state shown here when it ends, which a toggle now would undo.
    UINT flags = DesktopIconsShownSetting() ? MF_CHECKED : MF_UNCHECKED;
    if (quickHideActive)
        flags |= MF_GRAYED;
    AppendMenuW(menu, MF_STRING | flags, 2, Tr(Str::Menu_ShowDesktopIcons));

    // Quick-hide toggle (same as double-clicking an empty desktop spot)
    UINT quickHideFlags = quickHideActive ? MF_CHECKED : MF_UNCHECKED;
    // The global hotkey for it, when one is active, goes on the same line the way
    // menus show shortcuts (text after a tab is right-aligned). Only while it is
    // really registered: a menu must not advertise keys that do nothing.
    std::wstring quickHideLabel = Tr(Str::Menu_QuickHideEverything);
    if (quickHideHotkeyRegistered)
    {
        std::wstring keys = FormatHotkey(quickHideHotkeySpec, Tr(Str::Key_Ctrl), Tr(Str::Key_Shift));
        if (!keys.empty())
            quickHideLabel += L"\t" + keys;
    }
    AppendMenuW(menu, MF_STRING | quickHideFlags, 6, quickHideLabel.c_str());
    }

    // Language, the automatic update check, the hotkey, debug logging and the
    // config folder live in the settings window; it works in standby too
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 17, Tr(Str::Menu_Settings));
    AppendMenuW(menu, MF_STRING, 8, Tr(Str::Menu_CheckUpdatesNow));

    POINT pt;
    GetCursorPos(&pt);

    SetForegroundWindow(messageWindow);
    int cmd = ModernMenu::Track(menu, TPM_RIGHTBUTTON, pt.x, pt.y, messageWindow);
    PostMessageW(messageWindow, WM_NULL, 0, 0);

    DestroyMenu(menu);

    switch (cmd)
    {
    case 3:
        ShowAbout();
        break;
    case 1:
    {
        POINT cursorPt;
        GetCursorPos(&cursorPt);
        ShowCreationMenu(cursorPt);
        break;
    }
    case 2:
        ToggleDesktopIcons();
        break;
    case 6:
        ToggleQuickHide();
        break;
    case 5:
    {
        POINT cursorPt;
        GetCursorPos(&cursorPt);
        CreateVirtualCorralAt(cursorPt);
        break;
    }
    case 17:
        ShowSettings();
        break;
    case 8:
        StartUpdateCheck(true);
        break;

    case 14:
        ResumeFromStandby();
        break;
    case 15:
        ShowStandbyExplanation();
        break;
    case 16:
        SetPaused(!config.Paused);
        break;
    case 12:
        // The manual on GitHub, rendered. Opened in the user's browser, on request only.
        ShellExecuteW(nullptr, L"open", L"https://github.com/guHe330/DexCorral/blob/main/docs/USER_MANUAL.md",
                      nullptr, nullptr, SW_SHOWNORMAL);
        break;
    }
}

void App::ApplyLanguage(const std::string &langCode)
{
    if (config.Language == langCode)
        return;

    config.Language = langCode;
    SaveConfig();

    const std::wstring wide = CorralWindow::Utf8ToWide(langCode);
    SetLanguage(wide);
    // DexCorral.exe's own dialogs read only the registry key, never config.json.
    SetInstallerLanguage(wide);

    // Menus and dialogs call Tr() as they are built, so they need no refresh.
    // The tray tooltip and the corrals' layered surfaces cache their text, so
    // redraw those (header states, detail-view column headers, size units).
    if (trayIcon)
        trayIcon->UpdateTooltip(TrayTooltip());
    for (auto &corral : corrals)
        corral->RecalculateLayout();
}

void App::ShowCreationMenu(POINT pt)
{
    CreateCorralAt(pt, true);
}

// About dialog control ids
static const WORD IDC_ABOUT_ICON = 300;
static const WORD IDC_ABOUT_WEBSITE = 301;
static const WORD IDC_ABOUT_GITHUB = 302;
static const WORD IDC_ABOUT_LICENSE = 303;

// Where the footer band of the About dialog begins (dialog units)
static const int ABOUT_FOOTER_TOP = 100;

// The open About and Settings dialogs, brought forward when picked again
static HWND s_AboutDialog = nullptr;
static HWND s_SettingsDialog = nullptr;

static INT_PTR CALLBACK AboutDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_INITDIALOG:
    {
        HICON icon = (HICON)LoadImageW(HookBridge::GetDllModule(), MAKEINTRESOURCE(IDI_APPICON),
                                       IMAGE_ICON, 32, 32, LR_SHARED);
        if (icon)
            SendDlgItemMessageW(hDlg, IDC_ABOUT_ICON, STM_SETICON, (WPARAM)icon, 0);
        DialogSkin::Attach(hDlg, ABOUT_FOOTER_TOP);
        DialogSkin::BringToFrontWhenShown(hDlg); // Opened from the tray menu, with no owner to bring it forward
        s_AboutDialog = hDlg;
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        // Fixed addresses, opened in the user's browser and only on a click
        case IDC_ABOUT_WEBSITE:
            ShellExecuteW(hDlg, L"open", L"https://dexcorral.com", nullptr, nullptr, SW_SHOWNORMAL);
            return TRUE;
        case IDC_ABOUT_GITHUB:
            ShellExecuteW(hDlg, L"open", L"https://github.com/guHe330/DexCorral", nullptr, nullptr, SW_SHOWNORMAL);
            return TRUE;
        case IDC_ABOUT_LICENSE:
            ShellExecuteW(hDlg, L"open", L"https://www.gnu.org/licenses/gpl-3.0.html", nullptr, nullptr, SW_SHOWNORMAL);
            return TRUE;
        case IDOK:
        case IDCANCEL:
            EndDialog(hDlg, IDOK);
            return TRUE;
        }
        break;
    }
    INT_PTR skinned;
    if (DialogSkin::HandleMessage(hDlg, msg, wParam, lParam, skinned))
        return skinned;
    return FALSE;
}

void App::ShowAbout()
{
    // The tray menu stays reachable while the dialog is up; one About is enough
    static bool showing = false;
    if (showing)
    {
        if (s_AboutDialog)
            DialogSkin::BringToFront(s_AboutDialog);
        return;
    }
    showing = true;

    std::wstring aboutText = TrFmt(Str::About_Body, DEXCORRAL_VERSION);

    // Layout in dialog units: icon top-left, text beside it, one row of buttons
    const short DLG_W = 240, DLG_H = 128, BTN_Y = ABOUT_FOOTER_TOP + 7, BTN_W = 50, BTN_H = 14;

    WORD dlgTemplate[DIALOG_TEMPLATE_BUFFER_SIZE / sizeof(WORD)] = {};
    WORD *p = BeginDlgTemplate(dlgTemplate,
                               DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | DS_SETFONT,
                               6, DLG_W, DLG_H, Tr(Str::Title_About));

    p = AddDlgItem(p, WS_CHILD | WS_VISIBLE | SS_ICON, 10, 10, 20, 20, IDC_ABOUT_ICON, 0xFFFF, DLG_CLASS_STATIC, nullptr);
    p = AddDlgItem(p, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, 40, 10, 190, 86, (WORD)-1, 0xFFFF, DLG_CLASS_STATIC, aboutText.c_str());
    p = AddDlgItem(p, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, 10, BTN_Y, BTN_W, BTN_H, IDC_ABOUT_WEBSITE, 0xFFFF, DLG_CLASS_BUTTON, Tr(Str::Btn_Website));
    p = AddDlgItem(p, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, 64, BTN_Y, BTN_W, BTN_H, IDC_ABOUT_GITHUB, 0xFFFF, DLG_CLASS_BUTTON, L"&GitHub");
    p = AddDlgItem(p, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, 118, BTN_Y, BTN_W, BTN_H, IDC_ABOUT_LICENSE, 0xFFFF, DLG_CLASS_BUTTON, Tr(Str::Btn_License));
    p = AddDlgItem(p, WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | WS_TABSTOP, 180, BTN_Y, BTN_W, BTN_H, IDOK, 0xFFFF, DLG_CLASS_BUTTON, Tr(Str::Btn_OK));

    DialogBoxIndirectParamW(HookBridge::GetDllModule(), (DLGTEMPLATE *)dlgTemplate, nullptr, AboutDlgProc, 0);
    s_AboutDialog = nullptr;
    showing = false;
}

// Settings dialog control ids
static const WORD IDC_SET_LANGUAGE = 310;
static const WORD IDC_SET_UPDATES = 311;
static const WORD IDC_SET_HOTKEY_LABEL = 312;
static const WORD IDC_SET_HOTKEY = 313;
static const WORD IDC_SET_DEBUG = 314;
static const WORD IDC_SET_FOLDER = 315;
static const WORD IDC_SET_LOOK = 316;
static const WORD IDC_SET_LOOK_HINT = 317;
static const WORD IDC_SET_HOTKEY_HINT = 318;
static const WORD IDC_SET_DEBUG_HINT = 319;

// Where the footer band of the settings dialog begins (dialog units)
static const int SETTINGS_FOOTER_TOP = 258;
static const WORD IDC_SET_THEME = 320;
static const WORD IDC_SET_EXPORT = 321;
static const WORD IDC_SET_IMPORT = 322;

// Where the hot key control goes, in dialog units (it is created in
// WM_INITDIALOG: its class has no ordinal a dialog template could name)
static const RECT SETTINGS_HOTKEY_RECT = {12, 156, 132, 170};

/// What the settings dialog shows, and on IDOK what the user chose
struct SettingsDialogData
{
    bool german = false;
    bool checkUpdates = false;
    bool debugLogging = false;
    unsigned hotkeyWord = 0;     /// Hot key control word (see Hotkey.h)
    unsigned hotkeyBaseline = 0; /// The word the control reported before the user touched it
    bool hotkeyChanged = false;
    std::wstring winHotkey;      /// A Win hotkey from config.json, which the field cannot show; else empty
    int theme = 0;                     /// 0 = like Windows, 1 = light, 2 = dark
    int look = 0;                       /// 0 = keep the current look, else an entry of the Look list (SettingsLookAt)
    std::vector<LookPreset> *own = nullptr; /// The user's presets; import changes them at once
    std::vector<LookPreset> listed;     /// The own presets as the Look list shows them: another dialog may change `own` meanwhile
    bool presetsChanged = false;        /// Presets were imported: the config is saved even after Cancel
    bool demoAllowed = false;           /// No demo Corral in standby: nothing of DexCorral is on the desktop then
    std::unique_ptr<CorralWindow> demo; /// Shows the chosen preset next to the dialog; gone when the dialog closes
};

/// The look behind an entry of the Look list: 1.. are the shipped presets,
/// then the user's own. False for "keep the current look" and anything else.
static bool SettingsLookAt(const SettingsDialogData *data, int entry, AppearanceSettings &look)
{
    const auto shipped = Presets::Shipped();
    if (entry >= 1 && entry <= (int)shipped.size())
    {
        look = shipped[entry - 1].look;
        return true;
    }
    const int own = entry - 1 - (int)shipped.size();
    if (own >= 0 && own < (int)data->listed.size())
    {
        look = data->listed[own].Look;
        return true;
    }
    return false;
}

static void SettingsFillLooks(HWND hDlg, SettingsDialogData *data)
{
    data->listed = data->own ? *data->own : std::vector<LookPreset>();
    SendDlgItemMessageW(hDlg, IDC_SET_LOOK, CB_RESETCONTENT, 0, 0);
    SendDlgItemMessageW(hDlg, IDC_SET_LOOK, CB_ADDSTRING, 0, (LPARAM)Tr(Str::Settings_LookKeep));
    for (const auto &preset : Presets::Shipped())
        SendDlgItemMessageW(hDlg, IDC_SET_LOOK, CB_ADDSTRING, 0, (LPARAM)Tr(preset.name));
    for (const auto &preset : data->listed)
        SendDlgItemMessageW(hDlg, IDC_SET_LOOK, CB_ADDSTRING, 0, (LPARAM)CorralWindow::Utf8ToWide(preset.Name).c_str());
    SendDlgItemMessageW(hDlg, IDC_SET_LOOK, CB_SETCURSEL, 0, 0);
}

/// Asks for the preset file to write or read. Empty if the user gave up.
static std::wstring AskPresetFile(HWND hDlg, bool save)
{
    // "name\0*.json\0\0", the name from the string catalog
    std::wstring filter = Tr(Str::Filter_Presets);
    filter += L" (*.json)";
    filter.push_back(L'\0');
    filter += L"*.json";
    filter.push_back(L'\0');

    wchar_t path[MAX_PATH] = L"DexCorral-presets.json";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hDlg;
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"json";
    ofn.Flags = OFN_NOCHANGEDIR | OFN_HIDEREADONLY | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (!save)
        path[0] = L'\0';
    const BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    return ok ? std::wstring(path) : std::wstring();
}

static void ExportPresets(HWND hDlg, const SettingsDialogData *data)
{
    if (!data->own || data->own->empty())
    {
        MessageBoxW(hDlg, Tr(Str::Msg_NoPresetsToExport), Tr(Str::Title_Settings), MB_OK | MB_ICONINFORMATION);
        return;
    }
    const std::wstring path = AskPresetFile(hDlg, true);
    if (path.empty())
        return;
    const std::string text = Presets::Export(*data->own);
    bool written = false;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE)
    {
        DWORD done = 0;
        written = WriteFile(file, text.data(), (DWORD)text.size(), &done, nullptr) && done == text.size();
        CloseHandle(file);
    }
    if (!written)
        MessageBoxW(hDlg, Tr(Str::Msg_PresetExportFailed), Tr(Str::Title_Settings), MB_OK | MB_ICONWARNING);
}

static void ImportPresets(HWND hDlg, SettingsDialogData *data)
{
    const std::wstring path = AskPresetFile(hDlg, false);
    if (path.empty() || !data->own)
        return;

    // A preset file is a few kilobytes; whatever is larger is not one
    std::string text;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file != INVALID_HANDLE_VALUE)
    {
        LARGE_INTEGER size = {};
        if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= 1024 * 1024)
        {
            text.resize((size_t)size.QuadPart);
            DWORD done = 0;
            if (!ReadFile(file, &text[0], (DWORD)text.size(), &done, nullptr) || done != text.size())
                text.clear();
        }
        CloseHandle(file);
    }

    std::vector<LookPreset> read;
    if (!Presets::Import(text, read))
    {
        MessageBoxW(hDlg, Tr(Str::Msg_NotAPresetFile), Tr(Str::Title_Settings), MB_OK | MB_ICONWARNING);
        return;
    }
    int full = 0;
    const int taken = Presets::Merge(*data->own, read, &full);
    if (taken > 0)
    {
        data->presetsChanged = true;
        data->demo.reset();
        SettingsFillLooks(hDlg, data); // Back to "keep the current look": the entries moved
    }
    std::wstring message = TrFmt(Str::Msg_PresetsImported, std::to_wstring(taken));
    if (full > 0)
        message += L"\n\n" + TrFmt(Str::Msg_PresetsNotImported, std::to_wstring(full),
                                   std::to_wstring(Presets::MAX_OWN));
    MessageBoxW(hDlg, message.c_str(), Tr(Str::Title_Settings),
                MB_OK | (full > 0 ? MB_ICONWARNING : MB_ICONINFORMATION));
}

/// Where the demo Corral goes: beside the dialog, on whichever side has room
static RECT LookDemoRect(HWND hDlg)
{
    RECT dlg;
    GetWindowRect(hDlg, &dlg);
    const SIZE size = App::DefaultCorralSize({dlg.right, dlg.top});
    const int gap = MulDiv(12, (int)App::DpiForPoint({dlg.right, dlg.top}), 96);

    LONG left = dlg.right + gap;
    MONITORINFO mi = {sizeof(mi)};
    if (GetMonitorInfoW(MonitorFromWindow(hDlg, MONITOR_DEFAULTTONEAREST), &mi) && left + size.cx > mi.rcWork.right)
        left = std::max(mi.rcWork.left, dlg.left - gap - size.cx); // No room on either side: over the dialog's edge
    return {left, dlg.top, left + size.cx, dlg.top + size.cy};
}

/// Shows the preset chosen in the list on the demo Corral, or removes the
/// demo when the list says "keep the current look"
static void UpdateLookDemo(HWND hDlg, SettingsDialogData *data)
{
    const int sel = (int)SendDlgItemMessageW(hDlg, IDC_SET_LOOK, CB_GETCURSEL, 0, 0);
    AppearanceSettings look;
    if (!data->demoAllowed || !SettingsLookAt(data, sel, look))
    {
        data->demo.reset();
        return;
    }
    if (data->demo)
    {
        data->demo->ApplyLook(look);
        return;
    }

    // Icons every Windows has, so the demo needs none of the user's files:
    // This PC, Recycle Bin, the user's folder, Network
    CorralTabConfig tab;
    tab.Title = CorralWindow::WideToUtf8(Tr(Str::Preset_DemoTitle));
    tab.Files = {"shell:{20D04FE0-3AEA-1069-A2D8-08002B30309D}", "shell:{645FF040-5081-101B-9F08-00AA002F954E}",
                 "shell:{59031A47-3F72-44A7-89C5-5595FE6B30EE}", "shell:{F02C1A0D-BE21-4350-88B0-7367FC96EF3C}"};
    CorralWindowConfig demoConfig;
    demoConfig.Tabs.push_back(tab);
    Presets::ApplyLook(demoConfig, look);
    const RECT r = LookDemoRect(hDlg);
    demoConfig.Left = r.left;
    demoConfig.Top = r.top;
    demoConfig.Width = r.right - r.left;
    demoConfig.Height = r.bottom - r.top;

    data->demo = std::make_unique<CorralWindow>(demoConfig, hDlg);
    data->demo->Show();
}

static void OpenConfigFolder()
{
    // GetConfigPath creates the folder if it is missing, so there is always something to open
    std::wstring configPath = CorralWindow::Utf8ToWide(Config::GetConfigPath());
    size_t slash = configPath.find_last_of(L"\\/");
    if (slash != std::wstring::npos)
        ShellExecuteW(nullptr, L"open", configPath.substr(0, slash).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

static INT_PTR CALLBACK SettingsDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    auto *data = (SettingsDialogData *)GetWindowLongPtrW(hDlg, DWLP_USER);

    switch (msg)
    {
    case WM_INITDIALOG:
    {
        data = (SettingsDialogData *)lParam;
        SetWindowLongPtrW(hDlg, DWLP_USER, (LONG_PTR)data);

        // Endonyms — identical in every table, so deliberately not translated.
        SendDlgItemMessageW(hDlg, IDC_SET_LANGUAGE, CB_ADDSTRING, 0, (LPARAM)L"English");
        SendDlgItemMessageW(hDlg, IDC_SET_LANGUAGE, CB_ADDSTRING, 0, (LPARAM)L"Deutsch");
        SendDlgItemMessageW(hDlg, IDC_SET_LANGUAGE, CB_SETCURSEL, data->german ? 1 : 0, 0);
        for (Str entry : {Str::Theme_Windows, Str::Theme_Light, Str::Theme_Dark})
            SendDlgItemMessageW(hDlg, IDC_SET_THEME, CB_ADDSTRING, 0, (LPARAM)Tr(entry));
        SendDlgItemMessageW(hDlg, IDC_SET_THEME, CB_SETCURSEL, data->theme, 0);
        SettingsFillLooks(hDlg, data);
        CheckDlgButton(hDlg, IDC_SET_UPDATES, data->checkUpdates ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(hDlg, IDC_SET_DEBUG, data->debugLogging ? BST_CHECKED : BST_UNCHECKED);

        INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_HOTKEY_CLASS};
        InitCommonControlsEx(&icc);
        RECT r = SETTINGS_HOTKEY_RECT;
        MapDialogRect(hDlg, &r);
        HWND hotkey = CreateWindowExW(0, HOTKEY_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                      r.left, r.top, r.right - r.left, r.bottom - r.top,
                                      hDlg, (HMENU)(INT_PTR)IDC_SET_HOTKEY, nullptr, nullptr);
        if (hotkey)
        {
            SendMessageW(hotkey, WM_SETFONT, SendMessageW(hDlg, WM_GETFONT, 0, 0), FALSE);
            // Tab order follows z-order: straight after its label
            SetWindowPos(hotkey, GetDlgItem(hDlg, IDC_SET_HOTKEY_LABEL), 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            // A bare key or Shift+key as a global hotkey would take that key
            // away from every program: the control turns those into Ctrl+Alt+key
            SendMessageW(hotkey, HKM_SETRULES, HKCOMB_NONE | HKCOMB_S, MAKELPARAM(HOTKEYF_CONTROL | HOTKEYF_ALT, 0));
            SendMessageW(hotkey, HKM_SETHOTKEY, data->hotkeyWord, 0);
            data->hotkeyBaseline = (unsigned)SendMessageW(hotkey, HKM_GETHOTKEY, 0, 0) & 0xFFFF;
        }

        DialogSkin::Attach(hDlg, SETTINGS_FOOTER_TOP);
        DialogSkin::MakeHint(hDlg, IDC_SET_LOOK_HINT);
        if (!data->winHotkey.empty())
            SetDlgItemTextW(hDlg, IDC_SET_HOTKEY_HINT, TrFmt(Str::Settings_HotkeyWinHint, data->winHotkey).c_str());
        DialogSkin::MakeHint(hDlg, IDC_SET_HOTKEY_HINT);
        DialogSkin::MakeHint(hDlg, IDC_SET_DEBUG_HINT);

        // Opened from the tray menu, with no owner to bring it forward (the demo
        // Corral, owned by it, stays in front with it)
        DialogSkin::BringToFrontWhenShown(hDlg);
        s_SettingsDialog = hDlg;
        return TRUE;
    }
    case WM_MOVE:
        // The demo Corral keeps its place beside the dialog
        if (data && data->demo && data->demo->GetHWND())
        {
            const RECT r = LookDemoRect(hDlg);
            SetWindowPos(data->demo->GetHWND(), nullptr, r.left, r.top, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        break;
    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_SET_LOOK:
            if (HIWORD(wParam) == CBN_SELCHANGE)
                UpdateLookDemo(hDlg, data);
            return TRUE;
        case IDC_SET_FOLDER:
            OpenConfigFolder();
            return TRUE;
        case IDC_SET_EXPORT:
            ExportPresets(hDlg, data);
            return TRUE;
        case IDC_SET_IMPORT:
            ImportPresets(hDlg, data);
            return TRUE;
        case IDOK:
        {
            if (HWND hotkey = GetDlgItem(hDlg, IDC_SET_HOTKEY))
            {
                const unsigned word = (unsigned)SendMessageW(hotkey, HKM_GETHOTKEY, 0, 0) & 0xFFFF;
                const HotkeySpec spec = HotkeyFromControlWord(word);
                // The control accepts keys the hotkey parser does not (Home, Insert, ...)
                // and combinations it refuses (Shift plus a key that types)
                const std::wstring shown = FormatHotkey(spec, L"Ctrl", L"Shift");
                HotkeySpec parsed;
                if (word != data->hotkeyBaseline && spec.vk != 0 &&
                    (shown.empty() || !ParseHotkey(CorralWindow::WideToUtf8(shown), parsed)))
                {
                    MessageBoxW(hDlg, Tr(Str::Settings_HotkeyUnsupported), Tr(Str::Title_Settings),
                                MB_OK | MB_ICONWARNING);
                    SetFocus(hotkey);
                    return TRUE;
                }
                data->hotkeyChanged = (word != data->hotkeyBaseline);
                data->hotkeyWord = word;
            }
            data->german = (SendDlgItemMessageW(hDlg, IDC_SET_LANGUAGE, CB_GETCURSEL, 0, 0) == 1);
            data->checkUpdates = (IsDlgButtonChecked(hDlg, IDC_SET_UPDATES) == BST_CHECKED);
            data->debugLogging = (IsDlgButtonChecked(hDlg, IDC_SET_DEBUG) == BST_CHECKED);
            data->look = (int)SendDlgItemMessageW(hDlg, IDC_SET_LOOK, CB_GETCURSEL, 0, 0);
            data->theme = (int)SendDlgItemMessageW(hDlg, IDC_SET_THEME, CB_GETCURSEL, 0, 0);
            data->demo.reset(); // Before its owner goes
            EndDialog(hDlg, IDOK);
            return TRUE;
        }
        case IDCANCEL:
            data->demo.reset();
            EndDialog(hDlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    INT_PTR skinned;
    if (DialogSkin::HandleMessage(hDlg, msg, wParam, lParam, skinned))
        return skinned;
    return FALSE;
}

void App::ShowSettings()
{
    // The tray menu stays reachable while the dialog is up; one is enough
    static bool showing = false;
    if (showing)
    {
        if (s_SettingsDialog)
            DialogSkin::BringToFront(s_SettingsDialog);
        return;
    }
    showing = true;

    SettingsDialogData data;
    std::wstring lang = CorralWindow::Utf8ToWide(config.Language);
    if (lang.empty())
        lang = GetInstallerLanguage();
    const bool wasGerman = (lang == L"de");
    data.german = wasGerman;
    data.checkUpdates = config.CheckForUpdates;
    data.debugLogging = config.DebugLogging;
    HotkeySpec current; // Stays empty when none is set or the text is not valid
    ParseHotkey(config.QuickHideHotkey, current);
    if (current.modifiers & MOD_WIN) // The field would show it without the Win key: leave it empty, name it in the hint
        data.winHotkey = FormatHotkey(current, Tr(Str::Key_Ctrl), Tr(Str::Key_Shift));
    else
        data.hotkeyWord = HotkeyToControlWord(current);
    data.demoAllowed = desktopActive;
    data.theme = DialogSkin::ThemeOverride(config.Theme) + 1;
    data.own = &config.Presets;

    // Layout in dialog units, one option per block with its explanation below it
    const short DLG_W = 260, DLG_H = SETTINGS_FOOTER_TOP + 28, W = 236;
    const DWORD label = WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX;
    const DWORD fieldLabel = label & ~SS_NOPREFIX; // Its access key moves to the field after it
    const DWORD check = WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP;

    WORD dlgTemplate[2 * DIALOG_TEMPLATE_BUFFER_SIZE / sizeof(WORD)] = {};
    WORD *p = BeginDlgTemplate(dlgTemplate,
                               DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | DS_SETFONT,
                               17, DLG_W, DLG_H, Tr(Str::Title_Settings)); // 17 = the AddDlgItem calls below

    const short X = 12, FIELD_X = 96, BTN_Y = SETTINGS_FOOTER_TOP + 7;
    p = AddDlgItem(p, fieldLabel, X, 16, 80, 8, (WORD)-1, 0xFFFF, DLG_CLASS_STATIC, Tr(Str::Menu_Language));
    p = AddDlgItem(p, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, FIELD_X, 14, 152, 60,
                   IDC_SET_LANGUAGE, 0xFFFF, DLG_CLASS_COMBOBOX, nullptr);
    p = AddDlgItem(p, fieldLabel, X, 38, 80, 8, (WORD)-1, 0xFFFF, DLG_CLASS_STATIC, Tr(Str::Settings_Theme));
    p = AddDlgItem(p, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, FIELD_X, 36, 152, 60,
                   IDC_SET_THEME, 0xFFFF, DLG_CLASS_COMBOBOX, nullptr);
    p = AddDlgItem(p, fieldLabel, X, 60, 80, 8, (WORD)-1, 0xFFFF, DLG_CLASS_STATIC, Tr(Str::Settings_Look));
    p = AddDlgItem(p, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, FIELD_X, 58, 152, 120,
                   IDC_SET_LOOK, 0xFFFF, DLG_CLASS_COMBOBOX, nullptr);
    p = AddDlgItem(p, label, X, 76, W, 18, IDC_SET_LOOK_HINT, 0xFFFF, DLG_CLASS_STATIC, Tr(Str::Settings_LookHint));
    p = AddDlgItem(p, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, X, 98, 114, 14, IDC_SET_EXPORT, 0xFFFF,
                   DLG_CLASS_BUTTON, Tr(Str::Btn_ExportPresets));
    p = AddDlgItem(p, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, X + 120, 98, 116, 14, IDC_SET_IMPORT, 0xFFFF,
                   DLG_CLASS_BUTTON, Tr(Str::Btn_ImportPresets));
    p = AddDlgItem(p, check, X, 124, W, 12, IDC_SET_UPDATES, 0xFFFF, DLG_CLASS_BUTTON, Tr(Str::Menu_CheckUpdatesAuto));
    p = AddDlgItem(p, fieldLabel, X, 144, W, 8, IDC_SET_HOTKEY_LABEL, 0xFFFF, DLG_CLASS_STATIC, Tr(Str::Settings_Hotkey));
    // (the hot key control sits here, see SETTINGS_HOTKEY_RECT)
    p = AddDlgItem(p, label, X, 175, W, 18, IDC_SET_HOTKEY_HINT, 0xFFFF, DLG_CLASS_STATIC, Tr(Str::Settings_HotkeyHint));
    p = AddDlgItem(p, check, X, 201, W, 12, IDC_SET_DEBUG, 0xFFFF, DLG_CLASS_BUTTON, Tr(Str::Settings_DebugLogging));
    p = AddDlgItem(p, label, X, 215, W, 10, IDC_SET_DEBUG_HINT, 0xFFFF, DLG_CLASS_STATIC, Tr(Str::Settings_DebugHint));
    p = AddDlgItem(p, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, X, 233, 110, 14, IDC_SET_FOLDER, 0xFFFF,
                   DLG_CLASS_BUTTON, Tr(Str::Menu_OpenConfigFolder));
    p = AddDlgItem(p, WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | WS_TABSTOP, DLG_W - 12 - 54 - 6 - 54, BTN_Y, 54, 14, IDOK,
                   0xFFFF, DLG_CLASS_BUTTON, Tr(Str::Btn_OK));
    p = AddDlgItem(p, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, DLG_W - 12 - 54, BTN_Y, 54, 14, IDCANCEL, 0xFFFF,
                   DLG_CLASS_BUTTON, Tr(Str::Btn_Cancel));

    const INT_PTR result = DialogBoxIndirectParamW(HookBridge::GetDllModule(), (DLGTEMPLATE *)dlgTemplate, nullptr,
                                                   SettingsDlgProc, (LPARAM)&data);
    s_SettingsDialog = nullptr;
    showing = false;
    data.demo.reset(); // Closed some other way than by its buttons
    if (result != IDOK)
    {
        if (data.presetsChanged)
            SaveConfig(); // An import stays, whatever happens to the rest of the dialog
        return;
    }

    config.Theme = data.theme == 1 ? "light" : data.theme == 2 ? "dark" : "";
    DialogSkin::forceTheme = DialogSkin::ThemeOverride(config.Theme); // For the next dialog or menu

    AppearanceSettings chosenLook;
    if (SettingsLookAt(&data, data.look, chosenLook))
    {
        if (desktopActive)
            SaveLookUndo();
        ApplyLookToAllCorrals(chosenLook);
    }

    const bool updatesSwitchedOn = data.checkUpdates && !config.CheckForUpdates;
    config.CheckForUpdates = data.checkUpdates;
    config.DebugLogging = data.debugLogging;
    HookBridge::SetDebugLogging(data.debugLogging);

    // Only a hotkey the user changed is written back: the field cannot show
    // a Win combination from config.json, and must not strip it by being opened
    bool hotkeyOk = true;
    if (data.hotkeyChanged)
    {
        config.QuickHideHotkey = CorralWindow::WideToUtf8(
            FormatHotkey(HotkeyFromControlWord(data.hotkeyWord), L"Ctrl", L"Shift"));
        if (desktopActive) // In standby it is registered when the desktop comes back
            hotkeyOk = ApplyQuickHideHotkey();
    }
    SaveConfig();

    if (data.german != wasGerman)
        ApplyLanguage(data.german ? "de" : "en");

    if (!hotkeyOk)
        QueueNotice(trayIcon.get(), messageWindow, Str::Hotkey_FailedTitle,
                    TrFmt(Str::Hotkey_FailedBody, CorralWindow::Utf8ToWide(config.QuickHideHotkey)), NIIF_WARNING);
    if (updatesSwitchedOn)
        StartUpdateCheck(true); // immediate confirmation that checking works
}

void App::StartUpdateCheck(bool userInitiated)
{
    if (!userInitiated)
    {
        // Automatic check: only when opted in, and at most once per 24h.
        if (!config.CheckForUpdates ||
            !UpdateLogic::IsAutoCheckDue((long long)time(nullptr), config.LastUpdateCheckEpoch))
            return;
        // The 24h stamp is written when the answer arrives (WM_UPDATE_CHECK_DONE),
        // so a check that failed does not count as the day's check.
    }

    UpdateChecker::StartAsyncCheck(messageWindow, WM_UPDATE_CHECK_DONE, userInitiated);
}

void App::CreateCorralAt(POINT desiredCenter, bool promptForName)
{
    CorralWindowConfig newConfig = MakeDefaultCorralConfig();
    newConfig.Tabs.push_back(MakeDefaultTabConfig(CorralWindow::WideToUtf8(Tr(Str::Name_NewCorral))));

    SIZE size = DefaultCorralSize(desiredCenter);
    POINT topLeft = {desiredCenter.x - size.cx / 2, desiredCenter.y - size.cy / 2};
    POINT center = FindNearestFreeCorralPosition(topLeft, size.cx, size.cy);

    newConfig.Left = (double)(center.x - size.cx / 2);
    newConfig.Top = (double)(center.y - size.cy / 2);
    newConfig.Width = size.cx;
    newConfig.Height = size.cy;

    auto corral = std::make_unique<CorralWindow>(newConfig);
    corral->Show();
    CorralWindow *created = corral.get();
    corrals.push_back(std::move(corral));
    // A new corral must not sit on the desktop icons beneath it
    CacheDesktopIconPositions();
    PushDesktopIconsFromCorrals();
    InvalidateDesktopIconCache();
    SaveConfig();

    // A corral the user just asked for is named on the spot instead of sitting
    // there as "New Corral" until they find Rename Tab. Esc keeps the default.
    if (promptForName)
        created->PromptRename();
}

UINT App::DpiForPoint(POINT pt)
{
    // GetDpiForMonitor lives in Shcore.dll (Win8.1+); bound lazily so no extra
    // import library is needed and pre-8.1 simply falls back to 96.
    typedef HRESULT(WINAPI * PFN_GetDpiForMonitor)(HMONITOR, int, UINT *, UINT *);
    static PFN_GetDpiForMonitor pfn = []() -> PFN_GetDpiForMonitor
    {
        HMODULE h = LoadLibraryW(L"Shcore.dll");
        return h ? (PFN_GetDpiForMonitor)GetProcAddress(h, "GetDpiForMonitor") : nullptr;
    }();

    if (pfn)
    {
        HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        UINT dpiX = 0, dpiY = 0;
        if (hMon && SUCCEEDED(pfn(hMon, 0 /*MDT_EFFECTIVE_DPI*/, &dpiX, &dpiY)) && dpiX)
            return dpiX;
    }
    return 96;
}

SIZE App::DefaultCorralSize(POINT nearPt)
{
    // 300x200 at 96 DPI. Everything drawn inside the corral scales with the
    // monitor DPI, so the frame has to as well or it comes out undersized.
    const UINT dpi = DpiForPoint(nearPt);
    SIZE s = {MulDiv(300, (int)dpi, 96), MulDiv(200, (int)dpi, 96)};

    // Never seed a corral larger than a third of the work area it lands on.
    MONITORINFO mi = {sizeof(mi)};
    HMONITOR hMon = MonitorFromPoint(nearPt, MONITOR_DEFAULTTONEAREST);
    if (hMon && GetMonitorInfoW(hMon, &mi))
    {
        LONG maxW = (mi.rcWork.right - mi.rcWork.left) / 3;
        LONG maxH = (mi.rcWork.bottom - mi.rcWork.top) / 3;
        if (maxW > 0 && s.cx > maxW)
            s.cx = maxW;
        if (maxH > 0 && s.cy > maxH)
            s.cy = maxH;
    }
    return s;
}

AppearanceSettings App::GetDefaultAppearance() const
{
    // Built from the same two functions that create a new corral, so "reset to
    // defaults" can never drift from what "create new corral" produces.
    CorralWindowConfig c = MakeDefaultCorralConfig();
    CorralTabConfig t = MakeDefaultTabConfig("");

    AppearanceSettings s;
    s.ColorHex = t.ColorHex;
    s.UseAccentColor = t.UseAccentColor;
    s.TitleBarHeight = c.TitleBarHeight;
    s.HeaderOpacity = c.HeaderOpacity;
    s.BorderOpacity = c.BorderOpacity;
    s.HeaderFontName = t.HeaderFontName;
    s.HeaderFontSize = t.HeaderFontSize;
    s.HeaderFontColor = t.HeaderFontColor;
    s.HeaderFontOpacity = t.HeaderFontOpacity;
    s.IconOpacity = c.IconOpacity;
    s.IconLabelOpacity = c.IconLabelOpacity;
    s.IconTintColor = c.IconTintColor;
    s.IconTintStrength = c.IconTintStrength;
    s.IconSpacingXPercent = c.IconSpacingXPercent;
    s.IconSpacingYPercent = c.IconSpacingYPercent;
    return s;
}

CorralWindowConfig App::MakeDefaultCorralConfig() const{
    CorralWindowConfig c;
    c.TitleBarHeight = config.DefaultTitleBarHeight;
    c.HeaderOpacity = config.DefaultHeaderOpacity;
    c.BorderOpacity = config.DefaultBorderOpacity;
    c.IconOpacity = config.DefaultIconOpacity;
    c.IconLabelOpacity = config.DefaultIconLabelOpacity;
    c.IconTintColor = config.DefaultIconTintColor;
    c.IconTintStrength = config.DefaultIconTintStrength;
    c.IconSpacingXPercent = config.DefaultIconSpacingXPercent;
    c.IconSpacingYPercent = config.DefaultIconSpacingYPercent;
    return c;
}

CorralTabConfig App::MakeDefaultTabConfig(const std::string &title) const
{
    CorralTabConfig t;
    t.Title = title;
    t.ColorHex = config.DefaultColorHex;
    t.UseAccentColor = config.DefaultUseAccentColor;
    t.HeaderFontName = config.DefaultHeaderFontName;
    t.HeaderFontSize = config.DefaultHeaderFontSize;
    t.HeaderFontColor = config.DefaultHeaderFontColor;
    t.HeaderFontOpacity = config.DefaultHeaderFontOpacity;
    return t;
}

POINT App::FindNearestFreeCorralPosition(POINT desiredTopLeft, int width, int height)
{
    // Work area of the monitor under the desired point (falls back to primary).
    RECT work;
    POINT probe = {desiredTopLeft.x + width / 2, desiredTopLeft.y + height / 2};
    HMONITOR hMon = MonitorFromPoint(probe, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {sizeof(mi)};
    if (hMon && GetMonitorInfoW(hMon, &mi))
        work = mi.rcWork;
    else if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0))
    {
        work.left = 0;
        work.top = 0;
        work.right = GetSystemMetrics(SM_CXSCREEN);
        work.bottom = GetSystemMetrics(SM_CYSCREEN);
    }

    // Existing corral rects (current size, so rolled-up/expanded state is honoured).
    // The source of a new corral counts too: the seed point is beside it, and
    // leaving it out let the new corral land on top of it when that point was taken.
    // Desktop icons are deliberately not avoided: PushDesktopIconsFromCorrals
    // already moves them out from under a corral.
    std::vector<RECT> existing;
    for (const auto &corral : corrals)
    {
        if (!corral)
            continue;
        RECT r;
        if (GetWindowRect(corral->GetHWND(), &r))
            existing.push_back(r);
    }

    // No cap on the distance: a new corral on top of another one hides it, and
    // that is worse than one that appears further away than asked.
    POINT topLeft = LayoutMath::FindNearestFreeTopLeft(desiredTopLeft, width, height,
                                                       work, existing, 0);
    return {topLeft.x + width / 2, topLeft.y + height / 2};
}

void App::CreateVirtualCorralAt(POINT desiredCenter)
{
    // Same picker and checks as Change Folder, so both say the same thing
    const std::wstring folderPath =
        CorralWindow::BrowseForLocalFolder(messageWindow, Tr(Str::Dlg_SelectVirtualFolder), std::wstring());
    if (folderPath.empty())
        return;

    std::wstring errorMsg;
    if (!CorralWindow::ValidateLocalFolder(folderPath, errorMsg))
    {
        MessageBoxW(messageWindow, errorMsg.c_str(), Tr(Str::Title_InvalidFolder), MB_OK | MB_ICONWARNING);
        return;
    }

    // A network folder is allowed; say what to expect while its share is away
    if (CorralWindow::IsNetworkFolder(folderPath))
        MessageBoxW(messageWindow, Tr(Str::Info_NetworkFolder), Tr(Str::App_Name), MB_OK | MB_ICONINFORMATION);

    std::wstring folderName = IconUtils::FolderTitleFromPath(folderPath);

    // Convert wide string to UTF-8
    std::string utf8Path = CorralWindow::WideToUtf8(folderPath);
    std::string utf8Name = CorralWindow::WideToUtf8(folderName);

    // Create config
    CorralWindowConfig newConfig = MakeDefaultCorralConfig();

    CorralTabConfig tab = MakeDefaultTabConfig(utf8Name);
    tab.IsVirtual = true;
    tab.VirtualFolderPath = utf8Path;
    tab.IsCatchAll = false; // Virtual corrals cannot be catch-all
    newConfig.Tabs.push_back(tab);

    SIZE corralSize = DefaultCorralSize(desiredCenter);
    POINT topLeft = {desiredCenter.x - corralSize.cx / 2, desiredCenter.y - corralSize.cy / 2};
    POINT center = FindNearestFreeCorralPosition(topLeft, corralSize.cx, corralSize.cy);
    newConfig.Left = (double)(center.x - corralSize.cx / 2);
    newConfig.Top = (double)(center.y - corralSize.cy / 2);
    newConfig.Width = corralSize.cx;
    newConfig.Height = corralSize.cy;

    auto corral = std::make_unique<CorralWindow>(newConfig);
    corral->Show();
    corrals.push_back(std::move(corral));
    // A new corral must not sit on the desktop icons beneath it
    CacheDesktopIconPositions();
    PushDesktopIconsFromCorrals();
    InvalidateDesktopIconCache();
    SaveConfig();
}

LRESULT CALLBACK App::MessageWindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    App *app = nullptr;

    if (uMsg == WM_CREATE)
    {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)lParam;
        app = (App *)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)app);
    }
    else
    {
        app = (App *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }

    if (app && uMsg == TrayIcon::WM_TRAYICON)
    {
        if (lParam == WM_RBUTTONUP)
        {
            app->ShowTrayMenu();
            return 0;
        }
        if (lParam == WM_LBUTTONDBLCLK)
        {
            // Same gesture, same result as double-clicking the desktop. The
            // narrower icons-only toggle stays in the menu. Nothing to hide in standby.
            if (app->desktopActive)
                app->ToggleQuickHide();
            return 0;
        }
        // User clicked a balloon: only the "update available" one opens something
        if (lParam == NIN_BALLOONUSERCLICK)
        {
            if (app->trayIcon)
            {
                const std::wstring url = app->trayIcon->TakeClickUrl();
                if (!url.empty())
                    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            NoticeGone(app->trayIcon.get(), hwnd);
            return 0;
        }
        if (lParam == NIN_BALLOONTIMEOUT || lParam == NIN_BALLOONHIDE)
        {
            NoticeGone(app->trayIcon.get(), hwnd);
            return 0;
        }
    }

    // Corrals keep showing, but their icons may also show on the desktop: say so, once
    if (app && uMsg == WM_HOOK_INACTIVE)
    {
        static bool told = false;
        if (!told)
        {
            told = true;
            QueueNotice(app->trayIcon.get(), hwnd, Str::Hook_InactiveTitle, Tr(Str::Hook_InactiveBody), NIIF_WARNING);
        }
        return 0;
    }

    if (app && uMsg == WM_STANDBY_DIALOG)
    {
        app->ShowStandbyExplanation();
        return 0;
    }

    // Conflicting software started in this Explorer while DexCorral is active.
    // Standing down mid-session is not possible yet, so say so, once.
    if (app && uMsg == WM_TIMER && wParam == CONFLICT_POLL_TIMER)
    {
        if (IsConflictLoadedInThisProcess())
        {
            KillTimer(hwnd, CONFLICT_POLL_TIMER);
            const ConflictInfo conflict = DetectConflictInThisProcess();
            DllLog(L"App: conflicting software loaded mid-session: %s", conflict.product.c_str());
            MessageBoxW(nullptr, TrFmt(Str::Conflict_LateBody, conflict.product).c_str(), Tr(Str::App_Name),
                        MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
        }
        return 0;
    }

    if (app && uMsg == WM_HOTKEY && wParam == STYLE_BRUSH_HOTKEY_ID)
    {
        app->EndStyleBrush();
        return 0;
    }

    if (app && uMsg == WM_HOTKEY && wParam == QUICK_HIDE_HOTKEY_ID)
    {
        app->ToggleQuickHide();
        return 0;
    }

    // Being top-level, the window can be sent WM_CLOSE by tools that close
    // "all windows". It must outlive that: everything else posts to it.
    if (uMsg == WM_CLOSE)
        return 0;

    // The accent colour changed: tabs that follow it need a redraw
    if (app && (uMsg == WM_DWMCOLORIZATIONCOLORCHANGED ||
                (uMsg == WM_SETTINGCHANGE && lParam && wcscmp((const wchar_t *)lParam, L"ImmersiveColorSet") == 0)))
    {
        SetTimer(hwnd, ACCENT_CHANGE_TIMER, ACCENT_CHANGE_SETTLE_MS, nullptr);
        return 0;
    }

    if (app && uMsg == WM_TIMER && wParam == ACCENT_CHANGE_TIMER)
    {
        KillTimer(hwnd, ACCENT_CHANGE_TIMER);
        if (RefreshAccentColor())
        {
            for (auto &corral : app->corrals)
                corral->RecalculateLayout();
        }
        return 0;
    }

    // Display changes come in bursts, and while a monitor wakes up or a mode is
    // being switched Windows can report a transient resolution in between. Act
    // once things have been quiet for a moment, on the layout that stayed.
    if (app && uMsg == WM_DISPLAYCHANGE)
    {
        SetTimer(hwnd, DISPLAY_CHANGE_TIMER, DISPLAY_CHANGE_SETTLE_MS, nullptr);
        return 0;
    }

    if (app && uMsg == WM_TIMER && wParam == DISPLAY_CHANGE_TIMER)
    {
        KillTimer(hwnd, DISPLAY_CHANGE_TIMER);
        app->OnDisplayChange();
        return 0;
    }

    // Double-click on the desktop (posted by the mouse hook) — quick-hide if
    // it landed on an empty spot. While quick-hide is active the icon check is
    // skipped: the ListView is hidden, so every desktop spot counts as empty.
    if (app && uMsg == WM_QUICKHIDE_DBLCLK)
    {
        POINT pt = {(SHORT)LOWORD(lParam), (SHORT)HIWORD(lParam)};
        if (app->IsPointOnEmptyDesktop(pt, !app->quickHideActive))
        {
            app->ToggleQuickHide();
        }
        return 0;
    }

    // Async update check finished — take ownership of the result and notify
    if (app && uMsg == WM_UPDATE_CHECK_DONE)
    {
        std::unique_ptr<UpdateCheckResult> result((UpdateCheckResult *)lParam);
        // A manual check that got an answer counts too: the hourly look would
        // otherwise ask again within the hour after the check is switched on
        if (result && result->Success)
        {
            app->config.LastUpdateCheckEpoch = (long long)time(nullptr);
            app->SaveConfig();
        }
        else if (result && !result->UserInitiated && !app->updateRetryUsed)
        {
            // The automatic check runs at sign-in, often before the network
            // is up. Try once more a little later instead of waiting an hour.
            app->updateRetryUsed = true;
            SetTimer(hwnd, UPDATE_RETRY_TIMER, UPDATE_RETRY_MS, nullptr);
        }
        if (result && app->trayIcon)
        {
            if (result->Success && result->UpdateAvailable)
            {
                QueueNotice(app->trayIcon.get(), hwnd, Str::Update_AvailableTitle,
                            TrFmt(Str::Update_AvailableBody, result->LatestVersion), NIIF_INFO, result->ReleaseUrl);
            }
            else if (result->UserInitiated)
            {
                // Only surface the no-update / failure outcome for manual checks.
                if (result->Success)
                    QueueNotice(app->trayIcon.get(), hwnd, Str::Update_UpToDateTitle,
                                TrFmt(Str::Update_UpToDateBody, DEXCORRAL_VERSION), NIIF_INFO);
                else
                    QueueNotice(app->trayIcon.get(), hwnd, Str::Update_FailedTitle, Tr(Str::Update_FailedBody),
                                NIIF_WARNING);
            }
        }
        return 0;
    }

    // Desktop file renamed/deleted — posted from DesktopMonitor's background watcher
    // threads (see WM_DESKTOP_FILE_RENAMED comment above). Always reclaim the
    // heap-allocated payload even if app is somehow null, to avoid leaking it.
    if (uMsg == WM_DESKTOP_FILE_RENAMED)
    {
        std::unique_ptr<std::pair<std::wstring, std::wstring>> names(
            reinterpret_cast<std::pair<std::wstring, std::wstring> *>(lParam));
        if (app && names)
        {
            app->OnDesktopFileRenamed(names->first, names->second);
        }
        return 0;
    }

    if (uMsg == WM_DESKTOP_FILE_DELETED)
    {
        std::unique_ptr<std::wstring> name(reinterpret_cast<std::wstring *>(lParam));
        if (app && name)
        {
            app->OnDesktopFileDeleted(*name);
        }
        return 0;
    }

    // "Create New Corral" / "New Virtual Corral..." picked from Explorer's own desktop
    // context menu — posted from DexCorralShellExt::InvokeCommand, which runs on
    // Explorer's UI thread (see WM_CREATE_CORRAL_AT comment above). The payload is
    // the invocation point in screen coordinates; the placement search runs here,
    // on the thread that owns `corrals`.
    if (uMsg == WM_CREATE_CORRAL_AT || uMsg == WM_CREATE_VIRTUAL_CORRAL_AT)
    {
        // The desktop menu entries are hidden in standby and while paused; this is the backstop
        if (app && app->desktopActive && !app->config.Paused)
        {
            POINT pt = {(int)(LONG)wParam, (int)(LONG)lParam};
            if (uMsg == WM_CREATE_CORRAL_AT)
                app->CreateCorralAt(pt, true);
            else
                app->CreateVirtualCorralAt(pt);
        }
        return 0;
    }

    // Deferred z-order repin requested by WinEventProc, running here on the app
    // thread's normal message loop where re-entering USER32 is safe.
    if (app && uMsg == WM_REPIN_CORRALS)
    {
        InterlockedExchange(&s_RepinPending, 0);
        // Another program in front ends the Style Brush; the desktop and the Corrals do not
        if (app->StyleBrushActive())
        {
            wchar_t cls[64] = {};
            if (HWND front = GetForegroundWindow())
                GetClassNameW(front, cls, 64);
            if (wcscmp(cls, L"Progman") && wcscmp(cls, L"WorkerW") && wcscmp(cls, L"DexCorralWindowClass") &&
                wcscmp(cls, L"#32768"))
                app->EndStyleBrush();
        }
        // Skip while a corral drag owns the capture — this thread holds capture only
        // for the duration of a corral interaction, and reshuffling the z-order under
        // an in-flight drag buys nothing. The drag's own paths re-pin when it ends.
        if (!GetCapture())
            app->RepinBand();
        return 0;
    }

    // Hook retry thread succeeded — refresh hidden icon data now that the hook is active
    if (app && uMsg == WM_HOOK_READY && app->desktopActive)
    {
        // "Show Desktop Icons" from the config could not be applied at start
        // when the list view did not exist yet. Once, not on every such message:
        // the hook sends it after each re-park, and the user may have changed
        // the visibility in Explorer's own desktop menu since.
        if (!app->iconVisibilityApplied && !app->quickHideActive && !app->config.Paused &&
            DesktopIcons::GetDesktopListView())
        {
            DesktopIcons::SetIconsVisible(app->config.DesktopIconsVisible);
            app->iconVisibilityApplied = true;
        }
        app->UpdateHookHiddenIcons();
        app->PositionHiddenIconsUnderCorrals();
        HookBridge::RefreshDesktop();
        return 0;
    }

    // Shell image list changed (e.g. Recycle Bin emptied/filled)
    if (app && uMsg == WM_SHELL_IMAGE_CHANGED)
    {
        // Free the PIDL list delivered with SHCNRF_NewDelivery
        LONG lEvent = 0;
        PIDLIST_ABSOLUTE *pidls = nullptr;
        HANDLE hLock = SHChangeNotification_Lock((HANDLE)wParam, (DWORD)lParam, &pidls, &lEvent);
        if (hLock)
        {
            SHChangeNotification_Unlock(hLock);
        }
        app->RefreshAllCorrals();
        return 0;
    }

    // Debounced config.json write (ScheduleConfigWrite)
    if (app && uMsg == WM_TIMER && wParam == CONFIG_WRITE_TIMER)
    {
        app->FlushConfigWrite();
        return 0;
    }

    if (app && uMsg == WM_TIMER && wParam == NOTICE_TIMER)
    {
        NoticeGone(app->trayIcon.get(), hwnd);
        return 0;
    }

    if (app && uMsg == WM_TIMER && wParam == UPDATE_RETRY_TIMER)
    {
        KillTimer(hwnd, UPDATE_RETRY_TIMER);
        app->StartUpdateCheck(false);
        return 0;
    }

    if (app && uMsg == WM_TIMER && wParam == UPDATE_DAILY_TIMER)
    {
        app->StartUpdateCheck(false); // Does nothing unless switched on and due
        return 0;
    }

    // Deferred catch-all adoption — waits out Explorer's inline rename
    if (app && uMsg == WM_TIMER && wParam == ADOPTION_TIMER)
    {
        app->ProcessPendingAdoptions();
        return 0;
    }

    // A transient hidden identity expired — release it (re-arms itself if more remain)
    if (app && uMsg == WM_TIMER && wParam == TRANSIENT_HIDDEN_TIMER)
    {
        KillTimer(hwnd, TRANSIENT_HIDDEN_TIMER);
        app->UpdateHookHiddenIcons();
        return 0;
    }

    // Retry timer — fired when Shell_NotifyIconW(NIM_ADD) failed at startup
    if (uMsg == WM_TIMER && wParam == TRAY_RETRY_TIMER)
    {
        if (app && app->trayIcon && app->trayIcon->Show()) {
            KillTimer(hwnd, TRAY_RETRY_TIMER);
            DllLog(L"App: TRAY_RETRY_TIMER — tray icon added successfully");
            ShowNextNotice(app->trayIcon.get(), hwnd); // Not NoticeGone: one may be on screen already
        }
        return 0;
    }

    // Explorer restarted — re-add the tray icon
    if (app && app->wmTaskbarCreated && uMsg == app->wmTaskbarCreated)
    {
        DllLog(L"App: WM_TASKBARCREATED — Explorer restarted, retrying tray icon");
        if (app->trayIcon)
        {
            // Still known (the icon was added to this taskbar already, e.g. by the
            // retry at sign-in): leave it, and the balloon on it, alone
            if (app->trayIcon->Show())
            {
                KillTimer(hwnd, TRAY_RETRY_TIMER);
                ShowNextNotice(app->trayIcon.get(), hwnd);
                return 0;
            }
            // A new taskbar knows no icon of ours: forget it and add it again
            app->trayIcon->Hide();
            if (app->trayIcon->Show())
                KillTimer(hwnd, TRAY_RETRY_TIMER);
            else
                SetTimer(hwnd, TRAY_RETRY_TIMER, 500, nullptr);
            // A balloon on the old taskbar is gone with it (shows nothing while
            // the icon is not back; the retry shows the next one then)
            NoticeGone(app->trayIcon.get(), hwnd);
        }
        return 0;
    }

    // Handle Windows shutdown/logoff
    if (uMsg == WM_QUERYENDSESSION || uMsg == WM_ENDSESSION)
    {
        // Sign-out or shutdown: nothing may still be waiting for the write timer
        if (app)
            app->FlushConfigWrite();
        return uMsg == WM_QUERYENDSESSION ? TRUE : 0;
    }

    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

int App::Run()
{
    Initialize();

    DllLog(L"App::Run: entering message loop");

    // If we have a stop event (shell extension mode), watch it alongside messages
    if (g_AppStopEvent)
    {
        MSG msg;
        for (;;)
        {
            DWORD result = MsgWaitForMultipleObjects(1, &g_AppStopEvent, FALSE, INFINITE, QS_ALLINPUT);
            if (result == WAIT_OBJECT_0)
            {
                // Stop event signaled — DLL is being unloaded
                break;
            }
            // Process all pending messages
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                if (msg.message == WM_QUIT)
                    goto done;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    done:
        return 0;
    }

    // Standalone mode (no stop event) — classic message loop
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    return (int)msg.wParam;
}

void App::EnsureCatchAllCorral()
{
    // Find if any corral is marked as catch-all
    bool foundCatchAll = false;
    for (auto &corral : corrals)
    {
        for (auto &tab : corral->GetConfig().Tabs)
        {
            // Virtual corrals cannot be catch-all
            if (tab.IsVirtual)
            {
                tab.IsCatchAll = false;
                continue;
            }

            if (tab.IsCatchAll)
            {
                if (foundCatchAll)
                {
                    // Only one catch-all allowed
                    tab.IsCatchAll = false;
                }
                foundCatchAll = true;
            }
        }
    }

    // Catch-all is optional: if none exists, leave it disabled. New desktop
    // files simply won't be auto-collected until the user enables a catch-all.
}

CorralWindow *App::GetCatchAllCorral(int &tabIndex)
{
    for (auto &corral : corrals)
    {
        const auto &tabs = corral->GetConfig().Tabs;
        for (size_t i = 0; i < tabs.size(); i++)
        {
            if (tabs[i].IsCatchAll && !tabs[i].IsVirtual)
            {
                tabIndex = (int)i;
                return corral.get();
            }
        }
    }
    // No catch-all tab: new desktop files stay on the desktop (see EnsureCatchAllCorral)
    return nullptr;
}

CorralWindow *App::GetExtensionCorral(const std::wstring &fileName, int &tabIndex)
{
    const std::wstring ext = ExtensionList::OfFile(fileName);
    if (ext.empty())
        return nullptr;
    for (auto &corral : corrals)
    {
        const auto &tabs = corral->GetConfig().Tabs;
        for (size_t i = 0; i < tabs.size(); i++)
        {
            if (tabs[i].IsVirtual)
                continue;
            const auto list = ExtensionList::Parse(CorralWindow::Utf8ToWide(tabs[i].Extensions));
            if (std::find(list.begin(), list.end(), ext) != list.end())
            {
                tabIndex = (int)i;
                return corral.get();
            }
        }
    }
    return nullptr;
}

void App::OnDisplayChange()
{
    if (!monitorManager)
        return;

    // Refresh monitor list
    monitorManager->Refresh();

    // Reposition all corrals
    UpdateCorralPositions();

    // Refresh all corral backgrounds
    RefreshAllCorralBackgrounds();
}

void App::UpdateCorralPositions()
{
    if (!monitorManager)
        return;

    // Undo steps name places on the set of monitors that was connected
    ClearMoveUndo();

    const MonitorInfo *primaryMon = monitorManager->GetPrimaryMonitor();
    if (!primaryMon)
        return;

    const std::string topology = monitorManager->GetTopologyKey();

    struct Placement
    {
        CorralWindow *corral;
        const MonitorInfo *mon;
        int left, top, width, height; // Screen coordinates, unrolled height
        bool derived;                 // Not where the user put it: found for it below
    };
    std::vector<Placement> placements;
    std::vector<RECT> occupied;

    for (auto &corral : corrals)
    {
        const CorralWindowConfig &cfg = corral->GetConfig();

        // The arrangement the user made for this set of monitors, or failing
        // that the one for the set that comes closest
        auto it = cfg.Layouts.find(topology);
        if (it == cfg.Layouts.end())
        {
            std::vector<std::string> keys;
            for (const auto &layout : cfg.Layouts)
                keys.push_back(layout.first);
            it = cfg.Layouts.find(LayoutMath::ClosestTopology(keys, topology));
        }
        if (it == cfg.Layouts.end())
            continue;
        const MonitorPosition &stored = it->second;

        Placement p = {corral.get(), monitorManager->FindMonitor(stored.MonitorId)};
        p.derived = !p.mon || stored.RefWidth != p.mon->width || stored.RefHeight != p.mon->height;
        if (!p.mon)
            p.mon = primaryMon;

        // A Corral does not grow or shrink with the resolution, only with the DPI
        p.width = stored.Width;
        p.height = stored.Height;
        if (stored.Dpi > 0)
        {
            int dpi = (int)DpiForPoint({p.mon->bounds.left, p.mon->bounds.top});
            p.width = MulDiv(stored.Width, dpi, stored.Dpi);
            p.height = MulDiv(stored.Height, dpi, stored.Dpi);
        }

        if (!p.derived)
        {
            // Its monitor as the user left it: exactly there, hanging over an edge or not
            p.left = p.mon->bounds.left + stored.Left;
            p.top = p.mon->bounds.top + stored.Top;
            occupied.push_back({p.left, p.top, p.left + p.width, p.top + p.height});
        }
        else
        {
            // Another monitor or another resolution: the same relative place in the work area
            const RECT &work = p.mon->workArea;
            p.left = work.left + LayoutMath::RepositionOnAxis(stored.Left, stored.Width, stored.RefWidth,
                                                              p.width, work.right - work.left);
            p.top = work.top + LayoutMath::RepositionOnAxis(stored.Top, stored.Height, stored.RefHeight,
                                                            p.height, work.bottom - work.top);
        }
        placements.push_back(p);
    }

    bool moved = false;
    for (auto &p : placements)
    {
        if (p.derived)
        {
            // Beside the Corrals that are already there, where there is room.
            // Not remembered: it becomes an arrangement when the user moves it.
            POINT free = LayoutMath::FindNearestFreeTopLeft({p.left, p.top}, p.width, p.height,
                                                            p.mon->workArea, occupied, 0);
            p.left = free.x;
            p.top = free.y;
            occupied.push_back({p.left, p.top, p.left + p.width, p.top + p.height});
        }

        const CorralWindowConfig &cfg = p.corral->GetConfig();
        RECT now;
        GetWindowRect(p.corral->GetHWND(), &now);
        int heightNow = cfg.IsRolledUp ? (int)cfg.Height : (int)(now.bottom - now.top);
        if (now.left != p.left || now.top != p.top || now.right - now.left != p.width || heightNow != p.height)
        {
            p.corral->MoveTo(p.left, p.top, p.width, p.height);
            moved = true;
        }
    }

    if (moved)
    {
        SaveConfig();
    }
}

void App::OnDesktopFileAdded(const std::wstring &fileName)
{
    if (fileName.empty())
        return;

    // Don't adopt immediately: a file created via the desktop "New" context
    // menu goes straight into Explorer's inline rename edit box, and yanking
    // the icon into the catch-all corral would kill the rename. Queue it and
    // let the (app-thread) adoption timer pick it up once no rename is active.
    {
        std::lock_guard<std::mutex> lock(pendingAdoptionsLock);
        pendingAdoptions.push_back(fileName);
    }
    // SetTimer from the monitor thread is fine: the timer fires on the thread
    // that owns messageWindow (the app thread)
    SetTimer(messageWindow, ADOPTION_TIMER, ADOPTION_POLL_MS, nullptr);
}

void App::ProcessPendingAdoptions()
{
    // Still renaming? Keep the periodic timer armed and try again next tick.
    HWND hListView = DesktopIcons::GetDesktopListView();
    if (hListView && SendMessageW(hListView, LVM_GETEDITCONTROL, 0, 0) != 0)
    {
        return;
    }
    KillTimer(messageWindow, ADOPTION_TIMER);

    std::vector<std::wstring> adoptions;
    {
        std::lock_guard<std::mutex> lock(pendingAdoptionsLock);
        adoptions.swap(pendingAdoptions);
    }

    bool changed = false;
    for (const auto &fileName : adoptions)
    {
        if (fileName.empty())
            continue;

        // Convert to UTF-8
        std::string fileNameStr = CorralWindow::WideToUtf8(fileName);

        // Skip if the file vanished while pending (deleted, moved away)
        std::wstring fullPath = ResolveDesktopFilePath(fileName);
        DWORD attrs = GetFileAttributesW(fullPath.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES)
        {
            continue;
        }
        // Files Explorer doesn't show on the desktop (desktop.ini and other
        // hidden/system files) must never be adopted into a corral
        if (attrs & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))
        {
            continue;
        }

        // Check if file is already in any corral
        bool tracked = false;
        for (auto &corral : corrals)
        {
            for (auto &tab : corral->GetConfig().Tabs)
            {
                auto &files = tab.Files;
                if (std::find(files.begin(), files.end(), fileNameStr) != files.end())
                {
                    tracked = true;
                    break;
                }
            }
            if (tracked)
                break;
        }
        if (tracked)
            continue;

        // Add to a corral
        // A file that was replaced (deleted, then written again) goes back
        // to the slot it had, not to the catch-all
        if (RestoreToLeftSlot(fileNameStr))
        {
            changed = true;
            continue;
        }

        // Into the tab that lists its extension (never for a folder), else
        // the catch-all tab; either need not be the tab in front
        int targetTab = -1;
        CorralWindow *target = nullptr;
        if (!(attrs & FILE_ATTRIBUTE_DIRECTORY))
            target = GetExtensionCorral(fileName, targetTab);
        if (!target)
            target = GetCatchAllCorral(targetTab);
        if (target)
        {
            target->AddFilesToTab({fileNameStr}, targetTab);
            changed = true;
        }
    }

    if (changed)
    {
        SaveConfig();
        // Hide the adopted icons on the desktop and park them under the corral
        UpdateHookHiddenIcons();
        PositionHiddenIconsUnderCorrals();
        HookBridge::RefreshDesktop();
    }
}

void App::OnDesktopFileRenamed(const std::wstring &oldName, const std::wstring &newName)
{
    // Convert to UTF-8
    std::string oldNameStr = CorralWindow::WideToUtf8(oldName);

    std::string newNameStr = CorralWindow::WideToUtf8(newName);

    // Follow renames in the pending adoption queue (e.g. user typing the name
    // of a freshly created "New Text Document")
    {
        std::lock_guard<std::mutex> lock(pendingAdoptionsLock);
        for (auto &pending : pendingAdoptions)
        {
            if (_wcsicmp(pending.c_str(), oldName.c_str()) == 0)
            {
                pending = newName;
            }
        }
    }

    // Update in all corrals
    bool changed = false;
    bool newNameTracked = false;
    for (auto &corral : corrals)
    {
        auto &tabs = corral->GetConfig().Tabs;
        for (size_t t = 0; t < tabs.size(); t++)
        {
            auto &files = tabs[t].Files;
            if (std::find(files.begin(), files.end(), newNameStr) != files.end())
                newNameTracked = true;
            auto it = std::find(files.begin(), files.end(), oldNameStr);
            if (it != files.end())
            {
                // The old name may come back in a moment (save by rename);
                // remember where it sat. See RecentlyLeft.h.
                recentlyLeft.Remember(oldNameStr, corral.get(), (int)t, (size_t)(it - files.begin()), GetTickCount());
                *it = newNameStr;
                corral->LoadFiles();
                changed = true;
            }
        }
    }

    // Something untracked was renamed onto a name that left a corral a moment
    // ago: the second half of a save by rename. Put it back where it was.
    if (!changed && !newNameTracked && RestoreToLeftSlot(newNameStr))
    {
        SaveConfig();
        UpdateHookHiddenIcons();
        PositionHiddenIconsUnderCorrals();
        HookBridge::RefreshDesktop();
        return;
    }

    if (changed)
    {
        SaveConfig();

        // Keep the OLD identity hidden as a transition alias: the shell
        // updates the desktop item asynchronously, and until it does, the
        // item still matches the pre-rename identity. Derive the old path
        // from the renamed file's directory (the old file no longer exists,
        // so it can't be resolved directly).
        std::wstring newPath = ResolveDesktopFilePath(newName);
        size_t slash = newPath.find_last_of(L'\\');
        std::wstring oldPath = (slash != std::wstring::npos)
                                   ? newPath.substr(0, slash + 1) + oldName
                                   : oldName;
        AddTransientHiddenIcon(DesktopIcons::GetShellDisplayName(oldPath), oldPath);

        // Refresh the hook's hidden list (now containing both identities)
        // and re-park, otherwise the renamed icon reappears on the desktop
        UpdateHookHiddenIcons();
        PositionHiddenIconsUnderCorrals();
    }
}

bool App::RestoreToLeftSlot(const std::string &fileName)
{
    LeftSlot slot;
    if (!recentlyLeft.Take(fileName, GetTickCount(), slot))
        return false;

    for (auto &corral : corrals)
    {
        if (corral.get() != slot.corral)
            continue; // (a corral deleted in the meantime simply is not found)

        auto &tabs = corral->GetConfig().Tabs;
        if (slot.tabIndex < 0 || slot.tabIndex >= (int)tabs.size() || tabs[slot.tabIndex].IsVirtual)
            return false;

        auto &files = tabs[slot.tabIndex].Files;
        if (std::find(files.begin(), files.end(), fileName) == files.end())
            files.insert(files.begin() + (std::min)(slot.index, files.size()), fileName);
        if (slot.tabIndex == corral->GetConfig().ActiveTabIndex)
            corral->LoadFiles();
        return true;
    }
    return false;
}

void App::OnDesktopFileDeleted(const std::wstring &fileName)
{
    // A name that exists again by the time this runs was replaced, not removed:
    // the delete and the create arrive together, and this message is handled
    // after both. Leave the file where it is, and leave a queued adoption alone
    // (it finds the file still tracked and does nothing).
    if (GetFileAttributesW(ResolveDesktopFilePath(fileName).c_str()) != INVALID_FILE_ATTRIBUTES)
    {
        for (auto &corral : corrals)
        {
            const auto &files = corral->GetActiveTab().Files;
            if (std::find(files.begin(), files.end(), CorralWindow::WideToUtf8(fileName)) != files.end())
                corral->LoadFiles(); // new file, possibly a new icon
        }
        return;
    }

    // Drop the file from the pending adoption queue if it never got adopted
    {
        std::lock_guard<std::mutex> lock(pendingAdoptionsLock);
        pendingAdoptions.erase(
            std::remove_if(pendingAdoptions.begin(), pendingAdoptions.end(),
                           [&fileName](const std::wstring &pending)
                           { return _wcsicmp(pending.c_str(), fileName.c_str()) == 0; }),
            pendingAdoptions.end());
    }

    // Convert to UTF-8
    std::string fileNameStr = CorralWindow::WideToUtf8(fileName);

    // Remove from all corrals
    bool changed = false;
    for (auto &corral : corrals)
    {
        auto &tabs = corral->GetConfig().Tabs;
        for (size_t t = 0; t < tabs.size(); t++)
        {
            auto &files = tabs[t].Files;
            auto it = std::find(files.begin(), files.end(), fileNameStr);
            if (it != files.end())
            {
                // If the same name is created again shortly, it returns here
                recentlyLeft.Remember(fileNameStr, corral.get(), (int)t, (size_t)(it - files.begin()), GetTickCount());
                files.erase(it);
                corral->LoadFiles();
                changed = true;
            }
        }
    }

    if (changed)
    {
        // Before SaveConfig pushes the new hidden list — see HideDeletedDesktopFile
        HideDeletedDesktopFile(fileName);
        SaveConfig();
    }
}
