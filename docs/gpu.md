# GPU tickets

An Amp orb can record Moppe on chapel's RX 6600 XT without starting a
second agent, pushing a branch or joining the tailnet. A systemd user
service watches a private Amp runner worktree. Amp's file tools carry
the requests and results. The runner must be online, but its thread can
be idle. Chapel also relays sealed tickets over SSH to Temple (M2 Pro),
yawl (M5), the shared Linux CPU builders swa, igloo, and squire, and the
Steam Deck OLED gokart. No new port is open for Amp. Each machine has its
own queue. Tailscale bots use a restricted SSH ForceCommand on chapel and
`tools/gpuq` to submit general jobs by capability or `--device`, including
yawl profiling when that capability is advertised. Device metadata lives
in `tools/gpu_devices.py`.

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

## General jobs over Tailscale

Each machine still has its own queue. Bots SSH only to chapel; the gate
resolves the relay spool from the checkout that contains
`tools/gpu-ssh-gate` (not the SSH cwd), places chapel jobs on the local
socket, and puts remote work into `.amp/in/gpu/HOST/` as `.req` files.
When no matching device is accepting—yawl asleep, temple paused, a CPU
builder offline, or gokart away from the tailnet—chapel stores the ticket
under `~/.local/state/moppe-gpu/pending/` immediately and forwards it later.
The bot does not keep an SSH connection open. Waiting for one host never
locks the others.

Capability tags in `queue.json` (and `tools/gpuq hosts`):

| Host | Family | Typical capabilities |
|------|--------|----------------------|
| chapel | Vulkan workstation | `record`, `run`, `vulkan` |
| temple | Metal Mac | `record`, `run`, `metal` |
| yawl | Metal Mac | `record`, `run`, `metal`, `ray-tracing`, and `metal-profile` when enabled |
| swa | shared x86_64 CPU | `run`, `cpu`, `linux`, `x86_64-linux` |
| igloo | shared x86_64 CPU | `run`, `cpu`, `linux`, `x86_64-linux` (stricter free-disk floor) |
| squire | shared aarch64 CPU | `run`, `cpu`, `linux`, `aarch64-linux` |
| gokart | Steam Deck OLED | `run`, `vulkan`, `steam-deck`, `record` when `~/Games/moppe` is installed |

Shared CPU builders only receive work when the submitter passes
`--device swa|igloo|squire` or a CPU capability (`cpu`, `linux`,
`x86_64-linux`, `aarch64-linux`). The Steam Deck (`gokart`) only receives
work with `--device gokart` or `--require steam-deck`. Generic `--require
run`, `vulkan`, or `metal` never lands on those hosts. Each CPU worker runs
one job at a time at nice 10 and idle I/O class (`ionice -c3`). Gokart uses
the same one-at-a-time queue, refuses new work while Moppe is playing, and
pauses when the battery is below 20% and unplugged (charging at low percent
is fine).

A `run` ticket declares a command argv, input files, output paths, environment
(`--nix`), and per-job disk/memory limits. Linux hosts (chapel and the CPU
builders) run them in Bubblewrap via `tools/gpu-run`. `/run/opengl-driver`
and `/dev/dri` are bound only when present, so CPU hosts without a GPU still
sandbox cleanly. Set `MOPPE_BWRAP` when `bwrap` is provided from a Nix
profile (needed on squire). Gokart runs `tools/gpu-run-deck`: user-local
Bubblewrap (no SteamOS changes), host `/usr` + RADV, disposable
`MOPPE_CACHE_DIR` so `~/.cache/moppe` saves are never opened. Metal hosts run
`tools/gpu-run-metal`: stage `source.tar`, prepare Nix on the host when
requested, then run under `sandbox-exec` with `tools/gpu-metal.sb` (no
network; writes limited to the job dir). Share `record.lock` with Moppe
captures; pause kills the process group. macOS has no Bubblewrap; seatbelt is
the supported per-job sandbox (deprecated but still what App Sandbox-less
tools can apply). Metal needs broad mach/IOKit lookups, so the profile cannot
be as tight as Bubblewrap—see the trust notes below. Moppe `record` Amp
tickets and the installed-game rule for recordings are unchanged. Yawl
`metal-profile` still drives `tools/metal-scene` + `tools/metal-profile`.
Deck deploy tickets (`tools/gpuq submit --deck-deploy`) install a
`moppe-steamdeck.tar.gz` into `~/Games/moppe` the same way chapel's delivery
does, skip while playing, smoke-test with a disposable cache, and return
`revision.txt` plus `shot.png`.

