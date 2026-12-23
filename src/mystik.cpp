// Mystik: a west-coast hand drum for the MPC Sample and SP-16.
// This file is the CLAP side: the factory, ports, parameters, state, presets, notes and MIDI, Melodee's screen page and
// the process call, which cuts the block at each event so every change lands on its frame. The sound and the sequencer
// are in engine.h, voice.h and fx.h; the page in screen.h.
#include "engine.h"
#ifdef MYSTIK_SP16
#include "sp16/panel.h"
#else
#include "melodee_screen.h"
#include "screen.h"
#endif
#include "params.h"
#include "presets.h"

#include <clap/clap.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <new>

namespace mystik
{
namespace
{
const char* const features[] = { CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER, CLAP_PLUGIN_FEATURE_DRUM,
                                 CLAP_PLUGIN_FEATURE_STEREO, nullptr };

const clap_plugin_descriptor descriptor {
    CLAP_VERSION, "com.hdslave.mystik", "hdslave Mystik", "hdslave", "", "", "", MYSTIK_VERSION,
    "A west-coast hand drum: a complex oscillator and an eight-mode membrane struck through a modelled vactrol "
    "low-pass gate, with its own six-mode sequencer and a few cheap effects",
    features,
};

#ifndef MYSTIK_SP16
// The pads as Melodee reads them from a plug-in's library: with this, a plug-in track on Mystik plays its pads as
// notes 36-51 (pads A01-A16) whatever the key or octave, - / + move the bank (an octave a step pad's bank, padOf), and
// the Keys page names them. Kept in the binary by padsJson() below.
[[gnu::used]] const char padMapJson[] =
    "{\"pad_layout\":\"drums\",\"name\":\"hdslave Mystik\",\"levels\":{"
    "\"s1\":{\"name\":\"Step 1\",\"note\":36},\"s2\":{\"name\":\"Step 2\",\"note\":37},"
    "\"s3\":{\"name\":\"Step 3\",\"note\":38},\"s4\":{\"name\":\"Step 4\",\"note\":39},"
    "\"s5\":{\"name\":\"Step 5\",\"note\":40},\"s6\":{\"name\":\"Step 6\",\"note\":41},"
    "\"s7\":{\"name\":\"Step 7\",\"note\":42},\"s8\":{\"name\":\"Step 8\",\"note\":43},"
    "\"s9\":{\"name\":\"Step 9\",\"note\":44},\"s10\":{\"name\":\"Step 10\",\"note\":45},"
    "\"s11\":{\"name\":\"Step 11\",\"note\":46},\"s12\":{\"name\":\"Step 12\",\"note\":47},"
    "\"s13\":{\"name\":\"Step 13\",\"note\":48},\"s14\":{\"name\":\"Step 14\",\"note\":49},"
    "\"s15\":{\"name\":\"Step 15\",\"note\":50},\"s16\":{\"name\":\"Step 16\",\"note\":51}}}";
const char* padsJson()
{
    const char* volatile json = padMapJson;
    return json;
}

#endif

// A bit a parameter row, set from any thread, taken (and cleared) by the audio thread.
struct RowBits
{
    static constexpr int words = (paramCount + 63) / 64;
    std::atomic<uint64_t> word[words];
    RowBits() { for (auto& w : word) w.store (0, std::memory_order_relaxed); }
    void set (uint32_t row) { word[row >> 6].fetch_or (uint64_t (1) << (row & 63), std::memory_order_release); }
    bool any() const
    {
        for (const auto& w : word)
            if (w.load (std::memory_order_relaxed) != 0) return true;
        return false;
    }
    void clear() { for (auto& w : word) w.store (0, std::memory_order_relaxed); }
};

struct Plugin
{
    clap_plugin clap {};
    const clap_host* host = nullptr;
    // Every parameter's value. The audio thread writes it from events; the main thread reads it, and writes it when a
    // state is loaded or the page edits. The engine notices those at the next block.
#ifdef MYSTIK_SP16
    sp16::Parameter values[paramCount];
#else
    std::atomic<float> values[paramCount];
#endif
    std::atomic<bool> mainChanged { false };
#ifdef MYSTIK_SP16
    std::atomic<uint32_t> loadSerial { 0 };
    uint32_t settled = 0;
#else
    std::atomic<bool> settleWanted { false }; // a whole state or preset landed: settle on it, don't ease
#endif
    float applied[paramCount] {};
#ifdef MYSTIK_SP16
    sp16::Notes notes;
#endif
    Telemetry telemetry;
    Engine engine { &telemetry };
    bool active = false;
    // The steps' Pitch texts read as notes of Scale from Tune: when either moves, the host is asked (from the main
    // thread) to read the texts again.
    std::atomic<bool> textStale { false };
    const clap_host_params* hostParams = nullptr;
#ifdef MYSTIK_SP16
    sp16::Panel panel { values, telemetry };
    const sixteen_host_screen_t* hostScreen = nullptr;
    const clap_host_remote_controls* remote = nullptr;
    const clap_host_state* hostState = nullptr;
    unsigned nextPaint = 0;
    // The only panel button is Regenerate. Its only retry is Seed.
    // The high word is the patch generation. In the low word, bit 0 is
    // Regenerate and the remaining bits are the audition step plus one.
    std::atomic<uint64_t> panelPress { 0 }, auditionAt { 0 };
    bool seedPending = false; // audio thread, including flush while active
    // A host value that arrived while a load held its rows (publish refused): replayed once the load
    // settles and the row takes the settled serial, so the value is not dropped under the load.
    float heldValue[paramCount] {};
    bool heldSet[paramCount] {};
#else
    // Melodee's page. Values it sets are told to the host from the next process or flush (outgoing); its buttons and
    // the step it plays act at the next block (presses, audition), if they are fresh.
    const melodee_screen_host_t* hostScreen = nullptr;
    Screen screen { values, telemetry };
    RowBits outgoing, presses;
    // What the plug-in tells the host on its own and the host refused (a full queue): a button's release, Regenerate's
    // new Seed. A kept release goes first in the next process or flush, a kept value after that call's own events, at
    // the value then (tellReports). Only the audio side touches it (the main thread in a flush while inactive).
    RowBits reports;
    std::atomic<int> audition { -1 };
    PadLights lights;
    PageKeys keys;
    int litPlace = -1; // the step the lights show playing [audio thread]
    // The tail (tailGet): the rate, the song's tempo as the echo has it, and what the host was last told. tailMoved:
    // something it is worked out from may have moved.
    const clap_host_tail* hostTail = nullptr;
    double rate = 48000.0;
    std::atomic<double> tempo { 120.0 };
    std::atomic<uint32_t> toldTail { 0 };
    bool tailMoved = true;
    int64_t steadyNext = -1; // the steady_time the next call has if the host leaves nothing out (-1: not known)
#endif
    int reportRefusals = 0; // consecutive refused-report calls; bounds askToReport (see there)
    std::atomic<uint64_t> pressedAt { 0 };
    bool valuesMoved = false;
    float bend = 0.0f, mod = 0.0f; // MIDI pitch bend (semitones) and mod wheel
    uint32_t shownStrikes = 0;
    int shownPlace = -2;
#ifdef MYSTIK_SP16
    uint64_t shownBits = 0;
#endif
};

Plugin& of (const clap_plugin* p) { return *static_cast<Plugin*> (p->plugin_data); }

uint64_t steadyMs()
{
    return (uint64_t) std::chrono::duration_cast<std::chrono::milliseconds> (std::chrono::steady_clock::now().time_since_epoch()).count();
}
// A host may not run a plug-in for a while (Melodee puts a silent instrument to sleep): a page press older than this
// is dropped rather than played late.
constexpr uint64_t pressFreshMs = 500;

void requestPaint (const Plugin& p, uint32_t flags = 0)
{
#ifdef MYSTIK_SP16
    if (! p.panel.visible.load (std::memory_order_relaxed)) return;
    auto& pending = flags == sp16::Panel::animationOnly ? p.panel.animation : p.panel.dirty;
    pending.store (true, std::memory_order_release);
    if (p.hostScreen)
        p.hostScreen->request_redraw (p.host);
#else
    if (p.hostScreen != nullptr && p.hostScreen->redraw != nullptr)
        p.hostScreen->redraw (p.host, flags);
#endif
}

#ifndef MYSTIK_SP16
// [main thread] With the sequencer on every pad is a step: it lights as one. Off, the pads are keys: the host's lights.
void lightPads (Plugin& p)
{
    if (! p.lights.table) return;
    if (p.values[paramIndex (ParamId::seqOn)].load (std::memory_order_relaxed) < 0.5f) { p.lights.leave (p.host); return; }
    uint32_t colours[16];
    p.screen.padLights (colours);
    p.lights.show (p.host, colours);
}
#endif

TextContext contextOf (const Plugin& p)
{
    TextContext c;
    c.tune = p.values[paramIndex (ParamId::tune)].load (std::memory_order_relaxed);
    c.scale = p.values[paramIndex (ParamId::scale)].load (std::memory_order_relaxed);
    return c;
}

void textMoved (Plugin& p, uint32_t id)
{
    if (id != ParamId::tune && id != ParamId::scale)
        return;
    if (! p.textStale.exchange (true, std::memory_order_acq_rel) && p.host != nullptr && p.host->request_callback != nullptr)
        p.host->request_callback (p.host);
}

bool pushValue (const clap_output_events* out, uint32_t time, clap_id id, double value, uint32_t flags = 0)
{
    if (out == nullptr)
        return false;
    clap_event_param_value e {};
    e.header = { sizeof (e), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, flags };
    e.param_id = id;
    e.note_id = e.port_index = e.channel = e.key = -1;
    e.value = value;
    return out->try_push (out, &e.header);
}

// A report the host refused waits for its next call: ask for one, since a host may not run a sleeping instrument.
// Never asked from an inactive flush with no output queue (keepReport). Bounded like the NOTE_END patience in
// sp16/bridge.h: after `reportPatience` consecutive refusals the asking stops (kept reports still ride the
// next host-initiated call), so a permanently refusing host cannot keep the plug-in awake forever. The
// counter is audio-side only and clears on any successful drain (tellHost/reportSeed success paths reset it
// through noteReportSent()).
constexpr int reportPatience = 64;
void askToReport (Plugin& p)
{
    if (p.reportRefusals >= reportPatience)
        return;
    ++p.reportRefusals;
    if (p.host == nullptr)
        return;
    if (p.active)
    {
        if (p.host->request_process != nullptr)
            p.host->request_process (p.host);
    }
    else if (p.hostParams != nullptr && p.hostParams->request_flush != nullptr)
        p.hostParams->request_flush (p.host);
}

// The values the page set, told to the host (its copy, its automation and its knobs follow). Retried if the queue is
// full. `in`: this block's events, told before they are applied. A value among them (a pot, automation) is the later
// one and stands here: the page's own, told after it, would leave the host with the older of the two.
void tellHost (Plugin& p, const clap_output_events* out, const clap_input_events* in)
{
#ifdef MYSTIK_SP16
    if (p.panel.queue.drain (out, in, p.values))
        p.reportRefusals = 0;
    else if (p.active || out)
        askToReport (p);
#else
    if (out == nullptr || ! p.outgoing.any())
        return;
    uint64_t theirs[RowBits::words] {};
    for (uint32_t i = 0, count = in != nullptr ? in->size (in) : 0; i < count; ++i)
    {
        const auto* e = in->get (in, i);
        if (e->space_id != CLAP_CORE_EVENT_SPACE_ID || e->type != CLAP_EVENT_PARAM_VALUE)
            continue;
        const int row = paramIndex (reinterpret_cast<const clap_event_param_value*> (e)->param_id);
        if (row >= 0)
            theirs[row >> 6] |= uint64_t (1) << (row & 63);
    }
    bool refused = false;
    for (int w = 0; w < RowBits::words; ++w)
    {
        uint64_t rows = p.outgoing.word[w].exchange (0, std::memory_order_acquire) & ~theirs[w];
        while (rows != 0)
        {
            const uint32_t row = (uint32_t) (w * 64 + __builtin_ctzll (rows));
            rows &= rows - 1;
            if (! pushValue (out, 0, paramTable[row].id, p.values[row].load (std::memory_order_relaxed)))
                p.outgoing.set (row), refused = true;
        }
    }
    if (refused)
        askToReport (p);
    else
        p.reportRefusals = 0;
#endif
}

#ifdef MYSTIK_SP16
// Never replay a seed that a preset or host event has since replaced.
void reportSeed (Plugin& p, const clap_output_events* out, uint32_t time)
{
    const auto v = p.values[paramIndex (ParamId::seed)].load (std::memory_order_relaxed);
    if (pushValue (out, time, ParamId::seed, v, CLAP_EVENT_DONT_RECORD))
        p.seedPending = false, p.reportRefusals = 0;
    else if (out || p.active)
        askToReport (p);
}
inline void tellReports (Plugin& p, const clap_output_events* out, uint32_t time, bool)
{
    if (p.seedPending) reportSeed (p, out, time);
}
#else
// A kept report's flags and value: a button's release is 0 and recorded as its press was; a value the plug-in set
// itself (Regenerate's Seed) is what it is now, and not the player's automation to record.
uint32_t reportFlags (uint32_t row) { return paramTable[row].kind == Kind::button ? 0u : (uint32_t) CLAP_EVENT_DONT_RECORD; }
double reportValue (const Plugin& p, uint32_t row)
{
    return paramTable[row].kind == Kind::button ? 0.0 : (double) p.values[row].load (std::memory_order_relaxed);
}

// The momentary buttons' bits, a word of RowBits each: a kept release goes first in the next call, a kept value last.
struct Rows { uint64_t word[RowBits::words]; };
constexpr Rows buttonRowsOf()
{
    Rows r {};
    for (uint32_t i = 0; i < paramCount; ++i)
        if (paramTable[i].kind == Kind::button)
            r.word[i >> 6] |= uint64_t (1) << (i & 63);
    return r;
}
constexpr Rows buttonRows = buttonRowsOf();

// A report the host refuses is kept for the next call, and the host asked for one. A flush with no output queue at all
// asks for nothing while inactive: a host that answered with another such flush would loop. The next block, or the
// next flush with a queue, sends it.
void keepReport (Plugin& p, const clap_output_events* out, uint32_t row)
{
    p.reports.set (row);
    if (out != nullptr || p.active)
        askToReport (p);
}

// A button's release, sent at its press: 0, recordable. Refused, it is kept for the start of the next call. Sent, it
// leaves a release still kept from an earlier press as it is: that one goes first in the next call, so each press has
// its own release.
[[maybe_unused]] void reportRelease (Plugin& p, const clap_output_events* out, uint32_t time, uint32_t row)
{
    if (! pushValue (out, time, paramTable[row].id, 0.0, 0))
        keepReport (p, out, row);
}

// The kept reports of one kind, sent again. The buttons' releases (always 0, never pressing again) go first in a call,
// before its own events, so each comes before a later press's own. The values the plug-in set (the Seed) go last,
// after the call's events, at the value then: a value the host sent in the call is answered with itself, never with
// an older one it refused.
void tellReports (Plugin& p, const clap_output_events* out, uint32_t time, bool releases)
{
    if (! p.reports.any())
        return;
    bool refused = false;
    for (int w = 0; w < RowBits::words; ++w)
    {
        const uint64_t kind = releases ? buttonRows.word[w] : ~buttonRows.word[w];
        uint64_t rows = p.reports.word[w].fetch_and (~kind, std::memory_order_acquire) & kind;
        while (rows != 0)
        {
            const uint32_t row = (uint32_t) (w * 64 + __builtin_ctzll (rows));
            rows &= rows - 1;
            if (! pushValue (out, time, paramTable[row].id, reportValue (p, row), reportFlags (row)))
                p.reports.set (row), refused = true;
        }
    }
    if (refused && (out != nullptr || p.active))
        askToReport (p);
    else if (!refused)
        p.reportRefusals = 0;
}

#endif

// Parameters --------------------------------------------------------------------------------------------------

uint32_t paramsCount (const clap_plugin*) { return paramCount; }

bool paramsInfo (const clap_plugin*, uint32_t index, clap_param_info* info)
{
    if (index >= paramCount)
        return false;
    const auto& p = paramTable[index];
    *info = {};
    info->id = p.id;
    info->flags = CLAP_PARAM_IS_AUTOMATABLE | (p.kind != Kind::continuous ? (uint32_t) CLAP_PARAM_IS_STEPPED : 0u)
                | (p.kind == Kind::choice || p.kind == Kind::button ? (uint32_t) CLAP_PARAM_IS_ENUM : 0u);
    std::snprintf (info->name, sizeof (info->name), "%s", p.name);
    std::snprintf (info->module, sizeof (info->module), "%s", p.module);
    info->min_value = p.min;
    info->max_value = p.max;
    info->default_value = p.def;
    return true;
}

bool paramsValue (const clap_plugin* plugin, clap_id id, double* value)
{
    const int index = paramIndex (id);
    if (index < 0 || value == nullptr)
        return false;
    *value = of (plugin).values[index].load (std::memory_order_relaxed);
    return true;
}

bool paramsToText (const clap_plugin* plugin, clap_id id, double value, char* text, uint32_t size)
{
    const int index = paramIndex (id);
    if (index < 0 || size == 0 || text == nullptr)
        return false;
    formatParam (paramTable[index], (float) value, text, size, contextOf (of (plugin)));
    return true;
}

bool paramsFromText (const clap_plugin* plugin, clap_id id, const char* text, double* value)
{
    const int index = paramIndex (id);
    if (index < 0 || text == nullptr)
        return false;
    float v = 0.0f;
    if (! parseParam (paramTable[index], text, v, contextOf (of (plugin)))) // a step's Pitch by its note's name
        return false;
    *value = v;
    return true;
}

// MIDI: notes, the wheel (pitch bend +-2 semitones, mod wheel folds), and the channel modes, which hosts send on stop
// and panic (Melodee sends 120 and 123 on every channel): 120 at 0 All Sound Off, 123 at 0 All Notes Off, and 121 (at
// any value) Reset All Controllers, which puts the bend and the mod wheel back at rest. None moves a parameter.
void midi (Plugin& p, const uint8_t* data)
{
    const int status = data[0] & 0xf0, a = data[1] & 0x7f, b = data[2] & 0x7f;
#ifdef MYSTIK_SP16
    if (status == 0x80 || status == 0x90) p.notes.rawNotes = true;
    if (status == 0xb0 && b == 0 && (a == 120 || a == 123))
    {
        p.notes.count = 0;
        p.notes.allHeld = false;
    }
#endif
    switch (status)
    {
        case 0x90:
#ifdef MYSTIK_SP16
            if (b > 0) { p.engine.noteOn (a, (float) b / 127.0f, -2, int16_t (data[0] & 15)); break; }
#else
            if (b > 0) { p.engine.noteOn (a, (float) b / 127.0f); break; }
#endif
            [[fallthrough]];
        case 0x80:
#ifdef MYSTIK_SP16
            p.engine.noteOffSource ({ -2, int16_t (data[0] & 15), int16_t (a) });
#else
            p.engine.noteOff (a);
#endif
            break;
        case 0xe0: p.bend = ((float) ((b << 7) | a) - 8192.0f) / 8192.0f * 2.0f, p.engine.wheel (p.bend, p.mod); break;
        case 0xb0:
            if (a == 1)
                p.mod = (float) b / 127.0f * 0.5f, p.engine.wheel (p.bend, p.mod);
            else if (a == 121)
                p.bend = p.mod = 0.0f, p.engine.wheel (p.bend, p.mod);
            else if (b == 0 && a == 120)
                p.engine.allSoundOff();
            else if (b == 0 && a == 123)
                p.engine.allNotesOff();
            break;
        default: break;
    }
}

// One event: parameter values go to the engine at once; notes play it. A button's release is sent back stamped no
// later than `lastFrame`.
void handle (Plugin& p, const clap_event_header* e, const clap_output_events* out, uint32_t lastFrame)
{
    if (e->space_id != CLAP_CORE_EVENT_SPACE_ID)
        return;
    switch (e->type)
    {
        case CLAP_EVENT_PARAM_VALUE:
        {
            const auto* v = reinterpret_cast<const clap_event_param_value*> (e);
            const int index = paramIndex (v->param_id);
            if (index < 0)
                break;
            const auto& info = paramTable[index];
            const float value = clampParam (info, (float) v->value);
            if (info.kind == Kind::button)
            {
#ifdef MYSTIK_SP16
                // Keep a host switch where it was set (SPEC 6.6). Only the
                // rising edge regenerates. Restoring a state never fires it.
                if (value > p.applied[index]) p.engine.press (info.id);
                if (! p.values[index].publish (value, p.settled))
                    p.heldValue[index] = value, p.heldSet[index] = true;
                p.applied[index] = value;
                (void) out;
                (void) lastFrame;
#else
                if (value >= 0.5f)
                {
                    p.engine.press (info.id);
                    reportRelease (p, out, std::min (e->time, lastFrame), (uint32_t) index);
                }
                p.values[index].store (0.0f, std::memory_order_relaxed);
                p.applied[index] = 0.0f;
#endif
                break;
            }
            const bool moved = p.applied[index] != value;
#ifdef MYSTIK_SP16
            if (! p.values[index].publish (value, p.settled))
                p.heldValue[index] = value, p.heldSet[index] = true;
#else
            p.values[index].store (value, std::memory_order_relaxed);
#endif
            p.applied[index] = value;
            p.engine.set (info.id, value);
            if (moved)
                textMoved (p, info.id), p.valuesMoved = true;
            break;
        }
#ifdef MYSTIK_SP16
        case CLAP_EVENT_NOTE_ON:
        case CLAP_EVENT_NOTE_OFF:
        case CLAP_EVENT_NOTE_CHOKE:
            p.notes.handle (p.engine, *reinterpret_cast<const clap_event_note*> (e));
            break;
#else
        case CLAP_EVENT_NOTE_ON:
        {
            const auto* n = reinterpret_cast<const clap_event_note*> (e);
            if (n->key >= 0 && n->key < 128)
            {
                if (n->velocity > 0.0)
                    p.engine.noteOn (n->key, (float) std::min (1.0, n->velocity));
                else
                    p.engine.noteOff (n->key);
            }
            break;
        }
        case CLAP_EVENT_NOTE_OFF:
        {
            const auto* n = reinterpret_cast<const clap_event_note*> (e);
            p.engine.noteOff (n->key >= 0 && n->key < 128 ? n->key : -1); // -1: a wildcard, every key
            break;
        }
        case CLAP_EVENT_NOTE_CHOKE: p.engine.choke(); break; // a cut: one drum, so the drum stops
#endif
        case CLAP_EVENT_MIDI: midi (p, reinterpret_cast<const clap_event_midi*> (e)->data); break;
        default: break;
    }
}

#ifdef MYSTIK_SP16
// Both entry points can receive a switch edge immediately after a load.
void applyMainChanges (Plugin& p)
{
    if (p.mainChanged.exchange (false, std::memory_order_acquire))
    {
        // A concurrent preset must not apply half a patch. Retry next
        // block rather than waiting for its writer on the audio thread.
        float snapshot[paramCount];
        const auto serial = p.loadSerial.load (std::memory_order_acquire);
        for (uint32_t i = 0; i < paramCount; ++i)
            snapshot[i] = p.values[i].load (std::memory_order_relaxed);
        std::atomic_thread_fence (std::memory_order_acquire);
        if ((serial & 1u) || serial != p.loadSerial.load (std::memory_order_relaxed))
            p.mainChanged.store (true, std::memory_order_release);
        else
        {
            for (uint32_t i = 0; i < paramCount; ++i)
                if (snapshot[i] != p.applied[i])
                    p.applied[i] = snapshot[i], p.engine.set (paramTable[i].id, snapshot[i]);
            if (serial != p.settled)
                p.engine.settle(), p.settled = serial;
            // Host values refused under the load land now, on top of the loaded ones: the held host value
            // itself (not the loaded snapshot) is what was refused publish under the load.
            for (uint32_t i = 0; i < paramCount; ++i)
                if (p.heldSet[i])
                {
                    p.heldSet[i] = false;
                    p.values[i].publish (p.heldValue[i], p.settled);
                    p.applied[i] = p.heldValue[i];
                    p.engine.set (paramTable[i].id, p.heldValue[i]);
                }
        }
    }
}
#endif

void publishSeed (Plugin& p)
{
    float seedValue = 0.0f;
    if (p.engine.takeSeed (seedValue))
    {
        const int index = paramIndex (ParamId::seed);
#ifdef MYSTIK_SP16
        p.applied[index] = seedValue;
        // Keep applied in step with the engine even if a later preset
        // won the race. Its Seed will be restored on the next snapshot.
        // seedPending means "a Seed report is owed": on success reportSeed
        // pushes the row and clears it. On refusal (a load holds the row)
        // the report stays owed (seedPending) and retries next call, when
        // the row has settled: unlike a host value, a regenerated Seed must
        // NOT be held onto the load, or it would overwrite the preset's
        // Seed at settle (the preset wins over a pending Regenerate).
        p.values[index].publish (seedValue, p.settled);
        p.seedPending = true;
#else
        p.values[index].store (seedValue, std::memory_order_relaxed);
        p.applied[index] = seedValue;
        p.reports.set ((uint32_t) index);
#endif
        p.valuesMoved = true;
    }
}

void paramsFlush (const clap_plugin* plugin, const clap_input_events* in, const clap_output_events* out)
{
    auto& p = of (plugin);
    const uint32_t count = in != nullptr ? in->size (in) : 0;
    bool changed = false;
#ifdef MYSTIK_SP16
    if (p.active && p.mainChanged.load (std::memory_order_relaxed)) applyMainChanges (p);
    tellHost (p, out, in); // like process, consume queued touches before applying the host batch
#else
    tellReports (p, out, 0, true); // retry releases first
#endif
    for (uint32_t i = 0; i < count; ++i)
    {
        const auto* e = in->get (in, i);
        if (e->space_id != CLAP_CORE_EVENT_SPACE_ID || e->type != CLAP_EVENT_PARAM_VALUE)
            continue;
        // Active, a flush comes on the audio thread in place of a process call: the engine takes it as it would there.
        if (p.active)
        {
            handle (p, e, out, 0);
            changed = true;
            continue;
        }
        // Not active: only values are kept. A button's press does nothing, then or later, but reports itself released
        // as it does when active, so the host's copy does not stay pressed.
        const auto* v = reinterpret_cast<const clap_event_param_value*> (e);
        const int index = paramIndex (v->param_id);
        if (index >= 0 && paramTable[index].kind == Kind::button)
        {
#ifdef MYSTIK_SP16
            p.applied[index] = clampParam (paramTable[index], (float) v->value);
            p.values[index].store (p.applied[index], std::memory_order_relaxed);
#else
            if (clampParam (paramTable[index], (float) v->value) >= 0.5f)
                reportRelease (p, out, 0, (uint32_t) index);
#endif
        }
        else if (index >= 0)
        {
            const float value = clampParam (paramTable[index], (float) v->value);
            p.values[index].store (value, std::memory_order_relaxed);
            p.applied[index] = value;
            p.engine.set (paramTable[index].id, value);
            textMoved (p, v->param_id);
            changed = true;
        }
    }
#ifdef MYSTIK_SP16
    // A host may save a sleeping instrument immediately after flush.
    // Publish a regenerated Seed now, with the same retry as process.
    if (p.active) publishSeed (p);
#else
    tellHost (p, out, nullptr); // after the flush's own values: each at its value now
#endif
    tellReports (p, out, 0, false);
    if (changed)
        requestPaint (p);
#ifndef MYSTIK_SP16
    if (changed) p.lights.ask (p.host);
#endif
}

const clap_plugin_params paramsExtension { paramsCount, paramsInfo, paramsValue, paramsToText, paramsFromText, paramsFlush };

// State: "MYST", a version, the number of values, then (id, value) pairs; unknown ids are skipped, missing ones keep
// their defaults, so a state saved by another version still loads.
constexpr char stateTag[4] = { 'M', 'Y', 'S', 'T' };
constexpr uint32_t stateVersion = 1;

bool writeAll (const clap_ostream* s, const void* data, uint64_t size)
{
    const auto* at = static_cast<const uint8_t*> (data);
    while (size > 0)
    {
        const int64_t n = s->write (s, at, size);
        if (n <= 0)
            return false;
        at += n;
        size -= (uint64_t) n;
    }
    return true;
}

bool readAll (const clap_istream* s, void* data, uint64_t size)
{
    auto* at = static_cast<uint8_t*> (data);
    while (size > 0)
    {
        const int64_t n = s->read (s, at, size);
        if (n <= 0)
            return false;
        at += n;
        size -= (uint64_t) n;
    }
    return true;
}

// Every value at once, from the main thread (a state or a preset loaded). Edits the page still had to tell are
// dropped: the loaded values win. The voice settles on them whole at the next block. The sequencer's own state
// (its place, its modes' memory, hits still queued, held keys) is the performance's, not the patch's, and
// survives the load; a new Seed, Rule or Seq Mode among the values reseeds it through Engine::set as usual, and a Seq
// Mode that leaves Bounce drops the hits its ball still had to come.
void setAll (Plugin& p, const float* values)
{
#ifdef MYSTIK_SP16
    p.panel.cancel();
    p.panel.queue.edited = false;
    p.panel.queue.generation.fetch_add (1, std::memory_order_release);
    for (uint32_t i = 0; i < paramCount; ++i)
        p.heldSet[i] = false; // a refused host value from an earlier patch does not ride this load
    const auto serial = p.loadSerial.fetch_add (1, std::memory_order_acq_rel) + 2;
    p.panelPress.store (0, std::memory_order_relaxed);
#else
    p.outgoing.clear();
    p.presses.clear();
    p.audition.store (-1, std::memory_order_relaxed);
#endif
#ifdef MYSTIK_SP16
    for (uint32_t i = 0; i < paramCount; ++i)
        p.values[i].state.store ({ values[i], serial }, std::memory_order_relaxed);
    p.loadSerial.store (serial, std::memory_order_release);
#else
    for (uint32_t i = 0; i < paramCount; ++i)
        p.values[i].store (values[i], std::memory_order_relaxed);
    p.settleWanted.store (true, std::memory_order_release);
    lightPads (p);
#endif
    p.mainChanged.store (true, std::memory_order_release);
    if (! p.active)
        for (uint32_t i = 0; i < paramCount; ++i)
            p.applied[i] = values[i], p.engine.set (paramTable[i].id, values[i]);
    p.textStale.store (true, std::memory_order_release);
    if (p.host != nullptr && p.host->request_callback != nullptr)
        p.host->request_callback (p.host);
    requestPaint (p);
#ifdef MYSTIK_SP16
    if (! p.active && p.panel.queue.pending)
    {
        p.panel.queue.pending = false;
        if (p.hostParams && p.hostParams->request_flush) p.hostParams->request_flush (p.host);
    }
    if (p.host->request_process) p.host->request_process (p.host);
#endif
}

bool stateSave (const clap_plugin* plugin, const clap_ostream* stream)
{
    auto& p = of (plugin);
    const uint32_t header[2] = { stateVersion, paramCount };
    if (! writeAll (stream, stateTag, 4) || ! writeAll (stream, header, sizeof (header)))
        return false;
    for (uint32_t i = 0; i < paramCount; ++i)
    {
        const struct { uint32_t id; float value; } pair { paramTable[i].id, p.values[i].load (std::memory_order_relaxed) };
        if (! writeAll (stream, &pair, sizeof (pair)))
            return false;
    }
    return true;
}

bool stateLoad (const clap_plugin* plugin, const clap_istream* stream)
{
    auto& p = of (plugin);
    char tag[4] = {};
    uint32_t header[2] = {};
    if (! readAll (stream, tag, 4) || std::memcmp (tag, stateTag, 4) != 0 || ! readAll (stream, header, sizeof (header))
        || header[0] == 0 || header[0] > stateVersion || header[1] > 4096)
        return false;
    float loaded[paramCount];
    for (uint32_t i = 0; i < paramCount; ++i)
        loaded[i] = paramTable[i].def;
    bool sawHuman = false;
    for (uint32_t i = 0; i < header[1]; ++i)
    {
        struct { uint32_t id; float value; } pair {};
        if (! readAll (stream, &pair, sizeof (pair)))
            return false;
        sawHuman |= pair.id == ParamId::human;
        const int index = paramIndex (pair.id);
#ifdef MYSTIK_SP16
        if (index >= 0)
#else
        if (index >= 0 && paramTable[index].kind != Kind::button)
#endif
            loaded[index] = clampParam (paramTable[index], pair.value);
    }
    // A state from before Human (0.1 had none) sounded with no variation from hit to hit: it loads at 0, as the
    // 0.1 presets keep it, not at the later default.
    if (! sawHuman)
        loaded[paramIndex (ParamId::human)] = 0.0f;
    setAll (p, loaded);
#ifdef MYSTIK_SP16
    if (p.hostParams && p.hostParams->rescan) p.hostParams->rescan (p.host, CLAP_PARAM_RESCAN_VALUES);
#endif
    return true;
}

const clap_plugin_state stateExtension { stateSave, stateLoad };

// Presets (presets.h): inside the plug-in, listed by the preset-discovery factory and loaded by their key.
bool presetFromLocation (const clap_plugin* plugin, uint32_t kind, const char*, const char* key)
{
    auto& p = of (plugin);
    const Preset* preset = kind == CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN ? findPreset (key) : nullptr;
    const auto* hostPresets = static_cast<const clap_host_preset_load*> (p.host->get_extension (p.host, CLAP_EXT_PRESET_LOAD));
    if (preset == nullptr)
    {
        if (hostPresets != nullptr && hostPresets->on_error != nullptr)
            hostPresets->on_error (p.host, kind, nullptr, key, 0, "no such preset");
        return false;
    }
    float values[paramCount];
    presetValuesOf (*preset, values);
    setAll (p, values);
    if (p.hostParams != nullptr && p.hostParams->rescan != nullptr)
        p.hostParams->rescan (p.host, CLAP_PARAM_RESCAN_VALUES);
    if (hostPresets != nullptr && hostPresets->loaded != nullptr)
        hostPresets->loaded (p.host, kind, nullptr, key);
    return true;
}

const clap_plugin_preset_load presetExtension { presetFromLocation };

// Ports: one stereo out (Melodee plays a mono port on the left only), one note input (CLAP notes or MIDI).
uint32_t audioCount (const clap_plugin*, bool input) { return input ? 0 : 1; }
bool audioGet (const clap_plugin*, uint32_t index, bool input, clap_audio_port_info* info)
{
    if (input || index != 0)
        return false;
    *info = {};
    info->id = 0;
    std::snprintf (info->name, sizeof (info->name), "Out");
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->channel_count = 2;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = CLAP_INVALID_ID;
    return true;
}
const clap_plugin_audio_ports audioExtension { audioCount, audioGet };

uint32_t noteCount (const clap_plugin*, bool input) { return input ? 1 : 0; }
bool noteGet (const clap_plugin*, uint32_t index, bool input, clap_note_port_info* info)
{
    if (! input || index != 0)
        return false;
    *info = {};
    info->id = 0;
    info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
    info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
    std::snprintf (info->name, sizeof (info->name), "Notes");
    return true;
}
const clap_plugin_note_ports noteExtension { noteCount, noteGet };

// The plug-in -------------------------------------------------------------------------------------------------

#ifndef MYSTIK_SP16
// Tail: how long Echo and Space ring after the drum, 0 with both off, endless with Repeats that never die. A host that
// renders until the sound is over (hdslaveOS's Ring print) waits this long in silence, where the next repeat may come.
uint32_t tailGet (const clap_plugin* plugin)
{
    auto& p = of (plugin);
    const auto value = [&p] (uint32_t id) { return p.values[paramIndex (id)].load (std::memory_order_relaxed); };
    FxKnobs k;
    k.echo = value (ParamId::echo), k.echoTime = (int) value (ParamId::echoTime), k.repeats = value (ParamId::repeats);
    k.space = value (ParamId::space), k.spaceDecay = value (ParamId::spaceDecay);
    const double samples = Effects::tailSeconds (k, p.tempo.load (std::memory_order_relaxed), p.rate) * p.rate;
    const auto told = std::isinf (samples) ? (uint32_t) INT32_MAX : (uint32_t) std::min (samples, (double) INT32_MAX - 1.0);
    p.toldTail.store (told, std::memory_order_relaxed);
    return told;
}
const clap_plugin_tail tailExtension { tailGet };

// [audio thread] The host reads the tail again when it is another than it last read.
[[gnu::noinline, gnu::cold]] void tellTail (Plugin& p)
{
    p.tailMoved = false;
    const uint32_t before = p.toldTail.load (std::memory_order_relaxed);
    if (tailGet (&p.clap) != before && p.hostTail != nullptr && p.hostTail->changed != nullptr)
        p.hostTail->changed (p.host);
}
#endif

bool pluginInit (const clap_plugin* plugin)
{
    auto& p = of (plugin);
    for (uint32_t i = 0; i < paramCount; ++i)
    {
        p.values[i].store (paramTable[i].def, std::memory_order_relaxed);
        p.applied[i] = paramTable[i].def;
        p.engine.set (paramTable[i].id, paramTable[i].def);
    }
    p.hostParams = static_cast<const clap_host_params*> (p.host->get_extension (p.host, CLAP_EXT_PARAMS));
#ifdef MYSTIK_SP16
    p.remote = static_cast<const clap_host_remote_controls*> (p.host->get_extension (p.host, CLAP_EXT_REMOTE_CONTROLS));
    if (! p.remote)
        p.remote = static_cast<const clap_host_remote_controls*> (p.host->get_extension (p.host, CLAP_EXT_REMOTE_CONTROLS_COMPAT));
    p.hostState = static_cast<const clap_host_state*> (p.host->get_extension (p.host, CLAP_EXT_STATE));
    const auto* h = static_cast<const sixteen_host_screen_t*> (p.host->get_extension (p.host, SIXTEEN_EXT_SCREEN_HOST));
    if (h && h->struct_size >= sizeof (*h) && h->version >= SIXTEEN_SCREEN_VERSION && h->request_redraw)
        p.hostScreen = h;
    p.engine.watch (nullptr);
#else
    (void) padsJson();
    p.hostScreen = static_cast<const melodee_screen_host_t*> (screenHostOf (p.host));
    p.hostTail = static_cast<const clap_host_tail*> (p.host->get_extension (p.host, CLAP_EXT_TAIL));
    p.lights.find (p.host);
    p.keys.find (p.host);
    lightPads (p);
    if (p.hostScreen == nullptr) // no page will ever read the engine's report of itself: don't keep it
        p.engine.watch (nullptr);
#endif
    return true;
}

void pluginDestroy (const clap_plugin* plugin)
{
    auto* p = &of (plugin);
    p->~Plugin();
    ::operator delete (p, std::align_val_t (64));
}

#ifdef MYSTIK_SP16
void clearDisplay (Plugin& p)
{
    // A reset can be the last callback before a track goes to sleep.
    p.engine.hiddenPanel (p.telemetry);
    p.telemetry.place.store (-1, std::memory_order_relaxed);
    p.panel.tail = 0;
    p.shownPlace = -1;
    p.shownStrikes = p.engine.strikeCount();
    p.shownBits = p.engine.patternBits();
}
#endif

bool pluginActivate (const clap_plugin* plugin, double rate, uint32_t, uint32_t maxFrames)
{
    auto& p = of (plugin);
    if (! (rate >= 8000.0 && rate <= 384000.0))
        return false;
    p.engine.prepare (rate, maxFrames);
#ifdef MYSTIK_SP16
    p.notes.reset();
    p.engine.wheel (0, 0);
    p.mod = p.bend = 0;
    p.nextPaint = (unsigned) (rate / 25.);
    p.panel.interval = p.nextPaint;
    clearDisplay (p);
#else
    p.rate = rate;
    p.tailMoved = true;
    p.steadyNext = -1;
#endif
    p.active = true;
    return true;
}

void pluginDeactivate (const clap_plugin* plugin)
{
    of (plugin).active = false;
#ifdef MYSTIK_SP16
    of (plugin).panelPress.store (0, std::memory_order_relaxed);
#endif
}
bool pluginStart (const clap_plugin*) { return true; }
void pluginStop (const clap_plugin*) {}
void pluginReset (const clap_plugin* plugin)
{
    auto& p = of (plugin);
#ifdef MYSTIK_SP16
    p.engine.resetPlayback();
    p.notes.reset();
    p.engine.wheel (0, 0);
    p.mod = p.bend = 0;
    p.panelPress.store (0, std::memory_order_relaxed);
    clearDisplay (p);
    requestPaint (p);
#else
    p.engine.reset();
    // No step plays now, whether or not a block follows.
    p.telemetry.running.store (false, std::memory_order_relaxed);
    p.telemetry.place.store (-1, std::memory_order_relaxed);
    p.litPlace = -1;
    p.lights.ask (p.host);
#endif
}

// Denormals: flushed to zero for the block (the gate and the membrane decay into them).
struct FlushDenormals
{
#if defined(__aarch64__)
    uint64_t saved;
    FlushDenormals() { asm volatile ("mrs %0, fpcr" : "=r"(saved)); asm volatile ("msr fpcr, %0" ::"r"(saved | (1ull << 24))); }
    ~FlushDenormals() { asm volatile ("msr fpcr, %0" ::"r"(saved)); }
#elif defined(__arm__) && defined(MYSTIK_SP16)
    uint32_t saved;
    FlushDenormals()
    {
        asm volatile ("vmrs %0, fpscr" : "=r"(saved));
        asm volatile ("vmsr fpscr, %0" :: "r"(saved | (3u << 24)) : "memory");
    }
    ~FlushDenormals() { asm volatile ("vmsr fpscr, %0" :: "r"(saved) : "memory"); }
#elif defined(__SSE__)
    unsigned saved;
    FlushDenormals() { saved = __builtin_ia32_stmxcsr(); __builtin_ia32_ldmxcsr (saved | 0x8040); }
    ~FlushDenormals() { __builtin_ia32_ldmxcsr (saved); }
#endif
};

// The page's buttons and the step it plays, at the block's first frame, if they are fresh.
#ifdef MYSTIK_SP16
void takePress (Plugin& p, uint64_t press)
{
    if (uint32_t (press >> 32) != p.settled) return;
    // A press made after a concurrent load belongs to the next snapshot.
    // A newer press replacing this one must remain available as well.
    if (! p.panelPress.compare_exchange_strong (press, 0, std::memory_order_acquire)) return;
    const auto now = steadyMs();
    const auto action = uint32_t (press);
    if ((action & 1) && now - p.pressedAt.load (std::memory_order_acquire) <= pressFreshMs)
        p.engine.press (ParamId::regenerate);
    if ((action >> 1) && now - p.auditionAt.load (std::memory_order_acquire) <= pressFreshMs)
        p.engine.audition (int (action >> 1) - 1);
}
inline void takePresses (Plugin& p)
{
    if (auto press = p.panelPress.load (std::memory_order_relaxed)) takePress (p, press);
}
#else
void takePresses (Plugin& p)
{
    if (! p.presses.any() && p.audition.load (std::memory_order_relaxed) < 0)
        return;
    const bool fresh = steadyMs() - p.pressedAt.load (std::memory_order_acquire) <= pressFreshMs;
    for (int w = 0; w < RowBits::words; ++w)
    {
        uint64_t rows = p.presses.word[w].exchange (0, std::memory_order_acquire);
        while (rows != 0)
        {
            const uint32_t row = (uint32_t) (w * 64 + __builtin_ctzll (rows));
            rows &= rows - 1;
            if (fresh)
                p.engine.press (paramTable[row].id);
        }
    }
    const int s = p.audition.exchange (-1, std::memory_order_acquire);
    if (fresh && s >= 0)
        p.engine.audition (s);
}
#endif

clap_process_status pluginProcess (const clap_plugin* plugin, const clap_process* process)
{
    auto& p = of (plugin);
    FlushDenormals flush;
    const uint32_t frames = process->frames_count;
    if (process->audio_outputs_count < 1 || ! process->audio_outputs || process->audio_outputs[0].channel_count < 1
        || ! process->audio_outputs[0].data32 || ! process->audio_outputs[0].data32[0])
        return CLAP_PROCESS_ERROR;
#ifdef MYSTIK_SP16
    process->audio_outputs[0].constant_mask = 0;
#endif
    float* left = process->audio_outputs[0].data32[0];
    float* right = process->audio_outputs[0].channel_count > 1 ? process->audio_outputs[0].data32[1] : nullptr;

#ifdef MYSTIK_SP16
    const bool visible = p.panel.visible.load (std::memory_order_relaxed);
    p.engine.watch (visible ? &p.telemetry : nullptr);
    if (p.mainChanged.load (std::memory_order_relaxed)) applyMainChanges (p);
#else
    // More time gone by than the last call's frames: the host slept in between (hdslaveOS counts it; others may tell none).
    const int64_t steady = process->steady_time;
    if (steady > p.steadyNext && p.steadyNext >= 0) p.engine.slept ((uint64_t) (steady - p.steadyNext));
    p.steadyNext = steady >= 0 ? steady + frames : -1;
    // Values the main thread changed (a state, a preset, the page): looked through only when it wrote some.
    if (p.mainChanged.exchange (false, std::memory_order_acquire))
    {
        for (uint32_t i = 0; i < paramCount; ++i)
        {
            const float v = p.values[i].load (std::memory_order_relaxed);
            if (v != p.applied[i] && paramTable[i].kind != Kind::button)
                p.applied[i] = v, p.engine.set (paramTable[i].id, v), p.valuesMoved = true;
        }
        if (p.settleWanted.exchange (false, std::memory_order_acquire))
            p.engine.settle();
    }
#endif
    tellHost (p, process->out_events, process->in_events);
#ifndef MYSTIK_SP16
    // Only the MPC has momentary buttons with releases to retry.
    tellReports (p, process->out_events, 0, true);
#endif

    // Events at the block's first frame, in their order of meaning: settings first (a setting sent with Play is in
    // place for what Play does), then the transport, then notes and the page's presses (what a note does depends
    // on whether the song is playing under it). hdslaveOS sends every MIDI event of a block at its first frame.
    const auto* in = process->in_events;
    const uint32_t count = in != nullptr ? in->size (in) : 0;
    const uint32_t lastFrame = frames > 0 ? frames - 1 : 0;
    auto setting = [] (const clap_event_header* e) {
        if (e->space_id != CLAP_CORE_EVENT_SPACE_ID || e->type == CLAP_EVENT_PARAM_VALUE)
            return true;
        if (e->type != CLAP_EVENT_MIDI)
            return false;
        const auto* data = reinterpret_cast<const clap_event_midi*> (e)->data;
        const uint8_t status = data[0] & 0xf0;
#ifdef MYSTIK_SP16
        // All Sound Off and All Notes Off must stay ordered with note-ons.
        if (status == 0xb0 && ((data[1] & 0x7f) == 120 || (data[1] & 0x7f) == 123) && ! (data[2] & 0x7f)) return false;
#endif
        return status != 0x80 && status != 0x90; // the wheel and CCs set; MIDI notes play
    };
#ifndef MYSTIK_SP16
    uint32_t at0 = 0;
    while (at0 < count && in->get (in, at0)->time == 0)
        ++at0;
    for (uint32_t i = 0; i < at0; ++i)
        if (setting (in->get (in, i)))
            handle (p, in->get (in, i), process->out_events, lastFrame);
#endif
    auto transport = [&p] (const clap_event_transport* t, uint32_t span) {
        if (t == nullptr)
        {
            p.engine.transport (false, 0., 120., span);
            return;
        }
        const bool playing = (t->flags & CLAP_TRANSPORT_IS_PLAYING) != 0;
        const bool placed = (t->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE) != 0;
        // A tempo that is no number, or none, is 120; the rest is held to 1-1000 BPM.
        const bool tempo = (t->flags & CLAP_TRANSPORT_HAS_TEMPO) && std::isfinite (t->tempo) && t->tempo > 0.0;
        const double bpm = tempo ? std::min (std::max (t->tempo, 1.0), 1000.0) : 120.0;
#ifdef MYSTIK_SP16
        // A stopped transport still sets the delay tempo. The sequencer
        // ignores its position, so skip the fixed-point conversion.
        if (! playing)
        {
            p.engine.transport (false, 0., bpm, span);
            return;
        }
#else
        if (bpm != p.tempo.load (std::memory_order_relaxed))
            p.tempo.store (bpm, std::memory_order_relaxed), p.tailMoved = true;
#endif
        const double beats = placed ? (double) t->song_pos_beats / (double) CLAP_BEATTIME_FACTOR : p.engine.ownPosition();
        p.engine.transport (playing, beats, bpm, span);
    };
#ifdef MYSTIK_SP16
    // Keep the common case free of event scans. Otherwise apply settings
    // first at each split, then transport and notes in their original order.
    uint32_t next = 0;
    if (!count)
    {
        transport (process->transport, frames);
        takePresses (p);
        if (frames) p.engine.render (left, right, frames);
    }
    else
    {
        uint32_t done = 0;
        do
        {
            uint32_t until = frames;
            const clap_event_header* deferred = nullptr;
            uint32_t rest = 0;
            while (next < count)
            {
                const auto* e = in->get (in, next);
                if (e->time > done)
                {
                    until = std::min (frames, e->time);
                    break;
                }
                ++next;
                if (setting (e)) handle (p, e, process->out_events, lastFrame);
                else if (!deferred)
                {
                    deferred = e;
                    rest = next;
                }
            }
            if (!done) transport (process->transport, frames);
            // Keep the first non-setting event from the scan. Single
            // notes need no second read from the host.
            while (deferred)
            {
                // setting() already excluded non-core events. CLAP core
                // types 0 through 2 are note-on, note-off and note-choke.
                if (deferred->type <= CLAP_EVENT_NOTE_CHOKE)
                    p.notes.handle (p.engine, *reinterpret_cast<const clap_event_note*> (deferred));
                else if (deferred->type == CLAP_EVENT_TRANSPORT)
                    transport (reinterpret_cast<const clap_event_transport*> (deferred), frames - done);
                else
                    handle (p, deferred, process->out_events, lastFrame);
                deferred = nullptr;
                while (rest < next)
                {
                    const auto* e = in->get (in, rest++);
                    if (!setting (e)) { deferred = e; break; }
                }
            }
            if (!done) takePresses (p);
            if (until > done) p.engine.render (left + done, right ? right + done : nullptr, until - done);
            done = until;
        }
        while (done < frames);
    }
#else
    transport (process->transport, frames);

    for (uint32_t i = 0; i < at0; ++i)
        if (! setting (in->get (in, i)))
        {
            const auto* e = in->get (in, i);
            if (e->type == CLAP_EVENT_TRANSPORT)
                transport (reinterpret_cast<const clap_event_transport*> (e), frames);
            else
                handle (p, e, process->out_events, lastFrame);
        }
    takePresses (p);
    uint32_t next = at0;

    uint32_t done = 0;
    while (done < frames)
    {
        while (next < count)
        {
            const auto* e = in->get (in, next);
            if (e->time > done)
                break;
            if (e->space_id == CLAP_CORE_EVENT_SPACE_ID && e->type == CLAP_EVENT_TRANSPORT)
                transport (reinterpret_cast<const clap_event_transport*> (e), frames - done);
            else
                handle (p, e, process->out_events, lastFrame);
            ++next;
        }
        uint32_t until = frames;
        if (next < count)
            until = std::min<uint32_t> (frames, std::max<uint32_t> (in->get (in, next)->time, done + 1));
        p.engine.render (left + done, right ? right + done : nullptr, until - done);
        done = until;
    }
#endif
    for (; next < count; ++next) // events stamped past the block (a host's mistake): applied at its end
        handle (p, in->get (in, next), process->out_events, lastFrame);

    // Regenerate's new Seed, told to the host like a knob turned (below). The plug-in turned it itself, so it is not
    // the player's automation to record (reportFlags). Refused, the next call sends the Seed it has then.
    publishSeed (p);
    // The kept values and the new Seed, after the block's own events, at its last frame, each at its value now: a value
    // the host sent in this block is answered with itself, never with an older one the host refused.
    tellReports (p, process->out_events, lastFrame, false);
    // The page: a strike, a step moved, or a value the host moved; it paces its own animation after that.
    const uint32_t strikes = p.engine.strikeCount();
#ifdef MYSTIK_SP16
    if (p.notes.pending && frames)
    {
        const int before = p.notes.pending;
        const bool delivered = p.notes.finish (p.engine, process->out_events, lastFrame, count != 0);
        if (delivered || p.notes.pending < before) p.notes.refused = 0;
        if (! delivered && p.notes.refused < sp16::Notes::patience) ++p.notes.refused, askToReport (p);
    }
    const bool running = p.engine.sequencing();
    if (running && p.host->request_process) p.host->request_process (p.host);
    const int place = running ? p.engine.place() : -1;
    // Keep the playhead current on a hidden page, even if Stop is the
    // last callback before sleep. No scope work or redraw while hidden.
    if (! visible)
    {
        p.engine.hiddenPanel (p.telemetry);
        if (place != p.shownPlace) p.telemetry.place.store (place, std::memory_order_relaxed);
    }
    else
    {
        if (strikes != p.shownStrikes) p.panel.tail = 5;
        if (p.nextPaint <= frames)
        {
            p.nextPaint = p.panel.interval;
            // Leave time for the last 1024 scope samples to drain after
            // an abrupt choke, including a held note past the attack tail.
            if (p.engine.light() > 0.0001f)
                p.panel.tail = std::max (p.panel.tail, 3u + 1024u / p.panel.interval);
            if (p.panel.tail) --p.panel.tail, requestPaint (p, sp16::Panel::animationOnly);
        }
        else p.nextPaint -= frames;
    }
#else
    const int place = p.engine.place();
#endif
#ifdef MYSTIK_SP16
    // The Turing register and the cells change with no strike and no step move too (Length 1, Mutate above 0, its
    // step's bit off): their bars repaint then as well.
    const uint64_t bits = p.engine.patternBits();
    if (p.valuesMoved || strikes != p.shownStrikes || place != p.shownPlace || bits != p.shownBits)
#else
    const int lit = p.telemetry.running.load (std::memory_order_relaxed) ? place : -1; // the engine keeps its place through a Stop
    if (p.valuesMoved || lit != p.litPlace) p.litPlace = lit, p.lights.ask (p.host);
    if (p.valuesMoved || strikes != p.shownStrikes || place != p.shownPlace)
#endif
    {
        p.shownStrikes = strikes, p.shownPlace = place;
#ifdef MYSTIK_SP16
        p.shownBits = bits;
        requestPaint (p, p.valuesMoved ? 0 : sp16::Panel::animationOnly);
#else
        requestPaint (p);
#endif
    }
#ifndef MYSTIK_SP16
    if (p.valuesMoved || p.tailMoved) tellTail (p);
    // hdslaveOS puts an instrument to sleep after half a second under -100 dB with the song stopped, whatever its tail:
    // asked to run on, a repeat after a longer gap comes in its time, not frozen in the echo until the next note.
    if (p.engine.repeatToCome (frames) && p.host->request_process != nullptr) p.host->request_process (p.host);
#endif
    p.valuesMoved = false;
    // Never "sleep": the sequencer must hear the next Play, which is no event. The voice and effects skip their own
    // work while silent.
    return CLAP_PROCESS_CONTINUE;
}

#ifdef MYSTIK_SP16
#include "sp16/adapter.h"
#else
// Melodee's screen ---------------------------------------------------------------------------------------------

hdui::Host hostOf (const melodee_screen_frame_t* f)
{
    hdui::Host h;
    h.nowMs = f->time_ms;
    h.accent = 0xff000000u | (f->colour & 0x00ffffffu);
    h.shift = f->shift != 0;
    h.playing = f->playing != 0;
    for (int k = 0; k < 3; ++k)
        h.pot[k] = f->pots[k], h.engaged[k] = f->pots_live[k] != 0;
    return h;
}

// MUTE and ERASE are the page's while a step is in hand.
void offerKeys (Plugin& p)
{
    p.keys.offer (p.host, p.screen.takesStepKeys() ? (uint32_t) (SAMPLE_SCREEN_KEY_MUTE | SAMPLE_SCREEN_KEY_ERASE) : 0u);
}

bool screenDraw (const void* plugin, const melodee_screen_frame_t* f)
{
    if (plugin == nullptr || f == nullptr || f->pixels == nullptr
        || f->area != MELODEE_SCREEN_PAGE
        || f->width != (uint32_t) hdui::width || f->height != (uint32_t) hdui::height
        || f->stride < f->width)
        return false;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
    const hdui::Host h = hostOf (f);
    const bool drew = p.screen.paint (h, f->pixels, (int) f->stride, f->redraw_all != 0);
    offerKeys (p);
    // The next frame, even while the host keeps the instrument asleep.
    if (p.screen.animating())
        requestPaint (p);
    return drew;
}

bool screenInput (const void* plugin, const melodee_screen_input_t* e)
{
    if (plugin == nullptr || e == nullptr || e->kind > SAMPLE_SCREEN_ERASE)
        return false;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
    hdui::Edits edits;
    const bool used = p.screen.input ((hdui::Key) e->kind, e->value, e->shift != 0, edits);
    offerKeys (p);
    bool changed = false, pressed = false;
    for (int i = 0; i < edits.count; ++i)
    {
        const auto& edit = edits.list[i];
        if (edit.press)
            p.pressedAt.store (steadyMs(), std::memory_order_release), pressed = true;
        if (edit.press && edit.id >= auditionId && edit.id < auditionId + (uint32_t) steps)
        {
            p.audition.store ((int) (edit.id - auditionId), std::memory_order_release);
            continue;
        }
        const int index = paramIndex (edit.id);
        if (index < 0)
            continue;
        if (edit.press)
            p.presses.set ((uint32_t) index);
        else
        {
            p.values[index].store (clampParam (paramTable[index], edit.value), std::memory_order_relaxed);
            p.outgoing.set ((uint32_t) index);
            p.mainChanged.store (true, std::memory_order_release);
            textMoved (p, edit.id);
            changed = true;
        }
    }
    // The host's own copy of the values: read again now (a host may not run a sleeping instrument soon enough to hear
    // them from process). The output events still follow, for hosts that record them.
    if (changed)
        lightPads (p);
    if (changed && p.hostParams != nullptr)
    {
        if (p.hostParams->rescan != nullptr)
            p.hostParams->rescan (p.host, CLAP_PARAM_RESCAN_VALUES);
        if (p.hostParams->request_flush != nullptr)
            p.hostParams->request_flush (p.host);
    }
    if ((changed || pressed) && p.host != nullptr && p.host->request_process != nullptr)
        p.host->request_process (p.host);
    if (used)
        requestPaint (p, (changed || pressed) ? MELODEE_SCREEN_RUN : 0);
    return used;
}

void screenControls (const void* plugin, uint32_t ids[3])
{
    if (plugin == nullptr || ids == nullptr)
        return;
    uint32_t chosen[3];
    of (static_cast<const clap_plugin*> (plugin)).screen.knobs (chosen);
    for (int k = 0; k < 3; ++k)
        ids[k] = chosen[k] == hdui::noParam ? MELODEE_SCREEN_NO_CONTROL : chosen[k];
}

const melodee_screen_t screenExtension { screenDraw, screenInput, screenControls };

#endif
const void* pluginExtension (const clap_plugin*, const char* id)
{
    if (id == nullptr) return nullptr;
#ifdef MYSTIK_SP16
    if (std::strcmp (id, SIXTEEN_EXT_SCREEN) == 0) return &v2;
    if (std::strcmp (id, SIXTEEN_EXT_SCREEN_V1) == 0) return &v1;
    if (std::strcmp (id, CLAP_EXT_REMOTE_CONTROLS) == 0 || std::strcmp (id, CLAP_EXT_REMOTE_CONTROLS_COMPAT) == 0)
        return &remotes;
#else
    // The Sample Plugin SDK's ID for the same table, for a host that knows only that one.
    if (std::strcmp (id, MELODEE_SCREEN_CLAP) == 0 || std::strcmp (id, SAMPLE_SCREEN_CLAP) == 0) return &screenExtension;
    if (std::strcmp (id, CLAP_EXT_TAIL) == 0) return &tailExtension;
#endif
    if (std::strcmp (id, CLAP_EXT_PARAMS) == 0) return &paramsExtension;
    if (std::strcmp (id, CLAP_EXT_STATE) == 0) return &stateExtension;
    if (std::strcmp (id, CLAP_EXT_AUDIO_PORTS) == 0) return &audioExtension;
    if (std::strcmp (id, CLAP_EXT_NOTE_PORTS) == 0) return &noteExtension;
    if (std::strcmp (id, CLAP_EXT_PRESET_LOAD) == 0 || std::strcmp (id, CLAP_EXT_PRESET_LOAD_COMPAT) == 0) return &presetExtension;
    return nullptr;
}

// The host's call back to the main thread (asked for by textMoved): the steps' Pitch texts changed with Tune or Scale.
void pluginMainThread (const clap_plugin* plugin)
{
    auto& p = of (plugin);
    if (p.textStale.exchange (false, std::memory_order_acquire) && p.hostParams != nullptr && p.hostParams->rescan != nullptr)
        p.hostParams->rescan (p.host, CLAP_PARAM_RESCAN_TEXT);
#ifndef MYSTIK_SP16
    if (p.lights.take()) lightPads (p);
#endif
}

// Factory -----------------------------------------------------------------------------------------------------

uint32_t factoryCount (const clap_plugin_factory*) { return 1; }
const clap_plugin_descriptor* factoryDescriptor (const clap_plugin_factory*, uint32_t index) { return index == 0 ? &descriptor : nullptr; }

const clap_plugin* factoryCreate (const clap_plugin_factory*, const clap_host* host, const char* id)
{
    if (host == nullptr || id == nullptr || ! clap_version_is_compatible (host->clap_version) || std::strcmp (id, descriptor.id) != 0)
        return nullptr;
    void* memory = ::operator new (sizeof (Plugin), std::align_val_t (64), std::nothrow);
    if (memory == nullptr)
        return nullptr;
    auto* p = new (memory) Plugin();
    p->host = host;
    p->clap = { &descriptor, p, pluginInit, pluginDestroy, pluginActivate, pluginDeactivate, pluginStart, pluginStop,
                pluginReset, pluginProcess, pluginExtension, pluginMainThread };
    return &p->clap;
}

const clap_plugin_factory factory { factoryCount, factoryDescriptor, factoryCreate };

// Preset discovery: one provider, one location inside the plug-in, the presets of presets.h.
const clap_preset_discovery_provider_descriptor presetProviderDescriptor { CLAP_VERSION, "com.hdslave.mystik.presets",
                                                                           "hdslave Mystik presets", "hdslave" };

bool providerInit (const clap_preset_discovery_provider* provider)
{
    const auto* indexer = static_cast<const clap_preset_discovery_indexer*> (provider->provider_data);
    const clap_preset_discovery_location location { CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT, "Factory",
                                                    CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr };
    return indexer->declare_location (indexer, &location);
}

void providerDestroy (const clap_preset_discovery_provider* provider) { delete provider; }

bool providerMetadata (const clap_preset_discovery_provider*, uint32_t kind, const char*, const clap_preset_discovery_metadata_receiver* r)
{
    if (kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN)
        return false;
    const clap_universal_plugin_id plugin { "clap", descriptor.id };
    for (const auto& preset : presetTable)
    {
        if (! r->begin_preset (r, preset.name, preset.key))
            break;
        r->add_plugin_id (r, &plugin);
        r->set_flags (r, CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT);
        r->add_creator (r, "hdslave");
    }
    return true;
}

const void* providerExtension (const clap_preset_discovery_provider*, const char*) { return nullptr; }

uint32_t presetFactoryCount (const clap_preset_discovery_factory*) { return 1; }
const clap_preset_discovery_provider_descriptor* presetFactoryDescriptor (const clap_preset_discovery_factory*, uint32_t index)
{
    return index == 0 ? &presetProviderDescriptor : nullptr;
}
const clap_preset_discovery_provider* presetFactoryCreate (const clap_preset_discovery_factory*, const clap_preset_discovery_indexer* indexer,
                                                           const char* id)
{
    if (indexer == nullptr || id == nullptr || std::strcmp (id, presetProviderDescriptor.id) != 0)
        return nullptr;
    return new (std::nothrow) clap_preset_discovery_provider { &presetProviderDescriptor, const_cast<clap_preset_discovery_indexer*> (indexer),
                                                               providerInit, providerDestroy, providerMetadata, providerExtension };
}

const clap_preset_discovery_factory presetFactory { presetFactoryCount, presetFactoryDescriptor, presetFactoryCreate };

bool entryInit (const char*) { return true; }
void entryDeinit() {}
const void* entryFactory (const char* id)
{
    if (id == nullptr) return nullptr;
    if (std::strcmp (id, CLAP_PLUGIN_FACTORY_ID) == 0) return &factory;
    if (std::strcmp (id, CLAP_PRESET_DISCOVERY_FACTORY_ID) == 0 || std::strcmp (id, CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT) == 0)
        return &presetFactory;
    return nullptr;
}
} // namespace
} // namespace mystik

extern "C" CLAP_EXPORT const clap_plugin_entry clap_entry { CLAP_VERSION, mystik::entryInit, mystik::entryDeinit, mystik::entryFactory };
