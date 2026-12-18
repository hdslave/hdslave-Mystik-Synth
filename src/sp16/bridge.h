// State shared by the SP-16 panel and its CLAP adapter. Only the atomics and
// published queue entries cross threads. The engine stays on the audio side.
#pragma once

#include "engine.h"
#include <clap/clap.h>
#include <sixteen/screen.h>
#include <sixteen/screen-v1.h>
#include <array>
#include <memory>

namespace mystik::sp16
{
using Id = uint32_t;
namespace P = ParamId;
constexpr Id none = CLAP_INVALID_ID;

// Keep the patch generation and value in one lock-free word. An event
// processed in the previous patch cannot overwrite a newly loaded row,
// even when the old and new presets happened to contain the same value.
struct Parameter
{
    struct State { float value; uint32_t serial; };
    static_assert (std::atomic<State>::is_always_lock_free);
    std::atomic<State> state { State {} };

    float load (std::memory_order order) const { return state.load (order).value; }
    void store (float v, std::memory_order order) // main thread
    {
        state.store ({ v, state.load (std::memory_order_relaxed).serial }, order);
    }
    bool publish (float v, uint32_t serial) // audio thread, never wait
    {
        auto old = state.load (std::memory_order_relaxed);
        return old.serial == serial && state.compare_exchange_strong (old, { v, serial }, std::memory_order_relaxed);
    }
};

// Ordered SPSC stream. Reserve the end of every open gesture even when the
// host stops draining events. A declined event stays at the head for retry.
struct Reports
{
    struct Item { Id id; uint16_t type; float value; uint32_t generation; };
    static constexpr uint32_t capacity = 512;
    Item items[capacity];
    std::atomic<uint32_t> read { 0 }, write { 0 }, generation { 0 };
    Id held[2] { none, none }; // one finger, at most two axes
    bool pending = false, edited = false;

    bool put (Id id, float value, int axis, Parameter& target)
    {
        uint32_t at = write.load (std::memory_order_relaxed);
        const bool start = held[axis] == none;
        const unsigned reserved = (held[0] != none) + (held[1] != none);
        if (at - read.load (std::memory_order_acquire) + reserved + (start ? 3 : 1) > capacity)
            return false;
        const auto gen = generation.load (std::memory_order_relaxed);
        if (start)
        {
            items[at++ % capacity] = { id, CLAP_EVENT_PARAM_GESTURE_BEGIN, 0, gen };
            held[axis] = id;
        }
        items[at++ % capacity] = { id, CLAP_EVENT_PARAM_VALUE, value, gen };
        target.store (value, std::memory_order_relaxed);
        write.store (at, std::memory_order_release);
        pending = edited = true;
        return true;
    }

    void finish()
    {
        uint32_t at = write.load (std::memory_order_relaxed);
        for (Id& id : held)
            if (id != none)
            {
                items[at++ % capacity] = { id, CLAP_EVENT_PARAM_GESTURE_END, 0, generation.load() };
                id = none;
                pending = true;
            }
        write.store (at, std::memory_order_release);
    }

