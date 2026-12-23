# Adventure trailers

See [Editing a gameplay reel](../docs/reels.md) for the landscape and
portrait edits, original score and synchronised review player.

## Website trailer

The [camera rolls](website) capture the game with stereo sound. The
[edit](website.py) cuts on beats of the day score, mixes in the game and
checks every frame of `moppe-wide.mp4`. To recut, change `CUT` and rerun
only the last command. Each row gives a roll, seconds into that roll,
beats to keep and game gain in dB. Keep the total at 104 beats.

Use a Linux Vulkan build with the flake's shader compiler, FFmpeg with
drawtext and uv. The opening cameras use GPU-generated land on Chapel's
RX 6600 XT. Check the contact sheets after terrain changes. The jeep
take starts a second local player, so leave the multiplayer port free.

```sh
mkdir -p build/website
for roll in road inland lake strand; do
  tools/record "build/website/$roll.mp4" "website-$roll" --size 1920x1080
done
uv run film/website.py build/website
```

From an orb, submit one [GPU ticket](../docs/gpu.md) per roll instead.
Use `--size 1920x1080` and `--seconds` 29, 49, 29 and 64 respectively.
The recipe fixes each roll's duration. Save the returned MP4s under the
names above and run the edit locally. See [publishing](../docs/site.md).

## Hola Sauna

**The Common** follows the headlights to Hola II. The new exterior and
Adventure shots use the CPU survey of seed 123 on the 10 km map, rendered
on Chapel at Cinematic quality. The drive and the interior with the stove
come from the earlier `road` and `day` rolls below. Put those two files and
`cove.mp4` together in `build/hola`.

```sh
tools/gpu record hola-cove --seconds 77 --size 1920x1080 --base origin/master
uv run film/cove.py build/hola
```

### The Road to Hola

A minute at [Hola Sauna](https://holasauna.com) on Chapel's GPU land,
seed 123. The Caddy drives the 80 km map at dusk. Cut to the same pickup
parked at reception on the 10 km lake map. All five [rolls](hola) use
Cinematic at native resolution. Only the sky clock speeds up. In the
shower shot the Adventure cursor chooses the temperature, then the
bather walks over and starts the water in real time. Save the ticket
results in `build/hola` as `road.mp4`, `arrival.mp4`, `day.mp4`,
`light.mp4` and `sky.mp4` before running
the [edit](hola.py).

```sh
tools/gpu record hola-road --seconds 36 --size 1920x1080 --base origin/master
tools/gpu record hola-arrival --seconds 12 --size 1920x1080 --base origin/master
tools/gpu record hola-day --seconds 54 --size 1920x1080 --base origin/master
tools/gpu record hola-light --seconds 20 --size 1920x1080 --base origin/master
tools/gpu record hola-sky --seconds 37 --size 1920x1080 --base origin/master
uv run film/hola.py build/hola
```

The `hola-scout` roll circles the spa at three distances and shows it
at five hours. Use it to frame new shots after terrain changes.

## Sommarkväll

The ride to the sauna is one continuous 144-second performance. It
starts on foot in world 316, a 10 km GPU bake on Yawl. The pointer
chooses the bike, rides, parks, lights the stove, pours water, visits
the loft and rests on the porch. The two cameras share the same clock.
The [shot list](sommarkvall) cuts to close-ups without moving the
player's cursor or changing its projection.

On the M5, build the game and run with ffmpeg on PATH. The recorder
checks the 35 clicks, ladle count, timing and Metal lighting passes.

```sh
cmake --build build --target moppe
uv run film/sommarkvall --preview
uv run film/sommarkvall
```

Look in `build/sommarkvall/` for the portrait and landscape films.
The preview uses a separate directory. Add `--layout tall` or
`--layout wide` for one camera. Use `--reuse` to regrade and rescore
the existing takes. The [score](sommarkvall-score.py) mixes the game's
stereo track with plucked strings, keys and a reed melody. To keep the
listener behind the player through every camera change, mix a plain
`sauna-play` take of the same ride with `--take` on the score script
and pass the resulting wave file to the film with `--mix`.

# One day at the trailhead

A vertical (1080x1920, ~40 s, silent) film of moppe made with
[fframes](https://github.com/dmtrKovalenko/fframes): shots the game
records of itself, from morning over the birches through a ride, a glide,
the helicopter, the river, the tractor and the Caddy to dusk on the coast
and the birches under the stars. A hairline arc of the sky carries the sun
(and after dusk the moon) across every cut by the hour each shot was
recorded at.

1. Record the footage, in the game's shell (it needs a built game,
   gamescope, and ffmpeg):

   ```sh
   nix develop -c film/record
   ```

   This writes `footage/NAME.mp4` (clips, `CLIPS` in `record`) and cuts
   the shots out of them into `footage/shots/` (`SHOTS`). Only missing
   clips are recorded; name clips or pass `--fresh` to record again.

2. Build and check the film, in its own shell (`nix develop .#film` from
   the repository root, see `shell.nix`), from `film/`:

   ```sh
   cargo run --release -- timeline
   cargo run --release -- inspect
   cargo run --release -- strip all -n 16 --columns 8
   cargo run --release -- preview 30s
   cargo run --release -- render -o moppe-day.mp4
   ```

The film is `src/lib.rs`: the shots (`SHOTS`, with the hour each begins
at, which must agree with `record`), the day's arc, the title, and the
end card. The face is the game's Geomini (`media/`, SIL OFL).
