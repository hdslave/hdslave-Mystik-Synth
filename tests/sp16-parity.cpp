// Run the previous and candidate SP-16 binaries side by side. A fresh
// host for each instance retains its own screen and project state.
#include "presets.h"
#include <clap/clap.h>
#include <sixteen/screen.h>
#include <dlfcn.h>
#include <array>
#include <cassert>
#include <vector>

namespace
{
namespace P = mystik::ParamId;
using State = std::vector<uint8_t>;
struct Unit
{
    clap_host host { CLAP_VERSION, this, "parity", "", "", "1",
        [] (const clap_host*, const char* id) -> const void* {
            static const sixteen_host_screen_t screenHost { sizeof (screenHost), 2, [] (const void* h) {
                ++static_cast<Unit*> (static_cast<const clap_host*> (h)->host_data)->redraws;
            } };
            return std::strcmp (id, SIXTEEN_EXT_SCREEN_HOST) == 0 ? &screenHost : nullptr;
        }, [] (const clap_host*) {}, [] (const clap_host*) {}, [] (const clap_host*) {} };
    void* lib;
    const clap_plugin_entry* entry;
    const clap_plugin* p;
    const clap_plugin_state* state;
    const sixteen_plugin_screen_t* screen;
    unsigned redraws = 0;
    std::vector<uint32_t> pixels = std::vector<uint32_t> (780 * 285);
    sixteen_screen_surface_t surface { sizeof surface, 2, pixels.data(), 780, 285, 780, 0, 0 };
    sixteen_screen_rect_t rect {};
    float l[64], r[64];
    explicit Unit (const char* path)
    {
        lib = dlopen (path, RTLD_NOW | RTLD_LOCAL);
        assert (lib);
        entry = static_cast<const clap_plugin_entry*> (dlsym (lib, "clap_entry"));
        assert (entry && entry->init (path));
        const auto* factory = static_cast<const clap_plugin_factory*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
        p = factory->create_plugin (factory, &host, "com.hdslave.mystik");
        assert (p && p->init (p));
        state = static_cast<const clap_plugin_state*> (p->get_extension (p, CLAP_EXT_STATE));
        screen = static_cast<const sixteen_plugin_screen_t*> (p->get_extension (p, SIXTEEN_EXT_SCREEN));
        assert (state && screen);
        screen->on_open (p, 780, 285);
    }
    ~Unit()
    {
        screen->on_close (p);
        p->destroy (p);
        entry->deinit();
        dlclose (lib);
    }
    void preset (const char* key)
    {
        auto* presets = static_cast<const clap_plugin_preset_load*> (p->get_extension (p, CLAP_EXT_PRESET_LOAD));
        assert (presets->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key));
    }
    State save()
    {
        State data;
        clap_ostream stream { &data, [] (const clap_ostream* out, const void* src, uint64_t n) -> int64_t {
            auto& v = *static_cast<State*> (out->ctx);
            auto* from = static_cast<const uint8_t*> (src);
            v.insert (v.end(), from, from + n);
            return n;
        } };
        assert (state->save (p, &stream) && data.size() == 940);
        return data;
    }
    void load (const State& data)
    {
        struct Reader { const uint8_t* at; uint64_t left; } reader { data.data(), data.size() };
        clap_istream stream { &reader, [] (const clap_istream* in, void* dest, uint64_t n) -> int64_t {
            auto& a = *static_cast<Reader*> (in->ctx);
            n = std::min (n, a.left);
            std::memcpy (dest, a.at, n);
            a.at += n;
            a.left -= n;
            return n;
        } };
        assert (state->load (p, &stream) && ! reader.left);
    }
    void render (int block, int at, unsigned frames, double rate, bool stress = false)
    {
        struct Input
        {
            clap_event_param_value param {};
            clap_event_note note {};
            const clap_event_header* events[2] {};
            unsigned size = 0;
            clap_input_events in { this,
                [] (const clap_input_events* e) { return static_cast<Input*> (e->ctx)->size; },
                [] (const clap_input_events* e, uint32_t i) { return static_cast<Input*> (e->ctx)->events[i]; } };
        } input;
        if (block % 4 == 0)
        {
            constexpr unsigned ids[] = { P::timbre, P::decay, P::glide, P::body, P::position, P::ring,
                                         P::stroke1, P::crush, P::echoTime, P::echo, P::drive, P::space };
            auto& v = input.param;
            v.header = { sizeof v, 0, 0, CLAP_EVENT_PARAM_VALUE, 0 };
            constexpr unsigned sweeps[] = { P::strike, P::tune, P::fmRatio, P::symmetry, P::ring, P::body,
                                             P::source, P::resonance, P::volume, P::absorb, P::crush,
                                             P::spaceDecay, P::stroke1, P::drive, P::fmIndex, P::feedback };
            v.param_id = stress ? sweeps[block / 4 % std::size (sweeps)] : ids[block / 4 % std::size (ids)];
            const auto& spec = mystik::paramTable[mystik::paramIndex (v.param_id)];
            v.value = mystik::clampParam (spec, spec.min + (spec.max - spec.min) * ((block * 19) % 71) / 70.f);
            v.key = v.channel = v.note_id = v.port_index = -1;
            input.events[input.size++] = &v.header;
        }
        if (block % 3 != 2)
        {
            auto& n = input.note;
            n.header = { sizeof n, frames > 7 ? 7u : 0u, 0,
                         (uint16_t) (block % 3 == 0 ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), 0 };
            n.note_id = block / 3;
            n.key = 36;
            n.velocity = .9;
            input.events[input.size++] = &n.header;
        }
        float* channels[] = { l, r };
        clap_audio_buffer b { channels, nullptr, 2, 0, 0 };
        clap_event_transport t {};
        t.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_IS_PLAYING;
        t.tempo = 120;
        t.song_pos_beats = std::llround (at * 2. / rate * CLAP_BEATTIME_FACTOR);
        clap_output_events out { nullptr, [] (const clap_output_events*, const clap_event_header*) { return true; } };
        clap_process proc { at, frames, &t, nullptr, &b, 0, 1, &input.in, &out };
        assert (p->process (p, &proc) == CLAP_PROCESS_CONTINUE);
    }
    unsigned paint (int frame)
    {
        if (frame % 12 == 0)
        {
            const int x = 181 + (frame / 12 % 7) * 76;
            assert (screen->touch (p, SIXTEEN_TOUCH_DOWN, x, 18));
            assert (screen->touch (p, SIXTEEN_TOUCH_UP, x, 18));
        }
        rect = {};
        surface.now_ms += 40;
        return screen->render (p, &surface, frame % 19 == 0, &rect, 1);
    }
};
}

