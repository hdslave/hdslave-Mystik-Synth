// Included inside the CLAP implementation's private namespace.
uint32_t bankCount (const clap_plugin*) { return sp16::banks; }
bool getBank (const clap_plugin*, uint32_t index, clap_remote_controls_page* page)
{
    return page && sp16::bank (index, *page);
}
const clap_plugin_remote_controls remotes { bankCount, getBank };

void suggest (const Plugin& p)
{
    if (p.remote && p.remote->suggest_page)
        p.remote->suggest_page (p.host, 100 + p.panel.current());
}

void commitInput (Plugin& p, unsigned previous)
{
    auto& ui = p.panel;
    if (ui.current() != previous) suggest (p);
    if (ui.changed)
    {
        ui.changed = false;
        p.mainChanged.store (true, std::memory_order_release);
        if (ui.focus == ParamId::tune || ui.focus == ParamId::scale) textMoved (p, ui.focus);
    }
    const bool regenerate = ui.regen;
    const bool press = regenerate || ui.audition >= 0;
    if (press)
    {
        // The two actions may be coalesced, but expire independently.
        if (regenerate) p.pressedAt.store (steadyMs(), std::memory_order_release);
        else p.auditionAt.store (steadyMs(), std::memory_order_release);
        const uint64_t patch = uint64_t (p.loadSerial.load (std::memory_order_relaxed)) << 32;
        auto prior = p.panelPress.load (std::memory_order_relaxed);
        uint64_t next;
        do
        {
            const auto step = ui.audition >= 0 ? uint32_t (ui.audition + 1) << 1 : uint32_t (prior) & ~1u;
            next = patch | step | (prior & 1) | uint64_t (ui.regen);
        } while (! p.panelPress.compare_exchange_weak (prior, next, std::memory_order_release));
        ui.regen = false;
        ui.audition = -1;
    }
    if (ui.queue.pending)
    {
        ui.queue.pending = false;
        if (p.hostParams && p.hostParams->request_flush) p.hostParams->request_flush (p.host);
        if (p.host->request_process) p.host->request_process (p.host);
    }
    else if (press && p.host->request_process) p.host->request_process (p.host);
    if ((ui.queue.edited && ui.drag == sp16::Panel::Idle) || regenerate)
    {
        if (p.hostState && p.hostState->mark_dirty)
            p.hostState->mark_dirty (p.host);
        ui.queue.edited = false;
    }
    requestPaint (p);
}

[[gnu::cold]] void openPanel (const void* plugin, uint16_t width, uint16_t height)
{
    if (plugin == nullptr) return;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
    auto& ui = p.panel;
    if (!width || !height || width > sp16::width || height > sp16::height)
    {
        ui.visible.store (false, std::memory_order_release);
        ui.cancel();
        commitInput (p, ui.current()); // a drag's END goes to the host now
        ui.pixels.reset();
        return;
    }
    ui.cancel();
    commitInput (p, ui.current());
    ui.w = width;
    ui.h = height;
    ui.pixels.reset (new (std::nothrow) uint32_t[sp16::width * sp16::height]);
    if (!ui.pixels)
    {
        ui.visible.store (false, std::memory_order_release);
        ui.cancel();
        commitInput (p, ui.current());
        return;
    }
    ui.dirty = true;
    ui.visible.store (true, std::memory_order_release);
    suggest (p);
    requestPaint (p);
}

void closePanel (const void* plugin)
{
    if (plugin == nullptr) return;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
    auto& ui = p.panel;
    ui.visible.store (false, std::memory_order_release);
    ui.cancel();
    commitInput (p, ui.current());
    ui.pixels.reset();
}

bool panelTouch (const void* plugin, int32_t phase, int32_t x, int32_t y)
{
    if (plugin == nullptr) return false;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
    const auto before = p.panel.current();
    if (! p.panel.touch (phase, x, y)) return false;
    commitInput (p, before);
    return true;
}
bool panelTurn (const void* plugin, int32_t delta)
{
    if (plugin == nullptr) return false;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
    const auto before = p.panel.current();
    if (! p.panel.turn (delta)) return false;
    commitInput (p, before);
    return true;
}
bool panelPush (const void* plugin)
{
    if (plugin == nullptr) return false;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
    if (! p.panel.pixels) return false;
    p.panel.audition = p.panel.step;
    commitInput (p, p.panel.current());
    return true;
}

uint32_t renderPanel (const void* plugin, const sixteen_screen_surface_t* s, bool force,
                      sixteen_screen_rect_t* dirty, uint32_t count)
{
    if (plugin == nullptr || ! s || s->struct_size < sizeof (*s) || s->version < SIXTEEN_SCREEN_VERSION) return 0;
    return of (static_cast<const clap_plugin*> (plugin)).panel.paint (*s, force, dirty, count);
}
const sixteen_plugin_screen_t v2 {
    sizeof (sixteen_plugin_screen_t), SIXTEEN_SCREEN_VERSION,
    [] (const void*, uint16_t* w, uint16_t* h) {
        if (! w || ! h) return false;
        *w = sp16::width;
        *h = sp16::height;
        return true;
    },
    openPanel, closePanel, renderPanel, panelTouch, panelTurn, panelPush
};

bool legacyRender (const void* plugin, const sixteen_screen_surface_v1_t* f, bool force)
{
    if (! f) return false;
    const sixteen_screen_surface_t s { sizeof (s), SIXTEEN_SCREEN_VERSION, f->pixels, f->width, f->height,
                                       f->stride, 0, f->now_ms };
    sixteen_screen_rect_t r {};
    return renderPanel (plugin, &s, force, &r, 1) != 0;
}
bool legacyKnobs (const void* plugin, uint32_t* ids, char* title)
{
    if (plugin == nullptr || ids == nullptr || title == nullptr) return false;
    clap_remote_controls_page r {};
    if (! sp16::bank (of (static_cast<const clap_plugin*> (plugin)).panel.current(), r)) return false;
    std::copy_n (r.param_ids, 6, ids);
    std::snprintf (title, SIXTEEN_SCREEN_V1_TAB_NAME_SIZE, "%.23s", r.page_name);
    return true;
}
const sixteen_plugin_screen_v1_t v1 {
    [] (const void* p) { openPanel (p, sp16::width, sp16::height); },
    closePanel, legacyRender, panelTouch, panelTurn, panelPush, legacyKnobs
};
