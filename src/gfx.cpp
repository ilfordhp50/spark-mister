// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "gfx.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>

extern const uint8_t font_Inter_Regular_ttf[];
extern const size_t font_Inter_Regular_ttf_size;
extern const uint8_t font_Inter_SemiBold_ttf[];
extern const size_t font_Inter_SemiBold_ttf_size;
extern const uint8_t font_Inter_ExtraBold_ttf[];
extern const size_t font_Inter_ExtraBold_ttf_size;
extern const uint8_t font_Silkscreen_Regular_ttf[];
extern const size_t font_Silkscreen_Regular_ttf_size;

namespace spark {

namespace {
constexpr size_t kTextCacheMax = 400;
}

Gfx::Gfx(SDL_Renderer* r) : r_(r) { SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_BLEND); }

Gfx::~Gfx() {
    for (auto& kv : text_cache_) SDL_DestroyTexture(kv.second.tex);
    for (auto& kv : corners_) SDL_DestroyTexture(kv.second);
    if (glow_) SDL_DestroyTexture(glow_);
    for (auto& kv : fonts_) TTF_CloseFont(kv.second);
}

bool Gfx::load_fonts(std::string& error) {
    if (!TTF_WasInit() && TTF_Init() != 0) {
        error = std::string("Font engine failed: ") + TTF_GetError();
        return false;
    }
    if (!font(Font::Body, 18) || !font(Font::Pixel, 24)) {
        error = std::string("Couldn't load fonts: ") + TTF_GetError();
        return false;
    }
    return true;
}

TTF_Font* Gfx::font(Font f, int size) {
    // Large text: the small sizes (hints, lists, details) grow; titles stay.
    if (large_text_ && f != Font::Pixel && size <= 18) size += 2;
    int key = int(f) * 1000 + size;
    auto it = fonts_.find(key);
    if (it != fonts_.end()) return it->second;
    const uint8_t* data = nullptr;
    size_t len = 0;
    switch (f) {
        case Font::Body: data = font_Inter_Regular_ttf; len = font_Inter_Regular_ttf_size; break;
        case Font::Semi: data = font_Inter_SemiBold_ttf; len = font_Inter_SemiBold_ttf_size; break;
        case Font::Heavy: data = font_Inter_ExtraBold_ttf; len = font_Inter_ExtraBold_ttf_size; break;
        case Font::Pixel: data = font_Silkscreen_Regular_ttf; len = font_Silkscreen_Regular_ttf_size; break;
    }
    SDL_RWops* rw = SDL_RWFromConstMem(data, int(len));
    TTF_Font* font = rw ? TTF_OpenFontRW(rw, 1, size) : nullptr;
    if (font) TTF_SetFontHinting(font, TTF_HINTING_LIGHT);
    fonts_[key] = font;
    return font;
}

void Gfx::clear(Color c) {
    SDL_SetRenderDrawColor(r_, c.r, c.g, c.b, 255);
    SDL_RenderClear(r_);
}

void Gfx::rect(int x, int y, int w, int h, Color c) {
    if (w <= 0 || h <= 0) return;
    SDL_SetRenderDrawColor(r_, c.r, c.g, c.b, c.a);
    SDL_Rect rc{x, y, w, h};
    SDL_RenderFillRect(r_, &rc);
}

// A white, anti-aliased quarter disc (or quarter ring when thickness > 0) for
// the top-left corner; the other corners are drawn flipped.
SDL_Texture* Gfx::corner(int radius) {
    auto it = corners_.find(radius);
    if (it != corners_.end()) return it->second;
    int rad = radius % 1000, thick = radius / 1000;
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, rad, rad, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!s) return nullptr;
    auto* px = static_cast<uint32_t*>(s->pixels);
    const int ss = 4;  // 4x4 supersampling
    for (int y = 0; y < rad; ++y) {
        for (int x = 0; x < rad; ++x) {
            int hits = 0;
            for (int sy = 0; sy < ss; ++sy)
                for (int sx = 0; sx < ss; ++sx) {
                    double dx = rad - (x + (sx + 0.5) / ss);
                    double dy = rad - (y + (sy + 0.5) / ss);
                    double d = std::sqrt(dx * dx + dy * dy);
                    bool in = d <= rad && (thick == 0 || d >= rad - thick);
                    hits += in;
                }
            uint32_t a = uint32_t(hits * 255 / (ss * ss));
            px[y * (s->pitch / 4) + x] = (a << 24) | 0xFFFFFF;
        }
    }
    SDL_Texture* t = SDL_CreateTextureFromSurface(r_, s);
    SDL_FreeSurface(s);
    if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    corners_[radius] = t;
    return t;
}

