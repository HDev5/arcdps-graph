// ─────────────────────────────────────────────────────────────────────────────
// graph_window.cpp  –  ImGui + ImPlot real-time graph window
// ─────────────────────────────────────────────────────────────────────────────

#include "graph_window.h"

#include <imgui.h>
#include <implot.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

// ── Colour palette (RGBA 0xAABBGGRR in ImGui, but ImPlot takes ImVec4) ────────

static ImVec4 COL_DMG_OUT  { 0.96f, 0.36f, 0.26f, 1.0f };  // warm red
static ImVec4 COL_DMG_IN   { 0.98f, 0.60f, 0.20f, 1.0f };  // orange
static ImVec4 COL_HEAL_OUT { 0.28f, 0.86f, 0.49f, 1.0f };  // green
static ImVec4 COL_HEAL_IN  { 0.20f, 0.70f, 0.96f, 1.0f };  // sky blue
static ImVec4 COL_BARRIER  { 0.74f, 0.56f, 0.98f, 1.0f };  // purple

// ── Helper: format large numbers (e.g. 12345 → "12.3k") ─────────────────────

static void FormatK(char* buf, size_t sz, double v)
{
    if (v >= 1e6)
        snprintf(buf, sz, "%.2fM", v / 1e6);
    else if (v >= 1e3)
        snprintf(buf, sz, "%.1fk", v / 1e3);
    else
        snprintf(buf, sz, "%.0f", v);
}

// ── Constructor ───────────────────────────────────────────────────────────────

GraphWindow::GraphWindow() = default;

// ── Draw ──────────────────────────────────────────────────────────────────────

void GraphWindow::Draw(uint32_t not_charsel_or_loading, CombatTracker& tracker)
{
    // Safety: bail if either context isn't live yet.
    if (!ImGui::GetCurrentContext()) return;
    if (!ImPlot::GetCurrentContext()) return;

    // arcdps passes 0 while on the character select screen or loading screen.
    if (!not_charsel_or_loading) return;
    if (!visible_) return;

    // Rebuild the snapshot from the tracker (render thread only).
    if (!paused_)
        snapshot_ = tracker.BuildSnapshot(static_cast<double>(window_seconds_));

    // ── Window setup ─────────────────────────────────────────────────────────
    ImGui::SetNextWindowSize(ImVec2(600, 420), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(300, 200), ImVec2(2000, 2000));

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar
                           | ImGuiWindowFlags_NoScrollWithMouse;

    if (!ImGui::Begin("arcdps Graph##arcgraph", &visible_, flags))
    {
        ImGui::End();
        return;
    }
    first_draw_ = false;

    // ── Toolbar ───────────────────────────────────────────────────────────────
    {
        // Time window selector
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Window");
        ImGui::SameLine();

        const float btw = 40.0f;
        auto tw_btn = [&](const char* label, float val)
        {
            bool active = (window_seconds_ == val);
            if (active) ImGui::PushStyleColor(ImGuiCol_Button,
                                              ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            if (ImGui::Button(label, ImVec2(btw, 0)))
                window_seconds_ = val;
            if (active) ImGui::PopStyleColor();
            ImGui::SameLine();
        };
        tw_btn("15s",  15.0f);
        tw_btn("30s",  30.0f);
        tw_btn("60s",  60.0f);
        tw_btn("120s", 120.0f);

        // Full fight
        {
            bool active = (window_seconds_ <= 0.0f);
            if (active) ImGui::PushStyleColor(ImGuiCol_Button,
                                              ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            if (ImGui::Button("Full", ImVec2(btw, 0)))
                window_seconds_ = -1.0f;
            if (active) ImGui::PopStyleColor();
        }

        ImGui::SameLine(0, 16);

        // Pause / Resume
        if (ImGui::Button(paused_ ? "Resume" : " Pause ", ImVec2(60, 0)))
            paused_ = !paused_;

        ImGui::SameLine(0, 16);

        // In-combat indicator
        if (snapshot_.in_combat)
        {
            ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.3f, 1.0f), "[IN COMBAT]");
        }
        else
        {
            ImGui::TextDisabled("[OUT OF COMBAT]");
        }

        ImGui::SameLine();
        // Fight timer (right-aligned)
        char timer_buf[32];
        const double ft = snapshot_.fight_time_s;
        snprintf(timer_buf, sizeof(timer_buf), "%02d:%05.2f",
                 static_cast<int>(ft) / 60,
                 std::fmod(ft, 60.0));
        float tw = ImGui::CalcTextSize(timer_buf).x;
        ImGui::SetCursorPosX(ImGui::GetContentRegionMax().x - tw);
        ImGui::TextUnformatted(timer_buf);
    }

    ImGui::Spacing();

    // ── Stats bar (peak / average numbers) ───────────────────────────────────
    DrawStatsBar(snapshot_);

    ImGui::Spacing();

    // ── Plots ─────────────────────────────────────────────────────────────────
    // DrawDamagePlot takes 60% of the remaining height (or all of it if no
    // healing traces are visible); DrawHealingPlot consumes whatever is left.
    const bool show_heal = show_heal_out_ || show_heal_in_ || show_barrier_out_;

    DrawDamagePlot(snapshot_);

    if (show_heal)
    {
        ImGui::Spacing();
        DrawHealingPlot(snapshot_);
    }

    ImGui::End();
}

