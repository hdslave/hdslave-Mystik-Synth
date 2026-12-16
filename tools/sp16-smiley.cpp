// Original PLAY artwork. Build this tool on the development machine, never on the audio thread.
// c++ -std=c++17 -O2 tools/sp16-smiley.cpp -o build/smiley && build/smiley > src/sp16/smiley.h
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <vector>

namespace
{
struct Color { double r, g, b, pulse = 0; };
Color rgb (unsigned v) { return { double (v >> 16), double (v >> 8 & 255), double (v & 255) }; }
double unit (double v) { return std::clamp (v, 0., 1.); }
double sq (double v) { return v * v; }
Color blend (Color a, Color b, double t)
{
    t = unit (t);
    return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t,
             a.pulse + (b.pulse - a.pulse) * t };
}
struct Stop { double at; unsigned color; };
Color ramp (double x, std::initializer_list<Stop> stops)
{
    Stop a = *stops.begin();
    for (auto p = stops.begin() + 1; p < stops.end(); ++p)
    {
        if (x <= p->at) return blend (rgb (a.color), rgb (p->color), (x - a.at) / (p->at - a.at));
        a = *p;
    }
    return rgb (a.color);
}

// Reflected soft boxes wrap around the silver ball. Keep the highlights
// above the eyes and at the sides, leaving the middle in soft shadow.
Color chrome (double x, double y, double r)
{
    const double z = std::sqrt (std::max (0., 1 - r * r));
    const double u = 2 * z * x, v = 2 * z * y, w = 2 * z * z - 1;
    const double h = v + .16 * u + .29 * w;
    Color c = ramp (h, {
        {-1.08,0x192333}, {-.99,0x566479}, {-.91,0xb9c7d7}, {-.88,0xffffff},
        {-.834,0xe7f0fb}, {-.69,0x8293aa}, {-.41,0x465368}, {-.17,0x212c3c},
        {.12,0x0b101a}, {.28,0x0a0e16}, {.46,0x1c2532}, {.69,0x475265},
        {.83,0x8391a5}, {1.04,0xcad4dd}
    });
    // A diffused ceiling keeps the centre free of sharp reflections.
    const Color ceiling = ramp (w - .095 * u, {
        {-.4,0xffffff}, {-.19,0xf1f7ff}, {-.06,0xc5d1e0},
        {.09,0x7d8ba0}, {.31,0x3e5067}, {.54,0x242e40}, {.89,0x111925}
    });
    const double t = unit ((w + .38) * 2.6);
    c = blend (c, ceiling, unit ((-v - .35) * 2.3) * t * t * (3 - 2 * t));
    // A low bounce from the floor folds underneath the ball.
    if (h > 0)
    {
        const double low = w - .12 * u;
        const Color floor = ramp (low, {
            {-1.1,0x4f6079}, {-.92,0x0b101d}, {-.78,0x566170}, {-.71,0xd6e9fc},
            {-.635,0xffffff}, {-.51,0x99abbe}, {-.34,0x47546b}, {.04,0x1e2839},
            {.48,0x0d121c}, {1.,0x06090f}
        });
        c = blend (c, floor, .95 * unit (h * 1.6));
    }
    const auto strip = [] (double a, double b)
    {
        return std::exp (-sq (sq (a)) - sq (sq (b)));
    };
    const double tilt = u + .24 * v;
    c = blend (c, rgb (0xffffff), .91 * strip ((tilt + .978) / .082, (v + .57) / .245));
    c = blend (c, rgb (0xf1faff), .66 * strip ((tilt + .83) / .02, (v + .69) / .204));
    c = blend (c, rgb (0xdff4ff), .81 * strip ((tilt + .86) / .11, (v + .01) / .5) * unit (-3 * w));
    c = blend (c, rgb (0xf7fcff), .86 * strip ((tilt - .778) / .062, (v + .13) / .36) * unit (-4 * w));
    c = blend (c, rgb (0xbbcee5), .78 * strip ((u - .24 * v - .69) / .061, (v - .28) / .45) * unit (-5 * w));
    const double rim = .5 + .5 * std::cos (std::atan2 (y, x) * 3 + .38);
    c = blend (c, rgb (0x0a111f), .68 * unit ((r - .932) * 28));
    return blend (c, blend (rgb (0x8292a5), rgb (0xf6ffff), rim), (r - .969) * 46);
}

