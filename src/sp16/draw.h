#pragma once
#include "orbit.h"

namespace mystik::sp16
{
inline void Panel::draw (Canvas c, int place) const
{
    c.box (0, 0, width, height, black);
    using namespace hdui::art;
    for (int y = 0; y < 25; ++y)
        for (int x = 0; x < 132; ++x)
            c.px[(y + 9) * width + 6 + x] = logoPalette[logo[y][x]];
    for (int i = 0; i <= tabCount; ++i)
    {
        const bool seq = i == tabCount, on = seq && num (P::seqOn), hi = tab == i;
        const int x = seq ? 680 : 144 + 76 * i;
        for (int j = 0; j < 38; ++j)
        {
            const int u = x + (37 - j) / 4;
            const Ink face = hi ? mix (0xffeaff9a, acid, 52 + 5 * j) :
                             on ? mix (0xff283738, 0xff0b1721, j * 6) :
                                  mix (0xff302f55, 0xff0f122a, j * 6);
            const Ink rim = hi ? ink : on ? acid : steel;
            c.box (u, j + 3, seq ? 90 : 73, 1, !j ? rim : j == 37 ? mix (face, black, 110) : face);
            if (j > 0 && j < 37) c.box (u, j + 3, 1, 1, mix (rim, face, 174));
            if (hi && j > 22)
                for (int z = 0; z < 3; ++z)
                    c.box (u + 56 + z * 5 + (37 - j) / 3, j + 3, 2, 1, 0xff94cd28);
        }
        if (seq)
        {
            lamp (c, 699, 21, on ? acid : dim);
            c.text (711, 16, on ? "SEQ ON" : "SEQ OFF", on ? acid : soft);
        }
        else c.center (x + 40, 16, titles[i], hi ? black : 0xffdcdefa);
    }
    if (tab == Steps) return pattern (c, place);
    if (tab == Play) performance (c, place, true);
    if (tab == Mode)
    {
        for (int i = 0; i < 6; ++i)
        {
            const int x = 6 + i * 128;
            const bool selected = i == num (P::seqMode);
            plate (c, { x, 48, 124, 42 }, selected ? 0xffe0d7ff : rule, selected ? mauve : panel,
                   selected ? ink : steel);
            const Ink tint = selected ? black : 0xffae8bff;
            for (int j = 0; j < 6; ++j)
            {
                constexpr int shapes[] = { 0x2a, 0x25, 0x16, 0x1d, 0x2f, 0x35 };
                const int h = i == 4 ? 16 - j * 2 : (shapes[i] >> j) & 1 ? 14 : 5;
                c.box (x + 10 + j * 3, 76 - h, 2, h, tint);
            }
            c.center (x + 74, 63, seqModeChoices[i], selected ? black : ink);
        }
        for (int i = 0; i < 2; ++i)
        {
            const int x = 6 + 147 * i;
            plate (c, { x, 96, 143, 38 }, generate == i ? plum : tile, panel, generate == i ? lilac : rule);
            if (generate == i) c.box (x + 9, 131, 125, 2, acid);
            c.center (x + 71, 109, i ? "GENERATE" : "TIMING", generate == i ? acid : soft);
        }
    }
    graph (c);
    for (int i = 0; i < fieldCount(); ++i)
    {
        const Rect r = field (i);
        const Id id = fields[group()][i];
        const auto& p = info (id);
        const bool selected = focus == id && (tab != Play || drag == Card);
        constexpr Ink accents[] = { cyan, lilac, pink };
        const Ink color = selected ? acid : accents[tab == Play ? i : i / 3];
        const bool press = id == P::regenerate;
        const int y = r.y + r.h / 2;
        if (press)
        {
            plate (c, r, 0xffeabaff, mauve, ink);
            plate (c, { r.x + 11, y - 10, 21, 21 }, tile, black, steel, 4);
            for (int j : { -5, 0, 5 })
                for (int k : { -5, 0, 5 }) if ((!j) == (!k)) c.disc (r.x + 21 + j, y + k, 1, ink);
            c.center (r.x + 91, y - 6, "REGENERATE", black);
            continue;
        }
        // Pick up the bank color in the faceplate and its top bevel.
        plate (c, r, selected ? 0xff44386d : mix (0xff1a1d39, color, 33),
               selected ? 0xff201936 : mix (0xff0d0d20, color, 9),
               selected ? acid : mix (steel, color, 85));
        char s[32];
        format (id, s);
        if (tab == Play)
        {
            plate (c, { r.x + 8, y - 16, 32, 32 }, black, mix (black, color, 37), mix (rule, color, 60));
            badge (c, r.x + 24, y, i, color);
            const Size size = Canvas::measure (s, Value) <= 86 ? Value : Label;
            c.text (r.x + 45, y - 6, p.name, color);
            c.right (r.x + r.w - 25, y - (size == Value ? 8 : 6), s, ink, size);
            rocker (c, r.x + r.w - 13, y, color);
            continue;
        }
        if (selected) c.box (r.x + 1, r.y + 7, 3, r.h - 14, acid);
        const bool choice = p.kind == Kind::choice;
        const int dy = tab == Osc ? 6 : 0;
        c.text (r.x + 9, y - 20 - dy, p.name, color);
        c.text (r.x + 9, y + dy, s, ink, Canvas::measure (s, Value) > (choice ? 138 : 88) ? Label : Value);
        if (choice)
            rocker (c, r.x + r.w - 16, y - 15 - dy, color);
        else
        {
            encoder (c, r.x + r.w - 29, y - 1, norm (id), color);
            if (tab == Osc)
            {
                const int count = int (norm (id) * 26 + .5f);
                for (int j = 0; j < 26; ++j)
                    c.box (r.x + 11 + j * 5, r.y + r.h - 14, 4, 4, j < count ? color : rule);
            }
        }
    }
}

inline void Panel::performance (Canvas c, int place, bool keys) const
{
    const float light = std::clamp (tel.light.load (std::memory_order_relaxed), 0.f, 1.f);
    static const Orbit orbit (c);
    static constexpr Orbit::Lamps lamps;
    Ink bands[256];
    for (int i = 0; i < steps; ++i)
    {
        const int t = num (P::trig1 + i);
        const bool live = place == i, picked = step == i;
        const Ink tint = live ? acid : t ? triggerInk (t) : 0xff373653;
        std::copy_n (lamps.shades[live || picked][live ? 4 : t], 16, bands + 16 * i);
        if (!keys) continue;
        const int x = 6 + i * 48 + (i % 4 == 0);
        const int u = 29 + i * 48;
        const Rect r { x, 217, 46 - (i % 4 == 0) - (i % 4 == 3), 63 };
        plate (c, r, live ? 0xffedffa8 : mix (panel, tint, picked ? 112 : t ? 70 : 18),
               live ? acid : mix (black, tint, picked ? 48 : 17),
               live || picked ? ink : t ? mix (steel, tint, 180) : rule);
        const Ink strip = live ? black : tint;
        c.box (u - 15, 221, 30, 7, live ? acid : mix (black, tint, 56));
        c.box (u - 14, 222, 28, 5, live ? black : mix (black, tint, 112));
        c.box (u - 13, 223, 26, 3, strip);
        if (t && !live) c.box (u - 11, 223, 22, 1, mix (ink, strip, 90));
        char s[16];
        std::snprintf (s, sizeof s, "%02d", i + 1);
        c.center (u, 232, s, live ? black : t || picked ? ink : dim, Value);
        c.center (u, 259, strokeChoices[num (P::stroke1 + i)], live ? black : t ? tint : dim, Small);
        if (picked) c.box (u - 16, 276, 32, 3, live ? black : ink);
    }
    orbit.paint (c, bands, light, step);
    char s[48];
    std::snprintf (s, sizeof s, "%s   /   %02d", seqModeChoices[num (P::seqMode)], step + 1);
    c.box (49, 196, 120, 15, black);
    c.center (109, 199, s, ink, Small);
}

inline void Panel::pattern (Canvas c, int place, bool headerOnly) const
{
    const int len = num (P::seqMode) == SeqMode::rhythm ? rhythmLength (num (P::rhythm)) : num (P::length);
    constexpr const char* names[] = { "Pitch", "Trig", "Stroke", "Chance" };
    constexpr const char* trigs[] = { "-", "Hit", "Acc", "Slide", "A+S" };
    constexpr Ink laneColors[] = { lilac, pink, amber, cyan };
    if (! headerOnly)
    {
        c.text (9, 58, "PLAY", acid);
        for (int j = 0; j < 4; ++j)
        {
            const int y = 82 + j * 50;
            plate (c, { 4, y, 64, 47 }, mix (panel, laneColors[j], 42), panel, rule, 3);
            c.box (5, y + 6, 2, 35, laneColors[j]);
            c.center (37, y + 18, names[j], laneColors[j]);
        }
    }
    for (int i = 0; i < steps; ++i)
    {
        const int x = 72 + i * 44;
        const int mid = x + 21;
        const int t = num (P::trig1 + i);
        char s[32];
        std::snprintf (s, sizeof s, "%02d", i + 1);
        const bool picked = i == step, playing = i == place;
        const Ink tint = t ? triggerInk (t) : steel;
        const Ink head = playing ? acid : picked ? lilac : i / 4 % 2 ? rule : tile;
        plate (c, { x, 46, 42, 34 }, mix (head, ink, picked || playing ? 114 : 22),
               picked || playing ? head : panel, picked || playing ? ink : steel, 4);
        c.center (mid, 56, s, playing || picked ? black : i < len ? ink : dim);
        if (i < len) c.box (mid - 13, 73, 26, 3, playing ? black : picked ? ink : tint);
        if (i && !(i % 4)) c.box (x - 2, 53, 1, headerOnly ? 27 : 218, steel);
        if (headerOnly) continue;
        for (int j = 0; j < 4; ++j)
        {
            const int y = 82 + j * 50;
            const auto id = lanes[j] + i;
            const Ink back = picked ? rule : mix (i / 4 % 2 ? 0xff171930 : bg, laneColors[j], 14);
            c.box (x, y, 42, 47, back);
            c.box (x, y, 42, 1, picked ? lilac : mix (back, steel, 80));
            if (j == 0)
            {
                format (id, s);
                // Cents and the full note name stay on the first encoder. Strip only a signed cents tail
                // (digits then 'c'); a negative octave's own '-' (C-1) is part of the name.
                {
                    const size_t len = std::strlen (s);
                    if (len > 1 && s[len - 1] == 'c')
                    {
                        size_t at = len - 1;
                        while (at > 0 && s[at - 1] >= '0' && s[at - 1] <= '9') --at;
                        if (at > 0 && (s[at - 1] == '+' || s[at - 1] == '-')) s[at - 1] = '\0';
                    }
                }
                const int shift = (num (id) * 17) / 21;
                c.box (x + 3, y + 32, 36, 5, black);
                c.box (mid, y + 29, 1, 11, dim);
                c.box (mid + std::min (shift, 0), y + 33, std::abs (shift), 3, violet);
                c.disc (mid + shift, y + 34, 3, lilac);
                c.box (mid + shift, y + 33, 1, 3, ink);
                c.center (mid, y + 9, s, ink);
            }
            if (j == 1)
            {
                plate (c, { x + 2, y + 4, 38, 39 }, t ? mix (tint, ink, 95) : black,
                       t ? mix (tint, black, 30) : panel, t ? ink : rule, 4);
                c.center (mid, y + 18, trigs[t], t ? bg : dim);
            }
            if (j == 2)
            {
                // A tiny stroke silhouette remains visible below a fingertip on the trigger row.
                constexpr int strokes[][9] = {
                    { 9,5,7,4,5,3,4,2,1 }, { 4,10,7,9,2,1,1,1,1 }, { 1,4,7,9,10,8,5,3,1 },
                    { 3,7,9,4,1,1,1,1,1 }, { 2,4,3,2,3,2,1,1,1 }, { 8,5,2,1,10,7,5,3,1 },
                    { 9,2,8,2,7,2,6,2,5 }, { 1,2,4,5,7,8,8,8,7 }
                };
                const int stroke = num (id);
                for (int k = 0; k < 9; ++k)
                {
                    const int h = strokes[stroke][k];
                    c.box (mid - 13 + 3 * k, y + 19 - h, 2, h, t ? laneColors[j] : dim);
                }
                c.center (mid, y + 27, strokeChoices[stroke], t ? ink : soft, Small);
            }
            if (j == 3)
            {
                const int percent = int (std::round (100 * val (id)));
                std::snprintf (s, sizeof s, "%d", percent);
                c.box (x + 4, y + 31, 35, 6, black);
                const int lit = int (35 * val (id));
                c.box (x + 4, y + 31, lit, 6, 0xff187a9a);
                c.box (x + 4, y + 31, lit, 4, cyan);
                c.box (x + 4, y + 31, lit, 1, ice);
                for (int k = 1; k < 6; ++k) c.box (x + 3 + k * 6, y + 31, 1, 6, black);
                c.center (mid, y + 13, s, ink);
            }
            if (focus == id) c.box (x, y + 45, 42, 2, acid);
        }
    }
}

inline void Panel::graph (Canvas c) const
{
    const auto a = axes[group()];
    const Rect f = plot(), r = f.inset (12, 35);
    const int x1 = r.x + r.w - 1, y1 = r.y + r.h - 1, mid = r.y + r.h / 2;
    const int u = r.x + int (norm (a.x) * (r.w - 1));
    const int v = y1 - int (norm (a.y) * (r.h - 1));
    const float light = std::clamp (tel.light.load (std::memory_order_relaxed), 0.f, 1.f);
    plate (c, f, 0xff1d2c48, 0xff1b1436, steel);
    c.fill (r.inset (-2, -2), black);
    if (tab == Play)
    {
        static const Horizon horizon (c, r);
        horizon.draw (c, r.x, r.y);
    }
    else
    {
        for (int i = 0; i < r.h; ++i)
            c.box (r.x, r.y + i, r.w, 1, mix (0xff080b20, plum, i * 165 / r.h));
        for (int i = 1; i < 8; ++i) c.box (r.x + (r.w - 1) * i / 8, r.y, 1, r.h, tile);
        for (int j = 1; j < 4; ++j) c.box (r.x, r.y + (r.h - 1) * j / 4, r.w, 1, 0xff2b2b56);
        if (tab == Osc || tab == Fx) stars (c, r, 75);
    }
    char s[32];
    auto caption = [&] (int y, Id id, const char* axis, Ink tint) {
        plate (c, { r.x, y - 4, 20, 19 }, mix (ink, tint, 154), tint, ink, 3);
        c.center (r.x + 10, y, axis, black);
        c.text (r.x + 29, y, info (id).name, ink);
        format (id, s);
        c.right (x1, y, s, tint);
    };
    caption (f.y + 11, a.y, "Y", cyan);
    caption (y1 + 13, a.x, "X", acid);
    if (tab == Play)
    {
        // The latest 1024 samples of the dry voice, preserving narrow transients.
        const uint32_t state = tel.scopeState.load (std::memory_order_acquire);
        const auto start = (state & (Telemetry::scopeSize - 1)) - 1024u;
        const int missing = 1024 - std::min (1024, int (state >> 16));
        float samples[1024], peak = .12f;
        std::fill_n (samples, missing, 0.f);
        for (int j = missing; j < 1024; ++j)
        {
            const float sample = tel.scope[(start + j) % Telemetry::scopeSize].load (std::memory_order_relaxed);
            samples[j] = std::isfinite (sample) ? sample : 0.f; // the trace's integer heights need a finite peak
            peak = std::max (peak, std::fabs (samples[j]));
        }
        const float gain = (r.h / 2 - 4) / peak;
        int last = mid;
        for (int i = 0; i < r.w; ++i)
        {
            float lo = peak, hi = -peak;
            for (int j = i * 1024 / r.w; j < (i + 1) * 1024 / r.w; ++j)
            {
                const float sample = samples[j];
                lo = std::min (lo, sample), hi = std::max (hi, sample);
            }
            const int top = mid - int (hi * gain);
            const int bottom = mid - int (lo * gain);
            const int y0 = std::min (top, last), y2 = std::max (bottom, last);
            const int x = r.x + i;
            c.box (x, y0 - 3, 1, y2 - y0 + 7, 0xff175279);
            c.box (x, y0 - 1, 1, y2 - y0 + 3, 0xff45ecec);
            c.box (x, y0, 1, y2 - y0 + 1, ice);
            last = (top + bottom) / 2;
        }
    }
    else if (tab == Skin)
    {
        const auto& b = bodies[num (P::body)];
        for (int i = 0; i < 8; ++i)
        {
            const float gain = b.centre[i] + (b.edge[i] - b.centre[i]) * val (P::position);
            const int x = r.x + 6 + 32 * i, h = int (std::clamp (gain, 0.f, 1.f) * (r.h - 32));
            const Ink tint = mix (mix (cyan, mauve, 36 * i), pink, unsigned (val (P::ring) * 76));
            const int top = y1 - h - 24;
            column (c, x + 3, top, 22, h + 1, tint);
            c.box (x + 3, top - 5, 22, 1, tint);
            std::snprintf (s, sizeof s, "%.1f", b.ratio[i]);
            c.center (x + 14, y1 - 15, s, soft, Small);
        }
    }
    else if (tab == Osc)
    {
        const float bloom = val (P::bloom) * light, index = val (P::fmIndex) * (1 + 2 * bloom);
        const float depth = std::min (1.f, val (P::timbre) + bloom), bias = val (P::symmetry) * .25f;
        const float pm = std::min (6 * index * index, 8.f) / float (2 * M_PI);
        const float fold = (1 + 11 * depth * depth) / float (2 * M_PI);
        const float amount = std::min (1.f, 20 * (depth + std::fabs (val (P::symmetry))));
        int last = mid;
        for (int i = 0; i < r.w; ++i)
        {
            const float ph = float (i) / (r.w - 1);
            float y = sinTurns (ph + pm * sinTurns (ph * ratioValues[num (P::fmRatio)]));
            y += amount * (sinTurns (fold * y + bias) - sinTurns (bias) - y);
            const int pt = mid - int (std::clamp (y * .73f, -1.f, 1.f) * (r.h / 2 - 4));
            const int top = std::min (pt, last), h = std::abs (pt - last) + 1;
            const Ink tint = ph < .5f ? mix (cyan, lilac, unsigned (ph * 512)) :
                                        mix (lilac, pink, unsigned ((ph - .5f) * 512));
            const int x = r.x + i;
            for (int k = 1; k <= 6; ++k)
                c.box (x, mid + (pt - mid) * (7 - k) / 7, 1, 1, mix (tint, panel, k * 31));
            c.box (x, top - 3, 1, h + 6, mix (tint, plum, 165));
            c.box (x, top - 1, 1, h + 2, tint);
            c.box (x, top, 1, h, ink);
            last = pt;
        }
    }
    else if (tab == Gate)
    {
        const auto circuit = gateCircuit (val (P::gateMode), val (P::resonance));
        const auto g = gateResponse (ldrOhms (std::max ({ light, openLight (val (P::open)), .002f })), circuit);
        int last = 0;
        static constexpr int gateFreqCount = 266;
        struct GateFreqs
        {
            double hz[gateFreqCount];
            GateFreqs()
            {
                for (int i = 0; i < gateFreqCount; ++i)
                    hz[i] = 20 * std::pow (1000., double (i) / (gateFreqCount - 1));
            }
        };
        static const GateFreqs gateFreqs;
        for (int i = 0; i < r.w; ++i)
        {
            const double hz = r.w == gateFreqCount ? gateFreqs.hz[i] : 20 * std::pow (1000., double (i) / (r.w - 1));
            const int y = r.y + int (std::clamp ((12 - gateDb (g, hz)) / 60., 0., 1.) * (r.h - 22));
            const Ink tint = mix (pink, amber, i * 256 / r.w);
            const int x = r.x + i;
            // Fade towards the frequency scale, leaving the trace at full brightness.
            const int depth = y1 - y - 20;
            for (int band = 0; band < 16; ++band)
            {
                const int start = band * depth / 16, end = (band + 1) * depth / 16;
                const int strength = (i % 4 ? 122 : 105) - band * 6;
                c.box (x, y + start, 1, end - start, mix (panel, tint, strength));
            }
            if (i)
            {
                const int top = std::min (last, y), h = std::abs (last - y) + 1;
                c.box (x, top, 1, h + 4, tint);
                c.box (x, top, 1, h + 1, ink);
            }
            last = y;
        }
        c.text (r.x + 3, y1 - 19, "20 Hz", soft, Small);
        c.center (r.x + r.w / 3, y1 - 19, "200", soft, Small);
        c.center (r.x + 2 * r.w / 3, y1 - 19, "2k", soft, Small);
        c.right (x1 - 3, y1 - 19, "20 kHz", soft, Small);
    }
    else if (tab == Fx)
    {
        float level = val (P::echo);
        for (int i = 0; i < 10; ++i)
        {
            const int h = int (std::sqrt (level) * (r.h - 30));
            const int x = r.x + 12 + i * 25;
            const Ink tint = i % 2 ? pink : cyan;
            column (c, x, y1 - 23 - h, 16, h + 1, tint);
            for (int j = 1; j <= 4; ++j)
            {
                const int tail = h / (1 + j);
                c.box (x + 16 + 2 * j, y1 - 23 - tail, 1, tail, mix (tint, plum, j * 40));
            }
            level *= val (P::repeats);
        }
        format (P::echoTime, s);
        c.text (r.x + 4, y1 - 16, "PING PONG", soft, Small);
        c.right (x1 - 4, y1 - 16, s, ink, Small);
    }
    else
    {
        const int mode = num (P::seqMode);
        const int length = mode == SeqMode::rhythm ? rhythmLength (num (P::rhythm)) : num (P::length);
        const int pulses = int (std::round (val (P::density) * length));
        const bool bounce = mode == SeqMode::bounce;
        const int hits = bounce ? 2 + int (std::lround (val (P::density) * 14)) : length;
        const int place = tel.place.load (std::memory_order_relaxed);
        for (int i = 0; i < hits; ++i)
        {
            const int x = r.x + i * r.w / hits, w = r.w / hits - 3;
            bool on = num (P::trig1 + i) != 0;
            if (mode == SeqMode::euclid) on = (i * pulses) % length < pulses;
            if (mode == SeqMode::rhythm) on = rhythmStroke (num (P::rhythm), i) >= 0;
            if (mode == SeqMode::turing) on = (tel.turing.load() >> i) & 1;
            if (mode == SeqMode::automaton) on = (tel.cells.load() >> i) & 1;
            // Bounce shows force by hit. Its clock still runs over Length steps.
            const int h = bounce ? int (std::pow (bounceRatio (val (P::curve)), .6f * i) * 52) :
                          on ? 38 : 5;
            const Ink tint = mode == SeqMode::pattern ? triggerInk (num (P::trig1 + i)) :
                             mix (cyan, pink, 255 * i / hits);
            column (c, x + 2, y1 - h - 7, w, h, !bounce && place == i ? acid : on || bounce ? tint : steel);
        }
        if (place >= 0 && place < length)
            c.box (r.x + place * r.w / length + 2, y1 - 4, r.w / length - 3, 3, acid);
    }
    for (int x = r.x; x <= x1; x += 5)
    {
        c.box (x, v + 1, 2, 1, black);
        c.box (x, v, 2, 1, cyan);
    }
    for (int y = r.y; y <= y1; y += 5)
    {
        c.box (u + 1, y, 1, 2, black);
        c.box (u, y, 1, 2, acid);
    }
    c.disc (u, v, 11, black);
    c.disc (u, v, 10, 0xff50622f);
    c.disc (u, v, 9, acid);
    c.disc (u, v, 7, 0xff697e39);
    c.disc (u, v, 6, black);
    c.disc (u, v, 3, cyan);
    c.disc (u, v, 2, ink);
}

// Draw at native resolution in one scratch surface allocated only while open.
// Compare against the retained host pixels, touching neither row padding nor
// unchanged spans. A single union fits even a host offering one dirty slot.
inline uint32_t Panel::paint (const sixteen_screen_surface_t& s, bool force, sixteen_screen_rect_t* rect, uint32_t max)
{
    if (! pixels || ! rect || ! max || ! s.pixels || ! w || ! h || w > width || h > height || w != s.width || h != s.height || s.stride < w)
        return 0;
    // A parameter edit always wins over a coincident animation. The audio
    // thread never reads the active tab or the retained UI pixels.
    const bool tick = animation.exchange (false, std::memory_order_acquire);
    const bool full = dirty.exchange (false, std::memory_order_acquire) || force;
    if (!full && !tick) return 0;
    const int place = tel.place.load (std::memory_order_relaxed);
    const Canvas c { pixels.get() };
    Rect area { 0, 0, width, height };
    if (full) draw (c, place);
    else if (tab == Steps)
    {
        if (lastPlace == place) return 0;
        pattern (c, place, true);
        area = { 72, 46, 704, 34 };
    }
    else if (tab == Skin || tab == Fx) return 0;
    else
    {
        graph (c);
        area = plot();
        if (tab == Play)
        {
            const bool keys = lastPlace != place;
            performance (c, place, keys);
            area = keys ? Rect { 6, 48, 768, 232 } : Rect { 6, 48, 560, 163 };
        }
    }
    lastPlace = place;
    // Reduced surfaces sample from the same retained native frame.
    if (w != width || h != height) area = { 0, 0, w, h };
    int left = w, right = 0, top = h, bottom = 0;
    Ink scaled[width];
    for (int y = area.y; y < area.y + area.h; ++y)
    {
        const Ink* row = pixels.get() + y * height / h * width;
        if (w != width)
        {
            for (int x = 0; x < w; ++x) scaled[x] = row[x * width / w];
            row = scaled;
        }
        Ink* dest = s.pixels + y * s.stride;
        int a = area.x, b = a + area.w;
        if (! force)
        {
            if (! std::memcmp (dest + a, row + a, sizeof (Ink) * area.w)) continue;
            while (a < b && dest[a] == row[a]) ++a;
            while (b > a && dest[b - 1] == row[b - 1]) --b;
        }
        std::copy (row + a, row + b, dest + a);
        left = std::min (a, left), right = std::max (b, right);
        top = std::min (y, top), bottom = y + 1;
    }
    if (bottom <= top) return 0;
    *rect = { int16_t (left), int16_t (top), uint16_t (right - left), uint16_t (bottom - top) };
    return 1;
}
} // namespace mystik::sp16
