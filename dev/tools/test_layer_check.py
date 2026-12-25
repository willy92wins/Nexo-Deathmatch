"""Exercise the layer check without a local DayZ installation."""
from contextlib import redirect_stderr, redirect_stdout
import errno
import io
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
import tempfile
import tracemalloc
import unittest
from unittest.mock import Mock, patch


class LayerCheckTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        self.script = root / "dev" / "tools" / "layer_check.py"
        self.script.parent.mkdir(parents=True)
        shutil.copyfile(Path(__file__).with_name("layer_check.py"), self.script)
        self.vanilla = root / "vanilla"
        self.mod = root / "NexoDM" / "scripts"
        for layer in ("3_Game", "4_World", "5_Mission"):
            (self.mod / layer).mkdir(parents=True)
            folder = self.vanilla / layer.lower()
            folder.mkdir(parents=True)
            name = "Van" + layer.replace("_", "")
            (folder / "Vanilla.c").write_text(f"class {name} {{}}\n", encoding="utf-8")

    def test_relpath_computed_once_per_file_with_hits(self):
        low = self.mod / "3_Game" / "Local.c"
        low.write_text("Van5Mission a; Van5Mission b;\nVan5Mission c;\n", encoding="utf-8")
        clean = self.mod / "3_Game" / "Clean.c"
        clean.write_text("// Van5Mission is not a use\nint x;\n", encoding="utf-8")
        real_relpath = os.path.relpath
        calls = []
        out = io.StringIO()

        def counting_relpath(path, start):
            calls.append(os.path.normcase(os.fspath(path)))
            return real_relpath(path, start)

        with (
            patch("os.path.relpath", counting_relpath),
            patch.object(sys, "argv", [str(self.script), str(self.vanilla)]),
            redirect_stdout(out),
        ):
            with self.assertRaises(SystemExit) as result:
                runpy.run_path(str(self.script), run_name="__main__")
        self.assertEqual(result.exception.code, 1)
        self.assertEqual(calls, [os.path.normcase(str(low))])
        self.assertEqual(out.getvalue().count("Van5Mission:"), 3)

    def test_strip_preserves_exact_line_endings_and_masks_unicode(self):
        module = runpy.run_path(str(self.script))
        source = 'a/*x\r\ny\u2028z*/b"q\\"r\rs"//c\u00e9\r\nd\n/*'
        expected = 'a   \r\n     b     \r      \r\nd\n/*'
        self.assertEqual(module["strip"](source), expected)

    def test_strip_single_line_mask_skips_inner_regex(self):
        module = runpy.run_path(str(self.script))
        strip = module["strip"]
        inner = Mock(wraps=module["_NONNL_RUN"])
        single = 'A"x\\"y"B// c\nC/* d */D'
        expected = "A" + " " * 6 + "B" + " " * 4 + "\nC" + " " * 7 + "D"
        with patch.dict(strip.__globals__, {"_NONNL_RUN": inner}):
            self.assertEqual(strip(single), expected)
            inner.sub.assert_not_called()
            self.assertEqual(strip('A/*x\r\ny\rz*/B'), 'A   \r\n \r   B')
            inner.sub.assert_called_once()

    def test_strip_mask_unicode_separators_and_unclosed_tokens(self):
        strip = runpy.run_path(str(self.script))["strip"]
        source = 'A\u2028B\r\n"u\u2029v\u0085\U0001f600"//x\u2028y\nC'
        expected = 'A\u2028B\r\n' + " " * 7 + " " * 5 + '\nC'
        self.assertEqual(strip(source), expected)
        self.assertEqual(len(strip(source)), len(source))
        mixed = 'A"c\nd"Z/*x\r\ny\rz\u2028\u2029\u0085\U0001f600*/Q'
        expected_mixed = 'A  \n  Z   \r\n \r' + " " * 7 + 'Q'
        self.assertEqual(strip(mixed), expected_mixed)
        self.assertEqual(strip('A/* open\nB"open\nC'), 'A/* open\nB"open\nC')
        self.assertEqual(strip("A//eof"), "A" + " " * 5)

    def run_check(self, vanilla=None):
        return subprocess.run(
            [sys.executable, str(self.script), str(vanilla or self.vanilla)],
            capture_output=True, encoding="utf-8", timeout=10,
            env=dict(os.environ, PYTHONIOENCODING="utf-8"),
        )

    def assert_input_error(self, result, layer):
        self.assertEqual(result.returncode, 2, result)
        self.assertIn(layer.casefold(), result.stderr.casefold())
        self.assertNotIn("cross-layer uses", result.stdout)

    def test_valid_refs_and_empty_mod_layers_are_clean(self):
        result = self.run_check()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("0 cross-layer uses", result.stdout)

    def test_existing_cross_layer_diagnostic_is_preserved(self):
        (self.mod / "3_Game" / "Local.c").write_text("Van5Mission example;\n", encoding="utf-8")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertIn("LAYER 3_Game uses Van5Mission:", result.stdout)

    def test_multiline_comments_preserve_line_and_uppercase_extension(self):
        target = self.mod / "3_Game" / "Local.C"
        target.write_bytes(b"/* first\r\n second\r\n third */\r\nVan5Mission entry;\r\n")
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stderr)
        diagnostic = next(line for line in result.stdout.splitlines() if line.startswith("LAYER "))
        self.assertTrue(diagnostic.endswith("Local.C:4"), diagnostic)

    def test_utf8_bom_in_class_declaration(self):
        target = self.mod / "3_Game" / "Local.C"
        target.write_bytes(
            b"// comment\r\nVanillaHigher a;\r\nModHigher b; EmbeddedHigher c;\r\n"
        )
        relative = Path("NexoDM", "scripts", "3_Game", "Local.C")
        for lead in (b"", b"\xef\xbb\xbf"):
            with self.subTest(leading_bom=bool(lead)):
                (self.vanilla / "5_mission" / "BOM.c").write_bytes(
                    lead + b"class VanillaHigher {}\r\n"
                )
                (self.mod / "5_Mission" / "BOM.c").write_bytes(
                    lead + b"class ModHigher {}\r\n\xef\xbb\xbfclass EmbeddedHigher {}\r\n"
                )
                result = self.run_check()
                self.assertEqual(result.returncode, 1, result.stderr)
                self.assertEqual(
                    [line for line in result.stdout.splitlines() if line.startswith("LAYER ")],
                    [
                        f"LAYER 3_Game uses ModHigher: {relative}:3",
                        f"LAYER 3_Game uses VanillaHigher: {relative}:2",
                    ],
                )

    def test_ignores_class_like_sample_text(self):
        (self.mod / "5_Mission" / "Sample.c").write_text(
            '/*\nclass SampleComment {}\n*/\n'
            'string sample = "\nclass SampleString {}\n";\n'
            'class RealLocal {}\n',
            encoding="utf-8",
        )
        (self.mod / "3_Game" / "Local.c").write_text(
            "SampleComment a;\nSampleString b;\nRealLocal c;\n", encoding="utf-8",
        )
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertNotIn("uses SampleComment", result.stdout)
        self.assertNotIn("uses SampleString", result.stdout)
        self.assertIn("uses RealLocal", result.stdout)

    def test_comment_delimiters_inside_strings_do_not_hide_following_code(self):
        (self.mod / "3_Game" / "Local.c").write_text(
            'string sample = "example /*"; Van5Mission entry;\n'
            'string label = "example */";\n',
            encoding="utf-8",
        )
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertIn("Local.c:1", result.stdout)

    def test_token_hits_keep_name_order_lines_and_duplicates(self):
        (self.vanilla / "5_mission" / "Names.c").write_text(
            "class AName {}\nclass ZName {}\nclass \u00c9tat {}\n", encoding="utf-8"
        )
        (self.mod / "3_Game" / "Local.C").write_bytes(
            ("ZName z; AName x; AName y;\r\n"
             "/* ZName\r\nAName */\r\n"
             'string q = "AName"; \u00c9tat e; \u00e9ZName x; ZName2 y; AName_ z;\r\n'
             "AName[0]; ZName:z; \u00c9tat.\u00c9tat;\u2028ZName z;\r\n").encode("utf-8")
        )
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stderr)
        relative = Path("NexoDM", "scripts", "3_Game", "Local.C")
        self.assertEqual(
            [line for line in result.stdout.splitlines() if line.startswith("LAYER ")],
            [f"LAYER 3_Game uses {name}: {relative}:{line}"
             for name, line in [("AName", 1), ("AName", 1), ("AName", 5),
                                ("ZName", 1), ("ZName", 5), ("ZName", 5),
                                ("\u00c9tat", 4), ("\u00c9tat", 5), ("\u00c9tat", 5)]],
        )

    def test_missing_vanilla_root(self):
        missing = self.vanilla.with_name("absent-vanilla")
        result = self.run_check(missing)
        self.assert_input_error(result, "vanilla")
        self.assertIn(missing.name, result.stderr)

    def test_missing_vanilla_layer(self):
        folder = self.vanilla / "4_world"
        (folder / "Vanilla.c").unlink()
        folder.rmdir()
        self.assert_input_error(self.run_check(), "4_world")

    def test_empty_vanilla_layer(self):
        (self.vanilla / "4_world" / "Vanilla.c").unlink()
        self.assert_input_error(self.run_check(), "4_world")

    def test_missing_mod_layer(self):
        (self.mod / "4_World").rmdir()
        self.assert_input_error(self.run_check(), "4_world")

    def run_with_mock_error(self, name, replacement, expected_name):
        err = io.StringIO()
        out = io.StringIO()
        with (
            patch(name, replacement),
            patch.object(sys, "argv", [str(self.script), str(self.vanilla)]),
            redirect_stderr(err),
            redirect_stdout(out),
        ):
            with self.assertRaises(SystemExit) as stopped:
                runpy.run_path(str(self.script), run_name="__main__")
        self.assertEqual(stopped.exception.code, 2)
        self.assertIn(expected_name, err.getvalue())
        self.assertEqual(out.getvalue(), "")

    def test_walk_error_is_not_a_clean_scan(self):
        real_walk = os.walk
        failed = self.mod / "4_World"

        def fail_walk(folder, *args, **kwargs):
            if Path(folder) == failed:
                callback = kwargs.get("onerror")
                if callback is not None:
                    callback(PermissionError(errno.EACCES, "test walk error", str(failed)))
                return iter(())
            return real_walk(folder, *args, **kwargs)

        self.run_with_mock_error("os.walk", fail_walk, "4_World")

    def test_file_read_error_has_actionable_diagnostic(self):
        real_open = open
        failed = self.vanilla / "5_mission" / "Vanilla.c"

        def fail_open(path, *args, **kwargs):
            if Path(path) == failed:
                raise PermissionError(errno.EACCES, "test read error", str(failed))
            return real_open(path, *args, **kwargs)

        self.run_with_mock_error("builtins.open", fail_open, "Vanilla.c")

    def test_report_order_is_independent_of_directory_enumeration(self):
        lower = self.mod / "3_Game"
        expected = ["a.C", "z.c", "alpha/c.c", "omega/a.c", "omega/z.c"]
        for name in expected:
            target = lower / name
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text("Van5Mission entry;\n", encoding="utf-8")
        (lower / "ignore.txt").write_text("Van5Mission ignored;", encoding="utf-8")
        real_walk = os.walk
        snapshots = []
        for reverse in (True, False):
            with self.subTest(reverse=reverse):
                def ordered_walk(folder, *args, **kwargs):
                    for base, dirs, files in real_walk(folder, *args, **kwargs):
                        # os.walk resumes with the same mutable dirs list.
                        dirs.sort(reverse=reverse)
                        yield base, dirs, sorted(files, reverse=reverse)

                out = io.StringIO()
                with (
                    patch("os.walk", ordered_walk),
                    patch.object(sys, "argv", [str(self.script), str(self.vanilla)]),
                    redirect_stdout(out),
                ):
                    with self.assertRaises(SystemExit) as result:
                        runpy.run_path(str(self.script), run_name="__main__")
                self.assertEqual(result.exception.code, 1)
                snapshots.append(out.getvalue())

        prefix = Path("NexoDM", "scripts", "3_Game")
        lines = [
            f"LAYER 3_Game uses Van5Mission: {prefix / name}:1"
            for name in expected
        ]
        for report in snapshots:
            self.assertEqual(report.splitlines()[:-1], lines)
        self.assertEqual(*snapshots)

    def test_reads_each_mod_source_once(self):
        low = self.mod / "3_Game" / "Lower.c"
        world = self.mod / "4_World" / "World.c"
        high = self.mod / "5_Mission" / "Higher.c"
        low.write_text("ModWorld a; ModMission b;\n", encoding="utf-8")
        world.write_text("class ModWorld {}\nModMission c;\n", encoding="utf-8")
        high.write_text("class ModMission {}\n", encoding="utf-8")
        real_open = open
        reads = {path: 0 for path in (low, world, high)}
        out = io.StringIO()

        def count_open(path, *args, **kwargs):
            target = Path(path)
            if target in reads:
                reads[target] += 1
            return real_open(path, *args, **kwargs)

        with (
            patch("builtins.open", count_open),
            patch.object(sys, "argv", [str(self.script), str(self.vanilla)]),
            redirect_stdout(out),
        ):
            with self.assertRaises(SystemExit) as result:
                runpy.run_path(str(self.script), run_name="__main__")
        self.assertEqual(result.exception.code, 1)
        self.assertEqual(reads, {low: 1, world: 1, high: 1})
        lower_path = Path("NexoDM", "scripts", "3_Game", "Lower.c")
        world_path = Path("NexoDM", "scripts", "4_World", "World.c")
        self.assertEqual(out.getvalue().splitlines()[:3], [
            f"LAYER 3_Game uses ModMission: {lower_path}:1",
            f"LAYER 3_Game uses ModWorld: {lower_path}:1",
            f"LAYER 4_World uses ModMission: {world_path}:2",
        ])

    def test_late_file_read_error_never_emits_partial_results(self):
        early = self.mod / "3_Game" / "Local.c"
        early.write_text("Van5Mission entry;\n", encoding="utf-8")
        late = self.mod / "4_World" / "Unavailable.c"
        late.write_text("class WorldLocal {}\n", encoding="utf-8")
        real_open = open
        scans = {early: 0, late: 0}

        def fail_read(path, *args, **kwargs):
            source = Path(path)
            if source in scans:
                scans[source] += 1
            if source == late:
                self.assertEqual(scans[early], 1)
                raise PermissionError(errno.EACCES, "test late read error", str(late))
            return real_open(path, *args, **kwargs)

        self.run_with_mock_error("builtins.open", fail_read, late.name)
        self.assertEqual(scans, {early: 1, late: 1})

    def test_invalid_utf8_in_vanilla_declaration(self):
        layer_dir = self.vanilla / "5_mission"
        bad = layer_dir / "BadDecl.c"
        bad.write_bytes(
            b"class Van5MissionBadDecl extends Van5Mission\n"
            b"{\n"
            b"\tstring m_sName = \"\xff\xfe\";\n"
            b"};\n"
        )
        result = self.run_check()
        self.assert_input_error(result, str(bad))
        self.assertEqual(result.stdout, "")
        self.assertIn("UTF-8", result.stderr)
        self.assertNotIn("Traceback", result.stderr)


    def test_invalid_utf8_in_mod_use(self):
        layer_dir = self.mod / "3_Game"
        bad = layer_dir / "BadUse.c"
        bad.write_bytes(
            b"class LocalBadUse\n"
            b"{\n"
            b"\tvoid Run()\n"
            b"\t{\n"
            b"\t\tVan5\xff\xfeMission entry;\n"
            b"\t}\n"
            b"};\n"
        )
        result = self.run_check()
        self.assert_input_error(result, str(bad))
        self.assertEqual(result.stdout, "")
        self.assertIn("UTF-8", result.stderr)
        self.assertNotIn("Traceback", result.stderr)

    def test_unicode_and_separator_characters_do_not_break_physical_lines(self):
        (self.vanilla / "5_mission" / "Lines.c").write_text(
            "class AName {}\nclass ZName {}\n", encoding="utf-8"
        )
        (self.mod / "3_Game" / "Local.c").write_bytes(
            ("ZName a; AName b; AName c;\n"
             "AName\u2028ZName\u2029AName;\r"
             "AName \u0085ZName\u200bAName AName\u00e9tudiant;\n").encode("utf-8")
        )
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stderr)
        relative = Path("NexoDM", "scripts", "3_Game", "Local.c")
        diagnostics = [line for line in result.stdout.splitlines() if line.startswith("LAYER ")]
        # CR is normalized by text-mode input; Unicode separators do not
        # advance the physical line.
        self.assertEqual(
            diagnostics,
            [f"LAYER 3_Game uses {name}: {relative}:{line}"
             for name, line in [("AName", 1), ("AName", 1), ("AName", 2), ("AName", 2),
                                ("AName", 3), ("AName", 3), ("ZName", 1),
                                ("ZName", 2), ("ZName", 3)]],
        )

    def test_empty_lines_and_unterminated_final_line_are_counted(self):
        (self.vanilla / "5_mission" / "Extra.c").write_text(
            "class AName {}\nclass ZName {}\nclass \u00c9tat {}\n", encoding="utf-8"
        )
        (self.mod / "3_Game" / "Local.c").write_bytes(
            ("\n\n\n"
             "/*opener*/AName \u00c9tat \u00c9tat ZName /not-code/;\n"
             "\n"
             "// tail\n"
             "AName").encode("utf-8")
        )
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stderr)
        relative = Path("NexoDM", "scripts", "3_Game", "Local.c")
        diagnostics = [line for line in result.stdout.splitlines() if line.startswith("LAYER ")]
        self.assertEqual(
            diagnostics,
            [f"LAYER 3_Game uses {name}: {relative}:{line}"
             for name, line in [("AName", 4), ("AName", 7), ("ZName", 4),
                                ("\u00c9tat", 4), ("\u00c9tat", 4)]],
        )

    def test_long_line_without_findings_does_not_accumulate_tokens(self):
        main = runpy.run_path(str(self.script))["main"]
        code = "zz " * 60_000  # Allocate the input before tracing.
        def fake_check(root, layer, label, snapshot=None):
            if layer == "3_Game":
                snapshot.append(("synthetic.c", code))
            return {"Future"} if layer == "5_mission" else {"Known"}
        out = io.StringIO()
        with patch.dict(main.__globals__, {"check_layer": fake_check}):
            tracemalloc.start()
            try:
                with redirect_stdout(out):
                    status = main()
                _, peak = tracemalloc.get_traced_memory()
            finally:
                tracemalloc.stop()
        self.assertEqual(status, 0)
        self.assertIn("0 cross-layer uses", out.getvalue())
        # Leave ample interpreter headroom, but not a list of 60,000 tokens.
        self.assertLess(peak, 1_000_000)

    def test_long_unterminated_line_reports_order_and_duplicate_names(self):
        (self.vanilla / "5_mission" / "Names.c").write_text(
            "class Alpha {}\nclass \u00c9tat {}\n", encoding="utf-8"
        )
        (self.mod / "3_Game" / "Long.c").write_text(
            "\n\u00c9tat " + "zz " * 6000 + "Alpha Alpha_\u00e9 Alpha \u00c9tat",
            encoding="utf-8",
        )
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stderr)
        relative = Path("NexoDM", "scripts", "3_Game", "Long.c")
        self.assertEqual(
            [x for x in result.stdout.splitlines() if x.startswith("LAYER ")],
            [f"LAYER 3_Game uses {name}: {relative}:2"
             for name in ("Alpha", "Alpha", "\u00c9tat", "\u00c9tat")],
        )

    def test_class_regex_preserves_declarations_without_cross_lf_leading_whitespace(self):
        class_re = runpy.run_path(str(self.script))["CLASS"]
        source = (
            "\r\n"
            " \t class Alpha {}\n"
            "\t\n"
            "modded \tclass Beta {}\n"
            "  modded\n"
            "\t \tclass Gamma {}\n"
            " \r class Delta {}\r\n"
            "\u2028 class Epsilon {}\n"
            "\u2029\u00a0class Zeta {}\n"
            "modded\tclass Alpha {}\n"
            "modded\n\n class Eta {}\n"
            "classify NotAClass\n"
            "moddedclass Joined\n"
            "class ;\n"
            "modded class ;\n"
            "class_ NotAClass\n"
            "class Alpha {}"
        )
        self.assertEqual(
            class_re.findall(source),
            ["Alpha", "Beta", "Gamma", "Delta", "Epsilon", "Zeta",
             "Alpha", "Eta", "Alpha"],
        )
        match = class_re.search("  \nclass X")
        self.assertEqual(match.span(), (3, 10))
        self.assertEqual(match.group(1), "X")

    def test_class_declarations_with_cr_only_lines_and_unicode_separators(self):
        (self.vanilla / "5_mission" / "Decls.c").write_bytes(
            b"class Alpha {}\rclass Beta {}\r modded\rclass Gamma {}\r"
            b"class \xc2\xa0Delta {}\r"
        )
        (self.mod / "3_Game" / "Local.c").write_bytes(
            b"Alpha a;\rBeta b;\rGamma c;\rDelta d;\r"
        )
        result = self.run_check()
        self.assertEqual(result.returncode, 1, result.stderr)
        relative = Path("NexoDM", "scripts", "3_Game", "Local.c")
        diagnostics = [line for line in result.stdout.splitlines() if line.startswith("LAYER ")]
        self.assertEqual(
            diagnostics,
            [f"LAYER 3_Game uses {name}: {relative}:{line}"
             for name, line in [("Alpha", 1), ("Beta", 2), ("Delta", 4),
                                ("Gamma", 3)]],
        )
