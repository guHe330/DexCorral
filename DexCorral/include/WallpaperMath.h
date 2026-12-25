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
 * WallpaperMath.h - Where the wallpaper shows on a monitor, and its colours
 *
 * Pure logic, kept apart from the windows so it can be unit tested. Colours
 * are 0xRRGGBB.
 */

#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace WallpaperMath
{
/// How Windows lays the picture on the desktop, in the order of
/// DESKTOP_WALLPAPER_POSITION (DWPOS_CENTER = 0 ... DWPOS_SPAN = 5)
enum class Fit
{
    Center,
    Tile,
    Stretch,
    Fit,
    Fill,
    Span
};

inline Fit FitFromPosition(int position)
{
    return (position >= 0 && position <= 5) ? (Fit)position : Fit::Fill;
}

/// An image of imageW x imageH pixels laid onto an area: image pixel u shows at
/// x = offsetX + u * scaleX (and the same for y). A tiled image repeats from
/// the top left. For Span the area is the whole virtual screen, laid out as Fill.
struct Placement
{
    double scaleX = 1, scaleY = 1;
    double offsetX = 0, offsetY = 0;
    bool tiled = false;
};

inline Placement Place(Fit fit, int imageW, int imageH, int areaW, int areaH)
{
    Placement p;
    if (imageW <= 0 || imageH <= 0 || areaW <= 0 || areaH <= 0)
        return p;
    const double sx = (double)areaW / imageW, sy = (double)areaH / imageH;
    switch (fit)
    {
    case Fit::Stretch:
        p.scaleX = sx;
        p.scaleY = sy;
        break;
    case Fit::Fit:
        p.scaleX = p.scaleY = std::min(sx, sy);
        break;
    case Fit::Fill:
    case Fit::Span:
        p.scaleX = p.scaleY = std::max(sx, sy);
        break;
    case Fit::Tile:
        p.tiled = true;
        return p; // Natural size, from the top left
    case Fit::Center:
        break; // Natural size, centred
    }
    p.offsetX = (areaW - imageW * p.scaleX) / 2;
    p.offsetY = (areaH - imageH * p.scaleY) / 2;
    return p;
}

/// The image pixel that shows at point (x, y) of the area; false where the
/// picture does not reach and the desktop's background colour shows instead
inline bool SourceAt(const Placement &p, int imageW, int imageH, double x, double y, int &u, int &v)
{
    if (imageW <= 0 || imageH <= 0 || p.scaleX <= 0 || p.scaleY <= 0)
        return false;
    double fu = (x - p.offsetX) / p.scaleX, fv = (y - p.offsetY) / p.scaleY;
    if (p.tiled)
    {
        fu = std::fmod(fu, (double)imageW);
        fv = std::fmod(fv, (double)imageH);
        if (fu < 0)
            fu += imageW;
        if (fv < 0)
            fv += imageH;
    }
    if (fu < 0 || fv < 0 || fu >= imageW || fv >= imageH)
        return false;
    u = std::min((int)fu, imageW - 1);
    v = std::min((int)fv, imageH - 1);
    return true;
}

inline int Red(uint32_t rgb) { return (rgb >> 16) & 0xFF; }
inline int Green(uint32_t rgb) { return (rgb >> 8) & 0xFF; }
inline int Blue(uint32_t rgb) { return rgb & 0xFF; }
inline uint32_t Rgb(int r, int g, int b) { return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b; }

/// The mean colour; `fallback` for none
inline uint32_t Average(const std::vector<uint32_t> &colors, uint32_t fallback = 0)
{
    if (colors.empty())
        return fallback;
    uint64_t r = 0, g = 0, b = 0;
    for (uint32_t c : colors)
    {
        r += Red(c);
        g += Green(c);
        b += Blue(c);
    }
    const uint64_t n = colors.size();
    return Rgb((int)((r + n / 2) / n), (int)((g + n / 2) / n), (int)((b + n / 2) / n));
}

/// How far apart two colours look, roughly: RGB weighted the way the eye does
inline int Distance(uint32_t a, uint32_t b)
{
    const int dr = Red(a) - Red(b), dg = Green(a) - Green(b), db = Blue(a) - Blue(b);
    return (int)std::sqrt(2.0 * dr * dr + 4.0 * dg * dg + 3.0 * db * db);
}

/// The main colours of a picture, at most `count`, the commonest first. Median
/// cut: box by box, the colours are split along the channel that varies most,
/// until there are enough boxes; each box gives its mean colour. A colour that
/// looks nearly the same as one already chosen is left out.
inline std::vector<uint32_t> Palette(const std::vector<uint32_t> &colors, size_t count, int minDistance = 40)
{
    std::vector<uint32_t> result;
    if (colors.empty() || count == 0)
        return result;
    struct Box
    {
        size_t begin, end; // A range of `work`
    };
    std::vector<uint32_t> work = colors;
    std::vector<Box> boxes = {{0, work.size()}};
    auto channelOf = [](uint32_t c, int channel) { return channel == 0 ? Red(c) : channel == 1 ? Green(c) : Blue(c); };
    auto spreadOf = [&](const Box &box, int &channel)
    {
        int best = -1;
        for (int ch = 0; ch < 3; ch++)
        {
            int lo = 255, hi = 0;
            for (size_t i = box.begin; i < box.end; i++)
            {
                const int v = channelOf(work[i], ch);
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
            if (hi - lo > best)
            {
                best = hi - lo;
                channel = ch;
            }
        }
        return best;
    };
    // More boxes than wanted: some fall away as near duplicates
    const size_t wanted = count * 3;
    while (boxes.size() < wanted)
    {
        // The box to split: the one whose spread times size is largest
        size_t pick = boxes.size();
        int pickChannel = 0;
        double pickScore = 0;
        for (size_t i = 0; i < boxes.size(); i++)
        {
            if (boxes[i].end - boxes[i].begin < 2)
                continue;
            int channel = 0;
            const int spread = spreadOf(boxes[i], channel);
            const double score = (double)spread * (double)(boxes[i].end - boxes[i].begin);
            if (spread > 0 && score > pickScore)
            {
                pickScore = score;
                pick = i;
                pickChannel = channel;
            }
        }
        if (pick == boxes.size())
            break; // Every box holds a single colour
        const Box box = boxes[pick];
        std::sort(work.begin() + box.begin, work.begin() + box.end,
                  [&](uint32_t a, uint32_t b) { return channelOf(a, pickChannel) < channelOf(b, pickChannel); });
        const size_t mid = box.begin + (box.end - box.begin) / 2;
        boxes[pick] = {box.begin, mid};
        boxes.push_back({mid, box.end});
    }
    // Each box gives its mean; a mean close to one taken already adds its
    // pixels to that one, so a colour cut into several boxes counts in full
    std::stable_sort(boxes.begin(), boxes.end(),
                     [](const Box &a, const Box &b) { return a.end - a.begin > b.end - b.begin; });
    std::vector<std::pair<uint32_t, size_t>> taken; // Colour, pixels
    for (const Box &box : boxes)
    {
        const uint32_t mean = Average(std::vector<uint32_t>(work.begin() + box.begin, work.begin() + box.end));
        auto similar = std::find_if(taken.begin(), taken.end(),
                                 [&](const auto &t) { return Distance(t.first, mean) < minDistance; });
        if (similar != taken.end())
            similar->second += box.end - box.begin;
        else
            taken.push_back({mean, box.end - box.begin});
    }
    std::stable_sort(taken.begin(), taken.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    for (size_t i = 0; i < taken.size() && i < count; i++)
        result.push_back(taken[i].first);
    return result;
}
} // namespace WallpaperMath