int main (int argc, char** argv)
{
    const bool audio = argc == 4 && !std::strcmp (argv[3], "--audio");
    const bool stress = argc == 4 && !std::strcmp (argv[3], "--stress");
    assert (argc == 3 || audio || stress);
    Unit a (argv[1]), b (argv[2]);
    for (const auto& preset : mystik::presetTable)
    {
        a.preset (preset.key);
        b.preset (preset.key);
        const auto left = a.save(), right = b.save();
        assert (left == right);
        a.load (right);
        b.load (left);
        assert (a.save() == left && b.save() == right);
    }
#if defined(__arm__)
    if (stress)
    {
        // Exercise all callback lengths and switch host rounding between
        // blocks. The scalar path must resume with identical filter history.
        uint32_t saved;
        asm volatile ("vmrs %0, fpscr" : "=r"(saved));
        unsigned blocks = 0, frames = 0;
        for (double rate : { 44100., 48000., 32000., 44100. })
        {
            for (auto* u : { &a, &b })
                assert (u->p->activate (u->p, rate, 1, 64) && u->p->start_processing (u->p));
            int at = 0;
            for (int i = 0; i < 4096; ++i)
            {
                if (i % 256 == 0)
                    for (auto* u : { &a, &b })
                        u->preset (mystik::presetTable[(i / 256) % mystik::presetCount].key);
                const uint32_t round = ((i / 113) & 3u) << 22;
                const uint32_t mode = (saved & ~(3u << 22)) | round;
                const unsigned n = (i * 37u + i / 64) % 64 + 1;
                for (auto* u : { &a, &b })
                {
                    asm volatile ("vmsr fpscr, %0" :: "r"(mode) : "memory");
                    u->render (i, at, n, rate, true);
                    uint32_t after;
                    asm volatile ("vmrs %0, fpscr" : "=r"(after) :: "memory");
                    assert (((after ^ mode) & (15u << 22)) == 0);
                    asm volatile ("vmsr fpscr, %0" :: "r"(saved) : "memory");
                }
                if (std::memcmp (a.l, b.l, n * sizeof (float)) || std::memcmp (a.r, b.r, n * sizeof (float)))
                {
                    std::fprintf (stderr, "Mismatch at %.0f Hz, block %d, rounding %u\n", rate, i, round >> 22);
                    return 1;
                }
                at += n;
                frames += n;
                ++blocks;
            }
            for (auto* u : { &a, &b }) { u->p->stop_processing (u->p); u->p->deactivate (u->p); }
        }
        std::printf ("%u variable blocks, %u stereo frames, all four FPSCR rounding modes matched\n", blocks, frames);
        return 0;
    }
#endif
    int draws = 0, blocks = 0, changed = 0;
    unsigned samples = 0;
    for (double rate : { 44100., 48000., 44100. })
    {
        for (auto* u : { &a, &b })
            assert (u->p->activate (u->p, rate, 1, 64) && u->p->start_processing (u->p));
        int at = 0;
        for (int i = 0; i < 960; ++i)
        {
            if (i % 192 == 0)
                for (auto* u : { &a, &b })
                    u->preset (mystik::presetTable[blocks / 192].key);
            constexpr unsigned sizes[] = { 64, 1, 37, 13, 64, 31, 63, 16 };
            const unsigned n = sizes[i % std::size (sizes)];
            a.render (i, at, n, rate);
            b.render (i, at, n, rate);
            assert (! std::memcmp (a.l, b.l, n * sizeof (float)) && ! std::memcmp (a.r, b.r, n * sizeof (float)));
            if (i % 12 == 0)
            {
                const auto left = a.paint (draws), right = b.paint (draws);
                if (audio)
                {
                    // An intentional panel redesign may change both the image and its damage.
                    for (auto* u : { &a, &b })
                    {
                        const auto& r = u->rect;
                        const auto count = u == &a ? left : right;
                        assert (count <= 1 && (!count || (r.x >= 0 && r.y >= 0 && r.width && r.height &&
                                                         r.x + r.width <= 780 && r.y + r.height <= 285)));
                    }
                    changed += a.pixels != b.pixels;
                }
                else
                {
                    assert (left == right);
                    assert (a.pixels == b.pixels && !std::memcmp (&a.rect, &b.rect, sizeof a.rect));
                }
                assert (a.redraws == b.redraws && a.save() == b.save());
                ++draws;
            }
            at += n;
            samples += n;
            ++blocks;
        }
        for (auto* u : { &a, &b })
        {
            u->p->stop_processing (u->p);
            u->p->deactivate (u->p);
        }
    }
    if (audio)
    {
        std::printf ("%u presets both ways, %d blocks, %u stereo frames, state and host redraws matched, %d of %d images changed\n",
                     mystik::presetCount, blocks, samples, changed, draws);
        return 0;
    }
    std::printf ("%u presets both ways, %d blocks, %u stereo frames, %d panel comparisons including dirty rectangles matched\n",
                 mystik::presetCount, blocks, samples, draws);
}
