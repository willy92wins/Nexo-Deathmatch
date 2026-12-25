"""Exercise the UI classifier's subprocess contract without DayZ assets."""
from contextlib import redirect_stderr, redirect_stdout
import io
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch


class UIClassifyTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        # Canonicalize: the classifier resolves its own path via Path.resolve(),
        # while TEMP may be a DOS 8.3 short alias. The fake header must match.
        self.root = root = Path(tmp.name).resolve()
        self.script = root / "dev" / "tools" / "ui_classify.py"
        self.script.parent.mkdir(parents=True)
        shutil.copyfile(Path(__file__).with_name("ui_classify.py"), self.script)
        src = root / "NexoDM" / "scripts" / "Example.c"
        src.parent.mkdir(parents=True)
        src.write_text('widget = root.FindAnyWidget("VanillaWidget");\n', encoding="utf-8")

    def run_classifier(self, code, stdout, stderr="", allow_layout=False, argv=()):
        addon = self.root / "NexoDM"
        stdout = stdout.replace("== NexoDM\n", f"== {addon}\n")
        result = subprocess.CompletedProcess([], code, stdout.encode("utf-8"), stderr.encode("utf-8"))
        real_read_text = Path.read_text
        self.source_reads = []

        def read_text(path, *args, **kwargs):
            if path == Path(r"P:\gui\layouts\day_z_hud.layout"):
                if not allow_layout:
                    self.fail("Classifier accessed the vanilla layout unexpectedly")
                return "PanelWidgetClass VanillaWidget { }\n"
            if path.suffix == ".c":
                self.source_reads.append(path)
            return real_read_text(path, *args, **kwargs)

        with (
            patch("subprocess.run", return_value=result) as self.validator_run,
            patch.object(sys, "argv", [str(self.script), *argv]),
            patch.object(Path, "read_text", read_text),
            redirect_stdout(out := io.StringIO()),
            redirect_stderr(err := io.StringIO()),
        ):
            try:
                runpy.run_path(str(self.script), run_name="__main__")
            except SystemExit as exc:
                return exc.code, out.getvalue(), err.getvalue()
        return 0, out.getvalue(), err.getvalue()

    def test_validator_report_requires_valid_utf8(self):
        validator = self.root / "validator.py"
        for label, body, expected in (
            ("accented", "sección de control".encode("utf-8"), 0),
            ("damaged", b"non-finding body\xff", 1),
        ):
            with self.subTest(label=label):
                report = f"== {self.root / 'NexoDM'}\r\n".encode("utf-8")
                report += body + b"\r\n   -> 0 FAIL, 0 WARN\r\n"
                diagnostics = b"child diagnostic \xfe\r\nfollow-up\r\n"
                validator.write_text(
                    "import sys\n"
                    f"sys.stdout.buffer.write({report!r})\n"
                    f"sys.stderr.buffer.write({diagnostics!r})\n",
                    encoding="utf-8",
                )
                p = subprocess.run(
                    [sys.executable, "-X", "utf8", str(self.script),
                     "--reconcile-script", str(validator)],
                    capture_output=True, encoding="utf-8",
                    env=dict(os.environ, PYTHONIOENCODING="utf-8"),
                )
                self.assertEqual(p.returncode, expected, p.stderr)
                self.assertEqual(p.stdout, "")
                if expected:
                    offset = report.index(bytes([255]))
                    self.assertIn(
                        f"invalid UTF-8 in stdout at byte offset {offset}",
                        p.stderr,
                    )
                    self.assertIn("child diagnostic \ufffd\nfollow-up\n", p.stderr)
                    self.assertNotIn("Traceback", p.stderr)
                else:
                    self.assertEqual(p.stderr, "")

    def test_widget_findings_require_a_source_line_in_cli_reports(self):
        validator = self.root / "widget_validator.py"
        vanilla = self.root / "vanilla.layout"
        vanilla.write_text("PanelWidgetClass VanillaWidget { }\n", encoding="utf-8")
        for rule, location, severity, code, totals in (
            ("UI-FINDANYWIDGET-UNRESOLVED", "scripts/Example.c", "WARN", 2, "0 FAIL, 2 WARN"),
            ("UI-FINDANYWIDGET-CASE", "scripts/Example.c:unknown", "FAIL", 1, "1 FAIL, 1 WARN"),
            ("UI-STR-NO-STRINGTABLE", "(addon)", "WARN", 2, "0 FAIL, 2 WARN"),
        ):
            with self.subTest(rule=rule):
                body = (
                    "   [WARN] UI-FINDANYWIDGET-UNRESOLVED  scripts/Example.c:1\n"
                    "         A valid sibling finding.\n"
                    f"   [{severity}] {rule}  {location}\n"
                    "         A finding from the trusted validator.\n"
                    f"   -> {totals}\n"
                )
                validator.write_text(
                    "import sys\n"
                    "print(f'== {sys.argv[1]}')\n"
                    f"sys.stdout.write({body!r})\n"
                    f"raise SystemExit({code})\n",
                    encoding="utf-8",
                )
                result = subprocess.run(
                    [sys.executable, "-X", "utf8", str(self.script),
                     "--reconcile-script", str(validator),
                     "--vanilla-layout", str(vanilla)],
                    capture_output=True, encoding="utf-8",
                )
                if rule == "UI-STR-NO-STRINGTABLE":
                    self.assertEqual((result.returncode, result.stderr), (0, ""))
                    self.assertIn("VanillaWidget VANILLA day_z_hud.layout", result.stdout)
                    self.assertNotIn(rule, result.stdout)
                else:
                    self.assertEqual((result.returncode, result.stdout), (1, ""))
                    self.assertIn(f"{rule} finding has no valid source line", result.stderr)
                    self.assertIn(location, result.stderr)

    def test_validator_uses_utf8_with_legacy_parent_encoding(self):
        validator = self.root / "text_validator.py"
        validator.write_text(
            "import sys\n"
            "print(f'== {sys.argv[1]}')\n"
            "print('Décor')\n"
            "print('   -> 0 FAIL, 0 WARN')\n",
            encoding="utf-8",
        )
        p = subprocess.run(
            [sys.executable, str(self.script), "--reconcile-script", str(validator)],
            env=dict(os.environ, PYTHONUTF8="0", PYTHONIOENCODING="cp1252:strict"),
            capture_output=True,
        )
        self.assertEqual((p.returncode, p.stdout, p.stderr), (0, b"", b""))

    def test_validator_timeout_discards_partial_output(self):
        chosen = self.root / "Pinned Pack" / "ui_reconcile.py"
        partial = f"== {self.root / 'NexoDM'}\n   -> 0 FAIL, 0 WARN\n".encode("utf-8")
        timeout_exc = subprocess.TimeoutExpired([], 120, output=partial)
        with (
            patch("subprocess.run", side_effect=timeout_exc) as validator_run,
            patch.object(sys, "argv", [str(self.script), "--reconcile-script", str(chosen)]),
            redirect_stdout(out := io.StringIO()),
            redirect_stderr(err := io.StringIO()),
        ):
            with self.assertRaises(SystemExit) as stopped:
                runpy.run_path(str(self.script), run_name="__main__")
        self.assertEqual(stopped.exception.code, 1)
        self.assertEqual(out.getvalue(), "")
        self.assertEqual(len(err.getvalue().splitlines()), 1)
        self.assertIn("120s (timeout)", err.getvalue())
        self.assertIn(str(chosen), err.getvalue())
        validator_run.assert_called_once()
        self.assertEqual(validator_run.call_args.kwargs["timeout"], 120)

    def test_invalid_utf8_mod_layout_fails_without_partial_classifications(self):
        layouts = self.root / "NexoDM" / "gui" / "layouts"
        layouts.mkdir(parents=True)
        layout = layouts / "Damaged Layout.layout"
        (self.root / "NexoDM" / "scripts" / "Example.c").write_text(
            'a = root.FindAnyWidget("VanillaWidget");\n'
            'b = root.FindAnyWidget("Dyn" + n);\n',
            encoding="utf-8",
        )
        report = (
            "== NexoDM\n"
            "   [WARN] UI_TEST  scripts/Example.c:1\n"
            "   [WARN] UI_TEST  scripts/Example.c:2\n"
            "   -> 0 FAIL, 2 WARN\n"
        )
        layout.write_text("\ufeffPanelWidgetClass Dyn2 { }\n", encoding="utf-8")
        status, out, err = self.run_classifier(2, report, allow_layout=True)
        self.assertEqual((status, err), (0, ""))
        self.assertIn("CONCAT indices=2", out)

        layout.write_bytes(b"PanelWidgetClass D\xffyn2 { }\n")
        status, out, err = self.run_classifier(2, report, allow_layout=True)
        self.assertEqual((status, out), (1, ""))
        self.assertIn("invalid UTF-8", err)
        self.assertIn(layout.name, err)
        self.assertEqual(len(err.splitlines()), 1)

    def test_unreadable_mod_layout_fails_without_partial_classifications(self):
        layouts = self.root / "NexoDM" / "gui" / "layouts"
        layouts.mkdir(parents=True)
        layout = layouts / "Broken Layout.layout"
        layout.write_text("PanelWidgetClass Dyn2 { }\n", encoding="utf-8")
        src = self.root / "NexoDM" / "scripts" / "Example.c"
        src.write_text(
            'a = root.FindAnyWidget("VanillaWidget");\n'
            'b = root.FindAnyWidget("Dyn" + n);\n', encoding="utf-8"
        )
        report = (
            "== NexoDM\n"
            "   [WARN] UI_TEST  scripts/Example.c:1\n"
            "   [WARN] UI_TEST  scripts/Example.c:2\n"
            "   -> 0 FAIL, 2 WARN\n"
        )
        status, out, err = self.run_classifier(2, report, allow_layout=True)
        self.assertEqual((status, err), (0, ""))
        self.assertIn("CONCAT indices=2", out)

        real_read_text = Path.read_text

        def read_text(path, *args, **kwargs):
            if path == layout:
                raise PermissionError("test denial")
            return real_read_text(path, *args, **kwargs)

        with patch.object(Path, "read_text", read_text):
            status, out, err = self.run_classifier(2, report, allow_layout=True)
        self.assertEqual((status, out), (1, ""))
        self.assertIn("Broken Layout.layout", err)
        self.assertNotIn("Traceback", err)

    def test_only_declared_layout_names_are_classified(self):
        vanilla = self.root / "Vanilla Fixture.layout"
        vanilla.write_text(
            '\ufeffPanelWidgetClass VanillaReal { }\n'
            '// TextWidgetClass CommentFake { }\n'
            'text "https://example.test/ QuoteFake"\n',
            encoding="utf-8",
        )
        layouts = self.root / "NexoDM" / "gui" / "layouts"
        layouts.mkdir(parents=True)
        (layouts / "first.layout").write_text(
            '\ufeffPanelWidgetClass ModReal {\n'
            '  children {\n'
            '    TextWidgetClass Dyn2 { }\n'
            '    TextWidgetClass Dyn10\n    { }\n'
            '    TextWidgetClass Dyn02 { }\n'
            '    TextWidgetClass Dyn1x { }\n'
            '    // TextWidgetClass Dyn9 { }\n'
            '    /* TextWidgetClass CommentFake { }\n'
            '       TextWidgetClass Dyn6 { } */\n'
            '    text "URL https://example.test/ \\"quoted\\" Dyn7 QuoteFake"\n'
            '  }\n}\n',
            encoding="utf-8",
        )
        (layouts / "second.layout").write_text(
            'TextWidgetClass Dyn2 { }\n', encoding="utf-8")
        src = self.root / "NexoDM" / "scripts" / "Example.c"
        names = ["VanillaReal", "ModReal", "CommentFake", "QuoteFake", "Dyn"]
        src.write_text(
            ''.join(f'root.FindAnyWidget("{name}");\n' for name in names[:-1])
            + 'root.FindAnyWidget("Dyn" + i.ToString());\n', encoding="utf-8")
        report = "== NexoDM\n" + "".join(
            f"   [WARN] UI_TEST  scripts/Example.c:{i}\n" for i in range(1, 6)
        ) + "   -> 0 FAIL, 5 WARN\n"
        status, out, err = self.run_classifier(2, report, argv=("--vanilla-layout", str(vanilla)))
        self.assertEqual((status, err), (0, ""))
        self.assertEqual(out.splitlines(), [
            "WARN UI_TEST scripts/Example.c:1 VanillaReal VANILLA day_z_hud.layout",
            "WARN UI_TEST scripts/Example.c:2 ModReal IN-MOD-LAYOUT",
            "WARN UI_TEST scripts/Example.c:3 CommentFake MISSING",
            "WARN UI_TEST scripts/Example.c:4 QuoteFake MISSING",
            "WARN UI_TEST scripts/Example.c:5 Dyn CONCAT indices=02,2,10",
        ])

    def test_default_validator_is_unchanged(self):
        default = Path.home() / "DayZ-Modding-Knowledge-Pack/tools/dayz-script-validator/scripts/ui_reconcile.py"
        self.assertEqual(self.run_classifier(0, "== NexoDM\n   -> 0 FAIL, 0 WARN\n"), (0, "", ""))
        self.validator_run.assert_called_once_with(
            [sys.executable, str(default), str(self.root / "NexoDM")],
            capture_output=True, env=dict(os.environ, PYTHONIOENCODING="utf-8"), timeout=120,
        )

    def test_explicit_validator_path_with_spaces_is_one_argument(self):
        chosen = self.root / "Pinned Pack" / "ui_reconcile.py"
        result = self.run_classifier(0, "== NexoDM\n   -> 0 FAIL, 0 WARN\n", argv=("--reconcile-script", str(chosen)))
        self.assertEqual(result, (0, "", ""))
        self.validator_run.assert_called_once_with(
            [sys.executable, str(chosen), str(self.root / "NexoDM")],
            capture_output=True, env=dict(os.environ, PYTHONIOENCODING="utf-8"), timeout=120,
        )

    def test_relative_validator_is_an_absolute_script_argument(self):
        chosen = Path("-validator.py")
        result = self.run_classifier(0, "== NexoDM\n   -> 0 FAIL, 0 WARN\n", argv=("--reconcile-script=-validator.py",))
        self.assertEqual(result, (0, "", ""))
        self.assertEqual(self.validator_run.call_args.args[0][1], str(chosen.absolute()))

    def test_failing_explicit_validator_names_the_path_used(self):
        chosen = self.root / "Other Pack" / "ui_reconcile.py"
        status, out, err = self.run_classifier(2, "", "cannot open", argv=("--reconcile-script", str(chosen)))
        self.assertEqual((status, out), (1, ""))
        self.assertEqual(self.validator_run.call_args.args[0][1], str(chosen))
        self.assertIn(f"script: {chosen})", err)
        self.assertIn("cannot open", err)

    def test_vanilla_layout_abbreviations_remain_supported(self):
        chosen = self.root / "Vanilla Fixture.layout"
        chosen.write_text("PanelWidgetClass VanillaWidget { }\n", encoding="utf-8")
        report = "== NexoDM\n   [WARN] UI_TEST  scripts/Example.c:1\n   -> 0 FAIL, 1 WARN\n"
        for flag in ("--v", "--va", "--van", "--vani", "--vanil", "--vanill",
                     "--vanilla", "--vanilla-", "--vanilla-l", "--vanilla-la",
                     "--vanilla-lay", "--vanilla-layo", "--vanilla-layou", "--vanilla-layout"):
            with self.subTest(flag=flag):
                result = self.run_classifier(2, report, argv=(flag, str(chosen)))
                self.assertEqual(result, (0, "WARN UI_TEST scripts/Example.c:1 VanillaWidget VANILLA day_z_hud.layout\n", ""))

    def test_multiple_report_frames_rejected_without_classifying(self):
        clean = "== NexoDM\n   -> 0 FAIL, 0 WARN\n"
        for label, report in (
            ("same addon twice", clean + clean),
            ("foreign addon after", clean + "== unrelated\n   -> 0 FAIL, 0 WARN\n"),
            ("foreign addon before", "== unrelated\n   -> 0 FAIL, 0 WARN\n" + clean),
            ("footer twice", clean + "   -> 0 FAIL, 0 WARN\n"),
        ):
            with self.subTest(label=label):
                code, out, err = self.run_classifier(0, report)
                self.assertEqual(code, 1)
                self.assertEqual(out, "")
                self.assertIn("cannot trust ui_reconcile report", err)
                self.assertEqual(self.source_reads, [])

    def test_plain_wrapper_and_indented_detail_are_not_report_frames(self):
        code, out, err = self.run_classifier(
            0, "wrapper information\n== NexoDM\n         == detail line\n   -> 0 FAIL, 0 WARN\n"
        )
        self.assertEqual((code, out, err), (0, "", ""))

    def test_mixed_report_lines_preserve_validation_order(self):
        missing = self.root / "missing.layout"
        location = "   [FAIL] UI_TEST  scripts/Example.c:1"
        invalid = "   [FAIL] UI_TEST  scripts/Example.c:999"
        preamble = f"wrapper information\r\n== {self.root / 'NexoDM'}\r\n"
        for findings, fails, error, reads in (
            (location + "\u2028" + invalid, 3, "disagrees with footer", 0),
            (location + "\u2028" + invalid, 2, "beyond end", 1),
            (location, 1, "cannot read vanilla layout", 1),
        ):
            with self.subTest(fails=fails):
                report = preamble + findings + f"\r\n   -> {fails} FAIL, 0 WARN\r\n"
                status, out, err = self.run_classifier(
                    1, report, argv=("--vanilla-layout", str(missing)),
                )
                self.assertEqual((status, out), (1, ""))
                self.assertIn(error, err)
                self.assertEqual(len(self.source_reads), reads)

        completed = preamble + location + "\u2028" + location + "\r\n   -> 2 FAIL, 0 WARN\r\n"
        status, out, err = self.run_classifier(1, completed, allow_layout=True)
        self.assertEqual((status, err), (0, ""))
        self.assertEqual(
            out, "FAIL UI_TEST scripts/Example.c:1 VanillaWidget VANILLA day_z_hud.layout\n" * 2,
        )
        self.assertEqual(len(self.source_reads), 1)

    def test_completed_clean_report_preserves_output(self):
        status, out, err = self.run_classifier(0, "== NexoDM\n   -> 0 FAIL, 0 WARN\n", allow_layout=True)
        self.assertEqual((status, out, err), (0, "", ""))

    def test_clean_report_does_not_touch_optional_vanilla_layout(self):
        status, out, err = self.run_classifier(0, "== NexoDM\n   -> 0 FAIL, 0 WARN\n", allow_layout=False)
        self.assertEqual((status, out, err), (0, "", ""))

    def test_completed_warn_and_fail_report_still_classifies(self):
        for code, sev, counts in ((1, "FAIL", "1 FAIL, 0 WARN"), (2, "WARN", "0 FAIL, 1 WARN")):
            with self.subTest(code=code):
                report = f"== NexoDM\n   [{sev}] UI_TEST  scripts/Example.c:1\n   -> {counts}\n"
                status, out, err = self.run_classifier(code, report, allow_layout=True)
                self.assertEqual(status, 0, err)
                self.assertIn(f"{sev} UI_TEST scripts/Example.c:1 VanillaWidget VANILLA day_z_hud.layout", out)

    def test_unavailable_validator_is_not_a_clean_report(self):
        status, out, err = self.run_classifier(2, "", "can't open file: ui_reconcile.py")
        self.assertNotEqual(status, 0)
        self.assertEqual(out, "")
        self.assertIn("ui_reconcile.py", err)

    def test_truncated_and_inconsistent_reports_are_rejected(self):
        for code, report in (
            (2, "== NexoDM\n   [WARN] UI_TEST  scripts/Example.c:1\n"),
            (3, "== NexoDM\n   -> 0 FAIL, 0 WARN\n"),
            (1, "== NexoDM\n   -> 0 FAIL, 1 WARN\n"),
            (0, "== NexoDM\n   -> 0 FAIL, 0 WARN\nextra output\n"),
        ):
            with self.subTest(code=code, report=report):
                status, out, err = self.run_classifier(code, report)
                self.assertNotEqual(status, 0)
                self.assertEqual(out, "")
                self.assertTrue(err.strip())

    def test_completed_report_counts_nonclassifiable_findings(self):
        report = (
            "== NexoDM\n"
            "   [WARN] UI-STR-NO-STRINGTABLE  (addon)\n"
            "         [WARN] continuation, not a second finding\n"
            "   [WARN] UI-STR-STRINGTABLE-EMPTY  source assets/stringtable.csv\n"
            "   -> 0 FAIL, 2 WARN\n"
        )
        self.assertEqual(self.run_classifier(2, report), (0, "", ""))

    def test_detail_reference_is_not_a_second_finding(self):
        report = (
            "== NexoDM\n"
            "   [WARN] UI_TEST  scripts/Example.c:1\n"
            "         Also mentioned: [WARN] UI_TEST scripts/Example.c:1\n"
            "   -> 0 FAIL, 1 WARN\n"
        )
        status, out, err = self.run_classifier(2, report, allow_layout=True)
        self.assertEqual((status, err), (0, ""))
        self.assertEqual(out.splitlines(), [
            "WARN UI_TEST scripts/Example.c:1 VanillaWidget VANILLA day_z_hud.layout",
        ])
        self.assertEqual(self.source_reads, [self.root / "NexoDM" / "scripts" / "Example.c"])

    def test_report_classifies_source_locations_with_spaces(self):
        for folder in ("UI Test", "UI  Test"):
            with self.subTest(folder=folder):
                src = self.root / "NexoDM" / "scripts" / folder / "Example.c"
                src.parent.mkdir()
                src.write_text('widget = root.FindAnyWidget("VanillaWidget");\n', encoding="utf-8")
                location = f"scripts/{folder}/Example.c:1"
                report = (
                    "== NexoDM\n"
                    "   [WARN] NO_LOCATION  assets/UI Test.layout\n"
                    "   [FAIL] UI_TEST  scripts/Example.c:1\n"
                    f"         Also mentioned: [WARN] UI_TEST  {location}\n"
                    f"   [WARN] UI_TEST  {location}\n"
                    "   -> 1 FAIL, 2 WARN\n"
                )
                status, out, err = self.run_classifier(1, report, allow_layout=True)
                self.assertEqual((status, err), (0, ""))
                self.assertEqual(out.splitlines(), [
                    "FAIL UI_TEST scripts/Example.c:1 VanillaWidget VANILLA day_z_hud.layout",
                    f"WARN UI_TEST {location} VanillaWidget VANILLA day_z_hud.layout",
                ])
                self.assertEqual(self.source_reads[-1], src)

    def test_out_of_range_spaced_location_rejected_before_output(self):
        src = self.root / "NexoDM" / "scripts" / "UI Test" / "Example.c"
        src.parent.mkdir()
        src.write_text("first line\n", encoding="utf-8")
        report = (
            "== NexoDM\n"
            "   [WARN] UI_TEST  scripts/Example.c:1\n"
            "   [FAIL] UI_TEST  scripts/UI Test/Example.c:2\n"
            "   -> 1 FAIL, 1 WARN\n"
        )
        status, out, err = self.run_classifier(1, report)
        self.assertNotEqual(status, 0)
        self.assertEqual(out, "")
        self.assertIn("beyond end of scripts/UI Test/Example.c", err)

    def test_matching_footer_and_exit_do_not_hide_missing_body(self):
        status, out, err = self.run_classifier(1, "== NexoDM\n   -> 1 FAIL, 0 WARN\n")
        self.assertNotEqual(status, 0)
        self.assertEqual(out, "")
        self.assertTrue(err.strip())

    def test_zero_location_cannot_select_last_source_line(self):
        report = "== NexoDM\n   [FAIL] UI_TEST  scripts/Example.c:0\n   -> 1 FAIL, 0 WARN\n"
        status, out, err = self.run_classifier(1, report, allow_layout=False)
        self.assertNotEqual(status, 0)
        self.assertEqual(out, "")
        self.assertIn("scripts/Example.c:0", err)
        self.assertIn("one-based", err)

    def test_out_of_range_location_prevents_partial_report(self):
        report = (
            "== NexoDM\n"
            "   [FAIL] UI_TEST  scripts/Example.c:1\n"
            "   [FAIL] UI_TEST  scripts/Example.c:999\n"
            "   -> 2 FAIL, 0 WARN\n"
        )
        status, out, err = self.run_classifier(1, report, allow_layout=False)
        self.assertNotEqual(status, 0)
        self.assertEqual(out, "")
        self.assertIn("scripts/Example.c:999", err)
        self.assertIn("beyond end", err)

    def test_invalid_utf8_source_discards_the_whole_classification(self):
        src = self.root / "NexoDM" / "scripts" / "Other.c"
        report = (
            "== NexoDM\n"
            "   [WARN] UI_TEST  scripts/Example.c:1\n"
            "   [WARN] UI_TEST  scripts/Other.c:1\n"
            "   -> 0 FAIL, 2 WARN\n"
        )
        src.write_text(
            '\ufeffroot.FindAnyWidget("VanillaWidget"); // café\n', encoding="utf-8"
        )
        status, out, err = self.run_classifier(2, report, allow_layout=True)
        self.assertEqual((status, err), (0, ""))
        self.assertEqual(len(out.splitlines()), 2)
        src.write_bytes(b'root.FindAnyWidget("Vanilla\xffWidget");\n')
        status, out, err = self.run_classifier(2, report, allow_layout=True)
        self.assertEqual((status, out), (1, ""))
        self.assertIn("scripts/Other.c:1", err)
        self.assertIn("invalid UTF-8", err)

    def test_missing_source_has_location_diagnostic(self):
        report = "== NexoDM\n   [FAIL] UI_TEST  scripts/Absent.c:1\n   -> 1 FAIL, 0 WARN\n"
        status, out, err = self.run_classifier(1, report, allow_layout=False)
        self.assertNotEqual(status, 0)
        self.assertEqual(out, "")
        self.assertIn("scripts/Absent.c:1", err)
        self.assertIn("source not readable", err)

    def test_explicit_vanilla_layout_with_spaces_and_ordered_findings(self):
        layout = self.root / "Vanilla with spaces" / "day_z_hud.layout"
        layout.parent.mkdir()
        layout.write_text("PanelWidgetClass VanillaWidget { }\nTextWidgetClass OtherWidget { }\n", encoding="utf-8")
        src = self.root / "NexoDM" / "scripts" / "Example.c"
        src.write_text(
            'root.FindAnyWidget("VanillaWidget");\nroot.FindAnyWidget("OtherWidget");\n',
            encoding="utf-8",
        )
        report = (
            "== NexoDM\n"
            "   [WARN] UI_TEST  scripts/Example.c:2\n"
            "   [WARN] UI_TEST  scripts/Example.c:1\n"
            "   -> 0 FAIL, 2 WARN\n"
        )
        status, out, err = self.run_classifier(2, report, argv=("--vanilla-layout", str(layout)))
        self.assertEqual((status, err), (0, ""))
        self.assertEqual(out.splitlines(), [
            "WARN UI_TEST scripts/Example.c:2 OtherWidget VANILLA day_z_hud.layout",
            "WARN UI_TEST scripts/Example.c:1 VanillaWidget VANILLA day_z_hud.layout",
        ])
        self.assertEqual(self.source_reads, [src])

    def test_invalid_utf8_vanilla_layout_discards_partial_classifications(self):
        layout = self.root / "Vanilla Fixture.layout"
        layout.write_bytes(b"PanelWidgetClass Vanilla\xffWidget { }\n")
        src = self.root / "NexoDM" / "scripts" / "Example.c"
        src.write_text(
            'root.FindAnyWidget("Dyn" + i.ToString());\n'
            'root.FindAnyWidget("VanillaWidget");\n',
            encoding="utf-8",
        )
        report = (
            "== NexoDM\n"
            "   [WARN] UI_TEST  scripts/Example.c:1\n"
            "   [WARN] UI_TEST  scripts/Example.c:2\n"
            "   -> 0 FAIL, 2 WARN\n"
        )
        status, out, err = self.run_classifier(2, report, argv=("--vanilla-layout", str(layout)))
        self.assertEqual((status, out), (1, ""))
        self.assertIn("invalid UTF-8", err)
        self.assertIn(str(layout), err)
        self.assertIn("--vanilla-layout", err)
        self.assertEqual(len(err.splitlines()), 1)

    def test_missing_explicit_vanilla_layout_prints_no_partial_classification(self):
        layout = self.root / "missing" / "day_z_hud.layout"
        src = self.root / "NexoDM" / "scripts" / "Example.c"
        src.write_text(
            'root.FindAnyWidget("Dyn" + i.ToString());\nroot.FindAnyWidget("VanillaWidget");\n',
            encoding="utf-8",
        )
        report = (
            "== NexoDM\n"
            "   [WARN] UI_TEST  scripts/Example.c:1\n"
            "   [WARN] UI_TEST  scripts/Example.c:2\n"
            "   -> 0 FAIL, 2 WARN\n"
        )
        status, out, err = self.run_classifier(2, report, argv=("--vanilla-layout", str(layout)))
        self.assertNotEqual(status, 0)
        self.assertEqual(out, "")
        self.assertIn(str(layout), err)
        self.assertIn("--vanilla-layout", err)

    def test_concat_only_does_not_read_missing_vanilla_layout(self):
        layout = self.root / "missing" / "day_z_hud.layout"
        src = self.root / "NexoDM" / "scripts" / "Example.c"
        src.write_text('root.FindAnyWidget("Dyn" + i.ToString());\n', encoding="utf-8")
        report = "== NexoDM\n   [WARN] UI_TEST  scripts/Example.c:1\n   -> 0 FAIL, 1 WARN\n"
        status, out, err = self.run_classifier(2, report, argv=("--vanilla-layout", str(layout)))
        self.assertEqual((status, out, err), (0, "WARN UI_TEST scripts/Example.c:1 Dyn CONCAT indices=\n", ""))

    def test_widget_noise_masks_single_line_matches_without_splitting(self):
        from types import SimpleNamespace

        stdout = f"== {self.root / 'NexoDM'}\n   -> 0 FAIL, 0 WARN\n"
        completed = subprocess.CompletedProcess([], 0, stdout.encode("utf-8"), b"")
        with (
            patch("subprocess.run", return_value=completed),
            patch.object(sys, "argv", [str(self.script)]),
            redirect_stdout(io.StringIO()),
            redirect_stderr(io.StringIO()),
        ):
            extract = runpy.run_path(str(self.script), run_name="__main__")[
                "extract_widget_names"
            ]

        splits = []
        original_noise = extract.__globals__["_LAYOUT_NOISE"]

        class CountedText(str):
            def split(self, *args, **kwargs):
                splits.append(str(self))
                return super().split(*args, **kwargs)

        class NoiseProbe:
            def sub(self, callback, text):
                return original_noise.sub(
                    lambda match: callback(
                        SimpleNamespace(group=lambda: CountedText(match.group()))
                    ),
                    text,
                )

        # Test the raw helper (read_text can normalize CR at the CLI boundary).
        text = (
            "\ufeff// PanelWidgetClass Dyn99 { } caf\u00e9 \U0001f331\r"
            "PanelWidgetClass Dyn98 { }\n"
            "/* Dyn97 */ PanelWidgetClass Dyn01 { }\n"
            '"escaped \\" Dyn96\r" PanelWidgetClass Dyn02 { }\n'
            "/* Dyn95\r\nPanelWidgetClass Dyn94 { } */ "
            "PanelWidgetClass Dyn03 { }\n"
            "\tPanelWidgetClass Dyn04 { }\n"
            "/* unmatched\nPanelWidgetClass Dyn05 { }\n"
            '"unmatched\nPanelWidgetClass Dyn06 { }\n'
        )
        expected = {"Dyn01", "Dyn02", "Dyn03", "Dyn04", "Dyn05", "Dyn06"}
        self.assertEqual(extract(text), expected)
        with patch.dict(extract.__globals__, {"_LAYOUT_NOISE": NoiseProbe()}):
            self.assertEqual(extract(text), expected)
        self.assertEqual(splits, ["/* Dyn95\r\nPanelWidgetClass Dyn94 { } */"])


    def _matching_indices(self):
        stdout = f"== {self.root / 'NexoDM'}\n   -> 0 FAIL, 0 WARN\n"
        completed = subprocess.CompletedProcess([], 0, stdout.encode("utf-8"), b"")
        with (
            patch("subprocess.run", return_value=completed),
            patch.object(sys, "argv", [str(self.script)]),
            redirect_stdout(io.StringIO()),
            redirect_stderr(io.StringIO()),
        ):
            return runpy.run_path(str(self.script), run_name="__main__")[
                "matching_indices"
            ]

    def test_matching_indices_skips_only_impossible_exact_str_prefixes(self):
        matching_indices = self._matching_indices()
        from types import SimpleNamespace

        re_module = matching_indices.__globals__["re"]
        real_compile = re_module.compile
        calls = []

        class CountingPattern:
            def __init__(self, pattern):
                self.pattern = pattern

            def fullmatch(self, name):
                calls.append(name)
                return self.pattern.fullmatch(name)

        names = ["Dyn3", "Other9", "Dyn01", "Dyn", "Dynx", "Dyn2", "Dyn4x", "Dyn\u0663"]
        with patch.dict(
            matching_indices.__globals__,
            {
                "re": SimpleNamespace(
                    escape=re_module.escape,
                    compile=lambda pattern: CountingPattern(real_compile(pattern)),
                )
            },
        ):
            result = matching_indices(names, "Dyn")

        self.assertEqual(
            calls,
            ["Dyn3", "Dyn01", "Dyn", "Dynx", "Dyn2", "Dyn4x", "Dyn\u0663"],
        )
        self.assertEqual(result, ["01", "2", "3", "\u0663"])

    def test_matching_indices_preserves_unicode_digits_and_sorting(self):
        matching_indices = self._matching_indices()
        names = ["Dyn\u0662", "Dyn01", "Dyn1", "Dyn\u0660\u0661", "Dyn2", "Dyn02", "Dyn2"]
        self.assertEqual(
            matching_indices(names, "Dyn"),
            ["01", "1", "\u0660\u0661", "02", "2", "2", "\u0662"],
        )

    def test_matching_indices_preserves_empty_and_escaped_prefixes(self):
        matching_indices = self._matching_indices()
        self.assertEqual(
            matching_indices(["Z", "\u0661", "01", "0"], ""),
            ["0", "01", "\u0661"],
        )
        prefix = r"A.B+[x]\?"
        names = [prefix + "2", prefix + "01", "AXB+[x]\\?3", prefix]
        self.assertEqual(matching_indices(names, prefix), ["01", "2"])

    def test_matching_indices_runs_regex_for_nonexact_str_subclasses(self):
        matching_indices = self._matching_indices()
        from types import SimpleNamespace

        re_module = matching_indices.__globals__["re"]
        real_compile = re_module.compile
        calls = []

        class CountingPattern:
            def __init__(self, pattern):
                self.pattern = pattern

            def fullmatch(self, name):
                calls.append(name)
                return self.pattern.fullmatch(name)

        class RaisingStartswith(str):
            def startswith(self, *args, **kwargs):
                raise AssertionError("startswith must not be called")

        class FalseStartswith(str):
            def startswith(self, *args, **kwargs):
                return False

        class PrefixSubclass(str):
            def startswith(self, *args, **kwargs):
                raise AssertionError("prefix startswith must not be called")

        names = [RaisingStartswith("Dyn03"), FalseStartswith("Dyn7")]
        with patch.dict(
            matching_indices.__globals__,
            {
                "re": SimpleNamespace(
                    escape=re_module.escape,
                    compile=lambda pattern: CountingPattern(real_compile(pattern)),
                )
            },
        ):
            self.assertEqual(matching_indices(names, "Dyn"), ["03", "7"])
            self.assertEqual(calls, names)

            calls.clear()
            self.assertEqual(
                matching_indices(["Other9", "Dyn1"], PrefixSubclass("Dyn")),
                ["1"],
            )
            self.assertEqual(calls, ["Other9", "Dyn1"])

    def test_matching_indices_releases_previous_match_when_prefix_prefilter_skips(self):
        import gc

        matching_indices = self._matching_indices()
        deleted = []

        class TemporaryName(str):
            def __del__(self):
                deleted.append(True)

        def names():
            yield TemporaryName("Dyn1")
            yield "Other9"
            gc.collect()
            if deleted:
                yield "Dyn2"

        self.assertEqual(matching_indices(names(), "Dyn"), ["1", "2"])


    def test_multiline_layout_noise_does_not_add_concat_indices(self):
        layout = self.root / "NexoDM" / "gui" / "layouts" / "widgets.layout"
        layout.parent.mkdir(parents=True)
        layout.write_bytes(
            ("\ufeff/* caf\u00e9 \U0001f331\r\n"
             "PanelWidgetClass Dyn2 { }\r\n"
             "\r\n"
             "*/ PanelWidgetClass Dyn01 { }\r\n"
             'text "quoted \\" value\r\n'
             "PanelWidgetClass Dyn3 { }\r\n"
             '"\r\n'
             "  // PanelWidgetClass Dyn4 { }\r\n"
             "PanelWidgetClass Dyn10 { }").encode("utf-8")
        )
        src = self.root / "NexoDM" / "scripts" / "Example.c"
        src.write_text('root.FindAnyWidget("Dyn" + i.ToString());\n', encoding="utf-8")
        report = "== NexoDM\n   [WARN] UI_TEST  scripts/Example.c:1\n   -> 0 FAIL, 1 WARN\n"
        self.assertEqual(self.run_classifier(2, report),
                         (0, "WARN UI_TEST scripts/Example.c:1 Dyn CONCAT indices=01,10\n", ""))
