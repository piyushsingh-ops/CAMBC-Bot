#include "bot.h"

#include <cambc.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <span>
#include <variant>

#include "roster.h"
#include "params.h"
#if SK_MODEL
#include "fight_model.h"
#endif

namespace bc = cambc;

// Last stage entered this turn; main's catch-all prints it with an engine error.
const char* g_stage = "start";

namespace {

using bc::team;
using bc::vec2;

// Long-lived scratch. Function-local statics, not globals: a global bitboard is
// constructed during static init and bills its allocation to the ~21k of turn
// one that runs before our code, where it is invisible.
bc::bitboard& terrain()   { static bc::bitboard b; return b; }
bc::bitboard& blocked()   { static bc::bitboard b; return b; }
bc::bitboard& goals()     { static bc::bitboard b; return b; }
bc::bitboard& here()      { static bc::bitboard b; return b; }
bc::bitboard& visited()   { static bc::bitboard b; return b; }
bc::bitboard& frontier()  { static bc::bitboard b; return b; }
bc::bitboard& scratch()   { static bc::bitboard b; return b; }
bc::bitboard& reach()     { static bc::bitboard b; return b; }
bc::bitboard& seen()      { static bc::bitboard b; return b; }
bc::distance_field& field() { static bc::distance_field f; return f; }

int chebyshev(vec2 a, vec2 b) { return static_cast<int>(a.chebyshev_distance(b)); }

// Vision exported once per turn into our own memory. export_linear_buffer() is
// bit-packed row-major, bit index y*W + x, LSB first (verified against
// is_set() with 0 mismatches over 1681 and 6400 tiles). One export is 60-124
// fuel; is_set() is ~54 fuel per tile and every bitboard copy ~322.
std::vector<std::uint8_t>& seen_bits() {
    static std::vector<std::uint8_t> b(bc::bitboard::linear_buffer_size());
    return b;
}
inline bool bit_set(const std::vector<std::uint8_t>& bits, std::uint32_t i) {
    return (bits[i >> 3] >> (i & 7u)) & 1u;
}

// All 8 bytes of team memory as one bitmask of camp groups somebody is already
// heading for. Two allies on one group split the reward and do not capture any
// faster, so every overlap is pure waste.
//
// No per-champion slot bookkeeping is needed: each champion remembers its own
// last claim locally, so it can clear exactly its own bit, and champions act in
// sequence within a round so the claims serialise without races. Dead champions
// still take turns, so they release their claim too.
std::uint64_t read_claims() {
    std::uint64_t value = 0;
    bc::shared_memory.read(0, std::span{&value, 1});
    return value;
}

}  // namespace

void Bot::publish_claims() const {
    std::uint64_t value = claims_;
    bc::shared_memory.write(0, std::span{&value, 1});
}


// Per-function fuel profiler, compiled out unless FUEL_PROFILE is set. Each
// scope records its own call tree; the scopes below are not nested inside one
// another, so nothing is double counted. A summary prints every 250 rounds.
#if FUEL_PROFILE
namespace prof {
constexpr int kSections = 16;
const char* const kNames[kSections] = {"turn", "choose_group", "attack+cast", "use_abilities",
                                       "tribute", "approach", "retreat",
                                       "  basic_attack", "  cast:setup", "  cast:shield",
                                       "  cast:heal", "  cast:damage", "  cast:execute",
                                       "    raw attack()", "    raw use()", "    raw move_absolute()"};
std::uint64_t sum[kSections] = {};
std::uint64_t peak[kSections] = {};
std::uint64_t calls[kSections] = {};
struct Scope {
    int section;
    std::uint64_t start;
    explicit Scope(int s) : section(s), start(bc::fuel_remaining()) {}
    ~Scope() {
        const std::uint64_t now = bc::fuel_remaining();
        const std::uint64_t used = start > now ? start - now : 0;
        sum[section] += used;
        peak[section] = std::max(peak[section], used);
        ++calls[section];
    }
};
void report() {
    const auto name = bc::to_string(bc::self().champion_name());
    for (int i = 0; i < kSections; ++i) {
        if (calls[i] == 0) continue;
        std::cout << "PROF," << name << ',' << kNames[i] << ',' << calls[i] << ','
                  << sum[i] / calls[i] << ',' << peak[i] << '\n';
    }
}
}  // namespace prof
#define PROF_SCOPE(s) prof::Scope prof_scope_{s}
#else
#define PROF_SCOPE(s) ((void)0)
#endif

// Turn order within the team: higher priority acts first, then draft order.
// set_priority takes effect from the next round and persists. Indices are
// champion_type: 3 cassi 4 issac 5 stellar 8 willow 10 varg 11 tavi.
int priority_for(int type) {
#if PRIORITY_SCHEME == 1   // frontline first: tanks soak, then damage
    switch (type) { case 10: return 100; case 4: return 90; case 8: return 10; default: return 50; }
#elif PRIORITY_SCHEME == 2 // damage first: nuke before the enemy moves
    switch (type) {
        case 11: return 100; case 5: return 90; case 3: return 80;
        case 10: return 50; case 4: return 40; case 8: return 10; default: return 30;
    }
#elif PRIORITY_SCHEME == 3 // healer first
    switch (type) { case 8: return 100; default: return 50; }
#elif PRIORITY_SCHEME == 4 // healer last: heal after the damage of the round has landed
    switch (type) { case 8: return 1; default: return 50; }
#elif PRIORITY_SCHEME == 5
    // Stunners first. Teams alternate the lead every round and then take turns
    // slot by slot, so our first slot acts before every enemy in the rounds we
    // lead: a stun there costs the target that very round's action.
    switch (type) {
        case 3: return 100;  // cassi: pure stun, walk-compatible
        case 6: return 95;   // prism: damage + stun
        case 0: return 90;   // ryth: area stun
        case 11: return 85;  // tavi: damage + stun
        case 9: return 80;   // ren: damage + stun
        case 7: return 75;   // marcella: stunning enhanced attack
        case 5: return 70;   // stellar
        case 10: return 50;  // varg
        case 4: return 40;   // issac
        default: return 30;
    }
#else
    (void)type;
    return -1;
#endif
}

// Static terrain, read once. Also records whether we have splash, which decides
// how targets are scored.
void Bot::ensure_cache() {
    if (cached_) {
        return;
    }
    cached_ = true;

    // Per-map parameters (params.h). camp_groups() is read ONCE here: its size tells rows (9 groups) from
    // monolith (22) on the 50x50 maps, and the group loop below reuses the same list.
    const auto camp_list = bc::map::camp_groups();
    const int ally_count = static_cast<int>(bc::champions(team::ally).size());
    PRM = params_for(detect_map(static_cast<int>(camp_list.size()), ally_count));
    std::cout << "MAP_FP," << bc::map::width() << ',' << bc::map::height() << ',' << ally_count << ',' << bc::map::walls().count() << ',' << bc::map::bushes().count() << ',' << bc::map::altars().count() << ',' << camp_list.size() << '\n';

    terrain() = bc::map::walls();
    terrain() |= bc::map::holes();
    terrain() |= bc::map::altars();
    terrain() |= bc::map::spawn_region(team::enemy);
    enemy_spawn_ = bc::map::spawn_region(team::enemy);

    splash_ = bc::self().passive() == bc::passive_type::splash_attack;
#if RESPAWN_PLAN
    {
        // Same fingerprint as draft.cpp: 0 collision 1 corners 2 elkring
        // 3 expanse 4 interlock 5 lanes 6 monolith 7 packs 8 rows.
        const int w = bc::map::width(), h = bc::map::height();
        int id = -1;
        if (w == 41 && h == 41) id = 0;
        else if (w == 71 && h == 71) id = 1;
        else if (w == 30 && h == 30) id = 2;
        else if (w == 80 && h == 80) id = 3;
        else if (w == 40 && h == 40) id = 4;
        else if (w == 90 && h == 30) id = 5;
        else if (w == 31 && h == 31) id = 7;
        else if (w == 50 && h == 50) id = bc::map::camp_groups().size() >= 15 ? 6 : 8;
        respawn_on_ = id < 0 ? ((PRM.respawn_maps >> 9) & 1) != 0 : ((PRM.respawn_maps >> id) & 1) != 0;
    }
#endif
    is_ambusher_ = static_cast<int>(bc::self().champion_name()) == PRM.ambush_champion;
    strength_growth_ = bc::self().base_stats().strength_growth;
    remote_shop_ = bc::self().passive() == bc::passive_type::remote_shop;
    is_tank_ = ((PRM.tank_mask >> static_cast<int>(bc::self().champion_name())) & 1) != 0;
    ranged_ = bc::self().attack_range() > 1;
#if TANK_ROLE
    role_tank_ = ((PRM.tank_role_mask >> static_cast<int>(bc::self().champion_name())) & 1) != 0;
#endif
#if CLAIMS2 || ZONE_MODE || SQUADS || STATIONS
    {
        // Every body computes the same ranking from the team's champion types.
        std::vector<int> types;
        for (const auto& c : bc::champions(team::ally)) {
            types.push_back(static_cast<int>(c.champion_name()));
        }
        std::sort(types.begin(), types.end());
        const int mine = static_cast<int>(bc::self().champion_name());
        for (std::size_t i = 0; i < types.size(); ++i) {
            if (types[i] == mine) {
                my_slot_ = static_cast<int>(i);
            }
        }
        body_count_ = static_cast<int>(types.size());
        team_types_ = types;
#if SQUADS
        // A squad of one is just a solo farmer.
        constexpr int squad_map[12] = SQUAD_MAP;
        int sizes[2] = {0, 0};
        for (std::size_t i = 0; i < types.size(); ++i) {
            const int s = types[i] >= 0 && types[i] < 12 ? squad_map[types[i]] : -1;
            if (i < 6) {
                slot_squad_[i] = static_cast<std::int8_t>(s);
            }
            if (s == 0 || s == 1) {
                ++sizes[s];
            }
        }
        const int s = mine >= 0 && mine < 12 ? squad_map[mine] : -1;
        squad_ = (s == 0 || s == 1) && sizes[s] >= 2 ? s : -1;
#endif
    }
#endif
    {
        const int type = static_cast<int>(bc::self().champion_name());
        is_hunter_ = PRM.hunter_champion == -2 || type == PRM.hunter_champion;
        // Some champions should never go looking for fights: Cassi has 700
        // health and her death also kills Issac, so a lost duel costs two
        // bodies and two bags.
        if (((PRM.nohunt_mask >> type) & 1) != 0) {
            is_hunter_ = false;
        }
    }
    if (const int pri = priority_for(static_cast<int>(bc::self().champion_name())); pri >= 0) {
        bc::self().set_priority(pri);
    }

    // Classify altars by which spawn is closer. An altar lock blocks only the
    // OPPOSING team, so locking one we use ourselves is pure upside; the ambush
    // spot wants to be the one the enemy has to come to.
    const auto ally_spawn = bc::map::spawn_region(team::ally).positions();
    const auto enemy_spawn = bc::map::spawn_region(team::enemy).positions();
    int best_enemy_side = 1 << 30;
    for (vec2 a : bc::map::altars().positions()) {
        altars_.push_back(a);
        int to_ally = 1 << 30, to_enemy = 1 << 30;
        for (vec2 s : ally_spawn) to_ally = std::min(to_ally, chebyshev(a, s));
        for (vec2 s : enemy_spawn) to_enemy = std::min(to_enemy, chebyshev(a, s));
        // Enemy-side, but pick the closest such altar to us so it is reachable.
        if (to_enemy < to_ally) {
            enemy_altars_.push_back(a);
        }
        if (to_enemy < to_ally && to_ally < best_enemy_side) {
            best_enemy_side = to_ally;
            ambush_spot_ = a;
            have_ambush_spot_ = true;
        }
    }
    altar_goals_.clear();
    for (vec2 a : altars_) {
        altar_goals_.draw_chebyshev(a, static_cast<float>(bc::constants::submit_gems_range));
    }
    altar_goals_ &= ~terrain();  // altars themselves are impassable

    if (!have_ambush_spot_ && !altars_.empty()) {
        ambush_spot_ = altars_.back();
        have_ambush_spot_ = true;
    }

    const int map_w = bc::map::width();
    group_of_.assign(static_cast<std::size_t>(map_w * bc::map::height()), static_cast<std::int16_t>(-1));
    for (const auto& group : camp_list) {
        Group g{group, group.spawn_tiles(), vec2{}, group.gem_value(), 1.0f, 1.0f};
        float toughest = 0.0f;
        float total = 0.0f;
        float dps = 0.0f;
        for (const auto& camp : group.camps()) {
            // base_stats() is a design query, so it works for camps we cannot
            // currently see; health() would throw.
            const auto cs = camp.base_stats();
            toughest = std::max(toughest, cs.base_health);
            total += cs.base_health;
            dps += cs.base_strength;
            g.max_member_dps = std::max(g.max_member_dps, cs.base_strength);
            if (cs.base_strength > 0.0f) {
                int reach = cs.base_attack_range;
                if (camp.is_monolith()) {
                    reach = std::max(reach, PRM.monolith_range);
                }
                g.threats.push_back(Threat{camp.spawn_position(), cs.base_strength, reach});
            }
        }
        g.incoming_dps = dps;
        g.toughest_health = std::max(1.0f, toughest);
        g.total_health = std::max(1.0f, total);

        const auto tiles = g.spawn_tiles.positions();
        if (tiles.empty()) {
            continue;
        }
        g.anchor = tiles[0];
        const auto width = static_cast<std::uint32_t>(bc::map::width());
        for (vec2 t : tiles) {
            g.tile_bits.push_back(static_cast<std::uint32_t>(t.y) * width + static_cast<std::uint32_t>(t.x));
        }
        // Gold is worth something as future Strength: 30 gold is one shard.
        g.gems = group.gem_value() + group.gold_value() / PRM.gold_div;
        g.gem_reward = group.gem_value();
        if (g.gem_reward > 0 && (min_gem_dps_ < 0.0f || g.incoming_dps < min_gem_dps_)) {
            min_gem_dps_ = g.incoming_dps;
        }
        const auto index = static_cast<std::int16_t>(groups_.size());
        for (const auto& camp : group.camps()) {
            const vec2 sp = camp.spawn_position();
            group_of_[static_cast<std::size_t>(sp.y * map_w + sp.x)] = index;
        }
        groups_.push_back(std::move(g));
    }

#if SIEGE
    for (std::size_t gi = 0; gi < groups_.size(); ++gi) {
        int monoliths = 0;
        vec2 mono{};
        int reach = 3;
        float total = 0.0f;
        for (const auto& camp : groups_[gi].handle.camps()) {
            total += camp.base_stats().base_health;
            if (camp.is_monolith()) {
                ++monoliths;
                mono = camp.spawn_position();
                reach = camp.base_stats().base_attack_range;
            }
        }
        if (monoliths != 1 || total > 30000.0f) {
            continue;  // rows has two monoliths in one group: 40k health, not worth it
        }
        Siege sg;
        sg.group = static_cast<int>(gi);
        sg.monolith = mono;
        sg.zone.clear();
        sg.zone.draw_chebyshev(mono, static_cast<float>(reach));
        sg.ring.clear();
        sg.ring.draw_chebyshev(mono, static_cast<float>(reach + 1));
        sg.ring &= ~sg.zone;
        sg.ring &= ~terrain();
        sg.ring &= ~groups_[gi].spawn_tiles;
        if (!sg.ring.is_empty()) {
            sieges_.push_back(std::move(sg));
        }
    }
#endif

    // One field rooted at every altar approach tile gives each group's banking
    // trip; computed once, so it costs nothing per turn.

    {
        bc::bitboard altar_visited;
        bc::distance_field& altar_field = altar_field_;
        altar_field.compute(terrain(), altar_goals_, altar_visited);
        bc::bitboard spawn_visited;
        bc::distance_field& spawn_field = spawn_field_;
        bc::bitboard spawn_walls = terrain();
        spawn_walls &= ~bc::map::spawn_region(team::ally);
        spawn_field.compute(spawn_walls, bc::map::spawn_region(team::ally), spawn_visited);
        for (vec2 t : bc::map::spawn_region(team::ally).positions()) {
            spawn_altar_dist_ = std::min(spawn_altar_dist_, altar_field.get(t));
        }
        for (auto& g : groups_) {
            const std::uint16_t sd = spawn_field.get(g.anchor);
            g.from_spawn = sd == bc::distance_field::unreachable ? 1e6f : static_cast<float>(sd);
            const std::uint16_t d = altar_field.get(g.anchor);
            g.altar_trip = d == bc::distance_field::unreachable ? 0.0f : static_cast<float>(d);
            int to_ally = 1 << 30, to_enemy = 1 << 30;
            for (vec2 t : ally_spawn) to_ally = std::min(to_ally, chebyshev(g.anchor, t));
            for (vec2 t : enemy_spawn) to_enemy = std::min(to_enemy, chebyshev(g.anchor, t));
            g.enemy_side = to_enemy < to_ally;
        }
    }
#if ZONE_MODE
    build_zones();
#endif
#if STATIONS
    build_stations();
#endif
#if SIEGE
    std::sort(sieges_.begin(), sieges_.end(), [this](const Siege& a, const Siege& b) {
        return groups_[static_cast<std::size_t>(a.group)].from_spawn < groups_[static_cast<std::size_t>(b.group)].from_spawn;
    });
#endif
}

// Buy Strength only. Abilities are 8-round cooldowns with one cast per turn, so
// a 2x-Focus nuke is ~25 damage/turn equivalent against 80-105 from basics.
// Monster emblem first (5 increments + 10% camp damage beats Power's 6), then
// Power forever, because a second emblem of a family adds no extra passive.
void Bot::buy_items() {
    auto& me = bc::self();

#if ENABLE_ALTAR_LOCKS || LOCK_DENY
    // 10 gold for an instant altar denial that also cancels any tribute
    // channel there and costs the enemy three attacks to clear. Carry limit 1.
    const auto lock = bc::consumable_type::altar_lock;
    if (me.consumables()[lock].count() == 0 && me.can_buy(lock)) {
        me.buy(lock);
    }
#endif

#if BUILD_PLAN > 0
    // The ladder's top two both stack DIFFERENT emblem families (each family's
    // passive counts once, families stack): Monster first (+10% camp damage),
    // then the damage-taken passives -- Jungle (-30% from camps) and Durability
    // (-10% all) -- in their Health versions, Power after that. Their casters
    // (Cassi 235 Focus, Stellar 230 by round 492) build Focus instead.
    {
        using it = bc::item_type;
        struct Stage { it shard; it emblem; };
        const auto type = me.champion_name();
#if BUILD_PLAN == 4 || BUILD_PLAN == 5
        // FOCUS_MASK: bit per champion_type that builds Focus.
        const bool caster = ((PRM.focus_mask >> static_cast<int>(type)) & 1) != 0;
#else
        const bool caster = type == bc::champion_type::cassi || type == bc::champion_type::stellar
#if BUILD_PLAN == 3
                            || type == bc::champion_type::tavi || type == bc::champion_type::willow
#endif
            ;
#endif
        std::vector<Stage> plan;
        const IntList& carry_ids = PRM.carry_plan;
        const IntList& caster_ids = PRM.caster_plan;
        const IntList& tank_ids = PRM.tank_plan;
        const bool tank = ((PRM.tank_mask >> static_cast<int>(type)) & 1) != 0;
        if (tank) {
            for (int id : tank_ids) {
                plan.push_back({it{static_cast<std::uint32_t>(id)}, it{static_cast<std::uint32_t>(id + 1)}});
            }
        } else if (caster) {
            for (int id : caster_ids) {
                plan.push_back({it{static_cast<std::uint32_t>(id)}, it{static_cast<std::uint32_t>(id + 1)}});
            }
        } else {
            for (int id : carry_ids) {
                plan.push_back({it{static_cast<std::uint32_t>(id)}, it{static_cast<std::uint32_t>(id + 1)}});
            }
        }
        const int filler_id = tank ? PRM.tank_filler : (caster ? PRM.caster_filler : PRM.carry_filler);
        const it filler{static_cast<std::uint32_t>(filler_id)};
        for (int round = 0; round < 4; ++round) {
            const auto now = me.item_count();
            it pick = filler;
            std::uint32_t need = 1000;
            for (const Stage& st : plan) {
                const bool is_power = (st.shard == it::power_shard_of_focus ||
                                       st.shard == it::power_shard_of_strength ||
                                       st.shard == it::power_shard_of_health);
                const std::uint32_t target_count = is_power ? 6 : 5;
                const std::uint32_t have = now[st.shard] + now[st.emblem] * target_count;
                if (have < target_count) {
                    pick = st.shard;
                    need = target_count - have;
                    break;
                }
            }
            const std::uint32_t affordable = std::min(need, me.gold_count() / pick.cost());
            if (affordable == 0 || !me.can_buy(pick, affordable)) {
                return;
            }
            me.buy(pick, affordable);
        }
        return;
    }
#endif

    // Shards add one growth increment. A Strength shard adds growth damage to
    // EVERY basic attack; a Focus shard adds mod*growth to one cast per 8 turns,
    // so its per-turn value is mod*growth/8. For Stellar that is 2.0*10/8 = 2.5
    // against 3.5*1.1 = 3.85 from Strength, so Strength should win even for a
    // caster. FOCUS_BUILD exists to test that claim rather than assume it, and
    // applies to champions whose Strength growth is poor enough to make the
    // comparison close.
#if FOCUS_CHAMPION == -2
    const bool focus_build = strength_growth_ < 4.0f;   // every poor-growth champion
#elif FOCUS_CHAMPION >= 0
    const bool focus_build = static_cast<int>(me.champion_name()) == FOCUS_CHAMPION;
#else
    const bool focus_build = false;
    (void)strength_growth_;
#endif
    // Emblem plan. Each FAMILY's passive only counts once, but different
    // families stack, so the second emblem can buy a second passive instead of
    // Power's single extra increment. Everything after the planned emblems is
    // Power (6 increments instead of 5).
    //   0 Monster +10% camp dmg   1 Jungle -30% camp dmg   2 Durability -10% dmg
    //   3 Treasure +20% gold      4 Jungle (health shards) 5 Home: recall 5 -> 3
    struct Family { bc::item_type shard; bc::item_type emblem; };
    const auto family = [focus_build](int f) -> Family {
        if (focus_build) {
            return {bc::item_type::monster_shard_of_focus, bc::item_type::monster_emblem_of_focus};
        }
        switch (f) {
            case 1: return {bc::item_type::jungle_shard_of_strength, bc::item_type::jungle_emblem_of_strength};
            case 2: return {bc::item_type::durability_shard_of_strength, bc::item_type::durability_emblem_of_strength};
            case 3: return {bc::item_type::treasure_shard_of_strength, bc::item_type::treasure_emblem_of_strength};
            case 4: return {bc::item_type::jungle_shard_of_health, bc::item_type::jungle_emblem_of_health};
            case 5: return {bc::item_type::home_shard_of_strength, bc::item_type::home_emblem_of_strength};
            default: return {bc::item_type::monster_shard_of_strength, bc::item_type::monster_emblem_of_strength};
        }
    };

    const auto power = focus_build ? bc::item_type::power_shard_of_focus
                                   : bc::item_type::power_shard_of_strength;

    // Buy in stages, never overshooting an emblem: a sixth shard of a finished
    // family adds no passive, so the remainder goes to the next stage.
    for (int stage = 0; stage < 3; ++stage) {
        const auto now = me.item_count();
        const auto have_now = [&now](const Family& f) { return now[f.shard] + now[f.emblem] * 5; };
        bc::item_type pick = power;
        std::uint32_t need = 1000;
        const Family first = family(PRM.first_emblem_family);
        if (have_now(first) < 5) {
            pick = first.shard;
            need = 5 - have_now(first);
        } else if (PRM.second_emblem_family >= 0 && PRM.second_emblem_family != PRM.first_emblem_family && !focus_build) {
            const Family second = family(PRM.second_emblem_family);
            if (have_now(second) < 5) {
                pick = second.shard;
                need = 5 - have_now(second);
            }
        }
        const std::uint32_t affordable = std::min(need, me.gold_count() / pick.cost());
        if (affordable == 0 || !me.can_buy(pick, affordable)) {
            return;
        }
        me.buy(pick, affordable);
    }
}

