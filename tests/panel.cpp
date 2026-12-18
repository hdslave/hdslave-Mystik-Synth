// Drive the shipped CLAP through its public extensions, including a full host
// output queue, lost surfaces, reduced canvases and interrupted gestures.
#include "png.h"
#include "wav.h"
#include "params.h"
#include <clap/clap.h>
#include <sixteen/screen.h>
#include <sixteen/screen-v1.h>
#include <dlfcn.h>
#include <array>
#include <string>

namespace
{
namespace P = mystik::ParamId;
using Id = clap_id;
int checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { std::fprintf (stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); std::exit (1); } } while (0)
unsigned page = 0, redraws = 0, wakes = 0, edits = 0, flushes = 0;
const void* extension (const clap_host*, const char* name)
{
    static const sixteen_host_screen_t screen { sizeof (screen), 2, [] (const void*) { ++redraws; } };
    static const clap_host_remote_controls remote { nullptr, [] (const clap_host*, Id id) { page = id; } };
    static const clap_host_state state { [] (const clap_host*) { ++edits; } };
    static const clap_host_params params { [] (const clap_host*, uint32_t) {}, nullptr, [] (const clap_host*) { ++flushes; } };
    if (! std::strcmp (name, SIXTEEN_EXT_SCREEN_HOST)) return &screen;
    if (! std::strcmp (name, CLAP_EXT_REMOTE_CONTROLS)) return &remote;
    if (! std::strcmp (name, CLAP_EXT_STATE)) return &state;
    if (! std::strcmp (name, CLAP_EXT_PARAMS)) return &params;
    return nullptr;
}
clap_host host { CLAP_VERSION, nullptr, "Panel", "", "", "1", extension, nullptr, [] (const clap_host*) { ++wakes; }, [] (const clap_host*) {} };
struct Output
{
    bool held[P::count] {};
    int values[P::count] {};
    int limit = -1;
    clap_output_events out { this, [] (const clap_output_events* o, const clap_event_header* e) {
        auto& a = *static_cast<Output*> (o->ctx);
        if (! a.limit) return false;
        if (a.limit > 0) --a.limit;
        if (e->type == CLAP_EVENT_NOTE_END)
        {
            CHECK (e->space_id == CLAP_CORE_EVENT_SPACE_ID && e->size == sizeof (clap_event_note));
            const auto& n = *reinterpret_cast<const clap_event_note*> (e);
            CHECK (n.port_index == 0 && n.channel >= 0 && n.channel < 16 && n.key >= 0 && n.key < 128);
        }
        else if (e->type == CLAP_EVENT_PARAM_VALUE)
        {
            const auto& v = *reinterpret_cast<const clap_event_param_value*> (e);
            CHECK (v.param_id < P::count && (a.held[v.param_id] || v.param_id == P::seed));
            ++a.values[v.param_id];
        }
        else
        {
            CHECK (e->type == CLAP_EVENT_PARAM_GESTURE_BEGIN || e->type == CLAP_EVENT_PARAM_GESTURE_END);
            const Id id = reinterpret_cast<const clap_event_param_gesture*> (e)->param_id;
            CHECK (id < P::count && a.held[id] == (e->type == CLAP_EVENT_PARAM_GESTURE_END));
            a.held[id] = ! a.held[id];
        }
        return true;
    } };
    bool closed() const { for (bool h : held) if (h) return false; return true; }
};