static void draw_corners(SDL_Renderer* r, SDL_Texture* t, int x, int y, int w, int h, int rad, Color c) {
    if (!t) return;
    SDL_SetTextureColorMod(t, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(t, c.a);
    SDL_Rect tl{x, y, rad, rad}, tr{x + w - rad, y, rad, rad};
    SDL_Rect bl{x, y + h - rad, rad, rad}, br{x + w - rad, y + h - rad, rad, rad};
    SDL_RenderCopyEx(r, t, nullptr, &tl, 0, nullptr, SDL_FLIP_NONE);
    SDL_RenderCopyEx(r, t, nullptr, &tr, 0, nullptr, SDL_FLIP_HORIZONTAL);
    SDL_RenderCopyEx(r, t, nullptr, &bl, 0, nullptr, SDL_FLIP_VERTICAL);
    SDL_RenderCopyEx(r, t, nullptr, &br, 0, nullptr, SDL_RendererFlip(SDL_FLIP_HORIZONTAL | SDL_FLIP_VERTICAL));
}

void Gfx::round_rect(int x, int y, int w, int h, int radius, Color c) {
    int rad = std::min(radius, std::min(w, h) / 2);
    if (rad <= 0) return rect(x, y, w, h, c);
    rect(x + rad, y, w - 2 * rad, h, c);
    rect(x, y + rad, rad, h - 2 * rad, c);
    rect(x + w - rad, y + rad, rad, h - 2 * rad, c);
    draw_corners(r_, corner(rad), x, y, w, h, rad, c);
    if (theme::decor && !in_decor_ && w >= 60 && h >= 26) {
        bool panel = (c.r == theme::panel.r && c.g == theme::panel.g && c.b == theme::panel.b) ||
                     (c.r == theme::panel_hi.r && c.g == theme::panel_hi.g && c.b == theme::panel_hi.b);
        if (panel && c.a == 255) {
            if (theme::decor & theme::kDecorSnow) snow_cap(x, y, w, h);
            if ((theme::decor & theme::kDecorLights) && h >= 120) icicles(x + 10, y + h, w - 20, 14);
        }
    }
}

namespace {
// A small fixed random sequence, seeded by the box, so decorations keep
// their shape from frame to frame.
struct Rnd {
    uint32_t s;
    double next(double lo, double hi) {
        s = s * 1664525u + 1013904223u;
        return lo + (hi - lo) * ((s >> 8) & 0xFFFF) / 65535.0;
    }
};
const Color kSnow = Color::hex(0xF6FAFF);
const Color kSnowShade = Color::hex(0xC4D6E4);
const Color kIce = Color::hex(0xDCEEFA);
}  // namespace

void Gfx::snow_cap(int x, int y, int w, int h) {
    in_decor_ = true;
    bool tall = h >= 50;
    double rmin = tall ? 5 : 2.5, rmax = tall ? 9 : 4.5;
    int band = tall ? 8 : 5;
    for (int pass = 0; pass < 2; ++pass) {
        Color c = pass == 0 ? kSnowShade : kSnow;
        int dy = pass == 0 ? 2 : 0;
        Rnd r{uint32_t(x * 131 + w * 17 + h * 7)};
        round_rect(x, y - band / 2 + dy - (tall ? 0 : 1), w, band, band / 2, c);
        for (double xi = x + 7; xi < x + w - 7; xi += r.next(9, 15)) {
            double rr = r.next(rmin, rmax);
            int lw = int(rr * 2.6), lh = int(rr * 1.55);
            int lx = std::max(x, std::min(x + w - lw, int(xi - lw / 2)));
            round_rect(lx, int(y - rr) + dy, lw, lh, lh / 2, c);
        }
    }
    if (tall) {
        Rnd r{uint32_t(x * 7 + w * 131 + 1)};
        int n = std::max(2, w / 45);
        for (int i = 0; i < n; ++i) {
            int dx = int(r.next(x + 14, x + w - 14)), ln = int(r.next(5, 12)), ww = int(r.next(4, 6.5));
            round_rect(dx - ww / 2, y, ww, 3 + ln, ww / 2, kSnow);
        }
    }
    in_decor_ = false;
}

void Gfx::icicles(int x, int y, int w, int max_len) {
    in_decor_ = true;
    Rnd r{uint32_t(x * 31 + y * 7 + w)};
    static const int kLen[] = {5, 7, 9, 12, 16};
    for (double xi = x; xi < x + w - 3; xi += r.next(5, 11)) {
        int ln = std::min(max_len, kLen[int(r.next(0, 4.99))]);
        int ww = int(r.next(3, 5.5));
        int a = (ln + 1) / 2, b = (ln - a + 1) / 2, c = ln - a - b;
        rect(int(xi), y, ww, a, kIce);
        rect(int(xi) + ww / 4, y + a, std::max(1, ww - ww / 2), b, kIce);
        if (c > 0) rect(int(xi) + ww / 2, y + a + b, 1, c, kIce);
        rect(int(xi) + 1, y, 1, a, kSnow);
    }
    in_decor_ = false;
}

void Gfx::lights(int w) {
    in_decor_ = true;
    static const unsigned kCols[] = {0xFF4646, 0xFFD246, 0x50C878, 0x5AA0FF, 0xFF8C28};
    auto wire_y = [](int x) { return 6 + int(10 * std::fabs(std::sin(M_PI * x / 160.0))); };
    for (int x = 0; x < w; x += 2) rect(x, wire_y(x), 2, 2, Color::hex(0x1E3228));
    for (int n = 0, x = 20; x < w; x += 40, ++n) {
        int y = wire_y(x);
        Color c = Color::hex(kCols[n % 5]);
        glow(x, y + 8, 14, 14, c.with_alpha(110));
        rect(x - 2, y - 1, 4, 4, Color::hex(0x3C463C));
        round_rect(x - 4, y + 2, 8, 11, 4, c);
        round_rect(x - 2, y + 4, 2, 3, 1, Color::hex(0xFFFFFF));
    }
    in_decor_ = false;
}

void Gfx::snow_lumps(int x, int y, int w) {
    in_decor_ = true;
    Rnd r{uint32_t(x * 13 + y * 3 + w)};
    for (int xi = x; xi < x + w; xi += 6) {
        double rr = r.next(2.5, 4);
        int lw = int(rr * 2), lh = int(rr * 1.6);
        round_rect(xi - lw / 2, int(y - rr), lw, lh, lh / 2, kSnow);
    }
    in_decor_ = false;
}

SDL_Texture* Gfx::shape(const std::vector<SDL_FPoint>& pts, int w, int h, Color fill, Color border,
                        float border_w) {
    return shapes({pts}, w, h, fill, border, border_w);
}

SDL_Texture* Gfx::shapes(const std::vector<std::vector<SDL_FPoint>>& polys, int w, int h, Color fill, Color border,
                         float border_w) {
    const int k = 2;  // drawn at 2x, shrunk when copied
    SDL_Texture* big = SDL_CreateTexture(r_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w * k, h * k);
    if (!big) return nullptr;
    SDL_Texture* old = SDL_GetRenderTarget(r_);
    SDL_SetRenderTarget(r_, big);
    SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(r_, 0, 0, 0, 0);
    SDL_RenderClear(r_);
    // Borders of every outline first, then every fill on top, so only the
    // outside edge of the merged silhouette stays visible.
    if (border_w > 0) {
        SDL_Color bc{border.r, border.g, border.b, border.a};
        float hw = border_w * k / 2;
        std::vector<SDL_Vertex> v;
        for (const auto& pts : polys) {
            size_t n = pts.size();
            for (size_t i = 0; i < n; ++i) {
                SDL_FPoint a{pts[i].x * k, pts[i].y * k}, b{pts[(i + 1) % n].x * k, pts[(i + 1) % n].y * k};
                float dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
                if (len < 0.001f) continue;
                float nx = -dy / len * hw, ny = dx / len * hw;
                float ex = dx / len * hw * 0.5f, ey = dy / len * hw * 0.5f;  // no gaps at joins
                SDL_FPoint p0{a.x + nx - ex, a.y + ny - ey}, p1{b.x + nx + ex, b.y + ny + ey},
                    p2{b.x - nx + ex, b.y - ny + ey}, p3{a.x - nx - ex, a.y - ny - ey};
                for (SDL_FPoint p : {p0, p1, p2, p0, p2, p3}) v.push_back({p, bc, {0, 0}});
            }
        }
        SDL_RenderGeometry(r_, nullptr, v.data(), int(v.size()), nullptr, 0);
    }
    // Fills: one span per row between crossings (even-odd), per outline.
    SDL_SetRenderDrawColor(r_, fill.r, fill.g, fill.b, fill.a);
    std::vector<float> xs;
    for (const auto& pts : polys) {
        size_t n = pts.size();
        for (int y = 0; y < h * k; ++y) {
            float fy = (y + 0.5f) / k;
            xs.clear();
            for (size_t i = 0; i < n; ++i) {
                SDL_FPoint a = pts[i], b = pts[(i + 1) % n];
                if ((a.y <= fy) != (b.y <= fy)) xs.push_back(a.x + (fy - a.y) / (b.y - a.y) * (b.x - a.x));
            }
            std::sort(xs.begin(), xs.end());
            for (size_t i = 0; i + 1 < xs.size(); i += 2) {
                // (the fill covers the inner half of the border: the outer half shows)
                int x0 = int(xs[i] * k + 0.5f), x1 = int(xs[i + 1] * k + 0.5f) - 1;
                if (x1 >= x0) SDL_RenderDrawLine(r_, x0, y, x1, y);
            }
        }
    }
    SDL_SetRenderTarget(r_, old);
    SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_BLEND);

    // Shrink 2:1 by averaging, into a plain texture.
    std::vector<uint32_t> src(size_t(w) * k * h * k), dst(size_t(w) * h);
    SDL_SetRenderTarget(r_, big);
    SDL_RenderReadPixels(r_, nullptr, SDL_PIXELFORMAT_ARGB8888, src.data(), w * k * 4);
    SDL_SetRenderTarget(r_, old);
    SDL_DestroyTexture(big);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            unsigned a = 0, r = 0, g = 0, b = 0;
            for (int yy = 0; yy < k; ++yy)
                for (int xx = 0; xx < k; ++xx) {
                    uint32_t p = src[size_t(y * k + yy) * w * k + x * k + xx];
                    unsigned pa = p >> 24;
                    a += pa;
                    r += ((p >> 16) & 255) * pa;
                    g += ((p >> 8) & 255) * pa;
                    b += (p & 255) * pa;
                }
            if (a == 0) continue;
            dst[size_t(y) * w + x] = (a / (k * k)) << 24 | (r / a) << 16 | (g / a) << 8 | (b / a);
        }
    SDL_Texture* t = SDL_CreateTexture(r_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (t) {
        SDL_UpdateTexture(t, nullptr, dst.data(), w * 4);
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    }
    return t;
}

