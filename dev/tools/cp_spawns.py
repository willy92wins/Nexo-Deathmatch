"""Propose NexoDM spawn points in vanilla ChernarusPlus zones.

Sources:
  - zone centres: P:\\DZ\\worlds\\chernarusplus\\world\\config.cpp (CfgWorlds Names, position[])
  - ground points: road/sidewalk object instances parsed from P:\\DZ\\worlds\\chernarusplus\\world\\chernarusplus.wrp
    (wrp_object_parser.py --roads-only) -> pos [x, y, z]; y = object origin on the road surface
  - building clearance: dayzOffline.chernarusplus\\mapgrouppos.xml (vanilla mission, Steam DayZServer)
"""
from bisect import bisect_left
import json, math, os, sys, tempfile
import xml.etree.ElementTree as ET

USAGE = "usage: cp_spawns.py roads.json output.json [--full-maps] [--mapgrouppos FILE]"


def parse_args(argv):
    if len(argv) < 3:
        sys.exit(USAGE)
    roads, out = argv[1], argv[2]
    full_maps = False
    mapgrouppos = None
    i = 3
    while i < len(argv):
        arg = argv[i]
        if arg == "--full-maps":
            if full_maps:
                sys.exit("error: duplicate option --full-maps\n" + USAGE)
            full_maps = True
            i += 1
        elif arg == "--mapgrouppos":
            if mapgrouppos is not None:
                sys.exit("error: duplicate option --mapgrouppos\n" + USAGE)
            if i + 1 >= len(argv) or not argv[i + 1] or argv[i + 1].startswith("-"):
                sys.exit("error: --mapgrouppos requires a FILE value\n" + USAGE)
            mapgrouppos = argv[i + 1]
            i += 2
        elif arg.startswith("-"):
            sys.exit("error: unknown option %s\n%s" % (arg, USAGE))
        else:
            sys.exit("error: unexpected argument %s\n%s" % (arg, USAGE))
    return roads, out, full_maps, mapgrouppos


ROADS, OUT, FULL_MAPS, MGP_OVERRIDE = parse_args(sys.argv)
MGP = MGP_OVERRIDE if MGP_OVERRIDE is not None else r"C:\Program Files (x86)\Steam\steamapps\common\DayZServer\mpmissions\dayzOffline.chernarusplus\mapgrouppos.xml"
ZONES = [
    ("Kamyshovo", 12170.0, 3458.0, "Settlement_Kamyshovo"),
    ("Vybor", 3909.8311, 9019.6143, "Settlement_Vybor"),
    ("Pavlovo_Militar", 2016.0, 3408.0, "Local_MB_Pavlovo"),
    ("Grishino", 5980.0, 10257.0, "Settlement_Grishino"),
]
R_MIN, R_MAX = 20.0, 110.0
CLEAR_BLD = 9.0
SPREAD = 10.0
GROUPS, PER = 3, 5


def die(msg):
    # Fail closed: nonzero exit, no destination change (we exit before any write).
    sys.exit(msg)


def validate_distinct_output(roads, map_xml, destination):
    """Reject an output that names either source, including path aliases."""
    def _norm(path):
        return os.path.normcase(os.path.realpath(path))

    dest_norm = _norm(destination)
    for label, src in (("roads.json", roads), ("mapgrouppos.xml", map_xml)):
        same = _norm(src) == dest_norm
        if not same:
            try:
                same = os.path.samefile(src, destination)
            except OSError:
                # A nonexistent output is normal. Leave I/O diagnostics to the readers/writer.
                pass
        if same:
            sys.exit("destination aliases input %s: %s; choose a different output path"
                     % (label, destination))


validate_distinct_output(ROADS, MGP, OUT)


