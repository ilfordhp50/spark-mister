// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apps > 1Retro: cloud saves. Install, link with a QR code, then sync.
#include "../app_common.h"

#include "../../third_party/qrcodegen/qrcodegen.hpp"

namespace spark {

namespace {
// Rows on the signed-in screen.
enum CloudRow { kRowSync, kRowActivity, kRowBackground, kRowScreens, kRowStates, kRowSignOut, kRowCount };

std::string ago(long t) {
    if (t <= 0) return "never";
    long d = long(std::time(nullptr)) - t;
    if (d < 60) return "just now";
    if (d < 3600) return std::to_string(d / 60) + " min ago";
    if (d < 86400) return std::to_string(d / 3600) + (d < 7200 ? " hour ago" : " hours ago");
    return std::to_string(d / 86400) + (d < 172800 ? " day ago" : " days ago");
}

const OneRetro::Setting* find_setting(const OneRetro::Info& in, const char* key) {
    for (const auto& s : in.settings)
        if (s.key == key) return &s;
    return nullptr;
}

std::string choice_label(const OneRetro::Setting* s) {
    if (!s) return "";
    for (const auto& c : s->choices)
        if (c.value == s->value) return c.value == "default" ? "Same as website" : c.label;
    return s->value;
}
}  // namespace

void App::open_cloud() {
    View v{Screen::Cloud};
    push(v);
    oneretro_->pause();
}

std::string App::cloud_status() {
    OneRetro::Info in = oneretro_->info();
    if (!oneretro_->installed() && in.state != OneRetro::State::Installing) return "Not set up";
    switch (in.state) {
        case OneRetro::State::Installing: return "Installing\xE2\x80\xA6";
        case OneRetro::State::Linked:
            return in.busy.empty() ? (in.watching || in.paused
                                          ? (in.last_sync ? "On \xC2\xB7 synced " + ago(in.last_sync) : "On")
                                          : "Synced " + ago(in.last_sync))
                                   : "Syncing\xE2\x80\xA6";
        case OneRetro::State::Linking:
        case OneRetro::State::NotLinked: return "Not linked yet";
        default: return "Open to set up";
    }
}

void App::handle_cloud(Button b) {
    View& v = top();
    OneRetro::Info in = oneretro_->info();
    if (b == Button::B) {
        pop();
        oneretro_->resume();
        return;
    }
    if (!in.busy.empty() && b != Button::Up && b != Button::Down &&
        !(b == Button::A && v.sel == kRowActivity && in.state == OneRetro::State::Linked))
        return;  // let it finish
    bool installed = oneretro_->installed();
    if (!installed || in.state == OneRetro::State::NotInstalled) {
        if (b == Button::A) oneretro_->install();
        return;
    }
    if (in.state == OneRetro::State::NotLinked || in.state == OneRetro::State::Problem) {
        if (b == Button::A) oneretro_->start_link();
        return;
    }
    if (in.state == OneRetro::State::Linking) {
        if (b == Button::X || (b == Button::A && in.code_expires && std::time(nullptr) >= in.code_expires))
            oneretro_->start_link();
        return;
    }
    // Signed in.
    switch (b) {
        case Button::Up: v.sel = (v.sel + kRowCount - 1) % kRowCount; return;
        case Button::Down: v.sel = (v.sel + 1) % kRowCount; return;
        case Button::Left:
        case Button::Right:
        case Button::A: break;
        default: return;
    }
    auto cycle = [&](const char* key) {
        const OneRetro::Setting* s = find_setting(in, key);
        if (!s || s->choices.empty()) return;
        size_t k = 0;
        for (size_t i = 0; i < s->choices.size(); ++i)
            if (s->choices[i].value == s->value) k = i;
        k = (k + (b == Button::Left ? s->choices.size() - 1 : 1)) % s->choices.size();
        oneretro_->set_setting(key, s->choices[k].value);
    };
    switch (v.sel) {
        case kRowSync:
            if (b == Button::A) oneretro_->sync_now();
            break;
        case kRowActivity:
            if (b == Button::A) push(View{Screen::CloudLog});
            break;
        case kRowBackground: oneretro_->set_background(!(in.watching || in.paused)); break;
        case kRowScreens: cycle("screenshots"); break;
        case kRowStates: cycle("savestates"); break;
        case kRowSignOut:
            if (b == Button::A) {
                if (v.confirm != 1) {
                    v.confirm = 1;  // press again to confirm
                    return;
                }
                oneretro_->sign_out();
            }
            break;
    }
    v.confirm = 0;
}

void App::draw_qr(const std::string& text, int x, int y, int size) {
    using qrcodegen::QrCode;
    QrCode qr = QrCode::encodeText(text.c_str(), QrCode::Ecc::MEDIUM);
    int n = qr.getSize(), quiet = 3;
    int cell = std::max(1, size / (n + 2 * quiet));
    int total = cell * (n + 2 * quiet);
    int ox = x + (size - total) / 2, oy = y + (size - total) / 2;
    g_->round_rect(ox, oy, total, total, 8, Color::hex(0xFFFFFF));
    SDL_SetRenderDrawColor(p_.renderer(), 0x10, 0x12, 0x1E, 255);
    for (int r = 0; r < n; ++r)
        for (int c = 0; c < n; ++c)
            if (qr.getModule(c, r)) {
                SDL_Rect q{ox + (c + quiet) * cell, oy + (r + quiet) * cell, cell, cell};
                SDL_RenderFillRect(p_.renderer(), &q);
            }
}

void App::draw_cloud() {
    View& v = top();
    OneRetro::Info in = oneretro_->info();
    bool installed = oneretro_->installed();
    const Color tile = Color::hex(0x3E8BFF), dark = Color::hex(0x0D0E1A);
    auto spin = [&](int x, int y, int r) {
        g_->spinner(x, y, r, since(started_), theme::accent);
        dirty_ = true;
    };

    if (!installed || in.state == OneRetro::State::NotInstalled || in.state == OneRetro::State::Installing) {
        draw_header("1Retro", "Cloud saves");
        g_->round_rect(24, 76, 592, 300, 16, theme::panel);
        g_->round_rect(48, 100, 88, 88, 20, tile);
        draw_cloud_icon(92, 146, 56, dark);
        g_->text("Back up your saves, and play on", Font::Heavy, 22, 160, 104, theme::text);
        g_->text("where you left off", Font::Heavy, 22, 160, 132, theme::text);
        g_->text_lines("1Retro copies your game saves to the cloud as you play, and brings back saves from your other "
                       "devices, like a handheld or an emulator.",
                       Font::Body, 15, 160, 170, theme::text_dim, 430, 3, g_->line_height(Font::Body, 15));
        g_->text("You'll need a 1Retro account. The free plan holds 50 MB of saves on 5 devices.", Font::Body, 13, 48,
                 250, theme::text_faint, Align::Left, 544);
        if (in.state == OneRetro::State::Installing) {
            spin(60, 316, 10);
            g_->text(in.busy, Font::Semi, 16, 82, 306, theme::text);
        } else {
            g_->round_rect(48, 296, 230, 46, 23, theme::accent);
            g_->text("Turn on cloud saves", Font::Heavy, 16, 163, 308, theme::on_accent, Align::Center);
            if (!in.problem.empty())
                g_->text_lines(in.problem, Font::Body, 13, 296, 300, theme::danger, 300, 2, g_->line_height(Font::Body, 13));
        }
        g_->text("Spark installs 1Retro's MiSTer tool, and update_all keeps it up to date.", Font::Body, 12, 24, 392,
                 theme::text_faint);
        draw_help({{"A", "Turn on"}, {"B", "Back"}});
        return;
    }

    if (in.state != OneRetro::State::Linked) {
        draw_header("Link this MiSTer", "1Retro");
        bool expired = in.code_expires && std::time(nullptr) >= in.code_expires;
        if (in.state == OneRetro::State::Linking && !in.code.empty() && !in.link_url.empty() && !expired) {
            g_->round_rect(24, 76, 230, 300, 16, theme::panel);
            draw_qr(in.link_url, 39, 86, 200);
            std::string shown = in.link_url;
            for (const char* p : {"https://", "http://"})
                if (shown.rfind(p, 0) == 0) shown = shown.substr(std::strlen(p));
            g_->text(g_->ellipsize(shown, Font::Semi, 12, 210), Font::Semi, 12, 139, 296, theme::text_dim, Align::Center);
            g_->text("Scan with your phone", Font::Body, 12, 139, 318, theme::text_faint, Align::Center);
            g_->text("or open the address", Font::Body, 12, 139, 334, theme::text_faint, Align::Center);
            int x = 276;
            const char* steps[] = {"Scan the code, or open the address", "Log in to 1Retro", "Type this code:"};
            for (int k = 0; k < 3; ++k) {
                int y = 86 + k * 36;
                g_->round_rect(x, y, 26, 26, 13, theme::accent);
                g_->text(std::to_string(k + 1), Font::Heavy, 14, x + 13, y + 4, theme::on_accent, Align::Center);
                g_->text(steps[k], Font::Semi, 16, x + 38, y + 3, theme::text);
            }
            // The code, one big box per letter.
            int n = int(in.code.size()), bw = 62, gap = 10, cx = x + 8;
            for (int k = 0; k < n && k < 6; ++k) {
                g_->round_rect(cx + k * (bw + gap), 200, bw, 74, 12, theme::panel_hi);
                g_->round_frame(cx + k * (bw + gap), 200, bw, 74, 12, 2, theme::accent);
                g_->text(in.code.substr(k, 1), Font::Heavy, 40, cx + k * (bw + gap) + bw / 2, 211, theme::text, Align::Center);
            }
            long left = std::max(0L, in.code_expires - long(std::time(nullptr)));
            char t[48];
            std::snprintf(t, sizeof t, "The code works for %ld:%02ld more", left / 60, left % 60);
            g_->text(t, Font::Body, 14, x, 292, theme::text_dim);
            spin(x + 8, 330, 7);
            g_->text("Waiting for you to type it\xE2\x80\xA6", Font::Body, 14, x + 24, 321, theme::text_dim);
            draw_help({{"X", "New code"}, {"B", "Back"}});
        } else {
            g_->round_rect(24, 76, 592, 300, 16, theme::panel);
            g_->round_rect(48, 100, 88, 88, 20, tile);
            draw_cloud_icon(92, 146, 56, dark);
            if (!in.busy.empty()) {
                spin(172, 146, 10);
                g_->text(in.busy, Font::Semi, 18, 194, 135, theme::text);
            } else {
                g_->text(expired ? "That code has run out" : "1Retro is installed", Font::Heavy, 22, 160, 112, theme::text);
                g_->text_lines("Link this MiSTer to your 1Retro account to start syncing. You'll get a code to type on your phone.",
                               Font::Body, 15, 160, 146, theme::text_dim, 430, 3, g_->line_height(Font::Body, 15));
                g_->round_rect(48, 296, 230, 46, 23, theme::accent);
                g_->text(expired ? "Get a new code" : "Link this MiSTer", Font::Heavy, 16, 163, 308, theme::on_accent,
                         Align::Center);
                if (!in.problem.empty())
                    g_->text_lines(in.problem, Font::Body, 13, 296, 300, theme::danger, 300, 2, g_->line_height(Font::Body, 13));
            }
            draw_help({{"A", expired ? "New code" : "Link"}, {"B", "Back"}});
        }
        return;
    }

    // Signed in.
    draw_header("1Retro", in.account.empty() ? "Signed in" : "Signed in as " + in.account);
    // Summary card.
    g_->round_rect(24, 72, 592, 92, 16, theme::panel);
    g_->round_rect(40, 88, 60, 60, 14, tile);
    draw_cloud_icon(70, 119, 38, dark);
    if (!in.busy.empty()) {
        spin(126, 104, 8);
        g_->text(in.busy, Font::Heavy, 18, 142, 94, theme::text);
    } else {
        g_->text(in.watching || in.paused ? "Your saves are syncing" : "Background sync is off", Font::Heavy, 18, 116, 92, theme::text);
    }
    std::string line = plural(in.saves, "save", "saves") + " backed up  \xC2\xB7  last sync " + ago(in.last_sync);
    g_->text(line, Font::Body, 14, 116, 122, theme::text_dim);
    if (!in.problem.empty())
        g_->text(g_->ellipsize(in.problem, Font::Body, 13, 480), Font::Body, 13, 116, 142, theme::danger);
    else if (!in.last_summary.empty() && in.busy.empty())
        g_->text(in.last_summary + ".", Font::Body, 13, 116, 142, theme::text_faint);

    struct Row { std::string label, value, about; };
    Row rows[kRowCount] = {
        {"Sync now", "", "Send what changed here, and bring back what changed on your other devices."},
        {"Recent activity", oneretro_->activity().empty() ? "" : plural(int(oneretro_->activity().size()), "item", "items"),
         "Saves, save states and screenshots that went up or came down."},
        {"Background sync", in.watching || in.paused ? "On" : "Off",
         "Keep syncing while you play, and start again whenever the MiSTer is switched on."},
        {"Screenshots", choice_label(find_setting(in, "screenshots")),
         "Send screenshots along with your saves. \"Same as website\" follows your 1Retro settings."},
        {"Save states", choice_label(find_setting(in, "savestates")),
         "Sync save states too, on plans that include them. \"Same as website\" follows your 1Retro settings."},
        {"Sign out", "", v.confirm == 1 ? "Press A again to sign out. Your saves stay on this MiSTer."
                                     : "Stop syncing, and forget the account on this MiSTer."},
    };
    const int top = 172, rh = 34, gap = 4;
    for (int i = 0; i < kRowCount; ++i) {
        bool sel = i == v.sel;
        int y = top + i * (rh + gap);
        g_->round_rect(24, y, 592, rh, 10, sel ? theme::panel_hi : theme::panel);
        if (sel) g_->round_frame(24, y, 592, rh, 10, 2, theme::accent);
        Color lc = i == kRowSignOut && sel && v.confirm == 1 ? theme::danger : theme::text;
        g_->text(rows[i].label, Font::Semi, 16, 42, y + 7, lc);
        if (!rows[i].value.empty()) {
            bool cyc = i != kRowSync && i != kRowSignOut && i != kRowActivity;
            std::string val = cyc && sel ? "\xE2\x80\xB9  " + rows[i].value + "  \xE2\x80\xBA" : rows[i].value;
            g_->text(val, Font::Semi, 15, 598, y + 8, sel ? theme::accent : theme::text_dim, Align::Right);
        }
    }
    g_->text_lines(rows[v.sel].about, Font::Body, 13, 28, top + kRowCount * (rh + gap) + 4, theme::text_faint, 584, 2,
                   g_->line_height(Font::Body, 13));
    draw_help({{"A", v.sel == kRowSync       ? "Sync"
                     : v.sel == kRowSignOut  ? "Sign out"
                     : v.sel == kRowActivity ? "Open"
                                             : "Change"},
               {"B", "Back"}});
}

namespace {
// "saves/SNES/Chrono Trigger (USA).sav" -> "Chrono Trigger (USA)", "SNES"
void split_path(const std::string& path, std::string& name, std::string& system) {
    std::string p = path;
    size_t s = p.rfind('/');
    name = s == std::string::npos ? p : p.substr(s + 1);
    size_t dot = name.rfind('.');
    if (dot != std::string::npos && dot > 0) name = name.substr(0, dot);
    system.clear();
    for (const char* top : {"saves/", "savestates/", "screenshots/"}) {
        size_t t = p.find(top);
        if (t == std::string::npos) continue;
        size_t a = t + std::strlen(top), e = p.find('/', a);
        if (e != std::string::npos) system = p.substr(a, e - a);
        break;
    }
}
}  // namespace

void App::handle_cloud_log(Button b) {
    View& v = top();
    int n = int(oneretro_->activity().size());
    switch (b) {
        case Button::B: pop(); return;
        case Button::Up: if (v.sel > 0) --v.sel; break;
        case Button::Down: if (v.sel + 1 < n) ++v.sel; break;
        case Button::L: v.sel = std::max(0, v.sel - 7); break;
        case Button::R: v.sel = std::max(0, std::min(n - 1, v.sel + 7)); break;
        default: return;
    }
}

void App::draw_cloud_log() {
    View& v = top();
    std::vector<OneRetro::Activity> all = oneretro_->activity();
    draw_header("Recent activity", "1Retro");
    if (all.empty()) {
        g_->round_rect(24, 76, 592, 120, 16, theme::panel);
        g_->text("Nothing yet", Font::Heavy, 20, 48, 100, theme::text);
        g_->text_lines("Saves, save states and screenshots show up here after Spark syncs them with Sync now. "
                       "Background sync keeps its own record on 1Retro's website.",
                       Font::Body, 14, 48, 132, theme::text_dim, 544, 3, g_->line_height(Font::Body, 14));
        draw_help({{"B", "Back"}});
        return;
    }
    const int rows = 7, top = 76, rh = 48, gap = 4;
    if (v.sel < v.top) v.top = v.sel;
    if (v.sel >= v.top + rows) v.top = v.sel - rows + 1;
    for (int r = 0; r < rows && v.top + r < int(all.size()); ++r) {
        const OneRetro::Activity& a = all[size_t(v.top + r)];
        int y = top + r * (rh + gap);
        bool sel = v.top + r == v.sel;
        g_->round_rect(24, y, 592, rh, 10, sel ? theme::panel_hi : theme::panel);
        if (sel) g_->round_frame(24, y, 592, rh, 10, 2, theme::accent);
        bool up = a.kind.find("Uploaded") != std::string::npos;
        bool down = a.kind.find("Downloaded") != std::string::npos;
        std::string badge = up ? "Up" : down ? "Down" : a.kind == "Conflict" ? "Conflict" : "Removed";
        Color bc = up ? theme::accent : down ? Color::hex(0x3E8BFF) : theme::danger;
        int bw = g_->text_width(badge, Font::Semi, 12) + 16;
        g_->round_rect(38, y + 14, bw, 20, 10, bc);
        g_->text(badge, Font::Semi, 12, 38 + bw / 2, y + 16, theme::on_accent, Align::Center);
        std::string name, system;
        split_path(a.path, name, system);
        if (!a.name.empty()) name = a.name;
        bool state = a.kind.find("SaveState") != std::string::npos;
        std::string slot;
        if (state && a.name.empty()) {  // "Super Metroid (USA)_1" -> "Super Metroid (USA)", slot 1
            size_t u = name.rfind('_');
            if (u != std::string::npos && u + 1 < name.size() &&
                name.find_first_not_of("0123456789", u + 1) == std::string::npos) {
                slot = " " + name.substr(u + 1);
                name = name.substr(0, u);
            }
        }
        std::string what = state                                             ? "Save state" + slot
                           : a.kind.find("Screenshot") != std::string::npos ? "Screenshot"
                                                                            : "Save";
        int x = 38 + bw + 12;
        g_->text(g_->ellipsize(name, Font::Semi, 15, 470 - bw), Font::Semi, 15, x, y + 6, theme::text);
        g_->text(what + (system.empty() ? "" : "  \xC2\xB7  " + system), Font::Body, 13, x, y + 26, theme::text_dim);
        g_->text(ago(a.time), Font::Body, 13, 598, y + 16, theme::text_faint, Align::Right);
    }
    std::string count = std::to_string(v.sel + 1) + " of " + std::to_string(all.size());
    draw_help({{"L1", "Page up"}, {"R1", "Page down"}, {"B", "Back"}});
    g_->text(count, Font::Body, 13, 616, kHelpY + 12, theme::text_faint, Align::Right);
}

}  // namespace spark
