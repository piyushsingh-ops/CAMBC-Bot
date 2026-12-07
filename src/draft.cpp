#include "draft.h"

#include <cambc.h>

#include <algorithm>
#include <cstdint>
#include <utility>
#include <array>
#include <vector>

#include "roster.h"
#include "params.h"
#if DRAFT_MODEL
#if DRAFT_MODEL_ALT == 1
#include "draft_model_alt1.h"
#elif DRAFT_MODEL_ALT == 2
#include "draft_model_alt2.h"
#else
#include "draft_model.h"
#endif
#endif

namespace {

// Map id for the model tables: 0 collision 1 corners 2 elkring 3 expanse 4 interlock 5 lanes 6 monolith
// 7 packs 8 rows; -1 = unknown. Detection itself lives in params.h (detect_map) so the draft and the
// gameplay bots agree.
MapId detected() {
    static MapId cached = MapId::Unknown;
    static bool done = false;
    if (!done) {
        done = true;
        cached = detect_map(-1, static_cast<int>(cambc::draft::team_size()));
    }
    return cached;
}
int map_id() {
    // Table index for the draft model. A map can override it in params.h with draft_model_map.
    const Params dp = params_for(detected());
    return dp.draft_model_map == -2 ? legacy_model_index(detected()) : dp.draft_model_map;
}

// A ROSTER_<MAP> macro, when defined, replaces the team-size draft order there.
const std::array<int, 5>* map_roster(int id) {
    (void)id;
#ifdef ROSTER_COLLISION
    static constexpr std::array<int, 5> r0 = ROSTER_COLLISION;
    if (id == 0) return &r0;
#endif
#ifdef ROSTER_CORNERS
    static constexpr std::array<int, 5> r1 = ROSTER_CORNERS;
    if (id == 1) return &r1;
#endif
#ifdef ROSTER_ELKRING
    static constexpr std::array<int, 5> r2 = ROSTER_ELKRING;
    if (id == 2) return &r2;
#endif
#ifdef ROSTER_EXPANSE
    static constexpr std::array<int, 5> r3 = ROSTER_EXPANSE;
    if (id == 3) return &r3;
#endif
#ifdef ROSTER_INTERLOCK
    static constexpr std::array<int, 5> r4 = ROSTER_INTERLOCK;
    if (id == 4) return &r4;
#endif
#ifdef ROSTER_LANES
    static constexpr std::array<int, 5> r5 = ROSTER_LANES;
    if (id == 5) return &r5;
#endif
#ifdef ROSTER_MONOLITH
    static constexpr std::array<int, 5> r6 = ROSTER_MONOLITH;
    if (id == 6) return &r6;
#endif
#ifdef ROSTER_PACKS
    static constexpr std::array<int, 5> r7 = ROSTER_PACKS;
    if (id == 7) return &r7;
#endif
#ifdef ROSTER_ROWS
    static constexpr std::array<int, 5> r8 = ROSTER_ROWS;
    if (id == 8) return &r8;
#endif
    return nullptr;
}

}  // namespace