// Place a carried lock on any altar within reach that is not already locked.
// Locks block only the opposing team, so there is no downside to locking an
// altar we also use.
bool Bot::try_place_lock() {
#if LOCK_DENY
    {
        // Targeted denial. A lock cancels EVERY channel at its altar and then
        // blocks the other team's tributes until hit three times, so it is
        // only placed where an enemy is mid-tribute and none of ours is: their
        // channel (often a 40-60 gem bag, 4-6 turns in) is lost and they must
        // clear it or walk to another altar.
        auto& me = bc::self();
        const auto lock = bc::consumable_type::altar_lock;
        if (me.consumables()[lock].count() > 0) {
            const vec2 from = me.position();
            const int range = bc::constants::submit_gems_range;
            bc::bitboard everyone = bc::vision::champion_tiles();
            for (vec2 a : altars_) {
                if (chebyshev(from, a) > 2 || bc::vision::has_altar_lock(a) || ally_lock_known(a)) {
                    continue;
                }
                bool enemy_channel = false;
                bool ally_channel = false;
                for (vec2 t : everyone.positions()) {
                    if (chebyshev(t, a) > range || !bc::vision::has_champion(t)) {
                        continue;
                    }
                    const auto c = bc::vision::champion_at(t);
                    if (!c.is_submitting_gems()) {
                        continue;
                    }
                    if (c.is_enemy()) {
                        enemy_channel = enemy_channel || c.gem_count() >= PRM.lock_deny_min_bag;
                    } else {
                        ally_channel = true;
                    }
                }
#if LOCK_DENY == 2
                // A lock blocks only the OTHER team, so any altar nobody of
                // ours is channelling at is worth locking: they must spend
                // three hits or walk elsewhere.
                const bool want = !ally_channel;
#else
                const bool want = enemy_channel && !ally_channel;
#endif
                if (want && place_lock(a)) {
                    return true;
                }
            }
        }
    }
#endif
#if !ENABLE_ALTAR_LOCKS
    return false;
#else
    auto& me = bc::self();
    const auto lock = bc::consumable_type::altar_lock;
    if (me.consumables()[lock].count() == 0) {
        return false;
    }
    const vec2 from = me.position();
    // Placing a lock cancels EVERY tribute channel at that altar, ours
    // included. Locking altars on our own side therefore sabotages our own
    // banking, which is why locking everything in reach lost 16/18.
#if LOCK_ENEMY_ONLY
    const auto& candidates = enemy_altars_;
#else
    const auto& candidates = altars_;
#endif
    for (vec2 a : candidates) {
        if (chebyshev(from, a) > 2 || bc::vision::has_altar_lock(a) || ally_lock_known(a)) {
            continue;
        }
        if (place_lock(a)) {
            return true;
        }
    }
    return false;
#endif
}

// An altar outside our vision hides every lock on it: has_altar_lock(), the
// occupancy boards and altar_locks() all report nothing (eight: altar 20,15
// never visible from the placing tile, 1.6-4.8k "allied lock cannot be
// replaced" errors a game). A visible altar is ground truth, so the memory only
// answers for hidden ones.
bool Bot::ally_lock_known(vec2 altar) {
    if (ally_lock_mem_.size() != altars_.size()) {
        ally_lock_mem_.assign(altars_.size(), 0u);
    }
    for (std::size_t a = 0; a < altars_.size(); ++a) {
        if (altars_[a] != altar) {
            continue;
        }
        if (bc::vision::visible_tiles().is_set(altar)) {
            ally_lock_mem_[a] = bc::vision::altar_lock_tiles(team::ally).is_set(altar) ? bc::round_number() : 0u;
            return false;  // the caller's has_altar_lock() already answered
        }
        return ally_lock_mem_[a] != 0u && bc::round_number() - ally_lock_mem_[a] <= PRM.lock_memory_rounds;
    }
    return false;
}

// Place our lock. The only expected refusal is an allied lock we could not see
// (error 120): remember it and carry on with the turn instead of ending it.
bool Bot::place_lock(vec2 altar) {
    auto& me = bc::self();
    if (ally_lock_mem_.size() != altars_.size()) {
        ally_lock_mem_.assign(altars_.size(), 0u);
    }
    std::size_t index = altars_.size();
    for (std::size_t a = 0; a < altars_.size(); ++a) {
        if (altars_[a] == altar) {
            index = a;
        }
    }
    bool placed = false;
    bool already_ours = false;
    try {
        placed = me.consumables()[bc::consumable_type::altar_lock].use(altar);
    } catch (const bc::error& e) {
        if (e.code() != bc::error_code::invalid_action_altar_lock_already_locked) {
            throw;
        }
        already_ours = true;
#if LOCK_DIAG
        std::cout << "LOCKFIX," << bc::round_number() << ",hidden-ally," << altar.x << ',' << altar.y << '\n';
#endif
    }
    if ((placed || already_ours) && index < altars_.size()) {
        ally_lock_mem_[index] = std::max(1u, bc::round_number());
    }
#if LOCK_DIAG
    if (placed) {
        std::cout << "LOCKFIX," << bc::round_number() << ",placed," << altar.x << ',' << altar.y << '\n';
    }
#endif
    return placed;
}

// A stun cancels a tribute or recall channel outright -- damage does not. This
// is the cheap way to strand an enemy carrying a full bag.
bool Bot::try_stun_enemy() {
    auto& me = bc::self();
    if (!me.can_cast()) {
        return false;
    }
    const auto abilities = me.abilities();
    for (int i = 0; i < 2; ++i) {
        const auto& ab = abilities[i];
        if (!ab.is_cc() || !ab.is_ready() || !ab.can_target_enemies()) {
            continue;
        }
        bc::bitboard targets = ab.valid_tiles();
        targets &= bc::vision::champion_tiles(team::enemy);
        std::vector<vec2> tiles;
        for (vec2 t : targets.positions()) {
            if (bc::vision::has_champion(t)) {
                tiles.push_back(t);  // champion_tiles() can lag a move made this round
            }
        }
        if (tiles.empty()) {
            continue;
        }
        // Prefer someone mid-channel: stunning them destroys the channel.
        vec2 best = tiles[0];
        for (vec2 t : tiles) {
            const auto c = bc::vision::champion_at(t);
            if (c.is_submitting_gems() || c.is_recalling()) {
                best = t;
                break;
            }
        }
        if (ab.use(bc::vision::champion_at(best))) {
            return true;
        }
    }
    return false;
}

// Dedicated altar camper: sit next to the altar the enemy must use, keep it
// locked, stun anyone who starts a channel, and bank whatever we take on the
// spot.
void Bot::ambush_turn() {
    auto& me = bc::self();
    if (try_place_lock()) {
        return;
    }
    if (try_stun_enemy()) {
        return;
    }
#if AMBUSH_BUSH
    // A camper fights champions only: hitting camps on the way in got it hurt
    // and sent home before it ever reached the altar.
    if (me.can_attack()) {
        bc::bitboard reach = me.attack_tiles();
        reach &= bc::vision::champion_tiles(team::enemy);
        const auto ts = reach.positions();
        if (!ts.empty() && bc::vision::has_champion(ts[0])) {
            me.attack(bc::vision::champion_at(ts[0]));
            return;
        }
    }
#else
    if (try_attack()) {
        return;
    }
#endif
    if (try_tribute()) {
        return;
    }
    if (!have_ambush_spot_) {
        return;
    }
    // Altars are impassable, so hold the ring of tiles around one.
    goals().clear();
#if AMBUSH_BUSH
    // The ladder's campers wait in a bush beside the altar: invisible from
    // outside, they stun every channel there (rows: 9 tributes cancelled).
    goals().draw_chebyshev(ambush_spot_, 2.0f);
    goals() &= bc::map::bushes();
    goals() &= ~terrain();
    if (goals().is_empty() || goals().is_set(me.position())) {
        if (goals().is_set(me.position())) {
            return;  // in place
        }
        goals().clear();
        goals().draw_chebyshev(ambush_spot_, 1.0f);
        goals().set(ambush_spot_, false);
    }
#else
    goals().draw_chebyshev(ambush_spot_, 1.0f);
    goals().set(ambush_spot_, false);
#endif
#if AMBUSH_BUSH
    {
        const bc::bitboard target = goals();
        bc::bitboard avoid;
        avoid.clear();
        for (const auto& g : groups_) {
            for (const Threat& t : g.threats) {
                avoid.draw_chebyshev(t.tile, static_cast<float>(t.range + 1));
            }
        }
        avoid &= ~target;
        if (step_towards_avoid(target, avoid)) {
            return;
        }
        goals() = target;
    }
#endif
    step_towards(goals());
}

// Attack a camp in range. With splash, prefer the tile with the most camps
// within radius 1, since every one of them takes full Strength.
namespace {

// Camps within radius 1 of a tile, counting the tile itself: what a splash
// basic or a radius-1 AoE cast at that tile would hit.
int camps_around(const bc::bitboard& camp_tiles, vec2 t) {
    int hits = 0;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            const vec2 n{t.x + dx, t.y + dy};
            if (bc::map::is_in_bounds(n) && camp_tiles.is_set(n)) {
                ++hits;
            }
        }
    }
    return hits;
}

bool excludes_walking(const bc::ability& ab) {
    const auto& info = ab.info();
    if (!info.has_value()) {
        return false;
    }
    return std::visit([](const auto& p) { return p.exclusive_with_movement; }, *info);
}

}  // namespace

int Bot::group_at(vec2 tile) const {
    const auto i = static_cast<std::size_t>(tile.y * bc::map::width() + tile.x);
    return i < group_of_.size() ? group_of_[i] : -1;
}

void Bot::refresh_others() {
    const std::uint32_t round = bc::round_number();
    if (others_round_ == round) {
        return;
    }
    others_round_ = round;
    bc::bitboard all = bc::vision::champion_tiles();
    all.set(bc::self().position(), false);
    others_ = all.positions();
}

// Measured with a scripted probe: with Varg adjacent to a wolf pair and Tavi
// shooting from range 3, Tavi took nothing and Varg took all 40/round; the
// moment Varg left, the 40/round moved to Tavi. On a distance tie Tavi was
// hit, so only STRICTLY closer counts as cover.
bool Bot::covered_at(int gi, vec2 from, const bc::bitboard& live) const {
    for (const Threat& t : groups_[static_cast<std::size_t>(gi)].threats) {
        if (!live.is_set(t.tile)) {
            continue;
        }
        const int mine = chebyshev(from, t.tile);
        if (mine > t.range) {
            continue;  // cannot reach us at all
        }
        bool nearer = false;
        for (vec2 o : others_) {
            if (chebyshev(o, t.tile) < mine) {
                nearer = true;
                break;
            }
        }
        if (!nearer) {
            return false;
        }
    }
    return true;
}

// Someone is engaged within 2 of every live member that hits back, so any
// attack position at range 3 will be covered.
bool Bot::tanked(int gi, const bc::bitboard& live) const {
    for (const Threat& t : groups_[static_cast<std::size_t>(gi)].threats) {
        if (!live.is_set(t.tile)) {
            continue;
        }
        bool near = false;
        for (vec2 o : others_) {
            if (chebyshev(o, t.tile) <= 2) {
                near = true;
                break;
            }
        }
        if (!near) {
            return false;
        }
    }
    return true;
}

// Could we finish this group alone from here and still be above the retreat
// line? Uses live health (camps never regenerate) and only our own Strength.
bool Bot::solo_ok(int gi, vec2 from, const bc::bitboard& live) {
    auto& me = bc::self();
    const Group& g = groups_[static_cast<std::size_t>(gi)];
    bc::bitboard members = g.spawn_tiles;
    members &= live;
    float hp = 0.0f;
    for (vec2 t : members.positions()) {
        hp += bc::vision::camp_at(t).health();
    }
    float dps = 0.0f;
    for (const Threat& t : g.threats) {
        if (live.is_set(t.tile) && chebyshev(from, t.tile) <= t.range) {
            dps += t.strength;
        }
    }
    const float turns = hp / std::max(1.0f, me.strength());
    return me.health() - turns * dps > me.max_health() * PRM.retreat_health;
}

// Whether a ranged champion standing on `from` may hit the camp on camp_tile.
bool Bot::may_strike(vec2 camp_tile, vec2 from, const bc::bitboard& live) {
    if (!ranged_) {
        return true;
    }
    const int gi = group_at(camp_tile);
    if (gi < 0 || gi == released_group_ || groups_[static_cast<std::size_t>(gi)].threats.empty()) {
        return true;
    }
    refresh_others();
    return covered_at(gi, from, live) || solo_ok(gi, from, live);
}

// One basic attack: an adjacent enemy first if we are healthy enough to trade,
// otherwise the camp whose splash (if we have it) hits the most. Writes the
// tile we hit into `hit`.
bool Bot::basic_attack(vec2& hit) {
    PROF_SCOPE(7);
    auto& me = bc::self();
    if (!me.can_attack()) {
        return false;
    }
    const auto range = me.attack_tiles();

    bc::bitboard enemies = range;
    enemies &= bc::vision::champion_tiles(team::enemy);
#if HUNT_SKIP_SPAWN
    enemies &= ~enemy_spawn_;
#endif
    if (!enemies.is_empty() && me.health() > me.max_health() * PRM.fight_health
#if FIGHT_ADV_X10 > 0
        // Do not open a fight we are losing by hitting a champion instead of
        // the camp in front of us.
        && local_power_ratio() >= FIGHT_ADV_X10 / 10.0f
#endif
    ) {
        std::vector<vec2> tiles;
        for (vec2 t : enemies.positions()) {
            if (bc::vision::has_champion(t)) {
                tiles.push_back(t);  // champion_tiles() can lag a move made this round
            }
        }
        if (!tiles.empty()) {
            vec2 pick = tiles[0];
#if ENEMY_TARGETING == 1
            // Lowest health first: the hit most likely to become a kill.
            float lowest = 1e9f;
            for (vec2 t : tiles) {
                const float h = bc::vision::champion_at(t).health();
                if (h < lowest) {
                    lowest = h;
                    pick = t;
                }
            }
#elif ENEMY_TARGETING == 2
            // Biggest bag first: a kill hands us every gem they carry.
            std::uint32_t most = 0;
            for (vec2 t : tiles) {
                const std::uint32_t g = bc::vision::champion_at(t).gem_count();
                if (g > most) {
                    most = g;
                    pick = t;
                }
            }
#endif
            me.attack(bc::vision::champion_at(pick));
            hit = pick;
            return true;
        }
    }

    // vision::camps() costs ~19.6k fuel; camp_tiles() is ~319 and we only need
    // the camps actually inside our attack range.
    bc::bitboard candidates = range;
    const auto camp_tiles = bc::vision::camp_tiles();
    candidates &= camp_tiles;
#if STATIONS
    if (my_station_ >= 0) {
        candidates &= stations_[static_cast<std::size_t>(my_station_)].tiles;  // never wake a nearby elk
    }
#endif
#if TANK_GATE
    std::vector<vec2> tiles;
    for (vec2 t : candidates.positions()) {
        if (may_strike(t, me.position(), camp_tiles)) {
            tiles.push_back(t);
        }
    }
#else
    auto tiles = candidates.positions();
#endif
#if FINISH_CHECK
    {
        bc::bitboard allies = bc::vision::champion_tiles(team::ally);
        allies.set(me.position(), false);
        std::vector<vec2> keep;
        for (vec2 t : tiles) {
            const int gi = group_at(t);
            if (gi >= 0 && !(target_confirmed_ && gi == target_) && hopeless_solo(gi, camp_tiles, allies)) {
                continue;  // let target choice decide whether this is still worth it
            }
            keep.push_back(t);
        }
        tiles = std::move(keep);
    }
#endif
    if (tiles.empty()) {
        return false;
    }

    vec2 best = tiles[0];
    if (splash_ && tiles.size() > 1) {
        int best_hits = -1;
        for (vec2 t : tiles) {
            const int h = camps_around(camp_tiles, t);
            if (h > best_hits) {
                best_hits = h;
                best = t;
            }
        }
    }
    {
        PROF_SCOPE(13);
        const std::uint64_t before = bc::fuel_remaining();
        me.attack(bc::vision::camp_at(best));
        const std::uint64_t after = bc::fuel_remaining();
        if (before > after) {
            attack_cost_ = before - after;
        }
    }
    hit = best;
    return true;
}

