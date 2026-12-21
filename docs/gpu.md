# GPU tickets

An Amp orb can record Moppe on chapel's RX 6600 XT without starting a
second agent, pushing a branch or joining the tailnet. A systemd user
service watches a private Amp runner worktree. Amp's file tools carry
the requests and results. The runner must be online, but its thread can
be idle. Chapel also relays sealed tickets over SSH to Temple (M2 Pro)
and yawl (M5). No new port is open. Each machine has its own queue.

## Showcase

Chapel is the normally available Linux workstation for unattended GPU
work. Its RX 6600 XT renders the same portable Vulkan executable that
goes to GoKart. No desktop session, Steam client or connected Deck is
needed to make the images. From the repository root on Linux, with
ImageMagick 7 and FFmpeg (x264 and animated WebP) on PATH:

```sh
nix build .#moppe-steamdeck
mkdir -p build/showcase
tar xzf result/moppe-steamdeck.tar.gz -C build/showcase
MOPPE_BUILD_DIR="$PWD/build/showcase/moppe" tools/showcase build/showcase
```

`steam/` holds the portrait, wide tile, banner and desktop icon.
`gallery/` holds the README and site images. `film/showcase.shots` frames
the original 10 km lakeshore. `film/snowline.shots` looks across the
80 km snowfield. Both use seed 123 and 4096 samples. Edit `take` calls
in `tools/showcase` to change the scene, clock hour, start in seconds,
frame size and duration. The still is 0.2 seconds into each take.
The scan and route show the adventure HUD. The lake advances a full day
in six seconds. The wiki's vertical reels have their own [cut](reels.md).

Chapel's `moppe-deck-update.timer` checks master hourly. Its service
runs `~/.local/bin/moppe-deck-art` after delivery or queuing. The job
uses a copy of `tools/{record,showcase}`, the two shot files and Geomini
SemiBold under `~/.local/state/moppe-deck/studio/`. Refresh those copies
when editing the recipes. It replaces `media/` only after every take
succeeds and installs Steam art only for a matching game revision. Steam
may cache the old art until restart. The originals stay on GoKart in
`~/Games/.moppe-art/original/`.

The public URLs read a dedicated `showcase` branch. After rendering,
`~/.local/bin/moppe-gallery-publish` runs `studio/tools/publish-showcase
media public.git` from the same state directory, even if GoKart is asleep.
The publisher needs the finished media directory (including VERSION and
REVISION) and a separate bare Git repository on `showcase` with an `origin`
remote. Start on an empty unborn branch for the first publish, or clone
the existing branch with `git clone --bare --single-branch -b showcase
git@github.com:mbrock/moppe.git public.git`. The branch holds one
generated snapshot, never source or hand edits. A lease requires the
remote tip to match the last published commit. If it differs, inspect
the remote before resuming. This keeps image history out of clones and
doesn't trigger another game build.

## From an orb

Use Amp's `find_thread` with `author:me "Chapel GPU worker installation"`
to find the private **local-client** thread of that
title. Use its ID as `thread` in `amp.download_thread_file` and
`amp.upload_thread_file`. If it is missing, offline or not yours, use the
local renderer. Never send code to a different runner as a fallback.

1. Create `.amp/in/orb-backup/gpu` in the orb. Download `.amp/in/gpu/worker.pem`
   and `.amp/in/gpu/queue.json` from that thread into it. Run `tools/gpu list`.
   Refresh queue.json for each listing. If the timestamp is stale, check
   the service before submitting work.
2. Run `tools/gpu record ride --seconds 2 --size 640x360` from the repo root.
   Choose a scene from `tools/record`, 1–120 seconds and 640x360, 1280x720
   or 1920x1080. The client uses chapel's prebuilt commit if it is an ancestor
   with the same flake, lock and Linux shell. Otherwise it uses the merge
   base with `origin/master`. It sends a binary diff of
   tracked files against that commit, including local commits and unstaged
   changes. Stage new sources first. Review the printed diffstat before
   uploading. Keep credentials out. If the encoded patch exceeds Amp's 4 MiB
   upload limit, try `--base origin/master` for a smaller diff and a cold build.
