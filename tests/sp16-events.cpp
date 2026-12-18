// Exercise the SP-16 binary through CLAP, including cases outside the normal host test.
#include "params.h"
#include "sp16/canvas.h"
#include <clap/clap.h>
#include <sixteen/screen.h>
#include <dlfcn.h>
#include <atomic>
#include <thread>
#include <chrono>
#include <cassert>
#include <cmath>
#include <limits>
#include <vector>

namespace P = mystik::ParamId;
using Header = clap_event_header;
const clap_plugin_factory* factory;
int processRequests = 0;
const clap_host host{CLAP_VERSION,
                     nullptr,
                     "SP16 probes",
                     "",
                     "",
                     "1",
                     [] (const clap_host*, const char*) -> const void* { return nullptr; },
                     nullptr,
                     [] (const clap_host*) { ++processRequests; },
                     [] (const clap_host*) {}};
using Pixels = std::vector<uint32_t>;
struct Test
{
    const clap_plugin* p = factory->create_plugin (factory, &host, "com.hdslave.mystik");
    const sixteen_plugin_screen_t* ui;
    const clap_plugin_params* params;
    bool opened = false;
    float audio[2][64] {};
    double reported = -1;
    std::vector<clap_event_note> ended;
    int room = 256;
    bool connected = true;
    uint32_t lastTime = 0;
    std::atomic<int> stage{0};
    bool pauseAfterPress = false;
    int secondReads = 0;
    const Header* events[2];
    uint32_t count = 0, pos = 0;
    clap_input_events in{this, [] (const clap_input_events* l) { return static_cast<Test*> (l->ctx)->count; },
                         [] (const clap_input_events* l, uint32_t i)
                         {
                             auto& t = *static_cast<Test*> (l->ctx);
                             if (t.stage.load () == 1 && (!t.pauseAfterPress || (i == 1 && ++t.secondReads == 2)))
                             {
                                 t.stage.store (2);
                                 while (t.stage.load () == 2)
                                     std::this_thread::yield ();
                             }
                             return t.events[i];
                         }};
    clap_output_events out{this, [] (const clap_output_events* l, const Header* e)
                           {
                               auto& t = *static_cast<Test*> (l->ctx);
                               assert (e->time >= t.lastTime);
                               t.lastTime = e->time;
                               if (e->type == CLAP_EVENT_NOTE_END)
                               {
                                   assert (e->size == sizeof (clap_event_note) && !e->space_id && !e->flags);
                                   if (!t.room) return false;
                                   --t.room;
                                   t.ended.push_back (*reinterpret_cast<const clap_event_note*> (e));
                               }
                               if (e->type == CLAP_EVENT_PARAM_VALUE)
                               {
                                   const auto* v = reinterpret_cast<const clap_event_param_value*> (e);
                                   if (v->param_id == P::timbre)
                                       static_cast<Test*> (l->ctx)->reported = v->value;
                               }
                               return true;
                           }};
    Test ()
    {
        assert (p && p->init (p));
        ui = static_cast<const sixteen_plugin_screen_t*> (p->get_extension (p, SIXTEEN_EXT_SCREEN));
        params = static_cast<const clap_plugin_params*> (p->get_extension (p, CLAP_EXT_PARAMS));
        assert (ui && params && p->activate (p, 44100, 1, 64));
        set (P::echo, 0);
        set (P::space, 0);
        set (P::crush, 0);
    }
    void start () { assert (p->start_processing (p)); }
    void open ()
    {
        ui->on_open (p, 780, 285);
        opened = true;
    }
    void close ()
    {
        ui->on_close (p);
        opened = false;
    }
    void tap (int x, int y) { assert (ui->touch (p, 0, x, y) && ui->touch (p, 2, x, y)); }
    ~Test ()
    {
        if (opened)
            close ();
        p->stop_processing (p);
        p->deactivate (p);
        p->destroy (p);
    }
    static clap_event_param_value param (clap_id id, double value)
    {
        clap_event_param_value v{};
        v.header = {sizeof v, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0};
        v.param_id = id;
        v.note_id = v.port_index = v.key = v.channel = -1;
        v.value = value;
        return v;
    }
    void set (clap_id id, double value)
    {
        auto v = param (id, value);
        count = 1;
        events[0] = &v.header;
        lastTime = 0;
        params->flush (p, &in, &out);
    }
    double get (clap_id id)
    {
        double v;
        assert (params->get_value (p, id, &v));
        return v;
    }
    float run (const Header* e = nullptr, const Header* other = nullptr, uint32_t frames = 64, int late = -1)
    {
        float* lr[] = {audio[0], audio[1]};
        clap_audio_buffer b{lr, nullptr, 2, 0, 0};
        clap_event_transport tr{};
        tr.flags =
            CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | (late >= 0 ? CLAP_TRANSPORT_IS_PLAYING : 0);
        tr.tempo = 120;
        tr.song_pos_beats = std::llround ((pos + std::max (0, late)) * 2. / 44100 * CLAP_BEATTIME_FACTOR);
        count = (e != nullptr) + (other != nullptr);
        events[0] = e;
        events[1] = other;
        lastTime = 0;
        clap_process proc{pos, frames, &tr, nullptr, &b, 0, 1, &in, connected ? &out : nullptr};
        assert (p->process (p, &proc) != CLAP_PROCESS_ERROR);
        assert (lastTime < frames);
        pos += frames;
        float peak = 0;
        for (auto c : lr)
            for (unsigned i = 0; i < frames; ++i)
                peak = std::max (peak, std::abs (c[i]));
        return peak;
    }
    float tail (int n)
    {
        float peak = 0;
        for (int i = 0; i < n; ++i)
            peak = std::max (peak, run ());
        return peak;
    }
    bool repaint (Pixels& px)
    {
        sixteen_screen_surface_t surface{sizeof surface, 2, px.data (), 780, 285, 780, 0, 0};
        sixteen_screen_rect_t rect{};
        return ui->render (p, &surface, false, &rect, 1) == 1;
    }
    Pixels draw ()
    {
        Pixels px (780 * 285);
        sixteen_screen_surface_t s{sizeof s, 2, px.data (), 780, 285, 780, 0, 0};
        sixteen_screen_rect_t rect{};
        assert (ui->render (p, &s, true, &rect, 1) == 1);
        return px;
    }
};
int different (const Pixels& a, const Pixels& b, int x, int y, int w, int h)
{
    int count = 0;
    for (int j = y; j < y + h; ++j)
        for (int i = x; i < x + w; ++i)
            count += a[j * 780 + i] != b[j * 780 + i];
    return count;
}
float transport (int size, int late)
{
    Test t;
    t.start ();
    float peak = 0;
    for (int i = 0; i < 16; ++i)
    {
        peak = std::max (peak, t.run (nullptr, nullptr, size, late));
        if (size < 64)
            peak = std::max (peak, t.run (nullptr, nullptr, 64 - size, late));
    }
    return peak;
}
float panic (int offset, int cc, bool reverse)
{
    Test t;
    t.set (P::hold, .6);
    t.set (P::decay, 0);
    t.set (P::ring, 0);
    t.start ();
    clap_event_midi on{{sizeof on, uint32_t (offset), CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0}, 0, {0x90, 60, 127}};
    auto stop = on;
    stop.data[0] = 0xb0;
    stop.data[1] = cc;
    stop.data[2] = 0;
    float peak = t.run (reverse ? &stop.header : &on.header, reverse ? &on.header : &stop.header);
    if (cc == 123)
    {
        t.tail (300);
        return t.tail (80);
    }
    return std::max (peak, t.tail (80));
}
clap_event_note note (int type, int id)
{
    clap_event_note n{};
    n.header = {sizeof n, 0, CLAP_CORE_EVENT_SPACE_ID, uint16_t (type), 0};
    n.key = 36;
    n.note_id = id;
    n.velocity = 1;
    return n;
}