// Spend the turn's single ability cast on whichever ready slot is worth the
// most, valued with the engine's own oracles (damage_amount / heal_amount /
// shield_amount include items and passives), so every hero's kit gets used
// without hero-specific code.
//
// This replaced a loop that only ever cast `damage`/`aoe` kinds, and only on
// turns with nothing in attack range. That silently left unused: Tavi's 2.2x
// damage-and-stun (kind `cc`, his best ability), Ren's and Prism's equivalents,
// Willow's heal, and every cast on every turn we were already attacking -- the
// attack and the cast are separate allowances.
//
// Returns 0 if nothing was cast, 1 if the cast still allows walking this turn,
// 2 if it excludes walking.
int Bot::cast_best_ability(bool attacked, vec2 hit) {
    auto& me = bc::self();
    if (!me.can_cast()) {
        return 0;
    }
    const auto abilities = me.abilities();

    // is_ready() is ~594 fuel, so ask once per slot and bail early.
#if FUEL_PROFILE
    prof::Scope prof_setup_{8};
#endif
    bool ready[2] = {false, false};
    for (int i = 0; i < 2; ++i) {
        ready[i] = abilities[i].is_ready();
    }
    if (!ready[0] && !ready[1]) {
        return 0;
    }

    const float hp = me.health();
    const float max_hp = me.max_health();
    const auto camp_tiles = bc::vision::camp_tiles();
    const auto enemy_tiles = bc::vision::champion_tiles(team::enemy);
#if CC_HOLD
    bool enemy_near = false;
    {
        bc::bitboard close;
        close.clear();
        close.draw_chebyshev(me.position(), 8.0f);
        close &= enemy_tiles;
        close &= ~enemy_spawn_;
        enemy_near = !close.is_empty();
    }
#endif

    // Survival is weighted x2: a death costs 60 rounds and the whole bag.
    constexpr float survival_weight = 2.0f;
    // Damage on a champion is worth more than on a camp: it can become a kill.
    constexpr float champion_weight = 1.5f;
    constexpr float kill_bonus = 1000.0f;

    enum Mode { kSelf = 1, kCamp, kGround, kChampion };
    float best_value = 0.0f;
    int best_slot = -1;
    int best_mode = 0;
    vec2 best_tile{-1, -1};

    for (int i = 0; i < 2; ++i) {
        if (!ready[i]) {
            continue;
        }
        const auto& ab = abilities[i];
        float value = 0.0f;
        int mode = 0;
        vec2 tile{-1, -1};

        if (ab.is_shield()) {
            PROF_SCOPE(9);
#if SHIELD_MODE == 1
            // It lasts five turns on an eight-turn cooldown: cast it when hits
            // are actually coming, not while walking.
            bool incoming = hurt_last_ || in_enemy_danger();
            if (!incoming && attacked && bc::vision::has_camp(hit)) {
                const int gi = group_at(hit);
                incoming = gi >= 0 && !groups_[static_cast<std::size_t>(gi)].threats.empty();
            }
            if (incoming && hp < max_hp * PRM.shield_health) {
#else
            if (hp < max_hp * PRM.shield_health) {
#endif
                value = ab.shield_amount() * survival_weight;
                mode = kSelf;
            }
        } else if (ab.is_heal()) {
            PROF_SCOPE(10);
            bc::bitboard allies = ab.valid_tiles();
            allies &= bc::vision::champion_tiles(team::ally);
            allies.set(me.position(), false);
            for (vec2 t : allies.positions()) {
                if (!bc::vision::has_champion(t)) {
                    continue;  // champion_tiles() can lag a move made earlier this round
                }
                const auto ally = bc::vision::champion_at(t);
                if (ally.health() < ally.max_health() * PRM.heal_ally_health) {
                    const float v = ab.heal_amount(ally) * survival_weight;
                    if (v > value) {
                        value = v;
                        mode = kChampion;
                        tile = t;
                    }
                }
            }
        } else if (ab.is_attack_reset()) {
            if (attacked && bc::vision::has_camp(hit)
#if SKIRMISH
                && !skirmish_cast_
#endif
            ) {
                // The second basic splashes too.
                value = me.strength() * static_cast<float>(splash_ ? camps_around(camp_tiles, hit) : 1);
                mode = kSelf;
            } else if (attacked && bc::vision::has_champion(hit)) {
                value = me.strength() * champion_weight;
                mode = kSelf;
            }
        } else if (ab.is_damage() || ab.is_aoe_damage() || ab.is_cc()) {
            PROF_SCOPE(11);
            const float dmg = ab.damage_amount();
            if (dmg <= 0.0f) {
#if USE_PURE_STUN
                // A pure stun (Cassi's slot 1) deals nothing, so the damage
                // valuation skipped it and it was never cast. But it costs an
                // enemy its next action, and it cancels a tribute or recall
                // channel outright, which damage cannot.
                if (ab.is_cc() && ab.can_target_enemies()) {
                    bc::bitboard es = ab.valid_tiles();
                    es &= enemy_tiles;
                    for (vec2 t : es.positions()) {
                        if (!bc::vision::has_champion(t)) {
                            continue;  // champion_tiles() can lag a move made earlier this round
                        }
                        const auto enemy = bc::vision::champion_at(t);
                        if (enemy.champion_name() == bc::champion_type::marcella) {
                            continue;  // Marcella is immune to stuns!
                        }
                        float v = enemy.strength() * 2.0f;
                        if (enemy.is_submitting_gems() || enemy.is_recalling()) {
                            v += 400.0f;
                        }
                        if (v > value) {
                            value = v;
                            mode = kChampion;
                            tile = t;
                        }
                    }
                }
                if (value > best_value) {
                    best_value = value;
                    best_slot = i;
                    best_mode = mode;
                    best_tile = tile;
                }
#endif
                continue;
            }
            const auto in_range = ab.valid_tiles();
            if (ab.can_target_enemies()) {
                bc::bitboard es = in_range;
                es &= enemy_tiles;
                for (vec2 t : es.positions()) {
                    if (!bc::vision::has_champion(t)) {
                        continue;  // champion_tiles() can lag a move made earlier this round
                    }
                    const auto enemy = bc::vision::champion_at(t);
                    const float d = ab.damage_amount(enemy);
                    const bool kills = d >= enemy.health();
#if HUNT_SKIP_SPAWN
                    if (!kills && enemy_spawn_.is_set(t)) {
                        continue;  // healed back to full at its turn end
                    }
#endif
                    float v = d * champion_weight;
                    if (kills) {
                        v += kill_bonus;
                    }
#if AOE_CLUMP
                    // An area hit lands on every enemy around the target, and
                    // an area stun (Ryth) stops each of them.
                    int caught = 1;
                    float caught_str = enemy.strength();
                    if (ab.is_aoe_damage()) {
                        bc::bitboard around;
                        around.clear();
                        around.draw_chebyshev(t, 1.0f);
                        around &= enemy_tiles;
                        around.set(t, false);
                        for (vec2 o : around.positions()) {
                            if (!bc::vision::has_champion(o)) {
                                continue;
                            }
                            ++caught;
                            caught_str += bc::vision::champion_at(o).strength();
                        }
                        v *= static_cast<float>(caught);
                    }
                    const bool stuns = ab.is_cc() || (ab.is_aoe_damage() && ab.info()
                                       && std::get_if<bc::ability_aoe_damage>(&*ab.info())
                                       && std::get_if<bc::ability_aoe_damage>(&*ab.info())->duration > 0);
#else
                    const float caught_str = enemy.strength();
                    const bool stuns = ab.is_cc();
#endif
#if STUN_VALUE_X10 > 0
                    if (stuns && enemy.champion_name() != bc::champion_type::marcella) {
                        // A stunned champion loses its next turn: the hits it
                        // will not make, plus a cancelled tribute channel.
                        v += (STUN_VALUE_X10 / 10.0f) * caught_str;
                        if (enemy.is_submitting_gems()) {
                            v += 400.0f;
                        }
#if PEEL_BONUS > 0
                        // Peel: it is about to hit a hurt ally of ours.
                        {
                            const int reach = enemy.attack_range() > 1 ? 3 : 2;
                            bc::bitboard near_allies;
                            near_allies.clear();
                            near_allies.draw_chebyshev(t, static_cast<float>(reach));
                            near_allies &= bc::vision::champion_tiles(team::ally);
                            for (vec2 o : near_allies.positions()) {
                                if (!bc::vision::has_champion(o)) {
                                    continue;
                                }
                                const auto ally = bc::vision::champion_at(o);
                                if (ally.health() < ally.max_health() * 0.5f) {
                                    v += static_cast<float>(PEEL_BONUS);
                                    break;
                                }
                            }
                        }
#endif
                    }
#else
                    (void)stuns;
                    (void)caught_str;
#endif
#if CC_CHANNEL_BONUS
                    // Damage does not interrupt a tribute, but a stun cancels
                    // it outright: Tavi's and Prism's damaging stuns were only
                    // valued for their damage.
                    if (ab.is_cc() && enemy.champion_name() != bc::champion_type::marcella && (enemy.is_submitting_gems() || enemy.is_recalling())) {
                        v += 400.0f + 10.0f * static_cast<float>(enemy.gem_count());
                    }
#endif
                    if (v > value) {
                        value = v;
                        mode = kChampion;
                        tile = t;
                    }
                }
            }
            bc::bitboard cs = in_range;
            cs &= camp_tiles;
#if SKIRMISH
            if (skirmish_cast_) {
                cs.clear();  // mid-fight: champions only
            }
#endif
#if CC_HOLD
            if (ab.is_cc() && enemy_near) {
                cs.clear();  // keep the stun for the fight that is coming
            }
#endif
#if STATIONS
            if (my_station_ >= 0) {
                cs &= stations_[static_cast<std::size_t>(my_station_)].tiles;
            }
#endif
            for (vec2 t : cs.positions()) {
#if TANK_GATE
                // From out of the group's reach this is free damage; from
                // inside it, the same rule as a basic attack.
                if (!may_strike(t, me.position(), camp_tiles)) {
                    continue;
                }
#endif
                const float v = ab.is_aoe_damage() ? dmg * static_cast<float>(camps_around(camp_tiles, t)) : dmg;
                if (v > value) {
                    value = v;
                    mode = ab.can_target_camps() ? kCamp : kGround;
                    tile = t;
                }
            }
        } else if (ab.is_dash()) {
            if (const auto* dash_info = ab.info() ? std::get_if<bc::ability_dash>(&*ab.info()) : nullptr) {
                if ((dash_info->modifier > 0.0f || dash_info->duration > 0) && bc::fuel_remaining() > 30000) {
                    const auto valid = ab.valid_tiles();
                    const float missing_pct = std::clamp(1.0f - (hp / max_hp), 0.0f, 1.0f);
                    const float dmg_mult = 1.0f + 0.5f * missing_pct;
                    const float base_dmg = me.focus() * dash_info->modifier * dmg_mult;

                    bc::bitboard close_enemies;
                    close_enemies.clear();
                    close_enemies.draw_chebyshev(me.position(), 3.0f);
                    close_enemies &= enemy_tiles;
                    close_enemies &= ~enemy_spawn_;

                    const bool camp_target = attacked && hit.x >= 0 && bc::vision::has_camp(hit);
                    if (!close_enemies.is_empty() || camp_target) {
                        blocked().reachable_tiles_into(me.position(), 2, frontier(), scratch(), reach());
                        bc::bitboard options = reach();
                        options &= valid;
                        options.set(me.position(), false);
                        options &= ~enemy_spawn_;

                        bc::bitboard targets = close_enemies;
                        if (camp_target) targets.set(hit, true);
                        bc::bitboard interesting;
                        interesting.clear();
                        for (vec2 tgt : targets.positions()) {
                            interesting.draw_chebyshev(tgt, dash_info->radius);
                        }
                        options &= interesting;

                        for (vec2 landing : options.positions()) {
                            if (bc::fuel_remaining() < 15000) break;
                            bc::bitboard splash;
                            splash.clear();
                            splash.draw_chebyshev(landing, dash_info->radius);

                            bc::bitboard foes_hit = splash;
                            foes_hit &= close_enemies;

                            if (!foes_hit.is_empty()) {
                                float v = 0.0f;
                                for (vec2 et : foes_hit.positions()) {
                                    if (!bc::vision::has_champion(et)) continue;
                                    const auto enemy = bc::vision::champion_at(et);
                                    const bool kills = base_dmg >= enemy.health();
                                    v += base_dmg * champion_weight;
                                    if (kills) v += kill_bonus;
                                    if (dash_info->duration > 0 && enemy.champion_name() != bc::champion_type::marcella) {
                                        v += (STUN_VALUE_X10 / 10.0f) * enemy.strength() + (enemy.is_submitting_gems() ? 400.0f : 0.0f);
                                    }
                                }
                                if (v > value) {
                                    value = v;
                                    mode = kGround;
                                    tile = landing;
                                }
                            } else if (camp_target) {
                                bc::bitboard camps_hit = splash;
                                camps_hit &= camp_tiles;
                                if (!camps_hit.is_empty()) {
                                    float v = 0.0f;
                                    for (vec2 ct : camps_hit.positions()) {
                                        if (!bc::vision::has_camp(ct)) continue;
                                        v += std::min(bc::vision::camp_at(ct).health(), base_dmg);
                                    }
                                    if (v > value) {
                                        value = v;
                                        mode = kGround;
                                        tile = landing;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        if (value > best_value) {
            best_value = value;
            best_slot = i;
            best_mode = mode;
            best_tile = tile;
        }
    }
    if (best_slot < 0) {
        return 0;
    }

    const auto& ab = abilities[best_slot];
    PROF_SCOPE(12);
    // A cast costs ~use_cost_ and an attack reset adds a second attack on top.
    // Running out mid-action suspends the bot and forfeits the turn, so skip
    // the bonus action rather than risk it.
    {
        const std::uint64_t need = use_cost_ + (ab.is_attack_reset() ? attack_cost_ : 0) + 8000;
        if (bc::fuel_remaining() < need) {
            return 0;
        }
    }
    bool ok = false;
    const std::uint64_t use_before = bc::fuel_remaining();
    {
    PROF_SCOPE(14);
    switch (best_mode) {
        case kSelf: ok = ab.use(); break;
        case kCamp: ok = ab.use(bc::vision::camp_at(best_tile)); break;
        case kGround:
            try {
                ok = ab.use(best_tile);
            } catch (const bc::error&) {
                ok = false;
            }
            break;
        case kChampion:
            // Vision can lag a move made earlier this round (engine error 98).
            if (bc::vision::has_champion(best_tile)) {
                ok = ab.use(bc::vision::champion_at(best_tile));
            }
            break;
        default: break;
    }
    }
    {
        const std::uint64_t use_after = bc::fuel_remaining();
        if (ok && use_before > use_after) {
            use_cost_ = use_before - use_after;
        }
    }
    if (!ok) {
        return 0;
    }
    if (ab.is_attack_reset() && me.can_attack()) {
        if (bc::vision::has_camp(hit)) {
            me.attack(bc::vision::camp_at(hit));
        } else if (bc::vision::has_champion(hit)) {
            me.attack(bc::vision::champion_at(hit));
        }
    }
    return excludes_walking(ab) ? 2 : 1;
}

bool Bot::cast_post_move_ability(vec2 hit) {
    auto& me = bc::self();
    if (!me.can_cast()) {
        return false;
    }
    const auto abilities = me.abilities();
    for (int i = 0; i < 2; ++i) {
        const auto& ab = abilities[i];
        if (!ab.is_ready() || excludes_walking(ab)) {
            continue;
        }
        if (ab.is_attack_reset()) {
            if (!me.can_attack()) {
                if (ab.use()) {
                    if (me.can_attack()) {
                        if (hit.x >= 0 && bc::vision::has_champion(hit)) {
                            me.attack(bc::vision::champion_at(hit));
                        } else if (hit.x >= 0 && bc::vision::has_camp(hit)) {
                            me.attack(bc::vision::camp_at(hit));
                        } else {
                            vec2 new_hit{-1, -1};
                            basic_attack(new_hit);
                        }
                    }
                    return true;
                }
            }
        } else if (ab.is_shield()) {
            if (me.health() < me.max_health() * PRM.shield_health) {
                if (ab.use()) return true;
            }
        } else if (ab.is_heal()) {
            bc::bitboard allies = ab.valid_tiles();
            allies &= bc::vision::champion_tiles(team::ally);
            allies.set(me.position(), false);
            for (vec2 t : allies.positions()) {
                if (bc::vision::has_champion(t)) {
                    auto ally = bc::vision::champion_at(t);
                    if (ally.health() < ally.max_health() * PRM.heal_ally_health) {
                        if (ab.use(ally)) return true;
                    }
                }
            }
        } else if (ab.is_cc() && ab.can_target_enemies()) {
            bc::bitboard es = ab.valid_tiles();
            es &= bc::vision::champion_tiles(team::enemy);
            es &= ~enemy_spawn_;
            for (vec2 t : es.positions()) {
                if (bc::vision::has_champion(t)) {
                    if (ab.use(bc::vision::champion_at(t))) return true;
                }
            }
        }
    }
    return false;
}

bool Bot::try_attack() {
    PROF_SCOPE(2);
    auto& me = bc::self();
    if (me.can_attack()) {
        for (const auto& enemy_lock : bc::vision::altar_locks(team::enemy)) {
            if (chebyshev(me.position(), enemy_lock.position()) <= me.attack_range()) {
                me.attack(enemy_lock);
                return true;
            }
        }
    }
    vec2 hit{-1, -1};
    const bool attacked = basic_attack(hit);
    if (attacked) {
        cast_best_ability(true, hit);
    }
    return attacked;
}

int Bot::use_abilities() {
    PROF_SCOPE(3);
    return cast_best_ability(false, vec2{-1, -1});
}

// One distance field per altar (~2.5k fuel each), spread over turns: lanes has
// 18 altars, too many for the first turn's budget alongside the camp cache.
void Bot::fill_altar_routes() {
#if ROUTE_BANK
    if (altar_rings_.empty()) {
        for (vec2 a : altars_) {
            bc::bitboard ring;
            ring.clear();
            ring.draw_chebyshev(a, static_cast<float>(bc::constants::submit_gems_range));
            ring &= ~terrain();
            altar_rings_.push_back(ring);
        }
    }
    while (altar_to_group_.size() < altars_.size() && bc::fuel_remaining() > 70000) {
        const auto& ring = altar_rings_[altar_to_group_.size()];
        bc::bitboard reached;
        bc::distance_field f;
        f.compute(terrain(), ring, reached);
        std::vector<std::uint16_t> d;
        d.reserve(groups_.size());
        for (const auto& g : groups_) {
            d.push_back(f.get(g.anchor));
        }
        altar_to_group_.push_back(std::move(d));
    }
#endif
}

// Bank gems. Duration is ceil(gems/10) owner turn ends, so tributing in tens is
// what keeps exposure down.
bool Bot::try_tribute(std::uint32_t min_bag) {
    PROF_SCOPE(4);
    auto& me = bc::self();
    const std::uint32_t carried = me.gem_count();
    if (carried == 0) {
        return false;
    }

    // Was: rebuild the altar list with positions() (~1.1k), re-query our own
    // position per altar, and on the walking path call has_altar_lock() plus
    // draw_chebyshev() for every altar -- 18 of them on lanes, which is where
    // the remaining fuel suspensions were. Approach rings are static and built
    // once; only ENEMY locks block us, and those are one host call.
    const vec2 pos = me.position();
    auto enemy_locks = bc::vision::altar_lock_tiles(team::enemy);
#if LOCK_MEMORY
    {
        const std::uint32_t r = bc::round_number();
        if (lock_mem_.size() != altars_.size()) {
            lock_mem_.assign(altars_.size(), 0u);
        }
        const bc::bitboard visible = bc::vision::visible_tiles();
        for (std::size_t a = 0; a < altars_.size(); ++a) {
            const vec2 t = altars_[a];
            if (visible.is_set(t)) {
                lock_mem_[a] = enemy_locks.is_set(t) ? r : 0u;
            } else if (lock_mem_[a] != 0u && r - lock_mem_[a] <= PRM.lock_memory_rounds) {
                enemy_locks.set(t, true);
            }
        }
    }
#endif
    const bool any_locks = !enemy_locks.is_empty();

    for (vec2 altar : altars_) {
        if (chebyshev(pos, altar) <= bc::constants::submit_gems_range
            && !(any_locks && enemy_locks.is_set(altar))) {
            me.submit_gems(altar);
            return true;
        }
    }

#if CLEAR_LOCKS
    if (any_locks && me.can_attack()) {
        bc::bitboard reach_locks = me.attack_tiles();
        reach_locks &= enemy_locks;
        if (!reach_locks.is_empty()) {
            for (const auto& enemy_lock : bc::vision::altar_locks(team::enemy)) {
                if (reach_locks.is_set(enemy_lock.position())) {
#if LOCK_DIAG
                    std::cout << "LOCKFIX," << bc::round_number() << ",hit-enemy," << enemy_lock.position().x << ','
                              << enemy_lock.position().y << ',' << enemy_lock.hits_remaining() << '\n';
#endif
                    me.attack(enemy_lock);
                    return true;
                }
            }
        }
    }
#endif

    if (carried < min_bag) {
        return false;
    }
#if ROUTE_BANK
    // Bank at the altar that costs the least on the way to where we are going
    // next, not the one nearest to us: altar walks were 19% of all turns in a
    // solo monolith game. With ROUTE_BANK 2, a small bag is only banked when
    // the detour is short; a long detour waits until the bag is worth it.
    if (target_ >= 0 && altar_to_group_.size() == altars_.size() && !altars_.empty()) {
        here().clear();
        here().set(pos, true);
        field().compute(terrain(), here(), visited());
        const std::uint16_t direct = field().get(groups_[static_cast<std::size_t>(target_)].anchor);
        int best = -1;
        std::uint32_t best_cost = 1u << 30;
        for (std::size_t a = 0; a < altars_.size(); ++a) {
            if (any_locks && enemy_locks.is_set(altars_[a])) {
                continue;
            }
            std::uint32_t to_altar = 1u << 30;
            for (vec2 t : altar_rings_[a].positions()) {
                to_altar = std::min<std::uint32_t>(to_altar, field().get(t));
            }
            const std::uint16_t onward = altar_to_group_[a][static_cast<std::size_t>(target_)];
            if (to_altar >= bc::distance_field::unreachable || onward == bc::distance_field::unreachable) {
                continue;
            }
            const std::uint32_t cost = to_altar + onward;
            if (cost < best_cost) {
                best_cost = cost;
                best = static_cast<int>(a);
            }
        }
        if (best >= 0) {
#if ROUTE_BANK == 2
            const std::uint32_t detour = direct == bc::distance_field::unreachable
                                             ? 0u
                                             : (best_cost > direct ? best_cost - direct : 0u);
            if (detour > PRM.route_detour && carried < PRM.tribute_big && min_bag > 1) {
                return false;
            }
#else
            (void)direct;
#endif
            return step_towards(altar_rings_[static_cast<std::size_t>(best)]);
        }
    }
#endif
    goals().clear();
    for (vec2 altar : altars_) {
        if (any_locks && enemy_locks.is_set(altar)) {
            // Locked by enemy: target tiles within attack range to break the lock!
            goals().draw_chebyshev(altar, static_cast<float>(me.attack_range()));
        } else {
            // Unlocked: target tiles within submit gems range to tribute!
            goals().draw_chebyshev(altar, static_cast<float>(bc::constants::submit_gems_range));
        }
    }
    goals() &= ~terrain();
    const bc::bitboard bank_goals = goals();
    if (bank_goals.is_set(pos)) {
        if (any_locks && me.can_attack()) {
            for (const auto& enemy_lock : bc::vision::altar_locks(team::enemy)) {
                if (chebyshev(pos, enemy_lock.position()) <= me.attack_range()) {
                    me.attack(enemy_lock);
                    return true;
                }
            }
        }
        if (me.can_attack() && try_attack()) {
            return true;
        }
        return true;
    }
    return bank_step(bank_goals);
}

// One step toward an altar. With a fresh danger zone the walk keeps out of it
// (Varg on collision stepped out of spawn into a waiting enemy, fled, and did it
// again 36 times); a step blocked right by the altar waits for the tile
// instead of wandering off and back (Prism on lanes, 10 turns, behind an ally
// mid-channel).
bool Bot::bank_step(const bc::bitboard& goal_tiles) {
    auto& me = bc::self();
    const std::uint32_t round = bc::round_number();
    const std::uint32_t ours = bc::global_submitted_gems(team::ally);
    const std::uint32_t carried = me.gem_count();
    const bool rush_win = (ours + carried >= bc::constants::winning_gems);
    if (rush_win) {
        if (goal_tiles.is_set(me.position())) {
            if (me.can_attack()) {
                for (const auto& enemy_lock : bc::vision::altar_locks(team::enemy)) {
                    if (chebyshev(me.position(), enemy_lock.position()) <= me.attack_range()) {
                        me.attack(enemy_lock);
                        return true;
                    }
                }
                if (try_attack()) return true;
            }
            return true;
        }
        if (step_towards(goal_tiles)) {
            bank_wait_ = 0;
            return true;
        }
        if (me.can_attack() && try_attack()) {
            return true;
        }
    }
#if ANTI_BOUNCE && BANK_AVOID
    if (round < danger_until_) {
        if (round < bounce_lock_until_ && danger_zone_.is_set(me.position())) {
            return true;  // hold: every way forward is back into their reach
        }
        if (step_towards_avoid(goal_tiles, danger_zone_)) {
            bank_wait_ = 0;
            bank_hold_ = 0;
            return true;
        }
        if (round < bounce_lock_until_) {
            return true;
        }
#if BANK_HOLD > 0
        // Every way to an altar runs through the reach of the enemies we just
        // left: wait outside it for a few turns instead of walking in and
        // fleeing straight back out (tribute <-> flee was a common dance).
        if (++bank_hold_ <= BANK_HOLD) {
            return true;
        }
#endif
    } else {
        bank_hold_ = 0;
    }
#endif
    if (goal_tiles.is_set(me.position())) {
        if (me.can_attack()) {
            for (const auto& enemy_lock : bc::vision::altar_locks(team::enemy)) {
                if (chebyshev(me.position(), enemy_lock.position()) <= me.attack_range()) {
                    me.attack(enemy_lock);
                    return true;
                }
            }
            if (try_attack()) return true;
        }
        return true;
    }
    if (step_towards(goal_tiles)) {
        bank_wait_ = 0;
        return true;
    }
    if (me.can_attack() && try_attack()) {
        return true;
    }
#if TRIBUTE_WAIT > 0
    bc::bitboard near;
    near.clear();
    near.draw_chebyshev(me.position(), 3.0f);
    near &= goal_tiles;
    if (!near.is_empty() && ++bank_wait_ <= TRIBUTE_WAIT) {
        return true;  // an ally is on the approach tile; it will be free soon
    }
#endif
    (void)round;
    return false;
}

// Vision is per champion (handbook: "vision is not shared among allies"), so a
// respawn timer one champion sees is unknown to the rest, who may walk to a
// camp someone just captured. Shared memory bytes 0-5 hold two events
// [group + 1, back_at_round (u16)]; everyone reads them every turn.
void Bot::post_respawn(int group, std::uint32_t back_at) const {
#if SHARE_RESPAWNS == 2
    // Compact single event in bytes 6-7 (claims v2 owns 0-5):
    // [group + 1 : 6 bits | back_at / 4 : 10 bits], rounded up.
    const std::uint32_t q = std::min<std::uint32_t>((back_at + 3u) / 4u, 1023u);
    const std::uint16_t v = static_cast<std::uint16_t>(((group + 1) & 0x3F) | (q << 6));
    const std::uint8_t buf2[2] = {static_cast<std::uint8_t>(v & 0xFFu), static_cast<std::uint8_t>(v >> 8)};
    bc::shared_memory.write(6, std::span<const std::uint8_t>{buf2, 2});
    return;
#endif
#if SHARE_RESPAWNS
    std::uint8_t buf[6] = {};
    bc::shared_memory.read(0, std::span<std::uint8_t>{buf, 6});
    const auto when = [&buf](int slot) { return static_cast<std::uint32_t>(buf[slot * 3 + 1]) | (static_cast<std::uint32_t>(buf[slot * 3 + 2]) << 8); };
    for (int slot = 0; slot < 2; ++slot) {
        if (buf[slot * 3] == static_cast<std::uint8_t>(group + 1) && when(slot) == (back_at & 0xFFFFu)) {
            return;  // already posted
        }
    }
    // Overwrite the slot that is empty or comes back soonest (most stale).
    const int slot = buf[0] == 0 ? 0 : buf[3] == 0 ? 1 : (when(0) <= when(1) ? 0 : 1);
    buf[slot * 3] = static_cast<std::uint8_t>(group + 1);
    buf[slot * 3 + 1] = static_cast<std::uint8_t>(back_at & 0xFFu);
    buf[slot * 3 + 2] = static_cast<std::uint8_t>((back_at >> 8) & 0xFFu);
    bc::shared_memory.write(0, std::span<const std::uint8_t>{buf, 6});
#else
    (void)group;
    (void)back_at;
#endif
}

void Bot::read_respawns() {
#if SHARE_RESPAWNS == 2
    {
        std::uint8_t buf2[2] = {};
        bc::shared_memory.read(6, std::span<std::uint8_t>{buf2, 2});
        const std::uint16_t v = static_cast<std::uint16_t>(buf2[0] | (buf2[1] << 8));
        const int g = static_cast<int>(v & 0x3F) - 1;
        const std::uint32_t back_at = static_cast<std::uint32_t>(v >> 6) * 4u;
        if (g >= 0 && g < static_cast<int>(groups_.size()) && back_at > bc::round_number()
            && back_at > groups_[static_cast<std::size_t>(g)].back_at_round) {
            groups_[static_cast<std::size_t>(g)].back_at_round = back_at;
        }
    }
    return;
#endif
#if SHARE_RESPAWNS
    std::uint8_t buf[6] = {};
    bc::shared_memory.read(0, std::span<std::uint8_t>{buf, 6});
    const std::uint32_t round = bc::round_number();
    for (int slot = 0; slot < 2; ++slot) {
        const int g = static_cast<int>(buf[slot * 3]) - 1;
        if (g < 0 || g >= static_cast<int>(groups_.size())) {
            continue;
        }
        const std::uint32_t back_at = static_cast<std::uint32_t>(buf[slot * 3 + 1])
                                    | (static_cast<std::uint32_t>(buf[slot * 3 + 2]) << 8);
        if (back_at > round && back_at > groups_[static_cast<std::size_t>(g)].back_at_round) {
            groups_[static_cast<std::size_t>(g)].back_at_round = back_at;
        }
    }
#endif
}

// Tribute denial rush. A tributing enemy stands still at a known altar for
// ceil(gems/10) turns. Whoever sees one posts [altar + 1, round, gems] in shared
// memory bytes 0-2; a teammate carrying a lock and close enough walks over and
// locks it (LOCK_DENY places the lock once within 2 tiles), cancelling the
// channel. Vision is per champion, so without the post only a champion that
// happens to be standing there could react.
bool Bot::deny_rush() {
#if DENY_RUSH
    auto& me = bc::self();
    const std::uint32_t round = bc::round_number();
    // Post what we see.
    {
        bc::bitboard enemies = bc::vision::champion_tiles(team::enemy);
        for (vec2 t : enemies.positions()) {
            if (!bc::vision::has_champion(t)) {
                continue;
            }
            const auto c = bc::vision::champion_at(t);
            if (!c.is_submitting_gems() || c.gem_count() < PRM.deny_rush_min_bag) {
                continue;
            }
            for (std::size_t a = 0; a < altars_.size(); ++a) {
                if (chebyshev(t, altars_[a]) <= bc::constants::submit_gems_range) {
                    std::uint8_t buf[3] = {static_cast<std::uint8_t>(a + 1), static_cast<std::uint8_t>(round & 0xFFu),
                                           static_cast<std::uint8_t>(std::min<std::uint32_t>(c.gem_count(), 255))};
                    bc::shared_memory.write(0, std::span<const std::uint8_t>{buf, 3});
                    break;
                }
            }
        }
    }
    // Respond if we carry a lock and the post is fresh and close.
    const auto lock = bc::consumable_type::altar_lock;
    if (me.consumables()[lock].count() == 0) {
        return false;
    }
    std::uint8_t buf[3] = {};
    bc::shared_memory.read(0, std::span<std::uint8_t>{buf, 3});
    const int a = static_cast<int>(buf[0]) - 1;
    if (a < 0 || a >= static_cast<int>(altars_.size())) {
        return false;
    }
    const std::uint32_t age = (round - buf[1]) & 0xFFu;
    // A tribute takes ceil(gems/10) turns; come only if we can get there in time.
    const std::uint32_t channel = (static_cast<std::uint32_t>(buf[2]) + 9u) / 10u;
    if (age > channel) {
        return false;
    }
    const vec2 altar = altars_[static_cast<std::size_t>(a)];
    const int d = chebyshev(me.position(), altar);
    if (d <= 2 || d > PRM.deny_rush_range || static_cast<std::uint32_t>(d - 2) + age > channel + 1) {
        return false;  // already in placing range (LOCK_DENY handles it), or too far to matter
    }
    if (bc::vision::has_altar_lock(altar)) {
        return false;
    }
    bc::bitboard ring;
    ring.clear();
    ring.draw_chebyshev(altar, 2.0f);
    ring &= ~terrain();
    return step_towards(ring);
#else
    return false;
#endif
}

// Territories. Every body computes the same partition from static map data:
// our-side groups sorted by angle around our spawn, cut into one contiguous
// sector per body with balanced value. No messages needed.
void Bot::build_zones() {
#if ZONE_MODE
    zone_.assign(groups_.size(), -1);
    if (body_count_ <= 0 || my_slot_ < 0) {
        return;
    }
    const auto spawn = bc::map::spawn_region(team::ally).positions();
    float cx = 0.0f, cy = 0.0f;
    for (vec2 t : spawn) {
        cx += static_cast<float>(t.x);
        cy += static_cast<float>(t.y);
    }
    cx /= static_cast<float>(std::max<std::size_t>(1, spawn.size()));
    cy /= static_cast<float>(std::max<std::size_t>(1, spawn.size()));
    struct Item { float angle; int group; float weight; };
    std::vector<Item> items;
    float total = 0.0f;
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        const Group& g = groups_[i];
        if (g.gems == 0 || (g.enemy_side && !PRM.zone_include_enemy_side)) {
            continue;
        }
        if (g.total_health > PRM.zone_max_hp) {
            continue;  // monoliths and the like stay shared
        }
        const float a = std::atan2(static_cast<float>(g.anchor.y) - cy, static_cast<float>(g.anchor.x) - cx);
        const float w = static_cast<float>(g.gems);
        items.push_back({a, static_cast<int>(i), w});
        total += w;
    }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.angle < b.angle; });
    float acc = 0.0f;
    for (const Item& it : items) {
        // midpoint of this item's weight decides its sector
        const float mid = acc + it.weight * 0.5f;
        int slot = static_cast<int>(mid / total * static_cast<float>(body_count_));
        slot = std::min(std::max(slot, 0), body_count_ - 1);
        zone_[static_cast<std::size_t>(it.group)] = slot;
        acc += it.weight;
    }
#endif
}

void Bot::publish_claim2(int group, std::uint16_t dist) const {
#if CLAIMS2
    if (my_slot_ < 0 || my_slot_ >= 6) {
        return;
    }
    // The tank publishes nothing: carries must not steer away from its group.
    const std::uint8_t v = group < 0 || role_tank_ ? 0
                         : static_cast<std::uint8_t>(((group + 1) & 0x3F) | (eta_bucket(dist) << 6));
    bc::shared_memory.write(static_cast<std::size_t>(my_slot_), std::span<const std::uint8_t>{&v, 1});
#else
    (void)group;
    (void)dist;
#endif
}

void Bot::clear_claim2() const {
#if CLAIMS2
    if (my_slot_ >= 0 && my_slot_ < 6) {
        const std::uint8_t v = 0;
        bc::shared_memory.write(static_cast<std::size_t>(my_slot_), std::span<const std::uint8_t>{&v, 1});
    }
#endif
}

#if SQUADS
int Bot::read_squad_byte() const {
    std::uint8_t v = 0;
    bc::shared_memory.read(static_cast<std::size_t>(6 + squad_), std::span<std::uint8_t>{&v, 1});
    const int g = static_cast<int>(v) - 1;
    return g >= 0 && g < static_cast<int>(groups_.size()) ? g : -1;
}

void Bot::write_squad_byte(int group) const {
    const std::uint8_t v = group < 0 ? 0 : static_cast<std::uint8_t>(group + 1);
    bc::shared_memory.write(static_cast<std::size_t>(6 + squad_), std::span<const std::uint8_t>{&v, 1});
}

// Our Strength plus that of every squad-mate in sight within SQUAD_RADIUS:
// what a fight costs is set by everyone hitting it, not by us alone.
float Bot::squad_strength() {
    auto& me = bc::self();
    float total = me.strength();
    constexpr int squad_map[12] = SQUAD_MAP;
    const vec2 pos = me.position();
    bc::bitboard near;
    near.clear();
    near.draw_chebyshev(pos, static_cast<float>(PRM.squad_radius));
    near &= bc::vision::champion_tiles(team::ally);
    near.set(pos, false);
    for (vec2 t : near.positions()) {
        if (!bc::vision::has_champion(t)) {
            continue;
        }
        const auto c = bc::vision::champion_at(t);
        const int type = static_cast<int>(c.champion_name());
        if (type >= 0 && type < 12 && squad_map[type] == squad_) {
            total += c.strength();
        }
    }
    return total;
}

// Standing on a cleared group's tiles: the capture is ours unless an ally with
// a lower champion_type (lower claim slot) is on them too.
bool Bot::holding(int group) {
    if (group < 0 || static_cast<std::size_t>(group) >= groups_.size()) {
        return false;
    }
    const Group& g = groups_[static_cast<std::size_t>(group)];
    auto& me = bc::self();
    const vec2 pos = me.position();
    if (!g.spawn_tiles.is_set(pos)
        || !std::holds_alternative<bc::map::camp_group_reward_available>(g.handle.state())) {
        return false;
    }
    bc::bitboard others = bc::vision::champion_tiles(team::ally);
    others.set(pos, false);
    others &= g.spawn_tiles;
    const int mine = static_cast<int>(me.champion_name());
    for (vec2 t : others.positions()) {
        if (bc::vision::has_champion(t) && static_cast<int>(bc::vision::champion_at(t).champion_name()) < mine) {
            return false;
        }
    }
    return true;
}

// The squad's target is no longer worth following: known to be respawning, or
// cleared with a squad-mate already holding it. Needs seen() for this turn.
bool Bot::squad_obsolete(int group) {
    const Group& g = groups_[static_cast<std::size_t>(group)];
#if CAMP_MEMORY
    if (bc::round_number() < g.back_at_round) {
        return true;
    }
#endif
    bc::bitboard overlap = g.spawn_tiles;
    overlap &= seen();
    if (overlap.is_empty()) {
        return false;  // out of sight: assume it is still there
    }
    const auto state = g.handle.state();
    if (std::holds_alternative<bc::map::camp_group_respawning>(state)) {
        return true;
    }
    if (std::holds_alternative<bc::map::camp_group_reward_available>(state)) {
        bc::bitboard others = bc::vision::champion_tiles(team::ally);
        others.set(bc::self().position(), false);
        others &= g.spawn_tiles;
        return !others.is_empty();
    }
    return false;
}

// Follow the squad's shared target. Whoever finds it obsolete picks the next
// one with squad Strength and publishes it; a member holding a capture keeps
// holding and moves the squad on.
int Bot::squad_target() {
    bc::vision::visible_tiles_into(seen());
    if (target_ >= 0 && holding(target_)) {
        const int st = read_squad_byte();
        if (st < 0 || st == target_) {
            exclude_group_ = target_;
            squad_scoring_ = true;
            const int next = choose_group();
            squad_scoring_ = false;
            exclude_group_ = -1;
            write_squad_byte(next);
        }
        if (static_cast<std::size_t>(target_) < group_dist_.size()) {
            group_dist_[static_cast<std::size_t>(target_)] = 0;
        }
        return target_;
    }
    const int st = read_squad_byte();
    const bool obsolete = st < 0 || squad_obsolete(st);
    exclude_group_ = obsolete ? st : -1;
    squad_scoring_ = true;
    const int mine = choose_group();
    squad_scoring_ = false;
    exclude_group_ = -1;
    if (!obsolete && (static_cast<std::size_t>(st) >= group_dist_.size()
                      || group_dist_[static_cast<std::size_t>(st)] != bc::distance_field::unreachable)) {
        return st;
    }
    write_squad_byte(mine);
    return mine;
}
#endif

#if STATIONS
// Harmless gem groups on our side, linked into stations when within
// STATION_LINK of each other, each handed to one eligible champion. Every body
// computes the same stations and owners from the map and the team's types.
void Bot::build_stations() {
    station_of_group_.assign(groups_.size(), -1);
    std::vector<int> cand;
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        const Group& g = groups_[i];
        if (g.incoming_dps > 0.0f || g.enemy_side || g.handle.gem_value() == 0) {
            continue;
        }
        cand.push_back(static_cast<int>(i));
    }
    std::vector<int> comp(cand.size(), -1);
    std::vector<Station> found;
    for (std::size_t a = 0; a < cand.size(); ++a) {
        if (comp[a] >= 0) {
            continue;
        }
        const int id = static_cast<int>(found.size());
        found.emplace_back();
        std::vector<std::size_t> stack{a};
        comp[a] = id;
        while (!stack.empty()) {
            const std::size_t k = stack.back();
            stack.pop_back();
            found[static_cast<std::size_t>(id)].groups.push_back(cand[k]);
            for (std::size_t b = 0; b < cand.size(); ++b) {
                if (comp[b] < 0
                    && chebyshev(groups_[static_cast<std::size_t>(cand[k])].anchor,
                                 groups_[static_cast<std::size_t>(cand[b])].anchor) <= PRM.station_link) {
                    comp[b] = id;
                    stack.push_back(b);
                }
            }
        }
    }
    for (Station& s : found) {
        s.tiles.clear();
        for (int gi : s.groups) {
            s.value += static_cast<float>(groups_[static_cast<std::size_t>(gi)].handle.gem_value());
            s.tiles |= groups_[static_cast<std::size_t>(gi)].spawn_tiles;
        }
    }
    found.erase(std::remove_if(found.begin(), found.end(),
                               [](const Station& s) { return s.value < static_cast<float>(PRM.station_min_gems); }),
                found.end());
    // Richest first; ties to the one nearer our spawn.
    std::sort(found.begin(), found.end(), [this](const Station& a, const Station& b) {
        if (a.value != b.value) {
            return a.value > b.value;
        }
        return groups_[static_cast<std::size_t>(a.groups[0])].from_spawn
             < groups_[static_cast<std::size_t>(b.groups[0])].from_spawn;
    });
    constexpr int eligible[] = STATION_TYPES;
    std::size_t next = 0;
    const int mine = static_cast<int>(bc::self().champion_name());
    for (int type : eligible) {
        if (next >= found.size()) {
            break;
        }
        if (std::find(team_types_.begin(), team_types_.end(), type) == team_types_.end()) {
            continue;
        }
        found[next].owner_type = type;
        if (type == mine) {
            my_station_ = static_cast<int>(next);
        }
        ++next;
    }
    found.resize(next);  // unowned stations stay ordinary groups
    stations_ = std::move(found);
    for (std::size_t k = 0; k < stations_.size(); ++k) {
        for (int gi : stations_[k].groups) {
            station_of_group_[static_cast<std::size_t>(gi)] = static_cast<int>(k);
        }
    }
}

// The owner's next station group: one ready to capture first, then the
// nearest live one. -1 when the whole station is respawning (or unseen and
// known to be respawning).
int Bot::station_target() {
    auto& me = bc::self();
    const Station& s = stations_[static_cast<std::size_t>(my_station_)];
    here().clear();
    here().set(me.position(), true);
    field().compute(terrain(), here(), visited());
    bc::vision::visible_tiles_into(seen());
    const std::uint32_t round = bc::round_number();
    int best = -1;
    float best_cost = 1e9f;
    for (int gi : s.groups) {
        Group& g = groups_[static_cast<std::size_t>(gi)];
        bc::bitboard overlap = g.spawn_tiles;
        overlap &= seen();
        bool ready = false;
        if (!overlap.is_empty()) {
            const auto state = g.handle.state();
            if (const auto* r = std::get_if<bc::map::camp_group_respawning>(&state)) {
                g.back_at_round = round + static_cast<std::uint32_t>(std::max(0, r->timer));
                continue;
            }
            g.back_at_round = 0;
            ready = std::holds_alternative<bc::map::camp_group_reward_available>(state);
        } else if (round < g.back_at_round) {
            continue;
        }
        const std::uint16_t d = field().get(g.anchor);
        if (d == bc::distance_field::unreachable) {
            continue;
        }
        const float cost = static_cast<float>(d) - (ready ? 100.0f : 0.0f);
        if (cost < best_cost) {
            best_cost = cost;
            best = gi;
        }
    }
    return best;
}
#endif

#if FINISH_CHECK
// Could we finish this group alone above the retreat line, from its live health?
// An ally already within 2 of a live member makes it a shared job, never
// hopeless. Collision mirror, seat A: Cassi hit a 1,350-health wolf alone for
// 21 rounds, fell to 37% and recalled with it alive; attack-first had kept her
// on it without ever re-choosing.
bool Bot::hopeless_solo(int gi, const bc::bitboard& live_camps, const bc::bitboard& ally_tiles) {
    const Group& g = groups_[static_cast<std::size_t>(gi)];
    if (g.incoming_dps <= 0.0f) {
        return false;  // cannot hit back
    }
    auto& me = bc::self();
    bc::bitboard live = g.spawn_tiles;
    live &= live_camps;
    float hp = 0.0f;
    float dps_in = 0.0f;
    bool seen_any = false;
    if (!live.is_empty()) {
        const auto live_tiles = live.positions();
        for (vec2 a : ally_tiles.positions()) {
            for (vec2 t : live_tiles) {
                if (chebyshev(a, t) <= 2) {
                    return false;
                }
            }
        }
        for (vec2 t : live_tiles) {
            if (!bc::vision::has_camp(t)) {
                continue;
            }
            const float h = bc::vision::camp_at(t).health();
            hp = splash_ ? std::max(hp, h) : hp + h;
            seen_any = true;
        }
        for (const Threat& th : g.threats) {
            if (live.is_set(th.tile)) {
                dps_in += th.strength;
            }
        }
    }
    if (!seen_any) {
        hp = splash_ ? g.toughest_health : g.total_health;
        dps_in = g.incoming_dps;
    }
    const float my_dps = std::max(1.0f, me.strength() + 0.25f * me.focus());
    return hp / my_dps * dps_in > me.health() - me.max_health() * PRM.retreat_health;
}
#endif

// Score every group by value per round: gems over (travel + kill + capture).
// Kill time uses the toughest member when we splash, total health otherwise.
void Bot::idle_work() {
#if FIELD_CACHE_CHECK
    if (bc::round_number() % 250 == 0) {
        std::cout << "FIELDCHECK," << bc::round_number() << ',' << static_cast<int>(bc::self().champion_name()) << ','
                  << anchor_fields_ready_ << '/' << groups_.size() << ',' << field_checks_ << ',' << field_mismatches_
                  << std::endl;
    }
#endif
    if (!cached_ || anchor_fields_ready_ >= groups_.size()) {
        return;
    }
    // One flood (up to ~26k) only when it cannot push this turn past its
    // budget; running out mid-turn suspends the bot into the next turn.
    if (bc::fuel_remaining() < 40000) {
        return;
    }
    if (anchor_fields_.size() != groups_.size()) {
        anchor_fields_.resize(groups_.size());
    }
    here().clear();
    here().set(groups_[anchor_fields_ready_].anchor, true);
    anchor_fields_[anchor_fields_ready_].compute(terrain(), here(), visited());
    ++anchor_fields_ready_;
}

int Bot::choose_group() {
    PROF_SCOPE(1);
    auto& me = bc::self();
#if SQUADS
    const float strength = std::max(1.0f, squad_scoring_ ? squad_strength() : me.strength());
#else
    const float strength = std::max(1.0f, me.strength());
#endif
    // Hoisted: each of these is a host call, and the loop below runs once per
    // camp group (up to 42).
    const float health = me.health();
    const float max_health = std::max(1.0f, me.max_health());
    const std::uint32_t round = bc::round_number();
    (void)round;
#if RANGED_SOLO_RISK_X10 > 10
    std::vector<vec2> ally_tiles;
    if (ranged_) {
        bc::bitboard allies = bc::vision::champion_tiles(team::ally);
        allies.set(me.position(), false);
        ally_tiles = allies.positions();
    }
#endif

    // One field rooted at our own tile gives the distance to every group at
    // once. Terrain only, so the estimate ignores units. That flood was ~13% of
    // all turn fuel (11k mean, 26k peak on 100x100 maps); once every anchor
    // field is cached (idle_work) the same distances are one read each.
    const bool cached_fields = !groups_.empty() && anchor_fields_ready_ == groups_.size();
    const vec2 my_tile = me.position();
    if (!cached_fields || FIELD_CACHE_CHECK) {
        here().clear();
        here().set(my_tile, true);
        field().compute(terrain(), here(), visited());
    }
    auto dist_to = [&](std::size_t gi) -> std::uint16_t {
        if (!cached_fields) {
            return field().get(groups_[gi].anchor);
        }
        const std::uint16_t d = anchor_fields_[gi].get(my_tile);
#if FIELD_CACHE_CHECK
        ++field_checks_;
        if (d != field().get(groups_[gi].anchor)) {
            ++field_mismatches_;
        }
#endif
        return d;
    };

    bc::vision::visible_tiles_into(seen());
    seen().export_linear_buffer(std::span<std::uint8_t>{seen_bits()});
#if TARGET_LOCK > 0 && TARGET_LOCK_SOFT == 0
    // Commit to a target for a few turns: walking changes every score a
    // little, and two groups in opposite directions swapped places at the top
    // each turn (the most common back-and-forth in traced games). Drop the
    // lock only when the target stops being worth going to.
    if (target_ >= 0 && round < target_lock_until_ && static_cast<std::size_t>(target_) < groups_.size()) {
        const Group& g = groups_[static_cast<std::size_t>(target_)];
        bool ok = g.gems > 0 && dist_to(static_cast<std::size_t>(target_)) != bc::distance_field::unreachable
                  && round >= g.back_at_round && !(safe_only_ && g.incoming_dps > 0.0f);
#if SK_AVOID_ROUNDS > 0
        ok = ok && !(round < danger_until_ && danger_zone_.is_set(g.anchor));
#endif
        if (ok) {
            for (std::uint32_t bit : g.tile_bits) {
                if (bit_set(seen_bits(), bit)) {
                    ok = !std::holds_alternative<bc::map::camp_group_respawning>(g.handle.state());
                    break;
                }
            }
        }
        if (ok) {
            return target_;
        }
    }
#endif
#if LIVE_HP
    const bc::bitboard live_camps = bc::vision::camp_tiles();
#endif
#if FINISH_CHECK
    const bc::bitboard fc_camps = bc::vision::camp_tiles();
    bc::bitboard fc_allies = bc::vision::champion_tiles(team::ally);
    fc_allies.set(me.position(), false);
#endif

    int best = -1;
    float best_score = 0.0f;
    target_reward_ready_ = false;

    // Gem-scarce: every gem-bearing group would kill us at full health within
    // lethal_turns, so the normal test leaves only gold to farm (stampede: one
    // 360-gem group at 360 dps; contest: two 200-dps monoliths). Camps keep
    // their damage between trips, so grinding the gem group pays off where
    // waiting for items does not. Structural, per champion, rechecked each call.
    // The weakest gem group is precomputed: a per-call scan cost enough fuel to
    // change which turns ran out on the fuel-bound maps (lanes, ambush).
    const bool scarce = min_gem_dps_ >= 0.0f && min_gem_dps_ * PRM.lethal_turns > max_health
                        && (PRM.scarce_gold_pct != 100 || PRM.scarce_per_member);
#if LOCK_DIAG
    if (static_cast<int>(scarce) != scarce_state_) {
        scarce_state_ = static_cast<int>(scarce);
        std::cout << "SCARCE," << round << ',' << static_cast<int>(me.champion_name()) << ',' << scarce_state_ << ','
                  << static_cast<int>(max_health) << '\n';
    }
#endif

#if PACK_BONUS_PCT > 100
    // Pack: shared memory bytes 0-1 hold [group index, round & 0xFF] of the
    // team's current rally target. The first champion to choose publishes its
    // pick; everyone else gets a score bonus toward it. Co-farming halves kill
    // time and splits camp damage (which is why exclusive claims lost), so this
    // tests the opposite: pull allies together. Shares offset 0 with
    // USE_CAMP_CLAIMS, so the two must not be enabled together.
    std::uint16_t pack = 0;
    bc::shared_memory.read(0, std::span{&pack, 1});
    int pack_target = pack & 0xFF;
    const std::uint32_t pack_age = (round - (pack >> 8)) & 0xFFu;
    const bool pack_valid = pack_target < static_cast<int>(groups_.size()) && pack_age < 25;
    if (!pack_valid) {
        pack_target = -1;
    }
#endif
    float current_score = 0.0f;
#if CLAIMS2
    bc::shared_memory.read(0, std::span<std::uint8_t>{claim_bytes_, 6});
#endif
#if TANK_ROLE
    // The tank leaves cleared groups to whoever is already there.
    std::vector<vec2> tank_allies;
    if (role_tank_) {
        bc::bitboard allies = bc::vision::champion_tiles(team::ally);
        allies.set(me.position(), false);
        tank_allies = allies.positions();
    }
#endif

    for (std::size_t i = 0; i < groups_.size(); ++i) {
        const Group& g = groups_[i];
        if (g.gems == 0) {
            continue;
        }
#if SQUADS
        if (static_cast<int>(i) == exclude_group_) {
            continue;  // a squad-mate (or we) already hold it
        }
#endif
#if STATIONS
        if (i < station_of_group_.size() && station_of_group_[i] >= 0) {
            continue;  // a station owner farms it
        }
#endif
#if SK_AVOID_ROUNDS > 0
        if (round < danger_until_ && danger_zone_.is_set(g.anchor)) {
            continue;  // we just lost a fight there
        }
#if APPROACH_STRICT
        if (round < danger_until_) {
            bc::bitboard overlap = g.spawn_tiles;
            overlap &= danger_zone_;
            if (!overlap.is_empty()) {
                continue;  // part of the group is inside their reach
            }
        }
#endif
#endif
        if (safe_only_ && g.incoming_dps > 0.0f) {
            continue;  // hurt: gem and gold clusters have 0 Strength and cannot hit back
        }
#if SWEEP_MASK
        // Cluster sweepers: these champions only farm camps that cannot hit
        // back, unless such a group is ready right now nowhere nearby.
        if (((SWEEP_MASK >> static_cast<int>(me.champion_name())) & 1) != 0 && g.incoming_dps > 0.0f) {
            continue;
        }
#endif
#if STUCK_LIMIT > 0
        if (static_cast<int>(i) == avoid_target_ && round < avoid_until_) {
            continue;  // could not reach it; allies have it covered
        }
#endif
#if USE_CAMP_CLAIMS == 1
        // Exclusive claims everywhere. Measured WORSE (14/18 against): sharing
        // a group halves the kill time and splits the incoming damage, and the
        // reward split leaves the team total unchanged, so crowding is only
        // wasteful during the capture itself.
        if (i < 64 && ((claims_ >> i) & 1ull) != 0ull) {
            continue;
        }
#endif

        // state() throws for a group we cannot see, so only ask about visible
        // ones; an unseen group is assumed worth approaching.
        // Rounds until this group is back, if we know it is respawning.
        float wait = 0.0f;
#if CAMP_MEMORY
        // Seen respawning earlier and not due back yet: skip without walking
        // over to look.
        if (round < g.back_at_round) {
            bool in_view = false;
            for (std::uint32_t bit : g.tile_bits) {
                if (bit_set(seen_bits(), bit)) {
                    in_view = true;
                    break;
                }
            }
            if (!in_view) {
#if RESPAWN_PLAN
                if (!respawn_on_) {
                    continue;
                }
                wait = static_cast<float>(g.back_at_round - round);
#else
                continue;
#endif
            }
        }
#endif
        // Was: copy spawn_tiles, AND with vision, test -- ~700 fuel per group,
        // 61% of all turn fuel. Now a handful of local bit reads.
        bool visible = false;
        for (std::uint32_t bit : g.tile_bits) {
            if (bit_set(seen_bits(), bit)) {
                visible = true;
                break;
            }
        }
        bool reward_ready = false;
        if (visible) {
            const auto state = g.handle.state();
            if (const auto* respawning = std::get_if<bc::map::camp_group_respawning>(&state)) {
#if CAMP_MEMORY
                {
                    const std::uint32_t back = round + static_cast<std::uint32_t>(std::max(0, respawning->timer));
                    if (back != groups_[i].back_at_round) {
                        post_respawn(static_cast<int>(i), back);
                    }
                    groups_[i].back_at_round = back;
                }
#else
                (void)respawning;
#endif
#if RESPAWN_PLAN
                // Walking there takes time anyway: a camp back by the time we
                // arrive costs nothing extra, and one back soon after costs
                // only the difference.
                if (!respawn_on_) {
                    continue;
                }
                wait = static_cast<float>(std::max(1, respawning->timer));
#else
                continue;
#endif
            } else {
#if CAMP_MEMORY
            groups_[i].back_at_round = 0;
#endif
            // Every monster already dead; the region just needs five
            // uncontested rounds. It does not matter who killed them -- the
            // reward goes to whoever holds the tiles when the timer finishes,
            // and an enemy stepping in resets it. So a cleared camp is the
            // cheapest gems on the map, enemy-cleared ones included.
            reward_ready = std::holds_alternative<bc::map::camp_group_reward_available>(state);
            }
        }

        const std::uint16_t dist = dist_to(i);
        if (dist == bc::distance_field::unreachable) {
            continue;
        }
#if RESPAWN_PLAN && RESPAWN_SLACK >= 0
        // Respawn planning that waits out a whole timer lost (round 4): only
        // count a respawning group we would reach at most RESPAWN_SLACK rounds
        // before it is back, so nobody stands idle beside it for long.
        if (wait > 0.0f && wait > PRM.dist_weight * static_cast<float>(dist) + static_cast<float>(RESPAWN_SLACK)) {
            continue;
        }
#endif
#if TANK_ROLE
        if (role_tank_ && reward_ready) {
            bool held = false;
            for (vec2 t : tank_allies) {
                if (chebyshev(t, g.anchor) <= PRM.tank_leave_radius) {
                    held = true;
                    break;
                }
            }
            if (held) {
                continue;  // an ally captures it; we go and wake the next one
            }
        }
#endif
#if CLAIMS2
        if (group_dist_.size() != groups_.size()) {
            group_dist_.assign(groups_.size(), 0);
        }
        group_dist_[i] = dist;
#endif

#if USE_CAMP_CLAIMS == 2
        // Once every monster is dead, a second body adds nothing: the capture
        // takes five rounds regardless and the reward is split. That is the
        // only phase worth reserving.
        if (reward_ready && i < 64 && ((claims_ >> i) & 1ull) != 0ull) {
            continue;
        }
#endif

#if LIVE_HP
        float hp = splash_ ? g.toughest_health : g.total_health;
        if (visible && !reward_ready) {
            // Camps never regenerate: what is left is what it costs. Only
            // tiles in sight can be read; unseen members count at full health.
            bc::bitboard live = g.spawn_tiles;
            live &= live_camps;
            if (!live.is_empty()) {
                float sum = 0.0f;
                float toughest = 0.0f;
                int seen_live = 0;
                for (vec2 t : live.positions()) {
                    if (!bc::vision::has_camp(t)) {
                        continue;
                    }
                    const float h = bc::vision::camp_at(t).health();
                    sum += h;
                    toughest = std::max(toughest, h);
                    ++seen_live;
                }
                if (seen_live > 0) {
                    hp = splash_ ? toughest : sum;
                }
            }
        }
#else
        const float hp = splash_ ? g.toughest_health : g.total_health;
#endif
        const float kill_turns = reward_ready ? 0.0f : hp / strength;

        // Reject only what kills us before we could ever disengage. A Monolith
        // at 200 Strength drops a 1000-health champion in five turns; an elk at
        // 60 does not, so an elk is worth grinding down over several trips.
        // An earlier rule here demanded surviving the whole fight in one go,
        // which rejected every gem-bearing group on elkring and rows and left
        // the bot farming nothing but gold.
        // Gem-scarce: judge a gem group by its strongest member rather than
        // the sum, so a group of separate camps can be ground down one at a
        // time, while a lone monolith (sum == member) stays refused.
        const float threat = scarce && g.gem_reward > 0 && PRM.scarce_per_member ? g.max_member_dps : g.incoming_dps;
        if (!reward_ready && threat * PRM.lethal_turns > health) {
            continue;
        }

        // Price the damage rather than forbidding it: each full health bar
        // spent costs a retreat, a recall and the walk back, call it 25 rounds.
        const float damage = kill_turns * g.incoming_dps;
#if TRUE_DAMAGE_COST
        // What a full health bar really costs is a trip home: the recall
        // channel plus the walk back out to this group. On lanes that is ~40
        // rounds, not RISK_ROUNDS = 8, and underpricing it sent squishy
        // champions into elks (18 of 24 recalls in a solo lanes game).
        float risk_rounds = (damage / max_health)
                          * (static_cast<float>(bc::constants::recall_time) + g.from_spawn + 1.0f);
#else
        float risk_rounds = (damage / max_health) * PRM.risk_rounds;
#endif
#if RANGED_SOLO_RISK_X10 > 10
        // An awake camp attacks the NEAREST champion (camps doc). A ranged
        // champion behind an engaged ally takes nothing; alone, it takes every
        // hit on 700-750 health and goes home. So for ranged champions a
        // dangerous group with no ally already next to it costs far more.
        if (ranged_ && g.incoming_dps > 0.0f && !reward_ready) {
            bool covered = false;
            for (vec2 t : ally_tiles) {
                if (chebyshev(t, g.anchor) <= 2) {
                    covered = true;
                    break;
                }
            }
            if (!covered) {
                risk_rounds *= RANGED_SOLO_RISK_X10 / 10.0f;
            }
        }
#endif

        const float rounds = std::max(PRM.dist_weight * static_cast<float>(dist), wait) + kill_turns
                           + static_cast<float>(bc::constants::capture_time) + risk_rounds
                           + PRM.altar_trip_weight * g.altar_trip;
        float score = static_cast<float>(g.gems) / rounds;
        if (scarce && g.gem_reward == 0) {
            score *= static_cast<float>(PRM.scarce_gold_pct) / 100.0f;
        }
        if (g.enemy_side) {
            score *= PRM.enemy_side_bonus;
        }
#if FINISH_CHECK
        if (!reward_ready && hopeless_solo(static_cast<int>(i), fc_camps, fc_allies)) {
            score *= PRM.finish_penalty_pct / 100.0f;
        }
#endif
#if PACK_BONUS_PCT > 100
        if (static_cast<int>(i) == pack_target) {
            score *= PACK_BONUS_PCT / 100.0f;
        }
#endif
#if USE_CAMP_CLAIMS == 3
        // Soft spreading. The ladder's top two bots complete a capture every
        // ~15 rounds per team on monolith against our ~19.5, with identical
        // gems and gold per capture; our champions average 1.73 per target.
        // Capture is a fixed 5 rounds however many stand there, so each extra
        // body on a group wastes a capture window. Discount a group an ally is
        // already heading for rather than banning it (a hard ban measured 31%
        // when solo champions could not yet handle tough camps).
        if (i < 64 && ((claims_ >> i) & 1ull) != 0ull) {
            score *= CROWD_PCT / 100.0f;
        }
#endif

#if NOISE_SEED > 0
        // Evaluation only: a harmless ~0.1% perturbation of target scores. Any
        // change cascades through a deterministic game, so a variant's result
        // is one sample of a noisy outcome; several seeds average that out.
        {
            std::uint32_t h = static_cast<std::uint32_t>(NOISE_SEED) * 2654435761u
                              ^ static_cast<std::uint32_t>(i) * 40503u ^ (round / 25u) * 2246822519u
                              ^ static_cast<std::uint32_t>(me.champion_name()) * 3266489917u;
            h ^= h >> 15;
            h *= 2246822519u;
            h ^= h >> 13;
            score *= 1.0f + 0.002f * (static_cast<float>(h & 1023u) / 1023.0f - 0.5f);
        }
#endif
#if ZONE_MODE
        if (static_cast<std::size_t>(i) < zone_.size() && zone_[i] >= 0) {
            score *= zone_[i] == my_slot_ ? PRM.zone_own_pct / 100.0f : PRM.zone_other_pct / 100.0f;
        }
#endif
#if TANK_ROLE
        if (role_tank_ && !reward_ready) {
            // Go where the carries are going: camps hit the NEAREST champion,
            // so a melee tank standing in front takes the damage for them.
            for (int slot = 0; slot < 6; ++slot) {
                if (slot != my_slot_ && claim_bytes_[slot] != 0
                    && (claim_bytes_[slot] & 0x3F) == static_cast<int>(i) + 1) {
                    score *= PRM.tank_follow_pct / 100.0f;
                    break;
                }
            }
        }
#endif
#if CLAIMS2
        // A teammate who will get there sooner already claimed this group:
        // walking there too was 242 of 1358 travel turns in a solo lanes game.
        // Only for groups one champion handles well: big ones (rows' 4050-health
        // wolf triples, elks) are faster and safer with several on them.
        if (g.total_health <= static_cast<float>(PRM.claim2_max_hp) && !role_tank_) {
            const int mine = eta_bucket(dist);
            for (int slot = 0; slot < 6; ++slot) {
                if (slot == my_slot_ || claim_bytes_[slot] == 0) {
                    continue;
                }
                if ((claim_bytes_[slot] & 0x3F) != static_cast<int>(i) + 1) {
                    continue;
                }
#if SQUADS
                // Squad-mates kill together; only the capture is exclusive.
                if (squad_ >= 0 && slot_squad_[slot] == squad_ && !reward_ready) {
                    continue;
                }
#endif
                const int theirs = claim_bytes_[slot] >> 6;
                if (theirs < mine || (theirs == mine && slot < my_slot_)) {
                    score *= PRM.claim2_pct / 100.0f;
                    break;
                }
            }
        }
#endif
        if (static_cast<int>(i) == target_) {
            current_score = score;
        }
        if (score > best_score) {
            best_score = score;
            best = static_cast<int>(i);
            target_reward_ready_ = reward_ready;
        }
    }

#if PACK_BONUS_PCT > 100
    if (best >= 0 && (pack_target < 0 || best == pack_target)) {
        const std::uint16_t value =
            static_cast<std::uint16_t>((best & 0xFF) | ((round & 0xFFu) << 8));
        bc::shared_memory.write(0, std::span{&value, 1});
    }
#endif

    // Hysteresis: keep walking to the current target unless something clearly
    // better appeared, so we do not oscillate between two similar groups.
    float hysteresis = PRM.hysteresis;
#if TARGET_LOCK > 0 && TARGET_LOCK_SOFT > 0
    // Soft lock: for TARGET_LOCK turns after choosing, only a much better group
    // (score above current / TARGET_LOCK_HYST) takes over. A hard lock lost
    // expanse 13/42 vs 28/42: on a big open map a cleared group appearing next
    // door must still win.
    if (round < target_lock_until_) {
        hysteresis = std::min(hysteresis, PRM.target_lock_hyst);
    }
#endif
    if (target_ >= 0 && current_score > 0.0f && current_score >= hysteresis * best_score) {
        return target_;
    }
#if TARGET_LOCK > 0
    if (best >= 0 && best != target_) {
        target_lock_until_ = round + TARGET_LOCK;
    }
#endif
    return best;
}

// Actively go after a visible enemy champion instead of farming: hit it if
// adjacent, nuke or stun it if in ability range, otherwise close to attack
// range. A kill pays the victim's whole bag plus 60 rounds of their downtime.
bool Bot::step_towards_avoid(const bc::bitboard& target_tiles, const bc::bitboard& avoid) {
    auto& me = bc::self();
    if (!me.can_move()) {
        return false;
    }
    const vec2 from = me.position();
    if (target_tiles.is_set(from)) {
        return false;
    }
    if (avoid.is_set(from)) {
        return step_towards(target_tiles);  // already inside: just get there
    }
    blocked() = terrain();
    blocked() |= bc::vision::champion_tiles();
    blocked() |= bc::vision::teleport_tiles();
    blocked() |= bc::vision::camp_tiles();
    blocked() |= avoid;
    blocked().set(from, false);
    bc::bitboard walls = blocked();
    walls &= ~target_tiles;
    here().clear();
    here().set(from, true);
    field().compute_to(walls, target_tiles, here(), visited());
    std::uint16_t best_dist = field().get(from);
    vec2 best = from;
    blocked().reachable_tiles_into(from, 1, frontier(), scratch(), reach());
    for (vec2 t : reach().positions()) {
        const std::uint16_t d = field().get(t);
        if (d < best_dist) {
            best_dist = d;
            best = t;
        }
    }
    if (best == from) {
        return step_towards(target_tiles);
    }
    try {
        return me.move_absolute(best);
    } catch (const bc::error&) {
        return false;  // the tile was taken earlier this round (stale vision)
    }
}

// Monolith siege. A monolith reaches 3 tiles; abilities reach 4. From the ring
// at distance 4 a Focus caster hits it every cooldown and is never hit back
// (probe: Stellar at distance 4, 340 damage per 8 rounds, 0 taken). Its AoE on
// the monolith tile also hits the eight gem clusters around it, and clusters
// on the near edge are in basic-attack reach from the ring. Once everything is
// dead the normal capture logic takes the 392-gem reward.
bool Bot::siege_turn() {
#if SIEGE
    auto& me = bc::self();
    if (!ranged_ || sieges_.empty()) {
        return false;
    }
    const int type = static_cast<int>(me.champion_name());
    if (((PRM.siege_mask >> type) & 1) == 0 || me.focus() < PRM.siege_min_focus) {
        return false;
    }
    if (me.gem_count() >= PRM.tribute_min) {
        return false;  // bank first
    }
#if SIEGE_ABORT_RANGE > 0
    {
        // An enemy close by: drop the siege this turn and let the normal
        // fight / retreat logic handle it rather than standing on the ring.
        bc::bitboard near;
        near.clear();
        near.draw_chebyshev(me.position(), static_cast<float>(SIEGE_ABORT_RANGE));
        near &= bc::vision::champion_tiles(team::enemy);
        if (!near.is_empty()) {
            return false;
        }
    }
#endif
#if SIEGE_MAX_DEATHS >= 0
    {
        // Against a hunting opponent a split team gets picked off (15 deaths and
        // a lost game against our own hunter); only siege while the enemy has
        // left us alone.
        std::uint8_t deaths = 0;
        bc::shared_memory.read(7, std::span{&deaths, 1});
        if (deaths > SIEGE_MAX_DEATHS) {
            return false;
        }
    }
#endif
    const std::uint32_t round = bc::round_number();
    const auto camp_tiles = bc::vision::camp_tiles();
    // Every caster works on the SAME monolith: the one nearest our spawn
    // (sieges_ is sorted by that), moving on only while it is respawning. A
    // dead one ready for capture hands over to the normal capture logic --
    // an earlier version walked off to the other corner instead.
    const Siege* pick = nullptr;
    for (const Siege& sg : sieges_) {
        Group& g = groups_[static_cast<std::size_t>(sg.group)];
        if (round < g.back_at_round) {
            continue;
        }
        bool visible = false;
        for (std::uint32_t bit : g.tile_bits) {
            if (bit_set(seen_bits(), bit)) {
                visible = true;
                break;
            }
        }
        if (visible) {
            const auto state = g.handle.state();
            if (const auto* r = std::get_if<bc::map::camp_group_respawning>(&state)) {
                g.back_at_round = round + static_cast<std::uint32_t>(std::max(0, r->timer));
                continue;
            }
            if (std::holds_alternative<bc::map::camp_group_reward_available>(state)) {
                return false;  // dead: the normal flow captures it
            }
        }
        pick = &sg;
        break;
    }
    if (pick == nullptr) {
        return false;
    }
    const bool monolith_alive = !camp_tiles.is_set(pick->monolith) ? !bc::vision::visible_tiles().is_set(pick->monolith)
                                                                  : true;
    if (!monolith_alive) {
        // Only clusters left (or none visible yet): ordinary approach and attack.
        target_ = pick->group;
        if (try_attack()) {
            return true;
        }
        return approach_group(pick->group);
    }
    if (!pick->ring.is_set(me.position())) {
        // Prefer ring tiles with a live cluster in basic-attack reach.
        bc::bitboard goals_here = pick->ring;
        bc::bitboard near_clusters;
        near_clusters.clear();
        bc::bitboard members = groups_[static_cast<std::size_t>(pick->group)].spawn_tiles;
        members &= camp_tiles;
        members.set(pick->monolith, false);
        for (vec2 t : members.positions()) {
            near_clusters.draw_chebyshev(t, static_cast<float>(me.attack_range()));
        }
        near_clusters &= pick->ring;
        if (!near_clusters.is_empty()) {
            goals_here = near_clusters;
        }
        goals_here &= ~bc::vision::champion_tiles();
        if (goals_here.is_empty()) {
            goals_here = pick->ring;
        }
        return step_towards_avoid(goals_here, pick->zone);
    }
    // On the ring: shoot a cluster in reach (and cast), or just cast.
#if TRACE_CHAMPION == -2
    if (camp_tiles.is_set(pick->monolith)) {
        std::cout << "SIEGE," << round << ',' << type << ',' << pick->group << ','
                  << static_cast<int>(bc::vision::camp_at(pick->monolith).health()) << ',' << me.focus() << '\n';
    }
#endif
    if (try_attack()) {
        return true;
    }
    use_abilities();
    return true;  // hold the ring between cooldowns
#else
    return false;
#endif
}

float Bot::local_power_ratio() {
    const std::uint32_t round = bc::round_number();
    if (power_round_ == round) {
        return power_ratio_;
    }
    power_round_ = round;
    auto& me = bc::self();
    const vec2 pos = me.position();
    float a_dps = 0.0f, a_hp = 0.0f, e_dps = 0.0f, e_hp = 0.0f;
    bc::bitboard everyone = bc::vision::champion_tiles();
#if SK_ENEMY_MEMORY > 0
    std::vector<int> visible_ids;
#endif
    for (vec2 t : everyone.positions()) {
        if (chebyshev(t, pos) > 7 || !bc::vision::has_champion(t)) {
            continue;
        }
        const auto c = bc::vision::champion_at(t);
        const float dps = c.strength() + 0.25f * c.focus();
        if (c.is_enemy()) {
            if (!enemy_spawn_.is_set(t)) {
                e_dps += dps;
                e_hp += c.health();
            }
#if SK_ENEMY_MEMORY > 0
            const int id = static_cast<int>(c.champion_name());
            visible_ids.push_back(id);
            bool found = false;
            for (auto& f : seen_foes_) {
                if (f.id == id) {
                    f = SeenFoe{t, dps, c.health(), round, id};
                    found = true;
                }
            }
            if (!found) {
                seen_foes_.push_back(SeenFoe{t, dps, c.health(), round, id});
            }
#endif
        } else {
            a_dps += dps;
            a_hp += c.health();
        }
    }
#if SK_ENEMY_MEMORY > 0
    // An enemy that stepped into a bush or just out of sight is still there:
    // count anyone seen within SK_ENEMY_MEMORY rounds near us at their last tile.
    for (const auto& f : seen_foes_) {
        if (round - f.round > static_cast<std::uint32_t>(SK_ENEMY_MEMORY) || round == f.round) {
            continue;
        }
        if (std::find(visible_ids.begin(), visible_ids.end(), f.id) != visible_ids.end()) {
            continue;
        }
        if (chebyshev(f.tile, pos) <= 7 && !enemy_spawn_.is_set(f.tile)) {
            e_dps += f.dps;
            e_hp += f.hp;
        }
    }
#endif
    power_ratio_ = e_dps * e_hp <= 0.0f ? 1e9f : (a_dps * a_hp) / (e_dps * e_hp);
    return power_ratio_;
}

#if SKIRMISH
// Stun the one enemy chasing us, if a ready crowd-control ability reaches it.
// A stunned champion loses its next turn (measured: Cassi's stun cast before
// Varg's slot in the round cost him that round's action).
bool Bot::stun_chaser(vec2 chaser, bool allow_rooting) {
    auto& me = bc::self();
    if (!me.can_cast() || !bc::vision::has_champion(chaser)) {
        return false;
    }
    const auto abilities = me.abilities();
    for (int i = 0; i < 2; ++i) {
        const auto& ab = abilities[i];
        if (!ab.is_cc() || !ab.is_ready() || !ab.can_target_enemies()) {
            continue;
        }
        if (!allow_rooting && ab.info() && std::visit([](const auto& p) { return p.exclusive_with_movement; }, *ab.info())) {
            continue;  // casting it would root us in reach of the others
        }
        if (!ab.valid_tiles().is_set(chaser)) {
            continue;
        }
        if (bc::fuel_remaining() < use_cost_ + 8000) {
            return false;
        }
        if (ab.use(bc::vision::champion_at(chaser))) {
            return true;
        }
    }
    return false;
}

// Fight micro around enemy champions; returns why it used the turn, or
// nullptr when it left the turn to the farming logic.
//
// Replaces health thresholds with the local odds. The old rules fought back only
// above 45% health and fled only below 40%, so between the two a champion kept
// hitting camps while being shot; and melee champions kept farming while ranged
// enemies kited them (mirror games: a Varg took ten rounds of fire without one
// swing back, and seat A lost one collision game 0-1042 on 14 deaths).
//
// Teams alternate the lead every round and act slot by slot (A1 B1 A2 B2 ...),
// so whoever steps into the other's next-turn reach usually takes the first
// hit. Spacing: a ranged champion stands just outside a ranged enemy's reach
// (4) and at 3 from a melee one (a melee champion walks 1 and hits 1); melee
// waits at 3 from melee. Only a clearly winning fight (SK_CHARGE_RATIO) or a
// melee champion against a ranged one closes regardless.
const char* Bot::skirmish() {
    auto& me = bc::self();
    const vec2 pos = me.position();
    bc::bitboard enemy_tiles = bc::vision::champion_tiles(team::enemy);
    enemy_tiles &= ~enemy_spawn_;  // healed to full there; not worth a fight
    if (enemy_tiles.is_empty()) {
        sk_hold_turns_ = 0;
        return nullptr;
    }
    struct Foe {
        vec2 tile;
        float hp;
        float threat;    // its damage per turn, roughly
        bool ranged;
        bool channel;
        int dist;
    };
    std::vector<Foe> foes;
    for (vec2 t : enemy_tiles.positions()) {
        const int d = chebyshev(pos, t);
        if (d > PRM.sk_radius || !bc::vision::has_champion(t)) {
            continue;
        }
        const auto c = bc::vision::champion_at(t);
        foes.push_back({t, c.health(), c.strength() + 0.25f * c.focus(), c.attack_range() > 1,
                        c.is_submitting_gems() || c.is_recalling(), d});
    }
    if (foes.empty()) {
        sk_hold_turns_ = 0;
        sk_chase_turns_ = 0;
        return nullptr;
    }

    const float ratio = local_power_ratio();
    const float hp = me.health();
    const float max_hp = me.max_health();
    const int my_range = me.attack_range();
    // BAG_GUARD: whoever kills us takes the whole bag (27 of 32 ladder deaths
    // with gems handed exactly our bag to one enemy), so a champion carrying
    // gems only takes a clearly winning fight and leaves earlier.
    float engage_ratio = PRM.sk_engage_ratio;
    float bag_flee_line = 0.0f;
#if BAG_GUARD
    if (me.gem_count() >= PRM.bag_guard_min) {
        engage_ratio = std::max(engage_ratio, PRM.bag_guard_ratio);
        bag_flee_line = PRM.bag_guard_flee;
    }
#endif
    const bool i_ranged = my_range > 1;
    // Tiles an enemy can hit on its next turn: melee walks 1 then hits 1;
    // ranged cannot walk and shoot in one turn but its abilities reach 4.
    const auto foe_reach = [](const Foe& f) { return f.ranged ? 4 : 2; };

    bool exposed = false;
    int chasers = 0;
    int chaser = -1;
    for (std::size_t i = 0; i < foes.size(); ++i) {
        if (foes[i].dist <= foe_reach(foes[i])) {
            exposed = true;
            ++chasers;
            if (chaser < 0 || foes[i].dist < foes[static_cast<std::size_t>(chaser)].dist) {
                chaser = static_cast<int>(i);
            }
        }
    }

    // Focus fire: everyone picks the weakest enemy in reach, channelling first,
    // so the team's hits land on one champion.
    bc::bitboard hit_tiles;
    hit_tiles.clear();
    if (me.can_attack()) {
        hit_tiles = me.attack_tiles();
    }
    int pick = -1;
    for (std::size_t i = 0; i < foes.size(); ++i) {
        if (!me.can_attack() || !hit_tiles.is_set(foes[i].tile)) {
            continue;
        }
        if (pick < 0) {
            pick = static_cast<int>(i);
            continue;
        }
        const Foe& a = foes[i];
        const Foe& b = foes[static_cast<std::size_t>(pick)];
#if SK_TARGET_THREAT
        // Kill the damage first: threat per remaining health, so a Focus-stacked
        // caster that nukes for 1000+ goes down before a tank we cannot finish.
        const bool better = a.channel != b.channel ? a.channel
                                                   : a.threat / std::max(1.0f, a.hp) > b.threat / std::max(1.0f, b.hp);
#else
        const bool better = a.channel != b.channel ? a.channel : a.hp < b.hp;
#endif
        if (better) {
            pick = static_cast<int>(i);
        }
    }
#if SK_TARGET_THREAT
    // A kill this turn still beats everything: take the weakest if we can finish it.
    for (std::size_t i = 0; i < foes.size(); ++i) {
        if (me.can_attack() && hit_tiles.is_set(foes[i].tile) && foes[i].hp <= me.strength() * 0.9f
            && (pick < 0 || foes[static_cast<std::size_t>(pick)].hp > me.strength() * 0.9f)) {
            pick = static_cast<int>(i);
        }
    }
#endif
    const bool kill = pick >= 0 && foes[static_cast<std::size_t>(pick)].hp <= me.strength() * 0.9f;
    // Fragile bodies leave earlier: Cassi's death also kills Issac, and a
    // 700-health caster is the enemy's natural focus target.
    float flee_line = PRM.sk_flee_health;
#if SK_FRAGILE_HEALTH_PCT > 0
    {
        const auto type = me.champion_name();
        if (type == bc::champion_type::cassi || type == bc::champion_type::issac || max_hp <= 800.0f) {
            flee_line = std::max(flee_line, SK_FRAGILE_HEALTH_PCT / 100.0f);
        }
    }
#endif
    flee_line = std::max(flee_line, bag_flee_line);
    const bool winning = ratio >= engage_ratio;
    bool favorable = winning && hp >= max_hp * flee_line;
#if SKLOG || SK_MODEL
    // Fight features, for the log (tools/fightdata.py) and the learned model.
    float f_ally_hp = 0.0f, f_ally_dps = 0.0f, f_foe_hp = 0.0f, f_foe_dps = 0.0f;
    int f_allies = 0, f_foe_ranged = 0, f_min_dist = 99;
    bool f_foe_channel = false;
    for (const Foe& f : foes) {
        f_foe_hp += f.hp;
        f_foe_dps += f.threat;
        f_foe_ranged += f.ranged ? 1 : 0;
        f_min_dist = std::min(f_min_dist, f.dist);
        f_foe_channel = f_foe_channel || f.channel;
    }
    {
        bc::bitboard allies = bc::vision::champion_tiles(team::ally);
        allies.set(pos, false);
        for (vec2 t : allies.positions()) {
            if (chebyshev(t, pos) > PRM.sk_radius || !bc::vision::has_champion(t)) {
                continue;
            }
            const auto c = bc::vision::champion_at(t);
            f_ally_hp += c.health();
            f_ally_dps += c.strength() + 0.25f * c.focus();
            ++f_allies;
        }
    }
    const float f_my_dps = me.strength() + 0.25f * me.focus();
#endif
#if SK_MODEL
    // Learned engage rule (fight_model.h, tools/fightmodel.py): expected
    // (kill - death) within ten rounds if we engage, minus if we do not.
    {
        const float x[SKM_N] = {1.0f, hp / max_hp, std::log(1.0f + hp), std::log(1.0f + f_my_dps), i_ranged ? 1.0f : 0.0f,
                                std::log(1.0f + static_cast<float>(me.gem_count())), static_cast<float>(foes.size()),
                                std::log(1.0f + f_foe_hp), std::log(1.0f + f_foe_dps), static_cast<float>(f_foe_ranged),
                                static_cast<float>(f_min_dist), static_cast<float>(f_allies), std::log(1.0f + f_ally_hp),
                                std::log(1.0f + f_ally_dps), std::log(std::max(1e-3f, std::min(1e3f, ratio))),
                                exposed ? 1.0f : 0.0f, f_foe_channel ? 1.0f : 0.0f};
        float gain = 0.0f;
        for (int k = 0; k < SKM_N; ++k) {
            gain += SKM_DIFF[k] * x[k];
        }
        favorable = gain > PRM.sk_model_margin;
    }
#endif
#if SK_REENGAGE > 0
    // Just fled: do not charge back in on a marginal swing of the odds (they
    // change as we step in and out of SK_RADIUS); only a clear win does.
    if (favorable && bc::round_number() < sk_fled_until_ && ratio < PRM.sk_charge_ratio) {
        favorable = false;
    }
    if (!favorable && exposed && !kill) {
        sk_fled_until_ = bc::round_number() + SK_REENGAGE;
    }
#endif
#if SK_EXPLORE_PCT > 0
    // Data collection: flip the engage decision at random so the log holds
    // both outcomes for similar fights.
    bool explored = false;
    {
        std::uint32_t h = bc::round_number() * 2654435761u ^ static_cast<std::uint32_t>(me.champion_name()) * 40503u
                          ^ static_cast<std::uint32_t>(NOISE_SEED + 1) * 2246822519u;
        h ^= h >> 15;
        h *= 2246822519u;
        h ^= h >> 13;
        if (h % 100u < static_cast<std::uint32_t>(SK_EXPLORE_PCT)) {
            favorable = !favorable;
            explored = true;
        }
    }
#else
    const bool explored = false;
#endif
#if SKLOG
    std::cout << "SKD," << bc::round_number() << ',' << static_cast<int>(me.champion_name()) << ','
              << ((favorable || kill) ? 1 : (exposed ? 2 : 0)) << ',' << (explored ? 1 : 0) << ',' << hp << ',' << max_hp
              << ',' << f_my_dps << ',' << (i_ranged ? 1 : 0) << ',' << me.gem_count() << ',' << foes.size() << ','
              << f_foe_hp << ',' << f_foe_dps << ',' << f_foe_ranged << ',' << f_min_dist << ',' << f_allies << ','
              << f_ally_hp << ',' << f_ally_dps << ',' << ratio << ',' << (exposed ? 1 : 0) << ',' << (kill ? 1 : 0) << ','
              << (f_foe_channel ? 1 : 0) << '\n';
#else
    (void)explored;
#endif
#if SK_AVOID_ROUNDS > 0
    if (!favorable) {
        // Remember where they are: farming walked us straight back into reach
        // the turn after we stepped out (20 turns of ping-pong on interlock).
        danger_zone_.clear();
        int margin = 1;
#if ANTI_BOUNCE
        if (bc::round_number() < bounce_lock_until_) {
            margin = 3;  // stepping out and straight back in: keep further off
        }
#endif
        for (const Foe& f : foes) {
            danger_zone_.draw_chebyshev(f.tile, static_cast<float>(foe_reach(f) + margin));
        }
        danger_until_ = bc::round_number() + SK_AVOID_ROUNDS;
    }
#endif
#if SK_FRAGILE_HEALTH_PCT > 0
    if (winning && !favorable && !kill && !exposed) {
        // Our fight, but we are too hurt to stand in it: help from range 4.
        skirmish_cast_ = true;
        const int cast = cast_best_ability(false, vec2{-1, -1});
        skirmish_cast_ = false;
        if (cast != 0) {
            return "sk-support";
        }
    }
#endif

    if (favorable || kill) {
        if (pick >= 0) {
            const vec2 t = foes[static_cast<std::size_t>(pick)].tile;
            me.attack(bc::vision::champion_at(t));
            skirmish_cast_ = true;
            cast_best_ability(true, t);
            skirmish_cast_ = false;
            sk_hold_turns_ = 0;
            sk_chase_turns_ = 0;
            return "sk-hit";
        }
        // Nothing in reach: a range-4 ability on a champion still lands.
        skirmish_cast_ = true;
        const int cast = cast_best_ability(false, vec2{-1, -1});
        skirmish_cast_ = false;
        if (cast != 0) {
            if (me.can_attack()) {
                vec2 hit{-1, -1};
                basic_attack(hit);
            }
            if (cast == 2) {
                return "sk-cast";
            }
        }
        // Close on the weakest enemy we can see.
        std::size_t tgt = 0;
        for (std::size_t i = 1; i < foes.size(); ++i) {
            if (foes[i].hp < foes[tgt].hp) {
                tgt = i;
            }
        }
        const Foe& f = foes[tgt];
        bool charge = ratio >= PRM.sk_charge_ratio || sk_hold_turns_ >= PRM.sk_hold_turns || (!i_ranged && f.ranged);
#if SK_CHASE_LIMIT > 0
        // A ranged enemy that keeps stepping back cannot be caught at equal
        // speed: stop closing on it and let it come to us.
        if (bc::round_number() < sk_chase_block_until_) {
            return nullptr;
        }
        if (charge && ++sk_chase_turns_ > SK_CHASE_LIMIT) {
            sk_chase_turns_ = 0;
            sk_chase_block_until_ = bc::round_number() + PRM.sk_chase_block;
            return nullptr;
        }
#endif
#if TANK_CHARGE
        charge = charge || is_tank_;  // the tank is the one meant to be hit first
#endif
        int stand = my_range;  // charging: anywhere we can hit it from
        if (!charge) {
            stand = i_ranged ? (f.ranged ? 4 : 3) : 3;
        }
        goals().clear();
        goals().draw_chebyshev(f.tile, static_cast<float>(stand));
        if (!charge && stand > 1) {
            bc::bitboard inner;
            inner.clear();
            inner.draw_chebyshev(f.tile, static_cast<float>(stand - 1));
            goals() &= ~inner;  // exactly at the spacing distance
        }
        goals() &= ~terrain();
        goals() &= ~bc::vision::champion_tiles();
        goals() &= ~bc::vision::camp_tiles();
#if ANTI_BOUNCE
        if (bc::round_number() < bounce_lock_until_) {
            return nullptr;  // we have been stepping back and forth: farm instead
        }
#endif
        if (goals().is_set(pos)) {
            ++sk_hold_turns_;
            return "sk-hold";
        }
        if (!goals().is_empty() && step_towards(goals())) {
#if SK_SPACE_COUNTS
            if (!charge) {
                ++sk_hold_turns_;  // a dance at spacing distance counts as waiting
            }
#endif
#if MOVE_HIT
            // Melee champions walk and hit in the same turn. Charging used to
            // stop at the step: a 300-health Cassi stepped back out of reach
            // before our Varg's next turn, 59 times in a row.
            if (me.can_attack()) {
                const bc::bitboard reach_now = me.attack_tiles();
                int best = -1;
                for (std::size_t i = 0; i < foes.size(); ++i) {
                    if (!reach_now.is_set(foes[i].tile) || !bc::vision::has_champion(foes[i].tile)) {
                        continue;
                    }
                    if (best < 0 || foes[i].hp < foes[static_cast<std::size_t>(best)].hp) {
                        best = static_cast<int>(i);
                    }
                }
                if (best >= 0) {
                    const vec2 t = foes[static_cast<std::size_t>(best)].tile;
                    me.attack(bc::vision::champion_at(t));
                    cast_post_move_ability(t);
                    sk_hold_turns_ = 0;
                    sk_chase_turns_ = 0;
                    return "sk-charge-hit";
                }
            }
#endif
            return charge ? "sk-charge" : "sk-space";
        }
        return nullptr;
    }

    sk_hold_turns_ = 0;
    if (!exposed) {
        return nullptr;  // not our fight and nobody can reach us: keep farming
    }
    // Losing and in reach. One chaser: stun it if we can (it loses its next
    // turn). Then get out of everyone's reach.
    if (chaser >= 0 && stun_chaser(foes[static_cast<std::size_t>(chaser)].tile, chasers == 1)) {
        if (!me.can_move()) {
            return "sk-stun";
        }
    }
#if SK_FLEE_HOME
    // Run for home. retreat() maximised distance from every camp and enemy at
    // once, and between a camp group and two chasers it stepped back and forth
    // over three tiles for 17 turns while being shot (interlock, Varg dead at
    // round 60). Each step now heads for our spawn, preferring tiles fewer
    // enemies can hit next turn; a dash goes the same way first.
    if (me.can_move()) {
        const auto cost = [&](vec2 t) {
            const std::uint16_t d = spawn_field_.get(t);
            float c = d == bc::distance_field::unreachable ? 1e6f : static_cast<float>(d);
            for (const Foe& f : foes) {
                if (chebyshev(t, f.tile) <= foe_reach(f)) {
                    c += PRM.sk_flee_penalty;
                }
            }
            return c;
        };
        const auto rebuild = [&]() {
            blocked() = terrain();
            blocked() |= bc::vision::champion_tiles();
            blocked() |= bc::vision::teleport_tiles();
            blocked() |= bc::vision::camp_tiles();
            blocked().set(me.position(), false);
        };
        rebuild();
        if (me.can_cast()) {
            const auto abilities = me.abilities();
            for (int i = 0; i < 2; ++i) {
                const auto& ab = abilities[i];
                if (!ab.is_dash() || !ab.is_ready() || !ab.can_target_ground()) {
                    continue;
                }
                bc::bitboard options = blocked().reachable_tiles(me.position(), 2);
                options &= ab.valid_tiles();
                options.set(me.position(), false);
                float best_c = cost(me.position());
                vec2 to = me.position();
                for (vec2 t : options.positions()) {
                    const float c = cost(t);
                    if (c < best_c) {
                        best_c = c;
                        to = t;
                    }
                }
                if (to != me.position() && ab.use(to)) {
                    rebuild();  // vision moved with us
                }
                break;
            }
        }
        if (me.can_move()) {
            const vec2 now = me.position();
            blocked().reachable_tiles_into(now, static_cast<std::uint16_t>(me.base_stats().base_move_speed),
                                           frontier(), scratch(), reach());
            float best_c = cost(now);
            vec2 best = now;
            for (vec2 t : reach().positions()) {
                const float c = cost(t);
                if (c < best_c) {
                    best_c = c;
                    best = t;
                }
            }
            if (best != now && me.move_absolute(best)) {
                return "sk-flee";
            }
        }
        if (me.position() != pos) {
            return "sk-flee";  // dashed
        }
    }
#else
    if (retreat()) {
        return "sk-flee";
    }
#endif
    if (pick >= 0) {
        // Cornered: hit back rather than stand there.
        const vec2 t = foes[static_cast<std::size_t>(pick)].tile;
        me.attack(bc::vision::champion_at(t));
        skirmish_cast_ = true;
        cast_best_ability(true, t);
        skirmish_cast_ = false;
        return "sk-cornered";
    }
    return nullptr;
}
#endif

bool Bot::hunt() {
    auto& me = bc::self();
#if HUNT_SKIP_SPAWN
    // An enemy standing on its own spawn heals to full at its turn end, so it
    // cannot be worn down there. Against an opponent that idled at home, every
    // hunter spent the whole game hitting it (packs: 6 captures in 2000 rounds).
    bc::bitboard enemies = bc::vision::champion_tiles(team::enemy);
    enemies &= ~enemy_spawn_;
#else
    bc::bitboard enemies = bc::vision::champion_tiles(team::enemy);
#endif
#if HUNT_ADV_X10 > 0
    // Only start a fight we should win (see local_power_ratio): on the ladder our
    // hunters walked into strength-stacked melee teams one at a time and lost
    // those fights 16:1 and 11:0.
    if (local_power_ratio() < HUNT_ADV_X10 / 10.0f) {
        return false;
    }
#endif
#if HUNT_PREY_BAG > 0
    // Only chase prey worth the trip: a bag we would take on the kill, a
    // channel a hit or stun cancels, or a champion already nearly dead. A fast
    // pure farmer beat the hunt-everything bot 11/18 once spawn healing worked.
    for (vec2 t : enemies.positions()) {
        if (!bc::vision::has_champion(t)) {
            enemies.set(t, false);
            continue;
        }
        const auto e = bc::vision::champion_at(t);
        const bool worth = e.gem_count() >= HUNT_PREY_BAG || e.is_submitting_gems() || e.is_recalling()
                           || e.health() < e.max_health() * 0.35f;
        if (!worth) {
            enemies.set(t, false);
        }
    }
#endif
    if (enemies.is_empty()) {
        return false;
    }
#if HUNT_NUMBERS > 0
    // Do not walk into a fight we are outnumbered in. Count champions of each
    // side within HUNT_NUMBERS tiles of us (ourselves included).
    {
        goals().clear();
        goals().draw_chebyshev(me.position(), static_cast<float>(HUNT_NUMBERS));
        bc::bitboard near_enemies = enemies;
        near_enemies &= goals();
        bc::bitboard near_allies = bc::vision::champion_tiles(team::ally);
        near_allies &= goals();
        if (near_enemies.count() > near_allies.count()) {
            return false;
        }
    }
#endif
    if (try_attack()) {
        hunt_steps_ = 0;
        return true;
    }
    if (use_abilities() == 2) {
        return true;
    }
#if HUNT_CHASE_LIMIT > 0
    // Walking after prey that keeps its distance is a lost turn every turn
    // (lanes: 56-73 hunt turns per champion in a game we lost 755-1019).
    if (++hunt_steps_ > HUNT_CHASE_LIMIT) {
        hunt_steps_ = 0;
        hunt_block_until_ = bc::round_number() + PRM.hunt_chase_block;
        return false;
    }
#endif
    const float reach_tiles = static_cast<float>(me.attack_range());
    goals().clear();
    for (vec2 t : enemies.positions()) {
        goals().draw_chebyshev(t, reach_tiles);
    }
    goals() &= ~enemies;
    goals() &= ~terrain();
#if ANTI_BOUNCE
    if (bc::round_number() < bounce_lock_until_) {
        return false;
    }
#endif
    if (goals().is_empty() || !step_towards(goals())) {
        return false;
    }
#if MOVE_HIT
    if (me.can_attack()) {
        vec2 hit{-1, -1};
        if (basic_attack(hit)) {
            cast_post_move_ability(hit);
            hunt_steps_ = 0;
        }
    }
#endif
    return true;
}

// Support pairing. Willow's heal (3x Focus, range 4) ran at ~10% of its
// capacity because she farmed on her own and allies were rarely in range when
// hurt. Varg soaks the most damage, so he publishes his position and she keeps
// within healing range of him. Shared memory bytes 4-6: [x, y, round & 0xFF].
// Offsets 0-1 belong to the (disabled) claim/pack experiments.
bool Bot::follow_buddy() {
    auto& me = bc::self();
    const int type = static_cast<int>(me.champion_name());
    const std::uint32_t round = bc::round_number();
    if (type == PRM.support_buddy) {
        const vec2 p = me.position();
        const std::uint8_t packed[3] = {static_cast<std::uint8_t>(p.x), static_cast<std::uint8_t>(p.y),
                                        static_cast<std::uint8_t>(round & 0xFFu)};
        bc::shared_memory.write(4, std::span<const std::uint8_t>{packed, 3});
        return false;  // the buddy itself carries on as normal
    }
    if (type != SUPPORT_CHAMPION) {
        return false;
    }
    std::uint8_t packed[3] = {0, 0, 0};
    bc::shared_memory.read(4, std::span<std::uint8_t>{packed, 3});
    if (((round - packed[2]) & 0xFFu) > 3) {
        return false;  // buddy dead, or never published
    }
    const vec2 buddy{packed[0], packed[1]};
    if (chebyshev(me.position(), buddy) <= PRM.support_range) {
        return false;  // close enough: farm, fight and heal from here
    }
    // Heal on the way: the heal is walk-compatible, and an earlier version
    // returned here without casting, so following actually REDUCED healing.
    // A cast that excludes walking ends the turn instead of moving.
    if (use_abilities() == 2) {
        return true;
    }
    goals().clear();
    goals().draw_chebyshev(buddy, static_cast<float>(PRM.support_range));
    goals() &= ~terrain();
    return !goals().is_empty() && step_towards(goals());
}

// Walk toward a group. While any of its camps are alive the goal is a tile
// from which we can hit one; only once they are all dead is it the spawn tiles
// themselves, for the capture.
//
// Using the spawn tiles as the goal throughout stalled melee champions on
// multi-camp groups: after killing one wolf of a span-2 group, Varg stood on
// its spawn tile, "already at the goal", with the other two wolves out of
// melee range. 127 wasted turns on rows.
bool Bot::approach_group(int index) {
    PROF_SCOPE(5);
    auto& me = bc::self();
    const Group& g = groups_[static_cast<std::size_t>(index)];

    bc::bitboard live = g.spawn_tiles;
    live &= bc::vision::camp_tiles();
#if RESPAWN_PLAN
    // Respawning: a group only comes back when ALL its spawn tiles are free,
    // so wait in attack reach of them but never on them.
    if (respawn_on_ && live.is_empty() && bc::round_number() < g.back_at_round) {
        goals().clear();
        for (vec2 t : g.spawn_tiles.positions()) {
            goals().draw_chebyshev(t, static_cast<float>(me.attack_range()));
        }
        goals() &= ~g.spawn_tiles;
        goals() &= ~terrain();
        if (!goals().is_empty()) {
            return step_towards(goals());
        }
    }
#endif
    if (live.is_empty()) {
        return step_towards(g.spawn_tiles);
    }

    const float reach_tiles = static_cast<float>(me.attack_range());
    const auto live_tiles = live.positions();

#if VARG_CENTER
    // Splash hits everything within radius 1 of the TARGET, and a melee
    // champion can only target an adjacent camp. Stopping at the first tile in
    // reach of any camp often leaves the centre of a span-2 group out of reach,
    // so the splash catches two camps instead of four. Aim for a tile next to
    // the camp with the most neighbours instead.
    if (splash_ && live_tiles.size() > 1) {
        const auto camp_tiles = bc::vision::camp_tiles();
        int most = 0;
        for (vec2 t : live_tiles) {
            most = std::max(most, camps_around(camp_tiles, t));
        }
        goals().clear();
        for (vec2 t : live_tiles) {
            if (camps_around(camp_tiles, t) == most) {
                goals().draw_chebyshev(t, reach_tiles);
            }
        }
        goals() &= ~live;
        goals() &= ~terrain();
        if (!goals().is_empty()) {
            // Already in a central spot: stay put and let basic_attack choose.
            if (goals().is_set(me.position())) {
                return false;
            }
            return step_towards(goals());
        }
    }
#endif

#if TANK_GATE
    // Ranged and nobody is holding this group's attention: wait one tile
    // outside its reach (abilities still land from there) instead of walking
    // into range and soaking every hit on 700-750 health.
    if (ranged_ && !g.threats.empty() && index != released_group_) {
        const auto camp_tiles = bc::vision::camp_tiles();
        refresh_others();
        if (stage_group_ != index) {
            stage_group_ = index;
            staged_turns_ = 0;
        }
        if (staged_turns_ >= PRM.tank_wait) {
            released_group_ = index;  // nobody came: fight it alone after all
        } else if (!tanked(index, camp_tiles) && !solo_ok(index, me.position(), camp_tiles)) {
            bc::bitboard danger;
            danger.clear();
            goals().clear();
            for (const Threat& t : g.threats) {
                if (camp_tiles.is_set(t.tile)) {
                    danger.draw_chebyshev(t.tile, static_cast<float>(t.range));
                    goals().draw_chebyshev(t.tile, static_cast<float>(t.range + 1));
                }
            }
            goals() &= ~danger;
            goals() &= ~terrain();
            goals() &= ~camp_tiles;
            if (!goals().is_empty()) {
                if (goals().is_set(me.position())) {
                    ++staged_turns_;
                    return false;
                }
                return step_towards(goals());
            }
        }
    }
#endif

    goals().clear();
    for (vec2 t : live_tiles) {
        goals().draw_chebyshev(t, reach_tiles);
    }
    goals() &= ~live;          // the camps' own tiles are occupied
    goals() &= ~terrain();     // and so are walls, holes, altars, enemy spawn
    if (goals().is_empty()) {
        return step_towards(g.spawn_tiles);
    }
#if SK_AVOID_ROUNDS > 0
    if (bc::round_number() < danger_until_) {
        const bc::bitboard target = goals();
        return step_towards_avoid(target, danger_zone_);
    }
#endif
    return step_towards(goals());
}

// One step along the gradient of a field expanded from the goals. Candidate
// steps come from reachable_tiles so we never try to enter a known-occupied
// tile, which would throw.
bool Bot::step_towards(const bc::bitboard& target_tiles) {
    auto& me = bc::self();
    if (!me.can_move()) {
        return false;
    }
    const vec2 from = me.position();
#if APPROACH_STRICT
    // Farming right after a lost fight: only goal tiles outside the enemies'
    // reach count. A camp whose attack tiles sit in that reach pulled melee
    // champions in and out of it (17-turn dance on corners).
    bc::bitboard strict_goals;
    const bool strict = approach_avoid_ && bc::round_number() < danger_until_;
    if (strict) {
        strict_goals = target_tiles;
        strict_goals &= ~danger_zone_;
        if (strict_goals.is_empty()) {
            return false;  // wait outside rather than walk in
        }
    }
    const bc::bitboard& goal_tiles = strict ? strict_goals : target_tiles;
#else
    const bc::bitboard& goal_tiles = target_tiles;
#endif
    if (goal_tiles.is_set(from)) {
        return false;
    }

    blocked() = terrain();
    blocked() |= bc::vision::champion_tiles();
    blocked() |= bc::vision::teleport_tiles();
    // Living camps occupy their tiles. Leaving them out let a path run through
    // another group's camp, and stepping onto it threw "Known occupied
    // destination" (engine error 22), losing the rest of the turn.
    blocked() |= bc::vision::camp_tiles();
    blocked().set(from, false);

    // Anti-oscillation: extra tiles to keep off this step (dropped again if they
    // leave no path at all).
    bc::bitboard extra;
    extra.clear();
#if BOUNCE_BACKSTEP
    // Back and forth detected: never step back onto last turn's tile. Every
    // decision flip (target, hunt, bank, flee) turns into a two-tile dance
    // otherwise; ladder replays showed 150 such turns in one game.
    if (bc::round_number() < bounce_lock_until_ && pos_hist_[1].x >= 0 && pos_hist_[1] != from
        && !goal_tiles.is_set(pos_hist_[1])) {
        extra.set(pos_hist_[1], true);
    }
#endif
#if APPROACH_AVOID
    // Walking to farm: route around the reach of the enemies we just left
    // (farm-step into reach, flee, farm-step again was the third most common
    // dance).
    if (approach_avoid_ && bc::round_number() < danger_until_) {
        bc::bitboard zone = danger_zone_;
        zone.set(from, false);
        zone &= ~goal_tiles;
        extra |= zone;
    }
#endif
    const bc::bitboard base_blocked = blocked();
    blocked() |= extra;

    // Goal tiles must not count as walls, or the search cannot reach them.
    bc::bitboard walls = blocked();
    walls &= ~goal_tiles;

    here().clear();
    here().set(from, true);
    field().compute_to(walls, goal_tiles, here(), visited());
    if (!extra.is_empty() && field().get(from) == bc::distance_field::unreachable) {
        // No way around: take the ordinary path. Restore the mask rather than
        // clearing the extra bits -- the danger zone covers walls and occupied
        // tiles too, and clearing them sent steps onto forbidden tiles.
        blocked() = base_blocked;
        walls = blocked();
        walls &= ~goal_tiles;
        field().compute_to(walls, goal_tiles, here(), visited());
    }

#if DASH_TRAVEL
    // The ladder's fast teams dash every time it is off cooldown while
    // travelling (Issac, Ren, Vendetta: +2 tiles every 8 turns, ~25% faster
    // over long walks). Dash is walk-compatible, so walk after it as usual.
    if (me.can_cast() && field().get(from) > 3 && field().get(from) != bc::distance_field::unreachable) {
        const auto abilities = me.abilities();
        for (int i = 0; i < 2; ++i) {
            const auto& ab = abilities[i];
            if (!ab.is_dash() || !ab.is_ready() || !ab.can_target_ground()) {
                continue;
            }
            bc::bitboard options = blocked().reachable_tiles(from, 2);
            options &= ab.valid_tiles();
            options.set(from, false);
            std::uint16_t near = field().get(from);
            vec2 to = from;
            for (vec2 t : options.positions()) {
                const std::uint16_t d = field().get(t);
                if (d + 1 < near) {  // at least two steps of progress
                    near = d;
                    to = t;
                }
            }
            bool dashed = false;
            if (to != from) {
                try {
                    dashed = ab.use(to);
                } catch (const bc::error&) {
                    dashed = false;  // landing tile taken earlier this round (stale vision)
                }
            }
            if (dashed) {
                if (!me.can_move()) {
                    return true;
                }
                // Vision moved with us: rebuild the occupancy mask, or the
                // follow-up step can land on a champion the dash just revealed
                // (engine error 22).
                blocked() = terrain();
                blocked() |= bc::vision::champion_tiles();
                blocked() |= bc::vision::teleport_tiles();
                blocked() |= bc::vision::camp_tiles();
                blocked().set(me.position(), false);
                break;
            }
        }
    }
    const vec2 start = me.position();
    std::uint16_t best_dist = field().get(start);
    vec2 best = start;
    const int speed = me.base_stats().base_move_speed;
    blocked().reachable_tiles_into(start, static_cast<std::uint16_t>(speed), frontier(), scratch(),
                                   reach());
#else
    std::uint16_t best_dist = field().get(from);
    vec2 best = from;
    const int speed = me.base_stats().base_move_speed;
    blocked().reachable_tiles_into(from, static_cast<std::uint16_t>(speed), frontier(), scratch(),
                                   reach());
#endif
    for (vec2 t : reach().positions()) {
        const std::uint16_t d = field().get(t);
        if (d < best_dist) {
            best_dist = d;
            best = t;
        }
    }

#if DASH_TRAVEL
    if (best == start) {
        return start != from;  // dashed but no further step
    }
#else
    if (best == from) {
        return false;
    }
#endif
    PROF_SCOPE(15);
    try {
        return me.move_absolute(best);
    } catch (const bc::error&) {
        // Vision can lag an ally's move made earlier this round, so the tile
        // looked free but is taken (engine error 22, "Known occupied
        // destination", seen on round 2 when the whole team leaves spawn).
        // Take the next-best step instead of losing the turn.
        vec2 alt = from;
        std::uint16_t alt_dist = field().get(from);
        for (vec2 t : reach().positions()) {
            if (t == best) {
                continue;
            }
            const std::uint16_t d = field().get(t);
            if (d < alt_dist) {
                alt_dist = d;
                alt = t;
            }
        }
        if (alt == from) {
            return false;
        }
        try {
            return me.move_absolute(alt);
        } catch (const bc::error&) {
            return false;
        }
    }
}

// CAP_RECALL. A recall started while holding a cleared group still pays out:
// the champion stands on the tiles for the whole channel. Timed so the
// teleport lands on the payout round, the bank trip costs only the walk from
// spawn to the nearest altar instead of the walk from the camp, and the
// champion arrives healed with the shop open. Only when nothing can contest the
// capture or hit us mid-channel (damage cancels a recall).
bool Bot::cap_recall_now(int gi) {
    auto& me = bc::self();
    if (gi < 0 || static_cast<std::size_t>(gi) >= groups_.size()) {
        return false;
    }
    const auto items = me.item_count();
    const bool home = items[bc::item_type::home_emblem_of_strength] + items[bc::item_type::home_emblem_of_focus]
                      + items[bc::item_type::home_emblem_of_health] > 0;
    const int recall_turns = home ? 3 : bc::constants::recall_time;
    const int need = std::max(1, bc::constants::capture_time + 2 - recall_turns + PRM.cap_recall_extra);
    if (cap_hold_rounds_ < need) {
        return false;
    }
    bc::bitboard close;
    close.clear();
    close.draw_chebyshev(me.position(), static_cast<float>(PRM.cap_recall_clear));
    close &= bc::vision::champion_tiles(team::enemy);
    close &= ~enemy_spawn_;
    if (!close.is_empty() || in_camp_danger()) {
        return false;
    }
    const Group& g = groups_[static_cast<std::size_t>(gi)];
    bc::bitboard holders = g.spawn_tiles;
    holders &= bc::vision::champion_tiles(team::ally);
    const auto n = std::max<std::size_t>(1, holders.positions().size());
    const std::uint32_t gems_after = me.gem_count() + g.handle.gem_value() / static_cast<std::uint32_t>(n);
    const std::uint32_t gold_after = me.gold_count() + g.handle.gold_value() / static_cast<std::uint32_t>(n);
    const std::uint16_t here = altar_field_.get(me.position());
    const bool closer = spawn_altar_dist_ != bc::distance_field::unreachable
                        && (here == bc::distance_field::unreachable
                            || static_cast<int>(spawn_altar_dist_) <= static_cast<int>(here) + PRM.cap_recall_slack);
    bool bank = closer && gems_after >= PRM.cap_recall_min;
#if CAP_RECALL_SAVE > 0
    // A smaller bag is worth banking when the teleport saves a long walk
    // (lanes: the middle is ~27 from the altars, spawn 7).
    if (closer && !bank && gems_after >= PRM.cap_recall_min2 && here != bc::distance_field::unreachable
        && static_cast<int>(here) - static_cast<int>(spawn_altar_dist_) >= CAP_RECALL_SAVE) {
        bank = true;
    }
#endif
    const bool shop = !remote_shop_ && gold_after >= PRM.gold_recall;
    const bool heal = me.health() < me.max_health() * PRM.cap_recall_heal;
    if (!bank && !shop && !heal) {
        return false;
    }
    force_bank_ = bank && PRM.cap_recall_bank;
    return true;
}

// BUSH_SWEEP: an invisible stunner beside an altar sits in a bush (you cannot
// see into one from outside). Step into the bush tiles around that altar, the
// nearest first, so it shows up and skirmish() can take the fight.
bool Bot::bush_sweep() {
    auto& me = bc::self();
    if (bc::round_number() >= sweep_until_ || sweep_altar_.x < 0 || !me.can_move()) {
        return false;
    }
    bc::bitboard close;
    close.clear();
    close.draw_chebyshev(me.position(), 5.0f);
    close &= bc::vision::champion_tiles(team::enemy);
    if (!close.is_empty()) {
        sweep_until_ = 0;  // found someone: the fight logic takes it from here
        return false;
    }
    goals().clear();
    goals().draw_chebyshev(sweep_altar_, 3.0f);
    goals() &= bc::map::bushes();
    goals() &= ~terrain();
    goals() &= ~bc::vision::champion_tiles();
    goals().set(me.position(), false);
    if (goals().is_empty()) {
        sweep_until_ = 0;
        return false;
    }
    return step_towards(goals());
}

// Camps have attack range 3 and do not chase, so stepping a few tiles clear is
// a complete escape. This matters because recall is cancelled by damage: trying
// to recall next to a live camp just loses the channel every round until death.
bool Bot::in_camp_danger() {
    auto& me = bc::self();
    goals().clear();
    goals().draw_chebyshev(me.position(), 4.0f);
    goals() &= bc::vision::camp_tiles();
    return !goals().is_empty();
}

bool Bot::in_enemy_danger() {
    auto& me = bc::self();
    goals().clear();
    goals().draw_chebyshev(me.position(), 4.0f);
    goals() &= bc::vision::champion_tiles(team::enemy);
    return !goals().is_empty();
}

// Walk directly away from the nearest camp.
bool Bot::retreat() {
    PROF_SCOPE(6);
    auto& me = bc::self();
    if (!me.can_move()) {
        return false;
    }
    const vec2 from = me.position();

    // Flee both camps and enemy champions, not just camps.
    bc::bitboard danger = bc::vision::camp_tiles();
    danger |= bc::vision::champion_tiles(team::enemy);
    if (danger.is_empty()) {
        return false;
    }

    blocked() = terrain();
    blocked() |= bc::vision::champion_tiles();
    blocked() |= bc::vision::teleport_tiles();
    // Living camps occupy their tiles. Leaving them out let a path run through
    // another group's camp, and stepping onto it threw "Known occupied
    // destination" (engine error 22), losing the rest of the turn.
    blocked() |= bc::vision::camp_tiles();
    blocked().set(from, false);

    bc::bitboard walls = blocked();
    walls &= ~danger;
    field().compute(walls, danger, visited(), 8);

#if USE_DASH_RETREAT
    // A dash moves up to 2 tiles and is compatible with walking, so it can
    // roughly double the disengage distance in one turn. Vendetta, Vesper Vale,
    // Ren and Issac all carry one and the bot was never using them.
    if (me.can_cast()) {
        const auto abilities = me.abilities();
        for (int i = 0; i < 2; ++i) {
            const auto& ab = abilities[i];
            if (!ab.is_dash() || !ab.is_ready() || !ab.can_target_ground()) {
                continue;
            }
            // valid_tiles() is casting range only and does not check that a
            // legal 2-step dash path exists; dashing to such a tile threw
            // "Destination is unreachable" (engine error 32).
            bc::bitboard options = blocked().reachable_tiles(from, 2);
            options &= ab.valid_tiles();
            options.set(from, false);
            std::uint16_t far_dist = field().get(from);
            vec2 far_tile = from;
            for (vec2 t : options.positions()) {
                const std::uint16_t d = field().get(t);
                if (d > far_dist) {
                    far_dist = d;
                    far_tile = t;
                }
            }
            if (far_tile != from && ab.use(far_tile)) {
                break;  // the walk below still runs: dash is walk-compatible
            }
        }
    }
#endif

    // Highest distance-from-camps wins; unreachable means fully clear.
    const vec2 now = me.position();
    std::uint16_t best_dist = field().get(now);
    vec2 best = now;
    const int speed = me.base_stats().base_move_speed;
    blocked().reachable_tiles_into(now, static_cast<std::uint16_t>(speed), frontier(), scratch(),
                                   reach());
#if RETREAT_TO_ALLY
    // Chased by an enemy champion (same speed, so it can't be outrun): run to
    // the nearest ally instead of into the open. 42 of 87 deaths in contested
    // games happened mid-retreat. Any step that gets no closer to the danger
    // is allowed; among those, the one nearest an ally wins.
    if (in_enemy_danger()) {
        bc::bitboard allies = bc::vision::champion_tiles(team::ally);
        allies.set(now, false);
        const auto ally_tiles = allies.positions();
        if (!ally_tiles.empty()) {
            const std::uint16_t here_d = field().get(now);
            int best_a = 1 << 30;
            vec2 pick = now;
            for (vec2 t : reach().positions()) {
                const std::uint16_t d = field().get(t);
                if (d < here_d) {
                    continue;
                }
                int a = 1 << 30;
                for (vec2 o : ally_tiles) {
                    a = std::min(a, chebyshev(o, t));
                }
                if (a < best_a) {
                    best_a = a;
                    pick = t;
                }
            }
            if (pick != now && best_a < PRM.retreat_ally_range) {
                return me.move_absolute(pick);
            }
        }
    }
#endif
    for (vec2 t : reach().positions()) {
        const std::uint16_t d = field().get(t);
        if (d > best_dist) {
            best_dist = d;
            best = t;
        }
    }
    return best != now && me.move_absolute(best);
}

// BAG_DYN / BAG_GUARD: remember when an enemy champion was last close. On the
// ladder the killer took the whole bag in 27 of 32 deaths with gems, so how much
// we carry before walking to an altar depends on who is around.
void Bot::track_threats() {
    threat_now_ = false;
#if BAG_DYN || BAG_GUARD
    auto& me = bc::self();
    const vec2 pos = me.position();
    bc::bitboard enemies = bc::vision::champion_tiles(team::enemy);
    enemies &= ~enemy_spawn_;
    for (vec2 t : enemies.positions()) {
        if (chebyshev(pos, t) <= PRM.bag_threat_radius) {
            threat_now_ = true;
            last_threat_round_ = bc::round_number();
            break;
        }
    }
#if BAG_TEAM_THREAT
    // Shared memory byte 6: the low byte of the last round any of us saw one.
    std::uint8_t team_seen = 0;
    bc::shared_memory.read(6, std::span<std::uint8_t>{&team_seen, 1});
    const std::uint32_t round = bc::round_number();
    if (threat_now_) {
        const std::uint8_t v = static_cast<std::uint8_t>(round & 0xFFu);
        bc::shared_memory.write(6, std::span<const std::uint8_t>{&v, 1});
    } else if (team_seen != 0 && ((round - team_seen) & 0xFFu) <= PRM.bag_quiet_rounds) {
        last_threat_round_ = std::max(last_threat_round_, round - ((round - team_seen) & 0xFFu));
    }
#endif
#endif
}

// Bag size that sends us to an altar. Small while enemies are about (a death
// hands them the bag); larger when it has been quiet, because on rows a third
// of all champion-turns went into walking to altars after every capture --
// unless an altar is close anyway.
std::uint32_t Bot::tribute_threshold() {
    auto& me = bc::self();
    const std::uint32_t carried = me.gem_count();
    const std::uint32_t ours = bc::global_submitted_gems(team::ally);
    if (ours + carried >= bc::constants::winning_gems) {
        return 1;
    }
    std::uint32_t min_bag = PRM.tribute_min;
#if BAG_DYN
    const std::uint32_t round = bc::round_number();
    const bool quiet = last_threat_round_ == 0 || round > last_threat_round_ + PRM.bag_quiet_rounds;
    if (quiet) {
        const std::uint16_t d = altar_field_.get(me.position());
        const bool near_altar = d != bc::distance_field::unreachable && d <= PRM.bag_altar_near;
        if (!near_altar) {
            min_bag = PRM.bag_safe_min;
        }
    }
#endif
    return min_bag;
}

// WARDS: one permanent ward per champion (placement radius 2, vision 6). Mode 1
// keeps it at the altar we bank at, so campers and chasers are seen coming;
// mode 2 leaves it at the group we just captured, which shows when it is back
// and who takes it.
bool Bot::try_place_ward() {
#if WARDS
    auto& me = bc::self();
    const std::uint32_t round = bc::round_number();
    if (round < next_ward_round_) {
        return false;
    }
    const vec2 pos = me.position();
    vec2 spot{-1, -1};
#if WARDS == 1
    for (vec2 a : altars_) {
        if (chebyshev(pos, a) <= 3 && (ward_at_.x < 0 || chebyshev(ward_at_, a) > 3)) {
            spot = a;
            break;
        }
    }
#else
    if (target_ >= 0) {
        const Group& g = groups_[static_cast<std::size_t>(target_)];
        if (chebyshev(pos, g.anchor) <= 3 && (ward_at_.x < 0 || chebyshev(ward_at_, g.anchor) > 4)) {
            spot = g.anchor;
        }
    }
#endif
    if (spot.x < 0) {
        return false;
    }
    // Any free tile within placement range, closest to the spot.
    const int r = static_cast<int>(bc::constants::ward_placement_radius);
    vec2 best{-1, -1};
    int best_d = 1 << 30;
    const bc::bitboard occupied = bc::vision::champion_tiles();
    for (int dy = -r; dy <= r; ++dy) {
        for (int dx = -r; dx <= r; ++dx) {
            const vec2 t{pos.x + dx, pos.y + dy};
            if (t.x < 0 || t.y < 0 || t.x >= bc::map::width() || t.y >= bc::map::height()) {
                continue;
            }
            if (terrain().is_set(t) || (occupied.is_set(t) && t != pos)) {
                continue;
            }
            const int d = chebyshev(t, spot);
            if (d < best_d) {
                best_d = d;
                best = t;
            }
        }
    }
    if (best.x < 0) {
        return false;
    }
    next_ward_round_ = round + PRM.ward_every;
    try {
        if (me.place_ward(best)) {
            ward_at_ = best;
            return true;
        }
    } catch (const bc::error&) {
        next_ward_round_ = round + 10;
    }
#endif
    return false;
}

void Bot::play_turn() {
    PROF_SCOPE(0);
    g_stage = "start";
#if SKLOG
    {
        // Timeline for the fight-model labels: alive, gold (a kill pays 50), health.
        auto& m = bc::self();
        const bool alive = m.is_alive();
        std::cout << "SKT," << bc::round_number() << ',' << static_cast<int>(m.champion_name()) << ',' << (alive ? 1 : 0)
                  << ',' << m.gold_count() << ',' << (alive ? static_cast<int>(m.health()) : 0) << '\n';
    }
#endif
#if FINISH_CHECK
    target_confirmed_ = false;
#endif
    auto& me = bc::self();
#if FUEL_PROFILE
    if (bc::round_number() % 250 == 0) {
        prof::report();
    }
#endif

#if SPEED_LOG
    // Team banked gems every 10 rounds: the speed curve, comparable with the
    // ladder's top two (1000 gems by round ~492 on monolith). Every champion
    // prints it, so de-duplicate by round offline; it costs a few lines per
    // 10 rounds, unlike the per-turn trace.
    if (bc::round_number() % 10 == 0) {
        std::cout << "BANK," << bc::round_number() << ',' << bc::global_submitted_gems(team::ally) << ','
                  << bc::global_submitted_gems(team::enemy) << '\n';
    }
#endif

    // Debug trace for one champion: position, target and the branch that ended
    // the turn. Compiled out unless TRACE_CHAMPION names a champion_type.
#if TRACE_CHAMPION >= 0 || TRACE_CHAMPION == -2
    const char* why = "fell-through";
    struct Trace {
        const Bot* bot;
        const char** why;
        ~Trace() {
            try {
                auto& m = bc::self();
                // -2 traces every champion; otherwise only the named champion_type.
                if (TRACE_CHAMPION != -2 && static_cast<int>(m.champion_name()) != TRACE_CHAMPION) return;
                const auto p = m.position();
                std::cout << "TRACE," << bc::round_number() << ',' << p.x << ',' << p.y << ','
                          << static_cast<int>(m.health()) << ',' << m.gem_count() << ','
                          << m.gold_count() << ',' << bot->target_ << ',' << *why << ','
                          << static_cast<int>(m.champion_name()) << '\n';
            } catch (...) {
            }
        }
    } trace{this, &why};
#define WHY(s) (why = (s))
    // Capture accounting: a champion that was holding a cleared group last turn
    // and is richer now was paid for that capture. Each holder logs it, so
    // de-duplicate by (round, group) offline. Team banked gems every 10 rounds
    // give a speed curve directly comparable with the ladder replay.
    {
        const std::uint32_t gems_now = me.gem_count();
        const std::uint32_t gold_now = me.gold_count();
        if (trace_was_holding_ && (gems_now > trace_last_gems_ || gold_now > trace_last_gold_)) {
            std::cout << "CAPT," << bc::round_number() << ',' << trace_hold_group_ << ','
                      << static_cast<int>(gems_now) - static_cast<int>(trace_last_gems_) << ','
                      << static_cast<int>(gold_now) - static_cast<int>(trace_last_gold_) << '\n';
        }
        trace_last_gems_ = gems_now;
        trace_last_gold_ = gold_now;
        trace_was_holding_ = false;
    }
#else
// Must still EVALUATE its argument: call sites pass expressions with side
// effects, e.g. WHY(approach_group(t) ? "move" : "STEP-FAILED"). An earlier
// ((void)0) silently skipped those calls in every untraced build, so champions
// never walked to a camp and scored 0 gems in all 18 games.
#define WHY(s) ((void)(s))
#endif

#if USE_CAMP_CLAIMS
    claims_ = read_claims();
    if (claimed_ >= 0 && claimed_ < 64) {
        claims_ &= ~(1ull << claimed_);   // release last turn's claim
    }
    claimed_ = -1;
    // Publish on every exit path, including the dead and channelling ones, so a
    // claim never outlives the champion holding it by more than one round.
    struct Flush {
        const Bot* bot;
        ~Flush() { bot->publish_claims(); }
    } flush{this};
#endif

    // Leave channels running and skip turns where we cannot act.
if (PRM.claims2) {  // runtime per-map flag (was #if CLAIMS2)
    if (!me.is_alive() || me.is_recalling() || me.is_submitting_gems() || me.is_teleporting()) {
        clear_claim2();
    }
}  // end CLAIMS2
    if (!me.is_alive()) {
#if SIEGE_MAX_DEATHS >= 0
        // Team death counter in shared memory byte 7: a proxy for how hard the
        // opponent fights, which decides whether splitting off a siege is safe.
        if (was_alive_) {
            std::uint8_t deaths = 0;
            bc::shared_memory.read(7, std::span{&deaths, 1});
            if (deaths < 255) {
                ++deaths;
            }
            bc::shared_memory.write(7, std::span{&deaths, 1});
        }
#endif
        was_alive_ = false;
        WHY("dead");
        buy_items();
        return;
    }
    was_alive_ = true;
    if (me.is_recalling() || me.is_submitting_gems() || me.is_teleporting()) {
        WHY(me.is_submitting_gems() ? "channel-tribute"
            : me.is_recalling()     ? "channel-recall"
                                    : "channel-teleport");
        return;
    }
    // Enemies stun now (Tavi, Cassi, Ryth, Ren, Prism). recall() and
    // submit_gems() were called without any can-act check, and acting while
    // stunned throws "Champion cannot act" (engine error 44).
    if (me.buffs().has_stun()) {
if (PRM.bush_sweep) {  // runtime per-map flag (was #if BUSH_SWEEP)
        {
            const vec2 p = me.position();
            bc::bitboard seen_enemy;
            seen_enemy.clear();
            seen_enemy.draw_chebyshev(p, 5.0f);
            seen_enemy &= bc::vision::champion_tiles(team::enemy);
            if (seen_enemy.is_empty() && me.gem_count() > 0) {
                for (vec2 a : bc::map::altars().positions()) {
                    if (chebyshev(p, a) <= bc::constants::submit_gems_range + 1) {
                        sweep_altar_ = a;
                        sweep_until_ = bc::round_number() + PRM.bush_sweep_turns + 2;
                        break;
                    }
                }
            }
        }
}  // end BUSH_SWEEP
        WHY("stunned");
        return;
    }

    g_stage = "ensure_cache";
    ensure_cache();
#if SHARE_RESPAWNS
    read_respawns();
#endif
#if ROUTE_BANK
    if (altar_to_group_.size() < altars_.size()) {
        fill_altar_routes();
    }
#endif
    track_threats();
if (PRM.wards) {  // runtime per-map flag (was #if WARDS)
    try_place_ward();
}  // end WARDS

    safe_only_ = false;
    const float health_now = me.health();
    const bool hurt_since_last_turn = last_health_ >= 0.0f && health_now < last_health_ - 0.5f;
    last_health_ = health_now;
    hurt_last_ = hurt_since_last_turn;

    const bool at_spawn = bc::map::spawn_region(team::ally).is_set(me.position());

if (PRM.endgame_rush) {  // runtime per-map flag (was #if ENDGAME_RUSH)
    // The win condition is TRIBUTED gems; anything still carried when the game
    // ends is worth nothing. If what we carry would take the team over the
    // line, banking it wins outright, so it pre-empts fighting, hunting and
    // farming. Damage cannot interrupt a tribute channel, so this holds even
    // while being hit.
    if (const std::uint32_t carried = me.gem_count(); carried > 0) {
        const std::uint32_t banked = bc::global_submitted_gems(team::ally);
        bool rush = banked + carried >= bc::constants::winning_gems;
if (PRM.endgame_safe) {  // runtime per-map flag (was #if ENDGAME_SAFE)
        // A tribute takes ceil(bag / 10) turns and any stun cancels it. With an
        // enemy close, a long channel just restarts forever (a 304-gem Tavi sat
        // at an altar from round 660 to 742, stunned every 10-15 turns): let the
        // skirmish logic fight or leave first.
        if (rush && (carried + 9) / 10 > 3) {
            bc::bitboard close;
            close.clear();
            close.draw_chebyshev(me.position(), 4.0f);
            close &= bc::vision::champion_tiles(team::enemy);
            close &= ~enemy_spawn_;
            rush = close.is_empty();
        }
}  // end ENDGAME_SAFE
        if (rush && try_tribute(0)) {
            WHY("endgame-tribute");
            return;
        }
    }
}  // end ENDGAME_RUSH
    // Tavi's passive buys shards anywhere. Without this he walked home to
    // shop like everyone else and the passive did nothing.
    if (at_spawn || remote_shop_) {
        buy_items();
    }
if (PRM.spawn_heal_wait) {  // runtime per-map flag (was #if SPAWN_HEAL_WAIT)
    // Spawn heals only a champion that is STILL on a spawn tile when its turn
    // ends. Recall drops us on the spawn region's edge and the old code walked
    // straight off it in the same turn, so nobody was ever healed at home:
    // champions went back out at 30-40% health, or recalled again and looped
    // (Willow spent 281 of 579 turns recalling in a solo monolith game). Stand
    // still for the one turn it takes.
    if (at_spawn && health_now < me.max_health() * PRM.spawn_heal_below) {
        WHY("heal-at-spawn");
        return;
    }
}  // end SPAWN_HEAL_WAIT

if (PRM.anti_bounce) {  // runtime per-map flag (was #if ANTI_BOUNCE)
    {
        // Two full A-B-A-B cycles between two tiles: whatever keeps pulling us
        // back and forth (a kiting enemy, a spacing dance, flee then farm) is
        // locked out for a few rounds. Ladder games had 30-66-turn runs.
        const vec2 now = me.position();
        if (now == pos_hist_[1] && pos_hist_[0] == pos_hist_[2] && now != pos_hist_[0]) {
            bounce_lock_until_ = bc::round_number() + PRM.anti_bounce_rounds;
        }
        pos_hist_[2] = pos_hist_[1];
        pos_hist_[1] = pos_hist_[0];
        pos_hist_[0] = now;
    }
}  // end ANTI_BOUNCE
    // Priority Banking: never let skirmishes prevent banking!
    if (const std::uint32_t carried = me.gem_count(); carried > 0) {
        const std::uint32_t ours = bc::global_submitted_gems(team::ally);
        const std::uint32_t theirs = bc::global_submitted_gems(team::enemy);
        for (vec2 altar : altars_) {
            if (chebyshev(me.position(), altar) <= bc::constants::submit_gems_range
                && !bc::vision::altar_lock_tiles(team::enemy).is_set(altar)) {
                me.submit_gems(altar);
                WHY("at-altar-bank");
                return;
            }
        }
        if (ours + carried >= bc::constants::winning_gems) {
            if (try_tribute(0)) {
                WHY("win-rush");
                return;
            }
        }
    }

if (PRM.skirmish) {  // runtime per-map flag (was #if SKIRMISH)
    if (!at_spawn) {
        g_stage = "skirmish";
        if (const char* sk = skirmish()) {
            WHY(sk);
            return;
        }
    }
}  // end SKIRMISH

    // Hurt and away from spawn: get clear of camp range first, then recall.
    // Recalling while still being hit never completes.
    // The test used to be "is any camp within Chebyshev 4". That deadlocked
    // Varg on collision for 909 turns: a camp across a hole was within 4
    // tiles, so he refused to recall, but it was unreachable on foot so every
    // retreat step failed, and it was outside its attack range 3 so it never
    // hurt him either. Now: only actual damage, or an enemy champion close by,
    // blocks a recall, and a failed retreat falls back to walking home.
    // Enemy champions chase at our speed and burst (focus casters nuke for
    // 400+), so with one close the safe line is higher than against camps:
    // 42 of 87 deaths against a fight-back farmer happened while retreating.
    float retreat_line = PRM.retreat_health;
#if ENEMY_RETREAT_HEALTH_PCT > 0
    if (health_now < me.max_health() * (ENEMY_RETREAT_HEALTH_PCT / 100.0f) && in_enemy_danger()) {
        retreat_line = ENEMY_RETREAT_HEALTH_PCT / 100.0f;
    }
#endif
    if (!at_spawn && health_now < me.max_health() * retreat_line) {
#if LOW_HP_FIGHT
        // Retreat was built for camps, which do not chase: three steps out of
        // their range 3 is a complete escape. Enemy champions chase at our
        // speed, and melee ones move AND attack in the same turn, so running
        // from one just means dying without dealing damage. 20 of 37 deaths
        // in a full trace happened mid-retreat. If an enemy is already in
        // reach, hit it -- it may be low too.
        if (me.can_attack()) {
            bc::bitboard reach_enemy = me.attack_tiles();
            reach_enemy &= bc::vision::champion_tiles(team::enemy);
            const auto targets = reach_enemy.positions();
            if (!targets.empty()) {
                vec2 pick = targets[0];
                float lowest = 1e9f;
                for (vec2 t : targets) {
                    const float h = bc::vision::champion_at(t).health();
                    if (h < lowest) {
                        lowest = h;
                        pick = t;
                    }
                }
                me.attack(bc::vision::champion_at(pick));
                cast_best_ability(true, pick);
                WHY("fight-cornered");
                return;
            }
        }
#endif
        bool enemy_close = in_enemy_danger();
if (PRM.sk_recall_clear > 0) {  // runtime per-map flag (was #if SK_RECALL_CLEAR > 0)
        if (!enemy_close) {
            // A recall is five turns and any hit cancels it: with an enemy
            // anywhere in sight, keep running home instead (Cassi recalled at 15
            // health four tiles past a chaser and died mid-channel with Issac).
            bc::bitboard seen_enemies;
            seen_enemies.clear();
            seen_enemies.draw_chebyshev(me.position(), static_cast<float>(PRM.sk_recall_clear));
            seen_enemies &= bc::vision::champion_tiles(team::enemy);
            seen_enemies &= ~enemy_spawn_;
            enemy_close = !seen_enemies.is_empty();
        }
}  // end SK_RECALL_CLEAR > 0
        if (hurt_since_last_turn || enemy_close) {
#if BUSH_HIDE
            // From outside a bush you cannot see into it, and an attack needs a
            // visible target. Fleeing a chaser at equal speed rarely works (42
            // of 87 deaths happened retreating or recalling); a bush a few steps
            // away does: hide, then recall from inside it.
            if (in_enemy_danger()) {
                const auto& bushes = bc::map::bushes();
                const vec2 pos = me.position();
                bool enemy_in_bush = false;
                {
                    bc::bitboard close;
                    close.clear();
                    close.draw_chebyshev(pos, 3.0f);
                    close &= bc::vision::champion_tiles(team::enemy);
                    close &= bushes;
                    enemy_in_bush = !close.is_empty();
                }
                if (bushes.is_set(pos) && !enemy_in_bush) {
                    if (!hurt_since_last_turn) {
                        WHY("recall-bush");
                        me.recall();
                        return;
                    }
                } else if (!bushes.is_set(pos)) {
                    goals().clear();
                    goals().draw_chebyshev(pos, static_cast<float>(PRM.bush_range));
                    goals() &= bushes;
                    goals() &= ~bc::vision::champion_tiles();
                    if (!goals().is_empty() && step_towards(goals())) {
                        WHY("bush");
                        return;
                    }
                }
            }
#endif
if (PRM.sk_flee_home) {  // runtime per-map flag (was #if SK_FLEE_HOME)
            // Chased by champions: run home rather than away from everything
            // at once (that oscillated between camps and chasers).
            if (enemy_close && step_towards(bc::map::spawn_region(team::ally))) {
                WHY("retreat-home");
                return;
            }
}  // end SK_FLEE_HOME
            if (retreat()) {
                WHY("retreat");
            } else if (step_towards(bc::map::spawn_region(team::ally))) {
                WHY("retreat-home");
            } else {
                WHY("recall-cornered");
                me.recall();
            }
            return;
        }
#if SAFE_FARM_HEALTH_PCT > 0
        // Nothing is hitting us. Recall is a 5-turn channel plus the walk back,
        // and accounted for ~13% of all champion-turns. Gem and gold clusters
        // have 0 Strength, so a hurt champion can keep farming those safely and
        // only go home once it is critical.
        if (health_now > me.max_health() * (SAFE_FARM_HEALTH_PCT / 100.0f)) {
            safe_only_ = true;
        } else
#endif
        {
#if HURT_BANK > 0
            // Hurt with a bag and an altar close: bank first. Damage does not
            // cancel a tribute (only stuns do), and a recall home on elkring is
            // 23 tiles from either altar, so the bag went home and back out
            // again (ladder: 17-24 recalls with a bag per elkring game).
            if (me.gem_count() >= HURT_BANK && !in_enemy_danger()) {
                const std::uint16_t d = altar_field_.get(me.position());
                if (d != bc::distance_field::unreachable && d <= PRM.hurt_bank_dist && try_tribute(1)) {
                    WHY("hurt-bank");
                    return;
                }
            }
#endif
            WHY("recall-hurt");
            me.recall();
            return;
        }
    }

    if (!me.can_move() && !me.can_attack()) {
        WHY("cannot-act");
        return;
    }

if (PRM.bag_guard) {  // runtime per-map flag (was #if BAG_GUARD)
    // An enemy close by and a bag worth taking: bank it now rather than farm
    // on with it, unless our side clearly wins here.
    if (PRM.bag_guard_bank && threat_now_ && me.gem_count() >= PRM.bag_guard_min && local_power_ratio() < PRM.bag_guard_ratio) {
        g_stage = "guard-bank";
        if (try_tribute(1)) {
            WHY("guard-bank");
            return;
        }
    }
}  // end BAG_GUARD

    if (is_ambusher_) {
        ambush_turn();
        return;
    }

#if SUPPORT_CHAMPION >= 0
    if (follow_buddy()) {
        WHY("follow-buddy");
        return;
    }
#endif

if (PRM.bush_sweep) {  // runtime per-map flag (was #if BUSH_SWEEP)
    if (bush_sweep()) {
        WHY("bush-sweep");
        return;
    }
}  // end BUSH_SWEEP
    // If adjacent to an unlocked altar with a tribute-worthy bag, submit immediately
    if (me.gem_count() >= PRM.tribute_min || (me.gem_count() > 0 && bc::global_submitted_gems(team::ally) + me.gem_count() >= 1000)) {
        for (vec2 altar : altars_) {
            if (chebyshev(me.position(), altar) <= bc::constants::submit_gems_range
                && !bc::vision::altar_lock_tiles(team::enemy).is_set(altar)) {
                g_stage = "tribute-adjacent";
                me.submit_gems(altar);
                WHY("tribute-adjacent");
                return;
            }
        }
    }
    // Winning condition: carried gems complete the game (1000 gems)
    if (me.gem_count() > 0 && bc::global_submitted_gems(team::ally) + me.gem_count() >= 1000) {
        g_stage = "win-bank";
        if (try_tribute(1)) {
            WHY("win-bank");
            return;
        }
    }
if (PRM.bag_cap > 0) {  // runtime per-map flag (was #if BAG_CAP > 0)
    // Far too much to carry on: every extra capture makes the channel longer
    // and the death costlier. Bank now unless a fight is on.
    if (me.gem_count() >= PRM.bag_cap && !in_enemy_danger()) {
        g_stage = "bag-cap";
        if (try_tribute(1)) {
            WHY("bag-cap");
            return;
        }
    }
}  // end BAG_CAP > 0
if (PRM.lock_deny) {  // runtime per-map flag (was #if LOCK_DENY)
    // Consumables are free actions, so the denial check runs before hunting
    // (which returns early, and a channelling enemy is exactly what it chases).
    g_stage = "lock-deny";
    try_place_lock();
}  // end LOCK_DENY
#if DENY_RUSH
    g_stage = "deny-rush";
    if (health_now > me.max_health() * 0.5f && me.gem_count() < PRM.tribute_min && deny_rush()) {
        WHY("deny-rush");
        return;
    }
#endif
    g_stage = "hunt";
    {
        const std::uint32_t now_round = bc::round_number();
        bool may_hunt = is_hunter_ && health_now > me.max_health() * PRM.hunt_health && me.gem_count() <= PRM.hunt_max_bag;
if (PRM.hunt_cooldown > 0) {  // runtime per-map flag (was #if HUNT_COOLDOWN > 0)
        // A chase that stopped (prey out of sight, odds dropped) does not
        // restart next turn: hunt one turn, farm the next, hunt again was the
        // second most common back-and-forth.
        may_hunt = may_hunt && now_round >= hunt_block_until_;
}  // end HUNT_COOLDOWN > 0
if (PRM.hunt_bag_bank) {  // runtime per-map flag (was #if HUNT_BAG_BANK)
        // Carrying enough to bank: bank first (hunt <-> tribute flips).
        may_hunt = may_hunt && me.gem_count() < tribute_threshold();
}  // end HUNT_BAG_BANK
        if (may_hunt && hunt()) {
            last_hunt_round_ = now_round;
            WHY("hunt");
            return;
        }
if (PRM.hunt_cooldown > 0) {  // runtime per-map flag (was #if HUNT_COOLDOWN > 0)
        if (last_hunt_round_ != 0 && last_hunt_round_ + 1 == now_round) {
            hunt_block_until_ = std::max(hunt_block_until_, now_round + PRM.hunt_cooldown);
        }
}  // end HUNT_COOLDOWN > 0
    }

    // Using a consumable does not consume the move or attack allowance, so
    // place a lock and carry on farming in the same turn. Returning here cost
    // a full turn of farming and made locking a net loss.
    g_stage = "lock";
    try_place_lock();
    if (PRM.early_tribute_priority) {
        const std::uint32_t bank_thresh = tribute_threshold();
        if (me.gem_count() >= bank_thresh) {
            if (try_tribute(bank_thresh)) {
                WHY("tribute-priority");
                return;
            }
        }
    }

if (PRM.attack_first) {  // runtime per-map flag (was #if ATTACK_FIRST)
    // Attacking a camp costs 18-36k fuel; choose_group another ~14k. On a turn
    // where something is already in reach we are not going anywhere, so attack
    // first and skip target selection entirely. A cleared region being held for
    // capture has nothing to attack and falls through to the hold logic below.
    if (!safe_only_ && try_attack()) {
        WHY("attack");
        return;
    }
}  // end ATTACK_FIRST
#if SIEGE
    g_stage = "siege";
    if (!safe_only_ && siege_turn()) {
        WHY("siege");
        return;
    }
#endif
    g_stage = "choose_group";
#if STATIONS
    if (my_station_ >= 0) {
        target_ = station_target();
    } else
#endif
    {
#if SQUADS
    target_ = squad_ >= 0 ? squad_target() : choose_group();
#else
    target_ = choose_group();
#endif
    }
#if FINISH_CHECK
    target_confirmed_ = true;
#endif
if (PRM.claims2) {  // runtime per-map flag (was #if CLAIMS2)
    publish_claim2(target_, target_ >= 0 && static_cast<std::size_t>(target_) < group_dist_.size()
                                ? group_dist_[static_cast<std::size_t>(target_)]
                                : 0);
}  // end CLAIMS2
    g_stage = "after-choose";
#if TANK_GATE
    if (target_ != released_group_) {
        released_group_ = -1;
    }
    if (target_ != stage_group_) {
        stage_group_ = -1;
    }
#endif
    if (safe_only_ && target_ < 0) {
        // Hurt, and no harmless camp group worth walking to: go home after all.
        WHY("recall-no-safe-target");
        me.recall();
        return;
    }
#if USE_CAMP_CLAIMS == 1
    if (target_ >= 0 && target_ < 64) {
        claims_ |= 1ull << target_;
        claimed_ = target_;
    }
#elif USE_CAMP_CLAIMS == 3
    if (target_ >= 0 && target_ < 64) {
        claims_ |= 1ull << target_;
        claimed_ = target_;
    }
#elif USE_CAMP_CLAIMS == 2
    if (target_ >= 0 && target_ < 64 && target_reward_ready_) {
        claims_ |= 1ull << target_;
        claimed_ = target_;
    }
#endif

    // Holding a finished camp region is the capture: five rounds uncontested,
    // and it resets if we leave. Nothing else is worth more while it ticks.
    if (target_ >= 0) {
        const Group& g = groups_[static_cast<std::size_t>(target_)];
        if (g.spawn_tiles.is_set(me.position())) {
            bc::bitboard overlap = g.spawn_tiles;
            overlap &= seen();
            if (!overlap.is_empty()
                && std::holds_alternative<bc::map::camp_group_reward_available>(g.handle.state())) {
                WHY("hold-capture");
#if TRACE_CHAMPION >= 0 || TRACE_CHAMPION == -2
                trace_was_holding_ = true;
                trace_hold_group_ = target_;
#endif
if (PRM.cap_recall) {  // runtime per-map flag (was #if CAP_RECALL)
                {
                    const std::uint32_t r = bc::round_number();
                    if (cap_hold_group_ == target_ && cap_hold_last_ + 1 == r) {
                        ++cap_hold_rounds_;
                    } else {
                        cap_hold_group_ = target_;
                        cap_hold_rounds_ = 1;
                    }
                    cap_hold_last_ = r;
                    if (cap_recall_now(target_)) {
                        WHY("cap-recall");
                        me.recall();
                        return;
                    }
                }
}  // end CAP_RECALL
                try_attack();
                return;
            }
        }
    }

    g_stage = "attack";
    if (try_attack()) {
        WHY("attack");
        return;
    }
    g_stage = "abilities";
    if (use_abilities() == 2) {
        if (me.can_attack()) {
            vec2 hit{-1, -1};
            basic_attack(hit);
        }
        WHY("ability");
        return;  // that cast excludes walking; a walk-compatible one carries on
    }
    g_stage = "tribute";
    std::uint32_t min_bag = tribute_threshold();
if (PRM.cap_recall && PRM.cap_recall_bank) {  // runtime per-map flag (was #if CAP_RECALL && CAP_RECALL_BANK)
    if (force_bank_) {
        if (me.gem_count() == 0) {
            force_bank_ = false;
        } else {
            min_bag = 1;  // recalled home to bank this capture: do it
        }
    }
}  // end CAP_RECALL && CAP_RECALL_BANK
#if STATIONS
    if (my_station_ >= 0) {
        min_bag = PRM.station_bag;  // the altar is next door; bank whole columns
    }
#endif
if (PRM.endgame_line > 0) {  // runtime per-map flag (was #if ENDGAME_LINE > 0)
    // Near the end anything still carried is worth nothing: the game stops the
    // moment either team reaches 1000. We lost two rows games 990-1023 with
    // gems still in bags. Past the line, bank any bag at all.
    {
        const std::uint32_t ours = bc::global_submitted_gems(team::ally);
        const std::uint32_t theirs = bc::global_submitted_gems(team::enemy);
        if (std::max(ours, theirs) >= PRM.endgame_line) {
            min_bag = PRM.endgame_min_bag;
        }
    }
}  // end ENDGAME_LINE > 0
    if (try_tribute(min_bag)) {
        WHY("tribute");
        return;
    }

    // Enough gold to matter: bank the strength. Shards only sell at spawn.
    // Do not recall for gold if carrying gems that should be banked first!
    if (!at_spawn && !remote_shop_ && me.gem_count() < PRM.tribute_min && me.gold_count() >= PRM.gold_recall && !hurt_since_last_turn
        && !in_enemy_danger()) {
        WHY("recall-gold");
        me.recall();
        return;
    }

#if RECALL_TRAVEL
    // Recall is a teleport home: the ladder's top bots bank at a far altar and
    // then recall rather than walk back, because their camps sit next to their
    // spawn. When the walk to our target is longer than the recall channel plus
    // the walk out from spawn, take the teleport (and heal and shop for free).
    // Only while nothing is hitting us: damage cancels the channel.
    if (target_ >= 0 && !at_spawn && !hurt_since_last_turn && me.gem_count() == 0) {
        const Group& tg = groups_[static_cast<std::size_t>(target_)];
        here().clear();
        here().set(me.position(), true);
        field().compute(terrain(), here(), visited());
        const std::uint16_t walk = field().get(tg.anchor);
        const float recall_turns = static_cast<float>(bc::constants::recall_time);
        if (walk != bc::distance_field::unreachable
            && static_cast<float>(walk) > recall_turns + tg.from_spawn + PRM.recall_travel_margin
            && !in_enemy_danger() && !in_camp_danger()) {
            WHY("recall-travel");
            me.recall();
            return;
        }
    }
#endif
    g_stage = "approach";
    if (target_ >= 0) {
#if STUCK_LIMIT > 0
        // No step gets closer: the attack tiles are only reachable through
        // allies standing in a corridor (interlock: ~10% of early turns). Wait
        // a few turns, then go somewhere useful and leave this group to them.
        const bool stepped = approach_group(target_);
        if (stepped) {
            stuck_turns_ = 0;
            WHY("move");
        } else {
            if (stuck_target_ != target_) {
                stuck_target_ = target_;
                stuck_turns_ = 0;
            }
            if (++stuck_turns_ >= STUCK_LIMIT) {
                avoid_target_ = target_;
                avoid_until_ = bc::round_number() + PRM.stuck_avoid_rounds;
                stuck_turns_ = 0;
            }
            WHY("STEP-FAILED");
        }
#else
        {
            approach_avoid_ = true;
            const bool stepped = approach_group(target_);
            approach_avoid_ = false;
if (PRM.move_hit) {  // runtime per-map flag (was #if MOVE_HIT)
            // Melee champions can walk into reach and hit in the same turn;
            // the approach used to end the turn one swing short.
            vec2 hit{-1, -1};
            if (stepped && me.can_attack() && basic_attack(hit)) {
                cast_post_move_ability(hit);
                WHY("move-hit");
                return;
            }
}  // end MOVE_HIT
            WHY(stepped ? "move" : "STEP-FAILED");
        }
#endif
        return;
    }

    // No group is worth walking to. That must never mean standing still: on
    // elkring every group holds an elk (60 Strength), so a 700-health champion
    // between 280 and 360 health was below the lethality line for every group
    // yet above the 40% recall line -- and with nothing hitting her, she idled
    // for hundreds of turns. Bank what we carry, otherwise go home to heal and
    // shop so that groups become viable again.
    if (me.gem_count() > 0 && try_tribute(0)) {
        WHY("no-target-tribute");
        return;
    }
#if STATIONS
    // The whole station is respawning and the bag is banked: wait beside it
    // (never on a spawn tile -- a group only returns once all its tiles are
    // free) rather than walking home.
    if (my_station_ >= 0 && me.health() >= me.max_health() * 0.5f) {
        const Station& st = stations_[static_cast<std::size_t>(my_station_)];
        goals().clear();
        for (vec2 t : st.tiles.positions()) {
            goals().draw_chebyshev(t, 1.0f);
        }
        goals() &= ~st.tiles;
        goals() &= ~terrain();
        if (!goals().is_empty() && !goals().is_set(me.position())) {
            WHY(step_towards(goals()) ? "station-return" : "STEP-FAILED");
            return;
        }
        WHY("station-wait");
        return;
    }
#endif
    if (!at_spawn && (me.health() < me.max_health() || me.gold_count() >= 30)) {
        WHY("no-target-recall");
        me.recall();
        return;
    }
    WHY("NO-TARGET");
}

