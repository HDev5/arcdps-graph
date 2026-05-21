// ─────────────────────────────────────────────────────────────────────────────
// combat_tracker.cpp
// ─────────────────────────────────────────────────────────────────────────────

#include "combat_tracker.h"

#include <algorithm>
#include <cassert>
#include <cmath>

// ── Constructor ───────────────────────────────────────────────────────────────

CombatTracker::CombatTracker()
{
    pending_.reserve(256);
}

// ── Public: any-thread interface ──────────────────────────────────────────────

void CombatTracker::SetLocalAgent(uint64_t agent_id)
{
    local_agent_id_.store(agent_id, std::memory_order_relaxed);
}

void CombatTracker::PushEvent(const cbtevent* ev, const ag* src, const ag* dst)
{
    if (!ev) return;  // null ev = new-agent notification, not a combat event

    PendingEvent pe{};
    pe.ev       = *ev;
    pe.src_id   = src ? src->id   : 0;
    pe.dst_id   = dst ? dst->id   : 0;
    pe.src_self = src ? src->self : 0;
    pe.dst_self = dst ? dst->self : 0;
    pe.src_iff  = ev->iff;

    {
        std::lock_guard<std::mutex> lk(pending_mutex_);
        pending_.push_back(pe);
    }
}

// ── Public: render-thread interface ──────────────────────────────────────────

void CombatTracker::Reset(uint64_t server_time_ms)
{
    buckets_.clear();
    fight_start_ms_ = server_time_ms;
    last_event_ms_  = server_time_ms;
    in_combat_.store(true, std::memory_order_relaxed);
}

void CombatTracker::DrainPending()
{
    // Swap out the shared vector under minimal lock time.
    std::vector<PendingEvent> local_batch;
    {
        std::lock_guard<std::mutex> lk(pending_mutex_);
        local_batch.swap(pending_);
    }

    const uint64_t self_id = local_agent_id_.load(std::memory_order_relaxed);

    for (const auto& pe : local_batch)
    {
        const cbtevent& ev = pe.ev;

        // ── State-change events ──────────────────────────────────────────────
        if (ev.is_statechange)
        {
            switch (static_cast<StateChange>(ev.is_statechange))
            {
            case STATECHANGE_LOGSTART:
                // ev.value = server unix time (seconds); ev.time = ms timestamp
                Reset(ev.time);
                break;

            case STATECHANGE_LOGEND:
                in_combat_.store(false, std::memory_order_relaxed);
                break;

            case STATECHANGE_POINTOFVIEW:
                // src_agent carries the local player's persistent agent id
                SetLocalAgent(ev.src_agent);
                break;

            case STATECHANGE_ENTERCOMBAT:
                if (pe.src_self || pe.src_id == self_id)
                    in_combat_.store(true, std::memory_order_relaxed);
                break;

            case STATECHANGE_EXITCOMBAT:
                // Only flip out-of-combat when the local player exits.
                if (pe.src_self || pe.src_id == self_id)
                    in_combat_.store(false, std::memory_order_relaxed);
                break;

            default:
                break;
            }
            continue;  // state events carry no damage/heal values
        }

        // Ignore activation and buffremove bookkeeping events.
        if (ev.is_activation || ev.is_buffremove) continue;

        // We need a valid fight-start time to bucket events.
        if (fight_start_ms_ == 0) continue;

        // Sanity: ignore events with implausibly old timestamps.
        if (ev.time < fight_start_ms_) continue;

        Bucket& b = BucketForTime(ev.time);
        last_event_ms_ = std::max(last_event_ms_, ev.time);

        // ── Damage events ────────────────────────────────────────────────────
        //
        // arcdps delivers two flavours of damage:
        //   buff == 0 : physical (strike) damage  → ev.value
        //   buff == 1 : condition / buff damage   → ev.buff_dmg
        //
        // result == RESULT_BLOCK / EVADE / ABSORB / BLIND means no damage landed;
        // ev.value is still set to the evaded amount so we skip it.

        const bool is_physical   = (ev.buff == 0);
        const bool is_condition  = (ev.buff == 1) && (ev.is_buffremove == 0);
        const bool hit_landed    = is_physical
                                 ? (ev.result != RESULT_BLOCK &&
                                    ev.result != RESULT_EVADE &&
                                    ev.result != RESULT_ABSORB &&
                                    ev.result != RESULT_BLIND)
                                 : true;

        if (is_physical && hit_landed)
        {
            const int32_t dmg = ev.value;
            if (dmg > 0)
            {
                // Outgoing: local player (or their minions) → enemy
                if ((pe.src_self || pe.src_id == self_id) &&
                    (pe.src_iff == IFF_FRIEND || pe.src_id == self_id) &&
                    ev.iff == IFF_FOE)
                {
                    b.dmg_out += dmg;
                }
                // Incoming: enemy → local player
                else if ((pe.dst_self || pe.dst_id == self_id) && ev.iff == IFF_FOE)
                {
                    b.dmg_in += dmg;
                }
            }
            // dmg <= 0 falls through to healing check below
        }
        else if (is_condition && ev.buff_dmg > 0)
        {
            if ((pe.src_self || pe.src_id == self_id) && ev.iff == IFF_FOE)
                b.dmg_out += ev.buff_dmg;
            else if ((pe.dst_self || pe.dst_id == self_id) && ev.iff == IFF_FOE)
                b.dmg_in  += ev.buff_dmg;
        }

        // ── Healing events ───────────────────────────────────────────────────
        //
        // arcdps encodes healing as physical events with a negative value,
        // or via specific skill ids.  The most reliable signal is ev.value < 0
        // on a buff==0 event targeting an ally.
        //
        // NOTE: For full healing detail, pair with the arcdps healing extras
        //       extension (https://github.com/Krappa322/arcdps_healing_stats).
        //       This implementation captures what stock arcdps exposes.
        if (is_physical && ev.value < 0)
        {
            const int64_t heal = static_cast<int64_t>(-ev.value);

            // Outgoing: local player heals someone
            if (pe.src_self || pe.src_id == self_id)
                b.heal_out += heal;
            // Incoming: someone heals local player
            if (pe.dst_self || pe.dst_id == self_id)
                b.heal_in  += heal;
        }

        // ── Barrier events ───────────────────────────────────────────────────
        //
        // Barrier is delivered via STATECHANGE_BARRIERUPDATE events (value = %*10000)
        // *or* as buff events with specific buff ids.  For now we use overstack_value
        // which arcdps sets on shield/barrier applications.
        if (ev.buff && ev.overstack_value > 0)
        {
            const int64_t bar = static_cast<int64_t>(ev.overstack_value);
            if (pe.src_self || pe.src_id == self_id)
                b.barrier_out += bar;
            if (pe.dst_self || pe.dst_id == self_id)
                b.barrier_in  += bar;
        }
    }

    TrimHistory();
}

