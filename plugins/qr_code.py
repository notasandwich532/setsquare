# name: QR Code
# description: A QR code of some text or a link, drawn as filled outlines
# menu: Codes
# version: 1.1
# requires: 0.7
# toolbar: yes
#
# A Setsquare plugin. Install it with Macros > Install Plugin... (or run it as a macro). What it
# makes is kept as one generated feature: right-click it to edit it (new text, size...), or make it
# plain.
#
# The code is drawn as the outlines of its dark areas (no stroke), filled, with a square
# (construction) round it. All of it is held rigidly as one: it moves as a whole (by its square or
# any corner), nothing in it on its own. Edit it to change its size.
#
# Where it goes: select a square first (4 lines, at any angle: it's put in it, turned with it), or
# 2 opposite corners (upright, the largest square between them), then run it. The form starts
# from there. Nothing selected: the form's x, y, size and angle. A square it's put in is made
# construction (drawn, its lines would run into the code and spoil it).
#
#   text              what it says: a link, or any text (UTF-8)
#   error correction  L, M, Q or H: how much of it can be damaged and still read (7, 15, 25, 30%)
#   size              its width (mm), without the quiet zone: leave 4 modules clear round it
#   x, y              its bottom-left corner
#   angle             how far it's turned (degrees, anticlockwise)
#   hold angle        kept at that angle (its bottom edge level, or a dimension to the X axis);
#                     off: it can be turned too
#   color             of its dark modules
#
# The encoding (byte mode, versions 1 to 40, the smallest that fits; the mask chosen by the
# standard's penalty rules) is written out here, so the plugin needs nothing installed.
import math

# --- encoding ---------------------------------------------------------------------------------

# Per version (1..40): error correction codewords per block, and the number of blocks.
ECC_PER_BLOCK = {
    "L": [7, 10, 15, 20, 26, 18, 20, 24, 30, 18, 20, 24, 26, 30, 22, 24, 28, 30, 28, 28,
          28, 28, 30, 30, 26, 28, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30],
    "M": [10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22, 24, 24, 28, 28, 26, 26, 26,
          26, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28],
    "Q": [13, 22, 18, 26, 18, 24, 18, 22, 20, 24, 28, 26, 24, 20, 30, 24, 28, 28, 26, 30,
          28, 30, 30, 30, 30, 28, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30],
    "H": [17, 28, 22, 16, 22, 28, 26, 26, 24, 28, 24, 28, 22, 24, 24, 30, 28, 28, 26, 28,
          30, 24, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30],
}
BLOCKS = {
    "L": [1, 1, 1, 1, 1, 2, 2, 2, 2, 4, 4, 4, 4, 4, 6, 6, 6, 6, 7, 8,
          8, 9, 9, 10, 12, 12, 12, 13, 14, 15, 16, 17, 18, 19, 19, 20, 21, 22, 24, 25],
    "M": [1, 1, 1, 2, 2, 4, 4, 4, 5, 5, 5, 8, 9, 9, 10, 10, 11, 13, 14, 16,
          17, 17, 18, 20, 21, 23, 25, 26, 28, 29, 31, 33, 35, 37, 38, 40, 43, 45, 47, 49],
    "Q": [1, 1, 2, 2, 4, 4, 6, 6, 8, 8, 8, 10, 12, 16, 12, 17, 16, 18, 21, 20,
          23, 23, 25, 27, 29, 34, 34, 35, 38, 40, 43, 45, 48, 51, 53, 56, 59, 62, 65, 68],
    "H": [1, 1, 2, 4, 4, 4, 5, 6, 8, 8, 11, 11, 16, 16, 18, 16, 19, 21, 25, 25,
          25, 34, 30, 32, 35, 37, 40, 42, 45, 48, 51, 54, 57, 60, 63, 66, 70, 74, 77, 81],
}
FORMAT_LEVEL = {"L": 1, "M": 0, "Q": 3, "H": 2}


