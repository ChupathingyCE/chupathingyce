"""Halo 2's objective markers and waypoints (port/common/halo2/ui/
hud_markers_halo2.c, K hud_marker_draw.cpp and player_markers.cpp; each
game type's draw_player_hud) and the King hill's and Assault sites' rings
(source/game/game_engine_rings_halo2.c, K hill_ring_drawing.cpp), as
Kirk's decomp builds them (kirklandsig/halo2-decompiled, commit 3768648).

Each test plays a game type on two lab machines the way
test_halo2_engine_game.py does (loopback ports alone, the game's id and
seed pinned) with HALO_H2_ENGINE_MARKER_LOG (a lab aid) naming ticks: after
each, the host builds its local player's HUD markers and rings as a frame
would and logs them (headless there's no view: a marker is logged, not
projected; a ring is logged, not queued). Markers are each machine's own
view, so only the host's are checked. Needs the build and the Xbox maps;
skips without them."""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_halo2_engine_game as game  # noqa: E402

FRAME = re.compile(r"halo2 hud markers: tick (\d+)\n(.*?)halo2 hud markers: tick \1, (\d+) markers", re.S)
MARKER = re.compile(r"halo2 hud marker: at (\S+) (\S+) (\S+), height (\S+) lift (\S+), color (\S+) (\S+) (\S+) / \S+ \S+ \S+, "
                    r"alpha (\S+) fill (\S+), never fades (\d), border (\d), icons (\d)((?: \[[^\]]*\])*)")
ICON = re.compile(r"\[kind (\d) color (\S+) (\S+) (\S+) timer (\S+) player (-?\d+)\]")
DISPLAY = re.compile(r"halo2 hud markers: tick (\d+), \d+ markers\n(?:chupathingyce: )?halo2 game engine: score display: player \d+: .*?, "
                     r"charge (yes|no) (\S+), zones (\d+)((?: [0-9a-f]{6}:\S+)*)")
RING = re.compile(r"halo2 ring: material ([0-9a-f]{8}) at (\S+) (\S+) (\S+), radius (\S+), perimeter (\S+), "
                  r"color (\S+) (\S+) (\S+), (queued|not queued)")

GOAL, FLAG, BOMB, PLAYER, DEATH, BALL, HILL, TERRITORY = range(8)
GRAY = (0.5, 0.5, 0.5)
DEFAULT_STYLE = (0.46, 0.73, 1.0)
WHITE = (1.0, 1.0, 1.0)


def frames(text):
    """{tick: ([markers], [rings])}: a marker is (position, height, color,
    alpha, never fades, [(kind, color, timer)]); a ring (material,
    center, radius, perimeter, color)"""
    result = {}
    for match in FRAME.finditer(text.replace("chupathingyce: ", "")):
        body = match.group(2)
        markers = []
        for m in MARKER.finditer(body):
            icons = [(int(i.group(1)), tuple(round(float(c), 2) for c in i.group(2, 3, 4)), float(i.group(5)))
                     for i in ICON.finditer(m.group(14))]
            markers.append((tuple(float(c) for c in m.group(1, 2, 3)), float(m.group(4)),
                            tuple(round(float(c), 2) for c in m.group(6, 7, 8)), float(m.group(9)), int(m.group(11)), icons))
        rings = [(r.group(1), tuple(float(c) for c in r.group(2, 3, 4)), float(r.group(5)), float(r.group(6)),
                  tuple(round(float(c), 2) for c in r.group(7, 8, 9))) for r in RING.finditer(body)]
        assert int(match.group(3)) == len(markers)
        result[int(match.group(1))] = (markers, rings)
    return result


def displays(text):
    """{tick: (charge shown, charge, [(color, progress)])}: the local
    player's score bars logged after each tick's markers"""
    return {int(m.group(1)): (m.group(2) == "yes", float(m.group(3)),
                              [(c, float(p)) for c, p in re.findall(r" ([0-9a-f]{6}):(\S+)", m.group(5))])
            for m in DISPLAY.finditer(text)}


def kinds(markers):
    return [[icon[0] for icon in marker[5]] for marker in markers]