    bool drain (const clap_output_events* out, const clap_input_events* in, const Parameter* values)
    {
        auto at = read.load (std::memory_order_relaxed);
        const auto end = write.load (std::memory_order_acquire);
        if (at == end) return true; // no write to the producer's cache line when idle
        // Host edits supersede older touch values even if the host is
        // still refusing output. Only the consumer owns [at, end). Keep
        // both ends of every gesture and every unrelated axis.
        enum : uint8_t { unchecked, current, superseded };
        std::array<uint8_t, P::count> status {};
        const uint32_t count = in ? in->size (in) : 0;
        for (uint32_t i = 0; i < count; ++i)
        {
            const auto* e = in->get (in, i);
            if (e->space_id != CLAP_CORE_EVENT_SPACE_ID || e->type != CLAP_EVENT_PARAM_VALUE) continue;
            const Id id = reinterpret_cast<const clap_event_param_value*> (e)->param_id;
            if (id < P::count) status[id] = superseded;
        }
        // A touch can also arrive after the previous drain but before a
        // host event overwrites the same parameter. Check the last report
        // on each axis, keeping all intermediate points of a current drag.
        for (auto i = end; i != at; )
        {
            auto& m = items[--i % capacity];
            if (m.type != CLAP_EVENT_PARAM_VALUE || m.id >= P::count) continue;
            auto& state = status[m.id];
            if (state == unchecked)
                state = values[paramIndex (m.id)].load (std::memory_order_relaxed) == m.value ? current : superseded;
            if (state == superseded) m.id = none;
        }
        for (; at != end; ++at)
        {
            const auto& m = items[at % capacity];
            if (m.type == CLAP_EVENT_PARAM_VALUE)
            {
                // A preset supersedes queued values. Always balance the gestures.
                if (m.id == none || m.generation != generation.load (std::memory_order_acquire)) continue;
                clap_event_param_value v {};
                v.header = { sizeof (v), 0, CLAP_CORE_EVENT_SPACE_ID, m.type, CLAP_EVENT_IS_LIVE };
                v.param_id = m.id;
                v.note_id = v.port_index = v.channel = v.key = -1;
                v.value = m.value;
                if (! out || ! out->try_push (out, &v.header)) break;
            }
            else
            {
                clap_event_param_gesture g { { sizeof (g), 0, CLAP_CORE_EVENT_SPACE_ID, m.type, CLAP_EVENT_IS_LIVE }, m.id };
                if (! out || ! out->try_push (out, &g.header)) break;
            }
        }
        read.store (at, std::memory_order_release);
        return at == end;
    }
};

// The membrane is monophonic. Keep CLAP ownership separate from the
// keyboard stack so an older off or choke cannot cut a newer strike.
struct Notes
{
    using Note = StrikeSource;
    int count = 0, pending = 0;
    // process() calls in a row in which the host refused the NOTE_END offered. After `patience` of them the plug-in
    // stops asking to be run for its ends, so it can sleep; they go with the next call the host makes on its own.
    int refused = 0;
    static constexpr int patience = 64;
    uint32_t strikes = 0;
    bool sustaining = false, pitch = false, allHeld = true, rawNotes = false, unindexed = false;

    // An address can outlive key-up, or finish while the key is down.
    // Reserve room for held keys, scheduled hits and two DriftOS batches.
    // Small chains let each held key and queued hit mark its own address
    // without searching through the whole keyboard for every note.
    static constexpr int capacity = 832;
    // Only validated note-ons enter this list. Key and channel fit in
    // bytes. Reserve the top bit of the one-based link for this block.
    static constexpr uint16_t active = 0x8000;
    struct Entry
    {
        int32_t id;
        uint8_t channel, key;
        uint16_t link;

        bool matches (Note n) const { return id == n.id && channel == n.channel && key == n.key; }
    };
    static_assert (sizeof (Entry) == 8 && capacity < active);
    alignas (32) Entry ends[capacity];
    uint16_t first[256] {};
    Note live[256];

    void reset()
    {
        count = pending = refused = 0;
        rawNotes = unindexed = false;
        sustaining = false;
        allHeld = true;
        std::fill_n (first, 256, 0);
    }

    // Odd weights mix each byte into the high byte. Consecutive IDs stay
    // close together, while strides of 256 also spread over the table.
    static uint8_t bucket (int32_t id, int key)
    {
        if (id < 0) return uint8_t (key);
        return uint8_t ((uint32_t (id) * 0x0103070bu) >> 24);
    }

    bool mark (Note n)
    {
        auto i = first[bucket (n.id, n.key)];
        while (i)
        {
            auto& e = ends[i - 1];
            if (e.matches (n))
            {
                if (e.link & active) return false;
                e.link |= active;
                return true;
            }
            i = e.link & ~active;
        }
        return false;
    }

    bool start (Note n)
    {
        // A restart at the same address before delivery supersedes its
        // old end, including an end refused by the previous process call.
        if (pending == capacity) { unindexed = true; return true; }
        const auto b = bucket (n.id, n.key);
        const auto link = first[b];
        for (auto i = link; i; i = ends[i - 1].link)
            if (ends[i - 1].matches (n)) return true;
        ends[pending] = { n.id, uint8_t (n.channel), uint8_t (n.key), link };
        first[b] = ++pending;
        return false;
    }

