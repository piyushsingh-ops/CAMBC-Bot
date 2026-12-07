#pragma once
// =====================================================================================
//  params.h  --  EVERY TUNABLE, PER MAP, AT RUNTIME
// =====================================================================================
//  Before: each knob was a compile-time #define in roster.h, identical on every map.
//  Now:    each knob is a field of `Params`. Its DEFAULT is still the roster.h macro, so with no
//          overrides the bot plays EXACTLY as before. params_for(map) (bottom of file) lists one
//          block per map where you override only what differs.
//
//  Read a value in bot code with   PRM.retreat_health   (PRM is the active Params, set once per champion).
//  Add a new knob: add a field here + one line in the map cases. No other file needs to change.
//
//  Not every feature can be switched at runtime: a feature whose macro is 0 in roster.h (SIEGE, DENY_RUSH,
//  RECALL_TRAVEL, STUCK_LIMIT, HURT_BANK, BUSH_HIDE, TANK_GATE ...) is not compiled in at all. See the comments in roster.h.
// =====================================================================================
#include <cambc.h>

#include <array>
#include <cstdint>
#include <initializer_list>

#include "roster.h"

// ---- fallback defaults ------------------------------------------------------------
// Same values as the roster.h shipped with this bot. They only apply if YOUR roster.h does not define a
// macro (e.g. an older roster.h). Prefer copying the matching roster.h so the `#if` features agree too.
#ifndef AMBUSH_CHAMPION
#define AMBUSH_CHAMPION -1
#endif
#ifndef FIRST_EMBLEM_FAMILY
#define FIRST_EMBLEM_FAMILY 3
#endif
#ifndef RETREAT_HEALTH
#define RETREAT_HEALTH 0.324f
#endif
#ifndef FIGHT_HEALTH
#define FIGHT_HEALTH 0.45f
#endif
#ifndef SHIELD_HEALTH
#define SHIELD_HEALTH 1.01f
#endif
#ifndef HEAL_ALLY_HEALTH
#define HEAL_ALLY_HEALTH 0.6f
#endif
#ifndef TRIBUTE_MIN
#define TRIBUTE_MIN 12
#endif
#ifndef GOLD_RECALL
#define GOLD_RECALL 163
#endif
#ifndef RISK_ROUNDS
#define RISK_ROUNDS 11.205f
#endif
#ifndef LETHAL_TURNS
#define LETHAL_TURNS 6.174f
#endif
#ifndef SCARCE_PER_MEMBER
#define SCARCE_PER_MEMBER 1
#endif
#ifndef SCARCE_GOLD_PCT
#define SCARCE_GOLD_PCT 50
#endif
#ifndef HYSTERESIS
#define HYSTERESIS 0.950f
#endif
#ifndef HUNTER_CHAMPION
#define HUNTER_CHAMPION -2
#endif
#ifndef HUNT_HEALTH
#define HUNT_HEALTH 0.5f
#endif
#ifndef ATTACK_FIRST
#define ATTACK_FIRST 1
#endif
#ifndef NOHUNT_MASK
#define NOHUNT_MASK 0
#endif
#ifndef ENDGAME_RUSH
#define ENDGAME_RUSH 1
#endif
#ifndef HUNT_MAX_BAG
#define HUNT_MAX_BAG 100000
#endif
#ifndef ALTAR_TRIP_WEIGHT
#define ALTAR_TRIP_WEIGHT 0.0f
#endif
#ifndef ENEMY_SIDE_BONUS
#define ENEMY_SIDE_BONUS 1.0f
#endif
#ifndef SUPPORT_BUDDY
#define SUPPORT_BUDDY 10
#endif
#ifndef SUPPORT_RANGE
#define SUPPORT_RANGE 3
#endif
#ifndef SECOND_EMBLEM_FAMILY
#define SECOND_EMBLEM_FAMILY -1
#endif
#ifndef TANK_WAIT
#define TANK_WAIT 8
#endif
#ifndef MONOLITH_RANGE
#define MONOLITH_RANGE 5
#endif
#ifndef SPAWN_HEAL_WAIT
#define SPAWN_HEAL_WAIT 1
#endif
#ifndef SPAWN_HEAL_BELOW
#define SPAWN_HEAL_BELOW 0.9f
#endif
#ifndef RESPAWN_MAPS
#define RESPAWN_MAPS 1023
#endif
#ifndef ROUTE_DETOUR
#define ROUTE_DETOUR 6
#endif
#ifndef TRIBUTE_BIG
#define TRIBUTE_BIG 60
#endif
#ifndef FOCUS_MASK
#define FOCUS_MASK 4328
#endif
#ifndef CAP_RECALL
#define CAP_RECALL 1
#endif
#ifndef CAP_RECALL_EXTRA
#define CAP_RECALL_EXTRA 0
#endif
#ifndef CAP_RECALL_MIN
#define CAP_RECALL_MIN 60
#endif
#ifndef CAP_RECALL_MIN2
#define CAP_RECALL_MIN2 30
#endif
#ifndef CAP_RECALL_SLACK
#define CAP_RECALL_SLACK 0
#endif
#ifndef CAP_RECALL_CLEAR
#define CAP_RECALL_CLEAR 7
#endif
#ifndef CAP_RECALL_HEAL
#define CAP_RECALL_HEAL 0.5f
#endif
#ifndef CAP_RECALL_BANK
#define CAP_RECALL_BANK 1
#endif
#ifndef LOCK_MEMORY_ROUNDS
#define LOCK_MEMORY_ROUNDS 400
#endif
#ifndef BAG_CAP
#define BAG_CAP 35
#endif
#ifndef BUSH_SWEEP
#define BUSH_SWEEP 1
#endif
#ifndef BUSH_SWEEP_TURNS
#define BUSH_SWEEP_TURNS 6
#endif
#ifndef SK_CHASE_BLOCK
#define SK_CHASE_BLOCK 12
#endif
#ifndef HURT_BANK_DIST
#define HURT_BANK_DIST 8
#endif
#ifndef HUNT_CHASE_BLOCK
#define HUNT_CHASE_BLOCK 12
#endif
#ifndef RECALL_TRAVEL_MARGIN
#define RECALL_TRAVEL_MARGIN 3.0f
#endif
#ifndef CARRY_PLAN
#define CARRY_PLAN { 0, 28, 16 }
#endif
#ifndef CARRY_FILLER
#define CARRY_FILLER 6
#endif
#ifndef CASTER_PLAN
#define CASTER_PLAN { 2, 8, 16, 28 }
#endif
#ifndef CASTER_FILLER
#define CASTER_FILLER 8
#endif
#ifndef SIEGE_MASK
#define SIEGE_MASK 104
#endif
#ifndef SIEGE_MIN_FOCUS
#define SIEGE_MIN_FOCUS 140.0f
#endif
#ifndef RETREAT_ALLY_RANGE
#define RETREAT_ALLY_RANGE 10
#endif
#ifndef TANK_MASK
#define TANK_MASK 1
#endif
#ifndef TANK_PLAN
#define TANK_PLAN { 28, 16, 4 }
#endif
#ifndef TANK_FILLER
#define TANK_FILLER 10
#endif
#ifndef GOLD_DIV
#define GOLD_DIV 5
#endif
#ifndef ENDGAME_LINE
#define ENDGAME_LINE 752
#endif
#ifndef ENDGAME_MIN_BAG
#define ENDGAME_MIN_BAG 1
#endif
#ifndef LOCK_DENY
#define LOCK_DENY 2
#endif
#ifndef LOCK_DENY_MIN_BAG
#define LOCK_DENY_MIN_BAG 20
#endif
#ifndef STUCK_AVOID_ROUNDS
#define STUCK_AVOID_ROUNDS 15
#endif
#ifndef DENY_RUSH_RANGE
#define DENY_RUSH_RANGE 8
#endif
#ifndef DENY_RUSH_MIN_BAG
#define DENY_RUSH_MIN_BAG 20
#endif
#ifndef BUSH_RANGE
#define BUSH_RANGE 3
#endif
#ifndef CLAIMS2
#define CLAIMS2 1
#endif
#ifndef CLAIM2_PCT
#define CLAIM2_PCT 22
#endif
#ifndef CLAIM2_MAX_HP
#define CLAIM2_MAX_HP 3000
#endif
#ifndef ZONE_OWN_PCT
#define ZONE_OWN_PCT 300
#endif
#ifndef ZONE_OTHER_PCT
#define ZONE_OTHER_PCT 30
#endif
#ifndef ZONE_MAX_HP
#define ZONE_MAX_HP 5000.0f
#endif
#ifndef ZONE_INCLUDE_ENEMY_SIDE
#define ZONE_INCLUDE_ENEMY_SIDE 0
#endif
#ifndef DIST_WEIGHT
#define DIST_WEIGHT 1.355f
#endif
#ifndef SQUAD_RADIUS
#define SQUAD_RADIUS 6
#endif
#ifndef STATION_LINK
#define STATION_LINK 3
#endif
#ifndef STATION_MIN_GEMS
#define STATION_MIN_GEMS 48
#endif
#ifndef STATION_BAG
#define STATION_BAG 72
#endif
#ifndef SKIRMISH
#define SKIRMISH 1
#endif
#ifndef SK_RADIUS
#define SK_RADIUS 5
#endif
#ifndef SK_ENGAGE_RATIO
#define SK_ENGAGE_RATIO 1.243f
#endif
#ifndef SK_CHARGE_RATIO
#define SK_CHARGE_RATIO 2.557f
#endif
#ifndef SK_FLEE_HEALTH
#define SK_FLEE_HEALTH 0.447f
#endif
#ifndef SK_HOLD_TURNS
#define SK_HOLD_TURNS 3
#endif
#ifndef SK_FLEE_HOME
#define SK_FLEE_HOME 1
#endif
#ifndef SK_FLEE_PENALTY
#define SK_FLEE_PENALTY 4.0f
#endif
#ifndef SK_RECALL_CLEAR
#define SK_RECALL_CLEAR 8
#endif
#ifndef FINISH_PENALTY_PCT
#define FINISH_PENALTY_PCT 35
#endif
#ifndef MOVE_HIT
#define MOVE_HIT 1
#endif
#ifndef ANTI_BOUNCE
#define ANTI_BOUNCE 1
#endif
#ifndef ANTI_BOUNCE_ROUNDS
#define ANTI_BOUNCE_ROUNDS 6
#endif
#ifndef ROSTER_ROWS
#define ROSTER_ROWS { 3, 9, 10, 4, 5 }
#endif
#ifndef ROSTER_MONOLITH
#define ROSTER_MONOLITH { 3, 9, 0, 4, 10 }
#endif
#ifndef ROSTER_INTERLOCK
#define ROSTER_INTERLOCK { 3, 9, 0, 4, 5 }
#endif
#ifndef BAG_GUARD
#define BAG_GUARD 1
#endif
#ifndef BAG_GUARD_MIN
#define BAG_GUARD_MIN 30
#endif
#ifndef BAG_GUARD_RATIO
#define BAG_GUARD_RATIO 1.8f
#endif
#ifndef BAG_GUARD_BANK
#define BAG_GUARD_BANK 0
#endif
#ifndef BAG_GUARD_FLEE
#define BAG_GUARD_FLEE 0.0f
#endif
#ifndef BAG_THREAT_RADIUS
#define BAG_THREAT_RADIUS 5
#endif
#ifndef BAG_QUIET_ROUNDS
#define BAG_QUIET_ROUNDS 27
#endif
#ifndef BAG_SAFE_MIN
#define BAG_SAFE_MIN 25
#endif
#ifndef BAG_ALTAR_NEAR
#define BAG_ALTAR_NEAR 2
#endif
#ifndef TANK_ROLE_MASK
#define TANK_ROLE_MASK 1024
#endif
#ifndef TANK_FOLLOW_PCT
#define TANK_FOLLOW_PCT 300
#endif
#ifndef TANK_LEAVE_RADIUS
#define TANK_LEAVE_RADIUS 4
#endif
#ifndef WARDS
#define WARDS 2
#endif
#ifndef WARD_EVERY
#define WARD_EVERY 5
#endif
#ifndef DRAFT_MODEL
#define DRAFT_MODEL 1
#endif
#ifndef DRAFT_COUNTER_W
#define DRAFT_COUNTER_W 2.0f
#endif
#ifndef DRAFT_BAN_MASK
#define DRAFT_BAN_MASK 0
#endif
#ifndef SK_MODEL_MARGIN
#define SK_MODEL_MARGIN 0.0f
#endif
#ifndef HUNT_COOLDOWN
#define HUNT_COOLDOWN 6
#endif
#ifndef HUNT_BAG_BANK
#define HUNT_BAG_BANK 1
#endif
#ifndef TARGET_LOCK_HYST
#define TARGET_LOCK_HYST 0.7f
#endif
#ifndef ENDGAME_SAFE
#define ENDGAME_SAFE 1
#endif

