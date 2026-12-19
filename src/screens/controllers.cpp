// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../app_common.h"

namespace spark {

// ---------------------------------------------------------------------------
// Controller setup
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// In-game hotkeys

constexpr int kHkRows = kHotActions + 1;  // the actions, then "Reset to the usual hotkeys"
constexpr double kHkRecordTimeout = 15.0;

void App::sync_hotkeys() {
    sync_mister_hotkeys(p_.root, settings_.hotkeys, hotkeys_, p_.pad_ids(), pad_maps_);
}

void App::handle_hotkeys(Button b) {
    View& v = top();
    if (hk_record_ >= 0) {  // recording: only keyboards get here
        if (b == Button::B) {
            std::fprintf(stderr, "spark: hotkey change cancelled\n");
            hotkeys_record_end();
        }
        return;
    }
    switch (b) {
        case Button::Up: v.sel = v.sel > 0 ? v.sel - 1 : kHkRows - 1; break;
        case Button::Down: v.sel = v.sel < kHkRows - 1 ? v.sel + 1 : 0; break;
        case Button::B: pop(); return;
        case Button::X:  // turn this one off
            if (v.sel < kHotActions) {
                hotkeys_.combos[v.sel].clear();
                hotkeys_.save(p_.spark_dir());
                sync_hotkeys();
                hk_note_ = std::string(hot_action_name(HotAction(v.sel))) + " is off.";
            }
            break;
        case Button::A:
            if (v.sel == kHotActions) {
                hotkeys_ = Hotkeys();
                hotkeys_.save(p_.spark_dir());
                sync_hotkeys();
                hk_note_ = "Back to the usual hotkeys.";
                std::fprintf(stderr, "spark: hotkeys reset\n");
            } else {
                hk_record_ = v.sel;
                hk_pad_.clear();
                hk_down_.clear();
                hk_combo_.clear();
                hk_note_.clear();
                hk_since_ = Clock::now();
                p_.set_pad_capture(true);
                std::fprintf(stderr, "spark: recording a hotkey for %s\n", hot_action_name(HotAction(v.sel)));
            }
            break;
        default: return;
    }
    dirty_ = true;
}

void App::hotkeys_record_end() {
    hk_record_ = -1;
    hk_down_.clear();
    hk_combo_.clear();
    p_.set_pad_capture(false);
    dirty_ = true;
}

void App::hotkeys_tick() {
    if (hk_record_ < 0) return;
    for (const PadInput& in : p_.take_pad_inputs()) {
        if (hk_pad_.empty() && in.down) hk_pad_ = in.pad;
        if (in.pad != hk_pad_) continue;
        hk_since_ = Clock::now();
        auto held = std::find(hk_down_.begin(), hk_down_.end(), in.code);
        if (in.down) {
            if (held == hk_down_.end()) hk_down_.push_back(in.code);
            if (std::find(hk_combo_.begin(), hk_combo_.end(), in.code) == hk_combo_.end()) hk_combo_.push_back(in.code);
            dirty_ = true;
            continue;
        }
        if (held != hk_down_.end()) hk_down_.erase(held);
        if (!hk_down_.empty() || hk_combo_.empty()) continue;
        // All let go: that's the combo.
        auto lay = pad_maps_.find(hk_pad_);
        const PadMap* layout = lay == pad_maps_.end() ? nullptr : &lay->second;
        Combo c;
        bool known = true;
        for (int code : hk_combo_) {
            Button bt = button_for_raw(code, layout);
            if (bt == Button::None) known = false;
            else if (std::find(c.begin(), c.end(), bt) == c.end()) c.push_back(bt);
        }
        hk_combo_.clear();
        dirty_ = true;
        if (!known) {
            hk_note_ = "Spark doesn't recognize one of those buttons. Try different ones, or set up this controller first.";
        } else if (c.size() < 2 || c.size() > 4) {
            hk_note_ = "Hold two to four buttons together, then let go.";
        } else if (HotAction o = hotkeys_.clash(HotAction(hk_record_), c); o != HotAction::Count) {
            hk_note_ = combo_text(c) + " is already " + hot_action_name(o) + ".";
        } else {
            hotkeys_.combos[hk_record_] = c;
            hotkeys_.save(p_.spark_dir());
            std::fprintf(stderr, "spark: hotkey %s = %s\n", hot_action_name(HotAction(hk_record_)), combo_text(c).c_str());
            hk_note_ = std::string(hot_action_name(HotAction(hk_record_))) + ": " + combo_text(c) + ".";
            hotkeys_record_end();
            sync_hotkeys();
            return;
        }
    }
    if (since(hk_since_) > kHkRecordTimeout) {
        hk_note_ = "Nothing changed.";
        hotkeys_record_end();
    }
}

void App::draw_hotkeys() {
    View& v = top();
    draw_header("Hotkeys in games", settings_.hotkeys ? "" : "Off");
    const int x = 20, w = 600, rh = 44, step = 50;
    int y = kListTop;
    for (int r = 0; r < kHkRows; ++r, y += step) {
        bool sel = r == v.sel;
        bool rec = sel && hk_record_ == r;
        g_->round_rect(x, y, w, rh, 12, sel ? theme::panel_hi : theme::panel);
        if (sel) g_->round_frame(x, y, w, rh, 12, 2, theme::accent);
        int ty = y + (rh - g_->line_height(Font::Semi, 19)) / 2;
        if (r == kHotActions) {
            g_->text("Reset to the usual hotkeys", Font::Semi, 19, x + 20, ty, sel ? theme::text : theme::text_dim);
            continue;
        }
        g_->text(hot_action_name(HotAction(r)), Font::Semi, 19, x + 20, ty, sel ? theme::text : theme::text_dim);
        std::string val;
        if (rec) {
            std::string held;
            auto lay = pad_maps_.find(hk_pad_);
            for (int code : hk_combo_) {
                Button bt = button_for_raw(code, lay == pad_maps_.end() ? nullptr : &lay->second);
                held += (held.empty() ? "" : " + ") + (bt == Button::None ? std::string("?") : combo_text({bt}));
            }
            val = held.empty() ? "Press the buttons together\xE2\x80\xA6" : held;
        } else {
            val = combo_text(hotkeys_.combos[r]);
        }
        g_->text(val, Font::Semi, 18, x + w - 20, ty + 1, rec || sel ? theme::accent : theme::text_faint, Align::Right);
    }
    std::string hint = !hk_note_.empty() ? hk_note_
                       : hk_record_ >= 0 ? "Hold the new buttons together, then let go. Esc on a keyboard cancels."
                       : v.sel == kHotActions ? "Save to slot 1 with Select + R1, load with Select + L1, and so on."
                       : v.sel == int(HotAction::Menu) ? "Opens MiSTer's menu in a game. Choose Reboot there to return to Spark."
                                                       : "Works in SNES, NES, Game Boy, GBA, Master System and PlayStation games.";
    g_->text(hint, Font::Body, 16, 28, y + 2, theme::text_faint, Align::Left, 584);
    if (hk_record_ >= 0) draw_help({{"Esc", "Cancel"}});
    else if (v.sel == kHotActions) draw_help({{"A", "Reset"}, {"B", "Back"}});
    else draw_help({{"A", "Change"}, {"X", "Turn off"}, {"B", "Back"}});
}

void App::open_pad_setup() {
    pad_id_.clear();
    pad_sticks_ = true;
    pad_stick_ = {};
    pad_name_.clear();
    pad_map_.clear();
    pad_step_ = 0;
    pad_held_ = -1;
    pad_lit_.clear();
    pad_note_.clear();
    p_.set_pad_capture(true);
    push(View{Screen::PadSetup});
    std::fprintf(stderr, "spark: controller setup opened\n");
}

void App::pad_setup_close() {
    p_.set_pad_capture(false);
    pop();
}

void App::pad_setup_save() {
    for (Button need : {Button::Up, Button::Down, Button::A, Button::B}) {
        bool have = false;
        for (auto& kv : pad_map_) have = have || kv.second == need;
        if (!have) {
            pad_note_ = std::string("Spark needs ") + button_name(need) + ": hold B to start over.";
            return;
        }
    }
    pad_maps_[pad_id_] = pad_map_;
    if (!save_pad_maps(p_.spark_dir(), pad_maps_)) {
        pad_note_ = "Spark couldn't save your controller to the SD card.";
        return;
    }
    p_.set_pad_maps(pad_maps_);
    std::fprintf(stderr, "spark: controller %s (%s) saved with %d buttons\n", pad_id_.c_str(), pad_name_.c_str(),
                 int(pad_map_.size()));
    pad_setup_close();
    show_message("Controller saved", pad_name_ + " is set up. If the buttons ever go wrong, hold Select + Start for 3 seconds to undo it.");
}

void App::pad_setup_tick() {
    for (const PadInput& in : p_.take_pad_inputs()) pad_setup_input(in);
    if (!pad_id_.empty()) {
        PadSticks st = p_.pad_sticks(pad_id_);
        if (st != pad_stick_) {
            pad_stick_ = st;
            dirty_ = true;
        }
    }
    // Held long enough: skip this step, or start over.
    if (pad_held_ >= 0 && !pad_held_used_ && since(pad_held_since_) >= kPadSkipHold) {
        pad_held_used_ = true;
        dirty_ = true;
        if (pad_step_ < kPadStepCount) {
            std::fprintf(stderr, "spark: setup: skipped %s\n", button_name(kPadSteps[pad_step_]));
            pad_note_.clear();
            ++pad_step_;
        } else {
            auto f = pad_map_.find(pad_held_);
            if (f != pad_map_.end() && f->second == Button::B) {
                std::fprintf(stderr, "spark: setup: starting over\n");
                pad_map_.clear();
                pad_step_ = 0;
                pad_lit_.clear();
                pad_note_.clear();
            }
        }
    }
}

void App::pad_setup_input(const PadInput& in) {
    if (pad_id_.empty() && in.down) {  // the first press picks the controller
        pad_id_ = in.pad;
        pad_name_ = in.name;
        pad_sticks_ = in.sticks;
        std::fprintf(stderr, "spark: setting up %s (%s)\n", pad_id_.c_str(), pad_name_.c_str());
    }
    if (in.pad != pad_id_) return;
    dirty_ = true;
    if (in.down) {
        if (pad_held_ < 0) {
            pad_held_ = in.code;
            pad_held_used_ = false;
            pad_held_since_ = Clock::now();
        }
        if (pad_step_ >= kPadStepCount) {
            pad_lit_.push_back(in.code);
            auto f = pad_map_.find(in.code);
            if (f != pad_map_.end() && f->second == Button::Start) pad_setup_save();
        }
        return;
    }
    // Released.
    pad_lit_.erase(std::remove(pad_lit_.begin(), pad_lit_.end(), in.code), pad_lit_.end());
    if (in.code != pad_held_) return;
    bool used = pad_held_used_;
    pad_held_ = -1;
    if (used || pad_step_ >= kPadStepCount) return;
    Button want = kPadSteps[pad_step_];
    auto f = pad_map_.find(in.code);
    if (f != pad_map_.end()) {
        pad_note_ = std::string("That one is already ") + button_name(f->second) + ".";
        return;
    }
    pad_map_[in.code] = want;
    pad_note_.clear();
    std::fprintf(stderr, "spark: setup: %s = input %d\n", button_name(want), in.code);
    ++pad_step_;
}

namespace {

Color mix(Color a, Color b, double t) {
    return {uint8_t(a.r + (b.r - a.r) * t), uint8_t(a.g + (b.g - a.g) * t), uint8_t(a.b + (b.b - a.b) * t), 255};
}

const char* pad_step_name(Button b) {
    switch (b) {
        case Button::Up: return "D-pad Up";
        case Button::Down: return "D-pad Down";
        case Button::Left: return "D-pad Left";
        case Button::Right: return "D-pad Right";
        case Button::L: return "L1 (shoulder)";
        case Button::R: return "R1 (shoulder)";
        case Button::L2: return "L2 (trigger)";
        case Button::R2: return "R2 (trigger)";
        default: return button_name(b);
    }
}

}  // namespace

void App::draw_pad_setup() {
    const bool testing = pad_step_ >= kPadStepCount;
    const Color green = kSetGreen, dark = Color::hex(0x0D0E1A), white = Color::hex(0xFFFFFF);
    draw_header("Controller setup", testing ? pad_name_
                                            : "Step " + std::to_string(pad_step_ + 1) + " of " +
                                                  std::to_string(kPadStepCount));
    // Progress bar.
    g_->round_rect(28, 64, 584, 6, 3, theme::panel_hi);
    int done_w = 584 * std::min(pad_step_, kPadStepCount) / kPadStepCount;
    if (done_w > 0) g_->round_rect(28, 64, std::max(6, done_w), 6, 3, testing ? green : theme::accent);

    auto mapped = [&](Button b) {
        for (auto& kv : pad_map_)
            if (kv.second == b) return true;
        return false;
    };
    auto lit = [&](Button b) {
        for (int c : pad_lit_) {
            auto f = pad_map_.find(c);
            if (f != pad_map_.end() && f->second == b) return true;
        }
        return false;
    };
    // The controller: a filled body; buttons grey until set (green), the one
    // asked for in the accent colour. Modern pad (sticks) or retro pad.
    const Color body = mix(theme::panel_hi, theme::text_faint, 0.18);
    const Color edge = mix(theme::text_faint, theme::panel_hi, 0.35);
    const Color well = mix(theme::bg, theme::panel, 0.5);
    const Color todo = mix(theme::text_faint, body, 0.45);
    struct Look { Color fill, label; bool ring; };
    auto look = [&](Button b) -> Look {
        if (b == Button::None) return {todo, theme::text_faint, false};  // not used by Spark
        bool now = testing ? lit(b) : b == kPadSteps[pad_step_];
        if (now) return {theme::accent, theme::on_accent, true};
        if (mapped(b)) return {green, dark, false};
        return {todo, theme::text, false};
    };
    const int ox = 14, oy = 86;  // the drawing's 390 x 340 box
    auto lbl = [&](const char* t, int cx, int cy, int size, Color c) {
        g_->text(t, Font::Heavy, size, ox + cx, oy + cy - g_->line_height(Font::Heavy, size) / 2, c, Align::Center);
    };
    auto key = [&](Button b, int x, int y, int w, int h, int r, const char* t, int size) {
        Look l = look(b);
        if (l.ring) g_->round_rect(ox + x - 3, oy + y - 3, w + 6, h + 6, r + 3, white);
        g_->round_rect(ox + x, oy + y, w, h, r, edge);
        g_->round_rect(ox + x + 1, oy + y + 1, w - 2, h - 2, std::max(1, r - 1), l.fill);
        if (t && *t) lbl(t, x + w / 2, y + h / 2, size, l.label);
    };
    auto dot = [&](Button b, int cx, int cy, int r, const char* t) { key(b, cx - r, cy - r, 2 * r, 2 * r, r, t, 14); };
    auto disc = [&](int cx, int cy, int r, Color c) { g_->round_rect(ox + cx - r, oy + cy - r, 2 * r, 2 * r, r, c); };
    auto dpad = [&](int cx, int cy, int arm, int half) {  // arm: centre to tip; half: half the width
        struct D { Button b; int x, y, w, h; } d[4] = {
            {Button::Up, cx - half, cy - arm, 2 * half, arm - half},
            {Button::Down, cx - half, cy + half, 2 * half, arm - half},
            {Button::Left, cx - arm, cy - half, arm - half, 2 * half},
            {Button::Right, cx + half, cy - half, arm - half, 2 * half}};
        for (auto& k : d) {
            Look l = look(k.b);
            if (l.ring) g_->round_rect(ox + k.x - 3, oy + k.y - 3, k.w + 6, k.h + 6, 6, white);
            g_->round_rect(ox + k.x, oy + k.y, k.w, k.h, 4, l.fill);
        }
        g_->rect(ox + cx - half, oy + cy - half, 2 * half, 2 * half, todo);
    };

    if (pad_sticks_) {
        // ---- Modern pad ----
        key(Button::L2, 58, 26, 84, 26, 13, "L2", 13);
        key(Button::R2, 248, 26, 84, 26, 13, "R2", 13);
        key(Button::L, 52, 50, 96, 26, 13, "L1", 13);
        key(Button::R, 242, 50, 96, 26, 13, "R1", 13);
        unsigned k = (unsigned(body.r) << 16 | unsigned(body.g) << 8 | body.b) ^ (unsigned(edge.r) << 24) ^ 1u;
        if (!pad_body_ || pad_body_key_ != k) {
            if (pad_body_) SDL_DestroyTexture(pad_body_);
            // The outline as cubic curves (same as the design's SVG path).
            static const float c[][8] = {
                {95, 92, 120, 70, 270, 70, 295, 92},      {295, 92, 330, 96, 352, 112, 362, 150},
                {362, 150, 378, 208, 384, 262, 360, 282}, {360, 282, 340, 298, 318, 290, 300, 262},
                {300, 262, 288, 244, 276, 228, 250, 226}, {250, 226, 220, 226, 170, 226, 140, 226},
                {140, 226, 114, 228, 102, 244, 90, 262},  {90, 262, 72, 290, 50, 298, 30, 282},
                {30, 282, 6, 262, 12, 208, 28, 150},      {28, 150, 38, 112, 60, 96, 95, 92}};
            std::vector<SDL_FPoint> pts;
            for (auto& s : c)
                for (int i = 0; i < 16; ++i) {
                    float t = i / 16.0f, u = 1 - t;
                    float a = u * u * u, b2 = 3 * u * u * t, c2 = 3 * u * t * t, d = t * t * t;
                    pts.push_back({a * s[0] + b2 * s[2] + c2 * s[4] + d * s[6], a * s[1] + b2 * s[3] + c2 * s[5] + d * s[7] - 66});
                }
            pad_body_ = g_->shape(pts, 390, 236, body, edge, 2.5f);
            pad_body_key_ = k;
        }
        if (pad_body_) {
            SDL_Rect dst{ox, oy + 66, 390, 236};
            SDL_RenderCopy(p_.renderer(), pad_body_, nullptr, &dst);
        }
        disc(98, 150, 44, well);
        dpad(98, 150, 34, 10);
        disc(292, 150, 46, well);
        dot(Button::X, 292, 120, 15, "X");
        dot(Button::Y, 262, 150, 15, "Y");
        dot(Button::A, 322, 150, 15, "A");
        dot(Button::B, 292, 180, 15, "B");
        key(Button::Select, 158, 126, 30, 12, 6, nullptr, 0);
        key(Button::Start, 202, 126, 30, 12, 6, nullptr, 0);
        g_->text("SELECT", Font::Semi, 9, ox + 173, oy + 143, theme::text_faint, Align::Center);
        g_->text("START", Font::Semi, 9, ox + 217, oy + 143, theme::text_dim, Align::Center);
        g_->spark_icon(ox + 195, oy + 106, 20, theme::text_faint);
        // The sticks follow the real ones; a moved or clicked stick lights up.
        const PadSticks& st = pad_stick_;
        struct S { int cx; float x, y; bool click; } sticks[2] = {{150, st.lx, st.ly, st.l3}, {240, st.rx, st.ry, st.r3}};
        for (const S& s : sticks) {
            disc(s.cx, 206, 24, well);
            int dx = int(std::lround(s.x * 8)), dy = int(std::lround(s.y * 8));
            bool active = s.click || dx || dy;
            if (s.click) disc(s.cx + dx, 206 + dy, 18, white);
            disc(s.cx + dx, 206 + dy, 15, s.click ? theme::accent : active ? green : todo);
            disc(s.cx + dx, 206 + dy, 9, mix(s.click ? theme::accent : active ? green : todo, theme::bg, 0.25));
        }
    } else {
        // ---- Retro pad ----
        key(Button::L2, 40, 44, 100, 30, 10, "L2", 14);
        key(Button::R2, 250, 44, 100, 30, 10, "R2", 14);
        key(Button::L, 30, 76, 120, 30, 14, "L1", 14);
        key(Button::R, 240, 76, 120, 30, 14, "R1", 14);
        g_->round_rect(ox + 20, oy + 110, 350, 160, 80, edge);
        g_->round_rect(ox + 22, oy + 112, 346, 156, 78, body);
        disc(100, 190, 56, well);
        dpad(100, 190, 42, 12);
        disc(290, 190, 58, well);
        dot(Button::X, 290, 154, 17, "X");
        dot(Button::Y, 254, 190, 17, "Y");
        dot(Button::A, 326, 190, 17, "A");
        dot(Button::B, 290, 226, 17, "B");
        key(Button::Select, 164, 198, 26, 11, 5, nullptr, 0);
        key(Button::Start, 200, 198, 26, 11, 5, nullptr, 0);
        g_->text("SELECT", Font::Semi, 9, ox + 177, oy + 214, theme::text_faint, Align::Center);
        g_->text("START", Font::Semi, 9, ox + 213, oy + 214, theme::text_dim, Align::Center);
        g_->text("SPARK", Font::Pixel, 13, ox + 195, oy + 150, theme::text_faint, Align::Center);
    }

    // ---- What to do (right) ----
    const int px = 412, pw = 212;
    g_->round_rect(px, 96, pw, 316, 16, theme::panel);
    auto wrap = [&](const std::string& text, Font f, int size, int y, Color c) {
        std::string line;
        size_t p = 0;
        int lh = g_->line_height(f, size);
        while (p <= text.size()) {
            size_t sp = text.find(' ', p);
            std::string word = text.substr(p, sp == std::string::npos ? std::string::npos : sp - p);
            std::string trial = line.empty() ? word : line + " " + word;
            if (!line.empty() && g_->text_width(trial, f, size) > pw - 32) {
                g_->text(line, f, size, px + 16, y, c);
                y += lh;
                line = word;
            } else {
                line = trial;
            }
            if (sp == std::string::npos) break;
            p = sp + 1;
        }
        if (!line.empty()) {
            g_->text(line, f, size, px + 16, y, c);
            y += lh;
        }
        return y;
    };
    int y = 116;
    if (!testing) {
        y = wrap("Press the button you want for", Font::Body, 15, y, theme::text_dim) + 4;
        y = wrap(pad_step_name(kPadSteps[pad_step_]), Font::Heavy, 26, y, theme::accent) + 10;
        y = wrap(pad_id_.empty() ? "Use the controller you want to set up."
                                 : "No such button? Hold any button for 2 seconds to skip it.",
                 Font::Body, 14, y, theme::text_faint);
    } else {
        y = wrap("All buttons set", Font::Heavy, 26, y, green) + 8;
        y = wrap(mapped(Button::Start) ? "Press any button or move a stick to see it light up. Press Start to save, or hold B to start over."
                                       : "Press any button to see it light up. Press Enter on a keyboard to save.",
                 Font::Body, 14, y, theme::text_dim);
    }
    if (!pad_note_.empty()) wrap(pad_note_, Font::Semi, 14, y + 8, theme::danger);

    auto held_b = pad_map_.find(pad_held_);
    bool show_hold = !testing || (held_b != pad_map_.end() && held_b->second == Button::B);
    if (pad_held_ >= 0 && !pad_held_used_ && show_hold) {  // hold-to-skip / start-over progress
        double t = std::min(1.0, since(pad_held_since_) / kPadSkipHold);
        g_->round_rect(px + 16, 340, pw - 32, 5, 2, theme::line);
        g_->round_rect(px + 16, 340, std::max(5, int((pw - 32) * t)), 5, 2, theme::accent);
    }
    // Legend.
    int lx = px + 16;
    for (auto [c, name] : {std::pair<Color, const char*>{green, "Set"}, {theme::accent, "Now"}, {theme::line, "To do"}}) {
        g_->round_rect(lx, 382, 12, 12, 6, c);
        lx += 18 + g_->text(name, Font::Body, 14, lx + 18, 379, theme::text_dim) + 14;
    }

    if (testing) draw_help({{"Start", "Save"}, {"Hold B", "Start over"}, {"Esc", "Cancel"}});
    else draw_help({{"Hold", "Skip this button"}, {"Esc", "Cancel without saving"}});
}
}  // namespace spark
