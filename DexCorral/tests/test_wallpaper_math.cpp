/**
 * test_wallpaper_math.cpp - Unit tests for WallpaperMath.
 *
 * Where the wallpaper shows on a monitor, and the colours the pipette offers.
 */

#include <gtest/gtest.h>
#include "WallpaperMath.h"

using namespace WallpaperMath;

TEST(WallpaperMath, PositionsFollowDesktopWallpaperPosition)
{
    EXPECT_EQ(FitFromPosition(0), Fit::Center);
    EXPECT_EQ(FitFromPosition(1), Fit::Tile);
    EXPECT_EQ(FitFromPosition(2), Fit::Stretch);
    EXPECT_EQ(FitFromPosition(3), Fit::Fit);
    EXPECT_EQ(FitFromPosition(4), Fit::Fill);
    EXPECT_EQ(FitFromPosition(5), Fit::Span);
    EXPECT_EQ(FitFromPosition(-1), Fit::Fill);
    EXPECT_EQ(FitFromPosition(9), Fit::Fill);
}

TEST(WallpaperMath, FillCropsTheLongerSideAroundTheCentre)
{
    // A square picture on a wide monitor: scaled to the width, top and bottom cut off
    const Placement p = Place(Fit::Fill, 100, 100, 200, 100);
    EXPECT_DOUBLE_EQ(p.scaleX, 2.0);
    EXPECT_DOUBLE_EQ(p.scaleY, 2.0);
    EXPECT_DOUBLE_EQ(p.offsetY, -50.0);
    int u = -1, v = -1;
    ASSERT_TRUE(SourceAt(p, 100, 100, 0, 0, u, v));
    EXPECT_EQ(u, 0);
    EXPECT_EQ(v, 25);
    ASSERT_TRUE(SourceAt(p, 100, 100, 199, 99, u, v));
    EXPECT_EQ(u, 99);
    EXPECT_EQ(v, 74);
}

TEST(WallpaperMath, FitLeavesBarsWhereTheBackgroundShows)
{
    const Placement p = Place(Fit::Fit, 100, 100, 200, 100);
    EXPECT_DOUBLE_EQ(p.scaleX, 1.0);
    EXPECT_DOUBLE_EQ(p.offsetX, 50.0);
    int u, v;
    EXPECT_FALSE(SourceAt(p, 100, 100, 10, 50, u, v));
    EXPECT_FALSE(SourceAt(p, 100, 100, 160, 50, u, v));
    ASSERT_TRUE(SourceAt(p, 100, 100, 100, 50, u, v));
    EXPECT_EQ(u, 50);
    EXPECT_EQ(v, 50);
}

TEST(WallpaperMath, StretchScalesEachSideOnItsOwn)
{
    const Placement p = Place(Fit::Stretch, 100, 50, 200, 200);
    EXPECT_DOUBLE_EQ(p.scaleX, 2.0);
    EXPECT_DOUBLE_EQ(p.scaleY, 4.0);
    int u, v;
    ASSERT_TRUE(SourceAt(p, 100, 50, 199, 199, u, v));
    EXPECT_EQ(u, 99);
    EXPECT_EQ(v, 49);
}

TEST(WallpaperMath, CenterKeepsTheNaturalSize)
{
    const Placement p = Place(Fit::Center, 50, 50, 200, 100);
    EXPECT_DOUBLE_EQ(p.scaleX, 1.0);
    EXPECT_DOUBLE_EQ(p.offsetX, 75.0);
    EXPECT_DOUBLE_EQ(p.offsetY, 25.0);
    int u, v;
    EXPECT_FALSE(SourceAt(p, 50, 50, 0, 0, u, v));
    ASSERT_TRUE(SourceAt(p, 50, 50, 75, 25, u, v));
    EXPECT_EQ(u, 0);
    EXPECT_EQ(v, 0);
}

TEST(WallpaperMath, TileRepeatsFromTheTopLeft)
{
    const Placement p = Place(Fit::Tile, 30, 20, 200, 100);
    int u, v;
    ASSERT_TRUE(SourceAt(p, 30, 20, 95, 45, u, v));
    EXPECT_EQ(u, 5);
    EXPECT_EQ(v, 5);
}

TEST(WallpaperMath, NoPictureShowsNothing)
{
    const Placement p = Place(Fit::Fill, 0, 0, 200, 100);
    int u, v;
    EXPECT_FALSE(SourceAt(p, 0, 0, 10, 10, u, v));
}

TEST(WallpaperMath, AverageRoundsEachChannel)
{
    EXPECT_EQ(Average({Rgb(0, 0, 0), Rgb(255, 255, 255)}), Rgb(128, 128, 128));
    EXPECT_EQ(Average({}, 0x123456u), 0x123456u);
}

TEST(WallpaperMath, PaletteFindsTheMainColoursCommonestFirst)
{
    std::vector<uint32_t> pixels;
    pixels.insert(pixels.end(), 300, Rgb(20, 40, 160));  // Blue sky
    pixels.insert(pixels.end(), 100, Rgb(230, 200, 40)); // Yellow sun
    pixels.insert(pixels.end(), 200, Rgb(30, 120, 40));  // Green hills
    const auto palette = Palette(pixels, 5);
    ASSERT_EQ(palette.size(), 3u); // Only three colours there
    EXPECT_EQ(palette[0], Rgb(20, 40, 160));
    EXPECT_EQ(palette[1], Rgb(30, 120, 40));
    EXPECT_EQ(palette[2], Rgb(230, 200, 40));
}

TEST(WallpaperMath, PaletteLeavesOutNearlyEqualColours)
{
    std::vector<uint32_t> pixels;
    pixels.insert(pixels.end(), 100, Rgb(100, 100, 100));
    pixels.insert(pixels.end(), 100, Rgb(104, 102, 100));
    pixels.insert(pixels.end(), 100, Rgb(250, 10, 10));
    const auto palette = Palette(pixels, 5);
    ASSERT_EQ(palette.size(), 2u);
    EXPECT_LT(Distance(palette[0], Rgb(102, 101, 100)), 10);
    EXPECT_EQ(palette[1], Rgb(250, 10, 10));
}

TEST(WallpaperMath, PaletteStopsAtTheCountAsked)
{
    std::vector<uint32_t> pixels;
    for (int i = 0; i < 256; i += 16)
        for (int j = 0; j < 256; j += 32)
            pixels.push_back(Rgb(i, j, 255 - i));
    EXPECT_LE(Palette(pixels, 4).size(), 4u);
    EXPECT_TRUE(Palette({}, 4).empty());
    EXPECT_TRUE(Palette(pixels, 0).empty());
}
