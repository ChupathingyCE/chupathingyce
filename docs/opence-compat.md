# The OpenCE compatibility wire

Chupathingy plays with OpenCE's players as a peer: our clients join their
hosts, and their clients join ours. Until now that support grew piece by
piece: a signed Delta table row widened a build's window, each version's
layout was a special case, and each behavior change got its own code. From
0.9.3 it is one thing, the OpenCE compatibility wire, with one interface:
`source/networking/opence_wire.h`.

Delta-to-Delta play is Delta's ([docs/delta](delta/README.md)). The
compatibility wire is the edge where our machines meet OpenCE's. Nothing new
of ours rides on it: our own features still go over Delta, and what OpenCE's
clients see from our hosts doesn't change unless a host turns on one of
their rules.

## What it owns

| Part | What it is | Where |
| --- | --- | --- |
| Version window | the OpenCE numbers our clients join (minimum to maximum) and our hosts announce | `delta_legacy_minimum`, `_maximum`, `_announce` (`halo_port_limits.h`), widened by the signed table |
| Per-version layouts | what a host of each number sends: record sizes, message kinds a client drops, the join request's tail, header bytes, unit state parts | `port/linux/game/network_rules.h`, built in, plus the table's `layouts` facts |
| Join features | OpenCE 45's negotiation: the advertisement flag 0x08 and the feature bits in the join word | `opence_wire.c` |
| Optional rules | rules an OpenCE host can turn on for a round, which a client must play the same way | `OPENCE_WIRE_RULES` in `opence_wire.h` |
| Admission | which machines a host takes for a round that needs a rule | `opence_wire.c` |

The version window and the layouts already existed and stay where they are.
The compatibility wire's header names them as its parts, and new OpenCE work
goes through it.

## Join features (OpenCE network version 45)

Version 45 changes no message, record or size. It adds a way to offer
optional features:

- A host that reads feature bits sets flag 0x08 in its advertisement's flags
  byte (reserved byte 2). It does this even when it advertises 43 or 44.
- A client sends feature bits in the top two bits of the join request's
  16-bit version word, and only to such a host. Bit 14 (0x4000) is UTF-8 chat
  and bit 15 (0x8000) is enemy vehicle entry. With any bit set, the number is
  exactly 45.
- The host masks the bits off only when the rest is 45. A 43 or 44 with a bit
  set isn't taken.

What this build does:

- **As a client**, it plays enemy vehicle entry, not UTF-8 chat. To a host
  whose advertisement has 0x08 it sends `45 | 0x8000` (0x802D). To any other
  host it sends the host's number alone, as before
  (`opence_wire_join_word`).
- **As a host**, it doesn't set 0x08 (`opence_wire_host_reads_features` is
  0), so OpenCE's clients send it a plain number, as they do today. The
  reading side (`opence_wire_join_word_read`, `_taken`) is written and
  tested for when a host offers a rule.

## Enemy vehicle entry

OpenCE 1.0.9's gametype rule "ENEMY VEHICLE ENTRY" (off by default): with it
on, a player may take an empty seat of a vehicle an opponent rides in.

- An occupied seat stays refused, whoever is in it.
- Only vehicles. A unit that isn't a vehicle keeps the stock rule.
- Friendly vehicles are unchanged.
- Only in a network multiplayer game with a game engine running: never in
  the campaign or co-op, the editor or a film.
- Every machine plays the host's decision for the round: bit 4 (0x10) of the
  network game's `cooperative_flags`, which the host fixes as the round
  starts. A client never goes by its own gametype.

In code it is one exception in `unit_can_enter_seat` (`source/units/units.c`):
the refusal for "an enemy sits in this unit" is skipped when the rule is in
play and the target is a vehicle. The host and the client run the same check,
so the action prompt and the host's answer agree.

Why it matters: an OpenCE 45 host with the rule on refuses every client that
doesn't offer bit 15, with "version too old". Before this, our players were
turned away from those games and no update could help them.

### Hosting a rule

No host of ours turns the rule on yet. A host that does must do all of this,
or it would desync machines that don't play the rule:

1. Set 0x08 in its advertisement and read the join word's bits
   (`opence_wire_join_word_taken`), keeping each machine's features until it
   leaves.
2. Decide the rule as each round starts, before the first settings go out,
   and write bit 4. It stays fixed for the round, late joiners too.
