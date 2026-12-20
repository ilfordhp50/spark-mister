// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Spark on a real MiSTer, next to an unmodified Main_MiSTer.
//
// How Spark gets on screen (the same approach Zaparoo Core uses with stock
// Main, see docs/research.md):
//   1. Main owns the video output. Its "Linux framebuffer" (/dev/fb0) is only
//      shown while Main's console mode is on. Main turns that on when it sees
//      F9 on a keyboard while the menu core is loaded (MiSTer.ini
//      fb_terminal=1, the default), and switches to tty1.
//   2. Spark creates a virtual keyboard with /dev/uinput and presses F9 on it,
//      retrying until tty1 is active.
//   3. Spark asks Main for a 640x480 32-bit framebuffer ("fb_cmd1 ..." on
//      /dev/MiSTer_cmd, what the vmode tool does), puts tty1 in graphics mode
//      so the text console stays quiet, and draws into /dev/fb0.
//   4. While console mode is on, Main turns the controller into keys on its own
//      virtual keyboard: D-pad = arrows, A = Enter, B = Esc, X = Space,
//      Y = Tab, L/R = Page Up/Down. Spark reads those (and real keyboards)
//      from /dev/input/event*.
//   5. To start a game Spark writes an .mgl file and sends "load_core <file>"
//      on /dev/MiSTer_cmd. Main loads the core and the screen goes to it.
//      Spark sleeps and watches /tmp/CORENAME; when it reads MENU again the
//      player has quit, and Spark takes the screen back (step 2).
//   6. Whenever Spark isn't on screen Main grabs every input device, so a
//      hidden Spark never sees key presses meant for the MiSTer menu.
#include "platform.h"
#include "log.h"

#include <dirent.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <linux/uinput.h>
#include <linux/vt.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdarg>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <set>
#include <thread>