// Repeated anonymous pad presses are all released by the same wildcard
// off. They must not use up the note table and block the next pad.
std::array<float, 64> playPads (const clap_plugin_factory* factory, unsigned repeats)
{
    const auto* p = factory->create_plugin (factory, &host, "com.hdslave.mystik");
    CHECK (p && p->init (p) && p->activate (p, 44100, 1, 64) && p->start_processing (p));
    struct Pads
    {
        unsigned count;
        clap_event_note first {}, second {};
        clap_input_events in { this,
            [] (const clap_input_events* in) { return static_cast<Pads*> (in->ctx)->count + 1; },
            [] (const clap_input_events* in, uint32_t i) -> const clap_event_header* {
                auto& a = *static_cast<Pads*> (in->ctx);
                return i < a.count ? &a.first.header : &a.second.header;
            } };
    } pads { repeats };
    pads.first.header = { sizeof (pads.first), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_ON, 0 };
    pads.first.key = 36;
    pads.first.note_id = -1;
    pads.first.velocity = .25;
    pads.second = pads.first;
    pads.second.key = 37;
    pads.second.velocity = 1;
    std::array<float, 64> l {}, r {};
    float* channels[] = { l.data(), r.data() };
    clap_audio_buffer audio { channels, nullptr, 2, 0, 0 };
    clap_event_transport t {};
    Output out;
    clap_process proc { 0, 64, &t, nullptr, &audio, 0, 1, &pads.in, &out.out };
    CHECK (p->process (p, &proc) == CLAP_PROCESS_CONTINUE);
    p->stop_processing (p);
    p->deactivate (p);
    p->destroy (p);
    return l;
}

// A sleeping instrument can be edited and saved before another process call.
void flushSeed (const clap_plugin_factory* factory)
{
    const auto* p = factory->create_plugin (factory, &host, "com.hdslave.mystik");
    CHECK (p && p->init (p) && p->activate (p, 44100, 1, 64));
    const auto* params = static_cast<const clap_plugin_params*> (p->get_extension (p, CLAP_EXT_PARAMS));
    const auto* presets = static_cast<const clap_plugin_preset_load*> (p->get_extension (p, CLAP_EXT_PRESET_LOAD));
    clap_event_param_value button {};
    button.header = { sizeof button, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
    button.param_id = P::regenerate;
    button.key = button.note_id = button.channel = button.port_index = -1;
    button.value = 1;
    clap_input_events in { &button,
        [] (const clap_input_events*) { return 1u; },
        [] (const clap_input_events* list, uint32_t) -> const clap_event_header* {
            return &static_cast<clap_event_param_value*> (list->ctx)->header;
        } };
    auto seed = [&] { double v; CHECK (params->get_value (p, P::seed, &v)); return v; };
    Output out;
    const double first = seed();
    params->flush (p, &in, &out.out);
    CHECK (seed() != first && out.values[P::seed] == 1);
    const double next = seed();
    params->flush (p, &in, &out.out);
    CHECK (seed() == next && out.values[P::seed] == 1);
    CHECK (presets->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "mystik"));
    const double restored = seed();
    out.limit = 0;
    params->flush (p, &in, &out.out);
    CHECK (seed() != restored && out.values[P::seed] == 1);
    out.limit = -1;
    params->flush (p, &in, &out.out);
    CHECK (out.values[P::seed] == 2);
    p->deactivate (p);
    p->destroy (p);
}