3. In the lobby, refuse a join request without bit 15 while the next round
   needs it ("version too old", OpenCE's refusal 0). Use
   `opence_wire_admission_refused`.
4. As a round with the rule starts, remove every joined remote machine that
   didn't offer bit 15. The host's own players stay.
5. While the rule is on, advertise 45, whatever `network.announce` says.
6. Delta machines of older wires never send bit 15, so they're refused the
   same way. Give them a notice through the Delta refusals, as a mode game
   does (`network_game_server_delta_refusals`).

The host option itself (a gametype row under VEHICLE RIDING, a dedicated
server setting, playlist rules) is off by default when it comes.

## Adding a new OpenCE version

Follow [the bump playbook](delta/versioning.md#the-legacy-number) and
classify the change first. A clean-room spec comes before any code; the
implementer never reads their source.

- **Data** (a new number, a longer record, a message kind we can drop, a
  join tail): a signed table row. Widen the wire's `maximum`, and add a
  `layouts` fact if the layout moved. No game release, no console builds.
- **A new join feature or optional rule** (behavior): a row in
  `OPENCE_WIRE_RULES` (its join bit, round bit, gametype bit and first
  version), its game code behind `opence_wire_rule_in_play`, the feature in
  `HALO_PORT_JOIN_FEATURES`, and a new `DELTA_WIRE` with a
  `DELTA_WIRE_COMPATIBILITY` row so older wires still play. Then a release
  and console builds.
- **A breaking change** (an existing message changes): code in
  `network_rules.c` keyed by the version, a new wire, a release.

Offer only features we really play. OpenCE's host takes bit 15 as a promise
to play the rule.

## The signed Delta table

The table is how data changes reach released builds without a release
([versioning.md](delta/versioning.md#the-signed-table)). It holds one row per
wire. A new wire starts with no row, and without one its hosts announce
`DELTA_BUILT_IN_HOSTING` (41). So publish the new wire's row (announce,
minimum, maximum, requires, layouts) before the release goes out. Join
features don't depend on the table: they're keyed by the advertisement's
flag, not a number.

## Consoles

Consoles compile all of `source/`, so the compatibility wire comes to them
with no build list change. `opence_wire.c` and `opence_wire_game.c` use only
the game's own headers and `halo_port_limits.h`. A console that reads
advertisements (Delta on) sends the feature bits to a 0x08 host. One that
doesn't keeps sending the plain number. Either way it plays enemy vehicle
entry when its host turns it on. Console builds of the new wire need a
release, as any wire change does. Older console builds keep playing with
every host of ours, as no host of ours turns the rule on.

## Tests

- `tools/test_opence_wire.py`: the rules alone (join word both ways,
  admission, the seat rule, the rules table), the join request's bytes on
  the wire, and checks that the client and `units.c` go through the wire and
  that no host of ours sets 0x08 or the round bit.
- `tools/test_opence_join_features.py`: the join word to hosts of 42 to 46
  without the flag, 45 and 46 played by 44's layout.
- Cross-play matrix, black box, on our Linux test box in network namespaces
  (loopback only; nothing touches a live server), against OpenCE's 45 build:

| Host | Client | Expected |
| --- | --- | --- |
| OpenCE 45 dedicated, enemy vehicle entry on | this build | joins and plays, takes an empty seat of an enemy's vehicle |
| OpenCE 45 dedicated, enemy vehicle entry on | 0.9.2c | refused, "version too old" (known; fixed by updating) |
| OpenCE 45 dedicated, rule off | this build | joins and plays |
| OpenCE 45 player host | this build, 0.9.2c | joins and plays |
| this build | OpenCE 45 | joins and plays (plain number) |
| this build's dedicated server | OpenCE 45 and this build | both join and play |
| this build | 0.9.2c, and 0.9.2c hosting this build | joins and plays (old protocol kept) |

## Open questions

- The gametype's universal flag bit 7 (enemy vehicle entry under VEHICLE
  RIDING, bit 6) hasn't been checked against a gametype saved by OpenCE's
  build, so this build doesn't read it. A local game never turns the rule on.
- A host found through an invite, with no advertisement, gets the plain
  number. If it has the rule on, it refuses us. Their listing doesn't say
  whether the rule is on.
- Whether OpenSauce maps (their own seat rules) should take the exception.
  OpenCE has no OpenSauce, so this build leaves them as they are.

## Credits

Enemy vehicle entry was first made by biu788 for OpenCE, and the feature
negotiation by chester. Their defines in `halo_port_limits.h` come under
chester's grant. Everything else here was written from our own description
of OpenCE's behavior, without reading their code. Thanks to both!
