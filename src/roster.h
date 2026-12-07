#pragma once
// Draft indices: 0 ryth 1 vesper 2 vendetta 3 cassi_and_issac 4 stellar 5 prism
// 6 marcella 7 willow 8 ren 9 varg 10 tavi.
// Five picks: cassi_and_issac, varg (splash), ryth (tank: 1200 health, area stun,
// health build, charges first), stellar, prism. With skirmish micro this went
// 21-22/24 on the 5-pick maps against best-bot (Oct 14).
#ifndef ROSTER_ORDER
#define ROSTER_ORDER { 11, 6, 7, 1, 5 }
#endif

#ifndef ENABLE_ALTAR_LOCKS
#define ENABLE_ALTAR_LOCKS 0
#endif
// champion_type index of a dedicated altar camper, or -1 for none.
// 0 ryth 1 vesper_vale 2 vendetta 3 cassi 4 issac 5 stellar
// 6 prism 7 marcella 8 willow 9 ren 10 varg 11 tavi
// AMBUSH_BUSH 1: the ambusher waits in a bush within 2 of the altar (test opponent).
#ifndef AMBUSH_BUSH
#define AMBUSH_BUSH 0
#endif
#ifndef AMBUSH_CHAMPION
#define AMBUSH_CHAMPION -1
#endif

#ifndef LOCK_ENEMY_ONLY
#define LOCK_ENEMY_ONLY 0
#endif

#ifndef USE_DASH_RETREAT
#define USE_DASH_RETREAT 1
#endif

// -1 none, -2 every champion with strength growth < 4, else a champion_type index
#ifndef FOCUS_CHAMPION
#define FOCUS_CHAMPION -1
#endif

// 0 monster(+10% camp dmg) 1 jungle(-30% camp dmg) 2 durability 3 treasure
// 4 jungle health shards (tank build) 5 home (recall 5 -> 3 turns)
#ifndef FIRST_EMBLEM_FAMILY
#define FIRST_EMBLEM_FAMILY 3
#endif

// 0 off | 1 hard ban (31% on an older bot) | 2 claim only during capture | 3 soft discount (CROWD_PCT)
// (58% vs 61%, i.e. neutral -- the window is only 5 of ~25 rounds)
#ifndef USE_CAMP_CLAIMS
#define USE_CAMP_CLAIMS 0
#endif

// champion_type index to trace each turn (10 = varg), or -1 for none
#ifndef TRACE_CHAMPION
#define TRACE_CHAMPION -1
#endif

// 1 = print fuel remaining at the end of every turn (debugging only)
#ifndef FUEL_WATERMARK
#define FUEL_WATERMARK 0
#endif

// 1 = per-function fuel profile every 250 rounds (debugging only)
#ifndef FUEL_PROFILE
#define FUEL_PROFILE 0
#endif

// ---- tunables (current values are the hand-picked originals) ----
#ifndef RETREAT_HEALTH
#define RETREAT_HEALTH 0.324f      // flee / recall below this health fraction
#endif
#ifndef FIGHT_HEALTH
#define FIGHT_HEALTH 0.45f        // only trade with an adjacent enemy above this
#endif
#ifndef SHIELD_HEALTH
#define SHIELD_HEALTH 1.01f       // cast a self-shield below this (1.01 = always; 51/72 vs 47/72 on the panel)
#endif
#ifndef HEAL_ALLY_HEALTH
#define HEAL_ALLY_HEALTH 0.6f     // heal an ally below this
#endif
#ifndef TRIBUTE_MIN
#define TRIBUTE_MIN 12            // walk to an altar once carrying this many gems
#endif
#ifndef GOLD_RECALL
#define GOLD_RECALL 163           // recall to shop once holding this much gold
#endif
#ifndef RISK_ROUNDS
#define RISK_ROUNDS 11.205f          // rounds per health bar a fight costs (swept: 8 beat 25, 70 was clearly worse)
#endif
#ifndef LETHAL_TURNS
#define LETHAL_TURNS 6.174f         // refuse a camp group that kills us this fast
#endif
#ifndef HYSTERESIS
#define HYSTERESIS 0.950f           // keep the current target unless beaten by this margin
#endif

// 1 = remember respawn timers of groups seen respawning
#ifndef CAMP_MEMORY
#define CAMP_MEMORY 1
#endif

// 1 = when low and an enemy is in reach, hit it instead of fleeing. TESTED: loses 7/18
#ifndef LOW_HP_FIGHT
#define LOW_HP_FIGHT 0
#endif

// Below RETREAT_HEALTH but not being hit: keep farming 0-damage camps until
// health falls under this percent, then recall. 0 = always recall. TESTED: every threshold loses (4-6/18).
#ifndef SAFE_FARM_HEALTH_PCT
#define SAFE_FARM_HEALTH_PCT 0
#endif

