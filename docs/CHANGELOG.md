# Changelog

All notable changes to DexCorral will be documented in this file. Format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased]

### Changed
- A Corral has two shorter menus instead of one long one: right-click a tab (the title bar) for the tab and the Corral settings, or the free space for view, sorting, **Paste** and new Corrals. Right-clicking another tab first brings it forward. **Ctrl+T** adds a tab, **F2** renames the tab when no icon is selected, and **Shift+F10** opens the menu like the Menu key. ([#251](https://github.com/guHe330/DexCorral/issues/251))

- The Appearance window asks where the look goes with one choice instead of three checkboxes: **Just this Corral**, **Apply only what I changed to all Corrals** or **Make all Corrals look like this one**. With one of the last two chosen, the other Corrals show the result while the window is open; it is kept only on **OK**. The preset list shows a small sample of each look. ([#251](https://github.com/guHe330/DexCorral/issues/251))

### Added
- Moving Corrals and dropping onto them say more: edges that line up light up on both Corrals while you move or resize one, a Corral also snaps to the gap two others keep, a rolled-up Corral opens when files rest on it during a drag, and the line under the dragged icons says what the drop will do (**Assign to** a tab, **Move to** or **Copy to** a virtual tab's folder, and how many its filter will hide). ([#251](https://github.com/guHe330/DexCorral/issues/251))
- **Undo Look Change** in the title-bar menu takes back a look given to all Corrals, from the Appearance window or from **Look** in Settings, and puts back every tab's own look. In the Appearance window, holding **Original** shows the look from before, double-clicking a slider resets it, and right-clicking a colour copies its HEX value. ([#251](https://github.com/guHe330/DexCorral/issues/251))
- **Filter by Extension...** in the menu of a virtual tab: it shows only the files with the extensions you list, such as `pdf`, for example to see just the PDFs in `Downloads`. Folders stay visible so you can still open them. ([#249](https://github.com/guHe330/DexCorral/issues/249))

### Added
- **Style Brush** in the title-bar menu carries the look of one Corral onto others: the Corral under the brush shows the look, a click gives it, and **Esc**, a right-click or a click on the source ends it. **Undo Look Change** takes back all of them at once. ([#253](https://github.com/guHe330/DexCorral/issues/253))
- The presets in the Appearance window are tiles: each shows a small Corral in that look, with its header text and icons, over the part of the wallpaper behind the Corral, so a glass look shows what it lets through. Click a tile to load it, **Del** removes an own preset. ([#253](https://github.com/guHe330/DexCorral/issues/253))
- **Eyedropper...** next to each colour in the Appearance window picks a colour from the wallpaper as it shows behind the Corral, with suggestions: the mean colour right behind the Corral and the picture's main colours. ([#253](https://github.com/guHe330/DexCorral/issues/253))

### Fixed
- DexCorral's windows come up in front of every other window and active, without a click: Settings and About from the tray menu, and Appearance, the name prompts and the questions a Corral asks. A Corral's dialogs used to open behind any window above the Corral. ([#251](https://github.com/guHe330/DexCorral/issues/251))

## [1.5.2] - 2026-12-21

### Fixed
- Corrals stay behind application windows after a command from their right-click menu that opens a dialog, such as Delete or Properties, and after you switch to an Explorer window or the desktop. ([#245](https://github.com/guHe330/DexCorral/issues/245))

## [1.5.1] - 2026-12-18

### Fixed
- On displays scaled above 100%, Corral icons could overlap after Explorer restarted until you switched tabs. Corrals now use the monitor's scaling for both icon size and spacing from startup.

## [1.5.0] - 2026-12-07

### Added
- **New Files by Extension...** in the tab menu: a tab can list extensions such as `pdf; docx`, and new desktop files with one of them go straight to that tab instead of the Catch-All. Folders and shortcuts are not sent by extension. ([#179](https://github.com/guHe330/DexCorral/issues/179))

### Changed
- DexCorral recognises the desktop's **Sort by** and **Auto arrange icons** by what they change in Explorer, so they keep working in every Windows language and if a Windows update renumbers them. Auto-arrange keeps the last **Sort by** after Explorer restarts. ([#133](https://github.com/guHe330/DexCorral/issues/133))
- Dropping one Corral on another Corral's title bar asks before it merges them. The Corral you drop onto keeps its place, size, Lock and other settings and takes the tabs of the other one; the desktop icons pushed aside during the drag go back. If you answer No, the dragged Corral returns to where it came from. ([#215](https://github.com/guHe330/DexCorral/issues/215))
- The first Corral after installing is no longer the Catch-All, so new files saved to the desktop stay on the desktop until you choose a Catch-All tab. Existing configurations keep theirs. A new Corral moves the desktop icons beneath it aside instead of covering them. ([#215](https://github.com/guHe330/DexCorral/issues/215))
- The automatic update check, when switched on, also runs every 24 hours while DexCorral runs, not only when Explorer starts. A clock that was set ahead no longer stops it. ([#216](https://github.com/guHe330/DexCorral/issues/216))
- The German texts use "Sie" throughout. The desktop right-click entries and the auto-sort notice follow the app language and use the names of the tray menu. The Appearance, Settings and About windows have **Alt**+letter access keys, and typing the first letter of an entry works again in DexCorral's menus. ([#221](https://github.com/guHe330/DexCorral/issues/221))
- The release packages include the MIT license of nlohmann/json, and the release runs the unit tests before it publishes anything. ([#224](https://github.com/guHe330/DexCorral/issues/224))

### Fixed
- Moving a Corral to a monitor with different scaling rescales its icon spacing, label font, resize grip, scroll arrows and minimum size, and snapping while you drag it across uses its new size. ([#213](https://github.com/guHe330/DexCorral/issues/213))
- **Alt+Enter** opens Properties. Double-clicking the "up" button of a folder tab goes up twice instead of rolling the Corral up. Dragging the first tab by its grip reorders it instead of resizing the Corral, and the scrollbar stays wide while you drag its thumb. Delete, copy, paste and Properties from the keyboard no longer bring all Corrals in front of other windows. An icon can be dragged to the end of a tab. Over a folder icon in a Corral the cursor shows what will really happen (move or copy). Icons dropped on overlapping Corrals go to the one on top, and a drop from some programs no longer adds an unrelated desktop file with the same name. ([#214](https://github.com/guHe330/DexCorral/issues/214))
- The tray icon comes back when Windows recreates the taskbar, and it is sharper. Tray notices use the information icon for good news, wait their turn instead of replacing each other, and a click on one no longer opens an old update page. DexCorral tells you when `config.json` cannot be saved and when it cannot hide the desktop icons. Picking Settings or About again brings the open window to the front, **Show Desktop Icons** is greyed out during Quick-Hide, and an import says how many presets it left out at the limit of 50. ([#216](https://github.com/guHe330/DexCorral/issues/216))
- Out-of-range values in a hand-edited `config.json` (header height, icon opacity, tint, icon spacing, header font size and the defaults for new Corrals) are brought into the range the Appearance window offers, so a Corral can no longer get a header you cannot drag or invisible icons. A colour with the wrong number of digits, such as a 6-digit tab background, falls back to the default. The Settings window no longer shows a Win hotkey from `config.json` without the Win key, and renaming an icon to a name that ends in a dot or a space is refused, as in Explorer. ([#217](https://github.com/guHe330/DexCorral/issues/217))
- Explorer no longer closes at start when your roaming AppData folder has a very long path, and the desktop stays responsive while Windows cannot provide the desktop view yet. ([#218](https://github.com/guHe330/DexCorral/issues/218))
- Folder Corrals sort by type, size and date in every view, notice when a folder right on a drive is renamed, and fill again by themselves when a missing local folder (on a USB drive, say) comes back. A Corral on a drive root gets a title, **Change Folder** keeps a tab name you gave it and opens at the current folder, and a network share that DexCorral is already retrying no longer says to relink it. ([#219](https://github.com/guHe330/DexCorral/issues/219))
- The Details view shows dates in your Windows short date and time format and leaves Size and Date blank for folders, This PC, the Recycle Bin and other items without a value. Long icon names end in "…" instead of a cut line, and rows scroll smoothly under the header instead of popping in. A locked Corral no longer shows its resize grip, the padlock stays visible when header labels are hidden, tab titles no longer run under the reorder grip, and the Details column header no longer covers the side border. Apps without 256 px icons look sharper in Large Icons, and a new Corral finds a free spot even where the gap is only just wide enough. ([#220](https://github.com/guHe330/DexCorral/issues/220))
- Texts point to the right places: the crash notice names the Settings window for the configuration folder, the hotkey message states the real rule, "Corral" is written the same everywhere, and both ways to pick a folder for a Corral give the same error for an invalid one. ([#221](https://github.com/guHe330/DexCorral/issues/221))
- **Cancel** in the Appearance window undoes the icon spacing preview, a rolled-up Corral follows a changed header height, and **Reset to Defaults** and "Make all Corrals look like this one" reach every tab including its header font. Blank tab and preset names are refused. An inline rename with a forbidden character or a name that already exists says so and keeps what you typed. ([#222](https://github.com/guHe330/DexCorral/issues/222))
- The documentation matches the program: a way to hand-edit `config.json` that keeps the edit, the right registry values, setting names and log files on the privacy and technical pages, the missing Corral menu entries and the developer registration steps. ([#223](https://github.com/guHe330/DexCorral/issues/223))
- An icon dragged out of a Corral and dropped on a desktop folder, an app or the Recycle Bin goes to it, as on the desktop itself: the file moves into the folder, opens with the app or is recycled. Dropped on a document or on empty desktop, it still returns to the desktop at that spot. ([#226](https://github.com/guHe330/DexCorral/issues/226))
- If `config.json` cannot be read and cannot be kept as `config.corrupt.json` either, DexCorral says so and saves nothing until the copy can be made; before, the notice claimed it had been kept and the next save wrote over it. **Pause** puts the icons of tabs that were not showing on free spots beside their Corral instead of stacking them in its middle. ([#226](https://github.com/guHe330/DexCorral/issues/226))
- A folder Corral keeps noticing changes after its folder is deleted and made again, and fills at once when the drive that holds its folder is plugged in. A Details view can no longer be made so short that its column header is cut off, and closing a Corral while a rename is open no longer upsets the Corral order. Older icons without transparency no longer show their black parts as see-through. ([#226](https://github.com/guHe330/DexCorral/issues/226))
- An icon that was selected on the desktop before you put it into a Corral no longer stays selected there, and neither do icons inside Corrals caught by a **Shift** range selection, so **Delete** or **Enter** cannot reach them. ([#231](https://github.com/guHe330/DexCorral/issues/231))
- Update notices and the other tray balloons wait their turn like the startup notices, and a notice at sign-in is no longer lost when the taskbar comes up. **Show Desktop Icons** is greyed out during Quick-Hide in the Corral menu too. A `config.json` that another program held open at start is no longer written over with an older state once it can be read. ([#231](https://github.com/guHe330/DexCorral/issues/231))
- Double-clicking the "up" button one folder below the top no longer rolls the Corral up. A file dragged out of a Corral onto a folder, app or Recycle Bin icon in another Corral, or onto a folder Corral, goes there as the cursor showed. A right-drag onto a folder Corral keeps its menu, a slow-click rename survives a folder change, and Sort By Type no longer reads every file of a folder on a share. ([#231](https://github.com/guHe330/DexCorral/issues/231))
- A per-user `--register` that could not start DexCorral no longer also says it is running. ([#231](https://github.com/guHe330/DexCorral/issues/231))
- Corrals come back where you arranged them for the monitors that are connected. A Corral on a monitor left of or above the main one no longer jumps to the middle of the main monitor at every start, and one from a monitor that is gone no longer opens off the screen. Hover reveal expands the right way on every monitor, sorting the desktop icons keeps them on the main monitor, and the auto-sort notice appears on the monitor of the pointer at its scaling. ([#209](https://github.com/guHe330/DexCorral/issues/209))
- The portable package registered just for you now starts DexCorral right away and at every sign-in; before, it never started on its own. `--unregister` ends the start at sign-in too, so the Start Menu's **Unregister** really stops DexCorral. An all-users registration asks for Administrator rights instead of failing, which also makes the Start Menu entries of an all-users install work. Setup no longer stops at a question in a silent install (`/VERYSILENT /SUPPRESSMSGBOXES`), the uninstaller asks about keeping your configuration before it stops Explorer, and an uninstall that does not keep it also removes your settings in the registry. Setup refuses Windows on Arm, which the Explorer extension cannot run on. ([#210](https://github.com/guHe330/DexCorral/issues/210))
- Icons inside Corrals can no longer be selected on the desktop by the keyboard. **Ctrl+A** followed by **Delete** used to send them to the Recycle Bin together with the visible ones. A rolled-up Corral ignores keys and the mouse wheel for the icons it does not show, and **F2** renames only a selected icon. ([#211](https://github.com/guHe330/DexCorral/issues/211))
- Sorting a folder Corral by a column keeps the selection on the files you selected; before, it stayed on the same positions, so **Delete** could hit other files. A reload of the Corral keeps the selection too, and Copy, Cut and Properties no longer reload it. ([#212](https://github.com/guHe330/DexCorral/issues/212))

## [1.4.0] - 2026-11-26

### Added
- Presets of your own: **Save as...** in the Appearance dialog stores a look under a name. The same dialog loads a shipped or own preset for one Corral, and the settings window exports and imports your presets as a file. ([#167](https://github.com/guHe330/DexCorral/issues/167))
- **Look** in the settings window: six ready-made looks (Automatic, Classic Blue, Light Glass, Dark Glass, Graphite, Compact). Choosing one shows it on an example Corral next to the window; **OK** puts it on every Corral and uses it for new ones. ([#164](https://github.com/guHe330/DexCorral/issues/164))
- **Windows accent color** in the Appearance dialog: a tab can take its background from the accent colour set in Windows and follows it when it changes, without a restart. The tab keeps its own transparency, and its header text turns black or white for contrast. ([#159](https://github.com/guHe330/DexCorral/issues/159))
- **Undo Last Move** in the right-click menu of every Corral takes back a move or resize: the Corral returns to where it was, and so do the desktop icons it pushed out of the way. An icon you have moved by hand since stays where you put it. It goes back up to ten steps and forgets them at sign-out. ([#154](https://github.com/guHe330/DexCorral/issues/154))

### Changed
- A new look for the dialogs and menus: light or dark like Windows (or as chosen under **Windows and menus** in the settings window), rounded buttons, check boxes and sliders in the accent colour, roomier menus. The Appearance dialog is split into three pages (Background, Header, Icons) and is a good third shorter. With a high-contrast theme Windows draws everything as before. ([#168](https://github.com/guHe330/DexCorral/issues/168))
- A Corral on a network folder shows "Connecting..." while the first check of its share is still running, instead of looking like an empty folder. ([#162](https://github.com/guHe330/DexCorral/issues/162))

### Fixed
- A file that was deleted while DexCorral was not watching could empty every Corral after the one it was in, at the next start. ([#182](https://github.com/guHe330/DexCorral/issues/182))
- With the Desktop on a share or drive that is not reachable at sign-in, the Corrals no longer forget their icons. ([#182](https://github.com/guHe330/DexCorral/issues/182))
- A `config.json` that another program holds open for a moment at start is waited for, instead of being replaced by the backup. ([#182](https://github.com/guHe330/DexCorral/issues/182))
- After you deleted the last Corral, a new default Corral no longer appears at every sign-in. ([#182](https://github.com/guHe330/DexCorral/issues/182))
- A network folder that is disconnected no longer freezes all Corrals: when the folder reports a change, DexCorral first asks in the background whether the share still answers, and stopping the folder watch no longer waits for it. ([#183](https://github.com/guHe330/DexCorral/issues/183))
- The question after **Delete Corral** or **Close Tab** brought every Corral in front of the open windows for as long as it was shown. ([#195](https://github.com/guHe330/DexCorral/issues/195))
- The same for the name prompt of a new Corral, **Rename Tab**, the Appearance window and the folder picker of a folder tab. ([#197](https://github.com/guHe330/DexCorral/issues/197))
- Explorer could stop responding when a network share went away shortly before you opened a folder or file in its tab, opened a menu on it or dragged from it. DexCorral now asks the share first, in the background, whenever its last answer is older than two seconds. ([#191](https://github.com/guHe330/DexCorral/issues/191))
- A Corral on a network folder no longer asks its share every ten seconds, which could keep a NAS from going to sleep. A share that answers is asked only when you do something in the Corral, move the pointer over it, or the folder reports a change. ([#193](https://github.com/guHe330/DexCorral/issues/193))
- A new Corral could appear on top of another one: when the nearest free place was more than about one Corral away, or, with **Create New Corral** from a Corral's menu, on top of that Corral. It now takes the nearest free place on the monitor, however far, and overlaps only when the monitor has none. ([#198](https://github.com/guHe330/DexCorral/issues/198))
- **Close Tab** showed the icons of the closed tab under the title of the next one. ([#183](https://github.com/guHe330/DexCorral/issues/183))
- A file dropped on a Corral's header could land on an icon scrolled out of view beneath it. ([#183](https://github.com/guHe330/DexCorral/issues/183))
- In a folder tab, a click that moved a few pixels could drop a file onto itself, starting a program with itself as argument. ([#183](https://github.com/guHe330/DexCorral/issues/183))
- A drop on an icon that takes no drops (a document) is now a drop into the tab instead of being lost. ([#183](https://github.com/guHe330/DexCorral/issues/183))
- Renaming an icon to a name with `\` or `/` moved the file to another folder; such names are refused now. ([#183](https://github.com/guHe330/DexCorral/issues/183))
- The Windows context menu of an icon acts on the whole selection, and its submenus (**Send to**, **Open with**) are filled. ([#183](https://github.com/guHe330/DexCorral/issues/183))
- Dragging a Corral onto one that has a dialog open no longer merges the two. ([#183](https://github.com/guHe330/DexCorral/issues/183))
- A detached folder tab follows its folder again. ([#183](https://github.com/guHe330/DexCorral/issues/183))
- A very long path to the roaming AppData folder ended Explorer when DexCorral loaded. ([#184](https://github.com/guHe330/DexCorral/issues/184))
- Moving the Desktop folder (switching OneDrive backup on or off) no longer throws the files out of their Corrals. ([#184](https://github.com/guHe330/DexCorral/issues/184))
- **Show Desktop Icons** switched off is kept when DexCorral starts before the desktop is ready. ([#184](https://github.com/guHe330/DexCorral/issues/184))
- Quick-Hide no longer fires on a double-click that began on a window above the desktop, such as its close button. ([#184](https://github.com/guHe330/DexCorral/issues/184))
- A `QuickHideHotkey` of Shift plus a key in `config.json` is refused, as in the settings window: it took that key away from every program. ([#184](https://github.com/guHe330/DexCorral/issues/184))

## [1.3.0] - 2026-11-18

### Added
- **Pause DexCorral** in the tray menu: hides every Corral and shows all icons as ordinary desktop icons, without restarting Explorer. Choosing it again brings everything back as it was. The pause is kept across sign-out and restart. ([#50](https://github.com/guHe330/DexCorral/issues/50))
- A settings window, opened with **Settings...** in the tray menu. It holds the language, the automatic update check, a field that captures the Quick-Hide hotkey when you press the keys, a switch for debug logs and a button for the config folder. The hotkey and debug logging no longer need `config.json` edited by hand, and both apply without signing out. ([#78](https://github.com/guHe330/DexCorral/issues/78))
- A virtual Corral can show a folder on the network, a share or a mapped network drive; these were refused before. Whether the share answers is checked in the background, so a NAS that is switched off does not make the other Corrals hang: the Corral shows "Folder unavailable" and fills again by itself when the share is back. A network folder is also read again once a minute, because many network devices do not report changes. ([#60](https://github.com/guHe330/DexCorral/issues/60))

### Changed
- The tray menu is shorter: **Language**, **Check for Updates Automatically** and **Open Config Folder** moved into the settings window. ([#78](https://github.com/guHe330/DexCorral/issues/78))

### Fixed
- Right-clicking a Corral or an icon in it brought every Corral in front of the open windows for as long as the menu was shown. Corrals now stay behind other windows while their menu is open, and a click on an icon no longer makes a Corral flash in front of a window for a moment. ([#145](https://github.com/guHe330/DexCorral/issues/145))
- While an icon was being renamed, its Corral changed its look: the title jumped to the left, the other tabs disappeared, and transparency, border and selection were gone. The Corral now stays as it is, and only the name field appears over the label. ([#146](https://github.com/guHe330/DexCorral/issues/146))

## [1.2.0] - 2026-11-15

### Added
- Icons in a normal Corral can be dragged into other applications and Explorer windows, as from the desktop: drop one on a terminal to paste its path, or on an editor to open it. A multi-selection travels as a whole. Dropping on the desktop, on another Corral or on a tab works as before. ([#83](https://github.com/guHe330/DexCorral/issues/83))

### Changed
- A virtual Corral no longer loads every icon again when something in its folder changes. Files that did not change keep their icons, so a change in a large folder is picked up much faster and Corrals stall for a shorter time while it happens. ([#129](https://github.com/guHe330/DexCorral/issues/129))
- Debug logs no longer grow without limit. With `DebugLogging` left on, each log file is started again once it passes 2 MB, and the previous one is kept as `<name>.log.old`. ([#122](https://github.com/guHe330/DexCorral/issues/122))
- The configuration file is written once after a burst of changes, such as dragging a column edge or switching tabs repeatedly, instead of once per step. It is still written before sign-out and shutdown. A write that fails, for example because `config.json` is read-only, now leaves a line in the debug log instead of being lost silently. ([#130](https://github.com/guHe330/DexCorral/issues/130))
- Dragging a Corral, unrolling a rolled-up one and the Quick-Hide fade use less CPU: a Corral was redrawn completely on every step although nothing in it had changed, in places twice. ([#98](https://github.com/guHe330/DexCorral/issues/98))
- DexCorral never noticed a change of the display setup while it was running: a new resolution, a monitor added or removed. Corrals kept their old pixel positions, the list of monitors stayed as it was at sign-in, and the tray icon was not restored when the taskbar was recreated. These notifications now arrive. After a resolution change a Corral keeps its relative place on its monitor, and a Corral whose monitor is gone moves to the primary one. ([#112](https://github.com/guHe330/DexCorral/issues/112))
- DexCorral now remembers one arrangement of Corrals for each set of connected monitors and their resolutions, instead of one position per monitor. Corrals that wait on the primary monitor while their own is disconnected can be rearranged there without losing their home: they return when the monitor comes back, and the next time it is missing they take the places you gave them. They are placed beside the Corrals that are already there where there is room. Going back to an earlier resolution restores the arrangement you had at that resolution; a Corral no longer changes its size with the resolution, only with the display scaling. A Corral gets a new home monitor only when you drag it there while its own monitor is connected. Existing positions are carried over. ([#141](https://github.com/guHe330/DexCorral/issues/141), [#132](https://github.com/guHe330/DexCorral/issues/132))

### Fixed
- A Corral that moved to the primary monitor because its own monitor was disconnected was stretched to the proportions of the primary monitor: from a small second screen to a 4K one it could come out taller than the screen. It now keeps its size and only takes the same relative place. A Corral that hangs over the edge of its monitor also no longer creeps a step further each time its monitor is disconnected and comes back. ([#141](https://github.com/guHe330/DexCorral/issues/141))
- A click or double-click on the header of a Corral counted as moving it. For a Corral that waits on the primary monitor because its own monitor is disconnected, unrolling it with a double-click was enough to make the primary monitor its new home, and it no longer returned. A Corral is now only moved, resized or merged into another one once the mouse has travelled a few pixels with the button held, as in Windows itself. ([#141](https://github.com/guHe330/DexCorral/issues/141))
- A Corral whose monitor was disconnected moved to the primary monitor and stayed there when its monitor came back, because the move itself was recorded as the Corral's new home. A Corral now returns to its monitor and to its place there. Its home only changes when you drag or resize it yourself. ([#132](https://github.com/guHe330/DexCorral/issues/132))
- DexCorral stopped noticing new and deleted desktop files for the rest of the session when the desktop folder became unavailable or was moved, for example when OneDrive backup of the desktop was switched on or off. The desktop watch now starts again by itself and follows the desktop to its new folder. When many files changed at once and Windows could not report them all, those changes were lost; DexCorral now compares the folder with what it knew and catches up. ([#134](https://github.com/guHe330/DexCorral/issues/134))
- While DexCorral was busy, for example saving its configuration on a slow or OneDrive desktop or reloading a large virtual Corral, the mouse could stutter everywhere in Windows. If that happened often enough, Windows switched off DexCorral's mouse handling without notice, and scrolling in Corrals and double-click Quick-Hide stopped working until Explorer was restarted. The mouse handling now runs separately and no longer waits for anything. ([#108](https://github.com/guHe330/DexCorral/issues/108))
- Renaming an icon inside a Corral could rename a different file when the folder changed while the name was being edited, for example a download finishing in a virtual Corral. The rename now always applies to the file whose name was being edited, and a failed rename shows its message once instead of twice. ([#84](https://github.com/guHe330/DexCorral/issues/84))
- New desktop files went into whichever tab of the catch-all Corral happened to be in front, and were lost to the catch-all entirely when that tab was a virtual folder. They now always go into the catch-all tab. With catch-all switched off, new files stay on the desktop instead of being pulled into the first Corral. ([#86](https://github.com/guHe330/DexCorral/issues/86))
- A virtual Corral could miss files when several arrived at once, for example when an archive was extracted into its folder: it showed the first and ignored the rest until something else changed. It now reloads once the folder has been quiet for a moment and shows all of them. ([#88](https://github.com/guHe330/DexCorral/issues/88))
- The automatic update check counted a failed attempt as the day's check. Because it runs at sign-in, often before the network is up, a PC that is started once a day could go without a successful check indefinitely. A failed automatic check is now retried once after five minutes, and only a successful one starts the 24-hour wait. ([#90](https://github.com/guHe330/DexCorral/issues/90))
- With `DebugLogging` on, a desktop item with a very long name or path could end Explorer: the log line did not fit its buffer, and Windows treats that as a fatal error. Log lines that are too long are now cut off instead. ([#92](https://github.com/guHe330/DexCorral/issues/92))
- **New DexCorral** and **New Virtual DexCorral** appeared in the right-click menu of every folder window and of the Open and Save dialogs of other programs, where they did nothing useful. They are now offered on the desktop only, and DexCorral is no longer loaded into other programs for it. ([#94](https://github.com/guHe330/DexCorral/issues/94))
- A colour in a hand-edited `config.json` that is not a valid hex value (for example `#zz0000`) made a Corral paint in an arbitrary colour. Such a value is now replaced by the default when the file is loaded. ([#96](https://github.com/guHe330/DexCorral/issues/96))
- A Corral dragged to a monitor with a different display scaling kept the icon size and spacing of the old monitor, under a header that had already changed size. The Corral now adapts completely: its size, icons, spacing and text follow the new scaling. ([#100](https://github.com/guHe330/DexCorral/issues/100))
- DexCorral now stays loaded in Explorer for as long as Explorer runs. In a "just me" install Windows was free to unload it again after the start, which would have frozen the desktop for several seconds and could crash Explorer. Closing Explorer no longer does work that is unsafe while a program exits. ([#104](https://github.com/guHe330/DexCorral/issues/104))
- A file in a Corral dropped out of it when a program replaced the file instead of changing it: an installer rewriting its desktop shortcut, or an editor that saves by writing a new file and renaming it into place. The file ended up loose on the desktop or in the catch-all. It now keeps its Corral, tab and position. ([#106](https://github.com/guHe330/DexCorral/issues/106))
- A selected icon could not be dragged by its label: pressing the mouse button there did nothing, and the rename box opened after a moment even while the button was still held. The icon can now be dragged from its label like from its picture, and the slow second click that renames only counts once the button has been released without a drag. ([#114](https://github.com/guHe330/DexCorral/issues/114))
- **Auto arrange icons** in the desktop's View menu did not survive a restart of Explorer or a sign-out: DexCorral handles that setting itself and kept it only in memory. It is now remembered. ([#116](https://github.com/guHe330/DexCorral/issues/116))
- Dropping something onto an icon inside a Corral ignored the keyboard and the mouse button: Ctrl, Shift and a right-button drag all behaved like a plain drop. They now work as on the desktop, for example Ctrl to copy into a folder instead of moving, or a right-drag for the menu with Copy, Move and Create shortcut. ([#118](https://github.com/guHe330/DexCorral/issues/118))

## [1.1.2] - 2026-11-04

### Fixed
- Dragging an icon on the desktop could crash Explorer, for example after moving an icon out of a Corral and back in. DexCorral registered its desktop drop handler from a background thread of Explorer, and once that thread ended the next drag crashed. The handler is now always registered on the desktop's own thread. ([#81](https://github.com/guHe330/DexCorral/issues/81))

## [1.1.1] - 2026-10-21

### Fixed
- Opening a file from another program, such as Ctrl+clicking a file link in a terminal, could start an extra copy of DexCorral in a helper Explorer process. Each copy added its own tray icon, and when it ended the crash guard took it for a crash and paused DexCorral. Only the Explorer that runs the desktop starts DexCorral now. ([#79](https://github.com/guHe330/DexCorral/issues/79))

## [1.1.0] - 2026-10-11

### Added
- A DexCorral that is already installed now pauses itself when **Stardock Fences** is installed or loaded in Explorer at start: no Corrals, all icons on the desktop, the layout saved. It explains why, and starts normally again at the first sign-in after Fences has been uninstalled. If Fences is started while DexCorral is running, DexCorral says so once; it cannot step aside until the next sign-in. ([#70](https://github.com/guHe330/DexCorral/issues/70))
- DexCorral now declines to install next to **Stardock Fences**. The two programs both take over the desktop icon view; with Fences running, the icons DexCorral hides reappear and are drawn twice. Setup stops with an explanation before writing anything, `DexCorral.exe --register` refuses as well, and `--check-conflicts` reports the result as exit code 3. DexCorral never touches Fences itself. ([#68](https://github.com/guHe330/DexCorral/issues/68))
- `DexCorral.exe --reset-guard` clears the crash guard's memory, for scripts and support. ([#66](https://github.com/guHe330/DexCorral/issues/66))
- DexCorral now respects the Windows **Animation effects** setting (Settings > Accessibility > Visual effects). With it off, the hover fade, the unrolling of a rolled-up Corral and the Quick-Hide fade jump straight to their end state. ([#58](https://github.com/guHe330/DexCorral/issues/58))
- **Reset to Defaults** in the Appearance dialog sets every setting back to the look a new Corral gets. ([#56](https://github.com/guHe330/DexCorral/issues/56))
- Tray menu: **User Manual** opens the manual in your browser, and **Open Config Folder** opens `%APPDATA%\DexCorral`, where `config.json`, its backup and the debug logs live. ([#49](https://github.com/guHe330/DexCorral/issues/49))
- **Expand on Hover** in a Corral's context menu. Uncheck it and that Corral, when rolled up, stays rolled up until you double-click its title bar instead of opening whenever the mouse rests on it. On by default. ([#47](https://github.com/guHe330/DexCorral/issues/47))
- An optional global hotkey for Quick-Hide. There is none by default; set one as `QuickHideHotkey` in `config.json`, for example `"Ctrl+Alt+H"`. While it is active the tray menu shows it on the **Quick-Hide Everything** line, as `Strg+Alt+H` in German. ([#45](https://github.com/guHe330/DexCorral/issues/45), [#72](https://github.com/guHe330/DexCorral/issues/72))
- Keyboard: Ctrl+Tab and Ctrl+Shift+Tab (or Ctrl+PgDn / Ctrl+PgUp) switch tabs, and PageUp / PageDown scroll a Corral by a screenful. ([#45](https://github.com/guHe330/DexCorral/issues/45))
- **Sort By** for normal Corrals: sort a tab's icons once by name or by type. The order stays yours to rearrange afterwards. Virtual tabs now offer their Sort By submenu in the icon views as well, not only in Details. ([#43](https://github.com/guHe330/DexCorral/issues/43))
- Icons can be moved between tabs. Drag them onto a tab, in the same Corral or another one, or use the new **Move to Tab** submenu in the icon context menu. A drag from the desktop or an Explorer window that rests on a tab brings that tab forward, so a drop is no longer limited to the tab a Corral happens to be showing. ([#37](https://github.com/guHe330/DexCorral/issues/37))

### Changed
- The crash guard is stricter and no longer gives up on its own. Two Explorer crashes within two minutes of DexCorral starting now pause it (it took three before), and it stays paused across restarts until you choose **Resume DexCorral**; it used to try again by itself after one login, which could repeat the crashes indefinitely. A dialog explains what happened, and the guard's decisions are logged to `guard.log`. ([#66](https://github.com/guHe330/DexCorral/issues/66))
- After repeated Explorer crashes DexCorral now goes into a real **standby** instead of the old safe mode: no Corrals are shown, every icon is back on the desktop, and the saved layout is left untouched. The old safe mode kept the Corrals on screen with their icons doubled on the desktop. **Resume DexCorral** in the tray menu brings everything back without signing out. ([#64](https://github.com/guHe330/DexCorral/issues/64))
- The three checkboxes at the bottom of the Appearance dialog say what they do: save the style as the default for new Corrals, apply only what you changed to all Corrals, or make all Corrals look like this one. ([#56](https://github.com/guHe330/DexCorral/issues/56))
- **About** is a proper dialog now: icon, version, copyright, the license in one sentence, and buttons for the website, the GitHub project and the full GPL text. It was a message box with three paragraphs of license boilerplate and addresses you could not click. ([#54](https://github.com/guHe330/DexCorral/issues/54))
- Double-clicking the tray icon now toggles Quick-Hide, the same as double-clicking the desktop. It used to toggle only the native desktop icons; that is still available as **Show Desktop Icons** in the menus. ([#52](https://github.com/guHe330/DexCorral/issues/52))
- **Create New Corral** and **Add Tab** ask for the name right away instead of leaving a "New Corral" or "New Tab" to be renamed through the menu. Esc keeps the default name. The rename dialog is now titled "Rename Tab", which is what it does. ([#41](https://github.com/guHe330/DexCorral/issues/41))
- The **Close Tab** and **Delete Corral** confirmations now say what happens next: the icons go back to the desktop and no files are deleted, or, for a virtual tab, that its folder is left alone. Close Tab also names the tab. ([#39](https://github.com/guHe330/DexCorral/issues/39))
- **Remove from Corral** acts on all selected icons when the one you right-clicked is part of a selection, and is no longer offered on virtual tabs, where it did nothing. ([#37](https://github.com/guHe330/DexCorral/issues/37))

### Removed
- The **Hide shortcut arrows** option. No menu led to it any more, so it could not be switched on or off, while the manual still asked you to turn it off before uninstalling. It changed a Windows-wide setting and restarted Explorer, neither of which is a desktop organizer's business. The manual says how to bring the arrows back by hand if an early version hid them. ([#31](https://github.com/guHe330/DexCorral/issues/31))

### Fixed
- Files in a virtual Corral could not be dragged out of it: the drag did nothing, whether aimed at an Explorer window, the desktop, an application or another Corral. They are now dragged like files from an Explorer window, a multi-selection as a whole. ([#62](https://github.com/guHe330/DexCorral/issues/62))
- Dropping an icon on a Corral that was showing a virtual tab took it out of its own Corral and added it nowhere. That drop is now refused. ([#35](https://github.com/guHe330/DexCorral/issues/35))
- Dragging one icon of a multi-selection moved only that icon. The whole selection now travels with it: to another Corral, out to the desktop (laid out side by side from the drop point), or to a new position in the same Corral. ([#35](https://github.com/guHe330/DexCorral/issues/35))
- Dragging a file or folder from an Explorer window onto a Corral did nothing, although the cursor said it would. It now gets a shortcut on the desktop, and that shortcut joins the Corral; the original stays where it is. ([#33](https://github.com/guHe330/DexCorral/issues/33))
- Virtual tabs ignored drops while showing an accepting cursor. A virtual tab now takes a drop the way its folder does in Explorer, moving or copying the files into it. ([#33](https://github.com/guHe330/DexCorral/issues/33))
- A drag that mixed desktop files with desktop shortcuts added only the files. ([#33](https://github.com/guHe330/DexCorral/issues/33))
- A drop the Corral cannot take now shows the no-drop cursor. ([#33](https://github.com/guHe330/DexCorral/issues/33))
- A `config.json` that could not be read, for example after a hand edit with a stray comma, used to be replaced by an empty configuration without a word, taking every Corral, tab and style with it. DexCorral now keeps a `config.bak` of the last configuration that loaded cleanly and falls back to it, sets the unreadable file aside as `config.corrupt.json`, and shows a tray notification. ([#29](https://github.com/guHe330/DexCorral/issues/29))
- The configuration file is now opened by its Unicode path when loading, as it already was when saving. Loading went through the ANSI code page, which cannot represent every profile path, so an account with such a name could start from a default layout on every login.

## [1.0.29] - 2026-09-27

### Fixed
- Deleting an icon from a corral could leave a ghost of it on the desktop, most often on OneDrive-backed desktops. The icon "jumped out" of the corral, and deleting the ghost failed with "item not found". A deleted file now stays hidden until Explorer has dropped it, and Explorer is told about the deletion directly. ([#27](https://github.com/guHe330/DexCorral/issues/27))
- When the desktop hook hit an error it could pass a message to Explorer a second time, even though Explorer had already started processing it, which could corrupt the desktop view. Errors raised inside Explorer's own code are no longer caught and blamed on the hook. They now behave as they would without DexCorral, and the log names where they came from. ([#27](https://github.com/guHe330/DexCorral/issues/27))

## [1.0.28] - 2026-09-03

### Added
- **Per-user installation.** The installer's first page now asks whether to install for all users or for the current account only. A per-user install goes to `%LOCALAPPDATA%\Programs\DexCorral`, registers entirely under `HKCU` and needs no Administrator rights, so DexCorral can be used on a PC where you do not have admin. An all-users install behaves as it always did.
- `DexCorral.exe --register` and `--unregister` take `--scope=user` or `--scope=machine`. Without one, the scope is inferred from whether the binary sits under `Program Files`. `--scope=machine` without elevation now stops with an explanation instead of failing partway through registration.
- `DexCorral.exe --cleanup-legacy` removes the scopeless registry layout written by 1.0.27 and earlier. The installer runs it on all-users upgrades; portable users run it once themselves.
- `--register` records `InstallDir`, `InstallScope` and `Version` under `Software\DexCorral`, which is how Setup detects an install of the other kind.

### Fixed
- On an all-users install, the "start at login" entry and the language setting were written to `HKCU` while Setup ran elevated, so they landed in the profile of whoever answered the UAC prompt rather than the account being installed for. On a PC with more than one user, DexCorral then never started at login for anybody else. Both now go to `HKLM` for an all-users install and apply to every account. This was the main reason installing and uninstalling across several accounts on one machine misbehaved.
- Installing or uninstalling as an administrator could kill and restart `explorer.exe` in every logged-on user's session, blanking other people's desktops. The restart is now limited to the session Setup is running in.
- A second user on a machine-wide install never received a `Run` entry at all, and so depended entirely on the `HKLM` load vectors.

### Changed
- Registration never writes through `HKEY_CLASSES_ROOT` any more. An `HKCR` write lands in `HKLM` if the key exists there and in `HKCU` otherwise, which made the effective scope depend on history rather than intent. Everything now goes to `Software\Classes` under an explicit root.
- The two install modes are mutually exclusive and Setup enforces it. They share one CLSID, and because `HKCU\Software\Classes` shadows `HKLM\Software\Classes`, a per-user install would otherwise silently take precedence for that account, leaving it on a different version than the rest of the PC with nothing to indicate it. Installing for yourself over an all-users install offers to remove that one first; installing for all users lists any per-user installs it can find and asks whether to continue.
- An uninstall now only removes what its own mode created, so removing a per-user install cannot break a machine-wide one that other accounts still use.
- The language chosen at install time is read from `HKCU` first and `HKLM` second, so one all-users install sets the default for every account while the tray menu's per-user choice still wins.
- New "Plays nicely with animated desktops" section shows Corrals over a running Lively wallpaper (Matrix Rain Customizeable, courtesy of Lively).
- Screenshots re-taken; the hero image is wider, the title now sits above it, and the tabs animation was dropped.

## [1.0.27] - 2026-09-02

### Security
- Releases now publish a SHA-256 for the installer and the portable zip, and both artifacts carry a GitHub build provenance attestation tying them to the workflow run and commit that built them. The binaries are still unsigned, so SmartScreen still warns and reports an unknown publisher; this at least makes a download checkable instead of something you have to take on trust. Verify with `Get-FileHash`, or with `gh attestation verify <file> --repo guHe330/DexCorral`.

### Changed
- The unsigned-binaries note in the README, the User Manual and the portable readme now points at those checks instead of just telling you to click through the SmartScreen warning.
- README restructured: features are grouped with the screenshots that show them, and quick-hide (double-click the desktop to hide every icon and Corral, with per-Corral opt-out) is documented there and in the portable readme for the first time.
- Documentation throughout dropped em dashes and hard-wrapped paragraphs.

## [1.0.25] - 2026-09-02

### Added
- **Language** submenu in the tray menu switches the interface language while the app is running, with no restart, no editing `config.json`. It overrides the installer's choice, and for the portable package it is the only way to change the language, since nothing writes one at install time. The choice also applies to `DexCorral.exe`'s own registration dialogs. Names already given to Corrals and tabs keep their wording, being your text rather than the app's.
- The User Manual now documents everything DexCorral writes outside its own folder: every registry key, why it exists, and whether the uninstaller removes it. The uninstall notes and the portable package's readme point at it, and the portable instructions now cover the registry rather than stopping at "delete the folder".

### Fixed
- Uninstalling no longer leaves `HKCU\Software\DexCorral` behind. The installer deleted the language value it had written, but the safe-mode counters are written later, from inside Explorer, so the key survived with them still in it. The whole key now goes.

## [1.0.24] - 2026-08-31

### Added
- **Lock Position** in a Corral's context menu freezes it where it is: no mouse move, no mouse resize, and a small padlock in the title bar to say so. Tabs, roll-up and the per-monitor position memory all keep working. Aimed at the Corral that lives where you drop files. An accidental title-bar drag also shoves the desktop icons underneath it around, with no undo.
- Keyboard support in Corrals, matching Explorer: arrow keys move the selection, Home/End jump to the first/last icon, Esc clears it, and type-ahead jumps to a name. Delete, Enter, Alt+Enter and Ctrl+C/X/V run the shell's own verbs, so confirmations, the Recycle Bin and Explorer's undo all apply. F5 reloads, the Menu key opens the context menu, Backspace goes up a folder.
- Multi-select in Corrals: Ctrl+click, Shift+click, Ctrl+A, Shift+arrows, and a drag-out selection rectangle. Commands act on the whole selection in one shell call, so a multi-file delete is a single undo step.
- German: the whole interface is available in German. The installer asks which language you want and the app follows that choice. Anything a translation misses falls back to English rather than showing blank.
- Text opacity in the Appearance dialog: **Header label** fades a tab's title, **Icon label** fades the icon captions. Both go all the way to invisible, and both fade back in when you point at the Corral, so text set to 0% is hidden at rest rather than gone for good.
- GitHub issue forms for bug reports, feature requests, and multi-monitor test reports.
- Contributing guide gains a "Testing is a contribution" section naming the untested territory: multiple monitors, mixed DPI, unusual display hardware, and large desktops.

### Changed
- All four ways of creating a Corral now place it the same way: the desktop right-click uses the point you clicked (it used to ignore it and tile from the top-right), a Corral's own menu and the tray now avoid overlapping existing Corrals. Placement seeks the nearest free spot, capped so a crowded desktop puts the Corral where you asked rather than across the monitor. Desktop icons are deliberately not avoided; they are pushed out from under a Corral as before.
- Every opacity slider now sits together in the Appearance dialog's **Opacity** section, each one directly under what it affects.
- DexCorral now requires Windows 11 (build 22000 or newer). Windows 10 is end of life and there is no machine to test it on, so the installer and `--register` refuse to run below that build. `--register --force` overrides the check, unsupported and untested.
- Downloads are named after their version (`Portable_DexCorral_<version>.zip`), so packages from different releases stay distinguishable once downloaded.
- Release notes show the real download sizes instead of a hand-maintained figure that had drifted from reality.
- Vendored nlohmann/json bumped from 3.11.3 to 3.12.0; the SBOM records the new version and checksum.
- Documentation trimmed: the README is a short overview that points at the manual instead of repeating it, and changelog entries are now brief user-facing lines rather than symbol-level detail.

### Fixed
- New Corrals no longer appear behind the ones already on the desktop, and the Corral you interact with is raised above its neighbours instead of being sunk below them. Corrals still sit below ordinary windows as a group; they now have a sensible order *within* that group, so a click on an overlapped Corral acts on the one you clicked.
- New Corrals are DPI-scaled. The default 300x200 was raw pixels while everything drawn inside scaled with the monitor, so a new Corral came out undersized on high-DPI displays.
- Hover-expanding a rolled-up Corral now waits for a short dwell, and only one Corral may be hover-expanded at a time. An exposed sliver of a neighbouring Corral no longer opens itself while you travel to another.
- Upgrading no longer fails with "cannot replace `DexCorralHook.dll`". The installer used to restart Explorer *before* copying the new files, so a fresh Explorer could load the old extension again and lock the file mid-copy. It now moves the old DLL aside first (Windows allows renaming a file that is still loaded), copies onto the freed name, and restarts Explorer afterwards. The moved-aside copy is deleted in the same pass, once Explorer has restarted and released it; anything still held falls back to deletion at the next reboot.
- Resizing a corral no longer stalls part-way. A corral sits behind everything else, and Windows stops sending a background window mouse messages the moment the pointer leaves it, so any drag that outran the frame, or that snapped an edge out from under the pointer, silently froze. Resizing, moving and details-column dragging now follow the pointer wherever it goes.
- Diagonal resizing works. The corner grab zones were a 6×6 pixel target, smaller than the grip drawn in the bottom-right corner; the bottom corners now match the grip and the top corners are twice as wide.
- A black header font is no longer invisible. Header text is very slightly softer as a result, and now renders correctly over any wallpaper.

### Security
- The update check only ever opens a DexCorral release page. It reads the release address from GitHub's API and previously handed whatever came back straight to Windows to open; it is now checked against the project's own repository first, and anything else falls back to the releases page. A tampered API response can no longer make DexCorral open an arbitrary link or local path.
- The release build pins every GitHub Action it uses to an exact revision, so a change made upstream cannot alter the build that produces a release without that change being reviewed first.
- A new CI check guards all three of the above on every push, so a later change cannot quietly undo them.
- Every release now ships a machine-readable bill of materials (`DexCorral_<version>_sbom.cdx.json`, CycloneDX) listing what DexCorral is built from, with a checksum for each component, so you can check what is inside a build without taking our word for it. The build verifies that the bundled JSON library still matches its recorded checksum and that the document describes the version actually being released, and a weekly job watches for new upstream releases.
- The test framework is now fetched by content hash rather than by tag, so a build cannot silently pick up a different version than the one it was checked against.

## [1.0.23] - 2026-08-31

Tagged but never released: the release build refused it because the bill of materials still named 1.0.22. The same changes shipped as 1.0.24 that day.

## [1.0.22] - 2026-08-27

### Added
- Header opacity is now a per-corral setting, with its own slider in the Appearance dialog. It stops short of fully transparent because the header is a corral's only grab handle: at zero it would be an invisible window that still swallows the mouse.
- Border opacity is now a per-corral setting. At zero the corral is a frameless shape on the wallpaper; the resize grip stays visible.
- Inactive tabs are derived from the header opacity instead of being configured separately, so they stay dimmer than the active tab at every setting, with no second slider to keep in sync.
- Hovering a corral now fades its header and border to full strength alongside the icons, so a near-invisible corral presents a solid grab handle the moment you reach for it.
- Both new opacity settings are covered by "use as default for new corrals", "apply changes to all corrals", and "copy full style to all corrals".

### Changed
- The hover fade is no longer symmetric: fading in stays at 200 ms, fading out is 400 ms. Crossing between adjacent corrals used to make the chrome flash out and back in.
- A rolled-up corral keeps a minimum header visibility, since rolled up the header is the entire corral. The configured value is untouched and returns on unroll.
- The Appearance dialog's Opacity group now holds every opacity setting as labelled rows: background, border, header, and icons.

### Fixed
- Clicking a tab often did nothing: the top few pixels of every tab started an invisible resize instead of activating the tab. Corners still resize from the top.
- A tab's reorder grip could be grabbed on tabs that were not showing one.
- A corral could get stuck in resize or drag mode when the mouse button was released outside it. The released size and position are saved; drop side effects such as merging into another corral are skipped, since the release point is unknown by then.
- Documentation and installer links pointed at a repository that does not exist.

## [1.0.21] - 2026-08-22

### Added
- DexCorral's own icon is used for the application, the tray, corral windows, and the installer, instead of the generic Windows default.

### Changed
- Desktop rename and delete notifications, and desktop context-menu commands, are processed on DexCorral's own thread.

### Fixed
- Virtual corral entries whose files have disappeared are pruned instead of rendering as blank ghost icons.
- "Remove from Corral" stays available for entries the shell can no longer resolve.
- `.url` shortcuts get their extension stripped in fallback display names, as `.lnk` already did.
- Corrals no longer pop above other applications when a different window is activated or an icon inside a corral is clicked.
- Dragging an icon over a scrolled corral highlighted the wrong slot.

## [1.0.20] - 2026-06-23

### Added
- Tabs can be reordered by dragging the grip handle on their left edge, revealed by hovering a tab when a corral has more than one.

## [1.0.19] - 2026-06-23

### Added
- Virtual corrals are browsable like an Explorer pane: double-click a sub-folder to navigate into it, and a "folder up" button returns. It never navigates above the linked folder, and the current sub-path survives restarts.
- Details view gains a sortable column header row (Name, Type, Size, Date modified), mirrored by a "Sort By" context submenu. Folders always sort before files, and the choice persists.
- Details columns are resizable by dragging the header separators; widths are remembered per tab.
- Virtual corrals survive their folder being renamed, moved, or deleted: the view navigates up to the nearest existing folder, or offers a relink if the linked folder itself is gone.
- Optional update check, off by default. When enabled, DexCorral asks GitHub once a day whether a newer release exists and shows a tray balloon; clicking it opens the release page. Nothing is downloaded automatically.
- Quick-hide: double-click an empty spot on the desktop to fade out all icons and corrals at once, and again to bring them back. Corrals can opt out individually, and the tray menu toggles the same state.
- Desktop "Sort by" is carried out by DexCorral itself, so Explorer never repositions corral-owned icons.
- Corral-owned icons cannot be moved by Explorer or third-party tools: only DexCorral moves them.
- Crash containment: if anything goes wrong inside the Explorer hook, it releases the hidden icons and goes inert for the session instead of taking Explorer down with it.
- Safe mode: three consecutive sessions dying at startup start DexCorral with the hook disabled and a tray balloon, then retry normally on the next session.

### Changed
- Detaching a tab places the new corral in free space next to the one it came from instead of on top of it.
- New corrals open in free space instead of overlapping existing ones.
- New corrals default to 100% icon spacing.
- The catch-all can be turned off entirely; having no catch-all at all is now allowed, and startup no longer forces one.
- Auto-arrange no longer leaves empty grid slots where hidden icons used to be, and works even when nothing is hidden.
- Hidden icons are matched by their full path rather than their display name, so a name collision can no longer hide the wrong icon.
- With debug logging off (the default), DexCorral writes no log files at all.
- Unhooking leaves other tools' subclasses intact: if something installed after DexCorral, its hook stays in place but inert rather than breaking the other tool.
- The version in `Version.h` is the single source of truth, and the release workflow verifies the pushed tag matches it.
- Release builds are pinned to a runner that still ships Visual Studio 2022.
- Docs: the user manual was rewritten for the current architecture, and a stale architecture document was removed.

### Fixed
- Corral-owned icons could act as invisible drop targets, most visibly below a rolled-up corral. Explorer registers its desktop drop target lazily, so DexCorral's wrapper often never got installed; it is now installed and re-verified for the life of the session.
- Two desktop items with the same display name no longer both get hidden when only one is in a corral.
- Corral labels respect Explorer's "hide extensions for known file types" setting, and renaming inside a corral re-appends the hidden extension instead of changing the file type.
- Files created via the desktop "New" menu are no longer yanked into the catch-all mid-rename.
- Dragging one of two same-named icons no longer moves both, and a free name-twin of a corral-owned icon is no longer skipped when icons are pushed out of the way.
- Renaming a corral-owned file no longer makes it reappear on the desktop, leave a visible duplicate, or flicker during the rename.
- Hidden and system files such as `desktop.ini` are no longer adopted into the catch-all as ghost icons, and empty entries can no longer render as a stray "Desktop" icon.

### Removed
- The "Start with Windows" tray toggle. It was misleading: Explorer loads DexCorral's shell extension at every login regardless, so turning it off never actually stopped DexCorral.

### Known Limitations
- Corral membership is stored as a bare filename, so two files with the same name on the user and Public desktop cannot be told apart (the user-desktop one wins). Fixing it needs paths in the config plus a migration.

## [1.0.18] - 2026-06-18

Tagged, but no release was published from it. Its changes are listed under 1.0.19, which followed with a fix to the release build.

## [1.0.16] - 2026-03-07

### Added
- DexCorral starts inside the running Explorer via `DexCorral.exe --startup`, so installing no longer restarts Explorer.
- Auto-start at login, set up by the installer.
- Mouse clicks and drops are blocked at hidden icon positions on the desktop.
- The tray icon retries when the notification area is not ready yet at login.

### Changed
- The installer no longer kills and restarts Explorer.
- Command line: `--debug` removed, `--startup` added.

### Fixed
- Win+D (Show Desktop) no longer hides corral windows.
- Mouse wheel scrolling is scoped to DexCorral windows and no longer swallowed from other applications.
- About dialog: corrected website URL and GitHub username.
- License in the README corrected from MIT to GPLv3.

## [1.0.15] - 2026-02-21

### Fixed
- Compatibility with third-party tools that also hook desktop icon drawing.
- The first-launch corral inherits the default appearance settings instead of starting bare.

### Changed
- New defaults for new corrals: semi-transparent blue tint, compact spacing, slimmer title bar, Segoe UI Semibold header font.

## [1.0.14] - 2026-02-21

### Added
- Unit test suite covering config round-trips, layout math, and string handling. Tests run automatically after each successful build; `build.ps1 -SkipTests` skips them.

## [1.0.13] - 2026-02-20

### Added
- Two-pass label rendering (shadow plus foreground) keeps icon labels readable on any wallpaper.
- Per-tab background colors are shown in the title bar.
- Resizing snaps to other corrals on the same monitor.

## [1.0.12] - 2026-02-20

### Fixed
- Explorer restart sequence in the installer.

### Removed
- MSIX package, replaced by the Inno Setup installer.

## [1.0.11] - 2026-02-19

### Added
- Apply-to-all is split into two options: appearance and layout.

### Fixed
- Tray icon not restored after an Explorer restart.
- The hook retries if the initial injection at startup fails.
- Icon labels were clipped when scrolled.
- Font size is stored and applied in points rather than pixels.

## [1.0.9] - 2026-02-17

### Added
- Inno Setup installer, with a silent install flag; replaces MSIX.

### Fixed
- Scrollbar appeared when all icons already fit.

## [1.0.8] - 2026-02-17

### Added
- About dialog.
- GPL-3.0 license.
- Icon spacing sliders, horizontal and vertical.
- "Apply opacity to all corrals".
- Better scrollbar rendering.

### Changed
- All application logic moved into the shell extension DLL.

## [1.0.6] - 2026-02-09

### Fixed
- Desktop icon position tracking.

## [1.0.5] - 2026-02-07

### Added
- Icon opacity, tint color, and tint strength.
- Special shell items such as the Recycle Bin can be added to a corral.
- Cloud sync status column in details view, for OneDrive files.
- Desktop icon sorting while corral-owned icons are hidden.

### Fixed
- Icons with non-ASCII filenames failed to load.

## [1.0.4] - 2026-02-02

### Added
- Tabs: multiple icon groups per corral.
- Mouse-wheel and trackpad scrolling.

### Fixed
- Various tab and resize edge cases.

## [1.0.3] - 2026-02-01

### Fixed
- UTF-8 filename handling in file paths.

## [1.0.2] - 2026-02-01

### Fixed
- Icon rename interaction.
- Scrollbar click-to-jump.

## [1.0.1] - 2026-01-31

Initial alpha release.

### Added
- Corral windows with per-pixel alpha transparency.
- Drag and drop of files, shortcuts, and shell items into a corral.
- Drop-on-icon: dropping a file onto an icon invokes its target.
- Icon hover highlights.
- Explorer shell extension that hides corral-owned desktop icons and keeps them out of hit testing, rubber-band selection, and keyboard navigation.
- Auto-arrange management: visible desktop icons are compacted to fill the gaps left by hidden ones.
- Catch-all corral for new desktop files.
- Virtual corrals backed by any folder, kept in sync as the folder changes.
- Roll-up to a title-bar-only view, with hover-expand.
- In-place icon rename.
- Context menu with delete, properties, and view mode.
- Four view modes: small, medium, and large icons, and a details list.
- Per-corral title bar height, font face, and font color.
- Multi-monitor support with per-monitor positioning and per-resolution scaling.
- Snap to screen edges, to the grid, and to other corrals while dragging and resizing.
- Tray icon for creating corrals and global settings.
- Desktop icon visibility and shortcut arrow overlay toggles.
- JSON configuration in `%APPDATA%\DexCorral`, forward and backward compatible.
- Portable ZIP package with manual registration.
