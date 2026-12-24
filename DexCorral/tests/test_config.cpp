/**
 * test_config.cpp - Unit tests for Config JSON serialization / deserialization.
 *
 * These tests verify:
 *  - Default field values for all three config structs.
 *  - Full round-trip fidelity (struct -> JSON -> struct).
 *  - Missing JSON fields produce the correct defaults (backward-compat guarantee).
 *  - Unknown JSON fields are silently ignored (forward-compat guarantee).
 *  - Nested collections (tabs, corrals, monitor-positions map) survive round-trips.
 */

#include <gtest/gtest.h>
#include "DialogSkin.h"
#include "Config.h"
#include <Windows.h>
#include <fstream>

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static nlohmann::json toJson(const AppConfig& c) {
    return nlohmann::json(c);
}
static nlohmann::json toJson(const CorralWindowConfig& c) {
    return nlohmann::json(c);
}
static nlohmann::json toJson(const CorralTabConfig& c) {
    return nlohmann::json(c);
}

// ---------------------------------------------------------------------------
// Default value tests
// ---------------------------------------------------------------------------

TEST(AppConfig, Defaults) {
    AppConfig c;
    EXPECT_TRUE(c.DesktopIconsVisible);
    EXPECT_EQ(c.DefaultColorHex, "#7F0000FF");
    EXPECT_EQ(c.DefaultTitleBarHeight, 26);
    EXPECT_EQ(c.DefaultHeaderFontName, "Segoe UI Semibold");
    EXPECT_EQ(c.DefaultHeaderFontSize, 10);
    EXPECT_EQ(c.DefaultHeaderFontColor, "#FFFFFF");
    EXPECT_EQ(c.DefaultHeaderOpacity, 240);
    EXPECT_EQ(c.DefaultBorderOpacity, 255);
    EXPECT_EQ(c.DefaultIconOpacity, 210);
    EXPECT_EQ(c.DefaultIconTintColor, "#0000FF");
    EXPECT_EQ(c.DefaultIconTintStrength, 28);
    EXPECT_EQ(c.DefaultIconSpacingXPercent, 100);
    EXPECT_EQ(c.DefaultIconSpacingYPercent, 100);
    EXPECT_TRUE(c.Corrals.empty());
}

TEST(CorralWindowConfig, Defaults) {
    CorralWindowConfig c;
    EXPECT_DOUBLE_EQ(c.Left,   0.0);
    EXPECT_DOUBLE_EQ(c.Top,    0.0);
    EXPECT_DOUBLE_EQ(c.Width,  300.0);
    EXPECT_DOUBLE_EQ(c.Height, 200.0);
    EXPECT_FALSE(c.IsRolledUp);
    EXPECT_TRUE(c.ExpandOnHover); // Existing corrals keep unrolling on hover
    EXPECT_EQ(c.ActiveTabIndex, 0);
    EXPECT_EQ(c.TitleBarHeight, 32);  // Header height is per-corral
    EXPECT_EQ(c.HeaderOpacity, 240);  // Matches the previously hard-coded active tab alpha
    EXPECT_EQ(c.BorderOpacity, 255);  // Matches the previously hard-coded opaque border
    EXPECT_EQ(c.IconOpacity, 255);
    EXPECT_EQ(c.IconTintColor, "#000000");
    EXPECT_EQ(c.IconTintStrength, 0);
    EXPECT_EQ(c.IconSpacingXPercent, 100);
    EXPECT_EQ(c.IconSpacingYPercent, 100);
    EXPECT_TRUE(c.Tabs.empty());
    EXPECT_TRUE(c.TargetMonitorId.empty());
    EXPECT_TRUE(c.MonitorPositions.empty());
}

TEST(CorralTabConfig, Defaults) {
    CorralTabConfig c;
    EXPECT_EQ(c.Title, "New Tab");
    EXPECT_EQ(c.ColorHex, "#99000000");
    EXPECT_TRUE(c.Files.empty());
    EXPECT_EQ(c.ViewModeInt, 0);
    EXPECT_FALSE(c.IsCatchAll);
    EXPECT_FALSE(c.IsVirtual);
    EXPECT_TRUE(c.VirtualFolderPath.empty());
    EXPECT_TRUE(c.CurrentSubPath.empty());
    EXPECT_TRUE(c.DetailsColumnWidths.empty());
    EXPECT_EQ(c.DetailsSortColumn, 0);
    EXPECT_TRUE(c.DetailsSortAscending);
    // Header font is per-tab
    EXPECT_EQ(c.HeaderFontName, "Segoe UI");
    EXPECT_EQ(c.HeaderFontSize, 10);
    EXPECT_EQ(c.HeaderFontColor, "#FFFFFF");
}

// ---------------------------------------------------------------------------
// Round-trip tests
// ---------------------------------------------------------------------------

TEST(CorralTabConfig, RoundTrip) {
    CorralTabConfig orig;
    orig.Title = "Work";
    orig.ColorHex = "#FF112233";
    orig.Files = { "notepad.lnk", "shell:{645FF040-5081-101B-9F08-00AA002F954E}" };
    orig.SetViewMode(ViewMode::Details);
    orig.IsCatchAll = true;
    orig.IsVirtual = true;
    orig.VirtualFolderPath = "C:/Users/test/Documents";
    orig.CurrentSubPath = "Projects\\2026";
    orig.DetailsColumnWidths = { 180, 90, 70, 110 };
    orig.DetailsSortColumn = 2;
    orig.DetailsSortAscending = false;

    auto j = toJson(orig);
    auto back = j.get<CorralTabConfig>();

    EXPECT_EQ(back.Title, orig.Title);
    EXPECT_EQ(back.ColorHex, orig.ColorHex);
    EXPECT_EQ(back.Files, orig.Files);
    EXPECT_EQ(back.GetViewMode(), ViewMode::Details);
    EXPECT_TRUE(back.IsCatchAll);
    EXPECT_TRUE(back.IsVirtual);
    EXPECT_EQ(back.VirtualFolderPath, orig.VirtualFolderPath);
    EXPECT_EQ(back.CurrentSubPath, orig.CurrentSubPath);
    EXPECT_EQ(back.DetailsColumnWidths, orig.DetailsColumnWidths);
    EXPECT_EQ(back.DetailsSortColumn, 2);
    EXPECT_FALSE(back.DetailsSortAscending);
}