// ── Stats bar ─────────────────────────────────────────────────────────────────

void GraphWindow::DrawStatsBar(const TraceSnapshot& snap)
{
    if (snap.dps_out.empty()) return;

    auto peak = [](const std::vector<double>& v) -> double {
        if (v.empty()) return 0.0;
        return *std::max_element(v.begin(), v.end());
    };
    auto avg = [](const std::vector<double>& v) -> double {
        if (v.empty()) return 0.0;
        double s = 0.0;
        for (double x : v) s += x;
        return s / v.size();
    };

    char buf[32];

    ImGui::PushStyleColor(ImGuiCol_Text, COL_DMG_OUT);
    ImGui::TextUnformatted("DMG Out");
    ImGui::PopStyleColor();
    ImGui::SameLine(0, 4);
    FormatK(buf, sizeof(buf), avg(snap.dps_out));
    ImGui::Text("avg %s", buf);
    ImGui::SameLine(0, 4);
    FormatK(buf, sizeof(buf), peak(snap.dps_out));
    ImGui::Text("pk %s", buf);

    ImGui::SameLine(0, 20);

    ImGui::PushStyleColor(ImGuiCol_Text, COL_DMG_IN);
    ImGui::TextUnformatted("DMG In");
    ImGui::PopStyleColor();
    ImGui::SameLine(0, 4);
    FormatK(buf, sizeof(buf), avg(snap.dps_in));
    ImGui::Text("avg %s", buf);
    ImGui::SameLine(0, 4);
    FormatK(buf, sizeof(buf), peak(snap.dps_in));
    ImGui::Text("pk %s", buf);

    if (!snap.hps_out.empty())
    {
        ImGui::SameLine(0, 20);
        ImGui::PushStyleColor(ImGuiCol_Text, COL_HEAL_OUT);
        ImGui::TextUnformatted("HPS");
        ImGui::PopStyleColor();
        ImGui::SameLine(0, 4);
        FormatK(buf, sizeof(buf), avg(snap.hps_out));
        ImGui::Text("avg %s", buf);
    }
}

// ── Damage plot ───────────────────────────────────────────────────────────────

