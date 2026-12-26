// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Settings > Appearance > Filters: a look (MiSTer's filters, shadow
// mask and gamma, as a preset) for each system. The list shows what each
// system uses; A opens the picker, with a preview of each look.
#include "../app_common.h"
#include "../pictures.h"
#include "stb_image.h"

namespace spark {
namespace {
constexpr int kLookAll = -1, kLookArcade = -3;
const char* kArcadeSection = "arcade";  // MiSTer.ini's section for every arcade core
}  // namespace

ScreenLooks& App::looks() {
    if (!looks_) {
        looks_ = std::make_unique<ScreenLooks>(p_.root, p_.spark_dir());
        looks_->load();
    }
    return *looks_;
}

void App::open_looks() {
    looks().load();  // pick up presets added since
    View v{Screen::Looks};
    v.items.push_back(kLookAll);
    bool arcade = false;
    for (int i = 0; i < int(Library::systems().size()); ++i) {
        if (lib_.count_all(i) <= 0) continue;
        if (Library::systems()[i].arcade) arcade = true;
        else v.items.push_back(i);
    }
    if (arcade) v.items.push_back(kLookArcade);
    if (v.items.size() == 1) {
        show_message("No games yet", "Filterss are chosen for each system. Add some games first.");
        return;
    }
    look_focus_ = false;
    push(v);
}

namespace {
std::string item_name(int it) {
    if (it == kLookAll) return "All systems";
    if (it == kLookArcade) return "Arcade";
    return Library::systems()[it].name;
}
}  // namespace

void App::handle_looks(Button b) {
    View& v = top();
    ScreenLooks& L = looks();
    auto section_of = [&](int it) {
        if (it == kLookArcade) return std::string(kArcadeSection);
        const System& s = Library::systems()[it];
        return L.section(s.id, s.rbf);
    };
    if (look_focus_) {
        const int n = int(L.looks().size()), rows = 7;
        switch (b) {
            case Button::B:
            case Button::Left: look_focus_ = false; return;
            case Button::Up: look_sel_ = (look_sel_ + n - 1) % n; break;
            case Button::Down: look_sel_ = (look_sel_ + 1) % n; break;
            case Button::A:
            case Button::X: {
                const Look& l = L.looks()[look_sel_];
                if (!l.installed) {
                    show_message("This filter isn\xE2\x80\x99t installed",
                                 "It needs MiSTer\xE2\x80\x99s video filters, which aren\xE2\x80\x99t on the SD card yet. To get "
                                 "them, run update_all from the Scripts menu in MiSTer\xE2\x80\x99s own menu (press Home).");
                    return;
                }
                std::vector<std::string> secs = look_sections_;
                if (b == Button::X) {
                    secs.clear();
                    for (int it : v.items)
                        if (it != kLookAll) secs.push_back(section_of(it));
                }
                std::string err;
                if (!L.apply(secs, look_sel_, err)) {
                    show_message("Couldn\xE2\x80\x99t change the filter", err);
                    return;
                }
                look_focus_ = false;
                return;
            }
            default: return;
        }
        if (look_sel_ < look_top_) look_top_ = look_sel_;
        if (look_sel_ >= look_top_ + rows) look_top_ = look_sel_ - rows + 1;
        return;
    }
    const int n = int(v.items.size()), rows = 9;
    switch (b) {
        case Button::B: pop(); return;
        case Button::Up: v.sel = (v.sel + n - 1) % n; break;
        case Button::Down: v.sel = (v.sel + 1) % n; break;
        case Button::A:
        case Button::Right: {
            int it = v.items[v.sel];
            look_sections_.clear();
            if (it == kLookAll) {
                for (int k : v.items)
                    if (k != kLookAll) look_sections_.push_back(section_of(k));
            } else {
                look_sections_.push_back(section_of(it));
            }
            look_for_ = it == kLookAll ? "All systems" : item_name(it);
            // Start on the look these sections use, if they all agree.
            int cur = L.current(look_sections_[0]);
            for (const std::string& s : look_sections_)
                if (L.current(s) != cur) cur = 0;
            look_sel_ = cur;
            look_top_ = std::max(0, look_sel_ - 6);
            look_focus_ = true;
            return;
        }
        default: return;
    }
    if (v.sel < v.top) v.top = v.sel;
    if (v.sel >= v.top + rows) v.top = v.sel - rows + 1;
}

// A look's preview: a small scene drawn with that look, or for MiSTer's own
// setting a plain card.
void App::draw_look_preview(const std::string& kind, int x, int y, int w, int h) {
    if (kind == "own") {
        g_->round_rect(x, y, w, h, 6, theme::panel_hi);
        if (h >= 60) {
            g_->text("As set in", Font::Semi, 15, x + w / 2, y + h / 2 - 22, theme::text_dim, Align::Center);
            g_->text("MiSTer\xE2\x80\x99s menu", Font::Semi, 15, x + w / 2, y + h / 2, theme::text_dim, Align::Center);
        } else {
            g_->text("\xE2\x80\x94", Font::Semi, 14, x + w / 2, y + h / 2 - 9, theme::text_dim, Align::Center);
        }
        return;
    }
    auto it = look_tex_.find(kind);
    if (it == look_tex_.end()) {
        SDL_Texture* tex = nullptr;
        const uint8_t* data = nullptr;
        size_t size = 0;
        int iw = 0, ih = 0, nc = 0;
        if (picture("look-" + kind, &data, &size))
            if (unsigned char* px = stbi_load_from_memory(data, int(size), &iw, &ih, &nc, 4)) {
                tex = SDL_CreateTexture(p_.renderer(), SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, iw, ih);
                if (tex) SDL_UpdateTexture(tex, nullptr, px, iw * 4);
                stbi_image_free(px);
            }
        it = look_tex_.emplace(kind, tex).first;
    }
    if (!it->second) {
        g_->rect(x, y, w, h, theme::panel_hi);
        return;
    }
    SDL_Rect dst{x, y, w, h};
    SDL_RenderCopy(p_.renderer(), it->second, nullptr, &dst);
}

void App::draw_looks() {
    View& v = top();
    ScreenLooks& L = looks();
    const auto& all = L.looks();
    auto section_of = [&](int it) {
        if (it == kLookArcade) return std::string(kArcadeSection);
        const System& s = Library::systems()[it];
        return L.section(s.id, s.rbf);
    };

    if (look_focus_) {
        draw_header("Filters", look_for_);
        int cur = L.current(look_sections_[0]);
        for (const std::string& s : look_sections_)
            if (L.current(s) != cur) cur = -1;
        const int rows = 7, h = 44, gap = 5, top = 72, x = 24, w = 238;
        for (int r = 0; r < rows; ++r) {
            int k = look_top_ + r;
            if (k >= int(all.size())) break;
            const Look& l = all[k];
            bool sel = k == look_sel_;
            int y = top + r * (h + gap);
            g_->round_rect(x, y, w, h, 10, sel ? theme::panel_hi : theme::panel);
            if (sel) g_->round_frame(x, y, w, h, 10, 2, theme::accent);
            int right = x + w - 14;
            if (k == cur) {
                g_->round_rect(right - 8, y + h / 2 - 4, 8, 8, 4, theme::accent);
                right -= 16;
            }
            std::string tag = !l.installed ? "Not installed" : !l.builtin && !l.preset.empty() ? "Preset" : "";
            if (!tag.empty()) {
                int tw = g_->text_width(tag, Font::Semi, 10) + 12;
                g_->round_frame(right - tw, y + h / 2 - 8, tw, 16, 8, 1, theme::text_dim);
                g_->text(tag, Font::Semi, 10, right - tw / 2, y + h / 2 - 7, theme::text_dim, Align::Center);
                right -= tw + 8;
            }
            g_->text(g_->ellipsize(l.name, Font::Semi, 15, right - x - 16), Font::Semi, 15, x + 16, y + h / 2 - 10,
                     l.installed ? theme::text : theme::text_dim);
        }
        if (all.size() > size_t(rows)) {
            std::string more = std::to_string(look_sel_ + 1) + " of " + std::to_string(all.size());
            g_->text(more, Font::Semi, 12, x + w / 2, top + rows * (h + gap) + 2, theme::text_dim, Align::Center);
        }
        const Look& l = all[look_sel_];
        const int px = 278, py = 72, pw = 338, ph = 254;
        g_->round_rect(px, py, pw, ph, 12, Color{0, 0, 0, 255});
        draw_look_preview(l.kind, px + 8, py + 8, pw - 16, ph - 16);
        if (l.kind != "own") g_->text("Preview", Font::Semi, 11, px + pw - 12, py + ph - 24, Color{255, 255, 255, 255}, Align::Right);
        g_->text(g_->ellipsize(l.name, Font::Heavy, 18, 250), Font::Heavy, 18, px, 336, theme::text);
        if (look_sel_ == cur) g_->text("In use", Font::Semi, 13, px + pw, 340, theme::accent, Align::Right);
        g_->text_lines(l.about, Font::Body, 14, px, 362, theme::text_dim, pw, 2);
        std::string when = look_sections_.size() == 1 ? "Applies the next time a " + look_for_ + " game starts."
                                                      : "Applies the next time each system\xE2\x80\x99s games start.";
        if (look_sections_.size() == 1) {  // Game Boy and Game Boy Color share a core, so a look
            std::string also;
            for (int it : v.items) {
                if (it == kLookAll || item_name(it) == look_for_) continue;
                std::string a = section_of(it), b = look_sections_[0];
                if (a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
                        return std::tolower((unsigned char)x) == std::tolower((unsigned char)y); }))
                    also += (also.empty() ? "" : ", ") + item_name(it);
            }
            if (!also.empty()) when = "Also changes " + also + ", which uses the same core.";
        }
        g_->text_lines(when, Font::Body, 13, px, 404, theme::text_dim, pw, 2);
        if (look_sections_.size() == 1) draw_help({{"A", "Use this filter"}, {"X", "Use for all systems"}, {"B", "Back"}});
        else draw_help({{"A", "Use for all systems"}, {"B", "Back"}});
        return;
    }

    draw_header("Filters", "Settings \xE2\x80\xBA Appearance");
    // What "All systems" shows: one look's name if every system uses it.
    int common = -2;
    for (int it : v.items) {
        if (it == kLookAll) continue;
        int c = L.current(section_of(it));
        common = common == -2 ? c : common == c ? c : -1;
    }
    const int rows = 9, h = 36, gap = 4, top = 72, x = 24, w = 592;
    for (int r = 0; r < rows; ++r) {
        int k = v.top + r;
        if (k >= int(v.items.size())) break;
        int it = v.items[k];
        bool sel = k == v.sel;
        int y = top + r * (h + gap);
        g_->round_rect(x, y, w, h, 10, sel ? theme::panel_hi : theme::panel);
        if (sel) g_->round_frame(x, y, w, h, 10, 2, theme::accent);
        std::string value;
        if (it == kLookAll) {
            g_->text("All systems", Font::Heavy, 15, x + 16, y + h / 2 - 10, theme::text);
            value = common >= 0 ? all[common].name : "Mixed";
        } else {
            int c = L.current(section_of(it));
            draw_look_preview(all[c].kind, x + 12, y + 4, 48, h - 8);
            g_->text(g_->ellipsize(item_name(it), Font::Semi, 15, 330), Font::Semi, 15, x + 74, y + h / 2 - 10, theme::text);
            value = all[c].name;
        }
        g_->text(g_->ellipsize(value, Font::Semi, 14, 200), Font::Semi, 14, x + w - 16, y + h / 2 - 9,
                 sel ? theme::accent : theme::text_dim, Align::Right);
    }
    int last = std::min(int(v.items.size()), rows);
    if (last < rows)
        g_->text("Uses the filters, shadow masks and presets in your MiSTer\xE2\x80\x99s folders.", Font::Body, 13, x + 4,
             top + last * (h + gap) + 4, theme::text_dim);
    draw_help({{"A", "Change"}, {"B", "Back"}});
}

}  // namespace spark
