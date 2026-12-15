# Chapel GPU tickets

An Amp orb can record Moppe on chapel's RX 6600 XT without starting a
second agent, pushing a branch or joining the tailnet. A systemd user
service watches a private Amp runner worktree. Amp's file tools carry
the requests and results. The runner must be online, but its thread can
be idle. No port is open. This is a queue for `tools/record`, not a shell.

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
   or 1920x1080. The client uses chapel's prebuilt commit if it is an ancestor,
   otherwise the merge base with `origin/master`. It sends a binary diff of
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

## Trust boundary

The client encrypts a request to chapel's certificate. Its short-lived Amp
OIDC proof names the SHA-256 of that exact request as part of the audience.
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
Git, Bash, coreutils and tar. `.amp/in/gpu/{in,out}` are private, ignored
directories. `worker.pem` is the public certificate for `key.pem` below.

`~/.local/state/moppe-gpu/` holds the private key, jobs, tools, a seeded
Moppe world cache in `cache/` and `devenv.sh` from `nix print-dev-env` with
a persistent profile. To refresh the warm build, stop the unit, update the
checkout and dev profile together, regenerate `devenv.sh`, rebuild `moppe`
in `build/` and verify a headless hardware capture before restarting.
Changing the flake in a ticket does **not** update this toolchain.

The host fetches missing public commits. Bubblewrap unpacks a Git archive
in memory, applies changes and runs the build and capture without networking
or the user's home. Only the result directory is writable on the host.
The world cache uses a disposable overlay. SDL offscreen keeps the device
line in the log. A missing Vulkan line, llvmpipe or absent outputs fail the
ticket. `python3 tools/gpu_queue_test.py` checks queue behavior without a GPU.
