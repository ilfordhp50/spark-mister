// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../app_common.h"

namespace spark {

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
            if (!t && ci && consoles_.lines()) t = consoles_.get(p_.renderer(), ci->base, &pw, &ph);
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
}  // namespace spark