TEST(MissingField, TabSortFields_GetDefaults) {
    // Old config predating the details sort/column feature
    nlohmann::json j = R"({"Title":"T","IsVirtual":true})"_json;
    auto tab = j.get<CorralTabConfig>();
    EXPECT_TRUE(tab.CurrentSubPath.empty());
    EXPECT_TRUE(tab.DetailsColumnWidths.empty());
    EXPECT_EQ(tab.DetailsSortColumn, 0);
    EXPECT_TRUE(tab.DetailsSortAscending);
}

TEST(CorralWindowConfig, RoundTrip) {
    CorralWindowConfig orig;
    orig.Left = 100.5; orig.Top = 200.5; orig.Width = 400.0; orig.Height = 300.0;
    orig.IsRolledUp = true;
    orig.ActiveTabIndex = 2;
    orig.TitleBarHeight = 48;
    orig.IconOpacity = 180;
    orig.IconTintColor = "#FF0000";
    orig.IconTintStrength = 64;
    orig.IconSpacingXPercent = 150;
    orig.IconSpacingYPercent = 120;
    orig.TargetMonitorId = "DISPLAY1";

    CorralTabConfig tab;
    tab.Title = "Alpha";
    tab.HeaderFontName = "Arial";
    tab.HeaderFontSize = 12;
    tab.HeaderFontColor = "#AABBCC";
    orig.Tabs.push_back(tab);

    MonitorPosition mp;
    mp.Left = 10; mp.Top = 20; mp.Width = 300; mp.Height = 200;
    mp.RefWidth = 1920; mp.RefHeight = 1080;
    orig.MonitorPositions["DISPLAY1"] = mp;

    auto back = toJson(orig).get<CorralWindowConfig>();

    EXPECT_DOUBLE_EQ(back.Left,   orig.Left);
    EXPECT_DOUBLE_EQ(back.Top,    orig.Top);
    EXPECT_DOUBLE_EQ(back.Width,  orig.Width);
    EXPECT_DOUBLE_EQ(back.Height, orig.Height);
    EXPECT_TRUE(back.IsRolledUp);
    EXPECT_EQ(back.ActiveTabIndex, 2);
    EXPECT_EQ(back.TitleBarHeight, 48);
    EXPECT_EQ(back.IconOpacity, 180);
    EXPECT_EQ(back.IconTintColor, "#FF0000");
    EXPECT_EQ(back.IconTintStrength, 64);
    EXPECT_EQ(back.IconSpacingXPercent, 150);
    EXPECT_EQ(back.IconSpacingYPercent, 120);
    EXPECT_EQ(back.TargetMonitorId, "DISPLAY1");
    ASSERT_EQ(back.Tabs.size(), 1u);
    EXPECT_EQ(back.Tabs[0].Title, "Alpha");
    EXPECT_EQ(back.Tabs[0].HeaderFontName, "Arial");
    EXPECT_EQ(back.Tabs[0].HeaderFontSize, 12);
    EXPECT_EQ(back.Tabs[0].HeaderFontColor, "#AABBCC");
    ASSERT_EQ(back.MonitorPositions.count("DISPLAY1"), 1u);
    EXPECT_EQ(back.MonitorPositions.at("DISPLAY1").RefWidth, 1920);
}

TEST(AppConfig, RoundTrip) {
    AppConfig orig;
    orig.DesktopIconsVisible = false;
    orig.DefaultColorHex = "#AAFFFFFF";
    orig.DefaultTitleBarHeight = 40;
    orig.DefaultIconOpacity = 200;
    orig.DefaultIconSpacingXPercent = 130;

    CorralWindowConfig corral;
    corral.Width = 500;
    orig.Corrals.push_back(corral);
    orig.Corrals.push_back(corral);

    auto back = toJson(orig).get<AppConfig>();

    EXPECT_FALSE(back.DesktopIconsVisible);
    EXPECT_EQ(back.DefaultColorHex, "#AAFFFFFF");
    EXPECT_EQ(back.DefaultTitleBarHeight, 40);
    EXPECT_EQ(back.DefaultIconOpacity, 200);
    EXPECT_EQ(back.DefaultIconSpacingXPercent, 130);
    ASSERT_EQ(back.Corrals.size(), 2u);
    EXPECT_DOUBLE_EQ(back.Corrals[0].Width, 500.0);
}

// ---------------------------------------------------------------------------
// Missing-field → default tests  (backward-compat guarantee)
// ---------------------------------------------------------------------------

TEST(MissingField, TabColorHex_GetsDefault) {
    // JSON without "ColorHex" -> default "#99000000"
    nlohmann::json j = R"({"Title":"X","Files":[]})"_json;
    auto tab = j.get<CorralTabConfig>();
    EXPECT_EQ(tab.ColorHex, "#99000000");
}

TEST(MissingField, WindowTitleBarHeight_GetsDefault) {
    nlohmann::json j = R"({"Left":0,"Top":0,"Width":300,"Height":200})"_json;
    auto cfg = j.get<CorralWindowConfig>();
    EXPECT_EQ(cfg.TitleBarHeight, 32);
}

TEST(MissingField, AppIconOpacity_GetsDefault) {
    nlohmann::json j = R"({"Corrals":[]})"_json;
    auto cfg = j.get<AppConfig>();
    EXPECT_EQ(cfg.DefaultIconOpacity, 210);
}

TEST(MissingField, IconTintStrength_GetsDefault) {
    // Simulates loading an old config that predates the tint feature
    nlohmann::json j = R"({"Left":0,"Top":0,"Width":300,"Height":200})"_json;
    auto cfg = j.get<CorralWindowConfig>();
    EXPECT_EQ(cfg.IconTintStrength, 0);
}

TEST(MissingField, WindowIsLocked_GetsDefault) {
    // Old config predating Lock Position -> loads unlocked
    nlohmann::json j = R"({"Left":0,"Top":0,"Width":300,"Height":200})"_json;
    auto cfg = j.get<CorralWindowConfig>();
    EXPECT_FALSE(cfg.IsLocked);
}