int errors = 0;
void expect (bool ok, const char* message)
{
    printf ("%s  %s\n", ok ? "PASS" : "FAIL", message);
    errors += !ok;
}

// Only the second note is a flam/roll. The first has no repeat to mask a failed choke.
float delayed (int stroke, int initial, bool release, int cut)
{
    Test t;
    t.set (P::stroke1, 0);
    t.start ();
    if (initial >= 0)
    {
        auto first = note (CLAP_EVENT_NOTE_ON, 18);
        first.channel = initial;
        t.run (&first.header);
    }
    auto which = Test::param (P::stroke1, stroke);
    auto on = note (CLAP_EVENT_NOTE_ON, 19);
    t.run (&which.header, &on.header);
    if (release)
    {
        auto off = note (CLAP_EVENT_NOTE_OFF, 19);
        t.run (&off.header);
    }
    if (cut >= 0)
    {
        auto stop = note (CLAP_EVENT_NOTE_CHOKE, cut);
        t.run (&stop.header);
    }
    t.tail (15);
    return t.tail (72);
}

// Choking the second strike must leave any repeats of the older
// same-key note intact. Only that older note schedules a repeat.
bool olderFlam ()
{
    Test t;
    t.set (P::stroke1, 5);
    t.start ();
    auto first = note (CLAP_EVENT_NOTE_ON, 18);
    auto second = note (CLAP_EVENT_NOTE_ON, 19);
    auto stop = note (CLAP_EVENT_NOTE_CHOKE, 19);
    auto plain = Test::param (P::stroke1, 0);
    t.run (&first.header);
    t.run (&plain.header, &second.header);
    t.run (&stop.header);
    const auto gap = t.tail (11);
    const auto hit = t.tail (8);
    return gap < 1e-6f && hit > .001f;
}

// Sixteen rolls, three repeats each. Choke the last strike's channel
// before the first repeat. Interleaved notes on a second channel survive.
bool queuedRolls (bool mixed)
{
    Test t;
    t.set (P::stroke1, 6);
    t.start ();
    for (int i = 0; i < 16; ++i)
    {
        auto on = note (CLAP_EVENT_NOTE_ON, i);
        on.channel = mixed && i % 2 == 0;
        t.run (&on.header, nullptr, 1);
    }
    auto cut = note (CLAP_EVENT_NOTE_CHOKE, -1);
    cut.key = -1;
    t.run (&cut.header);
    const float gap = t.tail (6);
    const float repeats = t.tail (110);
    return gap < 1e-6f && (mixed ? repeats > .001f : repeats < 1e-6f);
}

// Hold belongs to the last key, even when a delayed strike from another
// key has since taken the single membrane. Choking that key ends its gate.
float lastOwner (bool flam, bool pitch, bool cut)
{
    Test t;
    t.set (P::hold, .6);
    t.set (P::decay, 0);
    t.set (P::ring, 0);
    t.set (P::stroke1, flam ? 5 : 0);
    t.set (P::stroke1 + 1, 0);
    t.set (P::seqOn, !pitch);
    t.set (P::notes, 0);
    t.start ();
    auto event = [&] (int type, int id, int key)
    {
        auto n = note (type, id);
        n.key = key;
        t.run (&n.header);
    };
    const int key = pitch ? 60 : 36;
    const int end = cut ? CLAP_EVENT_NOTE_CHOKE : CLAP_EVENT_NOTE_OFF;
    event (CLAP_EVENT_NOTE_ON, 18, key);
    event (CLAP_EVENT_NOTE_ON, 19, key + int (flam));
    if (flam)
    {
        t.tail (16); // the older flam sounds while the newer pad still owns Hold
        event (end, 19, key + 1);
        event (CLAP_EVENT_NOTE_OFF, 18, key);
    }
    else
    {
        event (CLAP_EVENT_NOTE_OFF, 19, key);
        if (pitch)
        {
            event (CLAP_EVENT_NOTE_ON, 20, 62);
            event (CLAP_EVENT_NOTE_OFF, 20, 62); // slide back to the remaining ID
        }
        event (end, 18, key);
    }
    t.tail (300);
    return t.tail (80);
}

// A force render would mask a stale retained surface. Consume the last
// ordinary paint before the choke, then wait for a real redraw.
void visibleChoke (unsigned frames)
{
    Test t;
    t.set (P::hold, .6);
    t.start ();
    t.open ();
    auto idle = t.draw ();
    auto on = note (CLAP_EVENT_NOTE_ON, 18);
    t.run (&on.header);
    t.tail (300);
    auto live = t.draw ();
    assert (different (idle, live, 230, 83, 324, 93) > 0);
    auto cut = note (CLAP_EVENT_NOTE_CHOKE, -1);
    cut.key = cut.channel = cut.port_index = -1;
    t.run (&cut.header, nullptr, frames);
    for (unsigned i = 0; i < 5120; i += frames)
    {
        t.run (nullptr, nullptr, frames);
        if (i % 23 == 0) t.repaint (live);
    }
    t.repaint (live);
    expect (!different (live, idle, 230, 83, 324, 93), "visible scope settles after a sustained choke");
    t.tail (160);
    t.repaint (live);
    t.tail (64);
    expect (!t.repaint (live), "silent screen settles without continuous repaint");
}

// Pause after consuming the Regenerate edge, before processing frame 7.
// The preset's Seed must survive even if it equals the old patch's Seed.
void concurrentPreset (const char* key)
{
    Test t;
    t.start ();
    auto button = Test::param (P::regenerate, 1);
    auto other = note (CLAP_EVENT_NOTE_ON, 19);
    other.header.time = 7;
    t.pauseAfterPress = true;
    t.stage.store (1);
    std::thread audio ([&] {
        t.run (&button.header, &other.header);
        assert (t.stage.load () == 3);
        t.run ();
    });
    while (t.stage.load () != 2) std::this_thread::yield ();
    auto* presets = static_cast<const clap_plugin_preset_load*> (t.p->get_extension (t.p, CLAP_EXT_PRESET_LOAD));
    assert (presets->from_location (t.p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key));
    const auto seed = t.get (P::seed);
    t.stage.store (3);
    audio.join ();
    expect (t.get (P::seed) == seed, "preset Seed wins over a pending Regenerate");
}

