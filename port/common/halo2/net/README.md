# Halo 2's network layer

Halo 2's own System Link code: the bit streams, the messages, the
transport endpoints, the message gateway, the connections with their
acknowledgement and message streams, and the session (host, join, leave,
the synchronous game's ticks), running over Chupathingy's sockets. It is a kind-3 area of the
Halo 2 engine work (docs/halo2-engine.md): Halo 2's network replaces
Halo 1's update model with its own entities, events and sessions, so it
sits beside Halo 1's network code (source/networking), never inside it.
Halo 1's netcode and its Legacy wire are untouched by anything here.

## Where it comes from

Kirk's decomp of Halo 2 (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):

- `K/src/base/bitstream_reading_and_writing.cpp` and
  `K/include/base/bitstream.h`: the bit stream;
- `K/src/network/message_type_and_size.cpp` and
  `K/include/network/network_message_types.h`: the message header and the
  table of the 45 message types;
- the message codecs: `network_messages_connection.cpp`,
  `join_and_election_messages.cpp`, `network_messages_membership.cpp`,
  `simulation_message_codecs.cpp`, with the records of
  `K/include/network/network_connection_messages.h`,
  `network_session_messages.h`, `network_membership_update.h` and
  `network_session_records.h`;
- the synchronous game's tick update and the players' actions:
  `simulation/simulation_update_encoding.cpp`, the machine list of
  `simulation/simulation_position_encoding.cpp`, the actions' defaults and
  checks of `K/src/players/player_lifecycle.cpp`, and the synchronous
  family's codecs in `simulation_message_codecs.cpp`;
- the transport and the link: `network_socket.cpp`,
  `network_address_checks.cpp`, `link_endpoints_and_routes.cpp`,
  `link_entries.cpp`, `out_of_band_packets.cpp`;
- the connections and their streams: `link_connection.cpp`,
  `network_streams.cpp`, `sequence_window.cpp`, the streams' storage of
  `network_memory_initialize.cpp`, the defaults of
  `network_tuning_defaults.cpp`, the connection's own client in
  `simulation/simulation_entity_table.cpp`, the handshake's answers in
  `session_message_dispatch.cpp`; `K/src/base/crc.cpp` for the messages'
  checksum;
- the session observer: `session_channel_observer.cpp` (the channels, their
  states, retries and keepalives, the connect requests' answers) and its
  packet pacing (`network_observer_packet_pacing.cpp`);
- the dispatcher: `session_message_dispatch.cpp` (the messages from an
  address and from a channel, to the session they name), the System Link
  search of `session_search_lists.cpp`, and the browser summary of
  `network_session_browser_summary.cpp`;
- the session's parameters (parameters-update, parameters-request,
  countdown-timer, mode-acknowledge): `network_messages_parameters.cpp`,
  with the game variant's codec of `network_session_codecs.cpp` and its
  check (`K/src/game_rules/game_variant_validation.cpp`), the matchmaking
  summary's codec of `network_session_membership.cpp` (the join
  destination's is in `network_messages_parameters.cpp`);
- the broadcast reply and the session description:
  `network_session_description.cpp`, the UTF-8 conversions of
  `K/src/base/unicode_strings.cpp`, and the matchmaking description
  (`matchmaking_session_encode`/`_decode`/`_is_valid`) of
  `network_session_codecs.cpp`;
- the game results: `K/src/game_rules/game_results_record_and_updates.cpp`
  and its registration in `network_startup_steps.cpp`;
- the session (c_network_game_session): `network_session_host_and_peers.cpp`
  (hosting, joining, admission, leaving, disbanding, the time sync, the
  roster and parameters updates and their handlers, player-add and the
  player properties), `network_session_membership.cpp` (members, players,
  the roster update's build and merge), and the parameters' build and merge
  (`network_session_parameters.cpp`).

Each function cites its `@retail` address. The encoders are Kirk's bit for
bit: tools/test_halo2_net.py compiles Kirk's own encoders beside ours and
compares the bytes. It does the same for the two streams: Kirk's and ours
run one scenario (two machines, random messages, a wire that loses and
reorders packets) and must give the same packets, deliveries, losses and
messages, line for line. No XDK or XNet header is read; the Xbox's socket calls
go to our Winsock layer as Halo 1's do.

## The interface

`network_halo2.h` is the only header the rest of the engine includes from
here. The headless run (source/main/main_halo2.c) starts the session from
the environment, updates it before each tick and stops it at the end:

- `HALO_H2_NET=host`, or `HALO_H2_NET=join:<address>` (the host's IPv4
  address); `HALO_H2_NET_NAME` is the player's name;
- `HALO_H2_NET_LAB=N` (1 to 15) with `HALO_H2_NET_LAB_BASE=<port>` makes
  the instance lab machine 192.0.2.N (TEST-NET-1). Its sockets bind
  127.0.0.1 alone, at the base + N * 8 + (the Xbox's port - 1000), and a
  broadcast goes to each other lab machine. So two instances on one
  machine are two System Link machines, and nothing leaves 127.0.0.1.
  Without the lab, the endpoints bind the Xbox's ports (1000, 1001, 1005,
  1006) on every address. `HALO_H2_NET_LAB_LOSS=P` loses P percent of the
  lab's packets on the way in (the same ones each run), to test the
  streams' resends;
- `HALO_H2_NET_LOBBY=<menu map>` (mainmenu): the session waits for its game
  in the lobby on that map, in a window, as the Xbox's lobby does. The
  lobby's screen opens once the party is in its lobby, and the game starts
  when a player there chooses Start (scripted with the interface's
  `HALO_H2_ENGINE_MENU_INPUT`). The game's map loads when the game launches;
- `HALO_H2_NET=menu`: the network comes up with no party, and the menus
  take the way to the lobby (on mainmenu, unless `HALO_H2_NET_LOBBY` names
  another map): the squad browser's System Link search, Create New Game
  (this machine hosts) or a listed game (this machine joins it). A party
  left from the menus brings the machine back to them, the network still
  up. The screens reach the session only through `network_lobby_halo2.h`:
  the search, hosting, joining, leaving, the party's players in the
  roster's order and its machine count (the lobby's list and B). The host
  gives a player asking for a name another player has a random one from
  the lobby map's multiplayer globals (K player_name_choose_unique, with
  the game's K player_name_choose_random through
  network_halo2_lobby_set_random_name_proc).
