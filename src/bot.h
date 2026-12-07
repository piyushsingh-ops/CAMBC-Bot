#pragma once

#include <cambc.h>

#include <cstdint>
#include <vector>

#include "roster.h"
#include "params.h"

// Per-champion state that survives between turns. The camp cache is the point:
// map::camp_groups() costs ~18k fuel of a ~100k budget, and group geometry never
// changes, so it is read once on the first turn and never again.
class Bot {
public:
    void play_turn();
    // Spare-fuel work after the turn's actions: fills one cached anchor field.
    void idle_work();

private:
    // A group member that hits back, and how far it reaches.
    struct Threat {
        cambc::vec2 tile{};
        float strength = 0.0f;
        int range = 3;
    };

    struct Group {
        cambc::map::camp_group handle;
        cambc::bitboard spawn_tiles;
        cambc::vec2 anchor{};
        std::uint32_t gems = 0;  // utility: gem_value + gold_value / gold_div
        // With splash, a group clears in the time of its TOUGHEST member, not
        // its total health; without splash, total health is what matters.
        float toughest_health = 1.0f;
        float total_health = 1.0f;
        // Every member has attack range 3 and will be hitting us the whole
        // time, so this is what the fight actually costs.
        float incoming_dps = 0.0f;
        // Linear bit indices (y*W + x) of the spawn tiles, for testing
        // visibility against a locally exported vision board.
        std::vector<std::uint32_t> tile_bits;
        // Round at which this group is known to come back. Learned whenever we
        // see it respawning (state() reports the timer) and remembered after it
        // leaves vision, so we do not walk across the map to a dead group.
        std::uint32_t back_at_round = 0;
        // Walking distance from this group to the nearest altar approach tile:
        // after farming here we have to go and bank. Computed once.
        float altar_trip = 0.0f;
        // Closer to the enemy spawn than to ours.
        bool enemy_side = false;
        // Walking distance from our spawn region to this group.
        float from_spawn = 0.0f;
        // Members with Strength > 0. An awake camp attacks the NEAREST
        // champion in its range, so we are safe from it while someone else is
        // strictly closer to it.
        std::vector<Threat> threats;
        // Gems the capture actually pays (gems above also counts gold).
        std::uint32_t gem_reward = 0;
        // Strongest single member's Strength: what one engagement faces when
        // a many-camp group is ground down member by member.
        float max_member_dps = 0.0f;
    };
    int scarce_state_ = -1;  // last gem-scarce verdict, for the SCARCE diagnostic
    // Terrain-only distance field rooted at each group's anchor. Terrain is
    // static and walking distance symmetric, so anchor_fields_[g].get(me) is the
    // distance choose_group used to flood from our own tile every call.
    std::vector<cambc::distance_field> anchor_fields_;
    std::size_t anchor_fields_ready_ = 0;
#if FIELD_CACHE_CHECK
    std::uint32_t field_checks_ = 0;
    std::uint32_t field_mismatches_ = 0;
#endif
    // Lowest incoming dps among gem-bearing groups (static map data); -1 if none.
    float min_gem_dps_ = -1.0f;

    void ensure_cache();
    void publish_claims() const;
    void buy_items();
    bool try_attack();
    bool try_tribute(std::uint32_t min_bag = PRM.tribute_min);
    int choose_group();
    bool step_towards(const cambc::bitboard& goals);
    bool basic_attack(cambc::vec2& hit);
    int cast_best_ability(bool attacked, cambc::vec2 hit);
    bool cast_post_move_ability(cambc::vec2 hit);
    int use_abilities();
    bool in_camp_danger();
    bool in_enemy_danger();
    bool retreat();
    bool approach_group(int index);
    bool hunt();
    // Skirmish micro (SKIRMISH): fight or leave around enemy champions.
    const char* skirmish();
    bool stun_chaser(cambc::vec2 chaser, bool allow_rooting);
    bool skirmish_cast_ = false;   // cast_best_ability: champions only, no camps
    int sk_hold_turns_ = 0;
    // FINISH_CHECK: a camp group we cannot finish alone; and whether target_ was
    // chosen this turn (attack-first runs before the choice).
    bool hopeless_solo(int gi, const cambc::bitboard& live_camps, const cambc::bitboard& ally_tiles);
    bool target_confirmed_ = false;
    // ANTI_BOUNCE: start-of-turn positions of the last three turns, and the
    // round until which moves toward enemies are locked out.
    cambc::vec2 pos_hist_[3] = {{-1, -1}, {-1, -1}, {-1, -1}};
    std::uint32_t bounce_lock_until_ = 0;
    bool bank_step(const cambc::bitboard& goal_tiles);
    int bank_wait_ = 0;
    // BAG_DYN / BAG_GUARD: last round an enemy champion (off its spawn) was within
    // BAG_THREAT_RADIUS of us, and whether one is there this turn.
    std::uint32_t last_threat_round_ = 0;
    bool threat_now_ = false;
    void track_threats();
    std::uint32_t tribute_threshold();
    // Walking distance to the nearest tribute tile, terrain only (built once).
    cambc::distance_field altar_field_;
    // TANK_ROLE: this champion soaks camp aggro for the team and leaves the
    // captures to others.
    bool role_tank_ = false;
    // Anti-oscillation (round 14): commit to a chosen farm target, a hunt
    // cooldown once a chase stops, and approach paths that avoid the zone we
    // just fled.
    std::uint32_t target_lock_until_ = 0;
    std::uint32_t last_hunt_round_ = 0;
    std::uint32_t hunt_block_until_ = 0;
    bool approach_avoid_ = false;
    int bank_hold_ = 0;
    std::uint32_t sk_fled_until_ = 0;
    // WARDS: next round a ward may be placed, and where ours stands.
    std::uint32_t next_ward_round_ = 0;
    cambc::vec2 ward_at_{-1, -1};
    bool try_place_ward();
    cambc::bitboard danger_zone_;        // enemy reach at our last lost fight
    std::uint32_t danger_until_ = 0;
    // Local power ratio (ours / theirs) among champions within 7 of us,
    // sum(dps) x sum(health); cached per turn. >1 means we should win.
    float local_power_ratio();
    std::uint32_t power_round_ = 0xffffffffu;
    float power_ratio_ = 1.0f;
    bool follow_buddy();