// The 9 original maps, then the 8 added later. NOTE: the names of the 8 new maps were matched to their
// sizes by the ORDER the dump script ran them (alphabetical). Confirm with the map name before trusting a label.
enum class MapId {
    Unknown,
    Collision, Corners, Elkring, Expanse, Interlock, Lanes, Monolith, Packs, Rows,
    Ambush, Contest, Eight, Fragment, Pilgrimage, Rushbait, Stampede, Swirl, BossBattle, ConcentratedWealth,
    Fracture, Islands, Corridors, Split, TheFarm, LostWorld, Quadrants, YellowBrickRoad, BrokenCurve, RoadOfRiches,
    Hooks, Gemfight, GoldRush, Starfish, Starvation, BigWorld, Shortcut, GreatWall, GemFields, ElkArena, ReverseSpiral
};

// Which draft-model table the map borrows (draft_model.h knows only the first 9 maps):
// 0 collision 1 corners 2 elkring 3 expanse 4 interlock 5 lanes 6 monolith 7 packs 8 rows, -1 = no model.
// Contest and Fragment are given the index the bot ALREADY used for them (rows / elkring) so play is unchanged.
inline int legacy_model_index(MapId m) {
    switch (m) {
        case MapId::Contest: return 8;    // 50x50 with 14 groups was counted as rows
        case MapId::Fragment: return 2;   // 30x30 was counted as elkring
        case MapId::Unknown: return -1;
        default: break;
    }
    const int i = static_cast<int>(m) - 1;
    return i >= 0 && i <= 8 ? i : -1;     // the 6 other new maps: no model, fixed roster instead
}

