// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../app_common.h"

namespace spark {

// ---------------------------------------------------------------------------
// Game details

constexpr int kInfoLines = 4;  // description lines shown at once (3 with the Wikipedia credit)

void App::open_info(int game) {
    std::fprintf(stderr, "spark: game details for %s\n", lib_.games()[game].title.c_str());
    View v(Screen::GameInfo);
    v.system = game;
    // With save states, the newest one is picked: A jumps straight back in.
    const SaveInfo& si = saves_for(game);
    if (const SaveState* s = si.newest()) v.sel = 1 + int(s - si.states.data());
    info_lines_game_ = -1;
    const Game& g = lib_.games()[game];
    const std::string& id = Library::systems()[g.system].id;
    if (meta_->get(id, g.path).desc.empty()) {
        if (settings_.tgdb) tgdb_->want(id, g.path, g.title);
        if (settings_.wiki) wiki_->want(id, g.path, g.title);
    }
    push(v);
}

void App::handle_info(Button b) {
    View& v = top();
    const Game& g = lib_.games()[v.system];
    int max_top = std::max(0, int(info_lines_.size()) - info_rows_);
    switch (b) {
        case Button::Up: v.top = std::max(0, v.top - 1); break;
        case Button::Down: v.top = std::min(max_top, v.top + 1); break;
        case Button::L: v.top = std::max(0, v.top - info_rows_); break;
        case Button::R: v.top = std::min(max_top, v.top + info_rows_); break;
        case Button::Left:
        case Button::Right: {
            int n = 1 + int(saves_for(v.system).states.size());
            if (n < 2) return;
            v.sel = b == Button::Left ? std::max(0, v.sel - 1) : std::min(n - 1, v.sel + 1);
            break;
        }
        case Button::A: {
            int game = v.system;
            const SaveInfo si = saves_for(game);
            int sel = v.sel;
            pop();
            if (sel > 0 && sel <= int(si.states.size())) jump_back_in(game, si.states[sel - 1]);
            else launch(game);
            return;
        }
        case Button::X: {
            bool now = lib_.toggle_favorite(g, p_.spark_dir());
            std::fprintf(stderr, "spark: %s %s\n", now ? "favorite:" : "no longer a favorite:", g.title.c_str());
            // Opened from the Favorites list: it leaves the list when we go back.
            if (!now && stack_.size() >= 2) {
                View& under = stack_[stack_.size() - 2];
                if (under.screen == Screen::Games && under.system == kFavoritesList) {
                    auto it = std::find(under.items.begin(), under.items.end(), v.system);
                    if (it != under.items.end()) under.items.erase(it);
                    under.sel = std::max(0, std::min(under.sel, int(under.items.size()) - 1));
                    under.top = std::max(0, std::min(under.top, int(under.items.size()) - kListRows));
                }
            }
            break;
        }
        case Button::B: {
            pop();
            View& back = top();
            if (back.screen == Screen::Games && back.system == kFavoritesList && back.items.empty()) pop();
            return;
        }
        default: return;
    }
    dirty_ = true;
}

void App::draw_info() {
    View& v = top();
    const Game& gm = lib_.games()[v.system];
    const System& s = Library::systems()[gm.system];
    const bool own_desc = !meta_->get(s.id, gm.path).desc.empty();
    bool tgdb_found = false, tgdb_pending = false;
    GameInfo info = details(s.id, gm.path, &tgdb_found, &tgdb_pending);
    // Where the description came from: a gamelist.xml, TheGamesDB, or Wikipedia.
    // (Wikipedia's text is credited under it, as its license asks.)
    std::string credit;
    (void)own_desc;
    bool wiki_pending = false;
    if (info.desc.empty() && settings_.wiki) {
        info.desc = wiki_->get(s.id, gm.path, &wiki_pending);
        if (!info.desc.empty()) {
            credit = "From Wikipedia \xC2\xB7 CC BY-SA";
            info.desc_from = "Wikipedia";
        }
    }
    wiki_pending = wiki_pending || tgdb_pending;
    const bool from_wiki = !credit.empty();
    draw_header(gm.title, s.name);

    // The description, wrapped once per game.
    if (info_lines_game_ != v.system) {
        info_lines_game_ = v.system;
        info_lines_.clear();
        const int width = 560;
        std::string para;
        auto flush = [&](const std::string& p) {
            std::string line, word;
            auto put_word = [&]() {
                if (word.empty()) return;
                std::string t = line.empty() ? word : line + " " + word;
                if (!line.empty() && g_->text_width(t, Font::Body, 16) > width) {
                    info_lines_.push_back(line);
                    line = word;
                } else {
                    line = t;
                }
                word.clear();
            };
            for (char c : p) {
                if (c == ' ' || c == '\t') put_word();
                else word += c;
            }
            put_word();
            if (!line.empty()) info_lines_.push_back(line);
        };
        std::string d = info.desc;
        size_t a = 0;
        bool first = true;
        while (a <= d.size()) {
            size_t e = d.find('\n', a);
            std::string p = d.substr(a, e == std::string::npos ? std::string::npos : e - a);
            while (!p.empty() && (p.back() == '\r' || p.back() == ' ')) p.pop_back();
            if (!p.empty()) {
                if (!first) info_lines_.push_back("");  // a gap between paragraphs
                flush(p);
                first = false;
            }
            if (e == std::string::npos) break;
            a = e + 1;
        }
        v.top = 0;
    }
    // With a description: picture and facts on top, the text below. Without
    // one, a taller picture down the left and the facts stacked beside it.
    const bool tall = info_lines_.empty();
    const int pic_x = 20, pic_y = 72, pic_w = tall ? 330 : 292, pic_h = tall ? 356 : 222;
    g_->round_rect(pic_x, pic_y, pic_w, pic_h, tall ? 16 : 14, theme::panel);
    const ArtImage* art = settings_.box_art ? art_->get(p_.renderer(), gm) : nullptr;
    // Where the picture and details came from, along the bottom of the panel.
    std::string from, from2;  // two lines when one doesn't fit
    {
        bool cart = false;
        std::string box = settings_.box_art ? art_->source_of(gm, &cart) : "";
        if (!box.empty()) {
            from = "Box art: " + box;
            if (cart && box != "ScreenScraper") from += ", cartridge: ScreenScraper";
        }
        std::string det = info.facts_from;
        if (!info.desc_from.empty() && info.desc_from != det) det += (det.empty() ? "" : ", ") + info.desc_from;
        if (!det.empty()) {
            std::string both = from + (from.empty() ? "" : "  \xC2\xB7  ") + "Details: " + det;
            if (from.empty() || g_->text_width(both, Font::Body, 12) <= pic_w - 20) from = both;
            else from2 = "Details: " + det;
        }
    }
    const int from_h = from.empty() ? 0 : from2.empty() ? 16 : 31;
    if (art) {
        if (tall) draw_art(gm, pic_x + 16, pic_y + 16, pic_w - 32, pic_h - 32 - from_h);
        else draw_art(gm, 30, 79, 272, 206 - from_h);
    } else {
        int bw = 200, bh = 182;
        int bx = pic_x + (pic_w - bw) / 2, by = pic_y + (pic_h - bh) / 2;
        g_->round_rect(bx, by, bw, bh, 12, Color::hex(s.color));
        g_->text(s.short_name, Font::Pixel, 34, bx + bw / 2, by + 66, Color::hex(0x0D0E1A, 200), Align::Center);
    }

    if (!from.empty()) {
        int ly = pic_y + pic_h - 7 - from_h;
        g_->text(from, Font::Body, 12, pic_x + pic_w / 2, ly, theme::text_faint, Align::Center, pic_w - 20);
        if (!from2.empty())
            g_->text(from2, Font::Body, 12, pic_x + pic_w / 2, ly + 15, theme::text_faint, Align::Center, pic_w - 20);
    }

    // The facts that are known.
    std::vector<std::pair<std::string, std::string>> facts;
    if (!info.year.empty()) facts.push_back({"Released", info.year});
    if (!info.genre.empty()) facts.push_back({"Genre", info.genre});
    if (!info.developer.empty()) facts.push_back({"Developer", info.developer});
    if (!info.publisher.empty()) facts.push_back({"Publisher", info.publisher});
    if (!info.players.empty()) facts.push_back({"Players", info.players});
    long long played = activity_.seconds_for(gm.path);
    if (played) facts.push_back({"Played", Activity::duration(played)});
    // Saves take the lower part of the right side: fewer facts above them.
    const SaveInfo& si = saves_for(v.system);
    const bool saves = !si.empty();
    if (saves)
        for (const char* drop : {"Developer", "Publisher", "Players"})
            if (facts.size() > 4)
                facts.erase(std::remove_if(facts.begin(), facts.end(), [&](auto& f) { return f.first == drop; }),
                            facts.end());
    if (saves && facts.size() > 4) facts.resize(4);
    const int fx = tall ? 372 : 330, fw = tall ? 240 : 282;
    int fy;
    if (tall) {
        // Stacked: the label, then the value under it; the block centred beside the picture.
        int block = int(facts.size()) * 48 + (info.empty() ? 64 : 0) + (lib_.is_favorite(gm) && !saves ? 40 : 0);
        const int area = saves ? 292 - pic_y : pic_h;
        fy = std::max(pic_y + 12, pic_y + (area - block) / 2);
        for (auto& f : facts) {
            g_->text(f.first, Font::Body, 15, fx, fy, theme::text_faint);
            g_->text(f.second, Font::Semi, 19, fx, fy + 18, theme::text, Align::Left, fw);
            fy += 48;
        }
    } else {
        fy = 80;
        for (auto& f : facts) {
            g_->text(f.first, Font::Body, 14, 330, fy + 3, theme::text_faint);
            g_->text(f.second, Font::Semi, 16, 412, fy, theme::text, Align::Left, 200);
            fy += 30;
        }
    }
    if (info.empty()) {
        g_->text(meta_->busy() || tgdb_pending ? "Looking up this game\xE2\x80\xA6" : "No details for this game yet.", Font::Semi, 16,
                 fx, fy, theme::text_dim, Align::Left, fw);
        fy += 26;
        if (!meta_->busy()) {
            int n = g_->text_lines("Skraper\xE2\x80\x99s gamelist.xml adds them: see the upload page.", Font::Body, 14, fx,
                                   fy, theme::text_faint, fw, 3, g_->line_height(Font::Body, 14) - 1);
            fy += n * (g_->line_height(Font::Body, 14) - 1) + 4;
        }
    }
    if (tall && wiki_pending && !saves) {
        g_->text("Looking for a description\xE2\x80\xA6", Font::Body, 14, fx, fy + 2, theme::text_faint, Align::Left, fw);
        fy += 24;
    }
    if (saves) {
        if (tall) draw_saves_box(si, 364, 300, 256, 128, v.sel, lib_.is_favorite(gm));
        else draw_saves_box(si, 322, 198, 298, 96, v.sel, lib_.is_favorite(gm));
    } else if (lib_.is_favorite(gm)) {
        int pw = 26 + g_->text_width("Favorite", Font::Semi, 15) + 18;
        g_->round_rect(fx, fy + 8, pw, 28, 14, theme::panel_hi);
        g_->spark_icon(fx + 16, fy + 22, 14, theme::accent);
        g_->text("Favorite", Font::Semi, 15, fx + 28, fy + 13, theme::accent);
    }

    int n = int(info_lines_.size());
    if (n) {
        g_->round_rect(20, 306, 600, 124, 14, theme::panel);
        const int rows = from_wiki ? kInfoLines - 1 : kInfoLines;
        info_rows_ = rows;
        v.top = std::max(0, std::min(v.top, n - rows));
        for (int i = 0; i < rows && v.top + i < n; ++i) {
            bool last_shown = i == rows - 1 && v.top + i < n - 1;
            g_->text(info_lines_[v.top + i], Font::Body, 16, 36, 318 + i * 24,
                     last_shown ? theme::text_faint : theme::text_dim);
        }
        if (from_wiki) g_->text(credit, Font::Body, 13, 36, 393, theme::text_faint);
        if (n > rows) {
            const int track = from_wiki ? 70 : 100;
            int h = std::max(16, track * rows / n);
            int y = 318 + (track - h) * v.top / std::max(1, n - rows);
            g_->round_rect(606, 318, 3, track, 2, theme::line);
            g_->round_rect(606, y, 3, h, 2, theme::text_faint);
        }
    }

    bool fav = lib_.is_favorite(gm);
    if (!si.states.empty()) {
        std::string a = v.sel > 0 && v.sel <= int(si.states.size())
                             ? "Load state " + std::to_string(si.states[v.sel - 1].slot)
                             : std::string("Play");
        draw_help({{"A", a}, {"\xE2\x86\x90\xE2\x86\x92", "Choose"}, {"X", fav ? "Unfavorite" : "Favorite"}, {"B", "Back"}});
    } else if (n > info_rows_)
        draw_help({{"A", "Play"}, {"X", fav ? "Unfavorite" : "Favorite"}, {"\xE2\x86\x95", "Read more"}, {"B", "Back"}});
    else
        draw_help({{"A", "Play"}, {"X", fav ? "Unfavorite" : "Favorite"}, {"B", "Back"}});
}

GameInfo App::details(const std::string& id, const std::string& path, bool* tgdb_found, bool* tgdb_pending) {
    GameInfo gi = meta_->get(id, path);
    if (tgdb_found) *tgdb_found = false;
    if (tgdb_pending) *tgdb_pending = false;
    if (!settings_.tgdb || !tgdb_->has_key()) return gi;
    bool found = false;
    GameInfo t = tgdb_->get(id, path, &found, tgdb_pending);
    if (tgdb_found) *tgdb_found = found;
    if (!found) return gi;
    auto fill = [](std::string& a, const std::string& b) {
        if (a.empty()) a = b;
    };
    if (gi.desc.empty() && !t.desc.empty()) gi.desc_from = "TheGamesDB";
    if (gi.facts_from.empty() && !(t.genre.empty() && t.year.empty() && t.developer.empty() && t.publisher.empty() && t.players.empty()))
        gi.facts_from = "TheGamesDB";
    fill(gi.desc, t.desc);
    fill(gi.genre, t.genre);
    fill(gi.year, t.year);
    fill(gi.developer, t.developer);
    fill(gi.publisher, t.publisher);
    fill(gi.players, t.players);
    return gi;
}

// ---------------------------------------------------------------------------
// Box art finder
// ---------------------------------------------------------------------------

void App::open_art_finder(int game) {
    const Game& g = lib_.games()[game];
    const System& s = Library::systems()[g.system];
    if (!settings_.box_art) {
        show_message("Box art is off", "Turn it on in Settings \xE2\x86\x92 Appearance \xE2\x86\x92 Box art first.");
        return;
    }
    if (!BoxArt::libretro_system(s.id)) {
        show_message("No box art for " + s.name, "The libretro collection has no pictures for this system yet.");
        return;
    }
    View v(Screen::ArtFinder);
    v.system = game;
    push(v);
    art_->finder_lookup(s.id, g.path);
    art_find_rev_ = art_->finder().revision;
    art_find_has_ = art_->has_art(s.id, g.path);
    std::fprintf(stderr, "spark: box art finder: %s\n", g.title.c_str());
}

void App::handle_art_finder(Button b) {
    View& v = top();
    const Game& g = lib_.games()[v.system];
    const std::string& sid = Library::systems()[g.system].id;
    BoxArt::Finder f = art_->finder();
    int n = int(f.results.size());
    switch (b) {
        case Button::B: pop(); return;
        case Button::Up: if (n) v.sel = v.sel > 0 ? v.sel - 1 : n - 1; break;
        case Button::Down: if (n) v.sel = v.sel < n - 1 ? v.sel + 1 : 0; break;
        case Button::Left:
        case Button::L: v.sel = std::max(0, v.sel - kListRows); break;
        case Button::Right:
        case Button::R: if (n) v.sel = std::min(n - 1, v.sel + kListRows); break;
        case Button::A:
            if (n && !f.busy) art_->finder_pick(sid, g.path, f.results[v.sel].name);
            return;
        case Button::X:
            if (art_find_has_ && !f.busy) {
                art_->finder_clear(sid, g.path);
                pop();
            }
            return;
        default: return;
    }
    if (v.sel < v.top) v.top = v.sel;
    if (v.sel >= v.top + kListRows) v.top = v.sel - kListRows + 1;
}

void App::draw_art_finder() {
    View& v = top();
    const Game& g = lib_.games()[v.system];
    const System& s = Library::systems()[g.system];
    BoxArt::Finder f = art_->finder();
    art_find_anim_ = f.busy != 0;
    draw_header(g.title, "Box art \xC2\xB7 " + s.short_name);
    int n = int(f.results.size());
    if (f.busy == 1 || (!n && !f.error.empty())) {
        int cy = kListTop + 150;
        if (f.busy == 1) {
            g_->spinner(kScreenW / 2, cy, 14, since(started_), theme::accent);
            g_->text("Looking for similar names\xE2\x80\xA6", Font::Semi, 18, kScreenW / 2, cy + 34,
                     theme::text_dim, Align::Center, 580);
            g_->text("The first time for each system takes a moment.", Font::Body, 15, kScreenW / 2,
                     cy + 62, theme::text_faint, Align::Center, 580);
        } else {
            g_->text(f.error, Font::Semi, 18, kScreenW / 2, cy, theme::text_dim, Align::Center, 580);
        }
        if (art_find_has_) draw_help({{"X", "No box art"}, {"B", "Back"}});
        else draw_help({{"B", "Back"}});
        return;
    }
    if (v.sel >= n) v.sel = std::max(0, n - 1);

    // The highlighted name's picture, on the right.
    const int px = 446, pw = 174, py = kListTop, ph = kListRows * kRowH - 4;
    g_->round_rect(px, py, pw, ph, 14, theme::panel);
    if (n) {
        if (v.sel + 1 < n) art_->preview(p_.renderer(), s.id, f.results[v.sel + 1].name, nullptr);
        bool failed = false;
        const ArtImage* img = art_->preview(p_.renderer(), s.id, f.results[v.sel].name, &failed);
        const int bw = pw - 20, bh = ph - 70;
        if (img) {
            double sc = std::min(double(bw) / img->w, double(bh) / img->h);
            int aw = std::max(1, int(img->w * sc)), ah = std::max(1, int(img->h * sc));
            SDL_Rect dst{px + (pw - aw) / 2, py + 10 + (bh - ah) / 2, aw, ah};
            SDL_RenderCopy(p_.renderer(), img->tex, nullptr, &dst);
        } else if (failed) {
            g_->text("No picture", Font::Semi, 16, px + pw / 2, py + 10 + bh / 2 - 10, theme::text_faint, Align::Center);
        } else {
            art_find_anim_ = true;
            g_->spinner(px + pw / 2, py + 10 + bh / 2, 10, since(started_), theme::accent);
        }
    }
    g_->text(art_find_has_ ? "Has box art now" : "No box art yet", Font::Body, 14, px + pw / 2, py + ph - 48,
             theme::text_faint, Align::Center, pw - 16);
    g_->text(s.name, Font::Semi, 14, px + pw / 2, py + ph - 28, theme::text_dim, Align::Center, pw - 16);

    // The names, best match first.
    const int row_w = 404;
    for (int row = 0; row < kListRows && v.top + row < n; ++row) {
        int i = v.top + row;
        int y = kListTop + row * kRowH;
        bool sel = i == v.sel;
        if (sel) {
            g_->round_rect(20, y, row_w, kRowH - 4, 10, theme::panel_hi);
            g_->round_rect(20, y + 8, 4, kRowH - 20, 2, theme::accent);
        }
        const std::string& name = f.results[i].name;
        size_t cut = name.find(" (");
        std::string title = name.substr(0, cut), tags = cut == std::string::npos ? "" : name.substr(cut + 1);
        int right_edge = 20 + row_w - 14;
        if (f.results[i].same_title) {
            int bw = g_->text_width("Same name", Font::Heavy, 12) + 14;
            g_->round_rect(right_edge - bw, y + 10, bw, 18, 6, theme::accent);
            g_->text("Same name", Font::Heavy, 12, right_edge - bw / 2, y + 10 + (18 - g_->line_height(Font::Heavy, 12)) / 2,
                     theme::bg, Align::Center);
            right_edge -= bw + 10;
        }
        int ty = y + (kRowH - 4 - g_->line_height(Font::Semi, 18)) / 2;
        int w = g_->text(title, Font::Semi, 18, 38, ty, sel ? theme::text : theme::text_dim, Align::Left, right_edge - 38);
        if (!tags.empty() && 38 + w + 8 < right_edge - 30)
            g_->text(tags, Font::Body, 15, 38 + w + 8, ty + 2, theme::text_faint, Align::Left, right_edge - (38 + w + 8));
    }
    if (n > kListRows) {
        int track = kListRows * kRowH - 4;
        int h = std::max(24, track * kListRows / n);
        int y = kListTop + (track - h) * v.top / std::max(1, n - kListRows);
        g_->round_rect(432, kListTop, 4, track, 2, theme::line);
        g_->round_rect(432, y, 4, h, 2, theme::text_faint);
    }
    if (f.busy == 2) {
        art_find_anim_ = true;
        g_->round_rect(170, 190, 300, 80, 16, theme::panel_hi);
        g_->round_frame(170, 190, 300, 80, 16, 2, theme::accent);
        g_->spinner(206, 230, 10, since(started_), theme::accent);
        g_->text("Downloading this picture\xE2\x80\xA6", Font::Semi, 17, 228, 220, theme::text);
    } else if (!f.error.empty()) {
        g_->text(f.error, Font::Body, 15, 28, kHelpY - 26, theme::accent, Align::Left, 584);
    }
    if (art_find_has_) draw_help({{"A", "Use this"}, {"X", "No box art"}, {"B", "Back"}});
    else draw_help({{"A", "Use this"}, {"B", "Back"}});
}
}  // namespace spark