// 0 none (draft order) | 1 frontline first | 2 damage first | 3 healer first | 4 healer last
#ifndef PRIORITY_SCHEME
#define PRIORITY_SCHEME 0
#endif

// basic-attack target among adjacent enemies: 0 first found | 1 lowest health | 2 biggest bag
#ifndef ENEMY_TARGETING
#define ENEMY_TARGETING 1
#endif

// champion_type that hunts visible enemies instead of farming: -1 none, -2 all, 11 tavi.
// TESTED: all hunting beats every other variant (10-12/18); tavi-only 12/18 vs no hunting.
#ifndef HUNTER_CHAMPION
#define HUNTER_CHAMPION -2
#endif

// hunt a visible enemy only above this health fraction
#ifndef HUNT_HEALTH
#define HUNT_HEALTH 0.5f
#endif

// 1 = attack anything in reach before running target selection
#ifndef ATTACK_FIRST
#define ATTACK_FIRST 1
#endif

// bitmask over champion_type of champions that never hunt (1<<3 cassi, 1<<4 issac)
#ifndef NOHUNT_MASK
#define NOHUNT_MASK 0  // TESTED: excluding cassi (7/18) or the pair (8/18) loses
#endif

// 1 = cast pure stuns (cassi) at enemies; strongly prefer channelling ones
#ifndef USE_PURE_STUN
#define USE_PURE_STUN 1
#endif

// 1 = bank immediately when our carried gems would win the game
#ifndef ENDGAME_RUSH
#define ENDGAME_RUSH 1
#endif
// do not go hunting while carrying more than this many gems
#ifndef HUNT_MAX_BAG
#define HUNT_MAX_BAG 45
#endif

// only hunt when not outnumbered within this many tiles (0 = ignore numbers)
#ifndef HUNT_NUMBERS
#define HUNT_NUMBERS 0
#endif

// rounds charged per tile from a group to the nearest altar (0 = ignore banking trip)
#ifndef ALTAR_TRIP_WEIGHT
#define ALTAR_TRIP_WEIGHT 0.0f
#endif
// score multiplier for groups on the enemy half (1 = neutral)
#ifndef ENEMY_SIDE_BONUS
#define ENEMY_SIDE_BONUS 1.0f
#endif

// score bonus (percent) toward the team's shared rally group; 100 = off.
// Uses shared memory offset 0 -- do not combine with USE_CAMP_CLAIMS.
#ifndef PACK_BONUS_PCT
#define PACK_BONUS_PCT 100  // TESTED: monotone loss 48->44->40->37 of 72 at 150/250/500
#endif

// 1 = splash champions approach the camp with the most neighbours
#ifndef VARG_CENTER
#define VARG_CENTER 0
#endif

// support pairing: SUPPORT_CHAMPION (8 = willow) stays within SUPPORT_RANGE of
// SUPPORT_BUDDY (10 = varg). -1 = off. Uses shared memory bytes 4-6.
#ifndef SUPPORT_CHAMPION
#define SUPPORT_CHAMPION -1
#endif
#ifndef SUPPORT_BUDDY
#define SUPPORT_BUDDY 10
#endif
#ifndef SUPPORT_RANGE
#define SUPPORT_RANGE 3
#endif

// 1 = print team banked gems every 10 rounds (speed benchmarking)
#ifndef SPEED_LOG
#define SPEED_LOG 0
#endif

// family of the second emblem (different families' passives stack); -1 = Power instead
#ifndef SECOND_EMBLEM_FAMILY
#define SECOND_EMBLEM_FAMILY -1
#endif

// ranged champions: risk multiplier x10 for a dangerous group no ally is engaged at
// (camps hit the nearest champion). 10 = off.
#ifndef RANGED_SOLO_RISK_X10
#define RANGED_SOLO_RISK_X10 10
#endif

// 1 = ranged champions strike a damaging camp only while another champion is
// strictly closer to every member that can reach them (camps hit the nearest
// champion), or when they can finish it alone above the retreat line. Otherwise
// they wait just out of reach, still casting range-4 abilities, for at most
// TANK_WAIT turns. 0 = off.
#ifndef TANK_GATE
#define TANK_GATE 0
#endif
#ifndef TANK_WAIT
#define TANK_WAIT 8
#endif
// Monolith reach for the gate: the handbook says 5, base_stats() says 3.
#ifndef MONOLITH_RANGE
#define MONOLITH_RANGE 5
#endif
// 0 = cast a shield whenever ready (it lasts 5 turns, cooldown 8);
// 1 = only when hits are coming: hurt since last turn, just struck a camp that
// hits back, or an enemy champion within 4.
#ifndef SHIELD_MODE
#define SHIELD_MODE 0
#endif