```sh
export GPUQ_HOST=chapel.whale-justice.ts.net   # SSH gateway only
export GPUQ_USER=mbrock
export GPUQ_SSH_KEY=~/.ssh/gpuq_agent

tools/gpuq hosts

# Chapel Vulkan job (Nix from the submitted tree)
tools/gpuq submit --require vulkan --nix job --source ./mybench \
  --output results.json --command bash -lc './bench > results.json'

# Metal: returns immediately even if both Macs are paused/offline.
# Chapel keeps the ticket as "waiting" and forwards when one accepts.
ticket=$(tools/gpuq submit --require metal --nix host --source ./mtl \
  --output out.bin --command bash -lc 'make && ./probe > out.bin')

# Shared CPU builder (explicit capability; never selected by generic run)
tools/gpuq submit --require x86_64-linux --nix job --source ./bench \
  --output out.txt --command bash -lc './bench > out.txt'

# Or pin a host (also defers on chapel when offline)
tools/gpuq submit --device squire --require aarch64-linux --nix job \
  --source ./port --output out.txt --command bash -lc 'uname -m > out.txt'

# Target yawl when you want profiling (does not clear a pause; defers if offline)
tools/gpuq submit --device yawl --profile --scene walk

# Steam Deck (deferred on chapel while gokart is offline / playing / on battery)
tools/gpuq submit --require steam-deck --nix host --source ./probe \
  --output out.txt --command bash -lc 'uname -a > out.txt'
tools/gpuq submit --deck-deploy --source result/moppe-steamdeck.tar.gz

# No --device needed for deferred tickets; chapel tracks them.
tools/gpuq wait "$ticket" --timeout 86400
tools/gpuq logs "$ticket"
tools/gpuq fetch "$ticket" "./out-$ticket"
tools/gpuq cancel "$ticket"
```

`--require` selects among fresh **accepting** inventories. Generic Metal
jobs are not pinned to a paused Mac while another may wake; only
`--device temple|yawl` may target a paused host (the hold still prevents
start). CPU hosts and gokart are never selected without an explicit device
or opt-in capability. If nothing is accepting, chapel records
`state=waiting` and the worker forwards when a match appears—bots reconnect
later for get/logs/wait/fetch/cancel. Agents must not `release` a person's
hold.

`--nix moppe` (chapel / Linux builders) evaluates the public Moppe flake at
`--base`. `--nix job` evaluates `flake.nix` / `shell.nix` / `default.nix`
from `--source` when Nix is available. `--nix host` (Metal and gokart) uses
the login / SteamOS environment. Declare outputs with `--output` (relative,
no `..`). Optional `--input FILE` lands in `inputs/`.

Defaults: 4096 MiB disk, 4096 MiB address space, 30-minute runtime. Caps:
16 GiB disk, 12 GiB memory. Free-disk floors before `accepting` stays true:
chapel/swa/squire 8 GiB, igloo 20 GiB (tight root volume), Macs and gokart
4 GiB. Queued tickets wait when the floor is missed. Restart fails only the
interrupted running job. Mac pause/resume stay Mac-only and still use the
ten-minute HID idle rule after a hold expires.

## Restricted Tailscale SSH access

Do not hand agents a normal chapel shell. Add one `authorized_keys` line
per client. Bake the client id into `command=` so the key can only talk to
the queue as `ssh:CLIENT`:

```
command="/home/mbrock/moppe-gpu-worker-chapel/tools/gpu-ssh-gate agent-name",restrict,no-agent-forwarding,no-port-forwarding,no-pty,no-user-rc,no-X11-forwarding ssh-ed25519 AAAA... agent-name@gpuq
```

`restrict` plus the explicit `no-*` flags block forwarding and PTYs. The
gate reads `SSH_ORIGINAL_COMMAND` and only allows `hosts`, `list`,
`status`, `submit`, `get`, `logs`, `wait`, `cancel`, and `fetch`. It
locates `.amp/in/gpu` from the gate script's checkout even when SSH starts
in `$HOME`. Chapel work uses `queue.sock`. Remote work (temple, yawl, swa,
igloo, squire, gokart) uses `.amp/in/gpu/HOST/in/*.req` through
`tools/gpu-relay` (same path as Amp `.der` files). Deferred tickets live in
`~/.local/state/moppe-gpu/pending/`. Ownership is the forced client id.
Keep the key out of agent forwarding.

