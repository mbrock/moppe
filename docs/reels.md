# Editing a gameplay reel

[The adventure reel](../film/adventure.toml) has three cuts. **A day out**
runs from a porcini to a night in the hammock. **Postcard** fits the ride,
pond and supper into 24 seconds. **After dark** holds the same camera for
23.4 seconds while the rider reads a sign, takes over the steering, clicks
back onto the road, pulls over and dismounts. All three end under the stars.

## Render and review

Run from the root with a built game, Python 3.11 or newer, FFmpeg with
libx264 and drawtext, and ffprobe. The optional score uses uv. From a
configured build, the whole programme is

```sh
cmake --build build --target moppe
uv run film/adventure-score.py
for cut in day postcard dusk; do
  tools/reel film/adventure.toml --cut "$cut" --sheet \
    --audio "build/adventure/$cut.wav" || break
done
tools/reel film/adventure.toml --review
```

Open `build/adventure/review.html` in a browser. It works offline beside
the MP4s. Pick a cut, play both views with one soundtrack, or choose one
framing. The numbers jump to shots. Space toggles playback and the arrow
keys step one frame. The readout shows the source take and time, including
any speed change. Regenerate the page after changing the edit.

The MP4s and JPEG contact sheets live under `build/adventure/`. Each layout
is recorded separately. The wide window is 960 × 540 points and renders to
1920 × 1080 pixels. The phone window is 432 × 768 points and renders to
864 × 1536. Both use a 30 fps clock, H.264 with 4:2:0 colour, BT.709,
a 16 Mbit/s video cap, stereo AAC at 48 kHz and a front-loaded MP4 index.
Check the files on the intended device before posting. The phone framing
uses a desktop window and scripted pointer events, without touch overlays.

## Iterate on one moment

```sh
tools/reel film/adventure.toml --cut day --plan
tools/reel film/adventure.toml --layout tall --takes hang --fresh --sheet
tools/reel film/adventure.toml --cut day --layout tall --draft --edit-only \
  --audio build/adventure/day.wav
```

- `--plan` lists output times, source times, frame counts and speeds.
- `--takes` captures only the named sources. With `--sheet` each gets a
  contact sheet. On a finished edit the sheet samples the middle of
  every shot. `--draft` speeds up the final encode.
- A take's inputs, log and video are neighbours under `wide/` or
  `tall/`. Changes to the command, switches, input gestures or an opening
  camera file invalidate that take. Trims and music edits reuse it.
  The cache does not track the game executable, assets or changes inside
  `tools/record`. Use `--fresh` after rebuilding the part you want to see.
  Use `--edit-only` to fail on missing footage instead of launching a game.
- `--work DIR` keeps a separate version, for example to compare two builds.
  A completed film replaces the old file only after checking its dimensions,
  frame rate and frame count. A new encode without `--audio` has silent audio.
- The [score](../film/adventure-score.py) synthesizes all the music and
  effects. There are no samples or recordings of game audio. The gestures
  and splash follow source timestamps. The engine curves and musical
  phrases are composed against the edit at 100 bpm, so check those after
  moving cuts. To replace just the sound on both finished films, run

```sh
uv run film/adventure-score.py --cut day
tools/reel film/adventure.toml --cut day --rescore \
  --audio build/adventure/day.wav
```

## Write another shot list

Copy the TOML to a new name. The filename chooses the default work folder.
A minimal example for filming the same action twice is

```toml
game = ["--seed", "129", "--world-size", "80", "--terrain-resolution", "4096"]
env = { WEATHER = "clear" }
brand = true

[take.ride]
scene = "point"
clock = 10.45
seconds = 14

[cut.saddle]
title = "In the saddle"
shots = [["ride", 8.3, 4.8]]
```

A shot gives the take name, in-point in seconds, duration **on screen** in
seconds, and an optional positive integer speed. For example
`["dawn", 22.75, 2.4, 2]` takes every second frame for 72 output frames.
The editor rounds to the nearest frame and rejects overruns before capture.
Keep the final shot long enough for the fading wordmark, or omit `brand`.

A take defaults to the [recording scene](../tools/record) of the same
name. Its optional `start` skips simulation time before frame zero. The
global and per-take `env` keys omit the `MOPPE_` prefix. Keep gameplay
HUD on for decisions. For inserts use `HUD = "none"` with a
[letter camera](adventure.md#how-to-film-the-four-stories), or supply
a set of [opening camera moves](../film/adventure.shots).

For direct input, `control` is a list of remote commands. Use
`wide_control` and `tall_control` when menus move between layouts.
`controls_from` reuses another take's input list, which lets the day and
night rides follow the same path. For a point on the ground, start with
the displacement from the centre in units of window height. Inspect the
result, especially near the sides of a tall screen. Aim at the actual
buttons for a dial or a notebook.

The adventure shots were staged on the 80 km, 4096-sample play world,
seed 129, using local Metal terrain. Hardware, bakes and simulation changes
can move a tree, alter a route or shift a bite. Check the first new takes
on other machines. The recorder and review controls are independent of
the earlier [vertical film](../film/README.md) and site trailer.

Run `python3 tools/reel_test.py` to check the editor without opening a game.
