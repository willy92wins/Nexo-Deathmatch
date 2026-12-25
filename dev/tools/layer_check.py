"""Module-layer check for NexoDM (the offline linter does not catch this).

Enforce compiles 3_Game -> 4_World -> 5_Mission; a lower module cannot see classes declared in a higher one.
This lists every class declared in the vanilla 5_mission / 4_world trees and in NexoDM's own 5_Mission / 4_World,
then reports any use of those names inside NexoDM files of a lower layer (comments stripped).
Exit 0 = clean; 1 = cross-layer use; 2 = unavailable input. Usage: python dev/tools/layer_check.py [vanilla_scripts_root]
"""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MOD = os.path.join(ROOT, "NexoDM", "scripts")
VAN = sys.argv[1] if len(sys.argv) > 1 else r"P:\scripts"
CLASS = re.compile(r"^[^\S\n]*(?:modded\s+)?class\s+(\w+)", re.M)
WORD = re.compile(r"\w+")
_NONNL_RUN = re.compile(r"[^\r\n]+")

# Keep list allocations bounded while retaining the fast common path.
_FINDALL_SPAN = 4096


class InputError(Exception):
    pass


def _walk_error(err):
    raise InputError(f"cannot read directory: {err.filename}: {err.strerror or err}")


def _read(path):
    try:
        with open(path, encoding="utf-8-sig") as fh:
            return fh.read()
    except UnicodeDecodeError as exc:
        raise InputError(
            f"cannot decode file {path} as UTF-8: {exc.reason}"
        ) from exc
    except OSError as exc:
        raise InputError(f"cannot read file {path}: {exc.strerror or exc}")


def classes_in(folder, snapshot=None):
    names = set()
    for base, dirs, files in os.walk(folder, onerror=_walk_error):
        # os.walk uses this list in place to choose its next directories.
        dirs.sort()
        for f in sorted(files):
            if f.lower().endswith(".c"):
                path = os.path.join(base, f)
                code = strip(_read(path))
                names.update(CLASS.findall(code))
                if snapshot is not None:
                    snapshot.append((path, code))
    return names


def _mask_match(match):
    text = match.group()
    if "\n" not in text and "\r" not in text:
        return " " * len(text)
    return _NONNL_RUN.sub(lambda run: " " * len(run.group()), text)


def strip(txt):
    """Mask comments and strings without moving the physical source lines."""
    non_code = r'"(?:\\.|[^"\\])*"|//[^\r\n]*|/\*.*?\*/'
    return re.sub(
        non_code,
        _mask_match,
        txt,
        flags=re.S,
    )


def check_layer(root, layer, label, snapshot=None):
    path = os.path.join(root, layer)
    if not os.path.isdir(path):
        raise InputError(f"missing {label} layer directory: {path}")
    return classes_in(path, snapshot)


def main():
    van = {}
    for layer, label in (("3_game", "vanilla 3_game"), ("4_world", "vanilla 4_world"), ("5_mission", "vanilla 5_mission")):
        van[layer] = check_layer(VAN, layer, label)
        if not van[layer]:
            raise InputError(f"no vanilla classes in layer: {os.path.join(VAN, layer)}")
    mod = {}
    # Reuse the same source text for declarations and uses in the two
    # lower layers; higher and vanilla layers only need class names.
    snapshots = {"3_Game": [], "4_World": []}
    for layer, label in (("3_Game", "mod 3_Game"), ("4_World", "mod 4_World"), ("5_Mission", "mod 5_Mission")):
        mod[layer] = check_layer(MOD, layer, label, snapshots.get(layer))

    higher = {
        "3_Game": (van["4_world"] | van["5_mission"] | mod["4_World"] | mod["5_Mission"]) - van["3_game"] - mod["3_Game"],
        "4_World": (van["5_mission"] | mod["5_Mission"]) - van["3_game"] - van["4_world"] - mod["3_Game"] - mod["4_World"],
    }
    finding_count = 0
    for layer, forbidden in higher.items():
        for path, code in snapshots[layer]:
            occurrences = {}
            # Text mode already normalized CR and CRLF. Count only LF
            # here, retaining Unicode separators and exact physical lines.
            start = 0
            line = 1
            while True:
                end = code.find("\n", start)
                if end == -1:
                    end = len(code)
                span = end - start
                if span:
                    if span <= _FINDALL_SPAN:
                        tokens = WORD.findall(code, start, end)
                    else:
                        tokens = (m.group() for m in WORD.finditer(code, start, end))
                    for token in tokens:
                        if token in forbidden:
                            occurrences.setdefault(token, []).append(line)
                if end == len(code):
                    break
                start = end + 1
                line += 1
            if occurrences:
                relative = os.path.relpath(path, ROOT)
                for name in sorted(occurrences):
                    for line in occurrences[name]:
                        print(f"LAYER {layer} uses {name}: {relative}:{line}")
                        finding_count += 1
    print(f"layer_check: {finding_count} cross-layer uses (vanilla classes: 3_game={len(van['3_game'])} 4_world={len(van['4_world'])} 5_mission={len(van['5_mission'])})")
    return 1 if finding_count else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except InputError as exc:
        print(f"layer_check: error: {exc}", file=sys.stderr)
        sys.exit(2)
