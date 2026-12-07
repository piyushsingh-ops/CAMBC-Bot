#pragma once

// LEGACY / UNUSED in the supplied build: no active source file includes config.h.
// Current tuning and map detection live in params.h + params_auto.h + roster.h.
// Keep this file only as historical reference until a separate cleanup verifies removal.
// =====================================================================================
//  config.h -- every tunable number of the bot, plus map detection.
//
//  Tuning<MapId> is the only place you need to edit to change behaviour:
//    * `Tuning` holds the defaults used on every map.
//    * `tuning_for()` applies the few per-map differences found by earlier tuning runs.
// =====================================================================================
#include <cambc.h>

#include <array>
#include <cstdint>

namespace cfg {

enum class MapId {
    Unknown,
    Collision, Corners, Elkring, Expanse, Interlock, Lanes, Monolith, Packs, Rows,
    Ambush, Contest, Eight, Fragment, Pilgrimage, Rushbait, Stampede, Swirl, BossBattle, ConcentratedWealth
};

// A purchase plan: shard item ids in the order they are bought (the matching emblem is id + 1).
// Each stage is bought up to 5 shards, which the game merges into one emblem.
//   0/2/4 monster str/foc/hp   6/8/10 power str/foc/hp   12/14/16 durability str/foc/hp
//   18/20/22 treasure          24/26/28 jungle str/foc/hp
//   30/32/34 home              36/38/40 bruiser
struct Plan {
    std::array<int, 4> ids{};
    int count = 0;
};

inline Plan make_plan(int a, int b = -1, int c = -1, int d = -1) {
    Plan p;
    const int values[4] = {a, b, c, d};
    for (int v : values) {
        if (v >= 0) p.ids[static_cast<std::size_t>(p.count++)] = v;
    }
    return p;
}

struct Tuning {
    // ---- shopping ----
    Plan carry = make_plan(0, 28, 16);        // normal farmers
    Plan caster = make_plan(2, 8, 16, 28);    // champions in `caster_mask`
    Plan tank = make_plan(28, 16, 4);         // champions in `tank_mask`
    int carry_filler = 6;                     // bought forever after the plan is complete
    int caster_filler = 8;
    int tank_filler = 10;
    int caster_mask = 104;                    // bit N = champion_type N (cassi 3, stellar 5, prism 6)
    int tank_mask = 1;                        // ryth
    int gold_recall = 163;                    // recall to shop with this much gold

    // ---- survival ----
    float retreat_health = 0.324f;            // flee / recall below this health fraction
    float fight_health = 0.45f;               // only trade blows with enemies above this
    float spawn_heal_below = 0.9f;            // wait on spawn until healed to this fraction

    // ---- banking ----
    std::uint32_t bank_min = 12;              // walk to an altar once carrying this many gems
    std::uint32_t bag_cap = 110;              // always bank at this many gems

