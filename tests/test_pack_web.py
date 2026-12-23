import gzip
from pathlib import Path
import re
import runpy
import tempfile
import unittest

pack = runpy.run_path(str(Path(__file__).resolve().parents[1] / "tools/pack_web.py"))["pack"]


class Assets(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name) / "web"
        (self.root / "theme").mkdir(parents=True)
        self.manifest = self.root / "assets.txt"
        self.output = self.root.parent / "generated/assets.inc"

    def test_round_trip(self):
        self.manifest.write_text("index.html\ntheme/main.css\nde.json\n", encoding="utf-8")
        (self.root / "index.html").write_text("<p>Grüße</p>", encoding="utf-8")
        css = self.root / "theme/main.css"
        css.write_text("body {}", encoding="utf-8")
        catalog = self.root / "de.json"
        catalog.write_text('{"greeting":"Grüße"}', encoding="utf-8")
        (self.root / "other.js").write_text("unused", encoding="utf-8")
        pack(self.root, self.output)
        original = self.output.read_text(encoding="utf-8")
        self.assertIn('"/theme/main.css", "text/css; charset=utf-8"', original)
        self.assertIn('"/de.json", "application/json"', original)
        self.assertNotIn("other.js", original)
        modified = self.output.stat().st_mtime_ns
        pack(self.root, self.output)
        self.assertEqual(self.output.stat().st_mtime_ns, modified)
        css.write_text("body { color: red }", encoding="utf-8")
        pack(self.root, self.output)
        result = self.output.read_text(encoding="utf-8")
        self.assertNotEqual(original, result)
        arrays = re.findall(r"data\d+\[\] = \{([^}]*)\}", result)
        self.assertEqual(len(arrays), 3)
        for array, path in zip(arrays, [self.root / "index.html", css, catalog]):
            payload = bytes(map(int, re.findall(r"\d+", array)))
            self.assertEqual(gzip.decompress(payload), path.read_bytes())

    def test_invalid_lists(self):
        for names in ["", "x.js\nx.js", "../index.html", "/other.js", "key.pem", "missing.js"]:
            with self.subTest(names=names):
                self.manifest.write_text(names, encoding="utf-8")
                with self.assertRaises((ValueError, FileNotFoundError)):
                    pack(self.root, self.output)
                self.assertFalse(self.output.exists())


if __name__ == "__main__":
    unittest.main()
