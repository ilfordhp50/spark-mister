// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <deque>
#include <map>

#include "activity.h"
#include "hotkeys.h"
#include "saves.h"
#include "boxart.h"
#include "metadata.h"
#include "tgdb.h"
#include "oneretro.h"
#include "radio.h"
#include "wiki.h"
#include "consoles.h"
#include "screenlook.h"
#include "gfx.h"
#include "library.h"
#include "platform.h"
#include "settings.h"
#include "updates.h"
#include "web.h"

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
    PadSetup,   // controller setup: press each button, then try it out
    Message,    // a friendly error or info card
    Launching,  // "Starting Super Metroid"
    InGame,     // a core is running; Spark sleeps
    Returning,  // "Returning to Spark"
    Activity,   // play time: this week, most played, by system
    Hotkeys,    // in-game hotkeys: the combos, and changing them
    ArtFinder,  // pick a game's box art from names like it in the collection
    GameInfo,   // a game's details: picture, facts, description (View::system = the game)
    Search,     // an on-screen keyboard; results as you type
    Radio,      // internet radio: stations, and what's playing
    Apps,       // Apps: Radio, 1Retro
    HideSystems,  // a checklist of systems to show or hide
    DiscPick,     // "Which disc?" for a game on more than one disc (View::system = the game)
    Cores,        // Settings > Library > Cores: which core each system uses
    CoreBrowse,   // Apps > Cores: start a core with nothing loaded
    Cloud,        // Apps > 1Retro: cloud saves
    CloudLog,     // Apps > 1Retro > Recent activity
    Looks,        // Settings > Appearance > Filters: MiSTer's filters per system
};

// A row in Settings.
enum class SetRow { Wallpapers, TextSize, TimeZone, Updates, Channel, UpdateAll, Uninstall, StartWith, Theme, HomeLayout, ListView, SystemsView, ConsoleArt, ScreenLook, BootStart, BoxArt, ArtStyle, ArtRefresh, ScreenScraper, Upload, Discord, RadioInGames, Controller, ResetPads, Hotkeys, Rescan, HideSystems, Cores, Details, TheGamesDB, Wiki, SrcArtLibretro, SrcArtSS, SrcGuess, SrcMetaLibretro, SrcGamelist, Screensaver, SaverStyle, SaverGames, DetailedLog, Exit, About };

constexpr int kFavoritesList = -2;  // View::system for the Favorites list

struct Wallpaper {
    int vis = 40;                  // how much of the picture shows, 5-100 %
    SDL_Texture* tex = nullptr;    // loaded when first drawn
    bool tried = false;
};

struct View {
    View() = default;
    explicit View(Screen s) : screen(s) {}

    Screen screen = Screen::Home;
    int sel = 0;
    int top = 0;            // first visible row in lists
    int system = -1;        // Games: which system, -1 = all, kFavoritesList = favorites
    std::vector<int> items; // Games: game indexes; Systems: system indexes
    std::string title, body;  // Message
    int confirm = 0;          // Message: 0 = just OK; else what A does (App::Confirm)
    std::string yes;          // Message: label for A when confirming
    bool about = false;       // Message: Settings > About, with the author's picture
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
    void change_setting(SetRow row, Button b);
    void set_system_hidden(const std::string& id, bool hide);
    bool source_on(SetRow r) const;
    void publish_prefs();
    void handle_web_prefs();
    void reload_after_restore();
    void apply_time_zone();
    void row_text(SetRow row, std::string& label, std::string& value, std::string& about);
    void start_screen();  // what Settings > "When Spark starts" asks for
    void open_pad_setup();
    void pad_setup_tick();
    void pad_setup_input(const PadInput& in);
    void pad_setup_save();
    void pad_setup_close();
    void draw_pad_setup();
    void start_art_downloads();
    // bottom: sit the picture on the bottom edge (so a row of them lines up)
    void draw_art(const Game& g, int x, int y, int w, int h, bool bottom = false);  // fit, centred

