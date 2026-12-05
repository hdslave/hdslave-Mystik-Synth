// Mystik: a west-coast hand drum as a CLAP plug-in, made for the Akai MPC Sample.
// This file is the CLAP side: the factory, ports, parameters, state, presets, notes and MIDI, Melodee's screen page and
// the process call, which cuts the block at each event so every change lands on its frame. The sound and the sequencer
// are in engine.h, voice.h and fx.h; the page in screen.h.
#include "engine.h"
#include "melodee_screen.h"
#include "params.h"
#include "presets.h"
#include "screen.h"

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
    std::atomic<float> values[paramCount];
    std::atomic<bool> mainChanged { false };
    std::atomic<bool> settleWanted { false }; // a whole state or preset landed: settle on it, don't ease
    float applied[paramCount] {};
    Telemetry telemetry;
    Engine engine { &telemetry };
    bool active = false;
    // The steps' Pitch texts read as notes of Scale from Tune: when either moves, the host is asked (from the main
    // thread) to read the texts again.
    std::atomic<bool> textStale { false };
    const clap_host_params* hostParams = nullptr;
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
    std::atomic<uint64_t> pressedAt { 0 };
    bool valuesMoved = false;
    float bend = 0.0f, mod = 0.0f; // MIDI pitch bend (semitones) and mod wheel
    uint32_t shownStrikes = 0;
    int shownPlace = -2;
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
    if (p.hostScreen != nullptr && p.hostScreen->redraw != nullptr)
        p.hostScreen->redraw (p.host, flags);
}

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
// Never asked from an inactive flush with no output queue (keepReport).
void askToReport (const Plugin& p)
{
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
// full.
void tellHost (Plugin& p, const clap_output_events* out, uint32_t time)
{
    if (out == nullptr || ! p.outgoing.any())
        return;
    bool refused = false;
    for (int w = 0; w < RowBits::words; ++w)
    {
        uint64_t rows = p.outgoing.word[w].exchange (0, std::memory_order_acquire);
        while (rows != 0)
        {
            const uint32_t row = (uint32_t) (w * 64 + __builtin_ctzll (rows));
            rows &= rows - 1;
            if (! pushValue (out, time, paramTable[row].id, p.values[row].load (std::memory_order_relaxed)))
                p.outgoing.set (row), refused = true;
        }
    }
    if (refused)
        askToReport (p);
}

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
void reportRelease (Plugin& p, const clap_output_events* out, uint32_t time, uint32_t row)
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
}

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
    if (index < 0)
        return false;
    *value = of (plugin).values[index].load (std::memory_order_relaxed);
    return true;
}

bool paramsToText (const clap_plugin* plugin, clap_id id, double value, char* text, uint32_t size)
{
    const int index = paramIndex (id);
    if (index < 0 || size == 0)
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
    switch (status)
    {
        case 0x90:
            if (b > 0) { p.engine.noteOn (a, (float) b / 127.0f); break; }
            [[fallthrough]];
        case 0x80: p.engine.noteOff (a); break;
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
                if (value >= 0.5f)
                {
                    p.engine.press (info.id);
                    reportRelease (p, out, std::min (e->time, lastFrame), (uint32_t) index);
                }
                p.values[index].store (0.0f, std::memory_order_relaxed);
                p.applied[index] = 0.0f;
                break;
            }
            const bool moved = p.applied[index] != value;
            p.values[index].store (value, std::memory_order_relaxed);
            p.applied[index] = value;
            p.engine.set (info.id, value);
            if (moved)
                textMoved (p, info.id), p.valuesMoved = true;
            break;
        }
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
        case CLAP_EVENT_MIDI: midi (p, reinterpret_cast<const clap_event_midi*> (e)->data); break;
        default: break;
    }
}

