# Source guide

This directory contains the C++ source and parameter tables for `commin`.

| File | Role in this revision |
|---|---|
| `main.cpp` | Dispatches draft vs. turn logic, logs exceptions, and ends the turn. |
| `bot.h` / `bot.cpp` | Main gameplay implementation. `bot.cpp` currently owns most combat, movement, target selection, banking, and survival behavior. |
| `draft.cpp` / `draft.h` | Champion draft selection. |
| `draft_model.h` | Learned draft value, counter-pick, and team-synergy tables. |
| `roster.h` | Compile-time feature switches, default values, and default roster orders. |
| `params.h` | Runtime parameter struct, map detection, defaults, and per-map settings. |
| `params_auto.h` | Generated map-specific override table. Included by `params.h`; applied at the end of `params_for()`, so its values override earlier per-map assignments. Regenerate through the original tuning workflow rather than editing it casually. |
| `fight_model.h` | Optional fight-model table. `SK_MODEL` defaults to `0`; the checked-in table labels itself a placeholder. Do not enable without generating and validating a real model. |
| `nav.h` | Legacy navigation helper. No active source file includes it; current active pathfinding is implemented in `bot.cpp`. |
| `config.h` | Legacy configuration implementation. No active source file includes it; do not use it as the source of truth for tuning. |
| `random.h` | Compatibility stub; no active include sites were found. |

## Safe tuning rule

- For compile-time feature enablement, inspect `roster.h` and all related `#if` blocks.
- For runtime per-map values, inspect `Params` and `params_for()` in `params.h`, then check `params_auto.h` because generated overrides run last.
- Change one variable or one strategy at a time, rebuild, and compare against the preserved reference artifact.
- Map IDs are inferred from geometry and camp-group count, not from a canonical map name. Verify classification before trusting a map-specific tune.

See [`../docs/BOT_TECHNICAL_REPORT.md`](../docs/BOT_TECHNICAL_REPORT.md) for a full function map and review findings.
