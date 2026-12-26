// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared by app.cpp and the screens/ files: one App class split by screen.
#pragma once
#include "app.h"
#include "net.h"
#include "launchlog.h"
#include "log.h"

#include <set>
#include <ctime>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <sstream>
#include <cctype>
#include <map>
#include "stb_image.h"
#include <cstdlib>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <cmath>
#include <cstdio>


#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-const-variable"

namespace spark {


namespace {

constexpr int kRowH = 42;
constexpr int kListTop = 72;
constexpr int kListRows = 8;
constexpr int kHelpY = 440;
constexpr int kSysCols = 4, kSysRows = 3;  // Systems: a grid of console cards
constexpr double kSplashMin = 1.5;      // seconds the splash stays up (safe-mode window)
constexpr double kCoreStartTimeout = 20;  // seconds to wait for Main to load a core
constexpr double kReturnPause = 0.8;

// Home tiles: two rows of three.
const char* kTiles[6] = {"All games", "Systems", "Activity", "Favorites", "Settings", "Apps"};
constexpr int kTileAll = 0, kTileSystems = 1, kTileActivity = 2, kTileFavorites = 3, kTileSettings = 4, kTileApps = 5;
constexpr int kTileCount = 6;
// Settings rows, in order.
// Settings opens on these groups; A goes into one.
struct SetGroup {
    const char* name;
    const char* about;
    std::vector<SetRow> rows;
};
const SetGroup kSetGroups[] = {
    {"Appearance", "Colors, layouts, box art and the screensaver.", {SetRow::Theme, SetRow::Wallpapers, SetRow::TextSize, SetRow::HomeLayout, SetRow::ListView, SetRow::SystemsView, SetRow::ConsoleArt, SetRow::ScreenLook, SetRow::BoxArt, SetRow::ArtStyle, SetRow::ArtRefresh, SetRow::Screensaver, SetRow::SaverStyle, SetRow::SaverGames}},
    {"Start-up", "What you see first, and starting Spark when the MiSTer turns on.", {SetRow::StartWith, SetRow::BootStart}},
    {"Controllers", "Set up your controllers and the button shortcuts for games.", {SetRow::Controller, SetRow::ResetPads, SetRow::Hotkeys}},
    {"Network", "The upload page, your accounts, Discord and the radio.", {SetRow::Upload, SetRow::ScreenScraper, SetRow::Discord, SetRow::RadioInGames}},
    {"Library", "Find new games, and get box art and details for them.", {SetRow::Rescan, SetRow::HideSystems, SetRow::Cores, SetRow::Details}},
    {"Sources", "Choose where box art and game details come from.", {SetRow::SrcArtLibretro, SetRow::SrcArtSS, SetRow::SrcGuess, SetRow::SrcMetaLibretro, SetRow::TheGamesDB, SetRow::Wiki, SetRow::SrcGamelist}},
    {"System", "Updates, leaving Spark, and more about it.", {SetRow::Updates, SetRow::Channel, SetRow::UpdateAll, SetRow::TimeZone, SetRow::DetailedLog, SetRow::About, SetRow::Exit, SetRow::Uninstall}},
};
constexpr int kSetGroupCount = int(sizeof kSetGroups / sizeof kSetGroups[0]);
enum Confirm { kConfirmNone, kConfirmUninstall, kConfirmRestart, kConfirmInstall };
// "0.2.0-test.7" -> "0.2.0 test 7", for showing.
std::string pretty_version(std::string v) {
    size_t t = v.find("-test.");
    if (t != std::string::npos) v.replace(t, 6, " test ");
    return v;
}

bool row_cycles(SetRow r) {
    return r == SetRow::StartWith || r == SetRow::Theme || r == SetRow::HomeLayout || r == SetRow::ListView || r == SetRow::SystemsView || r == SetRow::ConsoleArt || r == SetRow::BootStart || r == SetRow::BoxArt || r == SetRow::ArtStyle ||
           r == SetRow::Upload || r == SetRow::UpdateAll || r == SetRow::Wiki || r == SetRow::TheGamesDB || r == SetRow::Discord || r == SetRow::RadioInGames || r == SetRow::DetailedLog || r == SetRow::Screensaver ||
           r == SetRow::SaverStyle || r == SetRow::SaverGames || r == SetRow::SrcArtLibretro || r == SetRow::SrcArtSS ||
           r == SetRow::SrcGuess || r == SetRow::SrcMetaLibretro || r == SetRow::SrcGamelist || r == SetRow::Channel || r == SetRow::TimeZone || r == SetRow::TextSize || r == SetRow::Wallpapers;
}

// Controller setup asks for these, in this order.
const Button kPadSteps[] = {Button::Up, Button::Down, Button::Left, Button::Right, Button::A, Button::B,
                            Button::X,  Button::Y,    Button::L,    Button::R,     Button::L2,
                            Button::R2, Button::Start, Button::Select};
constexpr int kPadStepCount = int(sizeof kPadSteps / sizeof kPadSteps[0]);
constexpr double kPadSkipHold = 2.0;  // seconds: hold to skip a step, or B to start over
const Color kSetGreen = Color::hex(0x7BD88F);

// Time zones for the clock, as POSIX TZ strings (these work without the
// zoneinfo files the MiSTer doesn't have), with daylight saving where it's used.
const char* kTimeZones[][2] = {
    {"", "MiSTer\xE2\x80\x99s own"},
    {"HST10", "Hawaii"},
    {"AKST9AKDT,M3.2.0,M11.1.0", "Alaska"},
    {"PST8PDT,M3.2.0,M11.1.0", "US Pacific"},
    {"MST7", "Arizona"},
    {"MST7MDT,M3.2.0,M11.1.0", "US Mountain"},
    {"CST6CDT,M3.2.0,M11.1.0", "US Central"},
    {"EST5EDT,M3.2.0,M11.1.0", "US Eastern"},
    {"AST4ADT,M3.2.0,M11.1.0", "Atlantic Canada"},
    {"<-03>3", "Brazil (S\xC3\xA3o Paulo)"},
    {"GMT0BST,M3.5.0/1,M10.5.0", "UK and Ireland"},
    {"CET-1CEST,M3.5.0,M10.5.0/3", "Central Europe"},
    {"EET-2EEST,M3.5.0/3,M10.5.0/4", "Eastern Europe"},
    {"MSK-3", "Moscow"},
    {"<+04>-4", "Dubai"},
    {"IST-5:30", "India"},
    {"<+07>-7", "Bangkok, Jakarta"},
    {"<+08>-8", "China, Singapore, Perth"},
    {"JST-9", "Japan, Korea"},
    {"AEST-10AEDT,M10.1.0,M4.1.0/3", "Sydney, Melbourne"},
    {"AEST-10", "Brisbane"},
    {"NZST-12NZDT,M9.5.0,M4.1.0/3", "New Zealand"},
    {"UTC0", "UTC"},
};
constexpr int kTimeZoneCount = int(sizeof kTimeZones / sizeof kTimeZones[0]);

const char* kStartOptions[][2] = {
    {"home", "Home screen"}, {"library", "All games"}, {"favorites", "Favorites"}, {"resume", "Last game played"}};

std::string plural(int n, const char* one, const char* many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

// 2803 -> "2,803"
std::string group_digits(int n) {
    std::string s = std::to_string(n);
    for (int i = int(s.size()) - 3; i > (n < 0 ? 1 : 0); i -= 3) s.insert(size_t(i), ",");
    return s;
}

}  // namespace

static Color sys_color(const System& s) { return Color::hex(s.color); }
static const Color kOnColour = Color::hex(0x0D0E1A);  // text drawn on a system's colour

}  // namespace spark
#pragma GCC diagnostic pop
