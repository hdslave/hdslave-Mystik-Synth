// Native pixel artwork shared by the SP-16 pages. All painting runs on the UI thread.
#pragma once
#include "canvas.h"

namespace mystik::sp16
{
constexpr Ink black = 0xff040610, steel = 0xff575e90, ice = 0xffdeffff,
              mauve = 0xff9464fa, amber = 0xffffb979, plum = 0xff34215a;

// Clipped corners, a thin machined lip and a dark lower edge.
[[gnu::noinline]] inline void plate (Canvas c, Rect r, Ink top, Ink bottom, Ink edge, int cut = 5)
{
    for (int j = 0; j < r.h; ++j)
    {
        const int d = std::min (j, r.h - j - 1);
        const int k = std::max (0, cut - d);
        const int x = r.x + k, w = r.w - 2 * k, y = r.y + j;
        const Ink base = mix (top, bottom, j * 256 / r.h);
        const Ink rim = j == 0 ? edge : j == r.h - 1 ? mix (edge, black, 172) : mix (edge, base, 154);
        c.box (x, y, w, 1, d ? base : rim);
        if (d)
        {
            c.px[y * width + x] = rim;
            c.px[y * width + x + w - 1] = rim;
        }
    }
}

inline void rocker (Canvas c, int x, int y, Ink tint)
{
    for (int i = 0; i < 5; ++i)
    {
        c.box (x - i, y - 8 + i, 2 * i + 1, 1, tint);
        c.box (x - i, y + 8 - i, 2 * i + 1, 1, tint);
    }
}

inline void lamp (Canvas c, int x, int y, Ink tint)
{
    c.disc (x, y, 8, mix (black, tint, 36));
    c.disc (x, y, 6, mix (black, tint, 100));
    c.disc (x, y, 4, tint);
    c.disc (x - 1, y - 1, 2, mix (tint, ink, 188));
}

inline void badge (Canvas c, int x, int y, int index, Ink tint)
{
    if (index == 0) // conga
    {
        c.line (x - 8, y - 5, x + 8, y - 5, tint);
        c.box (x - 6, y - 8, 13, 1, tint);
        c.line (x - 8, y - 5, x - 6, y - 8, tint);
        c.line (x + 8, y - 5, x + 6, y - 8, tint);
        for (int s : { -1, 1 })
        {
            c.line (x + s * 7, y - 4, x + s * 4, y + 8, tint);
            c.line (x + s * 4, y - 4, x + s * 2, y + 8, tint);
        }
        c.box (x - 4, y + 8, 9, 2, tint);
    }
    else if (index == 1) // ascending keyboard
    {
        for (int i = 0; i < 4; ++i) c.box (x - 9 + 5 * i, y + 1 - 3 * i, 4, 7 + 3 * i, tint);
        for (int i = 0; i < 3; ++i) c.box (x - 7 + 5 * i, y - 3 * i, 3, 4, black);
    }
    else // metronome
    {
        c.line (x - 8, y + 8, x - 3, y - 8, tint);
        c.line (x + 7, y + 8, x + 2, y - 8, tint);
        c.box (x - 3, y - 8, 6, 1, tint);
        c.box (x - 8, y + 7, 16, 2, tint);
        c.line (x - 2, y + 6, x + 8, y - 8, tint);
        c.disc (x + 6, y - 5, 2, tint);
    }
}

// Fraction of a turn clockwise from twelve. A first-octant approximation
// keeps the error below a fifth of a pixel at the outer edge of the dial.
inline float dialTurn (int x, int y)
{
    const int a = std::abs (x), b = std::abs (y);
    if (!(a | b)) return 0;
    const float t = float (std::min (a, b)) / std::max (a, b);
    float q = t * (.125f + (1 - t) * (.03895f + .01055f * t));
    if (a > b) q = .25f - q;
    if (y > 0) q = .5f - q;
    return x < 0 ? -q : q;
}

// Cache the circular brushing and calibrated scale once per loaded library.
// For each repaint only the lit arc and needle depend on the parameter.
struct Encoder
{
    static constexpr int radius = 23;
    struct Pixel { Ink base; uint8_t angle, strength; };
    Pixel pixels[47][47] {};