TEST(CorralWindowConfig, IsLockedRoundTrip) {
    CorralWindowConfig orig;
    orig.IsLocked = true;
    nlohmann::json j = orig;
    auto back = j.get<CorralWindowConfig>();
    EXPECT_TRUE(back.IsLocked);
}

TEST(MissingField, SpacingPercents_DefaultTo100) {
    nlohmann::json j = R"({})"_json;
    auto cfg = j.get<CorralWindowConfig>();
    EXPECT_EQ(cfg.IconSpacingXPercent, 100);
    EXPECT_EQ(cfg.IconSpacingYPercent, 100);
}

TEST(MissingField, TabIsVirtual_DefaultsFalse) {
    nlohmann::json j = R"({"Title":"T"})"_json;
    auto tab = j.get<CorralTabConfig>();
    EXPECT_FALSE(tab.IsVirtual);
}

// ---------------------------------------------------------------------------
// Unknown-field → no throw tests  (forward-compat guarantee)
// ---------------------------------------------------------------------------

TEST(UnknownField, ExtraKeyDoesNotThrow) {
    // A config written by a future version might have fields this version doesn't know.
    nlohmann::json j = R"({
        "Title": "Tab",
        "FutureFeatureX": 99,
        "AnotherNewField": "hello"
    })"_json;
    EXPECT_NO_THROW(j.get<CorralTabConfig>());
}

TEST(UnknownField, WindowConfigExtraKeyDoesNotThrow) {
    nlohmann::json j = R"({"Left":0,"Top":0,"Width":300,"Height":200,"NewUnknown":true})"_json;
    EXPECT_NO_THROW(j.get<CorralWindowConfig>());
}

// ---------------------------------------------------------------------------
// ViewMode enum round-trip
// ---------------------------------------------------------------------------

TEST(ViewMode, RoundTrip) {
    CorralTabConfig tab;
    tab.SetViewMode(ViewMode::Details);
    EXPECT_EQ(tab.GetViewMode(), ViewMode::Details);
    EXPECT_EQ(tab.ViewModeInt, 3);

    auto j = toJson(tab);
    auto back = j.get<CorralTabConfig>();
    EXPECT_EQ(back.GetViewMode(), ViewMode::Details);
}

TEST(ViewMode, AllValuesPreserved) {
    for (int v = 0; v <= 3; v++) {
        CorralTabConfig tab;
        tab.ViewModeInt = v;
        auto back = toJson(tab).get<CorralTabConfig>();
        EXPECT_EQ(back.ViewModeInt, v);
    }
}

// ---------------------------------------------------------------------------
// MonitorPositions map round-trip
// ---------------------------------------------------------------------------

TEST(MonitorPositions, TwoMonitorsRoundTrip) {
    CorralWindowConfig cfg;
    cfg.MonitorPositions["MON1"] = { 0, 0, 400, 300, 1920, 1080 };
    cfg.MonitorPositions["MON2"] = { 50, 50, 350, 250, 2560, 1440 };

    auto back = toJson(cfg).get<CorralWindowConfig>();
    ASSERT_EQ(back.MonitorPositions.size(), 2u);
    EXPECT_EQ(back.MonitorPositions.at("MON1").Width, 400);
    EXPECT_EQ(back.MonitorPositions.at("MON2").RefWidth, 2560);
}

// ---------------------------------------------------------------------------
// Layouts: one arrangement per set of connected monitors
// ---------------------------------------------------------------------------

namespace {
MonitorPosition layoutOn(const std::string &monitor, int left) {
    MonitorPosition p = { left, 35, 966, 628, 1920, 720 };
    p.MonitorId = monitor;
    p.Dpi = 144;
    return p;
}
const char *BOTH = "BNQ@3840x2160|RTD@1920x720";
const char *BENQ_ONLY = "BNQ@3840x2160";
}

TEST(Layouts, RoundTrip) {
    CorralWindowConfig cfg;
    cfg.Layouts[BOTH] = layoutOn("RTD", 46);

    auto back = toJson(cfg).get<CorralWindowConfig>();
    ASSERT_EQ(back.Layouts.count(BOTH), 1u);
    EXPECT_EQ(back.Layouts.at(BOTH).MonitorId, "RTD");
    EXPECT_EQ(back.Layouts.at(BOTH).Left, 46);
    EXPECT_EQ(back.Layouts.at(BOTH).Dpi, 144);
}

TEST(Layouts, ArrangingParkedCorralKeepsItsHome) {
    CorralWindowConfig cfg;
    Config::StoreLayout(cfg, BOTH, layoutOn("RTD", 46));
    // Second monitor unplugged, the user tidies up the parked Corral
    Config::StoreLayout(cfg, BENQ_ONLY, layoutOn("BNQ", 500));

    ASSERT_EQ(cfg.Layouts.size(), 2u);
    EXPECT_EQ(cfg.Layouts.at(BOTH).MonitorId, "RTD");
    EXPECT_EQ(cfg.Layouts.at(BOTH).Left, 46);
    EXPECT_EQ(cfg.Layouts.at(BENQ_ONLY).Left, 500);
}

TEST(Layouts, MovingWithinAMonitorKeepsOtherArrangements) {
    CorralWindowConfig cfg;
    Config::StoreLayout(cfg, BOTH, layoutOn("RTD", 46));
    Config::StoreLayout(cfg, BENQ_ONLY, layoutOn("BNQ", 500));
    Config::StoreLayout(cfg, BOTH, layoutOn("RTD", 99));

    EXPECT_EQ(cfg.Layouts.at(BOTH).Left, 99);
    EXPECT_EQ(cfg.Layouts.count(BENQ_ONLY), 1u);
}

TEST(Layouts, NewHomeForgetsPlacesFoundForTheOldOne) {
    CorralWindowConfig cfg;
    Config::StoreLayout(cfg, BOTH, layoutOn("RTD", 46));
    Config::StoreLayout(cfg, BENQ_ONLY, layoutOn("BNQ", 500));
    Config::StoreLayout(cfg, "BNQ@1920x1080|RTD@1920x720", layoutOn("RTD", 7));
    // Dragged over to the BenQ while both are connected
    Config::StoreLayout(cfg, BOTH, layoutOn("BNQ", 1200));

    EXPECT_EQ(cfg.Layouts.at(BOTH).MonitorId, "BNQ");
    EXPECT_EQ(cfg.Layouts.count(BENQ_ONLY), 0u);
    // Same monitors at another resolution: an arrangement of its own
    EXPECT_EQ(cfg.Layouts.count("BNQ@1920x1080|RTD@1920x720"), 1u);
}