// 1 = when on spawn and hurt, stand still for the turn so the spawn heal lands
// (it only applies to a champion still on spawn at its turn end).
#ifndef SPAWN_HEAL_WAIT
#define SPAWN_HEAL_WAIT 1
#endif
#ifndef SPAWN_HEAL_BELOW
#define SPAWN_HEAL_BELOW 0.9f
#endif

// 1 = target respawning groups too, costed at max(walk, rounds until respawn),
// and wait next to (never on) their spawn tiles. 0 = ignore until back.
#ifndef RESPAWN_PLAN
#define RESPAWN_PLAN 0
#endif
// With RESPAWN_PLAN: skip a respawning group that is back more than this many
// rounds after we would arrive (-1 = no limit, the old behaviour).
// Maps (bit = map id: 0 collision 1 corners 2 elkring 3 expanse 4 interlock
// 5 lanes 6 monolith 7 packs 8 rows, 9 unknown) where RESPAWN_PLAN applies.
#ifndef RESPAWN_MAPS
#define RESPAWN_MAPS 1023
#endif
#ifndef RESPAWN_SLACK
#define RESPAWN_SLACK -1
#endif

// 1 = bank at the altar cheapest on the way to the current target;
// 2 = also skip banking a bag under TRIBUTE_BIG while the detour exceeds ROUTE_DETOUR.
#ifndef ROUTE_BANK
#define ROUTE_BANK 0
#endif
#ifndef ROUTE_DETOUR
#define ROUTE_DETOUR 6
#endif
#ifndef TRIBUTE_BIG
#define TRIBUTE_BIG 60
#endif

// 1 = never hunt or hit enemies standing on their own spawn (healed to full at
// their turn end) unless the hit kills.
#ifndef HUNT_SKIP_SPAWN
#define HUNT_SKIP_SPAWN 1
#endif

// >0: hunters only chase enemies carrying at least this many gems, channelling
// (tribute/recall), or under 35% health. 0 = chase anyone visible.
#ifndef HUNT_PREY_BAG
#define HUNT_PREY_BAG 0
#endif

// Shop plan. 0 = FIRST/SECOND_EMBLEM_FAMILY then Power Strength (legacy).
// 1 = ladder-style: Monster -> Jungle(health) -> Durability(health) -> Power,
//     Strength for carries, Focus (with Power Focus before the defensive
//     emblems) for Cassi and Stellar. 2 = same but Strength for everyone.
// 3 = like 1 with Tavi and Willow also on Focus.
#ifndef BUILD_PLAN
#define BUILD_PLAN 5
#endif

// BUILD_PLAN 4: champion_type bitmask of who builds Focus (cassi 3, issac 4,
// stellar 5, willow 8, varg 10, tavi 11). 40 = Cassi+Stellar (plan 1),
// 2344 = +Tavi+Willow (plan 3).
#ifndef FOCUS_MASK
#define FOCUS_MASK 4328
#endif

// 1 = recall instead of walking when walk-to-target > recall time + walk from
// spawn + RECALL_TRAVEL_MARGIN (empty bag, nothing hitting us).
// CAP_RECALL 1: start a recall while holding a cleared group, timed so the
// teleport lands on the payout round (capture_time + 2 - recall turns hold
// turns in). The ladder's rows winners bank every capture this way: recall
// overlapped with the capture hold, spawn, the altar next door, walk out.
#ifndef CAP_RECALL
#define CAP_RECALL 1
#endif
#ifndef CAP_RECALL_EXTRA
#define CAP_RECALL_EXTRA 0        // extra hold turns before recalling (safety)
#endif
#ifndef CAP_RECALL_MIN
#define CAP_RECALL_MIN 60         // bag after the payout that is worth banking this way
#endif
#ifndef CAP_RECALL_SAVE
#define CAP_RECALL_SAVE 0         // >0: also bank a CAP_RECALL_MIN2 bag when the recall saves this many tiles
#endif
#ifndef CAP_RECALL_MIN2
#define CAP_RECALL_MIN2 30
#endif
#ifndef CAP_RECALL_SLACK
#define CAP_RECALL_SLACK 0        // spawn->altar may exceed here->altar by this much
#endif
#ifndef CAP_RECALL_CLEAR
#define CAP_RECALL_CLEAR 7        // no enemy champion within this range
#endif
#ifndef CAP_RECALL_HEAL
#define CAP_RECALL_HEAL 0.5f      // also recall (to heal) below this health fraction
#endif
#ifndef CAP_RECALL_BANK
#define CAP_RECALL_BANK 1         // after such a recall, bank whatever we carry
#endif

