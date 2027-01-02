"""Halo 2's network layer alone (port/common/halo2/net).

The layer's units are compiled with small harnesses and no other game code.

- Round trips (tools/halo2_net_reference/round_trip.c): every registered
  message type is encoded from random records, decoded and encoded again;
  the second encoding must be the first bit for bit, and every stream cut
  short of the whole message must be refused.
- Kirk's bytes (tools/halo2_net_reference/kirk_reference.cpp): when Kirk's
  decomp is found (kirk/ beside the game tree, or HALO_H2_KIRK), his own
  bitstream and message codecs (commit 3768648) are compiled beside ours
  from a copy with `long` spelled `int` (prepare_kirk.py). The same records
  must encode to the same bytes, the same bytes (written or random) must
  decode to the same records with the same verdict, and random runs of raw
  stream writes and reads must agree bit for bit. Without Kirk's tree that
  half is skipped.
- The session on the lab: two headless runs of the built game on Lockout,
  each in its folder (HOME, the save root, the data root, the Xbox maps
  linked read-only), as lab machines 1 and 2 (192.0.2.1 and .2 on ports of
  127.0.0.1 alone, network_transport_halo2.h). Machine 1 hosts, machine 2
  joins it: both must see the session with 2 members and 2 players. The
  game starts when both are in: the host sends each tick it runs and the
  joiner runs only the host's ticks, so both game times advance together
  and the state hashes (the game time, the seed, the physics world and
  every object's place and motion, the player's biped among them) agree
  tick for tick. Then the joiner leaves and the host sees it go. Nothing leaves 127.0.0.1, and
  both runs end on their tick counts (and a timeout). Needs the build and
  the Xbox maps (as test_halo2_engine_main.py); skips without them."""
import json
import math
import os
import re
import random
import sys
import time
import shutil
import socket
import subprocess
import tempfile
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
NET = ROOT / "port/common/halo2/net"
REFERENCE = Path(__file__).resolve().parent / "halo2_net_reference"
UNITS = [NET / "bitstream_halo2.c", NET / "network_messages_halo2.c", NET / "network_messages_parameters_halo2.c",
         NET / "simulation_update_halo2.c"]
STREAM_UNITS = [NET / "network_streams_halo2.c"]
ITERATIONS = "300"

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_halo2_engine_main as engine  # noqa: E402  (the headless run's binary and maps)


def kirk_tree():
    named = os.environ.get("HALO_H2_KIRK")
    candidates = [Path(named)] if named else []
    candidates += [ROOT.parent / "kirk", ROOT / "kirk"]
    for candidate in candidates:
        if (candidate / "src/network/network_messages_connection.cpp").is_file():
            return candidate
    return None


def compiler(name):
    found = shutil.which(name)
    if not found:
        pytest.skip("no %s" % name)
    return found


def run(command, **kwargs):
    result = subprocess.run(command, capture_output=True, text=True, timeout=600, **kwargs)
    assert result.returncode == 0, "%s\n%s%s" % (" ".join(map(str, command[:3])), result.stdout[-4000:], result.stderr[-4000:])
    return result.stdout


@pytest.fixture(scope="module")
def work():
    with tempfile.TemporaryDirectory(prefix="halo2-net-") as folder:
        yield Path(folder)


def test_units_compile_alone_and_warning_free(work):
    cc = compiler("cc")
    for unit in UNITS + STREAM_UNITS + [NET / "link_connection_halo2.c"]:
        run([cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic", "-DHALO_HALO2", "-c", str(unit),
             "-o", str(work / (unit.stem + ".o"))])


def test_every_message_type_round_trips(work):
    cc = compiler("cc")
    binary = work / "round_trip"
    run([cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", "-DHALO_HALO2", "-I", str(NET),
         str(REFERENCE / "round_trip.c"), *map(str, UNITS), "-o", str(binary)])
    output = run([str(binary), ITERATIONS])
    assert "45 types, 0 failures" in output, output
    for line in output.splitlines():
        if line.startswith("type "):
            assert " 0 round trips" not in line, line


def test_encoding_is_kirks_byte_for_byte(work):
    kirk = kirk_tree()
    if kirk is None:
        pytest.skip("Kirk's decomp not found (kirk/ beside the game tree, or HALO_H2_KIRK)")
    cc, cxx = compiler("cc"), compiler("c++")
    copy = work / "kirk"
    folders = run(["python3", str(REFERENCE / "prepare_kirk.py"), str(kirk), str(copy)]).split()
    includes = ["-I" + str(REFERENCE / "shim")] + ["-I" + folder for folder in folders]
    flags = ["-std=c++17", "-O1", "-w", "-fshort-wchar", "-fsigned-char", "-fms-extensions",
             "-include", str(REFERENCE / "shim/prefix.h")]
    objects = []
    sources = sorted((copy / "src").glob("*.cpp")) + [REFERENCE / "stubs.cpp"]
    for source in sources:
        if source.name == "network_session_codecs.cpp":
            continue  # (only its player codecs, cut into kirk_player_codecs.cpp)
        objects.append(work / (source.stem + ".o"))
        run([cxx, *flags, *includes, "-c", str(source), "-o", str(objects[-1])])
    objects.append(work / "kirk_reference.o")
    run([cxx, *flags, *includes, "-I", str(NET), "-c", str(REFERENCE / "kirk_reference.cpp"), "-o", str(objects[-1])])
    for unit in UNITS:
        objects.append(work / ("ours_" + unit.stem + ".o"))
        run([cc, "-std=c11", "-O1", "-DHALO_HALO2", "-c", str(unit), "-o", str(objects[-1])])
    binary = work / "kirk_reference"
    run([cxx, *map(str, objects), "-o", str(binary)])
    output = run([str(binary), ITERATIONS])
    assert "45 types, 0 failures" in output, output
    assert "raw stream: 3000 rounds" in output, output


STREAM_ROUNDS = "4000"


def stream_lab_transcript(work, kirk, side):
    """stream_lab with Kirk's streams (side "kirk") or ours, its transcript"""
    cc, cxx = compiler("cc"), compiler("c++")
    folder = work / ("stream_lab_" + side)
    folder.mkdir()
    objects = []
    for unit in UNITS + (STREAM_UNITS if side == "ours" else []):
        objects.append(folder / (unit.stem + ".o"))
        run([cc, "-std=c11", "-O1", "-DHALO_HALO2", "-c", str(unit), "-o", str(objects[-1])])
    objects.append(folder / "stream_lab.o")
    run([cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", "-DHALO_HALO2", "-I", str(NET), "-c", str(REFERENCE / "stream_lab.c"),
         "-o", str(objects[-1])])
    if side == "ours":
        objects.append(folder / "stream_lab_ours.o")
        run([cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", "-DHALO_HALO2", "-I", str(NET), "-c",
             str(REFERENCE / "stream_lab_ours.c"), "-o", str(objects[-1])])
        linker = cc
    else:
        copy = folder / "kirk"
        folders = run(["python3", str(REFERENCE / "prepare_kirk.py"), str(kirk), str(copy)]).split()
        includes = ["-I" + str(REFERENCE / "shim")] + ["-I" + each for each in folders]
        flags = ["-std=c++17", "-O1", "-w", "-fshort-wchar", "-fsigned-char", "-fms-extensions",
                 "-include", str(REFERENCE / "shim/prefix.h")]
        sources = sorted((copy / "src").glob("*.cpp")) + sorted((copy / "streams").glob("*.cpp")) + [REFERENCE / "stubs.cpp"]
        for source in sources:
            if source.name == "network_session_codecs.cpp":
                continue
            objects.append(folder / (source.stem + ".o"))
            run([cxx, *flags, *includes, "-c", str(source), "-o", str(objects[-1])])
        objects.append(folder / "stream_lab_kirk.o")
        run([cxx, *flags, *includes, "-I", str(NET), "-I", str(REFERENCE), "-c", str(REFERENCE / "stream_lab_kirk.cpp"),
             "-o", str(objects[-1])])
        linker = cxx
    binary = folder / "stream_lab"
    run([linker, *map(str, objects), "-o", str(binary)])
    return {loss: run([str(binary), STREAM_ROUNDS, str(loss)]) for loss in (0, 10, 30)}