    // Monolith siege: casters hit a lone monolith (range 3) with range-4
    // abilities from the ring just outside its reach.
    struct Siege {
        int group = -1;
        cambc::vec2 monolith{};
        cambc::bitboard zone;   // tiles the monolith can hit
        cambc::bitboard ring;   // tiles at exactly reach + 1, walkable
    };
    std::vector<Siege> sieges_;
    // Our previous turn's liveness, to count each death once in shared memory.
    bool was_alive_ = true;
    bool siege_turn();
    bool step_towards_avoid(const cambc::bitboard& goals, const cambc::bitboard& avoid);
    int group_at(cambc::vec2 tile) const;
    void refresh_others();
    bool covered_at(int gi, cambc::vec2 from, const cambc::bitboard& live) const;
    bool tanked(int gi, const cambc::bitboard& live) const;
    bool solo_ok(int gi, cambc::vec2 from, const cambc::bitboard& live);
    bool may_strike(cambc::vec2 camp_tile, cambc::vec2 from, const cambc::bitboard& live);
    bool try_place_lock();
    bool try_stun_enemy();
    void ambush_turn();

    std::vector<Group> groups_;
    std::vector<cambc::vec2> altars_;
    std::vector<cambc::vec2> enemy_altars_;
    // Every tile from which some altar can be tributed, built once.
    cambc::bitboard altar_goals_;      // every altar, nearest-to-our-spawn first
    cambc::vec2 ambush_spot_{};            // the altar a dedicated camper sits on
    bool have_ambush_spot_ = false;
    bool is_ambusher_ = false;
    float strength_growth_ = 5.0f;
    bool remote_shop_ = false;
    bool is_tank_ = false;
    cambc::distance_field spawn_field_;  // walking distance to our spawn, terrain only
    bool ranged_ = false;
    bool is_hunter_ = false;
    // Route-aware banking: each altar's approach ring and its walking
    // distance to every group, filled a few altars per turn while fuel allows.
    std::vector<cambc::bitboard> altar_rings_;
    std::vector<std::vector<std::uint16_t>> altar_to_group_;
    void fill_altar_routes();
    // Enemy spawn tiles: a champion still on them at its turn end is healed to
    // full, so damage there is wasted unless it kills in one go.
    cambc::bitboard enemy_spawn_;
    // Tile -> index into groups_ for every camp spawn tile, -1 elsewhere.
    std::vector<std::int16_t> group_of_;
    // Other champions' tiles (both teams), refreshed once per turn.
    std::vector<cambc::vec2> others_;
    std::uint32_t others_round_ = 0xffffffffu;
    // Waiting out of reach for a tank: which group, for how many turns, and
    // the group we stopped waiting for (committed to fight alone).
    int stage_group_ = -1;
    int staged_turns_ = 0;
    int released_group_ = -1;
    bool hurt_last_ = false;
    // Stuck detection: consecutive failed approach steps toward one target,
    // and a target to skip until a given round.
    void post_respawn(int group, std::uint32_t back_at) const;
    // Claims v2: one shared-memory byte per body (slot = rank of our champion
    // type among the team's), [group + 1 : 6 bits | eta bucket : 2 bits].
    // Zone mode: zone_[group] = body slot that owns the group (-1 = shared).
    std::vector<int> zone_;
    void build_zones();
    int my_slot_ = -1;
    std::uint16_t target_dist_ = 0;
    std::vector<std::uint16_t> group_dist_;
    int body_count_ = 0;
    std::uint8_t claim_bytes_[6] = {};
    static int eta_bucket(std::uint16_t d) { return d <= 4 ? 0 : d <= 9 ? 1 : d <= 19 ? 2 : 3; }
    void publish_claim2(int group, std::uint16_t dist) const;
    void clear_claim2() const;
    bool deny_rush();
    void read_respawns();
    // Stations (STATIONS): a column of harmless gem groups on our side near one
    // altar, farmed in a loop by one assigned champion who banks while the
    // column respawns. Everyone else leaves assigned station groups alone.
    struct Station {
        std::vector<int> groups;
        cambc::bitboard tiles;   // spawn tiles of every member group
        float value = 0.0f;
        int owner_type = -1;     // champion_type farming it, -1 = unassigned
    };
    std::vector<Station> stations_;
    std::vector<int> station_of_group_;  // group -> assigned station, -1 = free
    int my_station_ = -1;
    std::vector<int> team_types_;
    void build_stations();
    int station_target();
    // Squads (SQUADS): our squad id (-1 = solo), each claim slot's squad, and
    // the scoring switches choose_group() reads while picking a squad target.
    int squad_ = -1;
    std::int8_t slot_squad_[6] = {-1, -1, -1, -1, -1, -1};
    bool squad_scoring_ = false;
    int exclude_group_ = -1;
    int squad_target();
    bool squad_obsolete(int group);
    bool holding(int group);
    float squad_strength();
    int read_squad_byte() const;
    void write_squad_byte(int group) const;
    int stuck_target_ = -1;
    int stuck_turns_ = 0;
    int avoid_target_ = -1;
    std::uint32_t avoid_until_ = 0;

