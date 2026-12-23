// Mystik's effects, after the voice at the host's rate: Drive, Crush, a ping-pong Echo with Absorb and a DC blocker in
// its loop, Space (a spring-like tank), Volume and a soft ceiling. Each one costs nothing while it is off, and Echo and
// Space stop working once their loops have gone quiet.
#pragma once

#include "dsp.h"
#include "params.h"

#include <vector>

namespace mystik
{
struct FxKnobs
{
    float drive = 0, crush = 0, echo = 0.12f, repeats = 0.4f, absorb = 0.45f, space = 0.18f, spaceDecay = 0.5f, volume = 0.7f;
    int echoTime = 7;
};

class Effects
{
public:
    void prepare (double hostRate)
    {
        rate = (float) hostRate;
#if defined(MYSTIK_SP16) && defined(__arm__)
        coefficientsValid = false;
#endif
        const size_t n = lineLength (hostRate);
        if (echoL.size() != n)
            echoL.assign (n, 0.0f), echoR.assign (n, 0.0f); // new lines: all silence
        mask = (uint32_t) n - 1;
        // The tank's lines: 37.1 and 41.7 ms (never in step), each under a power of two.
        springLength[0] = std::max (1, (int) std::lround (0.0371 * hostRate));
        springLength[1] = std::max (1, (int) std::lround (0.0417 * hostRate));
        size_t m = 1;
        while ((int) m <= springLength[1] + 2)
            m <<= 1;
        for (auto& line : spring)
            line.assign (m, 0.0f);
        springMask = (uint32_t) m - 1;
        dcCoef = 1.0f - 2.0f * (float) M_PI * 8.0f / rate;
        loopHp = 1.0f - 2.0f * (float) M_PI * 20.0f / rate;
        springHp = onePoleCoeff (2.0f * (float) M_PI * 150.0f / rate);
        springLp = onePoleCoeff (2.0f * (float) M_PI * 5500.0f / rate);
        reset();
    }

    // The echo's line: at least 2.6 s, a power of two for a masked wrap.
    static size_t lineLength (double hostRate)
    {
        size_t n = 1;
        while ((double) n < 2.6 * hostRate)
            n <<= 1;
        return n;
    }
    // An Echo Time in frames, held to what the line takes.
    static double echoFrames (int time, double bpm, double hostRate, uint32_t lineMask)
    {
        const double beats = echoTimeBeats[std::max (0, std::min (time, 11))];
        return std::min ((double) lineMask - 4.0, std::max (1.0, beats * 60.0 / std::max (1.0, bpm) * hostRate));
    }

    // Back to silence. It may come many times at once (Melodee's All Sound Off is sent on all 16 channels), so it costs
    // nothing when there is nothing to clear: the tank's lines are cleared only if they hold something, and the echo's
    // (up to 2 MiB) are not cleared at all: places not written since count as silence when read (echoWritten).
    void reset()
    {
        if (springQuiet <= springMask) // ringing (once quiet for a line's length they are all zeros)
            for (auto& line : spring)
                std::fill (line.begin(), line.end(), 0.0f);
        for (int k = 0; k < 8; ++k)
            apEven[k] = apOdd[k] = v2 { 0.0f, 0.0f };
        echoWritten = 0;
        write = springWrite = 0;
        echoQuiet = springQuiet = 1u << 30;
        absorbL = absorbR = hpInL = hpInR = hpOutL = hpOutR = 0.0f;
#if defined(MYSTIK_SP16) && defined(__arm__)
        hpState = 0.0f;
        lpState = v2 { 0.0f, 0.0f };
#else
        hpState = lpState = v2 { 0.0f, 0.0f };
#endif
        dcIn = dcOut = 0.0f;
        held = 0.0f, holdPhase = 1.0f;
        delay = -1.0f;
    }

