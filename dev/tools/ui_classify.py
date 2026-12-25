"""Classify ui_reconcile findings: concatenated names (all indices exist), vanilla HUD widgets, or really missing."""
import argparse, os, re, subprocess, sys, pathlib
from itertools import islice
REPO = pathlib.Path(__file__).resolve().parents[2]
DEFAULT_UI = str(pathlib.Path.home() / "DayZ-Modding-Knowledge-Pack" / "tools" / "dayz-script-validator" / "scripts" / "ui_reconcile.py")
ROOT = str(REPO / "NexoDM")
DEFAULT_VANILLA = pathlib.Path(r"P:\gui\layouts\day_z_hud.layout")
parser = argparse.ArgumentParser(description="Classify ui_reconcile findings.")
parser.add_argument("--vanilla-layout", metavar="FILE", type=pathlib.Path,
                    default=DEFAULT_VANILLA,
                    help="path to vanilla day_z_hud.layout (default: %(default)s)")
parser.add_argument("--reconcile-script", metavar="FILE", type=pathlib.Path,
                    help="trusted local ui_reconcile.py (default: Knowledge Pack under your home directory)")
args = parser.parse_args()
# A relative filename can start with a dash; pass an absolute script path to Python.
validator = str(args.reconcile_script.absolute()) if args.reconcile_script is not None else DEFAULT_UI
VALIDATOR_TIMEOUT_SECONDS = 120
try:
    p = subprocess.run(
        [sys.executable, validator, ROOT],
        capture_output=True,
        # A Windows pipe may otherwise inherit a legacy code page.
        env=dict(os.environ, PYTHONIOENCODING="utf-8"),
        timeout=VALIDATOR_TIMEOUT_SECONDS,
    )
except subprocess.TimeoutExpired:
    print(
        "ui_classify: validator %s exceeded deadline %ss (timeout)"
        % (validator, VALIDATOR_TIMEOUT_SECONDS),
        file=sys.stderr,
    )
    sys.exit(1)


def die(msg):
    sys.stderr.write("ui_classify: cannot trust ui_reconcile report: %s\n" % msg)
    stderr = p.stderr.decode("utf-8", errors="replace").replace("\r\n", "\n").replace("\r", "\n")
    if stderr.strip():
        sys.stderr.write("--- ui_reconcile stderr ---\n%s\n" % stderr.rstrip("\n"))
    else:
        sys.stderr.write("ui_reconcile stderr: <empty>\n")
    sys.stderr.write("ui_reconcile exit code: %r\n" % p.returncode)
    sys.stderr.write("Fix the ui_reconcile invocation (python: %s, script: %s) and re-run.\n" % (sys.executable, validator))
    sys.exit(1)

try:
    stdout = p.stdout.decode("utf-8")
except UnicodeDecodeError as exc:
    die("invalid UTF-8 in stdout at byte offset %d" % exc.start)

addon = ROOT
footer = re.compile(r"^\s*->\s*(\d+)\s+FAIL,\s*(\d+)\s+WARN\s*$", re.M)
lines = stdout.rstrip().splitlines()
begin = None
foot = None
head_count = 0
foot_count = 0
for i, line in enumerate(lines):
    if line.startswith("== "):
        head_count += 1
        if line == f"== {addon}":
            begin = i
    m = footer.match(line)
    if m:
        foot_count += 1
        foot = (i, int(m.group(1)), int(m.group(2)))

if head_count > 1:
    die("multiple top-level report headers (%d) for addon %r in stdout" % (head_count, addon))
if begin is None:
    die("no report header '%s' for addon %r in stdout" % ("== ...", addon))
if foot is None:
    die("no anchored footer '-> N FAIL, N WARN' for addon %r" % addon)
if foot_count > 1:
    die("multiple anchored footers (%d) in stdout" % foot_count)
if foot[0] < begin:
    die("footer at line %d precedes header at line %d" % (foot[0] + 1, begin + 1))
if foot[0] != len(lines) - 1:
    die("unexpected output after the report footer")
fails, warns = foot[1], foot[2]
expect = 1 if fails else (2 if warns else 0)
if p.returncode != expect:
    die("exit code %r incoherent with footer (%d FAIL, %d WARN -> expected %d)"
        % (p.returncode, fails, warns, expect))
finding_header = re.compile(r"   \[(FAIL|WARN)\] (\S+)  \S.*")
observed = {"FAIL": 0, "WARN": 0}
for line in islice(lines, begin + 1, foot[0]):
    match = finding_header.fullmatch(line)
    if match:
        observed[match[1]] += 1
if (observed["FAIL"], observed["WARN"]) != (fails, warns):
    die("finding-header count (%d FAIL, %d WARN) disagrees with footer %d FAIL, %d WARN"
        % (observed["FAIL"], observed["WARN"], fails, warns))
# Widget declarations, not mentions in properties, strings or comments.
_LAYOUT_NOISE = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"', re.S)
_LAYOUT_DECL = re.compile(r"^[ \t]*\w*WidgetClass[ \t]+([A-Za-z_]\w*)\s*\{", re.M)


