"""A reference of Halo 2's camera visibility, in Python, to check the
engine's (port/common/halo2/render/visibility_halo2.c) against.

It reads an Xbox Halo 2 map, places its first structure as the Xbox does,
finds the camera's cluster down the collision BSP and walks the portals
from it as Kirk's visibility_find_clusters_through_portals does
(kirklandsig/halo2-decompiled 3768648 K/src/cameras/camera_observer_motion.cpp
@retail 0x173130, with portal_get_projection @0x173520 and
visibility_flood_through_portals @0x172840). It prints the camera's cluster
and the clusters found, in the order found.

    python3 tools/halo2_visibility_reference.py MAP.map X Y Z FX FY FZ UX UY UZ FOV [WIDTH HEIGHT]

Nothing is written to the map file."""
import math
import struct
import sys
from pathlib import Path

TAG_MEMORY = 0x80061000
NONE = -1
SCENARIO_STRUCTURES = 0x210
TOUCH = 0.015625
MARGIN = 0.00390625
CLIP = 0.0078125
TOLERANCE = 0.0001
EPSILON = 0.0001
WINDOW_LIMIT = 256
CLUSTER_LIMIT = 128
BLOCKS_BEHIND, STARTS_CLOSED, BLOCKS_FRONT = 1 << 1, 1 << 3, 1 << 4
NOT_SEEN, FRONT, BEHIND, BOTH = 0, 1, 2, 3
AXIS_ORDER = [(2, 1), (1, 2), (0, 2), (2, 0), (1, 0), (0, 1)]


class Structure:
    """the map's first structure, at the address the scenario gives it"""

    def __init__(self, path):
        data = Path(path).read_bytes()
        offset, size, trailing, memory = struct.unpack_from("<4I", data, 0x10)
        self.memory = bytearray(memory)
        self.memory[:size] = data[offset:offset + size]
        self.memory[memory - trailing:] = data[offset + size:offset + size + trailing]
        instances, scenario_index = self.u("I", TAG_MEMORY + 8), self.u("i", TAG_MEMORY + 0xC)
        scenario = self.u("I", instances + (scenario_index & 0xFFFF) * 0x10 + 8)
        first = self.u("I", scenario + SCENARIO_STRUCTURES + 4)
        file_offset, bsp_size, address = struct.unpack_from("<IiI", self.memory, first - TAG_MEMORY)
        start = address - TAG_MEMORY
        self.memory[start:start + bsp_size] = data[file_offset:file_offset + bsp_size]
        self.bsp = self.u("I", address + 4)
        collision = self.u("I", self.bsp + 0x18)
        self.nodes = self.u("I", collision + 4)
        self.planes = self.u("I", collision + 0xC)
        self.leaf_count, self.leaves = self.u("i", self.bsp + 0x2C), self.u("I", self.bsp + 0x30)
        self.portal_count, portals = self.u("i", self.bsp + 0x5C), self.u("I", self.bsp + 0x60)
        self.cluster_count, clusters = self.u("i", self.bsp + 0x9C), self.u("I", self.bsp + 0xA0)
        self.portals = []
        for i in range(self.portal_count):
            at = portals + i * 0x24
            back, front, plane = struct.unpack_from("<hhi", self.memory, at - TAG_MEMORY)
            flags, count, vertices = struct.unpack_from("<iiI", self.memory, at + 0x18 - TAG_MEMORY)
            points = [struct.unpack_from("<3f", self.memory, vertices + k * 12 - TAG_MEMORY) for k in range(count)]
            self.portals.append((back, front, self.plane(plane), flags, points))
        self.cluster_portals = []
        for i in range(self.cluster_count):
            count, first = struct.unpack_from("<iI", self.memory, clusters + i * 0xB0 + 0x8C - TAG_MEMORY)
            self.cluster_portals.append([self.u("h", first + k * 2) for k in range(count)])

    def u(self, fmt, address):
        return struct.unpack_from("<" + fmt, self.memory, address - TAG_MEMORY)[0]

    def plane(self, index):
        return struct.unpack_from("<4f", self.memory, self.planes + index * 16 - TAG_MEMORY)

    def cluster_at(self, point):
        """K bsp3d_find_leaf, then the leaf's cluster"""
        node = 0
        while True:
            at = self.nodes + (node & 0x7FFFFF) * 8
            plane = self.plane(self.u("h", at))
            child = self.memory[at + 2 - TAG_MEMORY:at + 8 - TAG_MEMORY]
            side = child[3:6] if distance(plane, point) >= 0 else child[0:3]
            node = side[0] | side[1] << 8 | side[2] << 16
            if node & 0x800000:
                node -= 0x1000000
            if node & 0x800000 or node == NONE:
                break
        if node == NONE:
            return NONE
        node &= 0x7FFFFF
        return self.u("h", self.leaves + node * 8) if node < self.leaf_count else NONE


