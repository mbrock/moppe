"""Stage a tiny synthetic garden without a browser or private files."""
import gzip
from hashlib import sha256
import json
from pathlib import Path
import runpy
import tempfile
import unittest


TOOLS = Path(__file__).resolve().parents[2] / "tools"
package = runpy.run_path(str(TOOLS / "package-garden-web"))["package"]


class BrowserGarden(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.build = self.root / "build"
        self.build.mkdir()
        (self.build / "moppe-garden.html").write_text(
            '<html data-garden=""><script src="moppe-garden.js"></script>')
        for ext in ("js", "wasm", "data"):
            (self.build / f"moppe-garden.{ext}").write_bytes(ext.encode())
        (self.build / "unrelated.bin").write_bytes(b"other app")
        self.site = self.root / "study" / "site"
        self.site.mkdir(parents=True)
        self.plot = self.site / "plot.txt"
        self.plot.write_bytes(b"survey sample\n")
        (self.site / "notes.txt").write_bytes(b"scratch")
        self.config = self.root / "private.json"
        self.files = {"site/plot.txt": sha256(self.plot.read_bytes()).hexdigest()}
        self.out = self.root / "release"

    def stage(self, route="quiet-path"):
        spec = {"directory": "study", "files": self.files}
        self.config.write_text(json.dumps({route: spec}))
        package(self.build, self.out, self.config)

    def test_only_reviewed_files_and_no_project_index(self):
        self.stage()
        self.assertNotIn("quiet-path", (self.out / "index.html").read_text())
        self.assertFalse((self.out / "garden.json").exists())
        self.assertFalse(list(self.out.rglob("unrelated.bin")))
        page = self.out / "quiet-path"
        self.assertIn('data-garden="garden.json"', (page / "index.html").read_text())
        entries = json.loads((page / "garden.json").read_text())["files"]
        self.assertEqual([e["path"] for e in entries], list(self.files))
        part, = entries[0]["parts"]
        key, length, width = part
        data = gzip.decompress((page / "parts" / key).read_bytes())
        self.assertEqual((data, length, width),
                         (self.plot.read_bytes(), len(data), 0))

    def test_changed_files_stop_packaging(self):
        self.plot.write_bytes(b"a different survey")
        with self.assertRaisesRegex(ValueError, "Review"):
            self.stage()

    def test_route_cannot_replace_the_application(self):
        with self.assertRaisesRegex(ValueError, "URL segment"):
            self.stage("App")

    def test_project_may_not_follow_symlink_outside_its_directory(self):
        (self.site / "extra").symlink_to(self.build / "unrelated.bin")
        self.files["site/extra"] = sha256(b"other app").hexdigest()
        with self.assertRaisesRegex(ValueError, "under the project"):
            self.stage()