    void set (const FxKnobs& k)
    {
#if defined(MYSTIK_SP16) && defined(__arm__)
        // Volume automation can arrive every frame. The expensive powers,
        // sqrt and tempo division depend only on their own knobs, rate and mode.
        const bool nearest = neonMode();
        const bool reuse = nearest && coefficientsValid;
        const bool driveChanged = !reuse || knobs.drive != k.drive;
        const bool crushChanged = !reuse || knobs.crush != k.crush;
        const bool absorbChanged = !reuse || knobs.absorb != k.absorb;
        const bool timeChanged = !reuse || knobs.echoTime != k.echoTime || delay == -1.0f;
        coefficientsValid = nearest;
#endif
        knobs = k;
#if defined(MYSTIK_SP16) && defined(__arm__)
        if (driveChanged)
        {
            driveGain = 1.0f + 7.0f * k.drive * k.drive;
            driveMakeup = 1.0f / std::sqrt (driveGain);
        }
#else
        driveGain = 1.0f + 7.0f * k.drive * k.drive;
        driveMakeup = 1.0f / std::sqrt (driveGain);
#endif
#if defined(MYSTIK_SP16) && defined(__arm__)
        if (crushChanged)
#endif
        {
            crushStep = std::pow (1500.0f / rate, k.crush);
            crushLevels = std::exp2 (16.0f - 13.0f * k.crush);
        }
        feedback = 1.05f * k.repeats;
#if defined(MYSTIK_SP16) && defined(__arm__)
        if (absorbChanged)
#endif
            absorbCoef = onePoleCoeff (2.0f * (float) M_PI * 14000.0f * std::pow (600.0f / 14000.0f, k.absorb) / rate);
        springFeedback = 0.35f + 0.57f * k.spaceDecay;
        volumeGain = k.volume * k.volume * 1.4f;
#if defined(MYSTIK_SP16) && defined(__arm__)
        if (timeChanged)
#endif
            retime();
    }

    void tempo (double bpm)
    {
        if (bpm != tempoBpm)
            tempoBpm = bpm, retime();
    }