// LOCK_MEMORY 1: remember enemy altar locks seen earlier (vision only shows
// them in sight), so a recalled champion does not walk back to a locked altar
// (elkring ladder game: 300 rounds, 54 gems banked). Forgotten after this many
// rounds unless seen again.
#ifndef LOCK_MEMORY
#define LOCK_MEMORY 1
#endif
#ifndef LOCK_MEMORY_ROUNDS
#define LOCK_MEMORY_ROUNDS 400
#endif
// BAG_CAP: bank once carrying this much even if camps are in reach. A tribute
// takes ceil(bag/10) turns and a stun cancels it; a Cassi in the bushes next
// to our rows altar stunned every 13-17 turns and a 165-gem (17-turn) channel
// was cancelled four times in a row. 0 = off.
#ifndef BAG_CAP
#define BAG_CAP 35
#endif
// BUSH_SWEEP 1: stunned next to an altar by nobody we can see means someone
// sits in a bush beside it: step into the nearest bush tile there so the fight
// logic can see (and punish) the camper.
#ifndef BUSH_SWEEP
#define BUSH_SWEEP 1
#endif
#ifndef BUSH_SWEEP_TURNS
#define BUSH_SWEEP_TURNS 6
#endif

// SK_CHASE_LIMIT: give up closing on an enemy after this many charge turns
// without landing a hit, and do not chase again for SK_CHASE_BLOCK rounds. A
// kiting Cassi held our Varg in a 178-turn charge (49 turns stunned, 0 hits)
// while the rest of her team out-farmed us. 0 = off.
#ifndef SK_CHASE_LIMIT
#define SK_CHASE_LIMIT 4
#endif
#ifndef SK_CHASE_BLOCK
#define SK_CHASE_BLOCK 12
#endif

// HURT_BANK: below the retreat line with at least this many gems and an altar
// within HURT_BANK_DIST, bank before recalling. 0 = off.
#ifndef HURT_BANK
#define HURT_BANK 0
#endif
#ifndef HURT_BANK_DIST
#define HURT_BANK_DIST 8
#endif

// SK_ENEMY_MEMORY: enemies seen within this many rounds (now out of sight, e.g.
// in a bush) still count in local_power_ratio at their last tile. 0 = off.
#ifndef SK_ENEMY_MEMORY
#define SK_ENEMY_MEMORY 0
#endif

// HUNT_CHASE_LIMIT: a hunt that only walks for this many turns stops, and no
// hunt starts again for HUNT_CHASE_BLOCK rounds. 0 = off.
#ifndef HUNT_CHASE_LIMIT
#define HUNT_CHASE_LIMIT 0
#endif
#ifndef HUNT_CHASE_BLOCK
#define HUNT_CHASE_BLOCK 12
#endif

// SK_TARGET_THREAT 1: skirmish focus fire picks the enemy in reach with the most
// threat per remaining health (channelling ones still first) instead of the lowest health.
#ifndef SK_TARGET_THREAT
#define SK_TARGET_THREAT 1
#endif

#ifndef RECALL_TRAVEL
#define RECALL_TRAVEL 1
#endif
#ifndef RECALL_TRAVEL_MARGIN
#define RECALL_TRAVEL_MARGIN 3.0f
#endif

// Draft order on three-pick maps (team_size 3): cassi_and_issac, varg, stellar.
// Prism in stellar's place lost ground there (10/18 vs 14/18). Undefine to use ROSTER_ORDER.
#ifndef ROSTER_ORDER_3
#define ROSTER_ORDER_3 { 11, 1, 7, 6, 5 }
#endif

#ifndef ROSTER_ORDER_4
#define ROSTER_ORDER_4 { 11, 6, 7, 1, 5 }
#endif

// BUILD_PLAN 5: shard item ids per stage (emblem = id + 1), then a filler shard.
// 0 monster str, 2 monster foc, 4 monster hp, 6 power str, 8 power foc,
// 10 power hp, 12/14/16 durability str/foc/hp, 18/20/22 treasure, 24/26/28
// jungle, 30/32/34 home, 36/38/40 bruiser. Plan 4 equals carry {0,28,16} f6,
// caster {2,8,16,28} f8.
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

// >0: retreat/recall below this % health while an enemy champion is within 4
// (RETREAT_HEALTH still applies otherwise). 0 = off.
#ifndef ENEMY_RETREAT_HEALTH_PCT
#define ENEMY_RETREAT_HEALTH_PCT 0
#endif

// Monolith siege by Focus casters from the ring just outside its reach.
// SIEGE_MASK: champion_type bits allowed to siege (default Cassi+Stellar+Prism).
#ifndef SIEGE
#define SIEGE 0
#endif
#ifndef SIEGE_MASK
#define SIEGE_MASK 104
#endif
#ifndef SIEGE_MIN_FOCUS
#define SIEGE_MIN_FOCUS 140.0f
#endif

