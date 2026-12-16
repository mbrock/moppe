#!/usr/bin/env python3
"""Exercise the land CLIs with local archives and no network or CPU bake."""

import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class LandTools(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)
        self.store = self.root / "test cache"
        self.store.mkdir()
        self.tools = self.root / "tools"
        self.tools.mkdir()
        for name in ("fetch-land", "publish-land"):
            shutil.copy(Path(__file__).with_name(name), self.tools)
        game = self.root / "moppe/game"
        game.mkdir(parents=True)
        (game / "land.hh").write_text("constexpr int LAND_VERSION = 14;\n")
        self.manifest = self.root / "lands.json"
        self.legacy = {"version": 14, "profile": "play", "resolution": 4096,
                       "seed": 123, "file": "legacy.arrows",
                       "url": "https://example.invalid/legacy", "sha256": "0"}
        self.manifest.write_text(json.dumps({"lands": [self.legacy]}))
        (self.store / "legacy.arrows").touch()
        self.stub("bake-land", """
            routes=false
            if [ "$1" = --routes ]; then routes=true; shift; fi
            file="land-$1-$2-$3-$4.arrows"
            echo "$4" > "$file"
            if [ "$routes" = true ]; then
                if [ -e different ]; then echo stale > "$file"; fi
                if [ -e plan ]; then cp plan "$file.routes"; fi
            fi
            echo "$file"
        """)
        # A local directory stands in for the release. Refuse duplicates.
        self.stub("gh", """
            [ "$2" = view ] && exit 0
            [ "$2" = upload ]
            case "$*" in *--clobber*) exit 42;; esac
            [ ! -e "$(basename "$4")" ]
            cp "$4" .
        """)
        self.stub("curl", """
            while [ "$1" != -o ]; do shift; done
            cp "$(basename "$3")" "$2"
        """)
        self.stub("zstd", """
            if [ "$1" = -dc ]; then cat "$2"; else cat > "$5"; fi
        """)

    def stub(self, name, body):
        path = self.tools / name
        path.write_text("#!/bin/sh\nset -eu\n" + body)
        path.chmod(0o700)

    def tool(self, name, *args, ok=True):
        env = dict(os.environ, MOPPE_LAND_DIR=str(self.store),
                   PATH=str(self.tools) + os.pathsep + os.environ["PATH"])
        p = subprocess.run([self.tools / name, *args], env=env, cwd=self.root,
                           capture_output=True, text=True)
        self.assertEqual(p.returncode == 0, ok, p.stderr)
        return p.stdout.strip()

    def test_selects_extent_without_replacing_legacy(self):
        args = ("4096", "play", "123", "80")
        self.tool("fetch-land", *args, ok=False)
        self.tool("publish-land", *args)
        legacy, desktop = json.loads(self.manifest.read_text())["lands"]
        self.assertEqual(legacy, self.legacy)
        self.assertEqual(desktop["km"], 80)
        name = self.tool("fetch-land", "--name-only", *args)
        self.assertEqual(name, desktop["file"])
        self.assertFalse((self.store / name).exists())
        downloaded = Path(self.tool("fetch-land", *args))
        self.assertEqual(downloaded.read_text(), "80\n")
        self.manifest.write_text(json.dumps({"lands": [desktop, legacy]}))
        legacy_path = self.store / "legacy.arrows"
        self.assertEqual(Path(self.tool("fetch-land")), legacy_path)
        before = self.manifest.read_bytes()
        self.tool("publish-land", *args, ok=False)
        self.assertEqual(self.manifest.read_bytes(), before)

    def test_default_and_fractional_width(self):
        for width, extra in ((10, ()), (2.5, ("2.5",))):
            args = ("2048", "play", "7", *extra)
            self.tool("publish-land", *args)
            result = Path(self.tool("fetch-land", *args))
            self.assertEqual(result.read_text(), f"{width}\n")
        self.tool("publish-land", "2048", "play", "7", "nan", ok=False)

    def test_routes_are_separate_and_refresh_without_replacing_land(self):
        args = ("4096", "play", "123", "80")
        self.tool("publish-land", *args)
        land = json.loads(self.manifest.read_text())["lands"][1]
        self.tool("fetch-land", "--routes", "--name-only", *args, ok=False)
        ground = Path(self.tool("fetch-land", *args))
        route_file = ground.name + ".routes"
        local = self.store / route_file
        previous = None
        for revision in (b"first plan", b"second plan"):
            (self.root / "plan").write_bytes(revision)
            self.tool("publish-land", "--routes", *args)
            legacy, entry = json.loads(self.manifest.read_text())["lands"]
            asset = entry.pop("routes")
            self.assertEqual(legacy, self.legacy)
            self.assertEqual(entry, land)
            self.assertEqual(asset["file"], route_file)
            expected = f'{route_file}-{asset["sha256"]}.tar.zst'
            self.assertTrue(asset["url"].endswith("/land-v14/" + expected))
            archive = self.root / expected
            digest = hashlib.sha256(archive.read_bytes()).hexdigest()
            self.assertEqual(digest, asset["sha256"])
            if previous:
                self.assertNotEqual(archive, previous)
                self.assertTrue(previous.exists())
            else:
                self.assertFalse(local.exists())
            previous = archive
            for flags in (("--name-only", "--routes"),
                          ("--routes", "--name-only")):
                self.assertEqual(self.tool("fetch-land", *flags, *args),
                                 route_file)
            self.assertEqual(self.tool("fetch-land", "--routes", *args),
                             str(local))
            self.assertEqual(local.read_bytes(), revision)
            self.assertEqual(ground.read_text(), "80\n")
        # A cached copy has the same name even if the pinned digest changed.
        archive.write_bytes(b"damaged")
        self.tool("fetch-land", "--routes", *args, ok=False)
        self.assertEqual(local.read_bytes(), b"second plan")
        self.tool("fetch-land", "--routes", ok=False)

    def test_routes_must_match_published_bytes(self):
        args = ("4096", "play", "123", "80")
        self.tool("publish-land", "--routes", *args, ok=False)
        self.tool("publish-land", *args)
        before = self.manifest.read_bytes()
        self.tool("publish-land", "--routes", *args, ok=False)
        (self.root / "plan").write_bytes(b"survey")
        (self.root / "different").touch()
        # A stale local land with the right filename is no proof.
        cached = Path(self.tool("fetch-land", *args))
        cached.write_text("stale\n")
        self.tool("publish-land", "--routes", *args, ok=False)
        self.assertEqual(self.manifest.read_bytes(), before)
        self.assertEqual(list(self.root.glob("*.routes-*.tar.zst")), [])


if __name__ == "__main__":
    unittest.main()
