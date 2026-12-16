#pragma once
#include "font.h"
#include "ui/rave_art.h"
#include <algorithm>
#include <cmath>

namespace mystik::sp16
{
using Ink = uint32_t;
constexpr int width = 780, height = 285;
enum Size { Small, Label, Value };
constexpr Ink bg = 0xff070815, panel = 0xff12152c, tile = 0xff201f40, rule = 0xff383862,
              ink = 0xfffaf9ff, soft = 0xffced1f1, dim = 0xff979dc2, acid = 0xffc2ff42,
              cyan = 0xff48f5ec, lilac = 0xffbb9aff, violet = 0xff7952dd, pink = 0xffff669d;
constexpr Ink mix (Ink a, Ink b, unsigned k)
{
    constexpr Ink rb = 0xff00ff, g = 0xff00;
    const unsigned j = 256 - k;
    return 0xff000000 | ((((a & rb) * j + (b & rb) * k) >> 8) & rb)
                      | ((((a & g) * j + (b & g) * k) >> 8) & g);
}

struct Rect
{
    int x, y, w, h;
    Rect inset (int a, int b) const { return { x + a, y + b, w - a * 2, h - b * 2 }; }
    bool contains (int u, int v) const { return u >= x && u < x + w && v >= y && v < y + h; }
};

struct Canvas
{
    Ink* px;
    void box (int x, int y, int w, int h, Ink color) const
    {
        int a = std::max (0, x), b = std::min (width, x + w);
        if (a >= b) return;
        for (int j = std::max (0, y); j < std::min (height, y + h); ++j)
            std::fill (px + j * width + a, px + j * width + b, color);
    }
    void fill (Rect r, Ink color) const { box (r.x, r.y, r.w, r.h, color); }
    void line (int x, int y, int u, int v, Ink color) const
    {
        const int dx = std::abs (x - u), dy = -std::abs (y - v), sx = x < u ? 1 : -1, sy = y < v ? 1 : -1;
        int e = dx + dy;
        for (;;)
        {
            if (unsigned (x) < width && unsigned (y) < height) px[y * width + x] = color;
            if (x == u && y == v) return;
            int e2 = 2 * e;
            if (e2 >= dy) e += dy, x += sx;
            if (e2 <= dx) e += dx, y += sy;
        }
    }
    void disc (int x, int y, int r, Ink color) const
    {
        for (int j = -r; j <= r; ++j)
        {
            const int extent = int (std::sqrt (float (r * r - j * j)));
            box (x - extent, y + j, extent * 2 + 1, 1, color);
        }
    }
    void tab (Rect r, Ink color) const
    {
        for (int j = 0; j < r.h; ++j)
            box (r.x + (r.h - j) / 4, r.y + j, r.w - r.h / 4, 1, color);
    }
    static const font::Glyph& glyph (char ch, Size size)
    {
        const unsigned code = (unsigned char) ch;
        return font::glyphs[size][(code >= 32 && code < 127 ? code : '?') - 32];
    }
    static int measure (const char* s, Size size)
    {
        int w = 0;
        while (*s) w += glyph (*s++, size).advance;
        return w;
    }
    void text (int x, int y, const char* s, Ink color, Size size = Label) const
    {
        for (; *s; ++s)
        {
            const auto& g = glyph (*s, size);
            const auto* mask = font::masks + g.offset;
            for (int j = 0; j < g.h; ++j)
                for (int i = 0; i < g.w; ++i)
                {
                    const int u = x + g.x + i, v = y + g.y + j;
                    if (unsigned (u) >= width || unsigned (v) >= height) continue;
                    const int k = j * g.w + i;
                    const unsigned a = k % 2 ? mask[k / 2] & 15 : mask[k / 2] >> 4;
                    Ink& dest = px[v * width + u];
                    if (a) dest = a == 15 ? color : mix (dest, color, a * 17);
                }
            x += g.advance;
        }
    }
    void right (int x, int y, const char* s, Ink color, Size size = Label) const
    { text (x - measure (s, size), y, s, color, size); }
    void center (int x, int y, const char* s, Ink color, Size size = Label) const
    { text (x - measure (s, size) / 2, y, s, color, size); }
};
} // namespace mystik::sp16
