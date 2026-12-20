// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#include "pictures.h"
#include "app_common.h"

namespace spark {

volatile std::sig_atomic_t g_stop_requested = 0;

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
    saves_ = std::make_unique<SaveIndex>(p_.root);
    saves_->refresh();
    art_ = std::make_unique<BoxArt>(p_.spark_dir());
    meta_ = std::make_unique<Metadata>(p_.spark_dir());
    wiki_ = std::make_unique<Wiki>(p_.spark_dir());
    tgdb_ = std::make_unique<TheGamesDB>(p_.spark_dir());
    radio_ = std::make_unique<Radio>(p_.spark_dir());
    oneretro_ = std::make_unique<OneRetro>(p_.root, p_.spark_dir());
    if (oneretro_->installed()) oneretro_->refresh();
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

void App::launch(int game, int disc, int state_slot) {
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
    pending_state_ = state_slot;
    if (state_slot) launch_log("then loading save state %d", state_slot);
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
    // 1Retro: poll a link code, and redraw when something changed (or each second for the countdown).
    oneretro_->tick();
    if (oneretro_->revision() != oneretro_rev_) {
        oneretro_rev_ = oneretro_->revision();
        dirty_ = true;
    }
    if (top().screen == Screen::Cloud && long(std::time(nullptr)) != cloud_second_) {
        cloud_second_ = long(std::time(nullptr));
        dirty_ = true;
    }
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
            refresh_saves();  // indexes into games() changed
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
                    if (pending_state_) {
                        // The core loads the game (and its save states) after it
                        // starts: CD systems take longer.
                        int ms = 5000;
                        if (launching_game_ >= 0 && launching_game_ < int(lib_.games().size())) {
                            const std::string& id = Library::systems()[lib_.games()[launching_game_].system].id;
                            if (id == "PSX" || id == "Saturn" || id == "MegaCD" || id == "TGFX16CD" || id == "NeoGeoCD")
                                ms = 10000;
                        }
                        if (const char* t = std::getenv("SPARK_STATE_DELAY_MS")) ms = std::atoi(t);  // tests
                        state_at_ = Clock::now() + std::chrono::milliseconds(ms);
                    }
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
            } else if (pending_state_ && h == HostState::Game && Clock::now() >= state_at_) {
                int slot = pending_state_;
                pending_state_ = 0;
                bool ok = p_.load_state(slot);
                launch_log("loading save state %d: %s", slot, ok ? "key pressed" : "couldn\xE2\x80\x99t press the key");
            } else if (h == HostState::Menu && game_phase_ == 1) {
                pending_state_ = 0;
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
                refresh_saves();  // the game may have saved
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
        case Screen::Cloud:
            handle_cloud(b);
            break;
        case Screen::CloudLog:
            handle_cloud_log(b);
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
// Drawing
// ---------------------------------------------------------------------------

void App::draw() {
    if (saver_on_) return draw_saver();
    g_->clear(theme::bg);
    draw_wallpaper();
    consoles_.set_lines(settings_.console_art == "lines");
    consoles_.set_tint(theme::accent.r, theme::accent.g, theme::accent.b);
    switch (top().screen) {
        case Screen::Splash: draw_splash(); break;
        case Screen::Home: draw_home(); break;
        case Screen::Systems:
        case Screen::Games: draw_list(); break;
        case Screen::Settings: draw_settings(); break;
        case Screen::Activity: draw_activity(); break;
        case Screen::Radio: draw_radio(); break;
        case Screen::Cloud: draw_cloud(); break;
        case Screen::CloudLog: draw_cloud_log(); break;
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
    if (theme::decor & theme::kDecorLights) {
        Screen sc = top().screen;
        if (sc != Screen::Splash && sc != Screen::Launching && sc != Screen::InGame && sc != Screen::Returning)
            g_->lights(kScreenW);
    }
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
    if (theme::decor & theme::kDecorLights) g_->icicles(0, kHelpY + 1, kScreenW, 10);
    if (theme::decor & theme::kDecorSnow) g_->snow_cap(0, kHelpY, kScreenW, kScreenH - kHelpY);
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
            if (int w = art_->waiting_secs()) {
                *name = w < 90 ? "trying again in a minute" : "trying again in " + std::to_string((w + 30) / 60) + " min";
                return "ScreenScraper is busy" + pct;
            }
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
        case Screen::Cloud: return "1retro";
        case Screen::CloudLog: return "1retro-activity";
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
    if (!settings_.wallpapers) return;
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
    // No picture of the player's own here: a theme can bring one (Christmas).
    std::string name = theme_picture(settings_.theme);
    if (name != theme_wall_name_) {
        if (theme_wall_.tex) SDL_DestroyTexture(theme_wall_.tex);
        theme_wall_ = Wallpaper{};
        theme_wall_name_ = name;
    }
    if (name.empty()) return;
    if (!theme_wall_.tex && !theme_wall_.tried) {
        theme_wall_.tried = true;
        const uint8_t* data = nullptr;
        size_t size = 0;
        int iw = 0, ih = 0, n = 0;
        if (picture(name, &data, &size))
            if (unsigned char* px = stbi_load_from_memory(data, int(size), &iw, &ih, &n, 4)) {
                if (iw == kScreenW && ih == kScreenH) {
                    theme_wall_.tex = SDL_CreateTexture(p_.renderer(), SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, iw, ih);
                    if (theme_wall_.tex) {
                        SDL_UpdateTexture(theme_wall_.tex, nullptr, px, iw * 4);
                        SDL_SetTextureBlendMode(theme_wall_.tex, SDL_BLENDMODE_BLEND);
                    }
                }
                stbi_image_free(px);
            }
    }
    if (!theme_wall_.tex) return;
    SDL_SetTextureAlphaMod(theme_wall_.tex, Uint8(45 * 255 / 100));
    SDL_RenderCopy(p_.renderer(), theme_wall_.tex, nullptr, nullptr);
}

void App::draw_message() {
    View& v = top();
    int y = 196;
    if (v.about) {  // Settings > About: the author's picture and name, then the text
        g_->round_rect(60, 40, 520, 386, 18, theme::panel);
        g_->text(v.title, Font::Heavy, 26, kScreenW / 2, 62, theme::text, Align::Center, 480);
        if (!about_pic_) {
            const uint8_t* data = nullptr;
            size_t size = 0;
            int iw = 0, ih = 0, n = 0;
            if (picture("about-photo", &data, &size))
                if (unsigned char* px = stbi_load_from_memory(data, int(size), &iw, &ih, &n, 4)) {
                    about_pic_ = SDL_CreateTexture(p_.renderer(), SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, iw, ih);
                    if (about_pic_) {
                        SDL_UpdateTexture(about_pic_, nullptr, px, iw * 4);
                        SDL_SetTextureBlendMode(about_pic_, SDL_BLENDMODE_BLEND);
                    }
                    stbi_image_free(px);
                }
        }
        if (about_pic_) {
            SDL_Rect d{kScreenW / 2 - 60, 106, 120, 120};
            SDL_RenderCopy(p_.renderer(), about_pic_, nullptr, &d);
        }
        g_->text("ilfordhp5", Font::Semi, 18, kScreenW / 2, 236, theme::accent, Align::Center);
        y = 288;
    } else {
        g_->round_rect(60, 110, 520, 240, 18, theme::panel);
        g_->text(v.title, Font::Heavy, 26, kScreenW / 2, 140, theme::text, Align::Center, 480);
    }
    // Body: split on newlines, then wrap long lines by words.
    size_t start = 0;
    while (start <= v.body.size() && y < (v.about ? 400 : 330)) {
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

}  // namespace spark
