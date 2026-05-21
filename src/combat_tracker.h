#pragma once
// ─────────────────────────────────────────────────────────────────────────────
// combat_tracker.h  –  Thread-safe combat event ingestion and time-series store
//
// arcdps delivers combat callbacks on its own thread(s).  The ImGui rendering
// callback runs on the game's render thread.  CombatTracker bridges those two
// worlds with a pending-event queue guarded by a mutex and a drain step called
// once per frame from the render thread before drawing.
//
// Time model
// ──────────
//  • Fight time is measured from the first LOGSTART event (server unix ms).
//  • Incoming events are bucketed into BUCKET_MS-wide bins.
//  • The bucket store is a rolling deque capped at MAX_HISTORY_S seconds.
//  • At render time we compute per-second rates by summing the two adjacent
//    buckets that straddle each integer second boundary (simple box filter).
// ─────────────────────────────────────────────────────────────────────────────

#include <cstdint>
#include <deque>
#include <mutex>
#include <vector>
#include <atomic>

#include "arcdps_api.h"

// ── Constants ─────────────────────────────────────────────────────────────────

static constexpr uint32_t BUCKET_MS       = 250;    // resolution of each bin
static constexpr uint32_t MAX_HISTORY_S   = 120;    // seconds of rolling history
static constexpr uint32_t MAX_BUCKETS     = (MAX_HISTORY_S * 1000) / BUCKET_MS;

// ── Per-bucket sample ─────────────────────────────────────────────────────────

struct Bucket {
    double   time_s        = 0.0;  // bucket start time, seconds since fight start
    int64_t  dmg_out       = 0;    // outgoing strike + condition damage
    int64_t  dmg_in        = 0;    // incoming strike + condition damage
    int64_t  heal_out      = 0;    // outgoing healing
    int64_t  heal_in       = 0;    // incoming healing received by local player
    int64_t  barrier_out   = 0;    // barrier applied by local player
    int64_t  barrier_in    = 0;    // barrier received by local player
};

// ── Plottable time-series snapshot ───────────────────────────────────────────
//
// Produced by CombatTracker::BuildSnapshot() — a contiguous array ready for
// ImPlot::PlotLine().  All vectors are the same length.

struct TraceSnapshot {
    std::vector<double> time_s;       // X axis (seconds since fight start)
    std::vector<double> dps_out;      // outgoing damage per second (smoothed)
    std::vector<double> dps_in;       // incoming damage per second
    std::vector<double> hps_out;      // outgoing healing per second
    std::vector<double> hps_in;       // incoming healing per second
    std::vector<double> bps_out;      // barrier application per second
    double              fight_time_s  = 0.0; // elapsed since fight start
    bool                in_combat     = false;
};

// ── Raw pending event (copied cheaply off the callback thread) ────────────────

struct PendingEvent {
    cbtevent ev;          // full copy
    uint64_t src_id;      // ag::id
    uint64_t dst_id;
    uint32_t src_self;    // 1 if source is local player
    uint32_t dst_self;    // 1 if destination is local player
    uint8_t  src_iff;     // IFF of source relative to local player
};

// ── CombatTracker ─────────────────────────────────────────────────────────────

class CombatTracker {
public:
    CombatTracker();
    ~CombatTracker() = default;

    // ── Called from arcdps combat/combat_local callbacks (any thread) ─────────

    // Submit a raw arcdps event for deferred processing.
    void PushEvent(const cbtevent* ev, const ag* src, const ag* dst);

    // Notify the tracker of the local player's agent id (from POINTOFVIEW event).
    void SetLocalAgent(uint64_t agent_id);

    // ── Called from the ImGui render callback (render thread) ─────────────────

    // Drain the pending queue and fold events into time buckets.
    // Must be called once per frame before BuildSnapshot().
    void DrainPending();

    // Reset all state (new fight / log start).
    void Reset(uint64_t server_time_ms);

    // Build a plottable snapshot of the last `window_s` seconds.
    // Pass window_s <= 0 to include the full fight history.
    TraceSnapshot BuildSnapshot(double window_s = 30.0) const;

    // Current fight elapsed time in seconds (0 if not in combat).
    double FightTimeSeconds() const;

    bool IsInCombat() const { return in_combat_.load(std::memory_order_relaxed); }

private:
    // Internal helpers (render thread only after DrainPending)
    Bucket& BucketForTime(uint64_t server_ms);
    void    TrimHistory();
    double  ServerMsToFightS(uint64_t server_ms) const;

    // ── Shared state (mutex protected) ────────────────────────────────────────
    mutable std::mutex      pending_mutex_;
    std::vector<PendingEvent> pending_;          // events waiting to be drained

    // ── Render-thread-only state ───────────────────────────────────────────────
    std::deque<Bucket>   buckets_;               // ordered oldest → newest
    uint64_t             fight_start_ms_  = 0;   // server unix ms
    uint64_t             last_event_ms_   = 0;

    // ── Atomics (safe to read from any thread) ─────────────────────────────────
    std::atomic<uint64_t> local_agent_id_{ 0 };
    std::atomic<bool>     in_combat_     { false };
};