void Gfx::round_frame(int x, int y, int w, int h, int radius, int t, Color c) {
    int rad = std::min(radius, std::min(w, h) / 2);
    if (rad < t) rad = t;
    rect(x + rad, y, w - 2 * rad, t, c);
    rect(x + rad, y + h - t, w - 2 * rad, t, c);
    rect(x, y + rad, t, h - 2 * rad, c);
    rect(x + w - t, y + rad, t, h - 2 * rad, c);
    draw_corners(r_, corner(t * 1000 + rad), x, y, w, h, rad, c);
}

std::string Gfx::ellipsize(const std::string& s, Font f, int size, int max_w) {
    if (max_w <= 0 || text_width(s, f, size) <= max_w) return s;
    std::string cut = s;
    while (!cut.empty()) {
        // Drop one UTF-8 character at a time.
        do cut.pop_back();
        while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80);
        if (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0xC0) cut.pop_back();
        while (!cut.empty() && cut.back() == ' ') cut.pop_back();
        std::string t = cut + "\xE2\x80\xA6";  // ellipsis
        if (text_width(t, f, size) <= max_w) return t;
    }
    return "\xE2\x80\xA6";
}

int Gfx::text_width(const std::string& s, Font f, int size) {
    TTF_Font* fn = font(f, size);
    int w = 0, h = 0;
    if (fn && !s.empty()) TTF_SizeUTF8(fn, s.c_str(), &w, &h);
    return w;
}