def test_streams_are_kirks_packet_for_packet(work):
    """Both streams, Kirk's and ours, through the same lossy, reordering wire:
    every packet's bytes, every delivery and loss, every message out the same."""
    kirk = kirk_tree()
    if kirk is None:
        pytest.skip("Kirk's decomp not found (kirk/ beside the game tree, or HALO_H2_KIRK)")
    theirs, ours = stream_lab_transcript(work, kirk, "kirk"), stream_lab_transcript(work, kirk, "ours")
    for loss in theirs:
        kirk_lines, our_lines = theirs[loss].splitlines(), ours[loss].splitlines()
        for number, (kirk_line, our_line) in enumerate(zip(kirk_lines, our_lines)):
            assert kirk_line == our_line, "loss %d%%, line %d: Kirk's %r, ours %r" % (loss, number + 1, kirk_line, our_line)
        assert len(kirk_lines) == len(our_lines), "loss %d%%: %d lines against %d" % (loss, len(kirk_lines), len(our_lines))
        summary = our_lines[-1]
        queued = sum(1 for line in our_lines if line.startswith("  queue "))
        delivered = sum(1 for line in our_lines if line.startswith("  message to "))
        # every message queued came out at the other end, in order, whatever was lost
        assert queued > 200 and delivered == queued, "loss %d%%: %d queued, %d out; %s" % (loss, queued, delivered, summary)
        assert " 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0" not in ours[loss]
        if loss:
            assert not re.search(r"packets \d+ and \d+ sent, 0 lost", summary), summary


HOST_TICKS, PEER_TICKS = 300, 240


def halo1_maps():
    """Halo 1's maps, which the shell wants before a window starts a title (HALO_H1_MAPS, or ~/halo-maps/maps)"""
    return Path(os.environ.get("HALO_H1_MAPS", str(Path.home() / "halo-maps" / "maps"))).expanduser()


LAB_PORTS = 16 * 8  # NETWORK_HALO2_LAB_MACHINE_COUNT machines of NETWORK_HALO2_LAB_PORTS_PER_MACHINE ports


def lab_base(salt=0):
    """a lab's first port: a random one of 20000 to 60000 in steps of 256
    whose whole window of UDP ports on 127.0.0.1 is free now. Other lab
    runs (other tests, other worktrees' suites) pick theirs the same way,
    and a window already taken made a machine fail to bind and play alone"""
    rng = random.Random(os.getpid() ^ time.time_ns() ^ salt)
    for _ in range(64):
        base = rng.randrange(20000, 60000, 256)
        sockets = []
        try:
            for port in range(base, base + LAB_PORTS):
                each = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                sockets.append(each)
                each.bind(("127.0.0.1", port))
            return base
        except OSError:
            continue
        finally:
            for each in sockets:
                each.close()
    raise RuntimeError("no free lab window of %d ports" % LAB_PORTS)


def lab_run(folder, machine, base, mode, ticks, loss=0, extra=None, window=False):
    """a lab machine; headless, or with window=True in a window of its own (a device for the menus)"""
    home, saves, data = folder / "home", folder / "saves", folder / "data"
    for each in (home, saves, data):
        each.mkdir(parents=True, exist_ok=True)
    (data / "maps_halo2_xbox").symlink_to(engine.MAPS, target_is_directory=True)
    if window:
        (data / "maps").symlink_to(halo1_maps(), target_is_directory=True)
    env = {
        "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
        "HOME": str(home),
        "HALO_SAVE_ROOT": str(saves),
        "HALO_DATA_ROOT": str(data),
        "HALO_CONFIG_PATH": str(saves / "config.toml"),
        "HALO_UPDATE_AUTO": "false",
        "HALO_CRASH_REPORTS": "no",
        "HALO_DISCORD_APPLICATION": "",
        "HALO_NET_ONLINE": "false",
        "HALO_NET_LIST_GAMES": "false",
        "HALO_NET_REPORT_GAMES": "false",
        "HALO_NET_BROWSER": "",
        "HALO_NET_MAPS_URL": "",
        "HALO_NET_ALLOW_UPNP": "false",
        "HALO_DEDICATED_PUBLIC": "false",
        "SDL_VIDEO_DRIVER": "dummy",
        "SDL_AUDIO_DRIVER": "dummy",
        "HALO_H2_ENGINE": "lockout",
        "HALO_H2_ENGINE_TICKS": str(ticks),
        "HALO_H2_NET": mode,
        "HALO_H2_NET_LAB": str(machine),
        "HALO_H2_NET_LAB_BASE": str(base),
        "HALO_H2_NET_NAME": "Lab %d" % machine,
        "HALO_H2_NET_PLAYERS": "2",
        "HALO_H2_NET_LAB_LOSS": str(loss),
    }
    if window:
        del env["SDL_VIDEO_DRIVER"]
        env.update({"HALO_WINDOW_SIZE": "960x540", "HALO_NO_AUDIO": "1", "HALO_EXIT_AFTER": "600",
                    "HALO_LOG_ROOT": str(saves / "logs")})
    env.update(extra or {})
    if os.environ.get("HALO_H2_NET_DEBUG"):
        env["HALO_H2_NET_DEBUG"] = os.environ["HALO_H2_NET_DEBUG"]
    if "LD_LIBRARY_PATH" in os.environ:
        env["LD_LIBRARY_PATH"] = os.environ["LD_LIBRARY_PATH"]
    log = open(folder / "run.log", "w")
    return subprocess.Popen([str(engine.binary())], env=env, stdout=log, stderr=subprocess.STDOUT), folder / "run.log"


@pytest.mark.parametrize("loss", [0, 15])
def test_lockout_session_on_the_lab(tmp_path, loss):
    """A host and a machine that joins it on the lab, the synchronous game's
    ticks on the channel; with loss, the lab loses that share of the packets
    that come in, and the channel's streams bring the messages all the same."""
    if not engine.binary().is_file():
        pytest.skip("no build")
    if not (engine.MAPS / "lockout.map").is_file():
        pytest.skip("no Halo 2 Xbox maps")
    base = lab_base()
    host, host_log = lab_run(tmp_path / "host", 1, base, "host", HOST_TICKS, loss)
    peer = None
    try:
        time.sleep(1.0)
        peer, peer_log = lab_run(tmp_path / "peer", 2, base, "join:192.0.2.1", PEER_TICKS, loss)
        for process in (peer, host):
            process.wait(timeout=120)
    finally:
        for process in (host, peer):
            if process and process.poll() is None:
                process.kill()
                process.wait()
    host_text, peer_text = host_log.read_text(errors="replace"), peer_log.read_text(errors="replace")
    report = "--- host\n%s\n--- peer\n%s" % (host_text[-3000:], peer_text[-3000:])
    assert host.returncode == 0 and peer.returncode == 0, report
    assert "halo2 net: hosting session" in host_text, report
    assert "halo2 net: 192.0.2.2:1001 joins as machine 1" in host_text, report
    assert re.search(r"halo2 net: membership \(\w+\): 2 members, 2 players", host_text), report
    assert re.search(r"halo2 net: channel to 192\.0\.2\.1:\d+ open", peer_text), report
    assert re.search(r"halo2 net: found session [0-9a-f]{16} at 192\.0\.2\.1:1001, 1 players", peer_text), report
    assert "halo2 net: joined session" in peer_text, report
    assert re.search(r"halo2 net: membership \(\w+\): 2 members, 2 players", peer_text), report
    assert re.search(r'player 1 "Lab 2" on machine 1', host_text), report
    assert re.search(r'player 0 "Lab 1" on machine 0', peer_text), report
    assert re.search(r"halo2 net: membership \(update\): 2 members, 2 players, version \d+", peer_text), report
    assert re.search(r'player 1 "Lab 2" on machine 1', peer_text), report
    assert "halo2 net: left the session" in peer_text, report
    assert "halo2 net: left, 0 members, 0 players" in peer_text, report
    assert "halo2 net: machine 1 (192.0.2.2:1001) leaves" in host_text, report
    assert re.search(r"halo2 net: membership \(leave\): 1 member, 1 player", host_text), report
    assert "halo2 engine: ran %d ticks" % HOST_TICKS in host_text, report
    assert "halo2 engine: ran %d ticks" % PEER_TICKS in peer_text, report
    # the synchronous game: both start at tick 0, the peer runs the host's ticks, and the state is the same tick for tick
    assert "halo2 net: the game starts at tick 0 with 2 machines" in host_text, report
    assert "halo2 net: the game starts at tick 0" in peer_text, report
    assert "OUT OF SYNC" not in peer_text, report
    states = {}
    for text, side in ((host_text, "host"), (peer_text, "peer")):
        for match in re.finditer(r"halo2 net: tick (\d+), game time (\d+), state ([0-9a-f]{8})", text):
            states.setdefault(side, {})[int(match.group(1))] = (int(match.group(2)), match.group(3))
    assert len(states.get("peer", {})) == PEER_TICKS and len(states.get("host", {})) == HOST_TICKS, report
    for tick in range(PEER_TICKS):
        assert states["peer"][tick] == states["host"][tick], "tick %d: host %s, peer %s" % (tick, states["host"][tick], states["peer"][tick])
        assert states["peer"][tick][0] == tick + 1
    assert len({state for _, state in states["host"].values()}) > 1, "the state never changed"
    if loss:
        # (the last acknowledgments can be lost with the leave that follows them)
        assert re.search(r"halo2 net: ticks: %d sent, 0 applied, 0 dropped, the peers' last acknowledged \d+" % HOST_TICKS, host_text), report
        lost = [int(n) for n in re.findall(r"halo2 net: the lab lost (\d+) packets", host_text + peer_text)]
        assert lost and sum(lost) > 0, report
    else:
        assert re.search(r"halo2 net: ticks: %d sent, 0 applied, 0 dropped, the peers' last acknowledged %d" % (HOST_TICKS, PEER_TICKS - 1),
                         host_text), report
    assert "halo2 net: ticks: 0 sent, %d applied, 0 dropped" % PEER_TICKS in peer_text, report