// Fixed-size int list (no heap, so a global Params costs nothing at static-init time).
struct IntList {
    int v[8] = {};
    int n = 0;
    const int* begin() const { return v; }
    const int* end() const { return v + n; }
    bool empty() const { return n == 0; }
};
constexpr IntList make_list(std::initializer_list<int> xs) {
    IntList l;
    for (int x : xs) {
        if (l.n < 8) l.v[l.n++] = x;
    }
    return l;
}

// champion_type indices (same as roster.h): 0 ryth 1 vesper 2 vendetta 3 cassi 4 issac 5 stellar 6 prism
// 7 marcella 8 willow 9 ren 10 varg 11 tavi. A "mask" has bit N set for champion N.
//
// Shard ids for the *_plan lists (emblem id = shard id + 1): 0 monster str, 2 monster foc, 4 monster hp,
// 6 power str, 8 power foc, 10 power hp, 12/14/16 durability str/foc/hp, 18/20/22 treasure, 24/26/28 jungle,
// 30/32/34 home, 36/38/40 bruiser.

struct Params {
    // ---------- DRAFT (read by draft.cpp) ----------
    // The draft picks by the learned model in draft_model.h: score = map value + counter_w * counters
    // vs the enemy picks already revealed + synergy with our picks + draft_bias[c] (YOUR nudge per champion).
    int draft_model = DRAFT_MODEL;           // 0 = ignore the model and use `roster` below
    float draft_counter_w = DRAFT_COUNTER_W; // weight of counter-picking
    int draft_ban_mask = DRAFT_BAN_MASK;     // champion_draft indices never to pick (bit per index)
    std::array<float, 11> draft_bias{};      // added to each champion's model score on this map
    IntList roster{};                        // fixed pick order (champion_draft indices); empty = global orders
    int draft_model_map = -2;                // -2 = legacy table for this map (legacy_model_index); -1 = no model; 0..8 = borrow that old map's table

    // ---------- SHOPPING: builds, emblems, gold ----------
    // BUILD_PLAN 5: shard item ids per stage (emblem = id + 1), then a filler shard.
    // 0 monster str, 2 monster foc, 4 monster hp, 6 power str, 8 power foc,
    // 10 power hp, 12/14/16 durability str/foc/hp, 18/20/22 treasure, 24/26/28
    IntList carry_plan = make_list(CARRY_PLAN);
    int carry_filler = CARRY_FILLER;
    IntList caster_plan = make_list(CASTER_PLAN);
    int caster_filler = CASTER_FILLER;
    IntList tank_plan = make_list(TANK_PLAN);
    int tank_filler = TANK_FILLER;
    // BUILD_PLAN 4: champion_type bitmask of who builds Focus (cassi 3, issac 4,
    // stellar 5, willow 8, varg 10, tavi 11). 40 = Cassi+Stellar (plan 1),
    // 2344 = +Tavi+Willow (plan 3).
    int focus_mask = FOCUS_MASK;
    // BUILD_PLAN 5: champion_type bits that build as tanks (default none; Issac = 16).
    int tank_mask = TANK_MASK;
    // 0 monster(+10% camp dmg) 1 jungle(-30% camp dmg) 2 durability 3 treasure
    // 4 jungle health shards (tank build) 5 home (recall 5 -> 3 turns)
    int first_emblem_family = FIRST_EMBLEM_FAMILY;
    // family of the second emblem (different families' passives stack); -1 = Power instead
    int second_emblem_family = SECOND_EMBLEM_FAMILY;
    // recall to shop once holding this much gold
    int gold_recall = GOLD_RECALL;
    // Target scoring values gold at gold / GOLD_DIV gems.
    int gold_div = GOLD_DIV;