def raw_modules(ver):  # the modules left for data (and its error correction)
    n = (16 * ver + 128) * ver + 64
    if ver >= 2:
        align = ver // 7 + 2
        n -= (25 * align - 10) * align - 55
        if ver >= 7:
            n -= 36
    return n


def data_codewords(ver, level):
    return raw_modules(ver) // 8 - ECC_PER_BLOCK[level][ver - 1] * BLOCKS[level][ver - 1]


def gf_mul(x, y):  # in GF(2^8), modulo x^8 + x^4 + x^3 + x^2 + 1
    z = 0
    for i in reversed(range(8)):
        z = (z << 1) ^ ((z >> 7) * 0x11D)
        z ^= ((y >> i) & 1) * x
    return z


def rs_divisor(degree):
    result = [0] * (degree - 1) + [1]
    root = 1
    for _ in range(degree):
        for j in range(degree):
            result[j] = gf_mul(result[j], root)
            if j + 1 < degree:
                result[j] ^= result[j + 1]
        root = gf_mul(root, 0x02)
    return result


def rs_remainder(data, divisor):
    result = [0] * len(divisor)
    for b in data:
        factor = b ^ result.pop(0)
        result.append(0)
        for i, coef in enumerate(divisor):
            result[i] ^= gf_mul(coef, factor)
    return result


def alignment_positions(ver):
    if ver == 1:
        return []
    count = ver // 7 + 2
    step = (ver * 8 + count * 3 + 5) // (count * 4 - 4) * 2
    size = ver * 4 + 17
    return [6] + [size - 7 - i * step for i in range(count - 1)][::-1]