// ---------------------------------------------------------------------------
// Saves: a game's own save and its save states, on its details screen and on
// Continue playing.
// ---------------------------------------------------------------------------

namespace spark {

void App::refresh_saves() {
    saves_->refresh();
    saves_cache_.clear();
}

const SaveInfo& App::saves_for(int game) {
    auto it = saves_cache_.find(game);
    if (it != saves_cache_.end()) return it->second;
    const Game& g = lib_.games()[game];
    return saves_cache_[game] = saves_->find(g, Library::systems()[g.system]);
}

void App::jump_back_in(int game, const SaveState& s) {
    std::fprintf(stderr, "spark: %s: starting it and loading save state %d\n", lib_.games()[game].title.c_str(), s.slot);
    launch(game, s.disc, s.slot);
}

// "Today, 8:42", "Yesterday, 21:15", "16 Dec, 20:10", "16 Dec 2025"
static std::string save_when(long t) {
    if (t <= 0) return "";
    time_t tt = time_t(t), now = std::time(nullptr);
    struct tm a, b;
    localtime_r(&tt, &a);
    localtime_r(&now, &b);
    char hm[16], day[24];
    std::strftime(hm, sizeof hm, "%H:%M", &a);
    if (hm[0] == '0') std::memmove(hm, hm + 1, std::strlen(hm));
    time_t yest = now - 86400;
    struct tm y;
    localtime_r(&yest, &y);
    if (a.tm_year == b.tm_year && a.tm_yday == b.tm_yday) return std::string("Today, ") + hm;
    if (a.tm_year == y.tm_year && a.tm_yday == y.tm_yday) return std::string("Yesterday, ") + hm;
    std::strftime(day, sizeof day, a.tm_year == b.tm_year ? "%e %b" : "%e %b %Y", &a);
    std::string d = day[0] == ' ' ? day + 1 : day;
    return a.tm_year == b.tm_year ? d + ", " + hm : d;
}

// Short, for a button: "8:42" (today), "Yesterday", "16 Dec".
static std::string save_when_short(long t) {
    std::string w = save_when(t);
    if (w.rfind("Today, ", 0) == 0) return w.substr(7);
    if (w.rfind("Yesterday", 0) == 0) return "Yesterday";
    size_t c = w.find(',');
    return c == std::string::npos ? w : w.substr(0, c);
}

// The box: "SAVES", the game's own save, and a row of buttons: Play, then
// each save state. `sel` is the button picked (0 = Play).
void App::draw_saves_box(const SaveInfo& si, int x, int y, int w, int h, int sel, bool fav) {
    g_->round_rect(x, y, w, h, 14, theme::panel);
    g_->text("SAVES", Font::Semi, 12, x + 16, y + 11, theme::text_faint);
    if (fav) {
        int fw = g_->text_width("Favorite", Font::Semi, 13);
        g_->spark_icon(x + w - 16 - fw - 10, y + 18, 11, theme::accent);
        g_->text("Favorite", Font::Semi, 13, x + w - 16, y + 10, theme::accent, Align::Right);
    }
    int ly = y + 32;
    if (si.save_time) {
        g_->round_rect(x + 16, ly + 4, 11, 11, 5, Color::hex(0x6EC88C));
        g_->text("Game save \xC2\xB7 " + save_when(si.save_time), Font::Body, 14, x + 34, ly, theme::text, Align::Left,
                 w - 50);
        ly += 24;
    }
    const int n = 1 + int(si.states.size());
    const int gap = 8, bx0 = x + 12, bw = (w - 24 - gap * (n - 1)) / n;
    const int by = ly + 2, bh = y + h - 10 - by;
    const bool two_lines = bh >= 40 && n <= 3;
    for (int i = 0; i < n; ++i) {
        int bx = bx0 + i * (bw + gap);
        bool lit = i == sel;
        g_->round_rect(bx, by, bw, bh, 10, lit ? theme::accent : theme::panel_hi);
        if (!lit) g_->round_frame(bx, by, bw, bh, 10, 1, theme::line);
        Color tc = lit ? theme::on_accent : theme::text;
        std::string label = i == 0 ? "Play" : (n <= 3 ? "State " : "") + std::to_string(si.states[i - 1].slot);
        if (two_lines && i > 0) {
            std::string sub = save_when_short(si.states[i - 1].time);
            g_->text(label, Font::Semi, 15, bx + bw / 2, by + bh / 2 - 18, tc, Align::Center, bw - 8);
            g_->text(sub, Font::Body, 12, bx + bw / 2, by + bh / 2 + 1, lit ? theme::on_accent : theme::text_dim,
                     Align::Center, bw - 8);
        } else {
            g_->text(label, Font::Semi, 15, bx + bw / 2, by + (bh - g_->line_height(Font::Semi, 15)) / 2, tc,
                     Align::Center, bw - 8);
        }
    }
}

}  // namespace spark