On the client, install that private key as `GPUQ_SSH_KEY`. `tools/gpuq`
always uses `BatchMode` SSH to `GPUQ_HOST` (chapel).

## Trust boundary

The Amp client encrypts a request to the selected worker's certificate. Its
short-lived Amp OIDC proof binds the host and SHA-256 of that exact request.
The worker checks Amp's signature, expiry, project and user, rejects threads
open to other contributors and records the signed thread ID as owner. A
repeated submit with the same ticket cannot start a second recording.

Tailscale clients authenticate with the restricted SSH key above. The gate
sets the ticket owner to `ssh:CLIENT`. Both transports trust the chapel
login that runs the worker. Exported results are not encrypted at rest.
Treat source patches and `run` commands as executable code. Do not enable
this worker for untrusted submissions. On Macs, `sandbox-exec` denies
network and limits writes, but Metal still requires wide mach/IOKit access;
it is not equivalent to chapel's Bubblewrap. Operators may set
`MOPPE_GPU_ALLOW_UNSANDBOXED=1` only while bringing up a host without
`sandbox-exec`.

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
Chapel now also listens on the private Unix socket
`~/.local/state/moppe-gpu/queue.sock` for `tools/gpu-ssh-gate`.

`~/.local/state/moppe-gpu/` holds the private key, jobs, tools and a seeded
Moppe world cache in `cache/`. Each job runs `nix print-dev-env` at its
exact base revision and roots the shell in the job directory until expiry.
Only the installed revision and commits on master can supply a Moppe flake.
The worker rejects patches to the toolchain inputs inside the sandbox.
Publish those changes to master before recording with them. General
`--nix job` tickets evaluate the submitted source's Nix file on the host
before sandbox entry; still treat that as trusted code.

To refresh the warm build, stop the idle unit, update the checkout and
run `nix develop --profile ~/.local/state/moppe-gpu/devprofile`. Configure
a clean `build/` with Ninja and RelWithDebInfo, build `moppe` and verify
a headless hardware capture before restarting. A new toolchain on master
works without this step. Refreshing saves later tickets a cold build.

### Deploying this branch (do not auto-deploy)

1. On chapel, wait for an idle queue. Keep yawl's existing pause/setup hold.
2. Update the chapel worker checkout and restart
   `moppe-gpu-worker` when idle. Confirm `capabilities` includes `run` and
   `vulkan`, `queue.sock` exists, and `gpu-relay@temple` / `gpu-relay@yawl`
   still run (they now forward `.req` as well as `.der`).
3. Update temple and yawl worker checkouts the same way when each machine is
   idle or paused; restart their workers so they advertise `run`/`metal` and
   ingest `.req` files. Leave yawl paused until its owner enables it;
   `metal-profile` still needs the marker and tools.
4. Install each bot's restricted chapel `authorized_keys` line. From a
   client: `tools/gpuq hosts`, then a tiny chapel submit and a
   `--require metal` submit that should land on temple or yawl (or defer).
5. Free chapel disk if `disk_free_gb` is near the 8 GiB floor.

### Deploying swa, igloo, and squire (do not auto-deploy)

These hosts already have Tailscale SSH from chapel, Nix, and lingering user
services. None currently run a moppe-gpu worker. Bring them up one at a
time without touching production services beyond the new user unit.

On each host (`swa`, `igloo`, `squire`):

1. Create `~/.local/state/moppe-gpu/repo` as a moppe checkout on this branch
   (or a worktree). Create `.amp/in/gpu/{in,out}` under that repo
   (`umask 077`). Jobs and `queue.sock` live in `~/.local/state/moppe-gpu/`.
2. Install a Nix profile for the worker with at least Python 3, Bubblewrap,
   Git, Nix, Bash, coreutils, tar, and `ionice`/`nice` from util-linux. On
   squire, Bubblewrap may be missing from PATH—put it on PATH or set
   `MOPPE_BWRAP` to the Nix store `bwrap` in the user unit.