    void push(View v);
    void pop();
    View& top() { return stack_.back(); }
    void open_games(int system);
    void open_favorites();
    void toggle_favorite();
    void open_systems();
    void show_message(const std::string& title, const std::string& body);
    void launch(int game, int disc = -1, int state_slot = 0);  // disc -1: ask, if the game has more than one
    // Starts the game and loads save state `slot` once the core is ready.
    void jump_back_in(int game, const SaveState& s);
    // The game's saves (cached; read again after each game).
    const SaveInfo& saves_for(int game);
    void refresh_saves();
    void draw_saves_box(const SaveInfo& si, int x, int y, int w, int h, int sel, bool fav);
    std::unique_ptr<SaveIndex> saves_;
    std::map<int, SaveInfo> saves_cache_;
    int pending_state_ = 0;          // a state slot to load once the game is running
    Clock::time_point state_at_;
    void handle_disc_pick(Button b);
    void load_wallpapers();
    void draw_wallpaper();
    Wallpaper theme_wall_;          // the theme's own picture (Christmas), when it has one
    std::string theme_wall_name_;
    std::map<std::string, Wallpaper> wall_vis_;  // "all", "home", "games", "settings" or a system id
    void draw_disc_pick();
    int last_disc(const Game& g);
    void set_last_disc(const Game& g, int disc);
    void leave_to_mister();

    void draw_splash();
    void draw_home();
    void draw_list();
    void draw_systems();
    void log_header();  // spark.log: version, address, screen, settings
    std::string art_sources_text();
    void apply_sources();
    std::string art_progress_text();
    int art_have_ = 0, art_total_ = 0;
    std::string sources_summary() const;  // Settings: how many pictures came from where
    std::string art_src_text_;
    double art_src_at_ = -1e9;
    void log_tick();    // spark.log: the network, and a status line every 10 minutes
    std::string net_logged_ip_;
    Clock::time_point net_checked_{}, status_logged_{};
    std::chrono::seconds status_every_{600};  // tests: SPARK_STATUS_EVERY seconds
    // Systems layouts beyond the grid and the list (Settings > Appearance).
    void draw_systems_carousel();
    void draw_systems_shelf();
    void draw_systems_spotlight();
    void draw_systems_stripes();
    bool draw_console(const std::string& id, int cx, int cy, int max_w, int max_h, uint8_t alpha = 255);
    struct SysStats {
        long long seconds = 0;    // play time on this system
        int favorites = 0;
        std::vector<int> recent;  // games played lately, newest first (up to 5)
    };
    const SysStats& sys_stats(int system);
    std::map<int, SysStats> sys_stats_;
    int sys_stats_rev_ = -1, sys_stats_favs_ = -1;
    const void* sys_stats_lib_ = nullptr;
    double sys_pos_ = 0, sys_anim_t_ = 0;  // the Carousel and Stripes slide to the selection
    double sys_slide(int n, bool wrap);
    void draw_settings();
    void draw_activity();
    void draw_radio();
    void draw_radio_icon(int cx, int cy, int size, Color c);
    void draw_apps_icon(int x, int y, int size, Color c);
    void draw_logo_decor();
    SDL_Texture* xmas_hat_ = nullptr;
    SDL_Texture* xmas_holly_ = nullptr;
    void draw_cloud_icon(int cx, int cy, int size, Color c);
    void open_radio();
    void open_cloud();
    void handle_cloud(Button b);
    void draw_cloud();
    void handle_cloud_log(Button b);
    void draw_cloud_log();
    void draw_qr(const std::string& text, int x, int y, int size);
    std::string cloud_status();
    void draw_apps();
    void handle_apps(Button b);
    void open_hide_systems();
    void open_looks();
    void handle_looks(Button b);
    void draw_looks();
    void draw_look_preview(const std::string& kind, int x, int y, int w, int h);
    ScreenLooks& looks();
    std::unique_ptr<ScreenLooks> looks_;
    std::map<std::string, SDL_Texture*> look_tex_;  // preview pictures, by kind
    std::vector<std::string> look_sections_;        // Filters: the sections the picker changes
    std::string look_for_;                          // ...and what it's for: "Super Nintendo"
    int look_sel_ = 0, look_top_ = 0;
    bool look_focus_ = false;                       // the picker is open
    void open_cores();
    void handle_cores(Button b);
    void draw_cores();
    void open_core_browse();
    void handle_core_browse(Button b);
    void draw_core_browse();
    void launch_core(const CoreFile& c);
    void draw_chip_icon(int cx, int cy, int size, Color c);
    std::vector<CoreFile> core_list_;  // Cores: the right-hand list; CoreBrowse: every core
    int core_sel_ = 0, core_top_ = 0, core_tab_ = 0;
    bool core_focus_ = false;          // Cores: the right-hand list has the cursor
    std::string launching_core_;       // a core started with nothing loaded: its name
    void draw_hide_systems();
    void handle_hide_systems(Button b);
    std::string hidden_note(const std::string& right) const;
    void draw_eq(int x, int y, int h, int bars, int bw, int gap, Color c, bool still);
    void draw_message();
    void draw_center_status(const std::string& kicker, const std::string& title, const std::string& sub);
    void draw_header(const std::string& title, const std::string& right);
    void draw_help(const std::vector<std::pair<const char*, std::string>>& hints);
    bool art_status_shown();      // something is working in the background, on a screen that shows it
    std::string status_label(std::string* name);  // what: "Box art" / "Game details", and on what
    void count_details();
    void push_live();          // the page's Home and Radio: game, radio, last played
    void handle_web_radio();   // radio buttons pressed on the upload page
    std::string np_;           // the last now-playing JSON, without its closing brace
    void publish_now_playing(int game = -1, const std::string& system_id = "", const std::string& title = "");         // details_have_ / per system, after details arrive
    int details_have_ = 0;
    bool meta_was_busy_ = false;
    std::map<std::string, std::pair<int, int>> details_by_system_;  // id -> (with details, games)
    void draw_art_status();       // "Box art · Super Metroid" at the right of the help bar
    int help_end_ = 0;            // where the last draw_help's hints ended
    Clock::time_point next_status_frame_{};
    // Network activity (Settings > Network): bytes a second in and out, the
    // last minute, read from /proc/net/dev once a second.
    struct NetRate {
        double rx = 0, tx = 0;
    };
    std::deque<NetRate> net_history_;
    long long net_rx_ = -1, net_tx_ = -1;  // totals at the last reading
    std::string net_iface_;
    Clock::time_point net_at_{};
    void sample_net();
    void draw_net_panel(int x, int y, int w, int h);