// Siege only while the team has died at most this many times (shared memory
// byte 7 counts deaths). -1 = no gate.
#ifndef SIEGE_MAX_DEATHS
#define SIEGE_MAX_DEATHS -1
#endif

// 1 = when an enemy champion is the threat, retreat toward the nearest ally
// within RETREAT_ALLY_RANGE instead of straight away from danger.
#ifndef RETREAT_TO_ALLY
#define RETREAT_TO_ALLY 1
#endif
#ifndef RETREAT_ALLY_RANGE
#define RETREAT_ALLY_RANGE 10
#endif

// BUILD_PLAN 5: champion_type bits that build as tanks (default none; Issac = 16).
#ifndef TANK_MASK
#define TANK_MASK 1
#endif
#ifndef TANK_PLAN
#define TANK_PLAN { 28, 16, 4 }
#endif
#ifndef TANK_FILLER
#define TANK_FILLER 10
#endif

// Target scoring values gold at gold / GOLD_DIV gems.
#ifndef GOLD_DIV
#define GOLD_DIV 5
#endif

// Once either team has banked ENDGAME_LINE, walk to bank any bag of at least
// ENDGAME_MIN_BAG gems. 0 = off.
#ifndef ENDGAME_LINE
#define ENDGAME_LINE 752
#endif
#ifndef ENDGAME_MIN_BAG
#define ENDGAME_MIN_BAG 1
#endif

// 1 = carry an altar lock and place it only on an altar where an enemy is
// channelling a tribute of at least LOCK_DENY_MIN_BAG gems and no ally is.
#ifndef LOCK_DENY
#define LOCK_DENY 2
#endif
#ifndef LOCK_DENY_MIN_BAG
#define LOCK_DENY_MIN_BAG 20
#endif

// 1 = with a bankable bag, attack an enemy altar lock that is in attack range.
#ifndef CLEAR_LOCKS
#define CLEAR_LOCKS 1
#endif
// 1 = print one LOCKFIX line per lock placement, remembered allied lock, or lock cleared,
// and one SCARCE line whenever a champion's gem-scarce verdict changes (E2).
#ifndef LOCK_DIAG
#define LOCK_DIAG 1
#endif
// 1 = verify cached anchor distances against the per-call flood and print a
// FIELDCHECK summary every 250 rounds (diagnostics only: costs the flood again).
#ifndef FIELD_CACHE_CHECK
#define FIELD_CACHE_CHECK 0
#endif

// 1 = stun abilities that also deal damage get a bonus on enemies mid-tribute or
// mid-recall (a stun cancels the channel; damage does not).
#ifndef CC_CHANNEL_BONUS
#define CC_CHANNEL_BONUS 1
#endif

// Evaluation only: >0 perturbs target scores by ~0.1% to sample game noise.
#ifndef NOISE_SEED
#define NOISE_SEED 0
#endif

// Siege: skip the siege on any turn an enemy champion is within this range (0 = off).
#ifndef SIEGE_ABORT_RANGE
#define SIEGE_ABORT_RANGE 0
#endif

// >0: after this many consecutive failed approach steps toward the same group,
// skip that group for STUCK_AVOID_ROUNDS rounds.
#ifndef STUCK_LIMIT
#define STUCK_LIMIT 0
#endif
#ifndef STUCK_AVOID_ROUNDS
#define STUCK_AVOID_ROUNDS 15
#endif

// 1 = share respawn timers through shared memory bytes 0-5 (vision is per
// champion). Do not combine with USE_CAMP_CLAIMS, PACK or SUPPORT (same bytes).
#ifndef SHARE_RESPAWNS
#define SHARE_RESPAWNS 0
#endif

// 1 = post enemy tributes seen (shared memory bytes 0-2) and send a lock carrier
// within DENY_RUSH_RANGE to lock that altar before the channel completes.
// Uses the same bytes as SHARE_RESPAWNS/claims -- do not combine.
#ifndef DENY_RUSH
#define DENY_RUSH 0
#endif
#ifndef DENY_RUSH_RANGE
#define DENY_RUSH_RANGE 8
#endif
#ifndef DENY_RUSH_MIN_BAG
#define DENY_RUSH_MIN_BAG 20
#endif

// 1 = when hurt with an enemy close, hide in a bush within BUSH_RANGE and recall
// from inside it (enemies outside a bush cannot see into it).
#ifndef BUSH_HIDE
#define BUSH_HIDE 0
#endif
#ifndef BUSH_RANGE
#define BUSH_RANGE 3
#endif

// 1 = use a ready dash ability to travel (2 extra tiles) when more than 3 steps
// from the goal.
#ifndef DASH_TRAVEL
#define DASH_TRAVEL 1
#endif

// >0: hunt only when local power (sum dps x sum hp of visible allies within 7)
// is at least HUNT_ADV_X10/10 times the enemies'. 0 = off.
#ifndef HUNT_ADV_X10
#define HUNT_ADV_X10 17
#endif

