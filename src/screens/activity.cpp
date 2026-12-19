// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../app_common.h"

namespace spark {


// ---------------------------------------------------------------------------
// Activity: play time from spark/activity.tsv.
// ---------------------------------------------------------------------------

void App::draw_activity() {
    const auto& sessions = activity_.sessions();
    draw_header("Activity", plural(int(sessions.size()), "session", "sessions"));
    const auto& systems = Library::systems();

    if (sessions.empty()) {
        g_->round_rect(28, 80, 584, 200, 14, theme::panel);
        g_->text("Nothing played yet", Font::Semi, 22, kScreenW / 2, 140, theme::text, Align::Center);
        g_->text("Play time shows up here after you play a game.", Font::Body, 17, kScreenW / 2, 176,
                 theme::text_dim, Align::Center);
        g_->text("More on the upload page, under Activity.", Font::Body, 16, kScreenW / 2, 204,
                 theme::text_faint, Align::Center);
        draw_help({{"B", "Back"}});
        return;
    }

    // Days, in local time.
    time_t now = time(nullptr);
    struct tm today{};
    localtime_r(&now, &today);
    today.tm_hour = today.tm_min = today.tm_sec = 0;
    long long midnight = (long long)mktime(&today);
    auto day_of = [&](long long t) -> int {  // 0 = today, 1 = yesterday, ...; -1 if unknown/future
        if (!Activity::known_date(t) || t >= midnight + 86400) return -1;
        return t >= midnight ? 0 : int((midnight - t + 86399) / 86400);
    };

    long long week = 0, days[7] = {};
    std::map<std::string, long long> per_game, per_system;
    std::map<std::string, std::string> titles, game_system;
    for (const Session& s : sessions) {
        int d = day_of(s.start);
        if (d >= 0 && d < 7) {
            week += s.seconds;
            days[d] += s.seconds;
        }
        std::string key = s.path.empty() ? "@" + s.title : s.path;
        per_game[key] += s.seconds;
        titles[key] = s.title;
        game_system[key] = s.system;
        per_system[s.system] += s.seconds;
    }

    // Three numbers across the top.
    struct Stat { const char* label; std::string value; };
    Stat stats[3] = {{"This week", Activity::duration(week)},
                     {"All time", Activity::duration(activity_.total_seconds())},
                     {"Games played", std::to_string(per_game.size())}};
    for (int i = 0; i < 3; ++i) {
        int x = 28 + i * 198, w = 188;
        g_->round_rect(x, 66, w, 66, 12, theme::panel);
        g_->text(stats[i].label, Font::Body, 15, x + 14, 74, theme::text_dim);
        g_->text(stats[i].value, Font::Heavy, 22, x + 14, 96, i == 0 ? theme::accent : theme::text, Align::Left,
                 w - 28);
    }

    auto system_of = [&](const std::string& id) -> const System* {
        for (const System& s : systems)
            if (s.id == id) return &s;
        return nullptr;
    };

    // Most played (left).
    g_->text("Most played", Font::Semi, 17, 28, 146, theme::text_dim);
    std::vector<std::pair<long long, std::string>> top;
    for (const auto& kv : per_game) top.push_back({kv.second, kv.first});
    std::sort(top.begin(), top.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    long long top_max = top.empty() ? 1 : std::max(1LL, top[0].first);
    for (int i = 0; i < std::min<int>(6, int(top.size())); ++i) {
        int y = 172 + i * 43;
        const System* sys = system_of(game_system[top[i].second]);
        Color c = sys ? Color::hex(sys->color) : theme::text_faint;
        g_->round_rect(28, y + 4, 6, 30, 3, c);
        g_->text(titles[top[i].second], Font::Semi, 17, 44, y, theme::text, Align::Left, 230);
        g_->text(Activity::duration(top[i].first), Font::Body, 15, 344, y + 2, theme::text_dim, Align::Right);
        int bw = std::max(4, int(296 * top[i].first / top_max));
        g_->round_rect(44, y + 26, 300, 6, 3, theme::panel);
        g_->round_rect(44, y + 26, bw, 6, 3, c);
    }

    // Last 7 days (right, top).
    const int rx = 372, rw = 240;
    g_->text("Last 7 days", Font::Semi, 17, rx, 146, theme::text_dim);
    g_->round_rect(rx, 172, rw, 118, 12, theme::panel);
    long long dmax = 1;
    for (long long d : days) dmax = std::max(dmax, d);
    static const char* kDay[7] = {"S", "M", "T", "W", "T", "F", "S"};
    for (int i = 0; i < 7; ++i) {
        int d = 6 - i;  // oldest on the left
        int bx = rx + 14 + i * 32, bh = days[d] ? std::max(4, int(70 * days[d] / dmax)) : 2;
        g_->round_rect(bx, 172 + 82 - bh, 20, bh, 4, d == 0 ? theme::accent : theme::text_faint);
        int wd = (today.tm_wday - d + 7) % 7;
        g_->text(kDay[wd], Font::Semi, 14, bx + 10, 172 + 90, d == 0 ? theme::text : theme::text_dim, Align::Center);
    }

    // By system (right, bottom).
    g_->text("By system", Font::Semi, 17, rx, 302, theme::text_dim);
    std::vector<std::pair<long long, std::string>> bys;
    for (const auto& kv : per_system) bys.push_back({kv.second, kv.first});
    std::sort(bys.begin(), bys.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    long long total = std::max(1LL, activity_.total_seconds());
    for (int i = 0; i < std::min<int>(4, int(bys.size())); ++i) {
        int y = 328 + i * 26;
        const System* sys = system_of(bys[i].second);
        std::string name = sys ? sys->name : bys[i].second.rfind("core:", 0) == 0 ? bys[i].second.substr(5) : bys[i].second;
        g_->round_rect(rx, y + 4, 12, 12, 3, sys ? Color::hex(sys->color) : theme::text_faint);
        g_->text(name, Font::Body, 16, rx + 20, y, theme::text, Align::Left, 150);
        g_->text(std::to_string(int(100 * bys[i].first / total + 0.5)) + "%", Font::Semi, 15, rx + rw, y + 1,
                 theme::text_dim, Align::Right);
    }

    draw_help({{"B", "Back"}});
    if (!art_status_shown())
        g_->text("More on the upload page", Font::Body, 15, kScreenW - 24, kHelpY + 11, theme::text_faint, Align::Right);
}
}  // namespace spark