TEST(Layouts, MigratesHomeToTheCurrentMonitorSet) {
    CorralWindowConfig cfg;
    cfg.TargetMonitorId = "RTD";
    cfg.MonitorPositions["RTD"] = { 46, 35, 966, 628, 1920, 720 };
    cfg.MonitorPositions["BNQ"] = { 100, 200, 900, 600, 3840, 2160 };

    Config::MigrateLayouts(cfg, BOTH);

    ASSERT_EQ(cfg.Layouts.size(), 2u);
    EXPECT_EQ(cfg.Layouts.at(BOTH).MonitorId, "RTD");
    EXPECT_EQ(cfg.Layouts.at(BOTH).Left, 46);
    EXPECT_EQ(cfg.Layouts.at(BOTH).Dpi, 0);
    // The other monitor's position: the arrangement for that monitor alone
    EXPECT_EQ(cfg.Layouts.at(BENQ_ONLY).MonitorId, "BNQ");
    EXPECT_EQ(cfg.Layouts.at(BENQ_ONLY).Left, 100);
    EXPECT_TRUE(cfg.TargetMonitorId.empty());
    EXPECT_TRUE(cfg.MonitorPositions.empty());
}

TEST(Layouts, MigratesWhileTheHomeMonitorIsAway) {
    CorralWindowConfig cfg;
    cfg.TargetMonitorId = "RTD";
    cfg.MonitorPositions["RTD"] = { 46, 35, 966, 628, 1920, 720 };

    Config::MigrateLayouts(cfg, BENQ_ONLY);

    // Not an arrangement for the BenQ alone: the Corral is only parked there
    ASSERT_EQ(cfg.Layouts.size(), 1u);
    EXPECT_EQ(cfg.Layouts.at("RTD@1920x720").MonitorId, "RTD");
}

TEST(Layouts, MigrationLeavesExistingLayoutsAlone) {
    CorralWindowConfig cfg;
    cfg.Layouts[BOTH] = layoutOn("RTD", 46);
    cfg.TargetMonitorId = "BNQ";
    cfg.MonitorPositions["BNQ"] = { 100, 200, 900, 600, 3840, 2160 };

    Config::MigrateLayouts(cfg, BOTH);

    ASSERT_EQ(cfg.Layouts.size(), 1u);
    EXPECT_EQ(cfg.Layouts.at(BOTH).MonitorId, "RTD");
    EXPECT_TRUE(cfg.MonitorPositions.empty());
}

// ---------------------------------------------------------------------------
// Files vector round-trip
// ---------------------------------------------------------------------------

TEST(TabFiles, VectorRoundTrip) {
    CorralTabConfig tab;
    tab.Files = {
        "notepad.lnk",
        "shell:{645FF040-5081-101B-9F08-00AA002F954E}",
        "calc.exe"
    };
    auto back = toJson(tab).get<CorralTabConfig>();
    ASSERT_EQ(back.Files.size(), 3u);
    EXPECT_EQ(back.Files[1], "shell:{645FF040-5081-101B-9F08-00AA002F954E}");
}

// ---------------------------------------------------------------------------
// Multiple corrals round-trip
// ---------------------------------------------------------------------------

TEST(AppConfig, MultipleCoralsRoundTrip) {
    AppConfig cfg;
    for (int i = 0; i < 3; i++) {
        CorralWindowConfig c;
        c.Left = i * 100.0;
        cfg.Corrals.push_back(c);
    }
    auto back = toJson(cfg).get<AppConfig>();
    ASSERT_EQ(back.Corrals.size(), 3u);
    EXPECT_DOUBLE_EQ(back.Corrals[2].Left, 200.0);
}

// ---------------------------------------------------------------------------
// Chrome opacity: backward compatibility and load-time clamping
// ---------------------------------------------------------------------------

TEST(MissingField, ChromeOpacity_GetsDefaults) {
    // Config written before header/border opacity existed: the corral must look
    // exactly as it did, i.e. the previously hard-coded values.
    nlohmann::json j = R"({"Left":10,"Top":20,"TitleBarHeight":26})"_json;
    auto cfg = j.get<CorralWindowConfig>();
    EXPECT_EQ(cfg.HeaderOpacity, 240);
    EXPECT_EQ(cfg.BorderOpacity, 255);
}

TEST(ChromeOpacity, RoundTrip) {
    CorralWindowConfig orig;
    orig.HeaderOpacity = 96;
    orig.BorderOpacity = 0;
    auto back = toJson(orig).get<CorralWindowConfig>();
    EXPECT_EQ(back.HeaderOpacity, 96);
    EXPECT_EQ(back.BorderOpacity, 0);
}

TEST(Normalize, ClampsHandEditedHeaderOpacity) {
    // A hand-edited config must not be able to produce a corral that is both
    // invisible and undraggable.
    AppConfig cfg;
    CorralWindowConfig corral;
    corral.HeaderOpacity = 0;
    corral.BorderOpacity = 900;
    cfg.Corrals.push_back(corral);
    cfg.DefaultHeaderOpacity = -5;
    cfg.DefaultBorderOpacity = -5;

    Config::Normalize(cfg);

    EXPECT_EQ(cfg.Corrals[0].HeaderOpacity, 20);
    EXPECT_EQ(cfg.Corrals[0].BorderOpacity, 255);
    EXPECT_EQ(cfg.DefaultHeaderOpacity, 20);
    EXPECT_EQ(cfg.DefaultBorderOpacity, 0);
}