def distance(plane, point):
    return plane[0] * point[0] + plane[1] * point[1] + plane[2] * point[2] - plane[3]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def normalized(v):
    length = math.sqrt(sum(c * c for c in v))
    return tuple(c / length for c in v) if length > 0 else v


def clip_to_line(points, normal, d):
    """K polygon2d_clip_to_line: the side the normal points to"""
    sides = []
    for p in points:
        value = p[1] * normal[1] + p[0] * normal[0] - d
        sides.append(1 if value > TOLERANCE else 0 if -TOLERANCE > value else NONE)
    if 0 not in sides:
        return list(points)
    if 1 not in sides:
        return []
    out = []

    def crossing(first, second):
        dx, dy = first[0] - second[0], first[1] - second[1]
        denominator = normal[0] * dx + normal[1] * dy
        if abs(denominator) > EPSILON:
            fraction = (first[1] * normal[1] + first[0] * normal[0] - d) / denominator
            out.append((first[0] - dx * fraction, first[1] - dy * fraction))

    for i, p in enumerate(points):
        previous = i - 1
        if sides[i] == 0:
            if sides[previous] == 1:
                crossing(p, points[previous])
        else:
            if sides[i] == 1 and sides[previous] == 0:
                crossing(points[previous], p)
            out.append(p)
    return out


def clip_to_polygon(points, clip):
    """K polygon2d_clip_to_polygon: inside the convex clip"""
    for i in range(len(clip)):
        if not points:
            break
        previous = clip[i - 1]
        normal = (previous[1] - clip[i][1], clip[i][0] - previous[0])
        length = math.sqrt(normal[0] ** 2 + normal[1] ** 2)
        if length >= EPSILON:
            normal = (normal[0] / length, normal[1] / length)
            points = clip_to_line(points, normal, normal[0] * clip[i][0] + normal[1] * clip[i][1])
    return points


def inside_polygon(points, point):
    """K polygon2d_is_point_inside"""
    for i, current in enumerate(points):
        following = points[(i + 1) % len(points)]
        edge = (following[0] - current[0], following[1] - current[1])
        offset = (point[0] - current[0], point[1] - current[1])
        if edge[0] * offset[1] - edge[1] * offset[0] < -TOLERANCE:
            return False
    return True


class Camera:
    """K planar_camera_from_view: x right, y up, z backward"""

    def __init__(self, position, forward, up, fov, width, height, far=1024.0):
        self.position = position
        self.right = normalized(cross(forward, up))
        self.up = normalized(cross(self.right, forward))
        self.backward = normalized(tuple(-c for c in forward))
        vertical = math.tan(fov * 0.5) * 0.75
        horizontal = vertical * width / height
        self.rect = (-horizontal, horizontal, -vertical, vertical)
        self.outline = [(-horizontal, -vertical), (horizontal, -vertical), (horizontal, vertical), (-horizontal, vertical)]
        self.far = far

    def local(self, point):
        offset = [point[k] - self.position[k] for k in range(3)]
        return tuple(sum(axis[k] * offset[k] for k in range(3)) for axis in (self.right, self.up, self.backward))


