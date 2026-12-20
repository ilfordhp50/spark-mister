// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 ilfordhp50
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Development build: Spark in a window on a PC. Keys match what MiSTer Main
// sends while Spark is on screen: arrows, Enter = A, Esc = B, Space = X,
// Tab = Y, Page Up/Down = L/R. Backspace also works as B.
#include "platform.h"

#include <chrono>
#include <cstdio>
#include <fstream>

namespace spark {

namespace {

class DesktopPlatform : public Platform {
public:
    explicit DesktopPlatform(int scale) : scale_(scale) {}
    ~DesktopPlatform() override {
        if (ren_) SDL_DestroyRenderer(ren_);
        if (win_) SDL_DestroyWindow(win_);
        SDL_Quit();
    }

    bool init(std::string& error) override {
        if (SDL_Init(SDL_INIT_VIDEO) != 0) {
            error = SDL_GetError();
            return false;
        }
        win_ = SDL_CreateWindow("Spark", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, kScreenW * scale_,
                                kScreenH * scale_, SDL_WINDOW_RESIZABLE);
        // The software renderer matches what the MiSTer build draws, pixel for pixel.
        ren_ = win_ ? SDL_CreateRenderer(win_, -1, SDL_RENDERER_SOFTWARE) : nullptr;
        if (!ren_) {
            error = SDL_GetError();
            return false;
        }
        SDL_RenderSetLogicalSize(ren_, kScreenW, kScreenH);
        return true;
    }
    SDL_Renderer* renderer() override { return ren_; }
    void present() override { SDL_RenderPresent(ren_); }

    std::vector<ButtonEvent> poll() override {
        std::vector<ButtonEvent> out;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) out.push_back({Button::Quit});
            if (e.type != SDL_KEYDOWN && e.type != SDL_KEYUP) continue;
            Button b = Button::None;
            switch (e.key.keysym.sym) {
                case SDLK_UP: b = Button::Up; break;
                case SDLK_DOWN: b = Button::Down; break;
                case SDLK_LEFT: b = Button::Left; break;
                case SDLK_RIGHT: b = Button::Right; break;
                case SDLK_RETURN: case SDLK_KP_ENTER: b = Button::A; break;
                case SDLK_ESCAPE: case SDLK_BACKSPACE: b = Button::B; break;
                case SDLK_SPACE: b = Button::X; break;
                case SDLK_TAB: b = Button::Y; break;
                case SDLK_PAGEUP: b = Button::L; break;
                case SDLK_PAGEDOWN: b = Button::R; break;
                case SDLK_s: b = Button::Select; break;
                default: break;
            }
            if (b != Button::None) out.push_back({b, e.type == SDL_KEYDOWN, e.key.repeat != 0});
        }
        return out;
    }

    bool launch(const std::string& path, std::string&) override {
        std::printf("launch: load_core %s\n", path.c_str());
        std::ifstream f(path);
        if (f && path.size() > 4 && path.compare(path.size() - 4, 4, ".mgl") == 0)
            std::printf("%s", std::string(std::istreambuf_iterator<char>(f), {}).c_str());
        SDL_SetWindowTitle(win_, "Spark - (pretend a game is running for 3 seconds)");
        launched_ = std::chrono::steady_clock::now();
        return true;
    }
    HostState host_state() override {
        SDL_PumpEvents();
        auto t = std::chrono::steady_clock::now() - launched_;
        return t < std::chrono::seconds(3) ? HostState::Game : HostState::Menu;
    }
    bool reclaim_screen(std::string&) override {
        SDL_SetWindowTitle(win_, "Spark");
        return true;
    }
    void exit_to_mister_menu() override { std::printf("exit to MiSTer menu\n"); }
    bool load_state(int slot) override {
        std::printf("load state: slot %d\n", slot);
        return true;
    }
    std::string temp_dir() const override { return root + "/tmp"; }

private:
    int scale_;
    SDL_Window* win_ = nullptr;
    SDL_Renderer* ren_ = nullptr;
    std::chrono::steady_clock::time_point launched_;
};

}  // namespace

std::unique_ptr<Platform> make_desktop_platform(int scale) { return std::make_unique<DesktopPlatform>(scale); }

}  // namespace spark