TEST(Normalize, ClampsHandEditedSizesToTheDialogRanges) {
    // A 0 header cannot be dragged, IconOpacity 256 wraps to 0 as a BYTE, and
    // tint 300 makes the colour maths go negative.
    AppConfig cfg;
    CorralWindowConfig corral;
    CorralTabConfig tab;
    tab.HeaderFontSize = 0;
    corral.Tabs.push_back(tab);
    tab.HeaderFontSize = 100000;
    corral.Tabs.push_back(tab);
    corral.TitleBarHeight = 0;
    corral.IconOpacity = 256;
    corral.IconTintStrength = 300;
    corral.IconSpacingXPercent = 10;
    corral.IconSpacingYPercent = 900;
    cfg.Corrals.push_back(corral);
    cfg.DefaultTitleBarHeight = 900;
    cfg.DefaultIconOpacity = 0;
    cfg.DefaultIconTintStrength = -1;
    cfg.DefaultIconSpacingXPercent = 900;
    cfg.DefaultIconSpacingYPercent = -10;
    cfg.DefaultHeaderFontSize = -10;

    Config::Normalize(cfg);

    const CorralWindowConfig &c = cfg.Corrals[0];
    EXPECT_EQ(c.TitleBarHeight, 20);
    EXPECT_EQ(c.IconOpacity, 255);
    EXPECT_EQ(c.IconTintStrength, 255);
    EXPECT_EQ(c.IconSpacingXPercent, 50);
    EXPECT_EQ(c.IconSpacingYPercent, 200);
    EXPECT_EQ(c.Tabs[0].HeaderFontSize, 1);
    EXPECT_EQ(c.Tabs[1].HeaderFontSize, 1638);
    EXPECT_EQ(cfg.DefaultTitleBarHeight, 64);
    EXPECT_EQ(cfg.DefaultIconOpacity, 5);
    EXPECT_EQ(cfg.DefaultIconTintStrength, 0);
    EXPECT_EQ(cfg.DefaultIconSpacingXPercent, 200);
    EXPECT_EQ(cfg.DefaultIconSpacingYPercent, 50);
    EXPECT_EQ(cfg.DefaultHeaderFontSize, 1);
}

TEST(Normalize, KeepsEverySizeTheDialogsCanSet) {
    // The ends of each slider range, and an odd font size the font picker takes
    AppConfig cfg;
    CorralWindowConfig low, high;
    CorralTabConfig tab;
    tab.HeaderFontSize = 5;
    low.Tabs.push_back(tab);
    low.TitleBarHeight = 20;
    low.IconOpacity = 5;
    low.IconTintStrength = 0;
    low.IconSpacingXPercent = 50;
    low.IconSpacingYPercent = 50;
    tab.HeaderFontSize = 96;
    high.Tabs.push_back(tab);
    high.TitleBarHeight = 64;
    high.IconOpacity = 255;
    high.IconTintStrength = 255;
    high.IconSpacingXPercent = 200;
    high.IconSpacingYPercent = 200;
    cfg.Corrals = {low, high};
    const AppConfig before = cfg;

    Config::Normalize(cfg);

    for (size_t i = 0; i < 2; i++) {
        const CorralWindowConfig &was = before.Corrals[i], &now = cfg.Corrals[i];
        EXPECT_EQ(now.TitleBarHeight, was.TitleBarHeight);
        EXPECT_EQ(now.IconOpacity, was.IconOpacity);
        EXPECT_EQ(now.IconTintStrength, was.IconTintStrength);
        EXPECT_EQ(now.IconSpacingXPercent, was.IconSpacingXPercent);
        EXPECT_EQ(now.IconSpacingYPercent, was.IconSpacingYPercent);
        EXPECT_EQ(now.Tabs[0].HeaderFontSize, was.Tabs[0].HeaderFontSize);
    }
    // The stock defaults pass untouched as well
    EXPECT_EQ(cfg.DefaultTitleBarHeight, AppConfig().DefaultTitleBarHeight);
    EXPECT_EQ(cfg.DefaultIconOpacity, AppConfig().DefaultIconOpacity);
    EXPECT_EQ(cfg.DefaultIconTintStrength, AppConfig().DefaultIconTintStrength);
    EXPECT_EQ(cfg.DefaultHeaderFontSize, AppConfig().DefaultHeaderFontSize);
}

TEST(Normalize, ReplacesMalformedColors) {
    // The renderers sscanf these into uninitialised locals; a colour that does
    // not parse must never reach them.
    AppConfig cfg;
    CorralWindowConfig corral;
    CorralTabConfig tab;
    tab.ColorHex = "#zz000000";
    tab.HeaderFontColor = "FFFFFF";
    corral.IconTintColor = "#12";
    corral.Tabs.push_back(tab);
    cfg.Corrals.push_back(corral);
    cfg.DefaultColorHex = "";

    Config::Normalize(cfg);

    EXPECT_EQ(cfg.Corrals[0].Tabs[0].ColorHex, CorralTabConfig().ColorHex);
    EXPECT_EQ(cfg.Corrals[0].Tabs[0].HeaderFontColor, CorralTabConfig().HeaderFontColor);
    EXPECT_EQ(cfg.Corrals[0].IconTintColor, CorralWindowConfig().IconTintColor);
    EXPECT_EQ(cfg.DefaultColorHex, AppConfig().DefaultColorHex);
}

TEST(Normalize, ReplacesColorsWithTheWrongNumberOfDigits) {
    // The ARGB readers skip anything shorter than 8 digits, and more than 8
    // overflow "%x": validation must agree with them.
    AppConfig cfg;
    CorralWindowConfig corral;
    CorralTabConfig tab;
    tab.ColorHex = "#FF0000";
    tab.HeaderFontColor = "#FFFFFFFF";
    corral.IconTintColor = "#0000FF0";
    corral.Tabs.push_back(tab);
    cfg.Corrals.push_back(corral);
    cfg.DefaultColorHex = "#7F0000FF00";
    cfg.DefaultHeaderFontColor = "#FFFFF";

    Config::Normalize(cfg);

    EXPECT_EQ(cfg.Corrals[0].Tabs[0].ColorHex, CorralTabConfig().ColorHex);
    EXPECT_EQ(cfg.Corrals[0].Tabs[0].HeaderFontColor, CorralTabConfig().HeaderFontColor);
    EXPECT_EQ(cfg.Corrals[0].IconTintColor, CorralWindowConfig().IconTintColor);
    EXPECT_EQ(cfg.DefaultColorHex, AppConfig().DefaultColorHex);
    EXPECT_EQ(cfg.DefaultHeaderFontColor, AppConfig().DefaultHeaderFontColor);
}