def extract_widget_names(text):
    def mask(match):
        matched = match.group()
        if "\n" not in matched:
            return " " * len(matched)
        return "\n".join(" " * len(part) for part in matched.split("\n"))

    clean = _LAYOUT_NOISE.sub(mask, text.removeprefix("\ufeff"))
    return set(_LAYOUT_DECL.findall(clean))


def matching_indices(names, prefix):
    pattern = re.compile(re.escape(prefix) + r"(\d+)")
    exact_str_prefix = type(prefix) is str
    hits = [
        match[1]
        for name in names
        if (
            match := None
            if exact_str_prefix and type(name) is str and not name.startswith(prefix)
            else pattern.fullmatch(name)
        )
    ]
    return sorted(hits, key=lambda suffix: (int(suffix), suffix))


mod_layouts = None
van = None


def get_mod_layouts():
    global mod_layouts
    if mod_layouts is None:
        names = set()
        for f in (REPO / "NexoDM/gui/layouts").glob("*.layout"):
            try:
                layout = f.read_text(encoding="utf-8")
            except UnicodeDecodeError:
                print(f"ui_classify: invalid UTF-8 in mod layout {f.relative_to(REPO)}",
                      file=sys.stderr)
                sys.exit(1)
            except OSError as exc:
                print(f"ui_classify: cannot read mod layout {f.relative_to(REPO)}: "
                      f"{exc.strerror or type(exc).__name__}", file=sys.stderr)
                sys.exit(1)
            names.update(extract_widget_names(layout))
        mod_layouts = names
    return mod_layouts


def get_vanilla():
    global van
    if van is None:
        try:
            van = extract_widget_names(args.vanilla_layout.read_text(encoding="utf-8"))
        except UnicodeDecodeError:
            print(f"ui_classify: invalid UTF-8 in vanilla layout {args.vanilla_layout}; "
                  "pass --vanilla-layout FILE with a readable UTF-8 vanilla "
                  "day_z_hud.layout", file=sys.stderr)
            sys.exit(1)
        except OSError as exc:
            print(f"ui_classify: cannot read vanilla layout {args.vanilla_layout}: "
                  f"{exc.strerror or type(exc).__name__}; pass --vanilla-layout FILE "
                  "with a readable vanilla day_z_hud.layout", file=sys.stderr)
            sys.exit(1)
    return van


LOC_RE = re.compile(r"^   \[(FAIL|WARN)\] (\S+)  (\S+(?: +\S+)*:\d+)$")


def _preflight_locations(report_lines):
    """Parse every [FAIL]/[WARN] location and validate it before any output.

    Checks that the source file exists and is readable, the line number is
    one-based and within range. Dies via the classifier's existing die(msg)
    on the first bad location with a message naming the specific location.
    Returns a list of (sev, rule, f, ln, src_line) in report order.
    """
    locations = []
    cache = {}
    for line in report_lines:
        m = LOC_RE.fullmatch(line)
        if not m:
            header = finding_header.fullmatch(line)
            if header and header[2] in ("UI-FINDANYWIDGET-CASE", "UI-FINDANYWIDGET-UNRESOLVED"):
                die(f"{header[2]} finding has no valid source line: {line.strip()}")
            continue
        sev, rule, location = m.groups()
        f, ln = location.rsplit(":", 1)
        try:
            n = int(ln)
        except ValueError:
            die(f"bad location {f}:{ln}: invalid line number")
        src_path = REPO / "NexoDM" / f
        if n <= 0:
            die(f"bad location {f}:{ln}: line number must be one-based")
        if src_path not in cache:
            try:
                cache[src_path] = src_path.read_text(encoding="utf-8").splitlines()
            except UnicodeDecodeError:
                die(f"bad location {f}:{ln}: invalid UTF-8 in source")
            except OSError as e:
                die(f"bad location {f}:{ln}: source not readable ({type(e).__name__})")
        lines = cache[src_path]
        if n > len(lines):
            die(f"bad location {f}:{ln}: beyond end of {f} ({len(lines)} lines)")
        locations.append((sev, rule, f, ln, lines[n - 1]))
    return locations


buffered = []
for sev, rule, f, ln, src in _preflight_locations(islice(lines, begin, foot[0] + 1)):
    nm = re.search(r'FindAnyWidget\(\s*"([^"]+)"\s*(\+)?', src)
    if not nm:
        buffered.append(" ".join((sev, rule, f"{f}:{ln}", "?", src.strip()[:100])))
        continue
    name, concat = nm.group(1), bool(nm.group(2))
    if concat:
        idx = matching_indices(get_mod_layouts(), name)
        verdict = "CONCAT indices=" + ",".join(idx)
    elif name in get_vanilla():
        verdict = "VANILLA day_z_hud.layout"
    elif name in get_mod_layouts():
        verdict = "IN-MOD-LAYOUT"
    else:
        verdict = "MISSING"
    buffered.append(" ".join((sev, rule, f"{f}:{ln}", name, verdict)))
sys.stdout.write("".join(line + "\n" for line in buffered))