    // ---------- BANKING / TRIBUTE ----------
    // walk to an altar once carrying this many gems
    std::uint32_t tribute_min = TRIBUTE_MIN;
    std::uint32_t tribute_big = TRIBUTE_BIG;
    // BAG_CAP: bank once carrying this much even if camps are in reach. A tribute
    // takes ceil(bag/10) turns and a stun cancels it; a Cassi in the bushes next
    // to our rows altar stunned every 13-17 turns and a 165-gem (17-turn) channel
    std::uint32_t bag_cap = BAG_CAP;
    // ---- Round 12 fixes (ladder replays: deaths with bags, small bags, builds, tank, wards) ----
    // BAG_GUARD: with >= BAG_GUARD_MIN gems, fight only at local power ratio >=
    // BAG_GUARD_RATIO, flee below BAG_GUARD_FLEE health, and bank as soon as an
    int bag_guard = BAG_GUARD;
    std::uint32_t bag_guard_min = BAG_GUARD_MIN;
    float bag_guard_ratio = BAG_GUARD_RATIO;
    int bag_guard_bank = BAG_GUARD_BANK;
    float bag_guard_flee = BAG_GUARD_FLEE;
    std::uint32_t bag_safe_min = BAG_SAFE_MIN;
    int bag_altar_near = BAG_ALTAR_NEAR;
    int bag_threat_radius = BAG_THREAT_RADIUS;
    std::uint32_t bag_quiet_rounds = BAG_QUIET_ROUNDS;
    // Once either team has banked ENDGAME_LINE, walk to bank any bag of at least
    // ENDGAME_MIN_BAG gems. 0 = off.
    std::uint32_t endgame_line = ENDGAME_LINE;
    std::uint32_t endgame_min_bag = ENDGAME_MIN_BAG;
    int route_detour = ROUTE_DETOUR;
    // rounds charged per tile from a group to the nearest altar (0 = ignore banking trip)
    float altar_trip_weight = ALTAR_TRIP_WEIGHT;
    int early_tribute_priority = 0;

    // ---------- RECALL / RETREAT / HEALING ----------
    // ---- tunables (current values are the hand-picked originals) ----
    // flee / recall below this health fraction
    float retreat_health = RETREAT_HEALTH;
    // only trade with an adjacent enemy above this
    float fight_health = FIGHT_HEALTH;
    // 1 = when on spawn and hurt, stand still for the turn so the spawn heal lands
    // (it only applies to a champion still on spawn at its turn end).
    int spawn_heal_wait = SPAWN_HEAL_WAIT;
    float spawn_heal_below = SPAWN_HEAL_BELOW;
    int retreat_ally_range = RETREAT_ALLY_RANGE;
    // A hurt champion only recalls with no enemy champion within this radius;
    // otherwise it keeps heading home. 0 = the old 4-tile check only.
    int sk_recall_clear = SK_RECALL_CLEAR;
    // 1 = a losing skirmish runs for home along tiles fewer enemies can reach next
    // turn (cost = steps home + SK_FLEE_PENALTY per enemy in reach), dashing first.
    int sk_flee_home = SK_FLEE_HOME;
    // 1 = recall instead of walking when walk-to-target > recall time + walk from
    // spawn + RECALL_TRAVEL_MARGIN (empty bag, nothing hitting us).
    // CAP_RECALL 1: start a recall while holding a cleared group, timed so the
    int cap_recall = CAP_RECALL;
    // after such a recall, bank whatever we carry
    int cap_recall_bank = CAP_RECALL_BANK;
    // extra hold turns before recalling (safety)
    int cap_recall_extra = CAP_RECALL_EXTRA;
    // bag after the payout that is worth banking this way
    std::uint32_t cap_recall_min = CAP_RECALL_MIN;
    std::uint32_t cap_recall_min2 = CAP_RECALL_MIN2;
    // spawn->altar may exceed here->altar by this much
    int cap_recall_slack = CAP_RECALL_SLACK;
    // no enemy champion within this range
    int cap_recall_clear = CAP_RECALL_CLEAR;
    // also recall (to heal) below this health fraction
    float cap_recall_heal = CAP_RECALL_HEAL;
    float recall_travel_margin = RECALL_TRAVEL_MARGIN;

    // ---------- LOCKS ----------
    // 1 = carry an altar lock and place it only on an altar where an enemy is
    // channelling a tribute of at least LOCK_DENY_MIN_BAG gems and no ally is.
    int lock_deny = LOCK_DENY;
    std::uint32_t lock_deny_min_bag = LOCK_DENY_MIN_BAG;
    std::uint32_t lock_memory_rounds = LOCK_MEMORY_ROUNDS;
    int deny_rush_range = DENY_RUSH_RANGE;
    std::uint32_t deny_rush_min_bag = DENY_RUSH_MIN_BAG;

