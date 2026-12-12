// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "gfx.h"
#include "library.h"
#include "platform.h"
#include "settings.h"

#include <csignal>

#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace spark {

// Set from a signal handler (another Spark taking over, or Ctrl+C): the
// main loop ends and the screen is handed back cleanly.
extern volatile std::sig_atomic_t g_stop_requested;

enum class Screen {
    Splash,     // logo while the library is scanned; B here = safe mode
    Home,       // Continue playing + All games / Systems / Favorites / Settings
    Systems,
    Games,      // one system, or all games
    Settings,
    Message,    // a friendly error or info card
    Launching,  // "Starting Super Metroid"
    InGame,     // a core is running; Spark sleeps
    Returning,  // "Returning to Spark"
};

constexpr int kFavoritesList = -2;  // View::system for the Favorites list

struct View {
    View() = default;
    explicit View(Screen s) : screen(s) {}

    Screen screen = Screen::Home;
    int sel = 0;
    int top = 0;            // first visible row in lists
    int system = -1;        // Games: which system, -1 = all, kFavoritesList = favorites
    std::vector<int> items; // Games: game indexes; Systems: system indexes
    std::string title, body;  // Message
};

class App {
public:
    App(Platform& platform, bool fast_start);
    ~App();
    // Runs until the player leaves Spark. Returns the process exit code.
    int run();

private:
    using Clock = std::chrono::steady_clock;

    void start_scan();
    void handle(Button b);
    void tick();
    void draw();

    void handle_home(Button b);
    void handle_list(Button b);
    void handle_settings(Button b);
    void start_screen();  // what Settings > "When Spark starts" asks for

    void push(View v);
    void pop();
    View& top() { return stack_.back(); }
    void open_games(int system);
    void open_favorites();
    void toggle_favorite();
    void open_systems();
    void show_message(const std::string& title, const std::string& body);
    void launch(int game);
    void leave_to_mister();

    void draw_splash();
    void draw_home();
    void draw_list();
    void draw_settings();
    void draw_message();
    void draw_center_status(const std::string& kicker, const std::string& title, const std::string& sub);
    void draw_header(const std::string& title, const std::string& right);
    void draw_help(const std::vector<std::pair<const char*, std::string>>& hints);

    double since(Clock::time_point t) const;

    Platform& p_;
    std::unique_ptr<Gfx> g_;
    Library lib_;
    Settings settings_;
    std::thread scan_thread_;
    std::vector<View> stack_;
    bool running_ = true;
    bool dirty_ = true;
    bool fast_start_ = false;
    bool scan_logged_ = false;
    bool have_cache_ = false;  // games() came from games.cache; a scan refreshes it
    int exit_code_ = 0;

    // Home focus: area 0 = Continue playing row, 1 = the four tiles.
    int home_area_ = 1;
    int home_card_ = 0;
    int home_tile_ = 0;

    // Launch / return cycle.
    int launching_game_ = -1;
    int offscreen_checks_ = 0;
    int game_phase_ = 0;  // 0 = waiting for the core to start, 1 = waiting for the menu
    Clock::time_point started_;
    Clock::time_point state_since_;
    Clock::time_point next_host_check_;
};

}  // namespace spark
