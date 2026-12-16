// Compare the ARM shortcuts with the unit sysroot, including half integers,
// negative zero and a host with a nondefault FPSCR rounding mode.
#include "dsp.h"
#include <cassert>
#include <cstdio>

static uint32_t bits (float f)
{
    uint32_t i;
    std::memcpy (&i, &f, sizeof i);
    return i;
}

int main()
{
    uint32_t original;
    asm volatile ("vmrs %0, fpscr" : "=r"(original));
    int checked = 0;
    for (unsigned i = 0; i < 4; ++i)
    {
        const unsigned mode = (original & ~(3u << 22)) | (i << 22) | (3u << 24);
        asm volatile ("vmsr fpscr, %0" :: "r"(mode) : "memory");
        auto check = [&] (float x) {
            volatile float v = x;
            assert (bits (mystik::roundIntegral (v)) == bits (std::rint (v)));
            if (x >= 0.f && x <= 100000000.f)
                assert (mystik::hitFrames (v) == std::lround (v));
            if (i == 0)
                assert (bits (mystik::sinTurnsNearest (v)) == bits (mystik::sinTurns (v)));
            if (x >= 0.f && x <= 32.f && ! std::signbit (x))
                assert (bits (mystik::wholeTurns (v)) == bits (std::floor (v)));
            ++checked;
        };
        check (-0.f);
        check (0.f);
        for (int k = -1024; k < 1024; ++k)
        {
            const float t = k + .5f;
            const double d = (k + 1024) * 8191. + 0.5;
            for (double at : { std::nextafter (d, -INFINITY), d, std::nextafter (d, INFINITY) })
            {
                assert (mystik::hitFrames (at) == std::lround (at));
                ++checked;
            }
            check (t);
            check (std::nextafter (t, -INFINITY));
            check (std::nextafter (t, INFINITY));
        }
        uint32_t seed = 0xdef;
        for (int k = 0; k < 40000; ++k)
        {
            seed = 1664525u * seed + 1013904223u;
            float x;
            std::memcpy (&x, &seed, sizeof x);
            if (std::isfinite (x)) check (x);
        }
    }
    asm volatile ("vmsr fpscr, %0" :: "r"(original) : "memory");
    std::printf ("%d ARM math cases passed across four rounding modes\n", checked);
}
