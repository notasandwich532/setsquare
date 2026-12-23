# name: Gear
# description: An involute gear: spur (external), internal (ring) or rack
# menu: Gears
# version: 2.1
# requires: 0.7
# toolbar: yes
#
# A Setsquare plugin. Install it with Macros > Install Plugin... (or run it as a macro). What it
# makes is kept as one generated feature: right-click a tooth to edit it, run it again, or make it
# plain. Type a parameter name (or a sum) into a number and the gear follows it.
#
# Each gear is one rigid group (drag it and it moves and turns as a whole, its teeth staying as
# they are), with its pitch circle (a rack: its pitch line) as construction.
#
#   module          tooth size: the pitch circle's diameter over the number of teeth (mm)
#   pressure angle  of the involute flanks (a rack's: its straight flanks' slope)
#   clearance       root clearance, in modules: the roots are this much deeper than the tips of a
#                   mating gear reach (standard 0.25)
#   backlash        play between mating teeth (mm): each tooth is thinner by half of it at the
#                   pitch circle (an internal gear's spaces wider)
#   rim             an internal gear's rim outside its roots, a rack's back below its roots, in
#                   modules
#   x, y            a gear's centre; a rack's pitch line starts there and runs along x
#   labelled        write the label on it (off: no label)
import math

v = app.ask("Gear", "An involute gear: spur, internal (ring) or rack",
            kind=["spur", "internal", "rack"],
            module=2.0, teeth=20, pressure_angle=["20", "14.5", "25"],
            clearance=0.25, backlash=0.0, rim=3.0,
            x=0.0, y=0.0, filled=True, labelled=False, label="G1")
if v is not None:
    kind = v["kind"]
    m, z = v["module"], v["teeth"]
    c, backlash, rim = v["clearance"], v["backlash"], v["rim"]
    if m <= 0:
        raise ValueError("the module must be positive")
    if z < (1 if kind == "rack" else 6):
        raise ValueError("too few teeth")
    if c < 0 or backlash < 0 or rim <= 0:
        raise ValueError("clearance and backlash can't be negative, and the rim must be positive")
    alpha = math.radians(float(v["pressure_angle"]))
    cx, cy = v["x"], v["y"]
    made = []  # (what's grouped)

    def keep(item):
        made.append(item)
        return item

    def polar(radius, angle):
        return (cx + radius * math.cos(angle), cy + radius * math.sin(angle))

    def construction(item):
        item.construction = True
        return keep(item)

    if kind in ("spur", "internal"):
        r = m * z / 2                  # pitch radius
        rb = r * math.cos(alpha)       # base radius (the involutes unwind from it)
        inv = math.tan(alpha) - alpha  # how far round an involute has turned at the pitch circle
        if kind == "spur":
            # Teeth: solid between their flanks, from the root circle out to the tips.
            low, high = r - (1 + c) * m, r + m
            width = math.pi * m / 2 - backlash / 2  # a tooth, across, at the pitch circle
        else:
            # A ring: the spaces between its teeth are shaped as a spur gear's teeth (its flanks
            # face the other way round them), from its tips inside the pitch circle out to its roots.
            low, high = r - m, r + (1 + c) * m
            width = math.pi * m / 2 + backlash / 2  # a space, across, at the pitch circle
        if low <= 0 or width <= 0:
            raise ValueError("those teeth don't fit: more teeth, or a smaller module or backlash")
        half = width / (2 * r) + inv  # from a lobe's centre line to where its flanks leave the base circle

        centre = keep(s.point(cx, cy))
        lows = []  # per lobe (tooth, or a ring's space): its flanks' points on the low circle
        for i in range(z):
            mid = 2 * math.pi * i / z
            start = low if low > rb * (1 + 1e-9) else None  # (above the base circle: the flank starts there)
            right = keep(s.involute(centre, polar(rb, mid - half), high, start=start))
            left = keep(s.involute(centre, polar(rb, mid + half), high, clockwise=True, start=start))
            keep(s.arc(centre, right.end, left.end))  # across the lobe's outer end
            if start is None:
                # Below the base circle: straight down to the low circle.
                pair = []
                for flank, angle in ((right, mid - half), (left, mid + half)):
                    pair.append(keep(s.line(flank.base, polar(low, angle))).p2)
                lows.append(tuple(pair))
            else:
                lows.append((right.start, left.start))
        for i in range(z):
            keep(s.arc(centre, lows[i][1], lows[(i + 1) % z][0]))  # between this lobe and the next
        construction(s.circle(centre, r))  # the pitch circle
        if kind == "internal":
            outer = keep(s.circle(centre, high + rim * m))  # the rim
        label_at = centre  # (in the group: the label moves with the gear)
        if v["filled"]:
            if kind == "spur":
                fill_at = (cx, cy)
            else:  # (in the rim, out from a tooth's middle)
                fill_at = polar((high + high + rim * m) / 2, math.pi / z)
            s.fill(at=fill_at, color="#4da3ff")
    else:
        # A rack: straight teeth along x, its pitch line from (x, y), z of them, one pitch apart.
        p = math.pi * m
        top, root = cy + m, cy - (1 + c) * m
        back = root - rim * m
        thick = p / 2 - backlash / 2  # a tooth, across, at the pitch line
        tip_half = thick / 2 - m * math.tan(alpha)
        root_half = thick / 2 + (1 + c) * m * math.tan(alpha)
        if tip_half <= 0 or root_half >= p / 2 or thick <= 0:
            raise ValueError("those teeth don't fit: a smaller pressure angle, clearance or backlash")
        length = z * p
        corners = [(cx, root)]
        for i in range(z):
            xc = cx + p / 2 + i * p
            corners += [(xc - root_half, root), (xc - tip_half, top), (xc + tip_half, top), (xc + root_half, root)]
        corners += [(cx + length, root), (cx + length, back), (cx, back)]
        first = keep(s.point(*corners[0]))
        at = first
        for corner in corners[1:]:
            at = keep(s.line(at, corner)).p2
        keep(s.line(at, first))
        construction(s.line((cx, cy), (cx + length, cy)))  # the pitch line
        label_at = keep(s.point(cx + p / 2, (root + back) / 2))
        if v["filled"]:
            s.fill(at=(cx + p / 2, (root + back) / 2), color="#4da3ff")

    s.group(made)
    if v["labelled"] and v["label"]:
        s.text(v["label"], label_at, height=max(m * 1.5, 1.0))
