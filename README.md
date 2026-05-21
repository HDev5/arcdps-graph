# arcdps Graph

A real-time **damage & healing graph** extension for [arcdps](https://www.deltaconnected.com/arcdps/), the Guild Wars 2 combat overlay.

Instead of arcdps's raw numbers, this plugin renders scrolling **line charts** of:

| Trace | Colour | Description |
|---|---|---|
| Dmg Out | red | Outgoing strike + condition damage per second |
| Dmg In | orange | Incoming damage received per second |
| HPS Out | green | Outgoing healing per second |
| HPS In | blue | Incoming healing received per second |
| Barrier | purple | Barrier applied per second |

---

## Requirements

| Tool | Notes |
|---|---|
| **CMake ≥ 3.20** | [cmake.org](https://cmake.org/) |
| **MSVC 2019+** (recommended) or **MinGW-w64** | Target: Windows x64 |
| **Git** | Required by CMake `FetchContent` to clone ImGui & ImPlot |
| **arcdps** | Installed and working in Guild Wars 2 |

> **ImGui version note** — CMakeLists.txt fetches ImGui `v1.90.4` by default.
> arcdps bundles a specific ImGui build; if you see assertion failures on load,
> check the [arcdps changelog](https://www.deltaconnected.com/arcdps/) for the
> current bundled version and update `GIT_TAG` in `CMakeLists.txt` accordingly.

---

## Building

```bat
# Clone / download this repo, then:
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

The output file is `build/Release/arcdps_graph.dll` (MSVC) or
`build/arcdps_graph.dll` (MinGW).

### Cross-compiling from Linux (MinGW)

```bash
cmake -B build \
      -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake \
      -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

---

## Installation

1. Build `arcdps_graph.dll` as described above.
2. Copy it into the same folder as `arcdps.dll` — typically:

   ```
   C:\Program Files\Guild Wars 2\bin64\
   ```

3. Launch Guild Wars 2. The **arcdps Graph** window appears automatically.

---

## Usage

### Window controls

| Control | Action |
|---|---|
| **15s / 30s / 60s / 120s / Full** buttons | Sets the rolling time window shown on the X axis |
| **Pause / Resume** | Freezes the graph for inspection; data keeps accumulating in the background |
| Hover over either plot | Shows a tooltip with exact per-second values at that timestamp |

### arcdps Options panel

Open arcdps Options (`Alt+Shift+T` by default) → scroll to **arcdps Graph**:

- Toggle individual traces on/off (useful on busy fights)
- Lock the Y axis to a fixed maximum
- Customise trace colours

The **Options → Windows** list contains a checkbox to show/hide the window.

---

## How it works

```
arcdps combat callback  ──push──►  CombatTracker (mutex-guarded queue)
                                          │
                               render thread: DrainPending()
                                          │
                               fold into 250 ms time buckets
                                          │
                               BuildSnapshot() → float arrays
                                          │
                               GraphWindow::Draw()
                                          │
                               ImPlot::PlotLine / PlotShaded
```

Events are bucketed at 250 ms resolution and smoothed with a 3-tap box filter
(±1 bucket) before display — enough to eliminate single-spike noise while keeping
the latency under one second.

### A note on healing data

arcdps exposes healing via two paths:

1. **Negative-value physical events** — caught natively by this plugin.
2. **Arcdps healing extras** (`arcdps_healing_stats.dll`) — a separate community
   extension that hooks deeper into the game client. For comprehensive HPS data,
   install it alongside this plugin; the graph will benefit automatically because
   it reads the same combat event stream.

---

## Extending

The design is intentionally layered:

- **`CombatTracker`** — owns all time-series data; add new fields to `Bucket` and
  `TraceSnapshot` to track additional metrics (e.g. boon uptime, barrier received).
- **`GraphWindow`** — pure rendering; add a new `ImPlot::PlotLine` call inside
  `DrawDamagePlot` or `DrawHealingPlot`, or add a third subplot.
- **`plugin.cpp`** — thin glue; rarely needs changes.

---

## Licence

MIT — do whatever you want, attribution appreciated.
