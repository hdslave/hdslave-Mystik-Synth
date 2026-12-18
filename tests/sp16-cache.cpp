// The ARM voice reuses its damping and time constants between strikes. Both are
// rounded with the host's FPSCR, so a value computed in one rounding mode must
// never be reused in another. A voice that changes mode between two strikes must
// hold the same coefficients as a fresh voice that only knew the second mode.
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#define private public
#include "voice.h"
#undef private

namespace
{
uint32_t bits (float f)
{
    uint32_t i;
    std::memcpy (&i, &f, sizeof i);
    return i;
}

// Flush-to-zero and default NaN, as DriftOS's audio thread runs with the plug-in's own setting.
void setRounding (unsigned saved, unsigned rounding)
{
    const unsigned mode = (saved & ~(15u << 22)) | (rounding << 22) | (3u << 24);
    asm volatile ("vmsr fpscr, %0" :: "r"(mode) : "memory");
}

bool same (const mystik::Voice& a, const mystik::Voice& b)
{
    bool ok = true;
    for (int i = 0; i < 4; ++i)
        ok &= bits (a.mr0[i]) == bits (b.mr0[i]) && bits (a.mr1[i]) == bits (b.mr1[i]);
    for (auto field : { &mystik::Voice::burstDecay, &mystik::Voice::bendDecay, &mystik::Voice::decayTau,
                        &mystik::Voice::glideCoef, &mystik::Voice::pressCoef, &mystik::Voice::driftCoef,
                        &mystik::Voice::capDrain, &mystik::Voice::historyCoef })
        ok &= bits (a.*field) == bits (b.*field);
    return ok;
}

mystik::Voice moved, fresh;
} // namespace

int main()
{
    unsigned saved;
    asm volatile ("vmrs %0, fpscr" : "=r"(saved));
    int compared = 0;
    for (unsigned rounding : { 1u, 2u, 3u })
        for (int body = 0; body < mystik::bodyCount; ++body)
        {
            mystik::VoiceKnobs k {};
            k.body = body;
            const mystik::Hit hit {};
            setRounding (saved, 0);
            moved = mystik::Voice {};
            moved.prepare (44100);
            moved.set (k);
            moved.strike (hit);
            setRounding (saved, rounding);
            moved.strike (hit); // the damping, from the same body, stroke and Ring
            moved.reset();      // the time constants, from the same rate, Decay and Glide
            fresh = mystik::Voice {};
            fresh.prepare (44100);
            fresh.set (k);
            fresh.strike (hit);
            const bool ok = same (moved, fresh);
            asm volatile ("vmsr fpscr, %0" :: "r"(saved) : "memory");
            if (! ok)
            {
                std::fprintf (stderr, "SP-16 caches: body %d kept round-to-nearest values in mode %u\n", body, rounding);
                return 1;
            }
            ++compared;
        }
    std::printf ("SP-16 caches: %d voices agree after a rounding-mode change\n", compared);
    {
        mystik::Voice v;
        v.prepare (44100);
        float out[64] {};
        v.run (out, 64);
        assert (v.skippedTicks > 0);
        v.reset();
        assert (v.skippedTicks == 0);
    }
    return 0;
}
