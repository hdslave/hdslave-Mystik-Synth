// Mystik's engine: the sequencer and its clock, notes, the voice and the effects.
//
// The clock is Anvil's: a step starts on each multiple of Rate from the song's top while the host plays (MPC swing
// moves every second one), so the same place in the song always plays the same step. Each step asks the sequencer's
// mode what to play (decide()), which is a pure function of the clock's number and the mode's state, so it can also be
// asked a step ahead (to hold the gate into a slide). Randomness is a hash of the clock's number, Seed and a salt.
#pragma once

#include "fx.h"
#include "params.h"
#include "voice.h"

#include <algorithm>
#include <atomic>
#include <limits>

namespace mystik
{
// A clock less than this many frames away is due now (CLAP's 2^-31-beat song position would otherwise make a step on a
// block's first frame come a frame late depending on the block size).
constexpr double clockSlack = 1.0e-3;
// A place moved by less than a 64th note (in quarters: hdslaveOS's own jump tolerance) is not a jump. hdslaveOS works
// the place out from its ticks, so it is not quite a straight line from block to block (a swung tick, a tick on a
// block's edge, MTC's trim: up to 0.0021 of a quarter), and a plug-in two tracks play is run twice a block (its second
// call told a block on, the next block's first a block back).
constexpr double jumpBeats = 1.0 / 16.0;
// CLAP rounds the place to 2^-31 beats: a move told as exactly a 64th note can read a hair over it.
constexpr double jumpSlack = 1.0e-9;

// What a step plays.
struct Decision
{
    bool play = false;
    int place = 0;      // the step (or timeline place) it is at, for the screen
    int degree = 0;
    int stroke = Stroke::open;
    bool accent = false, slide = false;
    float force = 1.0f;
};

// The modes' memory: the Brownian walk, the Turing register, the automaton's ring.
struct SeqState
{
    int walk = 0;
    uint32_t turing = 0;
    uint32_t cells = 0, born = 0;
    int64_t generation = 0;
    bool fresh = false; // just started: the automaton plays its first generation before evolving
};

// For the screen: what the audio thread last did, in atomics (relaxed: a torn frame of the scope is harmless).
#ifdef MYSTIK_SP16
// Only the scope and the current indicators are drawn on this screen.
// Keep the indicators together, separate from the waveform samples.
struct alignas (32) Telemetry
{
    static constexpr int scopeSize = 2048;
    std::atomic<float> light { 0.0f };
    std::atomic<int> place { -1 };
    std::atomic<uint32_t> turing { 0 }, cells { 0 }, scopeState { 0 };
    alignas (32) std::atomic<float> scope[scopeSize];
    Telemetry() { for (auto& s : scope) s.store (0.0f, std::memory_order_relaxed); }
};
#else
struct Telemetry
{
    static constexpr int scopeSize = 2048, lightSize = 128, history = 16;
    std::atomic<float> light { 0.0f };
    std::atomic<int> place { -1 }, cycle { 16 }, mode { 0 };
    std::atomic<uint32_t> strikes { 0 }, turing { 0 }, cells { 0 }, steps { 0 };
    std::atomic<bool> running { false }, accent { false };
    std::atomic<float> force { 0.0f };
    std::atomic<uint32_t> scopeAt { 0 }, lightAt { 0 }, generationAt { 0 }, generationsSeen { 0 };
    std::atomic<uint32_t> renders { 0 }; // one more each render: the page sees the audio thread is still running
    std::atomic<float> scope[scopeSize];
    std::atomic<float> lightTrail[lightSize];
    std::atomic<uint32_t> generations[history]; // the automaton's last 16 rows (row g at g % 16)
    Telemetry()
    {
        for (auto& s : scope) s.store (0.0f, std::memory_order_relaxed);
        for (auto& s : lightTrail) s.store (0.0f, std::memory_order_relaxed);
        for (auto& g : generations) g.store (0, std::memory_order_relaxed);
    }
};
#endif

#ifdef MYSTIK_SP16
// The gate follows a key, but a choke can address one particular strike,
// even after key-up. Sequencer hits and auditions have no note address.
struct StrikeSource
{
    int32_t id = -1;
    int16_t channel = -1, key = -1;

    bool matches (StrikeSource target) const
    {
        return key >= 0 && (target.key < 0 || key == target.key)
               && (target.channel < 0 || channel == target.channel)
               && (target.id < 0 || id == target.id);
    }
};
#endif

class Engine
{
public:
    explicit Engine (Telemetry* t = nullptr) : telemetry (t) {}

    // The screen's report, or none. Nothing in it feeds the sound: a host with no screen never reads it, so it
    // need not be kept (called from init, before any processing).
    void watch (Telemetry* t) { telemetry = t; }

    void prepare (double hostRate, uint32_t)
    {
        rate = hostRate;
        voice.prepare (hostRate);
        fx.prepare (hostRate);
        reset();
    }

    void reset()
    {
#ifdef MYSTIK_SP16
        sounding = pendingPad = {};
        scopeWrite = scopeZeros = scopeValid = 0;
        shownPlace = -1;
#endif
        voice.reset();
        fx.reset();
        playing = fresh = false;
        lastStep = -1;
        reached = -1.0e300;
        now = 0;
        clockedAt = -(int64_t (1) << 40);
        clockedLoud = false;
        clockSnapshot = false;
        queueSize = 0;
        held = 0;
        padStep = -1;
        owner = -1;
        liveHitsQueued = slideHeld = false;
        liveMark = noClock;
        st = SeqState {};
        lightCounter = 0;
        voiceDirty = fxDirty = true;
    }

    // A state or a preset landed while it sounds: the voice takes its knobs at once (see Voice::settle).
    void settle() { voice.settle(); }

    // A parameter's value, from the frame the next render starts.
    void set (uint32_t id, float v)
    {
        if (id >= ParamId::count || knob[id] == v)
            return;
        if (id == ParamId::seqMode && mode() == SeqMode::bounce)
            dropBall();
        knob[id] = v;
        if (id <= ParamId::glide || id == ParamId::human)
            voiceDirty = true;
        else if (id <= ParamId::volume)
            fxDirty = true;
        else if (id == ParamId::rate)
            regridWanted = true;
        else if (id == ParamId::seed || id == ParamId::rule || id == ParamId::seqMode)
            reseed = true;
        else if (id == ParamId::seqOn && v < 0.5f)
            releaseGate();
    }

    // Regenerate: a new Seed (told to the host by the glue through takeSeed()).
    void press (uint32_t id)
    {
        if (id != ParamId::regenerate)
            return;
        const int next = (int) (bits32 ((int64_t) knob[ParamId::seed] * 7919 + ++regenerations, 0x51ed270bu) % 10000u);
        knob[ParamId::seed] = (float) (next == (int) knob[ParamId::seed] ? (next + 1) % 10000 : next);
        seedChanged = true;
        reseed = true;
    }
    bool takeSeed (float& value)
    {
        if (! seedChanged)
            return false;
        seedChanged = false;
        value = knob[ParamId::seed];
        return true;
    }

