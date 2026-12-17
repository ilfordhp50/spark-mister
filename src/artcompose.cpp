// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "artcompose.h"

#include <algorithm>
#include <cmath>

#include "artmatch.h"

namespace spark::artcompose {
namespace {

// Pieces are drawn large and shrunk into place by averaging, which smooths
// their edges. Their shapes are written for a cartridge about 420 wide; kS
// scales that down to what's worth drawing (a cartridge ends up ~90 wide).
constexpr double kS = 0.5;

struct Col {
    int r, g, b, a = 255;
};

// Premultiplied RGBA, so shrinking and layering need no special cases.
struct Img {
    int w = 0, h = 0;
    std::vector<float> p;  // r g b a, 0..1, colour already times alpha
    Img() = default;
    Img(int w_, int h_) : w(w_), h(h_), p(size_t(w_) * h_ * 4, 0.f) {}
    float* at(int x, int y) { return &p[(size_t(y) * w + x) * 4]; }
    const float* at(int x, int y) const { return &p[(size_t(y) * w + x) * 4]; }
};

void blend(float* d, float r, float g, float b, float a) {  // premultiplied "over"
    float k = 1.f - a;
    d[0] = r + d[0] * k;
    d[1] = g + d[1] * k;
    d[2] = b + d[2] * k;
    d[3] = a + d[3] * k;
}

void put(Img& im, int x, int y, Col c) {
    float a = c.a / 255.f;
    blend(im.at(x, y), c.r / 255.f * a, c.g / 255.f * a, c.b / 255.f * a, a);
}

Col shade(Col c, double f) {
    auto s = [f](int v) { return std::clamp(int(v * f), 0, 255); };
    return {s(c.r), s(c.g), s(c.b), c.a};
}

// Every pixel whose centre passes `inside` gets colour c. Boxes include both
// edges, like the drawings they were made from.
template <class F>
void fill(Img& im, double x0, double y0, double x1, double y1, Col c, F inside) {
    int ax = std::max(0, int(std::floor(x0))), ay = std::max(0, int(std::floor(y0)));
    int bx = std::min(im.w - 1, int(std::ceil(x1))), by = std::min(im.h - 1, int(std::ceil(y1)));
    for (int y = ay; y <= by; ++y)
        for (int x = ax; x <= bx; ++x)
            if (inside(x + 0.5, y + 0.5)) put(im, x, y, c);
}

bool in_rrect(double px, double py, double x0, double y0, double x1, double y1, double r) {
    x1 += 1;
    y1 += 1;
    if (px < x0 || px > x1 || py < y0 || py > y1) return false;
    r = std::min({r, (x1 - x0) / 2, (y1 - y0) / 2});
    double cx = std::clamp(px, x0 + r, x1 - r), cy = std::clamp(py, y0 + r, y1 - r);
    return (px - cx) * (px - cx) + (py - cy) * (py - cy) <= r * r;
}

void rrect(Img& im, double x0, double y0, double x1, double y1, double r, Col c) {
    x0 *= kS, y0 *= kS, x1 *= kS, y1 *= kS, r *= kS;
    fill(im, x0, y0, x1 + 1, y1 + 1, c, [&](double px, double py) { return in_rrect(px, py, x0, y0, x1, y1, r); });
}
void rect(Img& im, double x0, double y0, double x1, double y1, Col c) { rrect(im, x0, y0, x1, y1, 0, c); }

// An outline `width` thick, inside the box.
void rrect_line(Img& im, double x0, double y0, double x1, double y1, double r, double width, Col c) {
    x0 *= kS, y0 *= kS, x1 *= kS, y1 *= kS, r *= kS, width *= kS;
    fill(im, x0, y0, x1 + 1, y1 + 1, c, [&](double px, double py) {
        return in_rrect(px, py, x0, y0, x1, y1, r) &&
               !in_rrect(px, py, x0 + width, y0 + width, x1 - width, y1 - width, std::max(0.0, r - width));
    });
}

bool in_ellipse(double px, double py, double x0, double y0, double x1, double y1) {
    double cx = (x0 + x1 + 1) / 2, cy = (y0 + y1 + 1) / 2, rx = (x1 + 1 - x0) / 2, ry = (y1 + 1 - y0) / 2;
    if (rx <= 0 || ry <= 0) return false;
    double dx = (px - cx) / rx, dy = (py - cy) / ry;
    return dx * dx + dy * dy <= 1;
}

void ellipse(Img& im, double x0, double y0, double x1, double y1, Col c) {
    x0 *= kS, y0 *= kS, x1 *= kS, y1 *= kS;
    fill(im, x0, y0, x1 + 1, y1 + 1, c, [&](double px, double py) { return in_ellipse(px, py, x0, y0, x1, y1); });
}

void ring(Img& im, double x0, double y0, double x1, double y1, double width, Col c) {
    x0 *= kS, y0 *= kS, x1 *= kS, y1 *= kS, width *= kS;
    fill(im, x0, y0, x1 + 1, y1 + 1, c, [&](double px, double py) {
        return in_ellipse(px, py, x0, y0, x1, y1) &&
               !in_ellipse(px, py, x0 + width, y0 + width, x1 - width, y1 - width);
    });
}

struct Pt {
    double x, y;
};

void poly(Img& im, std::vector<Pt> pts, Col c) {
    for (auto& q : pts) q.x *= kS, q.y *= kS;
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (auto& q : pts) {
        x0 = std::min(x0, q.x);
        y0 = std::min(y0, q.y);
        x1 = std::max(x1, q.x);
        y1 = std::max(y1, q.y);
    }
    fill(im, x0, y0, x1, y1, c, [&](double px, double py) {
        bool in = false;
        for (size_t i = 0, j = pts.size() - 1; i < pts.size(); j = i++)
            if ((pts[i].y > py) != (pts[j].y > py) &&
                px < (pts[j].x - pts[i].x) * (py - pts[i].y) / (pts[j].y - pts[i].y) + pts[i].x)
                in = !in;
        return in;
    });
}

// Keeps only what's inside (or outside) the ellipse.
void clip_ellipse(Img& im, double x0, double y0, double x1, double y1, bool keep_inside) {
    x0 *= kS, y0 *= kS, x1 *= kS, y1 *= kS;
    for (int y = 0; y < im.h; ++y)
        for (int x = 0; x < im.w; ++x)
            if (in_ellipse(x + 0.5, y + 0.5, x0, y0, x1, y1) != keep_inside) std::fill_n(im.at(x, y), 4, 0.f);
}

Img piece(int w, int h) { return Img(int(w * kS + 0.5), int(h * kS + 0.5)); }

void paste(Img& dst, const Img& src, int ox, int oy) {
    for (int y = 0; y < src.h; ++y) {
        int dy = oy + y;
        if (dy < 0 || dy >= dst.h) continue;
        for (int x = 0; x < src.w; ++x) {
            int dx = ox + x;
            if (dx < 0 || dx >= dst.w) continue;
            const float* s = src.at(x, y);
            if (s[3] > 0) blend(dst.at(dx, dy), s[0], s[1], s[2], s[3]);
        }
    }
}

// Shrinking averages every source pixel a new one covers; growing blends
// the nearest four.
Img resize(const Img& s, int w, int h) {
    w = std::max(1, w);
    h = std::max(1, h);
    Img d(w, h);
    if (w <= s.w && h <= s.h) {
        double fx = double(s.w) / w, fy = double(s.h) / h;
        for (int y = 0; y < h; ++y) {
            int y0 = int(y * fy), y1 = std::max(y0 + 1, std::min(s.h, int((y + 1) * fy)));
            for (int x = 0; x < w; ++x) {
                int x0 = int(x * fx), x1 = std::max(x0 + 1, std::min(s.w, int((x + 1) * fx)));
                float acc[4] = {0, 0, 0, 0};
                for (int yy = y0; yy < y1; ++yy)
                    for (int xx = x0; xx < x1; ++xx) {
                        const float* p = s.at(xx, yy);
                        for (int k = 0; k < 4; ++k) acc[k] += p[k];
                    }
                float n = float((y1 - y0) * (x1 - x0));
                float* o = d.at(x, y);
                for (int k = 0; k < 4; ++k) o[k] = acc[k] / n;
            }
        }
        return d;
    }
    for (int y = 0; y < h; ++y) {
        double sy = std::clamp((y + 0.5) * s.h / h - 0.5, 0.0, double(s.h - 1));
        int y0 = int(sy), y1 = std::min(s.h - 1, y0 + 1);
        float ty = float(sy - y0);
        for (int x = 0; x < w; ++x) {
            double sx = std::clamp((x + 0.5) * s.w / w - 0.5, 0.0, double(s.w - 1));
            int x0 = int(sx), x1 = std::min(s.w - 1, x0 + 1);
            float tx = float(sx - x0);
            float* o = d.at(x, y);
            for (int k = 0; k < 4; ++k) {
                float a = s.at(x0, y0)[k] * (1 - tx) + s.at(x1, y0)[k] * tx;
                float b = s.at(x0, y1)[k] * (1 - tx) + s.at(x1, y1)[k] * tx;
                o[k] = a * (1 - ty) + b * ty;
            }
        }
    }
    return d;
}

// The cover filling w x h, cropped around its upper middle (the artwork).
Img fill_crop(const Img& cover, int w, int h, double focus_y = 0.35) {
    w = int(w * kS + 0.5), h = int(h * kS + 0.5);
    double s = std::max(double(w) / cover.w, double(h) / cover.h);
    Img big = resize(cover, std::max(w, int(std::lround(cover.w * s))), std::max(h, int(std::lround(cover.h * s))));
    Img out(w, h);
    int ox = (big.w - w) / 2, oy = int((big.h - h) * focus_y);
    for (int y = 0; y < h; ++y) std::copy_n(big.at(ox, oy + y), size_t(w) * 4, out.at(0, y));
    return out;
}

// ---------------------------------------------------------------------------
// Cartridges (the label is the cover) and a disc.

Img cart(const Img& cover, const std::string& kind) {
    if (kind == "genesis") {  // black, wide, ridged top
        Img im = piece(420, 300);
        Col body{28, 28, 30};
        rrect(im, 0, 30, 420, 300, 18, body);
        poly(im, {{30, 30}, {60, 0}, {360, 0}, {390, 30}}, body);
        for (int i = 0; i < 9; ++i) rect(im, 80 + i * 30, 8, 94 + i * 30, 26, {18, 18, 20});
        paste(im, fill_crop(cover, 340, 200), int(40 * kS), int(70 * kS));
        rrect_line(im, 40, 70, 380, 270, 0, 4, {10, 10, 10});
        rect(im, 40, 70, 380, 96, {0, 0, 0});
        rect(im, 150, 80, 270, 86, {200, 200, 200});
        return im;
    }
    if (kind == "snes") {  // grey, rounded top, side grips
        Img im = piece(420, 300);
        Col body{172, 170, 178};
        rrect(im, 0, 0, 420, 300, 34, body);
        rect(im, 0, 260, 420, 300, body);
        for (int x0 : {0, 394})
            for (int i = 0; i < 5; ++i) rect(im, x0 + 4, 70 + i * 34, x0 + 22, 86 + i * 34, shade(body, 0.8));
        paste(im, fill_crop(cover, 300, 190), int(60 * kS), int(40 * kS));
        rrect_line(im, 60, 40, 360, 230, 0, 4, shade(body, 0.7));
        rect(im, 60, 238, 360, 270, shade(body, 0.85));
        return im;
    }
    if (kind == "nes") {  // grey, ridges low down
        Img im = piece(330, 360);
        Col body{150, 150, 152};
        rrect(im, 0, 0, 330, 360, 8, body);
        paste(im, fill_crop(cover, 270, 200), int(30 * kS), int(24 * kS));
        rrect_line(im, 30, 24, 300, 224, 0, 4, shade(body, 0.65));
        for (int i = 0; i < 7; ++i) rect(im, 24, 250 + i * 14, 306, 256 + i * 14, shade(body, 0.78));
        return im;
    }
    if (kind == "gb" || kind == "gbc") {  // notched corner, recessed label
        Img im = piece(300, 330);
        Col body = kind == "gbc" ? Col{110, 110, 118} : Col{148, 148, 150};
        poly(im, {{0, 0}, {260, 0}, {300, 40}, {300, 330}, {0, 330}}, body);
        rrect(im, 20, 50, 280, 310, 10, shade(body, 0.82));
        paste(im, fill_crop(cover, 230, 230), int(35 * kS), int(64 * kS));
        poly(im, {{124, 36}, {176, 36}, {150, 18}}, shade(body, 0.7));
        for (int i = 0; i < 6; ++i) rect(im, 40 + i * 40, 4, 58 + i * 40, 12, shade(body, 0.8));
        return im;
    }
    if (kind == "gba") {  // dark grey, small, wide label
        Img im = piece(360, 240);
        Col body{70, 72, 78};
        rrect(im, 0, 0, 360, 240, 16, body);
        rect(im, 0, 0, 360, 30, shade(body, 0.85));
        paste(im, fill_crop(cover, 300, 170), int(30 * kS), int(46 * kS));
        rrect_line(im, 30, 46, 330, 216, 6, 4, {40, 40, 44});
        return im;
    }
    if (kind == "hucard") {  // thin card with gold contacts
        Img im = piece(380, 260);
        rrect(im, 0, 0, 380, 260, 14, {224, 224, 228});
        paste(im, fill_crop(cover, 330, 200), int(25 * kS), int(20 * kS));
        rect(im, 25, 224, 355, 248, {205, 170, 60});
        for (int i = 0; i < 14; ++i) rect(im, 32 + i * 23, 228, 46 + i * 23, 244, {230, 200, 90});
        return im;
    }
    if (kind == "neogeo") {  // big black cart
        Img im = piece(420, 330);
        rrect(im, 0, 0, 420, 330, 10, {24, 24, 26});
        for (int i = 0; i < 12; ++i) rect(im, 20 + i * 33, 300, 36 + i * 33, 320, {14, 14, 16});
        paste(im, fill_crop(cover, 360, 220), int(30 * kS), int(40 * kS));
        rrect_line(im, 30, 40, 390, 260, 0, 5, {200, 30, 30});
        return im;
    }
    if (kind == "a2600") {  // black, ridged top
        Img im = piece(320, 320);
        Col body{30, 30, 32};
        rrect(im, 0, 40, 320, 320, 10, body);
        rect(im, 20, 0, 300, 50, body);
        for (int i = 0; i < 8; ++i) rect(im, 30 + i * 34, 6, 48 + i * 34, 42, {18, 18, 20});
        paste(im, fill_crop(cover, 260, 220), int(30 * kS), int(76 * kS));
        return im;
    }
    // "sms": black with a white-edged label
    Img im = piece(400, 300);
    rrect(im, 0, 0, 400, 300, 12, {26, 26, 28});
    paste(im, fill_crop(cover, 340, 220), int(30 * kS), int(40 * kS));
    rrect_line(im, 30, 40, 370, 260, 0, 4, {235, 235, 235});
    return im;
}

Img disc(const Img& cover) {
    const int S = 400, c = S / 2;
    Img im = piece(S, S);
    ellipse(im, 0, 0, S, S, {210, 212, 218});
    Img label = fill_crop(cover, S - 20, S - 20, 0.3);
    clip_ellipse(label, 0, 0, S - 20, S - 20, true);
    paste(im, label, int(10 * kS), int(10 * kS));
    ellipse(im, c - 70, c - 70, c + 70, c + 70, {225, 228, 235});
    ring(im, c - 70, c - 70, c + 70, c + 70, 3, {170, 172, 180});
    // A little shine: a slice of the disc, a bit lighter.
    const double sS = S * kS;
    fill(im, 0, 0, sS, sS, {255, 255, 255, 50}, [&](double px, double py) {
        if (!in_ellipse(px, py, 0, 0, sS, sS)) return false;
        double a = std::atan2(py - (sS + 1) / 2.0, px - (sS + 1) / 2.0) * 180 / M_PI;
        if (a < 0) a += 360;
        return a >= 200 && a <= 235;
    });
    clip_ellipse(im, c - 26, c - 26, c + 26, c + 26, false);  // the hole
    return im;
}

// ---------------------------------------------------------------------------
// Round flags.

std::vector<Pt> star(double x, double y, double r) {
    std::vector<Pt> pts;
    for (int k = 0; k < 10; ++k) {
        double a = -M_PI / 2 + k * M_PI / 5, rr = k % 2 ? r * 0.45 : r;
        pts.push_back({x + rr * std::cos(a), y + rr * std::sin(a)});
    }
    return pts;
}

Img flag(const std::string& region) {
    const int W = 300, H = 300;
    Img im = piece(W, H);
    if (region == "USA") {
        for (int i = 0; i < 13; ++i)
            rect(im, 0, i * H / 13.0, W, (i + 1) * H / 13.0, i % 2 == 0 ? Col{178, 34, 52} : Col{255, 255, 255});
        rect(im, 0, 0, W * 0.5, H * 7 / 13.0, {60, 59, 110});
        for (int r = 0; r < 5; ++r)
            for (int c = 0; c < 6; ++c) {
                double x = 14 + c * 22 + (r % 2 ? 11 : 0), y = 16 + r * 30;
                if (x < W * 0.5 - 8) ellipse(im, x - 5, y - 5, x + 5, y + 5, {255, 255, 255});
            }
    } else if (region == "Japan") {
        rect(im, 0, 0, W, H, {250, 250, 250});
        ellipse(im, W / 2 - 70, H / 2 - 70, W / 2 + 70, H / 2 + 70, {188, 0, 45});
    } else if (region == "Europe") {
        rect(im, 0, 0, W, H, {0, 51, 153});
        for (int i = 0; i < 12; ++i) {
            double a = i * M_PI / 6;
            poly(im, star(W / 2 + 90 * std::cos(a), H / 2 + 90 * std::sin(a), 13), {255, 204, 0});
        }
    } else {  // World: a globe
        rect(im, 0, 0, W, H, {40, 120, 200});
        ring(im, 60, 60, 240, 240, 10, {255, 255, 255});
        ring(im, 115, 60, 185, 240, 8, {255, 255, 255});
        rect(im, 60, 146, 240, 154, {255, 255, 255});
        rect(im, 75, 102, 225, 108, {255, 255, 255});
        rect(im, 75, 192, 225, 198, {255, 255, 255});
    }
    clip_ellipse(im, 0, 0, W, H, true);
    ring(im, 3, 3, W - 3, H - 3, 10, {255, 255, 255, 200});
    Img gloss = piece(W, H);
    ellipse(gloss, 30, 12, W - 30, H * 0.55, {255, 255, 255, 60});
    clip_ellipse(gloss, 0, 0, W, H, true);
    paste(im, gloss, 0, 0);
    return im;
}

// ---------------------------------------------------------------------------
// Placing pieces, as the box mix layout does.

// A soft shadow: the piece's shape, blurred, a little below and right.
void shadow(Img& canvas, const Img& piece, int x, int y, int blur, float strength) {
    int m = blur * 2;
    int w = piece.w + 2 * m, h = piece.h + 2 * m;
    std::vector<float> a(size_t(w) * h, 0.f), t(a.size());
    for (int yy = 0; yy < piece.h; ++yy)
        for (int xx = 0; xx < piece.w; ++xx) a[size_t(yy + m) * w + xx + m] = piece.at(xx, yy)[3] * strength;
    // Three box blurs look like a Gaussian.
    for (int pass = 0; pass < 3 && blur > 0; ++pass) {
        for (int yy = 0; yy < h; ++yy) {
            float s = 0;
            for (int xx = -blur; xx <= blur; ++xx) s += a[size_t(yy) * w + std::clamp(xx, 0, w - 1)];
            for (int xx = 0; xx < w; ++xx) {
                t[size_t(yy) * w + xx] = s / (2 * blur + 1);
                s += a[size_t(yy) * w + std::min(w - 1, xx + blur + 1)] - a[size_t(yy) * w + std::max(0, xx - blur)];
            }
        }
        for (int xx = 0; xx < w; ++xx) {
            float s = 0;
            for (int yy = -blur; yy <= blur; ++yy) s += t[size_t(std::clamp(yy, 0, h - 1)) * w + xx];
            for (int yy = 0; yy < h; ++yy) {
                a[size_t(yy) * w + xx] = s / (2 * blur + 1);
                s += t[size_t(std::min(h - 1, yy + blur + 1)) * w + xx] - t[size_t(std::max(0, yy - blur)) * w + xx];
            }
        }
    }
    for (int yy = 0; yy < h; ++yy) {
        int cy = y + yy - m;
        if (cy < 0 || cy >= canvas.h) continue;
        for (int xx = 0; xx < w; ++xx) {
            int cx = x + xx - m;
            if (cx < 0 || cx >= canvas.w) continue;
            float v = a[size_t(yy) * w + xx];
            if (v > 0) blend(canvas.at(cx, cy), 0, 0, 0, v);
        }
    }
}

// Fits the piece in a box w_pct x h_pct of the canvas, its bottom-right (or
// top-right) corner at x_pct, y_pct.
void place(Img& canvas, const Img& piece, double x_pct, double y_pct, double w_pct, double h_pct, bool bottom,
           bool with_shadow) {
    double s = std::min(canvas.w * w_pct / piece.w, canvas.h * h_pct / piece.h);
    Img im = resize(piece, int(std::lround(piece.w * s)), int(std::lround(piece.h * s)));
    int x = int(canvas.w * x_pct) - im.w;
    int y = bottom ? int(canvas.h * y_pct) - im.h : int(canvas.h * y_pct);
    if (with_shadow)
        shadow(canvas, im, x + std::max(1, canvas.w / 107), y + std::max(1, canvas.h / 60), std::max(1, canvas.w / 160),
               0.55f);
    paste(canvas, im, x, y);
}

}  // namespace

std::string support_for(const std::string& id) {
    if (id == "NES") return "nes";
    if (id == "SNES") return "snes";
    if (id == "Genesis") return "genesis";
    if (id == "MasterSystem") return "sms";
    if (id == "Gameboy") return "gb";
    if (id == "GameboyColor") return "gbc";
    if (id == "GBA") return "gba";
    if (id == "TurboGrafx16") return "hucard";
    if (id == "PSX") return "disc";
    if (id == "NeoGeo") return "neogeo";
    if (id == "Atari2600") return "a2600";
    return "";
}

std::string region_for(const std::string& system_id, const std::string& file_stem) {
    if (system_id == "Arcade") return "";
    // "(Japan, USA)": the USA flag; then Europe, then Japan.
    bool usa = false, eu = false, jp = false;
    for (const std::string& r : artmatch::parse(file_stem).regions) {
        if (r == "USA" || r == "Canada") usa = true;
        else if (r == "Japan") jp = true;
        else if (r == "Europe" || r == "Germany" || r == "France" || r == "Spain" || r == "Italy" ||
                 r == "Netherlands" || r == "Sweden" || r == "Australia")
            eu = true;
    }
    return usa ? "USA" : eu ? "Europe" : jp ? "Japan" : "World";
}

static Img from_rgba(const uint8_t* rgba, int w, int h) {
    Img im(w, h);
    for (size_t i = 0; i < size_t(w) * h; ++i) {
        float a = rgba[i * 4 + 3] / 255.f;
        for (int k = 0; k < 3; ++k) im.p[i * 4 + k] = rgba[i * 4 + k] / 255.f * a;
        im.p[i * 4 + 3] = a;
    }
    return im;
}

Picture compose(const uint8_t* rgba, int cw, int ch, const std::string& support, const std::string& region, int w,
                int h, bool trim, const Piece* photo, const Piece* label) {
    Img cover = from_rgba(rgba, cw, ch);
    Img canvas(w, h);
    place(canvas, cover, .80, .95, .80, .80, true, true);
    if (!region.empty()) place(canvas, flag(region), .85, .05, .20, .20, false, false);
    if (!support.empty()) {
        bool big = support == "disc";
        double size = big ? .60 : .35;
        if (photo && photo->rgba) {
            // Photos are big and detailed: shrink first so placing them stays smooth.
            Img p = from_rgba(photo->rgba, photo->w, photo->h);
            int m = int(std::max(w, h) * size * 1.5);
            if (std::max(p.w, p.h) > m) {
                double s = double(m) / std::max(p.w, p.h);
                p = resize(p, std::max(1, int(p.w * s)), std::max(1, int(p.h * s)));
            }
            place(canvas, p, .99, .99, size, size, true, true);
        } else {
            Img lab = label && label->rgba ? from_rgba(label->rgba, label->w, label->h) : cover;
            place(canvas, big ? disc(lab) : cart(lab, support), .99, .99, size, size, true, true);
        }
    }
    // What's drawn (ignoring the faint edge of the shadows), plus a little.
    int x0 = 0, y0 = 0, x1 = w, y1 = h;
    if (trim) {
        x0 = w, y0 = h, x1 = 0, y1 = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (canvas.at(x, y)[3] > 0.12f) {
                    x0 = std::min(x0, x);
                    y0 = std::min(y0, y);
                    x1 = std::max(x1, x + 1);
                    y1 = std::max(y1, y + 1);
                }
        if (x1 <= x0 || y1 <= y0) x0 = 0, y0 = 0, x1 = w, y1 = h;
        const int m = std::max(1, w / 128);
        x0 = std::max(0, x0 - m), y0 = std::max(0, y0 - m);
        x1 = std::min(w, x1 + m), y1 = std::min(h, y1 + m);
    }
    Picture out;
    out.w = x1 - x0;
    out.h = y1 - y0;
    out.rgba.resize(size_t(out.w) * out.h * 4);
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            const float* c = canvas.at(x0 + x, y0 + y);
            uint8_t* o = &out.rgba[(size_t(y) * out.w + x) * 4];
            float a = std::clamp(c[3], 0.f, 1.f);
            for (int k = 0; k < 3; ++k) o[k] = a > 0 ? uint8_t(std::clamp(c[k] / a, 0.f, 1.f) * 255 + 0.5f) : 0;
            o[3] = uint8_t(a * 255 + 0.5f);
        }
    return out;
}

}  // namespace spark::artcompose