namespace spark {

namespace {

constexpr const char* kCmdFifo = "/dev/MiSTer_cmd";
constexpr const char* kCoreName = "/tmp/CORENAME";
constexpr const char* kActiveVt = "/sys/class/tty/tty0/active";
constexpr const char* kUinputName = "Spark virtual keys";
constexpr const char* kMainKeysName = "MiSTer virtual input";  // Main's keyboard
constexpr int kConsoleVt = 1;  // the VT Main shows on F9
constexpr int kParkVt = 3;     // switched to first, so the move to tty1 proves F9 worked

void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// The log is on the SD card, and people switch the MiSTer off to read it on a
// PC: push each line all the way to the card.
void flush_log() {
    std::fflush(stderr);
    fsync(fileno(stderr));
}

// Start-up steps go to stderr (spark/spark.log on the SD card; log.cpp adds the time), so a
// hang shows where it stopped.
void log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void log(const char* fmt, ...) {
    std::fprintf(stderr, "spark: ");
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
    flush_log();
}

std::string read_line(const char* path) {
    FILE* f = std::fopen(path, "r");
    if (!f) return "";
    char buf[256] = {};
    if (!std::fgets(buf, sizeof(buf), f)) buf[0] = 0;
    std::fclose(f);
    std::string s = buf;
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
}

bool send_main_command(const std::string& cmd) {
    // Non-blocking open fails if Main isn't listening, instead of hanging.
    int fd = open(kCmdFifo, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        std::fprintf(stderr, "spark: can't open %s: %s\n", kCmdFifo, std::strerror(errno));
        return false;
    }
    std::string line = cmd + "\n";
    bool ok = write(fd, line.data(), line.size()) == ssize_t(line.size());
    close(fd);
    std::fprintf(stderr, "spark: -> Main: %s%s\n", cmd.c_str(), ok ? "" : " (write failed)");
    flush_log();
    return ok;
}

int active_vt() {
    std::string s = read_line(kActiveVt);  // "tty1"
    return s.rfind("tty", 0) == 0 ? std::atoi(s.c_str() + 3) : -1;
}

void activate_vt(int n) {
    int fd = open("/dev/tty0", O_RDWR | O_CLOEXEC);
    if (fd < 0) return;
    ioctl(fd, VT_ACTIVATE, n);
    close(fd);
}

void set_vt_mode(int vt, int mode) {
    std::string path = "/dev/tty" + std::to_string(vt);
    int fd = open(path.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return;
    ioctl(fd, KDSETMODE, mode);
    close(fd);
}

Button map_key(int code) {
    switch (code) {
        case KEY_UP: return Button::Up;
        case KEY_DOWN: return Button::Down;
        case KEY_LEFT: return Button::Left;
        case KEY_RIGHT: return Button::Right;
        case KEY_ENTER: case KEY_KPENTER: return Button::A;
        case KEY_ESC: case KEY_BACKSPACE: case KEY_BACK: return Button::B;
        case KEY_SPACE: return Button::X;
        case KEY_TAB: return Button::Y;
        case KEY_PAGEUP: return Button::L;
        case KEY_PAGEDOWN: return Button::R;
        case KEY_S: return Button::Select;  // a keyboard's stand-in for Select
        default: return Button::None;
    }
}

class MisterPlatform : public Platform {
public:
    ~MisterPlatform() override {
        release_screen();
        if (self_fd_ >= 0) close(self_fd_);
        for (auto& kv : inputs_) close(kv.second);
        if (uinput_ >= 0) {
            ioctl(uinput_, UI_DEV_DESTROY);
            close(uinput_);
        }
        if (ren_) SDL_DestroyRenderer(ren_);
        if (surf_) SDL_FreeSurface(surf_);
    }

    bool init(std::string& error) override {
        surf_ = SDL_CreateRGBSurfaceWithFormat(0, kScreenW, kScreenH, 32, SDL_PIXELFORMAT_ARGB8888);
        ren_ = surf_ ? SDL_CreateSoftwareRenderer(surf_) : nullptr;
        if (!ren_) {
            error = std::string("renderer: ") + SDL_GetError();
            return false;
        }
        // Launched from the Scripts menu: Main has already shown the console.
        bool already_shown = std::getenv("SPARK_FB_READY") != nullptr;
        script_session_ = already_shown;
        log("starting (%s)", already_shown ? "from the Scripts menu" : "at boot");

        if (!create_uinput(error)) return false;
        log("virtual keyboard ready");
        if (already_shown) {
            // While a script holds the console, Main ignores the menu button
            // (and F9/F12). Reload the menu core, as a tap on Reboot does:
            // Main restarts, forgets the script, and Spark takes the screen
            // the same way it does at boot. Spark itself keeps running.
            send_main_command("load_core menu.rbf");
            log("asked Main to reload the menu so the menu button works");
            sleep_ms(2000);
            already_shown = false;
            script_session_ = false;
        }
        // Wait for Main to (re)start the menu.
        if (!wait_for_menu(60000)) {
            error = "MiSTer Main isn't running the menu (/tmp/CORENAME says \"" + read_line(kCoreName) + "\")";
            return false;
        }
        bool ok = claim(already_shown, error);
        log(ok ? "on screen" : "couldn't get on screen");
        return ok;
    }

    SDL_Renderer* renderer() override { return ren_; }

    // Main sets the framebuffer back to the output's full size whenever it
    // sets up the video again (the TV waking up, an HDMI reconnect). Spark
    // then draws 640-wide rows into a wider screen: three squashed copies at
    // the top. Check now and then, and ask for 640x480 again when it moved.
    bool check_fb_mode() {
        auto now = std::chrono::steady_clock::now();
        if (now - fb_checked_ < std::chrono::milliseconds(500)) return false;
        fb_checked_ = now;
        fb_var_screeninfo v{};
        fb_fix_screeninfo f{};
        if (fb_fd_ < 0 || ioctl(fb_fd_, FBIOGET_VSCREENINFO, &v) < 0 || ioctl(fb_fd_, FBIOGET_FSCREENINFO, &f) < 0) return false;
        if (v.xres == var_.xres && v.yres == var_.yres && v.bits_per_pixel == var_.bits_per_pixel &&
            f.line_length == fix_.line_length && v.xres == unsigned(kScreenW) && v.yres == unsigned(kScreenH))
            return false;
        log("framebuffer changed to %ux%u (stride %u); asking for %dx%d again", v.xres, v.yres, f.line_length, kScreenW,
            kScreenH);
        send_main_command("fb_cmd1 8888 1 " + std::to_string(kScreenW) + " " + std::to_string(kScreenH));
        for (int i = 0; i < 20; ++i) {
            sleep_ms(50);
            if (map_fb() && var_.xres == unsigned(kScreenW) && var_.yres == unsigned(kScreenH)) break;
        }
        if (fb_) {
            // Clear the whole screen once: the old, wider picture may still show around ours.
            for (size_t y = 0; y < var_.yres; ++y) {
                auto* d = reinterpret_cast<volatile uint32_t*>(fb_ + y * fix_.line_length);
                for (size_t x = 0; x < fix_.line_length / 4; ++x) d[x] = 0xFF000000u;
            }
            log("framebuffer now %ux%u, stride %u", var_.xres, var_.yres, fix_.line_length);
        }
        return true;
    }

    void present() override {
        check_fb_mode();
        copy_frame();
    }

    // Copies Spark's last picture to the screen.
    void copy_frame() {
        if (!fb_) return;
        const auto* src = static_cast<const uint8_t*>(surf_->pixels);
        int w = std::min<int>(kScreenW, int(var_.xres));
        int h = std::min<int>(kScreenH, int(var_.yres));
        int ox = (int(var_.xres) - w) / 2, oy = (int(var_.yres) - h) / 2;
        // Word-sized stores only: some MiSTer kernels need the framebuffer
        // mapped as device memory, where unaligned (memcpy-style) access faults.
        if (var_.bits_per_pixel == 32) {
            bool swap_rb = var_.red.offset == 0;  // memory order R,G,B,A
            // If the driver reports the wrong order, colors come out swapped
            // (amber looks blue): SPARK_SWAP_RB=1 flips it.
            if (std::getenv("SPARK_SWAP_RB")) swap_rb = !swap_rb;
            for (int y = 0; y < h; ++y) {
                const auto* s = reinterpret_cast<const uint32_t*>(src + y * surf_->pitch);
                auto* d = reinterpret_cast<volatile uint32_t*>(fb_ + (oy + y) * fix_.line_length) + ox;
                if (swap_rb)
                    for (int x = 0; x < w; ++x) {
                        uint32_t p = s[x];
                        d[x] = (p & 0xFF00FF00u) | ((p >> 16) & 0xFF) | ((p & 0xFF) << 16);
                    }
                else
                    for (int x = 0; x < w; ++x) d[x] = s[x] | 0xFF000000u;
            }
        } else if (var_.bits_per_pixel == 16) {
            for (int y = 0; y < h; ++y) {
                const auto* s = reinterpret_cast<const uint32_t*>(src + y * surf_->pitch);
                auto* d = reinterpret_cast<volatile uint32_t*>(fb_ + (oy + y) * fix_.line_length + ox * 2);
                for (int x = 0; x + 1 < w; x += 2) {
                    auto to565 = [](uint32_t p) {
                        return ((p >> 8) & 0xF800) | ((p >> 5) & 0x07E0) | ((p >> 3) & 0x001F);
                    };
                    d[x / 2] = to565(s[x]) | (to565(s[x + 1]) << 16);
                }
            }
        }
    }

    std::vector<ButtonEvent> poll() override {
        if (fb_ && check_fb_mode()) copy_frame();  // the screen moved under us: show the picture again
        std::vector<ButtonEvent> out;
        auto now = std::chrono::steady_clock::now();
        if (now >= next_scan_) {
            scan_inputs();
            next_scan_ = now + std::chrono::seconds(1);
        }
        input_event ev[32];
        for (auto it = inputs_.begin(); it != inputs_.end();) {
            ssize_t n = read(it->second, ev, sizeof(ev));
            if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                close(it->second);  // unplugged
                devices_.erase(it->first);
                it = inputs_.erase(it);
                continue;
            }
            const bool from_main = names_[it->first] == kMainKeysName;
            Device& dev = devices_[it->first];
            const bool direct = dev.pad && (capture_ || raw_mode());
            for (ssize_t i = 0; n > 0 && i < n / ssize_t(sizeof(input_event)); ++i) {
                // Controller setup, or a controller with a saved layout: read
                // the pad itself, and ignore Main's keys for it.
                if (direct) {
                    pad_event(dev, ev[i], out);
                    continue;
                }
                if (from_main && (capture_ || raw_mode())) continue;
                // Main doesn't turn the right stick into keys: Spark reads it.
                if (dev.pad && ev[i].type == EV_ABS && right_stick_axis(dev, ev[i].code)) {
                    pad_event(dev, ev[i], out);
                    continue;
                }
                // Nor Select (it's Main's R2 on its own menu): Spark reads it too.
                if (dev.pad && ev[i].type == EV_KEY && ev[i].code == BTN_SELECT) {
                    if (ev[i].value == 1 && g_log_keys) std::fprintf(stderr, "spark: Select from \"%s\"\n", names_[it->first].c_str());
                    if (ev[i].value != 2) out.push_back({Button::Select, ev[i].value != 0, false});
                    continue;
                }
                // L2 / R2 (jump by letter) and Start (search): Main sends nothing for them here.
                if (dev.pad && ev[i].type == EV_KEY &&
                    (ev[i].code == BTN_TL2 || ev[i].code == BTN_TR2 || ev[i].code == BTN_START)) {
                    Button pb = ev[i].code == BTN_TL2 ? Button::L2 : ev[i].code == BTN_TR2 ? Button::R2 : Button::Start;
                    if (ev[i].value != 2) out.push_back({pb, ev[i].value != 0, false});
                    continue;
                }
                if (ev[i].type != EV_KEY) continue;
                double t = double(ev[i].input_event_sec) + ev[i].input_event_usec / 1e6;
                if (ev[i].value == 1) {
                    if (from_main) last_main_press_ = std::max(last_main_press_, t);
                    else if (ev[i].code >= BTN_MISC) raw_presses_.push_back({ev[i].code, t});
                }
                Button b = map_key(ev[i].code);
                // With Detailed log on (or in controller setup), log every press, so a button
                // that does nothing can be traced to the key code Main actually sent.
                if (ev[i].value == 1 && g_log_keys)
                    std::fprintf(stderr, "spark: key %d from \"%s\" -> %s\n", ev[i].code,
                                 names_[it->first].c_str(), b == Button::None ? "ignored" : "used");
                if (b != Button::None) out.push_back({b, ev[i].value != 0, ev[i].value == 2});
            }
            ++it;
        }

        // Main turns the controller into keys while Spark is on screen, but on
        // some setups it sends nothing for B (seen with an 8BitDo receiver:
        // the raw button arrives, no Esc follows). So: a face-button press on
        // a controller that Main doesn't answer with a key within 150 ms is
        // taken as B. Presses Main does answer (A -> Enter, ...) are dropped
        // here, so nothing counts twice.
        repeat_held(out);
        if (!capture_) {
            for (auto& kv : devices_) {
                Device& d = kv.second;
                if (d.combo_since > 0 && mono_now() - d.combo_since >= 3.0) {
                    d.combo_since = -1;  // once per hold
                    pad_reset_ = d.id;
                    std::fprintf(stderr, "spark: Select + Start held on %s (%s): reset its layout\n", d.id.c_str(),
                                 d.name.c_str());
                    flush_log();
                }
            }
        }
        timespec ts{};
        clock_gettime(CLOCK_REALTIME, &ts);
        double now_t = double(ts.tv_sec) + ts.tv_nsec / 1e9;
        if (capture_ || raw_mode()) raw_presses_.clear();
        for (auto p = raw_presses_.begin(); p != raw_presses_.end();) {
            if (last_main_press_ >= p->second - 0.03) {
                p = raw_presses_.erase(p);  // Main handled it
            } else if (now_t - p->second > 0.15) {
                // Pads whose buttons Main doesn't turn into keys (an 8BitDo's B,
                // for one): A/B -> Back (Main always sends A as Enter when
                // it sends anything), X/Y -> X and Y.
                Button fb = Button::None;
                if (p->first == BTN_SOUTH || p->first == BTN_EAST) fb = Button::B;
                else if (p->first == BTN_NORTH) fb = Button::X;
                else if (p->first == BTN_WEST) fb = Button::Y;
                if (fb != Button::None) {
                    if (g_log_keys)
                        std::fprintf(stderr, "spark: key %d had no key from Main -> %s\n", p->first,
                                     fb == Button::B ? "B" : fb == Button::X ? "X" : "Y");
                    out.push_back({fb, true, false});
                }
                p = raw_presses_.erase(p);
            } else {
                ++p;
            }
        }
        return out;
    }

    void set_pad_capture(bool on) override {
        capture_ = on;
        pad_queue_.clear();
        held_.clear();
        for (auto& kv : devices_) kv.second.axis_dir.clear();
        log("controller setup %s", on ? "started" : "ended");
    }

    std::vector<std::string> pad_ids() override {
        std::vector<std::string> out;
        for (const auto& kv : devices_)
            if (kv.second.pad) out.push_back(kv.second.id);
        return out;
    }

    PadSticks pad_sticks(const std::string& pad) override {
        for (const auto& kv : devices_)
            if (kv.second.pad && kv.second.id == pad) return kv.second.stick;
        return {};
    }

    std::string take_pad_reset() override {
        std::string id;
        id.swap(pad_reset_);
        return id;
    }

    static double mono_now() {
        timespec t{};
        clock_gettime(CLOCK_MONOTONIC, &t);
        return double(t.tv_sec) + t.tv_nsec / 1e9;
    }

    std::vector<PadInput> take_pad_inputs() override {
        std::vector<PadInput> out;
        out.swap(pad_queue_);
        return out;
    }

    void set_pad_maps(const PadMaps& maps) override {
        maps_ = maps;
        held_.clear();
        log("controller layouts: %d saved", int(maps_.size()));
    }

    bool launch(const std::string& path, std::string& error) override {
        release_screen();
        // Main restarts when it loads a core, which ends the Scripts session;
        // from here on Spark runs on its own.
        script_session_ = false;
        if (!send_main_command("load_core " + path)) {
            error = "Spark couldn\xE2\x80\x99t reach the MiSTer to start the game. Try again in a moment. If it keeps "
                    "happening, restart the MiSTer.";
            std::fprintf(stderr, "spark: couldn't write to %s\n", kCmdFifo);
            std::string ignored;
            claim(false, ignored);
            return false;
        }
        return true;
    }

    std::string core_name() override { return read_line(kCoreName); }

    HostState host_state() override {
        std::string core = read_line(kCoreName);
        if (core != last_core_) {
            log("running core: \"%s\"", core.c_str());
            last_core_ = core;
        }
        if (core.empty()) return HostState::Unknown;
        return core == "MENU" ? HostState::Menu : HostState::Game;
    }

    bool reclaim_screen(std::string& error) override {
        // Main restarts itself when it goes back to the menu; give it a
        // moment to settle and find our virtual keyboard again.
        sleep_ms(1500);
        return claim(false, error);
    }

    void exit_to_mister_menu() override {
        log("leaving for the MiSTer menu; Spark closes");
        release_screen();
        // Started from the Scripts menu: just end, and Main shows its usual
        // "Press any key to continue". Otherwise F12 hands the screen back to
        // Main and opens its menu.
        if (script_session_) return;
        tap(KEY_F12);
        sleep_ms(300);
    }

    bool load_state(int slot) override {
        if (uinput_ < 0 || slot < 1 || slot > 4) return false;
        log("pressing F%d: load state slot %d", slot, slot);
        tap(KEY_F1 + slot - 1);
        return true;
    }

private:
    bool create_uinput(std::string& error) {
        uinput_ = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
        if (uinput_ < 0) {
            error = std::string("can't open /dev/uinput: ") + std::strerror(errno);
            return false;
        }
        ioctl(uinput_, UI_SET_EVBIT, EV_KEY);
        ioctl(uinput_, UI_SET_EVBIT, EV_SYN);
        ioctl(uinput_, UI_SET_KEYBIT, KEY_F9);
        ioctl(uinput_, UI_SET_KEYBIT, KEY_F12);
        for (int k = KEY_F1; k <= KEY_F4; ++k) ioctl(uinput_, UI_SET_KEYBIT, k);  // load state slots 1-4
        uinput_user_dev dev{};
        std::snprintf(dev.name, sizeof(dev.name), "%s", kUinputName);
        dev.id.bustype = BUS_VIRTUAL;
        dev.id.vendor = 0x5350;  // "SP"
        dev.id.product = 0x4b31;
        dev.id.version = 1;
        if (write(uinput_, &dev, sizeof(dev)) != ssize_t(sizeof(dev)) || ioctl(uinput_, UI_DEV_CREATE) < 0) {
            error = std::string("can't create the virtual keyboard: ") + std::strerror(errno);
            return false;
        }
        sleep_ms(500);  // let udev and Main notice the new device
        return true;
    }

    void emit(int type, int code, int value) {
        input_event ev{};
        ev.type = uint16_t(type);
        ev.code = uint16_t(code);
        ev.value = value;
        if (write(uinput_, &ev, sizeof(ev)) < 0) std::perror("spark: uinput write");
    }

    void tap(int key) {
        emit(EV_KEY, key, 1);
        emit(EV_SYN, SYN_REPORT, 0);
        sleep_ms(60);
        emit(EV_KEY, key, 0);
        emit(EV_SYN, SYN_REPORT, 0);
    }

    bool wait_for_menu(int timeout_ms) {
        log("waiting for the MiSTer menu (/tmp/CORENAME = \"%s\")", read_line(kCoreName).c_str());
        for (int t = 0; t < timeout_ms; t += 250) {
            struct stat st {};
            if (stat(kCmdFifo, &st) == 0 && read_line(kCoreName) == "MENU") return true;
            sleep_ms(250);
        }
        return false;
    }

    // Get Spark on screen: console mode on, 640x480 framebuffer, tty quiet.
    bool claim(bool already_shown, std::string& error) {
        if (!already_shown) {
            if (active_vt() == kConsoleVt) activate_vt(kParkVt);
            sleep_ms(100);
            int wait = 100;
            bool shown = false;
            auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while (std::chrono::steady_clock::now() < deadline) {
                tap(KEY_F9);
                sleep_ms(wait);
                wait = std::min(wait * 3 / 2, 700);
                if (active_vt() == kConsoleVt) {
                    shown = true;
                    break;
                }
            }
            log("pressed F9 until tty%d was active: %s", kConsoleVt, shown ? "yes" : "gave up");
            if (!shown) {
                error = "MiSTer Main didn't switch to the Linux framebuffer. Is fb_terminal=0 in MiSTer.ini?";
                return false;
            }
        }
        vt_ = active_vt() > 0 ? active_vt() : kConsoleVt;
        claimed_at_ = std::chrono::steady_clock::now();
        set_vt_mode(vt_, KD_GRAPHICS);

        // 640x480, 32-bit; Main scales it to the output and centres it.
        send_main_command("fb_cmd1 8888 1 " + std::to_string(kScreenW) + " " + std::to_string(kScreenH));
        for (int i = 0; i < 20; ++i) {
            sleep_ms(50);
            if (map_fb() && var_.xres == unsigned(kScreenW) && var_.yres == unsigned(kScreenH)) break;
        }
        if (!fb_) {
            error = "Couldn't open /dev/fb0.";
            return false;
        }
        std::fprintf(stderr, "spark: framebuffer %ux%u, %u bpp, red at bit %u, stride %u\n", var_.xres, var_.yres,
                     var_.bits_per_pixel, var_.red.offset, fix_.line_length);
        // Drop key presses that queued up while Spark was hidden.
        poll();
        return true;
    }

    bool on_screen() override {
        if (!fb_) return false;
        // Main needs a moment to let go of the inputs after F9.
        if (std::chrono::steady_clock::now() - claimed_at_ < std::chrono::seconds(3)) return true;
        // Main switched the console to another VT (a script runs on tty2).
        int vt = active_vt();
        if (vt > 0 && vt != vt_) {
            log("tty%d is active, not tty%d: Main has the screen", vt, vt_);
            return false;
        }
        // Main grabs every input device whenever it shows its own menu or
        // anything but the Linux framebuffer. Try to grab our own virtual
        // keyboard (nobody else reads it): if Main holds it, Spark is hidden.
        if (self_fd_ >= 0) {
            if (ioctl(self_fd_, EVIOCGRAB, 1) != 0) {
                if (errno == EBUSY) {
                    log("Main grabbed the input devices: its menu is open");
                    return false;
                }
            } else {
                ioctl(self_fd_, EVIOCGRAB, 0);
            }
        }
        return true;
    }

    void hidden() override {
        log("hidden; waiting in the background for a game to start");
        release_screen();
        raw_presses_.clear();
    }

    void release_screen() {
        unmap_fb();
        if (vt_ > 0) set_vt_mode(vt_, KD_TEXT);
        vt_ = -1;
    }

    std::chrono::steady_clock::time_point fb_checked_{};

    bool map_fb() {
        unmap_fb();
        fb_fd_ = open("/dev/fb0", O_RDWR | O_CLOEXEC);
        if (fb_fd_ < 0) return false;
        if (ioctl(fb_fd_, FBIOGET_VSCREENINFO, &var_) < 0 || ioctl(fb_fd_, FBIOGET_FSCREENINFO, &fix_) < 0) {
            unmap_fb();
            return false;
        }
        fb_len_ = size_t(fix_.line_length) * var_.yres;
        void* p = mmap(nullptr, fb_len_, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd_, 0);
        if (p == MAP_FAILED && errno == ENODEV && fix_.smem_start) {
            // Some MiSTer kernels' framebuffer driver can't be mmapped; map
            // the same physical memory through /dev/mem instead.
            mem_fd_ = open("/dev/mem", O_RDWR | O_SYNC | O_CLOEXEC);
            if (mem_fd_ >= 0) {
                long page = sysconf(_SC_PAGESIZE);
                unsigned long base = fix_.smem_start & ~(unsigned long)(page - 1);
                mem_off_ = size_t(fix_.smem_start - base);
                p = mmap(nullptr, fb_len_ + mem_off_, PROT_READ | PROT_WRITE, MAP_SHARED, mem_fd_, off_t(base));
            }
        }
        if (p == MAP_FAILED) {
            std::fprintf(stderr, "spark: mmap /dev/fb0: %s\n", std::strerror(errno));
            unmap_fb();
            return false;
        }
        map_base_ = static_cast<uint8_t*>(p);
        fb_ = map_base_ + mem_off_;
        return true;
    }

    void unmap_fb() {
        if (map_base_) munmap(map_base_, fb_len_ + mem_off_);
        if (fb_fd_ >= 0) close(fb_fd_);
        if (mem_fd_ >= 0) close(mem_fd_);
        map_base_ = fb_ = nullptr;
        fb_fd_ = mem_fd_ = -1;
        mem_off_ = 0;
    }

    struct Device {
        std::string id, name;
        bool pad = false;
        std::map<int, input_absinfo> abs;  // axis -> range, only axes the device has
        std::set<int> stick_axes;          // Z/RZ axes that rest in the middle: a right stick
        bool sticks = false;               // has a right stick
        std::map<int, int> axis_dir;       // axis -> -1/0/1, last reported
        bool select_down = false, start_down = false;
        PadSticks stick;                   // where the sticks are, for the setup drawing
        double combo_since = 0;            // Select + Start both held since (0: not held, -1: used)
    };

    // True when Spark reads controllers itself: some connected controller has
    // a saved layout. Then Main's keys (which can't be told apart by
    // controller) are ignored; controllers without a layout use the usual one.
    bool raw_mode() const {
        if (maps_.empty()) return false;
        for (const auto& kv : devices_)
            if (kv.second.pad && maps_.count(kv.second.id)) return true;
        return false;
    }

    static Button default_button(int code) {
        switch (code) {
            case BTN_SOUTH: return Button::A;
            case BTN_EAST: return Button::B;
            case BTN_NORTH: return Button::X;
            case BTN_WEST: return Button::Y;
            case BTN_TL: return Button::L;
            case BTN_TR: return Button::R;
            case BTN_TL2: return Button::L2;
            case BTN_TR2: return Button::R2;
            case BTN_START: return Button::Start;
            case BTN_SELECT: return Button::Select;
            case BTN_DPAD_UP: return Button::Up;
            case BTN_DPAD_DOWN: return Button::Down;
            case BTN_DPAD_LEFT: return Button::Left;
            case BTN_DPAD_RIGHT: return Button::Right;
            case kPadAxis + ABS_HAT0Y * 2: case kPadAxis + ABS_Y * 2: return Button::Up;
            case kPadAxis + ABS_HAT0Y * 2 + 1: case kPadAxis + ABS_Y * 2 + 1: return Button::Down;
            case kPadAxis + ABS_HAT0X * 2: case kPadAxis + ABS_X * 2: return Button::Left;
            case kPadAxis + ABS_HAT0X * 2 + 1: case kPadAxis + ABS_X * 2 + 1: return Button::Right;
            default: return Button::None;
        }
    }

    // One raw input from a controller: a key, or an axis crossing half way.
    // The right stick: RX/RY on Xbox-style pads, Z/RZ (resting in the
    // middle) on D-input pads.
    static bool right_stick_axis(const Device& dev, int code) {
        return code == ABS_RX || code == ABS_RY || dev.stick_axes.count(code) > 0;
    }
    static bool right_stick_vertical(const Device& dev, int code) {
        return code == ABS_RY || (code == ABS_RZ && dev.stick_axes.count(ABS_RZ));
    }

    // Keep the stick positions and clicks for the setup drawing.
    static void track_stick(Device& dev, const input_event& e) {
        if (e.type == EV_KEY && (e.code == BTN_THUMBL || e.code == BTN_THUMBR) && e.value != 2) {
            (e.code == BTN_THUMBL ? dev.stick.l3 : dev.stick.r3) = e.value != 0;
            return;
        }
        if (e.type != EV_ABS) return;
        float* f = nullptr;
        if (e.code == ABS_X) f = &dev.stick.lx;
        else if (e.code == ABS_Y) f = &dev.stick.ly;
        else if (right_stick_axis(dev, e.code)) f = right_stick_vertical(dev, e.code) ? &dev.stick.ry : &dev.stick.rx;
        auto a = dev.abs.find(e.code);
        if (!f || a == dev.abs.end() || a->second.maximum <= a->second.minimum) return;
        float half = (a->second.maximum - a->second.minimum) / 2.0f;
        float v = (e.value - (a->second.minimum + half)) / half;
        if (std::fabs(v) < 0.15f) v = 0;  // dead zone
        // Steps of a tenth, so tiny jitter doesn't redraw the screen.
        *f = std::max(-1.0f, std::min(1.0f, std::round(v * 10) / 10));
    }

    void pad_event(Device& dev, const input_event& e, std::vector<ButtonEvent>& out) {
        track_stick(dev, e);
        // The emergency reset reads the physical Select and Start, whatever
        // the saved layout says they are.
        if (e.type == EV_KEY && (e.code == BTN_SELECT || e.code == BTN_START) && e.value != 2) {
            (e.code == BTN_SELECT ? dev.select_down : dev.start_down) = e.value != 0;
            if (dev.select_down && dev.start_down) {
                if (dev.combo_since == 0) dev.combo_since = mono_now();
            } else {
                dev.combo_since = 0;
            }
        }
        auto emit = [&](int code, bool down) {
            const bool rstick = code >= kPadAxis && right_stick_axis(dev, (code - kPadAxis) / 2);
            if (capture_) {
                if (rstick) return;  // only drawn, never asked for
                pad_queue_.push_back({dev.id, dev.name, code, down, dev.sticks});
                if (down) std::fprintf(stderr, "spark: setup: %s input %d\n", dev.id.c_str(), code);
                return;
            }
            Button b = Button::None;
            auto m = maps_.find(dev.id);
            if (m != maps_.end()) {
                auto f = m->second.find(code);
                if (f != m->second.end()) {
                    b = f->second;
                } else {
                    // A button the saved layout doesn't have (Select, in a
                    // layout made before setup asked for it): the usual one,
                    // unless the layout gave that job to another button.
                    Button d = default_button(code);
                    bool taken = false;
                    for (const auto& kv : m->second)
                        if (kv.second == d) taken = true;
                    if (!taken) b = d;
                }
            } else {
                b = default_button(code);
            }
            // The right stick, up or down: a page up or down (L1/R1).
            if (b == Button::None && rstick && right_stick_vertical(dev, (code - kPadAxis) / 2))
                b = (code & 1) ? Button::R : Button::L;
            if (b == Button::None) return;
            out.push_back({b, down, false});
            if (down) {
                held_[b] = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
                std::fprintf(stderr, "spark: pad %s input %d -> button %d\n", dev.id.c_str(), code, int(b));
                flush_log();
            } else {
                held_.erase(b);
            }
        };
        if (e.type == EV_KEY && e.value != 2) {
            emit(e.code, e.value != 0);
        } else if (e.type == EV_ABS) {
            int dir = 0;
            auto a = dev.abs.find(e.code);
            if (e.code >= ABS_HAT0X && e.code <= ABS_HAT3Y) {
                dir = e.value < 0 ? -1 : e.value > 0 ? 1 : 0;
            } else if (a != dev.abs.end() && a->second.maximum > a->second.minimum &&
                       (e.code == ABS_Z || e.code == ABS_RZ || e.code == ABS_GAS || e.code == ABS_BRAKE) &&
                       !dev.stick_axes.count(e.code)) {
                // Analog triggers rest at one end: pressed past half way.
                dir = e.value > (a->second.minimum + a->second.maximum) / 2 ? 1 : 0;
            } else if (a != dev.abs.end() && a->second.maximum > a->second.minimum) {
                int mid = (a->second.minimum + a->second.maximum) / 2;
                int half = (a->second.maximum - a->second.minimum) / 4;  // past half way
                dir = e.value < mid - half ? -1 : e.value > mid + half ? 1 : 0;
            } else {
                return;
            }
            int& last = dev.axis_dir[e.code];
            if (dir == last) return;
            if (last != 0) emit(kPadAxis + e.code * 2 + (last > 0), false);
            if (dir != 0) emit(kPadAxis + e.code * 2 + (dir > 0), true);
            last = dir;
        }
    }

    // Held directions and shoulders repeat, like keyboard auto-repeat.
    void repeat_held(std::vector<ButtonEvent>& out) {
        auto now = std::chrono::steady_clock::now();
        for (auto& kv : held_) {
            Button b = kv.first;
            bool repeats = b == Button::Up || b == Button::Down || b == Button::Left || b == Button::Right ||
                           b == Button::L || b == Button::R;
            if (repeats && now >= kv.second) {
                out.push_back({b, true, true});
                kv.second = now + std::chrono::milliseconds(80);
            }
        }
    }

    void scan_inputs() {
        DIR* d = opendir("/dev/input");
        if (!d) return;
        while (dirent* e = readdir(d)) {
            if (std::strncmp(e->d_name, "event", 5) != 0) continue;
            std::string path = std::string("/dev/input/") + e->d_name;
            if (inputs_.count(path) || ignored_.count(path)) continue;
            int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (fd < 0) continue;
            char name[256] = {};
            ioctl(fd, EVIOCGNAME(sizeof(name)), name);
            if (std::strcmp(name, kUinputName) == 0) {  // our own F9/F12 keyboard
                // Kept open only to see whether Main has grabbed it (on_screen()).
                if (self_fd_ < 0) self_fd_ = fd;
                else close(fd);
                ignored_[path] = true;
                continue;
            }
            inputs_[path] = fd;
            names_[path] = name;
            Device dev;
            dev.name = name;
            input_id id{};
            ioctl(fd, EVIOCGID, &id);
            char ids[16];
            std::snprintf(ids, sizeof ids, "%04x:%04x", id.vendor, id.product);
            dev.id = ids;
            unsigned long keys[KEY_MAX / (8 * sizeof(long)) + 1] = {};
            ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
            auto has_key = [&](int k) { return (keys[k / (8 * sizeof(long))] >> (k % (8 * sizeof(long)))) & 1; };
            dev.pad = std::strcmp(name, kMainKeysName) != 0 &&
                      (has_key(BTN_SOUTH) || has_key(BTN_JOYSTICK) || has_key(BTN_TRIGGER));
            // EVIOCGABS answers for any axis, so ask which ones exist first.
            unsigned long absbits[ABS_MAX / (8 * sizeof(long)) + 1] = {};
            ioctl(fd, EVIOCGBIT(EV_ABS, sizeof absbits), absbits);
            auto has_abs = [&](int a) { return (absbits[a / (8 * sizeof(long))] >> (a % (8 * sizeof(long)))) & 1; };
            for (int ax : {ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY, ABS_RZ, ABS_GAS, ABS_BRAKE}) {
                input_absinfo ai{};
                if (has_abs(ax) && ioctl(fd, EVIOCGABS(ax), &ai) == 0) dev.abs[ax] = ai;
            }
            // Xbox-style pads put the right stick on RX/RY and the triggers on
            // Z/RZ, resting at the bottom. DirectInput/Switch-style pads (an
            // 8BitDo in D-input mode) put the right stick on Z/RZ, resting in
            // the middle.
            for (int ax : {ABS_Z, ABS_RZ}) {
                auto a = dev.abs.find(ax);
                if (a == dev.abs.end() || a->second.maximum <= a->second.minimum) continue;
                int range = a->second.maximum - a->second.minimum;
                int mid = (a->second.minimum + a->second.maximum) / 2;
                if (std::abs(a->second.value - mid) < range / 4) dev.stick_axes.insert(ax);
            }
            dev.sticks = dev.abs.count(ABS_RX) || dev.abs.count(ABS_RY) || !dev.stick_axes.empty();
            devices_[path] = dev;
            std::fprintf(stderr, "spark: reading %s \"%s\" (%s%s)\n", path.c_str(), name, ids,
                         dev.pad ? (dev.sticks ? ", controller with sticks" : ", controller") : "");
        }
        closedir(d);
    }

    SDL_Surface* surf_ = nullptr;
    SDL_Renderer* ren_ = nullptr;
    int uinput_ = -1;
    int self_fd_ = -1;  // read side of our own virtual keyboard
    int vt_ = -1;
    std::string last_core_;
    std::chrono::steady_clock::time_point claimed_at_{};
    bool script_session_ = false;
    int fb_fd_ = -1, mem_fd_ = -1;
    uint8_t* map_base_ = nullptr;
    uint8_t* fb_ = nullptr;
    size_t fb_len_ = 0, mem_off_ = 0;
    fb_var_screeninfo var_{};
    fb_fix_screeninfo fix_{};
    std::map<std::string, int> inputs_;
    std::map<std::string, std::string> names_;
    std::vector<std::pair<int, double>> raw_presses_;  // controller button, event time
    double last_main_press_ = 0;
    std::map<std::string, bool> ignored_;
    std::map<std::string, Device> devices_;
    bool capture_ = false;
    std::vector<PadInput> pad_queue_;
    PadMaps maps_;
    std::string pad_reset_;  // controller to reset, for take_pad_reset()
    std::map<Button, std::chrono::steady_clock::time_point> held_;  // for repeat
    std::chrono::steady_clock::time_point next_scan_{};
};

}  // namespace

std::unique_ptr<Platform> make_mister_platform() { return std::make_unique<MisterPlatform>(); }

// Used by "spark --release" after a crash: put the console back and hand the
// screen to Main, so a broken Spark never leaves the player stuck.
void mister_release_screen() {
    set_vt_mode(kConsoleVt, KD_TEXT);
    if (read_line(kCoreName) != "MENU") return;
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return;
    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_KEYBIT, KEY_F12);
    uinput_user_dev dev{};
    std::snprintf(dev.name, sizeof(dev.name), "%s", kUinputName);
    dev.id.bustype = BUS_VIRTUAL;
    if (write(fd, &dev, sizeof(dev)) == ssize_t(sizeof(dev)) && ioctl(fd, UI_DEV_CREATE) == 0) {
        sleep_ms(1000);
        input_event ev[4]{};
        ev[0].type = EV_KEY; ev[0].code = KEY_F12; ev[0].value = 1;
        ev[1].type = EV_SYN;
        ev[2].type = EV_KEY; ev[2].code = KEY_F12; ev[2].value = 0;
        ev[3].type = EV_SYN;
        if (write(fd, ev, sizeof(ev[0]) * 2) > 0) {
            sleep_ms(60);
            if (write(fd, ev + 2, sizeof(ev[0]) * 2) < 0) std::perror("spark: uinput");
        }
        sleep_ms(300);
        ioctl(fd, UI_DEV_DESTROY);
    }
    close(fd);
}

}  // namespace spark