// Targeted chokes silence a key's delayed hits as well as its attack.
// Ordinary key releases still let the rest of a flam or roll play.
bool delayedHits (const clap_plugin_factory* factory, int mode, int stroke, bool choke)
{
    const auto* p = factory->create_plugin (factory, &host, "com.hdslave.mystik");
    CHECK (p && p->init (p) && p->activate (p, 44100, 1, 64));
    const auto* params = static_cast<const clap_plugin_params*> (p->get_extension (p, CLAP_EXT_PARAMS));
    Output out;
    clap_input_events in { nullptr,
        [] (const clap_input_events*) { return 1u; },
        [] (const clap_input_events* list, uint32_t) { return static_cast<const clap_event_header*> (list->ctx); } };
    auto set = [&] (Id id, double value) {
        clap_event_param_value v {};
        v.header = { sizeof v, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        v.param_id = id;
        v.note_id = v.channel = v.key = v.port_index = -1;
        v.value = value;
        in.ctx = &v.header;
        params->flush (p, &in, &out.out);
    };
    set (P::seqOn, mode == 0);
    set (P::notes, mode);
    set (P::stroke1, stroke);
    set (P::echo, 0);
    set (P::space, 0);
    CHECK (p->start_processing (p));
    clap_event_note n {};
    n.header = { sizeof n, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_ON, 0 };
    n.key = mode == 1 ? 36 + stroke : 36;
    n.note_id = 19;
    n.velocity = 1;
    in.ctx = &n.header;
    float l[64], r[64];
    float* channels[] = { l, r };
    clap_audio_buffer audio { channels, nullptr, 2, 0, 0 };
    clap_event_transport t {};
    bool heard = false;
    for (int i = 0; i < 88; ++i)
    {
        clap_process proc { 64 * i, 64, &t, nullptr, &audio, 0, 1, i < 2 ? &in : nullptr, &out.out };
        CHECK (p->process (p, &proc) == CLAP_PROCESS_CONTINUE);
        n.header.type = choke ? CLAP_EVENT_NOTE_CHOKE : CLAP_EVENT_NOTE_OFF;
        if (i >= 12)
            for (float v : l) heard |= std::fabs (v) > 1e-6f;
    }
    p->stop_processing (p);
    p->deactivate (p);
    p->destroy (p);
    return heard;
}

// A note and Sequencer Off fall together at frame seven, note listed
// first. Cutting the block just before them must not change the note.
std::array<float, 64> simultaneous (const clap_plugin_factory* factory, bool split)
{
    const auto* p = factory->create_plugin (factory, &host, "com.hdslave.mystik");
    CHECK (p && p->init (p) && p->activate (p, 44100, 1, 64) && p->start_processing (p));
    clap_event_note n {};
    n.header = { sizeof n, split ? 0u : 7u, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_ON, 0 };
    n.key = 36;
    n.velocity = 1;
    clap_event_param_value v {};
    v.header = { sizeof v, n.header.time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
    v.param_id = P::seqOn;
    v.note_id = v.channel = v.key = v.port_index = -1;
    const clap_event_header* both[] = { &n.header, &v.header };
    clap_input_events in { both,
        [] (const clap_input_events*) { return 2u; },
        [] (const clap_input_events* input, uint32_t i) { return static_cast<const clap_event_header**> (input->ctx)[i]; } };
    std::array<float, 64> l {}, r {};
    auto block = [&] (int at, unsigned size, const clap_input_events* input) {
        float* channels[] = { l.data() + at, r.data() + at };
        clap_audio_buffer audio { channels, nullptr, 2, 0, 0 };
        clap_event_transport t {};
        Output out;
        clap_process proc { at, size, &t, nullptr, &audio, 0, 1, input, &out.out };
        CHECK (p->process (p, &proc) == CLAP_PROCESS_CONTINUE);
    };
    if (split) block (0, 7, nullptr);
    block (split ? 7 : 0, split ? 57 : 64, &in);
    p->stop_processing (p);
    p->deactivate (p);
    p->destroy (p);
    return l;
}

}

int main (int argc, char** argv)
{
    CHECK (argc == 3);
    const std::string path = std::string (argv[2]) + "/";
    void* lib = dlopen (argv[1], RTLD_NOW | RTLD_LOCAL);
    if (! lib) std::fprintf (stderr, "%s\n", dlerror());
    CHECK (lib);
    auto* entry = static_cast<const clap_plugin_entry*> (dlsym (lib, "clap_entry"));
    CHECK (entry && entry->init (argv[1]));
    const auto* factory = static_cast<const clap_plugin_factory*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    const auto* p = factory->create_plugin (factory, &host, "com.hdslave.mystik");
    CHECK (p && p->init (p));
    const auto* params = static_cast<const clap_plugin_params*> (p->get_extension (p, CLAP_EXT_PARAMS));
    const auto* remote = static_cast<const clap_plugin_remote_controls*> (p->get_extension (p, CLAP_EXT_REMOTE_CONTROLS));
    const auto* screen = static_cast<const sixteen_plugin_screen_t*> (p->get_extension (p, SIXTEEN_EXT_SCREEN));
    const auto* legacy = static_cast<const sixteen_plugin_screen_v1_t*> (p->get_extension (p, SIXTEEN_EXT_SCREEN_V1));
    const auto* presets = static_cast<const clap_plugin_preset_load*> (p->get_extension (p, CLAP_EXT_PRESET_LOAD));
    const auto* state = static_cast<const clap_plugin_state*> (p->get_extension (p, CLAP_EXT_STATE));
    CHECK (params && screen && legacy && remote && presets && state);
    CHECK (params->count (p) == P::count && remote->count (p) == 28);
    bool mapped[P::count] {};
    clap_remote_controls_page bank {};
    for (unsigned i = 0; i < remote->count (p); ++i)
    {
        CHECK (remote->get (p, i, &bank) && bank.page_id == 100 + i);
        CHECK (bank.param_ids[6] == CLAP_INVALID_ID && bank.param_ids[7] == CLAP_INVALID_ID);
        for (int k = 0; k < 6; ++k)
        {
            CHECK (bank.param_ids[k] < P::count);
            mapped[bank.param_ids[k]] = true;
        }
    }
    for (Id i = 0; i < P::count; ++i) CHECK (mapped[i] || i == P::regenerate);
    CHECK (! remote->get (p, 28, &bank));
    CHECK (p->activate (p, 44100, 1, 64) && p->start_processing (p));
    screen->on_open (p, 780, 285);
    CHECK (page == 100 && redraws);
    Output events;
    constexpr int stride = 791;
    std::vector<uint32_t> frame (stride * 285, 0xdddddddd);
    sixteen_screen_surface_t surface { sizeof (surface), 2, frame.data(), 780, 285, stride, 0, 0 };
    sixteen_screen_rect_t dirty {};
    auto paint = [&] (bool full) { return screen->render (p, &surface, full, &dirty, 1); };
    auto shot = [&] (const char* name) {
        CHECK (paint (true) == 1 && dirty.x == 0 && dirty.y == 0 && dirty.width == 780 && dirty.height == 285);
        CHECK (paint (false) == 0);
        CHECK (writePng ((path + name + ".png").c_str(), frame.data(), 780, 285, stride));
        for (int j = 0; j < 285; ++j)
            CHECK (frame[j * stride + 780] == 0xdddddddd);
    };
    auto tap = [&] (int x, int y) { CHECK (screen->touch (p, 0, x, y)); CHECK (screen->touch (p, 2, x, y)); };
    auto value = [&] (Id id) { double v; CHECK (params->get_value (p, id, &v)); return v; };
    auto tab = [&] (int i) { tap (181 + i * 76, 20); };
    std::vector<float> left, right;
    uint64_t at = 0;
    auto render = [&] (int n, bool playing, const clap_input_events* input = nullptr) {
        float l[64] {}, r[64] {};
        float* channels[] = { l, r };
        clap_audio_buffer b { channels, nullptr, 2, 0, 0 };
        clap_event_transport t {};
        t.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE |
                  (playing ? CLAP_TRANSPORT_IS_PLAYING : 0);
        t.tempo = 120;
        while (n)
        {
            const int block = std::min (64, n);
            t.song_pos_beats = std::llround (double (at) * 2 / 44100 * CLAP_BEATTIME_FACTOR);
            clap_process proc { (int64_t) at, uint32_t (block), &t, nullptr, &b, 0, 1, input, &events.out };
            CHECK (p->process (p, &proc) == CLAP_PROCESS_CONTINUE);
            left.insert (left.end(), l, l + block);
            right.insert (right.end(), r, r + block);
            at += block;
            n -= block;
        }
    };
    CHECK (screen->render (p, &surface, true, nullptr, 0) == 0 && frame[0] == 0xdddddddd);
    shot ("idle");
    CHECK (screen->touch (p, 0, 29, 250) && wakes > 0);
    render (4096, false);
    CHECK (*std::max_element (left.begin(), left.end()) > .001f);
    CHECK (screen->touch (p, 2, 29, 250));
    p->reset (p);
    at = 0;
    left.clear();
    right.clear();
    render (23100, true);
    constexpr const char* names[] = { "play", "steps", "skin", "osc", "gate", "fx", "mode" };
    for (int i = 0; i < 7; ++i)
    {
        tab (i);
        shot (names[i]);
    }
    render (44100 * 6 - 23100, true);
    CHECK (writeWav ((path + "Mystik.wav").c_str(), left, right, 44100));
    tap (203, 110);
    shot ("generate");
    tap (175, 68);
    CHECK (value (P::seqMode) == 1);
    const double seed = value (P::seed);
    tap (699, 241);
    render (64, false);
    CHECK (value (P::seed) != seed && events.values[P::seed] == 1);
    tab (0);
    tap (720, 20);
    CHECK (value (P::seqOn) == 0);
    CHECK (screen->touch (p, 0, 236, 160));
    CHECK (screen->touch (p, 1, 500, 94));
    CHECK (screen->touch (p, 2, 500, 94));
    CHECK (value (P::timbre) > .8 && value (P::decay) > .8);
    CHECK (edits && flushes);
    events.limit = 4;
    render (64, false);
    CHECK (! events.closed());
    events.limit = -1;
    render (64, false);
    CHECK (events.closed() && events.values[P::timbre] == 2 && events.values[P::decay] == 2);
    // The host moves X after accepting only a gesture begin. Its new
    // value wins, while the pending Y and both gesture ends still arrive.
    for (bool viaFlush : { true, false })
    {
        const int x = events.values[P::timbre], y = events.values[P::decay];
        tap (viaFlush ? 345 : 395, viaFlush ? 113 : 134);
        events.limit = 1;
        render (64, false);
        CHECK (! events.closed());
        clap_event_param_value v {};
        v.header = { sizeof v, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        v.param_id = P::timbre;
        v.note_id = v.channel = v.key = v.port_index = -1;
        v.value = .125;
        clap_input_events input { &v.header,
            [] (const clap_input_events*) { return 1u; },
            [] (const clap_input_events* in, uint32_t) { return static_cast<const clap_event_header*> (in->ctx); } };
        if (viaFlush) params->flush (p, &input, &events.out);
        else render (64, false, &input);
        events.limit = -1;
        render (64, false);
        CHECK (events.closed() && value (P::timbre) == .125);
        CHECK (events.values[P::timbre] == x && events.values[P::decay] == y + 1);
    }
    tab (1);
    tap (94 + 15 * 44, 60);
    CHECK (page == 127);
    CHECK (screen->selector_turn (p, 1) && page == 112);
    CHECK (screen->selector_push (p));
    tap (94, 151);
    CHECK (value (P::trig1) == 3);
    tap (94, 199);
    CHECK (value (P::stroke1) == 3);
    CHECK (screen->touch (p, 0, 94, 115) && screen->touch (p, 1, 627, 75));
    CHECK (value (P::pitch1) > 0 && value (P::pitch1 + 12) == 2);
    screen->on_close (p);
    render (64, false);
    CHECK (events.closed());
    screen->on_open (p, 390, 143);
    surface.width = 390;
    surface.height = 143;
    CHECK (paint (true) && dirty.width == 390 && dirty.height == 143);
    tap (165, 10);
    CHECK (page == 101);
    tap (344, 120);
    CHECK (page == 102);
    CHECK (screen->selector_turn (p, 1));
    CHECK (screen->touch (p, 0, 37, 55));
    CHECK (presets->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "mystik"));
    CHECK (! screen->touch (p, 1, 112, 110));
    render (64, false);
    CHECK (events.closed() && events.values[P::ring] == 0);
    screen->on_close (p);
    legacy->on_open (p);
    uint32_t ids[6] {};
    char title[24] {};
    CHECK (legacy->knobs (p, ids, title) && ids[0] == P::body);
    CHECK (legacy->touch (p, 0, 410, 20) && legacy->touch (p, 2, 410, 20));
    CHECK (legacy->knobs (p, ids, title) && ids[0] == P::fmIndex);
    sixteen_screen_surface_v1_t v { frame.data(), 780, 285, stride, 0 };
    CHECK (legacy->render (p, &v, true) && ! legacy->render (p, &v, false));
    legacy->on_close (p);
    screen->on_open (p, 780, 285);
    surface.width = 780;
    surface.height = 285;
    tab (1);
    at = 0;
    render (64, true);
    CHECK (paint (true));
    const auto playing = frame;
    screen->on_close (p);
    render (64, false);
    screen->on_open (p, 780, 285);
    CHECK (paint (true));
    const auto stopped = frame;
    render (64, false);
    CHECK (paint (true) && frame == stopped && stopped != playing);
    screen->on_close (p);
    screen->on_open (p, 780, 285);
    tab (0);
    const auto timbre = value (P::timbre), decay = value (P::decay);
    tap (390, 64);
    tap (300, 195);
    CHECK (value (P::timbre) == timbre && value (P::decay) == decay);
    tab (2);
    CHECK (paint (true));
    auto checkPartial = [&] {
        const auto before = frame;
        const auto changed = paint (false);
        bool inside = true;
        for (int y = 0; y < 285; ++y)
            for (int x = 0; x < stride; ++x)
                if (before[y * stride + x] != frame[y * stride + x])
                    inside &= x < 780 && x >= dirty.x && x < dirty.x + dirty.width &&
                              y >= dirty.y && y < dirty.y + dirty.height;
        const auto partial = frame;
        CHECK (inside && (before != partial) == bool (changed));
        CHECK (paint (true) && frame == partial);
        return bool (changed);
    };
    CHECK (screen->touch (p, 0, 674, 72));
    CHECK (screen->touch (p, 1, 746, 143));
    const auto horizontal = value (P::source);
    CHECK (screen->touch (p, 1, 746, 144));
    CHECK (value (P::source) == horizontal && horizontal > .9);
    CHECK (screen->touch (p, 2, 746, 144));
    CHECK (checkPartial ());
    // Retained frames must match forced ones throughout a hit, a step
    // change and Stop. Static pages do not animate with the voice.
    render (64, false);
    for (int i = 0; i < 7; ++i)
    {
        tab (i);
        CHECK (paint (true));
        bool animated = false;
        for (int j = 0; j < 5; ++j)
        {
            render (1984, j < 4);
            animated |= checkPartial ();
        }
        if (i == 0 || i == 1) CHECK (animated);
        if (i == 2 || i == 5) CHECK (!animated);
    }
    // An invalid size while a drag is open ends the gesture at once.
    tab (0);
    CHECK (screen->touch (p, 0, 236, 160) && screen->touch (p, 1, 300, 120));
    render (64, false);
    CHECK (! events.closed());
    const unsigned flushesBefore = flushes;
    screen->on_open (p, 0, 285);
    CHECK (flushes > flushesBefore);
    render (64, false);
    CHECK (events.closed());
    screen->on_close (p);
    for (int w : {0, 780})
    {
        screen->on_open (p, w, w ? 0 : 285);
        CHECK (!screen->touch (p, 1, 10, 10) && !screen->touch (p, 2, 10, 10));
        CHECK (!screen->selector_push (p) && !paint (true));
        screen->on_close (p);
    }
    // Defensive screen checks: preferred_size null guards, Idle touch dirty flag, valid re-entry ends drag,
    // reset clears shownBits, and inactive preset/state load requests flush for cancelled drag.
    {
        uint16_t pw = 0, ph = 0;
        CHECK (! screen->preferred_size (p, nullptr, &ph));
        CHECK (! screen->preferred_size (p, &pw, nullptr));
        CHECK (screen->preferred_size (p, &pw, &ph) && pw == 780 && ph == 285);
        screen->on_open (p, 780, 285);
        CHECK (paint (true));
        CHECK (paint (false) == 0);
        frame[0] ^= 1;
        CHECK (! screen->touch (p, SIXTEEN_TOUCH_MOVE, 100, 100));
        CHECK (! screen->touch (p, SIXTEEN_TOUCH_UP, 100, 100));
        CHECK (paint (false) == 0);
        CHECK (paint (true) == 1);
        tab (0);
        CHECK (screen->touch (p, 0, 236, 160) && screen->touch (p, 1, 300, 120));
        render (64, false);
        CHECK (! events.closed());
        screen->on_open (p, 780, 285);
        render (64, false);
        CHECK (events.closed());
        CHECK (presets->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "turing-acid"));
        render (1024, true);
        p->reset (p);
        CHECK (paint (true));
        redraws = 0;
        render (64, false);
        CHECK (redraws == 0);
        screen->on_close (p);
    }
    p->stop_processing (p);
    p->deactivate (p);
    {
        std::vector<uint8_t> saved;
        clap_ostream ost { &saved, [] (const clap_ostream* s, const void* buf, uint64_t sz) -> int64_t {
            auto* v = static_cast<std::vector<uint8_t>*> (s->ctx);
            const auto* b = static_cast<const uint8_t*> (buf);
            v->insert (v->end(), b, b + sz);
            return (int64_t) sz;
        } };
        CHECK (state->save (p, &ost));
        struct Read { const std::vector<uint8_t>& buf; size_t pos = 0; };
        clap_input_events emptyIn { nullptr, [] (const clap_input_events*) { return 0u; },
                                    [] (const clap_input_events*, uint32_t) -> const clap_event_header* { return nullptr; } };
        screen->on_open (p, 780, 285);
        auto openDrag = [&] {
            tab (0);
            CHECK (screen->touch (p, 0, 236, 160) && screen->touch (p, 1, 300, 120));
            params->flush (p, &emptyIn, &events.out);
            CHECK (! events.closed());
        };
        openDrag();
        unsigned flushesBefore = flushes;
        CHECK (presets->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "mystik"));
        CHECK (flushes > flushesBefore);
        params->flush (p, &emptyIn, &events.out);
        CHECK (events.closed());
        openDrag();
        flushesBefore = flushes;
        Read rd { saved };
        clap_istream ist { &rd, [] (const clap_istream* s, void* buf, uint64_t sz) -> int64_t {
            auto* r = static_cast<Read*> (s->ctx);
            const uint64_t n = std::min<uint64_t> (sz, r->buf.size() - r->pos);
            if (n) std::memcpy (buf, r->buf.data() + r->pos, (size_t) n);
            r->pos += (size_t) n;
            return (int64_t) n;
        } };
        CHECK (state->load (p, &ist));
        CHECK (flushes > flushesBefore);
        params->flush (p, &emptyIn, &events.out);
        CHECK (events.closed());
        screen->on_close (p);
    }
    p->destroy (p);
    CHECK (playPads (factory, 1) == playPads (factory, 256));
    flushSeed (factory);
    for (int mode : { 1, 2, 0 })
        for (int stroke : { 5, 6 })
        {
            CHECK (! delayedHits (factory, mode, stroke, true));
            CHECK (delayedHits (factory, mode, stroke, false));
        }
    CHECK (simultaneous (factory, true) == simultaneous (factory, false));
    entry->deinit();
    dlclose (lib);
    std::printf ("%d checks passed\n", checks);
}
