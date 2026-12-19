// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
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

namespace spark {

volatile std::sig_atomic_t g_stop_requested = 0;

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
    {"Appearance", "Colors, layouts, box art and the screensaver.", {SetRow::Theme, SetRow::Wallpapers, SetRow::TextSize, SetRow::HomeLayout, SetRow::ListView, SetRow::SystemsView, SetRow::BoxArt, SetRow::ArtStyle, SetRow::ArtRefresh, SetRow::Screensaver, SetRow::SaverStyle, SetRow::SaverGames}},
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
    return r == SetRow::StartWith || r == SetRow::Theme || r == SetRow::HomeLayout || r == SetRow::ListView || r == SetRow::SystemsView || r == SetRow::BootStart || r == SetRow::BoxArt || r == SetRow::ArtStyle ||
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

App::App(Platform& platform, bool fast_start) : p_(platform), lib_(platform.root), fast_start_(fast_start) {}

App::~App() {
    if (scan_thread_.joinable()) scan_thread_.join();
    for (auto& w : wall_vis_)
        if (w.second.tex) SDL_DestroyTexture(w.second.tex);
    if (pad_body_) SDL_DestroyTexture(pad_body_);
    if (pad_back_) SDL_DestroyTexture(pad_back_);
}

double App::since(Clock::time_point t) const {
    return std::chrono::duration<double>(Clock::now() - t).count();
}

void App::start_scan() {
    if (scan_thread_.joinable()) scan_thread_.join();
    lib_.scan_started();
    scan_thread_ = std::thread([this] { lib_.scan(); });
}

int App::run() {
    g_ = std::make_unique<Gfx>(p_.renderer());
    std::string err;
    if (!g_->load_fonts(err)) {
        std::fprintf(stderr, "spark: %s\n", err.c_str());
        return 1;
    }

    net_init(p_.spark_dir());
    launch_log_init(p_.spark_dir());
    lib_.load_recent(p_.spark_dir());
    lib_.load_favorites(p_.spark_dir());
    activity_.load(p_.spark_dir(), p_.root);
    settings_.load(p_.spark_dir());
    apply_time_zone();
    g_->set_large_text(settings_.large_text);
    lib_.set_hidden(settings_.hidden_systems);
    lib_.set_core_choices(settings_.cores);
    theme::load_custom(p_.spark_dir());
    load_wallpapers();
    theme::apply(settings_.theme);
    pad_maps_ = load_pad_maps(p_.spark_dir());
    if (!pad_maps_.empty()) p_.set_pad_maps(pad_maps_);
    hotkeys_.load(p_.spark_dir());
    sync_hotkeys();
    art_ = std::make_unique<BoxArt>(p_.spark_dir());
    meta_ = std::make_unique<Metadata>(p_.spark_dir());
    wiki_ = std::make_unique<Wiki>(p_.spark_dir());
    tgdb_ = std::make_unique<TheGamesDB>(p_.spark_dir());
    radio_ = std::make_unique<Radio>(p_.spark_dir());
    radio_->set_volume(settings_.radio_volume);
    if (const char* sa = std::getenv("SPARK_SAVER_AFTER")) saver_after_ = std::chrono::seconds(std::atoi(sa));
    if (const char* se = std::getenv("SPARK_STATUS_EVERY")) status_every_ = std::chrono::seconds(std::max(1, std::atoi(se)));
    web_ = std::make_unique<WebServer>(p_.root, p_.spark_dir());
    web_->set_art(art_.get());
    publish_now_playing();
    art_->set_composed(settings_.art_composed);
    meta_->set_sources(settings_.meta_libretro, settings_.meta_gamelist);
    art_->set_sources(settings_.art_libretro, settings_.art_ss);
    updater_ = std::make_unique<Updater>(p_.root, p_.spark_dir());
    updater_->set_test_builds(settings_.test_builds);
    if (settings_.web) start_web();
    log_header();
    have_cache_ = lib_.load_cache(p_.spark_dir());
    if (have_cache_)
        std::fprintf(stderr, "spark: %d games from the cache; checking for changes\n", int(lib_.games().size()));
    started_ = state_since_ = Clock::now();
    stack_.push_back(View{Screen::Splash});
    start_scan();

    while (running_) {
        if (g_stop_requested) {
            std::fprintf(stderr, "spark: asked to stop\n");
            break;
        }
        for (const ButtonEvent& e : p_.poll()) {
            if (e.button == Button::Quit) running_ = false;
            else if (e.down) {
                last_input_ = Clock::now();
                if (saver_on_) {  // A plays the game on screen; any other button just wakes the screen
                    saver_on_ = false;
                    std::fprintf(stderr, "spark: screensaver: woken by %s after %s\n", button_name(e.button),
                                 Activity::duration(std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - saver_since_).count()).c_str());
                    dirty_ = true;
                    if (e.button == Button::A && !saver_dark_ && saver_shown_ >= 0 &&
                        saver_shown_ < int(lib_.games().size())) {
                        std::fprintf(stderr, "spark: screensaver: play %s\n", lib_.games()[saver_shown_].title.c_str());
                        launch(saver_shown_);
                    }
                    continue;
                }
                handle(e.button);
            }
        }
        {
            Screen now = top().screen;
            bool can = settings_.screensaver_min > 0 && now != Screen::InGame && now != Screen::Launching &&
                       now != Screen::Returning && now != Screen::Splash && now != Screen::PadSetup;
            if (!can) last_input_ = Clock::now();
            else if (!saver_on_ &&
                     Clock::now() - last_input_ >= (saver_after_.count() ? saver_after_
                                                                           : std::chrono::seconds(60 * settings_.screensaver_min)))
                saver_start();
            if (saver_on_ && !saver_dark_) {
                auto t = Clock::now();
                if (t - saver_since_ >= std::chrono::minutes(30)) {  // rest the screen: black
                    saver_dark_ = true;
                    std::fprintf(stderr, "spark: screensaver: went black (30 minutes on)\n");
                    dirty_ = true;
                } else {
                    if (t >= saver_next_) {  // the next game every 15 s (the wall: the next cover every 8 s)
                        ++saver_slide_;
                        saver_slide_since_ = t;
                        saver_next_ = t + std::chrono::seconds(saver_style_now() == "wall" ? 8 : 15);
                        dirty_ = true;
                    }
                    if (t >= saver_frame_) {  // slow movement: a few frames a second is enough
                        std::string st = saver_style_now();
                        bool radio_on = radio_->state() == Radio::State::Playing || radio_->state() == Radio::State::Connecting;
                        saver_frame_ = t + std::chrono::milliseconds(st == "clock" && !radio_on ? 1000 : st == "wall" ? 66 : 100);
                        dirty_ = true;
                    }
                }
            }
        }
        tick();
        log_tick();
        {
            Screen now = top().screen;
            bool busy = now == Screen::InGame || now == Screen::Launching;
            art_->set_paused(busy);  // the core may be reading the SD card
            meta_->set_paused(busy);
            wiki_->set_paused(busy);
            tgdb_->set_paused(busy);
            bool tgdb_news = !busy && tgdb_->take_changes();
            if (tgdb_news) count_details();
            if ((!busy && wiki_->take_changes()) || tgdb_news) {
                info_lines_game_ = -1;
                dirty_ = true;
            }
            if (!busy && meta_->take_changes()) {
                info_lines_game_ = -1;
                count_details();
                dirty_ = true;
            }
            if (!busy && meta_->busy() != meta_was_busy_) {  // the Settings row's line changes
                meta_was_busy_ = meta_->busy();
                dirty_ = true;
            }
            if (busy && !settings_.radio_in_games && radio_->state() != Radio::State::Off) {
                radio_resume_ = radio_->state() == Radio::State::Error ? "" : radio_->playing_url();
                radio_->stop();
            }
            if (!busy && !radio_resume_.empty()) {  // back from the game: the station again
                for (const Station& st : radio_->stations())
                    if (st.url == radio_resume_) radio_->play(st);
                radio_resume_.clear();
            }
            if (radio_->take_changes()) {
                dirty_ = true;
                if (!busy && top().screen != Screen::Returning) publish_now_playing();  // the station or song changed
                else push_live();
            }
            web_->set_busy(busy);
            if (!busy) update_web();
            if (!busy && art_->take_changes(p_.renderer())) dirty_ = true;
        }

        Screen s = top().screen;
        if (s != Screen::InGame && s != Screen::Launching &&
            Clock::now() - net_at_ >= std::chrono::milliseconds(1000)) {
            sample_net();
            if (s == Screen::Settings && top().system >= 0 &&
                std::string(kSetGroups[top().system].name) == "Network")
                dirty_ = true;
        }
        if (letter_flash_ && Clock::now() >= letter_flash_until_) {  // the big letter goes away
            letter_flash_ = 0;
            dirty_ = true;
        }
        if (s == Screen::Home && marquee_ && home_area_ == 0 && Clock::now() >= next_marquee_frame_) {
            next_marquee_frame_ = Clock::now() + std::chrono::milliseconds(33);  // ~30 fps is smooth enough
            dirty_ = true;
        }
        if ((s == Screen::Radio || s == Screen::Apps) && radio_->state() != Radio::State::Off && Clock::now() >= next_radio_frame_) {
            next_radio_frame_ = Clock::now() + std::chrono::milliseconds(100);  // the moving bars
            dirty_ = true;
        }
        if (art_status_shown() && Clock::now() >= next_status_frame_) {
            next_status_frame_ = Clock::now() + std::chrono::milliseconds(status_scrolling_ ? 33 : 120);
            dirty_ = true;
        }
        bool animating = s == Screen::Splash || s == Screen::Launching || s == Screen::Returning ||
                         (s == Screen::PadSetup && pad_held_ >= 0) || (s == Screen::ArtFinder && art_find_anim_);
        if (s != Screen::InGame && (dirty_ || animating)) {
            draw();
            p_.present();
            g_->trim_cache();
            dirty_ = false;
        }
        // Sleep: ~60 fps while the UI is up, much less while a game runs.
        SDL_Delay(s == Screen::InGame ? 250 : 16);
    }
    return exit_code_;
}

// ---------------------------------------------------------------------------
// State changes
// ---------------------------------------------------------------------------

void App::push(View v) {
    stack_.push_back(std::move(v));
    dirty_ = true;
}

void App::pop() {
    if (stack_.size() > 1) stack_.pop_back();
    dirty_ = true;
}

void App::show_message(const std::string& title, const std::string& body) {
    View v{Screen::Message};
    v.title = title;
    v.body = body;
    push(v);
}

void App::open_games(int system) {
    View v{Screen::Games};
    v.system = system;
    v.items = system < 0 ? lib_.all_sorted() : lib_.games_for(system);
    if (v.items.empty()) {
        if (system < 0)
            show_message("No games yet", "Put games on the SD card in a folder for each system, like games/SNES. "
                                         "You can also add them from your phone or computer on the upload page" +
                                             (web_address_.empty() ? std::string(".") : ": " + web_address_));
        else
            show_message("No " + Library::systems()[system].name + " games yet",
                         "Put them in games/" + Library::systems()[system].folders[0] +
                             " on the SD card, or add them on the upload page" +
                             (web_address_.empty() ? std::string(".") : ": " + web_address_));
        return;
    }
    push(v);
}

void App::open_favorites() {
    View v{Screen::Games};
    v.system = kFavoritesList;
    v.items = lib_.favorites();
    if (v.items.empty()) {
        show_message("No favorites yet", "Press X on any game in a list to add it here.\nPress X again to remove it.");
        return;
    }
    push(v);
}

void App::toggle_favorite() {
    View& v = top();
    if (v.screen != Screen::Games || v.items.empty()) return;
    const Game& g = lib_.games()[v.items[v.sel]];
    bool now = lib_.toggle_favorite(g, p_.spark_dir());
    std::fprintf(stderr, "spark: %s %s\n", now ? "favorite:" : "no longer a favorite:", g.title.c_str());
    if (!now && v.system == kFavoritesList) {
        // Gone from the Favorites list straight away.
        v.items.erase(v.items.begin() + v.sel);
        if (v.items.empty()) {
            pop();
            return;
        }
        v.sel = std::min(v.sel, int(v.items.size()) - 1);
        v.top = std::max(0, std::min(v.top, int(v.items.size()) - kListRows));
    }
    dirty_ = true;
}

void App::open_systems() {
    View v{Screen::Systems};
    for (int i = 0; i < int(Library::systems().size()); ++i)
        if (lib_.count_for(i) > 0) v.items.push_back(i);
    if (v.items.empty() && lib_.visible_count() < int(lib_.games().size())) {
        show_message("All your systems are hidden",
                     "To show them again, go to Settings \xE2\x80\xBA Library \xE2\x80\xBA Hide systems.");
        return;
    }
    if (v.items.empty()) {
        show_message("No games yet", "Put games on the SD card in a folder for each system, like games/SNES. "
                                     "You can also add them from your phone or computer on the upload page" +
                                         (web_address_.empty() ? std::string(".") : ": " + web_address_));
        return;
    }
    push(v);
}

void App::launch(int game, int disc) {
    const Game& g = lib_.games()[game];
    std::string err;
    // A BIOS the core can't run without: say which file, and where it goes.
    const System& sys = Library::systems()[g.system];
    for (const BiosCheck& c : check_bios(p_.root)) {
        if (c.system != sys.name || !c.required || c.present) continue;
        std::string file = c.file == "System BIOS" ? "a system BIOS file (" + c.note + ")" : c.file;
        show_message(sys.name + " needs a BIOS file",
                     "Put " + file + " in " + c.folder + " on the SD card, then try again.\n\nYou can add it from "
                     "your phone or computer on Spark\xE2\x80\x99s upload page" +
                         (web_address_.empty() ? std::string(".") : ": " + web_address_));
        return;
    }
    if (g.discs.size() > 1 && disc < 0) {  // ask which disc, starting from the last one played
        View v{Screen::DiscPick};
        v.system = game;
        for (int i = 0; i < int(g.discs.size()); ++i) v.items.push_back(i);
        v.sel = std::max(0, std::min(last_disc(g), int(g.discs.size()) - 1));
        push(v);
        return;
    }
    Game one = g;
    if (disc >= 0 && disc < int(g.discs.size())) {
        one.path = g.discs[disc];
        set_last_disc(g, disc);
        std::fprintf(stderr, "spark: %s: disc %d of %d\n", g.title.c_str(), disc + 1, int(g.discs.size()));
    }
    launch_log("---- %s (%s)", g.title.c_str(), sys.name.c_str());
    launch_log("file: %s", one.path.c_str());
    if (sys.id == "NeoGeo") {
        NeoCheck nc = neogeo_check(one.path, p_.root + "/games/NEOGEO");
        if (nc.romset) {
            launch_log("neo geo set \"%s\": file list %s%s; %s; %d file(s) listed, %d missing", nc.set.c_str(),
                       nc.xml.c_str(), nc.xml_found ? "" : " (not found)",
                       nc.in_xml ? "the set is in it" : "the set is NOT in it", nc.listed, int(nc.missing.size()));
            for (const std::string& m : nc.missing) launch_log("  missing: %s", m.c_str());
            launch_log("system BIOS the core will load: %s", nc.bios.c_str());
            std::string why;
            if (!nc.xml_found)
                why = "MiSTer needs romsets.xml in games/NEOGEO to load Neo Geo romsets, and it isn\xE2\x80\x99t there.";
            else if (!nc.in_xml)
                why = "MiSTer\xE2\x80\x99s romsets.xml has no entry for \"" + nc.set + "\", so the Neo Geo core can\xE2\x80\x99t "
                      "load it. A romsets.xml made for MAME romsets is needed.";
            else if (nc.listed == 0)
                why = "Your romsets.xml lists \"" + nc.set + "\" without its files. That kind of romsets.xml is made for "
                      "Darksoft packs, not MAME .zip romsets, so the game would load as a blank screen. A romsets.xml "
                      "made for MAME romsets is needed.";
            else if (!nc.missing.empty()) {
                why = "This romset is missing " + std::to_string(nc.missing.size()) + " file(s) MiSTer needs, starting with " +
                      nc.missing[0] + ". It may be a different version of the game than MiSTer expects, or a clone "
                      "that also needs its parent game\xE2\x80\x99s zip.";
            }
            if (!why.empty()) {
                launch_log("not started: %s", why.c_str());
                show_message("This Neo Geo game won\xE2\x80\x99t load", why + "\n\nThe details are in spark/launch.log.");
                return;
            }
        }
    }
    std::string path = lib_.prepare_launch(one, p_.temp_dir(), err);
    if (path.empty()) {
        launch_log("not started: %s", err.c_str());
        show_message("Can\xE2\x80\x99t start this game", err);
        return;
    }
    {
        std::ifstream mf(path);
        std::string mgl((std::istreambuf_iterator<char>(mf)), std::istreambuf_iterator<char>());
        if (!mgl.empty()) launch_log_text("mgl: ", mgl);
    }
    sync_hotkeys();  // controllers connected since
    launching_game_ = game;
    push(View{Screen::Launching});
    state_since_ = Clock::now();

    // Show "Starting…" for a moment before the screen goes to the core.
    for (int i = 0; i < 20; ++i) {
        draw();
        p_.present();
        SDL_Delay(16);
    }
    lib_.add_recent(g, p_.spark_dir());
    if (!p_.launch(path, err)) {
        launch_log("MiSTer didn't take the launch: %s", err.c_str());
        pop();
        show_message("Can\xE2\x80\x99t start this game", err);
        return;
    }
    top().screen = Screen::InGame;
    game_phase_ = 0;
    state_since_ = next_host_check_ = Clock::now();
}

// Tells the Discord helper what's on: a game (with when it started), or
// browsing Spark. Called when that changes.
void App::publish_now_playing(int game, const std::string& system_id, const std::string& title) {
    auto q = [](const std::string& s) {
        std::string o = "\"";
        for (unsigned char c : s) {
            if (c == '"' || c == '\\') o += '\\';
            if (c >= 0x20) o += char(c);
        }
        return o + "\"";
    };
    std::string j = "{\"ok\":true,\"enabled\":true,\"spark\":\"" SPARK_VERSION "\"";
    if (title.empty()) {
        j += ",\"state\":\"browsing\"";
        if (radio_ && radio_->state() == Radio::State::Playing)
            j += ",\"radio\":{\"station\":" + q(radio_->playing_name()) + ",\"song\":" + q(radio_->title()) +
                 ",\"since\":" + std::to_string(radio_->since()) + "}";
    } else {
        std::string sys_name, console;
        for (const System& s : Library::systems())
            if (s.id == system_id) {
                sys_name = s.name;
                console = "https://raw.githubusercontent.com/ilfordhp50/spark-mister/main/assets/consoles/" + s.id + ".png";
            }
        if (system_id == "Arcade") console.clear();  // no picture of its own
        std::string art = game >= 0 && settings_.box_art ? art_->public_url(lib_.games()[game]) : "";
        j += ",\"state\":\"playing\",\"game\":" + q(title) + ",\"system\":" + q(sys_name) +
             ",\"system_id\":" + q(system_id) + ",\"from_menu\":" + (game < 0 ? "true" : "false") +
             ",\"since\":" + std::to_string((long long)std::time(nullptr)) + ",\"art\":" + q(art) +
             ",\"console\":" + q(console);
    }
    np_ = j;
    push_live();
}

void App::push_live() {
    if (!web_) return;
    web_->set_now_playing(settings_.discord && !np_.empty() ? np_ + "}" : "");
    auto q = [](const std::string& s) {
        std::string o = "\"";
        for (unsigned char c : s) {
            if (c == '"' || c == '\\') o += '\\';
            if (c >= 0x20) o += char(c);
        }
        return o + "\"";
    };
    std::string j = np_.empty() ? "{\"state\":\"browsing\"" : np_;
    // The radio, in full: the page shows it and its buttons.
    const char* st = "off";
    switch (radio_->state()) {
        case Radio::State::Connecting: st = "connecting"; break;
        case Radio::State::Playing: st = "playing"; break;
        case Radio::State::Error: st = "error"; break;
        default: break;
    }
    std::string url = radio_->playing_url();
    if (radio_->state() == Radio::State::Off && !radio_resume_.empty()) {
        st = "paused";  // stopped for a game, back after it
        url = radio_resume_;
    }
    std::string name = radio_->playing_name(), about;
    for (const Station& s : radio_->stations())
        if (s.url == url) {
            name = s.name;
            about = s.about;
        }
    j += std::string(",\"player\":{\"state\":\"") + st + "\",\"url\":" + q(url) + ",\"station\":" + q(name) +
         ",\"about\":" + q(about) + ",\"song\":" + q(radio_->state() == Radio::State::Playing ? radio_->title() : "") +
         ",\"since\":" + std::to_string(radio_->since()) + ",\"error\":" +
         q(radio_->state() == Radio::State::Error ? radio_->error() : "") + ",\"volume\":" +
         std::to_string(settings_.radio_volume) + ",\"in_games\":" + (settings_.radio_in_games ? "true" : "false") +
         ",\"favorites\":[";
    bool first = true;
    for (const Station& s : radio_->stations())
        if (radio_->favorite(s.url)) {
            j += std::string(first ? "" : ",") + q(s.url);
            first = false;
        }
    j += "]}";
    // The last game played, for Home.
    std::vector<int> rec = lib_.scanning() ? std::vector<int>() : lib_.recent();
    if (!rec.empty()) {
        const Game& g = lib_.games()[rec[0]];
        std::string prefix = p_.root + "/";
        std::string rel = g.path.compare(0, prefix.size(), prefix) == 0 ? g.path.substr(prefix.size()) : g.path;
        j += ",\"last\":{\"title\":" + q(g.title) + ",\"system\":" + q(Library::systems()[g.system].name) +
             ",\"system_id\":" + q(Library::systems()[g.system].id) + ",\"path\":" + q(rel) + ",\"seconds\":" +
             std::to_string(activity_.seconds_for(g.path)) + "}";
    }
    web_->set_live(j + "}");
}

namespace {
struct SourceKey {
    const char* key;
    SetRow row;
};
const SourceKey kSourceKeys[] = {
    {"art_libretro", SetRow::SrcArtLibretro}, {"art_ss", SetRow::SrcArtSS},   {"art_guess", SetRow::SrcGuess},
    {"meta_libretro", SetRow::SrcMetaLibretro}, {"tgdb", SetRow::TheGamesDB}, {"wiki", SetRow::Wiki},
    {"meta_gamelist", SetRow::SrcGamelist},
};
std::string json_str(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        if (c >= 0x20) o += char(c);
    }
    return o + "\"";
}
}  // namespace

bool App::source_on(SetRow r) const {
    switch (r) {
        case SetRow::SrcArtLibretro: return settings_.art_libretro;
        case SetRow::SrcArtSS: return settings_.art_ss;
        case SetRow::SrcGuess: return settings_.art_libretro && settings_.art_guess;
        case SetRow::SrcMetaLibretro: return settings_.meta_libretro;
        case SetRow::TheGamesDB: return settings_.tgdb && tgdb_->has_key();
        case SetRow::Wiki: return settings_.wiki;
        case SetRow::SrcGamelist: return settings_.meta_gamelist;
        default: return false;
    }
}

// The page's Sources and Hide systems sections: the same switches as the TV's.
void App::publish_prefs() {
    std::string out = "{\"sources\":[";
    bool first = true;
    for (const SourceKey& s : kSourceKeys) {
        std::string label, value, about;
        row_text(s.row, label, value, about);
        for (const char* from : {" on the upload page, under Accounts,", " on the upload page."}) {
            size_t at = about.find(from);
            if (at != std::string::npos) about.replace(at, std::strlen(from), from[19] == ',' ? " under Accounts," : " under Accounts.");
        }
        bool can = !(s.row == SetRow::SrcGuess && !settings_.art_libretro) &&
                   !(s.row == SetRow::TheGamesDB && !tgdb_->has_key());
        out += std::string(first ? "" : ",") + "{\"key\":\"" + s.key + "\",\"label\":" + json_str(label) +
               ",\"about\":" + json_str(about) + ",\"on\":" + (source_on(s.row) ? "true" : "false") +
               ",\"can\":" + (can ? "true" : "false") + "}";
        first = false;
    }
    out += "],\"theme\":" + json_str(settings_.theme) + ",\"systems\":[";
    first = true;
    const auto& systems = Library::systems();
    for (int i = 0; i < int(systems.size()); ++i) {
        int n = lib_.count_all(i);
        if (n == 0) continue;
        out += std::string(first ? "" : ",") + "{\"id\":" + json_str(systems[i].id) + ",\"name\":" +
               json_str(systems[i].name) + ",\"games\":" + std::to_string(n) + ",\"hidden\":" +
               (lib_.hidden(i) ? "true" : "false") + "}";
        first = false;
    }
    web_->set_prefs(out + "]}");
}

void App::handle_web_prefs() {
    std::vector<WebServer::PrefCmd> cmds = web_->take_pref_cmds();
    if (cmds.empty()) return;
    for (const WebServer::PrefCmd& c : cmds) {
        if (c.is_system) {
            for (const auto& s : Library::systems())
                if (s.id == c.key) set_system_hidden(c.key, c.on);
            continue;
        }
        for (const SourceKey& s : kSourceKeys) {
            if (c.key != s.key || source_on(s.row) == c.on) continue;
            if (s.row == SetRow::TheGamesDB && !tgdb_->has_key()) continue;
            if (s.row == SetRow::SrcGuess && !settings_.art_libretro) continue;
            change_setting(s.row, Button::A);
        }
    }
    dirty_ = true;
    publish_prefs();
}

// The page's radio buttons: the same as on the TV's Radio screen.
void App::handle_web_radio() {
    std::vector<WebServer::RadioCmd> cmds = web_->take_radio_cmds();
    if (cmds.empty()) return;
    const auto& list = radio_->stations();
    for (const WebServer::RadioCmd& c : cmds) {
        if (c.action == "play") {
            for (const Station& s : list)
                if (s.url == c.url) radio_->play(s);
        } else if (c.action == "stop") {
            radio_->stop();
            radio_resume_.clear();
        } else if ((c.action == "next" || c.action == "prev") && !list.empty()) {
            int cur = -1, n = int(list.size());
            for (int i = 0; i < n; ++i)
                if (list[i].url == radio_->playing_url()) cur = i;
            int next = cur < 0 ? 0 : (cur + (c.action == "next" ? 1 : n - 1)) % n;
            radio_->play(list[next]);
        } else if (c.action == "favorite" && !c.url.empty()) {
            radio_->toggle_favorite(c.url);
        } else if (c.action == "volume") {
            settings_.radio_volume = std::max(0, std::min(100, c.value));
            radio_->set_volume(settings_.radio_volume);
            settings_.save(p_.spark_dir());
        }
    }
    dirty_ = true;
    push_live();
}

// A core is running a game: Spark's own launch, or one from MiSTer's menu
// (then only the core is known).
void App::begin_session() {
    if (launching_game_ < 0 && !launching_core_.empty()) {
        std::string id = "Cores";
        for (const CoreFile& c : core_list_)
            if (const CoreInfo* ci = core_info(c.base))
                if (launching_core_ == ci->name && *ci->system) id = ci->system;
        activity_.begin(id, "", launching_core_);
        publish_now_playing(-1, id, launching_core_);
        return;
    }
    if (launching_game_ >= 0) {
        const Game& g = lib_.games()[launching_game_];
        activity_.begin(Library::systems()[g.system].id, g.path, g.title);
        publish_now_playing(launching_game_, Library::systems()[g.system].id, g.title);
        return;
    }
    std::string core = p_.core_name();
    std::string lower;
    for (char c : core) lower += char(std::tolower((unsigned char)c));
    for (const System& s : Library::systems()) {
        std::string base = s.rbf.substr(s.rbf.find_last_of('/') + 1), b;
        for (char c : base) b += char(std::tolower((unsigned char)c));
        if (!b.empty() && b == lower) {
            activity_.begin(s.id, "", s.name + " (from MiSTer's menu)");
            publish_now_playing(-1, s.id, s.name);
            return;
        }
    }
    activity_.begin(core.empty() ? "core:?" : "core:" + core, "",
                    core.empty() ? "A game from MiSTer's menu" : core + " (from MiSTer's menu)");
    publish_now_playing(-1, "", core.empty() ? "A MiSTer core" : core);
}

void App::leave_to_mister() {
    p_.exit_to_mister_menu();
    running_ = false;
}

// ---------------------------------------------------------------------------
// Per-frame logic
// ---------------------------------------------------------------------------