    // Hand a completely retired list to the host. Leave the index alone
    // until the host actually accepts output. On a partial drain, relink
    // the remaining suffix in insertion order.
    [[gnu::noinline]] bool drain (const clap_output_events* out, clap_event_note& e)
    {
        sustaining = false;
        if (!out) return false;
        int sent = 0;
        for (; sent < pending; ++sent)
        {
            const auto& n = ends[sent];
            e.note_id = n.id;
            e.channel = n.channel;
            e.key = n.key;
            if (!out->try_push (out, &e.header)) break;
        }
        if (!sent) return false;
        if (pending == 1)
        {
            first[bucket (ends[0].id, ends[0].key)] = 0;
            pending = 0;
            allHeld = true;
            return true;
        }
        // For a large batch, clear the 16 cache lines of bucket heads
        // in bulk instead of hashing every retired address a second time.
        if (pending > 32) std::fill_n (first, 256, 0);
        else
            for (int i = 0; i < pending; ++i)
                first[bucket (ends[i].id, ends[i].key)] = 0;
        const int total = pending;
        pending = 0;
        for (int i = sent; i < total; ++i)
        {
            const auto n = ends[i];
            auto& slot = first[bucket (n.id, n.key)];
            ends[pending] = { n.id, n.channel, n.key, slot };
            slot = ++pending;
        }
        if (!pending) allHeld = true;
        return !pending;
    }

    [[gnu::noinline]] bool finish (const Engine& engine, const clap_output_events* out, uint32_t frame, bool input)
    {
        // Skip the list between repeats of a roll or while holding a
        // chord. Revisit every event, strike, release and mode change.
        const bool slide = engine.canSlideBack();
        // A stack built entirely from note-ons has no pending releases.
        // Every member is still a slide destination, even on a full keyboard.
        if (slide && allHeld) return true;
        const bool held = engine.sustainingNotes();
        if (!input && sustaining && held && pitch == slide && strikes == engine.strikeCount())
            return true;
        strikes = engine.strikeCount();
        pitch = slide;
        sustaining = held;

        // CLAP ignores NOTE_END time. Decide after all strikes in this
        // block, and keep the output sorted after parameter reports.
        // Stop at the last distinct match. A roll may have three more
        // hits queued at the same address.
        int missing = pending;
        engine.activeStrikes ([&] (Note n) { return mark (n) && --missing == 0; });
        if (slide)
            for (int i = 0; i < count && missing; ++i)
                if (mark (live[i])) --missing;
        if (!missing)
        {
            for (int i = 0; i < pending; ++i) ends[i].link &= ~active;
            return true;
        }

        // A one-shot can retire while its key remains down. In that case
        // the end index alone can no longer rule out a keyboard restart.
        if (!slide && count) unindexed = true;
        clap_event_note e {};
        e.header = { sizeof e, frame, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_END, 0 };
        if (missing == pending)
        {
            if (!engine.finalEndPending()) return drain (out, e);
            // Keep only the last address through the remaining sound.
            sustaining = false;
            if (pending == 1) return true;
            ends[pending - 1].link |= active;
        }
        const int total = pending;
        pending = 0;
        bool retry = false;
        for (int i = 0; i < total; ++i)
        {
            const auto n = ends[i];
            // Chains point back in insertion order. The oldest entry
            // clears its bucket before any survivor links into it.
            auto& slot = first[bucket (n.id, n.key)];
            if (!(n.link & ~active)) slot = 0;
            if (!retry && !(n.link & active))
            {
                e.note_id = n.id;
                e.channel = n.channel;
                e.key = n.key;
                if (out && out->try_push (out, &e.header)) continue;
                retry = true;
                sustaining = false;
            }
            ends[pending] = { n.id, n.channel, n.key, slot };
            slot = ++pending;
        }
        return !retry;
    }

    // The most recent owner of a pitch goes at the end of the stack.
    [[gnu::noinline]] void forgetRestart (const clap_event_note& n)
    {
        for (int i = count - 1; i >= 0; --i)
            if (live[i].id == n.note_id && live[i].channel == n.channel && live[i].key == n.key)
            {
                for (int k = i + 1; k < count; ++k) live[k - 1] = live[k];
                --count;
                break;
            }
    }

