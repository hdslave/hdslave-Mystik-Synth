// PLAY's fixed artwork is generated once, on first display. The waveform,
// activity, enamel and sixteen step lights are still drawn from live data.
#pragma once
#include "finish.h"
#include "smiley.h"

namespace mystik::sp16
{
template<int W, int H> struct Backdrop
{
    Ink data[H][W];
    void capture (Canvas c, int x, int y)
    {
        for (int i = 0; i < H; ++i) std::copy_n (c.px + (y + i) * width + x, W, data[i]);
    }
    void draw (Canvas c, int x, int y) const
    {
        for (int i = 0; i < H; ++i) std::copy_n (data[i], W, c.px + (y + i) * width + x);
    }
};

constexpr Ink triggerInk (int t)
{
    constexpr Ink colors[] = { dim, lilac, pink, cyan, acid };
    return colors[t];
}

struct Orbit : Backdrop<206, 163>
{
    static constexpr int cx = 109, cy = 122;
    // Share the lamp gradients between all instances and all sixteen steps.
    struct Lamps
    {
        Ink shades[2][5][16] {};
        constexpr Lamps()
        {
            for (int bright = 0; bright < 2; ++bright)
                for (int t = 0; t < 5; ++t)
                {
                    const Ink tint = t ? triggerInk (t) : 0xff373653;
                    const int shine = bright ? 37 : t ? 29 : 7;
                    for (int k = 0; k < 16; ++k)
                        shades[bright][t][k] = k <= 10 ? mix (black, tint, k * 256 / 10) :
                            mix (tint, ink, (k - 10) * shine);
                }
        }
    };

    [[gnu::cold]] explicit Orbit (Canvas c)
    {
        for (int i = 0; i < 163; ++i)
        {
            const int d = std::abs (i - 89);
            const Ink sky = mix (black, 0xff431f96, 240 - d * 5 / 2);
            c.box (6, 48 + i, 206, 1, mix (sky, 0xfffb4db3, 16000 / (95 + d * d)));
        }
        stars (c, { 7, 48, 204, 83 }, 91);
        // The grid fades towards the bottom of the plate. Blend its sloping
        // lines over adjacent pixels so the rays meet at a quiet horizon.
        for (int y = 0; y <= 72; ++y)
        {
            const int j = y + 138;
            const Ink floor = mix (0xff341354, black, std::min (y * 6, 256));
            const Ink tint = mix (0xffb258fa, 0xff172361, y * 3);
            const bool cross = y == 1 || y == 4 || y == 9 || y == 17 || y == 29 || y == 46 || y == 69;
            c.box (6, j, 206, 1, cross ? tint : floor);
            if (cross) continue;
            for (int i = -11; i <= 11; ++i)
            {
                const int u = cx * 4 + i * (36 + y * 2);
                const int x = u / 4;
                if (x < 6 || x >= 211) continue;
                const int k = (u % 4) * 64;
                c.box (x, j, 1, 1, mix (tint, floor, k));
                c.box (x + 1, j, 1, 1, mix (floor, tint, k));
            }
        }
        for (int j = 48; j < 211; ++j)
        {
            auto* row = c.px + j * width;
            for (int x = 0; x < 24; ++x)
            {
                row[6 + x] = mix (black, row[6 + x], 26 + 10 * x);
                row[211 - x] = mix (black, row[211 - x], 26 + 10 * x);
            }
        }
        // A deep, uninterrupted well separates the face and the sixteen lamps.
        for (int y = -74; y <= 74; ++y)
            for (int x = -74; x <= 74; ++x)
            {
                const float r = std::sqrt (float (x * x + y * y));
                if (r >= 74.5f || r <= smiley::radius) continue;
                auto& pixel = c.px[(cy + y) * width + cx + x];
                const Ink rim = mix (0xff4eaedd, lilac, (x + 74) * 256 / 148);
                const int shine = std::max (0, 200 - std::abs (2 * x + y) * 5);
                const Ink metal = mix (rim, ink, shine);
                const auto fade = [] (float u) { return unsigned (std::clamp (u, 0.f, 1.f) * 256); };
                Ink base = 0xff060619;
                if (r > 71) base = mix (black, metal, fade (1.3f - std::fabs (r - 72.45f)) * (90 - y) / 164);
                pixel = mix (pixel, base, fade (74.5f - r));
            }
        capture (c, 6, 48);
    }