void play_draft() {
    // Per-map draft parameters (params.h): model on/off, counter weight, bans, per-champion bias, fixed roster.
    const Params dp = params_for(detected());
    if (!dp.roster.empty()) {
        // A roster set for this map in params.h wins over the draft model and global orders.
        const auto mine = cambc::draft::current_draft(cambc::team::ally);
        for (int idx : dp.roster) {
            const auto pick = static_cast<cambc::champion_draft>(idx);
            if (std::find(mine.begin(), mine.end(), pick) == mine.end()) {
                cambc::draft::pick(pick);
                return;
            }
        }
    }
#if DRAFT_MODEL
    if (dp.draft_model) {
        // Counter-picking: champion value on this map (learned from simulated
        // games, tools/draftmodel.py), plus how each candidate fares against the
        // enemy picks already revealed (picks are simultaneous per round, so
        // round k sees the enemy's first k-1), plus synergy with our own picks.
        const int m = map_id();
        if (m >= 0) {
            const auto ours = cambc::draft::current_draft(cambc::team::ally);
            const auto theirs = cambc::draft::current_draft(cambc::team::enemy);
            int best = -1;
            float best_score = -1e9f;
            for (int c = 0; c < 11; ++c) {
                const auto pick = static_cast<cambc::champion_draft>(c);
                if (std::find(ours.begin(), ours.end(), pick) != ours.end()) {
                    continue;
                }
                if (((dp.draft_ban_mask >> c) & 1) != 0) {
                    continue;
                }
                float s = MODEL_VALUE[m][c] + dp.draft_bias[static_cast<std::size_t>(c)];
                for (const auto e : theirs) {
                    s += dp.draft_counter_w * MODEL_COUNTER[c][static_cast<int>(e)];
                }
                for (const auto o : ours) {
                    s += MODEL_SYNERGY[c][static_cast<int>(o)];
                }
                if (s > best_score) {
                    best_score = s;
                    best = c;
                }
            }
            if (best >= 0) {
                cambc::draft::pick(static_cast<cambc::champion_draft>(best));
                return;
            }
        }
    }
#endif
#if ROSTER_RANDOM > 0
    {
        // Data generation for the draft model (tools/draftdata.py): a fixed
        // pseudo-random roster per (seed, map), so every pairing of seeds plays
        // different team compositions on every map.
        std::array<int, 12> perm{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
        std::uint32_t h = static_cast<std::uint32_t>(ROSTER_RANDOM) * 2654435761u
                          ^ static_cast<std::uint32_t>(map_id() + 7) * 40503u;
        for (int i = 11; i > 0; --i) {
            h ^= h >> 13;
            h *= 2246822519u;
            h ^= h >> 16;
            const int j = static_cast<int>(h % static_cast<std::uint32_t>(i + 1));
            std::swap(perm[static_cast<std::size_t>(i)], perm[static_cast<std::size_t>(j)]);
        }
        const auto taken = cambc::draft::current_draft(cambc::team::ally);
        for (int idx : perm) {
            const auto pick = static_cast<cambc::champion_draft>(idx);
            if (std::find(taken.begin(), taken.end(), pick) == taken.end()) {
                cambc::draft::pick(pick);
                return;
            }
        }
    }
#endif
    if (!dp.roster.empty()) {
        // A roster set for this map in params.h wins over the global orders below.
        const auto mine = cambc::draft::current_draft(cambc::team::ally);
        for (int idx : dp.roster) {
            const auto pick = static_cast<cambc::champion_draft>(idx);
            if (std::find(mine.begin(), mine.end(), pick) == mine.end()) {
                cambc::draft::pick(pick);
                return;
            }
        }
    }
    static constexpr std::array<int, 5> full_order = ROSTER_ORDER;
#ifdef ROSTER_ORDER_3
    static constexpr std::array<int, 5> order3 = ROSTER_ORDER_3;
    static constexpr std::array<int, 5> order4 = ROSTER_ORDER_4;
    const auto size = cambc::draft::team_size();
    const auto* by_map = map_roster(map_id());
    const auto& order = by_map ? *by_map : size == 3 ? order3 : size == 4 ? order4 : full_order;
#else
    const auto* by_map = map_roster(map_id());
    const auto& order = by_map ? *by_map : full_order;
#endif
    const auto taken = cambc::draft::current_draft(cambc::team::ally);

    for (int idx : order) {
        const auto pick = static_cast<cambc::champion_draft>(idx);
        if (std::find(taken.begin(), taken.end(), pick) == taken.end()) {
            cambc::draft::pick(pick);
            return;
        }
    }
    // Every preferred pick taken: fall back to the first legal champion.
    for (int i = 0; i < 12; ++i) {
        const auto pick = static_cast<cambc::champion_draft>(i);
        if (std::find(taken.begin(), taken.end(), pick) == taken.end()) {
            cambc::draft::pick(pick);
            return;
        }
    }
}