def test_king_hill_marker_and_ring(tmp_path):
    """King of the Hill on Lockout (test_halo2_engine_game.py's game: the
    host's player walks onto hill 0). The hill's marker (K hill_marker) is
    at the outline's center with one hill icon, never fading; gray while
    nobody's on the hill (K hill_color: neither side), faded in from one to
    two radii across the ground. On the hill the viewer's own color (an
    individual game: the local marker color, the default style), fully
    faded out (inside one radius). The ring (K hill_ring_draw's arguments)
    is the outline, in the same color, from the multiplayer globals' ring
    material."""
    text, report = game.play(tmp_path, 300, {"HALO_H2_ENGINE_GAME_TYPE": "4", "HALO_H2_ENGINE_SCORE_LIMIT": "50",
                                             "HALO_H2_ENGINE_TIME_LIMIT": "20", "HALO_H2_NET_LAB_GAME_ID": "6",
                                             "HALO_H2_NET_LAB_SEED": "1", "HALO_H2_ENGINE_MODE_PARAMETER": "8"},
                             {"HALO_H2_ENGINE_INPUT": "700 hill 1 0 0 0", "HALO_H2_ENGINE_MARKER_LOG": "60,200"},
                             {"HALO_H2_ENGINE_INPUT": "700 0 0 0 0 0 0"})
    hill = game.HILL.search(text)
    center = tuple(float(c) for c in hill.group(4, 5, 6))
    radius = float(hill.group(7))
    shown = frames(text)
    assert sorted(shown) == [60, 200], report
    for tick, color, alpha in ((60, GRAY, None), (200, DEFAULT_STYLE, 0.0)):
        markers, rings = shown[tick]
        assert kinds(markers) == [[HILL]], report
        position, height, marker_color, marker_alpha, never_fades, icons = markers[0]
        assert all(abs(a - b) < 0.01 for a, b in zip(position, center)) and height == 0.0 and never_fades == 1, report
        assert marker_color == color and icons[0][1] == color and icons[0][2] == 1.0, report
        assert (0.0 < marker_alpha <= 1.0) if alpha is None else marker_alpha == alpha, report
        assert len(rings) == 1 and rings[0][4] == color and abs(rings[0][2] - radius) < 0.01, report
        assert all(abs(a - b) < 0.01 for a, b in zip(rings[0][1], center)), report
        # the ring's material: the multiplayer globals' (a tag of the map)
        assert rings[0][0] != "ffffffff" and rings[0][3] > 2 * radius, report


def test_ctf_flag_and_goal_markers(tmp_path):
    """Capture the Flag on Beaver Creek (test_halo2_engine_game.py's
    capture: the host's player, team 1, takes the enemy flag and runs it
    home). At the start the enemy's flag at home has a marker in its team's
    color with a flag icon, raised for a flag (K ctf_build_objective_marker:
    0.8), and the host's own flag at home has none (K draw_player_hud: the
    variant's dropped-only setting). Carrying the flag the host sees its own
    goal (K ctf_build_goal_marker: a goal icon in the viewer's marker color)
    and not the flag it carries (a teammate's carrier hides it). CTF queues
    no rings (K draw_objective_markers: Assault's alone)."""
    text, report = game.play(tmp_path, 1100, {"HALO_H2_ENGINE": "beavercreek", "HALO_H2_ENGINE_GAME_TYPE": "1", "HALO_H2_ENGINE_TEAMS": "1",
                                   "HALO_H2_ENGINE_SCORE_LIMIT": "3", "HALO_H2_ENGINE_TIME_LIMIT": "120",
                                   "HALO_H2_NET_LAB_GAME_ID": "0", "HALO_H2_NET_LAB_SEED": "1"},
                  {"HALO_H2_ENGINE_INPUT": game.CTF_TO_THE_FLAG + ";" + game.CTF_HOME, "HALO_H2_NET_TEAM": "1",
                   "HALO_H2_ENGINE_MARKER_LOG": "30,900"},
                  {"HALO_H2_ENGINE_INPUT": "60 0 0 0 0 0 0", "HALO_H2_NET_TEAM": "0"})
    bases = {int(m.group(1)): tuple(map(float, m.group(3, 4, 5))) for m in game.CTF_BASE.finditer(text)}
    shown = frames(text)
    markers, rings = shown[30]
    assert kinds(markers) == [[FLAG]] and not rings, report
    position, height, color, alpha, never_fades, icons = markers[0]
    assert height == 0.8 and never_fades == 1 and alpha == 1.0 and icons[0][2] == 0.0, report
    # the enemy (team 0)'s flag, at its base
    assert color != DEFAULT_STYLE and color != GRAY, report
    assert any(all(abs(a - b) < 1.0 for a, b in zip(position, base)) for base in bases.values()), report
    markers, rings = shown[900]
    assert kinds(markers) == [[GOAL]] and not rings, report
    assert markers[0][1] == 0.0 and markers[0][2] == DEFAULT_STYLE, report