// Use the 160 x 126 faceplate coordinates and the original eyes from tools/rave_art.py.
// Flatten each cubic once, before sampling the disc.
struct Point { double x, y; };
struct Shape
{
    std::vector<Point> points;
    explicit Shape (Point start) : points { start } {}

    void cubic (Point b, Point c, Point d)
    {
        const auto a = points.back();
        constexpr int segments = 32;
        for (int i = 1; i <= segments; ++i)
        {
            const double t = double (i) / segments, u = 1 - t;
            const double p = u * u * u, q = 3 * u * u * t, r = 3 * u * t * t, s = t * t * t;
            points.push_back ({ p * a.x + q * b.x + r * c.x + s * d.x,
                                p * a.y + q * b.y + r * c.y + s * d.y });
        }
    }

    bool contains (double x, double y) const
    {
        bool inside = false;
        for (size_t i = 1; i < points.size(); ++i)
        {
            const Point a = points[i - 1], b = points[i];
            if ((a.y > y) != (b.y > y) && x < a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y))
                inside = !inside;
        }
        return inside;
    }
};

struct Smiley
{
    Shape left { {66,45} }, right { {83,43} }, grin { {0,23.6} };
    Smiley()
    {
        left.cubic ({69,43}, {72,49}, {72,53});
        left.cubic ({74,60}, {72,65}, {70,64});
        left.cubic ({67,63}, {65,51}, {66,45});
        right.cubic ({86,40}, {90,48}, {90,54});
        right.cubic ({91,60}, {89,62}, {87,61});
        right.cubic ({84,59}, {82,48}, {83,43});

        // Draw one side in the smile's own coordinates. Horizontal tangents
        // at the centre keep the two halves continuous after reflection.
        grin.cubic ({8.42,23.6}, {15.85,16.85}, {20.26,6.12});
        grin.cubic ({20.45,5.66}, {20.29,5.38}, {19.84,5.21});
        grin.cubic ({17.41,4.29}, {16.15,2.4}, {15.82,.36});
        grin.cubic ({15.77,.05}, {15.94,0}, {16.12,.18});
        grin.cubic ({18.72,2.78}, {23.65,2.78}, {26.65,.18});
        grin.cubic ({26.85,.007}, {27.02,.04}, {26.98,.29});
        grin.cubic ({26.59,2.73}, {25.44,4.38}, {23.77,5.21});
        grin.cubic ({23.19,5.5}, {22.96,5.79}, {22.81,6.35});
        grin.cubic ({19.03,20.46}, {10.15,31.97}, {0,31.97});
        grin.points.push_back (grin.points.front());
    }

    Color enamel (Color base, double x, double y) const
    {
        constexpr Color lime { 201, 255, 20, 66 }, shadow { 88, 130, 12, 31 };
        if (left.contains (x, y) || right.contains (x, y)) return lime;
        if (left.contains (x, y - 1) || right.contains (x, y - 1)) return shadow;
        // The original corners run from (53,65) to (106,55).
        x -= 79.5;
        y -= 60;
        const double length = std::hypot (53., 10.);
        const double u = std::abs (53 * x - 10 * y) / length;
        const double v = (10 * x + 53 * y) / length;
        if (grin.contains (u, v)) return lime;
        // Taper the shadow into the tips to keep their silhouette clean.
        return grin.contains (u, v - .68 * unit (v / 5)) ? shadow : base;
    }
};

