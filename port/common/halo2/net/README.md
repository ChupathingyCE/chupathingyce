# Halo 2's network layer

Halo 2's own System Link code: the bit streams, the messages, the
transport endpoints, the message gateway and the session (host, join,
leave), running over Chupathingy's sockets. It is a kind-3 area of the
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
- the transport and the link: `network_socket.cpp`,
  `network_address_checks.cpp`, `link_endpoints_and_routes.cpp`,
  `out_of_band_packets.cpp`;
- the session: `network_session_host_and_peers.cpp`,
  `network_session_membership.cpp`.

Each function cites its `@retail` address. The encoders are Kirk's bit for
bit: tools/test_halo2_net.py compiles Kirk's own encoders beside ours and
compares the bytes. No XDK or XNet header is read; the Xbox's socket calls
go to our Winsock layer as Halo 1's do.

## The interface

`network_halo2.h` is the only header the rest of the engine includes from
here.

## Build and test this piece alone

    python3 -m pytest -q tools/test_halo2_net.py

The test compiles this folder's units with a small harness and no other
game code, and (when `kirk/` is found beside the game tree, or
`HALO_H2_KIRK` names it) Kirk's encoders as the reference.
