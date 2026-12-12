"""Packaging gate tests; the fake builder cannot touch the real destination."""
from contextlib import contextmanager
from pathlib import Path
import hashlib
import io
import struct
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import build


def string(text):
    return text.encode("ascii") + b"\0"


def archive(prefix="NexoDM", entries=(("Config.cpp", b"alpha", 0),)):
    props = string("") + struct.pack("<5I", 0x56657273, 0, 0, 0, 0)
    props += string("product") + string("dayz ugc") + string("prefix") + string(prefix) + string("")
    headers = b"".join(string(name) + struct.pack("<5I", mime, 0, 0, 0, len(body))
                       for name, body, mime in entries)
    content = props + headers + bytes(21) + b"".join(body for _, body, _ in entries)
    return content + b"\0" + hashlib.sha1(content, usedforsecurity=False).digest()


class BuildGate(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.src = self.root / "source"
        self.src.mkdir()
        (self.src / "$PBOPREFIX$").write_text("NexoDM\n", encoding="ascii")
        (self.src / "Config.cpp").write_bytes(b"alpha")
        self.dest = self.root / "package" / "addons"
        self.dest.mkdir(parents=True)
        self.final = self.dest / build.PBO_NAME
        self.old = archive(entries=(("Config.cpp", b"old!!", 0),))
        self.final.write_bytes(self.old)
        self.scratch_paths = []

    def build(self, candidate, returncode=0):
        def fake(cmd, **_kwargs):
            stage = Path(cmd[2])
            scratch = Path(next(item[6:] for item in cmd if item.startswith("-temp=")))
            self.assertNotEqual(stage, self.dest)
            self.assertFalse((stage / build.PBO_NAME).exists())
            self.scratch_paths.extend([stage, scratch])
            if candidate is not None:
                (stage / build.PBO_NAME).write_bytes(candidate)
            return subprocess.CompletedProcess(cmd, returncode, "", "")

        with patch.object(build.subprocess, "run", fake):
            try:
                return build.pack(self.src, self.dest, "fake")
            finally:
                self.assertEqual(len(self.scratch_paths), 2)
                for path in self.scratch_paths:
                    self.assertFalse(path.exists(), f"temporary directory retained: {path}")

    def reject(self, candidate, message, returncode=0):
        with self.assertRaisesRegex(build.BuildError, message):
            self.build(candidate, returncode)
        self.assertEqual(self.final.read_bytes(), self.old)

    def test_promotes_correct_payload(self):
        candidate = archive()
        count, size, prefix, final = self.build(candidate)
        self.assertEqual((count, size, prefix, final), (1, len(candidate), "NexoDM", self.final))
        self.assertEqual(final.read_bytes(), candidate)

    def test_timeout_preserves_previous_pbo_and_cleans_before_retry(self):
        candidate = archive()
        attempts = []

        def fake(cmd, **kwargs):
            stage = Path(cmd[2])
            scratch = Path(next(item[6:] for item in cmd if item.startswith("-temp=")))
            self.assertNotEqual(stage, self.dest)
            self.assertTrue(stage.is_dir() and scratch.is_dir())
            output = stage / build.PBO_NAME
            self.assertFalse(output.exists())
            self.assertGreater(kwargs["timeout"], 0)
            attempts.append((stage, scratch))
            (scratch / "builder-work.tmp").write_bytes(b"work")
            output.write_bytes(candidate)
            if len(attempts) == 1:
                raise subprocess.TimeoutExpired(cmd, kwargs["timeout"])
            return subprocess.CompletedProcess(cmd, 0, "", "")

        with patch.object(build.subprocess, "run", fake):
            with patch.object(build, "validate_pbo", wraps=build.validate_pbo) as validate:
                with self.assertRaises(subprocess.TimeoutExpired):
                    build.pack(self.src, self.dest, "fake")
                validate.assert_not_called()
                self.assertEqual(self.final.read_bytes(), self.old)
                self.assertEqual(len(attempts), 1)
                for path in attempts[0]:
                    self.assertFalse(path.exists(), f"temporary directory retained: {path}")

                result = build.pack(self.src, self.dest, "fake")
                validate.assert_called_once_with(attempts[1][0] / build.PBO_NAME, self.src, "NexoDM")

        self.assertEqual(len(attempts), 2)
        self.assertEqual(result, (1, len(candidate), "NexoDM", self.final))
        self.assertEqual(self.final.read_bytes(), candidate)
        for path in attempts[1]:
            self.assertFalse(path.exists(), f"temporary directory retained: {path}")

    def test_validation_reads_the_staged_archive_once(self):
        source_body = b"s" * (1024 * 1024 + 19)
        generated_body = b"g" * (1024 * 1024 + 31)
        (self.src / "Config.cpp").write_bytes(source_body)
        candidate = archive(entries=(
            ("texheaders.bin", generated_body, 0),
            ("Config.cpp", source_body, 0),
        ))
        target = self.root / build.PBO_NAME
        real_open = Path.open

        class CountReads(io.BytesIO):
            consumed = 0

            def read(self, size=-1):
                data = super().read(size)
                self.consumed += len(data)
                return data

        reader = CountReads(candidate)

        def open_path(path, mode):
            if path == target:
                self.assertEqual(mode, "rb")
                return reader
            return real_open(path, mode)

        with patch.object(Path, "open", open_path):
            self.assertEqual(build.validate_pbo(target, self.src, "NexoDM"), 2)
        self.assertEqual(reader.consumed, len(candidate))

    def test_scratch_cleanup_failure_preserves_previous_pbo(self):
        real_temp = tempfile.TemporaryDirectory

        @contextmanager
        def temporary_directory(*, prefix, **kwargs):
            with real_temp(prefix=prefix, **kwargs) as path:
                yield path
            if prefix == "nexodm-scratch-":
                raise PermissionError("fixture scratch cleanup failed")

        with patch.object(build.tempfile, "TemporaryDirectory", temporary_directory):
            with self.assertRaisesRegex(PermissionError, "fixture scratch cleanup failed"):
                self.build(archive())
        self.assertEqual(self.final.read_bytes(), self.old)

    def test_replace_failure_preserves_previous_pbo(self):
        with patch.object(build.os, "replace", side_effect=PermissionError("fixture destination locked")) as replace:
            with self.assertRaisesRegex(PermissionError, "fixture destination locked"):
                self.build(archive())
        replace.assert_called_once_with(self.scratch_paths[0] / build.PBO_NAME, self.final)
        self.assertEqual(self.final.read_bytes(), self.old)

    def test_no_new_output_does_not_consider_old_destination(self):
        self.reject(None, "did not produce a new PBO")

    def test_staged_bytes_from_old_sources_are_rejected(self):
        self.reject(self.old, "differs from source")

    def test_wrong_prefix(self):
        self.reject(archive(prefix="different"), "wrong PBO prefix")

    def test_truncated_payload(self):
        self.reject(archive()[:-22], "truncated PBO payload")

    def test_packonly_includes_prefix_marker(self):
        candidate = archive(entries=(("Config.cpp", b"alpha", 0), ("$pboprefix$", (self.src / "$PBOPREFIX$").read_bytes(), 0)))
        self.assertEqual(self.build(candidate)[0], 2)

    def test_declared_file_without_body(self):
        bad = archive()[:-26]
        self.reject(bad, "truncated PBO payload")

    def test_missing_whole_footer(self):
        self.reject(archive()[:-21], "invalid PBO footer")

    def test_invalid_footer(self):
        self.reject(archive()[:-1], "invalid PBO footer")

    def test_bad_footer_checksum_preserves_previous_pbo(self):
        candidate = bytearray(archive())
        candidate[-1] ^= 1
        self.reject(candidate, "PBO footer checksum mismatch")

    def test_checksum_excludes_leading_footer_nul(self):
        candidate = archive()
        wrong = hashlib.sha1(candidate[:-20], usedforsecurity=False).digest()
        self.reject(candidate[:-20] + wrong, "PBO footer checksum mismatch")

    def test_checksum_covers_generated_bytes(self):
        candidate = bytearray(archive(entries=(("Config.cpp", b"alpha", 0), ("texHeaders.bin", b"generated", 0))))
        candidate[-22] ^= 1
        self.reject(candidate, "PBO footer checksum mismatch")

    def test_extra_footer_byte_still_rejected(self):
        self.reject(archive() + b"x", "invalid PBO footer")

    def test_duplicate_entries(self):
        self.reject(archive(entries=(("CONFIG.cpp", b"alpha", 0), ("config.cpp", b"alpha", 0))), "duplicate PBO path")

    def test_unexpected_compression(self):
        self.reject(archive(entries=(("Config.cpp", b"alpha", 1),)), "unexpected compression")

    def test_returncode_prevents_promotion(self):
        self.reject(archive(), "AddonBuilder rc=4", 4)

    def test_wrong_entry_name(self):
        self.reject(archive(entries=(("Other.cpp", b"alpha", 0),)), "unexpected PBO path")

    def test_promotes_one_generated_root_entry(self):
        candidate = archive(entries=(("Config.cpp", b"alpha", 0), ("texHeaders.bin", b"generated", 0)))
        self.assertEqual(self.build(candidate)[0], 2)
        self.assertEqual(self.final.read_bytes(), candidate)

    def test_generated_entry_does_not_allow_other_extras(self):
        self.reject(archive(entries=(("Config.cpp", b"alpha", 0), ("texHeaders.bin", b"generated", 0),
                                     ("Note.txt", b"extra", 0))), "unexpected PBO path")

    def test_generated_name_cannot_collide_with_source(self):
        (self.src / "texHeaders.bin").write_bytes(b"source")
        self.reject(archive(entries=(("Config.cpp", b"alpha", 0), ("texHeaders.bin", b"generated", 0))),
                    "generated path collides with source")

    def test_empty_generated_file_rejected(self):
        self.reject(archive(entries=(("Config.cpp", b"alpha", 0), ("texHeaders.bin", b"", 0))),
                    "wrong generated payload size")

    def test_source_still_checked_with_generated_entry(self):
        self.reject(archive(entries=(("Config.cpp", b"stale", 0), ("texHeaders.bin", b"generated", 0))),
                    "PBO payload differs from source")


if __name__ == "__main__":
    unittest.main()
