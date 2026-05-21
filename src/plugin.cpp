// ─────────────────────────────────────────────────────────────────────────────
// plugin.cpp  –  DLL entry point and arcdps hook wiring
//
// arcdps TWO-STAGE INIT:
//   1. arcdps calls get_init_addr() — we set the ImGui context and return a
//      pointer to mod_init.
//   2. arcdps calls mod_init() — we fill g_exports and return &g_exports.
//
// arcdps TWO-STAGE RELEASE:
//   1. arcdps calls get_release_addr() — we return a pointer to mod_release.
//   2. arcdps calls mod_release() — we destroy the ImPlot context.
//
// Thread safety
// ─────────────
//  • get_init_addr / mod_init / get_release_addr / mod_release  → main thread
//  • cb_combat / cb_combat_local                                → arcdps network thread(s)
//  • cb_imgui / cb_options_*                                    → render thread
//
// CombatTracker::PushEvent() is the only cross-thread call; protected by mutex.
// ─────────────────────────────────────────────────────────────────────────────

#include "arcdps_api.h"
#include "combat_tracker.h"
#include "graph_window.h"

#include <imgui.h>
#include <implot.h>
#include <windows.h>

// ── Plugin identity ───────────────────────────────────────────────────────────

static constexpr uint32_t    PLUGIN_SIG   = 0xA4C6901F;
static constexpr const char* PLUGIN_NAME  = "arcdps Graph";
static constexpr const char* PLUGIN_BUILD = "1.0.0";

// ── Module-level singletons ───────────────────────────────────────────────────

static CombatTracker  g_tracker;
static GraphWindow    g_window;
static arcdps_exports g_exports{};

// ── ImPlot lifecycle flag ─────────────────────────────────────────────────────

static bool g_implot_ready = false;

// ── arcdps callbacks ──────────────────────────────────────────────────────────

// imgui  –  called every frame on the render thread, before ImGui::Render.
// not_charsel_or_loading == 0 on char-select / loading screens.
// hide_if_combat_or_ooc  == 0 when arcdps hides its UI during combat / OOC.
static void __cdecl cb_imgui(uint32_t not_charsel_or_loading,
                             uint32_t /*hide_if_combat_or_ooc*/)
{
    // Create the ImPlot context the first time we reach the render thread.
    // By this point arcdps's ImGuiContext is fully live and our shared context
    // pointer is valid.  We guard with a flag so it only runs once.
    if (!g_implot_ready)
    {
        ImPlot::CreateContext();
        g_implot_ready = true;
    }

    // Drain pending combat events into time buckets.
    g_tracker.DrainPending();

    // Draw the graph window.
    g_window.Draw(not_charsel_or_loading, g_tracker);
}

// combat  –  area events (squad + nearby enemies).
// Called on arcdps's internal thread; must be fast and thread-safe.
static void __cdecl cb_combat(cbtevent* ev, ag* src, ag* dst,
                               const char* /*skillname*/,
                               uint64_t /*id*/, uint64_t /*revision*/)
{
    g_tracker.PushEvent(ev, src, dst);
}

// combat_local  –  events involving only the local player and their pets.
static void __cdecl cb_combat_local(cbtevent* ev, ag* src, ag* dst,
                                     const char* /*skillname*/,
                                     uint64_t /*id*/, uint64_t /*revision*/)
{
    g_tracker.PushEvent(ev, src, dst);
}

// options_tab  –  called when arcdps draws the module's options tab.
static void __cdecl cb_options_tab()
{
    g_window.DrawOptionsPanel();
}

// options_windows  –  called for each "window" checkbox in Options > Windows.
static void __cdecl cb_options_windows(char* /*windowname*/)
{
    g_window.DrawOptionsCheckbox();
}

// ── mod_init  –  called by arcdps (via the pointer returned by get_init_addr) ─

static arcdps_exports* __cdecl mod_init()
{
    g_exports = {};
    g_exports.size           = sizeof(arcdps_exports);
    g_exports.sig            = PLUGIN_SIG;
    g_exports.imguivers      = IMGUI_VERSION_NUM;
    g_exports.out_name       = PLUGIN_NAME;
    g_exports.out_build      = PLUGIN_BUILD;
    g_exports.combat         = cb_combat;
    g_exports.combat_local   = cb_combat_local;
    g_exports.imgui          = cb_imgui;
    g_exports.options_tab    = cb_options_tab;
    g_exports.options_windows = cb_options_windows;
    // wnd_nofilter / wnd_filter left null — no raw WndProc access needed.
    return &g_exports;
}

// ── get_init_addr  –  called by arcdps once at DLL load ──────────────────────

extern "C" __declspec(dllexport)
void* __cdecl get_init_addr(
    char*    /*arcdps_version*/,
    void*    imguicontext,
    void*    /*id3dptr*/,
    HANDLE   /*arcdll*/,
    void*    mallocfn,
    void*    freefn,
    uint32_t /*imguiversion*/
)
{
    // Share arcdps's ImGui context so our widgets integrate seamlessly.
    ImGui::SetCurrentContext(static_cast<ImGuiContext*>(imguicontext));

    // Use arcdps's allocator so that every IM_NEW/IM_DELETE in our DLL
    // (including ImPlot's internal allocations) goes through the same heap
    // as arcdps's own ImGui allocations.  Without this, arcdps can end up
    // calling its own MemFree() on a pointer that came from our malloc(),
    // which corrupts the heap and produces a crash on the first rendered frame.
    if (mallocfn && freefn)
    {
        ImGui::SetAllocatorFunctions(
            reinterpret_cast<ImGuiMemAllocFunc>(mallocfn),
            reinterpret_cast<ImGuiMemFreeFunc>(freefn));
    }

    // ImPlot context is created on the first imgui frame (see cb_imgui above).
    // Do NOT create it here — the context is not fully live at this point.

    // Return the mod_init function pointer; arcdps calls it with no arguments.
    return reinterpret_cast<void*>(mod_init);
}

// ── mod_release  –  called by arcdps (via the pointer returned by get_release_addr) ─

static void __cdecl mod_release()
{
    if (g_implot_ready)
    {
        ImPlot::DestroyContext();
        g_implot_ready = false;
    }
    // CombatTracker and GraphWindow are stack-allocated globals; their
    // destructors run automatically after DllMain DLL_PROCESS_DETACH.
}

// ── get_release_addr  –  called by arcdps before unloading the DLL ───────────

extern "C" __declspec(dllexport)
void* __cdecl get_release_addr(uint32_t /*reason*/)
{
    // Return the mod_release function pointer; arcdps calls it with no arguments.
    return reinterpret_cast<void*>(mod_release);
}

// ── DLL entry point ───────────────────────────────────────────────────────────

BOOL APIENTRY DllMain(HMODULE /*hModule*/, DWORD reason, LPVOID /*reserved*/)
{
    switch (reason)
    {
    case DLL_PROCESS_ATTACH:
    case DLL_PROCESS_DETACH:
    case DLL_THREAD_ATTACH:
    case DLL_THREAD_DETACH:
        break;
    }
    return TRUE;
}
