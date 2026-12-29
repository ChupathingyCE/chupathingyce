# Names from other networks

How the game shows players from other Delta networks ([federation.md](federation.md)). Until the federation services are live, only testers see it, through the Delta test network's debug entry.

## The rules

- A player is `handle:domain`. This network's players show bare, as today. Everyone else's show as `Name:domain` (`Bob:horrible.dev`), so a familiar name never hides where it came from. The site follows the same rule.
- In a game, a player is the pair of their network and their account, never their display name. Two players called Milenko on two networks are two players.
- Where a column can't hold the whole name, the domain is left out and a colon stays after the name (`Milenko:`), so it never reads as one of this network's players. A domain is never cut.
- Each network has one mark: a glyph and a color from its node certificate. The glyphs, in the certificate's order: none (a plain dot), delta, circle, square, diamond, triangle, star, hex. The order is fixed. The site's `federation_nodes.MARK_GLYPHS` uses the same order.
- The Delta glyph belongs to chupathingy.org alone, and to the networks under it. A network that claims it, a glyph the game doesn't know, or a network whose certificate wasn't checked shows the plain unverified mark: a gray dot.
- This network's players keep today's Delta mark. Another network's players don't get it.

The shared code is `port/linux/include/delta_name.h`: the name parser (split at the first colon; a handle alone is home's; a domain of 4 to 63 characters), showing and fitting a name, the mark rules, and drawing each glyph. Its test is `tools/test_delta_name.py`.

## Where it shows

| Place | What it shows |
| --- | --- |
| Delta Guide, FRIENDS | Friends on other networks after this network's, in ONLINE and OFFLINE, as `Name:domain` with their network's mark. The detail pane says which network, and "Not verified" when its certificate wasn't checked. There's nothing to do with them yet. |
| Delta Guide, PLAYERS HERE | A player from another network in this game as `Name:domain`, from their checked certificate, with their network's mark. |
| Scoreboard and lobby (Halo 1) | `Name:domain`, or `Name:` where the column is too narrow, as before. The Delta mark is drawn only for this network's players. |

The scoreboard's own glyph per network comes when the HUD's fonts can draw the new glyphs (#4235, "draw"). The Halo 2 and Halo 3 rosters follow once their handles are sized for qualified names (#4233).

## The Delta test network (debug)

`network.service = "delta_testnet"` with `debug.service_choice = true`. In every other way it is Delta: the same sites, the same requests, every title. It turns on what the table above lists, with sample players from other networks in FRIENDS (`bob:horrible.dev` with a circle, `kim:example.org` with a star, a second `milenko:horrible.dev`, and `zed:unlisted.example`, whose network isn't verified). Their marks come from the sample until the game reads node certificates from the services. Without the debug flag, `delta_testnet` is plain Delta and nothing here shows.

## What doesn't change

- Halo 1's Legacy wire. Legacy and OpenCE players see the game names they always saw. Nothing new goes on the wire.
- Default builds. With `network.service` at `"delta"`, no row, list or request changes, except that the Delta mark is no longer drawn beside another network's player.