TEST(Normalize, KeepsValidColors) {
    AppConfig cfg;
    CorralWindowConfig corral;
    CorralTabConfig tab;
    tab.ColorHex = "#7F00ff00";
    tab.HeaderFontColor = "#abcDEF";
    corral.IconTintColor = "#123456";
    corral.Tabs.push_back(tab);
    cfg.Corrals.push_back(corral);
    cfg.DefaultColorHex = "#80FFFFFF";

    Config::Normalize(cfg);

    EXPECT_EQ(cfg.Corrals[0].Tabs[0].ColorHex, "#7F00ff00");
    EXPECT_EQ(cfg.Corrals[0].Tabs[0].HeaderFontColor, "#abcDEF");
    EXPECT_EQ(cfg.Corrals[0].IconTintColor, "#123456");
    EXPECT_EQ(cfg.DefaultColorHex, "#80FFFFFF");
}

TEST(Normalize, LeavesValidValuesAlone) {
    AppConfig cfg;
    CorralWindowConfig corral;
    corral.HeaderOpacity = 128;
    corral.BorderOpacity = 0;
    cfg.Corrals.push_back(corral);

    Config::Normalize(cfg);

    EXPECT_EQ(cfg.Corrals[0].HeaderOpacity, 128);
    EXPECT_EQ(cfg.Corrals[0].BorderOpacity, 0);
}

// ---------------------------------------------------------------------------
// Load / Save against real files: backup and recovery of an unreadable config
// ---------------------------------------------------------------------------

namespace {

// A fresh, empty folder under %TEMP% that is removed again when the test ends.
class ConfigFiles : public ::testing::Test {
protected:
    std::wstring dir;
    std::wstring path;

    void SetUp() override {
        wchar_t temp[MAX_PATH];
        GetTempPathW(MAX_PATH, temp);
        dir = std::wstring(temp) + L"DexCorralTests_" + std::to_wstring(GetCurrentProcessId()) +
              L"_" + std::to_wstring(GetTickCount64());
        CreateDirectoryW(dir.c_str(), nullptr);
        path = dir + L"\\config.json";
    }

    void TearDown() override {
        for (const wchar_t* name : {L"\\config.json", L"\\config.bak", L"\\config.corrupt.json", L"\\config.json.tmp"})
        {
            SetFileAttributesW((dir + name).c_str(), FILE_ATTRIBUTE_NORMAL);
            DeleteFileW((dir + name).c_str());
        }
        RemoveDirectoryW(dir.c_str());
    }

    static bool Exists(const std::wstring& p) {
        return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
    }

    static void WriteText(const std::wstring& p, const std::string& text) {
        std::ofstream f(p.c_str(), std::ios::binary | std::ios::trunc);
        f << text;
    }

    static std::string ReadText(const std::wstring& p) {
        std::ifstream f(p.c_str(), std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    }

    static AppConfig OneCorral(double width) {
        AppConfig c;
        CorralWindowConfig corral;
        corral.Width = width;
        c.Corrals.push_back(corral);
        return c;
    }
};

} // namespace

TEST_F(ConfigFiles, MissingFile_GivesDefaultsAndWritesNothing) {
    ConfigLoadStatus status = ConfigLoadStatus::Ok;
    AppConfig c = Config::LoadFrom(path, &status);
    EXPECT_EQ(status, ConfigLoadStatus::Missing);
    EXPECT_TRUE(c.Corrals.empty());
    EXPECT_FALSE(Exists(Config::GetBackupPath(path)));
    EXPECT_FALSE(Exists(Config::GetCorruptPath(path)));
}

TEST_F(ConfigFiles, SaveReportsFailure_AndLeavesTheFileAlone) {
    EXPECT_FALSE(Config::SaveTo(path + L"/no-such-folder/config.json", OneCorral(1)));
    EXPECT_FALSE(Exists(path));
}

TEST_F(ConfigFiles, SaveOverReadOnlyFile_FailsWithTheMovesError) {
    WriteText(path, "{}");
    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_READONLY);
    EXPECT_FALSE(Config::SaveTo(path, OneCorral(1)));
    const DWORD error = GetLastError(); // Not the temp file cleanup's
    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    EXPECT_EQ(error, (DWORD)ERROR_ACCESS_DENIED);
    EXPECT_EQ(ReadText(path), "{}");
    EXPECT_FALSE(Exists(path + L".tmp"));
}

TEST_F(ConfigFiles, SaveThenLoad_RoundTripsAndKeepsBackup) {
    EXPECT_TRUE(Config::SaveTo(path, OneCorral(444)));

    ConfigLoadStatus status = ConfigLoadStatus::Missing;
    AppConfig c = Config::LoadFrom(path, &status);
    EXPECT_EQ(status, ConfigLoadStatus::Ok);
    ASSERT_EQ(c.Corrals.size(), 1u);
    EXPECT_DOUBLE_EQ(c.Corrals[0].Width, 444.0);
    EXPECT_TRUE(Exists(Config::GetBackupPath(path)));
    EXPECT_FALSE(Exists(path + L".tmp"));
}

TEST_F(ConfigFiles, UnreadableFile_RestoresBackupAndKeepsTheBadFile) {
    Config::SaveTo(path, OneCorral(444));
    Config::LoadFrom(path); // clean load: this is what writes config.bak

    const std::string broken = "{ \"Corrals\": [ { \"Width\": 444, } ";
    WriteText(path, broken);

    ConfigLoadStatus status = ConfigLoadStatus::Ok;
    AppConfig c = Config::LoadFrom(path, &status);
    EXPECT_EQ(status, ConfigLoadStatus::RestoredFromBackup);
    ASSERT_EQ(c.Corrals.size(), 1u);
    EXPECT_DOUBLE_EQ(c.Corrals[0].Width, 444.0);
    EXPECT_EQ(ReadText(Config::GetCorruptPath(path)), broken);
}

TEST_F(ConfigFiles, UnreadableFile_DoesNotOverwriteTheBackup) {
    Config::SaveTo(path, OneCorral(444));
    Config::LoadFrom(path);
    const std::string goodBackup = ReadText(Config::GetBackupPath(path));

    WriteText(path, "not json at all");
    Config::LoadFrom(path);
    Config::LoadFrom(path); // a second start before anything was saved

    EXPECT_EQ(ReadText(Config::GetBackupPath(path)), goodBackup);
}