void GraphWindow::DrawDamagePlot(const TraceSnapshot& snap)
{
    const float avail_h = ImGui::GetContentRegionAvail().y;
    if (avail_h <= 4.0f) return;   // window too small to draw anything
    const float plot_h = avail_h
                       * ((show_heal_out_ || show_heal_in_ || show_barrier_out_) ? 0.60f : 1.0f);

    // X-axis limits: always show the most recent `window_seconds_` of data.
    const double x_max = snap.fight_time_s > 0.0 ? snap.fight_time_s : 1.0;
    const double x_min = window_seconds_ > 0.0
                       ? std::max(0.0, x_max - window_seconds_)
                       : 0.0;

    ImPlot::PushStyleVar(ImPlotStyleVar_PlotPadding, ImVec2(6, 6));

    if (ImPlot::BeginPlot("##dmg_plot", ImVec2(-1, plot_h),
                          ImPlotFlags_NoTitle | ImPlotFlags_NoMouseText))
    {
        ImPlot::SetupAxes("Time (s)", "DPS",
                          ImPlotAxisFlags_None,
                          lock_y_axis_ ? ImPlotAxisFlags_None : ImPlotAxisFlags_AutoFit);
        ImPlot::SetupAxisLimits(ImAxis_X1, x_min, x_max, ImGuiCond_Always);

        if (lock_y_axis_)
            ImPlot::SetupAxisLimits(ImAxis_Y1, 0.0, y_max_override_, ImGuiCond_Always);

        const int  n  = static_cast<int>(snap.time_s.size());
        const double* xs = snap.time_s.empty() ? nullptr : snap.time_s.data();

        if (n > 0)
        {
            if (show_dmg_out_)
            {
                ImPlotSpec spec;
                spec.LineColor = COL_DMG_OUT;
                spec.LineWeight = 2.0f;
                spec.FillColor = COL_DMG_OUT;
                spec.FillAlpha = 0.12f;
                spec.Flags = static_cast<ImPlotItemFlags>(ImPlotLineFlags_Shaded);
                ImPlot::PlotLine("Dmg Out", xs, snap.dps_out.data(), n, spec);
            }

            if (show_dmg_in_)
            {
                ImPlotSpec spec;
                spec.LineColor = COL_DMG_IN;
                spec.LineWeight = 2.0f;
                spec.FillColor = COL_DMG_IN;
                spec.FillAlpha = 0.10f;
                spec.Flags = static_cast<ImPlotItemFlags>(ImPlotLineFlags_Shaded);
                ImPlot::PlotLine("Dmg In", xs, snap.dps_in.data(), n, spec);
            }
        }

        // Legend tooltip on hover
        if (ImPlot::IsPlotHovered())
        {
            ImPlotPoint mouse = ImPlot::GetPlotMousePos();
            // Snap to nearest sample
            if (n > 1 && mouse.x >= xs[0] && mouse.x <= xs[n - 1])
            {
                // Binary search for nearest index
                int lo = 0, hi = n - 1;
                while (lo < hi)
                {
                    int mid = (lo + hi) / 2;
                    if (snap.time_s[mid] < mouse.x) lo = mid + 1;
                    else hi = mid;
                }
                const int idx = lo;

                ImGui::BeginTooltip();
                ImGui::Text("t = %.2fs", snap.time_s[idx]);

                char buf[32];
                ImGui::PushStyleColor(ImGuiCol_Text, COL_DMG_OUT);
                FormatK(buf, sizeof(buf), snap.dps_out[idx]);
                ImGui::Text("Dmg Out : %s/s", buf);
                ImGui::PopStyleColor();

                ImGui::PushStyleColor(ImGuiCol_Text, COL_DMG_IN);
                FormatK(buf, sizeof(buf), snap.dps_in[idx]);
                ImGui::Text("Dmg In  : %s/s", buf);
                ImGui::PopStyleColor();

                ImGui::EndTooltip();

                // Crosshair
                // DragLineX needs a mutable double — copy from the const snapshot.
                double crosshair_x = snap.time_s[idx];
                ImPlot::DragLineX(0, &crosshair_x, ImVec4(1, 1, 1, 0.4f), 1.0f,
                                  ImPlotDragToolFlags_NoInputs);
            }
        }

        ImPlot::EndPlot();
    }

    ImPlot::PopStyleVar();
}

// ── Healing / barrier plot ────────────────────────────────────────────────────

