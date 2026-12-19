// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../app_common.h"

namespace spark {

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