TEST_F(ConfigFiles, UnreadableFile_WithoutBackup_ResetsAndKeepsTheBadFile) {
    WriteText(path, "");

    ConfigLoadStatus status = ConfigLoadStatus::Ok;
    AppConfig c = Config::LoadFrom(path, &status);
    EXPECT_EQ(status, ConfigLoadStatus::Reset);
    EXPECT_TRUE(c.Corrals.empty());
    EXPECT_TRUE(Exists(Config::GetCorruptPath(path)));
}

TEST_F(ConfigFiles, UnreadableFile_NotKept_HoldsSavesUntilTheCopyWorks) {
    const std::wstring corrupt = Config::GetCorruptPath(path);
    WriteText(corrupt, "older");
    SetFileAttributesW(corrupt.c_str(), FILE_ATTRIBUTE_READONLY); // CopyFileW cannot replace it
    const std::string broken = "not json at all";
    WriteText(path, broken);

    ConfigLoadStatus status = ConfigLoadStatus::Ok;
    Config::LoadFrom(path, &status);
    EXPECT_EQ(status, ConfigLoadStatus::NotKept);
    EXPECT_TRUE(Config::SavesHeld());

    EXPECT_FALSE(Config::SaveTo(path, OneCorral(1)));
    EXPECT_EQ(ReadText(path), broken);

    SetFileAttributesW(corrupt.c_str(), FILE_ATTRIBUTE_NORMAL);
    EXPECT_TRUE(Config::SaveTo(path, OneCorral(1)));
    EXPECT_FALSE(Config::SavesHeld());
    EXPECT_EQ(ReadText(corrupt), broken);
    EXPECT_NE(ReadText(path), broken);
}

TEST_F(ConfigFiles, OnlyLockedAtStart_IsNotWrittenOverOnceItReads) {
    // Loaded from the backup because config.json could not be read nor kept;
    // later it reads fine: it was newer than the backup and must survive
    const std::wstring corrupt = Config::GetCorruptPath(path);
    WriteText(corrupt, "older");
    SetFileAttributesW(corrupt.c_str(), FILE_ATTRIBUTE_READONLY);
    WriteText(path, "not json at all");
    ConfigLoadStatus status = ConfigLoadStatus::Ok;
    Config::LoadFrom(path, &status);
    ASSERT_EQ(status, ConfigLoadStatus::NotKept);

    ASSERT_TRUE(Config::SaveTo(path + L".good", OneCorral(7)));
    const std::string good = ReadText(path + L".good");
    WriteText(path, good);
    DeleteFileW((path + L".good").c_str());
    SetFileAttributesW(corrupt.c_str(), FILE_ATTRIBUTE_NORMAL);

    EXPECT_FALSE(Config::SaveTo(path, OneCorral(1)));
    EXPECT_TRUE(Config::SavesHeld());
    EXPECT_EQ(ReadText(path), good);

    // Deleting the file releases the hold (and leaves no held state behind)
    DeleteFileW(path.c_str());
    EXPECT_TRUE(Config::SaveTo(path, OneCorral(1)));
    EXPECT_FALSE(Config::SavesHeld());
}

TEST_F(ConfigFiles, WrongType_CountsAsUnreadable) {
    // Valid JSON, but "Corrals" is not an array: must not be mistaken for a good file
    WriteText(path, "{ \"Corrals\": 5 }");

    ConfigLoadStatus status = ConfigLoadStatus::Ok;
    Config::LoadFrom(path, &status);
    EXPECT_EQ(status, ConfigLoadStatus::Reset);
}

TEST_F(ConfigFiles, DeletedFile_DoesNotResurrectTheBackup) {
    Config::SaveTo(path, OneCorral(444));
    Config::LoadFrom(path);
    DeleteFileW(path.c_str());

    ConfigLoadStatus status = ConfigLoadStatus::Ok;
    AppConfig c = Config::LoadFrom(path, &status);
    EXPECT_EQ(status, ConfigLoadStatus::Missing);
    EXPECT_TRUE(c.Corrals.empty());
}
TEST(MissingField, ExpandOnHover_DefaultsToOn) {
    // A config written before the setting existed must keep the old behaviour
    nlohmann::json j = R"({"Left":10,"Top":20})"_json;
    auto corral = j.get<CorralWindowConfig>();
    EXPECT_TRUE(corral.ExpandOnHover);
}

TEST(CorralWindowConfig, ExpandOnHover_RoundTripsWhenOff) {
    CorralWindowConfig orig;
    orig.ExpandOnHover = false;
    auto back = toJson(orig).get<CorralWindowConfig>();
    EXPECT_FALSE(back.ExpandOnHover);
}
TEST(CorralTabConfig, UseAccentColor_RoundTripsAndDefaultsToOff)
{
    EXPECT_FALSE(CorralTabConfig{}.UseAccentColor);
    EXPECT_FALSE(AppConfig{}.DefaultUseAccentColor);

    CorralTabConfig tab;
    tab.UseAccentColor = true;
    nlohmann::json j = tab;
    EXPECT_TRUE(j.get<CorralTabConfig>().UseAccentColor);

    // A config written before the setting existed
    j.erase("UseAccentColor");
    EXPECT_FALSE(j.get<CorralTabConfig>().UseAccentColor);
}

TEST(ConfigPresets, OwnPresetsSurviveARoundTrip)
{
    AppConfig orig;
    AppearanceSettings look;
    look.ColorHex = "#80112233";
    look.UseAccentColor = true;
    look.TitleBarHeight = 30;
    look.HeaderFontName = "Arial";
    orig.Presets.push_back({"Mine", look});

    nlohmann::json j = orig;
    AppConfig back = j.get<AppConfig>();
    ASSERT_EQ(back.Presets.size(), 1u);
    EXPECT_EQ(back.Presets[0].Name, "Mine");
    EXPECT_EQ(back.Presets[0].Look.ColorHex, "#80112233");
    EXPECT_TRUE(back.Presets[0].Look.UseAccentColor);
    EXPECT_EQ(back.Presets[0].Look.TitleBarHeight, 30);
    EXPECT_EQ(back.Presets[0].Look.HeaderFontName, "Arial");
}

TEST(ConfigPresets, AConfigWithoutPresetsLoadsWithNone)
{
    AppConfig back = nlohmann::json::parse("{}").get<AppConfig>();
    EXPECT_TRUE(back.Presets.empty());
}