    void handle (Engine& engine, const clap_event_note& n)
    {
        if (n.port_index > 0) return;
        if (n.header.type == CLAP_EVENT_NOTE_ON)
        {
            if (n.key < 0 || n.key > 127 || n.channel < 0 || n.channel > 15 || n.port_index != 0 || n.note_id < -1) return;
            if (!count) unindexed = false;
            const bool restart = start ({ n.note_id, n.channel, n.key });
            // Every strike sounds. Only distinct addresses have independent releases.
            if (count && (restart || unindexed))
                forgetRestart (n);
            if (count == 256) { allHeld = false; return; }
            live[count++] = { n.note_id, n.channel, n.key };
            engine.noteOn (n.key, n.velocity >= 0. ? (float) std::min (n.velocity, 1.) : 0.f, n.note_id, n.channel);
            return;
        }
        allHeld = false;
        const bool cut = n.header.type == CLAP_EVENT_NOTE_CHOKE;
        if (n.key < 0 && n.channel < 0 && n.note_id < 0)
        {
            count = 0;
            if (cut) engine.allSoundOff(); // Hard stop includes echo and space.
            else engine.noteOff (-1);
            return;
        }
        const Note target { n.note_id, n.channel, n.key };
        // Release and choke have different lifetimes. A released flam
        // still belongs to its note, even when a sibling holds the key.
        if (cut) engine.chokeNote (target);
        // A single addressed pitch is the common DriftOS path. Compact
        // survivors without rewriting the unchanged prefix of the list.
        if (target.key >= 0)
        {
            bool remains = false, newestRemoved = false;
            int kept = 0;
            for (int i = 0; i < count; ++i)
            {
                const auto a = live[i];
                if (a.key == target.key)
                {
                    newestRemoved = a.matches (target);
                    if (newestRemoved) continue;
                    remains = true;
                }
                if (kept != i) live[kept] = a;
                ++kept;
            }
            if (count == kept) return;
            count = kept;
            // An older ID can leave without changing the pitch stack.
            // Raw MIDI also edits that stack, outside this CLAP list.
            if (remains)
            {
                if (newestRemoved || rawNotes) engine.rebindKeys (live, count, rawNotes);
            }
            else if (rawNotes)
            {
                // No CLAP sibling remains, but a raw key may still hold this pitch. forget() by key would
                // take whichever entry was remembered first (possibly the raw one), leaving the released
                // CLAP entry held and Hold stuck on it. Drop the released strikes by identity first; if a
                // raw strike still holds the pitch, the drum keeps sounding from it now (owner/sounding move
                // to it, as a slide-back strike does) so its note-off ends Hold.
                engine.forgetSource (target);
                if (! engine.keyHeld (target.key))
                {
                    if (cut) engine.forgetChokedKey (target.key);
                    else engine.noteOff (target.key);
                }
                else if (engine.ownerKey () == target.key && engine.soundingIs (target))
                    engine.adoptHeld (target.key);
            }
            else if (cut) engine.forgetChokedKey (target.key);
            else engine.noteOff (target.key);
            return;
        }
        releaseMatching (engine, target, cut);
    }

    [[gnu::noinline]] void releaseMatching (Engine& engine, Note target, bool cut)
    {
        // Four words cover the keyboard. Visit only the keys that lost
        // their last owner, in ascending order for pitch-mode slides.
        uint32_t released[4] {}, held[4] {};
        int kept = 0;
        for (int i = 0; i < count; ++i)
        {
            const Note a = live[i];
            const unsigned word = a.key >> 5;
            const uint32_t bit = 1u << (a.key & 31);
            if (a.matches (target))
                released[word] |= bit;
            else
                held[word] |= bit, live[kept++] = a;
        }
        count = kept;
        // The sounding strike retains its own ID. A later pitch slide
        // must use the chronological order of the surviving notes.
        for (int i = 0; i < 4; ++i)
            if (released[i] & held[i])
            {
                engine.rebindKeys (live, count, rawNotes);
                break;
            }
        for (int i = 0; i < 4; ++i)
            for (uint32_t mask = released[i] & ~held[i]; mask; mask &= mask - 1)
            {
                const int k = 32 * i + __builtin_ctz (mask);
                if (cut) engine.forgetChokedKey (k);
                else engine.noteOff (k);
            }
    }
};
} // namespace mystik::sp16
