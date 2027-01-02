# Moppe on a Steam Deck

The recommended Deck build is `packages.x86_64-linux.moppe-steamdeck`.
Build it with Nix on an x86_64 Linux machine, copy one tarball to the Deck,
and unpack it anywhere in your home directory. **The Deck needs no Nix,
root access, or system changes.** It uses SteamOS's Vulkan loader and RADV.
The original Nix package remains available as an alternative below.

## Build and install the portable version

On the build machine, from this repository:

```sh
nix build .#moppe-steamdeck
ls -lh result/moppe-steamdeck.tar.gz
cat result/verification.txt
scp result/moppe-steamdeck.tar.gz deck@steamdeck:~/Downloads/
```

SSH is just one way to transfer the archive; a USB drive works too. In
Desktop Mode on the Deck, open Konsole and unpack it:

```sh
mkdir -p ~/Games
tar -xzf ~/Downloads/moppe-steamdeck.tar.gz -C ~/Games
~/Games/moppe/moppe
```

Keep the entire unpacked directory together. `bin/worlds/default` contains
the finished 80 km world (4096 samples, seed 123), including the roads.
The package build runs the game's own loader against the published land
and reads the result back before archiving it. A fresh Deck reads it in
place. Vulkan compiles the scene in the background during loading.

The executable still carries fonts, textures, opening data, SPIR-V shaders
and the published land from `lands.json`. It unpacks assets on demand into
`~/.cache/moppe/assets/`. Other seeds and edited landscapes still use the
local generator and cache under `~/.cache/moppe/`.
No shader compiler or other build tools are needed on the Deck.

In Steam, choose **Games → Add a Non-Steam Game → Browse**, select
`/home/deck/Games/moppe/moppe`, and name it Moppe. Set launch options to:

```
%command% --fullscreen
```

Run it as a native Linux game (do not force Proton), then return to Game
Mode. The launcher works from any working directory and with spaces in
its installation path. It preserves Steam's overlay, library search path,
and Vulkan driver selection. If choosing a Steam Linux Runtime manually,
use **Steam Linux Runtime 3.0 (sniper)**.

To update, quit the game and replace the whole `~/Games/moppe` directory
with a freshly unpacked archive. The cache in your home directory survives;
changes to the land version cause the corresponding world to be rebuilt.

## How the portable build works

`moppe/platform/sdl/steamdeck.nix` uses Zig 0.16's Clang 21 C/C++ drivers
with target `x86_64-linux-gnu.2.31` and the x86-64-v3 CPU baseline (supported
by both Deck models). Clang 21 supports this game's C++23 and `#embed` shader
sources. Luv runs natively during the Nix build and its generated SPIR-V
is embedded in the executable.

