"""A reference for Halo 2's pose sampling, written from the clip formats.

tools/test_halo2_animation.py and tools/test_halo2_engine_animation.py
check the engine's codecs and node matrices (source/animations/
animation_codecs_halo2.c, source/objects/object_nodes_halo2.c) against
this: it reads the clip's bytes itself and decodes them in double
precision, with exact normalization, as the engine does (the Xbox's
rsqrtps estimate is left out on both sides).

The formats (Kirk's Halo 2 decomp, kirklandsig/halo2-decompiled at
3768648, K/include/animation/animation_channel_decoders.h and
animation_node_decoders.h): a clip's data holds a static block and an
animated block, each starting with its codec byte, then the node flags (a
bit vector of whole dwords each for rotations, translations and scales,
the static block's then the animated block's), then the movement. Codec 1
is static (one quantized rotation, vector and scale per channel), 3 stores
a quantized rotation per frame, 4 to 7 keyframes (byte or word frame
numbers, forward or reverse), 8 full quaternions per frame (a blend
screen), 2 uncompressed frames.
"""
import math
import struct

EPSILON = 0.0001
NEARLY_ONE = 0.9999


def _i32(b, o):
    return struct.unpack_from("<i", b, o)[0]


def _u32(b, o):
    return struct.unpack_from("<I", b, o)[0]


def _f32(b, o):
    return struct.unpack_from("<f", b, o)[0]


def _vec(b, o):
    return list(struct.unpack_from("<3f", b, o))


def _normalize(q):
    n = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]
    s = 1.0 / math.sqrt(n) if n > 0 else 0.0
    return [c * s for c in q]


def _quantized(b, o):
    return list(struct.unpack_from("<4h", b, o))


def qmul(a, b):
    """left times right (Hamilton), quaternions as [i, j, k, w]"""
    return [b[3] * a[0] + b[2] * a[1] + a[3] * b[0] - b[1] * a[2],
            a[2] * b[0] + b[3] * a[1] + a[3] * b[1] - a[0] * b[2],
            b[3] * a[2] + b[1] * a[0] + a[3] * b[2] - b[0] * a[1],
            b[3] * a[3] - a[0] * b[0] - b[1] * a[1] - a[2] * b[2]]


def qrotate(q, p):
    w2 = q[3] * q[3]
    ps = w2 * 2 - 1
    dot2 = (q[0] * p[0] + q[1] * p[1] + q[2] * p[2]) * 2
    w2x = q[3] * 2
    cx = q[1] * p[2] - p[1] * q[2]
    cy = p[0] * q[2] - q[0] * p[2]
    cz = q[0] * p[1] - q[1] * p[0]
    return [cx * w2x + p[0] * ps + q[0] * dot2, q[1] * dot2 + cy * w2x + ps * p[1], p[2] * ps + cz * w2x + dot2 * q[2]]


def tmul(outer, inner):
    """orientation (rot, pos, scale): inner, then outer"""
    rot = qmul(outer[0], inner[0])
    pos = qrotate(outer[0], inner[1])
    if outer[2] != 1.0:
        pos = [c * outer[2] for c in pos]
        scale = inner[2] * outer[2]
    else:
        scale = inner[2]
    return [rot, [outer[1][i] + pos[i] for i in range(3)], scale]


def tinvert(t):
    rot = [t[0][0], t[0][1], t[0][2], -t[0][3]]
    pos = qrotate(rot, t[1])
    inv = 10000.0 if t[2] == 0 else (1.0 if t[2] == 1 else 1.0 / t[2])
    return [rot, [-c * inv for c in pos], inv]