    // ---------- WARDS / BUSHES ----------
    // WARDS: 1 = keep the ward at the altar we bank at, 2 = at the group we farm.
    int wards = WARDS;
    int ward_every = WARD_EVERY;
    int bush_range = BUSH_RANGE;
    // BUSH_SWEEP 1: stunned next to an altar by nobody we can see means someone
    // sits in a bush beside it: step into the nearest bush tile there so the fight
    // logic can see (and punish) the camper.
    int bush_sweep = BUSH_SWEEP;
    int bush_sweep_turns = BUSH_SWEEP_TURNS;

    // ---------- ABILITIES / BURSTS ----------
    // cast a self-shield below this (1.01 = always; 51/72 vs 47/72 on the panel)
    float shield_health = SHIELD_HEALTH;
    // heal an ally below this
    float heal_ally_health = HEAL_ALLY_HEALTH;

    // ---------- HUNTING / FIGHTING ----------
    // champion_type that hunts visible enemies instead of farming: -1 none, -2 all, 11 tavi.
    // TESTED: all hunting beats every other variant (10-12/18); tavi-only 12/18 vs no hunting.
    int hunter_champion = HUNTER_CHAMPION;
    // bitmask over champion_type of champions that never hunt (1<<3 cassi, 1<<4 issac)
    // TESTED: excluding cassi (7/18) or the pair (8/18) loses
    int nohunt_mask = NOHUNT_MASK;
    // hunt a visible enemy only above this health fraction
    float hunt_health = HUNT_HEALTH;
    // do not go hunting while carrying more than this many gems
    std::uint32_t hunt_max_bag = HUNT_MAX_BAG;
    int hunt_bag_bank = HUNT_BAG_BANK;
    int hunt_cooldown = HUNT_COOLDOWN;
    int hunt_chase_block = HUNT_CHASE_BLOCK;
    // 1 = attack anything in reach before running target selection
    int attack_first = ATTACK_FIRST;
    // Skirmish micro (SKIRMISH): with enemy champions within SK_RADIUS, fight or
    // leave by the local power ratio instead of by health thresholds. Engage at
    // SK_ENGAGE_RATIO (focus the weakest enemy in reach, keep spacing so the enemy
    int skirmish = SKIRMISH;
    int sk_radius = SK_RADIUS;
    float sk_engage_ratio = SK_ENGAGE_RATIO;
    float sk_charge_ratio = SK_CHARGE_RATIO;
    float sk_flee_health = SK_FLEE_HEALTH;
    // Turns to wait at spacing distance before going in anyway (or back to farming).
    int sk_hold_turns = SK_HOLD_TURNS;
    float sk_flee_penalty = SK_FLEE_PENALTY;
    int sk_chase_block = SK_CHASE_BLOCK;
    float sk_model_margin = SK_MODEL_MARGIN;
    // 1 = melee champions hit right after walking into reach (skirmish charges,
    // hunting and the farming approach); the turn used to end one swing short.
    int move_hit = MOVE_HIT;
    // 1 = after two full A-B-A-B cycles between two tiles, moves toward enemies
    // (skirmish approach, hunting) are locked out for ANTI_BOUNCE_ROUNDS and the
    // skirmish danger zone widens by 2.
    int anti_bounce = ANTI_BOUNCE;
    int anti_bounce_rounds = ANTI_BOUNCE_ROUNDS;
    // 1 = bank immediately when our carried gems would win the game
    int endgame_rush = ENDGAME_RUSH;
    // ENDGAME_SAFE: skip the endgame rush while an enemy is within 4 and the channel
    // would take more than 3 turns (stuns cancel it).
    int endgame_safe = ENDGAME_SAFE;
    int finish_penalty_pct = FINISH_PENALTY_PCT;

    // ---------- CAMP CHOICE (scoring) ----------
    // rounds per health bar a fight costs (swept: 8 beat 25, 70 was clearly worse)
    float risk_rounds = RISK_ROUNDS;
    // refuse a camp group that kills us this fast
    float lethal_turns = LETHAL_TURNS;
    // Gem-scarce (no gem-bearing group survivable solo at lethal_turns): gem
    // groups take the lethal test against their strongest member, and
    // gold-only groups score at this percentage, since gold buys Strength but
    // never counts toward the win.
    bool scarce_per_member = SCARCE_PER_MEMBER != 0;
    int scarce_gold_pct = SCARCE_GOLD_PCT;
    // keep the current target unless beaten by this margin
    float hysteresis = HYSTERESIS;
    // Weight of walking distance in target scoring (1 = rounds as walked).
    float dist_weight = DIST_WEIGHT;
    // score multiplier for groups on the enemy half (1 = neutral)
    float enemy_side_bonus = ENEMY_SIDE_BONUS;
    float target_lock_hyst = TARGET_LOCK_HYST;
    // Claims v2: per-body target claims with arrival-time buckets in shared memory
    // bytes 0-5; a group claimed by a teammate who arrives sooner is scored at
    // CLAIM2_PCT percent. Do not combine with other users of bytes 0-5.
    int claims2 = CLAIMS2;
    int claim2_pct = CLAIM2_PCT;
    // Claims v2 apply only to groups with total health at most this.
    int claim2_max_hp = CLAIM2_MAX_HP;
    int zone_own_pct = ZONE_OWN_PCT;
    int zone_other_pct = ZONE_OTHER_PCT;
    float zone_max_hp = ZONE_MAX_HP;
    int zone_include_enemy_side = ZONE_INCLUDE_ENEMY_SIDE;
    int tank_follow_pct = TANK_FOLLOW_PCT;
    int tank_leave_radius = TANK_LEAVE_RADIUS;
    int tank_wait = TANK_WAIT;