// A slide goes back to the most recently played surviving key. Removing
// the newest of two IDs on a key can change its place in that order.
float slideBack (int cut, bool anonymous)
{
    Test t;
    t.set (P::seqOn, 0);
    t.set (P::notes, 0);
    t.set (P::hold, .6);
    t.start ();
    auto event = [&] (int type, int id, int key)
    {
        auto n = note (type, id);
        n.key = key;
        t.run (&n.header);
    };
    event (CLAP_EVENT_NOTE_ON, anonymous ? -1 : 1, 60);
    event (CLAP_EVENT_NOTE_ON, 2, 62);
    event (CLAP_EVENT_NOTE_ON, 3, 60);
    if (anonymous) event (CLAP_EVENT_NOTE_ON, -1, 60);
    event (CLAP_EVENT_NOTE_ON, 4, 64);
    event (CLAP_EVENT_NOTE_OFF, 3, 60);
    event (CLAP_EVENT_NOTE_OFF, 4, 64);
    t.tail (16);
    event (CLAP_EVENT_NOTE_CHOKE, cut == 60 ? (anonymous ? -1 : 1) : 2, cut);
    return t.tail (80);
}

void deepStack ()
{
    Test t;
    t.set (P::seqOn, 0);
    t.set (P::notes, 0);
    t.set (P::hold, .6);
    t.set (P::decay, 0);
    t.set (P::ring, 0);
    t.start ();
    for (int i = 0; i < 17; ++i)
    {
        auto n = note (CLAP_EVENT_NOTE_ON, i);
        n.key = 60 + i;
        t.run (&n.header);
    }
    for (int i = 16; i > 0; --i)
    {
        auto n = note (CLAP_EVENT_NOTE_OFF, i);
        n.key = 60 + i;
        t.run (&n.header);
    }
    t.tail (300);
    expect (t.tail (16) > .001f, "the first key survives seventeen overlapping pitches");
    auto cut = note (CLAP_EVENT_NOTE_CHOKE, 0);
    cut.key = 60;
    t.run (&cut.header);
    expect (t.tail (16) == 0, "the remaining pitch responds to its own choke");
}

// The reset command can be the last call before bypass. Inspection of a
// reopened screen must not depend on getting any more audio callbacks.
void resetDisplay (bool reactivate)
{
    Test t;
    t.start ();
    t.open ();
    const auto idle = t.draw ();
    auto on = note (CLAP_EVENT_NOTE_ON, 12);
    t.run (&on.header);
    t.tail (30);
    assert (different (idle, t.draw (), 230, 83, 324, 93) > 0);
    if (reactivate)
    {
        t.close ();
        t.p->stop_processing (t.p);
        t.p->deactivate (t.p);
        assert (t.p->activate (t.p, 44100, 1, 64));
        t.start ();
        t.open ();
    }
    else
        t.p->reset (t.p);
    expect (!different (idle, t.draw (), 230, 83, 324, 93),
            reactivate ? "reactivation clears old waveform" : "reset clears old waveform before next block");
    t.run ();
    expect (!different (idle, t.draw (), 230, 83, 324, 93), "one quiet block after reset keeps scope clean");
}

// Compare both channels to a new instance, including Human's per-strike
// variation, the drift clock and delay memory. Keep the same parameters.
void resetReplay (bool varied)
{
    Test t, clean;
    for (auto* v : {&t, &clean})
    {
        v->set (P::human, varied ? 1 : 0);
        v->set (P::drift, varied ? .8 : 0);
        v->set (P::echo, .7);
        v->set (P::space, .5);
        v->start ();
    }
    auto on = note (CLAP_EVENT_NOTE_ON, 1);
    for (int i = 0; i < 7; ++i)
    {
        on.note_id = i;
        on.velocity = .2 + i * .07;
        t.run (&on.header);
        t.tail (22);
    }
    t.p->reset (t.p);
    t.pos = 0;
    on.velocity = .9;
    bool same = true;
    for (int i = 0; i < 512; ++i)
    {
        const auto* e = i ? nullptr : &on.header;
        t.run (e);
        clean.run (e);
        same &= !std::memcmp (t.audio, clean.audio, sizeof t.audio);
    }
    expect (same, varied ? "reset restarts Human and Drift" : "reset clears drum history and effect tails");
    expect (t.get (P::human) == clean.get (P::human) && t.get (P::echo) == clean.get (P::echo),
            "reset preserves parameters");
}

// Pause after the block's parameter snapshot. The new preset supersedes
// any older input, but a press made AFTER loading it belongs to that preset.
void deferredPresses ()
{
    for (bool stalePad : {false, true})
    {
        Test t;
        t.start ();
        t.open ();
        auto regenerate = [&] {
            t.tap (637, 20);
            t.tap (203, 110);
            t.tap (699, 241);
        };
        const auto seed = t.get (P::seed);
        if (stalePad) assert (t.ui->selector_push (t.p));
        else regenerate ();
        std::this_thread::sleep_for (std::chrono::milliseconds (530));
        if (stalePad) regenerate ();
        else assert (t.ui->selector_push (t.p));
        const float hit = t.run ();
        expect (stalePad ? hit == 0 && t.get (P::seed) != seed : hit > 0 && t.get (P::seed) == seed,
                stalePad ? "Regenerate cannot revive an expired pad" : "a pad cannot revive expired Regenerate");
    }
    Test t;
    t.start ();
    t.open ();
    assert (t.ui->selector_push (t.p));
    t.close ();
    t.p->stop_processing (t.p);
    t.p->deactivate (t.p);
    assert (t.p->activate (t.p, 44100, 1, 64));
    t.start ();
    expect (t.run () == 0, "reactivation discards the previous session's pending audition");
}

void pressAfterLoad (bool overlap)
{
    Test t;
    t.start ();
    t.open ();
    auto other = note (CLAP_EVENT_NOTE_OFF, 42);
    if (overlap) t.stage.store (1);
    std::thread audio ([&] {
        if (overlap) t.run (&other.header);
        else while (t.stage.load () != 3) std::this_thread::yield ();
        t.run ();
        t.run ();
    });
    if (overlap) while (t.stage.load () != 2) std::this_thread::yield ();
    auto* presets = static_cast<const clap_plugin_preset_load*> (t.p->get_extension (t.p, CLAP_EXT_PRESET_LOAD));
    assert (presets->from_location (t.p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "acid-gate"));
    const auto seed = t.get (P::seed);
    t.tap (637, 20);
    t.tap (203, 110);
    t.tap (699, 241);
    t.stage.store (3);
    audio.join ();
    expect (t.get (P::seed) != seed, overlap ? "Regenerate after mid-block load reaches new patch"
                                            : "Regenerate after load between blocks reaches new patch");
}

// A bypassed sample-and-hold must not resurrect the last loud sample
// after silence. Vary the cut position relative to its free-running clock.
float crushAfterSilence (bool delay)
{
    float worst = 0;
    for (int i = 0; i < 12; ++i)
    {
        Test t;
        t.set (P::crush, 1);
        if (delay) t.set (P::echo, .7);
        t.set (P::hold, 1);
        t.set (P::volume, 1);
        t.start ();
        auto on = note (CLAP_EVENT_NOTE_ON, 17);
        t.run (&on.header);
        t.tail (10 + i);
        t.set (P::crush, 0);
        auto cut = note (CLAP_EVENT_NOTE_CHOKE, 17);
        t.run (&cut.header);
        assert (t.tail (16) == 0);
        t.set (P::crush, 1);
        worst = std::max (worst, t.tail (2));
    }
    return worst;
}

