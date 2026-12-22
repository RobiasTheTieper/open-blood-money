"""The packed streams of an animation (`StreamPacker`, src/engine/animation/streampacker.cpp).

A stream holds channels sampled once a frame: body state floats and quaternions, bones, the
ground bone or facial pose weights. `decode` returns them as the quantised integers of the
file and `encode` packs such channels again; `encode(decode(stream))` gives the game's own
bytes, but for the bits between two parts that nothing uses. docs/internals/formats/anm.md describes the layout.

    python -I tools/port/scene/anim_stream.py check FILE.ANM...
"""
import math
import os
import struct
import sys
from dataclasses import dataclass, field

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(_HERE))))

# Channel types (aInfo in DePackVector): the range of the floats, and how many follow the quaternion.
ANGLE, UNIT, RANGE, QUAT = 0, 1, 2, 3      # RANGE keeps its own low and high
BONE_RANGES = {4: 10.0, 5: 100.0, 6: 1000.0, 7: 10000.0, 8: 100000.0}
BONE_QUAT_BITS = 12
MAX_FRAMES = 0x7FFF
MAX_KEY_WORDS = 0xFFFF
_QUAT_RANGE = 1.42                          # stored components lie in -0.71..0.71


@dataclass
class Channel:
    """One channel. `axes` and `parts` are the quaternion's, `floats` the numbers after it.
    Each track is a list with one integer a frame."""
    id: int
    type: int
    bits: int
    low: int = 0
    high: int = 0
    axes: list = field(default_factory=list)
    parts: list = field(default_factory=list)
    floats: list = field(default_factory=list)

    @property
    def quat_bits(self):
        return self.bits if self.type == QUAT else BONE_QUAT_BITS

    def float_range(self):
        """(low, width) of the floats."""
        if self.type == ANGLE:
            return -math.pi, 2 * math.pi
        if self.type == UNIT:
            return -1.0, 2.0
        if self.type == RANGE:
            return float(self.low), float(self.high - self.low)
        limit = BONE_RANGES[self.type]
        return -limit, 2 * limit


def has_quat(kind):
    return kind >= QUAT


def float_count(kind):
    return 1 if kind < QUAT else 0 if kind == QUAT else 3


# ---------------------------------------------------------------------------
# Bits

class _Reader:
    __slots__ = ("data", "bit")

    def __init__(self, data, byte):
        self.data, self.bit = data, byte * 8

    def take(self, count):
        bit = self.bit
        self.bit = bit + count
        at = bit >> 3
        d = self.data
        return ((d[at] | d[at + 1] << 8 | d[at + 2] << 16) >> (bit & 7)) & ((1 << count) - 1)

    def signed(self, count):
        value = self.take(count)
        return value - (1 << count) if count and value >> (count - 1) else value


class _Writer:
    __slots__ = ("value", "bits")

    def __init__(self):
        self.value = self.bits = 0

    def put(self, value, count):
        assert 0 <= value < 1 << count
        self.value |= value << self.bits
        self.bits += count

    def bytes(self, fill):
        """Whole 16-bit words; `fill` is what the unused bits hold."""
        size = (self.bits + 15) // 16 * 2
        rest = int.from_bytes(bytes([fill]) * size, "little") >> self.bits << self.bits
        return (self.value | rest).to_bytes(size, "little")


# ---------------------------------------------------------------------------
# Streams

