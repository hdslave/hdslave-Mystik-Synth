#include <clap/clap.h>
#include "state_rescan.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

extern "C"
{
typedef struct hdslave_desktop_debug_api
{
    uint32_t version;
    bool (*ui_open) (const clap_plugin_t* plugin);
    void (*ui_close) (const clap_plugin_t* plugin);
    const uint32_t* (*ui_render) (const clap_plugin_t* plugin, int w, int h, int scale, int* physW, int* physH);
    void (*ui_mouse) (const clap_plugin_t* plugin, int kind, float x, float y, int button, uint32_t mods, float delta, int clicks);
    int (*preset_count) (const clap_plugin_t* plugin);
    bool (*preset_load) (const clap_plugin_t* plugin, int index);
    double (*ms_per_full_render) (const clap_plugin_t* plugin, int w, int h, int scale);
} hdslave_desktop_debug_api_t;
}

namespace
{
constexpr uint64_t kHostCanary = 0x4844534C5544494Full;

struct StrictHostCtx
{
    uint64_t canary = kHostCanary;
    const clap_host_t* expectedHost = nullptr;
    int badHostCalls = 0;
    int paramRescans = 0;
    int flushRequests = 0;
    int presetLoadedCalls = 0;
    int stateDirtyCalls = 0;
    int callbackRequests = 0;
    int processRequests = 0;
    int tailChanges = 0;
    clap_id openGesture = CLAP_INVALID_ID;
    uint32_t lastOutTime = 0;
    int bareParamValues = 0;
    int outParamValues = 0;
};

void checkHostPtr (const clap_host_t* h, const char* fn)
{
    if (!h || !h->host_data)
    {
        std::fprintf (stderr, "FAIL: %s called with null host/host_data!\n", fn);
        std::abort();
    }
    auto* ctx = static_cast<StrictHostCtx*> (h->host_data);
    if (ctx->canary != kHostCanary || h != ctx->expectedHost)
    {
        std::fprintf (stderr, "FAIL: %s called with WRONG clap_host pointer (proxy leak — causes FL Studio crash)!\n", fn);
        std::abort();
    }
}

void CLAP_ABI hParamsRescan (const clap_host_t* h, clap_param_rescan_flags)
{
    checkHostPtr (h, "host_params.rescan");
    ++static_cast<StrictHostCtx*> (h->host_data)->paramRescans;
}
void CLAP_ABI hParamsClear (const clap_host_t* h, clap_id, clap_param_clear_flags)
{
    checkHostPtr (h, "host_params.clear");
}
void CLAP_ABI hParamsFlush (const clap_host_t* h)
{
    checkHostPtr (h, "host_params.request_flush");
    ++static_cast<StrictHostCtx*> (h->host_data)->flushRequests;
}
const clap_host_params_t kHostParams { hParamsRescan, hParamsClear, hParamsFlush };

void CLAP_ABI hPresetError (const clap_host_t* h, uint32_t, const char* loc, const char* key, int32_t, const char*)
{
    checkHostPtr (h, "host_preset_load.on_error");
    if (!loc || !key)
    {
        std::fprintf (stderr, "FAIL: host_preset_load.on_error received NULL string!\n");
        std::abort();
    }
}
void CLAP_ABI hPresetLoaded (const clap_host_t* h, uint32_t, const char* loc, const char* key)
{
    checkHostPtr (h, "host_preset_load.loaded");
    if (!loc || !key)
    {
        std::fprintf (stderr, "FAIL: host_preset_load.loaded received NULL location/key (crashes FL Studio)!\n");
        std::abort();
    }
    ++static_cast<StrictHostCtx*> (h->host_data)->presetLoadedCalls;
}
const clap_host_preset_load_t kHostPresetLoad { hPresetError, hPresetLoaded };

void CLAP_ABI hStateDirty (const clap_host_t* h)
{
    checkHostPtr (h, "host_state.mark_dirty");
    ++static_cast<StrictHostCtx*> (h->host_data)->stateDirtyCalls;
}
const clap_host_state_t kHostState { hStateDirty };

void CLAP_ABI hTailChanged (const clap_host_t* h)
{
    checkHostPtr (h, "host_tail.changed");
    ++static_cast<StrictHostCtx*> (h->host_data)->tailChanges;
}
const clap_host_tail_t kHostTail { hTailChanged };

const void* CLAP_ABI hostGetExtension (const clap_host_t* h, const char* id)
{
    checkHostPtr (h, "host.get_extension");
    if (!id) return nullptr;
    if (std::strcmp (id, CLAP_EXT_PARAMS) == 0) return &kHostParams;
    if (std::strcmp (id, CLAP_EXT_PRESET_LOAD) == 0 || std::strcmp (id, CLAP_EXT_PRESET_LOAD_COMPAT) == 0) return &kHostPresetLoad;
    if (std::strcmp (id, CLAP_EXT_STATE) == 0) return &kHostState;
    if (std::strcmp (id, CLAP_EXT_TAIL) == 0) return &kHostTail;
    return nullptr;
}
void CLAP_ABI hostRequestRestart (const clap_host_t* h) { checkHostPtr (h, "host.request_restart"); }
void CLAP_ABI hostRequestProcess (const clap_host_t* h)
{
    checkHostPtr (h, "host.request_process");
    ++static_cast<StrictHostCtx*> (h->host_data)->processRequests;
}
void CLAP_ABI hostRequestCallback (const clap_host_t* h)
{
    checkHostPtr (h, "host.request_callback");
    ++static_cast<StrictHostCtx*> (h->host_data)->callbackRequests;
}

uint32_t CLAP_ABI emptyInSize (const clap_input_events_t*) { return 0; }
const clap_event_header_t* CLAP_ABI emptyInGet (const clap_input_events_t*, uint32_t) { return nullptr; }
bool CLAP_ABI strictOutPush (const clap_output_events_t* list, const clap_event_header_t* h)
{
    auto* ctx = static_cast<StrictHostCtx*> (list->ctx);
    if (!ctx || !h) return false;
    if (h->time < ctx->lastOutTime)
    {
        std::fprintf (stderr, "FAIL: out_events non-monotonic time (%u < %u)!\n", h->time, ctx->lastOutTime);
        std::abort();
    }
    ctx->lastOutTime = h->time;
    if (h->space_id == CLAP_CORE_EVENT_SPACE_ID)
    {
        if (h->type == CLAP_EVENT_PARAM_GESTURE_BEGIN)
            ctx->openGesture = reinterpret_cast<const clap_event_param_gesture_t*> (h)->param_id;
        else if (h->type == CLAP_EVENT_PARAM_GESTURE_END)
            ctx->openGesture = CLAP_INVALID_ID;
        else if (h->type == CLAP_EVENT_PARAM_VALUE)
        {
            ++ctx->outParamValues;
            const auto* pv = reinterpret_cast<const clap_event_param_value_t*> (h);
            if (ctx->openGesture != pv->param_id)
            {
                ++ctx->bareParamValues;
                std::fprintf (stderr, "FAIL: bare CLAP_EVENT_PARAM_VALUE without gesture (id=%u)!\n", pv->param_id);
                std::abort();
            }
        }
    }
    return true;
}

struct MemStream
{
    std::vector<uint8_t> data;
    size_t readPos = 0;