The glibc baseline is **2.31**, verified against Valve's [sniper package
sources](https://repo.steampowered.com/steamrt-images-sniper/snapshots/latest-container-runtime-depot/sources/)
(`glibc_2.31-13+deb11u14` when checked). Debian 11 uses the same ABI baseline.
The ELF interpreter is `/lib64/ld-linux-x86-64.so.2`, not a Nix store path.

SDL3, libc++, the C++ ABI/unwind support, and volk's Vulkan dispatch are
statically linked. The glibc family stays dynamic so host graphics drivers
share the host libc. The optional `MOPPE_VULKAN_DYNAMIC` CMake setting uses
volk to open `libvulkan.so.1` and resolve the renderer's Vulkan calls; SDL
also opens the host loader for window surfaces. The existing Nix package
retains its direct Vulkan linkage.

SDL is built from the unpatched upstream source: it loads X11/Wayland,
PulseAudio/ALSA, and udev by their library names, without Nix paths. Those
libraries are supplied by SteamOS or the Steam runtime. This is a portable
game bundle, not a replacement for the host desktop/graphics stack. Mesa,
LLVM, Vulkan loaders, glibc, and display/audio libraries are not bundled.
Optional video recording still requires a host `ffmpeg` executable.

Each tarball build runs `moppe/platform/sdl/verify-steamdeck.py` and fails
if the executable has an unexpected `NEEDED` entry, a Nix store reference,
an RPATH/RUNPATH, an incorrect interpreter, or GLIBC requirements above
2.31. The report is saved beside the archive as `verification.txt`.

## Playing and graphics

Press **View** (the two rectangles left of the screen) on foot or in a
land vehicle or watercraft to bring up the adventure cursor. Press it
again to return to direct movement. You can leave a route running and
take over with the left stick when you want.

| Adventure control | What it does |
| --- | --- |
| Left stick | Move the compass needle. Nudge to aim precisely. |
| Right stick | Orbit and tilt the camera without interrupting a route. |
| A | Select an object or travel to the tip of the needle. |
| Double-tap A from rest | Run to the selected spot. |
| Hold A and aim | Guide the hiker or vehicle. Aim farther away for speed. |
| Release a hold and tap A twice | Lock the course. Press A on the ground to stop. |
| B | Back out of a choice, or cancel travel and resume direct control. |
| X / Y on foot | Scan nearby objects / open the pack. |
| L1 / R1 | Zoom out / in. |

On an action wheel, use the left stick or D-pad to highlight a choice,
A to confirm and B to go back. Try X, then aim at the bike's name and
press A to choose what to do with it.

Steam Input presents the Deck's controls as a standard gamepad. In direct
play, the left stick moves or steers, the right stick looks around, and
the right trigger boosts. `A`
deploys the glider or restarts, `B` mounts/dismounts, `X` cycles the camera,
and `Y` boosts, flares, or skips the opening. The D-pad navigates Terrain
Lab. Steam's trackpad mouse mapping also works. Keyboard controls are in
`AGENTS.md`; Steam+X opens the on-screen keyboard.

The portable launcher selects `--graphics-quality deck` on Jupiter and
Galileo. Live play targets 30 fps. At 1280×800, the scene starts at native
resolution and can fall to 880×550. The HUD stays native. Vegetation uses
55% of the scene height to decide when detailed leaves, grass and flowers
give way to simpler shapes. Shadows, water and undergrowth stay on. Motion
blur and depth of field are off.

A later preset overrides the launcher, including the frame cap. For example,
use `%command% --fullscreen --graphics-quality high` to try the 60 fps
target with full vegetation detail. An explicit `--render-scale` fixes
scene dimensions. Captures bypass the live limiter.

### Measurements on Galileo

On 2026-12-18, the offscreen RADV ride at 1280×800 took 44.27 ms per
frame on the GPU with the original high settings at native resolution,
and 36.97 ms with the Deck preset at native resolution. The 95th
percentile fell from 50.04 to 40.25 ms. In separate breakdown runs,
blades fell from 5.94 to 2.45 ms and close tree cards from 10.30 to
8.85 ms. The latter remain the most expensive draw on this route.

Live play needs dynamic resolution even with these savings. Across three
ten-second intervals after loading, the Deck preset ran at 29.77–30.00
fps with a worst frame of 73 ms. The renderer reported scene sizes from
880×550 to 1120×700. The previous default started at half size and could
shrink again, reporting 240×150 to 640×400 on the same ride. These are
periodic samples from offscreen play, independent of Gamescope.

### Reproduce a Deck profile

Copy `tools/vulkan-profile` to the Deck and run it with Python 3. Quit
Moppe first. These commands measure the same four seconds of the ride
after two seconds of warmup, offscreen on the Deck GPU.

```sh
export MOPPE_BUILD_DIR="$HOME/Games/moppe"
python3 vulkan-profile /tmp/high ride --size 1280x800 --seconds 4 \
  --quality high --render-scale 1
python3 vulkan-profile /tmp/deck ride --size 1280x800 --seconds 4 \
  --quality deck --render-scale 1
```

Add `--breakdown` to split the scene into individual draws. The extra pass
boundaries affect the timings. For live adaptive sizes and host frame rate,
run the following and quit after the ride has played for at least 30 seconds.

```sh
MOPPE_OPENING=none MOPPE_DEMO=1 MOPPE_CLOCK=11 MOPPE_WEATHER=fair \
  MOPPE_FPS_REPORT=1 MOPPE_NHAL_TIMINGS=1 ~/Games/moppe/moppe --fullscreen
```

## Troubleshooting

- Run the launcher from Konsole to see errors. For a Steam log, use
  `MOPPE_FPS_REPORT=1 %command% --fullscreen > /home/deck/moppe.log 2>&1`.
- No Vulkan device: run `VK_LOADER_DEBUG=driver ~/Games/moppe/moppe`.
  The portable build should find **the host's** RADV ICD, normally under
  `/usr/share/vulkan/icd.d/`. Remove stale `VK_DRIVER_FILES` or
  `VK_ICD_FILENAMES` overrides. Do not point it at a Nix Mesa driver.
- A black screen or no Game Mode window: try
  `SDL_VIDEO_DRIVER=x11 %command% --fullscreen` (gamescope has Xwayland).
- A slow first load: look for `moppe: world cache: bundled=` in
  `~/.steam/steam/logs/console-linux.txt`. If the default world instead
  logs a cache miss, check that you unpacked `bin/worlds/default` next
  to the executable. Other worlds can take minutes on first generation.
- A missing `libvulkan.so.1` error means the host/runtime graphics stack
  is absent or hidden; installing Nix on the Deck is not the remedy.

## Alternative: install the original Nix package

This route bundles its own Mesa driver and a larger Nix closure. It can
be useful on hosts whose system Vulkan stack is unsuitable.

1. In Desktop Mode, set a `deck` password with `passwd` if needed. Install
   Nix using the [Determinate installer](https://install.determinate.systems/):

   ```sh
   curl -fsSL https://install.determinate.systems/nix | sh -s -- install
   ```

   Open a new Konsole window afterward. This needs `sudo`, several GB of
   disk space, and time to compile the game and shader compiler if uncached.

2. Install and run:

   ```sh
   nix profile install github:mbrock/moppe#moppe
   moppe
   ```

3. Add `/home/deck/.nix-profile/bin/moppe` to Steam, with
   `%command% --fullscreen` as above. Update with `nix profile upgrade moppe`.

`moppe/platform/sdl/linux.nix` packages this version. On systems without
NixOS's `/run/opengl-driver`, its wrapper chooses the closure's Mesa
(unless `VK_DRIVER_FILES`/`VK_ICD_FILENAMES` is already set), replaces
`LD_LIBRARY_PATH`, and clears `LD_PRELOAD`. This behavior belongs only to
the Nix alternative; the portable launcher preserves the host environment.

## Verification and remaining Deck checks

On igloo, the portable binary passes both `readelf` and `objdump` checks:
its only `NEEDED` libraries are `libm.so.6`, `libc.so.6`,
`ld-linux-x86-64.so.2`, `libpthread.so.0`, and `libdl.so.2`. Its newest
required GLIBC symbol is **2.29**, within the 2.31 target. There are no
RPATH/RUNPATH entries or embedded Nix store paths in the stripped binary.
The original `.#moppe` Nix package also builds successfully.

The unpacked portable game runs `--help` in a bare Debian 11 container
(glibc 2.31), with no Nix installed or mounted. On igloo's Ubuntu host,
with a clean environment and `/nix` hidden by bubblewrap, it opens an X11
window under Xvfb, loads the system Vulkan loader and Mesa llvmpipe,
reads the bundled default land, builds and caches the world, renders a
640×400 gameplay frame, saves a PNG, and exits successfully. The test
uses a fresh home directory and a bundle path containing a space.

To repeat the checks on a Linux host with Docker, Xvfb, bubblewrap, and
system Mesa software Vulkan installed:

```sh
nix build .#moppe-steamdeck
probe=$(mktemp -d)
mkdir -p "$probe/unpacked game" "$probe/home" "$probe/frames"
tar -xzf result/moppe-steamdeck.tar.gz -C "$probe/unpacked game"
python3 moppe/platform/sdl/verify-steamdeck.py \
  "$probe/unpacked game/moppe/bin/moppe"
docker run --rm --network none \
  -v "$probe/unpacked game:/game:ro" debian:bullseye-slim \
  /game/moppe/moppe --help
env -i PATH=/usr/bin:/bin HOME="$probe/home" \
  SDL_VIDEO_DRIVER=x11 SDL_AUDIO_DRIVER=dummy \
  VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json \
  MOPPE_DEMO=1 MOPPE_OPENING=none \
  xvfb-run -a bwrap --ro-bind / / --dev-bind /dev /dev --tmpfs /nix \
  --bind "$probe" "$probe" --chdir /tmp -- \
  "$probe/unpacked game/moppe/moppe" \
  --seed 123 --window-size 640x400 --graphics-quality low \
  --screenshot "$probe/frames/shot.png"
```

Use the software ICD filename installed by your distribution if it differs.
Igloo has no GPU device exposed, so this does **not** verify real Deck/RADV
rendering. The offscreen Deck runs above exercise RADV but do not test Game Mode
presentation, Steam overlay/Input, audio or suspend/resume. The Debian
check verifies the glibc baseline, not a full sniper/pressure-vessel session.
