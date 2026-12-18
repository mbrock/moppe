#!/usr/bin/env python3
"""Check all downloads together before moving the stable release and feed."""

import argparse
import hashlib
from pathlib import Path
import plistlib
import subprocess
import tarfile
import xml.etree.ElementTree as ET
import zipfile


ROOT = Path(__file__).resolve().parents[1]
SPARKLE = "{http://www.andymatuschak.org/xml-namespaces/sparkle}"
MAC = "moppe-macos-arm64.zip"
WINDOWS = "moppe-windows-x86_64"
LINUX = "moppe-linux-x86_64.tar.gz"
WEB = "moppe-web.zip"
ASSETS = {
    MAC, "moppe-macos-arm64.html", "appcast.xml", WEB, LINUX,
    f"{WINDOWS}.zip", f"{WINDOWS}.exe",
}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(stream):
    h = hashlib.sha256()
    for chunk in iter(lambda: stream.read(1024 * 1024), b""):
        h.update(chunk)
    return h.hexdigest()


def check_land(stream, files, platform):
    # pack-assets stores the relative file names in the executable even
    # when the actual land is compressed. Keep enough overlap for a path
    # straddling a chunk boundary in an archive.
    missing = {f"worlds/{name}\0".encode() for name in files}
    if not missing:
        return
    overlap = max(map(len, missing)) - 1
    tail = b""
    for chunk in iter(lambda: stream.read(1024 * 1024), b""):
        window = tail + chunk
        missing = {marker for marker in missing if marker not in window}
        if not missing:
            return
        tail = window[-overlap:]
    raise ValueError(f"{platform} executable lacks {sorted(missing)}")


def check_mac(folder, tag, land):
    archive = folder / MAC
    with zipfile.ZipFile(archive) as mac:
        info = plistlib.loads(mac.read("moppe.app/Contents/Info.plist"))
        require(mac.testzip() is None, "Mac ZIP checksum failure")
        with mac.open("moppe.app/Contents/MacOS/" + info["CFBundleExecutable"]) as exe:
            check_land(exe, land, "Mac")
    item = ET.parse(folder / "appcast.xml").find("./channel/item")
    require(item is not None, "Missing Sparkle update")
    version = (tag[1:] if tag.startswith("v") else tag[:10].replace("-", "."))
    require(item.findtext(SPARKLE + "shortVersionString")
            == info["CFBundleShortVersionString"] == version,
            "Mac version differs from feed or tag")
    require(info["SUFeedURL"] ==
            "https://github.com/mbrock/moppe/releases/latest/download/appcast.xml",
            "Mac app does not follow the latest feed")
    require(item.findtext(SPARKLE + "version") == info["CFBundleVersion"],
            "Mac build number differs from feed")
    enclosure = item.find("enclosure")
    require(enclosure is not None and enclosure.get(SPARKLE + "edSignature"),
            "Missing signed Mac enclosure")
    require(enclosure.get("url") ==
            f"https://github.com/mbrock/moppe/releases/download/{tag}/{MAC}"
            and int(enclosure.get("length")) == archive.stat().st_size,
            "Feed does not point to this Mac ZIP")


def check_archives(folder, windows_digest, land):
    with zipfile.ZipFile(folder / f"{WINDOWS}.zip") as zip_file:
        with zip_file.open("moppe/moppe.exe") as exe:
            require(digest(exe) == windows_digest,
                    "Windows download differs from zipped executable")
        require(zip_file.testzip() is None, "Windows ZIP checksum failure")
        with (folder / f"{WINDOWS}.exe").open("rb") as exe:
            check_land(exe, land, "Windows")
    with tarfile.open(folder / LINUX, "r:gz") as linux:
        for name in ("moppe/moppe", "moppe/bin/moppe"):
            file = linux.getmember(name)
            require(file.isfile() and file.size and file.mode & 0o111,
                    f"Missing executable in Linux download: {name}")
        with linux.extractfile("moppe/bin/moppe") as exe:
            check_land(exe, land, "Linux")


def check(folder, tag, commit, *, verify=False, desktop_land=None,
          require_routes=False):
    require({p.name for p in folder.iterdir()} == ASSETS | {"SHA256SUMS"},
            "Incomplete or unexpected downloads")
    hashes = {}
    for name in sorted(ASSETS):
        path = folder / name
        require(path.is_file() and path.stat().st_size, f"Empty file {name}")
        with path.open("rb") as stream:
            hashes[name] = digest(stream)
    checksums = folder / "SHA256SUMS"
    lines = {k: f"{v}  {k}\n" for k, v in hashes.items()}
    manifest = "".join(lines.values())
    # The signing job hashed the stapled bundle before transport.
    expected = manifest if verify else lines[MAC]
    require(checksums.read_text() == expected, "Download checksum mismatch")
    files = [desktop_land] if desktop_land else []
    if require_routes:
        require(desktop_land, "Need a desktop land to check its survey")
        files.append(desktop_land + ".routes")
        with zipfile.ZipFile(folder / WEB) as web:
            scripts = [p for p in web.namelist() if p.endswith("/moppe.js")]
            require(len(scripts) == 1 and
                    b".arrows.routes" in web.read(scripts[0]),
                    "Browser download lacks its route survey")
    check_mac(folder, tag, files)
    check_archives(folder, hashes[WINDOWS + ".exe"], files)
    subprocess.run([ROOT / "tools/package-web", "--verify", folder / WEB,
                    "--commit", commit, "--version", tag], check=True)
    if not verify:
        checksums.write_text(manifest)
    print(f"Checked {len(ASSETS)} downloads for {tag} at {commit}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("tag")
    parser.add_argument("commit")
    parser.add_argument("--verify", action="store_true",
                        help="Check an already published set without writing")
    parser.add_argument("--desktop-land",
                        help="Require this embedded land in every desktop game")
    parser.add_argument("--require-routes", action="store_true",
                        help="Check all four games for a packaged route survey")
    args = parser.parse_args()
    check(args.folder, args.tag, args.commit, verify=args.verify,
          desktop_land=args.desktop_land, require_routes=args.require_routes)