class Sampler:
    """One clip's decoders over its bytes (the frame and channel are set per call)."""

    def __init__(self, block):
        self.b = block
        self.codec = block[0]
        self.frame = 0
        self.next = 0
        self.fraction = 0.0
        self.past_last_key = 0

    # per-frame tables (codecs 1, 2, 3, 8)
    def _track(self, component, channel):
        b = self.b
        if component == 0:
            return 0x20 + _i32(b, 0x14) * channel
        if component == 1:
            return _i32(b, 0x18) * channel + _i32(b, 0xC)
        return _i32(b, 0x1C) * channel + _i32(b, 0x10)

    def _key_run(self, component, channel, frame_size, key_size):
        b = self.b
        if component == 0:
            run, frames, keys = _u32(b, 0x30 + 4 * channel), _i32(b, 0x14), _i32(b, 0x20)
        elif component == 1:
            run, frames, keys = _u32(b, _i32(b, 0xC) + 4 * channel), _i32(b, 0x18), _i32(b, 0x24)
        else:
            run, frames, keys = _u32(b, _i32(b, 0x10) + 4 * channel), _i32(b, 0x1C), _i32(b, 0x28)
        start, count = run >> 12, run & 0xFFF
        fmt = "<%d%s" % (count, "B" if frame_size == 1 else "H")
        numbers = list(struct.unpack_from(fmt, b, frames + start * frame_size)) if count else []
        return numbers, keys + start * key_size, count

    def _search(self, numbers):
        low, high = 0, len(numbers)
        while high > low + 1:
            middle = (low + high) >> 1
            if numbers[middle] <= self.frame:
                low = middle
            else:
                high = middle
        return low

    def rotation(self, channel, interpolate):
        c, b = self.codec, self.b
        if c == 1:
            return _normalize(_quantized(b, 0x20 + 8 * channel))
        if c == 2:
            return list(struct.unpack_from("<4f", b, self._track(0, channel) + 16 * self.frame))
        if c == 3:
            t = self._track(0, channel)
            if not interpolate:
                return _normalize(_quantized(b, t + 8 * self.frame))
            a, n, f = _quantized(b, t + 8 * self.frame), _quantized(b, t + 8 * self.next), self.fraction
            return _normalize([a[i] * (1 - f) + n[i] * f for i in range(4)])
        if c == 8:
            t = self._track(0, channel)
            a = struct.unpack_from("<4f", b, t + 16 * self.frame)
            if not interpolate:
                return list(a)
            n = struct.unpack_from("<4f", b, t + 16 * self.next)
            return _normalize([(n[i] - a[i]) * self.fraction + a[i] for i in range(4)])
        size = 1 if c in (4, 6) else 2
        numbers, keys, count = self._key_run(0, channel, size, 8)
        low = self._search(numbers)
        if interpolate:
            if low + 1 < count:
                frame = self.frame + self.fraction
                w0, w1 = numbers[low + 1] - frame, frame - numbers[low]
                a, n = _quantized(b, keys + 8 * low), _quantized(b, keys + 8 * low + 8)
                return _normalize([a[i] * w0 + n[i] * w1 for i in range(4)])
            return _normalize(_quantized(b, keys + 8 * low))
        if self.frame != numbers[low]:
            if low + 1 >= count:
                self.past_last_key += 1
                return _normalize(_quantized(b, keys + 8 * low))
            w0, w1 = numbers[low + 1] - self.frame, self.frame - numbers[low]
            a, n = _quantized(b, keys + 8 * low), _quantized(b, keys + 8 * low + 8)
            return _normalize([a[i] * w0 + n[i] * w1 for i in range(4)])
        return _normalize(_quantized(b, keys + 8 * low))

    def _keyed(self, component, channel, interpolate, width):
        size = 1 if self.codec in (4, 6) else 2
        numbers, keys, count = self._key_run(component, channel, size, 4 * width)
        low = self._search(numbers)
        value = list(struct.unpack_from("<%df" % width, self.b, keys + 4 * width * low))
        if low + 1 < count:
            if interpolate:
                offset = self.frame + self.fraction - numbers[low]
            elif self.frame != numbers[low]:
                offset = self.frame - numbers[low]
            else:
                return value
            f = offset / (numbers[low + 1] - numbers[low])
            n = struct.unpack_from("<%df" % width, self.b, keys + 4 * width * (low + 1))
            value = [(n[i] - value[i]) * f + value[i] for i in range(width)]
        return value

    def translation(self, channel, interpolate):
        c, b = self.codec, self.b
        if c == 1:
            return _vec(b, channel * 12 + _i32(b, 0xC))
        if c in (2, 3, 8):
            t = self._track(1, channel)
            a = _vec(b, t + 12 * self.frame)
            if not interpolate or c == 2:
                return a
            n = _vec(b, t + 12 * self.next)
            return [(n[i] - a[i]) * self.fraction + a[i] for i in range(3)]
        return self._keyed(1, channel, interpolate, 3)

    def scale(self, channel, interpolate):
        c, b = self.codec, self.b
        if c == 1:
            return _f32(b, _i32(b, 0x10) + 4 * channel)
        if c in (2, 3, 8):
            t = self._track(2, channel)
            a = _f32(b, t + 4 * self.frame)
            if not interpolate or c == 2:
                return a
            return (_f32(b, t + 4 * self.next) - a) * self.fraction + a
        return self._keyed(2, channel, interpolate, 1)[0]


def identity(count):
    return [[[0.0, 0.0, 0.0, 1.0], [0.0, 0.0, 0.0], 1.0] for _ in range(count)]


def _flags(data, at, count):
    return [(data[at + (n >> 3)] >> (n & 7)) & 1 for n in range(count)]