HOST_PATH = "20 0 0 0 0;80 0 0 1 0;60 1.5708 0 1 0.5;80 3.1416 0 0 -1"
PEER_PATH = "20 3.1416 0 0 0;60 3.1416 0 1 0;60 -1.5708 0 1 0;80 0 0 0.5 1"
PLAYERS_LINE = re.compile(r"halo2 net: tick (\d+), game time (\d+), state ([0-9a-f]{8}), players(.*)")


def positions(text):
    """each tick's line: (game time, state, {player: (x, y, z)})"""
    ticks = {}
    for match in PLAYERS_LINE.finditer(text):
        players = {int(p): tuple(map(float, xyz)) for p, *xyz in
                   re.findall(r" (\d+) at (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)", match.group(4))}
        ticks[int(match.group(1))] = (int(match.group(2)), match.group(3), players)
    return ticks


@pytest.mark.parametrize("loss", [0, 15])
def test_two_players_walk_on_the_lab(tmp_path, loss):
    """Two machines on the lab, a player on each with its own scripted input:
    the client sends its player's actions (synchronous-actions), the host puts
    every player's in its tick, and both machines run those ticks. Both bipeds
    walk, and the state (with every object's place) is the same tick for tick."""
    if not engine.binary().is_file():
        pytest.skip("no build")
    if not (engine.MAPS / "lockout.map").is_file():
        pytest.skip("no Halo 2 Xbox maps")
    base = lab_base(loss)
    # the game's id and seed choose the starting locations (K
    # player_choose_spawn_location); a session's are new each run, and from
    # some of Lockout's starts the scripted walk runs into a wall (with game
    # id 0xa the joiner's player moved 0.74 of the 1.0 below). The host's lab
    # leader fixes both (HALO_H2_NET_LAB_GAME_ID, HALO_H2_NET_LAB_SEED, lab
    # aids) at starts with room: the players walk about 8.6 and 3.4
    host, host_log = lab_run(tmp_path / "host", 1, base, "host", HOST_TICKS, loss,
                             {"HALO_H2_ENGINE_INPUT": HOST_PATH, "HALO_H2_NET_LAB_GAME_ID": "0", "HALO_H2_NET_LAB_SEED": "1"})
    peer = None
    try:
        time.sleep(1.0)
        peer, peer_log = lab_run(tmp_path / "peer", 2, base, "join:192.0.2.1", PEER_TICKS, loss, {"HALO_H2_ENGINE_INPUT": PEER_PATH})
        for process in (peer, host):
            process.wait(timeout=120)
    finally:
        for process in (host, peer):
            if process and process.poll() is None:
                process.kill()
                process.wait()
    host_text, peer_text = host_log.read_text(errors="replace"), peer_log.read_text(errors="replace")
    report = "--- host\n%s\n--- peer\n%s" % (host_text[-3000:], peer_text[-3000:])
    assert host.returncode == 0 and peer.returncode == 0, report
    assert "OUT OF SYNC" not in peer_text, report
    # the game's two players on both machines, each machine's own marked
    for text in (host_text, peer_text):
        assert re.search(r'halo2 net: game player 0: Lab 1, machine [0-9a-f]{12}, user 0', text), report
        assert re.search(r'halo2 net: game player 1: Lab 2, machine [0-9a-f]{12}, user 0', text), report
    assert re.search(r'game player 0: Lab 1, machine [0-9a-f]{12}, user 0 \(this machine\)', host_text), report
    assert re.search(r'game player 1: Lab 2, machine [0-9a-f]{12}, user 0 \(this machine\)', peer_text), report
    hosts, peers = positions(host_text), positions(peer_text)
    assert len(hosts) == HOST_TICKS and len(peers) == PEER_TICKS, report
    for tick in range(PEER_TICKS):
        assert peers[tick] == hosts[tick], "tick %d: host %s, peer %s" % (tick, hosts[tick], peers[tick])
    # both players have bipeds, and both walked (the peer's on the actions it sent)
    first = next(tick for tick in range(PEER_TICKS) if len(hosts[tick][2]) == 2)
    last = hosts[PEER_TICKS - 1][2]
    assert set(last) == {0, 1}, report
    for player in (0, 1):
        start, end = hosts[first][2][player], last[player]
        assert math.hypot(end[0] - start[0], end[1] - start[1]) > 1.0, (player, start, end)
    remote = re.search(r"halo2 net: ticks: %d sent, 0 applied, 0 dropped, the peers' last acknowledged \d+; (\d+) remote actions" % HOST_TICKS, host_text)
    assert remote and int(remote.group(1)) > PEER_TICKS // 2, report


HOST_FIRE = "40 1.5367 -0.6 0 0 0 0;60 1.5367 -0.6 0 0 0x10000 1;200 1.5367 -0.6 0 0 0 0"
PARTICLES_BORN = re.compile(r"halo2 particles: (\d+) born")


def test_particles_stay_off_the_synchronous_game(tmp_path):
    """The host fires the SMG and both machines play the shots' effects. The
    particles draw only from each machine's own seed (K g_random_seeds'
    local seed; HALO_H2_ENGINE_LOCAL_SEED, a test-only fixed seed, gives the
    two machines different ones), never from the shared seed, so the
    particles differ between the machines while the game's state stays the
    same tick for tick."""
    if not engine.binary().is_file():
        pytest.skip("no build")
    if not (engine.MAPS / "lockout.map").is_file():
        pytest.skip("no Halo 2 Xbox maps")
    base = lab_base(0x5A)
    trace = {"HALO_H2_ENGINE_PARTICLE_TRACE": "1"}
    host, host_log = lab_run(tmp_path / "host", 1, base, "host", HOST_TICKS, 0,
                             dict(trace, HALO_H2_ENGINE_INPUT=HOST_FIRE, HALO_H2_ENGINE_LOCAL_SEED="0x1111"))
    peer = None
    try:
        time.sleep(1.0)
        peer, peer_log = lab_run(tmp_path / "peer", 2, base, "join:192.0.2.1", PEER_TICKS, 0,
                                 dict(trace, HALO_H2_ENGINE_LOCAL_SEED="0x2222"))
        for process in (peer, host):
            process.wait(timeout=120)
    finally:
        for process in (host, peer):
            if process and process.poll() is None:
                process.kill()
                process.wait()
    host_text, peer_text = host_log.read_text(errors="replace"), peer_log.read_text(errors="replace")
    report = "--- host\n%s\n--- peer\n%s" % (host_text[-3000:], peer_text[-3000:])
    assert host.returncode == 0 and peer.returncode == 0, report
    assert "OUT OF SYNC" not in peer_text, report
    hosts, peers = positions(host_text), positions(peer_text)
    assert len(hosts) == HOST_TICKS and len(peers) == PEER_TICKS, report
    for tick in range(PEER_TICKS):
        assert peers[tick] == hosts[tick], "tick %d: host %s, peer %s" % (tick, hosts[tick], peers[tick])
    # both machines made particles for the host's shots, and their own seeds
    # put them in different places
    for text in (host_text, peer_text):
        born = PARTICLES_BORN.search(text)
        assert born and int(born.group(1)) > 0, report
    smoke = [[line.split("chupathingyce: ", 1)[-1] for line in text.splitlines() if "particles tick" in line and "muzzle_smoke" in line]
             for text in (host_text, peer_text)]
    assert smoke[0] and smoke[1] and smoke[0] != smoke[1], report