    // ---------- MONOLITH / SIEGE / SUPPORT / MISC ----------
    // Monolith reach for the gate: the handbook says 5, base_stats() says 3.
    int monolith_range = MONOLITH_RANGE;
    float siege_min_focus = SIEGE_MIN_FOCUS;
    int siege_mask = SIEGE_MASK;
    int support_buddy = SUPPORT_BUDDY;
    int support_range = SUPPORT_RANGE;
    int ambush_champion = AMBUSH_CHAMPION;
    // Squad-mates within this many tiles count toward the squad's Strength.
    int squad_radius = SQUAD_RADIUS;
    int station_link = STATION_LINK;
    int station_min_gems = STATION_MIN_GEMS;
    // With RESPAWN_PLAN: skip a respawning group that is back more than this many
    // rounds after we would arrive (-1 = no limit, the old behaviour).
    // Maps (bit = map id: 0 collision 1 corners 2 elkring 3 expanse 4 interlock
    int respawn_maps = RESPAWN_MAPS;
    int tank_role_mask = TANK_ROLE_MASK;
    int stuck_avoid_rounds = STUCK_AVOID_ROUNDS;

    // ---------- OTHER ----------
    int hurt_bank_dist = HURT_BANK_DIST;
    std::uint32_t station_bag = STATION_BAG;
};

// The active parameters for this champion's bot. Set once (ensure_cache); the draft sets its own copy.
inline Params PRM;

// Camp-group count for map detection; 0 if the SDK refuses the read (e.g. during the draft), so a failed
// read can never throw out of the draft pick.
inline int count_camp_groups() {
    try {
        return static_cast<int>(cambc::map::camp_groups().size());
    } catch (...) {
        return 0;
    }
}

// Which map is this?
//  groups    = number of camp groups (needed to split 50x50 and 30x30 maps; -1 = read it here, costs fuel)
//  team_size = draft size, only known during the draft (-1 in play). Splits the two 30x30 maps there.
// Sizes: 50x50 = rows (9 groups) / contest (14) / monolith (22).  30x30 = fragment (draft size 3, 6 groups) / elkring.
// CAVEAT: elkring's group count was never dumped. If it also has 6 groups, in play it is read as fragment
// (harmless while both use the defaults; dump the old maps to settle it).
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
    if (w == 80 && h == 80) {
        return (cambc::map::walls().count() > 400) ? MapId::Starvation : MapId::Expanse;
    }
    if (w == 40 && h == 40) {
        if (cambc::map::walls().count() < 150) return MapId::Interlock;
        if (cambc::map::altars().count() > 2) return MapId::BrokenCurve;
        return (cambc::map::walls().count() > 280) ? MapId::Shortcut : MapId::RoadOfRiches;
    }
    if (w == 90 && h == 30) return MapId::Lanes;
    if (w == 31 && h == 31) {
        if (cambc::map::walls().count() > 0) return MapId::Hooks;
        return (cambc::map::altars().count() > 5) ? MapId::Packs : MapId::GoldRush;
    }
    if (w == 100 && h == 100) {
        return (cambc::map::walls().count() > 600) ? MapId::BigWorld : MapId::Ambush;
    }
    if (w == 41 && h == 30) return MapId::Eight;
    if (w == 50 && h == 65) return MapId::Pilgrimage;
    if (w == 30 && h == 80) return MapId::Rushbait;
    if (w == 60 && h == 50) return MapId::Stampede;
    if (w == 45 && h == 30) return MapId::Swirl;
    if (w == 45 && h == 35) return MapId::Split;
    if (w == 45 && h == 45) return MapId::Quadrants;
    if (w == 35 && h == 31) return MapId::LostWorld;
    if (w == 40 && h == 30) return MapId::YellowBrickRoad;
    if (w == 61 && h == 71) return MapId::Fracture;
    if (w == 60 && h == 60) return MapId::Islands;
    if (w == 51 && h == 40) return MapId::Corridors;
    if (w == 50 && h == 40) {
        if (cambc::map::altars().count() > 4) return MapId::TheFarm;
        return (cambc::map::walls().count() > 200) ? MapId::GreatWall : MapId::GemFields;
    }
    if (w == 30 && h == 30) {
        if (cambc::map::walls().count() == 0) {
            return (cambc::map::bushes().count() > 25) ? MapId::Elkring : MapId::Gemfight;
        }
        return (cambc::map::walls().count() > 50) ? MapId::ReverseSpiral : MapId::Fragment;
    }
    if (w == 50 && h == 50) {
        if (cambc::map::altars().count() > 4) return MapId::Monolith;
        if (cambc::map::walls().count() > 150) {
            return (cambc::map::bushes().count() > 160) ? MapId::ElkArena : MapId::Rows;
        }
        return (cambc::map::bushes().count() > 100) ? MapId::Starfish : MapId::Contest;
    }
    if (w == 50 && h == 41) return MapId::BossBattle;
    if (w == 61 && h == 61) return MapId::ConcentratedWealth;
    return MapId::Unknown;
}

// =====================================================================================
//  ONE BLOCK PER MAP. Start from the defaults (= roster.h) and override what differs.
// =====================================================================================
#include "params_auto.h"   // GENERATED by autotune.py: per-map overrides found by the tuner (may be empty)