def encode(text, level):
    """The QR code of `text` at error correction `level`: rows (top first) of booleans (dark)."""
    data = text.encode("utf-8")
    for ver in range(1, 41):
        count_bits = 8 if ver < 10 else 16
        capacity = data_codewords(ver, level) * 8
        if 4 + count_bits + 8 * len(data) <= capacity:
            break
    else:
        raise ValueError("too much text for a QR code (%d bytes)" % len(data))

    # The bits: byte mode, the length, the bytes; ended, padded.
    bits = []

    def put(value, n):
        bits.extend((value >> i) & 1 for i in reversed(range(n)))

    put(0b0100, 4)
    put(len(data), count_bits)
    for b in data:
        put(b, 8)
    put(0, min(4, capacity - len(bits)))
    put(0, -len(bits) % 8)
    pad = 0xEC
    while len(bits) < capacity:
        put(pad, 8)
        pad ^= 0xEC ^ 0x11
    codewords = [int("".join(map(str, bits[i:i + 8])), 2) for i in range(0, len(bits), 8)]

    # Error correction, block by block, interleaved.
    blocks_n = BLOCKS[level][ver - 1]
    ecc_len = ECC_PER_BLOCK[level][ver - 1]
    raw = raw_modules(ver) // 8
    short_n = blocks_n - raw % blocks_n
    short_len = raw // blocks_n
    divisor = rs_divisor(ecc_len)
    blocks, k = [], 0
    for i in range(blocks_n):
        dat = codewords[k:k + short_len - ecc_len + (0 if i < short_n else 1)]
        k += len(dat)
        ecc = rs_remainder(dat, divisor)
        if i < short_n:
            dat.append(0)
        blocks.append(dat + ecc)
    stream = []
    for i in range(len(blocks[0])):
        for j, block in enumerate(blocks):
            if i != short_len - ecc_len or j >= short_n:
                stream.append(block[i])

    # The patterns.
    size = ver * 4 + 17
    dark = [[False] * size for _ in range(size)]
    fixed = [[False] * size for _ in range(size)]  # (not data)

    def mark(x, y, on):
        dark[y][x] = on
        fixed[y][x] = True

    for i in range(size):
        mark(6, i, i % 2 == 0)
        mark(i, 6, i % 2 == 0)
    for cx, cy in ((3, 3), (size - 4, 3), (3, size - 4)):
        for dy in range(-4, 5):
            for dx in range(-4, 5):
                x, y = cx + dx, cy + dy
                if 0 <= x < size and 0 <= y < size:
                    mark(x, y, max(abs(dx), abs(dy)) not in (2, 4))
    places = alignment_positions(ver)
    last = len(places) - 1
    for i, ay in enumerate(places):
        for j, ax in enumerate(places):
            if (i, j) in ((0, 0), (0, last), (last, 0)):
                continue
            for dy in range(-2, 3):
                for dx in range(-2, 3):
                    mark(ax + dx, ay + dy, max(abs(dx), abs(dy)) != 1)

    def format_bits(mask):
        value = FORMAT_LEVEL[level] << 3 | mask
        rem = value
        for _ in range(10):
            rem = (rem << 1) ^ ((rem >> 9) * 0x537)
        return (value << 10 | rem) ^ 0x5412

    def put_format(mask):
        f = format_bits(mask)
        bit = lambda i: (f >> i) & 1 == 1
        for i in range(6):
            mark(8, i, bit(i))
        mark(8, 7, bit(6))
        mark(8, 8, bit(7))
        mark(7, 8, bit(8))
        for i in range(9, 15):
            mark(14 - i, 8, bit(i))
        for i in range(8):
            mark(size - 1 - i, 8, bit(i))
        for i in range(8, 15):
            mark(8, size - 15 + i, bit(i))
        mark(8, size - 8, True)

    put_format(0)  # (for now: marks where it goes)
    if ver >= 7:
        rem = ver
        for _ in range(12):
            rem = (rem << 1) ^ ((rem >> 11) * 0x1F25)
        v = ver << 12 | rem
        for i in range(18):
            on = (v >> i) & 1 == 1
            a, b = size - 11 + i % 3, i // 3
            mark(a, b, on)
            mark(b, a, on)

    # The data, up and down in pairs of columns from the right.
    i, total = 0, len(stream) * 8
    right = size - 1
    while right >= 1:
        if right == 6:
            right = 5
        for vert in range(size):
            for j in range(2):
                x = right - j
                upward = (right + 1) & 2 == 0
                y = size - 1 - vert if upward else vert
                if not fixed[y][x] and i < total:
                    dark[y][x] = (stream[i >> 3] >> (7 - (i & 7))) & 1 == 1
                    i += 1
        right -= 2

    masks = [
        lambda x, y: (x + y) % 2 == 0,
        lambda x, y: y % 2 == 0,
        lambda x, y: x % 3 == 0,
        lambda x, y: (x + y) % 3 == 0,
        lambda x, y: (x // 3 + y // 2) % 2 == 0,
        lambda x, y: x * y % 2 + x * y % 3 == 0,
        lambda x, y: (x * y % 2 + x * y % 3) % 2 == 0,
        lambda x, y: ((x + y) % 2 + x * y % 3) % 2 == 0,
    ]

    def masked(m):
        put_format(m)
        f = masks[m]
        return [[dark[y][x] != (not fixed[y][x] and f(x, y)) for x in range(size)] for y in range(size)]

    def penalty(g):
        score = 0
        lines = g + [list(col) for col in zip(*g)]
        for line in lines:  # runs of five or more alike; finder-like patterns
            run = 1
            for a, b in zip(line, line[1:]):
                if a == b:
                    run += 1
                else:
                    if run >= 5:
                        score += run - 2
                    run = 1
            if run >= 5:
                score += run - 2
            s = "".join("1" if c else "0" for c in line)
            score += 40 * (s.count("10111010000") + s.count("00001011101"))
        for y in range(size - 1):  # 2x2 blocks alike
            for x in range(size - 1):
                if g[y][x] == g[y][x + 1] == g[y + 1][x] == g[y + 1][x + 1]:
                    score += 3
        darks = sum(map(sum, g))
        score += abs(darks * 20 - size * size * 10) // (size * size) * 10
        return score

    best = min(range(8), key=lambda m: penalty(masked(m)))
    return masked(best)


# --- drawing ----------------------------------------------------------------------------------

def outlines(grid):
    """The outlines of the dark areas (each 4-connected area its own; its holes too), as loops of
    corners (x right, y down, in modules), only where they turn."""
    n = len(grid)
    on = lambda x, y: 0 <= x < n and 0 <= y < n and grid[y][x]
    # Each dark module's edges facing light, run with the dark on the left (x right, y down: so
    # clockwise as seen, round an area; anticlockwise round a hole).
    out = {}  # start corner -> [end corners]
    for y in range(n):
        for x in range(n):
            if not grid[y][x]:
                continue
            if not on(x, y - 1):
                out.setdefault((x + 1, y), []).append((x, y))          # top, leftwards
            if not on(x - 1, y):
                out.setdefault((x, y), []).append((x, y + 1))          # left, down
            if not on(x, y + 1):
                out.setdefault((x, y + 1), []).append((x + 1, y + 1))  # bottom, rightwards
            if not on(x + 1, y):
                out.setdefault((x + 1, y + 1), []).append((x + 1, y))  # right, up
    loops = []
    while out:
        start = next(iter(out))
        loop = [start]
        at, came = start, None
        while True:
            ends = out[at]
            if len(ends) == 1:
                nxt = ends.pop()
            else:  # (two areas meeting at a corner: keep to this one, turning towards the dark)
                dx, dy = at[0] - came[0], at[1] - came[1]
                towards = (at[0] + dy, at[1] - dx)  # (a left turn, with y down)
                nxt = towards if towards in ends else ends[0]
                ends.remove(nxt)
            if not ends:
                del out[at]
            came, at = at, nxt
            if at == start:
                break
            loop.append(at)
        # Only the corners where it turns.
        corners = [p for i, p in enumerate(loop)
                   if (loop[i - 1][0] - p[0]) * (loop[(i + 1) % len(loop)][1] - p[1])
                   != (loop[i - 1][1] - p[1]) * (loop[(i + 1) % len(loop)][0] - p[0])]
        loops.append(corners)
    return loops


def areas(grid):
    """A module in each 4-connected dark area (to fill it from)."""
    n = len(grid)
    seen = [[False] * n for _ in range(n)]
    found = []
    for y in range(n):
        for x in range(n):
            if grid[y][x] and not seen[y][x]:
                found.append((x, y))
                stack = [(x, y)]
                seen[y][x] = True
                while stack:
                    a, b = stack.pop()
                    for c, d in ((a + 1, b), (a - 1, b), (a, b + 1), (a, b - 1)):
                        if 0 <= c < n and 0 <= d < n and grid[d][c] and not seen[d][c]:
                            seen[d][c] = True
                            stack.append((c, d))
    return found


def placed_by_selection():
    """Where the selection says it goes: (x, y, size, angle, how), or None (nothing to go by).
    Two points: opposite corners (upright; not square: the largest square between them, centred).
    Four lines making a square, at any angle: in it (turned with it, the side nearest level as its
    bottom)."""
    sel = app.selection
    lines = [i for i in sel if type(i).__name__ == "Line"]
    points = [i for i in sel if type(i).__name__ == "Point"]
    if len(lines) == 4:
        ends = []  # (the corners: each line's ends, those at the same place as one)
        for l in lines:
            for p in (l.p1, l.p2):
                for e in ends:
                    if math.hypot(e[0] - p.x, e[1] - p.y) < 1e-6:
                        e[2] += 1
                        break
                else:
                    ends.append([p.x, p.y, 1])
        if len(ends) == 4 and all(e[2] == 2 for e in ends):
            cx = sum(e[0] for e in ends) / 4
            cy = sum(e[1] for e in ends) / 4
            ends.sort(key=lambda e: math.atan2(e[1] - cy, e[0] - cx))  # (round it)
            sides = [math.hypot(ends[i - 1][0] - e[0], ends[i - 1][1] - e[1]) for i, e in enumerate(ends)]
            across = [math.hypot(ends[i + 2][0] - ends[i][0], ends[i + 2][1] - ends[i][1]) for i in (0, 1)]
            size = sides[0]
            if size > 0 and all(abs(d - size) < 1e-6 * size for d in sides) and abs(across[0] - across[1]) < 1e-6 * size:
                # The side nearest level: its angle, between -45 and 45 degrees.
                angle = math.degrees(math.atan2(ends[1][1] - ends[0][1], ends[1][0] - ends[0][0]))
                angle = (angle + 45) % 90 - 45
                a = math.radians(angle)
                # Its bottom-left corner: lowest and leftmost, as it's turned.
                bottom_left = min(ends, key=lambda e: (e[0] - cx) * math.cos(a) + (e[1] - cy) * math.sin(a)
                                  + (-(e[0] - cx) * math.sin(a) + (e[1] - cy) * math.cos(a)))
                return bottom_left[0], bottom_left[1], size, round(angle, 9), "in the selected square", lines
        raise ValueError("the 4 selected lines don't make a square: select a square, or 2 opposite corners")
    if len(points) == 2 and not lines:
        p, q = points
        w, h = abs(q.x - p.x), abs(q.y - p.y)
        size = min(w, h)
        if size < 1e-9:
            raise ValueError("the 2 selected corners are in line: they'd make a square of nothing")
        x = min(p.x, q.x) + (w - size) / 2
        y = min(p.y, q.y) + (h - size) / 2
        return x, y, size, 0.0, "between the 2 selected corners", []
    return None


# Run again (edited): where it is (the selection then is no part of it). Else by the selection.
place = None if app.replacing is not None else placed_by_selection()
if place:
    X0, Y0, S0, A0, how, used = place
    note = "Placed %s (its corner, size and angle from it)" % how
else:
    X0, Y0, S0, A0, used = 0.0, 0.0, 30.0, 0.0, []
    note = "To place it, select a square first (at any angle), or 2 opposite corners"
v = app.ask("QR Code", "A QR code of some text or a link. " + note,
            text="https://example.com", error_correction=["M", "L", "Q", "H"],
            size=S0, x=X0, y=Y0, angle=A0, hold_angle=True, color="#000000",
            fresh=["size", "x", "y", "angle"] if place else [])  # (by the selection: not as last time)
if v is not None:
    if not v["text"]:
        raise ValueError("there's no text to encode")
    if v["size"] <= 0:
        raise ValueError("the size must be positive")
    grid = encode(v["text"], v["error_correction"])
    n = len(grid)
    S, X, Y = v["size"], v["x"], v["y"]
    m = S / n
    turn = math.radians(v["angle"])
    ca, sa = math.cos(turn), math.sin(turn)

    def at(u, w):  # (u along its bottom, w up its side, from its bottom-left corner)
        return (X + u * ca - w * sa, Y + u * sa + w * ca)

    with s.batch():  # (checked together at the end: much quicker, for so many)
        # The square it was placed by: construction now (drawn, it would run into the code).
        for line in used:
            line.construction = True
        # The square round it (construction).
        square = s.polyline([at(0, 0), at(S, 0), at(S, S), at(0, S)], closed=True)
        for side in square:
            side.construction = True
        # The dark areas' outlines: no stroke (it would eat into the light modules), filled.
        drawn = []
        for loop in outlines(grid):
            drawn += s.polyline([at(gx * m, (n - gy) * m) for gx, gy in loop], closed=True)
        s.stroke(drawn, width="none")
        s.fill(at=[at((gx + 0.5) * m, (n - gy - 0.5) * m) for gx, gy in areas(grid)], color=v["color"])
        # Held as one: it moves as a whole, nothing in it on its own; and (hold angle) it doesn't
        # turn: its bottom edge level, or at its angle to the X axis.
        s.group(square + drawn)
        if v["hold_angle"]:
            a = (v["angle"] + 180) % 360 - 180  # (-180..180)
            if abs(a) < 1e-9:
                s.horizontal(square[0])
            elif a > 0:
                s.angle(s.x_axis, square[0], value=a)
            else:
                s.angle(square[0], s.x_axis, value=-a)