    // Keys. The plug-in names its pads for hdslaveOS (padMapJson), so a plug-in track plays them as drums: pads
    // A01-A16 send keys 36-51 whatever the track's octave, key or scale, and - / + move the bank (B 52-67, C 68-83,
    // D 84-99). Where the keys are steps, a key is pad slot (key - 36) mod 16 of bank floor ((key - 36) / 16), the bank
    // held to -2..+3, each bank an octave (padOf). With the sequencer on (the host playing or stopped), every key is a
    // step pad: slot s plays step s + 1 once, as Notes: Steps plays it (its pitch with the scale, its stroke and
    // accent; a rest, or a step Chance or Density would drop, plays too), 12 semitones up a bank, and moves the
    // sequence not at all. With it off, keys play the drum as Notes says: Steps as the pads do, Pitch and Strokes each
    // key as 0.3 played it (Pitch: the key from C3).
#ifdef MYSTIK_SP16
    // The two-argument MIDI path has no CLAP address. Keep its strikes
    // distinct from a CLAP note whose host supplied the anonymous ID -1.
    void noteOn (int key, float velocity, int32_t id = -2, int16_t channel = 0)
    {
        velocity = velocity >= 0.f ? std::min (velocity, 1.f) : 0.f;
        const StrikeSource source { id, channel, (int16_t) key };
#else
    void noteOn (int key, float velocity)
    {
        const int source = key;
#endif
        if (isPad (key))
        {
            // Played when its frame's audio starts, after whatever else came on that frame (knobs, the transport,
            // keys): of two pads on one frame the louder plays, once (on a tie the later), and a step the sequence
            // plays on that frame wins.
#ifdef MYSTIK_SP16
            forgetExact (source);
#else
            forget (key);
#endif
            remember (source);
            if (padStep < 0 || velocity >= padVelocity)
            {
#ifdef MYSTIK_SP16
                pendingPad = source;
#endif
                const PadKey p = padOf (key);
                padStep = p.slot, padShift = p.shift, padKey = key, padVelocity = velocity;
            }
            return;
        }
        applyKnobs();
        // The same key again without a note off between (a sequencer's repeated note): it starts again, not a slide.
        // Source-exact on SP-16: a raw sibling on this pitch keeps its hold (mixed dialects).
#ifdef MYSTIK_SP16
        forgetExact (source);
#else
        forget (key);
#endif
        owner = key;
#ifdef MYSTIK_SP16
        sounding = source;
#endif
        const int mode = (int) knob[ParamId::notes];
        Hit h;
        h.force = velocity;
        h.accent = velocity >= 100.0f / 127.0f - 1e-6f;
        h.hold = knob[ParamId::hold] > 0.0f;
        if (mode == 1) // Strokes: 36-43 the eight strokes at Tune, each 8 keys up an octave
        {
            const int rel = key - 36;
            const int octave = rel >= 0 ? rel / 8 : -((-rel + 7) / 8);
            h.stroke = rel - octave * 8;
            h.semis = 12.0f * (float) octave;
            strikeWithStroke (h);
        }
        else if (mode == 2) // Steps: pads 1-16 play steps 1-16, a bank an octave up
        {
            const PadKey p = padOf (key);
            playStep (p.slot, velocity, (float) p.shift);
        }
        else // Pitch: the key from C3, overlapping keys slide (a held step pad is no key of this keyboard)
        {
            h.stroke = Stroke::open;
            h.semis = (float) (key - 60);
            h.slide = newestKey() >= 0;
            voice.strike (h);
        }
        remember (source);
    }

    // Hold follows the key or step pad that struck the drum last (`owner`): its note off ends it. Any other key let go
    // ends nothing: the drum was taken from it (by a newer key or pad, a step or the page's audition), and what took
    // it ends Hold its own way.
    void noteOff (int key)
    {
        const bool pad = isPad (key);
        forget (key);
        if (owner < 0 || (key >= 0 && key != owner)) // key < 0: every key, the drum's owner with them
            return;
        const int back = (int) knob[ParamId::notes] == 0 && ! pad && ! (seqOn() && playing) ? newestKey() : -1;
        if (back >= 0 && ! voice.asleep())
        {
            // Back to the newest key still held, gliding, while the keys play the drum: that key plays it now, and its
            // note off ends Hold. Not onto a drum gone quiet: a key let go strikes nothing (the slide would be a new
            // hit, at full force). A step pad slides nowhere.
            Hit h;
            h.slide = true;
            h.hold = knob[ParamId::hold] > 0.0f;
            h.semis = (float) (back - 60);
            voice.strike (h);
            owner = back;
#ifdef MYSTIK_SP16
            sounding = heldKeys[held - 1];
#endif
            return;
        }
        owner = -1;
        voice.release();
    }

    // The page plays a step (its pitch, trig and stroke; a rest plays as a hit). No key is held to end it: its gate ends
    // as a step's would, at Gate's share of the step a key plays (an eighth of a second), or Hold would never let go.
    void audition (int s)
    {
        applyKnobs();
#ifdef MYSTIK_SP16
        sounding = {};
#endif
        owner = -1; // it takes the drum, as a step does: a key let go during it leaves its gate
        // The gate ends still to come are the older strikes' (a step's, an audition's): the audition's own ends its
        // Hold, and no step's gate is held on for a slide any more.
        dropQueued ([] (const Queued& q) { return q.kind == Queued::release; });
        slideHeld = false;
        Decision d = stepDecision (s);
        d.slide = false;
        liveMark = auditionClock; // its flam's or roll's further hits are the audition's: a step that plays drops them
        playDecision (d, noClock);
        liveMark = noClock;
        enqueue (now + (uint64_t) std::max (1.0, knob[ParamId::gate] * rate * 0.125), Queued::release, Hit {}, auditionClock);
    }

#ifdef MYSTIK_SP16
    bool sequencing() const { return playing && seqOn(); }

    // A key can be up while its follow-up hits are still scheduled. These
    // observations never release a key, stop the voice or touch the effects.
    template <class Visit> void activeStrikes (Visit visit) const
    {
        if (sounding.key >= 0 && !voice.finished() && visit (sounding)) return;
        if (padStep >= 0 && visit (pendingPad)) return;
        for (int i = 0; i < queueSize; ++i)
            if (queue[i].source.key >= 0 && visit (queue[i].source)) break;
    }
    bool canSlideBack() const
    {
        return owner >= 0 && !seqOn() && knob[ParamId::notes] == 0 && !voice.asleep();
    }
    bool finalEndPending() const
    {
        // Pitch can slide onto a still-held key whose own end was already
        // sent. Keep the last CLAP strike through that slide and any echo
        // gap, so DriftOS cannot retire the track in the middle of it.
        return voice.finished() ? fx.delayPending() : sounding.key >= 0 && sounding.id != -2;
    }
    bool sustainingNotes() const
    {
        // A sequencer step taking the drum clears the sounding address,
        // even for a slide. Rolls, flams and auditions advance strikeCount.
        return sounding.key >= 0 && padStep < 0 && !voice.asleep();
    }

    void resetPlayback()
    {
        voice.clearHistory();
        regenerations = 0;
        seedChanged = regridWanted = reseed = false;
        reset();
    }

    // Overlapping IDs can change both the identity and the order of
    // held keys. Rebuild newest-first, then restore the keyboard order.
    // `rawKeys`: raw MIDI notes have been played. Keys held only by them
    // are not in the CLAP list; they keep their order, below the CLAP keys.
    [[gnu::noinline]] void rebindKeys (const StrikeSource* live, int count, bool rawKeys)
    {
        uint32_t seen[4] {};
        int kept = 0;
        if (rawKeys)
        {
            uint32_t listed[4] {};
            for (int i = 0; i < count; ++i)
                listed[live[i].key >> 5] |= 1u << (live[i].key & 31);
            for (int i = 0; i < held; ++i)
            {
                const int k = heldKeys[i].key;
                if (! (listed[k >> 5] & 1u << (k & 31))) heldKeys[kept++] = heldKeys[i];
            }
        }
        held = kept;
        while (count)
        {
            const auto& source = live[--count];
            const uint32_t bit = 1u << (source.key & 31);
            auto& word = seen[source.key >> 5];
            if (word & bit) continue;
            word |= bit;
            heldKeys[held++] = source;
        }
        std::reverse (heldKeys + kept, heldKeys + held);
    }

    void forgetChokedKey (int key)
    {
        forget (key);
        // The last gate owner may differ from the last sounding strike,
        // for instance when an older flam has just fired.
        if (owner == key) owner = -1, voice.release();
    }
    // Drop strikes of one address from the held stack, raw entries kept: a CLAP release must not take a raw
    // strike with it (forget by key would take whichever was remembered first). Only raw MIDI carries id
    // exactly -2; anonymous CLAP strikes are id -1 and ARE dropped here, matching the pre-guard behavior
    // (an id >= 0 guard spared them, so an anonymous note-off adopted the held key instead of releasing it).
    void forgetSource (StrikeSource target)
    {
        for (int i = 0; i < held; ++i)
            if (heldKeys[i].matches (target) && heldKeys[i].id != -2)
            {
                for (int j = i; j + 1 < held; ++j) heldKeys[j] = heldKeys[j + 1];
                --held, --i;
            }
    }
    // Source-scoped removal for noteOn/noteOff: same key and same dialect (raw MIDI is id -2 exactly;
    // anonymous CLAP is -1 and counts as CLAP), oldest such entry only. Single-dialect behavior is
    // exactly the old forget-by-key (a reused key collapses to one entry, as the fingerprint pads
    // scenarios rely on); across dialects the sibling keeps its hold. A raw strike with no raw entry
    // falls back to the oldest entry by key, as forget-by-key did: a CLAP strike never evicts a raw hold.
#ifdef MYSTIK_SP16
    void forgetExact (const StrikeSource& source)
    {
        const bool raw = source.id == -2;
        for (int i = 0; i < held; ++i)
            if (heldKeys[i].key == source.key && ((heldKeys[i].id == -2) == raw))
            {
                for (int j = i; j + 1 < held; ++j) heldKeys[j] = heldKeys[j + 1];
                --held;
                return; // one entry per key per dialect, as forget-by-key held before
            }
        if (raw)
            forget (source.key); // no raw hold: the raw strike takes the key, as forget-by-key did
    }
    void noteOffSource (const StrikeSource& source)
    {
        const bool pad = isPad (source.key);
        forgetExact (source);
        if (owner < 0 || (source.key >= 0 && source.key != owner))
            return;
        const int back = (int) knob[ParamId::notes] == 0 && ! pad && ! (seqOn() && playing) ? newestKey() : -1;
        if (back >= 0 && ! voice.asleep())
        {
            Hit h;
            h.slide = true;
            h.hold = knob[ParamId::hold] > 0.0f;
            h.semis = (float) (back - 60);
            voice.strike (h);
            owner = back;
            sounding = heldKeys[held - 1];
            return;
        }
        owner = -1;
        voice.release();
    }
#endif
    bool keyHeld (int key) const
    {
        for (int i = 0; i < held; ++i)
            if (heldKeys[i].key == key) return true;
        return false;
    }
    int ownerKey () const { return owner; }
    bool soundingIs (StrikeSource target) const { return sounding.matches (target); }
    // The sounding strike's address is gone but a sibling still holds its pitch: the sibling sounds now.
    void adoptHeld (int key)
    {
        for (int i = held - 1; i >= 0; --i)
            if (heldKeys[i].key == key)
            {
                sounding = heldKeys[i];
                if (! voice.asleep())
                {
                    Hit h;
                    h.slide = true;
                    h.hold = knob[ParamId::hold] > 0.0f;
                    h.semis = (float) (key - 60);
                    voice.strike (h);
                }
                return;
            }
    }
    void chokeNote (StrikeSource target)
    {
        if (padStep >= 0 && pendingPad.matches (target)) padStep = -1;
        dropQueued ([target] (const Queued& q) { return q.source.matches (target); });
        if (! sounding.matches (target)) return;
        sounding = {};
        voice.choke();
        fx.cut();
        // The sounding strike's owner goes with it: its key may still be held (a raw sibling), but the
        // gate it opened is choked. Without this the owner's later note-off slides back to that key and
        // re-strikes a drum the choke just silenced.
        if (owner == target.key) owner = -1;
    }
    // The Turing register and the automaton's cells, as the Mode tab draws them.
    uint64_t patternBits() const { return (uint64_t) st.turing << 32 | st.cells; }
    void hiddenPanel (Telemetry& t)
    {
        // No hidden scope writes. Discard history in constant time and keep
        // the live indicators valid even if this is the last block before sleep.
        scopeValid = 0;
        if (t.scopeState.load (std::memory_order_relaxed))
            t.scopeState.store (0, std::memory_order_release);
        t.light.store (voice.lightLevel(), std::memory_order_relaxed);
        t.turing.store (st.turing, std::memory_order_relaxed);
        t.cells.store (st.cells, std::memory_order_relaxed);
    }
#endif
    void choke()
    {
#ifdef MYSTIK_SP16
        sounding = {};
#endif
        voice.choke(), fx.cut(), held = 0, queueSize = 0, padStep = -1, owner = -1, slideHeld = false;
    }
    void allNotesOff() { held = 0, owner = -1, voice.release(); }
    void allSoundOff() { choke(), fx.silence(); }
    void wheel (float bend, float mod) { voice.wheel (bend, mod); }

    // The host's transport at the start of a process call of `frames`.
    void transport (bool isPlaying, double beats, double bpm, uint32_t frames)
    {
#ifdef MYSTIK_SP16
        if (isPlaying) // manual strikes and auditions have their own fixed timing
#endif
            perFrame = bpm / 60.0 / rate;
        fx.tempo (bpm);
#ifdef MYSTIK_SP16
        // DriftOS can split its 64-frame period anywhere, including at Play.
        // The same timeline must get the same late-start tolerance.
        (void) frames;
        constexpr double window = 64.;
#else
        const double window = (double) std::max (frames, lastBlock);
        lastBlock = frames;
#endif
        if (! isPlaying)
        {
            if (playing)
                releaseGate();
            playing = false;
            return;
        }
        // A Play, or a place other than where the last block ended by more than a block and a 64th note (a jump, a
        // loop going round), or on by more than a block past two clocks (Swing 75 at 1/64; a locate on, a MIDI clock
        // catching up): line up again. Less than that is drift (a tempo change inside the last block, the host's
        // place off its line), followed as it is: the steps already played are not played again (a step back holds
        // them until the song is past them again), one passed is played at once.
        const double moved = std::fabs (beats - position);
        if (! playing)
        {
            fresh = true; // a Play: the generative modes start from Seed
            relocate (beats, window, false);
        }
        else if (moved > 0.5 * perFrame && moved >= window * perFrame
                 && (moved > jumpBeats + jumpSlack || (beats > position && clockAtOrBefore (beats) > lastStep + 1)))
            relocate (beats, window, true);
        else if (beats < position)
            reached = std::max (reached, position); // held: where the steps got to, for a Rate change meanwhile
        playing = true;
        position = beats;
    }

    // Where the sequence's own count is, for a host that gives no song position.
    double ownPosition() const { return playing ? position : 0.0; }

    void render (float* left, float* right, uint32_t frames)
    {
        applyKnobs();
        float* out = left;
        bool silentRun = true;
        while (frames > 0)
        {
            uint32_t run = frames;
            if (queueSize > 0)
            {
                if (now >= queue[0].at)
                {
                    fireQueued();
                    continue;
                }
                run = (uint32_t) std::min<uint64_t> (run, queue[0].at - now);
            }
            if (playing)
            {
                if (regridWanted)
                    regrid();
                const double next = clockBeat (lastStep + 1);
                const double ahead = (next - position) / perFrame;
                if (ahead <= clockSlack)
                {
                    ++lastStep;
                    clock (lastStep);
                    continue;
                }
#if defined(__arm__) && defined(MYSTIK_SP16)
                const double d = ahead - clockSlack;
                if (d < (double) run)
                {
                    const uint32_t n = (uint32_t) d;
                    run = n + (d > (double) n);
                }
#else
                const double untilStep = std::ceil (ahead - clockSlack);
                if (untilStep < (double) run)
                    run = (uint32_t) untilStep;
#endif
            }
            if (padStep >= 0) // a step pad struck on this frame: played after the frame's gate ends and its step
            {
                playPad();
                continue;
            }
            silentRun &= voice.run (out, run);
            publishScope (out, run);
            now += run;
            if (playing)
                position += run * perFrame;
            out += run;
            frames -= run;
        }
        fx.process (left, right, (uint32_t) (out - left), silentRun);
        publish();
    }

#ifndef MYSTIK_SP16
    bool repeatToCome (uint32_t frames) { return fx.repeatToCome (frames, playing); }
    // The host ran nothing for `frames` (its steady_time tells): asleep with the song stopped and Volume or Echo down, or
    // a track it left out. The echo's repeats, the tank's and the drum's own ring and the hits still queued stood still
    // meanwhile and would come late: they are gone. A held key keeps its Hold, and Open's drone starts again at once.
    [[gnu::cold, gnu::noinline]] void slept (uint64_t frames)
    {
        now += frames;
        queueSize = 0, slideHeld = false;
        voice.slept (frames, owner >= 0), voiceDirty = true;
        fx.forget();
    }
#endif
    uint32_t strikeCount() const { return voice.strikeCount(); }
    float light() const { return voice.lightLevel(); }
    int place() const { return shownPlace; }

private:
    bool seqOn() const { return knob[ParamId::seqOn] >= 0.5f; }
    int mode() const { return std::max (0, std::min ((int) knob[ParamId::seqMode], 5)); }
    double stepBeats() const { return rateBeats[std::max (0, std::min ((int) knob[ParamId::rate], 9))]; }
    int length() const
    {
        if (mode() == SeqMode::rhythm)
            return rhythmLength (rhythmIndex());
        return std::max (1, std::min ((int) knob[ParamId::length], steps));
    }
    int rhythmIndex() const { return std::max (0, std::min ((int) knob[ParamId::rhythm], rhythmCount - 1)); }
    uint32_t seed() const { return (uint32_t) knob[ParamId::seed] * 0x9e3779b9u + 0x7f4a7c15u; }
    int scale() const { return (int) knob[ParamId::scale]; }

    void applyKnobs()
    {
        if (voiceDirty)
        {
            VoiceKnobs k;
            k.tune = knob[ParamId::tune], k.source = knob[ParamId::source], k.body = (int) knob[ParamId::body];
            k.ring = knob[ParamId::ring], k.position = knob[ParamId::position], k.snap = knob[ParamId::snap];
            k.bend = knob[ParamId::bend], k.drift = knob[ParamId::drift], k.fmIndex = knob[ParamId::fmIndex];
            k.ratio = (int) knob[ParamId::fmRatio], k.feedback = knob[ParamId::feedback], k.timbre = knob[ParamId::timbre];
            k.symmetry = knob[ParamId::symmetry], k.bloom = knob[ParamId::bloom], k.gateMode = knob[ParamId::gateMode];
            k.resonance = knob[ParamId::resonance], k.strike = knob[ParamId::strike], k.decay = knob[ParamId::decay];
            k.open = knob[ParamId::open], k.hold = knob[ParamId::hold], k.memory = knob[ParamId::memory];
            k.accent = knob[ParamId::accent], k.glide = knob[ParamId::glide], k.human = knob[ParamId::human];
            voice.set (k);
            voiceDirty = false;
        }
        if (fxDirty)
        {
            FxKnobs k;
            k.drive = knob[ParamId::drive], k.crush = knob[ParamId::crush], k.echo = knob[ParamId::echo];
            k.echoTime = (int) knob[ParamId::echoTime], k.repeats = knob[ParamId::repeats], k.absorb = knob[ParamId::absorb];
            k.space = knob[ParamId::space], k.spaceDecay = knob[ParamId::spaceDecay], k.volume = knob[ParamId::volume];
            fx.set (k);
            fxDirty = false;
        }
    }

    // --- Keys and step pads ----------------------------------------------------------------------------------------
    static constexpr int firstPad = 36; // pad 1 (A01) at hdslaveOS's defaults; pads 1-16 are keys 36-51
    // A step's clock may be any number, a negative one too: a host's pre-roll before the song's top plays the steps
    // that lead into step 1 (clock -1 is the last of the pattern), each with its gate end. What is no step is marked
    // far below them: a key's or the page's strike and a ball's gate end (noClock), a step pad's further hits
    // (padClock), the page's audition's gate end (auditionClock), a ball's hits (ballClock).
    static constexpr int64_t noClock = std::numeric_limits<int64_t>::min();
    static constexpr int64_t padClock = noClock + 1;
    static constexpr int64_t auditionClock = noClock + 2;
    static constexpr int64_t ballClock = noClock + 3;
    static bool isStep (int64_t k) { return k > ballClock; }
    // Every key is a pad with the sequencer on: its step.
    bool isPad (int) const { return seqOn(); }
    // A key as a step pad (Reverie's rule, its bank held to -2..+3 so banks A-D are 0 to +3 octaves): its slot 0-15
    // and its bank's shift, 12 semitones a bank.
    struct PadKey { int slot, shift; };
    static PadKey padOf (int key)
    {
        const int from = key - firstPad;
        const int bank = from >= 0 ? from / steps : -((-from + steps - 1) / steps);
        return { from - bank * steps, 12 * std::clamp (bank, -2, 3) };
    }

#ifdef MYSTIK_SP16
    using HeldKey = StrikeSource;
    static int keyOf (HeldKey k) { return k.key; }
#else
    using HeldKey = int;
    static int keyOf (HeldKey k) { return k; }
#endif
    void remember (HeldKey key) // the newest last; with every place taken, the oldest key held is forgotten for it
    {
        if (held == (int) (sizeof (heldKeys) / sizeof (heldKeys[0])))
        {
            for (int j = 0; j + 1 < held; ++j)
                heldKeys[j] = heldKeys[j + 1];
            --held;
        }
        heldKeys[held++] = key;
    }
    void forget (int key) // key < 0: every key
    {
#ifdef MYSTIK_SP16
        if (key < 0) { held = 0; return; }
        for (int i = 0; i < held; ++i)
            if (keyOf (heldKeys[i]) == key)
            {
                for (int j = i; j + 1 < held; ++j)
                    heldKeys[j] = heldKeys[j + 1];
                --held;
                return; // noteOn removes a key before remembering it, so each appears once
            }
#else
        for (int i = 0; i < held; ++i)
            if (heldKeys[i] == key || key < 0)
            {
                for (int j = i; j + 1 < held; ++j)
                    heldKeys[j] = heldKeys[j + 1];
                --held, --i;
            }
#endif
    }
    // The newest key held that is not a step pad (Pitch's keyboard), or -1.
    int newestKey() const
    {
        for (int i = held - 1; i >= 0; --i)
            if (! isPad (keyOf (heldKeys[i])))
                return keyOf (heldKeys[i]);
        return -1;
    }
    bool isHeld (int key) const
    {
        for (int i = 0; i < held; ++i)
            if (keyOf (heldKeys[i]) == key)
                return true;
        return false;
    }

    // Step s as a key plays it (Notes: Steps, a step pad): its pitch, stroke and trig's accent, an accent from
    // velocity 100 too, never a slide, whatever the sequence would do with it now; `shift` semitones up (its bank).
    void playStep (int s, float velocity, float shift)
    {
        Decision d = stepDecision (s);
        d.force *= velocity;
        d.accent = d.accent || velocity >= 100.0f / 127.0f - 1e-6f;
        d.slide = false;
        playDecision (d, noClock, shift);
    }
    // The step pad struck on this frame, if any, played now (render calls it when the frame's audio starts).
    void playPad()
    {
        if (padStep < 0)
            return;
        const int s = padStep;
        padStep = -1;
        applyKnobs();
#ifdef MYSTIK_SP16
        sounding = pendingPad;
#endif
        liveMark = padClock;
        playStep (s, padVelocity, (float) padShift);
        liveMark = noClock;
        // The pad plays the drum now, and its note off ends Hold. Let go on the frame it was struck (or every key let
        // go), its Hold ends now, as a key's would, whatever other key is held.
        owner = padKey;
        if (! isHeld (owner))
            owner = -1, voice.release();
    }

    // --- Clock (Anvil's) -------------------------------------------------------------------------------------------
    // Swing: the second clock of each pair comes later, at Swing's share of the pair; at 50 % exactly on the grid.
    double clockBeat (int64_t k) const
    {
        const double grid = stepBeats(), swing = knob[ParamId::swing];
        if (swing == 0.5 || (k & 1) == 0)
            return (double) k * grid;
        return (double) (k - 1) * grid + 2.0 * grid * swing;
    }
    int64_t clockAtOrBefore (double beats) const
    {
        const double grid = stepBeats();
        const int64_t b = (int64_t) std::floor (beats / grid + 1.0e-9);
        if ((b & 1) == 0 || knob[ParamId::swing] == 0.5f)
            return b;
        return beats / grid + 1.0e-9 < clockBeat (b) / grid ? b - 1 : b;
    }

    void relocate (double beats, double window, bool jumped)
    {
        const int64_t b = clockAtOrBefore (beats);
        const double late = (beats - clockBeat (b)) / perFrame;
        position = beats;
        reached = -1.0e300;
        regridWanted = false;
        // A loop gone round inside a block (the host tells only at the next): the step played on the frame its step b
        // began was b. Line up with b; play b only if the step played then was silent.
        if (jumped && std::fabs ((double) ((int64_t) now - clockedAt) - late) <= 2.0)
        {
            lastStep = b;
            if (! clockedLoud && clockSnapshot)
            {
                // That step was silent, but deciding it moved the modes' state on (Turing's register, Brownian's
                // walk, the automaton's generations). Clock b from the state that step was decided from, by the
                // clock's own road (its Sequencer switch, a fresh start, a new Seed), so the state moves on once
                // for the step, as if the wrap had been told on time. It plays now, before this frame's notes and the
                // page's presses: the step really began on the wrap's frame, inside the block before, so they come
                // after it, as they would told on time (a pad strikes over it).
                st = preClockState;
                clock (b);
            }
            return;
        }
        lastStep = b - (late < window ? 1 : 0);
    }

    // Rate changed: from where the steps got to (while the place is held behind them, not the place).
    void regrid()
    {
        lastStep = clockAtOrBefore (std::max (position, reached) - perFrame * (1.0 - clockSlack));
        regridWanted = false;
    }

    // --- Steps -----------------------------------------------------------------------------------------------------
    // The place clock k reads, by Direction and Rotate (Brownian walks the state's own place).
    int order (int64_t k, SeqState& s, int len) const
    {
        const int rot = (int) knob[ParamId::rotate];
        int p;
        switch ((int) knob[ParamId::direction])
        {
            case 1: p = len - 1 - (int) (((k % len) + len) % len); break;
            case 2:
            {
                if (len == 1) { p = 0; break; }
                const int64_t period = 2 * len - 2, at = ((k % period) + period) % period;
                p = (int) (at < len ? at : period - at);
                break;
            }
            case 3:
            {
                const float r = unit (k, seed() ^ 0x1b873593u);
                s.walk = ((s.walk + (r < 0.25f ? -1 : (r < 0.4f ? 0 : 1))) % len + len) % len;
                p = s.walk;
                break;
            }
            case 4: p = std::min (len - 1, (int) (unit (k, seed() ^ 0x2545f491u) * (float) len)); break;
            default: p = (int) (((k % len) + len) % len); break;
        }
        return (p + rot) % len;
    }

    Decision stepDecision (int p) const
    {
        Decision d;
        p = ((p % steps) + steps) % steps;
        const int trig = (int) knob[ParamId::trig1 + p];
        d.place = p;
        d.play = true;
        d.degree = (int) knob[ParamId::pitch1 + p];
        d.stroke = (int) knob[ParamId::stroke1 + p];
        d.accent = trig == Trig::accent || trig == Trig::accentSlide;
        d.slide = trig == Trig::slide || trig == Trig::accentSlide;
        return d;
    }

    // What clock k plays, the mode's state moved on as playing it would.
    Decision decide (int64_t k, SeqState& s) const
    {
        const int len = length();
        const uint32_t sd = seed();
        const float density = knob[ParamId::density], mutate = knob[ParamId::mutate], accentShare = knob[ParamId::accents];
        Decision d;
        switch (mode())
        {
            case SeqMode::pattern:
            {
                const int p = order (k, s, len);
                d = stepDecision (p);
                const int trig = (int) knob[ParamId::trig1 + p];
                if (trig == Trig::rest)
                {
                    // Density over 50 % fills rests with ghost notes.
                    d.play = density > 0.5f && unit (k, sd ^ 0x68e31da4u) < (density - 0.5f) * 2.0f;
                    d.stroke = Stroke::ghost, d.accent = d.slide = false;
                }
                else
                {
                    d.play = unit (k, sd ^ 0x5bd1e995u) < knob[ParamId::chance1 + p] || knob[ParamId::chance1 + p] >= 1.0f;
                    if (density < 0.5f && unit (k, sd ^ 0x1656667bu) < (0.5f - density) * 2.0f)
                        d.play = false;
                }
                // Mutate: some steps move by a degree or two each pass, a fresh choice each pass.
                const int64_t pass = k >= 0 ? k / len : (k - len + 1) / len;
                if (mutate > 0.0f && unit (pass * steps + p, sd ^ 0x9e3779b1u) < mutate)
                    d.degree += unit (pass * steps + p, sd ^ 0x85ebca6bu) < 0.5f ? -1 - (mutate > 0.6f) : 1 + (mutate > 0.6f);
                break;
            }
            case SeqMode::euclid:
            {
                const int p = order (k, s, len);
                d = stepDecision (p);
                const int pulses = (int) std::lround (density * (float) len);
                bool hit = pulses > 0 && ((p * pulses) % len) < pulses;
                if (mutate > 0.0f && unit (k, sd ^ 0xc2b2ae35u) < mutate * 0.5f)
                    hit = ! hit;
                d.play = hit && (unit (k, sd ^ 0x5bd1e995u) < knob[ParamId::chance1 + p] || knob[ParamId::chance1 + p] >= 1.0f);
                if (hit && pulses > 0)
                {
                    int before = 0;
                    for (int i = 0; i < p; ++i)
                        before += ((i * pulses) % len) < pulses;
                    const int accented = (int) std::lround (accentShare * (float) pulses);
                    d.accent = d.accent || (accented > 0 && ((before * accented) % pulses) < accented);
                }
                break;
            }
            case SeqMode::turing:
            {
                const uint32_t mask = (1u << len) - 1u; // len is at most 16 (length())
                const uint32_t out = (s.turing >> (len - 1)) & 1u;
                const uint32_t flip = unit (k, sd ^ 0x27d4eb2fu) < mutate * 0.5f ? 1u : 0u;
                s.turing = ((s.turing << 1) | (out ^ flip)) & mask;
                const uint32_t r = s.turing;
                const float pitchShare = (float) ((r * 2654435761u) >> 24) / 255.0f;
                const float gateShare = (float) ((r * 0x85ebca6bu + 0x1234567u) >> 24) / 256.0f;
                const float accentRoll = (float) ((r * 0xc2b2ae35u + 0x9e3779bu) >> 24) / 256.0f;
                const int p = (int) (((k % len) + len) % len);
                const Decision step = stepDecision (p);
                const int span = (int) std::lround (rangeOctaves (knob[ParamId::range]) * (float) scales[std::max (0, std::min (scale(), 11))].count);
                d.place = p;
                d.play = gateShare < density;
                d.degree = (int) std::lround ((pitchShare - 0.5f) * (float) span);
                d.stroke = step.stroke;
                d.accent = accentRoll < accentShare * 0.6f;
                d.slide = ((r ^ (r >> 3)) & 7u) == 7u;
                break;
            }
            case SeqMode::automaton:
            {
                const int p = order (k, s, len);
                const int64_t at = ((k % len) + len) % len;
                if (at == 0 && ! s.fresh)
                    evolve (s, len, k);
                d = stepDecision (p);
                d.play = ((s.cells >> p) & 1u) != 0
                      && (unit (k, sd ^ 0x5bd1e995u) < knob[ParamId::chance1 + p] || knob[ParamId::chance1 + p] >= 1.0f);
                d.accent = d.accent || (((s.born >> p) & 1u) != 0 && unit (k, sd ^ 0x7feb352du) < accentShare);
                break;
            }
            case SeqMode::bounce:
            {
                // The ball is dropped at each cycle's start (bounces queued by playDecision); other clocks rest.
                const int64_t at = ((k % len) + len) % len;
                d = stepDecision (0);
                d.place = (int) at;
                d.play = at == 0;
                d.slide = false;
                break;
            }
            case SeqMode::rhythm:
            {
                const int r = rhythmIndex();
                const int p = order (k, s, len);
                const int stroke = rhythmStroke (r, p);
                d = stepDecision (p);
                d.place = p;
                d.slide = false;
                if (stroke < 0)
                {
                    d.play = mutate > 0.0f && unit (k, sd ^ 0x68e31da4u) < mutate * 0.5f;
                    d.stroke = Stroke::ghost, d.accent = false;
                }
                else
                {
                    d.play = true;
                    d.stroke = stroke;
                    d.accent = stroke == Stroke::bass && unit (k, sd ^ 0x7feb352du) < accentShare;
                }
                break;
            }
            default: break;
        }
        return d;
    }

    // The automaton's next generation: each cell from itself and its two neighbours by Rule; Mutate flips a few; a dead
    // ring comes back from Seed.
    void evolve (SeqState& s, int len, int64_t k) const
    {
        const uint32_t rule = (uint32_t) knob[ParamId::rule];
        const uint32_t mask = (1u << len) - 1u;
        uint32_t next = 0;
        for (int i = 0; i < len; ++i)
        {
            const uint32_t l = (s.cells >> ((i + 1) % len)) & 1u, c = (s.cells >> i) & 1u, r = (s.cells >> ((i + len - 1) % len)) & 1u;
            next |= ((rule >> (l * 4 + c * 2 + r)) & 1u) << i;
        }
        const float mutate = knob[ParamId::mutate];
        if (mutate > 0.0f)
            for (int i = 0; i < len; ++i)
                if (unit (k * 16 + i, seed() ^ 0x165667b1u) < mutate * 0.25f)
                    next ^= 1u << i;
        next &= mask;
        ++s.generation;
        if (next == 0)
            next = seedCells (len, s.generation);
        s.born = next & ~s.cells;
        s.cells = next;
    }
    uint32_t seedCells (int len, int64_t generation) const
    {
        uint32_t cells = 0;
        for (int i = 0; i < len; ++i)
            if (unit (generation * 16 + i, seed() ^ 0x3c6ef372u) < std::max (0.1f, knob[ParamId::density]))
                cells |= 1u << i;
        return cells != 0 ? cells : 1u;
    }

    // The state a fresh start (Play, a new Seed or Rule) begins from.
    SeqState initialState (int64_t k) const
    {
        SeqState s;
        const int len = length();
        s.walk = (int) (((k % len) + len) % len) - 1;
        s.turing = bits32 ((int64_t) knob[ParamId::seed], 0x8f1bbcdcu) & ((1u << len) - 1u);
        s.cells = seedCells (len, 0);
        s.born = s.cells;
        s.generation = 0;
        s.fresh = true;
        return s;
    }

    // A step starts on this frame (clock k).
    void clock (int64_t k)
    {
        clockedAt = (int64_t) now, clockedLoud = false;
        if (! seqOn())
            return;
        if (fresh || reseed)
        {
            st = initialState (k);
            fresh = reseed = false;
#ifndef MYSTIK_SP16
            shownGeneration = ~0u; // the screen's generations start again
            if (telemetry != nullptr)
                for (auto& g : telemetry->generations) g.store (0, std::memory_order_relaxed);
#endif
        }
        preClockState = st, clockSnapshot = true; // a wrap told late decides this step again from here (relocate)
        const Decision d = decide (k, st);
        st.fresh = false;
        shownPlace = d.place;
        shownCycle = length();
        if (! d.play)
        {
            // The gate end before was held on for this step's slide, and the step does not play (Density, a Trig,
            // Length, the mode, Rate or a new Seed changed since): that gate ends now, or Hold would stay lit.
            if (slideHeld && owner < 0)
                voice.release();
            slideHeld = false;
            return;
        }
        slideHeld = false;
        clockedLoud = true;
#ifdef MYSTIK_SP16
        sounding = {};
#endif
        // The step takes the drum from a step pad: one struck on this frame gives way (a step plays at full force, so
        // it is never the softer, and it comes later), and a pad's or the page's audition's flam or roll hits still to
        // come are dropped. It takes it from every older strike too, and their gate ends still to come go: the page's
        // audition's, an older ball's (a loop shorter than Bounce's cycle drops a new one each time round), a step's
        // whose gate runs past a loop's wrap, or one a Rate change or a tempo change has left running past this step.
        // Each would end this step's Hold early; its own end comes in their place. A gate end due on this very frame
        // has fired first, except for the step a late wrap decides again (relocate, in transport()), which drops one
        // due on the frame it is told: harmless, as this step strikes on that frame. (One held for a slide into this
        // step is slideHeld.)
        padStep = -1;
        owner = -1;
        if (liveHitsQueued)
            dropLiveHits();
        dropQueued ([] (const Queued& q) { return q.kind == Queued::release; });
        playDecision (d, k);
    }

    // A step's sound: its strike (or its slide), the flam's or roll's further hits, a bounce's ball, and the gate's end.
    void playDecision (const Decision& d, int64_t k, float shift = 0.0f)
    {
        Hit h;
        h.force = d.force;
        h.stroke = d.stroke;
        h.accent = d.accent;
        h.slide = d.slide;
        h.hold = knob[ParamId::hold] > 0.0f;
        h.semis = shift + degreeSemis (d.degree, scale());
        const double stepFrames = isStep (k) && perFrame > 0.0 ? (clockBeat (k + 1) - clockBeat (k)) / perFrame : rate * 0.125;
        if (mode() == SeqMode::bounce && isStep (k))
        {
            bounce (h, k);
            return;
        }
        strikeWithStroke (h, stepFrames, k);
        if (isStep (k))
            enqueue (now + (uint64_t) std::max (1.0, knob[ParamId::gate] * stepFrames), Queued::release, Hit {}, k);
    }

    // Flam and Roll are further hits; the rest strike once. `k` is the sequence's clock for a step's hits (noClock: a
    // key's, a pad's or the page's, which are the player's own and complete across a Stop; see releaseGate).
    void strikeWithStroke (const Hit& h, double stepFrames = 0.0, int64_t k = noClock)
    {
        if (stepFrames <= 0.0)
            stepFrames = rate * 0.125;
        if (h.stroke == Stroke::flam && ! h.slide)
        {
            Hit grace = h;
            grace.stroke = Stroke::open, grace.force *= 0.45f, grace.accent = false;
            voice.strike (grace);
            Hit main = h;
            main.stroke = Stroke::open, main.follow = true;
            enqueue (now + (uint64_t) hitFrames (0.022 * rate), Queued::hit, main, liveMark, isStep (k));
            return;
        }
        if (h.stroke == Stroke::roll && ! h.slide)
        {
            // Four hits speeding up (each gap 0.7 of the one before) over 85 % of the step, fading.
            const double first = 0.85 * stepFrames / (1.0 + 0.7 + 0.49);
            double at = 0.0, gap = first;
            const float force[4] = { 1.0f, 0.8f, 0.65f, 0.55f };
            for (int i = 0; i < 4; ++i)
            {
                Hit r = h;
                r.stroke = Stroke::open, r.force = h.force * force[i], r.accent = h.accent && i == 0, r.follow = i > 0;
                if (i == 0)
                    voice.strike (r);
                else
                    enqueue (now + (uint64_t) hitFrames (at), Queued::hit, r, liveMark, isStep (k));
                at += gap, gap *= 0.7;
            }
            return;
        }
        voice.strike (h);
    }

    // Bounce: the ball dropped now; Density bounces in 90 % of the cycle, each Curve of the one before and softer.
    void bounce (const Hit& first, int64_t k)
    {
        const int len = length();
        const double cycle = (clockBeat (k + len) - clockBeat (k)) / perFrame;
        const int count = 2 + (int) std::lround (knob[ParamId::density] * 14.0f);
        const double r = bounceRatio (knob[ParamId::curve]);
        const double gap0 = 0.9 * cycle * (1.0 - r) / (1.0 - std::pow (r, count));
        double at = 0.0, gap = gap0;
        for (int j = 0; j < count; ++j)
        {
            const Decision step = stepDecision (j % len);
            Hit h = first;
            h.semis = degreeSemis (step.degree, scale());
            h.stroke = step.stroke == Stroke::flam || step.stroke == Stroke::roll ? Stroke::open : step.stroke;
            h.force = std::pow ((float) r, 0.6f * (float) j);
            h.accent = j == 0 && knob[ParamId::accents] > 0.0f;
            h.slide = false;
            h.follow = j > 0;
            double jitter = 0.0;
            if (knob[ParamId::mutate] > 0.0f && j > 0)
                jitter = (unit (k * 32 + j, seed() ^ 0x94d049bbu) - 0.5f) * knob[ParamId::mutate] * 0.6 * gap;
            if (j == 0)
                voice.strike (h);
            else
                enqueue (now + (uint64_t) std::max (1.0, at + jitter), Queued::hit, h, ballClock, true);
            at += gap, gap *= r;
        }
        enqueue (now + (uint64_t) std::max (1.0, 0.95 * cycle), Queued::release, Hit {}, noClock);
    }

    // --- The queue of hits and gate ends still to come (time order) -------------------------------------------------
    struct Queued
    {
        enum Kind : uint8_t { hit, release };
        uint64_t at;
        Kind kind;
#ifdef MYSTIK_SP16
        bool sequenced;
        Hit h;
        int64_t clock;
        StrikeSource source {};
#else
        Hit h;
        int64_t clock;
        bool sequenced; // the sequence's own hit (a step's flam, roll or bounce): it dies with Stop (releaseGate)
#endif
    };
    // A full queue (bounces of balls dropped faster than they land, as a loop shorter than Bounce's cycle drops one
    // each time round; a burst of rolls) drops a hit, never a gate end: one lost would leave Hold lit with nothing to
    // end it. A gate end takes the place of the hit due last, or, with none queued, of the gate end due first (an older
    // strike's: this newer strike's own end is the one that must come).
    void enqueue (uint64_t at, Queued::Kind kind, const Hit& h, int64_t k, bool sequenced = false)
    {
        if (queueSize == queueCapacity)
        {
            if (kind == Queued::hit)
                return;
            int gone = 0;
            for (int i = queueSize - 1; i >= 0; --i)
                if (queue[i].kind == Queued::hit)
                {
                    gone = i;
                    break;
                }
            for (int j = gone; j + 1 < queueSize; ++j)
                queue[j] = queue[j + 1];
            --queueSize;
        }
        liveHitsQueued |= kind == Queued::hit && (k == padClock || k == auditionClock);
        int i = queueSize++;
        while (i > 0 && queue[i - 1].at > at)
            queue[i] = queue[i - 1], --i;
#ifdef MYSTIK_SP16
        queue[i] = { at, kind, sequenced, h, k, kind == Queued::hit ? sounding : StrikeSource {} };
#else
        queue[i] = { at, kind, h, k, sequenced };
#endif
    }
    void fireQueued()
    {
#ifdef MYSTIK_SP16
        // Simultaneous Rolls can leave sixteen repeats due together.
        // None of the handlers enqueue. Move the remaining suffix once.
        int due = 0;
        do
            fire (queue[due++]);
        while (due < queueSize && queue[due].at <= now);
        queueSize -= due;
        if (queueSize) std::memmove (queue, queue + due, queueSize * sizeof (Queued));
    }
    void fire (const Queued& q)
    {
#else
        const Queued q = queue[0];
        for (int i = 1; i < queueSize; ++i)
            queue[i - 1] = queue[i];
        --queueSize;
#endif
        if (q.kind == Queued::hit)
        {
#ifdef MYSTIK_SP16
            sounding = q.source;
#endif
            voice.strike (q.h);
            return;
        }
        // A gate's end: held on if the next step slides into its note.
        if (isStep (q.clock) && playing && seqOn())
        {
            SeqState ahead = st;
            const Decision next = decide (q.clock + 1, ahead);
            if (next.play && next.slide && mode() != SeqMode::bounce)
            {
                slideHeld = true; // clock() ends it if that step does not play after all
                return;
            }
        }
        if (owner >= 0)
            return; // the step pad or key that struck last, still held: its Hold ends with its note
        // No held key plays the drum: none is held, or the drum was taken from the keys still held (the sequence's own
        // gate ends are gone after a Stop, see releaseGate). So an audition's gate ends at its time even with an older
        // key held: that key's note off, later, ends nothing.
        voice.release();
    }
    // The gate ends now (Stop, or the Sequencer switched off): its queued ends go, and with them the sequence's
    // own hits still to come (a roll's, a bounce's), which belong to the playing that just stopped. A key's, a
    // step pad's or the page's further hits stay: they are live playing, which a Stop does not choke. The key or step
    // pad that struck last and is still held keeps its Hold too: it ends with the key. So does the page's audition,
    // whose gate end is still to come only while no step has taken the drum from it: it ends at its time.
    void releaseGate()
    {
        bool auditioning = false;
#ifdef MYSTIK_SP16
        dropQueued ([&] (const Queued& q) {
            if (q.kind == Queued::release && q.clock == auditionClock)
            {
                auditioning = true;
                return false;
            }
            return q.kind == Queued::release || q.sequenced;
        });
#else
        for (int i = 0; i < queueSize; ++i)
            if (queue[i].kind == Queued::release && queue[i].clock == auditionClock)
                auditioning = true;
            else if (queue[i].kind == Queued::release || queue[i].sequenced)
            {
                for (int j = i; j + 1 < queueSize; ++j)
                    queue[j] = queue[j + 1];
                --queueSize, --i;
            }
#endif
        slideHeld = false;
        if (! auditioning && owner < 0)
            voice.release();
    }
    // The queued hits and gate ends `gone` picks, dropped.
    template <class Pick> void dropQueued (Pick gone)
    {
#ifdef MYSTIK_SP16
        // Compact once, preserving the order of hits at the same time.
        // A channel choke can remove all 48 scheduled repeats together.
        int keep = 0;
        for (int i = 0; i < queueSize; ++i)
            if (! gone (queue[i]))
            {
                if (keep != i) queue[keep] = queue[i];
                ++keep;
            }
        queueSize = keep;
#else
        for (int i = 0; i < queueSize; ++i)
            if (gone (queue[i]))
            {
                for (int j = i; j + 1 < queueSize; ++j)
                    queue[j] = queue[j + 1];
                --queueSize, --i;
            }
#endif
    }
    // A step pad's or the page's audition's flam or roll hits still to come, dropped when the sequence strikes.
    void dropLiveHits()
    {
        dropQueued ([] (const Queued& q) { return q.kind == Queued::hit && (q.clock == padClock || q.clock == auditionClock); });
        liveHitsQueued = false;
    }

    // Seq Mode leaves Bounce (a knob, a preset or a state): the hits its balls have still to come, up to a whole cycle's,
    // are dropped. Their gate end (the queue's one of noClock) comes now, or Hold would go on for the rest of the cycle.
    void dropBall()
    {
        dropQueued ([] (const Queued& q) { return q.kind == Queued::hit && q.clock == ballClock; });
        for (int i = 0; i < queueSize; ++i)
            if (queue[i].kind == Queued::release && queue[i].clock == noClock)
            {
                Queued end = queue[i];
                end.at = std::min (end.at, now);
                for (int j = i; j > 0; --j)
                    queue[j] = queue[j - 1];
                queue[0] = end;
            }
    }

    // --- For the screen --------------------------------------------------------------------------------------------
    void publishScope (const float* out, uint32_t n)
    {
        if (telemetry == nullptr)
            return;
        uint32_t at = scopeWrite;
        for (uint32_t i = 0; i < n; ++i)
        {
            if (out[i] == 0.0f && scopeZeros >= (uint32_t) Telemetry::scopeSize)
                continue; // the ring is all silence already: nothing to show moving
            scopeZeros = out[i] == 0.0f ? scopeZeros + 1 : 0;
            telemetry->scope[at].store (out[i], std::memory_order_relaxed), at = (at + 1) & (Telemetry::scopeSize - 1);
        }
        scopeWrite = at;
#ifdef MYSTIK_SP16
        if (scopeValid < 1024) scopeValid = std::min (1024u, scopeValid + n);
#else
        lightCounter += n;
        // The light's trail: a value every 10.7 ms at 48 kHz (512 frames).
        while (lightCounter >= 512)
        {
            lightCounter -= 512;
            telemetry->lightTrail[lightWrite].store (voice.lightLevel(), std::memory_order_relaxed);
            lightWrite = (lightWrite + 1) & (Telemetry::lightSize - 1);
            telemetry->lightAt.store (lightWrite, std::memory_order_release);
        }
#endif
    }
    void publish()
    {
        if (telemetry == nullptr)
            return;
        auto& t = *telemetry;
#ifdef MYSTIK_SP16
        t.scopeState.store ((scopeValid << 16) | scopeWrite, std::memory_order_release);
#else
        t.scopeAt.store (scopeWrite, std::memory_order_release);
#endif
        t.light.store (voice.lightLevel(), std::memory_order_relaxed);
        t.place.store (seqOn() && playing ? shownPlace : -1, std::memory_order_relaxed);
#ifndef MYSTIK_SP16
        t.cycle.store (shownCycle, std::memory_order_relaxed);
        t.mode.store (mode(), std::memory_order_relaxed);
#endif
        t.turing.store (st.turing, std::memory_order_relaxed);
        t.cells.store (st.cells, std::memory_order_relaxed);
#ifndef MYSTIK_SP16
        if ((uint32_t) st.generation != shownGeneration || st.cells != shownCells)
        {
            shownGeneration = (uint32_t) st.generation, shownCells = st.cells;
            t.generations[shownGeneration % Telemetry::history].store (st.cells, std::memory_order_relaxed);
            t.generationAt.store (shownGeneration, std::memory_order_release);
            t.generationsSeen.store (std::min<uint32_t> (shownGeneration + 1, Telemetry::history), std::memory_order_relaxed);
        }
        t.running.store (seqOn() && playing, std::memory_order_relaxed);
        t.force.store (voice.lastStrikeForce(), std::memory_order_relaxed);
        t.accent.store (voice.lastStrikeAccented(), std::memory_order_relaxed);
        t.strikes.store (voice.strikeCount(), std::memory_order_release);
        t.renders.store (++renders, std::memory_order_relaxed);
#endif
    }

    Telemetry* telemetry = nullptr;
    Voice voice;
    Effects fx;
    double rate = 48000.0, perFrame = 0.0, position = 0.0;
    double reached = -1.0e300; // the furthest place the steps got to while the place stepped back (a hold); none
    float knob[ParamId::count] {};
    bool voiceDirty = true, fxDirty = true;
    bool playing = false, fresh = false, reseed = false, regridWanted = false, seedChanged = false;
    int64_t lastStep = -1, clockedAt = 0;
    bool clockedLoud = false;
    uint64_t now = 0;
    uint32_t lastBlock = 0, regenerations = 0;
    SeqState st;
    SeqState preClockState; // `st` as the last clock found it, for deciding that step again on a late wrap
    bool clockSnapshot = false;
#ifdef MYSTIK_SP16
    StrikeSource sounding, pendingPad;
#else
    HeldKey heldKeys[16] {};
#endif
    int held = 0;
    int padStep = -1;       // the step pad struck on this frame, still to play (-1: none)
    int padShift = 0;       // its bank's semitones
    int padKey = -1;        // and its key
    float padVelocity = 0.0f;
    // The key or step pad that struck the drum last (a slide back to a held key counts), while it is held and nothing
    // has taken the drum from it since (a step that plays, the page's audition, a newer key or pad): its note off ends
    // Hold, even when the sequence runs by then (it took the drum before), and while it is held
    // neither a Stop, the sequencer switched off nor a gate end ends it. -1: none.
    int owner = -1;
    // A step's gate end was held on for the next step's slide, which has not played yet: if that step does not play
    // after all, its clock ends the gate.
    bool slideHeld = false;
    // Whose flam or roll strikeWithStroke queues the further hits of: a step pad's (padClock), the page's audition's
    // (auditionClock), a key's or a step's (noClock). A step that plays drops the pad's and the audition's.
    int64_t liveMark = noClock;
    bool liveHitsQueued = false;
    static constexpr int queueCapacity = 48;
    Queued queue[queueCapacity] {};
    int queueSize = 0;
    int shownPlace = -1, shownCycle = 16;
    uint32_t shownGeneration = 0, shownCells = 0, scopeWrite = 0, scopeZeros = 0, lightWrite = 0, lightCounter = 0, renders = 0;
#ifdef MYSTIK_SP16
    uint32_t scopeValid = 0;
#endif
#ifdef MYSTIK_SP16
    // Keep the full keyboard off the lines containing the active gate
    // and clock. Multiple channels and note IDs still share each pitch.
    alignas (32) HeldKey heldKeys[128] {};
#endif
};
} // namespace mystik
