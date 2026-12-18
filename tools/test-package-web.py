#!/usr/bin/env python3
"""Exercise the static WebGPU package and publisher without a build or network."""

import hashlib
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from threading import Thread
import unittest
import zipfile


ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / "tools"
COMMIT = "e8" * 20


def script(path, body):
    path.write_text("#!/usr/bin/env bash\nset -eu\n" + body + "\n")
    path.chmod(0o755)


class WebRelease(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="Moppe web ")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.build = self.root / "sample"
        self.build.mkdir()
        shell = (ROOT / "moppe/platform/web/shell.html").read_text()
        (self.build / "moppe.html").write_text(
            shell.replace("@MOPPE_WEB_PROGRAM@", "moppe"))
        (self.build / "moppe.data").write_bytes(b"land")
        (self.build / "moppe.js").write_text(
            '"moppe.wasm";({"remote_package_size":4})')
        (self.build / "moppe-refine-worker.js").write_text(
            '"moppe-refine-worker.wasm"')
        for stem in ("moppe", "moppe-refine-worker"):
            (self.build / (stem + ".wasm")).write_bytes(b"\0asm\1\0\0\0")

    def package(self, *args, ok=True):
        result = subprocess.run([TOOLS / "package-web", "--commit", COMMIT, *args],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode == 0, ok, result.stderr)
        return result.stdout.strip()

    def test_release(self):
        flags = ["--version", "2026-12-18-e8e8e8e8"]
        self.package(self.build, self.root / "wrong", "--version",
                     "2026-12-18-e8e8e8e9", ok=False)
        site, archive = self.root / "play", self.root / "moppe-web.zip"
        release = self.package(self.build, site, "--zip", archive, *flags)
        self.package("--verify", archive, *flags)
        self.package("--verify", archive, "--commit", "0" * 40, *flags, ok=False)
        self.package("--verify", archive, "--version", "v4.3.1", ok=False)
        version = json.loads((site / "version.json").read_text())
        self.assertEqual(version["commit"], COMMIT)
        self.assertEqual(version["version"], "2026-12-18-e8e8e8e8")
        self.assertEqual(len(version["files"]), 6)
        with zipfile.ZipFile(archive) as zipped:
            for name, info in version["files"].items():
                data = zipped.read(f"releases/{release}/{name}")
                self.assertEqual(data, (self.build / name).read_bytes())
                self.assertEqual(info["sha256"], hashlib.sha256(data).hexdigest())
                self.assertEqual(info["bytes"], len(data))
        other = self.root / "other.zip"
        self.package(self.build, self.root / "copy", "--zip", other, *flags)
        self.assertEqual(archive.read_bytes(), other.read_bytes())
        # Same commit, different payload. URLs and verification must change.
        (self.build / "moppe.data").write_bytes(b"lake")
        repeat = self.package(self.build, self.root / "new", *flags)
        self.assertNotEqual(release, repeat)
        with zipfile.ZipFile(archive) as zipped, zipfile.ZipFile(other, "w") as bad:
            for name in zipped.namelist():
                data = b"lake" if name.endswith(".data") else zipped.read(name)
                bad.writestr(name, data)
        self.package("--verify", other, *flags, ok=False)

    def test_reject_incomplete_build(self):
        site = self.root / "play"
        (self.build / "moppe-refine-worker.wasm").unlink()
        self.package(self.build, site, ok=False)
        self.assertFalse(site.exists())
        (self.build / "moppe-refine-worker.wasm").write_bytes(b"\0asm\1\0\0\0")
        (self.build / "moppe.data").write_bytes(b"short")
        self.package(self.build, site, ok=False)
        self.assertFalse(site.exists())

    def test_verify_site(self):
        site = self.root / "play"
        release = self.package(self.build, site)

        class Pages(SimpleHTTPRequestHandler):
            extensions_map = {
                ".data": "application/octet-stream",
                ".js": "application/javascript; charset=utf-8",
                ".wasm": "application/wasm",
            }

            def log_message(self, *args):
                pass

        handler = partial(Pages, directory=str(self.root))
        with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
            worker = Thread(target=server.serve_forever, daemon=True)
            worker.start()
            try:
                url = f"http://127.0.0.1:{server.server_port}/play/"
                verify = ["--verify-site", url, release]
                self.package(*verify)
                self.package(*verify, "--commit", "a" * 40, ok=False)
                # The same commit can be rebuilt with different bytes.
                stale = release[:13] + "0" * 16
                self.package("--verify-site", url, stale, ok=False)
                Pages.extensions_map[".wasm"] = "application/octet-stream"
                self.package(*verify, ok=False)
                Pages.extensions_map[".wasm"] = "application/wasm"
                data = site / "releases" / release / "moppe.data"
                data.write_bytes(b"lake")  # Same length, different hash.
                self.package(*verify, ok=False)
            finally:
                server.shutdown()
                worker.join()

    def test_stale_entry(self):
        site = self.root / "play"
        self.package(self.build, site)
        info = json.loads((site / "version.json").read_text())
        self.assertIsNone(info["version"])
        entry = TOOLS / "web-host/test-entry.mjs"
        subprocess.run(["node", entry, site], check=True)

    def test_static_light_cache(self):
        test = TOOLS / "web-host/test-shades.mjs"
        subprocess.run(["node", test], check=True)

    def test_publisher_recovers(self):
        # Use the real Makefile, publisher and packager with local stand-ins
        # for Git, the baker and the compiler. Include spaces in every path.
        root = self.root / "own checkout"
        site = self.root / "served files"
        tools = root / "tools"
        tools.mkdir(parents=True)
        shutil.copy(ROOT / "Makefile", root)
        for name in ("publish-web", "package-web", "web-index.html"):
            shutil.copy(TOOLS / name, tools)
        (root / "tip").write_text(COMMIT)
        (root / "head").write_text("a" * 40)
        script(tools / "git", '''
case "$1" in
  fetch) ;;
  rev-parse) if [[ "$2" = HEAD ]]; then cat head; else cat tip; fi ;;
  checkout) cp tip head ;;
  *) exit 99 ;;
esac''')
        script(tools / "nix", 'shift 2; exec "$@"')
        for name in ("emcc", "zstd", "brotli"):
            script(tools / name, "exit 0")
        script(tools / "emcmake", 'exec "$@"')
        script(tools / "bake-land", '''
echo bake >> count
mkdir -p "$MOPPE_BAKE_BUILD_DIR"
[[ ! -e "$MOPPE_BAKE_BUILD_DIR/stale-ninja" ]] || exit 1
file="$MOPPE_LAND_DIR/land-baked.arrows"
echo land > "$file"
[[ "$1" == --routes ]] || exit 1
echo survey > "$file.routes"
echo "$file"''')
        script(tools / "cmake", '''
if [[ "$1" = -B ]]; then
  touch "$2/build.ninja"
else
  [[ "$1" = --build && ! -e "$2/stale-ninja" && ! -e broken ]] || exit 1
  [[ -f "$2/lands/land-baked.arrows" ]] || exit 1
  [[ -s "$2/lands/land-baked.arrows.routes" ]] || exit 1
  cp "$FIXTURE"/* "$2/"
fi''')
        env = dict(os.environ, MOPPE_WEB_ROOT=str(site), FIXTURE=str(self.build),
                   PATH=str(tools) + os.pathsep + os.environ["PATH"])
        cache = root / "build-web/publisher"
        (cache / "native").mkdir(parents=True)
        (cache / ".moppe-publisher").touch()
        (cache / "native/stale-ninja").touch()
        keep = root / "build-web/keep"
        keep.touch()

        def run(expected, ok=True, force=False):
            command = [tools / "publish-web"]
            if force:
                command.append("--force")
            result = subprocess.run(command, env=env, cwd=root,
                                    text=True, capture_output=True)
            self.assertEqual(result.returncode == 0, ok, result.stderr)
            calls = (root / "count").read_text().splitlines()
            self.assertEqual(len(calls), expected)
            self.assertTrue(keep.exists())
            self.assertFalse(list(site.glob(".web-*")))
            return (site / "version.json").read_bytes()

        first = run(2)
        self.assertEqual(first, run(2))
        lands = cache / "wasm/lands"
        (lands / "land-baked.arrows").write_text("stale")
        (lands / "land-old.arrows").touch()
        (lands / "land-old.arrows.routes").touch()
        (lands / "land-baked.arrows.routes").write_text("stale")
        (root / "tip").write_text("b" * 40)
        second = run(3)
        self.assertNotEqual(first, second)
        self.assertEqual((lands / "land-baked.arrows").read_text(), "land\n")
        self.assertFalse((lands / "land-old.arrows").exists())
        self.assertFalse((lands / "land-old.arrows.routes").exists())
        self.assertEqual((lands / "land-baked.arrows.routes").read_text(),
                         "survey\n")
        (cache / "wasm/stale-ninja").touch()
        (root / "tip").write_text("c" * 40)
        third = run(5)
        self.assertNotEqual(second, third)
        (root / "broken").touch()
        (root / "tip").write_text("d" * 40)
        self.assertEqual(third, run(7, ok=False))
        self.assertEqual(third, run(7))  # failed source isn't retried forever
        (root / "broken").unlink()
        self.assertNotEqual(third, run(8, force=True))
        self.assertTrue((site / "releases" / json.loads(third)["release"]).is_dir())


if __name__ == "__main__":
    unittest.main()