int Gfx::line_height(Font f, int size) {
    TTF_Font* fn = font(f, size);
    return fn ? TTF_FontHeight(fn) : size;
}

Gfx::Cached* Gfx::cached(const std::string& s, Font f, int size) {
    std::string key = std::to_string(int(f) * 1000 + size) + (large_text_ ? "L|" : "|") + s;
    auto it = text_cache_.find(key);
    if (it == text_cache_.end()) {
        TTF_Font* fn = font(f, size);
        if (!fn) return nullptr;
        SDL_Surface* surf = TTF_RenderUTF8_Blended(fn, s.c_str(), SDL_Color{255, 255, 255, 255});
        if (!surf) return nullptr;
        SDL_Texture* t = SDL_CreateTextureFromSurface(r_, surf);
        int w = surf->w, h = surf->h;
        SDL_FreeSurface(surf);
        if (!t) return nullptr;
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        lru_.push_front(key);
        it = text_cache_.emplace(key, Cached{t, w, h, lru_.begin()}).first;
    } else {
        lru_.splice(lru_.begin(), lru_, it->second.lru);
    }
    return &it->second;
}

int Gfx::text_up(const std::string& str, Font f, int size, int x, int bottom, Color c, int max_len) {
    if (str.empty()) return 0;
    Cached* ct = cached(ellipsize(str, f, size, max_len), f, size);
    if (!ct) return 0;
    SDL_SetTextureColorMod(ct->tex, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(ct->tex, c.a);
    // Turned a quarter left about its centre: it then reads bottom to top
    // with its left edge at x and its start at `bottom`.
    SDL_Rect dst{x + ct->h / 2 - ct->w / 2, bottom - ct->w / 2 - ct->h / 2, ct->w, ct->h};
    SDL_RenderCopyEx(r_, ct->tex, nullptr, &dst, -90.0, nullptr, SDL_FLIP_NONE);
    return ct->w;
}

void Gfx::glow(int cx, int cy, int rx, int ry, Color c) {
    if (!glow_) {  // a round soft spot, white, fading out; tinted when drawn
        const int N = 64;
        glow_ = SDL_CreateTexture(r_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, N, N);
        if (!glow_) return;
        std::vector<uint32_t> px(N * N);
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                double dx = (x + 0.5) / N * 2 - 1, dy = (y + 0.5) / N * 2 - 1;
                double d = std::min(1.0, std::sqrt(dx * dx + dy * dy));
                double a = (1 - d) * (1 - d);
                px[y * N + x] = (uint32_t(std::lround(255 * a)) << 24) | 0xFFFFFF;
            }
        SDL_UpdateTexture(glow_, nullptr, px.data(), N * 4);
        SDL_SetTextureBlendMode(glow_, SDL_BLENDMODE_BLEND);
    }
    SDL_SetTextureColorMod(glow_, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(glow_, c.a);
    SDL_Rect dst{cx - rx, cy - ry, rx * 2, ry * 2};
    SDL_RenderCopy(r_, glow_, nullptr, &dst);
}

int Gfx::text(const std::string& str, Font f, int size, int x, int y, Color c, Align align, int max_w) {
    if (str.empty()) return 0;
    Cached* cp = cached(ellipsize(str, f, size, max_w), f, size);
    if (!cp) return 0;
    Cached& ct = *cp;
    int dx = x;
    if (align == Align::Center) dx = x - ct.w / 2;
    if (align == Align::Right) dx = x - ct.w;
    SDL_SetTextureColorMod(ct.tex, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(ct.tex, c.a);
    SDL_Rect dst{dx, y, ct.w, ct.h};
    SDL_RenderCopy(r_, ct.tex, nullptr, &dst);
    return ct.w;
}

int Gfx::text_lines(const std::string& str, Font f, int size, int x, int y, Color c, int max_w, int max_lines,
                    int line_h) {
    if (str.empty()) return 0;
    if (line_h <= 0) line_h = line_height(f, size);
    std::string rest = str;
    int n = 0;
    while (!rest.empty() && n < max_lines) {
        std::string line = rest;
        if (n < max_lines - 1 && text_width(rest, f, size) > max_w) {
            // The longest start of `rest` that ends at a space and fits.
            size_t cut = std::string::npos;
            for (size_t sp = rest.find(' '); sp != std::string::npos; sp = rest.find(' ', sp + 1)) {
                if (text_width(rest.substr(0, sp), f, size) > max_w) break;
                cut = sp;
            }
            if (cut != std::string::npos) line = rest.substr(0, cut);
        }
        text(line, f, size, x, y + n * line_h, c, Align::Left, max_w);
        rest = line.size() < rest.size() ? rest.substr(line.size() + 1) : "";
        ++n;
    }
    return n;
}

void Gfx::trim_cache() {
    while (text_cache_.size() > kTextCacheMax) {
        auto it = text_cache_.find(lru_.back());
        if (it != text_cache_.end()) {
            SDL_DestroyTexture(it->second.tex);
            text_cache_.erase(it);
        }
        lru_.pop_back();
    }
}

void Gfx::spark_icon(int cx, int cy, int size, Color c) {
    // Four long points on the axes, pinched in between.
    const float R = size / 2.0f, r = size * 0.13f;
    SDL_FPoint pts[8];
    for (int i = 0; i < 8; ++i) {
        float a = float(i) * float(M_PI) / 4.0f - float(M_PI) / 2.0f;
        float d = (i % 2 == 0) ? R : r;
        pts[i] = {cx + d * std::cos(a), cy + d * std::sin(a)};
    }
    SDL_Vertex v[24];
    SDL_Color col{c.r, c.g, c.b, c.a};
    for (int i = 0; i < 8; ++i) {
        v[i * 3 + 0] = {{float(cx), float(cy)}, col, {0, 0}};
        v[i * 3 + 1] = {pts[i], col, {0, 0}};
        v[i * 3 + 2] = {pts[(i + 1) % 8], col, {0, 0}};
    }
    SDL_RenderGeometry(r_, nullptr, v, 24, nullptr, 0);
}

void Gfx::spinner(int cx, int cy, int radius, double t, Color c) {
    const int dots = 10;
    double base = t * 1.6;  // turns per second
    for (int i = 0; i < dots; ++i) {
        double a = (base - i * 0.07) * 2 * M_PI;
        int x = cx + int(std::lround(radius * std::cos(a)));
        int y = cy + int(std::lround(radius * std::sin(a)));
        int d = std::max(3, radius / 4 - i / 3);
        uint8_t alpha = uint8_t(255 * (dots - i) / dots);
        round_rect(x - d / 2, y - d / 2, d, d, d / 2, c.with_alpha(alpha));
    }
}

int Gfx::button_hint(int x, int y, const char* button, const std::string& label) {
    // One letter in a circle; a longer name (Start, Esc) in a pill.
    const int d = 24;
    int bw = std::max(d, text_width(button, Font::Heavy, 13) + 14);
    round_rect(x, y, bw, d, d / 2, theme::text.with_alpha(230));
    text(button, Font::Heavy, bw > d ? 13 : 14, x + bw / 2, y + (d - line_height(Font::Heavy, bw > d ? 13 : 14)) / 2,
         theme::bg, Align::Center);
    int w = text(label, Font::Semi, 16, x + bw + 8, y + (d - line_height(Font::Semi, 16)) / 2, theme::text_dim);
    return bw + 8 + w;
}

namespace theme {

namespace {
struct Palette {
    Info info;
    unsigned bg, panel, panel_hi, line, accent, on_accent, text, muted;
    int decor = 0;  // theme::Decor flags
};
// From the theme mockups: background, panel, raised panel, lines, accent,
// text on the accent, text, muted text.
const Palette kPalettes[] = {
    {{"midnight", "Midnight Amber"}, 0x0D0E1A, 0x161829, 0x1D1F36, 0x2A2D48, 0xFFB547, 0x0D0E1A, 0xF2F3FA, 0x9A9DBD},
    {{"ocean", "Deep Ocean"}, 0x071722, 0x0E2433, 0x14304A, 0x1C3B50, 0x4CC9F0, 0x071722, 0xE8F4FA, 0x9DB8C8},
    {{"neon", "Neon Arcade"}, 0x120A1F, 0x1D1230, 0x28193F, 0x34224F, 0xF72585, 0xFFFFFF, 0xF4EAFB, 0xB9A6CC},
    {{"phosphor", "Phosphor"}, 0x050C06, 0x0C1A0E, 0x122516, 0x1B3420, 0x7BD88F, 0x050C06, 0xDFF5E3, 0x94B89B},
    {{"christmas", "Christmas 1"}, 0x0A1712, 0x12261F, 0x183126, 0x24432F, 0xE23B4A, 0xFFFFFF, 0xF6F3EC, 0xA6BFB0, kDecorSnow},
    {{"christmas2", "Christmas 2"}, 0x0A1712, 0x12261F, 0x183126, 0x24432F, 0xE23B4A, 0xFFFFFF, 0xF6F3EC, 0xA6BFB0, kDecorLights},
    {{"christmas3", "Christmas 3"}, 0x0A1712, 0x12261F, 0x183126, 0x24432F, 0xE23B4A, 0xFFFFFF, 0xF6F3EC, 0xA6BFB0, kDecorIcons},
    {{"christmas4", "Christmas 4"}, 0x0A1712, 0x12261F, 0x183126, 0x24432F, 0xE23B4A, 0xFFFFFF, 0xF6F3EC, 0xA6BFB0,
     kDecorSnow | kDecorLights | kDecorIcons},
    {{"daylight", "Daylight"}, 0xF4F1EA, 0xFFFFFF, 0xFFF7EE, 0xDDD6C8, 0xC2410C, 0xFFFFFF, 0x1E1B16, 0x5E574B},
};

Color mix(Color a, Color b, double t) {
    return {uint8_t(a.r + (b.r - a.r) * t), uint8_t(a.g + (b.g - a.g) * t), uint8_t(a.b + (b.b - a.b) * t), 255};
}
}  // namespace

std::vector<Info> g_list;
bool g_has_custom = false;
std::string g_custom_name = "My theme";
Palette g_custom{{"custom", "My theme"}, 0, 0, 0, 0, 0, 0, 0, 0};

const std::vector<Info>& all() {
    if (g_list.empty() || g_list.size() != sizeof kPalettes / sizeof kPalettes[0] + (g_has_custom ? 1 : 0)) {
        g_list.clear();
        for (const Palette& p : kPalettes) g_list.push_back(p.info);
        if (g_has_custom) g_list.push_back({"custom", g_custom_name.c_str()});
    }
    return g_list;
}

std::vector<Base> bases() {
    std::vector<Base> v;
    for (const Palette& p : kPalettes) v.push_back({p.info.id, p.info.name, p.bg, p.panel, p.accent, p.text});
    return v;
}

namespace {
unsigned pack(Color c) { return (unsigned(c.r) << 16) | (unsigned(c.g) << 8) | c.b; }
double luma(Color c) { return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b; }
}  // namespace

bool load_custom(const std::string& spark_dir) {
    std::ifstream f(spark_dir + "/theme.ini");
    std::map<std::string, std::string> kv;
    std::string line;
    while (std::getline(f, line)) {
        size_t eq = line.find('=');
        if (eq != std::string::npos) kv[line.substr(0, eq)] = line.substr(eq + 1);
    }
    auto col = [&](const char* k, unsigned& out) {
        auto it = kv.find(k);
        if (it == kv.end()) return false;
        std::string v = it->second;
        if (!v.empty() && v[0] == '#') v.erase(0, 1);
        if (v.size() != 6 || v.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
        out = unsigned(std::stoul(v, nullptr, 16));
        return true;
    };
    Palette p = g_custom;
    g_has_custom = col("bg", p.bg) && col("panel", p.panel) && col("accent", p.accent) && col("text", p.text);
    g_list.clear();
    if (!g_has_custom) return false;
    g_custom_name = kv.count("name") && !kv["name"].empty() ? kv["name"].substr(0, 24) : "My theme";
    // The rest follows from the four: a raised panel and lines a little
    // towards the text, muted text halfway to the background, and dark or
    // white text on the accent, whichever reads better.
    Color bgc = Color::hex(p.bg), pc = Color::hex(p.panel), tc = Color::hex(p.text), ac = Color::hex(p.accent);
    p.panel_hi = pack(mix(pc, tc, 0.06));
    p.line = pack(mix(pc, tc, 0.14));
    p.muted = pack(mix(tc, bgc, 0.38));
    p.on_accent = luma(ac) <= 150 ? 0xFFFFFF : luma(bgc) < 128 ? p.bg : 0x111111;
    g_custom = p;
    return true;
}

void apply(const std::string& id) {
    const Palette* p = &kPalettes[0];
    for (const Palette& q : kPalettes)
        if (id == q.info.id) p = &q;
    if (id == "custom" && g_has_custom) p = &g_custom;
    bg = Color::hex(p->bg);
    panel = Color::hex(p->panel);
    panel_hi = Color::hex(p->panel_hi);
    line = Color::hex(p->line);
    accent = Color::hex(p->accent);
    on_accent = Color::hex(p->on_accent);
    text = Color::hex(p->text);
    text_dim = Color::hex(p->muted);
    decor = p->decor;
    text_faint = p == &kPalettes[0] ? Color::hex(0x5D6085) : mix(Color::hex(p->muted), bg, 0.45);
}

}  // namespace theme

}  // namespace spark
