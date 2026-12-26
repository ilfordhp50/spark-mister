// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../app_common.h"

namespace spark {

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
        case SetRow::ConsoleArt:
            settings_.console_art = settings_.console_art == "lines" ? "photos" : "lines";
            consoles_.set_lines(settings_.console_art == "lines");
            settings_.save(p_.spark_dir());
            break;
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
        case SetRow::ScreenLook:
            if (b == Button::A) open_looks();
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
                                       " without box art, including ones not found before. Games already checked "
                                       "aren\xE2\x80\x99t asked about again.\nWatch the bottom of the screen to see it working."
                                 : std::string("Every game already has box art."));
            break;
        }
        case SetRow::Exit:
            if (b == Button::A) leave_to_mister();
            break;
        case SetRow::About:
            if (b == Button::A) {
                View v{Screen::Message};
                v.title = "Spark " + pretty_version(SPARK_VERSION);
                v.body = "A games-first front end for MiSTer.\nFree software under the GPL-3.0.\n"
                         "github.com/ilfordhp50/spark-mister";
                v.about = true;
                push(v);
            }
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

// "1,234 of 2,803 (44%), about 12 min left"
std::string App::art_progress_text() {
    int done = 0, total = 0, left = -1;
    art_->progress(&done, &total, &left);
    if (total <= 0) return "getting started";
    std::string t = group_digits(done) + " of " + group_digits(total) + " (" + std::to_string(100 * done / total) + "%)";
    if (art_->paused()) return t + ", paused while a game runs";
    if (int w = art_->waiting_secs())
        return t + ", ScreenScraper is busy so Spark is waiting " +
               (w < 90 ? std::string("a minute") : std::to_string((w + 30) / 60) + " min") + " before asking again";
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
        case SetRow::ConsoleArt:
            label = "Console pictures";
            value = settings_.console_art == "lines" ? "Line art" : "Photos";
            about = settings_.console_art == "lines"
                        ? "Drawings of each console and its controller, in your theme's color. By MinUIfied."
                        : "Photos of each console.";
            break;
        case SetRow::ScreenLook:
            label = "Filters";
            value = "Choose";
            about = "Scanlines, CRT and handheld looks for your games, using MiSTer\xE2\x80\x99s own filters. Press A to choose one for each system.";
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
                long when = 0;
                std::string stopped;
                art_->last_round(&when, &stopped);
                std::string last;
                if (when > 0) {
                    time_t t = time_t(when);
                    struct tm tmv;
                    localtime_r(&t, &tmv);
                    char buf[40];
                    std::strftime(buf, sizeof buf, "%e %b, %H:%M", &tmv);
                    std::string at = buf[0] == ' ' ? buf + 1 : buf;
                    last = stopped.empty() ? " Every game was checked (" + at + ")."
                                           : " The last check stopped early (" + at + "): " + stopped + ".";
                }
                about = art_total_ ? group_digits(art_have_) + " of " + group_digits(art_total_) + " games have box art (" +
                                         std::to_string(100 * art_have_ / art_total_) + "%)." + last +
                                         " Press A to look for the rest."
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
}  // namespace spark