3. Upload the printed `.der` file to the exact `in/` destination it prints
   within ten minutes. Keep the ticket ID. After the worker processes the
   file, download the printed JSON reply. If a transfer is interrupted,
   check the ticket with `get` before creating another recording.
4. `tools/gpu get TICKET` and `tools/gpu cancel TICKET` each create a fresh
   request. Upload and download the reply as in step 3. Only the submitting
   orb can request the result or cancel. Cancellation may return `stopping`;
   check for `cancelled` before assuming the GPU is free.
5. A completed `get` lists the log, PNG contact sheet and MP4 in `files`.
   Download those paths into `.amp/in/artifacts/` for review. Failed captures
   return a log. Exported files expire after ten minutes. Use a fresh `get`
   for up to a day. Never publish the transfer paths as review links.

The queue holds at most 16 jobs. One ticket covers staging, building and
rendering, in submission order. Each has a 30-minute deadline once started.
Closing the orb does not cancel it. Restarting the service fails interrupted
jobs and preserves waiting jobs. Jobs outside the service can still use the GPU.

## From an orb to a Mac

Use the same chapel thread and transfer steps. For each Mac, append its
lowercase name to both directories in step 1. For example, download
`.amp/in/gpu/temple/{worker.pem,queue.json}` into
`.amp/in/orb-backup/gpu/temple/`. Refresh all three inventories before
`tools/gpu list`. Check capabilities, build, heartbeat and pauses.

```sh
tools/gpu --host temple record ride --seconds 2 --size 640x360
tools/gpu --host temple get TICKET
tools/gpu --host temple cancel TICKET
```

Each command prepares one file for transfer. Allow a relay cycle (Temple
5 seconds, yawl 60) plus transfer time for a reply. A paused Mac accepts
jobs for advertised capabilities. They wait in place. To switch hosts,
confirm cancellation first, then submit a new ticket. **Macs only run
their installed game.** Use chapel for local edits. Yawl is on a setup
hold without a game build. Leave it paused until its owner is ready.

## On a Mac, without Amp

The menu bar shows jobs from both sources. Pause for 1 Hour or Pause Until
Morning stops the running capture and keeps its place. It starts over on
resume. Morning means the next 04:00 local time, at least an hour away.
Both timers wait for ten minutes without input before resuming. The hold
survives worker restarts. Resume Queue releases it immediately.

Local agents can use the same queue without an Amp account or network:

```sh
gpu=$HOME/.local/bin/gpu-local
"$gpu" status
ticket=$("$gpu" submit ride --seconds 2 --size 640x360)
"$gpu" wait "$ticket" --timeout 300
"$gpu" fetch "$ticket" "ride-$ticket"
```

`submit` prints just the ticket. Other commands print JSON on success.
`wait` exits nonzero on failure or timeout. A wait timeout leaves the job
alone. Retry `wait` or use `cancel ID`. `fetch ID NEW_DIRECTORY` copies the
log and any successful outputs. Local clients share one identity over the
login's private Unix socket. They cannot fetch or cancel orb tickets.
Reserve `take` (overnight), `take --minutes 60` and `release` for people.
Agents should never release a person's hold to start a job.

## Operating the Macs

Chapel runs `tools/gpu-relay HOST SECONDS` under
`moppe-gpu-relay@HOST.service` with SSH and rsync. Each Mac has its own
`~/.local/state/moppe-gpu/` with a dedicated `repo/`, private key, jobs,
pause file and `queue.sock`. Run `tools/gpu-worker` there from the repo
as a login LaunchAgent with the identity settings below, `GPU_HOST`,
`GPU_DEVICE`, a private `MOPPE_CACHE_DIR`, and the capture tools on PATH.
Build `tools/gpu-menu.swift` with Swift 6 and run the executable as a
second login agent. Keep the checkout and installed build at the same
commit. With the current recorder, Mac jobs use a hidden window at the
requested pixel density, run at lower CPU priority and submit at most
24 frames per wall-clock second. The simulation and movie still use the
requested recording rate. `tools/record --window` opts into a visible
inactive window for a local take.