// Claims v2: per-body target claims with arrival-time buckets in shared memory
// bytes 0-5; a group claimed by a teammate who arrives sooner is scored at
// CLAIM2_PCT percent. Do not combine with other users of bytes 0-5.
#ifndef CLAIMS2
#define CLAIMS2 1
#endif
#ifndef CLAIM2_PCT
#define CLAIM2_PCT 22
#endif

// Claims v2 apply only to groups with total health at most this.
#ifndef CLAIM2_MAX_HP
#define CLAIM2_MAX_HP 3000
#endif

// >0: basic attacks prefer an enemy champion over a camp only when the local
// power ratio is at least FIGHT_ADV_X10/10.
#ifndef FIGHT_ADV_X10
#define FIGHT_ADV_X10 0
#endif

// Territories: own-sector groups scored at ZONE_OWN_PCT %, teammates' at
// ZONE_OTHER_PCT %. Groups above ZONE_MAX_HP stay shared.
#ifndef ZONE_MODE
#define ZONE_MODE 0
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

// 1 = price expected camp damage at (recall time + walk from spawn) rounds per
// full health bar instead of RISK_ROUNDS.
#ifndef TRUE_DAMAGE_COST
#define TRUE_DAMAGE_COST 0
#endif
// champion_type bits that only farm camps with 0 Strength (gem/gold clusters).
#ifndef SWEEP_MASK
#define SWEEP_MASK 0
#endif

// Weight of walking distance in target scoring (1 = rounds as walked).
#ifndef DIST_WEIGHT
#define DIST_WEIGHT 1.355f
#endif

// Squads: champions of one squad share one target through shared memory byte
// 6 + squad (group + 1), kill it together, and when its monsters are dead the
// first member on its tiles holds the capture while the rest move on. Scores
// use the summed Strength of squad-mates in sight. Claims v2 penalties apply
// between squads and to captures, never to squad-mates killing together.
#ifndef SQUADS
#define SQUADS 0
#endif
// Squad id by champion_type (ryth vesper vendetta cassi issac stellar prism
// marcella willow ren varg tavi); -1 = solo. Ids 0 and 1 only (bytes 6, 7).
#ifndef SQUAD_MAP
#define SQUAD_MAP { 1, 1, 0, 0, 0, 0, 1, 0, 1, 0, 1, 1, 0 }
#endif
// Squad-mates within this many tiles count toward the squad's Strength.
#ifndef SQUAD_RADIUS
#define SQUAD_RADIUS 6
#endif

// 1 = score visible camp groups by their live health, not their base health:
// camps never regenerate, so a half-killed wolf is half the work.
#ifndef LIVE_HP
#define LIVE_HP 1
#endif

// Stations: harmless gem groups on our side within STATION_LINK tiles of each
// other form a station; the k-th station (by gem value) goes to the k-th type
// in STATION_TYPES present in our team. Its owner farms only it, banks once
// carrying STATION_BAG gems or when the whole station is respawning, and
// otherwise waits beside it.
#ifndef STATIONS
#define STATIONS 0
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
// champion_types eligible to own a station, best first (stellar prism cassi willow vesper).
#ifndef STATION_TYPES
#define STATION_TYPES { 5, 6, 3, 8, 1 }
#endif

// Skirmish micro (SKIRMISH): with enemy champions within SK_RADIUS, fight or
// leave by the local power ratio instead of by health thresholds. Engage at
// SK_ENGAGE_RATIO (focus the weakest enemy in reach, keep spacing so the enemy
// cannot strike first), charge at SK_CHARGE_RATIO, otherwise get out of every
// enemy's next-turn reach, stunning a lone chaser first.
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
// Turns to wait at spacing distance before going in anyway (or back to farming).
#ifndef SK_HOLD_TURNS
#define SK_HOLD_TURNS 3
#endif
// 1 = crowd-control abilities are not spent on camps while an enemy champion is
// within 8 tiles: the stun is worth more in the fight that is coming.
#ifndef CC_HOLD
#define CC_HOLD 1
#endif
// Extra value of a damaging stun on a champion, per point of the target's
// Strength (the hit it will not get to make), times 10.
#ifndef STUN_VALUE_X10
#define STUN_VALUE_X10 20
#endif

// 1 = area abilities aimed at a champion are valued for every enemy within 1
// of the target, and area stuns (Ryth) count as stuns.
#ifndef AOE_CLUMP
#define AOE_CLUMP 1
#endif
// 1 = champions in TANK_MASK charge in any fight the skirmish logic takes, so
// they are the ones in reach first.
#ifndef TANK_CHARGE
#define TANK_CHARGE 1
#endif