// Turing, Length 1, Mutate at full: the register changes on steps that do not strike and do not move the playhead.
// The Mode tab painted block by block must match a full paint of its bars after every block. Returns the blocks in
// which the register changed with no strike (the ones the old repaint rule missed), or -1 on a mismatch.
int turingBars ()
{
    Test t;
    t.set (P::seqOn, 1);
    t.set (P::seqMode, mystik::SeqMode::turing);
    t.set (P::length, 1);
    t.set (P::mutate, 1);
    t.start ();
    t.open ();
    t.tap (638, 20); // the Mode tab
    Pixels shown = t.draw ();
    int quietChanges = 0;
    Pixels before = shown;
    for (int b = 0; b < 1200; ++b)
    {
        t.run (nullptr, nullptr, 64, 0);
        t.repaint (shown);
        const Pixels whole = t.draw ();
        if (different (shown, whole, 6, 139, 290, 141))
        {
            printf ("  block %d: the Mode tab's step bars painted block by block differ from a full paint\n", b);
            return -1;
        }
        if (different (before, whole, 6, 139, 290, 141)) ++quietChanges;
        before = whole;
    }
    return quietChanges;
}

// Raw MIDI and CLAP notes on one keyboard. A raw MIDI key held under two CLAP IDs on another key: releasing the newer
// ID rebinds that key's owners, then releasing the older one must slide back to the MIDI key, which still holds the
// gate. Up to sp16.14 the rebind kept only the CLAP list, so the MIDI key was dropped and the drum let go.
float rawUnderRebind (bool twoIds)
{
    Test t;
    t.set (P::seqOn, 0);
    t.set (P::notes, 0);
    t.set (P::hold, .6);
    t.set (P::decay, 0);
    t.set (P::ring, 0);
    t.start ();
    clap_event_midi raw{{sizeof raw, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0}, 0, {0x90, 60, 127}};
    t.run (&raw.header);
    auto event = [&] (int type, int id, int key)
    {
        auto n = note (type, id);
        n.key = key;
        t.run (&n.header);
    };
    event (CLAP_EVENT_NOTE_ON, 2, 62);
    if (twoIds)
    {
        event (CLAP_EVENT_NOTE_ON, 3, 62);
        event (CLAP_EVENT_NOTE_OFF, 3, 62);
    }
    event (CLAP_EVENT_NOTE_OFF, 2, 62);
    t.tail (300);
    return t.tail (16);
}

// Crush turned off while it holds a sample, the drum released and left to die away, then Crush on again at the first
// 64-frame edge after the tail ends: 64-frame and 1-frame blocks must give the same output. Up to sp16.14 the latch
// was let go only in a whole silent block, so where the tail ended inside a 64-frame block that run replayed the held
// sample when Crush came back. `pre` frames of silence first move the drum against the 64-frame grid.
std::vector<float> crushReenabled (uint32_t pre, uint32_t frames, uint32_t& tailEnd)
{
    Test t;
    t.set (P::crush, 1);
    t.set (P::hold, .3);
    t.set (P::decay, 0);
    t.set (P::ring, 0);
    t.set (P::volume, 1);
    t.start ();
    std::vector<float> out;
    auto play = [&] (uint32_t count, const Header* e = nullptr) {
        for (uint32_t done = 0; done < count; done += frames)
        {
            const uint32_t n = std::min (frames, count - done);
            t.run (done == 0 ? e : nullptr, nullptr, n);
            out.insert (out.end (), t.audio[0], t.audio[0] + n);
        }
    };
    if (pre)
    {
        t.run (nullptr, nullptr, pre);
        out.insert (out.end (), t.audio[0], t.audio[0] + pre);
    }
    auto on = note (CLAP_EVENT_NOTE_ON, 17), off = note (CLAP_EVENT_NOTE_OFF, 17);
    play (64u * 8u, &on.header);
    t.set (P::crush, 0);
    if (tailEnd == 0)
    {
        play (64u * 2048u, &off.header);
        for (uint32_t i = 0; i < out.size (); ++i)
            if (out[i] != 0.f) tailEnd = i + 1;
        return out;
    }
    const uint32_t onAt = pre + ((tailEnd - pre) / 64u + 1u) * 64u;
    play (onAt - (uint32_t) out.size (), &off.header);
    t.set (P::crush, 1);
    play (256);
    return out;
}

// The cases in which the tail ended inside a 64-frame block (the ones the old code got wrong), or -1 on a mismatch.
int crushBlockSizes ()
{
    int discriminating = 0;
    for (uint32_t pre = 0; pre < 64; pre += 7)
    {
        uint32_t tailEnd = 0;
        crushReenabled (pre, 64, tailEnd);
        if (tailEnd <= pre + 512 || tailEnd >= pre + 512 + 64u * 2040u)
        {
            printf ("  the drum's tail did not end inside the window (%u)\n", tailEnd);
            return -1;
        }
        if ((tailEnd - pre) % 64u) ++discriminating;
        const auto fine = crushReenabled (pre, 1, tailEnd), coarse = crushReenabled (pre, 64, tailEnd);
        if (fine != coarse)
        {
            printf ("  Crush re-enabled after a tail ending at %u: 64-frame blocks differ from 1-frame blocks\n", tailEnd);
            return -1;
        }
    }
    return discriminating;
}

void hidden ()
{
    Test t;
    t.start ();
    t.open ();
    auto idle = t.draw ();
    auto on = note (CLAP_EVENT_NOTE_ON, 19);
    t.run (&on.header);
    t.tail (63);
    auto hit = t.draw ();
    t.close ();
    auto cut = note (CLAP_EVENT_NOTE_CHOKE, -1);
    cut.channel = cut.key = cut.port_index = -1;
    t.run (&cut.header);
    assert (t.tail (3500) == 0);
    t.open ();
    auto back = t.draw ();
    assert (different (idle, hit, 230, 83, 324, 93) > 0);
    expect (!different (idle, back, 230, 83, 324, 93), "reopening while asleep clears the old waveform");
    expect (!different (idle, back, 60, 94, 80, 66), "reopening while asleep clears the strike light");
    t.run ();
    expect (!different (idle, t.draw (), 230, 83, 324, 93), "one visible block cannot bring back old samples");
}

void bounceDisplay ()
{
    Test t;
    t.set (P::seqMode, mystik::SeqMode::bounce);
    t.set (P::density, 0);
    t.set (P::length, 16);
    t.start ();
    t.open ();
    t.tap (638, 20);
    t.tap (210, 108);
    const auto initial = t.draw ();
    auto length = Test::param (P::length, 4);
    t.run (&length.header);
    expect (t.draw () == initial, "Bounce displays the hit count independently of clock length");
    auto hits = Test::param (P::density, 1);
    t.run (&hits.header);
    // Interior of the envelope, away from both XY handles and their guides.
    expect (different (initial, t.draw (), 40, 188, 220, 45) > 0, "Density changes the Bounce envelope");
}