3. Enable a systemd user unit `moppe-gpu-worker` that runs
   `python3 -B tools/gpu-worker` from the repo with `GPU_HOST` set to the
   lowercase hostname (`swa` / `igloo` / `squire`), `GPU_DEVICE` set to a
   short label (for example `ryzen-7950x3d`, `i5-13500`, `neoverse-n1`),
   `MOPPE_GPU_STATE=$HOME/.local/state/moppe-gpu`, and the Nix profile on
   PATH. Use `KillMode=control-group`, `Restart=on-failure`, `UMask=0077`,
   and linger so the unit runs without a login. Do not set Amp
   `GPU_USER`/`GPU_PROJECT` on these hosts; they only ingest `.req` files.
4. Confirm `queue.json` advertises `run` plus the CPU tags for that host,
   `accepting` matches free disk (igloo needs ~20 GiB free), and one job at
   a time runs under nice/ionice.

On chapel, after each remote worker is healthy:

1. Enable `moppe-gpu-relay@HOST.service` (same unit as the Macs) with
   `tools/gpu-relay HOST 30` (or similar) so `.amp/in/gpu/HOST/` mirrors
   inventory and replies. Chapel already SSHes to these hosts.
2. From a bot: `tools/gpuq hosts` should list the new device. Submit with
   `--device HOST` or `--require x86_64-linux` / `aarch64-linux`, then
   wait/fetch. A generic `--require run` must not select them.

Role reminders: swa for large x86_64 builds and CPU tests; igloo for Ubuntu
compatibility, Moppe web builds, and software-render smoke tests with the
stricter disk floor; squire for native ARM64 builds and portability tests
(one remote Nix derivation at a time remains a host policy outside this
queue).

### Deploying gokart (Steam Deck; do not auto-deploy)

`gokart.whale-justice.ts.net` is a Steam Deck OLED on SteamOS. Chapel already
SSHes as `deck` to deliver portable builds and skips delivery while Moppe is
running (host-local `moppe-deck-update` scripts; see also
[steam-deck.md](steam-deck.md)). The Deck is often offline; tickets stay in
chapel `pending/` until it returns.

On gokart (user `deck`, no SteamOS / read-only root changes):

1. Create `~/.local/state/moppe-gpu/repo` as a moppe checkout on this branch.
   Create `.amp/in/gpu/{in,out}` under that repo (`umask 077`).
2. Install a **user-local** Bubblewrap binary at
   `~/.local/state/moppe-gpu/bin/bwrap` (or set `MOPPE_BWRAP`). Do not modify
   the read-only system image. Python 3, tar, and coreutils from SteamOS are
   enough; Nix is not required on the Deck.
3. Enable a lingering systemd user unit `moppe-gpu-worker` that runs
   `python3 -B tools/gpu-worker` from the repo with `GPU_HOST=gokart`,
   `GPU_DEVICE=steam-deck-oled` (or similar),
   `MOPPE_GPU_STATE=$HOME/.local/state/moppe-gpu`, and `MOPPE_BUILD_DIR`
   defaulting to `$HOME/Games/moppe`. KillMode/Restart/UMask as on chapel.
   No Amp `GPU_USER`/`GPU_PROJECT`.
4. Confirm `queue.json` advertises `run`, `vulkan`, `steam-deck` (and
   `record` once `~/Games/moppe` exists), `hold_reason` appears while
   playing or on low unplugged battery, and jobs use a disposable cache
   (never delete `~/.cache/moppe`).

On chapel:

1. Enable `moppe-gpu-relay@gokart.service` with a longer interval (for
   example 60s) so offline periods do not spam SSH.
2. From a bot: `tools/gpuq submit --require steam-deck …` or
   `--deck-deploy --source moppe-steamdeck.tar.gz`. Generic `--require
   vulkan` must stay on chapel. While gokart is offline, the ticket should
   show `waiting` on chapel and forward later.

### Later: Xbox

Not in this PR. Keep the per-device queue + capability tags. Xbox should keep
its existing lease/hold queue (`docs/nhal.md`, `tools/xbox-control`) as the
availability signal (`accepting` / pause equivalent) and adapt that queue to
the same ticket/capability shape—`--require xbox` / `--device xbox` with
chapel-side deferral—rather than replacing it.

The host fetches missing public commits. Bubblewrap unpacks a Git archive
in memory, applies changes and runs the build and capture without networking
or the user's home. Only the result directory is writable on the host.
The world cache uses a disposable overlay. SDL offscreen keeps the device
line in the log for recordings. A missing Vulkan line, llvmpipe or absent
outputs fail a recording ticket. General jobs skip the renderer-line check
and require only their declared outputs. `python3 tools/gpu_queue_test.py`
checks queue behavior without a GPU.
