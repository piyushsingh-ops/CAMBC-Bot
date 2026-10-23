// Dispatch draft and gameplay; a failed turn is logged and still yields.
#include <cambc.h>

#include <iostream>

#include "bot.h"

extern const char* g_stage;
#include "draft.h"
#include "roster.h"

int main() {
    Bot bot;
    while (true) {
        try {
            if (cambc::is_draft()) {
                play_draft();
            } else {
                bot.play_turn();
                bot.idle_work();
            }
        } catch (const std::exception& error) {
            std::cout << "bot error: " << error.what() << " [" << g_stage << "]" << std::endl;
        } catch (...) {
            std::cout << "bot error: unknown exception" << std::endl;
        }
#if FUEL_WATERMARK
        // Fuel left when the turn ends. Running out mid-turn suspends the bot
        // and forfeits that turn's actions, so the minimum is the number to
        // watch whenever per-turn work is added.
        if (!cambc::is_draft()) {
            std::cout << "FUELEND," << cambc::round_number() << ','
                      << cambc::to_string(cambc::self().champion_name()) << ','
                      << cambc::fuel_remaining() << '\n';
        }
#endif
        cambc::end_turn();
    }
}