inline Params params_for(MapId map) {
    Params p;   // every field = its roster.h default
    apply_auto_overrides(map, p);   // tuner results first, explicit hand-tuned rules win below
    p.endgame_line = 700;           // global default: tribute aggressively in endgame to avoid dying with gems!
    switch (map) {
        // ------------------------------------------------------------------------------
        // COLLISION  (41x41): one shared central altar (old v2 notes); 3 picks
        // Everything below the line is what is DIFFERENT on this map. Empty = same as the global default.
        // ------------------------------------------------------------------------------
        case MapId::Collision: {
#ifdef ROSTER_COLLISION
            p.roster = make_list(ROSTER_COLLISION);   // fallback pick order (only used if the draft model is off)
#endif
            p.tribute_min = 10;
            p.bag_safe_min = 15;
            break;
        }
        // ------------------------------------------------------------------------------
        // CORNERS  (71x71): big map, 5 picks
        // Everything below the line is what is DIFFERENT on this map. Empty = same as the global default.
        // ------------------------------------------------------------------------------
        case MapId::Corners: {
#ifdef ROSTER_CORNERS
            p.roster = make_list(ROSTER_CORNERS);   // fallback pick order (only used if the draft model is off)
#endif
            p.tribute_min = 20;
            p.bag_safe_min = 25;
            p.gold_recall = 140;
            p.recall_travel_margin = 3.0f;
            p.hunter_champion = -1;     // no long-distance chase across 71 tiles
            break;
        }
        // ------------------------------------------------------------------------------
        // ELKRING  (30x30): small, ringed by elks (60 strength)
        // Everything below the line is what is DIFFERENT on this map. Empty = same as the global default.
        // ------------------------------------------------------------------------------
        case MapId::Elkring: {
#ifdef ROSTER_ELKRING
            p.roster = make_list(ROSTER_ELKRING);   // fallback pick order (only used if the draft model is off)
#endif
            p.tribute_min = 12;
            p.bag_safe_min = 15;
            p.endgame_line = 600;
            break;
        }
        // ------------------------------------------------------------------------------
        // EXPANSE  (80x80): huge, 3 picks: walking time dominates
        // Everything below the line is what is DIFFERENT on this map. Empty = same as the global default.
        // ------------------------------------------------------------------------------
        case MapId::Expanse: {
#ifdef ROSTER_EXPANSE
            p.roster = make_list(ROSTER_EXPANSE);   // fallback pick order (only used if the draft model is off)
#endif
            p.tribute_min = 20;         // huge walk to the altar: bank big
            p.bag_safe_min = 25;
            p.gold_recall = 140;
            p.recall_travel_margin = 3.0f;
            p.hunter_champion = -1;     // no hunting across 80 tiles
            p.lock_deny = 0;           // do not spend 10g chasing denial on a huge map
            break;
        }
        // ------------------------------------------------------------------------------
        // INTERLOCK  (40x40): 4 picks; corridors where allies can block each other
        // Everything below the line is what is DIFFERENT on this map. Empty = same as the global default.
        // ------------------------------------------------------------------------------
        case MapId::Interlock: {
            if (cambc::detail::sdk_my_team() == 0) {
                
                p.tribute_min = 15;
                p.bag_safe_min = 20;
            } else {
                p.roster = make_list({ 11, 6, 9, 1, 7 });
            }
            break;
        }
        // ------------------------------------------------------------------------------
        // LANES  (90x30): long and narrow, 5 picks (42 camp groups)
        // Everything below the line is what is DIFFERENT on this map. Empty = same as the global default.
        // ------------------------------------------------------------------------------
        case MapId::Lanes: {
#ifdef ROSTER_LANES
            p.roster = make_list(ROSTER_LANES);   // fallback pick order (only used if the draft model is off)
#endif
            // ---- STARTER IDEAS (untested; uncomment one at a time and compare win rate) ----
            // p.tribute_min = 30;
            // p.gold_recall = 200;       // 90-tile lanes: shop less often
            // p.hunt_health = 0.60f;
            break;
        }
        // ------------------------------------------------------------------------------
        // MONOLITH  (50x50): 22 camp groups incl. a 20,000 hp monolith worth 200 gems
        // Everything below the line is what is DIFFERENT on this map. Empty = same as the global default.
        // ------------------------------------------------------------------------------
        case MapId::Monolith: {
            
            p.tribute_min = 15;
            p.bag_safe_min = 20;
            p.tank_mask = (1 << 0) | (1 << 12);
            break;
        }
        // ------------------------------------------------------------------------------
        // PACKS  (31x31): small, 3 picks, clustered camps
        // Everything below the line is what is DIFFERENT on this map. Empty = same as the global default.
        // ------------------------------------------------------------------------------
        case MapId::Packs: {
            p.roster = make_list({ 11, 1, 10 });
            break;
        }
        // ------------------------------------------------------------------------------
        // ROWS  (50x50): 9 camp groups, 4 picks
        // Everything below the line is what is DIFFERENT on this map. Empty = same as the global default.
        // ------------------------------------------------------------------------------
        case MapId::Rows: {
            
            p.tribute_min = 15;
            p.bag_safe_min = 20;
            break;
        }
        // ---- the 8 newer maps (facts from the map dump; every block below is inactive ideas only) ----
        case MapId::Ambush: {
            p.roster = make_list({ 3, 1, 9, 6, 11 });
            p.tribute_min = 15;
            p.bag_safe_min = 20;
            p.gold_recall = 130;
            p.recall_travel_margin = 3.0f;
            p.hunter_champion = -1;
            break;
        }
        case MapId::Contest: {
            // 50x50, 5 picks, 2 altars, 14 groups = TWO monoliths (200 gems, 300 gold, respawn 150) + gold-only clusters
            // that never hit back. Currently borrows the ROWS draft table (draft_model_map = 8).
            // p.draft_model_map = -1;   // try: no model here, use p.roster
            // p.risk_rounds = 11.0f;
            break;
        }
        case MapId::Eight: {
            // 41x30, 5 picks, ONE altar (like collision), 8 groups: 6 wolf + 10 elk members, 540 gems. Horizontal symmetry.
            // p.tribute_min = 8;  p.retreat_health = 0.40f;
            break;
        }
        case MapId::Fragment: {
            // 30x30, only 3 picks, 2 altars, 6 groups, 36% of tiles are holes. Borrows the ELKRING draft table (draft_model_map = 2).
            // p.draft_model_map = -1;
            break;
        }
        case MapId::Pilgrimage: {
            if (cambc::detail::sdk_my_team() == 0) {
                p.roster = make_list({ 11, 6, 7, 1, 5 });
                p.tribute_min = 15;
                p.bag_safe_min = 20;
            } else {
                p.roster = make_list({ 11, 0, 9, 1, 7 });
                p.tribute_min = 15;
                p.bag_safe_min = 20;
            }
            break;
        }
        case MapId::Rushbait: {
            // 30x80, 4 picks, 2 altars, 18 groups: ONLY wolves and elks (no gem/gold clusters), 120 bush tiles.
            // p.lethal_turns = 8.0f;  // every camp hits back
            break;
        }
        case MapId::Stampede: {
            p.roster = make_list({ 11, 1, 9, 6, 7 });
            p.tribute_min = 12;
            p.bag_safe_min = 15;
            break;
        }
        case MapId::Swirl: {
            if (cambc::detail::sdk_my_team() == 0) {
                p.roster = make_list({ 11, 6, 7, 1 });
                p.tribute_min = 12;
                p.bag_safe_min = 15;
            } else {
                p.roster = make_list({ 11, 0, 9, 1 });
                p.tribute_min = 12;
                p.bag_safe_min = 15;
            }
            break;
        }
                case MapId::BossBattle: {
            if (cambc::detail::sdk_my_team() == 0) {
                p.roster = make_list({ 11, 0, 6, 1, 7 });
                p.tribute_min = 15;
                p.bag_safe_min = 20;
            } else {
                p.roster = make_list({ 11, 9, 6, 1, 7 });
                p.tribute_min = 15;
                p.bag_safe_min = 20;
            }
            p.tank_mask = (1 << 0) | (1 << 12);
            p.lethal_turns = 8.0f;
            p.endgame_line = 700;
            break;
        }
        case MapId::ConcentratedWealth: {
            if (cambc::detail::sdk_my_team() == 0) {
                p.roster = make_list({ 3, 11, 9, 1, 7 });
                p.tribute_min = 15;
                p.bag_safe_min = 20;
            } else {
                p.roster = make_list({ 11, 9, 6, 1, 5 });
                p.tribute_min = 20;
                p.bag_safe_min = 25;
            }
            p.lethal_turns = 5.0f;
            break;
        }
        case MapId::Fracture: {
            p.tribute_min = 15;
            p.bag_safe_min = 20;
            p.recall_travel_margin = 3.0f;
            break;
        }
        case MapId::Islands: {
            p.tribute_min = 15;
            p.bag_safe_min = 20;
            p.recall_travel_margin = 3.0f;
            break;
        }
        case MapId::TheFarm: {
            p.tribute_min = 12;
            p.bag_safe_min = 15;
            break;
        }
        case MapId::Corridors: {
            p.tribute_min = 15;
            p.bag_safe_min = 20;
            break;
        }
        case MapId::Split: {
            p.roster = make_list({ 3, 1, 9, 6, 11 });
            p.tribute_min = 20;
            p.bag_safe_min = 25;
            break;
        }
        case MapId::Quadrants: {
            p.tribute_min = 15;
            p.bag_safe_min = 20;
            break;
        }
        case MapId::LostWorld: {
            p.roster = make_list({ 11, 0, 9, 1, 7 });
            p.tribute_min = 12;
            p.bag_safe_min = 15;
            break;
        }
        case MapId::ReverseSpiral: {
            p.tribute_min = 12;
            p.bag_safe_min = 15;
            break;
        }
        case MapId::BrokenCurve: {
            p.tribute_min = 12;
            p.bag_safe_min = 15;
            break;
        }
        case MapId::GemFields: {
            p.tribute_min = 15;
            p.bag_safe_min = 20;
            break;
        }
        case MapId::Starfish: {
            if (cambc::detail::sdk_my_team() == 0) {
                p.roster = make_list({ 11, 6, 7, 1, 5 });
                p.tribute_min = 15;
                p.bag_safe_min = 20;
            } else {
                p.roster = make_list({ 11, 10, 1, 9, 7 });
                p.tribute_min = 15;
                p.bag_safe_min = 20;
            }
            break;
        }
        case MapId::Starvation: {
            p.tribute_min = 20;
            p.bag_safe_min = 25;
            p.recall_travel_margin = 3.0f;
            p.hunter_champion = -1;
            break;
        }
        case MapId::BigWorld: {
            p.tribute_min = 20;
            p.bag_safe_min = 25;
            p.recall_travel_margin = 3.0f;
            p.hunter_champion = -1;
            break;
        }
        case MapId::YellowBrickRoad: {
            if (cambc::detail::sdk_my_team() == 0) {
                p.roster = make_list({ 11, 10, 1, 6, 7 });
                p.tribute_min = 13;
                p.bag_safe_min = 15;
                p.early_tribute_priority = 1;
            } else {
                p.roster = make_list({ 11, 6, 7, 1, 5 });
                p.tribute_min = 12;
                p.bag_safe_min = 15;
            }
            break;
        }
        case MapId::ElkArena: {
            p.tribute_min = 15;
            p.bag_safe_min = 20;
            p.tank_mask = (1 << 0) | (1 << 12);
            break;
        }
        case MapId::Hooks: {
            p.roster = make_list({ 11, 1, 10, 7 });
            p.tribute_min = 12;
            p.bag_safe_min = 15;
            break;
        }
        case MapId::GoldRush: {
            p.tribute_min = 12;
            p.bag_safe_min = 15;
            break;
        }
        case MapId::Gemfight: {
            p.tribute_min = 12;
            p.bag_safe_min = 15;
            break;
        }
        case MapId::RoadOfRiches: {
            p.tribute_min = 15;
            p.bag_safe_min = 20;
            break;
        }
        case MapId::Shortcut: {
            p.tribute_min = 12;
            p.bag_safe_min = 15;
            break;
        }
        case MapId::GreatWall: {
            p.roster = make_list({ 11, 0, 9, 1, 7 });
            p.tribute_min = 12;
            p.bag_safe_min = 15;
            break;
        }
        case MapId::Unknown:
        default:
            break;   // unrecognised map: plain defaults
    }
    return p;
}














































































































