// Value added to a stun whose target is within reach of an ally under 50% health.
#ifndef PEEL_BONUS
#define PEEL_BONUS 300
#endif

// 1 = a losing skirmish runs for home along tiles fewer enemies can reach next
// turn (cost = steps home + SK_FLEE_PENALTY per enemy in reach), dashing first.
#ifndef SK_FLEE_HOME
#define SK_FLEE_HOME 1
#endif
#ifndef SK_FLEE_PENALTY
#define SK_FLEE_PENALTY 4.0f
#endif

// Flee line (percent of max health) for Cassi, Issac and champions with at most
// 800 max health; 0 = everyone uses SK_FLEE_HEALTH.
#ifndef SK_FRAGILE_HEALTH_PCT
#define SK_FRAGILE_HEALTH_PCT 55
#endif
// After a fight we should not take, keep farming targets and paths out of the
// enemies' reach (+1) for this many rounds. 0 = off.
#ifndef SK_AVOID_ROUNDS
#define SK_AVOID_ROUNDS 8
#endif

// A hurt champion only recalls with no enemy champion within this radius;
// otherwise it keeps heading home. 0 = the old 4-tile check only.
#ifndef SK_RECALL_CLEAR
#define SK_RECALL_CLEAR 8
#endif

// 1 = a dangerous camp group we cannot finish alone above the retreat line (live
// health, our Strength + Focus/4, no ally within 2 of it) scores at
// FINISH_PENALTY_PCT %, and attack-first will not start or continue on it unless
// target choice picked it this turn. A hard skip starved elkring and rows.
#ifndef FINISH_CHECK
#define FINISH_CHECK 0
#endif
#ifndef FINISH_PENALTY_PCT
#define FINISH_PENALTY_PCT 35
#endif

// 1 = melee champions hit right after walking into reach (skirmish charges,
// hunting and the farming approach); the turn used to end one swing short.
#ifndef MOVE_HIT
#define MOVE_HIT 1
#endif
// 1 = after two full A-B-A-B cycles between two tiles, moves toward enemies
// (skirmish approach, hunting) are locked out for ANTI_BOUNCE_ROUNDS and the
// skirmish danger zone widens by 2.
#ifndef ANTI_BOUNCE
#define ANTI_BOUNCE 1
#endif
#ifndef ANTI_BOUNCE_ROUNDS
#define ANTI_BOUNCE_ROUNDS 6
#endif
// 1 = spacing moves count toward SK_HOLD_TURNS like holds, so a spacing dance
// ends in a charge (or farming) after SK_HOLD_TURNS turns.
#ifndef SK_SPACE_COUNTS
#define SK_SPACE_COUNTS 1
#endif

// Turns to wait when the last steps to an altar are blocked (an ally mid-channel
// on the approach tile) before giving up and farming. 0 = never wait.
#ifndef TRIBUTE_WAIT
#define TRIBUTE_WAIT 6
#endif

// 1 = (with ANTI_BOUNCE) the walk to an altar keeps out of a fresh danger zone,
// and holds during a bounce lock instead of stepping back into reach.
#ifndef BANK_AVOID
#define BANK_AVOID 1
#endif

// Per-map draft orders (draft.cpp identifies the map during the draft). Chosen by
// a per-map roster search against prism-micro and confirmed on fresh seeds, Oct 14:
// rows 11/12 vs 5/12, monolith 11/12 vs 6/12, interlock 12/12 vs 8/12.
#ifndef ROSTER_COLLISION
#define ROSTER_COLLISION { 11, 1, 7, 6, 5 }
#endif
#ifndef ROSTER_ROWS
#define ROSTER_ROWS { 11, 6, 7, 1, 5 }
#endif
#ifndef ROSTER_MONOLITH
#define ROSTER_MONOLITH { 11, 6, 7, 1, 5 }
#endif
#ifndef ROSTER_INTERLOCK
#define ROSTER_INTERLOCK { 11, 6, 7, 1, 5 }
#endif
#ifndef ROSTER_EXPANSE
#define ROSTER_EXPANSE { 11, 6, 1, 2, 5 }
#endif

