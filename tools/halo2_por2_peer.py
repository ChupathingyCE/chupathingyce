#!/usr/bin/env python3
"""A loopback stand-in for a copy of Kirk's PC build, for tests only.

THIS IS NOT KIRK'S BUILD. Nothing of his repository is built or run. It is
our own small program that speaks "por2", the wire Kirk's PC port of Halo 2
puts in place of XNet, written from his code's notes
(kirklandsig/halo2-decompiled 3768648, K/port/online/online_host.h,
online_sockets.cpp, online_machines.cpp, online_probes.cpp and
docs/how_it_works.md), apart from our C module
(port/common/halo2/net/por2/por2_halo2.c), so that the two check each other.
It speaks only the wire: it has no Halo 2 game in it.

Two uses:

    halo2_por2_peer.py client --base B --link-bases H[,J...] --seconds S --report R.json
        One por2 copy on 127.0.0.1 at port base B. It says hello to the
        copies at the link bases and checks their answers; takes the first
        System Link search it hears on game port 1001 and asks it again as its
        own; reads the host's answer (the session's description: its key id
        and the host's title address, found in the payload as Kirk's
        description lays them out); registers that key and opens a
        connection to the host (XNetConnect: a probe to target 0xff on port
        1002, until the reply); sends eight round-trip probes and one under a
        key the host doesn't have; sends a header of another version; and
        closes. Every frame it hears is checked against the header's rules.
        It ends after S seconds at the most, or when it's done.

    halo2_por2_peer.py check-trace T [T...]
        Checks the frames of HALO_H2_POR2_TRACE files (our game's) against the
        same rules: the header's layout, the kinds on their ports, each
        copy's send order, the marks and the key ids.

Nothing leaves 127.0.0.1.

SPDX-FileCopyrightText: 2026 kirklandsig (halo2-decompiled), the por2 protocol
SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import json
import os
import select
import socket
import struct
import sys
import time

MAGIC = b"por2"
FRAME = 60
PLAIN, SECURE, PROBE, REPLY, HELLO, CLOSE = 1, 2, 3, 4, 5, 6
KIND_NAMES = {PLAIN: "plain", SECURE: "secure", PROBE: "probe", REPLY: "reply", HELLO: "hello", CLOSE: "close"}
# the header (K online_host.h struct port_net_frame)
O_KIND, O_AGAIN, O_SEQ, O_NUMBER, O_FOR, O_SENDER, O_KID = 4, 5, 6, 8, 12, 16, 52
# the title address (K online_machines.cpp port_own_address; online_native.h)
A_BASE, A_NAME, A_OTHERS, A_RUN, ADDRESS = 8, 0xA, 0x10, 0x20, 0x24
GAME_PORTS = (1000, 1001, 1005, 1006)
PROBE_PORT = 1002
CONNECTION_TARGET = 0xFF
LOOPBACK = "127.0.0.1"


def mark_of(address):
    """K port_mark_of: FNV-1a over the base and the name; never 0"""
    mark = 2166136261
    for byte in address[A_BASE:A_BASE + 8]:
        mark = ((mark ^ byte) * 16777619) & 0xFFFFFFFF
    return mark or 1


def base_of(address):
    return (address[A_BASE] << 8) | address[A_BASE + 1]


def title_address(host, base, name):
    return socket.inet_aton(host) + b"\0" * 4 + struct.pack(">H", base) + name + b"\0" * (ADDRESS - 0x10)


class Copy:
    """the frames of one copy: its title address, run mark and send order"""

    def __init__(self, host, base, name, run):
        self.address = title_address(host, base, name)
        self.run = run
        self.sequence = 0

    def frame(self, kind, kid=None, for_whom=None):
        sender = bytearray(self.address)
        sequence = 0
        if kid is not None:
            self.sequence = self.sequence % 65535 + 1
            sequence = self.sequence
        else:
            sender[A_RUN:A_RUN + 4] = struct.pack("<I", self.run)
        header = (MAGIC + bytes([kind, 0]) + struct.pack("<H", sequence) + b"\0" * 4 +
                  struct.pack("<I", mark_of(for_whom) if for_whom else 0) + bytes(sender) + (kid or b"\0" * 8))
        assert len(header) == FRAME
        return header


def check_frame(data, problems, where, source_port=None, own_address=None):
    """the header's rules (K online_sockets.cpp port_frame_start, port_judge_datagram; online_probes.cpp);
    the problems found go in problems; returns the fields"""
    def problem(text):
        problems.append("%s: %s" % (where, text))
    if len(data) < FRAME:
        problem("%d bytes, shorter than the header" % len(data))
        return None
    if data[:4] != MAGIC:
        problem("magic %r" % data[:4])
        return None
    kind, again = data[O_KIND], data[O_AGAIN]
    sequence = struct.unpack_from("<H", data, O_SEQ)[0]
    number = struct.unpack_from("<I", data, O_NUMBER)[0]
    for_whom = struct.unpack_from("<I", data, O_FOR)[0]
    sender = data[O_SENDER:O_SENDER + ADDRESS]
    kid = data[O_KID:FRAME]
    body = data[FRAME:]
    keyed = kind in (SECURE, PROBE, REPLY, CLOSE)
    run = struct.unpack_from("<I", sender, A_RUN)[0]
    if kind not in KIND_NAMES:
        problem("kind %d" % kind)
    if again not in (0, 1) or (not again and number):
        problem("again %d with number %08x" % (again, number))
    if not (0 < sender[0] < 224):
        problem("the sender's address %s names no machine" % socket.inet_ntoa(sender[:4]))
    if sender[4:8] != b"\0" * 4:
        problem("inaOnline is not 0")
    if keyed:
        if not sequence:
            problem("%s with no send order" % KIND_NAMES.get(kind))
        if kid == b"\0" * 8:
            problem("%s with no key id" % KIND_NAMES.get(kind))
        if run:
            problem("%s with a run mark (only a header without a key has one)" % KIND_NAMES.get(kind))
    else:
        if sequence:
            problem("%s with a send order" % KIND_NAMES.get(kind))
        if kid != b"\0" * 8:
            problem("%s with a key id" % KIND_NAMES.get(kind))
        if not run:
            problem("%s without the run mark" % KIND_NAMES.get(kind))
    if kind != SECURE and sender[A_OTHERS:A_OTHERS + 16] != b"\0" * 16:
        problem("%s names other cards (only a secure header does)" % KIND_NAMES.get(kind))
    if kind in (PROBE, REPLY, CLOSE) and not for_whom:
        problem("%s for everybody" % KIND_NAMES.get(kind))
    if kind in (PLAIN, SECURE) and not body:
        problem("an empty %s datagram" % KIND_NAMES.get(kind))
    if kind == HELLO and (len(body) != 1 or body[0] not in (0, 1)):
        problem("hello body %s" % body.hex())
    if kind == CLOSE and body != b"\0":
        problem("close body %s" % body.hex())
    if kind == PROBE and (len(body) < 8 or body[7]):
        problem("probe body %s" % body.hex())
    if kind == REPLY:
        if len(body) < 14 or body[7]:
            problem("reply body %s" % body.hex())
        elif struct.unpack_from("<H", body, 12)[0] != len(body) - 14:
            problem("reply size %d with %d bytes of data" % (struct.unpack_from("<H", body, 12)[0], len(body) - 14))
    if source_port is not None:
        game_port = source_port - base_of(sender)
        wanted = (PROBE_PORT,) if kind in (PROBE, REPLY, HELLO, CLOSE) else GAME_PORTS
        if game_port not in wanted:
            problem("a %s from port %d with base %d (game port %d)" % (KIND_NAMES.get(kind), source_port, base_of(sender), game_port))
    if own_address is not None and for_whom and for_whom != mark_of(own_address):
        problem("for another machine (mark %08x)" % for_whom)
    return {"kind": kind, "sequence": sequence, "for_whom": for_whom, "sender": sender, "kid": kid, "body": body, "run": run}


def find_description(payload, host_address):
    """the key id and key of a session whose description names host_address:
    K network_session_description.cpp writes the session id (64 bits), the key
    (128) and the host's address (288) one after the other, in a bit stream
    that fills each byte from its low bit (K bitstream_write_buffer)"""
    value = int.from_bytes(payload, "little")
    pattern = int.from_bytes(host_address[:16], "little")
    mask = (1 << 128) - 1
    for position in range(192, len(payload) * 8 - 128 + 1):
        if (value >> position) & mask == pattern:
            kid = ((value >> (position - 192)) & ((1 << 64) - 1)).to_bytes(8, "little")
            key = ((value >> (position - 128)) & mask).to_bytes(16, "little")
            return kid, key, position
    return None


def client(arguments):
    started = time.monotonic()
    deadline = started + arguments.seconds
    name = bytes([(os.urandom(1)[0] & 0xFE) | 0x02]) + os.urandom(5)
    copy = Copy(LOOPBACK, arguments.base, name, struct.unpack("<I", os.urandom(4))[0] | 1)
    links = [int(each) for each in arguments.link_bases.split(",") if each]
    sockets = {}
    for game_port in (1001, PROBE_PORT, 1003):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.bind((LOOPBACK, arguments.base + game_port))
        s.setblocking(False)
        sockets[game_port] = s
    report = {"stand_in": "our own loopback por2 peer (tools/halo2_por2_peer.py), not Kirk's build",
              "base": arguments.base, "address": copy.address.hex(), "problems": [], "steps": []}
    problems = report["problems"]

    def step(text):
        report["steps"].append("%.3f %s" % (time.monotonic() - started, text))

    def send(game_port, header, body, host, port):
        sockets[game_port].sendto(header + body, (host, port))

    def receive(timeout):
        ready, _, _ = select.select(list(sockets.values()), [], [], max(0.0, timeout))
        heard = []
        for s in ready:
            while True:
                try:
                    data, source = s.recvfrom(4096)
                except BlockingIOError:
                    break
                heard.append((s.getsockname()[1] - arguments.base, data, source))
        return heard

    hello_answers, hellos, query, reply, host = set(), set(), None, None, None
    hello_time = 0.0
    search_again, answered_again = None, False
    addresses, member_probes, members_answered = {}, {}, set()
    description = None
    probes, connect, rounds = {}, None, {}
    phase = "find"
    unknown_probe_sent = version_sent = closed = False
    while time.monotonic() < deadline and phase != "done":
        # a hello to everybody at the link bases (K port_hello), once a second until each has answered
        if time.monotonic() - hello_time >= 1.0 and len(hello_answers) < len(links):
            for base in links:
                send(PROBE_PORT, copy.frame(HELLO), b"\0", LOOPBACK, base + PROBE_PORT)
            if not hello_time:
                step("hello sent to bases %s" % links)
            hello_time = time.monotonic()
        for game_port, data, source in receive(0.05):
            where = "from %s:%d to game port %d" % (source[0], source[1], game_port)
            if source[0] != LOOPBACK:
                problems.append("%s: not from 127.0.0.1" % where)
                continue
            fields = check_frame(data, problems, where, source[1], copy.address)
            if not fields:
                continue
            kind, sender, body = fields["kind"], fields["sender"], fields["body"]
            if kind == HELLO:
                if body == b"\1" and fields["for_whom"] == mark_of(copy.address):
                    if base_of(sender) not in hello_answers:
                        step("hello answered by the copy at base %d" % base_of(sender))
                    hello_answers.add(base_of(sender))
                elif body == b"\0":
                    hellos.add(base_of(sender))
                    addresses[base_of(sender)] = bytes(sender[:A_RUN]) + b"\0" * 4
                    # (K port_hello_heard: answer a hello that asks)
                    send(PROBE_PORT, copy.frame(HELLO, for_whom=sender), b"\1", source[0], source[1])
            elif kind == PLAIN and game_port == 1001:
                found = find_description(body, sender)
                if found and description is not None:
                    if search_again and found[0] == description[0] and not answered_again:
                        answered_again = True
                        step("the host answered our own search again (the joiner had stopped searching)")
                    continue
                if found:
                    description = found
                    host = bytes(sender[:A_RUN]) + b"\0" * 4
                    step("a session found: key id %s, the host at base %d, described at bit %d" %
                         (found[0].hex(), base_of(sender), found[2]))
                    report["session_key_id"] = found[0].hex()
                    report["host_base"] = base_of(sender)
                    report["found_after_our_search"] = query is not None
                    phase = "connect"
                elif description is None and query is None:
                    # (a datagram to game port 1001 that describes no session: a System Link search)
                    query = body
                    step("heard a System Link search (%d bytes) from base %d; asking it as our own" % (len(body), base_of(sender)))
                    for base in links:
                        send(1001, copy.frame(PLAIN), query, LOOPBACK, base + 1001)
            elif kind == REPLY:
                probe_id = struct.unpack_from("<I", body, 0)[0]
                if probe_id in member_probes and body[4] == CONNECTION_TARGET:
                    if member_probes[probe_id] not in members_answered:
                        step("the copy at base %d answered a connection probe under the session's key" % member_probes[probe_id])
                    members_answered.add(member_probes[probe_id])
                elif connect and probe_id == connect["id"] and body[4] == CONNECTION_TARGET and body[5] == 0:
                    if "connected" not in connect:
                        connect["connected"] = time.monotonic()
                        step("connected: the host answered the connection probe after %d ms, %d tries" %
                             ((connect["connected"] - connect["start"]) * 1000, connect["tries"]))
                        if fields["kid"] != description[0]:
                            problems.append("%s: the connection reply is under key %s" % (where, fields["kid"].hex()))
                elif probe_id in probes:
                    index = body[5]
                    if index not in rounds:
                        rounds[index] = (time.monotonic() - probes[probe_id][index]) * 1000
                        if body[6] != 0 or struct.unpack_from("<I", body, 8)[0] != 0:
                            problems.append("%s: a round-trip reply with data status %d, rate %d (the game listens with none)" %
                                            (where, body[6], struct.unpack_from("<I", body, 8)[0]))
                elif probe_id == 0xBAD0BAD0:
                    problems.append("%s: a reply to a probe under a key the host doesn't have" % where)
            elif kind == CLOSE:
                step("a close from base %d" % base_of(sender))
        now = time.monotonic()
        if phase == "connect":
            # K XNetConnect, port_probe_connection: every 250 ms with the same id, for up to 10 seconds
            if connect is None:
                connect = {"id": struct.unpack("<I", os.urandom(4))[0] | 1, "start": now, "last": 0, "tries": 0}
            if "connected" in connect:
                phase = "probe"
            elif now - connect["last"] >= 0.25:
                if now - connect["start"] > 10:
                    problems.append("no answer to the connection probe in 10 seconds")
                    phase = "done"
                else:
                    body = struct.pack("<I", connect["id"]) + bytes([CONNECTION_TARGET, 0, 0, 0])
                    send(PROBE_PORT, copy.frame(PROBE, description[0], host), body, LOOPBACK, base_of(host) + PROBE_PORT)
                    connect["last"] = now
                    connect["tries"] += 1
        elif phase == "probe":
            # K XNetQosLookup with 8 probes, at least 100 ms apart, each asking for the data
            lookup = struct.unpack("<I", os.urandom(4))[0] | 1
            probes[lookup] = {}
            for index in range(8):
                probes[lookup][index] = time.monotonic()
                body = struct.pack("<I", lookup) + bytes([0, index, 1, 0])
                send(PROBE_PORT, copy.frame(PROBE, description[0], host), body, LOOPBACK, base_of(host) + PROBE_PORT)
                for game_port, data, source in receive(0.1):
                    fields = check_frame(data, problems, "probe round", source[1], copy.address)
                    if fields and fields["kind"] == REPLY and struct.unpack_from("<I", fields["body"], 0)[0] == lookup:
                        rounds.setdefault(fields["body"][5], (time.monotonic() - probes[lookup][fields["body"][5]]) * 1000)
            # the session's other machines listen under its key too (K network_session_set_key: flag 1)
            for base, address in addresses.items():
                if base != base_of(host):
                    probe_id = struct.unpack("<I", os.urandom(4))[0] | 1
                    member_probes[probe_id] = base
                    body = struct.pack("<I", probe_id) + bytes([CONNECTION_TARGET, 0, 0, 0])
                    send(PROBE_PORT, copy.frame(PROBE, description[0], address), body, LOOPBACK, base + PROBE_PORT)
            # one under a key the host has never registered: no answer (K port_qos_answer)
            body = struct.pack("<I", 0xBAD0BAD0) + bytes([0, 0, 1, 0])
            send(PROBE_PORT, copy.frame(PROBE, b"\x5a" * 8, host), body, LOOPBACK, base_of(host) + PROBE_PORT)
            unknown_probe_sent = True
            # a header of another version (K port_frame_ours: dropped, and its sender named once)
            other = bytearray(copy.frame(HELLO))
            other[3:4] = b"9"
            send(PROBE_PORT, bytes(other), b"\0", LOOPBACK, base_of(host) + PROBE_PORT)
            version_sent = True
            phase, wait_until = "wait", time.monotonic() + 1.0
        elif phase == "wait" and now >= wait_until and search_again is None and query is not None:
            # the joiner stopped searching once it found the session: an answer now is to our search alone
            for base in links:
                send(1001, copy.frame(PLAIN), query, LOOPBACK, base + 1001)
            search_again, wait_until = now, now + 1.0
        elif phase == "wait" and now >= wait_until:
            # K XNetUnregisterInAddr: a close under the key
            send(PROBE_PORT, copy.frame(CLOSE, description[0], host), b"\0", LOOPBACK, base_of(host) + PROBE_PORT)
            closed = True
            step("closed")
            phase = "done"
    report.update({
        "answered_our_search": answered_again, "members_answered": sorted(members_answered), "hello_answers": sorted(hello_answers), "hellos_heard": sorted(hellos), "heard_a_search": query is not None,
        "found_session": description is not None, "connected": bool(connect and "connected" in connect),
        "connect_tries": connect["tries"] if connect else 0, "round_trips_ms": [round(rounds[i], 2) for i in sorted(rounds)],
        "unknown_key_probe_sent": unknown_probe_sent, "other_version_sent": version_sent, "closed": closed,
        "seconds": round(time.monotonic() - started, 3), "finished": phase == "done"})
    for s in sockets.values():
        s.close()
    with open(arguments.report, "w") as stream:
        json.dump(report, stream, indent=1)
    print(json.dumps({key: report[key] for key in ("found_session", "connected", "round_trips_ms", "problems")}))
    return 0 if report["finished"] and not problems else 1


def check_trace(arguments):
    """our game's HALO_H2_POR2_TRACE lines: "send|recv <local> <ip>:<port> <hex>" """
    problems, copies, kinds, count, other_versions = [], {}, {}, 0, 0
    sends = []
    for path in arguments.traces:
        own = None
        last_sequence = 0
        for number, line in enumerate(open(path), 1):
            what, _, peer, data = line.split()
            data = bytes.fromhex(data)
            host, port = peer.rsplit(":", 1)
            where = "%s:%d (%s)" % (os.path.basename(os.path.dirname(path)) or path, number, what)
            if host != LOOPBACK:
                problems.append("%s: %s is not 127.0.0.1" % (where, host))
            if data[:3] == MAGIC[:3] and data[:4] != MAGIC:
                # (another header version, as K port_frame_ours names; the receiver drops it)
                other_versions += 1
                continue
            fields = check_frame(data, problems, where, int(port) if what == "recv" else None)
            if not fields:
                continue
            count += 1
            kinds[KIND_NAMES.get(fields["kind"], "?")] = kinds.get(KIND_NAMES.get(fields["kind"], "?"), 0) + 1
            copy = copies.setdefault(base_of(fields["sender"]), {"name": bytes(fields["sender"][A_NAME:A_NAME + 6]), "runs": set()})
            if fields["run"]:
                copy["runs"].add(fields["run"])
            if what == "send":
                if own is None:
                    own = bytes(fields["sender"][:A_OTHERS])
                elif bytes(fields["sender"][:A_OTHERS]) != own:
                    problems.append("%s: the sender's address changed" % where)
                if fields["sequence"]:
                    # (K port_frame_start: one count over every keyed frame, 1 to 65535 and round)
                    if last_sequence and fields["sequence"] != last_sequence % 65535 + 1:
                        problems.append("%s: send order %d after %d" % (where, fields["sequence"], last_sequence))
                    last_sequence = fields["sequence"]
                sends.append((where, int(port), fields))
    # each send's port and mark: the destination's base from the copies seen, the mark theirs
    bases = sorted(copies)
    for where, port, fields in sends:
        kind = fields["kind"]
        wanted = (PROBE_PORT,) if kind in (PROBE, REPLY, HELLO, CLOSE) else GAME_PORTS
        targets = [base for base in bases if port - base in wanted]
        if not targets:
            problems.append("%s: a %s to port %d, no copy's" % (where, KIND_NAMES.get(kind), port))
            continue
        if fields["for_whom"]:
            base = targets[0]
            address = title_address(LOOPBACK, base, copies[base]["name"])
            if fields["for_whom"] != mark_of(address):
                problems.append("%s: mark %08x, the copy at base %d is %08x" % (where, fields["for_whom"], base, mark_of(address)))
    for base, copy in copies.items():
        if len(copy["runs"]) > 1:
            problems.append("the copy at base %d has %d run marks" % (base, len(copy["runs"])))
    print(json.dumps({"frames": count, "kinds": kinds, "copies": bases, "other_versions": other_versions, "problems": problems[:20], "problem_count": len(problems)}))
    return 0 if count and not problems else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    commands = parser.add_subparsers(dest="command", required=True)
    one = commands.add_parser("client")
    one.add_argument("--base", type=int, required=True)
    one.add_argument("--link-bases", required=True)
    one.add_argument("--seconds", type=float, default=30)
    one.add_argument("--report", required=True)
    two = commands.add_parser("check-trace")
    two.add_argument("traces", nargs="+")
    arguments = parser.parse_args()
    return client(arguments) if arguments.command == "client" else check_trace(arguments)


if __name__ == "__main__":
    sys.exit(main())
