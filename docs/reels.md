# Editing a gameplay reel

[Sista ljuset](../film/lastlight.toml) follows a hiker from the edge of
the woods to a snowy pass. Watch the grip at nine seconds. The close
angle and the pullback cut on the same frame of the gesture. The
portrait camera opens just far enough to keep the float in the fishing
shot and the front wheel in the tracking shot.

The first command makes a film with just the sound from the game.
The next two add the instrumental and extra sounds without re-encoding
the picture. The score uses the recorded footsteps, sauna and engine
from the wide takes. For a portrait-only shoot pass `--game-layout tall`
to the composer and `--layout tall` to the editor.

```sh
tools/reel film/lastlight.toml --sheet
uv run film/road-score.py --book film/lastlight.toml
tools/reel film/lastlight.toml --rescore --audio build/lastlight/lastlight.wav
tools/reel film/lastlight.toml --check --audio build/lastlight/lastlight.wav
tools/reel-feedback film/lastlight.toml
```

[Nordan](../film/nordan.toml) follows the bike from the pines to the
snow line over nine bars at 90 BPM. Use the tracking shot at 11–16 s
to check the cloak in profile. The two cameras render separate takes.

```sh
uv run film/road-score.py --book film/nordan.toml
tools/reel film/nordan.toml --audio build/nordan/nordan.wav --sheet
tools/reel film/nordan.toml --check
tools/reel-feedback film/nordan.toml
```

[Nysnö](../film/nysno.toml) spends 32 seconds in new snow, from first
light on the fells to the northern lights. Its five still views are in
two shot files, one for each size of map. Record the takes on a machine
with ray queries. `wide_window` gives them a full 1920x1080 window, which
a 1x display such as `chapel`'s needs. The score mixes in the game's own
sound from the takes.

```sh
tools/reel film/nysno.toml --layout wide --lighting mesh
uv run film/road-score.py --book film/nysno.toml
tools/reel film/nysno.toml --layout wide --lighting mesh --rescore \
  --audio build/nysno/nysno.wav
```