    // In: the voice in `left` (`silentIn`: all zeros). Out: both sides.
    void process (float* left, float* right, uint32_t frames, bool silentIn)
    {
#ifdef MYSTIK_SP16
        if (silentIn && dcOut == 0.f && dcIn == 0.f)
        {
            // Crush precedes Echo and Space. A bypassed latch must not
            // replay an old strike, even while the delays are running.
            if (knobs.crush <= 0.f) held = 0.f;
            if (echoQuiet > mask && springQuiet > springMask &&
                (knobs.crush <= 0.f || advanceSilentCrush (frames)))
            {
                if (right) clearAudio (right, frames);
                return;
            }
        }
#else
        // Nothing in, nothing left ringing (and no Crush, whose hold keeps time): silence at no cost.
        if (silentIn && dcOut == 0.0f && dcIn == 0.0f && echoQuiet > mask && springQuiet > springMask && knobs.crush <= 0.0f)
        {
            if (right != nullptr)
                std::memset (right, 0, sizeof (float) * frames);
            return;
        }
#endif
        // The fold's bias leaves DC: an 8 Hz high-pass first (its tail ends, exactly, under -200 dB).
#ifdef MYSTIK_SP16
        // Crush off but still holding a sample: it lets go at the exact sample the sound falls silent, whatever the
        // host's blocks, so turning Crush on after a tail never replays it. While sound goes on it keeps the sample, as
        // the original does. (Up to sp16.14 it let go only at the start of a whole silent block: after a tail that
        // ended inside a 64-frame block, Crush turned on at the next block replayed it, and with 1-frame blocks not.)
        if (knobs.crush <= 0.0f && (held != 0.0f || std::signbit (held)))
            for (uint32_t i = 0; i < frames; ++i)
            {
                const float x = left[i];
                const float y = x - dcIn + dcCoef * dcOut;
                dcOut = (x == 0.0f && std::fabs (y) < 1e-10f) ? 0.0f : y;
                dcIn = x;
                left[i] = dcOut;
                if (x == 0.0f && dcOut == 0.0f) held = 0.0f;
            }
        else
#endif
        for (uint32_t i = 0; i < frames; ++i)
        {
            const float x = left[i];
            const float y = x - dcIn + dcCoef * dcOut;
            dcOut = (x == 0.0f && std::fabs (y) < 1e-10f) ? 0.0f : y; // sample by sample, whatever the block
            dcIn = x;
            left[i] = dcOut;
        }
        if (knobs.drive > 0.0f)
            for (uint32_t i = 0; i < frames; ++i)
                left[i] = tanhFast (left[i] * driveGain) * driveMakeup;
        if (knobs.crush > 0.0f)
            for (uint32_t i = 0; i < frames; ++i)
            {
#ifdef MYSTIK_SP16
                if (advanceCrush())
                {
#else
                holdPhase += crushStep;
                if (holdPhase >= 1.0f)
                {
                    holdPhase -= wholeTurns (holdPhase);
#endif
                    held = roundIntegral (left[i] * crushLevels) / crushLevels;
                }
                left[i] = held;
            }
        // Echo and Space make the two sides; without them the right side is the left.
        const bool echoOn = ! (knobs.echo <= 0.0f && echoQuiet > mask), tankOn = ! (knobs.space <= 0.0f && springQuiet > springMask);
        if (! echoOn && ! tankOn)
        {
#if defined(MYSTIK_SP16) && defined(__arm__)
            if (right)
            {
                for (uint32_t i = 0; i < frames; ++i)
                    right[i] = left[i] = ceiling (left[i] * volumeGain);
                return;
            }
#endif
            for (uint32_t i = 0; i < frames; ++i)
                left[i] = ceiling (left[i] * volumeGain);
            if (right != nullptr)
                std::memcpy (right, left, sizeof (float) * frames);
            return;
        }
        if (right != nullptr)
        {
#if defined(MYSTIK_SP16) && defined(__arm__)
            copyAudio (right, left, frames);
#else
            std::memcpy (right, left, sizeof (float) * frames);
#endif
            if (echoOn) echo (left, right, frames);
            if (tankOn) tank (left, right, frames);
            for (uint32_t i = 0; i < frames; ++i)
                left[i] = ceiling (left[i] * volumeGain), right[i] = ceiling (right[i] * volumeGain);
            return;
        }
        // A mono host: the right side is worked out in scratch and left behind.
        for (uint32_t at = 0; at < frames; at += scratchSize)
        {
            const uint32_t n = std::min<uint32_t> (scratchSize, frames - at);
            std::memcpy (scratch, left + at, sizeof (float) * n);
            if (echoOn) echo (left + at, scratch, n);
            if (tankOn) tank (left + at, scratch, n);
            for (uint32_t i = 0; i < n; ++i)
                left[at + i] = ceiling (left[at + i] * volumeGain);
        }
    }

    // All sound off: the tails go too. The knobs and the tempo survive a panic, but one of them may have
    // landed in the panic's own block, before a set() could take it: so where reset()'s -1 delay (a prepare)
    // snaps at the next retime as it always did, a panic's -2 waits — the snap to the set time happens at the
    // echo's first sounding sample, by when both stand as they now are.
    void silence() { reset(); delay = -2.0f; }
    // A choke: the drum stops at once, so the DC blocker's memory of it goes too (or it would thump on); echoes ring on.
    void cut() { dcIn = dcOut = 0.0f; }
#ifndef MYSTIK_SP16
    // How long the effects ring at most once the drum has stopped, down to -100 dB: 0 with Echo and Space off, endless
    // with Repeats at which a repeat may come back as loud as it was. The echo's repeats run on into Space.
    static double tailSeconds (const FxKnobs& k, double bpm, double hostRate)
    {
        const auto passes = [] (double gain, double decades) { return gain > 1e-5 ? std::ceil (decades / -std::log10 (gain)) : 0.0; };
        double seconds = 0.0;
        if (k.echo > 0.0f)
        {
            // A repeat every Echo Time, each under the last by the loop's gain (its filters take more). The line holds no
            // more than full scale, and Volume adds up to 3 dB.
            const double gain = 1.05 * k.repeats;
            if (gain >= 1.0)
                return INFINITY;
            seconds += echoFrames (k.echoTime, bpm, hostRate, (uint32_t) lineLength (hostRate) - 1) / hostRate * (1.0 + passes (gain, 5.2));
        }
        if (k.space > 0.0f)
        {
            // A pass is the longer line and its allpasses; a steady tone may have built up in the loop to 1 / (1 - gain).
            const double gain = 0.35 + 0.57 * k.spaceDecay;
            seconds += (0.0417 + 70.0 / hostRate) * (1.0 + passes (gain, 5.2 - std::log10 (1.0 - gain)));
        }
        return seconds;
    }

    // The host ran nothing for a while (Engine::slept): what stood still in the DC blocker, Crush, the echo and the tank
    // is gone, as after a reset, but the knobs, the echo's time and Crush's clock stay as they are.
    [[gnu::cold, gnu::noinline]] void forget()
    {
        dcIn = dcOut = held = 0.0f;
        echoWritten = 0, echoQuiet = 1u << 30, repeatDue = 0;
        absorbL = absorbR = hpInL = hpInR = hpOutL = hpOutR = 0.0f;
        if (springQuiet <= springMask)
            for (auto& line : spring)
                std::fill (line.begin(), line.end(), 0.0f);
        springQuiet = 1u << 30;
        for (int k = 0; k < 8; ++k)
            apEven[k] = apOdd[k] = v2 { 0.0f, 0.0f };
        hpState = lpState = v2 { 0.0f, 0.0f };
    }

    // After a block of `frames`: whether a repeat that can be heard (over -100 dB, where the host's idle gate listens) is
    // still on its way round the echo. A loop that only runs in silence (Volume or Echo down) has none. Outside the
    // loop, and only with the song stopped (playing, the host runs the drum anyway): it looks through what the block
    // wrote, each place of which comes back one delay later. What it has not looked at, or knew at another level or
    // delay, counts as heard.
    bool repeatToCome (uint32_t frames, bool playing)
    {
        const float level = knobs.echo * knobs.echo * volumeGain;
        const uint32_t whole = (uint32_t) std::max (delay, echoTarget) + 2;
        if (playing || level != heardLevel || echoTarget != heardTarget)
        {
            heardLevel = level, heardTarget = echoTarget, repeatDue = whole;
            if (playing) return false;
        }
        else
            repeatDue -= std::min (repeatDue, frames);
        if (echoQuiet > mask)
            return false;
        float peak = 0.0f;
        for (uint32_t i = 1, n = std::min (frames, echoWritten); i <= n; ++i)
            peak = std::max (peak, std::max (std::fabs (echoL[(write - i) & mask]), std::fabs (echoR[(write - i) & mask])));
        if (peak * level > 1e-5f)
            repeatDue = whole;
        return repeatDue > 0 && level > 1e-5f;
    }
#else
    bool delayPending() const
    {
        // Wait through the audible gap, including a moving, interpolated
        // read head. The backing ring can be much longer than this delay.
        return (knobs.echo > 0.f && echoQuiet <= uint32_t (std::max (delay, echoTarget)) + 2)
               || (knobs.space > 0.f && springQuiet <= springMask);
    }
#endif

private:
#ifdef MYSTIK_SP16
    // Preserve the free-running sample clock without processing silent
    // data through the effects. A nonzero latch still has output to play.
    [[gnu::noinline]] bool advanceSilentCrush (uint32_t frames)
    {
        if (held != 0.f || std::signbit (held)) return false;
        for (uint32_t i = 0; i < frames; ++i)
            advanceCrush();
        return true;
    }

    bool advanceCrush()
    {
        holdPhase += crushStep;
        if (holdPhase < 1.f) return false;
        holdPhase -= wholeTurns (holdPhase);
        return true;
    }
#endif

    // The echo's loop: exactly linear below 0.75 (a repeat is not squeezed), then a tanh knee toward 1 (Repeats over
    // 100 % runs away into it, held).
    static float softClip (float y)
    {
        const float a = std::fabs (y);
        return a <= 0.75f ? y : std::copysign (0.75f + 0.25f * tanhFast ((a - 0.75f) * 4.0f), y);
    }

    // Linear below 0.9, then rounds off toward 1.
    static float ceiling (float y)
    {
        const float a = std::fabs (y);
        return a <= 0.9f ? y : std::copysign (0.9f + 0.1f * tanhFast ((a - 0.9f) * 10.0f), y);
    }

    void retime()
    {
        echoTarget = (float) echoFrames (knobs.echoTime, tempoBpm, rate, mask);
        if (delay == -1.0f) // a prepare's reset: the set time whole at once (a panic's -2 waits, see silence())
            delay = echoTarget;
    }

    void echo (float* left, float* right, uint32_t frames)
    {
        const float mix = knobs.echo * knobs.echo;
        for (uint32_t i = 0; i < frames; ++i)
        {
            const float x = left[i];
            // Quiet in and out for a whole line's length: everything in it is silence; stop until sound comes.
            if (x == 0.0f && echoQuiet > mask)
                continue;
            if (delay < 0.0f) // the first sounding sample after a panic: the set time whole (see silence())
                delay = echoTarget;
            delay += (echoTarget - delay) * 0.0005f; // a tape's glide to a new time
            const float back = (float) write - delay;
#if defined(MYSTIK_SP16) && defined(__arm__)
            // The echo line is at most 2^20 samples. Correct truncation
            // only for a negative fractional position before the wrap.
            const float truncated = (float) (int32_t) back;
            const float floorBack = truncated > back ? truncated - 1.0f : truncated;
#else
            const float floorBack = std::floor (back);
#endif
            const uint32_t at = (uint32_t) (int32_t) floorBack & mask;
            const uint32_t next = (at + 1) & mask;
            const float frac = back - floorBack;
            // A place not written since the lines last fell silent (or a reset) still holds that older sound: it
            // reads as the silence a cleared line would give, so the lines are never cleared in bulk.
            const bool written = ((write - 1u - at) & mask) < echoWritten, writtenNext = ((write - 1u - next) & mask) < echoWritten;
            const float l0 = written ? echoL[at] : 0.0f, l1 = writtenNext ? echoL[next] : 0.0f;
            const float r0 = written ? echoR[at] : 0.0f, r1 = writtenNext ? echoR[next] : 0.0f;
            const float tl = l0 + (l1 - l0) * frac;
            const float tr = r0 + (r1 - r0) * frac;
            absorbL += (tl - absorbL) * absorbCoef;
            absorbR += (tr - absorbR) * absorbCoef;
            // A 20 Hz high-pass in the loop (one pole, under unity at every frequency): DC (a hit's offset, the soft
            // clip's) and sub-bass die away round it at any Repeats, where they built up for ever over 95 %.
            const float hpL = loopHp * (hpOutL + absorbL - hpInL), hpR = loopHp * (hpOutR + absorbR - hpInR);
            hpInL = absorbL, hpInR = absorbR, hpOutL = hpL, hpOutR = hpR;
            // Ping-pong: the dry sound enters on the left, each side feeds the other.
            const uint32_t into = write;
            echoL[into] = softClip (x + feedback * hpR);
            echoR[into] = softClip (feedback * hpL);
            write = (write + 1) & mask;
            if (echoWritten <= mask)
                ++echoWritten;
            left[i] = x + mix * tl;
            right[i] = x + mix * tr;
#if defined(MYSTIK_SP16) && defined(__arm__)
            // VFPv3 can test the silence threshold directly. The maximum
            // itself is unused, and a loud input settles the test at once.
            echoQuiet = std::fabs (x) < 1e-6f && std::fabs (tl) < 1e-6f && std::fabs (tr) < 1e-6f ? echoQuiet + 1 : 0;
#else
            echoQuiet = std::fmax (std::fabs (x), std::fmax (std::fabs (tl), std::fabs (tr))) < 1e-6f ? echoQuiet + 1 : 0;
#endif
            if (echoQuiet <= mask)
                continue;
            // Quiet for a whole line's length: exactly silent from here. The tail just ended: what it left in the lines
            // (all under -120 dB) counts as unwritten from now. Quiet before this sample too: the lines read as all
            // zeros, so only this sample's own write is undone.
            if (echoQuiet == mask + 1)
                echoWritten = 0;
            else
                echoL[into] = echoR[into] = 0.0f;
            absorbL = absorbR = hpInL = hpInR = hpOutL = hpOutR = 0.0f;
        }
    }

#if defined(MYSTIK_SP16) && defined(__arm__)
    [[gnu::cold, gnu::noinline]] static v2 scalarStages (v2* slot, v2 s)
    {
        for (int k = 0; k < 8; ++k)
        {
            const v2 old = slot[k];
            const v2 v = s - 0.62f * old;
            s = 0.62f * v + old;
            slot[k] = v;
        }
        return s;
    }
#endif

    // Space: per side a feedback delay through eight stretched allpasses (H = (a + z^-2) / (1 + a z^-2), one multiply
    // each in lattice form): their dispersion smears each echo into a chirp, as a spring does. A high-pass at 150 Hz in,
    // a low-pass at 5.5 kHz in the loop. Left and right run as the two lanes of one vector.
    void tank (float* left, float* right, uint32_t frames)
    {
        const float mix = knobs.space * knobs.space * 1.6f;
        constexpr float coefficient = 0.62f;
#if defined(MYSTIK_SP16) && defined(__arm__)
        const bool vectorMode = neonMode();
        for (uint32_t i = 0; i < frames; ++i)
        {
            const float dryL = left[i], dryR = right[i];
            const float x = 0.5f * (dryL + dryR);
            if (x == 0.0f && springQuiet > springMask)
                continue;
            hpState += (x - hpState) * springHp;
            const float hpOut = x - hpState;
            v2* const slot = (springWrite & 1u) ? apOdd : apEven;
            const uint32_t at = springWrite;
            v2 tap;
            if (__builtin_expect (vectorMode, 1))
            {
                v2 s = vmla_n_f32 (vdup_n_f32 (hpOut), lpState, springFeedback);
                for (int k = 0; k < 8; ++k)
                {
                    const v2 old = slot[k];
                    const v2 v = vmls_n_f32 (s, old, coefficient);
                    s = vmla_n_f32 (old, v, coefficient);
                    slot[k] = v;
                }
                spring[0][at] = vget_lane_f32 (s, 0);
                spring[1][at] = vget_lane_f32 (s, 1);
                tap = vset_lane_f32 (spring[1][(at - (uint32_t) springLength[1]) & springMask],
                                     vdup_n_f32 (spring[0][(at - (uint32_t) springLength[0]) & springMask]), 1);
                lpState = vmla_n_f32 (lpState, vsub_f32 (tap, lpState), springLp);
                left[i] = dryL + mix * vget_lane_f32 (tap, 0);
                right[i] = dryR + mix * vget_lane_f32 (tap, 1);
            }
            else
            {
                v2 s = vdup_n_f32 (hpOut) + vdup_n_f32 (springFeedback) * lpState;
                s = scalarStages (slot, s);
                spring[0][at] = s[0];
                spring[1][at] = s[1];
                tap = v2 { spring[0][(at - (uint32_t) springLength[0]) & springMask], spring[1][(at - (uint32_t) springLength[1]) & springMask] };
                lpState += (tap - lpState) * vdup_n_f32 (springLp);
                left[i] = dryL + mix * tap[0];
                right[i] = dryR + mix * tap[1];
            }
            springWrite = (springWrite + 1) & springMask;
            const bool quiet = std::fabs (x) < 1e-6f && std::fabs (tap[0]) < 1e-6f && std::fabs (tap[1]) < 1e-6f
                            && std::fabs (lpState[0]) < 1e-6f && std::fabs (lpState[1]) < 1e-6f;
            springQuiet = quiet ? springQuiet + 1 : 0;
            if (springQuiet > springMask)
            {
                if (springQuiet == springMask + 1)
                    for (auto& line : spring)
                        std::fill (line.begin(), line.end(), 0.0f);
                else
                    spring[0][at] = spring[1][at] = 0.0f;
                for (int k = 0; k < 8; ++k)
                    apEven[k] = apOdd[k] = v2 { 0.0f, 0.0f };
                hpState = 0.0f;
                lpState = v2 { 0.0f, 0.0f };
            }
        }
#else
        const v2 fb = { springFeedback, springFeedback }, hp = { springHp, springHp }, lp = { springLp, springLp };
        for (uint32_t i = 0; i < frames; ++i)
        {
            const float dryL = left[i], dryR = right[i];
            const float x = 0.5f * (dryL + dryR);
            if (x == 0.0f && springQuiet > springMask)
                continue;
            const v2 in = { x, x };
            hpState += (in - hpState) * hp;
            v2 s = (in - hpState) + fb * lpState;
            // Each stage's v[n-2] is in the slot of this sample's parity: read it, then leave v[n] there.
            v2* const slot = (springWrite & 1u) ? apOdd : apEven;
            for (int k = 0; k < 8; ++k)
            {
                const v2 old = slot[k];
                const v2 v = s - coefficient * old;
                s = coefficient * v + old;
                slot[k] = v;
            }
            const uint32_t at = springWrite;
            spring[0][at] = s[0];
            spring[1][at] = s[1];
            const v2 tap = { spring[0][(at - (uint32_t) springLength[0]) & springMask], spring[1][(at - (uint32_t) springLength[1]) & springMask] };
            lpState += (tap - lpState) * lp;
            springWrite = (springWrite + 1) & springMask;
            left[i] = dryL + mix * tap[0];
            right[i] = dryR + mix * tap[1];
            const float loud = std::fmax (std::fmax (std::fabs (x), std::fmax (std::fabs (tap[0]), std::fabs (tap[1]))),
                                          std::fmax (std::fabs (lpState[0]), std::fabs (lpState[1])));
            springQuiet = loud < 1e-6f ? springQuiet + 1 : 0;
            if (springQuiet > springMask)
            {
                // Exactly silent from here. The tail just ended: the lines are cleared (8 to 16 KiB). Quiet before this
                // sample too (the echo's last whispers keep coming in for seconds): the lines were all zeros and only
                // this sample's own write is undone, not the whole tank again each sample.
                if (springQuiet == springMask + 1)
                    for (auto& line : spring)
                        std::fill (line.begin(), line.end(), 0.0f);
                else
                    spring[0][at] = spring[1][at] = 0.0f;
                for (int k = 0; k < 8; ++k)
                    apEven[k] = apOdd[k] = v2 { 0.0f, 0.0f };
                hpState = lpState = v2 { 0.0f, 0.0f };
            }
        }
#endif
    }

    FxKnobs knobs;
    float rate = 48000.0f;
    double tempoBpm = 120.0;
    // Drive, Crush.
    float driveGain = 1, driveMakeup = 1, crushStep = 1, crushLevels = 65536, held = 0, holdPhase = 1;
    // DC.
    float dcCoef = 0.999f, dcIn = 0, dcOut = 0;
    // Echo.
    std::vector<float> echoL, echoR;
    // echoWritten: how many places counting back from `write` were written since the lines last fell silent (or a
    // reset), held at mask + 1 (the whole line) once it has gone all the way round. Reads elsewhere are silence.
    uint32_t mask = 0, write = 0, echoQuiet = 1u << 30, echoWritten = 0;
    float delay = -1, echoTarget = 1, feedback = 0, absorbCoef = 1, absorbL = 0, absorbR = 0;
    float loopHp = 0.997f, hpInL = 0, hpInR = 0, hpOutL = 0, hpOutR = 0; // the loop's 20 Hz high-pass
#ifndef MYSTIK_SP16
    uint32_t repeatDue = 0;                    // frames within which a repeat may still be heard, and the level
    float heardLevel = -1, heardTarget = -1;   // and delay it was worked out at (repeatToCome)
#endif
    // Space.
    std::vector<float> spring[2];
    int springLength[2] { 1, 1 };
    uint32_t springMask = 0, springWrite = 0, springQuiet = 1u << 30;
    v2 apEven[8] {}, apOdd[8] {};
#if defined(MYSTIK_SP16) && defined(__arm__)
    float hpState = 0.0f;
#else
    v2 hpState {};
#endif
    v2 lpState {};
    float springHp = 0, springLp = 0, springFeedback = 0.5f;
    static constexpr uint32_t scratchSize = 256;
#ifndef MYSTIK_SP16
    float scratch[scratchSize] {};
#endif
    float volumeGain = 1;
#if defined(MYSTIK_SP16) && defined(__arm__)
    bool coefficientsValid = false;
#endif
#ifdef MYSTIK_SP16
    float scratch[scratchSize] {}; // only used by mono hosts
#endif
};
} // namespace mystik