def test_a_third_machine_joins_and_leaves_mid_game(tmp_path):
    """Two machines play; a third joins the session while the game runs,
    waits in it (a machine that comes late gets no saved game yet), and
    leaves. The host's roster takes it in and lets it go, the other
    machine's roster follows the host's, and the game goes on, tick for
    tick the same on both players' machines."""
    if not engine.binary().is_file():
        pytest.skip("no build")
    if not (engine.MAPS / "lockout.map").is_file():
        pytest.skip("no Halo 2 Xbox maps")
    base = lab_base(3)
    host, host_log = lab_run(tmp_path / "host", 1, base, "host", HOST_TICKS)
    peer = third = None
    try:
        time.sleep(1.0)
        peer, peer_log = lab_run(tmp_path / "peer", 2, base, "join:192.0.2.1", PEER_TICKS)
        deadline = time.time() + 60
        while time.time() < deadline and "halo2 net: tick 30," not in host_log.read_text(errors="replace"):
            time.sleep(0.2)
        third, third_log = lab_run(tmp_path / "third", 3, base, "join:192.0.2.1", 30, extra={"HALO_H2_NET_WAIT": "2500"})
        for process in (third, peer, host):
            process.wait(timeout=120)
    finally:
        for process in (host, peer, third):
            if process and process.poll() is None:
                process.kill()
                process.wait()
    host_text, peer_text = host_log.read_text(errors="replace"), peer_log.read_text(errors="replace")
    third_text = third_log.read_text(errors="replace")
    report = "--- host\n%s\n--- peer\n%s\n--- third\n%s" % (host_text[-3000:], peer_text[-3000:], third_text[-3000:])
    # (the third machine never gets a game, so it ends as a machine whose game did not start: 1)
    assert host.returncode == 0 and peer.returncode == 0 and third.returncode == 1, report
    assert "halo2 net: the game starts at tick 0 with 2 machines" in host_text, report
    assert "halo2 net: 192.0.2.3:1001 joins as machine 2" in host_text, report
    assert re.search(r"halo2 net: membership \(\w+\): 3 members, 3 players", host_text), report
    assert "halo2 net: machine 2 (192.0.2.3:1001) leaves" in host_text, report
    assert re.search(r"halo2 net: membership \(leave\): 2 members, 2 players", host_text), report
    assert re.search(r"halo2 net: membership \(\w+\): 3 members, 3 players", peer_text), report
    assert re.search(r"halo2 net: membership \(leave\): 2 members, 2 players", peer_text), report
    assert re.search(r"halo2 net: found session [0-9a-f]{16} at 192\.0\.2\.1:1001, 2 players", third_text), report
    assert "halo2 net: joined session" in third_text, report
    assert re.search(r"halo2 net: membership \(\w+\): 3 members, 3 players", third_text), report
    assert "halo2 net: FAILED: the game did not start" in third_text, report
    assert "halo2 net: left the session" in third_text, report
    assert "OUT OF SYNC" not in peer_text, report
    assert "halo2 engine: ran %d ticks" % HOST_TICKS in host_text, report
    assert "halo2 engine: ran %d ticks" % PEER_TICKS in peer_text, report
    hosts, peers = positions(host_text), positions(peer_text)
    assert len(hosts) == HOST_TICKS and len(peers) == PEER_TICKS, report
    for tick in range(PEER_TICKS):
        assert peers[tick] == hosts[tick], "tick %d: host %s, peer %s" % (tick, hosts[tick], peers[tick])
    assert re.search(r"halo2 net: ticks: %d sent, 0 applied, 0 dropped, the peers' last acknowledged %d" % (HOST_TICKS, PEER_TICKS - 1),
                     host_text), report


THREE_HOST_TICKS, THREE_PEER_TICKS = 150, 300


def lab_three(tmp_path, seed, host_extra=None):
    """a host and two machines that join it, all three in the game (the host's run shorter)"""
    base = lab_base(seed)
    three = {"HALO_H2_NET_PLAYERS": "3"}
    runs = {}
    runs["host"] = lab_run(tmp_path / "host", 1, base, "host", THREE_HOST_TICKS,
                           extra=dict(three, HALO_H2_ENGINE_INPUT=HOST_PATH, **(host_extra or {})))
    time.sleep(1.0)
    runs["second"] = lab_run(tmp_path / "second", 2, base, "join:192.0.2.1", THREE_PEER_TICKS,
                             extra=dict(three, HALO_H2_ENGINE_INPUT=PEER_PATH))
    time.sleep(0.5)
    runs["third"] = lab_run(tmp_path / "third", 3, base, "join:192.0.2.1", THREE_PEER_TICKS,
                            extra=dict(three, HALO_H2_ENGINE_INPUT=HOST_PATH))
    return runs


def lab_finish(runs, timeout=180):
    try:
        for process, _ in runs.values():
            process.wait(timeout=timeout)
    finally:
        for process, _ in runs.values():
            if process.poll() is None:
                process.kill()
                process.wait()
    texts = {name: log.read_text(errors="replace") for name, (_, log) in runs.items()}
    report = "\n".join("--- %s\n%s" % (name, text[-3000:]) for name, text in texts.items())
    return texts, report


def new_host_of(texts, report):
    """the machine the two others follow once the first host is gone: (its name, the other's)"""
    taken = [name for name in ("second", "third") if "halo2 net: this machine takes the game over at tick" in texts[name]]
    assert len(taken) == 1, report
    return taken[0], "third" if taken[0] == "second" else "second"


def test_the_host_leaves_and_a_peer_takes_over(tmp_path):
    """Three machines play; the host's run ends first. It hands the session
    over (Kirk's handoff: it proposes the best peer, the peers agree, the
    successor takes over and the other peer confirms it), the new host goes
    on with the game from the ticks it has, and the two machines left run
    the same ticks to the end, tick for tick the same state."""
    if not engine.binary().is_file():
        pytest.skip("no build")
    if not (engine.MAPS / "lockout.map").is_file():
        pytest.skip("no Halo 2 Xbox maps")
    # (the host's last tick is its own leaving: the game goes on)
    texts, report = lab_finish(lab_three(tmp_path, 5, {"HALO_H2_NET_GAME_END": "leave"}))
    host, second, third = texts["host"], texts["second"], texts["third"]
    assert "halo2 net: the game starts at tick 0 with 3 machines" in host, report
    # the host hands over: to machine 1 (K network_session_member_is_better_host: all equal, the first candidate)
    assert "halo2 net: session hosting -> host handoff" in host, report
    assert re.search(r"halo2 net: session host handoff -> (established|leaving)", host), report
    assert "halo2 net: handed off" in host, report
    assert "halo2 net: session established -> host transition" in second, report
    # (in-game, the new host looks for a better one first: K network_session_handle_host_transition's
    # become_host with the in-game mode)
    assert re.search(r"halo2 net: session host transition -> (hosting|host handoff)", second), report
    assert "halo2 net: the host is machine 1 (192.0.2.2:1001), this machine" in second, report
    assert "halo2 net: the host is machine 1 (192.0.2.2:1001)" in third, report
    new, other = new_host_of(texts, report)
    assert new == "second", report
    assert re.search(r"halo2 net: the new host goes on at tick %d; this machine has the ticks to %d" %
                     (THREE_HOST_TICKS, THREE_HOST_TICKS - 1), texts[other]), report
    assert re.search(r"halo2 net: machine \d+ goes on from tick %d \(0 sent again\)" % THREE_HOST_TICKS, texts[new]), report
    for name in ("second", "third"):
        assert "OUT OF SYNC" not in texts[name], report
        assert "halo2 engine: ran %d ticks" % THREE_PEER_TICKS in texts[name], report
    assert "halo2 engine: ran %d ticks" % THREE_HOST_TICKS in host, report
    runs = {name: positions(text) for name, text in texts.items()}
    assert len(runs["host"]) == THREE_HOST_TICKS, report
    assert len(runs["second"]) == THREE_PEER_TICKS and len(runs["third"]) == THREE_PEER_TICKS, report
    for tick in range(THREE_PEER_TICKS):
        assert runs["second"][tick] == runs["third"][tick], "tick %d: %s, %s" % (tick, runs["second"][tick], runs["third"][tick])
        if tick < THREE_HOST_TICKS:
            assert runs["host"][tick] == runs["second"][tick], "tick %d: host %s, %s" % (tick, runs["host"][tick], runs["second"][tick])
    # the game changes after the handoff, and the first host's player stops (its machine left the game)
    assert len({runs["second"][tick][1] for tick in range(THREE_HOST_TICKS, THREE_PEER_TICKS)}) > 1, report


def test_a_lost_host_is_replaced_by_election(tmp_path):
    """Three machines play; the host's process is killed mid-game. The two
    machines left lose its channel and elect a host (Kirk's election: each
    proposes itself, the better proposal wins, the winner takes over once
    the votes are in and stable), and the game goes on between them."""
    if not engine.binary().is_file():
        pytest.skip("no build")
    if not (engine.MAPS / "lockout.map").is_file():
        pytest.skip("no Halo 2 Xbox maps")
    runs = lab_three(tmp_path, 7, {"HALO_H2_ENGINE_TICKS": str(THREE_PEER_TICKS)})
    host_process, host_log = runs["host"]
    deadline = time.time() + 90
    while time.time() < deadline and "halo2 net: tick 100," not in host_log.read_text(errors="replace"):
        time.sleep(0.05)
    host_process.kill()
    texts, report = lab_finish(runs, timeout=240)
    host, second, third = texts["host"], texts["second"], texts["third"]
    assert "halo2 net: the game starts at tick 0 with 3 machines" in host, report
    killed_at = max(int(n) for n in re.findall(r"halo2 net: tick (\d+),", host))
    for name in ("second", "third"):
        assert "halo2 net: session established -> election" in texts[name], report
    new, other = new_host_of(texts, report)
    assert "halo2 net: session election -> host transition" in texts[new], report
    assert "halo2 net: session election -> established" in texts[other], report
    # Kirk's choice between two equal proposals: the lower roster index
    assert new == "second", report
    assert "halo2 net: the host is machine 1 (192.0.2.2:1001), this machine" in texts[new], report
    assert "halo2 net: the host is machine 1 (192.0.2.2:1001)" in texts[other], report
    for name in ("second", "third"):
        assert "OUT OF SYNC" not in texts[name], report
        assert "halo2 engine: ran %d ticks" % THREE_PEER_TICKS in texts[name], report
    runs = {name: positions(text) for name, text in texts.items()}
    assert len(runs["second"]) == THREE_PEER_TICKS and len(runs["third"]) == THREE_PEER_TICKS, report
    for tick in range(THREE_PEER_TICKS):
        assert runs["second"][tick] == runs["third"][tick], "tick %d: %s, %s" % (tick, runs["second"][tick], runs["third"][tick])
        if tick <= killed_at and tick in runs["host"]:
            assert runs["host"][tick] == runs["second"][tick], "tick %d: host %s, %s" % (tick, runs["host"][tick], runs["second"][tick])