def load_buildings(path):
    """Return (name, x, z) rows near each zone, in document order.

    Vanilla mapgrouppos.xml has direct <group> children under <map>,
    each carrying name="..." and pos="x y z" with three finite
    numbers. Anything that does not match that shape is rejected: a truncated
    or malformed document (XML parse error), a wrong root element, a group
    without a usable name/position, or zero usable rows. We never fall back
    to line regexes, because a truncated tail used to yield silently empty
    clearance data.
    """
    by_zone = [[] for _ in ZONES]
    centres = [(cx, cz) for _, cx, cz, _ in ZONES]
    radius = R_MAX + 40
    state = {"depth": 0, "root_tag": None, "group_idx": -1, "root_seen": False}
    err = [None]

    def _fail(msg):
        if err[0] is None:
            err[0] = msg

    class _Target:
        def start(self, tag, attrs):
            depth = state["depth"]
            if depth == 0 and not state["root_seen"]:
                state["root_seen"] = True
                state["root_tag"] = tag
                state["depth"] = 1
                return
            if depth == 1 and tag == "group" and state["root_tag"] == "map":
                idx = state["group_idx"] + 1
                state["group_idx"] = idx
                if err[0] is None:
                    name = attrs.get("name")
                    pos = attrs.get("pos")
                    if not name:
                        _fail("mapgrouppos.xml group #%d missing name attribute" % idx)
                    elif not name.strip():
                        _fail("mapgrouppos.xml group #%d blank name attribute" % idx)
                    elif pos is None:
                        _fail("mapgrouppos.xml group %r missing pos attribute" % name)
                    else:
                        parts = pos.split()
                        if len(parts) != 3:
                            _fail("mapgrouppos.xml group %r has pos=%r, expected 3 numbers" % (name, pos))
                        else:
                            try:
                                x, y, z = (float(p) for p in parts)
                            except ValueError:
                                _fail("mapgrouppos.xml group %r has non-numeric pos=%r" % (name, pos))
                            else:
                                if all(map(math.isfinite, (x, y, z))):
                                    for i, (cx, cz) in enumerate(centres):
                                        dx = x - cx
                                        if not -radius < dx < radius:
                                            continue
                                        if math.hypot(dx, z - cz) < radius:
                                            by_zone[i].append((name, x, z))
                                else:
                                    _fail("mapgrouppos.xml group %r has non-finite pos=%r" % (name, pos))
            state["depth"] = depth + 1

        def end(self, tag):
            state["depth"] -= 1

        def data(self, data):
            pass

        def close(self):
            pass

    parser = ET.XMLParser(target=_Target())
    try:
        ET.parse(path, parser=parser)
    except FileNotFoundError:
        die("mapgrouppos.xml not found: %s" % path)
    except ET.ParseError as exc:
        die("mapgrouppos.xml is malformed/truncated: %s" % exc)
    except (LookupError, ValueError) as exc:
        die("mapgrouppos.xml has an unsupported XML encoding: %s" % exc)
    except OSError as exc:
        die("mapgrouppos.xml unreadable: %s" % exc)

    if not state["root_seen"]:
        die("mapgrouppos.xml has no <group> elements under <map>")
    if state["root_tag"] != "map":
        die("mapgrouppos.xml root element is <%s>, expected <map>" % state["root_tag"])

    if err[0] is not None:
        die(err[0])

    if state["group_idx"] < 0:
        die("mapgrouppos.xml has no <group> elements under <map>")

    return by_zone


def nearest_building(near_b, xs, x, z):
    """Use the nearest X entries first; an X gap bounds distance below."""
    if xs is None:
        return min((math.hypot(b[1] - x, b[2] - z) for b in near_b), default=99)
    hi = bisect_left(xs, x)
    lo = hi - 1
    best = math.inf
    while lo >= 0 or hi < len(xs):
        left = x - xs[lo] if lo >= 0 else math.inf
        right = xs[hi] - x if hi < len(xs) else math.inf
        if min(left, right) > best:
            break
        if lo >= 0 and (hi == len(xs) or left <= right):
            b = near_b[lo]
            lo -= 1
        else:
            b = near_b[hi]
            hi += 1
        best = min(best, math.hypot(b[1] - x, b[2] - z))
    return best

