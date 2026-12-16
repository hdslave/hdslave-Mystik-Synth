// 44.1 kHz process fixture. Only the marked calls count, never the host or screen draws.
// Each scenario uses a fresh instance of the actual ARM .clap.
#include "params.h"
#include <clap/clap.h>
#include <sixteen/screen.h>
#include <dlfcn.h>
#include <cassert>
#include <cstdlib>
#include <string>
#include <vector>

extern "C" __attribute__((noinline, noclone)) void bench_begin() { asm volatile ("" ::: "memory"); }
extern "C" __attribute__((noinline, noclone)) void bench_end() { asm volatile ("" ::: "memory"); }

namespace
{
namespace P = mystik::ParamId;
struct Events
{
    clap_event_param_value param[96] {};
    clap_event_note note[32] {};
    const clap_event_header* event[128];
    unsigned np = 0, nn = 0, size = 0;
    clap_input_events in { this,
        [] (const clap_input_events* e) { return static_cast<Events*> (e->ctx)->size; },
        [] (const clap_input_events* e, uint32_t i) { return static_cast<Events*> (e->ctx)->event[i]; } };
    void set (unsigned id, double value, unsigned frame = 0)
    {
        assert (np < 96);
        auto& v = param[np++];
        v.header = { sizeof v, frame, 0, CLAP_EVENT_PARAM_VALUE, 0 };
        v.param_id = id;
        v.note_id = v.port_index = v.channel = v.key = -1;
        v.value = value;
        event[size++] = &v.header;
    }
    void strike (int key, int id, unsigned frame, bool start = true)
    {
        assert (nn < 32);
        auto& n = note[nn++];
        n.header = { sizeof n, frame, 0, (uint16_t) (start ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), 0 };
        n.key = key;
        n.note_id = id;
        n.velocity = .95;
        event[size++] = &n.header;
    }
};
}