void pitch ()
{
    using namespace mystik::sp16;
    Test t;
    t.start ();
    t.open ();
    t.tap (260, 20);
    for (double tune : {-35., -35.25, -34.75})
    {
        auto v = Test::param (P::tune, tune);
        t.run (&v.header);
        auto px = t.draw ();
        Pixels expected (width * height, rule);
        Canvas{expected.data ()}.center (93, 91, "C#-1", ink);
        expect (!different (px, expected, 72, 91, 42, 16), "STEPS keeps a sharp note's negative octave and omits cents");
    }
}
// Pause the host event reader after the audio thread has drained touch reports.
// A touch arriving in that gap must not overwrite the host with stale automation.
void concurrent ()
{
    Test t;
    t.start ();
    t.open ();
    auto v = Test::param (P::timbre, .125);
    t.stage.store (1);
    std::thread audio (
        [&]
        {
            t.run (&v.header);
            assert (t.stage.load () == 3);
            t.run ();
        });
    while (t.stage.load () != 2)
        std::this_thread::yield ();
    t.tap (430, 100);
    t.stage.store (3);
    audio.join ();
    auto* state = static_cast<const clap_plugin_state*> (t.p->get_extension (t.p, CLAP_EXT_STATE));
    std::vector<unsigned char> bytes;
    clap_ostream stream{&bytes, [] (const clap_ostream* s, const void* data, uint64_t n) -> int64_t
                        {
                            auto& b = *static_cast<std::vector<unsigned char>*> (s->ctx);
                            auto d = static_cast<const unsigned char*> (data);
                            b.insert (b.end (), d, d + n);
                            return n;
                        }};
    assert (state->save (t.p, &stream) && bytes.size () == 940);
    float saved;
    std::memcpy (&saved, &bytes[16 + 8 * mystik::paramIndex (P::timbre)], 4);

    expect (t.get (P::timbre) == .125 && saved == .125 && (t.reported == -1 || t.reported == .125),
            "late XY report agrees with saved Timbre");
}
// Check the actual process output. Releasing a key and finishing its sound
// are separate events, especially with the shared drum and queued strokes.
void noteEnds ()
{
    auto on = note (CLAP_EVENT_NOTE_ON, 1400000001);
    on.key = 60;
    on.channel = 13;
    auto off = on, cut = on;
    off.header.type = CLAP_EVENT_NOTE_OFF;
    cut.header.type = CLAP_EVENT_NOTE_CHOKE;
    auto panic = note (CLAP_EVENT_NOTE_CHOKE, -1);
    panic.channel = panic.key = panic.port_index = -1;
    auto is = [] (const clap_event_note& a, const clap_event_note& b) {
        return a.note_id == b.note_id && a.channel == b.channel && a.key == b.key && a.port_index == b.port_index;
    };
    {
        Test t;
        t.set (P::seqOn, 0);
        t.set (P::notes, 0);
        t.set (P::hold, 1);
        t.start ();
        auto a = on, b = on;
        a.note_id = 42;
        b.note_id = 43;
        b.key = 67;
        for (int i = 0; i < 256; ++i) t.run (&a.header);
        t.run (&b.header);
        expect (t.ended.empty (), "explicit restarts at one address leave room for another pitch");
        b.header.type = CLAP_EVENT_NOTE_CHOKE;
        t.run (&b.header);
        expect (t.ended.size () == 2 && is (t.ended[0], a) && is (t.ended[1], b) && t.tail (4) == 0,
                "choking the new pitch stops the slide and retires each address once");
    }
    {
        Test t;
        t.set (P::seqOn, 0);
        t.set (P::ring, 0);
        t.set (P::decay, 0);
        t.set (P::hold, 1);
        t.start ();
        t.run (&on.header);
        t.tail (200);
        t.run (&off.header);
        expect (t.ended.empty (), "Hold and the start of release have no premature end");
        t.tail (600);
        expect (t.ended.size () == 1 && is (t.ended[0], on), "natural release reports the exact input address once");
        t.run (&panic.header);
        expect (t.ended.size () == 1, "a late panic does not duplicate a natural end");
    }
    {
        // A host that refuses every NOTE_END: the plug-in asks to be run for it for a while, then lets itself sleep, and
        // still sends the end once the host takes it. Up to sp16.14 it asked in every call.
        Test t;
        t.set (P::seqOn, 0);
        t.set (P::ring, 0);
        t.set (P::decay, 0);
        t.set (P::hold, 1);
        t.start ();
        t.room = 0;
        t.run (&on.header);
        t.tail (200);
        t.run (&off.header);
        const int first = processRequests;
        t.tail (600);
        const int asked = processRequests - first;
        const int late = processRequests;
        t.tail (200);
        const int after = processRequests - late;
        printf ("A host refusing NOTE_END: asked %d times, then %d in 200 more calls\n", asked, after);
        expect (asked > 0 && after == 0, "an always-refusing host does not keep the plug-in awake for its NOTE_END");
        t.room = 256;
        t.run ();
        expect (t.ended.size () == 1 && is (t.ended[0], on), "the refused end goes with the host's next call");
    }
    {
        Test t;
        t.set (P::ring, 0);
        t.set (P::decay, 0);
        t.start ();
        t.run (&on.header);
        t.tail (600);
        expect (t.ended.size () == 1 && is (t.ended[0], on), "a one-shot can end before key-up");
        t.run (&off.header);
        t.run (&panic.header);
        expect (t.ended.size () == 1, "key-up after a one-shot is silent");
    }
    {
        Test t;
        t.start ();
        auto quiet = on;
        quiet.velocity = .1;
        quiet.note_id = 13;
        t.run (&on.header, &quiet.header);
        expect (t.ended.size () == 1 && is (t.ended[0], quiet), "same-frame losing pad retires independently");
        auto wrong = cut;
        wrong.channel = 8;
        t.run (&wrong.header);
        expect (t.ended.size () == 1, "wrong channel cannot finish the current strike");
        auto stop = cut;
        stop.header.time = 6;
        t.run (&stop.header, nullptr, 7);
        expect (t.ended.size () == 2 && is (t.ended[1], on) && t.ended[1].header.time == 6,
                "addressed choke reports the actual winner within a short block");
    }
    for (int id : {-1, 12})
    {
        Test t;
        t.start ();
        auto n = note (CLAP_EVENT_NOTE_ON, id);
        t.run (&n.header);
        n.header.time = 19;
        t.run (&panic.header, &n.header);
        expect (t.ended.empty (), "same-block reuse cannot end the replacement");
        t.room = 0;
        t.run (&panic.header);
        t.room = 2;
        t.run (&n.header);
        expect (t.ended.empty (), "reusing the address supersedes a refused end");
        t.run (&panic.header, nullptr, 1);
        expect (t.ended.size () == 1 && is (t.ended[0], n) && !t.ended[0].header.time,
                "retrigger reports one completion at the final choke");
    }
    {
        Test t;
        t.set (P::seqOn, 0);
        t.set (P::notes, 0);
        t.set (P::hold, 1);
        t.start ();
        auto b = on;
        b.key = 67;
        b.note_id = 17;
        t.run (&on.header);
        t.run (&b.header);
        expect (t.ended.empty (), "Pitch keeps the slide destination alive");
        b.header.type = CLAP_EVENT_NOTE_OFF;
        t.run (&b.header);
        expect (t.ended.size () == 1 && is (t.ended[0], b), "slide back ends only the key that let go");
        t.run (&cut.header);
        expect (t.ended.size () == 2 && is (t.ended[1], on), "slide destination ends once");
    }
    {
        // The losing pad is already finished, but still a held key.
        // Switching to Pitch can slide a later strike back onto it.
        Test t;
        t.set (P::notes, 0);
        t.set (P::seqOn, 1);
        t.set (P::echo, 1);
        t.set (P::echoTime, 0);
        t.set (P::repeats, 0);
        t.start ();
        auto a = on, b = on;
        a.key = 37;
        a.velocity = .1;
        b.key = 36;
        b.note_id = 17;
        t.run (&a.header, &b.header);
        expect (t.ended.size () == 1 && is (t.ended[0], a), "quiet pad ends while its key is held");
        t.set (P::seqOn, 0);
        b.header.type = CLAP_EVENT_NOTE_OFF;
        const float slide = t.run (&b.header);
        expect (slide > .001f && t.ended.size () == 1, "slide to a retired key keeps the last strike alive");
        a.header.type = CLAP_EVENT_NOTE_CHOKE;
        t.run (&a.header);
        const float gap = t.tail (38);
        expect (gap == 0 && t.ended.size () == 1, "retired slide destination protects the gap before its echo");
        const float echo = t.tail (15);
        t.tail (60);
        expect (echo > .001f && t.ended.size () == 2 && is (t.ended.back (), b),
                "the remaining strike ends once after the echo");
    }
    {
        // Fill the entire completion list in batches while the host refuses
        // output. Exercise collisions, restarts and partial drains together.
        Test t;
        t.start ();
        t.room = 0;
        auto strike = [&] (int i) {
            auto n = note (CLAP_EVENT_NOTE_ON, 257 * i);
            n.key = i % 128;
            n.channel = i % 16;
            t.run (&n.header, &panic.header);
        };
        for (int i = 0; i < 832; ++i) strike (i);
        t.room = 17;
        t.run ();
        t.room = 0;
        strike (819);
        strike (832);
        for (int i = 0; i < 118; ++i)
        {
            t.room = 7;
            t.run ();
        }
        bool ordered = t.ended.size () == 833;
        int i = 0;
        for (const auto& n : t.ended)
        {
            ordered &= n.note_id == 257 * i && n.key == i % 128 && n.channel == i % 16;
            ++i;
        }
        expect (ordered, "a full completion list retries in order, coalesces reuse and accepts new notes");
    }
    for (int stroke : {5, 6})
    {
        Test t;
        t.set (P::seqOn, 0);
        t.set (P::notes, 1);
        t.start ();
        auto n = note (CLAP_EVENT_NOTE_ON, 42);
        n.key += stroke;
        t.run (&n.header);
        n.header.type = CLAP_EVENT_NOTE_OFF;
        t.run (&n.header, &on.header);
        expect (t.ended.empty (), "a displaced flam or roll still owns its queued hits");
        t.tail (36);
        expect (t.ended.size () == 1 && is (t.ended[0], on), "follow-up strike retires the interrupted note");
        t.run (&panic.header);
        expect (t.ended.size () == 2 && is (t.ended[1], n), "choke cancels repeats and ends their source once");
    }
    {
        Test t;
        t.set (P::echo, 1);
        t.set (P::echoTime, 0);
        t.set (P::repeats, 0);
        t.start ();
        t.run (&on.header);
        t.run (&cut.header);
        expect (t.ended.empty () && t.tail (40) == 0 && t.ended.empty (), "silent echo gap keeps the final note alive");
        expect (t.tail (10) > .001f, "echo still plays after an addressed choke");
        t.tail (60);
        expect (t.ended.size () == 1 && is (t.ended[0], on), "final end arrives after the delayed sound");
    }
    {
        Test t;
        t.start ();
        t.connected = false;
        t.run (&on.header, &panic.header);
        t.connected = true;
        t.room = 0;
        t.run ();
        t.room = 1;
        t.run ();
        expect (t.ended.size () == 1 && is (t.ended[0], on), "missing and refusing outputs retry in process");
        t.run (&on.header, &panic.header);
        t.p->reset (t.p);
        t.room = 1;
        t.run ();
        expect (t.ended.size () == 1, "reset discards a refused end");
        t.run (&on.header);
        t.p->stop_processing (t.p);
        t.p->deactivate (t.p);
        assert (t.p->activate (t.p, 44100, 1, 64));
        t.start ();
        t.run (&panic.header);
        expect (t.ended.size () == 1, "reactivation forgets old notes");
    }
    {
        Test t;
        t.start ();
        t.room = 0;
        for (int i = 0; i < 256; ++i)
        {
            auto n = note (CLAP_EVENT_NOTE_ON, i);
            n.channel = i % 16;
            n.key = 36 + i % 8;
            t.run (&n.header);
        }
        t.room = 5;
        t.run (&panic.header);
        expect (t.ended.size () == 5, "a partial output buffer accepts just its prefix");
        t.room = 256;
        t.run ();
        bool seen[256]{}, valid = t.ended.size () == 256;
        for (auto& n : t.ended)
        {
            const auto i = unsigned (n.note_id);
            valid &= i < 256 && !seen[i] && n.channel == int (i % 16) && n.key == int (36 + i % 8);
            if (i < 256) seen[i] = true;
        }
        expect (valid, "256 note identities survive backpressure and wildcard choke without duplicates");
    }
    {
        Test t;
        t.set (P::seqOn, 0);
        t.set (P::notes, 1);
        t.start ();
        for (int i = 0; i < 16; ++i)
        {
            auto n = note (CLAP_EVENT_NOTE_ON, 256 * i); // same low byte, all distinct
            n.key = 42;
            t.run (&n.header);
        }
        t.tail (36);
        expect (t.ended.empty (), "all 16 roll addresses survive the first wave of repeats");
        auto stop = note (CLAP_EVENT_NOTE_CHOKE, 256 * 5);
        stop.key = -1;
        t.run (&stop.header);
        expect (t.ended.size () == 1 && t.ended[0].note_id == stop.note_id && t.ended[0].key == 42,
                "wildcard key returns the original key for a choked roll");
        t.run (&panic.header);
        unsigned mask = 0;
        for (const auto& n : t.ended)
            if (n.note_id >= 0 && n.note_id < 4096 && !(n.note_id & 255)) mask |= 1u << (n.note_id / 256);
        expect (t.ended.size () == 16 && mask == 65535, "panic retires each remaining roll once");
    }
    {
        // Every anonymous Roll on the same key shares a bucket. Retire
        // three while the others still have hits queued, then reuse one.
        Test t;
        t.set (P::seqOn, 0);
        t.set (P::notes, 1);
        t.start ();
        auto roll = note (CLAP_EVENT_NOTE_ON, -1);
        roll.key = 42;
        for (int i = 0; i < 16; ++i)
        {
            roll.channel = i;
            t.run (&roll.header);
        }
        auto stop = roll;
        stop.header.type = CLAP_EVENT_NOTE_CHOKE;
        t.room = 0;
        for (int i : {0, 7, 15})
        {
            stop.channel = i;
            t.run (&stop.header);
        }
        roll.channel = 7;
        t.room = 1;
        t.run (&roll.header);
        const bool prefix = t.ended.size () == 1 && t.ended[0].channel == 0;
        t.room = 16;
        t.run ();
        expect (prefix && t.ended.size () == 2 && t.ended.back ().channel == 15,
                "refused anonymous ends keep channel order and a restart supersedes its own end");
        t.run (&panic.header);
        unsigned mask = 0;
        for (auto& n : t.ended)
            if (n.key == 42 && n.note_id == -1 && unsigned (n.channel) < 16) mask |= 1u << n.channel;
        expect (mask == 65535 && t.ended.size () == 16, "all anonymous channels survive colliding partial drains");
    }
    {
        // A raw MIDI off edits the engine keyboard without removing
        // CLAP owners. Releasing the older ID must still restore the newer.
        Test t;
        t.set (P::seqOn, 0);
        t.set (P::notes, 0);
        t.set (P::hold, 1);
        t.start ();
        auto older = on, newer = on, high = on;
        newer.note_id = 22;
        high.note_id = 23;
        high.key = 67;
        t.run (&older.header, &newer.header);
        t.run (&high.header);
        clap_event_midi raw{{sizeof raw, 0, 0, CLAP_EVENT_MIDI, 0}, 0, {0x80, 60, 0}};
        t.run (&raw.header);
        older.header.type = high.header.type = CLAP_EVENT_NOTE_OFF;
        t.run (&older.header, &high.header);
        t.tail (4);
        newer.header.type = CLAP_EVENT_NOTE_CHOKE;
        t.run (&newer.header);
        expect (t.tail (16) == 0, "mixed MIDI and CLAP restore the surviving pitch owner");
    }
    {
        // A raw key struck before a CLAP note on the same pitch: releasing the CLAP note must end nothing
        // (the raw key still holds), and the raw note-off then ends Hold. forget() by key took the raw entry
        // first and left the dead CLAP entry held, so Hold stuck.
        Test t;
        t.set (P::seqOn, 0);
        t.set (P::notes, 0);
        t.set (P::hold, 1);
        t.set (P::decay, 0);
        t.set (P::ring, 0);
        t.start ();
        clap_event_midi rawOn{{sizeof rawOn, 0, 0, CLAP_EVENT_MIDI, 0}, 0, {0x90, 60, 127}};
        t.run (&rawOn.header);
        auto clap = on;
        clap.note_id = 7;
        t.run (&clap.header);
        clap.header.type = CLAP_EVENT_NOTE_OFF;
        t.run (&clap.header);
        const float heldTail = t.tail (8);
        clap_event_midi rawOff{{sizeof rawOff, 0, 0, CLAP_EVENT_MIDI, 0}, 0, {0x80, 60, 0}};
        t.run (&rawOff.header);
        t.tail (300);
        const float after = t.tail (80);
        expect (heldTail > .001f && after < 1e-6f, "a CLAP release over a held raw key ends nothing, the raw off ends Hold");
    }
    {
        Test t;
        t.start ();
        auto n = note (CLAP_EVENT_NOTE_ON, -1);
        t.run (&n.header);
        clap_event_midi raw{{sizeof raw, 0, 0, CLAP_EVENT_MIDI, 0}, 0, {0x90, 36, 127}};
        t.run (&raw.header);
        expect (t.ended.size () == 1 && is (t.ended[0], n), "a raw MIDI strike cannot inherit an anonymous CLAP voice");
        t.run (&on.header);
        raw.data[0] = 0xb0;
        raw.data[1] = 120;
        raw.data[2] = 0;
        t.run (&raw.header);
        expect (t.ended.size () == 2 && is (t.ended[1], on), "CC120 retires CLAP voices without inventing MIDI ends");
    }
    {
        Test t;
        t.start ();
        auto n = note (CLAP_EVENT_NOTE_ON, 0);
        n.velocity = 0.;
        t.run (&n.header);
        t.run (&panic.header);
        expect (t.ended.size () == 1 && is (t.ended[0], n), "zero velocity and note ID zero are valid");
    }
    {
        Test t;
        t.start ();
        auto bad = on;
        bad.port_index = 1;
        clap_event_midi raw{{sizeof raw, 0, 0, CLAP_EVENT_MIDI, 0}, 0, {0x90, 60, 127}};
        t.run (&bad.header, &raw.header);
        t.run (&panic.header);
        t.run (nullptr, nullptr, 64, 0);
        t.open ();
        t.tap (260, 20);
        t.tap (292, 59);
        t.run ();
        t.run (&panic.header);
        expect (t.ended.empty (), "invalid port, raw MIDI, sequencer and auditions never invent a CLAP address");
    }
}