    // Measured live: an attack() on a camp costs 18-36k fuel depending on the
    // map (it scales with the map, not the target), an ability use() 7-15k,
    // a move 84. Optional actions are only taken when they fit.
    std::uint64_t attack_cost_ = 40000;
    std::uint64_t use_cost_ = 40000;

    // Live claim mask from shared memory with our own bit already cleared, plus
    // which group we claimed last turn so we can clear exactly our own bit.
    std::uint64_t claims_ = 0;
    int claimed_ = -1;
    bool target_reward_ready_ = false;

    // Health at the start of our previous turn. Recall is cancelled only by
    // DAMAGE, so "did we just lose health" is the right test for whether a
    // recall can complete -- not "is a camp nearby".
    float last_health_ = -1.0f;
    // This turn, only consider camp groups that cannot damage us.
    bool safe_only_ = false;
    // Trace-only bookkeeping for capture accounting.
    std::uint32_t trace_last_gems_ = 0;
    std::uint32_t trace_last_gold_ = 0;
    bool trace_was_holding_ = false;
    int trace_hold_group_ = -1;
    bool cached_ = false;
    bool splash_ = false;
    int target_ = -1;
    // CAP_RECALL: consecutive turns spent holding one cleared group, and the
    // walk from our spawn to the nearest altar approach tile.
    int cap_hold_group_ = -1;
    int cap_hold_rounds_ = 0;
    std::uint32_t cap_hold_last_ = 0;
    bool force_bank_ = false;
    std::uint16_t spawn_altar_dist_ = 0xffff;
    bool cap_recall_now(int group);
    std::vector<std::uint32_t> lock_mem_;    // LOCK_MEMORY: round each altar was last seen locked
    // Round each altar was last known to carry OUR lock. Our lock on an altar
    // outside vision is invisible to every lock query, so placement relies on this.
    std::vector<std::uint32_t> ally_lock_mem_;
    bool ally_lock_known(cambc::vec2 altar);
    bool place_lock(cambc::vec2 altar);
    std::uint32_t sweep_until_ = 0;          // BUSH_SWEEP: search bushes near this altar until then
    cambc::vec2 sweep_altar_{-1, -1};
    bool bush_sweep();
    int sk_chase_turns_ = 0;                 // SK_CHASE_LIMIT
    int hunt_steps_ = 0;                     // HUNT_CHASE_LIMIT
    bool respawn_on_ = true;                 // RESPAWN_PLAN on this map (RESPAWN_MAPS)
    struct SeenFoe { cambc::vec2 tile; float dps; float hp; std::uint32_t round; int id; };
    std::vector<SeenFoe> seen_foes_;         // SK_ENEMY_MEMORY: enemies seen recently
    std::uint32_t sk_chase_block_until_ = 0;
};