def test_assault_bomb_marker_and_site_ring(tmp_path):
    """Assault on Beaver Creek (test_halo2_engine_game.py's bomb run: the
    host's player, team 1, attacks team 0's base). At the start the host
    sees its team's bomb in its team's color (K draw_player_hud: the team's
    own bomb whatever the marker setting), a bomb icon raised 0.1 (K
    k_bomb_marker_base_height); the defenders' goal gets a white ring (K
    draw_objective_markers: the other teams' goals once the viewer's team
    has a bomb; assault_draw_site_ring: white, 32 points on the goal's
    radius, its perimeter a side times 32). Carrying the bomb the host sees
    the defenders' goal (one-team Assault: K shows_defending_goal) and its
    ring still."""
    text, report = game.play(tmp_path, 700, {"HALO_H2_ENGINE": "beavercreek", "HALO_H2_ENGINE_GAME_TYPE": "9",
                                             "HALO_H2_ENGINE_TEAMS": "1", "HALO_H2_ENGINE_SCORE_LIMIT": "3",
                                             "HALO_H2_ENGINE_TIME_LIMIT": "120", "HALO_H2_NET_LAB_GAME_ID": "0",
                                             "HALO_H2_NET_LAB_SEED": "1"},
                             {"HALO_H2_ENGINE_INPUT": game.ASSAULT_TO_THE_GOAL, "HALO_H2_NET_TEAM": "1",
                              "HALO_H2_ENGINE_MARKER_LOG": "30,400"},
                             {"HALO_H2_ENGINE_INPUT": "60 0 0 0 0 0 0", "HALO_H2_NET_TEAM": "0"})
    goal = tuple(map(float, game.CTF_BASE.search(text).group(8, 9, 10)))
    shown = frames(text)
    markers, rings = shown[30]
    assert kinds(markers) == [[BOMB]] and markers[0][1] == 0.1, report
    assert markers[0][2] not in (GRAY, DEFAULT_STYLE), report
    assert len(rings) == 1 and rings[0][4] == WHITE, report
    assert all(abs(a - b) < 0.01 for a, b in zip(rings[0][1], goal)), report
    # 32 sides of a circle: the perimeter a little under 2 pi r
    radius, perimeter = rings[0][2], rings[0][3]
    assert 0.99 * 6.2832 * radius < perimeter < 6.2832 * radius, report
    markers, rings = shown[400]
    assert kinds(markers) == [[GOAL]] and markers[0][2] == DEFAULT_STYLE, report
    assert all(abs(a - b) < 0.01 for a, b in zip(markers[0][0], goal)), report
    assert len(rings) == 1, report


