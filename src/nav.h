#pragma once

// LEGACY / UNUSED in the supplied build: no active source file includes nav.h.
// The current Bot navigation implementation lives in bot.cpp. Do not tune this
// helper expecting it to change gameplay unless it is deliberately wired back in.
// Movement helpers: one-step pathing toward goal tiles or away from danger tiles.
#include <cambc.h>

#include <algorithm>
#include <cstdint>

namespace nav {

namespace bc = cambc;
using bc::vec2;

inline int dist(vec2 a, vec2 b) { return static_cast<int>(a.chebyshev_distance(b)); }

// All tiles within a Chebyshev radius of `center`.
inline bc::bitboard ring(vec2 center, int radius) {
    bc::bitboard b;
    b.clear();
    b.draw_chebyshev(center, static_cast<float>(radius));
    return b;
}

class Navigator {
public:
    // Static terrain (walls, holes, altars, enemy spawn). Call once.
    void init() {
        terrain_ = bc::map::walls();
        terrain_ |= bc::map::holes();
        terrain_ |= bc::map::altars();
        terrain_ |= bc::map::spawn_region(bc::team::enemy);
    }

    const bc::bitboard& terrain() const { return terrain_; }

    // Walking distances (terrain only) from `from` to every tile, read with walk_distance().
    void measure_from(vec2 from) {
        bc::bitboard here;
        here.clear();
        here.set(from, true);
        field_.compute(terrain_, here, visited_);
    }
    std::uint16_t walk_distance(vec2 tile) { return field_.get(tile); }
    static bool reachable(std::uint16_t d) { return d != bc::distance_field::unreachable; }

    // One walking step along the shortest path to any goal tile. False if no step was taken.
    bool step_toward(bc::bitboard goals) {
        auto& me = bc::self();
        if (!me.can_move() || goals.is_empty()) return false;
        const vec2 from = me.position();
        if (goals.is_set(from)) return false;

        bc::bitboard blocked = occupied(from);
        bc::bitboard walls = blocked;
        walls &= ~goals;  // goal tiles must not count as walls or the search cannot reach them
        bc::bitboard here;
        here.clear();
        here.set(from, true);
        field_.compute_to(walls, goals, here, visited_);

        bc::bitboard reach = blocked.reachable_tiles(from, me.base_stats().base_move_speed);
        return move_best(from, reach, /*closer=*/true);
    }

    // One walking step that increases the distance to the danger tiles. False if no step was taken.
    bool step_away(bc::bitboard danger) {
        auto& me = bc::self();
        if (!me.can_move() || danger.is_empty()) return false;
        const vec2 from = me.position();

        bc::bitboard blocked = occupied(from);
        bc::bitboard walls = blocked;
        walls &= ~danger;
        field_.compute(walls, danger, visited_, 8);

        bc::bitboard reach = blocked.reachable_tiles(from, me.base_stats().base_move_speed);
        return move_best(from, reach, /*closer=*/false);
    }

private:
    // Everything we cannot walk onto right now.
    bc::bitboard occupied(vec2 from) {
        bc::bitboard b = terrain_;
        b |= bc::vision::champion_tiles();
        b |= bc::vision::teleport_tiles();
        b |= bc::vision::camp_tiles();  // a step onto a living camp throws "occupied destination"
        b.set(from, false);
        return b;
    }

    // Move to the reachable tile with the best field value; fall back to the next best if the
    // first one turns out to be taken (vision can lag allies that moved earlier this round).
    bool move_best(vec2 from, bc::bitboard& reach, bool closer) {
        auto& me = bc::self();
        const std::uint16_t here_d = field_.get(from);
        vec2 first = from, second = from;
        std::uint16_t first_d = here_d, second_d = here_d;
        for (vec2 t : reach.positions()) {
            const std::uint16_t d = field_.get(t);
            const bool better_first = closer ? d < first_d : d > first_d;
            const bool better_second = closer ? d < second_d : d > second_d;
            if (better_first) {
                second = first;
                second_d = first_d;
                first = t;
                first_d = d;
            } else if (better_second) {
                second = t;
                second_d = d;
            }
        }
        if (first == from) return false;
        try {
            return me.move_absolute(first);
        } catch (const bc::error&) {
            if (second == from) return false;
            try {
                return me.move_absolute(second);
            } catch (const bc::error&) {
                return false;
            }
        }
    }

    bc::bitboard terrain_;
    bc::bitboard visited_;
    bc::distance_field field_;
};

}  // namespace nav
