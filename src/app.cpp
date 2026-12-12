// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "app.h"

#include <algorithm>
#include <cstdio>

namespace spark {

volatile std::sig_atomic_t g_stop_requested = 0;

namespace {

constexpr int kRowH = 42;
constexpr int kListTop = 72;
constexpr int kListRows = 8;
constexpr int kHelpY = 440;
constexpr double kSplashMin = 1.5;      // seconds the splash stays up (safe-mode window)
constexpr double kCoreStartTimeout = 20;  // seconds to wait for Main to load a core
constexpr double kReturnPause = 0.8;

const char* kTiles[4] = {"All games", "Systems", "Favorites", "Settings"};
const char* kSettings[3] = {"Rescan games", "Exit to MiSTer menu", "About Spark"};

std::string plural(int n, const char* one, const char* many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

}  // namespace

App::App(Platform& platform, bool fast_start) : p_(platform), lib_(platform.root), fast_start_(fast_start) {}

App::~App() {
    if (scan_thread_.joinable()) scan_thread_.join();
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

    lib_.load_recent(p_.spark_dir());
    lib_.load_favorites(p_.spark_dir());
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
            else if (e.down) handle(e.button);
        }
        tick();

        Screen s = top().screen;
        bool animating = s == Screen::Splash || s == Screen::Launching || s == Screen::Returning;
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
            show_message("No games yet", "Spark looks for games in " + p_.games_dir() +
                                             "\n(one folder per system, like games/SNES).");
        else
            show_message("No " + Library::systems()[system].name + " games",
                         "Put games in " + p_.games_dir() + "/" + Library::systems()[system].folders[0] + ".");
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
    if (v.items.empty()) {
        show_message("No games yet", "Spark looks for games in " + p_.games_dir() +
                                         "\n(one folder per system, like games/SNES).");
        return;
    }
    push(v);
}

void App::launch(int game) {
    const Game& g = lib_.games()[game];
    std::string err;
    std::string path = lib_.prepare_launch(g, p_.temp_dir(), err);
    if (path.empty()) {
        show_message("Can't start this game", err);
        return;
    }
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
        pop();
        show_message("Can't start this game", err);
        return;
    }
    top().screen = Screen::InGame;
    game_phase_ = 0;
    state_since_ = next_host_check_ = Clock::now();
}

void App::leave_to_mister() {
    p_.exit_to_mister_menu();
    running_ = false;
}

// ---------------------------------------------------------------------------
// Per-frame logic
// ---------------------------------------------------------------------------