def decode(data, offset, frames):
    """(channels, length in bytes) of the stream at `offset` for an animation of `frames` samples."""
    count = data[offset]
    at = offset + 1
    ids = struct.unpack_from(f"<{count}H", data, at)
    at += 2 * count
    kinds = data[at:at + count]
    at += count
    at += (at - offset) & 1
    _, header_words, key_size = struct.unpack_from("<3H", data, at)
    at += 6
    header_at = at
    at += 2 * header_words
    slots = (frames + 7) >> 3
    offsets = struct.unpack_from(f"<{slots + 1}H", data, at)
    keys = at + 2 * (slots + 1)
    end = keys + 2 * offsets[slots]
    view = bytes(data[offset:end]) + b"\0\0\0"
    header_at -= offset
    keys -= offset

    channels = [Channel(i, k & 15, k >> 4) for i, k in zip(ids, kinds)]
    for c in channels:
        if c.type > 8:
            raise ValueError(f"channel {c.id} has type {c.type}")
        c.parts = [[], [], []] if has_quat(c.type) else []
        c.floats = [[] for _ in range(float_count(c.type))]

    def track(out, bits, head, key, deltas, steps):
        base = head.take(bits + 1)
        if base & 1:
            out.extend([base >> 1] * (steps + 1))
            return
        value = (base >> 1) + key.take(head.take(4) + 1)
        out.append(value)
        width = deltas.take(4)
        for _ in range(steps):
            value += deltas.signed(width)
            out.append(value)

    for slot in range(slots):
        steps = min(8, frames - slot * 8) - 1
        head = _Reader(view, header_at)
        key = _Reader(view, keys + 2 * offsets[slot])
        deltas = _Reader(view, keys + 2 * offsets[slot] + key_size)
        for c in channels:
            if c.type == RANGE:
                c.low, c.high = (v - 65536 if v > 32767 else v for v in (head.take(16), head.take(16)))
            if has_quat(c.type):
                code = head.take(4)
                if code & 1:
                    c.axes.extend([code >> 1] * (steps + 1))
                else:
                    c.axes.append(key.take(3))
                    c.axes.extend(deltas.take(3) for _ in range(steps))
                for part in c.parts:
                    track(part, c.quat_bits, head, key, deltas, steps)
            for values in c.floats:
                track(values, c.bits, head, key, deltas, steps)
    return channels, end - offset