void GraphWindow::DrawHealingPlot(const TraceSnapshot& snap)
{
    const float plot_h = ImGui::GetContentRegionAvail().y;
    if (plot_h <= 4.0f) return;

    const double x_max = snap.fight_time_s > 0.0 ? snap.fight_time_s : 1.0;
    const double x_min = window_seconds_ > 0.0
                       ? std::max(0.0, x_max - window_seconds_)
                       : 0.0;

    ImPlot::PushStyleVar(ImPlotStyleVar_PlotPadding, ImVec2(6, 6));

    if (ImPlot::BeginPlot("##heal_plot", ImVec2(-1, plot_h),
                          ImPlotFlags_NoTitle | ImPlotFlags_NoMouseText))
    {
        ImPlot::SetupAxes("Time (s)", "HPS",
                          ImPlotAxisFlags_None,
                          ImPlotAxisFlags_AutoFit);
        ImPlot::SetupAxisLimits(ImAxis_X1, x_min, x_max, ImGuiCond_Always);

        const int  n  = static_cast<int>(snap.time_s.size());
        const double* xs = snap.time_s.empty() ? nullptr : snap.time_s.data();

        if (n > 0)
        {
            if (show_heal_out_)
            {
                ImPlotSpec spec;
                spec.LineColor = COL_HEAL_OUT;
                spec.LineWeight = 2.0f;
                spec.FillColor = COL_HEAL_OUT;
                spec.FillAlpha = 0.12f;
                spec.Flags = static_cast<ImPlotItemFlags>(ImPlotLineFlags_Shaded);
                ImPlot::PlotLine("HPS Out", xs, snap.hps_out.data(), n, spec);
            }

            if (show_heal_in_)
            {
                ImPlotSpec spec;
                spec.LineColor = COL_HEAL_IN;
                spec.LineWeight = 2.0f;
                spec.FillColor = COL_HEAL_IN;
                spec.FillAlpha = 0.10f;
                spec.Flags = static_cast<ImPlotItemFlags>(ImPlotLineFlags_Shaded);
                ImPlot::PlotLine("HPS In", xs, snap.hps_in.data(), n, spec);
            }

            if (show_barrier_out_)
            {
                ImPlotSpec spec;
                spec.LineColor = COL_BARRIER;
                spec.LineWeight = 1.5f;
                ImPlot::PlotLine("Barrier Out", xs, snap.bps_out.data(), n, spec);
            }
        }

        // Tooltip
        if (ImPlot::IsPlotHovered() && n > 1)
        {
            ImPlotPoint mouse = ImPlot::GetPlotMousePos();
            if (mouse.x >= xs[0] && mouse.x <= xs[n - 1])
            {
                int lo = 0, hi = n - 1;
                while (lo < hi) {
                    int mid = (lo + hi) / 2;
                    if (snap.time_s[mid] < mouse.x) lo = mid + 1;
                    else hi = mid;
                }
                const int idx = lo;

                ImGui::BeginTooltip();
                ImGui::Text("t = %.2fs", snap.time_s[idx]);
                char buf[32];

                ImGui::PushStyleColor(ImGuiCol_Text, COL_HEAL_OUT);
                FormatK(buf, sizeof(buf), snap.hps_out[idx]);
                ImGui::Text("HPS Out    : %s/s", buf);
                ImGui::PopStyleColor();

                ImGui::PushStyleColor(ImGuiCol_Text, COL_HEAL_IN);
                FormatK(buf, sizeof(buf), snap.hps_in[idx]);
                ImGui::Text("HPS In     : %s/s", buf);
                ImGui::PopStyleColor();

                ImGui::PushStyleColor(ImGuiCol_Text, COL_BARRIER);
                FormatK(buf, sizeof(buf), snap.bps_out[idx]);
                ImGui::Text("Barrier Out: %s/s", buf);
                ImGui::PopStyleColor();

                ImGui::EndTooltip();
            }
        }

        ImPlot::EndPlot();
    }

    ImPlot::PopStyleVar();
}

// ── arcdps Options integration ────────────────────────────────────────────────

void GraphWindow::DrawOptionsCheckbox()
{
    ImGui::Checkbox("arcdps Graph##vis", &visible_);
}

void GraphWindow::DrawOptionsPanel()
{
    if (!ImGui::CollapsingHeader("arcdps Graph")) return;

    ImGui::Indent();

    ImGui::SeparatorText("Visible traces");
    ImGui::Checkbox("Outgoing damage",  &show_dmg_out_);
    ImGui::Checkbox("Incoming damage",  &show_dmg_in_);
    ImGui::Checkbox("Outgoing healing", &show_heal_out_);
    ImGui::Checkbox("Incoming healing", &show_heal_in_);
    ImGui::Checkbox("Barrier out",      &show_barrier_out_);

    ImGui::SeparatorText("Y-axis");
    ImGui::Checkbox("Lock Y-axis", &lock_y_axis_);
    if (lock_y_axis_)
    {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(100.0f);
        ImGui::DragFloat("Max##ymax", &y_max_override_,
                         500.0f, 1000.0f, 5000000.0f, "%.0f");
    }

    ImGui::SeparatorText("Colours");
    ImGui::ColorEdit4("Dmg Out##col",  reinterpret_cast<float*>(&COL_DMG_OUT),
                      ImGuiColorEditFlags_NoInputs);
    ImGui::SameLine();
    ImGui::ColorEdit4("Dmg In##col",   reinterpret_cast<float*>(&COL_DMG_IN),
                      ImGuiColorEditFlags_NoInputs);
    ImGui::ColorEdit4("Heal Out##col", reinterpret_cast<float*>(&COL_HEAL_OUT),
                      ImGuiColorEditFlags_NoInputs);
    ImGui::SameLine();
    ImGui::ColorEdit4("Heal In##col",  reinterpret_cast<float*>(&COL_HEAL_IN),
                      ImGuiColorEditFlags_NoInputs);
    ImGui::ColorEdit4("Barrier##col",  reinterpret_cast<float*>(&COL_BARRIER),
                      ImGuiColorEditFlags_NoInputs);

    ImGui::Unindent();
}