void scopeResetRace ()
{
    Test t;
    t.set (P::crush, .5);
    t.start ();
    t.open ();
    const auto idle = t.draw ();
    std::atomic<int> window{0};
    std::atomic<bool> done{false};
    std::atomic<bool> ok{true};
    std::thread ui ([&] {
        while (!done.load (std::memory_order_acquire))
        {
            const int w = window.load (std::memory_order_acquire);
            if (w & 1)
            {
                const auto px = t.draw ();
                if (window.load (std::memory_order_acquire) == w && different (idle, px, 230, 83, 324, 93))
                    ok.store (false, std::memory_order_release);
            }
            else
                std::this_thread::yield ();
        }
    });
    auto on = note (CLAP_EVENT_NOTE_ON, 12);
    for (int i = 0; i < 1000; ++i)
    {
        t.run (&on.header);
        t.run ();
        t.p->reset (t.p);
        const int w = i * 2 + 1;
        window.store (w, std::memory_order_release);
        t.run ();
        window.store (w + 1, std::memory_order_release);
    }
    done.store (true, std::memory_order_release);
    ui.join ();
    expect (ok.load (std::memory_order_acquire), "reset + render race never exposes stale scope samples");
}

void reactivateClearsWheel ()
{
    auto runOnce = [] (bool dirty) {
        Test t;
        t.set (P::seqOn, 0);
        t.set (P::notes, 0);
        t.set (P::timbre, 0);
        t.set (P::human, 0);
        t.set (P::drift, 0);
        t.set (P::echo, 0);
        t.set (P::space, 0);
        t.start ();
        if (dirty)
        {
            clap_event_midi bend{{sizeof bend, 0, 0, CLAP_EVENT_MIDI, 0}, 0, {0xe0, 0x7f, 0x7f}};
            clap_event_midi mod{{sizeof mod, 0, 0, CLAP_EVENT_MIDI, 0}, 0, {0xb0, 0x01, 127}};
            auto hit = note (CLAP_EVENT_NOTE_ON, 1);
            hit.key = 60;
            t.run (&bend.header, &mod.header);
            t.run (&hit.header);
            t.tail (8);
            t.p->stop_processing (t.p);
            t.p->deactivate (t.p);
            assert (t.p->activate (t.p, 44100, 1, 64));
            t.start ();
        }
        std::vector<float> out;
        auto hit = note (CLAP_EVENT_NOTE_ON, 2);
        hit.key = 60;
        t.run (&hit.header);
        out.insert (out.end (), t.audio[0], t.audio[0] + 64);
        for (int i = 0; i < 8; ++i)
        {
            t.run ();
            out.insert (out.end (), t.audio[0], t.audio[0] + 64);
        }
        return out;
    };
    const auto dirty = runOnce (true), clean = runOnce (false);
    expect (dirty.size () == clean.size () && std::memcmp (dirty.data (), clean.data (), dirty.size () * sizeof (float)) == 0,
            "reactivation resets MIDI pitch bend and mod wheel");
}