MODES_HOST_TICKS, MODES_PEER_TICKS = 120, 400


def in_order(text, lines):
    """each line in the text, after the one before it"""
    at = 0
    for line in lines:
        found = text.find(line, at)
        if found < 0:
            return line
        at = found + len(line)
    return None


def test_the_game_starts_and_ends_through_the_modes(tmp_path):
    """The game goes through Kirk's session modes: in the lobby the leader
    counts down, at zero the host sets start-game, builds the game's roster
    and sets in-game, every machine launches the game and acknowledges each
    mode; at the game's end the host sets post-game, and the peer ends its
    game there, after the host's last tick."""
    if not engine.binary().is_file():
        pytest.skip("no build")
    if not (engine.MAPS / "lockout.map").is_file():
        pytest.skip("no Halo 2 Xbox maps")
    base = lab_base(11)
    runs = {"host": lab_run(tmp_path / "host", 1, base, "host", MODES_HOST_TICKS)}
    time.sleep(1.0)
    runs["peer"] = lab_run(tmp_path / "peer", 2, base, "join:192.0.2.1", MODES_PEER_TICKS)
    texts, report = lab_finish(runs, timeout=120)
    host, peer = texts["host"], texts["peer"]
    assert runs["host"][0].returncode == 0, report
    missing = in_order(host, [
        "halo2 net: session manager none -> pre-game",
        "halo2 net: the game starts in 3",
        "halo2 net: the game starts in 2",
        "halo2 net: the game starts in 1",
        "halo2 net: session mode start-game",
        "halo2 net: session manager pre-game -> start-game",
        "halo2 net: session manager start-game -> in-game",
        "halo2 net: game ",
        "halo2 net: the game starts at tick 0 with 2 machines",
        "halo2 net: every machine acknowledged mode in-game",
        "halo2 net: session manager in-game -> post-game",
        "halo2 net: every machine acknowledged mode post-game",
    ])
    assert missing is None, "host: %s\n%s" % (missing, report)
    missing = in_order(peer, [
        "halo2 net: session manager none -> pre-game",
        "halo2 net: the game starts in 3",
        "halo2 net: session manager pre-game -> start-game",
        "halo2 net: session manager start-game -> in-game",
        "halo2 net: game ",
        "halo2 net: session manager in-game -> post-game",
        "halo2 net: the game ended after tick %d" % (MODES_HOST_TICKS - 1),
    ])
    assert missing is None, "peer: %s\n%s" % (missing, report)
    # both play the same game (its id in the host's start-game settings)
    ids = [re.search(r"halo2 net: game ([0-9a-f]{16}) launched with 2 players", text) for text in (host, peer)]
    assert ids[0] and ids[1] and ids[0].group(1) == ids[1].group(1), report
    # and with the same seed, the host's new one (K network_session_host_prepare_game), not the session's first
    seeds = [re.search(r"halo2 net: the game's seed ([0-9a-f]{8})", text) for text in (host, peer)]
    assert seeds[0] and seeds[1] and seeds[0].group(1) == seeds[1].group(1), report
    assert seeds[0].group(1) != "deadbeef", report
    assert "OUT OF SYNC" not in peer, report
    hosts, peers = positions(host), positions(peer)
    assert len(hosts) == MODES_HOST_TICKS and len(peers) == MODES_HOST_TICKS, report
    for tick in range(MODES_HOST_TICKS):
        assert peers[tick] == hosts[tick], "tick %d: host %s, peer %s" % (tick, hosts[tick], peers[tick])


def test_the_lobbys_start_begins_the_countdown(tmp_path):
    """The host waits in the System Link lobby on the main menu's map, in a
    window: the lobby's screen opens once the party is in its lobby, and the
    leader's A on its Start button asks for Kirk's countdown (ten seconds);
    A during the countdown takes a second off. At zero the game starts through
    the session's modes on the lobby's default game (Kirk's first multiplayer
    map, Ivory Tower, and Slayer), and the peer (headless, no lab leader on
    either side) plays the host's ticks there."""
    if not engine.binary().is_file():
        pytest.skip("no build")
    if not all((engine.MAPS / name).is_file() for name in ("lockout.map", "mainmenu.map", "cyclotron.map")):
        pytest.skip("no Halo 2 Xbox maps")
    if not halo1_maps().is_dir():
        pytest.skip("no Halo 1 maps folder (HALO_H1_MAPS)")
    base = lab_base(23)
    runs = {"host": lab_run(tmp_path / "host", 1, base, "host", MODES_HOST_TICKS, window=True,
                            extra={"HALO_H2_NET_LOBBY": "mainmenu", "HALO_H2_ENGINE_MENU_INPUT": LOBBY_PRESSES,
                                   "HALO_H2_ENGINE_MENU_LOG": "140"})}
    time.sleep(1.0)
    runs["peer"] = lab_run(tmp_path / "peer", 2, base, "join:192.0.2.1", MODES_PEER_TICKS)
    texts, report = lab_finish(runs, timeout=150)
    host, peer = texts["host"], texts["peer"]
    if "nothing to draw with" in host:
        pytest.skip("no device for the lobby's screen")
    # (the peer's run ends with the host's game, before its own tick count: as in the modes' test)
    assert runs["host"][0].returncode == 0, report
    missing = in_order(host, [
        "halo2 engine: the lobby on d:\\maps_halo2_xbox\\mainmenu.map",
        "halo2 net: session manager none -> pre-game",
        "halo2 engine: the lobby opens",
        "halo2 engine: lobby start: the countdown asked for",
        "halo2 net: the game starts in 10",
        "halo2 engine: lobby start: a second less asked for",
        "halo2 net: the game starts in 3",
        "halo2 net: session mode start-game",
        "halo2 net: session manager start-game -> in-game",
        "halo2 net: the game starts at tick 0 with 2 machines",
        "halo2 engine: left the lobby after ",
        "halo2 engine: the session's map 10, scenarios\\multi\\cyclotron\\cyclotron: d:\\maps_halo2_xbox\\cyclotron.map",
        "halo2 engine: cyclotron loaded",
    ])
    assert missing is None, "host: %s\n%s" % (missing, report)
    assert "halo2 engine: the session's map 10" in peer and "halo2 engine: cyclotron loaded" in peer, report
    # the lobby's screen (14) in the menu window, with its two buttons from the definition
    assert "halo2 engine: menus at frame 140: screen 14, submenu -1" in host, report
    assert "text START GAME" in host and "text GAME SETUP" in host, report
    assert "halo2 engine: lobby shows 10" in host and "halo2 engine: lobby shows 0" in host, report
    # no lab leader: nothing counted down before the press
    assert host.find("halo2 net: the game starts in") > host.find("halo2 engine: lobby start: the countdown asked for"), report
    missing = in_order(peer, [
        "halo2 net: the game starts in 10",
        "halo2 net: session manager pre-game -> start-game",
        "halo2 net: session manager start-game -> in-game",
        "halo2 net: the game ended after tick %d" % (MODES_HOST_TICKS - 1),
    ])
    assert missing is None, "peer: %s\n%s" % (missing, report)
    seeds = [re.search(r"halo2 net: the game's seed ([0-9a-f]{8})", text) for text in (host, peer)]
    assert seeds[0] and seeds[1] and seeds[0].group(1) == seeds[1].group(1), report
    assert "OUT OF SYNC" not in peer, report
    hosts, peers = positions(host), positions(peer)
    assert len(hosts) == MODES_HOST_TICKS and len(peers) == MODES_HOST_TICKS, report
    for tick in range(MODES_HOST_TICKS):
        assert peers[tick] == hosts[tick], "tick %d: host %s, peer %s" % (tick, hosts[tick], peers[tick])


# the host's presses on controller 0 at drawn frames (33 ms each): A on the
# lobby's Start button once the peer is in, then A twice during the countdown
LOBBY_PRESSES = "150:a,200:a,230:a"