TEST(ConfigPresets, NormalizeCleansOwnPresets)
{
    AppConfig cfg;
    AppearanceSettings bad;
    bad.ColorHex = "nonsense";
    bad.TitleBarHeight = 900;
    cfg.Presets.push_back({"  Odd ", bad});
    cfg.Presets.push_back({"   ", bad});
    Config::Normalize(cfg);

    ASSERT_EQ(cfg.Presets.size(), 1u);
    EXPECT_EQ(cfg.Presets[0].Name, "Odd");
    EXPECT_EQ(cfg.Presets[0].Look.ColorHex, AppConfig{}.DefaultColorHex);
    EXPECT_EQ(cfg.Presets[0].Look.TitleBarHeight, 64);
}

TEST(ConfigTheme, ThemeSurvivesARoundTripAndDefaultsToWindows)
{
    EXPECT_EQ(AppConfig{}.Theme, "");
    AppConfig orig;
    orig.Theme = "dark";
    nlohmann::json j = orig;
    EXPECT_EQ(j.get<AppConfig>().Theme, "dark");
}

TEST(ConfigTheme, OnlyLightAndDarkOverrideWindows)
{
    EXPECT_EQ(DialogSkin::ThemeOverride(""), -1);
    EXPECT_EQ(DialogSkin::ThemeOverride("light"), 0);
    EXPECT_EQ(DialogSkin::ThemeOverride("dark"), 1);
    EXPECT_EQ(DialogSkin::ThemeOverride("purple"), -1);
}

TEST(ConfigPresets, ABrokenPresetEntryDoesNotSpoilTheConfig)
{
    const auto j = nlohmann::json::parse(
        R"({"Language":"de","Presets":[{"Name":7,"Look":{}},"text",{"Name":"Good","Look":{"TitleBarHeight":"tall"}}]})");
    AppConfig cfg = j.get<AppConfig>();
    Config::Normalize(cfg);

    EXPECT_EQ(cfg.Language, "de");
    ASSERT_EQ(cfg.Presets.size(), 1u);
    EXPECT_EQ(cfg.Presets[0].Name, "Good");
    EXPECT_EQ(cfg.Presets[0].Look.TitleBarHeight, AppearanceSettings{}.TitleBarHeight);
}

// --- Audit #182 -------------------------------------------------------------

TEST_F(ConfigFiles, BrieflyLockedFile_IsWaitedForInsteadOfRestoringTheBackup) {
    ASSERT_TRUE(Config::SaveTo(path, OneCorral(111)));
    ASSERT_TRUE(Config::SaveTo(Config::GetBackupPath(path), OneCorral(222)));

    // Another program (a virus scanner at sign-in) holds the file for a moment
    HANDLE lock = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    ASSERT_NE(lock, INVALID_HANDLE_VALUE);
    HANDLE releaser = CreateThread(nullptr, 0, [](LPVOID h) -> DWORD {
        Sleep(300);
        CloseHandle((HANDLE)h);
        return 0;
    }, lock, 0, nullptr);

    ConfigLoadStatus status = ConfigLoadStatus::Reset;
    AppConfig c = Config::LoadFrom(path, &status);
    WaitForSingleObject(releaser, INFINITE);
    CloseHandle(releaser);

    EXPECT_EQ(status, ConfigLoadStatus::Ok);
    ASSERT_EQ(c.Corrals.size(), 1u);
    EXPECT_EQ(c.Corrals[0].Width, 111);
    EXPECT_FALSE(Exists(Config::GetCorruptPath(path)));
}

TEST(ConfigFirstCorral, AConfigWithCorralsCountsAsSeeded) {
    AppConfig c;
    EXPECT_FALSE(c.FirstCorralSeeded);
    Config::Normalize(c);
    EXPECT_FALSE(c.FirstCorralSeeded); // No Corrals yet: the first run still has to create one

    c.Corrals.push_back(CorralWindowConfig());
    Config::Normalize(c);
    EXPECT_TRUE(c.FirstCorralSeeded); // An existing layout: never seed again, also when it is emptied later
}

TEST(ConfigFirstCorral, SeededSurvivesARoundTripWithNoCorrals) {
    AppConfig c;
    c.FirstCorralSeeded = true;
    AppConfig back = nlohmann::json::parse(nlohmann::json(c).dump()).get<AppConfig>();
    Config::Normalize(back);
    EXPECT_TRUE(back.FirstCorralSeeded);
    EXPECT_TRUE(back.Corrals.empty());
}

TEST(ConfigExtensions, RoundTripsAndDefaultsToNone) {
    EXPECT_TRUE(CorralTabConfig{}.Extensions.empty());

    CorralTabConfig tab;
    tab.Extensions = "pdf; docx";
    nlohmann::json j = tab;
    EXPECT_EQ(j.get<CorralTabConfig>().Extensions, "pdf; docx");

    // A config written before the setting existed
    j.erase("Extensions");
    EXPECT_TRUE(j.get<CorralTabConfig>().Extensions.empty());
}

TEST(ConfigExtensions, NormalizeKeepsValidOnesAndGivesEachToTheFirstTab) {
    AppConfig c;
    CorralWindowConfig first, second;
    CorralTabConfig a, b, v, d;
    a.Extensions = "*.PDF, .docx; Invoice*.pdf; lnk";  // Hand-edited: cleaned to the stored form
    b.Extensions = "docx; xlsx";                       // docx belongs to the first tab
    v.IsVirtual = true;
    v.Extensions = "*.TXT; pdf";                       // A virtual tab's filter: cleaned, claims nothing
    d.Extensions = "PDF; txt";                         // pdf taken; txt is free, the virtual tab only filters
    first.Tabs = {a, b};
    second.Tabs = {v, d};
    c.Corrals = {first, second};

    Config::Normalize(c);

    EXPECT_EQ(c.Corrals[0].Tabs[0].Extensions, "pdf; docx");
    EXPECT_EQ(c.Corrals[0].Tabs[1].Extensions, "xlsx");
    EXPECT_EQ(c.Corrals[1].Tabs[0].Extensions, "txt; pdf");
    EXPECT_EQ(c.Corrals[1].Tabs[1].Extensions, "txt");
}