void defensiveAudioChecks ()
{
    // NaN note-on velocity is clamped to 0 and never poisons pad selection or audio output.
    {
        auto playPads = [] (double firstVel) {
            Test t;
            t.set (P::seqOn, 0);
            t.set (P::notes, 2);
            t.set (P::echo, 0);
            t.set (P::space, 0);
            t.set (P::human, 0);
            t.set (P::drift, 0);
            t.set (P::pitch1, -12);
            t.set (P::pitch1 + 1, 12);
            t.start ();
            auto bad = note (CLAP_EVENT_NOTE_ON, 1);
            bad.key = 36;
            bad.velocity = firstVel;
            auto good = note (CLAP_EVENT_NOTE_ON, 2);
            good.key = 37;
            good.velocity = .1;
            t.run (&bad.header, &good.header);
            return std::vector<float> (t.audio[0], t.audio[0] + 64);
        };
        const auto nanOut = playPads (std::numeric_limits<double>::quiet_NaN ());
        const auto zeroOut = playPads (0.);
        bool finite = true;
        for (float s : nanOut) finite &= std::isfinite (s);
        expect (finite && std::memcmp (nanOut.data (), zeroOut.data (), nanOut.size () * sizeof (float)) == 0,
                "NaN velocity on a pad is treated as 0 and loses to a positive-velocity pad");
    }
    {
        Test t;
        t.set (P::seqOn, 0);
        t.set (P::notes, 0);
        t.start ();
        auto bad = note (CLAP_EVENT_NOTE_ON, 1);
        bad.key = 60;
        bad.velocity = std::numeric_limits<double>::quiet_NaN ();
        t.run (&bad.header);
        bool finite = true;
        for (int i = 0; i < 64; ++i) finite &= std::isfinite (t.audio[0][i]) && std::isfinite (t.audio[1][i]);
        expect (finite, "NaN velocity on a key produces finite audio");
    }
    // process clears audio_outputs[0].constant_mask.
    {
        Test t;
        t.start ();
        float* lr[] = {t.audio[0], t.audio[1]};
        clap_audio_buffer b{lr, nullptr, 2, 0, 3};
        clap_event_transport tr{};
        tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE;
        tr.tempo = 120;
        t.count = 0;
        clap_process proc{0, 64, &tr, nullptr, &b, 0, 1, &t.in, &t.out};
        assert (t.p->process (t.p, &proc) == CLAP_PROCESS_CONTINUE);
        expect (b.constant_mask == 0, "process clears output constant_mask");
    }
    // MIDI CC 120/123 with bit 7 set in data[1]/data[2] stays ordered with note-ons on the same frame.
    {
        Test t;
        t.set (P::hold, .6);
        t.set (P::decay, 0);
        t.set (P::echo, 0);
        t.set (P::space, 0);
        t.start ();
        auto on = note (CLAP_EVENT_NOTE_ON, 1);
        on.key = 60;
        clap_event_midi cc{{sizeof cc, 0, 0, CLAP_EVENT_MIDI, 0}, 0, {0xb0, uint8_t (120 | 0x80), uint8_t (0 | 0x80)}};
        t.run (&on.header, &cc.header);
        expect (t.tail (4) < 1e-6f, "MIDI CC 120 masks & 0x7f when ordering frame-0 events");
    }
}