# The way to the lobby through the menus (HALO_H2_NET=menu), on controller 0
# at drawn frames: Start on Press Start, A on the profile screen's new
# profile (Halo0001), down three times to System Link on the main menu and A,
# A on the System Link sign-in; then on the squad browser the host chooses
# Create New Game and the peer, once the host's game is listed under it, goes
# down to it and joins. The host's A on the lobby's Start begins the countdown.
MENU_PATH_PRESSES = "140:start,180:a,260:down,270:down,280:down,300:a,340:a"
MENU_HOST_PRESSES = MENU_PATH_PRESSES + ",390:a,660:a"
MENU_PEER_PRESSES = MENU_PATH_PRESSES + ",540:down,560:a"


def test_the_menus_reach_the_lobby_and_a_second_machine_joins(tmp_path):
    """Both machines go from Press Start through the profile, the main menu,
    System Link and its sign-in to the squad browser (Kirk's screens, in a
    window each). The host creates a new game and its lobby opens with
    Kirk's default game (the first multiplayer map here, Ivory Tower, and
    Slayer's defaults); the peer's browser lists the host's game, the peer
    joins it from there and its lobby opens too, showing the same game. The
    host's Start then counts down and the game starts through the session's
    modes on that map, every tick the same on both."""
    if not engine.binary().is_file():
        pytest.skip("no build")
    if not all((engine.MAPS / name).is_file() for name in ("lockout.map", "mainmenu.map", "cyclotron.map")):
        pytest.skip("no Halo 2 Xbox maps")
    if not halo1_maps().is_dir():
        pytest.skip("no Halo 1 maps folder (HALO_H1_MAPS)")
    base = lab_base(29)
    runs = {"host": lab_run(tmp_path / "host", 1, base, "menu", MODES_HOST_TICKS, window=True,
                            extra={"HALO_H2_ENGINE_MENU_INPUT": MENU_HOST_PRESSES, "HALO_H2_ENGINE_MENU_LOG": "640",
                                   "HALO_H2_NET_WAIT": "60000"})}
    runs["peer"] = lab_run(tmp_path / "peer", 2, base, "menu", MODES_PEER_TICKS, window=True,
                           extra={"HALO_H2_ENGINE_MENU_INPUT": MENU_PEER_PRESSES, "HALO_H2_ENGINE_MENU_LOG": "530",
                                  "HALO_H2_NET_WAIT": "60000"})
    texts, report = lab_finish(runs, timeout=200)
    host, peer = texts["host"], texts["peer"]
    if "nothing to draw with" in host or "nothing to draw with" in peer:
        pytest.skip("no device for the menus")
    assert runs["host"][0].returncode == 0, report
    path = [
        "halo2 net: the network is up, no party yet",
        "halo2 engine: the lobby on d:\\maps_halo2_xbox\\mainmenu.map",
        "halo2 engine: screen 9 opens in window 1",
        "halo2 engine: screen 10 opens in window 2",
        "halo2 engine: profile Halo0001 made and signed in on controller 0",
        "halo2 engine: screen 6 opens in window 1",
        "halo2 engine: main menu: system link",
        "halo2 engine: screen 30 opens in window 1",
        "halo2 net: the browser's search is on",
        "halo2 engine: screen 13 opens in window 1",
    ]
    missing = in_order(host, path + [
        "halo2 engine: browser: create a new game",
        "halo2 net: hosting session",
        "halo2 net: session manager none -> pre-game",
        "halo2 engine: screen 14 opens in window 1",
        # the lobby's default game (K session_lobby_restore_custom_game): the first multiplayer map and Slayer
        "halo2 net: the party's map is 10 (scenarios\\multi\\cyclotron\\cyclotron)",
        "halo2 net: the party's game type is 2, teams off",
        "halo2 engine: the lobby's game: Slayer on Ivory Tower",
        "halo2 engine: lobby start: the countdown asked for",
        "halo2 net: the game starts in 10",
        "halo2 net: session manager start-game -> in-game",
        "halo2 net: the game starts at tick 0 with 2 machines",
        "halo2 engine: left the lobby after ",
        "halo2 engine: the session's map 10, scenarios\\multi\\cyclotron\\cyclotron: d:\\maps_halo2_xbox\\cyclotron.map",
        "halo2 engine: the session's game type 2, teams off",
        "halo2 engine: cyclotron loaded",
    ])
    assert missing is None, "host: %s\n%s" % (missing, report)
    missing = in_order(peer, path + [
        "halo2 engine: browser: join ",
        "halo2 net: joining the session the browser chose, 1 players",
        "halo2 engine: screen 14 opens in window 1",
        "halo2 net: joined session",
        # a member sees the leader's game
        "halo2 engine: the lobby's game: Slayer on Ivory Tower",
        "halo2 net: the game starts in 10",
        "halo2 net: session manager start-game -> in-game",
        "halo2 engine: the session's map 10, scenarios\\multi\\cyclotron\\cyclotron: d:\\maps_halo2_xbox\\cyclotron.map",
        "halo2 engine: cyclotron loaded",
        "halo2 net: the game ended after tick %d" % (MODES_HOST_TICKS - 1),
    ])
    assert missing is None, "peer: %s\n%s" % (missing, report)
    # the peer's browser at frame 530: Create New Game, then the host's game under its profile's name
    assert "halo2 engine: menus at frame 530: screen 13, submenu -1" in peer, report
    browser = peer[peer.find("halo2 engine: menus at frame 530"):]
    assert "text Create New Game" in browser and "text Halo0001" in browser, report
    # the host's lobby at frame 640, before its Start: both players in its list
    assert "halo2 engine: menus at frame 640: screen 14, submenu -1" in host, report
    # the peer asked for Halo0001 too: the host gave it another name from the multiplayer globals' list
    taken = re.search(r"halo2 net: player 1's name is taken: (\S.*) instead", host)
    assert taken and taken.group(1) != "Halo0001", report
    assert "halo2 engine: the lobby lists 2 players: Halo0001, %s" % taken.group(1) in host, report
    assert "halo2 engine: the lobby lists 2 players: Halo0001, %s" % taken.group(1) in peer, report
    assert "halo2 engine: the lobby's status: Waiting for you to start the game" in host, report
    assert "halo2 engine: the lobby's help: " in peer, report
    assert "text Halo0001" in host[host.find("halo2 engine: menus at frame 640"):], report
    seeds = [re.search(r"halo2 net: the game's seed ([0-9a-f]{8})", text) for text in (host, peer)]
    assert seeds[0] and seeds[1] and seeds[0].group(1) == seeds[1].group(1), report
    assert "OUT OF SYNC" not in peer, report
    hosts, peers = positions(host), positions(peer)
    assert len(hosts) == MODES_HOST_TICKS and len(peers) == MODES_HOST_TICKS, report
    for tick in range(MODES_HOST_TICKS):
        assert peers[tick] == hosts[tick], "tick %d: host %s, peer %s" % (tick, hosts[tick], peers[tick])


# The host's Game Setup on controller 0: GAME SETUP (right of START), Change
# Map, eight rows down to Coagulation and A; GAME SETUP again, Change Rules,
# Slayer's variants, Team Slayer (the second) and A; then left to START.
MENU_SETUP_HOST_PRESSES = MENU_PATH_PRESSES + (",390:a,450:right,470:a,520:a," +
                                               ",".join("%d:down" % frame for frame in range(560, 640, 10)) +
                                               ",660:a,720:a,770:down,780:a,830:a,880:down,900:a,960:left,980:a")