int main (int argc, char** argv)
{
    assert (argc == 3);
    const std::string scene = argv[2];
    const int split = scene.find ("split-") == 0 ? std::atoi (argv[2] + 6) : 0;
    const int volume = scene.find ("volume-") == 0 ? std::atoi (argv[2] + 7) : 0;
    const bool rolls = scene == "rolls";
    const bool traffic = scene == "pitch256" || scene == "retrigger" || scene == "roll-choke" || scene == "strokes";
    const bool light = traffic || scene == "typical" || scene == "idle" || scene == "dry" || scene == "acid";
    const bool panel = scene == "panel";
    const bool passage = scene == "passage";
    auto* lib = dlopen (argv[1], RTLD_NOW | RTLD_LOCAL);
    assert (lib);
    auto* entry = static_cast<const clap_plugin_entry*> (dlsym (lib, "clap_entry"));
    assert (entry && entry->init (argv[1]));
    if (std::getenv ("SHOW_MAP"))
    {
        Dl_info info {};
        assert (dladdr (entry, &info));
        std::printf ("base %p\n", info.dli_fbase);
    }
    auto* factory = static_cast<const clap_plugin_factory*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    clap_host host { CLAP_VERSION, nullptr, "bench", "", "", "1",
        [] (const clap_host*, const char*) -> const void* { return nullptr; },
        [] (const clap_host*) {}, [] (const clap_host*) {}, [] (const clap_host*) {} };
    const auto* p = factory->create_plugin (factory, &host, "com.hdslave.mystik");
    assert (p && p->init (p));
    auto* presets = static_cast<const clap_plugin_preset_load*> (p->get_extension (p, CLAP_EXT_PRESET_LOAD));
    if (! light || scene == "acid")
        assert (presets->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "acid-gate"));
    assert (p->activate (p, 44100, 1, 64) && p->start_processing (p));
    auto* screen = static_cast<const sixteen_plugin_screen_t*> (p->get_extension (p, SIXTEEN_EXT_SCREEN));
    if (panel) screen->on_open (p, 780, 285);
    clap_output_events out { nullptr, [] (const clap_output_events*, const clap_event_header*) { return true; } };
    const int blocks = passage ? 1152 : 193;
    unsigned long long hash = 14695981039346656037ull;
    for (int block = 0; block < blocks; ++block)
    {
        Events e;
        if (! block && ! light)
        {
            e.set (P::source, .5); e.set (P::fmIndex, .8); e.set (P::feedback, .6);
            e.set (P::timbre, .8); e.set (P::symmetry, .3); e.set (P::bloom, 1);
            e.set (P::drift, .6); e.set (P::resonance, 1); e.set (P::hold, 1);
            e.set (P::memory, 1); e.set (P::gate, 1); e.set (P::rate, 7);
            e.set (P::echo, .6); e.set (P::echoTime, 0); e.set (P::repeats, .8);
            e.set (P::space, .7); e.set (P::spaceDecay, .9); e.set (P::drive, .6);
            e.set (P::crush, .3); e.set (P::snap, .6); e.set (P::ring, .9);
            e.set (P::volume, 1);
            for (int i = 0; i < 16; ++i)
            {
                e.set (P::stroke1 + i, i % 4 == 0 ? 6 : i % 4 == 2 ? 5 : 0);
                e.set (P::trig1 + i, 2);
            }
        }
        if (! block && scene == "dry") { e.set (P::echo, 0); e.set (P::space, 0); }
        // Strokes mode triggers every key individually. Sixteen Rolls
        // launch 48 scheduled repeats, including 16 due at the same time.
        if (rolls && ! block) { e.set (P::seqOn, 0); e.set (P::notes, 1); }
        if (rolls && block == 64)
            for (int i = 0; i < 16; ++i) e.strike (42, i, 0);
        if (rolls && block == 174)
            for (int i = 0; i < 16; ++i) e.strike (42, i, 0, false);
        if (volume && block >= 48)
            for (unsigned i = 0; i < 64; i += volume) e.set (P::volume, ((block * 64 + i) % 97) / 96., i);
        if (split && block >= 48)
            for (unsigned i = 0; i < 64; i += split) e.set (P::timbre, .8, i);
        if (scene == "automation" && block >= 48)
            for (unsigned i = 0; i < 64; i += 7) e.set (P::timbre, ((block + i) % 17) / 16., i);
        if (block == 128 && (scene == "burst" || scene == "offset" || scene == "dense"))
        {
            for (int i = 0; i < 8; ++i) e.strike (36 + i, i, scene == "offset" ? 7 : 0);
            if (scene == "dense")
            {
                for (int i = 0; i < 8; ++i) e.strike (36 + i, i, 12, false);
                for (int i = 0; i < 8; ++i) e.strike (36 + i, i + 8, 12);
            }
        }
        if (passage && block >= 128 && block % 16 == 0)
        {
            for (int i = 0; i < 3; ++i) e.strike (36 + i, i, i * 6);
            for (int i = 0; i < 3; ++i) e.strike (36 + i, i, 49, false);
        }
        if (traffic)
        {
            // Alternate Human on and off without resetting the strike
            // count. Include the cost of actually delivering NOTE_ENDs.
            if (!block)
            {
                e.set (P::seqOn, 0); e.set (P::notes, scene == "pitch256" ? 0 : 1);
                e.set (P::hold, 1); e.set (P::ring, 0); e.set (P::decay, 0);
                e.set (P::echo, 0); e.set (P::space, 0); e.set (P::human, 0);
            }
            if (block == 65 || block == 140) e.set (P::human, block == 65 ? .85 : 0);
            auto choke = [&] {
                e.strike (-1, -1, 48, false);
                auto& n = e.note[e.nn - 1];
                n.header.type = CLAP_EVENT_NOTE_CHOKE;
                n.channel = n.port_index = -1;
            };
            if (scene == "pitch256")
            {
                if (block >= 50 && block < 58)
                    for (int i = 0; i < 32; ++i) e.strike (60 + i % 12, 32 * (block - 50) + i, 0);
                if (block == 144) choke();
            }
            if (scene == "retrigger" && block % 3 == 0)
            {
                e.strike (36, -1, 1); e.strike (36, -1, 2); e.strike (36, -1, 45, false);
            }
            if (scene == "roll-choke" && block % 24 == 0)
            {
                for (int i = 0; i < 16; ++i) e.strike (42, i, 0);
                choke();
            }
            if (scene == "strokes")
            {
                e.strike (36 + block % 8, block, 2);
                e.strike (36 + block % 8, block, 35, false);
            }
        }
        float l[64], r[64];
        float* channels[] = { l, r };
        clap_audio_buffer audio { channels, nullptr, 2, 0, 0 };
        clap_event_transport t {};
        t.tempo = 120;
        t.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE;
        if (scene != "idle" && (scene != "tail" || block < 64)) t.flags |= CLAP_TRANSPORT_IS_PLAYING;
        t.song_pos_beats = std::llround (block * 128. / 44100 * CLAP_BEATTIME_FACTOR);
        clap_process proc { block * 64, 64, &t, nullptr, &audio, 0, 1, &e.in, &out };
        if (block >= 48) bench_begin();
        const auto status = p->process (p, &proc);
        if (block >= 48) bench_end();
        assert (status == CLAP_PROCESS_CONTINUE);
        for (auto channel : channels)
            for (int i = 0; i < 64; ++i)
            {
                uint32_t bits;
                assert (std::isfinite (channel[i]));
                std::memcpy (&bits, channel + i, 4);
                hash = (hash ^ bits) * 1099511628211ull;
            }
    }
    std::printf ("%s %016llx\n", argv[2], hash);
    if (panel) screen->on_close (p);
    p->stop_processing (p);
    p->deactivate (p);
    p->destroy (p);
    entry->deinit();
    dlclose (lib);
}