def sample_clip(data, sizes, clip_type, clip_nodes, frame_count, frame, interpolate, pose, graph_nodes=None,
                parents=(), mask=None):
    """A base clip at full weight (write) or an overlay at full weight, own nodes, no mask, onto pose.

    sizes: (static_flags, animated_flags, movement, position, static_size, additional, animated_size).
    graph_nodes: [(next_sibling, first_child, parent)] for the parent corrections; parents: the clip's
    object-space parent nodes [(node, flags, quantized rotation, translation, scale)]; mask: a bool per pose node
    to write (None all).
    Returns the count of whole-frame rotation reads past a channel's last key."""
    static_flags, _, _, _, static_size, _, animated_size = sizes
    node_count = len(pose)
    count = min(clip_nodes, node_count)
    last = frame_count - 1
    index = max(0, min(int(frame), last))
    next_index, fraction = index, 0.0
    if interpolate:
        if index != last:
            next_index = max(0, min(index + 1, last))
            fraction = frame - index
            if fraction < EPSILON:
                fraction, interpolate = 0.0, False
            elif fraction > NEARLY_ONE:
                index, fraction, interpolate = index + 1, 0.0, False
        else:
            interpolate = False
    overlay = clip_type == 1
    flags_size = ((clip_nodes + 31) >> 3) & ~3
    past = 0

    def run(block, flags_at, interp, corrected):
        nonlocal past
        s = Sampler(block)
        if s.codec == 0 or s.codec > 8:
            return
        s.frame, s.next, s.fraction = index, next_index, fraction
        for component in range(3):
            at = flags_at + flags_size * component
            n = count
            bits = _flags(data, at, ((n + 7) // 8) * 8)
            channel = 0
            for node in range(n):
                if not bits[node]:
                    continue
                if mask is not None and not mask[node]:
                    channel += 1
                    continue
                if component == 0:
                    value = s.rotation(channel, interp)
                    if overlay:
                        pose[node][0] = qmul(pose[node][0], value)
                    else:
                        if node in corrected and corrected[node][1] & 1:
                            value = qmul(corrected[node][0][0], value)
                        pose[node][0] = value
                elif component == 1:
                    value = s.translation(channel, interp)
                    if overlay:
                        pose[node][1] = [pose[node][1][i] + value[i] for i in range(3)]
                    else:
                        if node in corrected and corrected[node][1] & 2:
                            off = corrected[node][0][1]
                            value = [value[0] + off[0] + off[1] + off[2], value[1], value[2]]
                        pose[node][1] = value
                else:
                    value = s.scale(channel, interp)
                    if overlay:
                        pose[node][2] = pose[node][2] * value
                    else:
                        if node in corrected and corrected[node][1] & 4:
                            value = corrected[node][0][2] * value
                        pose[node][2] = value
                channel += 1
        past += s.past_last_key

    base = static_size + animated_size
    if clip_type == 0 and static_size:
        run(data[:static_size], base, False, {})
    if animated_size:
        corrected = {}
        if not overlay and graph_nodes is not None:
            for node, flag, rotation, translation, scale in parents:
                if not 0 <= node < node_count:
                    continue
                parent = [list(pose[node][0]), list(pose[node][1]), pose[node][2]]
                above = graph_nodes[node][2]
                while above != -1:
                    parent = tmul(pose[above], parent)
                    above = graph_nodes[above][2]
                authored = [_normalize(list(rotation)), list(translation), scale]
                correction = tmul(tinvert(parent), authored)
                child = graph_nodes[node][1]
                while child >= 0:
                    if child < node_count:
                        corrected[child] = (correction, flag)
                    child = graph_nodes[child][0]
        run(data[static_size:static_size + animated_size], base + static_flags, interpolate, corrected)
    return past


def samples(frame_count):
    """The harness's sample frames: (frame, interpolate)"""
    last = frame_count - 1
    out = [(0.0, False), (float(last // 2), False), (float(last), False)]
    if last > 0:
        out.append((struct.unpack("<f", struct.pack("<f", last * 0.37 + 0.01))[0], True))
        out.append((struct.unpack("<f", struct.pack("<f", max(last - 0.5, 0.0)))[0], True))
    return out


def matrix(orientation):
    """A node orientation as [scale, forward(3), left(3), up(3), position(3)], Kirk's way
    (K matrix4x3_from_rigid_transform)."""
    q, p, scale = orientation
    n = sum(c * c for c in q)
    if n > 0.0001:
        s = 2.0 / n
        xs, ys, zs = q[0] * s, q[1] * s, q[2] * s
        wx, wy, wz = q[3] * xs, q[3] * ys, q[3] * zs
        xx, xy, xz = q[0] * xs, q[0] * ys, q[0] * zs
        yy, yz, zz = q[1] * ys, q[1] * zs, q[2] * zs
        forward = [1 - (yy + zz), xy + wz, xz - wy]
        left = [xy - wz, 1 - (xx + zz), yz + wx]
        up = [xz + wy, yz - wx, 1 - (xx + yy)]
    else:
        forward, left, up = [1, 0, 0], [0, 1, 0], [0, 0, 1]
    return [scale] + forward + left + up + list(p)


def multiply(a, b):
    """a after b, as source/math/matrix_math.c's matrix4x3_multiply"""
    out = [a[0] * b[0]]
    for row in range(4):
        for column in range(3):
            v = b[1 + row * 3] * a[1 + column] + b[2 + row * 3] * a[4 + column] + b[3 + row * 3] * a[7 + column]
            if row == 3:
                v = v * a[0] + a[10 + column]
            out.append(v)
    return out


def root_matrix(position, forward, up):
    """K object_build_root_matrix at scale 1, unmirrored, without a parent"""
    left = [up[1] * forward[2] - forward[1] * up[2], forward[0] * up[2] - up[0] * forward[2],
            forward[1] * up[0] - forward[0] * up[1]]
    return [1.0] + list(forward) + left + list(up) + list(position)
