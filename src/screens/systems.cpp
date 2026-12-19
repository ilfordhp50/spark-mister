// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../app_common.h"

namespace spark {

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

// ---- Systems layouts: Carousel, Shelf, Spotlight, Stripes ----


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
}  // namespace spark