    static int64_t CLAP_ABI write (const clap_ostream_t* s, const void* buf, uint64_t size)
    {
        auto* self = static_cast<MemStream*> (s->ctx);
        const auto* b = static_cast<const uint8_t*> (buf);
        self->data.insert (self->data.end(), b, b + size);
        return int64_t (size);
    }

    static int64_t CLAP_ABI read (const clap_istream_t* s, void* buf, uint64_t size)
    {
        auto* self = static_cast<MemStream*> (s->ctx);
        size_t avail = (self->readPos < self->data.size()) ? (self->data.size() - self->readPos) : 0;
        size_t n = avail < size ? avail : size_t (size);
        if (n > 0)
        {
            std::memcpy (buf, self->data.data() + self->readPos, n);
            self->readPos += n;
        }
        return int64_t (n);
    }
};

void writePpm (const std::string& path, const uint32_t* argb, int w, int h)
{
    FILE* f = std::fopen (path.c_str(), "wb");
    if (!f) return;
    std::fprintf (f, "P6\n%d %d\n255\n", w, h);
    std::vector<uint8_t> row (size_t (w) * 3);
    for (int y = 0; y < h; ++y)
    {
        const uint32_t* src = argb + size_t (y) * size_t (w);
        for (int x = 0; x < w; ++x)
        {
            const uint32_t p = src[x];
            row[size_t (x) * 3 + 0] = uint8_t ((p >> 16) & 0xFFu);
            row[size_t (x) * 3 + 1] = uint8_t ((p >> 8) & 0xFFu);
            row[size_t (x) * 3 + 2] = uint8_t (p & 0xFFu);
        }
        std::fwrite (row.data(), 1, row.size(), f);
    }
    std::fclose (f);
}

// Reports the host refuses, and presses flushed while inactive. hdslaveOS takes every output event and never flushes a
// plug-in's parameters; a desktop host may refuse a value when its queue is full and may flush while inactive.

// Parameter values in, for a block or a flush.
struct ParamEvents
{
    std::vector<clap_event_param_value_t> list;
    clap_input_events_t in { this, size, get };
    ParamEvents() = default;
    ParamEvents (const ParamEvents&) = delete;
    void add (uint32_t time, clap_id id, double value)
    {
        clap_event_param_value_t e {};
        e.header = { sizeof (e), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        e.param_id = id;
        e.note_id = e.port_index = e.channel = e.key = -1;
        e.value = value;
        list.push_back (e);
    }
    static uint32_t CLAP_ABI size (const clap_input_events_t* l) { return uint32_t (static_cast<const ParamEvents*> (l->ctx)->list.size()); }
    static const clap_event_header_t* CLAP_ABI get (const clap_input_events_t* l, uint32_t i)
    {
        return &static_cast<const ParamEvents*> (l->ctx)->list[i].header;
    }
};

// The values a host received. `refused` is a parameter whose events (its gestures and values) find the queue full.
struct ReportOut
{
    clap_id refused = CLAP_INVALID_ID;
    int refusals = -1; // that many of `refused`'s events refused (-1: every one)
    std::vector<std::pair<clap_id, double>> values;
    std::vector<uint32_t> times; // each value's frame in its call
    clap_output_events_t out { this, push };
    ReportOut() = default;
    ReportOut (const ReportOut&) = delete;
    static bool CLAP_ABI push (const clap_output_events_t* list, const clap_event_header_t* h)
    {
        auto* self = static_cast<ReportOut*> (list->ctx);
        if (h->space_id != CLAP_CORE_EVENT_SPACE_ID)
            return true;
        auto refuse = [self] (clap_id id) {
            if (id != self->refused || self->refusals == 0)
                return false;
            self->refusals -= self->refusals > 0;
            return true;
        };
        if (h->type == CLAP_EVENT_PARAM_GESTURE_BEGIN || h->type == CLAP_EVENT_PARAM_GESTURE_END)
            return ! refuse (reinterpret_cast<const clap_event_param_gesture_t*> (h)->param_id);
        if (h->type == CLAP_EVENT_PARAM_VALUE)
        {
            const auto* v = reinterpret_cast<const clap_event_param_value_t*> (h);
            if (refuse (v->param_id))
                return false;
            self->values.push_back ({ v->param_id, v->value });
            self->times.push_back (h->time);
        }
        return true;
    }
    int count (clap_id id) const
    {
        int n = 0;
        for (const auto& v : values) n += v.first == id;
        return n;
    }
    // The last value sent for `id`, or SIZE_MAX.
    size_t last (clap_id id) const
    {
        size_t at = SIZE_MAX;
        for (size_t i = 0; i < values.size(); ++i)
            if (values[i].first == id) at = i;
        return at;
    }
    int count (clap_id id, double value) const
    {
        int n = 0;
        for (const auto& v : values) n += v.first == id && v.second == value;
        return n;
    }
};

// One bundle instance on its own strict host, active and processing.
struct ReportInstance
{
    StrictHostCtx ctx {};
    clap_host_t host { CLAP_VERSION, &ctx, "hdslave-strict-host", "hdslave", "", "1.0.0",
                       hostGetExtension, hostRequestRestart, hostRequestProcess, hostRequestCallback };
    const clap_plugin_t* plug = nullptr;
    const clap_plugin_params_t* params = nullptr;
    bool active = false;
    int64_t steady = 0;