void App::tick() {
    View& v = top();
    // Take a finished scan, but only where no list of games is on screen
    // (lists hold indexes into games()).
    Screen s = v.screen;
    if (!lib_.scanning() && (s == Screen::Splash || s == Screen::Home || s == Screen::Settings ||
                             s == Screen::Message)) {
        bool first = !scan_logged_;
        bool changed = lib_.apply_scan();
        if (first) {
            scan_logged_ = true;
            std::fprintf(stderr, "spark: found %d games in %.1fs%s\n", int(lib_.games().size()), since(started_),
                         have_cache_ ? (changed ? " (the list changed)" : " (no change)") : "");
        }
        if (changed || first) lib_.save_cache(p_.spark_dir());
        if (changed) {
            int n = int(lib_.recent().size());
            if (home_card_ >= n) home_card_ = std::max(0, n - 1);
            if (n == 0) home_area_ = 1;
            dirty_ = true;
        }
    }
    switch (v.screen) {
        case Screen::Splash:
            if ((have_cache_ || !lib_.scanning()) && (fast_start_ || since(started_) >= kSplashMin)) {
                v.screen = Screen::Home;
                auto recent = lib_.recent();
                home_area_ = recent.empty() ? 1 : 0;
                home_card_ = home_tile_ = 0;
                dirty_ = true;
            }
            break;

        case Screen::InGame: {
            if (Clock::now() < next_host_check_) break;
            next_host_check_ = Clock::now() + std::chrono::milliseconds(500);
            HostState h = p_.host_state();
            if (game_phase_ == 0) {
                if (h == HostState::Game) {
                    game_phase_ = 1;
                } else if (launching_game_ >= 0 && since(state_since_) > kCoreStartTimeout) {
                    // Main never left the menu: the load failed.
                    std::string err;
                    p_.reclaim_screen(err);
                    pop();
                    show_message("The game didn't start",
                                 "MiSTer didn't load the core. Check that the core and any BIOS files are installed.");
                }
            } else if (h == HostState::Menu && game_phase_ == 1) {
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
                push(View{Screen::InGame});
                game_phase_ = 0;  // waiting for a game to start; no time limit
                state_since_ = Clock::now();
                break;
            }
            // A core was started some other way while Spark was up.
            if (p_.host_state() == HostState::Game) {
                launching_game_ = -1;
                push(View{Screen::InGame});
                game_phase_ = 1;
                state_since_ = Clock::now();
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
        case Screen::Message:
            if (b == Button::A || b == Button::B) pop();
            break;
        default:
            break;  // Launching / InGame / Returning ignore input
    }
}

void App::handle_home(Button b) {
    auto recent = lib_.recent();
    int cards = std::min<int>(3, int(recent.size()));
    if (home_area_ == 0 && cards == 0) home_area_ = 1;

    if (home_area_ == 0) {
        switch (b) {
            case Button::Left: home_card_ = std::max(0, home_card_ - 1); break;
            case Button::Right: home_card_ = std::min(cards - 1, home_card_ + 1); break;
            case Button::Down: home_area_ = 1; home_tile_ = std::min(1, home_card_ * 2 / 3); break;
            case Button::A: launch(recent[home_card_]); break;
            default: break;
        }
        return;
    }
    switch (b) {
        case Button::Left: if (home_tile_ % 2 == 1) --home_tile_; break;
        case Button::Right: if (home_tile_ % 2 == 0) ++home_tile_; break;
        case Button::Up:
            if (home_tile_ >= 2) home_tile_ -= 2;
            else if (cards > 0) { home_area_ = 0; home_card_ = std::min(cards - 1, home_tile_ == 0 ? 0 : cards - 1); }
            break;
        case Button::Down: if (home_tile_ < 2) home_tile_ += 2; break;
        case Button::A:
            switch (home_tile_) {
                case 0: open_games(-1); break;
                case 1: open_systems(); break;
                case 2: open_favorites(); break;
                case 3: push(View{Screen::Settings}); break;
            }
            break;
        default: break;
    }
}

void App::handle_list(Button b) {
    View& v = top();
    int n = int(v.items.size());
    switch (b) {
        case Button::Up: v.sel = v.sel > 0 ? v.sel - 1 : n - 1; break;
        case Button::Down: v.sel = v.sel < n - 1 ? v.sel + 1 : 0; break;
        case Button::Left:
        case Button::L: v.sel = std::max(0, v.sel - kListRows); break;
        case Button::Right:
        case Button::R: v.sel = std::min(n - 1, v.sel + kListRows); break;
        case Button::B: pop(); return;
        case Button::X:
        case Button::Y:  // pads differ in which top button Main sends as Space or Tab
            if (v.screen == Screen::Games) toggle_favorite();
            return;
        case Button::A:
            if (v.screen == Screen::Systems) open_games(v.items[v.sel]);
            else launch(v.items[v.sel]);
            return;
        default: break;
    }
    if (v.sel < v.top) v.top = v.sel;
    if (v.sel >= v.top + kListRows) v.top = v.sel - kListRows + 1;
}

void App::handle_settings(Button b) {
    View& v = top();
    switch (b) {
        case Button::Up: v.sel = std::max(0, v.sel - 1); break;
        case Button::Down: v.sel = std::min(2, v.sel + 1); break;
        case Button::B: pop(); break;
        case Button::A:
            if (v.sel == 0) {
                start_scan();
                scan_thread_.join();
                if (lib_.apply_scan()) lib_.save_cache(p_.spark_dir());
                show_message("Games rescanned", "Found " + plural(int(lib_.games().size()), "game", "games") + ".");
            } else if (v.sel == 1) {
                leave_to_mister();
            } else {
                show_message("Spark " SPARK_VERSION,
                             "A games-first front end for MiSTer.\nFree software under the GPL-3.0.\n"
                             "github.com/ilfordhp50/spark-mister");
            }
            break;
        default: break;
    }
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

void App::draw() {
    g_->clear(theme::bg);
    switch (top().screen) {
        case Screen::Splash: draw_splash(); break;
        case Screen::Home: draw_home(); break;
        case Screen::Systems:
        case Screen::Games: draw_list(); break;
        case Screen::Settings: draw_settings(); break;
        case Screen::Message: draw_message(); break;
        case Screen::Launching:
        case Screen::InGame: {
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
}

void App::draw_home() {
    // Header: the Spark mark.
    g_->spark_icon(40, 37, 26, theme::accent);
    g_->text("SPARK", Font::Pixel, 24, 60, 21, theme::text);
    g_->text(plural(int(lib_.games().size()), "game", "games"), Font::Semi, 16, kScreenW - 28, 29,
             theme::text_dim, Align::Right);

    // Continue playing.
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
        Color band = Color::hex(sys.color);
        g_->round_rect(x, cy, cw, 96, 14, band);
        g_->rect(x, cy + 82, cw, 14, band);
        g_->text(sys.short_name, Font::Pixel, 30, x + cw / 2, cy + 28, Color::hex(0x0D0E1A, 200), Align::Center);
        g_->text(gm.title, Font::Semi, 18, x + 14, cy + 108, theme::text, Align::Left, cw - 28);
        g_->text(sys.name, Font::Body, 16, x + 14, cy + 136, theme::text_dim, Align::Left, cw - 28);
    }

    // The four tiles.
    const int tw = 282, th = 60, ty = 294;
    for (int i = 0; i < 4; ++i) {
        int x = 28 + (i % 2) * (tw + 20), y = ty + (i / 2) * (th + 14);
        bool focus = home_area_ == 1 && home_tile_ == i;
        if (focus) g_->round_frame(x - 5, y - 5, tw + 10, th + 10, 16, 3, theme::accent);
        g_->round_rect(x, y, tw, th, 12, focus ? theme::panel_hi : theme::panel);

        // Little icons, drawn rather than loaded.
        int ix = x + 18, iy = y + 16;
        Color ic = focus ? theme::accent : theme::text_dim;
        switch (i) {
            case 0:
                for (int k = 0; k < 3; ++k) g_->round_rect(ix, iy + 3 + k * 9, 28, 5, 2, ic);
                break;
            case 1:
                for (int k = 0; k < 4; ++k) g_->round_rect(ix + (k % 2) * 15, iy + (k / 2) * 15, 12, 12, 3, ic);
                break;
            case 2: g_->spark_icon(ix + 14, iy + 14, 30, ic); break;
            case 3:
                g_->round_frame(ix + 3, iy + 3, 22, 22, 11, 5, ic);
                g_->round_rect(ix + 11, iy + 11, 6, 6, 3, ic);
                break;
        }
        g_->text(kTiles[i], Font::Semi, 21, x + 62, y + (th - g_->line_height(Font::Semi, 21)) / 2, theme::text);
        std::string right;
        if (i == 0) right = std::to_string(lib_.games().size());
        if (i == 1) {
            int n = 0;
            for (int s = 0; s < int(Library::systems().size()); ++s) n += lib_.count_for(s) > 0;
            right = std::to_string(n);
        }
        if (i == 2 && lib_.favorite_count() > 0) right = std::to_string(lib_.favorite_count());
        if (!right.empty())
            g_->text(right, Font::Semi, 17, x + tw - 18, y + (th - g_->line_height(Font::Semi, 17)) / 2,
                     theme::text_faint, Align::Right);
    }

    draw_help({{"A", "Select"}});
    g_->text("v" SPARK_VERSION, Font::Body, 16, kScreenW - 24, kHelpY + 10, theme::text_faint, Align::Right);
}

void App::draw_list() {
    View& v = top();
    const auto& systems = Library::systems();
    bool sys_list = v.screen == Screen::Systems;
    std::string title = sys_list                       ? "Systems"
                        : v.system == kFavoritesList ? "Favorites"
                        : v.system < 0               ? "All games"
                                                     : systems[v.system].name;
    draw_header(title, sys_list ? plural(int(v.items.size()), "system", "systems")
                                : plural(int(v.items.size()), "game", "games"));

    for (int row = 0; row < kListRows && v.top + row < int(v.items.size()); ++row) {
        int i = v.top + row;
        int y = kListTop + row * kRowH;
        bool sel = i == v.sel;
        if (sel) {
            g_->round_rect(20, y, 590, kRowH - 4, 10, theme::panel_hi);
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
            int right_edge = 596;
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

    // Scroll bar.
    int n = int(v.items.size());
    if (n > kListRows) {
        int track = kListRows * kRowH - 4;
        int h = std::max(24, track * kListRows / n);
        int y = kListTop + (track - h) * v.top / std::max(1, n - kListRows);
        g_->round_rect(626, kListTop, 4, track, 2, theme::line);
        g_->round_rect(626, y, 4, h, 2, theme::text_faint);
    }

    if (sys_list) draw_help({{"A", "Open"}, {"B", "Back"}});
    else {
        bool fav = !v.items.empty() && lib_.is_favorite(lib_.games()[v.items[v.sel]]);
        draw_help({{"A", "Play"}, {"B", "Back"}, {"X", fav ? "Unfavorite" : "Favorite"}, {"R", "Page"}});
    }
}

void App::draw_settings() {
    View& v = top();
    draw_header("Settings", "");
    for (int i = 0; i < 3; ++i) {
        int y = kListTop + 8 + i * 56;
        bool sel = v.sel == i;
        g_->round_rect(20, y, 600, 48, 12, sel ? theme::panel_hi : theme::panel);
        if (sel) g_->round_frame(20, y, 600, 48, 12, 2, theme::accent);
        g_->text(kSettings[i], Font::Semi, 20, 40, y + (48 - g_->line_height(Font::Semi, 20)) / 2,
                 sel ? theme::text : theme::text_dim);
    }
    g_->text("More settings arrive in Stage 2: themes, box art, controller setup.", Font::Body, 16, 28, 270,
             theme::text_faint);
    draw_help({{"A", "Select"}, {"B", "Back"}});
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
    draw_help({{"A", "OK"}});
}

void App::draw_center_status(const std::string& kicker, const std::string& title, const std::string& sub) {
    g_->spark_icon(kScreenW / 2, 150, 40, theme::accent);
    g_->text(kicker, Font::Semi, 17, kScreenW / 2, 196, theme::accent, Align::Center, 560);
    g_->text(title, Font::Heavy, 30, kScreenW / 2, 224, theme::text, Align::Center, 580);
    if (!sub.empty()) g_->text(sub, Font::Body, 18, kScreenW / 2, 276, theme::text_dim, Align::Center, 580);
}

}  // namespace spark