def test_game_setup_changes_the_map_and_the_variant(tmp_path):
    """The party's leader opens Game Setup from the lobby (Kirk's squad
    settings in the submenu window), picks Coagulation from the map list and
    Team Slayer from Slayer's built-in variants (the game variant settings
    tag's presets). The member's lobby shows each change; both machines
    launch Coagulation with the teams on, every tick the same."""
    if not engine.binary().is_file():
        pytest.skip("no build")
    if not all((engine.MAPS / name).is_file() for name in ("lockout.map", "mainmenu.map", "coagulation.map")):
        pytest.skip("no Halo 2 Xbox maps")
    if not halo1_maps().is_dir():
        pytest.skip("no Halo 1 maps folder (HALO_H1_MAPS)")
    base = lab_base(61)
    runs = {"host": lab_run(tmp_path / "host", 1, base, "menu", MODES_HOST_TICKS, window=True,
                            extra={"HALO_H2_ENGINE_MENU_INPUT": MENU_SETUP_HOST_PRESSES, "HALO_H2_ENGINE_MENU_LOG": "650",
                                   "HALO_H2_NET_WAIT": "60000"})}
    runs["peer"] = lab_run(tmp_path / "peer", 2, base, "menu", MODES_PEER_TICKS, window=True,
                           extra={"HALO_H2_ENGINE_MENU_INPUT": MENU_PEER_PRESSES, "HALO_H2_NET_WAIT": "60000"})
    texts, report = lab_finish(runs, timeout=240)
    host, peer = texts["host"], texts["peer"]
    if "nothing to draw with" in host or "nothing to draw with" in peer:
        pytest.skip("no device for the menus")
    assert runs["host"][0].returncode == 0, report
    missing = in_order(host, [
        "halo2 engine: the lobby's game: Slayer on Ivory Tower",
        "halo2 engine: game setup opens",
        "halo2 engine: game setup screen 23 lists 4: 0, 1, 4, 6",
        "halo2 engine: screen 23 opens in window 2",
        "halo2 engine: game setup screen 206 lists 11: Lockout, Ascension, Midship, Ivory Tower, Beaver Creek, "
        "Burial Mounds, Colossus, Zanzibar, Coagulation, Headlong, Waterworks",
        "halo2 engine: game setup screen 206 focus: Coagulation",
        "halo2 net: the party's map is 110 (scenarios\\multi\\halo\\coagulation\\coagulation)",
        "halo2 engine: game setup: map 110 asked for",
        "halo2 engine: the lobby's game: Slayer on Coagulation",
        "halo2 engine: game setup screen 207 lists 7: 0, 1, 3, 4, 6, 7, 8",
        "halo2 engine: game setup screen 208 lists 9: Slayer ",
        "halo2 engine: game setup screen 208 focus: Team Slayer ",
        "halo2 net: the party's game type is 2, teams on",
        "halo2 engine: game setup: variant asked for: Team Slayer ",
        "halo2 engine: the lobby's game: Team Slayer ",
        "halo2 engine: lobby start: the countdown asked for",
        "halo2 net: the game starts at tick 0 with 2 machines",
        "halo2 engine: the session's map 110, scenarios\\multi\\halo\\coagulation\\coagulation: "
        "d:\\maps_halo2_xbox\\coagulation.map",
        "halo2 engine: the session's game type 2, teams on",
        "halo2 engine: coagulation loaded",
    ])
    assert missing is None, "host: %s\n%s" % (missing, report)
    # the map list at frame 650: Coagulation's picture and description on the screen
    assert "halo2 engine: menus at frame 650: screen 14, submenu 206" in host, report
    missing = in_order(peer, [
        "halo2 net: joined session",
        "halo2 engine: the lobby's game: Slayer on Ivory Tower",
        "halo2 engine: the lobby's game: Slayer on Coagulation",
        "halo2 engine: the lobby's game: Team Slayer ",
        "halo2 net: session manager start-game -> in-game",
        "halo2 engine: the session's game type 2, teams on",
        "halo2 engine: coagulation loaded",
        "halo2 net: the game ended after tick %d" % (MODES_HOST_TICKS - 1),
    ])
    assert missing is None, "peer: %s\n%s" % (missing, report)
    assert "OUT OF SYNC" not in peer, report
    hosts, peers = positions(host), positions(peer)
    assert len(hosts) == MODES_HOST_TICKS and len(peers) == MODES_HOST_TICKS, report
    for tick in range(MODES_HOST_TICKS):
        assert peers[tick] == hosts[tick], "tick %d: host %s, peer %s" % (tick, hosts[tick], peers[tick])


# The host sets up Team Slayer on Coagulation and waits; the member opens
# the lobby's team choice with X, moves it to the next team and confirms.
MENU_TEAMS_HOST_PRESSES = MENU_SETUP_HOST_PRESSES.replace(",980:a", ",1040:a")
MENU_TEAMS_PEER_PRESSES = MENU_PEER_PRESSES + ",930:x,945:right,960:a"


def test_lobby_teams_carry_into_team_slayer(tmp_path):
    """Kirk's lobby team rules: in Team Slayer every player starts on the
    first team (the slot's team 0, clamped by the host's
    update_player_properties), and the list shows each team's color. The
    member picks the second team with X, right and A; the host takes the
    request, and both machines start Team Slayer with player 0 on team 0
    and player 1 on team 1, their units too, every tick the same."""
    if not engine.binary().is_file():
        pytest.skip("no build")
    if not all((engine.MAPS / name).is_file() for name in ("lockout.map", "mainmenu.map", "coagulation.map")):
        pytest.skip("no Halo 2 Xbox maps")
    if not halo1_maps().is_dir():
        pytest.skip("no Halo 1 maps folder (HALO_H1_MAPS)")
    base = lab_base(67)
    runs = {"host": lab_run(tmp_path / "host", 1, base, "menu", MODES_HOST_TICKS, window=True,
                            extra={"HALO_H2_ENGINE_MENU_INPUT": MENU_TEAMS_HOST_PRESSES, "HALO_H2_NET_WAIT": "60000"})}
    runs["peer"] = lab_run(tmp_path / "peer", 2, base, "menu", MODES_PEER_TICKS, window=True,
                           extra={"HALO_H2_ENGINE_MENU_INPUT": MENU_TEAMS_PEER_PRESSES, "HALO_H2_NET_WAIT": "60000"})
    texts, report = lab_finish(runs, timeout=240)
    host, peer = texts["host"], texts["peer"]
    if "nothing to draw with" in host or "nothing to draw with" in peer:
        pytest.skip("no device for the menus")
    assert runs["host"][0].returncode == 0, report
    missing = in_order(peer, [
        "halo2 net: joined session",
        "halo2 engine: the lobby's game: Team Slayer ",
        "(team 0), ",
        "halo2 engine: lobby: the team choice opens at 0",
        "halo2 engine: lobby: the team choice moves to 1",
        "halo2 net: this machine's player asks for team 1",
        "halo2 net: session manager start-game -> in-game",
        "halo2 engine: the session's game type 2, teams on",
        "halo2 engine: coagulation loaded",
    ])
    assert missing is None, "peer: %s\n%s" % (missing, report)
    missing = in_order(host, [
        "halo2 net: the party's game type is 2, teams on",
        "(team 0), ",
        "halo2 net: the game starts at tick 0 with 2 machines",
        "halo2 engine: the session's game type 2, teams on",
        "halo2 engine: coagulation loaded",
    ])
    assert missing is None, "host: %s\n%s" % (missing, report)
    for name, text in (("host", host), ("peer", peer)):
        lists = [line for line in text.splitlines() if "halo2 engine: the lobby lists 2 players" in line]
        assert lists and re.search(r"\(team 0\), .+ \(team 1\)$", lists[-1]), (name, lists)
        ends = re.findall(r"halo2 engine: end: player ec7(\d)000\d: .*?, team (-?\d+),", text)
        units = re.findall(r"halo2 engine: end: player ec7(\d)000\d's unit: controlled by \w+, team (-?\d+),", text)
        assert ends == [("0", "0"), ("1", "1")] and units == [("0", "0"), ("1", "1")], (name, ends, units)
    assert "OUT OF SYNC" not in peer, report
    hosts, peers = positions(host), positions(peer)
    assert len(hosts) == MODES_HOST_TICKS and len(peers) == MODES_HOST_TICKS, report
    for tick in range(MODES_HOST_TICKS):
        assert peers[tick] == hosts[tick], "tick %d: host %s, peer %s" % (tick, hosts[tick], peers[tick])


# The peer joins, leaves from its lobby with B, goes back to its browser and
# joins again before the host's Start.
MENU_REJOIN_HOST_PRESSES = MENU_PATH_PRESSES + ",390:a,900:a"
MENU_REJOIN_PEER_PRESSES = MENU_PATH_PRESSES + ",540:down,560:a,640:b,720:down,740:a"


