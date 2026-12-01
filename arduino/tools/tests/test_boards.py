#!/usr/bin/env python3
"""Tests for arduino/boards.txt: the board's name and its esptool lines for Burn Bootloader and Upload Using
Programmer.

    python3 -m unittest discover -s arduino/tools/tests

Needs nothing installed: it reads arduino/boards.txt as the package ships it.
The platform's own recipes for those two menu actions erase the whole chip
and write the sketch at 0x10000, over kodeOS; the board's lines take their
place.
"""
import re
import sys
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
BOARDS = Path(__file__).resolve().parent.parent.parent / "boards.txt"

NAME_KEY = "kodedot.name"
ERASE_KEY = "kodedot.tools.esptool_py.erase.pattern_args"
PROGRAM_KEY = "kodedot.tools.esptool_py.program.pattern_args"
# A flash address written as a number, not as a property of the build.
LITERAL_ADDRESS = re.compile(r"(?<![\w{.])0x[0-9A-Fa-f]+\b")
# write-flash's options that take a value; every other option is a flag.
WRITE_FLASH_VALUED = ("--flash-mode", "--flash-freq", "--flash-size", "--spi-connection")


def read_boards(path):
    """The key=value lines of a boards.txt, comments and blank lines left out."""
    lines = {}
    for line in path.read_text().splitlines():
        text = line.strip()
        if text and not text.startswith("#") and "=" in text:
            key, value = text.split("=", 1)
            lines[key] = value
    return lines


class Boards(unittest.TestCase):
    def setUp(self):
        self.lines = read_boards(BOARDS)

    def value(self, key):
        """The value of a key, the test failing by name when boards.txt lacks it."""
        self.assertTrue(key in self.lines, f"boards.txt has no {key}")
        return self.lines[key]

    def test_both_menu_actions_have_the_boards_own_line(self):
        for key in (ERASE_KEY, PROGRAM_KEY):
            with self.subTest(key=key):
                self.value(key)

    def test_the_program_line_writes_at_the_flash_offset(self):
        """write-flash's address and file pairs are one: the flash offset and the sketch."""
        words = self.value(PROGRAM_KEY).split()
        self.assertEqual(1, words.count("write-flash"))
        after = words[words.index("write-flash") + 1:]
        pairs = []
        valued = False
        for word in after:
            if valued:
                valued = False
            elif word in WRITE_FLASH_VALUED:
                valued = True
            elif not word.startswith("-"):
                pairs.append(word)
        self.assertEqual(["{build.flash_offset}", '"{build.path}/{build.project_name}.bin"'], pairs)

    def test_the_erase_line_writes_nothing(self):
        self.assertNotIn("write-flash", self.value(ERASE_KEY))

    def test_neither_line_erases_the_chip(self):
        for key in (ERASE_KEY, PROGRAM_KEY):
            with self.subTest(key=key):
                text = self.value(key)
                self.assertNotIn("erase-flash", text)
                self.assertNotIn("erase-region", text)

    def test_neither_line_names_a_literal_address(self):
        for key in (ERASE_KEY, PROGRAM_KEY):
            with self.subTest(key=key):
                text = self.value(key)
                self.assertIsNone(LITERAL_ADDRESS.search(text), text)

    def test_the_flash_offset_is_the_mailbox(self):
        self.assertEqual("0x1A00000", self.value("kodedot.build.flash_offset"))

    def test_the_board_carries_the_products_name(self):
        self.assertEqual("Kode Dot", self.value(NAME_KEY))


if __name__ == "__main__":
    unittest.main()