void paramsFlush (const clap_plugin* plugin, const clap_input_events* in, const clap_output_events* out)
{
    auto& p = of (plugin);
    const uint32_t count = in != nullptr ? in->size (in) : 0;
    bool changed = false;
    tellReports (p, out, 0, true); // kept releases first, before this flush's own presses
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
            if (clampParam (paramTable[index], (float) v->value) >= 0.5f)
                reportRelease (p, out, 0, (uint32_t) index);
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
    tellHost (p, out, 0);
    tellReports (p, out, 0, false);
    if (changed)
        requestPaint (p);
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
// survives the load; a new Seed, Rule or Seq Mode among the values reseeds it through Engine::set as usual.
void setAll (Plugin& p, const float* values)
{
    p.outgoing.clear();
    p.presses.clear();
    p.audition.store (-1, std::memory_order_relaxed);
    for (uint32_t i = 0; i < paramCount; ++i)
        p.values[i].store (values[i], std::memory_order_relaxed);
    p.settleWanted.store (true, std::memory_order_release);
    p.mainChanged.store (true, std::memory_order_release);
    if (! p.active)
        for (uint32_t i = 0; i < paramCount; ++i)
            p.applied[i] = values[i], p.engine.set (paramTable[i].id, values[i]);
    p.textStale.store (true, std::memory_order_release);
    if (p.host != nullptr && p.host->request_callback != nullptr)
        p.host->request_callback (p.host);
    requestPaint (p);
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
        if (index >= 0 && paramTable[index].kind != Kind::button)
            loaded[index] = clampParam (paramTable[index], pair.value);
    }
    // A state from before Human (0.1 had none) sounded with no variation from hit to hit: it loads at 0, as the
    // 0.1 presets keep it, not at the later default.
    if (! sawHuman)
        loaded[paramIndex (ParamId::human)] = 0.0f;
    setAll (p, loaded);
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

bool pluginInit (const clap_plugin* plugin)
{
    auto& p = of (plugin);
    for (uint32_t i = 0; i < paramCount; ++i)
    {
        p.values[i].store (paramTable[i].def, std::memory_order_relaxed);
        p.applied[i] = paramTable[i].def;
        p.engine.set (paramTable[i].id, paramTable[i].def);
    }
    (void) padsJson();
    p.hostParams = static_cast<const clap_host_params*> (p.host->get_extension (p.host, CLAP_EXT_PARAMS));
    p.hostScreen = static_cast<const melodee_screen_host_t*> (p.host->get_extension (p.host, MELODEE_SCREEN_CLAP_HOST));
    if (p.hostScreen == nullptr) // no page will ever read the engine's report of itself: don't keep it
        p.engine.watch (nullptr);
    return true;
}

void pluginDestroy (const clap_plugin* plugin)
{
    auto* p = &of (plugin);
    p->~Plugin();
    ::operator delete (p, std::align_val_t (64));
}

bool pluginActivate (const clap_plugin* plugin, double rate, uint32_t, uint32_t maxFrames)
{
    auto& p = of (plugin);
    if (! (rate >= 8000.0 && rate <= 384000.0))
        return false;
    p.engine.prepare (rate, maxFrames);
    p.active = true;
    return true;
}

void pluginDeactivate (const clap_plugin* plugin) { of (plugin).active = false; }
bool pluginStart (const clap_plugin*) { return true; }
void pluginStop (const clap_plugin*) {}
void pluginReset (const clap_plugin* plugin) { of (plugin).engine.reset(); }

// Denormals: flushed to zero for the block (the gate and the membrane decay into them).
struct FlushDenormals
{
#if defined(__aarch64__)
    uint64_t saved;
    FlushDenormals() { asm volatile ("mrs %0, fpcr" : "=r"(saved)); asm volatile ("msr fpcr, %0" ::"r"(saved | (1ull << 24))); }
    ~FlushDenormals() { asm volatile ("msr fpcr, %0" ::"r"(saved)); }
#elif defined(__SSE__)
    unsigned saved;
    FlushDenormals() { saved = __builtin_ia32_stmxcsr(); __builtin_ia32_ldmxcsr (saved | 0x8040); }
    ~FlushDenormals() { __builtin_ia32_ldmxcsr (saved); }
#endif
};

// The page's buttons and the step it plays, at the block's first frame, if they are fresh.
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

clap_process_status pluginProcess (const clap_plugin* plugin, const clap_process* process)
{
    auto& p = of (plugin);
    FlushDenormals flush;
    const uint32_t frames = process->frames_count;
    if (process->audio_outputs_count < 1 || process->audio_outputs[0].channel_count < 1)
        return CLAP_PROCESS_ERROR;
    float* left = process->audio_outputs[0].data32[0];
    float* right = process->audio_outputs[0].channel_count > 1 ? process->audio_outputs[0].data32[1] : nullptr;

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
    tellHost (p, process->out_events, 0);
    tellReports (p, process->out_events, 0, true); // kept releases first, before this block's own presses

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
        const uint8_t status = reinterpret_cast<const clap_event_midi*> (e)->data[0] & 0xf0;
        return status != 0x80 && status != 0x90; // the wheel and CCs set; MIDI notes play
    };
    uint32_t at0 = 0;
    while (at0 < count && in->get (in, at0)->time == 0)
        ++at0;
    for (uint32_t i = 0; i < at0; ++i)
        if (setting (in->get (in, i)))
            handle (p, in->get (in, i), process->out_events, lastFrame);

    if (const auto* t = process->transport)
    {
        const bool playing = (t->flags & CLAP_TRANSPORT_IS_PLAYING) != 0;
        const bool placed = (t->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE) != 0;
        // A tempo that is no number, or none, is 120; the rest is held to 1-1000 BPM.
        const bool tempo = (t->flags & CLAP_TRANSPORT_HAS_TEMPO) && std::isfinite (t->tempo) && t->tempo > 0.0;
        const double bpm = tempo ? std::min (std::max (t->tempo, 1.0), 1000.0) : 120.0;
        const double beats = placed ? (double) t->song_pos_beats / (double) CLAP_BEATTIME_FACTOR : p.engine.ownPosition();
        p.engine.transport (playing, beats, bpm, frames);
    }
    else
        p.engine.transport (false, 0.0, 120.0, frames);

    for (uint32_t i = 0; i < at0; ++i)
        if (! setting (in->get (in, i)))
            handle (p, in->get (in, i), process->out_events, lastFrame);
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
            handle (p, e, process->out_events, lastFrame);
            ++next;
        }
        uint32_t until = frames;
        if (next < count)
            until = std::min<uint32_t> (frames, std::max<uint32_t> (in->get (in, next)->time, done + 1));
        p.engine.render (left + done, right ? right + done : nullptr, until - done);
        done = until;
    }
    for (; next < count; ++next) // events stamped past the block (a host's mistake): applied at its end
        handle (p, in->get (in, next), process->out_events, lastFrame);

    // Regenerate's new Seed, told to the host like a knob turned (below). The plug-in turned it itself, so it is not
    // the player's automation to record (reportFlags). Refused, the next call sends the Seed it has then.
    float seedValue = 0.0f;
    if (p.engine.takeSeed (seedValue))
    {
        const int index = paramIndex (ParamId::seed);
        p.values[index].store (seedValue, std::memory_order_relaxed);
        p.applied[index] = seedValue;
        p.reports.set ((uint32_t) index);
        p.valuesMoved = true;
    }
    // The kept values and the new Seed, after the block's own events, at its last frame, each at its value now: a value
    // the host sent in this block is answered with itself, never with an older one the host refused.
    tellReports (p, process->out_events, lastFrame, false);
    // The page: a strike, a step moved, or a value the host moved; it paces its own animation after that.
    const uint32_t strikes = p.engine.strikeCount();
    const int place = p.engine.place();
    if (p.valuesMoved || strikes != p.shownStrikes || place != p.shownPlace)
    {
        p.shownStrikes = strikes, p.shownPlace = place;
        requestPaint (p);
    }
    p.valuesMoved = false;
    // Never "sleep": the sequencer must hear the next Play, which is no event. The voice and effects skip their own
    // work while silent.
    return CLAP_PROCESS_CONTINUE;
}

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
    // The next frame, even while the host keeps the instrument asleep.
    if (p.screen.animating())
        requestPaint (p);
    return drew;
}

bool screenInput (const void* plugin, const melodee_screen_input_t* e)
{
    if (plugin == nullptr || e == nullptr || e->kind > MELODEE_SCREEN_STEP)
        return false;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
    hdui::Edits edits;
    const bool used = p.screen.input ((hdui::Key) e->kind, e->value, e->shift != 0, edits);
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

const void* pluginExtension (const clap_plugin*, const char* id)
{
    if (std::strcmp (id, MELODEE_SCREEN_CLAP) == 0) return &screenExtension;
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
    if (std::strcmp (id, CLAP_PLUGIN_FACTORY_ID) == 0) return &factory;
    if (std::strcmp (id, CLAP_PRESET_DISCOVERY_FACTORY_ID) == 0 || std::strcmp (id, CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT) == 0)
        return &presetFactory;
    return nullptr;
}
} // namespace
} // namespace mystik

extern "C" CLAP_EXPORT const clap_plugin_entry clap_entry { CLAP_VERSION, mystik::entryInit, mystik::entryDeinit, mystik::entryFactory };