void App::tick() {
    // Box art finder: a picture was picked, so back to the list, which shows it.
    if (top().screen == Screen::ArtFinder) {
        BoxArt::Finder f = art_->finder();
        if (f.revision != art_find_rev_) {
            art_find_rev_ = f.revision;
            dirty_ = true;
            if (!f.picked.empty()) pop();
        }
    }
    // Emergency reset: Select + Start held for 3 s on a controller whose
    // layout went wrong puts it back to the usual layout.
    std::string reset = p_.take_pad_reset();
    if (!reset.empty() && pad_maps_.count(reset)) {
        pad_maps_.erase(reset);
        if (pad_maps_.empty()) std::remove((p_.spark_dir() + "/controllers.ini").c_str());
        else save_pad_maps(p_.spark_dir(), pad_maps_);
        p_.set_pad_maps(pad_maps_);
        std::fprintf(stderr, "spark: controller %s reset to the usual layout\n", reset.c_str());
        if (top().screen != Screen::PadSetup)
            show_message("Controller reset", "This controller is back to its normal buttons. To set it up again, go to Settings, then Controllers.");
    }
    View& v = top();
    // Take a finished scan, but only when no screen anywhere on the stack
    // holds indexes into games(): a list under a message would otherwise
    // point at the wrong games once the message closes.
    Screen s = v.screen;
    bool holds_games = false;
    for (const View& w : stack_)
        if (w.screen == Screen::Games || w.screen == Screen::GameInfo || w.screen == Screen::ArtFinder ||
            w.screen == Screen::Search || w.screen == Screen::DiscPick || w.screen == Screen::Launching ||
            w.screen == Screen::InGame || w.screen == Screen::Returning)
            holds_games = true;
    if (!lib_.scanning() && !holds_games &&
        (s == Screen::Splash || s == Screen::Home || s == Screen::Settings || s == Screen::Activity ||
         s == Screen::Message)) {
        bool first = !scan_logged_;
        bool changed = lib_.apply_scan();
        if (first) {
            scan_logged_ = true;
            std::fprintf(stderr, "spark: found %d games in %.1fs%s\n", int(lib_.games().size()), since(started_),
                         have_cache_ ? (changed ? " (the list changed)" : " (no change)") : "");
        }
        if (changed || first) {
            lib_.save_cache(p_.spark_dir());
            start_art_downloads();
            start_metadata();
        }
        if (changed) {
            if (saver_on_) saver_start();  // its games are indexes too
            int n = int(lib_.recent().size());
            if (home_card_ >= n) home_card_ = std::max(0, n - 1);
            if (n == 0) home_area_ = 1;
            dirty_ = true;
        }
    }
    if (s == Screen::PadSetup) pad_setup_tick();
    if (s == Screen::Hotkeys) hotkeys_tick();
    switch (v.screen) {
        case Screen::Splash:
            if ((have_cache_ || !lib_.scanning()) && (fast_start_ || since(started_) >= kSplashMin)) {
                v.screen = Screen::Home;
                auto recent = lib_.recent();
                home_area_ = recent.empty() ? 1 : 0;
                home_card_ = home_tile_ = 0;
                dirty_ = true;
                start_screen();  // may push a list or launch a game; v is stale after this
            }
            break;

        case Screen::InGame: {
            activity_.tick();
            if (Clock::now() < next_host_check_) break;
            next_host_check_ = Clock::now() + std::chrono::milliseconds(500);
            HostState h = p_.host_state();
            if (game_phase_ == 0) {
                if (h == HostState::Game) {
                    launch_log("core running after %.1f s (MiSTer says \"%s\")",
                               std::chrono::duration<double>(Clock::now() - state_since_).count(), p_.core_name().c_str());
                    game_phase_ = 1;
                    begin_session();
                } else if ((launching_game_ >= 0 || !launching_core_.empty()) && since(state_since_) > kCoreStartTimeout) {
                    // Main never left the menu: the load failed.
                    launch_log("the core didn't start within %d s (MiSTer still says \"%s\")",
                               int(kCoreStartTimeout),
                               p_.core_name().c_str());
                    std::string err;
                    p_.reclaim_screen(err);
                    pop();
                    std::string name = !launching_core_.empty() ? launching_core_
                                       : launching_game_ < int(lib_.games().size())
                                           ? Library::systems()[lib_.games()[launching_game_].system].name
                                           : std::string("this system");
                    bool core_only = !launching_core_.empty();
                    launching_core_.clear();
                    show_message(core_only ? "The core didn\xE2\x80\x99t start" : "The game didn\xE2\x80\x99t start",
                                 "The MiSTer didn\xE2\x80\x99t start " + name + ". Check that its core, and any BIOS file "
                                 "it needs, are on the SD card. If that all looks right, try it from MiSTer\xE2\x80\x99s "
                                 "own menu (press Home).");
                }
            } else if (h == HostState::Menu && game_phase_ == 1) {
                launch_log("back to Spark after %d min", int(std::chrono::duration_cast<std::chrono::minutes>(
                                                                 Clock::now() - state_since_).count()));
                launching_core_.clear();
                activity_.end();
                publish_now_playing();
                std::string err;
                if (!p_.reclaim_screen(err)) {
                    std::fprintf(stderr, "spark: couldn't take the screen back: %s\n", err.c_str());
                    // Try again shortly rather than giving up on the player.
                    next_host_check_ = Clock::now() + std::chrono::seconds(2);
                    break;
                }
                v.screen = Screen::Returning;
                state_since_ = Clock::now();
                dirty_ = true;
            }
            break;
        }

        case Screen::Returning:
            if (since(state_since_) >= kReturnPause) {
                pop();  // back to the list the game was started from, same game selected
                if (top().screen == Screen::Home) {
                    home_area_ = 0;
                    home_card_ = 0;
                }
            }
            break;

        default: {
            if (Clock::now() < next_host_check_) break;
            next_host_check_ = Clock::now() + std::chrono::milliseconds(500);
            // The player opened MiSTer's own menu (the controller's menu
            // button, F12) or Main started a script: Main has the screen.
            // Hand it over cleanly and wait. If they play a game from there,
            // Spark comes back when they quit it.
            if (p_.on_screen()) {
                offscreen_checks_ = 0;
            } else if (++offscreen_checks_ >= 2) {
                offscreen_checks_ = 0;
                p_.hidden();
                launching_game_ = -1;
                launching_core_.clear();
                push(View{Screen::InGame});
                game_phase_ = 0;  // waiting for a game to start; no time limit
                state_since_ = Clock::now();
                break;
            }
            // A core was started some other way while Spark was up.
            if (p_.host_state() == HostState::Game) {
                launching_game_ = -1;
                launching_core_.clear();
                push(View{Screen::InGame});
                game_phase_ = 1;
                state_since_ = Clock::now();
                begin_session();
            }
            break;
        }
    }
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

void App::handle(Button b) {
    dirty_ = true;
    switch (top().screen) {
        case Screen::Splash:
            // Safe mode: B (Esc) while the logo shows skips Spark.
            if (b == Button::B) leave_to_mister();
            break;
        case Screen::Home: handle_home(b); break;
        case Screen::Systems:
        case Screen::Games: handle_list(b); break;
        case Screen::Settings: handle_settings(b); break;
        case Screen::Activity:
            if (b == Button::B) pop();
            break;
        case Screen::Hotkeys:
            handle_hotkeys(b);
            break;
        case Screen::Radio:
            handle_radio(b);
            break;
        case Screen::Apps:
            handle_apps(b);
            break;
        case Screen::HideSystems:
            handle_hide_systems(b);
            break;
        case Screen::Cores:
            handle_cores(b);
            break;
        case Screen::CoreBrowse:
            handle_core_browse(b);
            break;
        case Screen::DiscPick:
            handle_disc_pick(b);
            break;
        case Screen::ArtFinder:
            handle_art_finder(b);
            break;
        case Screen::GameInfo:
            handle_info(b);
            break;
        case Screen::Search:
            handle_search(b);
            break;
        case Screen::PadSetup:
            // Only keyboards get here while a controller is being set up.
            if (b == Button::B) {
                std::fprintf(stderr, "spark: controller setup cancelled\n");
                pad_setup_close();
            } else if (b == Button::A && pad_step_ >= kPadStepCount) {
                pad_setup_save();
            }
            break;
        case Screen::Message: {
            int what = top().confirm;
            if (b == Button::A || b == Button::B) pop();
            if (b == Button::A && what) confirm(what);
            break;
        }
        default:
            break;  // Launching / InGame / Returning ignore input
    }
}

void App::handle_home(Button b) {
    if (b == Button::Start) return open_search();
    if (settings_.home_layout == "hero") return handle_home_hero(b);
    auto recent = lib_.recent();
    int cards = std::min<int>(3, int(recent.size()));
    if (home_area_ == 0 && cards == 0) home_area_ = 1;

    if (home_area_ == 0) {
        switch (b) {
            case Button::Left: home_card_ = std::max(0, home_card_ - 1); break;
            case Button::Right: home_card_ = std::min(cards - 1, home_card_ + 1); break;
            case Button::Down: home_area_ = 1; home_tile_ = std::min(2, home_card_); break;
            case Button::A: launch(recent[home_card_]); break;
            case Button::Y: open_info(recent[home_card_]); break;
            default: break;
        }
        return;
    }
    switch (b) {
        case Button::Left: if (home_tile_ % 3) --home_tile_; break;
        case Button::Right: if (home_tile_ % 3 < 2) ++home_tile_; break;
        case Button::Up:
            if (home_tile_ >= 3) home_tile_ -= 3;
            else if (cards > 0) { home_area_ = 0; home_card_ = std::min(cards - 1, home_tile_); }
            break;
        case Button::Down: if (home_tile_ < 3) home_tile_ += 3; break;
        case Button::A:
            switch (home_tile_) {
                case kTileAll: open_games(-1); break;
                case kTileSystems: open_systems(); break;
                case kTileActivity: push(View{Screen::Activity}); break;
                case kTileFavorites: open_favorites(); break;
                case kTileSettings: push(View{Screen::Settings}); break;
                case kTileApps: push(View{Screen::Apps}); break;
            }
            break;
        default: break;
    }
}

// Hero: the focused recent game big at the top; recent games in a row
// (area 0), the five tiles in a row below (area 1).
constexpr int kHeroCards = 5;
void App::handle_home_hero(Button b) {
    auto recent = lib_.recent();
    int cards = std::min<int>(kHeroCards, int(recent.size()));
    if (home_area_ == 0 && cards == 0) home_area_ = 1;
    if (home_card_ >= cards) home_card_ = std::max(0, cards - 1);
    if (home_area_ == 0) {
        switch (b) {
            case Button::Left: home_card_ = std::max(0, home_card_ - 1); break;
            case Button::Right: home_card_ = std::min(cards - 1, home_card_ + 1); break;
            case Button::Down: home_area_ = 1; home_tile_ = std::min(kTileCount - 1, home_card_); break;
            case Button::A: launch(recent[home_card_]); break;
            case Button::Y: open_info(recent[home_card_]); break;
            default: break;
        }
        return;
    }
    switch (b) {
        case Button::Left: home_tile_ = std::max(0, home_tile_ - 1); break;
        case Button::Right: home_tile_ = std::min(kTileCount - 1, home_tile_ + 1); break;
        case Button::Up:
            if (cards > 0) { home_area_ = 0; home_card_ = std::min(cards - 1, home_tile_); }
            break;
        case Button::A:
            switch (home_tile_) {
                case kTileAll: open_games(-1); break;
                case kTileSystems: open_systems(); break;
                case kTileActivity: push(View{Screen::Activity}); break;
                case kTileFavorites: open_favorites(); break;
                case kTileSettings: push(View{Screen::Settings}); break;
                case kTileApps: push(View{Screen::Apps}); break;
            }
            break;
        default: break;
    }
}

// A game's letter for jumping: A-Z, or '#' for numbers and the rest.
static char letter_of(const std::string& title) {
    for (unsigned char c : title) {
        if (std::isalpha(c)) return char(std::toupper(c));
        if (std::isdigit(c)) return '#';
    }
    return '#';
}

constexpr int kCoverCols = 5, kCoverRows = 2;

void App::handle_list(Button b) {
    if (b == Button::Start && top().screen == Screen::Games && top().title.empty()) return open_search();
    View& v = top();
    int n = int(v.items.size());
    if (v.screen == Screen::Systems && settings_.systems_view != "list") {
        const std::string& sv = settings_.systems_view;
        if (n == 0) {
            if (b == Button::B) pop();
            return;
        }
        if (sv == "carousel" || sv == "stripes" || sv == "spotlight") {
            bool across = sv != "spotlight";
            switch (b) {
                case Button::B: pop(); return;
                case Button::A: open_games(v.items[v.sel]); return;
                case Button::Y: {  // play the last game on this system
                    const SysStats& st = sys_stats(v.items[v.sel]);
                    if (!st.recent.empty()) launch(st.recent[0]);
                    return;
                }
                case Button::Left:
                    if (across) v.sel = (v.sel + n - 1) % n;
                    break;
                case Button::Right:
                    if (across) v.sel = (v.sel + 1) % n;
                    break;
                case Button::Up: v.sel = (v.sel + n - 1) % n; break;
                case Button::Down: v.sel = (v.sel + 1) % n; break;
                default: return;
            }
            const int rows = 11;  // the Spotlight's list
            if (v.sel < v.top) v.top = v.sel;
            if (v.sel >= v.top + rows) v.top = v.sel - rows + 1;
            return;
        }
        // A grid of cards, kSysCols across.
        switch (b) {
            case Button::Left: v.sel = v.sel > 0 ? v.sel - 1 : n - 1; break;
            case Button::Right: v.sel = v.sel < n - 1 ? v.sel + 1 : 0; break;
            case Button::Up: if (v.sel >= kSysCols) v.sel -= kSysCols; break;
            case Button::Down:
                if (v.sel + kSysCols < n) v.sel += kSysCols;
                else if (v.sel / kSysCols < (n - 1) / kSysCols) v.sel = n - 1;  // to the shorter last row
                break;
            case Button::B: pop(); return;
            case Button::A: open_games(v.items[v.sel]); return;
            default: return;
        }
        int row = v.sel / kSysCols;
        if (row < v.top) v.top = row;
        if (row >= v.top + kSysRows) v.top = row - kSysRows + 1;
        return;
    }
    const bool covers = v.screen == Screen::Games && settings_.list_view == "covers" && settings_.box_art;
    if (covers && n > 0) {
        int to = -1;
        switch (b) {
            case Button::Left: to = std::max(0, v.sel - 1); break;
            case Button::Right: to = std::min(n - 1, v.sel + 1); break;
            case Button::Up: to = v.sel >= kCoverCols ? v.sel - kCoverCols : v.sel; break;
            case Button::Down: to = std::min(n - 1, v.sel + kCoverCols); break;
            case Button::L: to = std::max(0, v.sel - kCoverCols * kCoverRows); break;
            case Button::R: to = std::min(n - 1, v.sel + kCoverCols * kCoverRows); break;
            default: break;
        }
        if (to >= 0) {
            v.sel = to;
            int row = v.sel / kCoverCols;
            if (row < v.top) v.top = row;
            if (row >= v.top + kCoverRows) v.top = row - kCoverRows + 1;
            return;
        }
    }
    switch (b) {
        case Button::Up: v.sel = v.sel > 0 ? v.sel - 1 : n - 1; break;
        case Button::Down: v.sel = v.sel < n - 1 ? v.sel + 1 : 0; break;
        case Button::Left:
        case Button::L: v.sel = std::max(0, v.sel - kListRows); break;
        case Button::Right:
        case Button::R: v.sel = std::min(n - 1, v.sel + kListRows); break;
        case Button::L2:
        case Button::R2: {
            // The first game of the next (or this / the previous) letter.
            if (v.screen != Screen::Games || n == 0) return;
            auto L = [&](int i) { return letter_of(lib_.games()[v.items[i]].title); };
            int i = v.sel;
            if (b == Button::R2) {
                char c = L(i);
                while (i < n && L(i) == c) ++i;
                if (i >= n) i = n - 1;
            } else {
                char c = L(i);
                while (i > 0 && L(i - 1) == c) --i;  // the start of this letter
                if (i == v.sel && i > 0) {           // already there: the previous letter's start
                    c = L(i - 1);
                    --i;
                    while (i > 0 && L(i - 1) == c) --i;
                }
            }
            v.sel = i;
            v.top = std::max(0, std::min(v.sel, n - kListRows));
            letter_flash_ = L(v.sel);
            std::fprintf(stderr, "spark: jump to letter %c\n", letter_flash_);
            letter_flash_until_ = Clock::now() + std::chrono::milliseconds(800);
            break;
        }
        case Button::B: pop(); return;
        case Button::X:
            if (v.screen == Screen::Games) toggle_favorite();
            return;
        case Button::Y:
            if (v.screen == Screen::Games && n > 0) open_info(v.items[v.sel]);
            return;
        case Button::Select:
            if (v.screen == Screen::Games && n > 0) open_art_finder(v.items[v.sel]);
            return;
        case Button::A:
            if (v.screen == Screen::Systems) open_games(v.items[v.sel]);
            else launch(v.items[v.sel]);
            return;
        default: break;
    }
    if (covers) {  // the top is a row of covers here
        int row = v.sel / kCoverCols;
        v.top = std::max(0, std::min(row, (n - 1) / kCoverCols - kCoverRows + 1));
        return;
    }
    if (v.sel < v.top) v.top = v.sel;
    if (v.sel >= v.top + kListRows) v.top = v.sel - kListRows + 1;
}

void App::start_screen() {
    const std::string& s = settings_.start_with;
    if (s == "library") {
        open_games(-1);
    } else if (s == "favorites") {
        if (!lib_.favorites().empty()) open_favorites();
    } else if (s == "resume") {
        auto recent = lib_.recent();
        if (!recent.empty()) {
            std::fprintf(stderr, "spark: resuming %s\n", lib_.games()[recent[0]].title.c_str());
            launch(recent[0]);
        }
    }
}

void App::handle_settings(Button b) {
    View& v = top();
    if (v.system < 0) {  // the groups
        switch (b) {
            case Button::Up: v.sel = v.sel > 0 ? v.sel - 1 : kSetGroupCount - 1; return;
            case Button::Down: v.sel = v.sel < kSetGroupCount - 1 ? v.sel + 1 : 0; return;
            case Button::B: pop(); return;
            case Button::A:
            case Button::Right: {
                View g{Screen::Settings};
                g.system = v.sel;
                push(g);
                return;
            }
            default: return;
        }
    }
    const std::vector<SetRow>& rows = kSetGroups[v.system].rows;
    const int kSetRowCount = int(rows.size());
    SetRow row = rows[v.sel];
    switch (b) {
        case Button::Up: v.sel = v.sel > 0 ? v.sel - 1 : kSetRowCount - 1; return;
        case Button::Down: v.sel = v.sel < kSetRowCount - 1 ? v.sel + 1 : 0; return;
        case Button::B: pop(); return;
        case Button::A:
        case Button::Left:
        case Button::Right:
            break;
        default: return;
    }
    change_setting(row, b);
}

// One setting changed: A, Left or Right on its row (or the upload page).
void App::change_setting(SetRow row, Button b) {
    int step = b == Button::Left ? -1 : 1;
    switch (row) {
        case SetRow::Wallpapers:
            settings_.wallpapers = !settings_.wallpapers;
            settings_.save(p_.spark_dir());
            break;
        case SetRow::TextSize:
            settings_.large_text = !settings_.large_text;
            settings_.save(p_.spark_dir());
            g_->set_large_text(settings_.large_text);
            info_lines_game_ = -1;
            break;
        case SetRow::TimeZone: {
            int cur = 0;
            for (int i = 0; i < kTimeZoneCount; ++i)
                if (settings_.time_zone == kTimeZones[i][0]) cur = i;
            settings_.time_zone = kTimeZones[(cur + step + kTimeZoneCount) % kTimeZoneCount][0];
            settings_.save(p_.spark_dir());
            apply_time_zone();
            break;
        }
        case SetRow::StartWith: {
            int n = 4, cur = 0;
            for (int i = 0; i < n; ++i)
                if (settings_.start_with == kStartOptions[i][0]) cur = i;
            settings_.start_with = kStartOptions[(cur + step + n) % n][0];
            settings_.save(p_.spark_dir());
            break;
        }
        case SetRow::Theme: {
            const auto& themes = theme::all();
            int n = int(themes.size()), cur = 0;
            for (int i = 0; i < n; ++i)
                if (settings_.theme == themes[i].id) cur = i;
            settings_.theme = themes[(cur + step + n) % n].id;
            theme::apply(settings_.theme);
            settings_.save(p_.spark_dir());
            break;
        }
        case SetRow::SystemsView: {
            static const char* opts[] = {"icons", "list", "carousel", "shelf", "spotlight", "stripes"};
            int cur = 0;
            for (int k = 0; k < 6; ++k)
                if (settings_.systems_view == opts[k]) cur = k;
            settings_.systems_view = opts[(cur + (b == Button::Left ? 5 : 1)) % 6];
            settings_.save(p_.spark_dir());
            break;
        }
        case SetRow::HomeLayout:
            settings_.home_layout = settings_.home_layout == "hero" ? "classic" : "hero";
            home_card_ = 0;
            settings_.save(p_.spark_dir());
            break;
        case SetRow::ListView:
            settings_.list_view = settings_.list_view == "covers" ? "names" : "covers";
            settings_.save(p_.spark_dir());
            break;
        case SetRow::ArtStyle:
            settings_.art_composed = !settings_.art_composed;
            art_->set_composed(settings_.art_composed);
            settings_.save(p_.spark_dir());
            break;
        case SetRow::BootStart: {
            bool on = !boot_start_enabled(p_.root);
            if (!set_boot_start(p_.root, on))
                show_message("Couldn't change that", "Spark couldn't save this to the SD card. Check that the card isn't full.");
            std::fprintf(stderr, "spark: start at boot %s\n", on ? "on" : "off");
            break;
        }
        case SetRow::BoxArt: {
            // Off -> On -> On with best guesses.
            int cur = !settings_.box_art ? 0 : settings_.art_guess ? 2 : 1;
            cur = (cur + step + 3) % 3;
            settings_.box_art = cur > 0;
            settings_.art_guess = cur == 2;
            settings_.save(p_.spark_dir());
            std::fprintf(stderr, "spark: box art %s\n", cur == 0 ? "off" : cur == 1 ? "on" : "on with best guesses");
            art_->set_guessing(settings_.art_guess);
            if (settings_.box_art) start_art_downloads();
            else art_->stop_downloads();
            break;
        }
        case SetRow::ScreenScraper:
            if (b != Button::A) return;
            if (!settings_.box_art) {
                show_message("Box art is off", "Turn on Box art in Settings, then Appearance. ScreenScraper adds to it.");
                break;
            }
            start_art_downloads();  // reads screenscraper.ini again and signs in
            if (art_->screenscraper().state() == ScreenScraper::State::NotSetUp)
                show_message("Sign in to ScreenScraper",
                             "ScreenScraper is used with your own free account (screenscraper.fr).\n\nSign in on "
                             "Spark\xE2\x80\x99s upload page" + (web_address_.empty() ? std::string(".") : ": open " + web_address_ +
                             " on a phone or PC.") + " Your login stays on the MiSTer\xE2\x80\x99s SD card.");
            break;
        case SetRow::Updates: {
            if (b != Button::A) return;
            Updater::State s = updater_->state();
            if (s == Updater::State::Available) {
                View v{Screen::Message};
                v.title = "Spark " + pretty_version(updater_->latest());
                std::string notes = updater_->notes();
                if (updater_->going_back())
                    v.body = "This goes back from the test build to the newest release.\n\nInstall it now?";
                else if (Updater::is_test(updater_->latest()))
                    v.body = "A test build, still being tried out" + (notes.empty() ? std::string(".") : ": " + notes) +
                             "\n\nInstall it now?";
                else
                    v.body = (notes.empty() ? std::string("A new version of Spark.") : notes) + "\n\nInstall it now?";
                v.confirm = kConfirmInstall;
                v.yes = "Install";
                push(v);
            } else if (s == Updater::State::Installed) {
                confirm(kConfirmRestart);
            } else if (s != Updater::State::Checking && s != Updater::State::Installing) {
                updater_->check();
            }
            break;
        }
        case SetRow::Channel: {
            if (b != Button::A && b != Button::Left && b != Button::Right) return;
            Updater::State s = updater_->state();
            if (s == Updater::State::Checking || s == Updater::State::Installing) return;
            settings_.test_builds = !settings_.test_builds;
            settings_.save(p_.spark_dir());
            updater_->set_test_builds(settings_.test_builds);
            std::fprintf(stderr, "spark: updates: %s\n", settings_.test_builds ? "test builds" : "releases");
            if (settings_.test_builds)
                show_message("Test builds on",
                             "Settings \xE2\x80\xBA Updates now offers test builds: new features while they're "
                             "still being tried out. They might have problems.\n\nTo go back, switch this to "
                             "Releases and install from Updates.");
            else
                show_message("Releases again",
                             "Settings \xE2\x80\xBA Updates offers finished versions again. If you have a test "
                             "build now, Updates offers to go back to the newest release.");
            if (s != Updater::State::Installed) updater_->check();
            break;
        }
        case SetRow::UpdateAll: {
            bool on = !Updater::update_all_enabled(p_.root);
            if (!Updater::set_update_all(p_.root, on))
                show_message("Couldn't change that", "Spark couldn't save this to the SD card. Check that the card isn't full.");
            std::fprintf(stderr, "spark: updates through update_all %s\n", on ? "on" : "off");
            break;
        }
        case SetRow::Uninstall: {
            if (b != Button::A) return;
            View v{Screen::Message};
            v.title = "Uninstall Spark?";
            v.body = "This removes Spark, its settings and its box art from the SD card, and stops it starting at "
                     "boot. Your games and saves stay.";
            v.confirm = kConfirmUninstall;
            v.yes = "Uninstall";
            push(v);
            break;
        }
        case SetRow::Upload:
            settings_.web = !settings_.web;
            settings_.save(p_.spark_dir());
            if (settings_.web) start_web();
            else web_->stop();
            web_status_at_ = -1;
            std::fprintf(stderr, "spark: upload page %s\n", settings_.web ? "on" : "off");
            break;
        case SetRow::Controller:
            if (b != Button::A) return;
            open_pad_setup();
            break;
        case SetRow::ResetPads:
            if (b != Button::A) return;
            if (pad_maps_.empty()) {
                show_message("Nothing to reset", "You haven't set up any controllers, so they all use their normal buttons.");
                break;
            }
            pad_maps_.clear();
            std::remove((p_.spark_dir() + "/controllers.ini").c_str());
            p_.set_pad_maps(pad_maps_);
            std::fprintf(stderr, "spark: controller layouts reset\n");
            show_message("Controllers reset", "All your controllers are back to their normal buttons.");
            break;
        case SetRow::Hotkeys:
            if (b == Button::A) {
                hk_note_.clear();
                push(View{Screen::Hotkeys});
                break;
            }
            settings_.hotkeys = !settings_.hotkeys;
            settings_.save(p_.spark_dir());
            std::fprintf(stderr, "spark: hotkeys %s\n", settings_.hotkeys ? "on" : "off");
            sync_hotkeys();
            break;
        case SetRow::HideSystems:
            if (b == Button::A) open_hide_systems();
            return;
        case SetRow::Cores:
            if (b == Button::A) open_cores();
            return;
        case SetRow::Rescan:
            if (b != Button::A) return;
            start_scan();
            scan_thread_.join();
            if (lib_.apply_scan()) lib_.save_cache(p_.spark_dir());
            show_message("Games rescanned", "Found " + plural(int(lib_.games().size()), "game", "games") + ".");
            break;
        case SetRow::Screensaver: {
            static const int opts[] = {0, 3, 5, 10};
            int cur = 2;
            for (int k = 0; k < 4; ++k)
                if (settings_.screensaver_min == opts[k]) cur = k;
            int step = b == Button::Left ? -1 : 1;
            settings_.screensaver_min = opts[(cur + step + 4) % 4];
            settings_.save(p_.spark_dir());
            break;
        }
        case SetRow::SaverStyle: {
            static const char* opts[] = {"slideshow", "wall", "clock", "mix"};
            int cur = 0;
            for (int k = 0; k < 4; ++k)
                if (settings_.saver_style == opts[k]) cur = k;
            settings_.saver_style = opts[(cur + (b == Button::Left ? 3 : 1)) % 4];
            settings_.save(p_.spark_dir());
            break;
        }
        case SetRow::SaverGames: {
            // Mixed, recent, favorites, then each system that has games.
            std::vector<std::string> opts = {"mixed", "recent", "favorites"};
            for (size_t i = 0; i < Library::systems().size(); ++i)
                if (lib_.count_for(int(i)) > 0) opts.push_back(Library::systems()[i].id);
            int cur = 0;
            for (size_t k = 0; k < opts.size(); ++k)
                if (settings_.saver_games == opts[k]) cur = int(k);
            int n = int(opts.size());
            settings_.saver_games = opts[(cur + (b == Button::Left ? n - 1 : 1)) % n];
            settings_.save(p_.spark_dir());
            break;
        }
        case SetRow::DetailedLog:
            settings_.detailed_log = !settings_.detailed_log;
            settings_.save(p_.spark_dir());
            std::fprintf(stderr, "spark: detailed log %s\n", settings_.detailed_log ? "on" : "off");
            break;
        case SetRow::RadioInGames:
            settings_.radio_in_games = !settings_.radio_in_games;
            settings_.save(p_.spark_dir());
            break;
        case SetRow::Discord:
            settings_.discord = !settings_.discord;
            settings_.save(p_.spark_dir());
            publish_now_playing();
            break;
        case SetRow::TheGamesDB:
            if (!tgdb_->has_key()) {
                if (b != Button::A) return;
                show_message("Add your TheGamesDB key",
                             "TheGamesDB is used with your own free API key (thegamesdb.net, then API Keys).\n\nAdd it on "
                             "Spark\xE2\x80\x99s upload page" + (web_address_.empty() ? std::string(".") : ": open " + web_address_ +
                             " on a phone or PC.") + " It stays on the MiSTer\xE2\x80\x99s SD card.");
                break;
            }
            settings_.tgdb = !settings_.tgdb;
            settings_.save(p_.spark_dir());
            info_lines_game_ = -1;
            count_details();
            break;
        case SetRow::SrcArtLibretro:
        case SetRow::SrcArtSS:
        case SetRow::SrcGuess:
        case SetRow::SrcMetaLibretro:
        case SetRow::SrcGamelist: {
            SetRow r = row;
            if (r == SetRow::SrcGuess && !settings_.art_libretro) return;  // guesses come from libretro
            bool* flag = r == SetRow::SrcArtLibretro ? &settings_.art_libretro
                       : r == SetRow::SrcArtSS ? &settings_.art_ss
                       : r == SetRow::SrcGuess ? &settings_.art_guess
                       : r == SetRow::SrcMetaLibretro ? &settings_.meta_libretro
                                                      : &settings_.meta_gamelist;
            *flag = !*flag;
            settings_.save(p_.spark_dir());
            std::fprintf(stderr, "spark: sources: %s\n", sources_summary().c_str());
            apply_sources();
            if (r == SetRow::SrcMetaLibretro && settings_.meta_libretro) {  // fetch what was skipped
                std::vector<Metadata::Wanted> w;
                for (const Game& g : lib_.games())
        if (!lib_.hidden(g.system)) w.push_back({Library::systems()[g.system].id, g.path});
                meta_->start(std::move(w), false);
            }
            break;
        }
        case SetRow::Wiki:
            settings_.wiki = !settings_.wiki;
            settings_.save(p_.spark_dir());
            info_lines_game_ = -1;
            break;
        case SetRow::Details: {
            if (b != Button::A) return;
            // Download everything again (libretro's tables, and Wikipedia
            // for games it had nothing for), and read the gamelist.xml files.
            std::vector<Metadata::Wanted> w;
            w.reserve(lib_.games().size());
            for (const Game& g : lib_.games())
        if (!lib_.hidden(g.system)) w.push_back({Library::systems()[g.system].id, g.path});
            meta_->start(std::move(w), true);
            wiki_->retry_missing();
            tgdb_->retry_missing();
            info_lines_game_ = -1;
            std::fprintf(stderr, "spark: refreshing game details\n");
            show_message("Refreshing game details",
                         "Downloading the details for all your systems again.\nGames TheGamesDB or Wikipedia had nothing for "
                         "are looked up again when you open them.");
            break;
        }
        case SetRow::ArtRefresh: {
            if (b != Button::A) return;
            if (!settings_.box_art) {
                show_message("Box art is off", "Turn on Box art first, in Settings, then Appearance.");
                break;
            }
            int without = 0;
            struct stat st;
            for (const Game& g : lib_.games())
                if (!lib_.hidden(g.system) && stat(art_->file_for(g).c_str(), &st) != 0) ++without;
            art_->forget_missing();
            start_art_downloads();
            std::fprintf(stderr, "spark: looking again for box art (%d games without)\n", without);
            show_message("Looking for missing box art",
                         without ? "Looking again for " + plural(without, "game", "games") +
                                       " without box art, including ones not found before.\nWatch the bottom of the "
                                       "screen to see it working."
                                 : std::string("Every game already has box art."));
            break;
        }
        case SetRow::Exit:
            if (b == Button::A) leave_to_mister();
            break;
        case SetRow::About:
            if (b == Button::A)
                show_message("Spark " SPARK_VERSION,
                             "A games-first front end for MiSTer.\nFree software under the GPL-3.0.\n"
                             "github.com/ilfordhp50/spark-mister");
            break;
    }
    dirty_ = true;
}

void App::confirm(int what) {
    switch (what) {
        case kConfirmInstall:
            updater_->install();
            break;
        case kConfirmRestart:
            restart_spark();
            break;
        case kConfirmUninstall:
            std::fprintf(stderr, "spark: uninstalling\n");
            web_->stop();
            art_->stop_downloads();
            Updater::uninstall(p_.root, p_.spark_dir());
            leave_to_mister();
            break;
        default:
            break;
    }
    dirty_ = true;
}

// Starts the newly installed Spark the way the boot script does, then hands
// the screen to MiSTer's menu; the new Spark takes it over a moment later.
void App::restart_spark() {
    std::string boot = p_.spark_dir() + "/spark_boot.sh";
    struct stat st{};
    if (stat(boot.c_str(), &st) == 0 && p_.root == "/media/fat") {
        pid_t pid = fork();
        if (pid == 0) {
            setsid();
            for (int fd = 3; fd < 256; ++fd) close(fd);
            execl("/bin/sh", "sh", "-c", ("sleep 3; exec " + boot).c_str(), (char*)nullptr);
            _exit(127);
        }
        std::fprintf(stderr, "spark: restarting for the update\n");
    }
    leave_to_mister();
}

void App::start_web() {
    const char* env = std::getenv("SPARK_WEB_PORT");  // tests
    bool ok = env && *env ? web_->start(std::atoi(env)) : (web_->start(80) || web_->start(8080));
    if (!ok) std::fprintf(stderr, "spark: upload page: can't open a port\n");
}

void App::update_web() {
    Updater::State us = updater_->state();
    if (us != shown_update_) {
        shown_update_ = us;
        dirty_ = true;
        if (us == Updater::State::Installed) {
            View v{Screen::Message};
            v.title = "Spark " + updater_->latest() + " is installed";
            v.body = "Spark will restart to finish. It only takes a few seconds.";
            v.confirm = kConfirmRestart;
            v.yes = "Restart now";
            push(v);
        }
    }
    if (web_->take_account_changed()) start_art_downloads();  // signs in again
    if (web_->take_tgdb_changed()) {  // a new key: start over with it
        tgdb_ = std::make_unique<TheGamesDB>(p_.spark_dir());
        count_details();
        info_lines_game_ = -1;
        dirty_ = true;
    }
    if (web_->take_restored()) reload_after_restore();
    if (int tc = web_->take_theme_cmd()) {
        bool have = theme::load_custom(p_.spark_dir());
        if (tc == 2 && have) settings_.theme = "custom";
        if (settings_.theme == "custom" && !have) settings_.theme = "midnight";
        settings_.save(p_.spark_dir());
        theme::apply(settings_.theme);
        std::fprintf(stderr, "spark: theme maker: %s\n", tc == 3 ? "removed your theme" : tc == 2 ? "using your theme" : "saved your theme");
        dirty_ = true;
        publish_prefs();
    }
    if (web_->take_wallpapers_changed()) {
        load_wallpapers();
        dirty_ = true;
        std::fprintf(stderr, "spark: wallpapers: %d set\n", int(wall_vis_.size()));
    }
    if (web_->take_radio_changed()) {
        radio_->reload();
        dirty_ = true;
        push_live();
    }
    handle_web_radio();
    handle_web_prefs();
    if (web_->take_details_changed()) start_metadata();  // a gamelist.xml was added or removed
    if (web_->take_library_changed()) rescan_wanted_ = true;
    if (rescan_wanted_ && !lib_.scanning()) {
        rescan_wanted_ = false;
        start_scan();  // applied by tick() when no game list is on screen
    }
    if (since(started_) - web_status_at_ < 1.0) return;
    web_status_at_ = since(started_);
    if (web_->running()) {
        push_live();  // last played, play time
        if (!lib_.scanning()) publish_prefs();
    }
    // The page's "Your games" list, made again when the library changes.
    if (web_->running() && !lib_.scanning() &&
        (lib_.games().data() != web_games_data_ || lib_.games().size() != web_games_n_)) {
        web_games_data_ = lib_.games().data();
        web_games_n_ = lib_.games().size();
        std::string prefix = p_.root + "/";
        auto rel = [&](const std::string& path) {
            return path.compare(0, prefix.size(), prefix) == 0 ? path.substr(prefix.size()) : path;
        };
        auto js = [](const std::string& s) {
            std::string o = "\"";
            for (unsigned char c : s) {
                if (c == '"' || c == '\\') o += '\\';
                if (c >= 0x20) o += char(c);
            }
            return o + "\"";
        };
        std::string json = "[";
        std::map<std::string, std::string> art, sys;
        std::map<std::string, std::vector<std::string>> discs;
        for (int i : lib_.all_sorted(true)) {
            const Game& g = lib_.games()[i];
            const System& s = Library::systems()[g.system];
            std::string r = rel(g.path);
            art[r] = rel(art_->file_for(g));
            sys[r] = s.id;
            for (size_t d = 1; d < g.discs.size(); ++d) discs[r].push_back(rel(g.discs[d]));
            if (json.size() > 1) json += ",";
            json += "{\"p\":" + js(r) + ",\"t\":" + js(g.title) + ",\"g\":" + js(g.tags) + ",\"s\":" + js(s.name) +
                    ",\"i\":" + js(s.id) + ",\"h\":" + js(s.short_name) + ",\"k\":\"" + [&] {
                        char c[8];
                        std::snprintf(c, sizeof c, "#%06X", s.color);
                        return std::string(c);
                    }() + "\"}";
        }
        json += "]";
        web_->set_discs(std::move(discs));
        web_->set_games(std::move(json), std::move(art), std::move(sys));
    }
    if (activity_.revision() != web_activity_rev_) {
        web_activity_rev_ = activity_.revision();
        auto js = [](const std::string& s) {
            std::string o = "\"";
            for (unsigned char c : s) {
                if (c == '"' || c == '\\') o += '\\';
                if (c >= 0x20) o += char(c);
            }
            return o + "\"";
        };
        std::string json = "{\"sessions\":[";
        bool first = true;
        for (const Session& s : activity_.sessions()) {
            if (!first) json += ",";
            first = false;
            json += "[" + std::to_string(s.start) + "," + std::to_string(s.seconds) + "," + js(s.system) + "," +
                    js(s.path) + "," + js(s.title) + "]";
        }
        json += "],\"systems\":{";
        first = true;
        for (const System& s : Library::systems()) {
            char col[8];
            std::snprintf(col, sizeof col, "#%06X", s.color);
            if (!first) json += ",";
            first = false;
            json += js(s.id) + ":{\"name\":" + js(s.name) + ",\"color\":\"" + col + "\"}";
        }
        json += "}}";
        web_->set_activity(std::move(json));
    }
    if (web_->running()) {
        std::string ip = local_address();
        web_address_ = ip.empty() ? "" : "http://" + ip + (web_->port() == 80 ? "" : ":" + std::to_string(web_->port()));
    }
    // What the page shows about Spark.
    const ScreenScraper& ss = art_->screenscraper();
    std::string ss_text;
    switch (ss.state()) {
        case ScreenScraper::State::NotSetUp: ss_text = "Not set up."; break;
        case ScreenScraper::State::NoDevKey: ss_text = "This version of Spark canât use ScreenScraper yet."; break;
        case ScreenScraper::State::Checking: ss_text = "Signing in\xE2\x80\xA6"; break;
        case ScreenScraper::State::SignedIn: ss_text = "Signed in as " + ss.user() + (ss.detail().empty() ? "." : " \xC2\xB7 " + ss.detail() + "."); break;
        case ScreenScraper::State::BadLogin: ss_text = "Couldnât sign in. Check your username and password."; break;
        case ScreenScraper::State::Closed: ss_text = "ScreenScraper is closed or busy right now."; break;
        case ScreenScraper::State::Quota: ss_text = "Youâve used todayâs lookups. More tomorrow."; break;
        case ScreenScraper::State::NetError: ss_text = "Can\xE2\x80\x99t reach ScreenScraper."; break;
    }
    auto q = [](const std::string& s) {
        std::string o = "\"";
        for (unsigned char c : s) {
            if (c == '"' || c == '\\') o += '\\';
            if (c >= 0x20) o += char(c);
        }
        return o + "\"";
    };
    std::string user = ss.state() == ScreenScraper::State::NotSetUp ? "" : ss.user();
    std::string tg_text;
    {
        std::string why = tgdb_->problem();
        int left = tgdb_->remaining();
        if (!tgdb_->has_key()) tg_text = "Not set up yet. Add your key below.";
        else {
            tg_text = tgdb_->own_key() ? "Using your own key" : "Using Spark\xE2\x80\x99s shared key";
            if (!settings_.tgdb) tg_text += " \xC2\xB7 switched off in Spark\xE2\x80\x99s Settings";
            else if (!why.empty()) tg_text += " \xC2\xB7 " + why;
            else if (left >= 0) tg_text += " \xC2\xB7 " + group_digits(left) + " lookups left this month";
            tg_text += ".";
        }
    }
    web_->set_status("{\"games\":" + std::to_string(lib_.games().size()) + ",\"screenscraper\":{\"text\":" + q(ss_text) +
                     ",\"user\":" + q(user) + "},\"thegamesdb\":{\"text\":" + q(tg_text) +
                     ",\"own\":" + (tgdb_->own_key() ? "true" : "false") + "}" +
                     (art_ ? ",\"art\":{\"active\":" + std::string(art_->downloading() && settings_.box_art ? "true" : "false") +
                                 ",\"found\":" + std::to_string(art_->downloaded()) +
                                 ",\"progress\":" + q(art_->downloading() ? art_progress_text() : std::string()) + "}"
                           : std::string()) +
                     "}");
}

// ---------------------------------------------------------------------------
// Game details

constexpr int kInfoLines = 4;  // description lines shown at once (3 with the Wikipedia credit)

void App::open_info(int game) {
    std::fprintf(stderr, "spark: game details for %s\n", lib_.games()[game].title.c_str());
    View v(Screen::GameInfo);
    v.system = game;
    info_lines_game_ = -1;
    const Game& g = lib_.games()[game];
    const std::string& id = Library::systems()[g.system].id;
    if (meta_->get(id, g.path).desc.empty()) {
        if (settings_.tgdb) tgdb_->want(id, g.path, g.title);
        if (settings_.wiki) wiki_->want(id, g.path, g.title);
    }
    push(v);
}

void App::handle_info(Button b) {
    View& v = top();
    const Game& g = lib_.games()[v.system];
    int max_top = std::max(0, int(info_lines_.size()) - info_rows_);
    switch (b) {
        case Button::Up: v.top = std::max(0, v.top - 1); break;
        case Button::Down: v.top = std::min(max_top, v.top + 1); break;
        case Button::L: v.top = std::max(0, v.top - info_rows_); break;
        case Button::R: v.top = std::min(max_top, v.top + info_rows_); break;
        case Button::A: {
            int game = v.system;
            pop();
            launch(game);
            return;
        }
        case Button::X: {
            bool now = lib_.toggle_favorite(g, p_.spark_dir());
            std::fprintf(stderr, "spark: %s %s\n", now ? "favorite:" : "no longer a favorite:", g.title.c_str());
            // Opened from the Favorites list: it leaves the list when we go back.
            if (!now && stack_.size() >= 2) {
                View& under = stack_[stack_.size() - 2];
                if (under.screen == Screen::Games && under.system == kFavoritesList) {
                    auto it = std::find(under.items.begin(), under.items.end(), v.system);
                    if (it != under.items.end()) under.items.erase(it);
                    under.sel = std::max(0, std::min(under.sel, int(under.items.size()) - 1));
                    under.top = std::max(0, std::min(under.top, int(under.items.size()) - kListRows));
                }
            }
            break;
        }
        case Button::B: {
            pop();
            View& back = top();
            if (back.screen == Screen::Games && back.system == kFavoritesList && back.items.empty()) pop();
            return;
        }
        default: return;
    }
    dirty_ = true;
}

void App::draw_info() {
    View& v = top();
    const Game& gm = lib_.games()[v.system];
    const System& s = Library::systems()[gm.system];
    const bool own_desc = !meta_->get(s.id, gm.path).desc.empty();
    bool tgdb_found = false, tgdb_pending = false;
    GameInfo info = details(s.id, gm.path, &tgdb_found, &tgdb_pending);
    // Where the description came from: a gamelist.xml, TheGamesDB, or Wikipedia.
    // (Wikipedia's text is credited under it, as its license asks.)
    std::string credit;
    (void)own_desc;
    bool wiki_pending = false;
    if (info.desc.empty() && settings_.wiki) {
        info.desc = wiki_->get(s.id, gm.path, &wiki_pending);
        if (!info.desc.empty()) {
            credit = "From Wikipedia \xC2\xB7 CC BY-SA";
            info.desc_from = "Wikipedia";
        }
    }
    wiki_pending = wiki_pending || tgdb_pending;
    const bool from_wiki = !credit.empty();
    draw_header(gm.title, s.name);

    // The description, wrapped once per game.
    if (info_lines_game_ != v.system) {
        info_lines_game_ = v.system;
        info_lines_.clear();
        const int width = 560;
        std::string para;
        auto flush = [&](const std::string& p) {
            std::string line, word;
            auto put_word = [&]() {
                if (word.empty()) return;
                std::string t = line.empty() ? word : line + " " + word;
                if (!line.empty() && g_->text_width(t, Font::Body, 16) > width) {
                    info_lines_.push_back(line);
                    line = word;
                } else {
                    line = t;
                }
                word.clear();
            };
            for (char c : p) {
                if (c == ' ' || c == '\t') put_word();
                else word += c;
            }
            put_word();
            if (!line.empty()) info_lines_.push_back(line);
        };
        std::string d = info.desc;
        size_t a = 0;
        bool first = true;
        while (a <= d.size()) {
            size_t e = d.find('\n', a);
            std::string p = d.substr(a, e == std::string::npos ? std::string::npos : e - a);
            while (!p.empty() && (p.back() == '\r' || p.back() == ' ')) p.pop_back();
            if (!p.empty()) {
                if (!first) info_lines_.push_back("");  // a gap between paragraphs
                flush(p);
                first = false;
            }
            if (e == std::string::npos) break;
            a = e + 1;
        }
        v.top = 0;
    }
    // With a description: picture and facts on top, the text below. Without
    // one, a taller picture down the left and the facts stacked beside it.
    const bool tall = info_lines_.empty();
    const int pic_x = 20, pic_y = 72, pic_w = tall ? 330 : 292, pic_h = tall ? 356 : 222;
    g_->round_rect(pic_x, pic_y, pic_w, pic_h, tall ? 16 : 14, theme::panel);
    const ArtImage* art = settings_.box_art ? art_->get(p_.renderer(), gm) : nullptr;
    // Where the picture and details came from, along the bottom of the panel.
    std::string from, from2;  // two lines when one doesn't fit
    {
        bool cart = false;
        std::string box = settings_.box_art ? art_->source_of(gm, &cart) : "";
        if (!box.empty()) {
            from = "Box art: " + box;
            if (cart && box != "ScreenScraper") from += ", cartridge: ScreenScraper";
        }
        std::string det = info.facts_from;
        if (!info.desc_from.empty() && info.desc_from != det) det += (det.empty() ? "" : ", ") + info.desc_from;
        if (!det.empty()) {
            std::string both = from + (from.empty() ? "" : "  \xC2\xB7  ") + "Details: " + det;
            if (from.empty() || g_->text_width(both, Font::Body, 12) <= pic_w - 20) from = both;
            else from2 = "Details: " + det;
        }
    }
    const int from_h = from.empty() ? 0 : from2.empty() ? 16 : 31;
    if (art) {
        if (tall) draw_art(gm, pic_x + 16, pic_y + 16, pic_w - 32, pic_h - 32 - from_h);
        else draw_art(gm, 30, 79, 272, 206 - from_h);
    } else {
        int bw = 200, bh = 182;
        int bx = pic_x + (pic_w - bw) / 2, by = pic_y + (pic_h - bh) / 2;
        g_->round_rect(bx, by, bw, bh, 12, Color::hex(s.color));
        g_->text(s.short_name, Font::Pixel, 34, bx + bw / 2, by + 66, Color::hex(0x0D0E1A, 200), Align::Center);
    }

    if (!from.empty()) {
        int ly = pic_y + pic_h - 7 - from_h;
        g_->text(from, Font::Body, 12, pic_x + pic_w / 2, ly, theme::text_faint, Align::Center, pic_w - 20);
        if (!from2.empty())
            g_->text(from2, Font::Body, 12, pic_x + pic_w / 2, ly + 15, theme::text_faint, Align::Center, pic_w - 20);
    }

    // The facts that are known.
    std::vector<std::pair<std::string, std::string>> facts;
    if (!info.year.empty()) facts.push_back({"Released", info.year});
    if (!info.genre.empty()) facts.push_back({"Genre", info.genre});
    if (!info.developer.empty()) facts.push_back({"Developer", info.developer});
    if (!info.publisher.empty()) facts.push_back({"Publisher", info.publisher});
    if (!info.players.empty()) facts.push_back({"Players", info.players});
    long long played = activity_.seconds_for(gm.path);
    if (played) facts.push_back({"Played", Activity::duration(played)});
    const int fx = tall ? 372 : 330, fw = tall ? 240 : 282;
    int fy;
    if (tall) {
        // Stacked: the label, then the value under it; the block centred beside the picture.
        int block = int(facts.size()) * 48 + (info.empty() ? 64 : 0) + (lib_.is_favorite(gm) ? 40 : 0);
        fy = std::max(pic_y + 12, pic_y + (pic_h - block) / 2);
        for (auto& f : facts) {
            g_->text(f.first, Font::Body, 15, fx, fy, theme::text_faint);
            g_->text(f.second, Font::Semi, 19, fx, fy + 18, theme::text, Align::Left, fw);
            fy += 48;
        }
    } else {
        fy = 80;
        for (auto& f : facts) {
            g_->text(f.first, Font::Body, 14, 330, fy + 3, theme::text_faint);
            g_->text(f.second, Font::Semi, 16, 412, fy, theme::text, Align::Left, 200);
            fy += 30;
        }
    }
    if (info.empty()) {
        g_->text(meta_->busy() || tgdb_pending ? "Looking up this game\xE2\x80\xA6" : "No details for this game yet.", Font::Semi, 16,
                 fx, fy, theme::text_dim, Align::Left, fw);
        fy += 26;
        if (!meta_->busy()) {
            int n = g_->text_lines("Skraper\xE2\x80\x99s gamelist.xml adds them: see the upload page.", Font::Body, 14, fx,
                                   fy, theme::text_faint, fw, 3, g_->line_height(Font::Body, 14) - 1);
            fy += n * (g_->line_height(Font::Body, 14) - 1) + 4;
        }
    }
    if (tall && wiki_pending) {
        g_->text("Looking for a description\xE2\x80\xA6", Font::Body, 14, fx, fy + 2, theme::text_faint, Align::Left, fw);
        fy += 24;
    }
    if (lib_.is_favorite(gm)) {
        int pw = 26 + g_->text_width("Favorite", Font::Semi, 15) + 18;
        g_->round_rect(fx, fy + 8, pw, 28, 14, theme::panel_hi);
        g_->spark_icon(fx + 16, fy + 22, 14, theme::accent);
        g_->text("Favorite", Font::Semi, 15, fx + 28, fy + 13, theme::accent);
    }

    int n = int(info_lines_.size());
    if (n) {
        g_->round_rect(20, 306, 600, 124, 14, theme::panel);
        const int rows = from_wiki ? kInfoLines - 1 : kInfoLines;
        info_rows_ = rows;
        v.top = std::max(0, std::min(v.top, n - rows));
        for (int i = 0; i < rows && v.top + i < n; ++i) {
            bool last_shown = i == rows - 1 && v.top + i < n - 1;
            g_->text(info_lines_[v.top + i], Font::Body, 16, 36, 318 + i * 24,
                     last_shown ? theme::text_faint : theme::text_dim);
        }
        if (from_wiki) g_->text(credit, Font::Body, 13, 36, 393, theme::text_faint);
        if (n > rows) {
            const int track = from_wiki ? 70 : 100;
            int h = std::max(16, track * rows / n);
            int y = 318 + (track - h) * v.top / std::max(1, n - rows);
            g_->round_rect(606, 318, 3, track, 2, theme::line);
            g_->round_rect(606, y, 3, h, 2, theme::text_faint);
        }
    }

    bool fav = lib_.is_favorite(gm);
    if (n > info_rows_)
        draw_help({{"A", "Play"}, {"X", fav ? "Unfavorite" : "Favorite"}, {"\xE2\x86\x95", "Read more"}, {"B", "Back"}});
    else
        draw_help({{"A", "Play"}, {"X", fav ? "Unfavorite" : "Favorite"}, {"B", "Back"}});
}

GameInfo App::details(const std::string& id, const std::string& path, bool* tgdb_found, bool* tgdb_pending) {
    GameInfo gi = meta_->get(id, path);
    if (tgdb_found) *tgdb_found = false;
    if (tgdb_pending) *tgdb_pending = false;
    if (!settings_.tgdb || !tgdb_->has_key()) return gi;
    bool found = false;
    GameInfo t = tgdb_->get(id, path, &found, tgdb_pending);
    if (tgdb_found) *tgdb_found = found;
    if (!found) return gi;
    auto fill = [](std::string& a, const std::string& b) {
        if (a.empty()) a = b;
    };
    if (gi.desc.empty() && !t.desc.empty()) gi.desc_from = "TheGamesDB";
    if (gi.facts_from.empty() && !(t.genre.empty() && t.year.empty() && t.developer.empty() && t.publisher.empty() && t.players.empty()))
        gi.facts_from = "TheGamesDB";
    fill(gi.desc, t.desc);
    fill(gi.genre, t.genre);
    fill(gi.year, t.year);
    fill(gi.developer, t.developer);
    fill(gi.publisher, t.publisher);
    fill(gi.players, t.players);
    return gi;
}

// How many games have details, overall and per system (for Settings and
// the upload page). Run when new details arrive.
void App::count_details() {
    details_have_ = 0;
    details_by_system_.clear();
    for (const Game& g : lib_.games()) {
        if (lib_.hidden(g.system)) continue;
        const std::string& id = Library::systems()[g.system].id;
        auto& c = details_by_system_[id];
        ++c.second;
        if (!details(id, g.path).empty()) {
            ++c.first;
            ++details_have_;
        }
    }
    std::map<std::string, std::pair<int, int>> copy = details_by_system_;
    web_->set_details_counts(std::move(copy));
}

void App::start_metadata() {
    std::vector<Metadata::Wanted> w;
    w.reserve(lib_.games().size());
    for (const Game& g : lib_.games())
        if (!lib_.hidden(g.system)) w.push_back({Library::systems()[g.system].id, g.path});
    meta_->start(std::move(w));
}

void App::start_art_downloads() {
    if (!settings_.box_art) return;
    art_->set_guessing(settings_.art_guess);
    // What the player sees first: recent games, favorites, then the rest.
    std::vector<const Game*> order;
    for (int i : lib_.recent()) order.push_back(&lib_.games()[i]);
    for (int i : lib_.favorites()) order.push_back(&lib_.games()[i]);
    for (const Game& g : lib_.games())
        if (!lib_.hidden(g.system)) order.push_back(&g);
    art_->start_downloads(order);
}

void App::draw_art(const Game& g, int x, int y, int w, int h, bool bottom) {
    const ArtImage* art = art_->get(p_.renderer(), g);
    if (!art) return;
    double s = std::min(double(w) / art->w, double(h) / art->h);
    SDL_Rect dst{0, 0, std::max(1, int(art->w * s)), std::max(1, int(art->h * s))};
    dst.x = x + (w - dst.w) / 2;
    dst.y = bottom ? y + h - dst.h : y + (h - dst.h) / 2;
    SDL_RenderCopy(p_.renderer(), art->tex, nullptr, &dst);
}

// ---------------------------------------------------------------------------
// Controller setup
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// In-game hotkeys

constexpr int kHkRows = kHotActions + 1;  // the actions, then "Reset to the usual hotkeys"
constexpr double kHkRecordTimeout = 15.0;

void App::sync_hotkeys() {
    sync_mister_hotkeys(p_.root, settings_.hotkeys, hotkeys_, p_.pad_ids(), pad_maps_);
}

void App::handle_hotkeys(Button b) {
    View& v = top();
    if (hk_record_ >= 0) {  // recording: only keyboards get here
        if (b == Button::B) {
            std::fprintf(stderr, "spark: hotkey change cancelled\n");
            hotkeys_record_end();
        }
        return;
    }
    switch (b) {
        case Button::Up: v.sel = v.sel > 0 ? v.sel - 1 : kHkRows - 1; break;
        case Button::Down: v.sel = v.sel < kHkRows - 1 ? v.sel + 1 : 0; break;
        case Button::B: pop(); return;
        case Button::X:  // turn this one off
            if (v.sel < kHotActions) {
                hotkeys_.combos[v.sel].clear();
                hotkeys_.save(p_.spark_dir());
                sync_hotkeys();
                hk_note_ = std::string(hot_action_name(HotAction(v.sel))) + " is off.";
            }
            break;
        case Button::A:
            if (v.sel == kHotActions) {
                hotkeys_ = Hotkeys();
                hotkeys_.save(p_.spark_dir());
                sync_hotkeys();
                hk_note_ = "Back to the usual hotkeys.";
                std::fprintf(stderr, "spark: hotkeys reset\n");
            } else {
                hk_record_ = v.sel;
                hk_pad_.clear();
                hk_down_.clear();
                hk_combo_.clear();
                hk_note_.clear();
                hk_since_ = Clock::now();
                p_.set_pad_capture(true);
                std::fprintf(stderr, "spark: recording a hotkey for %s\n", hot_action_name(HotAction(v.sel)));
            }
            break;
        default: return;
    }
    dirty_ = true;
}

void App::hotkeys_record_end() {
    hk_record_ = -1;
    hk_down_.clear();
    hk_combo_.clear();
    p_.set_pad_capture(false);
    dirty_ = true;
}

void App::hotkeys_tick() {
    if (hk_record_ < 0) return;
    for (const PadInput& in : p_.take_pad_inputs()) {
        if (hk_pad_.empty() && in.down) hk_pad_ = in.pad;
        if (in.pad != hk_pad_) continue;
        hk_since_ = Clock::now();
        auto held = std::find(hk_down_.begin(), hk_down_.end(), in.code);
        if (in.down) {
            if (held == hk_down_.end()) hk_down_.push_back(in.code);
            if (std::find(hk_combo_.begin(), hk_combo_.end(), in.code) == hk_combo_.end()) hk_combo_.push_back(in.code);
            dirty_ = true;
            continue;
        }
        if (held != hk_down_.end()) hk_down_.erase(held);
        if (!hk_down_.empty() || hk_combo_.empty()) continue;
        // All let go: that's the combo.
        auto lay = pad_maps_.find(hk_pad_);
        const PadMap* layout = lay == pad_maps_.end() ? nullptr : &lay->second;
        Combo c;
        bool known = true;
        for (int code : hk_combo_) {
            Button bt = button_for_raw(code, layout);
            if (bt == Button::None) known = false;
            else if (std::find(c.begin(), c.end(), bt) == c.end()) c.push_back(bt);
        }
        hk_combo_.clear();
        dirty_ = true;
        if (!known) {
            hk_note_ = "Spark doesn't recognize one of those buttons. Try different ones, or set up this controller first.";
        } else if (c.size() < 2 || c.size() > 4) {
            hk_note_ = "Hold two to four buttons together, then let go.";
        } else if (HotAction o = hotkeys_.clash(HotAction(hk_record_), c); o != HotAction::Count) {
            hk_note_ = combo_text(c) + " is already " + hot_action_name(o) + ".";
        } else {
            hotkeys_.combos[hk_record_] = c;
            hotkeys_.save(p_.spark_dir());
            std::fprintf(stderr, "spark: hotkey %s = %s\n", hot_action_name(HotAction(hk_record_)), combo_text(c).c_str());
            hk_note_ = std::string(hot_action_name(HotAction(hk_record_))) + ": " + combo_text(c) + ".";
            hotkeys_record_end();
            sync_hotkeys();
            return;
        }
    }
    if (since(hk_since_) > kHkRecordTimeout) {
        hk_note_ = "Nothing changed.";
        hotkeys_record_end();
    }
}

// ---------------------------------------------------------------------------
// Box art finder
// ---------------------------------------------------------------------------

void App::open_art_finder(int game) {
    const Game& g = lib_.games()[game];
    const System& s = Library::systems()[g.system];
    if (!settings_.box_art) {
        show_message("Box art is off", "Turn it on in Settings \xE2\x86\x92 Appearance \xE2\x86\x92 Box art first.");
        return;
    }
    if (!BoxArt::libretro_system(s.id)) {
        show_message("No box art for " + s.name, "The libretro collection has no pictures for this system yet.");
        return;
    }
    View v(Screen::ArtFinder);
    v.system = game;
    push(v);
    art_->finder_lookup(s.id, g.path);
    art_find_rev_ = art_->finder().revision;
    art_find_has_ = art_->has_art(s.id, g.path);
    std::fprintf(stderr, "spark: box art finder: %s\n", g.title.c_str());
}

void App::handle_art_finder(Button b) {
    View& v = top();
    const Game& g = lib_.games()[v.system];
    const std::string& sid = Library::systems()[g.system].id;
    BoxArt::Finder f = art_->finder();
    int n = int(f.results.size());
    switch (b) {
        case Button::B: pop(); return;
        case Button::Up: if (n) v.sel = v.sel > 0 ? v.sel - 1 : n - 1; break;
        case Button::Down: if (n) v.sel = v.sel < n - 1 ? v.sel + 1 : 0; break;
        case Button::Left:
        case Button::L: v.sel = std::max(0, v.sel - kListRows); break;
        case Button::Right:
        case Button::R: if (n) v.sel = std::min(n - 1, v.sel + kListRows); break;
        case Button::A:
            if (n && !f.busy) art_->finder_pick(sid, g.path, f.results[v.sel].name);
            return;
        case Button::X:
            if (art_find_has_ && !f.busy) {
                art_->finder_clear(sid, g.path);
                pop();
            }
            return;
        default: return;
    }
    if (v.sel < v.top) v.top = v.sel;
    if (v.sel >= v.top + kListRows) v.top = v.sel - kListRows + 1;
}

void App::draw_art_finder() {
    View& v = top();
    const Game& g = lib_.games()[v.system];
    const System& s = Library::systems()[g.system];
    BoxArt::Finder f = art_->finder();
    art_find_anim_ = f.busy != 0;
    draw_header(g.title, "Box art \xC2\xB7 " + s.short_name);
    int n = int(f.results.size());
    if (f.busy == 1 || (!n && !f.error.empty())) {
        int cy = kListTop + 150;
        if (f.busy == 1) {
            g_->spinner(kScreenW / 2, cy, 14, since(started_), theme::accent);
            g_->text("Looking for similar names\xE2\x80\xA6", Font::Semi, 18, kScreenW / 2, cy + 34,
                     theme::text_dim, Align::Center, 580);
            g_->text("The first time for each system takes a moment.", Font::Body, 15, kScreenW / 2,
                     cy + 62, theme::text_faint, Align::Center, 580);
        } else {
            g_->text(f.error, Font::Semi, 18, kScreenW / 2, cy, theme::text_dim, Align::Center, 580);
        }
        if (art_find_has_) draw_help({{"X", "No box art"}, {"B", "Back"}});
        else draw_help({{"B", "Back"}});
        return;
    }
    if (v.sel >= n) v.sel = std::max(0, n - 1);

    // The highlighted name's picture, on the right.
    const int px = 446, pw = 174, py = kListTop, ph = kListRows * kRowH - 4;
    g_->round_rect(px, py, pw, ph, 14, theme::panel);
    if (n) {
        if (v.sel + 1 < n) art_->preview(p_.renderer(), s.id, f.results[v.sel + 1].name, nullptr);
        bool failed = false;
        const ArtImage* img = art_->preview(p_.renderer(), s.id, f.results[v.sel].name, &failed);
        const int bw = pw - 20, bh = ph - 70;
        if (img) {
            double sc = std::min(double(bw) / img->w, double(bh) / img->h);
            int aw = std::max(1, int(img->w * sc)), ah = std::max(1, int(img->h * sc));
            SDL_Rect dst{px + (pw - aw) / 2, py + 10 + (bh - ah) / 2, aw, ah};
            SDL_RenderCopy(p_.renderer(), img->tex, nullptr, &dst);
        } else if (failed) {
            g_->text("No picture", Font::Semi, 16, px + pw / 2, py + 10 + bh / 2 - 10, theme::text_faint, Align::Center);
        } else {
            art_find_anim_ = true;
            g_->spinner(px + pw / 2, py + 10 + bh / 2, 10, since(started_), theme::accent);
        }
    }
    g_->text(art_find_has_ ? "Has box art now" : "No box art yet", Font::Body, 14, px + pw / 2, py + ph - 48,
             theme::text_faint, Align::Center, pw - 16);
    g_->text(s.name, Font::Semi, 14, px + pw / 2, py + ph - 28, theme::text_dim, Align::Center, pw - 16);

    // The names, best match first.
    const int row_w = 404;
    for (int row = 0; row < kListRows && v.top + row < n; ++row) {
        int i = v.top + row;
        int y = kListTop + row * kRowH;
        bool sel = i == v.sel;
        if (sel) {
            g_->round_rect(20, y, row_w, kRowH - 4, 10, theme::panel_hi);
            g_->round_rect(20, y + 8, 4, kRowH - 20, 2, theme::accent);
        }
        const std::string& name = f.results[i].name;
        size_t cut = name.find(" (");
        std::string title = name.substr(0, cut), tags = cut == std::string::npos ? "" : name.substr(cut + 1);
        int right_edge = 20 + row_w - 14;
        if (f.results[i].same_title) {
            int bw = g_->text_width("Same name", Font::Heavy, 12) + 14;
            g_->round_rect(right_edge - bw, y + 10, bw, 18, 6, theme::accent);
            g_->text("Same name", Font::Heavy, 12, right_edge - bw / 2, y + 10 + (18 - g_->line_height(Font::Heavy, 12)) / 2,
                     theme::bg, Align::Center);
            right_edge -= bw + 10;
        }
        int ty = y + (kRowH - 4 - g_->line_height(Font::Semi, 18)) / 2;
        int w = g_->text(title, Font::Semi, 18, 38, ty, sel ? theme::text : theme::text_dim, Align::Left, right_edge - 38);
        if (!tags.empty() && 38 + w + 8 < right_edge - 30)
            g_->text(tags, Font::Body, 15, 38 + w + 8, ty + 2, theme::text_faint, Align::Left, right_edge - (38 + w + 8));
    }
    if (n > kListRows) {
        int track = kListRows * kRowH - 4;
        int h = std::max(24, track * kListRows / n);
        int y = kListTop + (track - h) * v.top / std::max(1, n - kListRows);
        g_->round_rect(432, kListTop, 4, track, 2, theme::line);
        g_->round_rect(432, y, 4, h, 2, theme::text_faint);
    }
    if (f.busy == 2) {
        art_find_anim_ = true;
        g_->round_rect(170, 190, 300, 80, 16, theme::panel_hi);
        g_->round_frame(170, 190, 300, 80, 16, 2, theme::accent);
        g_->spinner(206, 230, 10, since(started_), theme::accent);
        g_->text("Downloading this picture\xE2\x80\xA6", Font::Semi, 17, 228, 220, theme::text);
    } else if (!f.error.empty()) {
        g_->text(f.error, Font::Body, 15, 28, kHelpY - 26, theme::accent, Align::Left, 584);
    }
    if (art_find_has_) draw_help({{"A", "Use this"}, {"X", "No box art"}, {"B", "Back"}});
    else draw_help({{"A", "Use this"}, {"B", "Back"}});
}

void App::draw_hotkeys() {
    View& v = top();
    draw_header("Hotkeys in games", settings_.hotkeys ? "" : "Off");
    const int x = 20, w = 600, rh = 44, step = 50;
    int y = kListTop;
    for (int r = 0; r < kHkRows; ++r, y += step) {
        bool sel = r == v.sel;
        bool rec = sel && hk_record_ == r;
        g_->round_rect(x, y, w, rh, 12, sel ? theme::panel_hi : theme::panel);
        if (sel) g_->round_frame(x, y, w, rh, 12, 2, theme::accent);
        int ty = y + (rh - g_->line_height(Font::Semi, 19)) / 2;
        if (r == kHotActions) {
            g_->text("Reset to the usual hotkeys", Font::Semi, 19, x + 20, ty, sel ? theme::text : theme::text_dim);
            continue;
        }
        g_->text(hot_action_name(HotAction(r)), Font::Semi, 19, x + 20, ty, sel ? theme::text : theme::text_dim);
        std::string val;
        if (rec) {
            std::string held;
            auto lay = pad_maps_.find(hk_pad_);
            for (int code : hk_combo_) {
                Button bt = button_for_raw(code, lay == pad_maps_.end() ? nullptr : &lay->second);
                held += (held.empty() ? "" : " + ") + (bt == Button::None ? std::string("?") : combo_text({bt}));
            }
            val = held.empty() ? "Press the buttons together\xE2\x80\xA6" : held;
        } else {
            val = combo_text(hotkeys_.combos[r]);
        }
        g_->text(val, Font::Semi, 18, x + w - 20, ty + 1, rec || sel ? theme::accent : theme::text_faint, Align::Right);
    }
    std::string hint = !hk_note_.empty() ? hk_note_
                       : hk_record_ >= 0 ? "Hold the new buttons together, then let go. Esc on a keyboard cancels."
                       : v.sel == kHotActions ? "Save to slot 1 with Select + R1, load with Select + L1, and so on."
                       : v.sel == int(HotAction::Menu) ? "Opens MiSTer's menu in a game. Choose Reboot there to return to Spark."
                                                       : "Works in SNES, NES, Game Boy, GBA, Master System and PlayStation games.";
    g_->text(hint, Font::Body, 16, 28, y + 2, theme::text_faint, Align::Left, 584);
    if (hk_record_ >= 0) draw_help({{"Esc", "Cancel"}});
    else if (v.sel == kHotActions) draw_help({{"A", "Reset"}, {"B", "Back"}});
    else draw_help({{"A", "Change"}, {"X", "Turn off"}, {"B", "Back"}});
}

void App::open_pad_setup() {
    pad_id_.clear();
    pad_sticks_ = true;
    pad_stick_ = {};
    pad_name_.clear();
    pad_map_.clear();
    pad_step_ = 0;
    pad_held_ = -1;
    pad_lit_.clear();
    pad_note_.clear();
    p_.set_pad_capture(true);
    push(View{Screen::PadSetup});
    std::fprintf(stderr, "spark: controller setup opened\n");
}

void App::pad_setup_close() {
    p_.set_pad_capture(false);
    pop();
}

void App::pad_setup_save() {
    for (Button need : {Button::Up, Button::Down, Button::A, Button::B}) {
        bool have = false;
        for (auto& kv : pad_map_) have = have || kv.second == need;
        if (!have) {
            pad_note_ = std::string("Spark needs ") + button_name(need) + ": hold B to start over.";
            return;
        }
    }
    pad_maps_[pad_id_] = pad_map_;
    if (!save_pad_maps(p_.spark_dir(), pad_maps_)) {
        pad_note_ = "Spark couldn't save your controller to the SD card.";
        return;
    }
    p_.set_pad_maps(pad_maps_);
    std::fprintf(stderr, "spark: controller %s (%s) saved with %d buttons\n", pad_id_.c_str(), pad_name_.c_str(),
                 int(pad_map_.size()));
    pad_setup_close();
    show_message("Controller saved", pad_name_ + " is set up. If the buttons ever go wrong, hold Select + Start for 3 seconds to undo it.");
}

void App::pad_setup_tick() {
    for (const PadInput& in : p_.take_pad_inputs()) pad_setup_input(in);
    if (!pad_id_.empty()) {
        PadSticks st = p_.pad_sticks(pad_id_);
        if (st != pad_stick_) {
            pad_stick_ = st;
            dirty_ = true;
        }
    }
    // Held long enough: skip this step, or start over.
    if (pad_held_ >= 0 && !pad_held_used_ && since(pad_held_since_) >= kPadSkipHold) {
        pad_held_used_ = true;
        dirty_ = true;
        if (pad_step_ < kPadStepCount) {
            std::fprintf(stderr, "spark: setup: skipped %s\n", button_name(kPadSteps[pad_step_]));
            pad_note_.clear();
            ++pad_step_;
        } else {
            auto f = pad_map_.find(pad_held_);
            if (f != pad_map_.end() && f->second == Button::B) {
                std::fprintf(stderr, "spark: setup: starting over\n");
                pad_map_.clear();
                pad_step_ = 0;
                pad_lit_.clear();
                pad_note_.clear();
            }
        }
    }
}

void App::pad_setup_input(const PadInput& in) {
    if (pad_id_.empty() && in.down) {  // the first press picks the controller
        pad_id_ = in.pad;
        pad_name_ = in.name;
        pad_sticks_ = in.sticks;
        std::fprintf(stderr, "spark: setting up %s (%s)\n", pad_id_.c_str(), pad_name_.c_str());
    }
    if (in.pad != pad_id_) return;
    dirty_ = true;
    if (in.down) {
        if (pad_held_ < 0) {
            pad_held_ = in.code;
            pad_held_used_ = false;
            pad_held_since_ = Clock::now();
        }
        if (pad_step_ >= kPadStepCount) {
            pad_lit_.push_back(in.code);
            auto f = pad_map_.find(in.code);
            if (f != pad_map_.end() && f->second == Button::Start) pad_setup_save();
        }
        return;
    }
    // Released.
    pad_lit_.erase(std::remove(pad_lit_.begin(), pad_lit_.end(), in.code), pad_lit_.end());
    if (in.code != pad_held_) return;
    bool used = pad_held_used_;
    pad_held_ = -1;
    if (used || pad_step_ >= kPadStepCount) return;
    Button want = kPadSteps[pad_step_];
    auto f = pad_map_.find(in.code);
    if (f != pad_map_.end()) {
        pad_note_ = std::string("That one is already ") + button_name(f->second) + ".";
        return;
    }
    pad_map_[in.code] = want;
    pad_note_.clear();
    std::fprintf(stderr, "spark: setup: %s = input %d\n", button_name(want), in.code);
    ++pad_step_;
}

namespace {

Color mix(Color a, Color b, double t) {
    return {uint8_t(a.r + (b.r - a.r) * t), uint8_t(a.g + (b.g - a.g) * t), uint8_t(a.b + (b.b - a.b) * t), 255};
}

const char* pad_step_name(Button b) {
    switch (b) {
        case Button::Up: return "D-pad Up";
        case Button::Down: return "D-pad Down";
        case Button::Left: return "D-pad Left";
        case Button::Right: return "D-pad Right";
        case Button::L: return "L1 (shoulder)";
        case Button::R: return "R1 (shoulder)";
        case Button::L2: return "L2 (trigger)";
        case Button::R2: return "R2 (trigger)";
        default: return button_name(b);
    }
}

}  // namespace

void App::draw_pad_setup() {
    const bool testing = pad_step_ >= kPadStepCount;
    const Color green = kSetGreen, dark = Color::hex(0x0D0E1A), white = Color::hex(0xFFFFFF);
    draw_header("Controller setup", testing ? pad_name_
                                            : "Step " + std::to_string(pad_step_ + 1) + " of " +
                                                  std::to_string(kPadStepCount));
    // Progress bar.
    g_->round_rect(28, 64, 584, 6, 3, theme::panel_hi);
    int done_w = 584 * std::min(pad_step_, kPadStepCount) / kPadStepCount;
    if (done_w > 0) g_->round_rect(28, 64, std::max(6, done_w), 6, 3, testing ? green : theme::accent);

    auto mapped = [&](Button b) {
        for (auto& kv : pad_map_)
            if (kv.second == b) return true;
        return false;
    };
    auto lit = [&](Button b) {
        for (int c : pad_lit_) {
            auto f = pad_map_.find(c);
            if (f != pad_map_.end() && f->second == b) return true;
        }
        return false;
    };
    // The controller: a filled body; buttons grey until set (green), the one
    // asked for in the accent colour. Modern pad (sticks) or retro pad.
    const Color body = mix(theme::panel_hi, theme::text_faint, 0.18);
    const Color edge = mix(theme::text_faint, theme::panel_hi, 0.35);
    const Color well = mix(theme::bg, theme::panel, 0.5);
    const Color todo = mix(theme::text_faint, body, 0.45);
    struct Look { Color fill, label; bool ring; };
    auto look = [&](Button b) -> Look {
        if (b == Button::None) return {todo, theme::text_faint, false};  // not used by Spark
        bool now = testing ? lit(b) : b == kPadSteps[pad_step_];
        if (now) return {theme::accent, theme::on_accent, true};
        if (mapped(b)) return {green, dark, false};
        return {todo, theme::text, false};
    };
    const int ox = 14, oy = 86;  // the drawing's 390 x 340 box
    auto lbl = [&](const char* t, int cx, int cy, int size, Color c) {
        g_->text(t, Font::Heavy, size, ox + cx, oy + cy - g_->line_height(Font::Heavy, size) / 2, c, Align::Center);
    };
    auto key = [&](Button b, int x, int y, int w, int h, int r, const char* t, int size) {
        Look l = look(b);
        if (l.ring) g_->round_rect(ox + x - 3, oy + y - 3, w + 6, h + 6, r + 3, white);
        g_->round_rect(ox + x, oy + y, w, h, r, edge);
        g_->round_rect(ox + x + 1, oy + y + 1, w - 2, h - 2, std::max(1, r - 1), l.fill);
        if (t && *t) lbl(t, x + w / 2, y + h / 2, size, l.label);
    };
    auto dot = [&](Button b, int cx, int cy, int r, const char* t) { key(b, cx - r, cy - r, 2 * r, 2 * r, r, t, 14); };
    auto disc = [&](int cx, int cy, int r, Color c) { g_->round_rect(ox + cx - r, oy + cy - r, 2 * r, 2 * r, r, c); };
    auto dpad = [&](int cx, int cy, int arm, int half) {  // arm: centre to tip; half: half the width
        struct D { Button b; int x, y, w, h; } d[4] = {
            {Button::Up, cx - half, cy - arm, 2 * half, arm - half},
            {Button::Down, cx - half, cy + half, 2 * half, arm - half},
            {Button::Left, cx - arm, cy - half, arm - half, 2 * half},
            {Button::Right, cx + half, cy - half, arm - half, 2 * half}};
        for (auto& k : d) {
            Look l = look(k.b);
            if (l.ring) g_->round_rect(ox + k.x - 3, oy + k.y - 3, k.w + 6, k.h + 6, 6, white);
            g_->round_rect(ox + k.x, oy + k.y, k.w, k.h, 4, l.fill);
        }
        g_->rect(ox + cx - half, oy + cy - half, 2 * half, 2 * half, todo);
    };

    if (pad_sticks_) {
        // ---- Modern pad ----
        key(Button::L2, 58, 26, 84, 26, 13, "L2", 13);
        key(Button::R2, 248, 26, 84, 26, 13, "R2", 13);
        key(Button::L, 52, 50, 96, 26, 13, "L1", 13);
        key(Button::R, 242, 50, 96, 26, 13, "R1", 13);
        unsigned k = (unsigned(body.r) << 16 | unsigned(body.g) << 8 | body.b) ^ (unsigned(edge.r) << 24) ^ 1u;
        if (!pad_body_ || pad_body_key_ != k) {
            if (pad_body_) SDL_DestroyTexture(pad_body_);
            // The outline as cubic curves (same as the design's SVG path).
            static const float c[][8] = {
                {95, 92, 120, 70, 270, 70, 295, 92},      {295, 92, 330, 96, 352, 112, 362, 150},
                {362, 150, 378, 208, 384, 262, 360, 282}, {360, 282, 340, 298, 318, 290, 300, 262},
                {300, 262, 288, 244, 276, 228, 250, 226}, {250, 226, 220, 226, 170, 226, 140, 226},
                {140, 226, 114, 228, 102, 244, 90, 262},  {90, 262, 72, 290, 50, 298, 30, 282},
                {30, 282, 6, 262, 12, 208, 28, 150},      {28, 150, 38, 112, 60, 96, 95, 92}};
            std::vector<SDL_FPoint> pts;
            for (auto& s : c)
                for (int i = 0; i < 16; ++i) {
                    float t = i / 16.0f, u = 1 - t;
                    float a = u * u * u, b2 = 3 * u * u * t, c2 = 3 * u * t * t, d = t * t * t;
                    pts.push_back({a * s[0] + b2 * s[2] + c2 * s[4] + d * s[6], a * s[1] + b2 * s[3] + c2 * s[5] + d * s[7] - 66});
                }
            pad_body_ = g_->shape(pts, 390, 236, body, edge, 2.5f);
            pad_body_key_ = k;
        }
        if (pad_body_) {
            SDL_Rect dst{ox, oy + 66, 390, 236};
            SDL_RenderCopy(p_.renderer(), pad_body_, nullptr, &dst);
        }
        disc(98, 150, 44, well);
        dpad(98, 150, 34, 10);
        disc(292, 150, 46, well);
        dot(Button::X, 292, 120, 15, "X");
        dot(Button::Y, 262, 150, 15, "Y");
        dot(Button::A, 322, 150, 15, "A");
        dot(Button::B, 292, 180, 15, "B");
        key(Button::Select, 158, 126, 30, 12, 6, nullptr, 0);
        key(Button::Start, 202, 126, 30, 12, 6, nullptr, 0);
        g_->text("SELECT", Font::Semi, 9, ox + 173, oy + 143, theme::text_faint, Align::Center);
        g_->text("START", Font::Semi, 9, ox + 217, oy + 143, theme::text_dim, Align::Center);
        g_->spark_icon(ox + 195, oy + 106, 20, theme::text_faint);
        // The sticks follow the real ones; a moved or clicked stick lights up.
        const PadSticks& st = pad_stick_;
        struct S { int cx; float x, y; bool click; } sticks[2] = {{150, st.lx, st.ly, st.l3}, {240, st.rx, st.ry, st.r3}};
        for (const S& s : sticks) {
            disc(s.cx, 206, 24, well);
            int dx = int(std::lround(s.x * 8)), dy = int(std::lround(s.y * 8));
            bool active = s.click || dx || dy;
            if (s.click) disc(s.cx + dx, 206 + dy, 18, white);
            disc(s.cx + dx, 206 + dy, 15, s.click ? theme::accent : active ? green : todo);
            disc(s.cx + dx, 206 + dy, 9, mix(s.click ? theme::accent : active ? green : todo, theme::bg, 0.25));
        }
    } else {
        // ---- Retro pad ----
        key(Button::L2, 40, 44, 100, 30, 10, "L2", 14);
        key(Button::R2, 250, 44, 100, 30, 10, "R2", 14);
        key(Button::L, 30, 76, 120, 30, 14, "L1", 14);
        key(Button::R, 240, 76, 120, 30, 14, "R1", 14);
        g_->round_rect(ox + 20, oy + 110, 350, 160, 80, edge);
        g_->round_rect(ox + 22, oy + 112, 346, 156, 78, body);
        disc(100, 190, 56, well);
        dpad(100, 190, 42, 12);
        disc(290, 190, 58, well);
        dot(Button::X, 290, 154, 17, "X");
        dot(Button::Y, 254, 190, 17, "Y");
        dot(Button::A, 326, 190, 17, "A");
        dot(Button::B, 290, 226, 17, "B");
        key(Button::Select, 164, 198, 26, 11, 5, nullptr, 0);
        key(Button::Start, 200, 198, 26, 11, 5, nullptr, 0);
        g_->text("SELECT", Font::Semi, 9, ox + 177, oy + 214, theme::text_faint, Align::Center);
        g_->text("START", Font::Semi, 9, ox + 213, oy + 214, theme::text_dim, Align::Center);
        g_->text("SPARK", Font::Pixel, 13, ox + 195, oy + 150, theme::text_faint, Align::Center);
    }

    // ---- What to do (right) ----
    const int px = 412, pw = 212;
    g_->round_rect(px, 96, pw, 316, 16, theme::panel);
    auto wrap = [&](const std::string& text, Font f, int size, int y, Color c) {
        std::string line;
        size_t p = 0;
        int lh = g_->line_height(f, size);
        while (p <= text.size()) {
            size_t sp = text.find(' ', p);
            std::string word = text.substr(p, sp == std::string::npos ? std::string::npos : sp - p);
            std::string trial = line.empty() ? word : line + " " + word;
            if (!line.empty() && g_->text_width(trial, f, size) > pw - 32) {
                g_->text(line, f, size, px + 16, y, c);
                y += lh;
                line = word;
            } else {
                line = trial;
            }
            if (sp == std::string::npos) break;
            p = sp + 1;
        }
        if (!line.empty()) {
            g_->text(line, f, size, px + 16, y, c);
            y += lh;
        }
        return y;
    };
    int y = 116;
    if (!testing) {
        y = wrap("Press the button you want for", Font::Body, 15, y, theme::text_dim) + 4;
        y = wrap(pad_step_name(kPadSteps[pad_step_]), Font::Heavy, 26, y, theme::accent) + 10;
        y = wrap(pad_id_.empty() ? "Use the controller you want to set up."
                                 : "No such button? Hold any button for 2 seconds to skip it.",
                 Font::Body, 14, y, theme::text_faint);
    } else {
        y = wrap("All buttons set", Font::Heavy, 26, y, green) + 8;
        y = wrap(mapped(Button::Start) ? "Press any button or move a stick to see it light up. Press Start to save, or hold B to start over."
                                       : "Press any button to see it light up. Press Enter on a keyboard to save.",
                 Font::Body, 14, y, theme::text_dim);
    }
    if (!pad_note_.empty()) wrap(pad_note_, Font::Semi, 14, y + 8, theme::danger);

    auto held_b = pad_map_.find(pad_held_);
    bool show_hold = !testing || (held_b != pad_map_.end() && held_b->second == Button::B);
    if (pad_held_ >= 0 && !pad_held_used_ && show_hold) {  // hold-to-skip / start-over progress
        double t = std::min(1.0, since(pad_held_since_) / kPadSkipHold);
        g_->round_rect(px + 16, 340, pw - 32, 5, 2, theme::line);
        g_->round_rect(px + 16, 340, std::max(5, int((pw - 32) * t)), 5, 2, theme::accent);
    }
    // Legend.
    int lx = px + 16;
    for (auto [c, name] : {std::pair<Color, const char*>{green, "Set"}, {theme::accent, "Now"}, {theme::line, "To do"}}) {
        g_->round_rect(lx, 382, 12, 12, 6, c);
        lx += 18 + g_->text(name, Font::Body, 14, lx + 18, 379, theme::text_dim) + 14;
    }

    if (testing) draw_help({{"Start", "Save"}, {"Hold B", "Start over"}, {"Esc", "Cancel"}});
    else draw_help({{"Hold", "Skip this button"}, {"Esc", "Cancel without saving"}});
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

void App::draw() {
    if (saver_on_) return draw_saver();
    g_->clear(theme::bg);
    draw_wallpaper();
    switch (top().screen) {
        case Screen::Splash: draw_splash(); break;
        case Screen::Home: draw_home(); break;
        case Screen::Systems:
        case Screen::Games: draw_list(); break;
        case Screen::Settings: draw_settings(); break;
        case Screen::Activity: draw_activity(); break;
        case Screen::Radio: draw_radio(); break;
        case Screen::Apps: draw_apps(); break;
        case Screen::HideSystems: draw_hide_systems(); break;
        case Screen::Cores: draw_cores(); break;
        case Screen::CoreBrowse: draw_core_browse(); break;
        case Screen::DiscPick: draw_disc_pick(); break;
        case Screen::PadSetup: draw_pad_setup(); break;
        case Screen::Hotkeys: draw_hotkeys(); break;
        case Screen::ArtFinder: draw_art_finder(); break;
        case Screen::GameInfo: draw_info(); break;
        case Screen::Search: draw_search(); break;
        case Screen::Message: draw_message(); break;
        case Screen::Launching:
        case Screen::InGame: {
            if (launching_game_ < 0 && !launching_core_.empty()) {
                draw_center_status("Core", launching_core_, "Starting\xE2\x80\xA6");
                g_->spinner(kScreenW / 2, 360, 16, since(state_since_), theme::accent);
                break;
            }
            if (launching_game_ < 0) break;
            const Game& gm = lib_.games()[launching_game_];
            draw_center_status(Library::systems()[gm.system].name, gm.title, "Starting\xE2\x80\xA6");
            g_->spinner(kScreenW / 2, 360, 16, since(state_since_), theme::accent);
            break;
        }
        case Screen::Returning:
            draw_center_status("WELCOME BACK", "Returning to Spark\xE2\x80\xA6", "");
            g_->spinner(kScreenW / 2, 330, 16, since(state_since_), theme::accent);
            break;
    }
    draw_art_status();
}

void App::draw_splash() {
    double t = since(started_);
    g_->spark_icon(kScreenW / 2, 170, 84, theme::accent);
    g_->text("SPARK", Font::Pixel, 44, kScreenW / 2, 228, theme::text, Align::Center);
    g_->spinner(kScreenW / 2, 330, 14, t, theme::accent);
    std::string status = lib_.scanning() && !have_cache_ ? "Finding your games\xE2\x80\xA6 " + std::to_string(lib_.progress())
                                         : "Ready";
    g_->text(status, Font::Body, 17, kScreenW / 2, 362, theme::text_dim, Align::Center);
    g_->text("Press B for the MiSTer menu", Font::Semi, 16, kScreenW / 2, 430, theme::text_faint, Align::Center);
}

void App::draw_header(const std::string& title, const std::string& right) {
    g_->text(title, Font::Heavy, 26, 28, 22, theme::text, Align::Left, 440);
    if (!right.empty()) g_->text(right, Font::Semi, 16, kScreenW - 28, 31, theme::text_dim, Align::Right);
}

void App::draw_help(const std::vector<std::pair<const char*, std::string>>& hints) {
    g_->rect(0, kHelpY, kScreenW, kScreenH - kHelpY, theme::panel);
    g_->rect(0, kHelpY, kScreenW, 1, theme::line);
    int x = 24;
    for (const auto& h : hints) x += g_->button_hint(x, kHelpY + 8, h.first, h.second) + 22;
    help_end_ = x - 22;
}

// The line at the bottom right that says what's working in the background:
// box art first, then game details. Every screen with a button bar shows it.
std::string App::status_label(std::string* name) {
    radio_status_ = false;
    if (settings_.box_art && art_->downloading()) {
        int waiting = 0;
        *name = art_->current(&waiting);
        if (!name->empty()) {
            int done = 0, total = 0, left = -1;
            art_->progress(&done, &total, &left);
            std::string pct = total > 0 ? " \xC2\xB7 " + std::to_string(100 * done / total) + "%" : "";
            std::string ph = art_->phase();
            if (ph == "cartridges") return "Cartridges \xC2\xB7 ScreenScraper" + pct;
            return "Box art \xC2\xB7 " + ph + pct;
        }
    }
    std::string id = meta_->downloading();
    if (!id.empty()) {
        *name = id;
        for (const System& s : Library::systems())
            if (s.id == id) *name = s.name;
        if (meta_->systems_total() > 1)
            *name += " (" + std::to_string(std::min(meta_->systems_done() + 1, meta_->systems_total())) + " of " +
                     std::to_string(meta_->systems_total()) + ")";
        return "Details \xC2\xB7 libretro";
    }
    Radio::State rs = radio_->state();
    if ((rs == Radio::State::Playing || rs == Radio::State::Connecting) && top().screen != Screen::Radio) {
        radio_status_ = true;
        std::string t = radio_->title();
        *name = rs == Radio::State::Connecting ? "Connecting\xE2\x80\xA6" : t.empty() ? "Radio" : t;
        return radio_->playing_name();
    }
    name->clear();
    return "";
}

bool App::art_status_shown() {
    Screen s = top().screen;
    if (s == Screen::Splash || s == Screen::Launching || s == Screen::InGame || s == Screen::Returning) return false;
    std::string name;
    return !status_label(&name).empty();
}

void App::draw_art_status() {
    status_scrolling_ = false;
    if (!art_status_shown()) return;
    std::string name;
    const std::string label = status_label(&name);
    if (label.empty() || name.empty()) return;
    const int right = kScreenW - 24, y = kHelpY + 11;
    int avail = right - (help_end_ + 24);
    int lw = g_->text_width(label, Font::Semi, 15);
    if (avail < 22 + lw) return;
    int sep = g_->text_width(" \xC2\xB7 ", Font::Body, 15);
    int name_max = avail - 22 - lw - sep;
    int full = g_->text_width(name, Font::Body, 15);
    int nw = name_max >= 40 ? std::min(full, name_max) : 0;
    int x = right - (22 + lw + (nw ? sep + nw : 0));
    if (radio_status_) draw_eq(x + 1, kHelpY + 13, 14, 4, 3, 2, theme::accent, radio_->state() != Radio::State::Playing);
    else g_->spinner(x + 7, kHelpY + 20, 6, since(started_), theme::accent);
    x += 22;
    g_->text(label, Font::Semi, 15, x, y, theme::text_dim);
    x += lw;
    if (nw) {
        g_->text(" \xC2\xB7 ", Font::Body, 15, x, y, theme::text_faint);
        if (full > nw) {
            // Too long: wait, scroll to the end, wait, start over (from the start for each new name).
            if (name != status_scroll_name_) status_scroll_name_ = name, status_scroll_since_ = Clock::now();
            status_scrolling_ = true;
            double t = std::chrono::duration<double>(Clock::now() - status_scroll_since_).count();
            const double wait = 1.2, speed = 40;
            double run = (full - nw) / speed, cycle = wait + run + wait;
            double p = std::fmod(t, cycle);
            int off = p < wait ? 0 : p < wait + run ? int((p - wait) * speed) : full - nw;
            SDL_Rect clip{x + sep, kHelpY + 2, nw, kScreenH - kHelpY - 4};
            SDL_RenderSetClipRect(p_.renderer(), &clip);
            g_->text(name, Font::Body, 15, x + sep - off, y, theme::text_faint);
            SDL_RenderSetClipRect(p_.renderer(), nullptr);
        } else {
            g_->text(name, Font::Body, 15, x + sep, y, theme::text_faint, Align::Left, name_max);
        }
    }
}

void App::draw_tile_icon(int i, int ix, int iy, Color ic) {
    switch (i) {
        case kTileAll:
            for (int k = 0; k < 3; ++k) g_->round_rect(ix, iy + 3 + k * 9, 28, 5, 2, ic);
            break;
        case kTileSystems:
            for (int k = 0; k < 4; ++k) g_->round_rect(ix + (k % 2) * 15, iy + (k / 2) * 15, 12, 12, 3, ic);
            break;
        case kTileActivity:
            for (int k = 0; k < 4; ++k) {
                int h = 8 + ((k * 7 + 3) % 4) * 6;
                g_->round_rect(ix + k * 7 + 1, iy + 28 - h, 5, h, 2, ic);
            }
            break;
        case kTileFavorites: g_->spark_icon(ix + 14, iy + 14, 30, ic); break;
        case kTileSettings:
            g_->round_frame(ix + 3, iy + 3, 22, 22, 11, 5, ic);
            g_->round_rect(ix + 11, iy + 11, 6, 6, 3, ic);
            break;
        case kTileApps: draw_apps_icon(ix, iy, 28, ic); break;
    }
}

// Applications: four rounded squares, one of them a circle.
void App::draw_apps_icon(int x, int y, int size, Color c) {
    int s = (size - 4) / 2;
    g_->round_rect(x, y, s, s, 4, c);
    g_->round_rect(x + s + 4, y, s, s, s / 2, c);
    g_->round_rect(x, y + s + 4, s, s, 4, c);
    g_->round_rect(x + s + 4, y + s + 4, s, s, 4, c);
}

// A cloud: three bumps on a flat base. `size` is the width.
void App::draw_cloud_icon(int cx, int cy, int size, Color c) {
    int w = size, h = size * 6 / 10, x = cx - w / 2, y = cy - h / 2;
    int base = h * 55 / 100;
    g_->round_rect(x, y + h - base, w, base, base / 2, c);
    int r1 = h * 45 / 100, r2 = h * 62 / 100;
    g_->round_rect(x + w * 18 / 100, y + h - base - r1 + base / 2, r1 * 2, r1 * 2, r1, c);
    g_->round_rect(x + w * 40 / 100, y, r2 * 2, r2 * 2, r2, c);
}

void App::open_radio() {
    View v(Screen::Radio);
    std::string now = radio_->playing_url();
    for (int i = 0; i < int(radio_->stations().size()); ++i)
        if (radio_->stations()[i].url == now) v.sel = i;
    v.top = std::max(0, v.sel - 7);
    push(v);
}

// Apps: things in Spark that aren't games.
static constexpr int kAppCores = 0, kAppRadio = 1, kAppRetro = 2, kAppCount = 3;

void App::handle_apps(Button b) {
    View& v = top();
    switch (b) {
        case Button::B: pop(); return;
        case Button::Up:
        case Button::Left: v.sel = (v.sel + kAppCount - 1) % kAppCount; return;
        case Button::Down:
        case Button::Right: v.sel = (v.sel + 1) % kAppCount; return;
        case Button::A:
            if (v.sel == kAppRadio) open_radio();
            else if (v.sel == kAppCores) open_core_browse();
            else
                show_message("1Retro isn't set up yet",
                             "Cloud saves with 1Retro are on the way. Once it's ready, your saves will sync "
                             "here without any extra steps.");
            return;
        default: return;
    }
}

void App::draw_apps() {
    View& v = top();
    draw_header("Apps", "");
    struct App_ { const char* name; std::string about, status; bool ready; };
    std::string rstatus = "Not playing";
    Radio::State rs = radio_->state();
    if (rs == Radio::State::Playing || rs == Radio::State::Connecting) {
        std::string st;
        for (const auto& s : radio_->stations())
            if (s.url == radio_->playing_url()) st = s.name;
        rstatus = (rs == Radio::State::Connecting ? "Connecting \xC2\xB7 " : "Playing \xC2\xB7 ") + (st.empty() ? "a station" : st);
    }
    int ncores = int(lib_.all_cores().size());
    App_ apps[kAppCount] = {
        {"Cores", "Start a computer or console with nothing loaded, then use its own menu.",
         ncores ? plural(ncores, "core", "cores") : "None found", true},
        {"Radio", "Internet radio while you browse your games.", rstatus, true},
        {"1Retro", "Your saves, backed up and synced across your devices.", "Coming soon", false},
    };
    const int x = 24, w = 592, h = 92, gap = 12, top = 74;
    for (int i = 0; i < kAppCount; ++i) {
        bool sel = i == v.sel;
        int y = top + i * (h + gap);
        g_->round_rect(x, y, w, h, 14, sel ? theme::panel_hi : theme::panel);
        if (sel) g_->round_frame(x, y, w, h, 14, 3, theme::accent);
        Color tile = i == kAppRadio ? Color::hex(0xFF5CA8) : i == kAppCores ? Color::hex(0x41C98A) : Color::hex(0x3E8BFF);
        g_->round_rect(x + 16, y + 16, 60, 60, 14, tile);
        Color ic = Color::hex(0x0D0E1A);
        if (i == kAppRadio) draw_radio_icon(x + 46, y + 46, 36, ic);
        else if (i == kAppCores) draw_chip_icon(x + 46, y + 46, 34, ic);
        else draw_cloud_icon(x + 46, y + 47, 38, ic);
        g_->text(apps[i].name, Font::Heavy, 20, x + 94, y + 16, theme::text);
        g_->text_lines(apps[i].about, Font::Body, 14, x + 94, y + 46, theme::text_dim, w - 120, 2,
                       g_->line_height(Font::Body, 14) - 2);
        bool live = i == kAppRadio && (rs == Radio::State::Playing || rs == Radio::State::Connecting);
        int sw = g_->text_width(apps[i].status, Font::Semi, 12) + 20;
        g_->round_rect(x + w - 16 - sw, y + 16, sw, 24, 12, live ? theme::accent : theme::line);
        g_->text(apps[i].status, Font::Semi, 12, x + w - 16 - sw / 2, y + 20, live ? Color::hex(0x0D0E1A) : theme::text_dim,
                 Align::Center);
        if (live) {
            draw_eq(x + 94 + g_->text_width(apps[i].name, Font::Heavy, 20) + 12, y + 20, 18, 5, 3, 2, theme::accent,
                    rs != Radio::State::Playing);
        }
    }
    draw_help({{"A", "Open"}, {"B", "Back"}});
}

// A dot with waves on both sides: (( . )). `size` is the width.
void App::draw_radio_icon(int cx, int cy, int size, Color c) {
    int dot = std::max(3, size / 7);
    g_->round_rect(cx - dot / 2, cy - dot / 2, dot, dot, dot / 2, c);
    int stroke = std::max(2, size / 12);
    SDL_Rect clip;
    SDL_Rect old;
    bool had = SDL_RenderIsClipEnabled(p_.renderer());
    SDL_RenderGetClipRect(p_.renderer(), &old);
    for (int k = 1; k <= 2; ++k) {
        int r = dot / 2 + k * size / 5;
        int keep = std::max(1, r * 6 / 10);  // only the sides of each ring
        for (int side = 0; side < 2; ++side) {
            clip = {side ? cx + keep : cx - r - stroke, cy - r - stroke, r + stroke - keep + 1, 2 * (r + stroke)};
            if (had) SDL_IntersectRect(&clip, &old, &clip);
            SDL_RenderSetClipRect(p_.renderer(), &clip);
            g_->round_frame(cx - r, cy - r, 2 * r, 2 * r, r, stroke, c);
        }
    }
    SDL_RenderSetClipRect(p_.renderer(), had ? &old : nullptr);
}

// Moving equaliser bars; still (short) when nothing is coming in.
void App::draw_eq(int x, int y, int h, int bars, int bw, int gap, Color c, bool still) {
    double t = since(started_);
    for (int i = 0; i < bars; ++i) {
        double k = still ? 0.25
                         : 0.3 + 0.7 * (0.5 + 0.5 * std::sin(t * (4.0 + (i * 37 % 11) * 0.6) + i * 1.9)) *
                                       (0.75 + 0.25 * std::sin(t * 1.3 + i * 0.7));
        int bh = std::max(2, int(h * k));
        g_->round_rect(x + i * (bw + gap), y + h - bh, bw, bh, std::min(2, bw / 2), c);
    }
}

void App::handle_radio(Button b) {
    View& v = top();
    const auto& list = radio_->stations();
    int n = int(list.size());
    v.sel = std::max(0, std::min(v.sel, n - 1));
    const int rows = 8;
    auto volume = [&](int d) {
        settings_.radio_volume = std::max(0, std::min(100, settings_.radio_volume + d));
        radio_->set_volume(settings_.radio_volume);
        settings_.save(p_.spark_dir());
    };
    switch (b) {
        case Button::Up: v.sel = std::max(0, v.sel - 1); break;
        case Button::Down: v.sel = std::min(n - 1, v.sel + 1); break;
        case Button::A:
            if (n == 0) break;
            if (radio_->playing_url() == list[v.sel].url && radio_->state() != Radio::State::Error) radio_->stop();
            else radio_->play(list[v.sel]);
            break;
        case Button::X: radio_->stop(); break;
        case Button::L:
        case Button::Left: volume(-10); break;
        case Button::R:
        case Button::Right: volume(10); break;
        case Button::Y: {
            if (n == 0) break;
            std::string url = list[v.sel].url;
            radio_->toggle_favorite(url);
            for (int i = 0; i < int(radio_->stations().size()); ++i)  // favorites move to the top: follow it
                if (radio_->stations()[i].url == url) v.sel = i;
            break;
        }
        case Button::B: pop(); return;
        default: break;
    }
    if (v.sel < v.top) v.top = v.sel;
    if (v.sel >= v.top + rows) v.top = v.sel - rows + 1;
    dirty_ = true;
    push_live();
}

void App::draw_radio() {
    View& v = top();
    const auto& list = radio_->stations();
    int n = int(list.size());
    g_->text("Radio", Font::Heavy, 28, 24, 22, theme::text);
    g_->text(plural(n, "station", "stations"), Font::Semi, 15, kScreenW - 24, 34, theme::text_dim, Align::Right);

    const std::string now = radio_->playing_url();
    const Radio::State st = radio_->state();
    const int rows = 8, rh = 40, rgap = 4, lx = 20, lw = 300, ly = 74;
    for (int r = 0; r < rows && v.top + r < n; ++r) {
        int i = v.top + r;
        const Station& s = list[i];
        int y = ly + r * (rh + rgap);
        bool sel = i == v.sel, playing = s.url == now && st != Radio::State::Off;
        g_->round_rect(lx, y, lw, rh, 10, sel ? theme::panel_hi : theme::panel);
        if (sel) g_->round_frame(lx, y, lw, rh, 10, 2, theme::accent);
        int tx = lx + 14;
        if (playing) {
            if (st == Radio::State::Error) g_->text("!", Font::Heavy, 18, tx + 4, y + 9, theme::danger, Align::Center);
            else draw_eq(tx - 2, y + 13, 14, 4, 3, 2, theme::accent, st != Radio::State::Playing);
            tx += 22;
        }
        bool fav = radio_->favorite(s.url);
        int name_w = lw - (tx - lx) - (fav ? 34 : 14);
        g_->text(s.name, Font::Semi, 16, tx, y + 3, sel || playing ? theme::text : theme::text_dim, Align::Left, name_w);
        std::string about = s.about.empty() ? (s.own ? "Your station" : "") : s.about;
        g_->text(about, Font::Body, 12, tx, y + 22, theme::text_faint, Align::Left, name_w);
        if (fav) g_->spark_icon(lx + lw - 18, y + rh / 2, 14, theme::accent);
    }
    if (n > rows) {  // a thin scroll bar
        int track = rows * (rh + rgap) - rgap;
        int bar = std::max(24, track * rows / n);
        int by = ly + (track - bar) * v.top / std::max(1, n - rows);
        g_->round_rect(lx + lw + 4, by, 3, bar, 1, theme::line);
    }

    // The station playing, or the highlighted one.
    const int px = 336, py = 74, pw = kScreenW - 20 - px, ph = 350, cx = px + pw / 2;
    const Station* show = nullptr;
    for (const Station& s : list)
        if (!now.empty() && s.url == now) show = &s;
    if (!show && n) show = &list[std::max(0, std::min(v.sel, n - 1))];
    g_->round_rect(px, py, pw, ph, 14, theme::panel);
    if (show) {
        static const unsigned kColors[] = {0x7B3FD1, 0xD1477A, 0x2F8FD8, 0x22A07A, 0xE07A2E, 0x5B5FE0, 0xC23A3A, 0x3AA8A0};
        unsigned hsh = 0;
        for (unsigned char c : show->name) hsh = hsh * 31 + c;
        Color col = Color::hex(kColors[hsh % 8]);
        // A soft band of the station's colour across the top.
        for (int k = 0; k < 10; ++k) g_->rect(px, py + 14 + k * 14, pw, 14, col.with_alpha(uint8_t(70 - k * 7)));
        g_->round_rect(px, py, pw, 14, 14, col.with_alpha(70));
        g_->round_rect(cx - 62, py + 18, 124, 124, 18, col);
        draw_radio_icon(cx, py + 80, 86, Color::hex(0xFFFFFF));

        bool is_now = show->url == now && st != Radio::State::Off;
        int y = py + 156;
        if (is_now && st == Radio::State::Playing) {
            g_->round_rect(cx - 30, y, 60, 18, 9, theme::danger.with_alpha(50));
            g_->round_rect(cx - 21, y + 6, 6, 6, 3, theme::danger);
            g_->text("LIVE", Font::Heavy, 11, cx + 5, y + 2, theme::danger, Align::Center);
        } else if (is_now && st == Radio::State::Connecting) {
            g_->spinner(cx - 46, y + 9, 6, since(started_), theme::accent);
            g_->text("Connecting\xE2\x80\xA6", Font::Semi, 13, cx + 8, y + 1, theme::accent, Align::Center);
        }
        g_->text(show->name, Font::Heavy, 20, cx, y + 26, theme::text, Align::Center, pw - 32);
        if (is_now && st == Radio::State::Error) {
            // The reason, over up to three lines.
            std::string err = radio_->error(), cur;
            std::vector<std::string> lines;
            std::istringstream ws(err);
            std::string w;
            while (ws >> w) {
                std::string t = cur.empty() ? w : cur + " " + w;
                if (g_->text_width(t, Font::Body, 14) > pw - 40 && !cur.empty()) {
                    lines.push_back(cur);
                    cur = w;
                } else {
                    cur = t;
                }
            }
            if (!cur.empty()) lines.push_back(cur);
            for (int k = 0; k < int(lines.size()) && k < 3; ++k)
                g_->text(lines[k], Font::Body, 14, cx, y + 62 + k * 20, theme::danger, Align::Center, pw - 32);
        } else if (is_now && st == Radio::State::Playing) {
            std::string t = radio_->title();
            g_->text("Now playing", Font::Semi, 12, cx, y + 58, theme::text_faint, Align::Center);
            // "Artist - Song" -> the song big, the rest under it.
            std::string song = t, by;
            size_t dash = t.find(" - ");
            if (dash != std::string::npos) {
                by = t.substr(0, dash);
                song = t.substr(dash + 3);
            }
            if (t.empty()) song = "Live";
            g_->text(song, Font::Semi, 17, cx, y + 76, theme::text, Align::Center, pw - 32);
            if (!by.empty()) g_->text(by, Font::Body, 14, cx, y + 98, theme::text_dim, Align::Center, pw - 32);
            draw_eq(cx - 109, y + 122, 20, 22, 6, 4, theme::accent, false);
        } else if (!is_now) {
            g_->text(show->about, Font::Body, 14, cx, y + 58, theme::text_dim, Align::Center, pw - 32);
            g_->text("Press A to play", Font::Semi, 14, cx, y + 90, theme::text_faint, Align::Center);
        }
    } else {
        g_->text("No stations", Font::Semi, 17, cx, py + 150, theme::text_dim, Align::Center);
    }
    // Volume.
    const int vy = py + ph - 20, bx = px + 80, bw = pw - 80 - 64;
    g_->text("Volume", Font::Semi, 13, px + 20, vy - 9, theme::text_dim);
    g_->round_rect(bx, vy - 3, bw, 6, 3, theme::line);
    int fill = bw * settings_.radio_volume / 100;
    if (fill > 0) g_->round_rect(bx, vy - 3, fill, 6, 3, theme::accent);
    g_->round_rect(bx + fill - 7, vy - 7, 14, 14, 7, theme::text);
    g_->text(std::to_string(settings_.radio_volume) + "%", Font::Semi, 13, px + pw - 20, vy - 9, theme::text_dim,
             Align::Right);

    bool sel_playing = n && list[v.sel].url == now && st != Radio::State::Off && st != Radio::State::Error;
    bool sel_fav = n && radio_->favorite(list[v.sel].url);
    std::vector<std::pair<const char*, std::string>> help = {{"A", sel_playing ? "Stop" : "Play"}, {"L1/R1", "Volume"}};
    help.push_back({"Y", sel_fav ? "Unfavorite" : "Favorite"});
    help.push_back({"B", "Back"});
    draw_help(help);
}

void App::draw_home_hero() {
    marquee_ = false;
    auto recent = lib_.recent();
    int cards = std::min<int>(kHeroCards, int(recent.size()));
    int hero = cards ? recent[std::min(home_card_, cards - 1)] : -1;
    // A soft glow of the hero game's colours behind everything.
    if (hero >= 0 && settings_.box_art) {
        if (const ArtImage* bg = art_->backdrop(lib_.games()[hero])) {
            SDL_Rect full{0, 0, kScreenW, kScreenH};
            SDL_SetTextureAlphaMod(bg->tex, settings_.theme == "daylight" ? 70 : 255);
            SDL_RenderCopy(p_.renderer(), bg->tex, nullptr, &full);
            SDL_SetTextureAlphaMod(bg->tex, 255);
        } else {
            dirty_ = true;
        }
    }
    g_->spark_icon(40, 37, 26, theme::accent);
    g_->text("SPARK", Font::Pixel, 24, 60, 21, theme::text);
    g_->text(plural(lib_.visible_count(), "game", "games"), Font::Semi, 16, kScreenW - 28, 29, theme::text_dim,
             Align::Right);

    if (hero >= 0) {
        const Game& gm = lib_.games()[hero];
        const System& sys = Library::systems()[gm.system];
        const ArtImage* art = settings_.box_art ? art_->get(p_.renderer(), gm) : nullptr;
        if (art) {
            draw_art(gm, 24, 60, 250, 196, true);
        } else {
            g_->round_rect(64, 76, 170, 170, 16, Color::hex(sys.color));
            g_->text(sys.short_name, Font::Pixel, 30, 149, 140, Color::hex(0x0D0E1A, 200), Align::Center);
        }
        const int tx = 296, tw = kScreenW - 24 - tx;
        g_->text(home_area_ == 0 && home_card_ > 0 ? "RECENT" : "CONTINUE", Font::Semi, 13, tx, 84, theme::accent);
        g_->text(gm.title, Font::Heavy, 27, tx, 102, theme::text, Align::Left, tw);
        long long played = activity_.seconds_for(gm.path);
        std::string when = Activity::when(activity_.last_for(gm.path), (long long)std::time(nullptr));
        std::string sub = sys.name;
        if (played) sub += " \xC2\xB7 " + Activity::duration(played) + " played";
        if (!when.empty()) sub += " \xC2\xB7 " + when;
        g_->text(sub, Font::Body, 15, tx, 142, theme::text_dim, Align::Left, tw);
        std::string facts = details(sys.id, gm.path).summary();
        if (!facts.empty()) g_->text(facts, Font::Body, 14, tx, 164, theme::text_faint, Align::Left, tw);
        // The two things A and Y do, as buttons.
        bool lit = home_area_ == 0;
        g_->round_rect(tx, 196, 128, 40, 20, lit ? theme::accent : theme::panel_hi);
        g_->text("A  Play", Font::Heavy, 17, tx + 64, 196 + (40 - g_->line_height(Font::Heavy, 17)) / 2,
                 lit ? theme::bg : theme::text, Align::Center);
        g_->round_rect(tx + 138, 196, 116, 40, 20, theme::panel_hi);
        g_->round_frame(tx + 138, 196, 116, 40, 20, 1, theme::line);
        g_->text("Y  Details", Font::Semi, 16, tx + 196, 196 + (40 - g_->line_height(Font::Semi, 16)) / 2, theme::text,
                 Align::Center);
    } else {
        g_->text("Welcome to Spark", Font::Heavy, 30, kScreenW / 2, 110, theme::text, Align::Center);
        g_->text("Games you play show up here.", Font::Body, 17, kScreenW / 2, 156, theme::text_dim, Align::Center);
    }

    // Recent games in a row.
    const int cw = 110, gap = 9, cy = 290, chh = 76;
    if (cards) g_->text("Recent", Font::Semi, 14, 24, 268, theme::text_dim);
    for (int i = 0; i < cards; ++i) {
        const Game& gm = lib_.games()[recent[i]];
        int x = 24 + i * (cw + gap);
        bool focus = home_area_ == 0 && home_card_ == i;
        if (focus) g_->round_frame(x - 4, cy - 4, cw + 8, chh + 8, 13, 3, theme::accent);
        g_->round_rect(x, cy, cw, chh, 10, focus ? theme::panel_hi : theme::panel);
        if (settings_.box_art && art_->get(p_.renderer(), gm)) {
            draw_art(gm, x + 4, cy + 4, cw - 8, chh - 8);
        } else {
            const System& s = Library::systems()[gm.system];
            g_->round_rect(x + 6, cy + 6, cw - 12, chh - 12, 8, Color::hex(s.color));
            g_->text(gm.title, Font::Semi, 13, x + cw / 2, cy + chh / 2 - 8, Color::hex(0x0D0E1A, 220), Align::Center,
                     cw - 20);
        }
    }

    // The tiles, smaller, in one row.
    const int ty = 380, th = 46, tgap = 8, tw = (kScreenW - 48 - 5 * tgap) / kTileCount;
    for (int i = 0; i < kTileCount; ++i) {
        int x = 24 + i * (tw + tgap);
        bool focus = home_area_ == 1 && home_tile_ == i;
        if (focus) g_->round_frame(x - 4, ty - 4, tw + 8, th + 8, 13, 3, theme::accent);
        g_->round_rect(x, ty, tw, th, 10, focus ? theme::panel_hi : theme::panel);
        Color ic = focus ? theme::accent : theme::text_dim;
        // The icons are 28 px; draw them at about half size.
        SDL_Rect clip{x, ty, tw, th};
        SDL_RenderSetClipRect(p_.renderer(), &clip);
        SDL_RenderSetScale(p_.renderer(), 0.55f, 0.55f);
        draw_tile_icon(i, int((x + 8) / 0.55f), int((ty + 15) / 0.55f), ic);
        SDL_RenderSetScale(p_.renderer(), 1.f, 1.f);
        SDL_RenderSetClipRect(p_.renderer(), nullptr);
        g_->text(kTiles[i], Font::Semi, 13, x + 28, ty + (th - g_->line_height(Font::Semi, 13)) / 2,
                 focus ? theme::text : theme::text_dim, Align::Left, tw - 32);
    }

    if (home_area_ == 0 && cards) draw_help({{"A", "Play"}, {"Y", "Info"}, {"Start", "Search"}});
    else draw_help({{"A", "Select"}, {"Start", "Search"}});
    if (!art_status_shown())
        g_->text(pretty_version("v" SPARK_VERSION), Font::Body, 16, kScreenW - 24, kHelpY + 10, theme::text_faint, Align::Right);
}

void App::draw_home() {
    if (settings_.home_layout == "hero") return draw_home_hero();
    // Header: the Spark mark.
    g_->spark_icon(40, 37, 26, theme::accent);
    g_->text("SPARK", Font::Pixel, 24, 60, 21, theme::text);
    g_->text(plural(lib_.visible_count(), "game", "games"), Font::Semi, 16, kScreenW - 28, 29,
             theme::text_dim, Align::Right);

    // Continue playing.
    marquee_ = false;
    g_->text("Continue playing", Font::Semi, 18, 28, 66, theme::text_dim);
    auto recent = lib_.recent();
    const int cw = 186, ch = 172, gap = 13, cy = 96;
    if (recent.empty()) {
        g_->round_rect(28, cy, 584, ch, 14, theme::panel);
        g_->text("Nothing here yet", Font::Semi, 22, kScreenW / 2, cy + 56, theme::text, Align::Center);
        g_->text("Games you play show up here.", Font::Body, 17, kScreenW / 2, cy + 92, theme::text_dim,
                 Align::Center);
    }
    for (int i = 0; i < std::min<int>(3, int(recent.size())); ++i) {
        const Game& gm = lib_.games()[recent[i]];
        const System& sys = Library::systems()[gm.system];
        int x = 28 + i * (cw + gap);
        bool focus = home_area_ == 0 && home_card_ == i;
        if (focus) g_->round_frame(x - 5, cy - 5, cw + 10, ch + 10, 18, 3, theme::accent);
        g_->round_rect(x, cy, cw, ch, 14, focus ? theme::panel_hi : theme::panel);
        // The picture fills the top of the card; the name sits under it, then
        // how long and when it was last played.
        const int pic_h = 128;
        const ArtImage* art = settings_.box_art ? art_->get(p_.renderer(), gm) : nullptr;
        if (art) {
            // Centred, standing on the same line in every card.
            draw_art(gm, x + 8, cy + 8, cw - 16, pic_h - 10, true);
        } else {
            Color band = Color::hex(sys.color);
            g_->round_rect(x, cy, cw, pic_h, 14, band);
            g_->rect(x, cy + pic_h - 14, cw, 14, band);
            g_->text(sys.short_name, Font::Pixel, 30, x + cw / 2, cy + 38, Color::hex(0x0D0E1A, 200), Align::Center);
            g_->text(sys.name, Font::Semi, 15, x + cw / 2, cy + 88, Color::hex(0x0D0E1A, 200), Align::Center, cw - 20);
        }
        const int name_w = cw - 24, tw = g_->text_width(gm.title, Font::Semi, 17);
        if (focus && tw > name_w) {
            // Too long: wait, scroll to the end, wait, start over.
            int key = recent[i];
            if (key != marquee_key_) marquee_key_ = key, marquee_since_ = Clock::now();
            marquee_ = true;
            double t = std::chrono::duration<double>(Clock::now() - marquee_since_).count();
            const double wait = 1.5, speed = 32;
            double run = (tw - name_w) / speed, cycle = wait + run + wait;
            double p = std::fmod(t, cycle);
            int off = p < wait ? 0 : p < wait + run ? int((p - wait) * speed) : tw - name_w;
            SDL_Rect clip{x + 12, cy + pic_h + 2, name_w, 26};
            SDL_RenderSetClipRect(p_.renderer(), &clip);
            g_->text(gm.title, Font::Semi, 17, x + 12 - off, cy + pic_h + 6, theme::text);
            SDL_RenderSetClipRect(p_.renderer(), nullptr);
        } else {
            g_->text(gm.title, Font::Semi, 17, x + cw / 2, cy + pic_h + 6, theme::text, Align::Center, name_w);
        }
        long long played = activity_.seconds_for(gm.path);
        std::string when = Activity::when(activity_.last_for(gm.path), (long long)std::time(nullptr));
        std::string sub = !played ? sys.name
                          : when.empty() ? Activity::duration(played) + " played"
                                         : Activity::duration(played) + " \xC2\xB7 " + when;
        g_->text(sub, Font::Body, 13, x + cw / 2, cy + pic_h + 27, theme::text_faint, Align::Center, cw - 20);
    }

    // The tiles: two rows of three.
    const int th = 60, ty = 294, tgap = 14;
    for (int i = 0; i < kTileCount; ++i) {
        bool top_row = i < 3;
        int tw = (584 - 2 * tgap) / 3;
        int x = 28 + (i % 3) * (tw + tgap), y = top_row ? ty : ty + th + tgap;
        bool focus = home_area_ == 1 && home_tile_ == i;
        if (focus) g_->round_frame(x - 5, y - 5, tw + 10, th + 10, 16, 3, theme::accent);
        g_->round_rect(x, y, tw, th, 12, focus ? theme::panel_hi : theme::panel);

        // Little icons, drawn rather than loaded.
        draw_tile_icon(i, x + 16, y + 16, focus ? theme::accent : theme::text_dim);
        int tx = x + 58;
        int lw = g_->text(kTiles[i], Font::Semi, 21, tx, y + (th - g_->line_height(Font::Semi, 21)) / 2, theme::text);
        std::string right;
        if (i == kTileAll) right = std::to_string(lib_.visible_count());
        if (i == kTileSystems) {
            int n = 0;
            for (int s = 0; s < int(Library::systems().size()); ++s) n += lib_.count_for(s) > 0;
            right = std::to_string(n);
        }
        if (i == kTileFavorites && lib_.favorite_count() > 0) right = std::to_string(lib_.favorite_count());
        if (i == kTileApps && radio_->state() == Radio::State::Playing) right = "On";
        if (!right.empty() && tx + lw + 12 + g_->text_width(right, Font::Semi, 17) <= x + tw - 16)
            g_->text(right, Font::Semi, 17, x + tw - 16, y + (th - g_->line_height(Font::Semi, 17)) / 2,
                     theme::text_faint, Align::Right);
    }

    if (home_area_ == 0 && !lib_.recent().empty()) draw_help({{"A", "Play"}, {"Y", "Info"}, {"Start", "Search"}});
    else draw_help({{"A", "Select"}, {"Start", "Search"}});
    if (!art_status_shown())
        g_->text(pretty_version("v" SPARK_VERSION), Font::Body, 16, kScreenW - 24, kHelpY + 10, theme::text_faint, Align::Right);
}

void App::draw_systems() {
    const std::string& sv = settings_.systems_view;
    if (sv == "carousel") return draw_systems_carousel();
    if (sv == "shelf") return draw_systems_shelf();
    if (sv == "spotlight") return draw_systems_spotlight();
    if (sv == "stripes") return draw_systems_stripes();
    View& v = top();
    const auto& systems = Library::systems();
    draw_header("Pick a console", hidden_note(v.items.empty() ? "" : plural(lib_.count_for(v.items[v.sel]), "game", "games")));
    const int gap = 10, cw = (584 - gap * (kSysCols - 1)) / kSysCols, ch = 106, top = 76;
    for (int r = 0; r < kSysRows; ++r)
        for (int c = 0; c < kSysCols; ++c) {
            int i = (v.top + r) * kSysCols + c;
            if (i >= int(v.items.size())) break;
            const System& s = systems[v.items[i]];
            int x = 28 + c * (cw + gap), y = top + r * (ch + gap);
            bool sel = i == v.sel;
            g_->round_rect(x, y, cw, ch, 12, sel ? theme::panel_hi : theme::panel);
            g_->round_frame(x, y, cw, ch, 12, sel ? 3 : 1, sel ? theme::accent : theme::line);
            // The console's picture, or a plain icon.
            int pw = 0, ph = 0;
            const int ix = x + 10, iy = y + 8, iw = cw - 20, ih = 54;
            if (SDL_Texture* t = consoles_.get(p_.renderer(), s.id, &pw, &ph)) {
                double k = std::min(double(iw) / pw, double(ih) / ph);
                SDL_Rect dst{0, 0, int(pw * k), int(ph * k)};
                dst.x = ix + (iw - dst.w) / 2;
                dst.y = iy + (ih - dst.h) / 2;
                SDL_RenderCopy(p_.renderer(), t, nullptr, &dst);
            } else {
                for (int k = 0; k < 4; ++k)
                    g_->round_frame(x + cw / 2 - 19 + (k % 2) * 21, iy + 8 + (k / 2) * 21, 17, 17, 4, 2,
                                    theme::text_faint);
            }
            g_->text(s.name, Font::Semi, 15, x + 10, y + 66, sel ? theme::text : theme::text_dim, Align::Left, cw - 20);
            const ConsoleInfo* info = console_info(s.id);
            std::string meta = info ? info->maker_year : "";
            g_->text(meta, Font::Body, 12, x + 10, y + 86, theme::text_faint, Align::Left, cw - 20);
        }
    // Scroll hint when there are more rows than fit.
    int rows = (int(v.items.size()) + kSysCols - 1) / kSysCols;
    if (rows > kSysRows) {
        int track = kSysRows * (ch + gap) - gap;
        int h = std::max(24, track * kSysRows / rows);
        int y = top + (track - h) * v.top / std::max(1, rows - kSysRows);
        g_->round_rect(620, top, 4, track, 2, theme::line);
        g_->round_rect(620, y, 4, h, 2, theme::text_faint);
    }
    draw_help({{"A", "Open"}, {"B", "Back"}});
}

// ---- The log (spark/spark.log): a header, the network, and a status line now and then ----

static const char* screen_name(Screen s) {
    switch (s) {
        case Screen::Splash: return "splash";
        case Screen::Home: return "home";
        case Screen::Systems: return "systems";
        case Screen::Games: return "games";
        case Screen::Settings: return "settings";
        case Screen::PadSetup: return "controller setup";
        case Screen::Message: return "message";
        case Screen::Launching: return "starting a game";
        case Screen::InGame: return "in a game";
        case Screen::Returning: return "returning";
        case Screen::Activity: return "activity";
        case Screen::Hotkeys: return "hotkeys";
        case Screen::ArtFinder: return "box art finder";
        case Screen::GameInfo: return "game details";
        case Screen::Search: return "search";
        case Screen::Radio: return "radio";
        case Screen::Apps: return "apps";
        case Screen::HideSystems: return "hide-systems";
        case Screen::Cores: return "cores";
        case Screen::CoreBrowse: return "core-browse";
        case Screen::DiscPick: return "disc-pick";
    }
    return "?";
}

// Spark's memory in use, in MB (0 if unknown).
static int memory_mb() {
    FILE* f = std::fopen("/proc/self/statm", "r");
    if (!f) return 0;
    long pages = 0, rss = 0;
    int n = std::fscanf(f, "%ld %ld", &pages, &rss);
    std::fclose(f);
    return n == 2 ? int(rss * (sysconf(_SC_PAGESIZE) / 1024) / 1024) : 0;
}

static std::string sd_free_text(const std::string& root) {
    struct statvfs st{};
    if (statvfs(root.c_str(), &st) != 0) return "unknown";
    double free_gb = double(st.f_bavail) * st.f_frsize / 1e9, total_gb = double(st.f_blocks) * st.f_frsize / 1e9;
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.1f GB free of %.1f GB", free_gb, total_gb);
    return buf;
}

void App::log_header() {
    std::string ip = local_address();
    std::string web = !settings_.web ? "off" : web_ && web_->running() ? "on, port " + std::to_string(web_->port()) : "not running";
    std::string saver = settings_.screensaver_min > 0 ? std::to_string(settings_.screensaver_min) + " min" : "off";
    std::fprintf(stderr, "spark: ---- Spark %s ----\n", SPARK_VERSION);
    std::fprintf(stderr, "spark: address %s, upload page %s\n", ip.empty() ? "none (no network)" : ip.c_str(), web.c_str());
    std::fprintf(stderr, "spark: screen %dx%d; SD card %s\n", kScreenW, kScreenH, sd_free_text(p_.root).c_str());
    std::fprintf(stderr,
                 "spark: settings: theme %s, home %s, game lists %s, systems %s, box art %s (%s), screensaver %s (%s), "
                 "radio during games %s, discord %s, detailed log %s\n",
                 settings_.theme.c_str(), settings_.home_layout.c_str(), settings_.list_view.c_str(),
                 settings_.systems_view.c_str(), settings_.box_art ? "on" : "off",
                 settings_.art_composed ? "with cartridge" : "box only", saver.c_str(), settings_.saver_style.c_str(),
                 settings_.radio_in_games ? "on" : "off", settings_.discord ? "on" : "off",
                 settings_.detailed_log ? "on" : "off");
    net_logged_ip_ = ip;
    net_checked_ = status_logged_ = Clock::now();
}

// "1,234 of 2,803 (44%), about 12 min left"
std::string App::art_progress_text() {
    int done = 0, total = 0, left = -1;
    art_->progress(&done, &total, &left);
    if (total <= 0) return "getting started";
    std::string t = group_digits(done) + " of " + group_digits(total) + " (" + std::to_string(100 * done / total) + "%)";
    if (art_->paused()) return t + ", paused while a game runs";
    if (left < 0) return t;
    if (left < 90) return t + ", about a minute left";
    if (left < 3600) return t + ", about " + std::to_string((left + 30) / 60) + " min left";
    if (left < 36 * 3600) {
        int half = (left + 900) / 1800;  // half hours
        return t + ", about " + std::to_string(half / 2) + (half % 2 ? "\xC2\xBD" : "") + " h left";
    }
    return t + ", more than a day left";
}

// Sources: tell box art and details what they may use, then start again.
// A settings backup was put back on the upload page: read everything again.
void App::reload_after_restore() {
    lib_.load_recent(p_.spark_dir());
    lib_.load_favorites(p_.spark_dir());
    activity_.load(p_.spark_dir(), p_.root);
    settings_ = Settings();
    settings_.load(p_.spark_dir());
    apply_time_zone();
    g_->set_large_text(settings_.large_text);
    lib_.set_hidden(settings_.hidden_systems);
    lib_.set_core_choices(settings_.cores);
    theme::load_custom(p_.spark_dir());
    theme::apply(settings_.theme);
    pad_maps_ = load_pad_maps(p_.spark_dir());
    p_.set_pad_maps(pad_maps_);
    hotkeys_.load(p_.spark_dir());
    sync_hotkeys();
    radio_->reload();
    radio_->set_volume(settings_.radio_volume);
    art_->set_composed(settings_.art_composed);
    updater_->set_test_builds(settings_.test_builds);
    saver_games_.clear();
    apply_sources();
    publish_prefs();
    push_live();
    // Back to Home, so no screen shows a list made before the restore.
    if (!stack_.empty() && stack_.front().screen == Screen::Home)
        while (stack_.size() > 1) stack_.pop_back();
    show_message("Your settings are back",
                 "Spark put back the settings, favorites, play history and controller setup from your backup.");
    dirty_ = true;
}

// The clock's time zone: TZ for this process (Spark only, not the MiSTer).
void App::apply_time_zone() {
    std::lock_guard<std::mutex> env(env_lock());  // background downloads start curl with this environment
    static const std::string original = std::getenv("TZ") ? std::getenv("TZ") : "";
    static const bool had = std::getenv("TZ") != nullptr;
    if (!settings_.time_zone.empty()) setenv("TZ", settings_.time_zone.c_str(), 1);
    else if (had) setenv("TZ", original.c_str(), 1);
    else unsetenv("TZ");
    tzset();
    dirty_ = true;
}

void App::apply_sources() {
    meta_->set_sources(settings_.meta_libretro, settings_.meta_gamelist);
    art_->set_sources(settings_.art_libretro, settings_.art_ss);
    info_lines_game_ = -1;
    art_src_text_.clear();
    count_details();
    if (settings_.box_art) start_art_downloads();
}

// For the Sources group's line: "ScreenScraper only", "All on", or "5 of 7 on".
std::string App::sources_summary() const {
    bool tg = settings_.tgdb && tgdb_->has_key();
    if (!settings_.art_libretro && settings_.art_ss) return "ScreenScraper for box art";
    int on = settings_.art_libretro + settings_.art_ss + settings_.art_guess + settings_.meta_libretro + tg + settings_.wiki +
             settings_.meta_gamelist;
    return on == 7 ? "All on" : std::to_string(on) + " of 7 on";
}

// "From libretro 1,912 · ScreenScraper 600 · you 12", counted at most every 10 seconds.
std::string App::art_sources_text() {
    double t_now = since(started_);
    if (t_now - art_src_at_ < 10.0 && !art_src_text_.empty()) return art_src_text_;
    art_src_at_ = t_now;
    std::map<std::string, int> n;
    art_have_ = art_total_ = 0;
    for (const Game& g : lib_.games()) {
        if (lib_.hidden(g.system)) continue;
        ++art_total_;
        std::string s = art_->source_of(g);
        if (s.empty()) continue;
        ++art_have_;
        if (s == "your pick" || s == "your picture") s = "you";
        ++n[s];
    }
    std::string t;
    for (const char* k : {"libretro", "ScreenScraper", "best guess", "you"})
        if (n[k]) t += (t.empty() ? "Where your box art came from: " : ", ") + std::string(k) + " " + group_digits(n[k]);
    art_src_text_ = t.empty() ? "From the libretro collection. In a game list, Select picks another." : t + ".";
    return art_src_text_;
}

void App::log_tick() {
    auto now = Clock::now();
    g_log_keys = settings_.detailed_log || top().screen == Screen::PadSetup;
    if (now - net_checked_ >= std::chrono::seconds(5)) {  // the network coming and going
        net_checked_ = now;
        std::string ip = local_address();
        if (ip != net_logged_ip_) {
            if (ip.empty()) std::fprintf(stderr, "spark: network: disconnected (was %s)\n", net_logged_ip_.c_str());
            else if (net_logged_ip_.empty()) std::fprintf(stderr, "spark: network: connected, address %s\n", ip.c_str());
            else std::fprintf(stderr, "spark: network: address changed from %s to %s\n", net_logged_ip_.c_str(), ip.c_str());
            net_logged_ip_ = ip;
        }
    }
    if (now - status_logged_ >= status_every_) {  // what Spark is doing, every 10 minutes
        status_logged_ = now;
        std::string radio = "off";
        Radio::State rs = radio_->state();
        if (rs == Radio::State::Playing || rs == Radio::State::Connecting) {
            radio = rs == Radio::State::Playing ? "playing" : "connecting";
            for (const auto& s : radio_->stations())
                if (s.url == radio_->playing_url()) radio += " " + s.name;
        } else if (rs == Radio::State::Error) {
            radio = "error";
        }
        std::string saver = !saver_on_ ? "off" : saver_dark_ ? "black" : "on";
        long up = long(std::chrono::duration_cast<std::chrono::minutes>(now - started_).count());
        std::fprintf(stderr, "spark: status: %s, screensaver %s, radio %s, memory %d MB, %d games, running %ld h %02ld min\n",
                     screen_name(top().screen), saver.c_str(), radio.c_str(), memory_mb(), int(lib_.games().size()),
                     up / 60, up % 60);
    }
}

// ---- Systems layouts: Carousel, Shelf, Spotlight, Stripes ----

static Color sys_color(const System& s) { return Color::hex(s.color); }
static const Color kOnColour = Color::hex(0x0D0E1A);  // text drawn on a system's colour

const App::SysStats& App::sys_stats(int system) {
    int favs = lib_.favorite_count();
    if (sys_stats_rev_ != activity_.revision() || sys_stats_lib_ != lib_.games().data() || sys_stats_favs_ != favs) {
        sys_stats_.clear();
        sys_stats_rev_ = activity_.revision();
        sys_stats_lib_ = lib_.games().data();
        sys_stats_favs_ = favs;
        const auto& systems = Library::systems();
        std::map<std::string, int> by_id;
        for (int i = 0; i < int(systems.size()); ++i) by_id[systems[i].id] = i;
        for (const Session& s : activity_.sessions()) {
            auto it = by_id.find(s.system);
            if (it != by_id.end()) sys_stats_[it->second].seconds += s.seconds;
        }
        for (int g : lib_.favorites()) ++sys_stats_[lib_.games()[g].system].favorites;
        if (!lib_.scanning()) {
            // Games played lately on each system: Spark's recent list first, then older play sessions.
            auto add = [&](int g) {
                auto& r = sys_stats_[lib_.games()[g].system].recent;
                if (r.size() < 5 && std::find(r.begin(), r.end(), g) == r.end()) r.push_back(g);
            };
            for (int g : lib_.recent()) add(g);
            std::map<std::string, int> by_path;
            const auto& games = lib_.games();
            for (int g = 0; g < int(games.size()); ++g) by_path[activity_.rel(games[g].path)] = g;
            const auto& ss = activity_.sessions();
            for (auto it = ss.rbegin(); it != ss.rend(); ++it) {
                auto f = by_path.find(it->path);
                if (f != by_path.end()) add(f->second);
            }
        }
    }
    return sys_stats_[system];
}

// Moves sys_pos_ smoothly towards the selection; returns it.
double App::sys_slide(int n, bool wrap) {
    double target = top().sel, now = since(started_);
    double dt = std::min(0.1, std::max(0.0, now - sys_anim_t_));
    sys_anim_t_ = now;
    if (wrap && n > 1) {  // the short way round
        while (target - sys_pos_ > n / 2.0) sys_pos_ += n;
        while (sys_pos_ - target > n / 2.0) sys_pos_ -= n;
    }
    if (std::fabs(target - sys_pos_) > (wrap ? n : 1.5)) sys_pos_ = target;  // a big jump: no slide
    sys_pos_ += (target - sys_pos_) * std::min(1.0, dt * 14);
    if (std::fabs(target - sys_pos_) < 0.003) sys_pos_ = target;
    else dirty_ = true;  // keep moving
    return sys_pos_;
}

bool App::draw_console(const std::string& id, int cx, int cy, int max_w, int max_h, uint8_t alpha) {
    int pw = 0, ph = 0;
    SDL_Texture* t = consoles_.get(p_.renderer(), id, &pw, &ph);
    if (!t || pw <= 0 || ph <= 0) return false;
    double k = std::min(double(max_w) / pw, double(max_h) / ph);
    SDL_Rect dst{0, 0, int(pw * k), int(ph * k)};
    dst.x = cx - dst.w / 2;
    dst.y = cy - dst.h / 2;
    SDL_SetTextureAlphaMod(t, alpha);
    SDL_RenderCopy(p_.renderer(), t, nullptr, &dst);
    SDL_SetTextureAlphaMod(t, 255);
    return true;
}

static std::string played_text(long long secs) {
    return secs > 0 ? Activity::duration(secs) + " played" : "not played yet";
}

void App::draw_systems_carousel() {
    View& v = top();
    const auto& systems = Library::systems();
    const int n = int(v.items.size());
    draw_header("Pick a console", hidden_note(plural(n, "system", "systems")));
    if (n == 0) return;
    double pos = sys_slide(n, true);
    const System& s = systems[v.items[v.sel]];
    g_->glow(320, 168, 300, 150, sys_color(s).with_alpha(110));
    // The neighbours first, then the one in the middle on top.
    for (int pass = 0; pass < 2; ++pass)
        for (int k = -3; k <= 3; ++k) {
            int i = ((int(std::lround(pos)) + k) % n + n) % n;
            double off = std::lround(pos) + k - pos;
            if (n < 3 && std::fabs(off) > 0.5 && k != 0) continue;
            double a = std::min(1.0, std::fabs(off));
            if ((a < 0.5) != (pass == 1) || std::fabs(off) > 1.6) continue;
            int h = int(118 - 58 * a), w = int(280 - 150 * a);
            draw_console(systems[v.items[i]].id, 320 + int(off * 250), 166, w, h, uint8_t(255 - 140 * a));
        }
    const SysStats& st = sys_stats(v.items[v.sel]);
    g_->text(s.name, Font::Heavy, 26, 320, 226, theme::text, Align::Center, 560);
    g_->text(plural(lib_.count_for(v.items[v.sel]), "game", "games") + "  \xC2\xB7  " + played_text(st.seconds), Font::Semi,
             14, 320, 262, theme::text_dim, Align::Center);
    if (n <= 24)
        for (int i = 0; i < n; ++i) {
            int x = 320 + (i * 2 - (n - 1)) * 7;
            g_->round_rect(x - 3, 292, 6, 6, 3, i == v.sel ? theme::accent : theme::line);
        }
    if (st.recent.empty()) {
        g_->text("Nothing played on this system yet.", Font::Body, 14, 320, 360, theme::text_faint, Align::Center);
    } else {
        g_->text("RECENTLY PLAYED", Font::Semi, 11, 40, 312, theme::text_faint);
        for (int k = 0; k < int(st.recent.size()); ++k) {
            const Game& gm = lib_.games()[st.recent[k]];
            if (!art_->get(p_.renderer(), gm)) dirty_ = true;
            draw_art(gm, 40 + k * 116, 330, 100, 100);
        }
    }
    if (st.recent.empty()) draw_help({{"A", "Open"}, {"B", "Back"}});
    else draw_help({{"A", "Open"}, {"Y", "Play last game"}, {"B", "Back"}});
}

void App::draw_systems_shelf() {
    View& v = top();
    const auto& systems = Library::systems();
    const int n = int(v.items.size());
    draw_header("Pick a console", hidden_note(n ? plural(lib_.count_for(v.items[v.sel]), "game", "games") : ""));
    const int gap = 12, cw = (592 - gap * (kSysCols - 1)) / kSysCols, ch = 110, top = 70, band = 30;
    for (int r = 0; r < kSysRows; ++r)
        for (int c = 0; c < kSysCols; ++c) {
            int i = (v.top + r) * kSysCols + c;
            if (i >= n) break;
            const System& s = systems[v.items[i]];
            bool sel = i == v.sel;
            int x = 24 + c * (cw + gap), y = top + r * (ch + gap) - (sel ? 3 : 0);
            Color col = sys_color(s);
            g_->round_rect(x, y, cw, ch, 12, col);
            g_->round_rect(x, y, cw, ch - band, 12, sel ? theme::panel_hi : theme::panel);
            g_->rect(x, y + ch - band - 12, cw, 12, sel ? theme::panel_hi : theme::panel);
            draw_console(s.id, x + cw / 2, y + (ch - band) / 2 + 2, cw - 24, ch - band - 18, sel ? 255 : 215);
            std::string count = std::to_string(lib_.count_for(v.items[i]));
            int cwid = g_->text_width(count, Font::Semi, 12);
            int nmw = cw - 26 - cwid;
            std::string nm = g_->text_width(s.name, Font::Heavy, 13) <= nmw ? s.name : s.short_name;
            int ty = y + ch - band + (band - g_->line_height(Font::Heavy, 13)) / 2;
            g_->text(nm, Font::Heavy, 13, x + 10, ty, kOnColour, Align::Left, nmw);
            g_->text(count, Font::Semi, 12, x + cw - 10, ty + 1, kOnColour, Align::Right);
            if (sel) g_->round_frame(x - 3, y - 3, cw + 6, ch + 6, 14, 3, theme::accent);
        }
    int rows = (n + kSysCols - 1) / kSysCols;
    if (rows > kSysRows) {
        int track = kSysRows * (ch + gap) - gap;
        int h = std::max(24, track * kSysRows / rows);
        int y = top + (track - h) * v.top / std::max(1, rows - kSysRows);
        g_->round_rect(624, top, 4, track, 2, theme::line);
        g_->round_rect(624, y, 4, h, 2, theme::text_faint);
    }
    draw_help({{"A", "Open"}, {"B", "Back"}});
}

void App::draw_systems_spotlight() {
    View& v = top();
    const auto& systems = Library::systems();
    const int n = int(v.items.size());
    draw_header("Pick a console", hidden_note(plural(n, "system", "systems")));
    if (n == 0) return;
    const int rows = 11, rh = 32, ly = 66;
    for (int r = 0; r < rows && v.top + r < n; ++r) {
        int i = v.top + r;
        const System& s = systems[v.items[i]];
        int y = ly + r * rh;
        bool sel = i == v.sel;
        if (sel) {
            g_->round_rect(18, y, 244, rh - 2, 9, theme::panel_hi);
            g_->round_frame(18, y, 244, rh - 2, 9, 2, theme::accent);
        }
        g_->round_rect(30, y + 10, 10, 10, 3, sys_color(s));
        int ty = y + (rh - 2 - g_->line_height(Font::Semi, 15)) / 2;
        g_->text(s.name, Font::Semi, 15, 50, ty, sel ? theme::text : theme::text_dim, Align::Left, 160);
        g_->text(std::to_string(lib_.count_for(v.items[i])), Font::Semi, 13, 250, ty + 1, theme::text_faint, Align::Right);
    }
    // The highlighted system, large.
    const System& s = systems[v.items[v.sel]];
    const SysStats& st = sys_stats(v.items[v.sel]);
    const int px = 280, pw = 342, cx = px + pw / 2;
    g_->round_rect(px, 66, pw, 366, 16, theme::panel);
    g_->glow(cx, 140, 170, 90, sys_color(s).with_alpha(90));
    draw_console(s.id, cx, 140, 280, 96);
    g_->text(s.name, Font::Heavy, 22, cx, 196, theme::text, Align::Center, pw - 24);
    const ConsoleInfo* info = console_info(s.id);
    if (info) g_->text(info->maker_year, Font::Semi, 13, cx, 226, theme::text_dim, Align::Center);
    struct Box { std::string v, k; };
    std::string played = st.seconds > 0 ? Activity::duration(st.seconds) : "0";
    Box boxes[3] = {{group_digits(lib_.count_for(v.items[v.sel])), "games"}, {played, "played"},
                    {std::to_string(st.favorites), "favorites"}};
    for (int k = 0; k < 3; ++k) {
        int bx = px + 18 + k * 104;
        g_->round_rect(bx, 252, 96, 50, 10, theme::panel_hi);
        g_->text(boxes[k].v, Font::Heavy, 18, bx + 48, 258, k == 0 ? theme::accent : theme::text, Align::Center, 88);
        g_->text(boxes[k].k, Font::Semi, 11, bx + 48, 283, theme::text_dim, Align::Center);
    }
    g_->text("LAST PLAYED", Font::Semi, 11, px + 18, 316, theme::text_faint);
    if (st.recent.empty()) {
        g_->text("Nothing played on this system yet.", Font::Body, 14, px + 18, 340, theme::text_dim);
    } else {
        const Game& gm = lib_.games()[st.recent[0]];
        if (!art_->get(p_.renderer(), gm)) dirty_ = true;
        draw_art(gm, px + 18, 334, 74, 86);
        g_->text(gm.title, Font::Heavy, 16, px + 104, 350, theme::text, Align::Left, pw - 120);
        std::string sub = Activity::when(activity_.last_for(gm.path), (long long)std::time(nullptr));
        long long secs = activity_.seconds_for(gm.path);
        if (secs > 0) sub += (sub.empty() ? "" : "  \xC2\xB7  ") + Activity::duration(secs) + " played";
        g_->text(sub, Font::Body, 13, px + 104, 374, theme::text_dim, Align::Left, pw - 120);
    }
    if (n > rows) {
        int track = rows * rh - 2;
        int h = std::max(24, track * rows / n);
        int y = ly + (track - h) * v.top / std::max(1, n - rows);
        g_->round_rect(266, ly, 3, track, 2, theme::line);
        g_->round_rect(266, y, 3, h, 2, theme::text_faint);
    }
    if (st.recent.empty()) draw_help({{"A", "Open"}, {"B", "Back"}});
    else draw_help({{"A", "Open"}, {"Y", "Play last game"}, {"B", "Back"}});
}

void App::draw_systems_stripes() {
    View& v = top();
    const auto& systems = Library::systems();
    const int n = int(v.items.size());
    draw_header("Pick a console", hidden_note(plural(n, "system", "systems")));
    if (n == 0) return;
    const int x0 = 24, total = 592, gap = 4, y0 = 66, h = 366;
    int thin = n > 1 ? std::max(14, std::min(40, (total - 300 - (n - 1) * gap) / (n - 1))) : 0;
    int wide = total - (n - 1) * (thin + gap);
    double pos = sys_slide(n, false);
    double x = x0;
    for (int i = 0; i < n; ++i) {
        double open = std::max(0.0, 1.0 - std::fabs(i - pos));
        int w = int(std::lround(thin + (wide - thin) * open));
        if (i == n - 1) w = x0 + total - int(std::lround(x));  // no gap at the end
        const System& s = systems[v.items[i]];
        Color col = sys_color(s);
        int ix = int(std::lround(x));
        if (w < 70) {
            g_->round_rect(ix, y0, w, h, std::min(10, w / 2), col);
            int lh = g_->line_height(Font::Heavy, 13);
            if (w >= lh) g_->text_up(s.name, Font::Heavy, 13, ix + (w - lh) / 2, y0 + h - 12, kOnColour, h - 24);
        } else {
            SDL_Rect clip{ix, y0, w, h};
            SDL_RenderSetClipRect(p_.renderer(), &clip);
            g_->round_rect(ix, y0, w, h, 10, theme::panel);
            g_->round_frame(ix, y0, w, h, 10, 3, col);
            g_->rect(ix, y0, w, 8, col);
            int cw = wide, cx = ix + w / 2;  // laid out at full width, centred: the edges are cut while it opens
            g_->glow(cx, 160, 150, 90, col.with_alpha(uint8_t(80 * open)));
            draw_console(s.id, cx, 160, cw - 70, 104);
            g_->text(s.name, Font::Heavy, 22, cx, 220, theme::text, Align::Center, cw - 30);
            const SysStats& st = sys_stats(v.items[i]);
            g_->text(plural(lib_.count_for(v.items[i]), "game", "games") + "  \xC2\xB7  " + played_text(st.seconds),
                     Font::Semi, 13, cx, 252, theme::text_dim, Align::Center, cw - 30);
            int k = int(std::min<size_t>(3, st.recent.size()));
            for (int j = 0; j < k; ++j) {
                const Game& gm = lib_.games()[st.recent[j]];
                if (!art_->get(p_.renderer(), gm)) dirty_ = true;
                draw_art(gm, cx - k * 44 + j * 88 + 6, 286, 76, 120);
            }
            if (k == 0) g_->text("Nothing played yet.", Font::Body, 14, cx, 320, theme::text_faint, Align::Center);
            SDL_RenderSetClipRect(p_.renderer(), nullptr);
        }
        x += w + gap;
    }
    const SysStats& st = sys_stats(v.items[v.sel]);
    if (st.recent.empty()) draw_help({{"A", "Open"}, {"B", "Back"}});
    else draw_help({{"A", "Open"}, {"Y", "Play last game"}, {"B", "Back"}});
}

void App::draw_list_covers() {
    View& v = top();
    const auto& systems = Library::systems();
    const int n = int(v.items.size());
    std::string title = !v.title.empty()               ? v.title
                        : v.system == kFavoritesList ? "Favorites"
                        : v.system < 0               ? "All games"
                                                     : systems[v.system].name;
    draw_header(title, plural(n, "game", "games"));
    if (n == 0) return;
    if (v.sel >= n) v.sel = n - 1;
    int max_top = std::max(0, (n - 1) / kCoverCols - kCoverRows + 1);
    {   // keep the selected cover in view (other code sets top in list rows)
        int row = v.sel / kCoverCols;
        if (row < v.top) v.top = row;
        if (row >= v.top + kCoverRows) v.top = row - kCoverRows + 1;
        v.top = std::max(0, std::min(v.top, max_top));
    }

    const int cw = 108, ch = 144, gap = 10, x0 = 30, y0 = 64, rowh = ch + 12;
    // The next row loads too, then the shown ones; the selected cover last
    // (the newest request is decoded first).
    for (int i = (v.top + kCoverRows) * kCoverCols; i < std::min(n, (v.top + kCoverRows + 1) * kCoverCols); ++i)
        art_->get(p_.renderer(), lib_.games()[v.items[i]]);
    for (int r = 0; r < kCoverRows; ++r)
        for (int c = 0; c < kCoverCols; ++c) {
            int i = (v.top + r) * kCoverCols + c;
            if (i >= n || i == v.sel) continue;
            art_->get(p_.renderer(), lib_.games()[v.items[i]]);
        }
    art_->get(p_.renderer(), lib_.games()[v.items[v.sel]]);

    for (int r = 0; r < kCoverRows; ++r)
        for (int c = 0; c < kCoverCols; ++c) {
            int i = (v.top + r) * kCoverCols + c;
            if (i >= n) break;
            const Game& gm = lib_.games()[v.items[i]];
            const System& s = systems[gm.system];
            int x = x0 + c * (cw + gap), y = y0 + r * rowh;
            bool focus = i == v.sel;
            if (focus) g_->round_frame(x - 5, y - 5, cw + 10, ch + 10, 13, 3, theme::accent);
            g_->round_rect(x, y, cw, ch, 10, focus ? theme::panel_hi : theme::panel);
            if (art_->get(p_.renderer(), gm)) {
                draw_art(gm, x + 5, y + 5, cw - 10, ch - 10, true);
            } else {
                g_->round_rect(x + 6, y + 6, cw - 12, ch - 12, 8, Color::hex(s.color));
                g_->text(s.short_name, Font::Pixel, 14, x + cw / 2, y + 18, Color::hex(0x0D0E1A, 200), Align::Center);
                g_->text(gm.title, Font::Semi, 13, x + cw / 2, y + ch / 2 - 8, Color::hex(0x0D0E1A, 230),
                         Align::Center, cw - 18);
            }
            if (lib_.is_favorite(gm)) {
                g_->round_rect(x + cw - 26, y + 6, 20, 20, 10, theme::bg);
                g_->spark_icon(x + cw - 16, y + 16, 14, theme::accent);
            }
        }

    // Scroll position, on the right.
    int rows = (n + kCoverCols - 1) / kCoverCols;
    if (rows > kCoverRows) {
        const int track = kCoverRows * rowh - 14;
        int h = std::max(24, track * kCoverRows / rows);
        int y = y0 + (track - h) * v.top / std::max(1, max_top);
        g_->round_rect(626, y0, 4, track, 2, theme::line);
        g_->round_rect(626, y, 4, h, 2, theme::text_faint);
    }

    // The selected game, in a strip under the covers.
    {
        const Game& gm = lib_.games()[v.items[v.sel]];
        const System& s = systems[gm.system];
        const int sy = y0 + kCoverRows * rowh + 2;
        g_->text(gm.title, Font::Heavy, 19, x0, sy, theme::text, Align::Left, 580);
        std::string sub = s.name;
        std::string facts = details(s.id, gm.path).summary();
        if (!facts.empty()) sub += " \xC2\xB7 " + facts;
        long long played = activity_.seconds_for(gm.path);
        if (played) sub += " \xC2\xB7 " + Activity::duration(played) + " played";
        g_->text(sub, Font::Body, 14, x0, sy + 26, theme::text_dim, Align::Left, 580);
    }

    if (Clock::now() < letter_flash_until_) {
        const int bx = kScreenW / 2 - 50, by = 150;
        g_->round_rect(bx, by, 100, 100, 22, theme::panel_hi);
        g_->round_frame(bx, by, 100, 100, 22, 2, theme::accent);
        g_->text(std::string(1, letter_flash_), Font::Heavy, 56,
                 bx + 50, by + (100 - g_->line_height(Font::Heavy, 56)) / 2, theme::accent, Align::Center);
    }

    bool fav = lib_.is_favorite(lib_.games()[v.items[v.sel]]);
    if (n > kCoverCols * kCoverRows * 2)
        draw_help({{"A", "Play"}, {"X", fav ? "Unfavorite" : "Favorite"}, {"Y", "Info"}, {"L2/R2", "Letter"}});
    else
        draw_help({{"A", "Play"}, {"X", fav ? "Unfavorite" : "Favorite"}, {"Y", "Info"}, {"Select", "Box art"}});
}

void App::draw_list() {
    View& v = top();
    if (v.screen == Screen::Systems && settings_.systems_view != "list") return draw_systems();
    if (v.screen == Screen::Games && settings_.list_view == "covers" && settings_.box_art) return draw_list_covers();
    const auto& systems = Library::systems();
    bool sys_list = v.screen == Screen::Systems;
    std::string title = !v.title.empty()               ? v.title
                        : sys_list                       ? "Systems"
                        : v.system == kFavoritesList ? "Favorites"
                        : v.system < 0               ? "All games"
                                                     : systems[v.system].name;
    draw_header(title, sys_list ? plural(int(v.items.size()), "system", "systems")
                                : plural(int(v.items.size()), "game", "games"));

    // With box art on, game lists get a picture of the selected game on the right.
    const bool preview = !sys_list && settings_.box_art && !v.items.empty();
    const bool wide = preview && settings_.art_composed;
    const int row_w = !preview ? 590 : wide ? 344 : 404;
    const int bar_x = !preview ? 626 : wide ? 372 : 432;
    if (preview) {
        const Game& gm = lib_.games()[v.items[v.sel]];
        const System& s = systems[gm.system];
        const int px = wide ? 386 : 446, pw = wide ? 234 : 174, py = kListTop, max_h = kListRows * kRowH - 4;
        // Neighbours load too, so scrolling shows them at once (newest
        // request is decoded first, so ask for the selected game last).
        for (int d : {2, -1, 1})
            if (v.sel + d >= 0 && v.sel + d < int(v.items.size())) art_->get(p_.renderer(), lib_.games()[v.items[v.sel + d]]);
        long long played = activity_.seconds_for(gm.path);
        const std::string facts = details(s.id, gm.path).summary();
        const int text_h = 34 + (played ? 18 : 0) + (facts.empty() ? 0 : 20);
        // The panel hugs the picture: no empty band above or below it.
        const ArtImage* art = art_->get(p_.renderer(), gm);
        int aw = wide ? pw - 20 : 100, ah = wide ? (pw - 20) * 3 / 4 : 130;
        if (art) {
            double sc = std::min(double(pw - 20) / art->w, double(max_h - 20 - text_h) / art->h);
            aw = std::max(1, int(art->w * sc));
            ah = std::max(1, int(art->h * sc));
        }
        const int ph = 10 + ah + 10 + text_h;
        g_->round_rect(px, py, pw, ph, 14, theme::panel);
        if (art) {
            draw_art(gm, px + (pw - aw) / 2, py + 10, aw, ah);
        } else {
            g_->round_rect(px + (pw - aw) / 2, py + 10, aw, ah, 10, Color::hex(s.color));
            g_->text(s.short_name, Font::Pixel, 26, px + pw / 2, py + 10 + ah / 2 - 14, Color::hex(0x0D0E1A, 200),
                     Align::Center);
        }
        int ty = py + 10 + ah + 10;
        g_->text(s.name, Font::Semi, 15, px + pw / 2, ty, theme::text_dim, Align::Center, pw - 16);
        if (!facts.empty()) {
            ty += 20;
            g_->text(facts, Font::Body, 14, px + pw / 2, ty, theme::text, Align::Center, pw - 16);
        }
        if (played)
            g_->text(Activity::duration(played) + " played", Font::Body, 14, px + pw / 2, ty + 20, theme::text_faint,
                     Align::Center, pw - 16);
    }

    for (int row = 0; row < kListRows && v.top + row < int(v.items.size()); ++row) {
        int i = v.top + row;
        int y = kListTop + row * kRowH;
        bool sel = i == v.sel;
        if (sel) {
            g_->round_rect(20, y, row_w, kRowH - 4, 10, theme::panel_hi);
            g_->round_rect(20, y + 8, 4, kRowH - 20, 2, theme::accent);
        }
        int ty = y + (kRowH - 4 - g_->line_height(Font::Semi, 19)) / 2;
        if (sys_list) {
            const System& s = systems[v.items[i]];
            g_->round_rect(36, y + 11, 16, 16, 4, Color::hex(s.color));
            g_->text(s.name, Font::Semi, 19, 64, ty, sel ? theme::text : theme::text_dim);
            g_->text(std::to_string(lib_.count_for(v.items[i])), Font::Semi, 17, 596,
                     y + (kRowH - 4 - g_->line_height(Font::Semi, 17)) / 2, theme::text_faint, Align::Right);
        } else {
            const Game& gm = lib_.games()[v.items[i]];
            int right_edge = 20 + row_w - 14;
            if (v.system < 0) {
                // All games: a system badge on the right.
                const System& s = systems[gm.system];
                int bw = g_->text_width(s.short_name, Font::Heavy, 14) + 16;
                g_->round_rect(right_edge - bw, y + 9, bw, 20, 6, Color::hex(s.color));
                g_->text(s.short_name, Font::Heavy, 14, right_edge - bw / 2,
                         y + 9 + (20 - g_->line_height(Font::Heavy, 14)) / 2, theme::bg, Align::Center);
                right_edge -= bw + 12;
            }
            // Favorites get a small spark after the title (not in the Favorites list itself).
            bool star = v.system != kFavoritesList && lib_.is_favorite(gm);
            int title_max = right_edge - 38 - (star ? 26 : 0);
            int w = g_->text(gm.title, Font::Semi, 19, 38, ty, sel ? theme::text : theme::text_dim, Align::Left,
                             title_max);
            int x = 38 + w;
            if (star) {
                g_->spark_icon(x + 13, y + (kRowH - 4) / 2, 16, theme::accent);
                x += 26;
            } else {
                x += 10;
            }
            if (!gm.tags.empty() && x < right_edge - 40)
                g_->text(gm.tags, Font::Body, 16, x, ty + 2, theme::text_faint, Align::Left, right_edge - x);
        }
    }

    // Scroll bar: in a long game list, the letters A-Z, the current one lit.
    int n = int(v.items.size());
    if (!sys_list && n > kListRows * 2) {
        bool has[27] = {};
        for (int i : v.items) {
            char c = letter_of(lib_.games()[i].title);
            has[c == '#' ? 0 : c - 'A' + 1] = true;
        }
        char cur = letter_of(lib_.games()[v.items[v.sel]].title);
        const int track = kListRows * kRowH - 4;
        for (int k = 0; k < 27; ++k) {
            char c = k == 0 ? '#' : char('A' + k - 1);
            int y = kListTop + k * track / 27;
            Color col = c == cur ? theme::accent : has[k] ? theme::text_faint : theme::line;
            g_->text(std::string(1, c), c == cur ? Font::Heavy : Font::Semi, 10, bar_x + 2, y, col, Align::Center);
        }
    } else if (n > kListRows) {
        int track = kListRows * kRowH - 4;
        int h = std::max(24, track * kListRows / n);
        int y = kListTop + (track - h) * v.top / std::max(1, n - kListRows);
        g_->round_rect(bar_x, kListTop, 4, track, 2, theme::line);
        g_->round_rect(bar_x, y, 4, h, 2, theme::text_faint);
    }

    // L2/R2 just jumped: the letter, big, for a moment.
    if (!sys_list && Clock::now() < letter_flash_until_) {
        const int bx = (20 + row_w) / 2 - 50, by = kListTop + 100;
        g_->round_rect(bx, by, 100, 100, 22, theme::panel_hi);
        g_->round_frame(bx, by, 100, 100, 22, 2, theme::accent);
        g_->text(std::string(1, letter_flash_), Font::Heavy, 56,
                 bx + 50, by + (100 - g_->line_height(Font::Heavy, 56)) / 2, theme::accent, Align::Center);
    }

    if (sys_list) draw_help({{"A", "Open"}, {"B", "Back"}});
    else {
        bool fav = !v.items.empty() && lib_.is_favorite(lib_.games()[v.items[v.sel]]);
        if (settings_.box_art)
        {
            if (n > kListRows * 2 && v.screen == Screen::Games)
                draw_help({{"A", "Play"}, {"X", fav ? "Unfavorite" : "Favorite"}, {"Y", "Info"}, {"L2/R2", "Letter"}});
            else
                draw_help({{"A", "Play"}, {"X", fav ? "Unfavorite" : "Favorite"}, {"Y", "Info"}, {"Select", "Box art"}});
        }
        else
            draw_help({{"A", "Play"}, {"X", fav ? "Unfavorite" : "Favorite"}, {"Y", "Info"}, {"L1/R1", "Page"}});
    }
}

// ---- Search -------------------------------------------------------------------

namespace {
// The keyboard: 4 rows of 10. '<' deletes, ' ' is the space bar.
const char* const kSearchRows[4] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL<", "ZXCVBNM-' "};
std::string lower_ascii(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

void App::open_search() {
    if (lib_.games().empty()) return;
    View v(Screen::Search);
    push(v);
    std::fprintf(stderr, "spark: search\n");
    update_search();
}

void App::update_search() {
    search_hits_.clear();
    std::vector<std::string> words;
    std::string w;
    for (char c : lower_ascii(search_q_) + " ") {
        if (c == ' ') {
            if (!w.empty()) words.push_back(w);
            w.clear();
        } else {
            w += c;
        }
    }
    if (words.empty()) return;
    std::vector<int> starts, rest;
    for (int i : lib_.all_sorted()) {
        std::string t = lower_ascii(lib_.games()[i].title);
        bool all = true;
        for (auto& x : words) all = all && t.find(x) != std::string::npos;
        if (!all) continue;
        (t.rfind(words[0], 0) == 0 ? starts : rest).push_back(i);
    }
    search_hits_ = starts;
    search_hits_.insert(search_hits_.end(), rest.begin(), rest.end());
}

void App::handle_search(Button b) {
    int r = search_key_ / 10, c = search_key_ % 10;
    auto type = [&](char k) {
        if (k == '<') {
            if (!search_q_.empty()) search_q_.pop_back();
        } else if (search_q_.size() < 40) {
            search_q_ += char(std::tolower(static_cast<unsigned char>(k)));
        }
        update_search();
    };
    auto results = [&]() {
        if (search_hits_.empty()) return;
        View v{Screen::Games};
        v.system = -1;
        v.items = search_hits_;
        v.title = "\xE2\x80\x9C" + search_q_ + "\xE2\x80\x9D";  // “metr”
        push(v);
    };
    switch (b) {
        case Button::Left: c = (c + 9) % 10; break;
        case Button::Right: c = (c + 1) % 10; break;
        case Button::Up: r = std::max(0, r - 1); break;
        case Button::Down:
            if (r == 3) return results();
            ++r;
            break;
        case Button::A: type(kSearchRows[r][c]); return;
        case Button::X: type(' '); return;
        case Button::B:
            if (search_q_.empty()) pop();
            else type('<');
            return;
        case Button::Start: return results();
        case Button::Y: pop(); return;
        default: return;
    }
    search_key_ = r * 10 + c;
}

// ---- Screensaver ----------------------------------------------------------------

std::string App::saver_style_now() const {
    if (settings_.saver_style != "mix") return settings_.saver_style;
    static const char* order[] = {"slideshow", "wall", "clock"};
    long mins = long(std::chrono::duration_cast<std::chrono::minutes>(Clock::now() - saver_since_).count());
    return order[(mins / 2) % 3];
}

void App::saver_start() {
    std::fprintf(stderr, "spark: screensaver: started (%s)\n", saver_style_now().c_str());
    saver_on_ = true;
    saver_dark_ = false;
    saver_slide_ = 0;
    saver_shown_ = -1;
    saver_since_ = saver_slide_since_ = Clock::now();
    saver_next_ = Clock::now() + std::chrono::seconds(saver_style_now() == "wall" ? 8 : 15);
    saver_frame_ = Clock::now();
    dirty_ = true;
    // The chosen games, those with box art on the card. Mixed: recent games
    // and favorites first, then the rest, shuffled.
    saver_games_.clear();
    if (!settings_.box_art) return;
    auto shuffled = [](std::vector<int> v) {
        for (size_t i = v.size(); i > 1; --i) std::swap(v[i - 1], v[size_t(std::rand()) % i]);
        return v;
    };
    const std::string& src = settings_.saver_games;
    std::vector<int> order;
    if (src == "recent") {
        order = lib_.recent();
    } else if (src == "favorites") {
        order = shuffled(lib_.favorites());
    } else if (src != "mixed") {
        for (size_t k = 0; k < Library::systems().size(); ++k)
            if (Library::systems()[k].id == src) order = shuffled(lib_.games_for(int(k)));
    }
    if (order.empty()) {  // mixed, or nothing in the chosen set
        for (int i : lib_.recent()) order.push_back(i);
        for (int i : lib_.favorites()) order.push_back(i);
        std::vector<int> rest = shuffled(lib_.all_sorted());
        order.insert(order.end(), rest.begin(), rest.end());
    }
    std::set<int> seen;
    struct stat st;
    for (int i : order) {
        if (saver_games_.size() >= 40) break;
        if (!seen.insert(i).second) continue;
        if (stat(art_->file_for(lib_.games()[i]).c_str(), &st) == 0) saver_games_.push_back(i);
    }
    std::fprintf(stderr, "spark: screensaver (%s, %s, %zu games with box art)\n", settings_.saver_style.c_str(),
                 src.c_str(), saver_games_.size());
}

namespace {
// "last played Tuesday", "last played today", or "".
std::string last_played(const Activity& a, const std::string& path) {
    std::string when = Activity::when(a.last_for(path), (long long)std::time(nullptr));
    if (when.empty()) return "";
    if (when == "Today") when = "today";
    else if (when == "Yesterday") when = "yesterday";
    return "last played " + when;
}
}  // namespace

void App::draw_saver() {
    saver_shown_ = -1;
    if (saver_dark_) {  // after 30 minutes: rest the screen
        g_->clear(Color::hex(0x000000));
        return;
    }
    g_->clear(Color::hex(0x05060C));
    std::string st = saver_style_now();
    if (st == "clock") draw_saver_clock();
    else if (saver_games_.empty()) {
        g_->spark_icon(kScreenW / 2, 210, 48, theme::accent);
        g_->text("Press any button to go back", Font::Semi, 13, kScreenW / 2, 452, theme::text_faint, Align::Center);
        draw_saver_radio(16, 14, 300);
        return;
    } else if (st == "wall") draw_saver_wall();
    else draw_saver_slideshow();
    if (st != "clock") draw_saver_radio(16, 14, 300);
    g_->text(saver_shown_ >= 0 ? "Press A to play this game, or any other button to go back" : "Press any button to go back", Font::Semi, 13,
             kScreenW / 2, 452, theme::text_faint, Align::Center);
}

// One game at a time, drifting slowly closer, over a soft glow of its colours.
void App::draw_saver_slideshow() {
    int n = int(saver_games_.size());
    int gi = saver_games_[saver_slide_ % n];
    const Game& gm = lib_.games()[gi];
    saver_shown_ = gi;
    if (const ArtImage* bg = art_->backdrop(gm)) {
        SDL_Rect full{0, 0, kScreenW, kScreenH};
        SDL_RenderCopy(p_.renderer(), bg->tex, nullptr, &full);
    }
    double t = std::min(1.0, std::chrono::duration<double>(Clock::now() - saver_slide_since_).count() / 15.0);
    t = t * t * (3 - 2 * t);  // ease in and out
    double dir = saver_slide_ % 2 ? -1 : 1;
    double zoom = 1.0 + 0.12 * t;
    int bw = int(330 * zoom), bh = int(250 * zoom);
    int cx = kScreenW / 2 + int(dir * (-12 + 26 * t)), bottom = 316 + int(-14 * t);
    if (!art_->get(p_.renderer(), gm)) dirty_ = true;
    draw_art(gm, cx - bw / 2, bottom - bh, bw, bh, true);
    g_->text(gm.title, Font::Heavy, 24, kScreenW / 2, 336, theme::text, Align::Center, 560);
    std::string sub = Library::systems()[gm.system].name;
    std::string lp = last_played(activity_, gm.path);
    if (!lp.empty()) sub += " \xC2\xB7 " + lp;
    g_->text(sub, Font::Body, 14, kScreenW / 2, 370, theme::text_dim, Align::Center, 560);
}

// Covers in five columns scrolling slowly up, dimmed; one lit at a time.
void App::draw_saver_wall() {
    int n = int(saver_games_.size());
    const int cols = 5, cw = 112, ch = 150, gap = 12, step = ch + gap;
    const int x0 = (kScreenW - cols * cw - (cols - 1) * gap) / 2;
    double secs = std::chrono::duration<double>(Clock::now() - saver_since_).count();
    double scroll = secs * 6.0;  // pixels a second
    int lit_col = saver_slide_ % cols;
    int lit_game = -1;
    SDL_Rect lit_rect{0, 0, 0, 0};
    SDL_Renderer* r = p_.renderer();
    for (int c = 0; c < cols; ++c) {
        double off = (c % 2) * 50.0 - 30;
        long k0 = long(std::floor((scroll - off - ch) / step));
        // In the lit column, the cover nearest the upper middle.
        long best = -1;
        double best_d = 1e9;
        for (long k = k0; ; ++k) {
            double y = off + k * step - scroll;
            if (y > kScreenH) break;
            double d = std::fabs(y + ch / 2.0 - 190);
            if (c == lit_col && d < best_d) best_d = d, best = k;
        }
        for (long k = k0; ; ++k) {
            int y = int(std::lround(off + k * step - scroll));
            if (y > kScreenH) break;
            long idx = ((k * cols + c) % n + n) % n;
            const Game& g = lib_.games()[saver_games_[size_t(idx)]];
            const ArtImage* a = art_->get_plain(g);
            int x = x0 + c * (cw + gap);
            if (!a) {
                dirty_ = true;
                g_->round_rect(x, y, cw, ch, 6, Color::hex(Library::systems()[g.system].color).with_alpha(60));
                continue;
            }
            double s = std::min(double(cw) / a->w, double(ch) / a->h);
            SDL_Rect dst{0, 0, std::max(1, int(a->w * s)), std::max(1, int(a->h * s))};
            dst.x = x + (cw - dst.w) / 2;
            dst.y = y + (ch - dst.h) / 2;
            bool lit = c == lit_col && k == best;
            if (lit) {
                lit_game = saver_games_[size_t(idx)];
                lit_rect = dst;
                continue;  // drawn last, on top
            }
            SDL_SetTextureColorMod(a->tex, 72, 72, 82);
            SDL_RenderCopy(r, a->tex, nullptr, &dst);
            SDL_SetTextureColorMod(a->tex, 255, 255, 255);
        }
    }
    // Fade the bottom for the name.
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    for (int y = 330; y < kScreenH; y += 2) {
        int al = std::min(245, (y - 330) * 245 / 60);
        SDL_SetRenderDrawColor(r, 5, 6, 12, Uint8(al));
        SDL_Rect row{0, y, kScreenW, 2};
        SDL_RenderFillRect(r, &row);
    }
    if (lit_game >= 0) {
        const Game& g = lib_.games()[lit_game];
        if (const ArtImage* a = art_->get_plain(g)) {
            if (lit_rect.y + lit_rect.h < 330) {  // above the fade
                g_->round_frame(lit_rect.x - 4, lit_rect.y - 4, lit_rect.w + 8, lit_rect.h + 8, 7, 3, theme::accent);
                SDL_RenderCopy(r, a->tex, nullptr, &lit_rect);
            }
        }
        saver_shown_ = lit_game;
        g_->text(g.title, Font::Heavy, 22, kScreenW / 2, 380, theme::text, Align::Center, 560);
        std::string sub = Library::systems()[g.system].name;
        long long played = activity_.seconds_for(g.path);
        if (played) sub += " \xC2\xB7 " + Activity::duration(played) + " played";
        g_->text(sub, Font::Body, 14, kScreenW / 2, 412, theme::text_dim, Align::Center, 560);
    }
}

// The time and date, with the game played last. The MiSTer has no clock
// battery: until it has the time from the network, only the game shows.
void App::draw_saver_clock() {
    long long now = (long long)std::time(nullptr);
    bool have_time = Activity::known_date(now);
    int y = 96;
    if (have_time) {
        std::time_t tt = std::time_t(now);
        std::tm lt{};
        localtime_r(&tt, &lt);
        char hm[16], ampm[8], date[64];
        std::strftime(hm, sizeof hm, "%I:%M", &lt);
        std::strftime(ampm, sizeof ampm, "%p", &lt);
        std::strftime(date, sizeof date, "%A, %B %d", &lt);
        std::string h = hm[0] == '0' ? hm + 1 : hm;
        std::string d = date;
        size_t z = d.rfind(" 0");
        if (z != std::string::npos && z + 3 == d.size()) d.erase(z + 1, 1);  // "December 05" -> "December 5"
        g_->text(h, Font::Heavy, 80, 44, 60, theme::text);
        g_->text(ampm, Font::Semi, 20, 50, 160, theme::accent);
        g_->text(d, Font::Semi, 20, 50, 194, theme::text_dim, Align::Left, 300);
        g_->rect(50, 238, 250, 2, theme::panel_hi);
        y = 262;
    }
    // The game played last (or the first one with box art).
    int gi = -1;
    std::vector<int> rec = lib_.recent();
    if (!rec.empty()) gi = rec[0];
    else if (!saver_games_.empty()) gi = saver_games_[0];
    if (gi < 0) {
        if (!have_time) g_->spark_icon(kScreenW / 2, 210, 48, theme::accent);
        return;
    }
    const Game& gm = lib_.games()[gi];
    saver_shown_ = gi;
    if (!have_time) y = 170;
    g_->text(rec.empty() ? "FROM YOUR GAMES" : "LAST PLAYED", Font::Semi, 12, 50, y, theme::text_faint);
    g_->text(gm.title, Font::Heavy, 22, 50, y + 20, theme::text, Align::Left, 290);
    std::string sub = Library::systems()[gm.system].name;
    std::string when = Activity::when(activity_.last_for(gm.path), now);
    if (!when.empty()) sub += " \xC2\xB7 " + when;
    long long played = activity_.seconds_for(gm.path);
    if (played) sub += " \xC2\xB7 " + Activity::duration(played);
    g_->text(sub, Font::Body, 14, 50, y + 52, theme::text_dim, Align::Left, 290);
    if (!art_->get(p_.renderer(), gm)) dirty_ = true;
    draw_art(gm, 360, 60, 250, 320, false);
    draw_saver_radio(44, 372, 290);
}

// While the radio plays: moving bars, the station, the song and how long.
void App::draw_saver_radio(int x, int y, int w) {
    Radio::State st = radio_->state();
    if (st != Radio::State::Playing && st != Radio::State::Connecting) return;
    const int h = 48;
    g_->round_rect(x, y, w, h, 12, theme::panel.with_alpha(225));
    draw_eq(x + 14, y + 15, 18, 4, 3, 2, theme::accent, st != Radio::State::Playing);
    int tx = x + 40, tw = w - 52;
    std::string line2;
    if (st == Radio::State::Connecting) line2 = "Connecting\xE2\x80\xA6";
    else {
        line2 = radio_->title();
        long long secs = (long long)std::time(nullptr) - radio_->since();
        if (radio_->since() > 0 && secs >= 60) {
            std::string d = Activity::duration(secs);
            line2 += (line2.empty() ? "Listening for " : " \xC2\xB7 ") + d;
        }
    }
    g_->text(radio_->playing_name(), Font::Semi, 15, tx, y + 6, theme::text, Align::Left, tw);
    g_->text(line2, Font::Body, 13, tx, y + 26, theme::text_dim, Align::Left, tw);
}

void App::draw_search() {
    draw_header("Search", search_q_.empty() ? "" : plural(int(search_hits_.size()), "game", "games"));
    // What's typed, with a cursor.
    g_->round_rect(20, 68, 600, 40, 12, theme::panel_hi);
    g_->round_frame(20, 68, 600, 40, 12, 2, theme::accent);
    int qy = 68 + (40 - g_->line_height(Font::Semi, 19)) / 2;
    int qw = search_q_.empty() ? 0 : g_->text(search_q_, Font::Semi, 19, 38, qy, theme::text, Align::Left, 560);
    if (search_q_.empty()) g_->text("Type a game\xE2\x80\x99s name", Font::Body, 17, 42, qy + 1, theme::text_faint);
    g_->rect(38 + qw + 2, 78, 2, 20, theme::accent);

    // The first few results.
    if (!search_q_.empty() && search_hits_.empty())
        g_->text("No games match.", Font::Body, 17, 38, 128, theme::text_faint);
    for (int i = 0; i < 3 && i < int(search_hits_.size()); ++i) {
        const Game& gm = lib_.games()[search_hits_[i]];
        const System& s = Library::systems()[gm.system];
        int y = 118 + i * 34;
        if (i == 0) g_->round_rect(20, y, 600, 32, 8, theme::panel);
        g_->text(gm.title, Font::Semi, 18, 38, y + (32 - g_->line_height(Font::Semi, 18)) / 2, i == 0 ? theme::text : theme::text_dim,
                 Align::Left, 470);
        int tw = g_->text_width(s.short_name, Font::Heavy, 13) + 16;
        g_->round_rect(604 - tw, y + 6, tw, 20, 6, Color::hex(s.color));
        g_->text(s.short_name, Font::Heavy, 13, 604 - tw / 2, y + 6 + (20 - g_->line_height(Font::Heavy, 13)) / 2,
                 Color::hex(0x0D0E1A), Align::Center);
    }
    if (search_hits_.size() > 3)
        g_->text("+ " + std::to_string(search_hits_.size() - 3) + " more \xE2\x80\x94 Start shows them all", Font::Body, 13, 38, 220,
                 theme::text_faint);

    // The keyboard.
    const int kw = 52, kh = 40, kx = 37, ky = 240;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 10; ++c) {
            int x = kx + c * (kw + 5), y = ky + r * (kh + 6);
            bool sel = search_key_ == r * 10 + c;
            g_->round_rect(x, y, kw, kh, 9, sel ? theme::panel_hi : theme::panel);
            if (sel) g_->round_frame(x, y, kw, kh, 9, 2, theme::accent);
            char k = kSearchRows[r][c];
            std::string label = k == '<' ? "\xE2\x86\x90" : k == ' ' ? "space" : std::string(1, k);
            Font f = k == ' ' ? Font::Body : Font::Semi;
            int size = k == ' ' ? 13 : 18;
            g_->text(label, f, size, x + kw / 2, y + (kh - g_->line_height(f, size)) / 2, sel ? theme::accent : theme::text,
                     Align::Center);
        }
    draw_help({{"A", "Type"}, {"B", "Delete"}, {"X", "Space"}, {"Start", "Results"}, {"Y", "Close"}});
}

// ---- Network activity ---------------------------------------------------------

void App::sample_net() {
    Clock::time_point now = Clock::now();
    std::ifstream f("/proc/net/dev");
    std::string line, iface;
    long long rx = 0, tx = 0, best = -1;
    while (std::getline(f, line)) {
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string name = line.substr(0, colon);
        name.erase(0, name.find_first_not_of(' '));
        if (name == "lo") continue;
        std::istringstream in(line.substr(colon + 1));
        long long v[16] = {};
        for (long long& x : v) in >> x;
        rx += v[0];
        tx += v[8];
        if (v[0] + v[8] > best) best = v[0] + v[8], iface = name;
    }
    if (net_rx_ >= 0) {
        double s = std::chrono::duration<double>(now - net_at_).count();
        if (s > 0.2 && s < 10)
            net_history_.push_back({std::max(0.0, (rx - net_rx_) / s), std::max(0.0, (tx - net_tx_) / s)});
        else net_history_.clear();  // after a game: start the graph again
        while (net_history_.size() > 60) net_history_.pop_front();
    }
    net_rx_ = rx;
    net_tx_ = tx;
    net_iface_ = iface;
    net_at_ = now;
}

namespace {
// Bytes a second -> "1.2 Mb/s", as the upload page shows it.
std::string net_rate(double bps) {
    double b = bps * 8;
    char s[32];
    if (b >= 1e6) std::snprintf(s, sizeof s, b >= 1e8 ? "%.0f Mb/s" : "%.1f Mb/s", b / 1e6);
    else if (b >= 1e3) std::snprintf(s, sizeof s, "%.0f kb/s", b / 1e3);
    else std::snprintf(s, sizeof s, "%.0f b/s", b);
    return s;
}
// Bytes -> "1.4 GB"
std::string net_bytes(long long n) {
    char s[32];
    if (n >= 1000000000LL) std::snprintf(s, sizeof s, "%.1f GB", n / 1e9);
    else if (n >= 1000000) std::snprintf(s, sizeof s, "%.0f MB", n / 1e6);
    else if (n >= 1000) std::snprintf(s, sizeof s, "%.0f KB", n / 1e3);
    else std::snprintf(s, sizeof s, "%lld B", n);
    return s;
}
const Color kNetOut = Color::hex(0x5B9DFF);
}  // namespace

void App::draw_net_panel(int x, int y, int w, int h) {
    g_->round_rect(x, y, w, h, 14, theme::panel);
    g_->text("Network activity", Font::Semi, 17, x + 18, y + 12, theme::text_dim);
    std::string where = net_iface_;
    if (!web_address_.empty()) where = web_address_.substr(web_address_.find("//") == std::string::npos ? 0 : web_address_.find("//") + 2) + (where.empty() ? "" : " \xC2\xB7 " + where);
    if (where.empty()) where = "No network";
    g_->text(where, Font::Body, 15, x + w - 18, y + 14, theme::text_faint, Align::Right, w / 2);

    NetRate last = net_history_.empty() ? NetRate{} : net_history_.back();
    const bool small = h < 130;  // a group with many rows: speeds and the graph only
    if (small) {
        const int ny = y + 42;
        g_->round_rect(x + 18, ny + 12, 10, 10, 5, theme::accent);
        g_->text(net_rate(last.rx), Font::Heavy, 20, x + 34, ny + 3, theme::text);
        g_->round_rect(x + 168, ny + 12, 10, 10, 5, kNetOut);
        g_->text(net_rate(last.tx), Font::Heavy, 20, x + 184, ny + 3, theme::text);
    }
    // In and out, big.
    const int ny = y + 40;
    if (!small) {
    g_->round_rect(x + 18, ny + 8, 10, 10, 5, theme::accent);
    g_->text("In", Font::Body, 15, x + 34, ny + 4, theme::text_dim);
    g_->text(net_rate(last.rx), Font::Heavy, 24, x + 18, ny + 24, theme::text);
    g_->round_rect(x + 168, ny + 8, 10, 10, 5, kNetOut);
    g_->text("Out", Font::Body, 15, x + 184, ny + 4, theme::text_dim);
    g_->text(net_rate(last.tx), Font::Heavy, 24, x + 168, ny + 24, theme::text);
    // What's using it, and the totals.
    std::string name;
    std::string what = status_label(&name);
    if (!what.empty()) what += name.empty() ? "" : " \xC2\xB7 " + name;
    else if (web_ && web_->running()) what = "Upload page ready";
    else what = "Nothing running in the background";
    g_->text(what, Font::Body, 14, x + 18, ny + 62, theme::text_dim, Align::Left, 290);
    if (net_rx_ >= 0) {
        std::string tot = net_bytes(net_rx_) + " in \xC2\xB7 " + net_bytes(net_tx_) + " out";
        if (h >= 170) g_->text("Since start-up", Font::Body, 14, x + 18, y + h - 44, theme::text_faint);
        else tot += " since start-up";  // a short panel: one line
        g_->text(tot, Font::Body, 14, x + 18, y + h - 26, theme::text_faint, Align::Left, 290);
    }
    }

    // The last minute: in above the middle line, out below, one bar a second.
    const int gx = x + 320, gw = w - 320 - 18, gy = y + 44, gh = h - 44 - (small ? 12 : 30);
    const int mid = gy + gh / 2;
    g_->rect(gx, mid, gw, 1, theme::line);
    double top = 1000;  // at least 8 kb/s full scale, so idle looks idle
    for (const NetRate& r : net_history_) top = std::max(top, std::max(r.rx, r.tx));
    const int n = 60, bw = std::max(1, gw / n);
    int i = n - int(net_history_.size());
    for (const NetRate& r : net_history_) {
        int bx = gx + i * gw / n;
        int up = int(r.rx / top * (gh / 2 - 2) + 0.5), dn = int(r.tx / top * (gh / 2 - 2) + 0.5);
        if (up > 0) g_->rect(bx, mid - up, std::max(1, bw - 1), up, theme::accent);
        if (dn > 0) g_->rect(bx, mid + 1, std::max(1, bw - 1), dn, kNetOut);
        ++i;
    }
    if (small) return;
    g_->text("Last minute", Font::Body, 13, gx, gy + gh + 6, theme::text_faint);
    g_->text("top " + net_rate(top), Font::Body, 13, gx + gw, gy + gh + 6, theme::text_faint, Align::Right);
}

// ---------------------------------------------------------------------------
// Wallpapers: spark/wallpapers/<id>.png (640x480, made by the upload page) and
// spark/wallpapers.ini (id=percent). A system's picture shows on its game list,
// then the screen's own ("home", "games", "settings"), then "all".
// ---------------------------------------------------------------------------

void App::load_wallpapers() {
    for (auto& w : wall_vis_)
        if (w.second.tex) SDL_DestroyTexture(w.second.tex);
    wall_vis_.clear();
    std::ifstream in(p_.spark_dir() + "/wallpapers.ini");
    std::string line;
    while (std::getline(in, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        std::string id = line.substr(0, eq);
        if (id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos) continue;
        struct stat st{};
        if (stat((p_.spark_dir() + "/wallpapers/" + id + ".png").c_str(), &st) != 0) continue;
        Wallpaper w;
        w.vis = std::max(5, std::min(100, std::atoi(line.c_str() + eq + 1)));
        wall_vis_[id] = w;
    }
}

void App::draw_wallpaper() {
    if (!settings_.wallpapers || wall_vis_.empty()) return;
    const View& v = top();
    std::vector<std::string> want;
    switch (v.screen) {
        case Screen::Splash:
        case Screen::Launching:
        case Screen::InGame: return;
        case Screen::Home: want = {"home"}; break;
        case Screen::Games:
            if (v.system >= 0 && v.system < int(Library::systems().size())) want.push_back(Library::systems()[v.system].id);
            want.push_back("games");
            break;
        case Screen::Systems:
            if (v.sel >= 0 && v.sel < int(v.items.size()) && v.items[v.sel] >= 0 &&
                v.items[v.sel] < int(Library::systems().size()))
                want.push_back(Library::systems()[v.items[v.sel]].id);
            want.push_back("games");
            break;
        case Screen::Settings:
        case Screen::HideSystems:
        case Screen::Cores:
        case Screen::PadSetup:
        case Screen::Hotkeys: want = {"settings"}; break;
        default: break;
    }
    want.push_back("all");
    for (const std::string& id : want) {
        auto it = wall_vis_.find(id);
        if (it == wall_vis_.end()) continue;
        Wallpaper& w = it->second;
        if (!w.tex && !w.tried) {
            w.tried = true;
            int iw = 0, ih = 0, n = 0;
            std::string file = p_.spark_dir() + "/wallpapers/" + id + ".png";
            if (unsigned char* px = stbi_load(file.c_str(), &iw, &ih, &n, 4)) {
                if (iw == kScreenW && ih == kScreenH) {
                    w.tex = SDL_CreateTexture(p_.renderer(), SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, iw, ih);
                    if (w.tex) {
                        SDL_UpdateTexture(w.tex, nullptr, px, iw * 4);
                        SDL_SetTextureBlendMode(w.tex, SDL_BLENDMODE_BLEND);
                    }
                }
                stbi_image_free(px);
            }
            if (!w.tex) std::fprintf(stderr, "spark: wallpapers: couldn't read %s\n", file.c_str());
        }
        if (!w.tex) continue;
        SDL_SetTextureAlphaMod(w.tex, Uint8(w.vis * 255 / 100));
        SDL_RenderCopy(p_.renderer(), w.tex, nullptr, nullptr);
        return;
    }
}

// A Settings row's name, value and help line (also for the upload page).
void App::row_text(SetRow row, std::string& label, std::string& value, std::string& about) {
    switch (row) {
        case SetRow::Wallpapers:
            label = "Wallpapers";
            if (wall_vis_.empty()) {
                value = "None yet";
                about = "Add your own pictures behind Spark\xE2\x80\x99s menus on the upload page, under Theme maker.";
            } else {
                value = settings_.wallpapers ? "On" : "Off";
                about = settings_.wallpapers ? "Your pictures show faintly behind the menus. Change them on the upload page, under Theme maker."
                                             : "Your pictures are kept, but Spark shows its plain background.";
            }
            break;
        case SetRow::TextSize:
            label = "Text size";
            value = settings_.large_text ? "Large" : "Normal";
            about = settings_.large_text ? "Bigger text for lists, hints and details. Easier to read from the couch."
                                         : "The standard size.";
            break;
        case SetRow::TimeZone: {
            label = "Time zone";
            value = "Custom";
            for (int i = 0; i < kTimeZoneCount; ++i)
                if (settings_.time_zone == kTimeZones[i][0]) value = kTimeZones[i][1];
            char hm[16] = "", ampm[8] = "";
            time_t tt = time(nullptr);
            struct tm lt{};
            localtime_r(&tt, &lt);
            std::strftime(hm, sizeof hm, "%I:%M", &lt);
            std::strftime(ampm, sizeof ampm, "%p", &lt);
            std::string t = hm[0] == '0' ? hm + 1 : hm;
            about = "It\xE2\x80\x99s " + t + " " + ampm + " there. Used by the screensaver clock and your play history.";
            break;
        }
        case SetRow::StartWith:
            label = "When Spark starts";
            for (auto& o : kStartOptions)
                if (settings_.start_with == o[0]) value = o[1];
            about = "Start on the home screen, in a list, or right back in your last game.";
            break;
        case SetRow::Theme:
            label = "Theme";
            value = theme::all()[0].name;
            for (auto& t : theme::all())
                if (settings_.theme == t.id) value = t.name;
            about = "The colors Spark uses. Press Left or Right to try each one.";
            break;
        case SetRow::HomeLayout:
            label = "Home layout";
            value = settings_.home_layout == "hero" ? "Hero" : "Classic";
            about = settings_.home_layout == "hero" ? "Your last game shown big, with your recent games and the menu below."
                                                    : "Your recent games as cards, with the menu below.";
            break;
        case SetRow::ListView:
            label = "Game lists";
            value = settings_.list_view == "covers" ? "Covers" : "Names";
            about = settings_.list_view == "covers" ? "Your games as box art, five to a row."
                                                    : "Your games as a list, with the box art beside it.";
            break;
        case SetRow::SystemsView:
            label = "Systems view";
            {
            const std::string& sv = settings_.systems_view;
            value = sv == "list" ? "List" : sv == "carousel" ? "Carousel" : sv == "shelf" ? "Shelf"
                  : sv == "spotlight" ? "Spotlight" : sv == "stripes" ? "Stripes" : "Icons";
            about = sv == "list"        ? "Your systems as a simple list, with how many games each has."
                    : sv == "carousel"  ? "One console at a time, with the games you've played on it."
                    : sv == "shelf"     ? "A shelf of cards, one for each console."
                    : sv == "spotlight" ? "A list on the left, and the console you're on in detail."
                    : sv == "stripes"   ? "A colored stripe for each console. The one you're on opens up."
                                        : "A grid of console pictures.";
        }
            break;
        case SetRow::ArtStyle:
            label = "Box art style";
            value = settings_.art_composed ? "With cartridge" : "Box only";
            about = settings_.art_composed ? "The box, its region\xE2\x80\x99s flag, and the cartridge or disc in front."
                                           : "Just the box.";
            break;
        case SetRow::BootStart:
            label = "Start Spark at boot";
            value = boot_start_enabled(p_.root) ? "On" : "Off";
            about = boot_start_enabled(p_.root) ? "To skip Spark once, press B while its logo shows."
                            : "The MiSTer opens its own menu. Open Spark from Scripts.";
            break;
        case SetRow::BoxArt:
            label = "Box art";
            value = !settings_.box_art ? "Off" : settings_.art_guess ? "Best guess" : "On";
            if (!settings_.box_art) about = "Lists show names only, without pictures.";
            else if (art_->guessing_now())
                about = "Looking for close matches for games without box art\xE2\x80\xA6 " + std::to_string(art_->guessed()) + " found so far.";
            else if (art_->offline())
                about = "Can\xE2\x80\x99t reach the internet right now (error " + std::to_string(art_->last_error()) + "). Spark will keep trying.";
            else if (art_->downloading())
                about = "Working on box art: " + art_progress_text() + ".";
            else if (settings_.art_guess)
                about = "Also uses the closest match when a name isn\xE2\x80\x99t exact" +
                        std::string(art_->guessed() ? " (" + std::to_string(art_->guessed()) + " so far)" : "") +
                        ". Select on a game: pick one.";
            else about = art_sources_text();
            break;
        case SetRow::ScreenScraper: {
            label = "ScreenScraper";
            const ScreenScraper& ss = art_->screenscraper();
            std::string d = ss.detail();
            switch (ss.state()) {
                case ScreenScraper::State::NotSetUp:
                    value = "Not set up";
                    about = "More box art with your own free account. Sign in on the upload page.";
                    break;
                case ScreenScraper::State::NoDevKey:
                    value = "Not available";
                    about = "This version of Spark can\xE2\x80\x99t use ScreenScraper yet.";
                    break;
                case ScreenScraper::State::Checking:
                    value = "Signing in\xE2\x80\xA6";
                    about = "Checking your account with ScreenScraper.";
                    break;
                case ScreenScraper::State::SignedIn:
                    value = ss.user();
                    about = "Signed in. " + std::to_string(art_->from_screenscraper()) + " pictures from ScreenScraper" +
                            (d.empty() ? "." : ", " + d + ".");
                    break;
                case ScreenScraper::State::BadLogin:
                    value = "Login failed";
                    about = "Check your username and password on the upload page.";
                    break;
                case ScreenScraper::State::Closed:
                    value = "Busy";
                    about = "ScreenScraper is closed or busy right now. Press A to try again.";
                    break;
                case ScreenScraper::State::Quota:
                    value = "Limit reached";
                    about = "You\xE2\x80\x99ve used today\xE2\x80\x99s ScreenScraper lookups" + (d.empty() ? "." : " (" + d + ").");
                    break;
                case ScreenScraper::State::NetError:
                    value = "Can\xE2\x80\x99t connect";
                    about = "Couldn\xE2\x80\x99t reach ScreenScraper (" + d + "). Press A to try again.";
                    break;
            }
            break;
        }
        case SetRow::Upload:
            label = "Upload page";
            value = !settings_.web ? "Off" : web_->running() && !web_address_.empty() ? "PIN " + web_->pin() : "On";
            if (!settings_.web) about = "Turn it on to add games from your phone or computer.";
            else if (!web_->running()) about = "Couldn\xE2\x80\x99t start the upload page.";
            else if (web_address_.empty()) about = "The MiSTer isn\xE2\x80\x99t online. Connect it to Wi-Fi or a network cable.";
            else about = "On your phone or computer, open " + web_address_.substr(7) + " \xC2\xB7 PIN " + web_->pin();
            break;
        case SetRow::Controller:
            label = "Controller setup";
            value = pad_maps_.empty() ? "Not set up" : plural(int(pad_maps_.size()), "controller", "controllers");
            about = "Press each button on your controller so Spark knows which is which.";
            break;
        case SetRow::ResetPads:
            label = "Reset controllers";
            about = "Back to normal buttons for every controller. Or hold Select + Start.";
            break;
        case SetRow::Hotkeys:
            label = "Hotkeys in games";
            value = settings_.hotkeys ? "On" : "Off";
            about = settings_.hotkeys ? "Select + R1 saves your place, Select + L1 loads it. Press A to change them."
                                      : "No button shortcuts in games.";
            break;
        case SetRow::Rescan:
            label = "Rescan games";
            about = "Check the SD card for games you've added or removed.";
            break;
        case SetRow::HideSystems: {
            label = "Hide systems";
            int n = 0;
            for (int i = 0; i < int(Library::systems().size()); ++i) n += lib_.hidden(i) && lib_.count_all(i) > 0;
            value = n ? std::to_string(n) + " hidden" : "None hidden";
            about = n ? "Hidden systems stay on the SD card. Press A to change which ones show."
                      : "Press A to choose systems you don't want to see in Spark.";
            break;
        }
        case SetRow::Cores: {
            label = "Cores";
            int n = 0;
            for (int i = 0; i < int(Library::systems().size()); ++i) n += !lib_.chosen_core(i).empty();
            value = n ? std::to_string(n) + " chosen" : "Newest";
            about = n ? "Some systems use a core you picked. Press A to change them."
                      : "Spark uses the newest core for each system. Press A to pick a different one.";
            break;
        }
        case SetRow::Screensaver:
            label = "Screensaver";
            value = settings_.screensaver_min ? "After " + std::to_string(settings_.screensaver_min) + " min" : "Off";
            about = settings_.screensaver_min ? "Shows your box art when you haven't pressed anything for a while."
                                              : "The screen stays as it is.";
            break;
        case SetRow::ArtRefresh:
            label = "Find missing box art";
            if (art_->downloading()) {
                int done = 0, total = 0, left = -1;
                art_->progress(&done, &total, &left);
                value = total > 0 ? std::to_string(100 * done / total) + "%" : "Working\xE2\x80\xA6";
                about = "Working: " + art_progress_text() + ".";
            } else {
                art_sources_text();  // counts what has box art
                about = art_total_ ? group_digits(art_have_) + " of " + group_digits(art_total_) + " games have box art (" +
                                         std::to_string(100 * art_have_ / art_total_) + "%). Press A to look for the rest."
                                   : "Press A to look again for every game that has no box art.";
            }
            break;
        case SetRow::SaverStyle: {
            label = "Screensaver style";
            const std::string& st = settings_.saver_style;
            value = st == "wall" ? "Cover wall" : st == "clock" ? "Clock" : st == "mix" ? "Mix" : "Slideshow";
            about = st == "wall"    ? "Your covers in slowly scrolling columns, one lit at a time."
                    : st == "clock" ? "The time and date, with the game you played last."
                    : st == "mix"   ? "Takes turns: slideshow, cover wall and clock, two minutes each."
                                    : "One game at a time, slowly drifting closer.";
            about += " A plays the game shown.";
            break;
        }
        case SetRow::SaverGames: {
            label = "Screensaver games";
            const std::string& sg = settings_.saver_games;
            value = sg == "mixed" ? "Mixed" : sg == "recent" ? "Recent" : sg == "favorites" ? "Favorites" : "";
            if (value.empty())
                for (const System& s : Library::systems())
                    if (s.id == sg) value = s.name;
            if (value.empty()) value = "Mixed";
            about = "Which games it shows. Mixed starts with your recent and favorites.";
            break;
        }
        case SetRow::DetailedLog:
            label = "Detailed log";
            value = settings_.detailed_log ? "On" : "Off";
            about = settings_.detailed_log
                        ? "The log also notes every button you press. Useful when one isn't working."
                        : "Spark keeps a short log. Read it on the upload page, under Network.";
            break;
        case SetRow::RadioInGames:
            label = "Radio during games";
            value = settings_.radio_in_games ? "On" : "Off";
            about = settings_.radio_in_games ? "The radio keeps playing over the game\xE2\x80\x99s own sound."
                                             : "The radio pauses while you play and comes back when you're done.";
            break;
        case SetRow::Discord:
            label = "Discord status";
            value = settings_.discord ? "On" : "Off";
            about = settings_.discord
                        ? "Needs the Spark Discord helper on your PC, from Spark\xE2\x80\x99s GitHub page."
                        : "Turn it on to show what you\xE2\x80\x99re playing on Discord.";
            break;
        case SetRow::TheGamesDB: {
            label = "Details from TheGamesDB";
            if (!tgdb_->has_key()) {
                value = "Not set up";
                about = "Add your own free TheGamesDB API key on the upload page.";
                break;
            }
            value = settings_.tgdb ? "On" : "Off";
            std::string why = tgdb_->problem();
            int left = tgdb_->remaining();
            if (!settings_.tgdb) about = "Spark won\xE2\x80\x99t ask TheGamesDB about your games.";
            else if (!why.empty()) about = why;
            else if (left >= 0) about = std::string(tgdb_->own_key() ? "Your key" : "Spark\xE2\x80\x99s shared key") + ": " +
                                        group_digits(left) + " lookups left this month. Your own: upload page.";
            else about = tgdb_->own_key() ? "Using your own key. A game is looked up when you open its details."
                                           : "A game is looked up when you open its details. Add your key online.";
            break;
        }
        case SetRow::SrcArtLibretro:
            label = "Box art from libretro";
            value = settings_.art_libretro ? "On" : "Off";
            about = settings_.art_libretro ? "Free covers from the libretro collection. Spark tries it first."
                    : settings_.art_ss ? "Off. Spark swaps libretro\xE2\x80\x99s covers for ScreenScraper\xE2\x80\x99s as it goes."
                                       : "Off. Covers you already have stay.";
            break;
        case SetRow::SrcArtSS:
            label = "Box art from ScreenScraper";
            value = settings_.art_ss ? "On" : "Off";
            about = !settings_.art_ss ? "Off. ScreenScraper isn\xE2\x80\x99t asked about your games."
                    : art_->screenscraper().state() == ScreenScraper::State::NotSetUp
                        ? "Sign in on the upload page, under Accounts, to use it."
                        : "Covers, and real cartridge and disc pictures, with your account.";
            break;
        case SetRow::SrcGuess:
            label = "Best guesses";
            value = !settings_.art_libretro ? "Off" : settings_.art_guess ? "On" : "Off";
            about = !settings_.art_libretro ? "Best guesses come from libretro, which is off."
                    : settings_.art_guess ? "When a name isn\xE2\x80\x99t exact, Spark uses libretro\xE2\x80\x99s closest match."
                                          : "Only covers whose names match exactly.";
            break;
        case SetRow::SrcMetaLibretro:
            label = "Details from libretro";
            value = settings_.meta_libretro ? "On" : "Off";
            about = settings_.meta_libretro ? "Year, genre, developer and players from libretro\xE2\x80\x99s free list."
                                            : "Off. libretro\xE2\x80\x99s details aren\xE2\x80\x99t shown.";
            break;
        case SetRow::SrcGamelist:
            label = "Your Skraper lists";
            value = settings_.meta_gamelist ? "On" : "Off";
            about = settings_.meta_gamelist ? "Details from gamelist.xml files you add. They win over the rest."
                                            : "Off. Your gamelist.xml files are ignored.";
            break;
        case SetRow::Wiki:
            label = "Descriptions from Wikipedia";
            value = settings_.wiki ? "On" : "Off";
            about = settings_.wiki ? "Games without a description get one from Wikipedia when you open them."
                                   : "Only descriptions from your Skraper lists are used.";
            break;
        case SetRow::Details: {
            label = "Refresh game details";
            int total = lib_.visible_count();
            value = group_digits(details_have_) + " of " + group_digits(total);
            std::string now = meta_->downloading();
            for (const System& s : Library::systems())
                if (s.id == now) now = s.name;
            if (!now.empty()) about = "Downloading details for " + now + "\xE2\x80\xA6";
            else if (meta_->busy()) about = "Reading the details on the SD card\xE2\x80\xA6";
            else if (meta_->failed() > 0)
                about = "Couldn\xE2\x80\x99t download details for " + plural(meta_->failed(), "system", "systems") +
                        ". Is the MiSTer online? A: try again.";
            else about = "Games with details. Press A to download them all again.";
            break;
        }
        case SetRow::Updates: {
            label = "Updates";
            std::string err = updater_->error();
            switch (updater_->state()) {
                case Updater::State::Idle:
                    value = "Spark " + pretty_version(updater_->current());
                    about = updater_->test_builds() ? "Press A to check for a new test build."
                                                    : "Press A to check for a new version.";
                    break;
                case Updater::State::Checking:
                    value = "Checking\xE2\x80\xA6";
                    about = "Looking for a newer version of Spark.";
                    break;
                case Updater::State::UpToDate:
                    value = "Up to date";
                    about = "Spark " + pretty_version(updater_->current()) +
                            (updater_->test_builds() ? " is the newest test build." : " is the newest version.");
                    break;
                case Updater::State::Available:
                    if (updater_->going_back()) {
                        value = "Go back to " + pretty_version(updater_->latest());
                        about = "Press A to install the newest release instead of this test build.";
                    } else {
                        value = pretty_version(updater_->latest()) + " available";
                        about = "Press A to see what\xE2\x80\x99s new and install it.";
                    }
                    break;
                case Updater::State::Installing:
                    value = "Installing " + std::to_string(updater_->done()) + "/" + std::to_string(updater_->total());
                    about = "Downloading and checking each file. If anything fails, nothing changes.";
                    break;
                case Updater::State::Installed:
                    value = "Restart to finish";
                    about = "Press A to restart Spark with version " + pretty_version(updater_->latest()) + ".";
                    break;
                case Updater::State::Failed:
                    value = "Couldn\xE2\x80\x99t update";
                    about = err + ". Press A to try again.";
                    break;
            }
            break;
        }
        case SetRow::Channel:
            label = "Update with";
            value = settings_.test_builds ? "Test builds" : "Releases";
            about = settings_.test_builds ? "New features while they're tried out. Switch back any time."
                                          : "Finished versions. Test builds have new features sooner.";
            break;
        case SetRow::UpdateAll:
            label = "Update with update_all";
            value = Updater::update_all_enabled(p_.root) ? "On" : "Off";
            about = "update_all keeps Spark up to date along with everything else.";
            break;
        case SetRow::Uninstall:
            label = "Uninstall Spark";
            about = "Remove Spark from the SD card. Your games stay where they are.";
            break;
        case SetRow::Exit:
            label = "Exit to MiSTer menu";
            about = "Close Spark. It comes back next time the MiSTer starts, or from Scripts.";
            break;
        case SetRow::About:
            label = "About Spark";
            about = "Version and license.";
            break;
    }
}

void App::draw_settings() {
    View& v = top();
    constexpr int kRowStep = 52, kRows = 6;
    if (v.system < 0) {  // the groups, each with a short summary
        draw_header("Settings", "");
        const int gstep = kSetGroupCount > 6 ? 46 : kRowStep, gh = kSetGroupCount > 6 ? 40 : 44;
        for (int g = 0; g < kSetGroupCount; ++g) {
            int y = kListTop + 4 + g * gstep;
            bool sel = v.sel == g;
            std::string value;
            switch (g) {
                case 0:
                    for (auto& t : theme::all())
                        if (settings_.theme == t.id) value = t.name;
                    break;
                case 1:
                    for (auto& o : kStartOptions)
                        if (settings_.start_with == o[0]) value = o[1];
                    break;
                case 2: value = settings_.hotkeys ? "Hotkeys on" : "Hotkeys off"; break;
                case 3: value = !settings_.web ? "Upload page off" : web_->running() && !web_address_.empty() ? web_address_ : ""; break;
                case 4: value = plural(lib_.visible_count(), "game", "games"); break;
                case 5: value = sources_summary(); break;
                case 6: value = "Version " SPARK_VERSION; break;
            }
            g_->round_rect(20, y, 600, gh, 12, sel ? theme::panel_hi : theme::panel);
            if (sel) g_->round_frame(20, y, 600, gh, 12, 2, theme::accent);
            int ty = y + (gh - g_->line_height(Font::Semi, 19)) / 2;
            g_->text(kSetGroups[g].name, Font::Semi, 19, 40, ty, sel ? theme::text : theme::text_dim);
            g_->text(value + "  \xE2\x80\xBA", Font::Semi, 18, 600, ty + 1, sel ? theme::accent : theme::text_faint, Align::Right, 360);
        }
        g_->text_lines(kSetGroups[v.sel].about, Font::Body, 16, 28,
                       std::max(kListTop + 4 + kRows * kRowStep + 4, kListTop + 4 + kSetGroupCount * gstep + 4),
                       theme::text_faint, 584, 2, g_->line_height(Font::Body, 16) - 2);
        draw_help({{"A", "Open"}, {"B", "Back"}});
        return;
    }
    const std::vector<SetRow>& rows = kSetGroups[v.system].rows;
    const int kSetRowCount = int(rows.size());
    draw_header(std::string("Settings \xC2\xB7 ") + kSetGroups[v.system].name, "");
    if (v.sel < v.top) v.top = v.sel;
    if (v.sel >= v.top + kRows) v.top = v.sel - kRows + 1;
    std::string hint;
    for (int r = 0; r < kRows && v.top + r < kSetRowCount; ++r) {
        int i = v.top + r;
        int y = kListTop + 4 + r * kRowStep;
        bool sel = v.sel == i;
        std::string label, value, about;
        row_text(rows[i], label, value, about);
        g_->round_rect(20, y, 600, 44, 12, sel ? theme::panel_hi : theme::panel);
        if (sel) g_->round_frame(20, y, 600, 44, 12, 2, theme::accent);
        int ty = y + (44 - g_->line_height(Font::Semi, 19)) / 2;
        g_->text(label, Font::Semi, 19, 40, ty, sel ? theme::text : theme::text_dim);
        if (!value.empty()) {
            bool cycles = row_cycles(rows[i]) || rows[i] == SetRow::Hotkeys;
            std::string shown = sel && cycles ? "\xE2\x80\xB9  " + value + "  \xE2\x80\xBA" : value;  // ‹ value ›
            g_->text(shown, Font::Semi, 18, 600, ty + 1, sel ? theme::accent : theme::text_faint, Align::Right);
        }
        if (sel) hint = about;
    }
    if (std::string(kSetGroups[v.system].name) == "Network") {
        int py = kListTop + 4 + kSetRowCount * kRowStep + 6;
        draw_net_panel(20, py, 600, kListTop + 4 + kRows * kRowStep - 6 - py);
    }
    g_->text_lines(hint, Font::Body, 16, 28, kListTop + 4 + kRows * kRowStep + 4, theme::text_faint, 584, 2,
                   g_->line_height(Font::Body, 16) - 2);
    bool has_value = row_cycles(rows[v.sel]);
    if (rows[v.sel] == SetRow::Hotkeys) draw_help({{"A", "Change"}, {"\xE2\x80\xB9\xE2\x80\xBA", "On / Off"}, {"B", "Back"}});
    else if (has_value) draw_help({{"A", "Change"}, {"B", "Back"}});
    else draw_help({{"A", "Select"}, {"B", "Back"}});
}

void App::draw_message() {
    View& v = top();
    g_->round_rect(60, 110, 520, 240, 18, theme::panel);
    g_->text(v.title, Font::Heavy, 26, kScreenW / 2, 140, theme::text, Align::Center, 480);
    // Body: split on newlines, then wrap long lines by words.
    int y = 196;
    size_t start = 0;
    while (start <= v.body.size() && y < 330) {
        size_t nl = v.body.find('\n', start);
        std::string para = v.body.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
        std::string line;
        size_t p = 0;
        while (p <= para.size()) {
            size_t sp = para.find(' ', p);
            std::string word = para.substr(p, sp == std::string::npos ? std::string::npos : sp - p);
            std::string trial = line.empty() ? word : line + " " + word;
            if (!line.empty() && g_->text_width(trial, Font::Body, 17) > 470) {
                g_->text(line, Font::Body, 17, kScreenW / 2, y, theme::text_dim, Align::Center);
                y += 26;
                line = word;
            } else {
                line = trial;
            }
            if (sp == std::string::npos) break;
            p = sp + 1;
        }
        if (!line.empty()) {
            g_->text(line, Font::Body, 17, kScreenW / 2, y, theme::text_dim, Align::Center);
            y += 26;
        }
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    if (v.confirm) draw_help({{"A", v.yes}, {"B", "Cancel"}});
    else draw_help({{"A", "OK"}});
}

void App::draw_center_status(const std::string& kicker, const std::string& title, const std::string& sub) {
    g_->spark_icon(kScreenW / 2, 150, 40, theme::accent);
    g_->text(kicker, Font::Semi, 17, kScreenW / 2, 196, theme::accent, Align::Center, 560);
    g_->text(title, Font::Heavy, 30, kScreenW / 2, 224, theme::text, Align::Center, 580);
    if (!sub.empty()) g_->text(sub, Font::Body, 18, kScreenW / 2, 276, theme::text_dim, Align::Center, 580);
}


// ---------------------------------------------------------------------------
// Activity: play time from spark/activity.tsv.
// ---------------------------------------------------------------------------

void App::draw_activity() {
    const auto& sessions = activity_.sessions();
    draw_header("Activity", plural(int(sessions.size()), "session", "sessions"));
    const auto& systems = Library::systems();

    if (sessions.empty()) {
        g_->round_rect(28, 80, 584, 200, 14, theme::panel);
        g_->text("Nothing played yet", Font::Semi, 22, kScreenW / 2, 140, theme::text, Align::Center);
        g_->text("Play time shows up here after you play a game.", Font::Body, 17, kScreenW / 2, 176,
                 theme::text_dim, Align::Center);
        g_->text("More on the upload page, under Activity.", Font::Body, 16, kScreenW / 2, 204,
                 theme::text_faint, Align::Center);
        draw_help({{"B", "Back"}});
        return;
    }

    // Days, in local time.
    time_t now = time(nullptr);
    struct tm today{};
    localtime_r(&now, &today);
    today.tm_hour = today.tm_min = today.tm_sec = 0;
    long long midnight = (long long)mktime(&today);
    auto day_of = [&](long long t) -> int {  // 0 = today, 1 = yesterday, ...; -1 if unknown/future
        if (!Activity::known_date(t) || t >= midnight + 86400) return -1;
        return t >= midnight ? 0 : int((midnight - t + 86399) / 86400);
    };

    long long week = 0, days[7] = {};
    std::map<std::string, long long> per_game, per_system;
    std::map<std::string, std::string> titles, game_system;
    for (const Session& s : sessions) {
        int d = day_of(s.start);
        if (d >= 0 && d < 7) {
            week += s.seconds;
            days[d] += s.seconds;
        }
        std::string key = s.path.empty() ? "@" + s.title : s.path;
        per_game[key] += s.seconds;
        titles[key] = s.title;
        game_system[key] = s.system;
        per_system[s.system] += s.seconds;
    }

    // Three numbers across the top.
    struct Stat { const char* label; std::string value; };
    Stat stats[3] = {{"This week", Activity::duration(week)},
                     {"All time", Activity::duration(activity_.total_seconds())},
                     {"Games played", std::to_string(per_game.size())}};
    for (int i = 0; i < 3; ++i) {
        int x = 28 + i * 198, w = 188;
        g_->round_rect(x, 66, w, 66, 12, theme::panel);
        g_->text(stats[i].label, Font::Body, 15, x + 14, 74, theme::text_dim);
        g_->text(stats[i].value, Font::Heavy, 22, x + 14, 96, i == 0 ? theme::accent : theme::text, Align::Left,
                 w - 28);
    }

    auto system_of = [&](const std::string& id) -> const System* {
        for (const System& s : systems)
            if (s.id == id) return &s;
        return nullptr;
    };

    // Most played (left).
    g_->text("Most played", Font::Semi, 17, 28, 146, theme::text_dim);
    std::vector<std::pair<long long, std::string>> top;
    for (const auto& kv : per_game) top.push_back({kv.second, kv.first});
    std::sort(top.begin(), top.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    long long top_max = top.empty() ? 1 : std::max(1LL, top[0].first);
    for (int i = 0; i < std::min<int>(6, int(top.size())); ++i) {
        int y = 172 + i * 43;
        const System* sys = system_of(game_system[top[i].second]);
        Color c = sys ? Color::hex(sys->color) : theme::text_faint;
        g_->round_rect(28, y + 4, 6, 30, 3, c);
        g_->text(titles[top[i].second], Font::Semi, 17, 44, y, theme::text, Align::Left, 230);
        g_->text(Activity::duration(top[i].first), Font::Body, 15, 344, y + 2, theme::text_dim, Align::Right);
        int bw = std::max(4, int(296 * top[i].first / top_max));
        g_->round_rect(44, y + 26, 300, 6, 3, theme::panel);
        g_->round_rect(44, y + 26, bw, 6, 3, c);
    }

    // Last 7 days (right, top).
    const int rx = 372, rw = 240;
    g_->text("Last 7 days", Font::Semi, 17, rx, 146, theme::text_dim);
    g_->round_rect(rx, 172, rw, 118, 12, theme::panel);
    long long dmax = 1;
    for (long long d : days) dmax = std::max(dmax, d);
    static const char* kDay[7] = {"S", "M", "T", "W", "T", "F", "S"};
    for (int i = 0; i < 7; ++i) {
        int d = 6 - i;  // oldest on the left
        int bx = rx + 14 + i * 32, bh = days[d] ? std::max(4, int(70 * days[d] / dmax)) : 2;
        g_->round_rect(bx, 172 + 82 - bh, 20, bh, 4, d == 0 ? theme::accent : theme::text_faint);
        int wd = (today.tm_wday - d + 7) % 7;
        g_->text(kDay[wd], Font::Semi, 14, bx + 10, 172 + 90, d == 0 ? theme::text : theme::text_dim, Align::Center);
    }

    // By system (right, bottom).
    g_->text("By system", Font::Semi, 17, rx, 302, theme::text_dim);
    std::vector<std::pair<long long, std::string>> bys;
    for (const auto& kv : per_system) bys.push_back({kv.second, kv.first});
    std::sort(bys.begin(), bys.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    long long total = std::max(1LL, activity_.total_seconds());
    for (int i = 0; i < std::min<int>(4, int(bys.size())); ++i) {
        int y = 328 + i * 26;
        const System* sys = system_of(bys[i].second);
        std::string name = sys ? sys->name : bys[i].second.rfind("core:", 0) == 0 ? bys[i].second.substr(5) : bys[i].second;
        g_->round_rect(rx, y + 4, 12, 12, 3, sys ? Color::hex(sys->color) : theme::text_faint);
        g_->text(name, Font::Body, 16, rx + 20, y, theme::text, Align::Left, 150);
        g_->text(std::to_string(int(100 * bys[i].first / total + 0.5)) + "%", Font::Semi, 15, rx + rw, y + 1,
                 theme::text_dim, Align::Right);
    }

    draw_help({{"B", "Back"}});
    if (!art_status_shown())
        g_->text("More on the upload page", Font::Body, 15, kScreenW - 24, kHelpY + 11, theme::text_faint, Align::Right);
}

// ---------------------------------------------------------------------------
// Hide systems: a checklist. Hidden systems leave every list, search, the
// screensaver and the downloads; their games stay on the SD card.

std::string App::hidden_note(const std::string& right) const {
    int n = 0;
    for (int i = 0; i < int(Library::systems().size()); ++i) n += lib_.hidden(i) && lib_.count_all(i) > 0;
    if (!n) return right;
    return right + (right.empty() ? "" : " \xC2\xB7 ") + std::to_string(n) + " hidden";
}

void App::open_hide_systems() {
    View v{Screen::HideSystems};
    for (int i = 0; i < int(Library::systems().size()); ++i)
        if (lib_.count_all(i) > 0) v.items.push_back(i);
    if (v.items.empty()) {
        show_message("No games yet", "Once Spark finds games on the SD card, you can choose which systems to show here.");
        return;
    }
    push(v);
}

void App::set_system_hidden(const std::string& id, bool hide) {
    auto& h = settings_.hidden_systems;
    auto it = std::find(h.begin(), h.end(), id);
    if (hide == (it != h.end())) return;
    if (hide) h.push_back(id);
    else h.erase(it);
    settings_.save(p_.spark_dir());
    lib_.set_hidden(h);
    std::fprintf(stderr, "spark: %s %s\n", hide ? "hiding" : "showing", id.c_str());
    art_src_text_.clear();
    info_lines_game_ = -1;
    count_details();
    saver_games_.clear();
    start_art_downloads();
    dirty_ = true;
}

void App::handle_hide_systems(Button b) {
    View& v = top();
    const int n = int(v.items.size()), rows = 8;
    switch (b) {
        case Button::B: pop(); return;
        case Button::Up: v.sel = (v.sel + n - 1) % n; break;
        case Button::Down: v.sel = (v.sel + 1) % n; break;
        case Button::L: v.sel = std::max(0, v.sel - rows); break;
        case Button::R: v.sel = std::min(n - 1, v.sel + rows); break;
        case Button::A: {
            const std::string& id = Library::systems()[v.items[v.sel]].id;
            const auto& h = settings_.hidden_systems;
            set_system_hidden(id, std::find(h.begin(), h.end(), id) == h.end());
            break;
        }
        default: return;
    }
    if (v.sel < v.top) v.top = v.sel;
    if (v.sel >= v.top + rows) v.top = v.sel - rows + 1;
}

void App::draw_hide_systems() {
    View& v = top();
    const auto& systems = Library::systems();
    int hidden = 0;
    for (int i : v.items) hidden += lib_.hidden(i);
    draw_header("Hide systems", hidden ? std::to_string(hidden) + " hidden" : "All shown");
    g_->text("Hidden systems stay on the SD card. Spark just leaves them out.", Font::Body, 14, 28, 70,
             theme::text_dim);
    const int rows = 8, h = 38, gap = 4, top = 96, x = 24, w = 592;
    for (int r = 0; r < rows; ++r) {
        int k = v.top + r;
        if (k >= int(v.items.size())) break;
        int si = v.items[k];
        const System& s = systems[si];
        bool sel = k == v.sel, hid = lib_.hidden(si);
        int y = top + r * (h + gap);
        g_->round_rect(x, y, w, h, 10, sel ? theme::panel_hi : theme::panel);
        if (sel) g_->round_frame(x, y, w, h, 10, 2, theme::accent);
        g_->round_rect(x + 14, y + 13, 12, 12, 6, hid ? theme::line : sys_color(s));
        g_->text(s.name, Font::Semi, 16, x + 38, y + 9, hid ? theme::text_dim : theme::text);
        std::string cnt = plural(lib_.count_all(si), "game", "games");
        const char* pill = hid ? "Hidden" : "Shown";
        int pw = g_->text_width(pill, Font::Semi, 12) + 24;
        g_->round_rect(x + w - 14 - pw, y + 8, pw, 22, 11, hid ? theme::line : theme::accent);
        g_->text(pill, Font::Semi, 12, x + w - 14 - pw / 2, y + 11, hid ? theme::text_dim : Color::hex(0x0D0E1A),
                 Align::Center);
        g_->text(cnt, Font::Body, 14, x + w - 28 - pw, y + 10, theme::text_dim, Align::Right);
    }
    if (int(v.items.size()) > rows) {
        int track = rows * (h + gap) - gap;
        int bar = std::max(24, track * rows / int(v.items.size()));
        int pos = (track - bar) * v.top / std::max(1, int(v.items.size()) - rows);
        g_->round_rect(x + w + 6, top + pos, 4, bar, 2, theme::line);
    }
    draw_help({{"A", lib_.hidden(v.items[v.sel]) ? "Show" : "Hide"}, {"B", "Back"}});
}

// ---------------------------------------------------------------------------
// Cores. Settings > Library > Cores picks the core each system's games use;
// Apps > Cores starts any core with nothing loaded.
// ---------------------------------------------------------------------------

namespace {
std::string core_label(const CoreFile& c) {
    std::string where = c.folder == "_Unstable" ? "Test build" : c.folder.rfind("_Alternative", 0) == 0 ? "Alternative" : "";
    std::string d = c.date.empty() ? "" : c.date;
    if (!where.empty() && !d.empty()) return where + " \xC2\xB7 " + d;
    return where.empty() ? d : where;
}
}  // namespace

void App::open_cores() {
    View v{Screen::Cores};
    for (int i = 0; i < int(Library::systems().size()); ++i)
        if (!Library::systems()[i].arcade && (lib_.count_all(i) > 0 || !lib_.cores_for(i).empty())) v.items.push_back(i);
    if (v.items.empty()) {
        show_message("No cores yet", "Spark didn\xE2\x80\x99t find any cores on the SD card. To install them, run update_all "
                                     "from the Scripts menu in MiSTer\xE2\x80\x99s own menu (press Home).");
        return;
    }
    core_focus_ = false;
    push(v);
}

void App::handle_cores(Button b) {
    View& v = top();
    const int n = int(v.items.size()), rows = 8;
    int si = v.items[v.sel];
    const std::string& id = Library::systems()[si].id;
    if (core_focus_) {
        const int m = int(core_list_.size()) + 1, crows = 7;  // row 0: newest (automatic)
        switch (b) {
            case Button::B:
            case Button::Left: core_focus_ = false; return;
            case Button::Up: core_sel_ = (core_sel_ + m - 1) % m; break;
            case Button::Down: core_sel_ = (core_sel_ + 1) % m; break;
            case Button::A:
                if (core_sel_ == 0) settings_.cores.erase(id);
                else settings_.cores[id] = core_list_[core_sel_ - 1].rel;
                settings_.save(p_.spark_dir());
                lib_.set_core_choices(settings_.cores);
                std::fprintf(stderr, "spark: cores: %s uses %s\n", id.c_str(),
                             core_sel_ ? core_list_[core_sel_ - 1].rel.c_str() : "the newest core");
                core_focus_ = false;
                return;
            default: return;
        }
        if (core_sel_ < core_top_) core_top_ = core_sel_;
        if (core_sel_ >= core_top_ + crows) core_top_ = core_sel_ - crows + 1;
        return;
    }
    switch (b) {
        case Button::B: pop(); return;
        case Button::Up: v.sel = (v.sel + n - 1) % n; break;
        case Button::Down: v.sel = (v.sel + 1) % n; break;
        case Button::X:
            settings_.cores.erase(id);
            settings_.save(p_.spark_dir());
            lib_.set_core_choices(settings_.cores);
            return;
        case Button::A:
        case Button::Right: {
            core_list_ = lib_.cores_for(si);
            if (core_list_.empty()) {
                show_message("No " + Library::systems()[si].name + " core",
                             "Spark didn\xE2\x80\x99t find a core for this system. To install it, run update_all from the "
                             "Scripts menu in MiSTer\xE2\x80\x99s own menu (press Home).");
                return;
            }
            std::string cur = lib_.chosen_core(si);
            core_sel_ = 0;
            for (int i = 0; i < int(core_list_.size()); ++i)
                if (core_list_[i].rel == cur) core_sel_ = i + 1;
            core_top_ = std::max(0, core_sel_ - 6);
            core_focus_ = true;
            return;
        }
        default: return;
    }
    if (v.sel < v.top) v.top = v.sel;
    if (v.sel >= v.top + rows) v.top = v.sel - rows + 1;
}

void App::draw_cores() {
    View& v = top();
    const auto& systems = Library::systems();
    int chosen = 0;
    for (int i : v.items) chosen += !lib_.chosen_core(i).empty();
    draw_header("Cores", chosen ? std::to_string(chosen) + " chosen" : "Newest for all");
    // Left: systems, with the core each one uses.
    const int rows = 8, h = 40, gap = 4, top = 74, x = 24, w = 262;
    for (int r = 0; r < rows; ++r) {
        int k = v.top + r;
        if (k >= int(v.items.size())) break;
        int si = v.items[k];
        bool sel = k == v.sel, mine = !lib_.chosen_core(si).empty();
        int y = top + r * (h + gap);
        g_->round_rect(x, y, w, h, 10, sel ? theme::panel_hi : theme::panel);
        if (sel) g_->round_frame(x, y, w, h, 10, 2, core_focus_ ? theme::line : theme::accent);
        g_->round_rect(x + 12, y + 8, 8, 8, 4, sys_color(systems[si]));
        g_->text(g_->ellipsize(systems[si].name, Font::Semi, 15, w - 40), Font::Semi, 15, x + 28, y + 2, theme::text);
        std::string use = lib_.core_in_use(si);
        use = use.empty() ? "No core found" : (mine ? "" : "Newest \xC2\xB7 ") + use.substr(use.find('/') + 1);
        g_->text(g_->ellipsize(use, Font::Body, 12, w - 40), Font::Body, 12, x + 28, y + 21,
                 mine ? theme::accent : theme::text_dim);
    }
    // Right: the cores for the highlighted system.
    int si = v.items[v.sel];
    const int rx = 298, rw = 318;
    g_->round_rect(rx, top, rw, rows * (h + gap) - gap, 12, theme::panel);
    std::vector<CoreFile> list = core_focus_ ? core_list_ : lib_.cores_for(si);
    std::string cur = lib_.chosen_core(si);
    g_->text("Cores for " + systems[si].short_name, Font::Semi, 14, rx + 16, top + 12, theme::text_dim);
    const int crows = 7, ch = 42, ctop = top + 40;
    int ctop_i = core_focus_ ? core_top_ : 0;
    for (int r = 0; r < crows; ++r) {
        int k = ctop_i + r;  // 0 = newest (automatic)
        if (k > int(list.size())) break;
        int y = ctop + r * ch;
        bool sel = core_focus_ && k == core_sel_;
        bool on = k == 0 ? cur.empty() : list[k - 1].rel == cur;
        if (sel) {
            g_->round_rect(rx + 8, y, rw - 16, ch - 4, 8, theme::panel_hi);
            g_->round_frame(rx + 8, y, rw - 16, ch - 4, 8, 2, theme::accent);
        }
        std::string name = k == 0 ? "Newest (automatic)" : list[k - 1].file;
        std::string newest = lib_.newest_core(si);
        std::string sub = k == 0 ? (newest.empty() ? "None in " + systems[si].rbf.substr(0, systems[si].rbf.find('/'))
                                                   : newest.substr(newest.find('/') + 1) + ".rbf")
                                 : core_label(list[k - 1]);
        g_->text(g_->ellipsize(name, Font::Semi, 14, rw - 70), Font::Semi, 14, rx + 20, y + 3, theme::text);
        if (!sub.empty()) g_->text(g_->ellipsize(sub, Font::Body, 12, rw - 70), Font::Body, 12, rx + 20, y + 21, theme::text_dim);
        if (on) {  // the one in use: a filled dot in a ring
            g_->round_frame(rx + rw - 42, y + 8, 22, 22, 11, 2, theme::accent);
            g_->round_rect(rx + rw - 36, y + 14, 10, 10, 5, theme::accent);
        }
    }
    if (core_focus_) draw_help({{"A", "Use this core"}, {"B", "Back"}});
    else if (!cur.empty()) draw_help({{"A", "Choose"}, {"X", "Use newest"}, {"B", "Back"}});
    else draw_help({{"A", "Choose"}, {"B", "Back"}});
}

// A chip: a square with pins on each side.
void App::draw_chip_icon(int cx, int cy, int size, Color c) {
    int body = size * 6 / 10, x = cx - body / 2, y = cy - body / 2;
    g_->round_frame(x, y, body, body, 4, std::max(2, size / 14), c);
    g_->round_rect(x + body / 3, y + body / 3, body / 3, body / 3, 2, c);
    int pin = std::max(2, size / 14), len = (size - body) / 2 - 1;
    for (int i = 0; i < 3; ++i) {
        int o = x + body * (i + 1) / 4 - pin / 2, p = y + body * (i + 1) / 4 - pin / 2;
        g_->round_rect(o, y - len - 1, pin, len, 1, c);
        g_->round_rect(o, y + body + 1, pin, len, 1, c);
        g_->round_rect(x - len - 1, p, len, pin, 1, c);
        g_->round_rect(x + body + 1, p, len, pin, 1, c);
    }
}

namespace {
const char kCoreKinds[] = {'c', 'k', 'h', 'o'};
const char* const kCoreKindNames[] = {"Computers", "Consoles", "Handhelds", "Other"};
char core_kind(const CoreFile& c) {
    if (const CoreInfo* ci = core_info(c.base)) return ci->kind;
    if (c.folder == "_Computer") return 'c';
    if (c.folder == "_Console") return 'k';
    return 'o';
}
}  // namespace

void App::open_core_browse() {
    core_list_ = lib_.all_cores();
    if (core_list_.empty()) {
        show_message("No cores yet", "Spark didn\xE2\x80\x99t find any cores on the SD card. To install them, run update_all "
                                     "from the Scripts menu in MiSTer\xE2\x80\x99s own menu (press Home).");
        return;
    }
    // Names first, so each section reads A to Z.
    std::stable_sort(core_list_.begin(), core_list_.end(), [](const CoreFile& a, const CoreFile& b) {
        const CoreInfo* x = core_info(a.base);
        const CoreInfo* y = core_info(b.base);
        std::string na = x ? x->name : a.base, nb = y ? y->name : b.base;
        for (char& ch : na) ch = char(std::tolower((unsigned char)ch));
        for (char& ch : nb) ch = char(std::tolower((unsigned char)ch));
        return na < nb;
    });
    core_tab_ = 0;
    while (core_tab_ < 3 && std::none_of(core_list_.begin(), core_list_.end(),
                                         [&](const CoreFile& c) { return core_kind(c) == kCoreKinds[core_tab_]; }))
        ++core_tab_;
    core_sel_ = core_top_ = 0;
    push(View{Screen::CoreBrowse});
}

void App::handle_core_browse(Button b) {
    std::vector<int> shown;
    for (int i = 0; i < int(core_list_.size()); ++i)
        if (core_kind(core_list_[i]) == kCoreKinds[core_tab_]) shown.push_back(i);
    const int n = int(shown.size()), cols = 4, rows = 3;
    auto tab = [&](int d) {
        for (int k = 1; k <= 4; ++k) {
            int t = (core_tab_ + d * k + 8) % 4;
            if (std::any_of(core_list_.begin(), core_list_.end(), [&](const CoreFile& c) { return core_kind(c) == kCoreKinds[t]; })) {
                core_tab_ = t;
                core_sel_ = core_top_ = 0;
                return;
            }
        }
    };
    switch (b) {
        case Button::B: pop(); return;
        case Button::L: tab(-1); return;
        case Button::R: tab(1); return;
        case Button::Left: if (n) core_sel_ = (core_sel_ + n - 1) % n; break;
        case Button::Right: if (n) core_sel_ = (core_sel_ + 1) % n; break;
        case Button::Up: if (core_sel_ >= cols) core_sel_ -= cols; break;
        case Button::Down: if (core_sel_ + cols < n) core_sel_ += cols; else if (core_sel_ / cols < (n - 1) / cols) core_sel_ = n - 1; break;
        case Button::A:
            if (n) launch_core(core_list_[shown[core_sel_]]);
            return;
        default: return;
    }
    int row = core_sel_ / cols;
    if (row < core_top_) core_top_ = row;
    if (row >= core_top_ + rows) core_top_ = row - rows + 1;
}

void App::draw_core_browse() {
    std::vector<int> shown;
    for (int i = 0; i < int(core_list_.size()); ++i)
        if (core_kind(core_list_[i]) == kCoreKinds[core_tab_]) shown.push_back(i);
    draw_header("Cores you have", plural(int(core_list_.size()), "core", "cores"));
    // Section tabs.
    int tx = 24;
    for (int t = 0; t < 4; ++t) {
        int cnt = int(std::count_if(core_list_.begin(), core_list_.end(), [&](const CoreFile& c) { return core_kind(c) == kCoreKinds[t]; }));
        if (!cnt) continue;
        std::string label = std::string(kCoreKindNames[t]) + "  " + std::to_string(cnt);
        int w = g_->text_width(label, Font::Semi, 13) + 24;
        bool on = t == core_tab_;
        g_->round_rect(tx, 66, w, 26, 13, on ? theme::accent : theme::panel);
        g_->text(label, Font::Semi, 13, tx + w / 2, 70, on ? theme::on_accent : theme::text_dim, Align::Center);
        tx += w + 8;
    }
    const int cols = 4, rows = 3, cw = 140, chh = 92, gx = 11, gy = 8, top = 102, left = 24;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            int k = (core_top_ + r) * cols + c;
            if (k >= int(shown.size())) break;
            const CoreFile& cf = core_list_[shown[k]];
            const CoreInfo* ci = core_info(cf.base);
            int x = left + c * (cw + gx), y = top + r * (chh + gy);
            bool sel = k == core_sel_;
            g_->round_rect(x, y, cw, chh, 12, sel ? theme::panel_hi : theme::panel);
            g_->round_frame(x, y, cw, chh, 12, sel ? 3 : 1, sel ? theme::accent : theme::line);
            int pw = 0, ph = 0;
            SDL_Texture* t = ci && *ci->system ? consoles_.get(p_.renderer(), ci->system, &pw, &ph) : nullptr;
            if (t) {
                double kk = std::min(double(cw - 24) / pw, 40.0 / ph);
                SDL_Rect dst{0, 0, int(pw * kk), int(ph * kk)};
                dst.x = x + (cw - dst.w) / 2;
                dst.y = y + 8 + (40 - dst.h) / 2;
                SDL_RenderCopy(p_.renderer(), t, nullptr, &dst);
            } else {
                draw_chip_icon(x + cw / 2, y + 28, 34, sel ? theme::accent : theme::text_dim);
            }
            std::string name = ci ? ci->name : cf.base;
            g_->text(g_->ellipsize(name, Font::Semi, 14, cw - 16), Font::Semi, 14, x + cw / 2, y + 52, theme::text, Align::Center);
            std::string sub = ci && *ci->maker_year ? ci->maker_year : cf.folder.substr(1);
            g_->text(g_->ellipsize(sub, Font::Body, 11, cw - 16), Font::Body, 11, x + cw / 2, y + 71, theme::text_dim, Align::Center);
        }
    // What A does.
    if (!shown.empty()) {
        const CoreFile& cf = core_list_[shown[std::min(core_sel_, int(shown.size()) - 1)]];
        g_->round_rect(24, 400, 592, 34, 10, theme::panel);
        g_->text(g_->ellipsize(cf.folder + "/" + cf.file, Font::Semi, 12, 220), Font::Semi, 12, 38, 410, theme::text);
        g_->text("Starts with nothing loaded. Press Home for its menu.", Font::Body, 12, 602, 410, theme::text_dim, Align::Right);
    }
    draw_help({{"L1/R1", "Section"}, {"A", "Start"}, {"B", "Back"}});
}

void App::launch_core(const CoreFile& c) {
    std::string err;
    std::string path = lib_.prepare_core(c, p_.temp_dir(), err);
    if (path.empty()) {
        show_message("Can\xE2\x80\x99t start this core", err);
        return;
    }
    const CoreInfo* ci = core_info(c.base);
    sync_hotkeys();
    launching_game_ = -1;
    launching_core_ = ci ? ci->name : c.base;
    std::fprintf(stderr, "spark: starting the %s core with nothing loaded (%s)\n", launching_core_.c_str(), c.rel.c_str());
    launch_log("---- the %s core, nothing loaded", launching_core_.c_str());
    {
        std::ifstream mf(path);
        std::string mgl((std::istreambuf_iterator<char>(mf)), std::istreambuf_iterator<char>());
        if (!mgl.empty()) launch_log_text("mgl: ", mgl);
    }
    push(View{Screen::Launching});
    state_since_ = Clock::now();
    for (int i = 0; i < 20; ++i) {
        draw();
        p_.present();
        SDL_Delay(16);
    }
    if (!p_.launch(path, err)) {
        pop();
        launching_core_.clear();
        show_message("Can\xE2\x80\x99t start this core", err);
        return;
    }
    top().screen = Screen::InGame;
    game_phase_ = 0;
    state_since_ = next_host_check_ = Clock::now();
}

// Which disc was played last, per game (spark/discs.txt: disc 1's path, tab,
// the disc number counted from 0).
int App::last_disc(const Game& g) {
    std::ifstream f(p_.spark_dir() + "/discs.txt");
    std::string line;
    while (std::getline(f, line)) {
        size_t tab = line.rfind('\t');
        if (tab != std::string::npos && line.compare(0, tab, g.path) == 0 && tab == g.path.size())
            return std::max(0, std::atoi(line.c_str() + tab + 1));
    }
    return -1;
}

void App::set_last_disc(const Game& g, int disc) {
    std::string path = p_.spark_dir() + "/discs.txt", out = g.path + "\t" + std::to_string(disc) + "\n";
    {
        std::ifstream f(path);
        std::string line;
        int kept = 0;
        while (std::getline(f, line) && kept < 500) {
            size_t tab = line.rfind('\t');
            if (tab == std::string::npos || line.compare(0, tab, g.path) == 0) continue;
            out += line + "\n";
            ++kept;
        }
    }
    std::ofstream o(path + ".new", std::ios::trunc);
    if (o << out) {
        o.close();
        std::rename((path + ".new").c_str(), path.c_str());
    }
}

void App::handle_disc_pick(Button b) {
    View& v = top();
    const int n = int(v.items.size());
    switch (b) {
        case Button::B: pop(); return;
        case Button::Up:
        case Button::Left: v.sel = (v.sel + n - 1) % n; break;
        case Button::Down:
        case Button::Right: v.sel = (v.sel + 1) % n; break;
        case Button::A: {
            int game = v.system, disc = v.items[v.sel];
            pop();
            launch(game, disc);
            return;
        }
        default: return;
    }
    dirty_ = true;
}

void App::draw_disc_pick() {
    View& v = top();
    const Game& g = lib_.games()[v.system];
    draw_header(g.title, Library::systems()[g.system].name);
    if (settings_.box_art && art_->get(p_.renderer(), g)) {
        draw_art(g, 24, 76, 240, 330);
    } else {  // no picture: the system's color, as in the game lists
        const System& s = Library::systems()[g.system];
        g_->round_rect(44, 150, 200, 182, 12, Color::hex(s.color));
        g_->text(s.short_name, Font::Pixel, 34, 144, 216, Color::hex(0x0D0E1A, 200), Align::Center);
    }
    const int x = 288, w = 328, h = 48, gap = 8;
    g_->text("Which disc?", Font::Semi, 20, x, 82, theme::text);
    g_->text("To change discs while you play, press Home", Font::Body, 14, x, 108, theme::text_dim);
    g_->text("and load the next one from MiSTer\xE2\x80\x99s menu.", Font::Body, 14, x, 126, theme::text_dim);
    int last = last_disc(g);
    int rows = std::min(int(v.items.size()), 4), first = std::max(0, std::min(v.sel - 2, int(v.items.size()) - rows));
    for (int r = 0; r < rows; ++r) {
        int k = first + r;
        bool sel = k == v.sel;
        int y = 160 + r * (h + gap);
        g_->round_rect(x, y, w, h, 12, sel ? theme::panel_hi : theme::panel);
        if (sel) g_->round_frame(x, y, w, h, 12, 2, theme::accent);
        g_->text("Disc " + std::to_string(k + 1), Font::Semi, 18, x + 18, y + 12, theme::text);
        if (k == last) g_->text("Played last", Font::Body, 14, x + w - 18, y + 15, theme::text_dim, Align::Right);
    }
    draw_help({{"A", "Play"}, {"B", "Back"}});
}

}  // namespace spark
