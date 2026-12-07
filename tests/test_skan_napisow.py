from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import skan_napisow


def pak(path, text):
    raw = ("\ufeff" + text).encode("utf-16-le")
    blob = zlib.compress(raw)
    def string(value):
        data = value.encode("ascii")
        return struct.pack("<I", len(data)) + (data + b"\0" if data else b"")
    root = struct.pack("<QQQQI", 0, 0, 0, 0, 0x10) + string("") + struct.pack("<II", 0, 1)
    root += struct.pack("<QQQQIQQQII", 0, 0, 0, 0, 0, 48, len(blob), len(raw), 0, 2)
    root += string("Strings/stringtable.ini") + string("")
    header = struct.pack("<I4sIIIIQQQ", 0, b"G3V0", 0, 0, 0, 0, 48, 48 + len(blob), 48 + len(blob) + len(root))
    path.write_bytes(header + blob + root)


class ScanTest(unittest.TestCase):
    def test_patch_language_fallback_and_selection(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = Path(tmp) / "Data"
            data.mkdir()
            pak(data / "Strings.pak", "Languages=English;Polish\nGO_XP=old;;stare\n")
            pak(data / "Strings.p00", "Languages=English;Polish\nGO_XP=points;;punkty $(value)\n"
                                      "GO_LevelUp=level up;;\nGO_NewLog=journal;;dziennik\n"
                                      "INFO_SECRET=private;;prywatny\n")
            out = Path(tmp) / "out.txt"
            run = subprocess.run([sys.executable, str(ROOT / "tools/skan_napisow.py"), "--data", str(data),
                                  "--out", str(out)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)
            result = out.read_text(encoding="utf-8")
            self.assertIn("Strings.p00", result)
            self.assertIn("GO_XP [Polish] = punkty $(value)", result)
            self.assertIn("GO_LevelUp [English (fallback)] = level up", result)
            self.assertIn("GO_NewLog [Polish] = dziennik", result)
            self.assertNotIn("INFO_SECRET", result)
            self.assertNotIn("stare", result)

    def test_no_table_is_an_error(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "out.txt"
            run = subprocess.run([sys.executable, str(ROOT / "tools/skan_napisow.py"), "--data", tmp,
                                  "--out", str(out)], capture_output=True, text=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertIn("Nie znaleziono stringtable.ini", run.stderr)
            self.assertFalse(out.exists())

    def test_extra_results_are_bounded(self):
        entries = {f"go_log{i:03}": (f"GO_Log{i:03}", "x" * 301, "Polish") for i in range(65)}
        result = skan_napisow.report("a.pak", "stringtable.ini", "Polish", ["Polish"], 0, entries)
        self.assertIn("(pominięto 5 dalszych kluczy)", result)
        self.assertIn("[ucięto]", result)
        self.assertNotIn("GO_Log064", result)

    def test_missing_language_uses_first_column_without_english(self):
        langs, col, entries = skan_napisow.parse_table("Languages=German;French\nGO_XP=erster;;deuxième\n", "Polish")
        self.assertEqual(langs, ["German", "French"])
        self.assertEqual(col, -1)
        self.assertEqual(entries["go_xp"][1:], ("erster", "kolumna 0 (fallback)"))


if __name__ == "__main__":
    unittest.main()