- The party's game: the lobby's leader sets the map (campaign id, map id,
  scenario path) and the variant (Kirk's s_game_variant, 0x130 bytes) in
  the session's parameters (K network_session_interface_set_map_selection_
  and_stop_countdown, _set_variant); every machine reads them back, and the
  game's roster carries them to the game, which loads the map's file by its
  scenario path (the Xbox set's folder, then MCC's) and plays its game
  type. A session without a map (the lab's leader) plays the map
  HALO_H2_ENGINE names. Ours: the leader must be the host (a leader's
  parameters-request isn't handled yet), and the simulation stays
  synchronous where Kirk's game types ask for the distributed one. The
  variant goes into the game's options (K s_game_options multiplayer_rules
  at 0x134), where the game reads whether its teams are on.
- Teams: a player's slot starts on team 0 (K player_slot_reset) and asks
  for it (K player_slot_get_session_record). The host gives the team
  (K network_session_interface_update_player_properties @0x65cb0): a
  request for no team stays none, a team game clamps it to 0..7, and in a
  free-for-all game each player gets its roster index, a side of its own.
  The lobby's team choice sends a new request
  (network_halo2_lobby_set_local_team, K
  network_session_player_set_properties @0x5a9c0: the host's own at once,
  a member's in a player-properties message).
- `HALO_H2_NET_PLAYERS=N`: without the lobby's screen (headless), the lab's
  leader starts the countdown once N machines are in (ours, for tests only).

## What is ours for now

- The session is Kirk's c_network_game_session in
  network_session_game_halo2.c, with his observer and dispatcher. A host
  that leaves hands the session over as the Xbox does (the handoff: it
  proposes its best peer, the peers agree, the successor takes over and
  the others confirm it), and the peers of a host that is lost elect one
  of them (each proposes a host, the better proposal wins, and the winner
  takes over once every remaining machine agrees and the vote has held).
  A machine that joins alone asks the host to hold its players' places
  for three seconds (Kirk's reservations). What it doesn't do: matchmaking.
- The game starts and ends through Kirk's session modes and his session
  manager's states (session_states.cpp), each change acknowledged by every
  peer: in the lobby the leader counts down, at zero the host sets
  start-game once every machine's map is ready, makes the game's id and
  roster and sets in-game, and every machine launches the game; at the
  game's end the host sets post-game. Ours: the lab's leader starts the
  countdown (3 seconds, Kirk's shortest, or HALO_H2_NET_COUNTDOWN) once
  HALO_H2_NET_PLAYERS machines are ready, but only in a headless run with
  no lobby screen. With HALO_H2_NET_LOBBY, the lobby's screen asks for it
  as the Xbox does: the leader's Start asks for ten seconds, and A during
  the countdown takes a second off, down to three (Kirk's session_lobby.cpp
  through network_lobby_halo2.h, the one net header the screens include).
  The last tick is the game's end
  (HALO_H2_NET_GAME_END=leave makes it the machine's own leaving instead).
  The host gives each game a new seed as Kirk's does, and every machine's
  game starts from it (the game's options, as K network_session_start_game
  passes them). With no bandwidth estimates the host skips its search for a better
  host before the start. A synchronous game sends no game results (Kirk's
  only go with a distributed game's views).
- A new host goes on with the synchronous game from the ticks it has run:
  it asks each other machine of the game for the last tick it has
  (synchronous-join, answered by synchronous-actions), sends each the
  ticks it lacks from the last 256 it keeps, and then sends its own. The
  Xbox's world instead rebuilds itself as the authority and sends the
  others a saved game (K simulation_world_become_authority), which needs
  the saved game that isn't sent yet (below). It also goes on while it
  looks for a better host after an election (the Xbox's world waits
  until it hosts again).
- The observer's quality-of-service probe ends at once with no result and
  there is no bandwidth measurement, so the pacing is the one for a channel
  with no simulation view, voice or measured budget (messages at once, a
  report alone four times a second, a keepalive after a second, slower as
  the unacknowledged window fills).
- No XNet: a machine's identity (XNADDR) is its IPv4 address and machine
  bytes made from it, and the observer finds an identity's address from
  its first four bytes (the connection port) or answers a connection
  request by the sender's address. The lab's machines use made-up
  192.0.2.N addresses on the loopback.
- The joiner finds the session as the Xbox does: its System Link search
  (K session_search_lists.cpp) broadcasts a query, the host answers with its
  session's description (K network_session_build_browser_summary), and the
  joiner joins the session that the host at the given address described.
  The description has no scores, clock or session manager state (none):
  those come with the game's engine and the session manager.
- The synchronous game starts at tick 0 when it launches, before the map
  loads, so no saved game is sent
  (synchronous-gamestate is ported but unused). A machine that joins later
  stays in the session (in the roster, with its player) without a game,
  and leaves when its wait (HALO_H2_NET_WAIT, milliseconds) ends. The host
  builds the game's roster (K network_session_build_game_roster) into the
  session's parameters in start-game, and every machine plays the roster
  it got there. A peer takes the host's first tick (synchronous-join) even
  if it comes before the in-game mode, and starts once it has both.
- The ticks carry the players' actions as the Xbox's do: a client sends its
  players' actions with each tick it applies (synchronous-actions), the
  host keeps each machine's last ones (valid for two seconds) and puts every
  player's in its tick, its own players' through the codec and back so
  they are as precise as the sent ones, and every machine runs the host's.
  The first tick gives the machines in the game, and a player is connected
  while its machine is in it. The updates ride the
  channel, so a lost packet only delays them.
- VDP, the Xbox's game-data protocol, is plain UDP here, as on Kirk's PC
  build. There is no XNet key exchange, so a retail Xbox can't join (S13c).
- A stream's fragments keep their bytes in their slots, where the Xbox
  takes blocks from its network heap.

## XNet and retail consoles

Kirk's game code keeps its own registry of session keys and its own
address lookups (K xnet_key_registry.cpp, the transport_security_*
functions of network_session_codecs.cpp), and calls the Xbox's network
library (XNet) under them: XNetCreateKey, XNetRegisterKey,
XNetXnAddrToInAddr, XNetConnect and the rest. Retail System Link starts
XNet with its security on and hosts with a real key (never the "local
addresses" mode our machines use now), so what two consoles send each
other is XNet's own protocol, with Halo 2's messages inside it. That
protocol is the Xbox library's, not the game's, and is never ported here.

So a computer can't join a retail console. The one way to retail is a
build for the Xbox itself, where this code calls the real XNet, as
Kirk's game does.

Under Kirk's game code's XNet calls sits a small seam of ours, in
session_channel_observer_halo2.c. The session's key goes to a registry by
the game's key index (K transport_security_register_key, as
network_session_set_key calls it). The address lookups (K
transport_security_get_address, _resolve_address) and the connection's
status (_connect, _get_connect_status) go through it. On the lab and the
plain transport a machine's address is its identity's first word, as
before. On Kirk's PC wire, por2 answers them.

## Kirk's PC build: por2 (por2/)

Kirk's PC port doesn't use XNet's wire either. It has a protocol of its
own, "por2", and `por2/por2_halo2.c` speaks it, so our Halo 2 plays with
copies of his PC build:

- every datagram gets a 60-byte header: the magic `por2`, the kind
  (plain, secure, probe, reply, hello, close), a flag and a number for
  one sent more than one way, the send order, a mark of the machine it
  is for (FNV-1a of its port base and name), the sender's title address
  and the session's key id;
- every game port moves up by a port base (30000 by default), and port
  1002 plus the base carries probes, replies, hellos and closes;
- each peer gets a made-up secure address 0.x.y.z. A secure datagram is
  taken only under a registered key, and a connection opens when the
  other copy answers a probe to target 0xff (or sends a secure datagram).

From kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later, by
Kirk: `K/port/online/online_host.h`, `online_sockets.cpp`,
`online_machines.cpp`, `online_probes.cpp` and `docs/how_it_works.md`.
Only the protocol is taken from his `port/` folder, written anew in C; his
host-side sockets, voice, accounts and tests are not. Nothing is from the
XDK or XNet's own workings.

Ours, and smaller than his: one network card, a port base that's set, not
chosen, no worse-link settings, and no round-trip lookups of our own (the
observer's still end at once). A copy doesn't send broadcasts to its own
port base. It answers every probe under a registered key, as the game
listens under each key it sets. It takes random words into its ids,
since copies on one computer share an address.

It's chosen per run with `HALO_H2_NET_WIRE=por2`, never by default, and
never with the lab. Its settings are `HALO_H2_POR2_ADDRESS` (127.0.0.1),
`HALO_H2_POR2_PORT_BASE` (30000), `HALO_H2_POR2_BROADCAST`,
`HALO_H2_POR2_LINK_BASES`, `HALO_H2_POR2_NAME` and `HALO_H2_POR2_TRACE`
(por2_halo2.h).

What interop means, and what it doesn't:

- our machine finds and joins a session a por2 copy hosts, and hosts one
  a por2 copy finds and joins; the game on top is Kirk's game code on
  both sides;
- Kirk's machines play as Legacy machines play a Halo 1 game: the game
  whole, Delta's extras off for the session (no verified names,
  nameplates or badges: `network_halo2_machine_has_delta_extras` says no,
  and the extras ask it first). Delta itself doesn't change;
- it isn't the Xbox's wire, so it doesn't reach a retail console. Like
  Kirk's, its datagrams aren't signed or encrypted, so it's for a home
  network or one computer, never the internet.

The test (`tools/test_halo2_net.py`, the por2 session) runs two of our
machines on por2 beside `tools/halo2_por2_peer.py`. That's **our own**
loopback stand-in for a por2 copy, written from Kirk's notes apart from
the C module. It is not Kirk's build, which is never built or run here.

## Build and test this piece alone

    python3 -m pytest -q tools/test_halo2_net.py

The test compiles this folder's units with a small harness and no other
game code, and (when `kirk/` is found beside the game tree, or
`HALO_H2_KIRK` names it) Kirk's encoders as the reference. With the build
and the Xbox maps, it also runs two headless instances on Lockout as lab
machines 1 and 2: one hosts, the other joins, the two run the same ticks
with the same state, and the joiner leaves; once on a clean wire and once
with 15 percent of the packets lost. It runs them once more with a
scripted player on each machine: both bipeds walk, and the two machines'
states and the bipeds' places are the same tick for tick. With three
machines, the host's run ends first and it hands the session to a peer,
or its process is killed and the two others elect a host; either way the
two machines left run the same ticks to the end.