def assign_farthest_first(candidates, groups):
    """Bucket nonempty candidates in input order; earlier seeds win ties."""
    first = max(candidates, key=lambda row: row[3])
    sx, sz = first[0], first[2]
    nearest = [math.hypot(row[0] - sx, row[2] - sz) for row in candidates]
    owner = [0] * len(candidates)
    for group in range(1, groups):
        # Reuse the nearest distance both to choose and to assign each seed.
        seed = candidates[max(range(len(candidates)), key=nearest.__getitem__)]
        sx, sz = seed[0], seed[2]
        for i, row in enumerate(candidates):
            distance = math.hypot(row[0] - sx, row[2] - sz)
            if distance < nearest[i]:
                nearest[i] = distance
                owner[i] = group
    buckets = [[] for _ in range(groups)]
    for row, group in zip(candidates, owner):
        buckets[group].append(row)
    return buckets


def load_roads(path):
    """Validate every row, then retain it only within matching zone radii."""
    def unique_keys(pairs):
        # Keep the normal path in dict construction; find the name only on error.
        result = dict(pairs)
        if len(result) != len(pairs):
            seen = set()
            for key, _ in pairs:
                if key in seen:
                    raise ValueError(f"duplicate JSON key {key!r}")
                seen.add(key)
        return result

    try:
        with open(path, encoding="utf-8") as road_file:
            try:
                report = json.load(road_file, object_pairs_hook=unique_keys)
            except ValueError as exc:
                die("roads.json: invalid JSON: %s" % exc)
    except FileNotFoundError:
        die("roads.json not found: %s" % path)
    except OSError as exc:
        die("roads.json unreadable: %s: %s" % (path, exc.strerror or type(exc).__name__))
    if not isinstance(report, dict):
        die("roads.json: expected an object at the root")
    objects = report.get("objects")
    if not isinstance(objects, list):
        die("roads.json: 'objects' must be a list, got %s" % type(objects).__name__)
    # Reject malformed exports before replacing the destination. True bridges still need no position.
    roads_by_zone = [[] for _ in ZONES]
    strips = tuple((zone[1], zone[2], rows) for zone, rows in zip(ZONES, roads_by_zone))
    for idx, road in enumerate(objects):
        if not isinstance(road, dict):
            die("roads.json object #%d is not an object (got %r)" % (idx, road))
        is_bridge = road.get("is_bridge")
        if not isinstance(is_bridge, bool):
            die("roads.json object #%d has invalid is_bridge=%r (must be true or false)"
                % (idx, is_bridge))
        if is_bridge:
            continue
        p3d = road.get("p3d")
        if not isinstance(p3d, str) or not p3d.strip():
            die("roads.json object #%d has invalid p3d=%r (must be a nonempty string)"
                % (idx, p3d))
        pos = road.get("pos")
        if not isinstance(pos, list) or len(pos) != 3:
            die("roads.json object #%d p3d=%r has invalid pos=%r (must be a list of 3 numbers)"
                % (idx, p3d, pos))
        for axis, coord in enumerate(pos):
            if isinstance(coord, bool) or not isinstance(coord, (int, float)):
                die("roads.json object #%d p3d=%r has invalid pos[%d]=%r (must be a number)"
                    % (idx, p3d, axis, coord))
            try:
                finite = math.isfinite(coord)
            except OverflowError:
                finite = False
            if not finite:
                die("roads.json object #%d p3d=%r has non-finite pos[%d]=%r"
                    % (idx, p3d, axis, coord))
        x = pos[0]
        retained = None
        for cx, cz, rows in strips:
            dx = x - cx
            if dx < -R_MAX or dx > R_MAX:
                continue
            r = math.hypot(dx, pos[2] - cz)
            if not (R_MIN <= r <= R_MAX):
                continue
            if retained is None:
                retained = (x, pos[1], pos[2], p3d)
            rows.append(retained)
    return roads_by_zone


roads_by_zone = load_roads(ROADS)


buildings_by_zone = load_buildings(MGP)