[The second trip](../film/homeward.toml) opens with 32 seconds of
continuous play. Follow the Caddy across the bridge, step out and walk
into the woods. The long cut runs 2 minutes 48 seconds. It gives the
player time to light the fire, choose two trees, fish at sunrise and
steer off the road. The 64-second cut keeps the same night and morning
in a shorter ride. **En natt på vägen** (`utflykt`) is a 96-second edit
with space for [opening credits](#opening-credits-and-phone-copies).
Each has separate landscape and portrait cameras.

[The road trip](../film/road.toml) has two cuts. **One night out** is a
64-second ride. **The long way home** spends 136 seconds with the driver.
The first 27 seconds are one take, from the Caddy's headlights through
the camera handoff, the crossing, a roadside stop and a walk into the
flowers. The rest intercuts staged play with the game's letter cameras.
The camping, fishing and mountain locations are separate places in the
same world. There is no voiceover.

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

For the second trip, run

```sh
uv run film/road-score.py --book film/homeward.toml
for cut in ride journey utflykt; do
  tools/reel film/homeward.toml --cut "$cut" --sheet \
    --audio "build/homeward/$cut.wav" || break
  tools/reel film/homeward.toml --cut "$cut" --check || break
done
tools/reel film/homeward.toml --review
tools/reel-feedback film/homeward.toml
```

The last command opens the [commentary player](#talk-over-a-cut).
For a separate working copy, pass the same `--work DIR` to the score,
editor and player, and take the WAVs from that directory.

For the first road trip, run

```sh
uv run film/road-score.py
for cut in ride journey; do
  tools/reel film/road.toml --cut "$cut" --sheet \
    --audio "build/road/$cut.wav" || break
done
tools/reel film/road.toml --review
```

The [road score](../film/road-score.py) writes a stereo 48 kHz WAV per cut.
At 90 bpm a beat is 20 frames. Each ride has 24 bars. The first journey
has 51 bars and the second has 63. The outing has 36 bars. The score
reads the edits and input scripts. Changing a trim can move a gear
change, click or splash.
Re-render the WAV and use `--rescore` to replace the sound alone.
To hear just the instruments or the effects, add
`--cut journey --layer music` or `--layer effects` to the score command.
The effects, engines and instruments are synthesized.

Open `build/adventure/review.html` in a browser. It works offline beside
the MP4s, as does `build/road/review.html`. Pick a cut, play both views
with one soundtrack, or choose one
framing. The numbers jump to shots. Space toggles playback and the arrow
keys step one frame. The readout shows the source take and time, including
any speed change. Regenerate the page after changing the edit.

Each work folder holds its MP4s and JPEG contact sheets. The game records
each layout separately. The wide window is 960 × 540 points and renders to
1920 × 1080 pixels. The phone window is 432 × 768 points and renders to
864 × 1536. Both use a 30 fps clock, H.264 with 4:2:0 colour, BT.709,
a 16 Mbit/s video cap, stereo AAC at 48 kHz and a front-loaded MP4 index.
Check the files on the intended device before posting. The phone framing
uses a desktop window and scripted pointer events, without touch overlays.

## Opening credits and phone copies

Write the credits in a local file such as `build/homeward/credits.toml`.
Keep personal names out of the checked-in shot list. Each block gives
the start and end on the **edited film**, in seconds. Position is a
fraction of the frame height, measured from the top. This leaves room
for the car to move from the horizon towards the bottom of the frame.

```toml
[[credit]]
start = 0.53
end = 4.49
position = 0.758
role = "Exekutiv producent"
name = "Anna Lind"

[[credit]]
start = 8.78
end = 13.31
position = 0.204
role = "Buggjägare och kaoschef"
name = "Kim Berg"
```

Generate a transparent layer at the intended size with
[reel-titles](../tools/reel-titles). It uses uv, Pillow and the road-sign
fonts. This example replaces the portrait edit with the credited version
and leaves the captured takes alone.

```sh
tools/reel-titles build/homeward/credits.toml build/homeward/credits.mov \
  --layout tall
tools/reel film/homeward.toml --cut utflykt --layout tall --edit-only \
  --titles build/homeward/credits.mov --audio build/homeward/utflykt.wav
tools/reel film/homeward.toml --cut utflykt --layout tall --check
tools/reel film/homeward.toml --cut utflykt --layout tall --share-mb 24
```

The last command makes `build/homeward/utflykt-tall-24MB.mp4` from
the finished film. If the film is larger than the requested decimal
megabytes, two H.264 passes allocate bits across the edit at 720 × 1280
(or 1280 × 720 for landscape) and copy the AAC track. The full-size
movie stays beside it. A smaller source passes through unchanged.
Nothing is uploaded.

To keep a public cut separate, write a second credits file with only the
names to show. On macOS or Linux, start in a fresh work folder and link
just the uncredited takes. The same sound mix can serve both.

```sh
mkdir -p build/public
ln -s ../homeward/tall build/public/tall
tools/reel-titles build/public/credits.toml build/public/start.mov --layout tall
tools/reel film/homeward.toml --cut utflykt --work build/public --layout tall \
  --edit-only --titles build/public/start.mov --audio build/homeward/utflykt.wav
tools/reel film/homeward.toml --cut utflykt --work build/public --layout tall \
  --check
```

Check the opening and end credits in `build/public/utflykt-tall.mp4`
and share just that file. Keep the credits files, takes and feedback
recordings local.

## Iterate on one moment

```sh
tools/reel film/adventure.toml --cut day --plan
tools/reel film/adventure.toml --layout tall --takes hang --fresh --sheet
tools/reel film/adventure.toml --cut day --layout tall --draft --edit-only \
  --audio build/adventure/day.wav
```

- `--plan` lists output times, source times, frame counts and speeds.
- `--check` decodes the finished edit, checks the video and sound formats,
  and compares a shared soundtrack across layouts. Two separately recorded
  game mixes can differ with the camera. It also
  reports a sudden picture change within eight frames of a trim, with
  times in both the edit and the original take. This catches a glimpse
  of the previous camera before an in-game cut. Inspect the reported
  frames in the player. A menu opening can look like a cut too.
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

## Compare the same shot with and without mesh rays

On a ray-query device, use the same build and world for both takes.
Keep the camera, clock, render scale and reconstruction settings fixed.

```sh
for light in terrain mesh; do
  tools/reel film/homeward.toml --layout tall --lighting "$light" \
    --work "build/compare-$light" --takes supper --fresh || break
done
```

Look at the fire ring just below the pan at 12.3 seconds. Terrain lighting
already gathers light from the screen and surrounding ground. Mesh queries
add nearby opaque objects and tree trunks to those tests. The beams in the
mist and the shafts of sunlight are separate effects.

`--lighting` overrides the lighting of every selected take and checks the
renderer log before accepting a new or cached recording. A request for
`mesh` fails if the device selects terrain. A short shot or an empty sky
can have no timed queries. The editor warns in that case. To check for
work actually submitted, look for `ray queries=` in the take's GPU timings.
Keep the logs with the movies and repeat the flag during `--edit-only`.
Omitting the flag keeps the shot list's original settings and fallbacks.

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

To keep the game's live stereo mix, put `sound = "game"` above the first
table. This requests `tools/record --audio` on each take. For motion
studies, `sound = "body"` isolates breathing and pulse and `sound = "full"`
uses the `--sound full` mix. The editor cuts at 1,600 stereo samples per
video frame, changes tempo with the shot speed and softens each cut with
a 30 ms fade. An external `--audio FILE` replaces this track. Leaving out
both settings keeps the silent workflow.

To adjust a take after recording, add a `[gain_db]` table with the take
names as keys. For instance, `forest = 6` doubles the amplitude for
each visit to the forest. A positive gain includes a peak limiter with
compensated latency. Gain settings only affect the edit. Use
`--edit-only` to try a different balance without launching the game.

A shot gives the take name, in-point in seconds, duration **on screen** in
seconds, and an optional positive integer speed. For example
`["dawn", 22.75, 2.4, 2]` takes every second frame for 72 output frames.
The editor rounds to the nearest frame and rejects overruns before capture.
Keep the final shot long enough for the fading wordmark, or omit `brand`.
With `brand = true`, set `end_title = true` on a cut to fade its short
`title` in under the wordmark. Keep it to one line in both layouts.

A take defaults to the [recording scene](../tools/record) of the same
name. Its optional `start` skips simulation time before frame zero. The
take's `game` arguments follow the shared ones. For a trip through several
worlds, set `game = ["--seed", "123"]` on each take and put the world size
and other shared settings at the top of the file. The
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

For a continuous move, set `control_window = "640x360"` on the take.
The editor converts marks from that window to each camera's view.
`["point 320 180", "glide 350 150 .7", "click 350 150"]` eases the
cursor over 21 frames before the click. Use `press` and `release` to
drag along the same curve. A glide needs an earlier pointer mark.
For a sweep, put several marks in one glide. Each triple gives the next
point and the seconds to reach it. The cursor moves through the middle
marks and comes to rest at the end. Split a glide in two to let it
stop partway, for instance to read a label.

```toml
control_window = "640x360"
control = [
  "press 380 155", "glide 362 121 .4 324 110 .3 284 140 .5",
  "release 284 140", "wait 1",
]
```

In point mode, `"orbit 345 -73 7.1 7.6"` holds the right button at
the current mark, moves the mouse by 345 points horizontally and
−73 vertically and rolls the wheel in 7.1 ticks over 7.6 seconds.
The motion eases in and out. The camera reads relative motion, so
the turn is the same in portrait. Use zero ticks to just turn, or
zero movement on both axes to just zoom.

## Directing a road trip

- For a `cruise` take, choose a land vehicle with `CRUISE_MACHINE` and
  a road and vertex with `DEMO_SEGMENT`. `CRUISE_INTRO` is the duration
  of the low tracking shot and orbit in seconds. Leave four seconds at
  the head of the source for the initial road click and acceleration.
  At the end of the move the existing game camera, route and controls
  continue from the same frame. `CRUISE_PEDALS = "1"` logs time in
  seconds, drive input, brake light and speed in m/s at simulation ticks.
- `REEL_NEAR = "69015,17398"` stages the forest and local walk search
  near those map coordinates in metres. It leaves home and respawn alone.
  `REEL_CUES = "3"` runs the first three automatic pointer actions in
  `point` and hands off to your own input track after picking the cap.
- An `opening` normally keeps its initial hour. Set
  `OPENING_TIME_LAPSE = "1"` to advance the sky at the speed set by
  `DAY`, in real minutes per game day. [First light](../film/first-light.shots)
  tilts down from the stars as the sun comes up over the water. Start at
  23.05 on a 0.37-minute day to put dawn about 6.4 seconds into the take.

## Checking for camera shake

Save an old take before using `--fresh`, then compare a continuous
move in the same framing at the same frame rate.

```sh
cp build/road/wide/supper.mp4 /tmp/supper-before.mp4
tools/reel film/road.toml --layout wide --takes supper --fresh
tools/reel-motion /tmp/supper-before.mp4 build/road/wide/supper.mp4 \
  --span 9.26 11.6 --span 13.85 16.3
```

The tool tracks features near the centre, fits their motion and measures
how far each frame departs from a smooth move, in pixels. Watch the peak
time before drawing conclusions. A moving hand or passing tree can win
the fit. Use the pan rim or another steady edge as a reference and keep
cuts outside the measured span.

For a jump that looks like a lighting change, use `tools/measure-jitter`.
It follows a grid of features forwards and backwards over three frames.
Compare two identically sized takes at the same frame rate. The default
grid covers the whole image. `--area` takes left, top, right and bottom
as fractions, and `--blue` selects blue features such as the hiker's shirt.

```sh
tools/measure-jitter before/needle.mp4 after/needle.mp4 \
  --span .4 9 --blue --csv build/needle.csv
tools/measure-jitter before/orbit.mp4 after/orbit.mp4 \
  --span 2.67 3.55 --area .03 .02 .21 .84
```

Read the acceleration in pixels per frame squared. If a button and
the distant trees both jerk, inspect the camera. The two brightness
readings follow the same tracks. Each measures how far the middle
frame's brightness departs from its neighbours, in levels out of 255.
The 7 px disk suppresses fine grain. A peak in the disk reading at a
steady button can expose a shadow changing shape. The p99 in each row
describes the most affected one percent of tracks. The summary compares
these numbers across frames. Check the peak frames for deliberate
movement or occlusion before attributing a change to the renderer.

Use the [model close-ups](model-materials.md) for a repeatable dolly.
Check the first half-second separately for a spawn on the wrong surface.
Repeat with `MOPPE_DAY=0` to separate moving sunlight from a moving
camera, then with `MOPPE_DAY=48` to let the sun turn during the move.

On a locked camera, look for a pulse tied to the renderer's eight
subpixel offsets. A normal-speed 30 fps take samples every second
simulation frame. A pixel with a repeating four-frame cycle may
therefore be reacting to which side of an edge a depth test saw.

```sh
tools/measure-jitter still.mp4 --span 1 4 --period 4 --area .09 .23 .33 .48
```

The period test groups the same screen pixels by their place in each
cycle. Swing is the range of those average brightnesses, in levels out
of 255. The summary includes the strongest pixel's coordinates and how
much of its variance the cycle explains. Restrict it to a still patch.
It ignores any trailing incomplete cycle and runs alongside motion
tracking. At 60 fps try `--period 8`.

The adventure shots were staged on the 80 km, 4096-sample play world,
seed 129, using local Metal terrain. Hardware, bakes and simulation changes
can move a tree, alter a route or shift a bite. Check the first new takes
on other machines. The recorder and review controls are independent of
the earlier [vertical film](../film/README.md) and site trailer.

## Talk over a cut

For an animation pass, the same player can review individual takes and
frame-matched comparisons. Record into separate folders before and after
the change with the same seed, world, camera, inputs and frame rate.

```sh
mkdir -p build/motion/{before,after}
# Run once on each build, changing before to after on the second pass.
tools/record build/motion/before/gait.mp4 gait-road --fps 30 --seconds 12
tools/reel-compare build/motion/stride.mp4 build/motion/{before,after}/gait.mp4 \
  --square --frames 9 195
tools/reel-feedback --clips build/motion/stride.mp4
```

`reel-compare` needs FFmpeg with drawtext. It keeps both takes on the same
clock, crops each to the central square with `--square`, and drops sound.
The optional zero-based frame range excludes its end. Without a range it
stops at the shorter take. For pivots try `turn-road`, which keeps its
bearing while the walker turns. The road takes fall back to the open-ground
walk when the world lacks a straight stretch of road.

To inspect an edge, use `--crop X Y WIDTH HEIGHT` in original pixels
from the top left. For example, `--crop 60 68 320 240 --magnify 3`
shows a patch from both takes at three times its original size. Each
source pixel becomes a square. Frame timing stays the same.

`--clips` also accepts several standalone MP4s from one folder, all at the
same constant 30 or 60 fps. Each clip keeps its own framing. Use the tabs
to switch mid-comment and the frame readout to identify a specific pose.
Passes are saved under `feedback/` beside the clips. A portrait-only
commentary is exported in portrait. The same voice controls apply.

Run `tools/reel-feedback film/road.toml` on the computer with the films
and microphone. This opens a local commentary room in Chrome on a Mac.
The plain `--review` page still works offline without a server. Leave
the terminal running until the replay finishes. The dependencies are
Python 3.11 or newer, FFmpeg and ffprobe.

1. Pick a cut and Landscape, Portrait or Compare. **Check mic** is an
   optional 15-second level check. Allow microphone access in the browser.
   The input selector lists devices after permission. Headphones help
   keep the music out of the microphone. The slider changes film volume.
2. Click **Record & play** and talk. With **Follow my voice** on, the
   picture and music slow smoothly and the music gets quieter. A long
   comment holds the current frame. The film rolls again after a quiet
   beat. The microphone always runs at normal speed. The recording badge
   shows the speed and when a shot is held. During a hold, **Space** plays
   through the rest of that thought. A manual pause stays paused.
3. Use **Mic settings** to adjust the threshold, time to pause (2.2 s)
   and quiet interval (1.15 s). In **Check mic**, put the white tick
   above room noise and below your speaking level. Choose optional
   browser noise suppression before recording. This is a volume gate.
   Sustained background sounds and loud music from speakers can trigger
   it. These choices survive **New pass** in the same tab.
4. **Space** pauses only the picture and
   music. **J** and **L** seek five seconds, arrows step a frame, **F**
   toggles full screen and **M** drops a bookmark. Scrub or change cuts
   as often as you like. A red timer shows how long the mic has been on.
5. Click **Finish & save**, then **Watch reaction** or **Listen to mic**.
   The mic stops automatically 30 seconds after the film ends, or after
   a 30-minute pass. **New pass** keeps the old one.

The server listens on loopback with a private URL. It never requests a
camera or desktop capture. It saves uncompressed 48 kHz mono audio in
half-second chunks. There is no speech recognition. Each pass gets a
private directory under `build/road/feedback/`. With `--work DIR`, passes
go into `DIR/feedback/`. Keep personal recordings out of distribution
archives.

- `mic.wav` is the isolated microphone. The browser requests echo
  cancellation and leaves automatic gain and noise suppression off by
  default. The level check uses the same audio path as recording.
- `events.jsonl` records microphone sample offsets, frame numbers, cuts,
  views and transport changes. `index.json` lists the moments worth
  jumping to, including the original take, its source frame and voice
  holds. Listen to the recording alongside those frames to review it.
- `edit.json` and `films/` preserve the edit as reviewed. Local hard links
  keep the old files when `tools/reel` replaces its exports.
- `replay.mp4` pairs the mic with the movie frames the player presented.
  A pause holds a still. A rewind goes back through the same footage.
  The player controls and the rest of the desktop stay out of the movie.
  The film's original soundtrack stays on the separate source videos.

To rebuild a replay, including after an interrupted pass, run
`tools/reel-feedback --replay build/road/feedback/PASS` with the saved
directory. A closed tab can lose the last unsent chunk. Use
`--no-open` to print the local URL and `--port N` to choose a port.
Run `python3 tools/reel_feedback_test.py` to check the recorder and
replay with generated frames and no microphone. Run
`node --test tools/reel-pace-test.mjs` to test the volume logic.

Run `python3 tools/reel_test.py` to check the editor without opening a game.