// ---- Round 12 fixes (ladder replays: deaths with bags, small bags, builds, tank, wards) ----
// BAG_GUARD: with >= BAG_GUARD_MIN gems, fight only at local power ratio >=
// BAG_GUARD_RATIO, flee below BAG_GUARD_FLEE health, and bank as soon as an
// enemy is within BAG_THREAT_RADIUS (the killer takes the whole bag).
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
#define BAG_GUARD_BANK 1
#endif
#ifndef BAG_GUARD_FLEE
#define BAG_GUARD_FLEE 0.0f
#endif
// BAG_DYN: walk to an altar at TRIBUTE_MIN while enemies were near in the last
// BAG_QUIET_ROUNDS rounds, otherwise only at BAG_SAFE_MIN (unless an altar is
// within BAG_ALTAR_NEAR steps).
#ifndef BAG_DYN
#define BAG_DYN 1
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
// 1 = a threat seen by any of us counts for everyone (shared memory byte 6).
#ifndef BAG_TEAM_THREAT
#define BAG_TEAM_THREAT 0
#endif
// TANK_ROLE: champion types in TANK_ROLE_MASK (Varg = 1024) follow the carries'
// claims (score x TANK_FOLLOW_PCT/100), publish no claim, and leave cleared
// groups to any ally within TANK_LEAVE_RADIUS instead of holding the capture.
#ifndef TANK_ROLE
#define TANK_ROLE 0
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
// WARDS: 1 = keep the ward at the altar we bank at, 2 = at the group we farm.
#ifndef WARDS
#define WARDS 2
#endif
#ifndef WARD_EVERY
#define WARD_EVERY 10
#endif
// ROSTER_RANDOM > 0: draft a pseudo-random roster per (seed, map) -- data
// generation for the draft model only.
#ifndef ROSTER_RANDOM
#define ROSTER_RANDOM 0
#endif
// DRAFT_MODEL: pick by the learned tables in draft_model.h (value per map +
// DRAFT_COUNTER_W x counters vs revealed enemy picks + synergy). DRAFT_BAN_MASK:
// champion_draft bits never picked.
#ifndef DRAFT_MODEL
#define DRAFT_MODEL 0
#endif
// DRAFT_MODEL_ALT 1/2: draft from draft_model_alt1.h / _alt2.h instead (A/B tests).
#ifndef DRAFT_MODEL_ALT
#define DRAFT_MODEL_ALT 0
#endif
#ifndef DRAFT_COUNTER_W
#define DRAFT_COUNTER_W 2.0f
#endif
#ifndef DRAFT_BAN_MASK
#define DRAFT_BAN_MASK 0
#endif
// SKLOG: print every skirmish decision (SKD) and a per-turn timeline (SKT) for the
// fight model. SK_EXPLORE_PCT: flip that % of engage decisions (data collection).
// SK_MODEL: decide engage with the learned rule in fight_model.h.
#ifndef SKLOG
#define SKLOG 0
#endif
#ifndef SK_EXPLORE_PCT
#define SK_EXPLORE_PCT 0
#endif
#ifndef SK_MODEL
#define SK_MODEL 0
#endif
#ifndef SK_MODEL_MARGIN
#define SK_MODEL_MARGIN 0.0f
#endif
// ---- Round 14: anti-oscillation (ladder: 150 back-and-forth turns in one game) ----
// TARGET_LOCK: keep a newly chosen farm target this many turns unless it stops
// being valid. HUNT_COOLDOWN: turns without hunting after a chase stops.
// HUNT_BAG_BANK: no hunting with a bag at the tribute threshold. APPROACH_AVOID:
// farming paths avoid the fresh danger zone. BOUNCE_BACKSTEP: during a detected
// back-and-forth, never step back onto last turn's tile.
#ifndef TARGET_LOCK
#define TARGET_LOCK 5
#endif
#ifndef HUNT_COOLDOWN
#define HUNT_COOLDOWN 6
#endif
#ifndef HUNT_BAG_BANK
#define HUNT_BAG_BANK 1
#endif
#ifndef APPROACH_AVOID
#define APPROACH_AVOID 1
#endif
#ifndef BOUNCE_BACKSTEP
#define BOUNCE_BACKSTEP 1
#endif
// BANK_HOLD: turns to wait outside the enemies' reach when every altar path runs
// through it. SK_REENGAGE: turns after fleeing during which only a clear win
// (ratio >= SK_CHARGE_RATIO) or a kill brings us back in.
#ifndef BANK_HOLD
#define BANK_HOLD 6
#endif
#ifndef SK_REENGAGE
#define SK_REENGAGE 0
#endif
// TARGET_LOCK_SOFT 1: during the lock, keep the target unless another scores
// above current / TARGET_LOCK_HYST (instead of the hard lock).
#ifndef TARGET_LOCK_SOFT
#define TARGET_LOCK_SOFT 1
#endif
#ifndef TARGET_LOCK_HYST
#define TARGET_LOCK_HYST 0.7f
#endif
// APPROACH_STRICT: right after a lost fight, farm only groups entirely outside the
// enemies' reach and only walk to attack tiles outside it.
#ifndef APPROACH_STRICT
#define APPROACH_STRICT 1
#endif
// ENDGAME_SAFE: skip the endgame rush while an enemy is within 4 and the channel
// would take more than 3 turns (stuns cancel it).
#ifndef ENDGAME_SAFE
#define ENDGAME_SAFE 1
#endif
