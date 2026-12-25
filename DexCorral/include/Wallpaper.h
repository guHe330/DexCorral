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
 * Wallpaper.h - The desktop wallpaper as it shows on a monitor
 *
 * Reads the picture Windows shows (IDesktopWallpaper, with the transcoded copy
 * as a fallback), scaled down to a size that is quick to sample, and says which
 * colour shows at a point of the screen. WallpaperMath.h holds the arithmetic.
 */

#pragma once
#include "WallpaperMath.h"
#include <cstdint>
#include <vector>
#include <windows.h>

namespace Wallpaper
{
struct Picture
{
    int width = 0, height = 0;           // Of `pixels`, which may be scaled down
    int naturalWidth = 0, naturalHeight = 0; // The picture's own size, for Center and Tile
    std::vector<uint32_t> pixels;        // 0xRRGGBB, row by row; empty for a plain colour
    WallpaperMath::Fit fit = WallpaperMath::Fit::Fill;
    uint32_t background = 0;             // Shows where the picture does not reach
    RECT area = {};                      // Where it is laid: the monitor, or the virtual screen for Span
    bool HasImage() const { return !pixels.empty(); }
};

/// The wallpaper of the monitor that shows most of `onScreen`. `maxSide` bounds
/// the decoded size. Without a picture only the background colour is filled in.
Picture Load(const RECT &onScreen, int maxSide = 1600);

/// The colour that shows at a screen point: the mean of the picture's pixels
/// within `radius` of it, or the background colour where the picture does not reach
uint32_t ColorAt(const Picture &picture, double screenX, double screenY, int radius = 0);

/// The colours behind `onScreen`, every `step` screen pixels
std::vector<uint32_t> ColorsIn(const Picture &picture, const RECT &onScreen, int step);
} // namespace Wallpaper