    double since(Clock::time_point t) const;

    Platform& p_;
    std::unique_ptr<Gfx> g_;
    Library lib_;
    Settings settings_;
    std::unique_ptr<BoxArt> art_;
    std::unique_ptr<Metadata> meta_;
    std::unique_ptr<Wiki> wiki_;
    std::unique_ptr<TheGamesDB> tgdb_;
    std::unique_ptr<Radio> radio_;
    std::unique_ptr<OneRetro> oneretro_;
    int oneretro_rev_ = -1;
    long cloud_second_ = 0;
    std::string radio_resume_;  // the station a game stopped, to start again after
    bool radio_status_ = false;  // the bottom-right status is the radio's
    Clock::time_point next_radio_frame_{};
    // A game's details: the gamelist.xml and libretro's, gaps filled from TheGamesDB.
    GameInfo details(const std::string& system_id, const std::string& path, bool* tgdb_found = nullptr,
                     bool* tgdb_pending = nullptr);
    int info_rows_ = 4;  // description lines on screen right now
    std::unique_ptr<WebServer> web_;
    std::unique_ptr<Updater> updater_;
    Activity activity_;
    void begin_session();
    Updater::State shown_update_ = Updater::State::Idle;
    void confirm(int what);
    void restart_spark();
    std::string web_address_;  // "http://10.0.0.60", or "" with no network
    double web_status_at_ = -1;
    bool rescan_wanted_ = false;
    const Game* web_games_data_ = nullptr;  // the games() the page's list was made from
    size_t web_games_n_ = 0;
    int web_activity_rev_ = -1;
    void start_web();
    void update_web();  // once a frame
    ConsolePictures consoles_;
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
    // A focused card whose name doesn't fit scrolls it: since when, and whether it's moving.
    int marquee_key_ = -1;
    Clock::time_point marquee_since_{};
    bool marquee_ = false;
    std::string status_scroll_name_;  // the bottom bar's scrolling name
    Clock::time_point status_scroll_since_{};
    bool status_scrolling_ = false;
    char letter_flash_ = 0;                // L2/R2 jumped to this letter...
    Clock::time_point letter_flash_until_{};  // ...shown big until then
    Clock::time_point next_marquee_frame_{};
    int home_tile_ = 0;