// ── Public: snapshot ──────────────────────────────────────────────────────────

TraceSnapshot CombatTracker::BuildSnapshot(double window_s) const
{
    TraceSnapshot snap;
    snap.in_combat    = in_combat_.load(std::memory_order_relaxed);
    snap.fight_time_s = FightTimeSeconds();

    if (buckets_.empty()) return snap;

    // Window bounds
    const double t_end   = buckets_.back().time_s + (BUCKET_MS / 1000.0);
    const double t_start = (window_s > 0.0)
                         ? std::max(0.0, t_end - window_s)
                         : 0.0;

    // Bucket width in seconds
    const double bw = BUCKET_MS / 1000.0;

    // We output one sample per bucket that falls inside [t_start, t_end].
    // The "per-second" rate for each sample is computed by summing the bucket
    // and its immediate neighbours (±1 bucket) then dividing by 3*bw — a simple
    // 3-tap box smoothing filter that removes single-bucket spikes without
    // introducing visible lag.
    const int N = static_cast<int>(buckets_.size());

    for (int i = 0; i < N; ++i)
    {
        const Bucket& bk = buckets_[i];
        if (bk.time_s < t_start) continue;

        // Box-filter over [i-1 .. i+1]
        int64_t d_out = 0, d_in = 0, h_out = 0, h_in = 0, b_out = 0;
        int     taps  = 0;
        for (int j = std::max(0, i - 1); j <= std::min(N - 1, i + 1); ++j)
        {
            const Bucket& nb = buckets_[j];
            d_out += nb.dmg_out;
            d_in  += nb.dmg_in;
            h_out += nb.heal_out;
            h_in  += nb.heal_in;
            b_out += nb.barrier_out;
            ++taps;
        }

        const double inv_window = 1.0 / (taps * bw);

        snap.time_s  .push_back(bk.time_s);
        snap.dps_out .push_back(d_out * inv_window);
        snap.dps_in  .push_back(d_in  * inv_window);
        snap.hps_out .push_back(h_out * inv_window);
        snap.hps_in  .push_back(h_in  * inv_window);
        snap.bps_out .push_back(b_out * inv_window);
    }

    return snap;
}

double CombatTracker::FightTimeSeconds() const
{
    if (fight_start_ms_ == 0) return 0.0;
    if (last_event_ms_ <= fight_start_ms_) return 0.0;
    return static_cast<double>(last_event_ms_ - fight_start_ms_) / 1000.0;
}

// ── Private helpers ───────────────────────────────────────────────────────────

Bucket& CombatTracker::BucketForTime(uint64_t server_ms)
{
    // Compute bucket index relative to fight start
    const uint64_t offset_ms  = server_ms - fight_start_ms_;
    const uint64_t bucket_idx = offset_ms / BUCKET_MS;
    const double   bucket_t   = (bucket_idx * BUCKET_MS) / 1000.0;

    // If buckets_ is empty or this event belongs in a new bucket, append.
    if (buckets_.empty() || buckets_.back().time_s < bucket_t)
    {
        // Fill any gap (e.g. a quiet stretch with no events)
        while (!buckets_.empty() &&
               (bucket_t - buckets_.back().time_s) > (BUCKET_MS / 1000.0 + 1e-9))
        {
            double next_t = buckets_.back().time_s + (BUCKET_MS / 1000.0);
            Bucket gap{};
            gap.time_s = next_t;
            buckets_.push_back(gap);
            if (buckets_.size() > MAX_BUCKETS)
                buckets_.pop_front();
        }

        Bucket nb{};
        nb.time_s = bucket_t;
        buckets_.push_back(nb);
    }

    return buckets_.back();
}

void CombatTracker::TrimHistory()
{
    while (buckets_.size() > MAX_BUCKETS)
        buckets_.pop_front();
}