    ReportInstance (const clap_plugin_factory_t* f, const char* id)
    {
        ctx.expectedHost = &host;
        plug = f->create_plugin (f, &host, id);
        if (plug && plug->init (plug))
            params = static_cast<const clap_plugin_params_t*> (plug->get_extension (plug, CLAP_EXT_PARAMS));
        activate();
    }
    ReportInstance (const ReportInstance&) = delete;
    ~ReportInstance()
    {
        deactivate();
        if (plug) plug->destroy (plug);
    }
    bool ok() const { return plug && params && active; }
    bool activate()
    {
        if (plug && ! active)
            active = plug->activate (plug, 48000.0, 1, 512) && plug->start_processing (plug);
        return active;
    }
    void deactivate()
    {
        if (plug && active)
        {
            plug->stop_processing (plug);
            plug->deactivate (plug);
            active = false;
        }
    }
    clap_id id (const char* name) const
    {
        for (uint32_t i = 0; params && i < params->count (plug); ++i)
        {
            clap_param_info_t info {};
            if (params->get_info (plug, i, &info) && std::strcmp (info.name, name) == 0)
                return info.id;
        }
        std::fprintf (stderr, "FAIL: no parameter named %s\n", name);
        return CLAP_INVALID_ID;
    }
    double value (clap_id id) const
    {
        double v = -1.0;
        params->get_value (plug, id, &v);
        return v;
    }
    void block (ParamEvents& in, ReportOut* out)
    {
        float l[128] {}, r[128] {};
        float* outs[2] = { l, r };
        clap_audio_buffer_t buffer { outs, nullptr, 2, 0, 0 };
        clap_process_t proc {};
        proc.steady_time = steady;
        steady += 128;
        proc.frames_count = 128;
        proc.audio_outputs = &buffer;
        proc.audio_outputs_count = 1;
        proc.in_events = &in.in;
        proc.out_events = out ? &out->out : nullptr;
        plug->process (plug, &proc);
    }
    void block (ReportOut* out)
    {
        ParamEvents none;
        block (none, out);
    }
    void flush (ParamEvents& in, ReportOut* out) { params->flush (plug, &in.in, out ? &out->out : nullptr); }
    void flush (ReportOut* out)
    {
        ParamEvents none;
        flush (none, out);
    }
};

// The bundle hands on the inner plug-in's tail (hold_test checks how long it is), and its change to the real host.
bool testTail (const clap_plugin_factory_t* factory, const char* pluginId)
{
    ReportInstance a (factory, pluginId);
    const auto* tail = a.ok() ? static_cast<const clap_plugin_tail_t*> (a.plug->get_extension (a.plug, CLAP_EXT_TAIL)) : nullptr;
    if (!tail)
    {
        std::fprintf (stderr, "FAIL: no clap.tail\n");
        return false;
    }
    ReportOut out;
    a.block (&out);
    const uint32_t before = tail->get (a.plug);
    const int told = a.ctx.tailChanges;
    ParamEvents off;
    off.add (0, a.id ("Echo"), 0.0);
    off.add (0, a.id ("Space"), 0.0);
    a.block (off, &out);
    const bool ok = before > 0 && tail->get (a.plug) == 0 && a.ctx.tailChanges == told + 1;
    if (ok) std::printf ("PASS  tail (%u frames, told when it changes)\n", before);
    else std::fprintf (stderr, "FAIL: tail %u, then %u, told %d times\n", before, tail->get (a.plug), a.ctx.tailChanges - told);
    return ok;
}

bool testReports (const clap_plugin_factory_t* factory, const char* pluginId)
{
    int failed = 0;
#define RCHECK(c) do { if (! (c)) { ++failed; std::fprintf (stderr, "FAIL: %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

    // Regenerate's automatic release, refused (in a block, a flush, or a flush with no queue at all), is kept: the
    // plug-in asks to be run again and sends it once at the next call. Resending it never presses again.
    for (int first = 0; first < 3; ++first)
    {
        ReportInstance a (factory, pluginId);
        RCHECK (a.ok());
        if (! a.ok()) return false;
        const clap_id button = a.id ("Regenerate"), seed = a.id ("Seed");
        ReportOut out;
        out.refused = button;
        ParamEvents press;
        press.add (first == 0 ? 17 : 0, button, 1.0);
        const int before = a.ctx.processRequests;
        if (first == 0)
            a.block (press, &out);
        else
            a.flush (press, first == 1 ? &out : nullptr);
        RCHECK (a.ctx.processRequests > before);
        a.block (&out); // takes the new Seed (a flush's press shows in the next block); the release is still refused
        const double newSeed = a.value (seed);
        out.refused = CLAP_INVALID_ID;
        a.flush (&out);
        a.flush (&out);
        RCHECK (out.count (button, 0.0) == 1 && out.count (button) == 1);
        a.block (&out);
        RCHECK (a.value (button) == 0.0 && a.value (seed) == newSeed);
    }

    // A press flushed while inactive does nothing, then or later, but reports the button released, so a host's copy
    // never stays pressed; refused, the release asks for another flush. A value under 0.5 is no press.
    for (bool refuse : { false, true })
    {
        ReportInstance a (factory, pluginId);
        RCHECK (a.ok());
        if (! a.ok()) return false;
        const clap_id button = a.id ("Regenerate"), seed = a.id ("Seed");
        ParamEvents setSeed;
        setSeed.add (0, seed, 1234.0);
        a.block (setSeed, nullptr);
        a.deactivate();
        ReportOut out;
        ParamEvents low;
        low.add (0, button, 0.25);
        a.flush (low, &out);
        RCHECK (out.values.empty());
        if (refuse)
            out.refused = button;
        ParamEvents press;
        press.add (0, button, 1.0);
        const int before = a.ctx.flushRequests;
        a.flush (press, &out);
        if (refuse)
        {
            RCHECK (a.ctx.flushRequests > before);
            out.refused = CLAP_INVALID_ID;
            a.flush (&out);
        }
        RCHECK (out.count (button, 0.0) == 1 && out.count (button) == 1);
        RCHECK (a.value (button) == 0.0 && a.value (seed) == 1234.0);
        RCHECK (a.activate());
        a.block (&out);
        a.block (&out);
        RCHECK (a.value (seed) == 1234.0 && out.count (button) == 1);
    }

    // An inactive flush with no output queue keeps a pending release for later and asks for no flush from inside it: a
    // host that answered with another such flush would loop.
    {
        ReportInstance a (factory, pluginId);
        RCHECK (a.ok());
        if (! a.ok()) return false;
        const clap_id button = a.id ("Regenerate");
        ReportOut out;
        out.refused = button;
        ParamEvents press;
        press.add (0, button, 1.0);
        a.block (press, &out);
        a.deactivate();
        const int before = a.ctx.flushRequests;
        a.flush (nullptr);
        a.flush (nullptr);
        a.flush (press, nullptr);
        RCHECK (a.ctx.flushRequests == before);
        out.refused = CLAP_INVALID_ID;
        a.flush (&out);
        RCHECK (out.count (button, 0.0) == 1 && out.count (button) == 1);
    }

    // Regenerate's new Seed, refused, is kept: the plug-in asks to be run again and sends the Seed it has then (the
    // latest of two presses), once, from a block or an inactive flush.
    for (bool inFlush : { false, true })
    {
        ReportInstance a (factory, pluginId);
        RCHECK (a.ok());
        if (! a.ok()) return false;
        const clap_id button = a.id ("Regenerate"), seed = a.id ("Seed");
        ReportOut out;
        out.refused = seed;
        ParamEvents press, later;
        press.add (0, button, 1.0);
        later.add (5, button, 1.0);
        const int before = a.ctx.processRequests;
        a.block (press, &out);
        RCHECK (a.ctx.processRequests > before);
        const double firstSeed = a.value (seed);
        a.block (later, &out);
        const double latest = a.value (seed);
        RCHECK (latest != firstSeed);
        out.refused = CLAP_INVALID_ID;
        if (inFlush)
        {
            a.deactivate();
            a.flush (&out);
        }
        else
        {
            a.block (&out);
            a.block (&out);
        }
        RCHECK (out.count (seed, latest) == 1 && out.count (seed) == 1);
    }

    // A Seed still waiting is sent after the block's own events, at its last frame, at the value then: a value the host
    // sends for it in the next block (here at frame 0) is answered with itself, never with the plug-in's older one. A
    // release still waiting goes first in the next block, at frame 0, before that block's own presses: each press has
    // its own release, in order, and a press's release never clears an older one.
    {
        ReportInstance a (factory, pluginId);
        RCHECK (a.ok());
        if (! a.ok()) return false;
        const clap_id button = a.id ("Regenerate"), seed = a.id ("Seed");
        ReportOut out;
        out.refused = seed;
        ParamEvents press, hostSeed;
        press.add (0, button, 1.0);
        hostSeed.add (0, seed, 1234.0);
        a.block (press, &out);
        RCHECK (a.value (seed) != 1234.0);
        out.refused = CLAP_INVALID_ID;
        a.block (hostSeed, &out);
        RCHECK (a.value (seed) == 1234.0);
        const size_t last = out.last (seed);
        RCHECK (last != SIZE_MAX && out.values[last].second == 1234.0 && out.times[last] == 127);
    }
    // Block N: a press at frame 5, its release refused (and again at the block's end). Block N+1, with room: a press at
    // frame 3. The host hears N's release at 0, then N+1's at 3, and nothing else for the button.
    {
        ReportInstance a (factory, pluginId);
        RCHECK (a.ok());
        if (! a.ok()) return false;
        const clap_id button = a.id ("Regenerate");
        ReportOut full, room;
        full.refused = button;
        ParamEvents pressAt5, pressAt3;
        pressAt5.add (5, button, 1.0);
        pressAt3.add (3, button, 1.0);
        a.block (pressAt5, &full);
        RCHECK (full.count (button) == 0);
        a.block (pressAt3, &room);
        std::vector<uint32_t> heard;
        for (size_t i = 0; i < room.values.size(); ++i)
            if (room.values[i].first == button)
            {
                heard.push_back (room.times[i]);
                RCHECK (room.values[i].second == 0.0);
            }
        RCHECK ((heard == std::vector<uint32_t> { 0, 3 }));
        RCHECK (a.value (button) == 0.0);
    }
    // The kept release refused again at N+1's start while that block's own release at 3 goes through: the older one is
    // still kept and goes first in N+2. Two presses, two releases.
    {
        ReportInstance a (factory, pluginId);
        RCHECK (a.ok());
        if (! a.ok()) return false;
        const clap_id button = a.id ("Regenerate");
        ReportOut out, next;
        out.refused = button;
        ParamEvents pressAt5, pressAt3;
        pressAt5.add (5, button, 1.0);
        pressAt3.add (3, button, 1.0);
        a.block (pressAt5, &out);
        out.refusals = 1;
        a.block (pressAt3, &out);
        RCHECK (out.count (button, 0.0) == 1);
        a.block (&next);
        RCHECK (next.count (button, 0.0) == 1 && next.count (button) == 1 && next.times[0] == 0);
    }
#undef RCHECK
    if (failed == 0)
        std::printf ("PASS  refused reports and inactive presses\n");
    return failed == 0;
}

std::string resolveBinaryPath (const std::string& clapPath, std::string& baseOut)
{
    size_t slash = clapPath.find_last_of ("/\\");
    std::string base = (slash == std::string::npos) ? clapPath : clapPath.substr (slash + 1);
    if (base.size() > 5 && base.substr (base.size() - 5) == ".clap")
        base = base.substr (0, base.size() - 5);
    baseOut = base;
#ifdef __APPLE__
    return clapPath + "/Contents/MacOS/" + base;
#else
    return clapPath;
#endif
}

bool testOnePlugin (const std::string& clapPath, const std::string& snapDir)
{
    std::string baseName;
    const std::string binPath = resolveBinaryPath (clapPath, baseName);

#ifdef _WIN32
    HMODULE lib = LoadLibraryA (binPath.c_str());
    if (!lib)
    {
        std::fprintf (stderr, "FAIL: LoadLibrary(%s) failed\n", binPath.c_str());
        return false;
    }
    const auto* entry = reinterpret_cast<const clap_plugin_entry_t*> (GetProcAddress (lib, "clap_entry"));
#else
    void* lib = dlopen (binPath.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!lib)
    {
        std::fprintf (stderr, "FAIL: dlopen(%s): %s\n", binPath.c_str(), dlerror());
        return false;
    }
    const auto* entry = reinterpret_cast<const clap_plugin_entry_t*> (dlsym (lib, "clap_entry"));
#endif

    if (!entry || !entry->init (clapPath.c_str()))
    {
        std::fprintf (stderr, "FAIL: entry missing or init failed for %s\n", binPath.c_str());
        return false;
    }

    const auto* factory = static_cast<const clap_plugin_factory_t*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    if (!factory || factory->get_plugin_count (factory) == 0)
    {
        std::fprintf (stderr, "FAIL: no plugins in factory for %s\n", clapPath.c_str());
        return false;
    }

    const auto* desc = factory->get_plugin_descriptor (factory, 0);
    if (!staterescan::stateLoadRescanCheck (factory, desc->id))
    {
        std::fprintf (stderr, "FAIL: %s: the state-load checks above failed\n", desc->id);
        return false;
    }
    if (!testTail (factory, desc->id))
        return false;
    if (!testReports (factory, desc->id))
        return false;
    StrictHostCtx ctx {};
    clap_host_t host { CLAP_VERSION, &ctx, "hdslave-strict-host", "hdslave", "", "1.0.0",
                       hostGetExtension, hostRequestRestart, hostRequestProcess, hostRequestCallback };
    ctx.expectedHost = &host;

    const clap_plugin_t* plug = factory->create_plugin (factory, &host, desc->id);
    if (!plug || !plug->init (plug))
    {
        std::fprintf (stderr, "FAIL: create/init failed for %s\n", desc->id);
        return false;
    }

    // 1. Verify CLAP_EXT_GUI
    const auto* gui = static_cast<const clap_plugin_gui_t*> (plug->get_extension (plug, CLAP_EXT_GUI));
    const char* api = nullptr;
    bool floating = true;
    uint32_t gw = 0, gh = 0;
    if (!gui || !gui->get_preferred_api (plug, &api, &floating) || floating || !api || !gui->get_size (plug, &gw, &gh) || gw < 1000 || gh < 640)
    {
        std::fprintf (stderr, "FAIL: invalid GUI config for %s (%ux%u)\n", desc->id, gw, gh);
        return false;
    }

    // 2. Verify CLAP_EXT_PARAMS
    const auto* params = static_cast<const clap_plugin_params_t*> (plug->get_extension (plug, CLAP_EXT_PARAMS));
    if (!params) return false;
    const uint32_t pCount = params->count (plug);
    std::set<std::string> modules;
    for (uint32_t i = 0; i < pCount; ++i)
    {
        clap_param_info_t info {};
        if (params->get_info (plug, i, &info))
            modules.insert (info.module);
    }

    // 3. Verify CLAP_EXT_STATE round-trip
    const auto* state = static_cast<const clap_plugin_state_t*> (plug->get_extension (plug, CLAP_EXT_STATE));
    MemStream ms;
    clap_ostream_t os { &ms, MemStream::write };
    if (!state || !state->save (plug, &os) || ms.data.size() < 12 || std::memcmp (ms.data.data(), "HDSD", 4) != 0)
    {
        std::fprintf (stderr, "FAIL: state save envelope invalid for %s\n", desc->id);
        return false;
    }
    clap_istream_t is { &ms, MemStream::read };
    if (!state->load (plug, &is))
    {
        std::fprintf (stderr, "FAIL: state load failed for %s\n", desc->id);
        return false;
    }

    // 4. Audio processing
    if (!plug->activate (plug, 48000.0, 32, 512) || !plug->start_processing (plug))
        return false;

    float inL[256] {}, inR[256] {}, outL[256] {}, outR[256] {};
    float* inPtrs[2] = { inL, inR };
    float* outPtrs[2] = { outL, outR };
    clap_audio_buffer_t inBuf { inPtrs, nullptr, 2, 0, 0 };
    clap_audio_buffer_t outBuf { outPtrs, nullptr, 2, 0, 0 };
    clap_input_events_t inEv { nullptr, emptyInSize, emptyInGet };
    clap_output_events_t outEv { &ctx, strictOutPush };

    for (int blk = 0; blk < 4; ++blk)
    {
        ctx.lastOutTime = 0;
        clap_process_t proc {};
        proc.steady_time = blk * 256;
        proc.frames_count = 256;
        proc.audio_inputs = &inBuf;
        proc.audio_inputs_count = 1;
        proc.audio_outputs = &outBuf;
        proc.audio_outputs_count = 1;
        proc.in_events = &inEv;
        proc.out_events = &outEv;
        plug->process (plug, &proc);
        for (int i = 0; i < 256; ++i)
        {
            if (!std::isfinite (outL[i]) || !std::isfinite (outR[i]))
                return false;
        }
    }

    // 5. Strict Preset Load stress test (exercises proxy host trampolines + deferred on_main_thread!) + UI render
    const auto* dbg = static_cast<const hdslave_desktop_debug_api_t*> (plug->get_extension (plug, "com.hdslave.desktop.debug/1"));
    int pPresets = 0;
    double renderMs = 0.0;
    if (dbg)
    {
        if (!dbg->ui_open (plug)) return false;
        pPresets = dbg->preset_count (plug);
        clap_event_note_t testNote {};
        testNote.header = { sizeof (testNote), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_ON, 0 };
        testNote.note_id = -1;
        testNote.port_index = 0;
        testNote.channel = 0;
        testNote.key = 48;
        testNote.velocity = 0.85;
        auto oneNoteSize = [] (const clap_input_events_t*) -> uint32_t { return 1; };
        auto oneNoteGet = [] (const clap_input_events_t* l, uint32_t) -> const clap_event_header_t* {
            return static_cast<const clap_event_header_t*> (l->ctx);
        };
        clap_input_events_t noteIn { &testNote.header, oneNoteSize, oneNoteGet };

        for (int pi = 0; pi < pPresets; ++pi)
        {
            if (!dbg->preset_load (plug, pi))
            {
                std::fprintf (stderr, "FAIL: preset_load(%d) failed for %s\n", pi, desc->id);
                return false;
            }
            if (plug->on_main_thread) plug->on_main_thread (plug);

            // Render 6 blocks with a note-on + subtle audio input to catch any NaN/Inf in every single preset!
            for (int blk = 0; blk < 6; ++blk)
            {
                for (int i = 0; i < 256; ++i) inL[i] = inR[i] = 0.1f * std::sin (float (i) * 0.05f);
                ctx.lastOutTime = 0;
                clap_process_t proc {};
                proc.steady_time = (pi * 6 + blk) * 256;
                proc.frames_count = 256;
                proc.audio_inputs = &inBuf;
                proc.audio_inputs_count = 1;
                proc.audio_outputs = &outBuf;
                proc.audio_outputs_count = 1;
                proc.in_events = (blk == 0) ? &noteIn : &inEv;
                proc.out_events = &outEv;
                plug->process (plug, &proc);
                for (int i = 0; i < 256; ++i)
                {
                    if (!std::isfinite (outL[i]) || !std::isfinite (outR[i]))
                    {
                        std::fprintf (stderr, "FAIL: non-finite audio on preset %d in %s\n", pi, desc->id);
                        return false;
                    }
                }
            }
        }
        if (pPresets > 0)
        {
            dbg->preset_load (plug, 0);
            if (plug->on_main_thread) plug->on_main_thread (plug);
        }

        // Exercise live screen click/drag + process block to prove SafeOutputEvents brackets every tellHost push
        dbg->ui_mouse (plug, 0, 200, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 1, 260, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 2, 260, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 0, 200, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 2, 200, 200, 0, 0, 0, 1);
        ctx.lastOutTime = 0;
        clap_process_t proc {};
        proc.steady_time = 1024;
        proc.frames_count = 256;
        proc.audio_inputs = &inBuf;
        proc.audio_inputs_count = 1;
        proc.audio_outputs = &outBuf;
        proc.audio_outputs_count = 1;
        proc.in_events = &inEv;
        proc.out_events = &outEv;
        plug->process (plug, &proc);
        if (plug->on_main_thread) plug->on_main_thread (plug);

        int pw = 0, ph = 0;
        const uint32_t* px = dbg->ui_render (plug, int (gw), int (gh), 1, &pw, &ph);
        if (!px || pw != int (gw) || ph != int (gh))
        {
            std::fprintf (stderr, "FAIL: ui_render failed for %s\n", desc->id);
            return false;
        }
        renderMs = dbg->ms_per_full_render (plug, int (gw), int (gh), 1);

        if (!snapDir.empty())
            writePpm (snapDir + "/" + baseName + ".ppm", px, pw, ph);

        dbg->ui_close (plug);
    }

    std::printf ("PASS  %-22s  gui=%s (%ux%u)  params=%3u  mods=%2zu  presets=%2d  render=%.1fms  rescans=%d\n",
                 desc->name, api, gw, gh, pCount, modules.size(), pPresets, renderMs, ctx.paramRescans);

    plug->stop_processing (plug);
    plug->deactivate (plug);
    plug->destroy (plug);
    entry->deinit();

#ifdef _WIN32
    FreeLibrary (lib);
#else
    dlclose (lib);
#endif
    return true;
}
} // namespace

int main (int argc, char** argv)
{
    std::string snapDir;
    std::vector<std::string> plugins;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp (argv[i], "--snap") == 0 && i + 1 < argc)
            snapDir = argv[++i];
        else
            plugins.push_back (argv[i]);
    }
    if (plugins.empty())
    {
        std::fprintf (stderr, "Usage: %s [--snap <dir>] <plugin1.clap> ...\n", argv[0]);
        return 1;
    }
    int failures = 0;
    for (const auto& p : plugins)
    {
        if (!testOnePlugin (p, snapDir))
            ++failures;
    }
    if (failures > 0)
    {
        std::fprintf (stderr, "%d plugin(s) failed.\n", failures);
        return 1;
    }
    std::printf ("All %zu plugins passed strict host, preset & UI tests!\n", plugins.size());
    return 0;
}