All Mac `tools/record` processes, including queue jobs, share
`~/.local/state/moppe-gpu/record.lock` across checkouts. The OS releases
the slot when the recorder exits. Ordinary play and video editing don't
take a slot. The menu and `gpu-local` control the installed worker only.
Local recordings use the recorder in their own checkout. An older worker
needs the updated tools and a rebuilt game for these changes to apply.
Release signing and notarization stay in the release workflow.

Only enable M5 profiling during an agreed test window. Follow the
[Metal setup](metal-shader-profiling.md) first. Xcode needs Accessibility
and may take focus. Pausing kills the worker's capture process group but
cannot stop a replay already handed to a separate Xcode application.
Yawl requires a built game, `gpucapture` and `gpudebug` on PATH and an
explicit `~/.local/state/moppe-gpu/enable-metal-profile` marker. Once
`metal-profile` appears, use `tools/gpu --host yawl metal-profile walk`
from an orb or `~/.local/bin/gpu-local submit walk --profile` locally.
Routes: `walk`, `boat`, `flight`. Fetch returns timings, the serial shader
table, a PNG and the log. Live M5 profiling remains unverified.

## Trust boundary

The client encrypts a request to the selected worker's certificate. Its
short-lived Amp OIDC proof binds the host and SHA-256 of that exact request.
The worker checks Amp's signature, expiry, project and user, rejects threads
open to other contributors and records the signed thread ID as owner. A
repeated submit with the same ticket cannot start a second recording.

Keep the runner and worktree private. This transport trusts the owner's Amp
account and chapel login. Exported results use random names in that worktree
and are not encrypted at rest. Anyone with direct filesystem access can read
them. Treat even a source patch as executable code. Do not enable this worker
for untrusted submissions.

## Operating chapel

`systemctl --user status moppe-gpu-worker` and `journalctl --user -u
moppe-gpu-worker` show the supervisor and log. The enabled user unit uses
`KillMode=control-group`, `Restart=on-failure` and `UMask=0077`. Wait for an
empty queue before stopping it for maintenance. Keep the runner worktree
dedicated to the worker. Do not archive it or move HEAD without rebuilding.

The unit runs `python3 -B tools/gpu-worker` from the checkout. It needs
`GPU_USER` and `GPU_PROJECT` from the trusted Amp identity, `GPU_DEVICE` from
the Vulkan log and `SSL_CERT_FILE` for Amp's public signing keys. Its Nix
profile provides Python with PyJWT and cryptography, OpenSSL, Bubblewrap,
Git, Nix, Bash, coreutils and tar. `.amp/in/gpu/{in,out}` are private, ignored
directories. `worker.pem` is the public certificate for `key.pem` below.

`~/.local/state/moppe-gpu/` holds the private key, jobs, tools and a seeded
Moppe world cache in `cache/`. Each job runs `nix print-dev-env` at its
exact base revision and roots the shell in the job directory until expiry.
Only the installed revision and commits on master can supply a flake.
The worker rejects patches to the toolchain inputs inside the sandbox.
Publish those changes to master before recording with them.

To refresh the warm build, stop the idle unit, update the checkout and
run `nix develop --profile ~/.local/state/moppe-gpu/devprofile`. Configure
a clean `build/` with Ninja and RelWithDebInfo, build `moppe` and verify
a headless hardware capture before restarting. A new toolchain on master
works without this step. Refreshing saves later tickets a cold build.

The host fetches missing public commits. Bubblewrap unpacks a Git archive
in memory, applies changes and runs the build and capture without networking
or the user's home. Only the result directory is writable on the host.
The world cache uses a disposable overlay. SDL offscreen keeps the device
line in the log. A missing Vulkan line, llvmpipe or absent outputs fail the
ticket. `python3 tools/gpu_queue_test.py` checks queue behavior without a GPU.