Color sample (double x, double y)
{
    static const Smiley face;
    constexpr double radius = 54;
    const double r = std::hypot (x, y);
    Color c = rgb (0x060619);
    if (r <= radius)
    {
        c = chrome (x / radius, y / radius, r / radius);
        const double u = 79.5 + x * 34 / radius, v = 65 + y * 34 / radius;
        c = face.enamel (c, u, v);
    }
    struct Glint { double x, y, size; };
    for (auto star : { Glint { -38, -31, 11 }, Glint { 41, 28, 7 } })
    {
        const double a = std::abs (x - star.x), b = std::abs (y - star.y);
        c = blend (c, rgb (0xe7f5ff), .73 * std::exp (-(a * a + b * b) / 16));
        if ((a + .63) * (b + .63) < star.size * .63) c = rgb (0xffffff);
    }
    return c;
}
}
int main()
{
    constexpr int n = 16, radius = 57;
    std::puts ("// Generated by tools/sp16-smiley.cpp. Top byte controls the enamel's response to light.\n"
               "#pragma once\n#include <cstdint>\nnamespace mystik::sp16::smiley\n{");
    std::printf ("inline constexpr int radius = %d;\n", radius);
    std::puts ("inline constexpr uint8_t halfWidth[] = {");
    for (int y = -radius; y <= radius; ++y)
        std::printf ("%d,", int (std::sqrt (radius * radius - y * y)));
    std::puts ("\n};\ninline constexpr uint32_t pixels[] = {");
    for (int y = -radius; y <= radius; ++y)
    {
        const int w = int (std::sqrt (radius * radius - y * y));
        for (int x = -w; x <= w; ++x)
        {
            Color sum {};
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i)
                {
                    const Color c = sample (x + (i + .5) / n - .5, y + (j + .5) / n - .5);
                    sum.r += c.r; sum.g += c.g; sum.b += c.b; sum.pulse += c.pulse;
                }
            auto byte = [] (double v) { return unsigned (std::lround (v / (n * n))); };
            std::printf ("0x%02x%02x%02x%02x,", byte (sum.pulse), byte (sum.r), byte (sum.g), byte (sum.b));
            if ((x + w) % 10 == 9 || x == w) std::puts ("");
        }
    }
    std::puts ("};\n");
    // One quadrant, excluding the right axis. Rotating these samples about
    // the centre fills the whole ring, with each axis drawn exactly once.
    std::puts ("inline constexpr struct { uint8_t x, y, index; } quarter[] = {");
    // The sampler looks up one of 16 shades per step. Values 1 through 10
    // blend from the well to the lamp color, then 11 through 15 add shine.
    const double radians = std::acos (-1.) / 8;
    int emitted = 0;
    for (int y = 1; y <= 71; ++y)
        for (int x = 0; x <= 71; ++x)
        {
            const double t = std::atan2 (x, y) / radians;
            const int step = int (t + .5);
            const double r = std::hypot (x, y);
            const double side = std::abs (t - step) * (r * radians) - 9.3;
            const double edge = std::abs (r - 65) - 3.1;
            const double depth = 1.9 - std::min (0., std::max (side, edge))
                                   - std::hypot (std::max (side,0.), std::max (edge,0.));
            if (depth <= -.5) continue;
            const double gloss = unit ((r - 66.3) / 1.9);
            const double light = unit (depth + .5) * (.72 + .28 * unit ((r - 60.4) / 3.1)
                                + .5 * gloss * unit ((70 - r) / 1.15));
            const int shade = int (std::round (10 * light));
            assert (step >= 0 && step <= 4 && shade >= 0 && shade < 16);
            if (!shade) continue;
            std::printf ("{%d,%d,%d},", x, y, 16 * step + shade);
            if (++emitted % 10 == 0) std::puts ("");
        }
    std::puts ("\n};\n} // namespace mystik::sp16::smiley");
}
