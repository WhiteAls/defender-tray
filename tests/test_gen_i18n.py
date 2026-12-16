#!/usr/bin/env python3
"""Unit tests for scripts/gen_i18n.py locale validation and pool layout."""

import json
import os
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if ROOT not in sys.path:
    sys.path.insert(0, ROOT)

from scripts import gen_i18n  # noqa: E402


class TestGenI18n(unittest.TestCase):
    def test_utf16_units_counts_surrogate_pairs(self) -> None:
        self.assertEqual(gen_i18n.utf16_units("abc"), 3)
        self.assertEqual(gen_i18n.utf16_units("щит"), 3)
        # Non-BMP emoji takes 2 UTF-16 code units in wchar_t.
        self.assertEqual(gen_i18n.utf16_units("\U0001f6e1"), 2)

    def test_render_header_pool_offsets_match_strings(self) -> None:
        keys = ["tip_a", "start_a_title"]
        locales = [
            {
                "meta": {"code": "en", "name": "English", "lang_id": 9},
                "strings": {"tip_a": "Hi", "start_a_title": "Title"},
            }
        ]
        out = gen_i18n.render_header(keys, locales)
        # Offsets: "en\0" (0..2), "English\0" (3..10), "Hi\0" (11..13), "Title\0" (14..)
        self.assertIn("0u, 3u, 9u,", out)
        self.assertIn("11u, 14u,", out)

    def test_missing_key_fails_validation(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            with open(os.path.join(tmp, "en.json"), "w", encoding="utf-8") as f:
                json.dump(
                    {
                        "_meta": {"code": "en", "name": "English", "lang_id": 9},
                        "tip_a": "OK",
                        "menu_exit": "Exit",
                    },
                    f,
                )
            with open(os.path.join(tmp, "de.json"), "w", encoding="utf-8") as f:
                json.dump(
                    {
                        "_meta": {"code": "de", "name": "Deutsch", "lang_id": 7},
                        "tip_a": "OK",
                    },
                    f,
                )
            with self.assertRaises(SystemExit):
                gen_i18n.load_locales(tmp)

    def test_utf16_title_limit_enforced(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            # 32 non-BMP chars = 64 UTF-16 units (> 63 szInfoTitle limit).
            with open(os.path.join(tmp, "en.json"), "w", encoding="utf-8") as f:
                json.dump(
                    {
                        "_meta": {"code": "en", "name": "English", "lang_id": 9},
                        "start_on_title": "\U0001f6e1" * 32,
                    },
                    f,
                )
            with self.assertRaises(SystemExit):
                gen_i18n.load_locales(tmp)


if __name__ == "__main__":
    unittest.main()