def test_oddball_ball_marker(tmp_path):
    """Oddball on Lockout (test_halo2_engine_game.py's game: the host's
    player takes the ball). Loose, the ball has a gray marker (K
    ball_marker_color: no carrier) with a ball icon, raised 0.1 (K
    marker_build_for_item); carried by the host it has none (the variant's
    loose-or-enemy setting: the viewer isn't its own enemy), and an
    individual game draws no teammates."""
    text, report = game.play(tmp_path, 400, {"HALO_H2_ENGINE_GAME_TYPE": "3", "HALO_H2_ENGINE_SCORE_LIMIT": "50",
                                             "HALO_H2_ENGINE_TIME_LIMIT": "25", "HALO_H2_NET_LAB_GAME_ID": "6",
                                             "HALO_H2_NET_LAB_SEED": "1"},
                             {"HALO_H2_ENGINE_INPUT": "700 item 1 0 0 0 0x2", "HALO_H2_ENGINE_MARKER_LOG": "30,380"},
                             {"HALO_H2_ENGINE_INPUT": "800 0 0 0 0 0 0"})
    shown = frames(text)
    markers, rings = shown[30]
    assert kinds(markers) == [[BALL]] and not rings, report
    assert markers[0][1] == 0.1 and markers[0][2] == GRAY and markers[0][5][0][2] == 0.0, report
    states = [m for m in game.ODDBALL.finditer(text)]
    assert states, report
    markers, rings = shown[380]
    assert markers == [], report


def test_territories_markers(tmp_path):
    """Territories on Midship (test_halo2_engine_game.py's capture: the
    host's player, team 0, takes the center). Each territory has a marker
    with a territory icon that fades with distance (K draw_player_hud:
    never_fades off), gray while nobody holds it (K territory_marker_color);
    the held one is raised 0.4 (K k_territory_claimed_marker_height) in the
    holder's team color. The score display (K game_engine_build_score_display)
    has a bar for each territory: clear while none is held or being taken;
    while the host captures, its bar grows in the host's team color and the
    charge bar shows the same progress (of 63); held, the bar is full (no
    one neutralizing it) and the charge is gone."""
    text, report = game.play(tmp_path, 700, {"HALO_H2_ENGINE": "midship", "HALO_H2_ENGINE_GAME_TYPE": "8",
                                             "HALO_H2_ENGINE_TEAMS": "1", "HALO_H2_ENGINE_SCORE_LIMIT": "100",
                                             "HALO_H2_ENGINE_TIME_LIMIT": "120", "HALO_H2_NET_LAB_GAME_ID": "0",
                                             "HALO_H2_NET_LAB_SEED": "1"},
                             {"HALO_H2_ENGINE_INPUT": "60 hill 1 0 0 0 0;540 0 0 0 0 0 0;60 1.571 0 1 0 0 0;1000 0 0 0 0 0 0",
                              "HALO_H2_NET_TEAM": "0", "HALO_H2_ENGINE_MARKER_LOG": "30,150,600"},
                             {"HALO_H2_ENGINE_INPUT": "175 -0.137 0 1 0 0 0;1500 0 0 0 0 0 0", "HALO_H2_NET_TEAM": "1"})
    territories = [tuple(map(float, m.group(3, 4, 5))) for m in game.TERRITORY.finditer(text)]
    shown = frames(text)
    markers, rings = shown[30]
    assert territories and kinds(markers) == [[TERRITORY]] * len(territories) and not rings, report
    assert all(m[1] == 0.0 and m[2] == GRAY and m[4] == 0 for m in markers), report
    markers, _ = shown[600]
    held = [m for m in markers if m[1] == 0.4]
    assert len(held) == 1 and held[0][2] not in (GRAY, DEFAULT_STYLE), report
    assert all(m[2] == GRAY for m in markers if m[1] == 0.0), report
    bars = displays(text)
    assert sorted(bars) == [30, 150, 600], report
    assert bars[30] == (False, 0.0, [("000000", 0.0)] * len(territories)), report
    charge_shown, charge, zones = bars[150]
    taking = [zone for zone in zones if zone[1] > 0.0]
    assert charge_shown and 0.0 < charge < 1.0 and len(taking) == 1 and taking[0][1] == charge, report
    # its value a step of the 63 (K k_zone_progress_maximum; the log has three decimals)
    assert abs(charge * 63 - round(charge * 63)) < 0.0005 * 63, report
    charge_shown, charge, zones = bars[600]
    assert not charge_shown and [zone for zone in zones if zone[1] > 0.0] == [(taking[0][0], 1.0)], report
