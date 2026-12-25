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
 * AppearanceTools.h - Preset tiles and the wallpaper eyedropper
 *
 * Helpers of the Appearance dialog: a small picture of a Corral in a given
 * look, for the preset tiles, and the window that picks a colour from the
 * wallpaper.
 */

#pragma once
#include "Config.h"
#include "Wallpaper.h"
#include <functional>
#include <string>
#include <vector>
#include <windows.h>

namespace AppearanceTools
{
/// A small picture of a Corral in `look`, w x h pixels, over the wallpaper that
/// lies behind `corralOnScreen` (a neutral backdrop without a picture). An
/// opaque 32-bit bitmap for an image list; the caller deletes it.
HBITMAP RenderLookTile(const AppearanceSettings &look, int w, int h, const Wallpaper::Picture *wallpaper,
                       const RECT &corralOnScreen, const wchar_t *title = L"Aa");

/// One look in the preset gallery
struct GalleryEntry
{
    std::wstring name;
    AppearanceSettings look;
};

/// The preset gallery: a big window with a large picture of each look over the
/// wallpaper behind `corralOnScreen`, the Corral's header showing `title`.
/// `preview` gets the number of each look clicked while it is open. Returns the
/// look chosen with OK or a double-click, or -1 for Cancel.
int ShowPresetGallery(HWND owner, const std::vector<GalleryEntry> &entries, int selected, const RECT &corralOnScreen,
                      const std::wstring &title, const std::function<void(int)> &preview);

/// The eyedropper: shows the wallpaper behind `corralOnScreen` and lets the
/// user pick a colour from it, or one of the colours it suggests. `preview` gets
/// every colour picked while the window is open, and on Cancel `color` again.
/// True on OK, with `color` the colour picked.
bool PickWallpaperColor(HWND owner, const RECT &corralOnScreen, COLORREF &color,
                        const std::function<void(COLORREF)> &preview);

/// The Style Brush cursor: a paint brush whose bristles show `tipRgb`
/// (0xRRGGBB), the hot spot at their tip. The caller destroys it.
HCURSOR MakeStyleBrushCursor(uint32_t tipRgb);
} // namespace AppearanceTools