int main (int argc, char** argv)
{
    assert (argc == 2);
    void* so = dlopen (argv[1], RTLD_NOW | RTLD_LOCAL);
    assert (so);
    auto* entry = static_cast<const clap_plugin_entry*> (dlsym (so, "clap_entry"));
    assert (entry && entry->init (argv[1]));
    factory = static_cast<const clap_plugin_factory*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    assert (factory);

    noteEnds ();
    for (int late : {0, 32})
    {
        const float peak = transport (64, late);
        expect (peak > .001f && peak == transport (16, late), "opening step survives a 16+48 split");
    }
    for (int offset : {0, 7})
        for (int cc : {120, 123})
        {
            const float forward = panic (offset, cc, false), backward = panic (offset, cc, true);
            printf ("Frame %d, CC%d, forward %.7f, reversed %.7f\n", offset, cc, forward, backward);
            expect (forward < 1e-6f && backward > .001f, "same-frame MIDI panic follows note order");
        }
    for (int stroke : {5, 6})
    {
        expect (delayed (stroke, -1, true, -1) > .001f, "ordinary release leaves repeats");
        expect (delayed (stroke, -1, true, 19) < 1e-6f, "choke after release cancels repeats");
        expect (delayed (stroke, 0, false, 19) < 1e-6f, "choke newest id with same key held");
        expect (delayed (stroke, 1, false, 19) < 1e-6f, "same key on another channel cannot mask a choke");
        expect (delayed (stroke, 0, false, 18) > .001f, "choking older id leaves newer repeats");
    }
    expect (queuedRolls (false), "a channel choke clears a full queue of rolls");
    expect (queuedRolls (true), "a channel choke preserves interleaved rolls on another channel");
    expect (olderFlam (), "the older flam survives a newer same-key choke");
    for (int mode = 0; mode < 3; ++mode)
    {
        const float off = lastOwner (mode == 1, mode == 2, false);
        const float cut = lastOwner (mode == 1, mode == 2, true);
        printf ("Hold case %d, off %.7f, choke %.7f\n", mode, off, cut);
        expect (off < 1e-6f && cut < 1e-6f, "choking the last key ends Hold");
    }
    visibleChoke (64);
    visibleChoke (37);
    concurrentPreset ("mystik");
    concurrentPreset ("acid-gate");
    expect (slideBack (62, false) < 1e-6f, "slide back to newest surviving ID");
    expect (slideBack (60, false) > .001f, "older ID cannot choke the slide destination");
    expect (slideBack (60, true) < 1e-6f, "anonymous retrigger keeps its new position");
    deepStack ();
    resetDisplay (false);
    resetDisplay (true);
    resetReplay (false);
    resetReplay (true);
    deferredPresses ();
    pressAfterLoad (false);
    pressAfterLoad (true);
    const auto ghost = crushAfterSilence (false);
    printf ("Crush peak after silence %.7f\n", ghost);
    expect (ghost == 0, "enabling Crush on a silent drum cannot replay a previous strike");
    expect (crushAfterSilence (true) == 0, "no stale Crush sample while a delayed echo is pending");
    {
        const float one = rawUnderRebind (false), two = rawUnderRebind (true);
        printf ("MIDI key under CLAP notes: %.6f with one ID, %.6f after a rebind\n", one, two);
        expect (one > .001f && two > .001f, "a raw MIDI key survives a rebind of the CLAP notes above it");
    }
    {
        const int changes = turingBars ();
        printf ("Turing at Length 1: the bars changed in %d blocks\n", changes);
        expect (changes > 0, "the Mode tab repaints the Turing bars when the register changes without a strike");
    }
    {
        const int cases = crushBlockSizes ();
        printf ("Crush re-enabled after the tail: %d cases with the tail ending inside a block\n", cases);
        expect (cases > 0, "Crush re-enabled after its tail sounds the same in 1-frame and 64-frame blocks");
    }
    hidden ();
    bounceDisplay ();
    pitch ();
    concurrent ();
    scopeResetRace ();
    reactivateClearsWheel ();
    defensiveAudioChecks ();
    entry->deinit ();
    dlclose (so);
    return errors != 0;
}
