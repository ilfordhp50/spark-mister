// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../app_common.h"

namespace spark {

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
            case Button::X:
                if (const SaveState* s = saves_for(recent[home_card_]).newest()) jump_back_in(recent[home_card_], *s);
                break;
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
            case Button::X:
                if (const SaveState* s = saves_for(recent[home_card_]).newest()) jump_back_in(recent[home_card_], *s);
                break;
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
    if (theme::decor & theme::kDecorIcons) g_->snow_lumps(ix + 1, iy + 1, 27);
}

// Christmas 3 and 4: a Santa hat on the Spark mark and holly after the name.
void App::draw_logo_decor() {
    if (!(theme::decor & theme::kDecorIcons)) return;
    const int cx = 40, cy = 39;
    if (!xmas_hat_)
        xmas_hat_ = g_->shape({{3, 24}, {25, 24}, {30, 6}, {16, 10}}, 34, 30, Color::hex(0xD62434), Color::hex(0xD62434), 0);
    if (!xmas_holly_) {
        std::vector<std::vector<SDL_FPoint>> leaves;
        for (int ang : {-35, 35}) {
            double a = ang * M_PI / 180;
            std::vector<SDL_FPoint> pts, back;
            for (int t = 0; t <= 10; ++t) {
                double u = t / 10.0, along = 14 * u, side = 5 * std::sin(M_PI * u) * (1 + 0.25 * std::sin(u * M_PI * 6));
                pts.push_back({float(4 + along * std::cos(a) - side * std::sin(a)), float(12 + along * std::sin(a) + side * std::cos(a))});
                back.push_back({float(4 + along * std::cos(a) + side * std::sin(a)), float(12 + along * std::sin(a) - side * std::cos(a))});
            }
            pts.insert(pts.end(), back.rbegin(), back.rend());
            leaves.push_back(pts);
        }
        xmas_holly_ = g_->shapes(leaves, 22, 24, Color::hex(0x248C46), Color::hex(0x248C46), 0);
    }
    if (xmas_hat_) {
        SDL_Rect d{cx - 14, cy - 30, 34, 30};
        SDL_RenderCopy(p_.renderer(), xmas_hat_, nullptr, &d);
    }
    const Color snow = Color::hex(0xF6FAFF);
    g_->round_rect(cx - 13, cy - 9, 26, 6, 3, snow);
    g_->round_rect(cx + 12, cy - 29, 9, 9, 4, snow);
    int hx = 60 + g_->text_width("SPARK", Font::Pixel, 24) + 10, hy = 39;
    if (xmas_holly_) {
        SDL_Rect d{hx - 4, hy - 12, 22, 24};
        SDL_RenderCopy(p_.renderer(), xmas_holly_, nullptr, &d);
    }
    for (auto [dx, dy] : {std::pair{-3, -2}, {3, -2}, {0, 3}})
        g_->round_rect(hx + dx - 3, hy + dy - 3, 6, 6, 3, Color::hex(0xDC1E2D));
}

// Applications: four rounded squares, one of them a circle.
void App::draw_apps_icon(int x, int y, int size, Color c) {
    int s = (size - 4) / 2;
    g_->round_rect(x, y, s, s, 4, c);
    g_->round_rect(x + s + 4, y, s, s, s / 2, c);
    g_->round_rect(x, y + s + 4, s, s, 4, c);
    g_->round_rect(x + s + 4, y + s + 4, s, s, 4, c);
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
    draw_logo_decor();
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
        // A save state: X jumps straight back to it.
        if (const SaveState* st = saves_for(hero).newest()) {
            std::string t = "X  Jump back in \xC2\xB7 state " + std::to_string(st->slot);
            int w = g_->text_width(t, Font::Semi, 14) + 28;
            g_->round_rect(tx, 244, w, 28, 14, theme::panel_hi);
            g_->round_frame(tx, 244, w, 28, 14, 1, lit ? theme::accent : theme::line);
            g_->text(t, Font::Semi, 14, tx + 14, 244 + (28 - g_->line_height(Font::Semi, 14)) / 2,
                     lit ? theme::accent : theme::text);
        }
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

    if (home_area_ == 0 && cards && saves_for(recent[std::min(home_card_, cards - 1)]).newest())
        draw_help({{"A", "Play"}, {"X", "Jump back in"}, {"Y", "Info"}, {"Start", "Search"}});
    else if (home_area_ == 0 && cards) draw_help({{"A", "Play"}, {"Y", "Info"}, {"Start", "Search"}});
    else draw_help({{"A", "Select"}, {"Start", "Search"}});
    if (!art_status_shown())
        g_->text(pretty_version("v" SPARK_VERSION), Font::Body, 16, kScreenW - 24, kHelpY + 10, theme::text_faint, Align::Right);
}

void App::draw_home() {
    if (settings_.home_layout == "hero") return draw_home_hero();
    // Header: the Spark mark.
    g_->spark_icon(40, 37, 26, theme::accent);
    g_->text("SPARK", Font::Pixel, 24, 60, 21, theme::text);
    draw_logo_decor();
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
        if (const SaveState* st = saves_for(recent[i]).newest()) {
            // A save state to jump back to (X).
            std::string t = "State " + std::to_string(st->slot);
            int bw = g_->text_width(t, Font::Semi, 12) + 16;
            g_->round_rect(x + cw - 8 - bw, cy + 8, bw, 20, 10, focus ? theme::accent : theme::panel_hi);
            g_->text(t, Font::Semi, 12, x + cw - 8 - bw / 2, cy + 8 + (20 - g_->line_height(Font::Semi, 12)) / 2,
                     focus ? theme::on_accent : theme::text, Align::Center);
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

    if (home_area_ == 0 && !recent.empty() &&
        saves_for(recent[std::min<int>(home_card_, int(recent.size()) - 1)]).newest())
        draw_help({{"A", "Play"}, {"X", "Jump back in"}, {"Y", "Info"}, {"Start", "Search"}});
    else if (home_area_ == 0 && !lib_.recent().empty()) draw_help({{"A", "Play"}, {"Y", "Info"}, {"Start", "Search"}});
    else draw_help({{"A", "Select"}, {"Start", "Search"}});
    if (!art_status_shown())
        g_->text(pretty_version("v" SPARK_VERSION), Font::Body, 16, kScreenW - 24, kHelpY + 10, theme::text_faint, Align::Right);
}
}  // namespace spark