    void paint (Canvas c, const Ink (&colors)[256], float light, int step) const
    {
        draw (c, 6, 48);
        const unsigned dimming = unsigned ((1.f - std::sqrt (light)) * 256);
        const auto* src = smiley::pixels;
        int row = cy - smiley::radius;
        for (int w : smiley::halfWidth)
        {
            auto* pixel = c.px + row++ * width + cx - w;
            for (int i = 0; i <= 2 * w; ++i)
            {
                const Ink a = *src++;
                const unsigned loss = (a >> 24) * dimming >> 8;
                pixel[i] = loss ? mix (a, bg, loss) : a | 0xff000000;
            }
        }

        // Four rotations of the same arc mask, advancing four steps each time.
        auto* center = c.px + cy * width + cx;
        for (const auto& p : smiley::quarter)
        {
            const int a = p.x - p.y * width, b = p.y + p.x * width;
            center[a] = colors[p.index];
            center[b] = colors[p.index + 64];
            center[-a] = colors[p.index + 128];
            center[-b] = colors[(p.index + 192) & 255];
        }

        // Keep the selected step visible on lit lamps and rests alike.
        const float turn = step / 16.f;
        const int x = cx + int (std::round (65 * sinTurns (turn)));
        const int y = cy - int (std::round (65 * sinTurns (turn + .25f)));
        for (int j = -4; j <= 4; ++j)
            for (int i = -4; i <= 4; ++i)
            {
                const int d = i * i + j * j;
                auto& pixel = c.px[(y + j) * width + x + i];
                if (d < 20) pixel = d < 8 ? mix (black, ink, std::min (256, (8 - d) * 53)) :
                                            mix (pixel, black, std::min (256, (20 - d) * 32));
            }
    }
};

// Low, receding wire contours frame the real dry signal, including when idle.
struct Horizon : Backdrop<324, 93>
{
    [[gnu::cold]] Horizon (Canvas c, Rect r)
    {
        for (int j = 0; j < r.h; ++j)
        {
            const int d = std::abs (j - 48);
            const Ink sky = mix (0xff060b25, 0xff361666, 242 - d * 5);
            c.box (r.x, r.y + j, r.w, 1, mix (sky, 0xffb62794, 15800 / (130 + d * d)));
        }
        stars (c, { r.x, r.y, r.w, 42 }, 44);
        int previous[324];
        for (int layer = 0; layer < 12; ++layer)
        {
            const Ink edge = mix (0xffc45ac2, 0xff29439c, layer * 23);
            const Ink field = mix (0xff42155d, 0xff050e29, layer * 22);
            const Ink link = mix (field, edge, 145);
            int last = 0;
            for (int j = 0; j < r.w; ++j)
            {
                const float u = (j - 162) / 162.f;
                const float t = layer * .052f;
                const float wave = sinTurns (u * 1.5f - t) * 9 + sinTurns (u * 3 + t) * 4;
                const int y = std::clamp (int (58 + 5 * layer - u * u * 20 + wave * .86f), 2, r.h - 1);
                const int x = r.x + j;
                const int top = r.y + y;
                c.box (x, top, 1, r.h - y, field);
                if (j) c.line (x - 1, last, x, top, edge);
                last = top;
                if (layer && j % 16 == 2) c.line (x, top, x, previous[j], link);
                previous[j] = top;
            }
        }
        for (int i = 1; i < 8; ++i)
        {
            int x = r.x + i * (r.w - 1) / 8;
            for (int j = 0; j < r.h; j += 4) c.box (x, r.y + j, 1, 1, steel);
        }
        capture (c, r.x, r.y);
    }
};
} // namespace mystik::sp16
