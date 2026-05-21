#pragma once
// ─────────────────────────────────────────────────────────────────────────────
// graph_window.h  –  ImGui + ImPlot real-time graph window
// ─────────────────────────────────────────────────────────────────────────────

#include "combat_tracker.h"

class GraphWindow {
public:
    GraphWindow();
    ~GraphWindow() = default;

    // Draw the window.  Call from the arcdps imgui callback.
    // `not_charsel_or_loading` is passed through from arcdps (0 = hide UI).
    void Draw(uint32_t not_charsel_or_loading, CombatTracker& tracker);

    // Draw the arcdps Options > Windows checkbox for this window.
    void DrawOptionsCheckbox();

    // Draw settings in the arcdps Options panel.
    void DrawOptionsPanel();

    bool IsVisible() const { return visible_; }

private:
    void DrawDamagePlot  (const TraceSnapshot& snap);
    void DrawHealingPlot (const TraceSnapshot& snap);
    void DrawStatsBar    (const TraceSnapshot& snap);

    // Cached snapshot (rebuilt each frame)
    TraceSnapshot snapshot_;

    // ── Window state ──────────────────────────────────────────────────────────
    bool    visible_          = true;
    bool    first_draw_       = true;
    float   window_seconds_   = 30.0f;  // rolling time window for the plot
    bool    show_dmg_out_     = true;
    bool    show_dmg_in_      = true;
    bool    show_heal_out_    = true;
    bool    show_heal_in_     = true;
    bool    show_barrier_out_ = true;
    bool    lock_y_axis_      = false;
    float   y_max_override_   = 50000.0f;
    bool    paused_           = false;
    double  pause_offset_s_   = 0.0;    // snapshot time when paused
};