    // ---- choosing camps ----
    float risk_rounds = 11.205f;              // rounds a fully lost health bar costs us
    float lethal_turns = 6.174f;              // skip groups that would kill us this fast
    float hysteresis = 0.95f;                 // keep the current target unless beaten by this margin
    float dist_weight = 1.355f;               // weight of walking distance in the score
    int gold_div = 5;                         // gold counts as gold / gold_div gems
    float claimed_factor = 0.4f;              // score factor for a group a teammate already chose
};

// Which map is this? `groups` is only needed to split the 50x50 maps (-1 = read it here);
// `team_size` (draft only, -1 in play) splits the two 30x30 maps.
inline int count_camp_groups() {
    try {
        return static_cast<int>(cambc::map::camp_groups().size());
    } catch (...) {
        return 0;
    }
}

inline MapId detect_map(int groups = -1, int team_size = -1) {
    int w = 0, h = 0;
    try {
        w = cambc::map::width();
        h = cambc::map::height();
    } catch (...) {
        return MapId::Unknown;
    }
    if (w == 41 && h == 41) return MapId::Collision;
    if (w == 71 && h == 71) return MapId::Corners;
    if (w == 80 && h == 80) return MapId::Expanse;
    if (w == 40 && h == 40) return MapId::Interlock;
    if (w == 90 && h == 30) return MapId::Lanes;
    if (w == 31 && h == 31) return MapId::Packs;
    if (w == 100 && h == 100) return MapId::Ambush;
    if (w == 41 && h == 30) return MapId::Eight;
    if (w == 50 && h == 65) return MapId::Pilgrimage;
    if (w == 30 && h == 80) return MapId::Rushbait;
    if (w == 60 && h == 50) return MapId::Stampede;
    if (w == 45 && h == 30) return MapId::Swirl;
    if (w == 30 && h == 30) {
        if (team_size >= 0) return team_size == 3 ? MapId::Fragment : MapId::Elkring;
        if (groups < 0) groups = count_camp_groups();
        return groups == 6 ? MapId::Fragment : MapId::Elkring;
    }
    if (w == 50 && h == 50) {
        if (groups < 0) groups = count_camp_groups();
        if (groups >= 15) return MapId::Monolith;
        return groups == 14 ? MapId::Contest : MapId::Rows;
    }
    if (w == 50 && h == 41) return MapId::BossBattle;
    if (w == 61 && h == 61) return MapId::ConcentratedWealth;
    return MapId::Unknown;
}

// Row of the draft model tables (draft_model.h) used for a map, or -1 when the map has no table.
inline int draft_table(MapId m) {
    switch (m) {
        case MapId::Contest: return 8;
        case MapId::Fragment: return 2;
        case MapId::Unknown: return -1;
        default: break;
    }
    const int i = static_cast<int>(m) - 1;   // Collision..Rows are the first nine maps
    return i >= 0 && i <= 8 ? i : -1;
}

// Defaults plus the per-map differences.
inline Tuning tuning_for(MapId map) {
    Tuning t;
    switch (map) {
        case MapId::Ambush:
            t.carry = make_plan(26, 28, 16);
            t.lethal_turns = 6.924f;
            break;
        case MapId::Collision:
            t.carry = make_plan(2, 28, 16);
            t.gold_recall = 163;
            t.risk_rounds = 12.705f;
            break;
        case MapId::Contest:
            t.carry = make_plan(26, 28, 16);
            t.caster = make_plan(2, 16, 8, 28);
            break;
        case MapId::Corners:
            t.fight_health = 0.5f;
            t.gold_recall = 138;
            t.retreat_health = 0.364f;
            t.risk_rounds = 8.205f;
            break;
        case MapId::Eight:
            t.caster = make_plan(30, 8, 16, 28);
            t.lethal_turns = 5.424f;
            t.risk_rounds = 9.705f;
            break;
        case MapId::Elkring:
            t.dist_weight = 1.555f;
            t.lethal_turns = 6.924f;
            t.retreat_health = 0.364f;
            t.risk_rounds = 12.705f;
            break;
        case MapId::Expanse:
            t.retreat_health = 0.324f;
            t.risk_rounds = 12.705f;
            break;
        case MapId::Fragment:
            t.caster = make_plan(0, 8, 16, 28);
            t.fight_health = 0.5f;
            t.risk_rounds = 9.705f;
            t.bank_min = 8;
            break;
        case MapId::Interlock:
            t.carry = make_plan(14, 28, 16);
            t.retreat_health = 0.284f;
            t.risk_rounds = 14.205f;
            break;
        case MapId::Lanes:
            t.caster = make_plan(2, 8, 28, 16);
            t.fight_health = 0.5f;
            t.retreat_health = 0.244f;
            t.risk_rounds = 12.705f;
            break;
        case MapId::Monolith:
            t.carry = make_plan(10, 28, 16);
            t.lethal_turns = 5.424f;
            t.retreat_health = 0.364f;
            t.risk_rounds = 11.205f;
            break;
        case MapId::Packs:
            t.carry = make_plan(0, 32, 28);
            t.gold_recall = 138;
            t.retreat_health = 0.364f;
            t.risk_rounds = 12.705f;
            break;
        case MapId::Pilgrimage:
            t.caster = make_plan(8, 2, 16, 28);
            break;
        case MapId::Rows:
            t.carry = make_plan(0, 12, 16);
            t.caster = make_plan(32, 8, 16, 28);
            t.lethal_turns = 5.424f;
            t.risk_rounds = 12.705f;
            break;
        case MapId::Rushbait:
            t.carry = make_plan(12, 34, 16);
            t.risk_rounds = 5.205f;
            break;
        case MapId::Stampede:
            t.carry = make_plan(10, 28, 16);
            t.lethal_turns = 6.174f;
            t.retreat_health = 0.284f;
            t.risk_rounds = 9.705f;
            break;
        case MapId::Swirl:
            t.caster = make_plan(2, 8, 16, 26);
            t.lethal_turns = 5.424f;
            t.retreat_health = 0.364f;
            t.risk_rounds = 12.705f;
            break;
        default:
            break;
    }
    return t;
}

}  // namespace cfg
