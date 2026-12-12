/*
OPENCE_WIRE_GAME.C

The OpenCE compatibility wire's side that reads the game (opence_wire.h):
whether this machine's hosts read feature bits, and whether an optional rule
is on for the round being played.
*/

#include "cseries.h"
#include "editor/editor_stubs.h"
#include "game/game.h"
#include "game/game_engine.h"
#include "networking/network_game_globals.h"
#include "networking/network_game_manager.h"
#include "networking/network_messages.h"

#include "opence_wire.h"

/* (the round bit in the rules table is the network game's) */
typedef char opence_wire_round_bit_assert[
	_network_game_cooperative_enemy_vehicle_entry_bit == 4 ? 1 : -1];

int opence_wire_host_reads_features(void)
{
	/* (none of our hosts offers an optional rule yet; one that does sets
	the flag only once it refuses the machines that cannot play it, as
	docs/opence-compat.md says, "Hosting a rule") */
	return 0;
}

int opence_wire_rule_in_play(int rule)
{
	short connection = game_connection();
	struct network_game *game;

	if (rule < 0 || rule >= NUMBER_OF_OPENCE_WIRE_RULES)
		return 0;
	if (connection != _game_connection_network_client && connection != _game_connection_network_server)
		return 0;
	if (!game_engine_running() || game_in_editor())
		return 0;
	game = network_game_get_game();
	return game && (game->cooperative_flags & opence_wire_rule_round_mask(rule)) != 0;
}

void opence_wire_note_round(void)
{
	static unsigned said = 0;
	struct network_game *game = network_game_get_game();
	unsigned needs = game ? opence_wire_round_needs(game->cooperative_flags) : 0;

	if (needs == said)
		return;
	said = needs;
	network_event("OpenCE's enemy vehicle entry is %s for this round (the host's cooperative_flags 0x%02X)",
		needs & opence_wire_rule_join_bit(_opence_wire_rule_enemy_vehicle_entry) ? "on" : "off",
		game ? (unsigned)game->cooperative_flags : 0u);
}
