// The canvas, controls and encoder banks share the same layout and ids.
#pragma once
#include "bridge.h"
#include "canvas.h"

namespace mystik::sp16
{
enum Tab { Play, Steps, Skin, Osc, Gate, Fx, Mode, tabCount };
constexpr const char* titles[] = { "PLAY", "STEPS", "SKIN", "OSC", "GATE", "FX", "MODE" };
constexpr Id fields[][9] = {
    { P::body, P::scale, P::rate },
    {},
    { P::body, P::tune, P::source, P::position, P::ring, P::snap, P::bend, P::drift, P::human },
    { P::fmIndex, P::fmRatio, P::feedback, P::timbre, P::symmetry, P::bloom },
    { P::gateMode, P::resonance, P::strike, P::decay, P::open, P::hold, P::memory, P::accent, P::glide },
    { P::drive, P::crush, P::volume, P::echo, P::echoTime, P::repeats, P::absorb, P::space, P::spaceDecay },
    { P::rate, P::length, P::direction, P::swing, P::gate, P::scale, P::notes, P::rotate, P::seed },
    { P::density, P::mutate, P::accents, P::range, P::rule, P::curve, P::rhythm, P::seed, P::regenerate }
};
struct Pair { Id x, y; };
constexpr Pair axes[] = {
    { P::timbre, P::decay }, {}, { P::position, P::ring }, { P::fmIndex, P::timbre },
    { P::decay, P::resonance }, { P::echo, P::space }, { P::swing, P::gate }, { P::density, P::mutate }
};
constexpr Id lanes[] = { P::pitch1, P::trig1, P::stroke1, P::chance1 };
constexpr unsigned firstBank[] = { 0, 12, 1, 3, 4, 6, 8, 10 };
constexpr unsigned stepBank = firstBank[Steps];
constexpr unsigned banks = stepBank + steps;

inline bool bank (unsigned index, clap_remote_controls_page& r)
{
    if (index >= banks) return false;
    r = {};
    r.page_id = 100 + index;
    std::snprintf (r.section_name, sizeof r.section_name, "%s", index < stepBank ? "Mystik" : "Steps");
    auto& ids = r.param_ids;
    ids[6] = ids[7] = none;
    if (index >= stepBank)
    {
        const unsigned s = index - stepBank;
        std::snprintf (r.page_name, sizeof r.page_name, "Step %02u", s + 1);
        for (int i = 0; i < 4; ++i) ids[i] = lanes[i] + s;
        ids[4] = P::gate;
        ids[5] = P::swing;
    }
    else
    {
        constexpr const char* names[] = { "Play", "Skin", "Motion", "Osc", "Gate", "Feel",
                                          "Effects", "Space", "Clock", "Pattern", "Generate", "Rules" };
        constexpr unsigned group[] = { Play, Skin, Skin, Osc, Gate, Gate, Fx, Fx, Mode, Mode, Mode+1, Mode+1 };
        constexpr Id live[] = { P::timbre, P::decay, P::resonance, P::position, P::echo, P::volume };
        const auto g = group[index];
        std::snprintf (r.page_name, sizeof r.page_name, "%s", names[index]);
        for (int i = 0; i < 6; ++i)
            ids[i] = index == 0 ? live[i] : fields[g][i + (index == firstBank[g] ? 0 : 3)];
        if (index == 9) ids[0] = P::seqOn;
        if (index == 11) ids[5] = P::seqMode;
    }
    return true;
}

struct Panel
{
    Parameter* values;
    Telemetry& tel;
    std::atomic<bool> visible { false };
    unsigned interval = 1764, tail = 0; // audio side
    Reports queue;
    std::unique_ptr<Ink[]> pixels;
    int w = 0, h = 0;
    Tab tab = Play;
    bool generate = false, secondary = false;
    int step = 0, audition = -1;
    bool regen = false, changed = false;
    static constexpr unsigned animationOnly = 1;
    mutable std::atomic<bool> dirty { true }, animation { false };
    int lastPlace = -1; // UI thread, matches the retained pixels
    Id focus = P::timbre;
    enum Drag { Idle, Press, Card, XY, Keys } drag = Idle;
    int anchorX = 0, anchorY = 0;
    float origin = 0;
    bool moved = false, horizontal = false;

    Panel (Parameter* v, Telemetry& t) : values (v), tel (t) {}
    int group() const { return tab == Mode && generate ? Mode + 1 : tab; }
    unsigned current() const { return firstBank[group()] + (tab == Steps ? step : int (secondary)); }
    float val (Id id) const { return values[paramIndex (id)].load (std::memory_order_relaxed); }
    int num (Id id) const { return (int) val (id); }
    static const Param& info (Id id) { return paramTable[paramIndex (id)]; }
    float norm (Id id) const { const auto& p = info (id); return (val (id) - p.min) / (p.max - p.min); }
    void format (Id id, char (&s)[32]) const
    {
        formatParam (info (id), val (id), s, sizeof s, { val (P::tune), val (P::scale) });
    }

    Rect field (int i) const
    {
        if (tab == Play) return { 572, 48 + i * 56, 202, 51 };
        const int top = tab == Mode ? 96 : 48;
        const int dy = (285 - top) / (tab == Osc ? 2 : 3);
        return { 302 + (i % 3) * 159, top + (i / 3) * dy, 154, dy - 5 };
    }
    int fieldCount() const { return tab == Osc ? 6 : tab == Play ? 3 : 9; }
    Rect plot() const
    {
        if (tab == Play) return { 218, 48, 348, 163 };
        if (tab == Mode) return { 6, 139, 290, 141 };
        return { 6, 48, 290, 232 };
    }