def test_a_player_leaves_the_lobby_with_b_and_joins_again(tmp_path):
    """The peer joins the host's game from its browser, and both lobbies
    list two players. B in the peer's lobby leaves the party (Kirk's
    session_lobby_back_pressed): the host's list goes down to one player,
    and the peer's lobby goes back to the squad browser. The peer joins
    again from there, and the game the host starts plays on both machines."""
    if not engine.binary().is_file():
        pytest.skip("no build")
    if not all((engine.MAPS / name).is_file() for name in ("lockout.map", "mainmenu.map", "cyclotron.map")):
        pytest.skip("no Halo 2 Xbox maps")
    if not halo1_maps().is_dir():
        pytest.skip("no Halo 1 maps folder (HALO_H1_MAPS)")
    base = lab_base(31)
    runs = {"host": lab_run(tmp_path / "host", 1, base, "menu", MODES_HOST_TICKS, window=True,
                            extra={"HALO_H2_ENGINE_MENU_INPUT": MENU_REJOIN_HOST_PRESSES,
                                   "HALO_H2_NET_WAIT": "60000"})}
    runs["peer"] = lab_run(tmp_path / "peer", 2, base, "menu", MODES_PEER_TICKS, window=True,
                           extra={"HALO_H2_ENGINE_MENU_INPUT": MENU_REJOIN_PEER_PRESSES,
                                  "HALO_H2_NET_WAIT": "60000"})
    texts, report = lab_finish(runs, timeout=200)
    host, peer = texts["host"], texts["peer"]
    if "nothing to draw with" in host or "nothing to draw with" in peer:
        pytest.skip("no device for the menus")
    assert runs["host"][0].returncode == 0, report
    missing = in_order(host, [
        "halo2 engine: the lobby lists 1 player: Halo0001",
        "halo2 engine: the lobby lists 2 players: Halo0001, ",
        "halo2 net: machine 1 (192.0.2.2:1001) leaves",
        "halo2 engine: the lobby lists 1 player: Halo0001",
        "halo2 engine: the lobby lists 2 players: Halo0001, ",
        "halo2 engine: lobby start: the countdown asked for",
        "halo2 net: the game starts at tick 0 with 2 machines",
    ])
    assert missing is None, "host: %s\n%s" % (missing, report)
    missing = in_order(peer, [
        "halo2 engine: browser: join ",
        "halo2 engine: screen 14 opens in window 1",
        "halo2 engine: the lobby lists 2 players: Halo0001, ",
        "halo2 engine: lobby: leave (a member, 2 machines)",
        "halo2 net: leaving the party from the lobby",
        "halo2 engine: no party: the lobby goes back to the squad browser",
        "halo2 net: no party: back in the menus (left)",
        "halo2 engine: screen 13 opens in window 1",
        "halo2 engine: browser: join ",
        "halo2 engine: screen 14 opens in window 1",
        "halo2 engine: the lobby lists 2 players: Halo0001, ",
        "halo2 net: the game starts in 10",
        "halo2 net: the game ended after tick %d" % (MODES_HOST_TICKS - 1),
    ])
    assert missing is None, "peer: %s\n%s" % (missing, report)
    assert "OUT OF SYNC" not in peer, report
    hosts, peers = positions(host), positions(peer)
    assert len(hosts) == MODES_HOST_TICKS and len(peers) == MODES_HOST_TICKS, report
    for tick in range(MODES_HOST_TICKS):
        assert peers[tick] == hosts[tick], "tick %d: host %s, peer %s" % (tick, hosts[tick], peers[tick])


# ---------- Kirk's PC wire (por2), on the loopback

POR2_HOST_TICKS, POR2_PEER_TICKS = 160, 120
POR2_PEER = Path(__file__).resolve().parent / "halo2_por2_peer.py"


def por2_run(folder, base, link_bases, mode, ticks, name):
    """a machine on Kirk's PC wire (HALO_H2_NET_WIRE=por2): 127.0.0.1 at its own port base, no lab"""
    folder.mkdir(parents=True, exist_ok=True)
    extra = {"HALO_H2_NET_LAB": "", "HALO_H2_NET_LAB_BASE": "", "HALO_H2_NET_WIRE": "por2",
             "HALO_H2_POR2_ADDRESS": "127.0.0.1", "HALO_H2_POR2_PORT_BASE": str(base),
             "HALO_H2_POR2_BROADCAST": "127.0.0.1", "HALO_H2_POR2_LINK_BASES": ",".join(str(b) for b in link_bases),
             "HALO_H2_POR2_TRACE": str(folder.resolve() / "por2-trace.txt"), "HALO_H2_NET_NAME": name}
    return lab_run(folder, 0, 0, mode, ticks, extra=extra)


def test_a_session_over_kirks_pc_wire_with_a_loopback_por2_peer(tmp_path):
    """Two machines of ours on por2 (port/common/halo2/net/por2), each at its
    own port base on 127.0.0.1 as two copies of Kirk's PC build on one
    computer would be, and a third copy: tools/halo2_por2_peer.py, OUR OWN
    stand-in written from Kirk's notes on the protocol (NOT his build, which
    is never built or run here). The host is found by the joiner's search
    and by the stand-in's, which takes the session's key from the
    description, opens a connection to the host with por2's probe and
    measures eight round trips; the joiner joins, and 120 ticks run in
    lockstep with the same state tick for tick. Every frame our machines
    sent and took is then checked by the stand-in against the header's
    rules. Nothing leaves 127.0.0.1."""
    if not engine.binary().is_file():
        pytest.skip("no build")
    if not (engine.MAPS / "lockout.map").is_file():
        pytest.skip("no Halo 2 Xbox maps")
    base = random.Random(os.getpid() ^ int(time.time())).randrange(20000, 57000, 300)
    host_base, peer_base, stand_in_base = base, base + 100, base + 200
    host, host_log = por2_run(tmp_path / "host", host_base, [peer_base, stand_in_base], "host", POR2_HOST_TICKS, "Host")
    peer = stand_in = None
    report_path = tmp_path / "stand-in.json"
    try:
        stand_in = subprocess.Popen([sys.executable, str(POR2_PEER), "client", "--base", str(stand_in_base),
                                     "--link-bases", "%d,%d" % (host_base, peer_base), "--seconds", "45", "--report", str(report_path)],
                                    stdout=open(tmp_path / "stand-in.log", "w"), stderr=subprocess.STDOUT)
        time.sleep(1.0)
        peer, peer_log = por2_run(tmp_path / "peer", peer_base, [host_base, stand_in_base], "join:127.0.0.1", POR2_PEER_TICKS, "Peer")
        for process in (peer, host, stand_in):
            process.wait(timeout=120)
    finally:
        for process in (host, peer, stand_in):
            if process and process.poll() is None:
                process.kill()
                process.wait()
    host_text, peer_text = host_log.read_text(errors="replace"), peer_log.read_text(errors="replace")
    stand_in_text = (tmp_path / "stand-in.log").read_text(errors="replace")
    report = "--- host\n%s\n--- peer\n%s\n--- stand-in\n%s" % (host_text[-3000:], peer_text[-3000:], stand_in_text[-2000:])
    assert host.returncode == 0 and peer.returncode == 0, report
    assert "halo2 por2: Kirk's PC wire (por2), 127.0.0.1, port base %d" % host_base in host_text, report
    assert "halo2 por2: Kirk's PC wire (por2), 127.0.0.1, port base %d" % peer_base in peer_text, report
    # found, joined and the player added, over secure addresses
    assert re.search(r"halo2 net: found session [0-9a-f]{16} at 127\.0\.0\.1:1001, 1 players", peer_text), report
    assert re.search(r"halo2 net: channel to 0\.0\.0\.\d+:\d+ open", peer_text), report
    assert "halo2 net: joined session" in peer_text, report
    assert re.search(r"halo2 net: membership \(\w+\): 2 members, 2 players", host_text), report
    assert re.search(r'player 1 "Peer" on machine 1', host_text), report
    # Kirk's machines play as Legacy machines play Halo 1: no Delta extras
    assert "joins as machine 1 (Kirk's PC wire: no Delta extras)" in host_text, report
    for text in (host_text, peer_text):
        assert "no Delta extras (no verified names, nameplates or badges)" in text, report
    # 120 ticks in lockstep
    assert "halo2 net: the game starts at tick 0 with 2 machines" in host_text, report
    assert "OUT OF SYNC" not in peer_text, report
    states = {}
    for text, side in ((host_text, "host"), (peer_text, "peer")):
        for match in re.finditer(r"halo2 net: tick (\d+), game time (\d+), state ([0-9a-f]{8})", text):
            states.setdefault(side, {})[int(match.group(1))] = (int(match.group(2)), match.group(3))
    assert len(states.get("peer", {})) == POR2_PEER_TICKS, report
    for tick in range(POR2_PEER_TICKS):
        assert states["peer"][tick] == states["host"][tick], "tick %d: host %s, peer %s" % (tick, states["host"][tick], states["peer"][tick])
    assert "halo2 net: ticks: 0 sent, %d applied, 0 dropped" % POR2_PEER_TICKS in peer_text, report
    # the stand-in: the hellos, the search, the key from the description, the connection and the probes
    assert stand_in.returncode == 0, report
    result = json.loads(report_path.read_text())
    assert result["problems"] == [] and result["finished"], report
    assert result["hello_answers"] == sorted([host_base, peer_base]), result
    assert result["found_session"] and result["host_base"] == host_base and result["answered_our_search"], result
    assert result["connected"] and len(result["round_trips_ms"]) == 8, result
    assert result["members_answered"] == [peer_base], result
    assert 'speaks another version of the header ("por9")' in host_text, report
    # every frame our two machines sent and took, by the stand-in's rules
    check = subprocess.run([sys.executable, str(POR2_PEER), "check-trace", str(tmp_path / "host" / "por2-trace.txt"),
                            str(tmp_path / "peer" / "por2-trace.txt")], capture_output=True, text=True, timeout=120)
    assert check.returncode == 0, check.stdout + check.stderr
    checked = json.loads(check.stdout)
    assert checked["problem_count"] == 0 and checked["kinds"].get("secure", 0) > POR2_PEER_TICKS, checked
    assert sorted(checked["copies"]) == [host_base, peer_base, stand_in_base], checked
    assert re.search(r"halo2 por2: \d+ frames sent, \d+ taken, \d+ dropped, [1-9]\d* connections, [1-9]\d* probes answered", host_text), report
