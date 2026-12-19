// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../app_common.h"

namespace spark {

// Tells the Discord helper what's on: a game (with when it started), or
// browsing Spark. Called when that changes.
void App::publish_now_playing(int game, const std::string& system_id, const std::string& title) {
    auto q = [](const std::string& s) {
        std::string o = "\"";
        for (unsigned char c : s) {
            if (c == '"' || c == '\\') o += '\\';
            if (c >= 0x20) o += char(c);
        }
        return o + "\"";
    };
    std::string j = "{\"ok\":true,\"enabled\":true,\"spark\":\"" SPARK_VERSION "\"";
    if (title.empty()) {
        j += ",\"state\":\"browsing\"";
        if (radio_ && radio_->state() == Radio::State::Playing)
            j += ",\"radio\":{\"station\":" + q(radio_->playing_name()) + ",\"song\":" + q(radio_->title()) +
                 ",\"since\":" + std::to_string(radio_->since()) + "}";
    } else {
        std::string sys_name, console;
        for (const System& s : Library::systems())
            if (s.id == system_id) {
                sys_name = s.name;
                console = "https://raw.githubusercontent.com/ilfordhp50/spark-mister/main/assets/consoles/" + s.id + ".png";
            }
        if (system_id == "Arcade") console.clear();  // no picture of its own
        std::string art = game >= 0 && settings_.box_art ? art_->public_url(lib_.games()[game]) : "";
        j += ",\"state\":\"playing\",\"game\":" + q(title) + ",\"system\":" + q(sys_name) +
             ",\"system_id\":" + q(system_id) + ",\"from_menu\":" + (game < 0 ? "true" : "false") +
             ",\"since\":" + std::to_string((long long)std::time(nullptr)) + ",\"art\":" + q(art) +
             ",\"console\":" + q(console);
    }
    np_ = j;
    push_live();
}

void App::push_live() {
    if (!web_) return;
    web_->set_now_playing(settings_.discord && !np_.empty() ? np_ + "}" : "");
    auto q = [](const std::string& s) {
        std::string o = "\"";
        for (unsigned char c : s) {
            if (c == '"' || c == '\\') o += '\\';
            if (c >= 0x20) o += char(c);
        }
        return o + "\"";
    };
    std::string j = np_.empty() ? "{\"state\":\"browsing\"" : np_;
    // The radio, in full: the page shows it and its buttons.
    const char* st = "off";
    switch (radio_->state()) {
        case Radio::State::Connecting: st = "connecting"; break;
        case Radio::State::Playing: st = "playing"; break;
        case Radio::State::Error: st = "error"; break;
        default: break;
    }
    std::string url = radio_->playing_url();
    if (radio_->state() == Radio::State::Off && !radio_resume_.empty()) {
        st = "paused";  // stopped for a game, back after it
        url = radio_resume_;
    }
    std::string name = radio_->playing_name(), about;
    for (const Station& s : radio_->stations())
        if (s.url == url) {
            name = s.name;
            about = s.about;
        }
    j += std::string(",\"player\":{\"state\":\"") + st + "\",\"url\":" + q(url) + ",\"station\":" + q(name) +
         ",\"about\":" + q(about) + ",\"song\":" + q(radio_->state() == Radio::State::Playing ? radio_->title() : "") +
         ",\"since\":" + std::to_string(radio_->since()) + ",\"error\":" +
         q(radio_->state() == Radio::State::Error ? radio_->error() : "") + ",\"volume\":" +
         std::to_string(settings_.radio_volume) + ",\"in_games\":" + (settings_.radio_in_games ? "true" : "false") +
         ",\"favorites\":[";
    bool first = true;
    for (const Station& s : radio_->stations())
        if (radio_->favorite(s.url)) {
            j += std::string(first ? "" : ",") + q(s.url);
            first = false;
        }
    j += "]}";
    // The last game played, for Home.
    std::vector<int> rec = lib_.scanning() ? std::vector<int>() : lib_.recent();
    if (!rec.empty()) {
        const Game& g = lib_.games()[rec[0]];
        std::string prefix = p_.root + "/";
        std::string rel = g.path.compare(0, prefix.size(), prefix) == 0 ? g.path.substr(prefix.size()) : g.path;
        j += ",\"last\":{\"title\":" + q(g.title) + ",\"system\":" + q(Library::systems()[g.system].name) +
             ",\"system_id\":" + q(Library::systems()[g.system].id) + ",\"path\":" + q(rel) + ",\"seconds\":" +
             std::to_string(activity_.seconds_for(g.path)) + "}";
    }
    web_->set_live(j + "}");
}

namespace {
struct SourceKey {
    const char* key;
    SetRow row;
};
const SourceKey kSourceKeys[] = {
    {"art_libretro", SetRow::SrcArtLibretro}, {"art_ss", SetRow::SrcArtSS},   {"art_guess", SetRow::SrcGuess},
    {"meta_libretro", SetRow::SrcMetaLibretro}, {"tgdb", SetRow::TheGamesDB}, {"wiki", SetRow::Wiki},
    {"meta_gamelist", SetRow::SrcGamelist},
};
std::string json_str(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        if (c >= 0x20) o += char(c);
    }
    return o + "\"";
}
}  // namespace