    Encoder()
    {
        for (int j = -radius; j <= radius; ++j)
            for (int i = -radius; i <= radius; ++i)
            {
                const float r = std::sqrt (float (i * i + j * j));
                if (r > 23.4f) continue;
                const float a = dialTurn (i, j);
                const float q = a * (4.f / 3.f) + .5f;
                auto& p = pixels[j + radius][i + radius];
                // Blend across the lip and the two edges of the light pipe at
                // native resolution. Only the illuminated fraction changes later.
                const auto coverage = [] (float f) { return unsigned (256 * std::clamp (f, 0.f, 1.f)); };
                const int shine = int (92 + 72 * sinTurns (2 * a + .15f) + 18 * sinTurns (5 * a + .25f));
                const Ink cap = mix (0xff0b1023, 0xff818dbc, shine / 2 + 32 - j);
                const Ink lip = mix (0xff2d3063, 0xfff1fcff, unsigned (128 - j * 5 - i * 2));
                p.base = mix (cap, lip, coverage (r - 12.9f));
                p.base = mix (p.base, black, coverage (r - 14.9f));
                if (r > 17.5f && q >= 0 && q <= 1)
                {
                    p.angle = uint8_t (q * 254);
                    const float band = std::min (r - 17.5f, 21.7f - r);
                    const float tick = std::fabs (q * 20 - std::round (q * 20));
                    const bool mark = tick < .1f && r > 21;
                    p.base = mark ? steel : mix (black, 0xff393e64, coverage (band));
                    p.strength = mark ? 0 : uint8_t (std::max (coverage (band) * 255 / 256, 56u));
                }
            }
    }
};

[[gnu::noinline]] inline void encoder (Canvas c, int x, int y, float value, Ink tint)
{
    static const Encoder dial;
    const int end = int (value * 254);
    for (int j = 0; j < 47; ++j)
    {
        Ink* dst = c.px + (y - 23 + j) * width + x - 23;
        for (int i = 0; i < 47; ++i)
        {
            const auto p = dial.pixels[j][i];
            if (p.base)
                dst[i] = p.strength && p.angle <= end ? mix (p.base, tint, p.strength) : p.base;
        }
    }
    const float angle = (value - .5f) * .75f;
    const float dx = sinTurns (angle), dy = -sinTurns (angle + .25f);
    for (int i = 5; i <= 14; ++i)
        c.disc (x + int (std::round (i * dx)), y + int (std::round (i * dy)), 1, ink);
}

// A shallow illuminated column for the spectra, delay and sequence diagrams.
inline void column (Canvas c, int x, int y, int w, int h, Ink tint)
{
    for (int j = 0; j < h; ++j)
        c.box (x, y + j, w, 1, mix (tint, 0xff22184f, j * 219 / h));
    c.box (x, y, w, 2, mix (tint, ink, 173));
    for (int i = 5; i < h; i += 5) c.box (x, y + i, w, 1, 0xff11132f);
}

inline void stars (Canvas c, Rect r, int count)
{
    unsigned state = 9182;
    for (int i = 0; i < count; ++i)
    {
        state = state * 1664525 + 1013904223;
        const int x = r.x + 4 + (state >> 16) % (r.w - 8), y = r.y + 4 + (state & 65535) % (r.h - 8);
        if (i % 13 == 0)
        {
            c.box (x - 3, y, 7, 1, violet);
            c.box (x, y - 3, 1, 7, mauve);
        }
        c.box (x, y, 1, 1, i % 13 == 0 ? ink : i % 3 ? rule : soft);
    }
}
} // namespace mystik::sp16