def project(camera, portal):
    """K portal_get_projection: (state, bounds, points, depth)"""
    back, front, plane, flags, vertices = portal
    local = [camera.local(v) for v in vertices]
    clipped = []
    for i, current in enumerate(local):
        previous = local[i - 1]
        d0, d1 = -previous[2] - CLIP, -current[2] - CLIP
        if (d0 >= 0) != (d1 >= 0):
            t = d0 / (d0 - d1)
            clipped.append(tuple(previous[k] + (current[k] - previous[k]) * t for k in range(3)))
        if d1 >= 0:
            clipped.append(current)
    side_distance = distance(plane, camera.position)
    inside = False
    if abs(side_distance) > TOUCH:
        state = NOT_SEEN if not clipped else (BEHIND if side_distance < 0 else FRONT) if len(clipped) >= 3 else BOTH
    else:
        axis = max(range(3), key=lambda k: (abs(plane[k]), k))
        order = AXIS_ORDER[axis * 2 + (1 if plane[axis] > 0 else 0)]
        foot = [plane[k] * -side_distance + camera.position[k] for k in range(3)]
        inside = inside_polygon([(v[order[0]], v[order[1]]) for v in vertices], (foot[order[0]], foot[order[1]]))
        state = NOT_SEEN if not inside and not clipped else BOTH
    points = [(p[0] / -p[2], p[1] / -p[2]) for p in clipped]
    if state == BEHIND:
        points.reverse()
    depth = min((-p[2] for p in clipped), default=float("inf"))
    bounds = (min((p[0] for p in points), default=float("inf")), max((p[0] for p in points), default=-float("inf")),
              min((p[1] for p in points), default=float("inf")), max((p[1] for p in points), default=-float("inf")))
    if state == BOTH:
        if inside:
            depth = min(depth, TOUCH)
            bounds, points = camera.rect, list(camera.outline)
        else:
            bounds = (bounds[0] - MARGIN, bounds[1] + MARGIN, bounds[2] - MARGIN, bounds[3] + MARGIN)
            points = [(bounds[0], bounds[2]), (bounds[1], bounds[2]), (bounds[1], bounds[3]), (bounds[0], bounds[3])]
    if state and depth > camera.far:
        state = NOT_SEEN
    return state, bounds, points, depth, back, front, flags


def walk(structure, camera, cluster):
    """K visibility_find_clusters_through_portals for one camera: the
    clusters in the order they enter the collection"""
    if cluster == NONE:
        return [], 0
    projections = {}
    open_portals = [not (p[3] & STARTS_CLOSED) for p in structure.portals]
    # windows: (cluster, previous, portal, rect, corners, visited)
    windows = [(cluster, NONE, NONE, camera.rect, list(camera.outline), frozenset())]
    heads = {cluster: 0}
    queue = [0]
    while queue:
        index = queue.pop(0)
        current, _, _, rect, corners, visited = windows[index]
        for portal_index in structure.cluster_portals[current]:
            if portal_index not in projections:
                projections[portal_index] = project(camera, structure.portals[portal_index])
            state, bounds, points, depth, back, front, flags = projections[portal_index]
            if portal_index in visited or not open_portals[portal_index]:
                continue
            if (state == BEHIND and flags & BLOCKS_BEHIND) or (state == FRONT and flags & BLOCKS_FRONT):
                continue
            if not ((state == BEHIND and back == current) or (state == FRONT and front == current) or
                    (state == BOTH and not on_path(windows, index, portal_index))):
                continue
            if not (bounds[1] >= rect[0] and rect[1] >= bounds[0] and bounds[3] >= rect[2] and rect[3] >= bounds[2]):
                continue
            if len(windows) == WINDOW_LIMIT:
                continue
            new = clip_to_polygon(points, corners)
            if len(new) < 3:
                continue
            other = front if back == current else back
            box = (min(p[0] for p in new), max(p[0] for p in new), min(p[1] for p in new), max(p[1] for p in new))
            windows.append((other, index, portal_index, box, new, visited | {portal_index}))
            heads[other] = len(windows) - 1
            queue.append(len(windows) - 1)
    found = [w[0] for i, w in enumerate(windows) if heads.get(w[0]) == i]
    return found[:CLUSTER_LIMIT], len(windows)


def on_path(windows, index, portal_index):
    while index != NONE:
        if windows[index][2] == portal_index:
            return True
        index = windows[index][1]
    return False


def run(map_path, position, forward, up, fov, width=852, height=480):
    structure = Structure(map_path)
    camera = Camera(position, forward, up, fov, width, height)
    cluster = structure.cluster_at(position)
    found, windows = walk(structure, camera, cluster)
    return cluster, found, windows


def main(arguments):
    if len(arguments) not in (11, 13):
        print(__doc__)
        return 2
    values = [float(a) for a in arguments[1:]]
    size = (int(values[10]), int(values[11])) if len(values) == 12 else (852, 480)
    cluster, found, windows = run(arguments[0], values[0:3], values[3:6], values[6:9], values[9], *size)
    print("camera cluster %d, %d clusters (%s), %d windows" % (cluster, len(found), " ".join(map(str, found)), windows))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
