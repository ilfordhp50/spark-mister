// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Small drawing helpers on top of SDL's renderer: rounded panels, cached
// text, the Spark mark. Everything is drawn at 640x480.
#pragma once

#include <SDL.h>
#include <SDL_ttf.h>

#include <list>
#include <string>
#include <vector>
#include <unordered_map>

namespace spark {

struct Color {
    uint8_t r, g, b, a = 255;
    static constexpr Color hex(unsigned rgb, uint8_t a = 255) {
        return {uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb), a};
    }
    Color with_alpha(uint8_t na) const { return {r, g, b, na}; }
};

// The colours of the current theme (Settings > Theme). Midnight Amber, from
// the mockups, until apply() picks another.
namespace theme {
inline Color bg = Color::hex(0x0D0E1A);
inline Color panel = Color::hex(0x161829);
inline Color panel_hi = Color::hex(0x1D1F36);
inline Color line = Color::hex(0x2A2D48);
inline Color accent = Color::hex(0xFFB547);
inline Color on_accent = Color::hex(0x0D0E1A);  // text drawn on the accent colour
inline Color text = Color::hex(0xF2F3FA);
inline Color text_dim = Color::hex(0x9A9DBD);
inline Color text_faint = Color::hex(0x5D6085);
inline Color danger = Color::hex(0xFF6B6B);

// Decorations a theme draws over Spark (the Christmas themes).
enum Decor { kDecorSnow = 1, kDecorLights = 2, kDecorIcons = 4 };
inline int decor = 0;

struct Info {
    const char* id;    // kept in settings.ini
    const char* name;  // shown in Settings
};
const std::vector<Info>& all();
// Switches to the theme with this id; unknown ids get Midnight Amber.
void apply(const std::string& id);
// The player's own theme (id "custom"), made on the upload page and kept in
// spark/theme.ini: a name and four colours, the rest worked out from them.
// Reads it again; returns true if there is one (then all() lists it last).
bool load_custom(const std::string& spark_dir);
// A built-in theme's four main colours (bg, panel, accent, text), for the
// upload page to start from.
struct Base {
    const char* id;
    const char* name;
    unsigned bg, panel, accent, text;
};
std::vector<Base> bases();
}  // namespace theme

enum class Font { Body, Semi, Heavy, Pixel };
enum class Align { Left, Center, Right };

class Gfx {
public:
    explicit Gfx(SDL_Renderer* r);
    ~Gfx();
    bool load_fonts(std::string& error);

    // Settings > Appearance > Text size: Large makes the small text bigger.
    void set_large_text(bool on) { large_text_ = on; }
    bool large_text() const { return large_text_; }
    SDL_Renderer* renderer() const { return r_; }
    // Text that wraps at spaces onto at most max_lines lines (the last one
    // ends in "…" if it still doesn't fit). Returns the number of lines drawn.
    int text_lines(const std::string& str, Font f, int size, int x, int y, Color c, int max_w, int max_lines = 2,
                   int line_h = 0);

    void clear(Color c);
    void rect(int x, int y, int w, int h, Color c);
    void round_rect(int x, int y, int w, int h, int radius, Color c);
    // A rounded outline `thickness` pixels wide, drawn inside the box.
    void round_frame(int x, int y, int w, int h, int radius, int thickness, Color c);

    // Draws text; returns its width. max_w > 0 cuts it with an ellipsis.
    int text(const std::string& s, Font f, int size, int x, int y, Color c,
             Align align = Align::Left, int max_w = 0);
    int text_width(const std::string& s, Font f, int size);
    std::string ellipsize(const std::string& s, Font f, int size, int max_w);
    // Text turned to read upwards from (x, bottom); max_len cuts it.
    int text_up(const std::string& s, Font f, int size, int x, int bottom, Color c, int max_len = 0);
    // A soft round glow of colour c (its alpha = strength), rx by ry.
    void glow(int cx, int cy, int rx, int ry, Color c);
    int line_height(Font f, int size);

    // A filled outline (closed polygon, any shape) with a border, drawn at
    // twice the size and shrunk so the edges are smooth. The caller owns
    // the texture; it is w x h.
    SDL_Texture* shape(const std::vector<SDL_FPoint>& pts, int w, int h, Color fill, Color border, float border_w);
    // Several outlines merged into one silhouette: borders where they meet
    // are hidden, so only the outside edge is drawn.
    SDL_Texture* shapes(const std::vector<std::vector<SDL_FPoint>>& polys, int w, int h, Color fill, Color border,
                        float border_w);

    // Christmas decorations. Each is the same shape every frame for the
    // same box, so nothing flickers.
    void snow_cap(int x, int y, int w, int h);       // snow piled on a box's top edge
    void icicles(int x, int y, int w, int max_len);  // icicles hanging from y
    void lights(int w);                              // a string of coloured lights along the top
    void snow_lumps(int x, int y, int w);            // a little snow on an icon

    // The four-point spark, centred on (cx, cy).
    void spark_icon(int cx, int cy, int size, Color c);
    // An arc spinner; t in seconds.
    void spinner(int cx, int cy, int radius, double t, Color c);
    // A round controller-button badge with a letter, then a label. Returns width.
    int button_hint(int x, int y, const char* button, const std::string& label);

    // Drop cached text textures (call when the frame is done if too many).
    void trim_cache();

private:
    bool large_text_ = false;
    bool in_decor_ = false;
    TTF_Font* font(Font f, int size);
    SDL_Texture* corner(int radius);

    SDL_Renderer* r_;
    std::unordered_map<int, TTF_Font*> fonts_;    // key: font * 1000 + size
    std::unordered_map<int, SDL_Texture*> corners_;
    struct Cached {
        SDL_Texture* tex;
        int w, h;
        std::list<std::string>::iterator lru;
    };
    Cached* cached(const std::string& s, Font f, int size);
    SDL_Texture* glow_ = nullptr;
    std::unordered_map<std::string, Cached> text_cache_;
    std::list<std::string> lru_;
};

}  // namespace spark