out = []
missing_zones = []
world_key = "WorldName" if FULL_MAPS else "World"
for (name, cx, cz, cls), near_b, roads in zip(ZONES, buildings_by_zone, roads_by_zone):
    xs = None
    if len(near_b) >= 16:
        near_b.sort(key=lambda b: b[1])
        xs = [b[1] for b in near_b]
    cand = []
    for x, y, z, p3d in roads:
        dmin = nearest_building(near_b, xs, x, z)
        if dmin < CLEAR_BLD:
            continue
        # The report consumer uses these one-decimal positions, not the input floats.
        ftxt = "%.1f,%.1f,%.1f" % (x, y, z)
        fx, _, fz = map(float, ftxt.split(","))
        if (fx, fz) != (x, z):
            rf = math.hypot(fx - cx, fz - cz)
            if not (R_MIN <= rf <= R_MAX):
                continue
            # Triangle inequality: L1 bounds the rounding shift. Keep numeric
            # slack for zone-local floats and recheck all borderline cases.
            move_bound = abs(x - fx) + abs(z - fz)
            if not (dmin > CLEAR_BLD + move_bound + 1e-6):
                dminf = nearest_building(near_b, xs, fx, fz)
                if dminf < CLEAR_BLD:
                    continue
        cand.append((x, y, z, dmin, p3d.rsplit("\\", 1)[-1], fx, fz, ftxt))
    groups = []
    if not cand:
        if FULL_MAPS:
            missing_zones.append(name)
        else:
            print(f"== {name}: no candidates")
        continue
    buckets = assign_farthest_first(cand, GROUPS)
    for g in range(GROUPS):
        sec = sorted(buckets[g], key=lambda c: -c[3])
        pick = []
        for c in sec:
            # The four coordinate roundings can shrink separation by at
            # most 0.20 (L1); keep slack for floating point at map scale.
            if all(
                (raw_spread := math.hypot(c[0] - p[0], c[2] - p[2])) >= SPREAD
                and (raw_spread > SPREAD + 0.21
                     or math.hypot(c[5] - p[5], c[6] - p[6]) >= SPREAD)
                for p in pick
            ):
                pick.append(c)
            if len(pick) == PER:
                break
        if pick:
            groups.append((g, pick))
    ys = [c[1] for c in cand]
    print(f"== {name} ({cls} {cx},{cz}) buildings={len(near_b)} candidates={len(cand)} "
          f"Y {min(ys):.1f}-{max(ys):.1f}")
    for gi, gp in groups:
        models = repr(sorted({p[4] for p in gp}))
        # A legacy console must not abort an otherwise valid spawn report.
        encoding = getattr(sys.stdout, "encoding", None)
        if encoding:
            models = models.encode(encoding, errors="backslashreplace").decode(encoding)
        print(f"  group {gi+1} ({len(gp)}):", [p[7] for p in gp],
              "clear", [round(p[3], 1) for p in gp], "p3d", models)
    out.append({"Name": name, world_key: "ChernarusPlus", "SpawnRadius": 3,
                "SpawnGroups": [{"Name": f"{name}_{gi+1}",
                                 "Points": [p[7] for p in gp]}
                                for gi, gp in groups]})
if FULL_MAPS and missing_zones:
    sys.exit("missing zones: %s; %s left untouched" % (", ".join(missing_zones), OUT))
if not out:
    sys.exit("no spawn candidates in any zone; %s left untouched" % OUT)

dest = OUT
try:
    tmp_f = tempfile.NamedTemporaryFile(
        "w", encoding="utf-8", delete=False,
        dir=os.path.dirname(os.path.abspath(dest)),
        prefix=os.path.basename(dest) + ".", suffix=".tmp",
    )
    try:
        try:
            json.dump(out, tmp_f, indent=2)
        finally:
            tmp_f.close()
        os.replace(tmp_f.name, dest)
    except BaseException:
        try:
            os.unlink(tmp_f.name)
        except FileNotFoundError:
            pass
        raise
except OSError as exc:
    die("could not write spawn report %s: %s" % (dest, exc.strerror or str(exc)))
