#!/usr/bin/env python3
"""Tests for arduino/tools/build_libs.sh --relocate: the instruction set's options moved into a spec file.

    python3 -m unittest discover -s arduino/tools/tests

Needs bash and perl. It runs the script's two last steps on flags files shaped
as the library builder exports them, and builds nothing.
"""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
SCRIPT = Path(__file__).resolve().parent.parent / "build_libs.sh"

ARCH = "-mabi=ilp32f -march=rv32imafc_zicsr_zifencei_zaamo_zalrsc_xesploop_xespv -mtune=esp-base"
REST = "-specs=picolibc.specs -ffunction-sections -Wno-error=unused-function"
FILES = ("c_flags", "cpp_flags", "S_flags", "ld_flags")


class ArchToSpecs(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.libs = Path(self.tmp.name).resolve() / "esp32p4"
        (self.libs / "flags").mkdir(parents=True)
        for name in FILES:
            (self.libs / "flags" / name).write_text(f"{ARCH} {REST}")

    def tearDown(self):
        self.tmp.cleanup()

    def run_steps(self):
        return subprocess.run(["bash", str(SCRIPT), "--relocate", str(self.libs)],
                              capture_output=True, text=True, check=False)

    def flags(self, name):
        return (self.libs / "flags" / name).read_text()

    def test_the_options_leave_the_c_and_cpp_lines_for_the_spec_file(self):
        done = self.run_steps()
        self.assertEqual(0, done.returncode, done.stderr)
        self.assertEqual(f"*self_spec:\n+ {ARCH}\n\n", self.flags("arch.specs"))
        for name in ("c_flags", "cpp_flags"):
            with self.subTest(name=name):
                self.assertEqual(REST, self.flags(name).strip())

    def test_the_assembly_and_link_lines_keep_them(self):
        self.run_steps()
        for name in ("S_flags", "ld_flags"):
            with self.subTest(name=name):
                self.assertEqual(f"{ARCH} {REST}", self.flags(name))

    def test_a_quoted_option_goes_whole(self):
        (self.libs / "flags" / "c_flags").write_text(f'"-mabi=ilp32f" "-march=rv32imafc_zicsr" -mtune=esp-base {REST}')
        (self.libs / "flags" / "cpp_flags").write_text(f'-mabi=ilp32f -march=rv32imafc_zicsr "-mtune=esp-base" {REST}')
        done = self.run_steps()
        self.assertEqual(0, done.returncode, done.stderr)
        self.assertEqual("*self_spec:\n+ -mabi=ilp32f -march=rv32imafc_zicsr -mtune=esp-base\n\n", self.flags("arch.specs"))
        self.assertEqual(REST, self.flags("c_flags").strip())
        self.assertEqual(REST, self.flags("cpp_flags").strip())

    def test_a_second_run_changes_nothing(self):
        self.run_steps()
        before = {name: self.flags(name) for name in FILES + ("arch.specs",)}
        done = self.run_steps()
        self.assertEqual(0, done.returncode, done.stderr)
        self.assertEqual(before, {name: self.flags(name) for name in FILES + ("arch.specs",)})

    def test_lines_that_choose_different_instruction_sets_stop_the_run(self):
        (self.libs / "flags" / "cpp_flags").write_text(f"-mabi=ilp32 -march=rv32imac_zicsr {REST}")
        done = self.run_steps()
        self.assertEqual(1, done.returncode)
        self.assertIn("different instruction sets", done.stderr)
        self.assertFalse((self.libs / "flags" / "arch.specs").exists())

    def test_lines_that_choose_none_with_no_spec_file_stop_the_run(self):
        for name in ("c_flags", "cpp_flags"):
            (self.libs / "flags" / name).write_text(REST)
        done = self.run_steps()
        self.assertEqual(1, done.returncode)
        self.assertIn("arch.specs", done.stderr)

    def test_lines_with_no_march_stop_the_run(self):
        for name in ("c_flags", "cpp_flags"):
            (self.libs / "flags" / name).write_text(f"-mabi=ilp32f {REST}")
        done = self.run_steps()
        self.assertEqual(1, done.returncode)
        self.assertIn("-march", done.stderr)
        self.assertFalse((self.libs / "flags" / "arch.specs").exists())


if __name__ == "__main__":
    unittest.main()