def encode(channels, frames, fill=0):
    """The stream of `channels`. Raises ValueError for what the format cannot hold.
    `fill` sets the unused bits, which are whatever the memory held in the game's files."""
    if not 1 <= frames <= MAX_FRAMES:
        raise ValueError(f"an animation has 1 to {MAX_FRAMES} frames, not {frames}")
    if len(channels) > 255:
        raise ValueError(f"a stream holds up to 255 channels, not {len(channels)}")
    slots = (frames + 7) >> 3
    head = _Writer()
    keys = [_Writer() for _ in range(slots)]
    deltas = [_Writer() for _ in range(slots)]
    total = 0

    def track(values, bits, what):
        if len(values) != frames:
            raise ValueError(f"{what} has {len(values)} of {frames} samples")
        if min(values) < 0 or max(values) >= 1 << bits:
            raise ValueError(f"{what} does not fit in {bits} bits")
        if min(values) == max(values):
            head.put(values[0] << 1 | 1, bits + 1)
            return
        base = min(values)
        band = (max(values) - base).bit_length()
        head.put(base << 1, bits + 1)
        head.put(band - 1, 4)
        for slot in range(slots):
            block = values[slot * 8:slot * 8 + 8]
            keys[slot].put(block[0] - base, band)
            steps = [b - a for a, b in zip(block, block[1:])]
            largest = max(map(abs, steps), default=0)
            width = largest.bit_length() + 1 if largest else 0
            if width > 15:
                raise ValueError(f"{what} jumps too far between two frames")
            deltas[slot].put(width, 4)
            for step in steps:
                deltas[slot].put(step & ((1 << width) - 1), width)

    for c in channels:
        what = f"channel {c.id}"
        total += 4 * has_quat(c.type) + float_count(c.type)
        if c.type == RANGE:
            head.put(c.low & 0xFFFF, 16)
            head.put(c.high & 0xFFFF, 16)
        if has_quat(c.type):
            if len(c.axes) != frames:
                raise ValueError(f"{what} has {len(c.axes)} of {frames} samples")
            if min(c.axes) == max(c.axes):
                head.put(c.axes[0] << 1 | 1, 4)
            else:
                head.put(min(c.axes) << 1, 4)
                for slot in range(slots):
                    block = c.axes[slot * 8:slot * 8 + 8]
                    keys[slot].put(block[0], 3)
                    for code in block[1:]:
                        deltas[slot].put(code, 3)
            for part in c.parts:
                track(part, c.quat_bits, what)
        for values in c.floats:
            track(values, c.bits, what)

    out = bytearray([len(channels)])
    out += struct.pack(f"<{len(channels)}H", *(c.id for c in channels))
    out += bytes(c.type | c.bits << 4 for c in channels)
    out += bytes([fill]) * (len(out) & 1)
    header = head.bytes(fill)
    key_size = len(keys[0].bytes(fill))
    blocks = [key.bytes(fill) + delta.bytes(fill) for key, delta in zip(keys, deltas)]
    offsets = [0]
    for block in blocks:
        offsets.append(offsets[-1] + len(block) // 2)
    if offsets[-1] > MAX_KEY_WORDS:
        raise ValueError("the animation is too long for one stream")
    out += struct.pack("<3H", total, len(header) // 2, key_size)
    out += header + struct.pack(f"<{slots + 1}H", *offsets) + b"".join(blocks)
    return bytes(out)


# ---------------------------------------------------------------------------
# Numbers

def _others(axis):
    return [i for i in range(4) if i != axis]


def quat_values(channel):
    """The channel's quaternions, [x, y, z, w] a frame."""
    scale = _QUAT_RANGE / (1 << channel.quat_bits)
    out = []
    for code, *parts in zip(channel.axes, *channel.parts):
        q = [0.0] * 4
        for i, v in zip(_others(code >> 1), parts):
            q[i] = v * scale - _QUAT_RANGE / 2
        rest = 1.0 - sum(v * v for v in q)
        if rest > 0:
            q[code >> 1] = math.sqrt(rest) * (1 if code & 1 else -1)
        else:
            q = [0.0, 0.0, 0.0, 1.0]
        out.append(q)
    return out


def float_values(channel):
    """The channel's floats, one list of samples for each."""
    low, width = channel.float_range()
    scale = width / max((1 << channel.bits) - 1, 1)
    return [[v * scale + low for v in values] for values in channel.floats]


def set_quats(channel, quats):
    """Quantises unit quaternions. One left-out component serves the whole track when it can."""
    quats = [[v / (math.sqrt(sum(x * x for x in q)) or 1.0) for v in q] for q in quats]
    axis = max(range(4), key=lambda i: min(abs(q[i]) for q in quats))
    # The left-out component is worked out from the others, which is only exact while it is not small.
    steady = min(abs(q[axis]) for q in quats) > 0.4 and \
        max(abs(q[i]) for q in quats for i in _others(axis)) < 0.7
    scale = (1 << channel.quat_bits) / _QUAT_RANGE
    top = (1 << channel.quat_bits) - 1
    channel.axes, channel.parts = [], [[], [], []]
    for q in quats:
        if not steady:
            axis = max(range(4), key=lambda i: abs(q[i]))
        # The sign lives in the axis code. A track that keeps its axis keeps q as it is.
        channel.axes.append(axis << 1 | (q[axis] >= 0))
        for part, i in zip(channel.parts, _others(axis)):
            part.append(min(max(round((q[i] + _QUAT_RANGE / 2) * scale), 0), top))
    return channel


def set_floats(channel, tracks):
    """Quantises the floats of a channel. Angles wrap; anything else must lie in the range."""
    low, width = channel.float_range()
    top = (1 << channel.bits) - 1
    channel.floats = []
    for values in tracks:
        out = []
        for v in values:
            if channel.type == ANGLE:
                v = (v + math.pi) % (2 * math.pi) - math.pi
            n = round((v - low) / width * top) if width else 0
            if not -1 <= n <= top + 1:
                raise ValueError(f"channel {channel.id}: {v:g} is outside {low:g}..{low + width:g}")
            out.append(min(max(n, 0), top))
        channel.floats.append(out)
    return channel


# ---------------------------------------------------------------------------
# Command line

STREAMS = ("m_StateOffset", "m_QuatOffset", "m_GroundOffset", "m_PoseDataOffset")


def check(path):
    """Packs every stream of a scene again: all must come back as they were."""
    from tools.port.scene import anm
    db = anm.parse(open(path, "rb").read()).database
    seen, same, bad = {}, 0, []
    for header in db.headers:
        for key in STREAMS:
            offset = header[key]
            if offset == -1 or offset in seen:
                continue
            channels, length = decode(db.data, offset, header["m_Frames"])
            seen[offset] = length
            mine, other = (int.from_bytes(encode(channels, header["m_Frames"], fill), "little") for fill in (0, 0xFF))
            unused = mine ^ other
            if int.from_bytes(db.data[offset:offset + length], "little") | unused == mine | unused:
                same += 1
            else:
                bad.append((header["name"], key))
    covered = sum(length + (length & 1) for length in seen.values())
    print(f"{os.path.basename(path)}: {len(db.headers)} animations, {same} of {len(seen)} streams identical,"
          f" {covered} of {len(db.data)} bytes" + "".join(f"\n  {n} {k}" for n, k in bad[:5]))
    return not bad


def main(argv):
    if len(argv) >= 2 and argv[0] == "check":
        return 0 if all([check(path) for path in argv[1:]]) else 1
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
