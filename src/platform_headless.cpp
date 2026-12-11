// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// No screen, no keyboard: Spark draws into memory, a script presses the
// buttons, and "shot:file.bmp" saves what's on screen. Used to check the UI
// in CI and to make screenshots without a MiSTer.
#include "platform.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace spark {

namespace {

class HeadlessPlatform : public Platform {
public:
    HeadlessPlatform(const std::string& keys, const std::string& screenshot) : final_shot_(screenshot) {
        std::stringstream ss(keys);
        std::string tok;
        while (std::getline(ss, tok, ','))
            if (!tok.empty()) script_.push_back(tok);
    }
    ~HeadlessPlatform() override {
        if (ren_) SDL_DestroyRenderer(ren_);
        if (surf_) SDL_FreeSurface(surf_);
    }

    bool init(std::string& error) override {
        surf_ = SDL_CreateRGBSurfaceWithFormat(0, kScreenW, kScreenH, 32, SDL_PIXELFORMAT_ARGB8888);
        ren_ = surf_ ? SDL_CreateSoftwareRenderer(surf_) : nullptr;
        if (!ren_) error = SDL_GetError();
        return ren_ != nullptr;
    }
    SDL_Renderer* renderer() override { return ren_; }
    void present() override {}

    std::vector<ButtonEvent> poll() override {
        std::vector<ButtonEvent> out;
        if (++frame_ % 6 != 0) return out;  // one step every few frames
        if (wait_ > 0) {
            --wait_;
            return out;
        }
        if (step_ >= script_.size()) {
            if (!final_shot_.empty()) save(final_shot_);
            out.push_back({Button::Quit});
            return out;
        }
        const std::string& t = script_[step_++];
        static const std::pair<const char*, Button> names[] = {
            {"up", Button::Up}, {"down", Button::Down}, {"left", Button::Left}, {"right", Button::Right},
            {"a", Button::A},   {"b", Button::B},       {"x", Button::X},       {"y", Button::Y},
            {"l", Button::L},   {"r", Button::R},       {"start", Button::Start}};
        if (t.rfind("shot:", 0) == 0) save(t.substr(5));
        else if (t == "wait") wait_ = 10;  // about a second
        else
            for (const auto& n : names)
                if (t == n.first) out.push_back({n.second, true, false});
        return out;
    }

    bool launch(const std::string& path, std::string&) override {
        std::printf("launch: load_core %s\n", path.c_str());
        std::ifstream f(path);
        if (f && path.size() > 4 && path.compare(path.size() - 4, 4, ".mgl") == 0)
            std::printf("%s", std::string(std::istreambuf_iterator<char>(f), {}).c_str());
        launched_ = std::chrono::steady_clock::now();
        return true;
    }
    HostState host_state() override {
        // Pretend the game runs for a second, then the player quits to the menu.
        auto t = std::chrono::steady_clock::now() - launched_;
        return t < std::chrono::seconds(1) ? HostState::Game : HostState::Menu;
    }
    bool reclaim_screen(std::string&) override { return true; }
    void exit_to_mister_menu() override { std::printf("exit to MiSTer menu\n"); }
    std::string temp_dir() const override { return root + "/tmp"; }

private:
    void save(const std::string& file) {
        if (SDL_SaveBMP(surf_, file.c_str()) == 0) std::printf("saved %s\n", file.c_str());
        else std::fprintf(stderr, "couldn't save %s: %s\n", file.c_str(), SDL_GetError());
    }

    SDL_Surface* surf_ = nullptr;
    SDL_Renderer* ren_ = nullptr;
    std::vector<std::string> script_;
    std::string final_shot_;
    size_t step_ = 0;
    int frame_ = 0;
    int wait_ = 0;
    std::chrono::steady_clock::time_point launched_;
};

}  // namespace

std::unique_ptr<Platform> make_headless_platform(const std::string& keys, const std::string& screenshot) {
    return std::make_unique<HeadlessPlatform>(keys, screenshot);
}

}  // namespace spark
