// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The seam between Spark's UI and the machine it runs on. Three backends:
//   platform_mister.cpp   - the real thing: /dev/fb0, evdev, MiSTer Main
//   platform_desktop.cpp  - an SDL window on a PC, for development
//   platform_headless.cpp - no screen at all; renders to an image (tests, CI)
#pragma once

#include <SDL.h>
#include <memory>
#include <string>
#include <vector>

namespace spark {

constexpr int kScreenW = 640;
constexpr int kScreenH = 480;

// Buttons as Spark sees them. On MiSTer, Main turns the controller into
// keyboard keys while the Linux framebuffer is showing; see platform_mister.cpp.
enum class Button { None, Up, Down, Left, Right, A, B, X, Y, L, R, Start, Quit };

struct ButtonEvent {
    Button button = Button::None;
    bool down = true;     // false = released
    bool repeat = false;  // key auto-repeat while held
};

// What the MiSTer is doing while Spark waits for a game.
enum class HostState {
    Menu,       // the menu core is loaded: Spark can show itself
    Game,       // some other core is running
    Unknown,
};

class Platform {
public:
    virtual ~Platform() = default;

    // Set up the screen and input. On MiSTer this waits for Main and takes
    // over the framebuffer. Returns false with a message on failure.
    virtual bool init(std::string& error) = 0;

    // Spark draws into this renderer every frame (640x480).
    virtual SDL_Renderer* renderer() = 0;
    virtual void present() = 0;

    virtual std::vector<ButtonEvent> poll() = 0;

    // Hand the screen to MiSTer Main and load a core. `launch_path` is an
    // .mgl/.mra/.rbf file Main loads with its load_core command.
    virtual bool launch(const std::string& launch_path, std::string& error) = 0;
    virtual HostState host_state() = 0;
    // Take the screen back after a game, once host_state() is Menu again.
    virtual bool reclaim_screen(std::string& error) = 0;

    // Leave Spark and show the stock MiSTer menu.
    virtual void exit_to_mister_menu() = 0;

    // False once MiSTer Main has taken the screen while Spark thought it had
    // it (the player opened Main's menu with the controller's menu button or
    // F12, or Main started a script). Spark then calls hidden() and waits.
    virtual bool on_screen() { return true; }
    // Give the screen back without asking Main for anything.
    virtual void hidden() {}

    // Paths. root is /media/fat on a MiSTer.
    std::string root = "/media/fat";
    std::string games_dir() const { return root + "/games"; }
    std::string spark_dir() const { return root + "/spark"; }
    // Where Spark writes the .mgl it hands to Main.
    virtual std::string temp_dir() const { return "/tmp/spark"; }
};

std::unique_ptr<Platform> make_mister_platform();
std::unique_ptr<Platform> make_desktop_platform(int scale);
// keys: a script like "down,down,a" fed in one per frame; screenshot: BMP
// written after the script has run.
std::unique_ptr<Platform> make_headless_platform(const std::string& keys,
                                                 const std::string& screenshot);

}  // namespace spark