bool App::source_on(SetRow r) const {
    switch (r) {
        case SetRow::SrcArtLibretro: return settings_.art_libretro;
        case SetRow::SrcArtSS: return settings_.art_ss;
        case SetRow::SrcGuess: return settings_.art_libretro && settings_.art_guess;
        case SetRow::SrcMetaLibretro: return settings_.meta_libretro;
        case SetRow::TheGamesDB: return settings_.tgdb && tgdb_->has_key();
        case SetRow::Wiki: return settings_.wiki;
        case SetRow::SrcGamelist: return settings_.meta_gamelist;
        default: return false;
    }
}

// The page's Sources and Hide systems sections: the same switches as the TV's.
void App::publish_prefs() {
    std::string out = "{\"sources\":[";
    bool first = true;
    for (const SourceKey& s : kSourceKeys) {
        std::string label, value, about;
        row_text(s.row, label, value, about);
        for (const char* from : {" on the upload page, under Accounts,", " on the upload page."}) {
            size_t at = about.find(from);
            if (at != std::string::npos) about.replace(at, std::strlen(from), from[19] == ',' ? " under Accounts," : " under Accounts.");
        }
        bool can = !(s.row == SetRow::SrcGuess && !settings_.art_libretro) &&
                   !(s.row == SetRow::TheGamesDB && !tgdb_->has_key());
        out += std::string(first ? "" : ",") + "{\"key\":\"" + s.key + "\",\"label\":" + json_str(label) +
               ",\"about\":" + json_str(about) + ",\"on\":" + (source_on(s.row) ? "true" : "false") +
               ",\"can\":" + (can ? "true" : "false") + "}";
        first = false;
    }
    out += "],\"theme\":" + json_str(settings_.theme) + ",\"systems\":[";
    first = true;
    const auto& systems = Library::systems();
    for (int i = 0; i < int(systems.size()); ++i) {
        int n = lib_.count_all(i);
        if (n == 0) continue;
        out += std::string(first ? "" : ",") + "{\"id\":" + json_str(systems[i].id) + ",\"name\":" +
               json_str(systems[i].name) + ",\"games\":" + std::to_string(n) + ",\"hidden\":" +
               (lib_.hidden(i) ? "true" : "false") + "}";
        first = false;
    }
    web_->set_prefs(out + "]}");
}

void App::handle_web_prefs() {
    std::vector<WebServer::PrefCmd> cmds = web_->take_pref_cmds();
    if (cmds.empty()) return;
    for (const WebServer::PrefCmd& c : cmds) {
        if (c.is_system) {
            for (const auto& s : Library::systems())
                if (s.id == c.key) set_system_hidden(c.key, c.on);
            continue;
        }
        for (const SourceKey& s : kSourceKeys) {
            if (c.key != s.key || source_on(s.row) == c.on) continue;
            if (s.row == SetRow::TheGamesDB && !tgdb_->has_key()) continue;
            if (s.row == SetRow::SrcGuess && !settings_.art_libretro) continue;
            change_setting(s.row, Button::A);
        }
    }
    dirty_ = true;
    publish_prefs();
}

// The page's radio buttons: the same as on the TV's Radio screen.
void App::handle_web_radio() {
    std::vector<WebServer::RadioCmd> cmds = web_->take_radio_cmds();
    if (cmds.empty()) return;
    const auto& list = radio_->stations();
    for (const WebServer::RadioCmd& c : cmds) {
        if (c.action == "play") {
            for (const Station& s : list)
                if (s.url == c.url) radio_->play(s);
        } else if (c.action == "stop") {
            radio_->stop();
            radio_resume_.clear();
        } else if ((c.action == "next" || c.action == "prev") && !list.empty()) {
            int cur = -1, n = int(list.size());
            for (int i = 0; i < n; ++i)
                if (list[i].url == radio_->playing_url()) cur = i;
            int next = cur < 0 ? 0 : (cur + (c.action == "next" ? 1 : n - 1)) % n;
            radio_->play(list[next]);
        } else if (c.action == "favorite" && !c.url.empty()) {
            radio_->toggle_favorite(c.url);
        } else if (c.action == "volume") {
            settings_.radio_volume = std::max(0, std::min(100, c.value));
            radio_->set_volume(settings_.radio_volume);
            settings_.save(p_.spark_dir());
        }
    }
    dirty_ = true;
    push_live();
}

