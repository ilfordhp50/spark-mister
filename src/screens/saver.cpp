// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../app_common.h"

namespace spark {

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
}  // namespace spark