    void edit (Id id, float value, int axis = 0)
    {
        value = clampParam (info (id), value);
        if (value == val (id) || ! queue.put (id, value, axis, values[paramIndex (id)])) return;
        changed = true;
    }
    void cancel()
    {
        queue.finish();
        drag = Idle;
        dirty = true;
    }
    void setTab (Tab t)
    {
        tab = t;
        secondary = false;
        focus = tab == Steps ? lanes[0] + step : axes[group()].x;
    }
    void pick (int s, bool sound)
    {
        step = s;
        if (sound) audition = step;
        if (tab == Steps) focus = P::pitch1 + step;
    }
    void capture (Id id, int y)
    {
        focus = id;
        drag = Card;
        anchorY = y;
        origin = val (id);
        moved = false;
    }
    void pad (int x, int y)
    {
        const auto a = axes[group()];
        const Rect r = plot().inset (12, 35);
        auto axis = [&] (Id id, float f, int i) {
            const auto& p = info (id);
            edit (id, p.min + (p.max - p.min) * std::clamp (f, 0.f, 1.f), i);
        };
        axis (a.x, float (x - r.x) / (r.w - 1), 0);
        axis (a.y, 1.f - float (y - r.y) / (r.h - 1), 1);
    }
    bool down (int x, int y)
    {
        cancel();
        drag = Press;
        anchorX = x;
        if (y < 44)
        {
            if (x >= 680) edit (P::seqOn, 1 - num (P::seqOn));
            else if (x >= 144 && x < 676) setTab (Tab ((x - 144) / 76));
            else if (x < 144) setTab (Play);
        }
        else if (tab == Steps)
        {
            if (x >= 72 && x < 776 && y >= 46 && y < 282)
            {
                pick ((x - 72) / 44, y < 82);
                if (y >= 82) capture (lanes[(y - 82) / 50] + step, y);
            }
        }
        else if (tab == Play && y >= 216 && x >= 6 && x < 774)
        {
            drag = Keys;
            pick ((x - 6) / 48, true);
        }
        else if (tab == Play && x < 216)
            audition = step;
        else if (tab == Mode && y < 94 && x >= 6 && x < 774)
            edit (P::seqMode, (x - 6) / 128);
        else if (tab == Mode && x < 298 && y < 139)
        {
            generate = x >= 151;
            setTab (Mode);
        }
        else if (plot().inset (12, 35).contains (x, y))
        {
            secondary = false;
            focus = axes[group()].x;
            drag = XY;
            pad (x, y);
        }
        else
            for (int i = 0; i < fieldCount(); ++i)
                if (field (i).contains (x, y))
                {
                    const Id id = fields[group()][i];
                    if (id == P::regenerate) regen = true;
                    else
                    {
                        secondary = i >= 6;
                        capture (id, y);
                    }
                    break;
                }
        return true;
    }
    bool touch (int phase, int x, int y)
    {
        if (! pixels || phase < 0 || phase > 2) return false;
        if (phase == SIXTEEN_TOUCH_DOWN && (x < 0 || x >= w || y < 0 || y >= h)) return false;
        x = std::clamp (x, 0, w - 1) * width / w;
        y = std::clamp (y, 0, h - 1) * height / h;
        if (phase == SIXTEEN_TOUCH_DOWN)
        {
            dirty = true;
            return down (x, y);
        }
        if (drag == Idle) return false;
        dirty = true;
        if (drag == XY) pad (x, y);
        if (drag == Keys && y >= 216 && x >= 6 && x < 774 && (x - 6) / 48 != step)
            pick ((x - 6) / 48, true);
        if (drag == Card)
        {
            const auto& p = info (focus);
            // Horizontal travel also reaches both ends from a top or bottom row.
            const int dx = x - anchorX, dy = anchorY - y;
            // Lock the axis once. Jitter along a diagonal must not reverse a drag.
            if (!moved && std::max (std::abs (dx), std::abs (dy)) >= 4)
            {
                horizontal = std::abs (dx) > std::abs (dy);
                moved = true;
            }
            if (moved)
            {
                const float speed = p.kind == Kind::choice ? 1.f / 14.f : (p.max - p.min) / 138.f;
                edit (focus, origin + (horizontal ? dx : dy) * speed);
            }
            else if (phase == SIXTEEN_TOUCH_UP && p.kind == Kind::choice)
                edit (focus, origin == p.max ? p.min : origin + 1);
        }
        if (phase == SIXTEEN_TOUCH_UP) cancel();
        return true;
    }
    bool turn (int delta)
    {
        if (! pixels || ! delta || drag != Idle) return false;
        delta = std::clamp (delta, -10000, 10000);
        if (tab == Steps || tab == Play) pick ((step + delta % steps + steps) % steps, false);
        else
        {
            const auto& p = info (focus);
            edit (focus, val (focus) + delta * (p.kind == Kind::continuous ? (p.max - p.min) / 500.f : 1.f));
            queue.finish();
        }
        dirty = true;
        return true;
    }

    void draw (Canvas c, int place) const;
    void performance (Canvas c, int place, bool keys) const;
    void pattern (Canvas c, int place, bool headerOnly = false) const;
    void graph (Canvas c) const;
    uint32_t paint (const sixteen_screen_surface_t& s, bool force, sixteen_screen_rect_t* rect, uint32_t max);
};
} // namespace mystik::sp16

#include "draw.h"