void App::start_web() {
    const char* env = std::getenv("SPARK_WEB_PORT");  // tests
    bool ok = env && *env ? web_->start(std::atoi(env)) : (web_->start(80) || web_->start(8080));
    if (!ok) std::fprintf(stderr, "spark: upload page: can't open a port\n");
}

void App::update_web() {
    Updater::State us = updater_->state();
    if (us != shown_update_) {
        shown_update_ = us;
        dirty_ = true;
        if (us == Updater::State::Installed) {
            View v{Screen::Message};
            v.title = "Spark " + updater_->latest() + " is installed";
            v.body = "Spark will restart to finish. It only takes a few seconds.";
            v.confirm = kConfirmRestart;
            v.yes = "Restart now";
            push(v);
        }
    }
    if (web_->take_account_changed()) start_art_downloads();  // signs in again
    if (web_->take_tgdb_changed()) {  // a new key: start over with it
        tgdb_ = std::make_unique<TheGamesDB>(p_.spark_dir());
        count_details();
        info_lines_game_ = -1;
        dirty_ = true;
    }
    if (web_->take_restored()) reload_after_restore();
    if (int tc = web_->take_theme_cmd()) {
        bool have = theme::load_custom(p_.spark_dir());
        if (tc == 2 && have) settings_.theme = "custom";
        if (settings_.theme == "custom" && !have) settings_.theme = "midnight";
        settings_.save(p_.spark_dir());
        theme::apply(settings_.theme);
        std::fprintf(stderr, "spark: theme maker: %s\n", tc == 3 ? "removed your theme" : tc == 2 ? "using your theme" : "saved your theme");
        dirty_ = true;
        publish_prefs();
    }
    if (web_->take_wallpapers_changed()) {
        load_wallpapers();
        dirty_ = true;
        std::fprintf(stderr, "spark: wallpapers: %d set\n", int(wall_vis_.size()));
    }
    if (web_->take_radio_changed()) {
        radio_->reload();
        dirty_ = true;
        push_live();
    }
    handle_web_radio();
    handle_web_prefs();
    if (web_->take_details_changed()) start_metadata();  // a gamelist.xml was added or removed
    if (web_->take_library_changed()) rescan_wanted_ = true;
    if (rescan_wanted_ && !lib_.scanning()) {
        rescan_wanted_ = false;
        start_scan();  // applied by tick() when no game list is on screen
    }
    if (since(started_) - web_status_at_ < 1.0) return;
    web_status_at_ = since(started_);
    if (web_->running()) {
        push_live();  // last played, play time
        if (!lib_.scanning()) publish_prefs();
    }
    // The page's "Your games" list, made again when the library changes.
    if (web_->running() && !lib_.scanning() &&
        (lib_.games().data() != web_games_data_ || lib_.games().size() != web_games_n_)) {
        web_games_data_ = lib_.games().data();
        web_games_n_ = lib_.games().size();
        std::string prefix = p_.root + "/";
        auto rel = [&](const std::string& path) {
            return path.compare(0, prefix.size(), prefix) == 0 ? path.substr(prefix.size()) : path;
        };
        auto js = [](const std::string& s) {
            std::string o = "\"";
            for (unsigned char c : s) {
                if (c == '"' || c == '\\') o += '\\';
                if (c >= 0x20) o += char(c);
            }
            return o + "\"";
        };
        std::string json = "[";
        std::map<std::string, std::string> art, sys;
        std::map<std::string, std::vector<std::string>> discs;
        for (int i : lib_.all_sorted(true)) {
            const Game& g = lib_.games()[i];
            const System& s = Library::systems()[g.system];
            std::string r = rel(g.path);
            art[r] = rel(art_->file_for(g));
            sys[r] = s.id;
            for (size_t d = 1; d < g.discs.size(); ++d) discs[r].push_back(rel(g.discs[d]));
            if (json.size() > 1) json += ",";
            json += "{\"p\":" + js(r) + ",\"t\":" + js(g.title) + ",\"g\":" + js(g.tags) + ",\"s\":" + js(s.name) +
                    ",\"i\":" + js(s.id) + ",\"h\":" + js(s.short_name) + ",\"k\":\"" + [&] {
                        char c[8];
                        std::snprintf(c, sizeof c, "#%06X", s.color);
                        return std::string(c);
                    }() + "\"}";
        }
        json += "]";
        web_->set_discs(std::move(discs));
        web_->set_games(std::move(json), std::move(art), std::move(sys));
    }
    if (activity_.revision() != web_activity_rev_) {
        web_activity_rev_ = activity_.revision();
        auto js = [](const std::string& s) {
            std::string o = "\"";
            for (unsigned char c : s) {
                if (c == '"' || c == '\\') o += '\\';
                if (c >= 0x20) o += char(c);
            }
            return o + "\"";
        };
        std::string json = "{\"sessions\":[";
        bool first = true;
        for (const Session& s : activity_.sessions()) {
            if (!first) json += ",";
            first = false;
            json += "[" + std::to_string(s.start) + "," + std::to_string(s.seconds) + "," + js(s.system) + "," +
                    js(s.path) + "," + js(s.title) + "]";
        }
        json += "],\"systems\":{";
        first = true;
        for (const System& s : Library::systems()) {
            char col[8];
            std::snprintf(col, sizeof col, "#%06X", s.color);
            if (!first) json += ",";
            first = false;
            json += js(s.id) + ":{\"name\":" + js(s.name) + ",\"color\":\"" + col + "\"}";
        }
        json += "}}";
        web_->set_activity(std::move(json));
    }
    if (web_->running()) {
        std::string ip = local_address();
        web_address_ = ip.empty() ? "" : "http://" + ip + (web_->port() == 80 ? "" : ":" + std::to_string(web_->port()));
    }
    // What the page shows about Spark.
    const ScreenScraper& ss = art_->screenscraper();
    std::string ss_text;
    switch (ss.state()) {
        case ScreenScraper::State::NotSetUp: ss_text = "Not set up."; break;
        case ScreenScraper::State::NoDevKey: ss_text = "This version of Spark canât use ScreenScraper yet."; break;
        case ScreenScraper::State::Checking: ss_text = "Signing in\xE2\x80\xA6"; break;
        case ScreenScraper::State::SignedIn: ss_text = "Signed in as " + ss.user() + (ss.detail().empty() ? "." : " \xC2\xB7 " + ss.detail() + "."); break;
        case ScreenScraper::State::BadLogin: ss_text = "Couldnât sign in. Check your username and password."; break;
        case ScreenScraper::State::Closed: ss_text = "ScreenScraper is closed or busy right now."; break;
        case ScreenScraper::State::Quota: ss_text = "Youâve used todayâs lookups. More tomorrow."; break;
        case ScreenScraper::State::NetError: ss_text = "Can\xE2\x80\x99t reach ScreenScraper."; break;
    }
    auto q = [](const std::string& s) {
        std::string o = "\"";
        for (unsigned char c : s) {
            if (c == '"' || c == '\\') o += '\\';
            if (c >= 0x20) o += char(c);
        }
        return o + "\"";
    };
    std::string user = ss.state() == ScreenScraper::State::NotSetUp ? "" : ss.user();
    std::string tg_text;
    {
        std::string why = tgdb_->problem();
        int left = tgdb_->remaining();
        if (!tgdb_->has_key()) tg_text = "Not set up yet. Add your key below.";
        else {
            tg_text = tgdb_->own_key() ? "Using your own key" : "Using Spark\xE2\x80\x99s shared key";
            if (!settings_.tgdb) tg_text += " \xC2\xB7 switched off in Spark\xE2\x80\x99s Settings";
            else if (!why.empty()) tg_text += " \xC2\xB7 " + why;
            else if (left >= 0) tg_text += " \xC2\xB7 " + group_digits(left) + " lookups left this month";
            tg_text += ".";
        }
    }
    web_->set_status("{\"games\":" + std::to_string(lib_.games().size()) + ",\"screenscraper\":{\"text\":" + q(ss_text) +
                     ",\"user\":" + q(user) + "},\"thegamesdb\":{\"text\":" + q(tg_text) +
                     ",\"own\":" + (tgdb_->own_key() ? "true" : "false") + "}" +
                     (art_ ? ",\"art\":{\"active\":" + std::string(art_->downloading() && settings_.box_art ? "true" : "false") +
                                 ",\"found\":" + std::to_string(art_->downloaded()) +
                                 ",\"progress\":" + q(art_->downloading() ? art_progress_text() : std::string()) + "}"
                           : std::string()) +
                     "}");
}
}  // namespace spark