    // Controller setup.
    PadMaps pad_maps_;      // saved layouts
    std::string pad_id_, pad_name_;
    PadMap pad_map_;        // being made
    int pad_step_ = 0;      // index into the steps; == count: trying it out
    int pad_held_ = -1;     // input held right now (setup), for hold-to-skip
    bool pad_held_used_ = false;
    Clock::time_point pad_held_since_;
    std::vector<int> pad_lit_;  // inputs held while trying it out
    PadSticks pad_stick_;       // where the controller's sticks are, as drawn
    std::string pad_note_;      // "That's already A" etc.
    bool pad_sticks_ = true;           // draw the modern pad (else the retro one)
    SDL_Texture* pad_body_ = nullptr;  // the controller drawing's outline
    SDL_Texture* pad_back_ = nullptr;  // ...and of its back view
    unsigned pad_body_key_ = 0;        // the colours they were drawn in

    // In-game hotkeys (written into Main's button maps).
    Hotkeys hotkeys_;
    int hk_record_ = -1;            // action whose new combo is being pressed, or -1
    std::string hk_pad_;            // the controller it's pressed on
    std::vector<int> hk_down_;      // inputs held right now
    std::vector<int> hk_combo_;     // inputs held together so far
    Clock::time_point hk_since_;    // recording started (it gives up after a while)
    std::string hk_note_;           // "Hold two to four buttons together" etc.
    void sync_hotkeys();
    void hotkeys_tick();
    void handle_hotkeys(Button b);
    void handle_radio(Button b);
    void draw_hotkeys();
    // Box art finder (View::system = the game).
    void open_art_finder(int game);
    // Game details (Y on a game).
    void start_metadata();
    void open_info(int game);
    void handle_info(Button b);
    void draw_info();
    // Screensaver: after a while without a button, big box art.
    bool saver_on_ = false;
    std::chrono::seconds saver_after_{0};  // tests: SPARK_SAVER_AFTER seconds instead of the setting
    Clock::time_point last_input_ = Clock::now();
    Clock::time_point saver_next_{};
    Clock::time_point saver_since_{};        // when it came on
    Clock::time_point saver_slide_since_{};  // when this slide came on
    Clock::time_point saver_frame_{};        // next redraw while something moves
    std::vector<int> saver_games_;  // games with box art, to show in turn
    int saver_slide_ = 0;
    int saver_shown_ = -1;  // the game on screen now (A plays it), -1 if none
    bool saver_dark_ = false;  // after 30 minutes: a black screen
    std::string saver_style_now() const;
    void saver_start();
    void draw_saver();
    void draw_home_hero();
    void handle_home_hero(Button b);
    void draw_tile_icon(int i, int ix, int iy, Color ic);
    void draw_list_covers();
    void draw_saver_slideshow();
    void draw_saver_wall();
    void draw_saver_clock();
    void draw_saver_radio(int x, int y, int w);  // the station and song, while the radio plays
    void open_search();
    void handle_search(Button b);
    void draw_search();
    void update_search();
    std::string search_q_;
    int search_key_ = 14;            // the key the frame is on (row * 10 + column)
    std::vector<int> search_hits_;   // game indexes, best first
    std::vector<std::string> info_lines_;  // the description, wrapped
    int info_lines_game_ = -1;
    void handle_art_finder(Button b);
    void draw_art_finder();
    int art_find_rev_ = -1;
    bool art_find_has_ = false;   // the game has a picture now
    bool art_find_anim_ = false;  // something on it is loading
    void hotkeys_record_end();

    // Launch / return cycle.
    int launching_game_ = -1;
    int offscreen_checks_ = 0;
    int game_phase_ = 0;  // 0 = waiting for the core to start, 1 = waiting for the menu
    Clock::time_point started_;
    Clock::time_point state_since_;
    Clock::time_point next_host_check_;
};

}  // namespace spark
