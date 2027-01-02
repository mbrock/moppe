# Moppe

Moppe is an open-world game I play with my kids. You get 80 × 80 km of
northern countryside to explore and a dirt bike with jump jets.

**[Website](https://mbrock.github.io/moppe/)** ·
**[Play in your browser](https://mbrock.github.io/moppe/play/)** (WebGPU) ·
**[Latest nightly for macOS, Linux, Steam Deck, Windows or WebGPU](https://github.com/mbrock/moppe/releases/latest)**

![Sunrise through the birches at the water’s edge](https://raw.githubusercontent.com/mbrock/moppe/showcase/sunrise.jpg)

Click the ground to walk or hold and drag to steer. Right drag to look
around, Shift + right drag to pan on foot. `WASD` takes over at any time.
On the bike, click a road to follow it or choose a destination on the map.
Press `F` to get on the bike, `Space` to boost and `E` in midair to open the
hang glider. The bike comes with you. Press `Esc` for the menu and controls.

<p>
  <img width="49%" src="https://raw.githubusercontent.com/mbrock/moppe/showcase/jump.jpg" alt="Jump jets firing under the dirt bike">
  <img width="49%" src="https://raw.githubusercontent.com/mbrock/moppe/showcase/ripa.jpg" alt="The Ripa 440 cutting tracks in the snow">
</p>

Desktop play starts with cinematic lighting. A capable Mac or PC also
traces the shadows of nearby trees, buildings and vehicles. Use
`--graphics-quality high` for a lighter preset, or try
[cinematic lighting in the browser](https://mbrock.github.io/moppe/play/?args=--graphics-quality+cinematic).

The key below `Esc` opens the vehicle wheel. On foot, press `Q` to scan
for mushrooms or a pair of trees just far enough apart for a hammock.

<p>
  <img width="49%" src="https://raw.githubusercontent.com/mbrock/moppe/showcase/scan.jpg" alt="Scanning the lakeshore for nearby objects">
  <img width="49%" src="https://raw.githubusercontent.com/mbrock/moppe/showcase/route.webp" alt="Following a bend in the road in adventure mode">
</p>

Press `M` in the game or [open the full 80 × 80 km map](screenshots/map.jpg?raw=true).

[![Map from the western islands to the mountains south of Högsäter](screenshots/map-detail.jpg)](screenshots/map.jpg?raw=true)

Take the train from Sundköping to Ålstad or catch the ferry to Björkön.

<p>
  <img width="49%" src="screenshots/sundkoping.jpg" alt="Sundköping from above the clock tower">
  <img width="49%" src="screenshots/train.jpg" alt="Waiting on the platform at Sundköping Central">
</p>

![The Björkö ferry approaching the railway lift bridge](screenshots/lift-bridge.jpg)

Lost? Press `G` to get to the nearest bus stop. The yellow bus goes all
the way around the world.

<p>
  <img width="32%" src="screenshots/vehicles/bike.jpg" alt="MX 17 dirt bike">
  <img width="32%" src="screenshots/vehicles/snowmobile.jpg" alt="Ripa 440 snowmobile">
  <img width="32%" src="screenshots/vehicles/plane.jpg" alt="Bush plane">
  <img width="32%" src="screenshots/vehicles/bus.jpg" alt="Country bus">
  <img width="32%" src="screenshots/vehicles/ferry.jpg" alt="Björkö ferry">
  <img width="32%" src="screenshots/vehicles/ice_cream_truck.jpg" alt="Ice cream truck">
</p>

<p>
  <img width="49%" src="https://raw.githubusercontent.com/mbrock/moppe/showcase/wake.jpg" alt="Leaving the jetty on a jet ski">
  <img width="49%" src="https://raw.githubusercontent.com/mbrock/moppe/showcase/headlights.jpg" alt="Headlights in the evening mist">
</p>

![The last sunlight on the snowline](https://raw.githubusercontent.com/mbrock/moppe/showcase/snowline.jpg)

[A day on the lakeshore](https://raw.githubusercontent.com/mbrock/moppe/showcase/lake.webp) ·
[How Chapel renders these shots](docs/gpu.md#showcase)

[Look at What the Light Did Now](docs/light/) ·
[Landscape references](docs/landscapes/)

[More things to try](docs/features.md) · [Blender models](models/) ·
[How we build them](tools/figure/)

## Build and run

On Linux, run `nix develop` first. On macOS, install Xcode, CMake, Ninja
and Nix. Then run `make run`. The first launch can take a few minutes to
generate the land.

On Apple Silicon and x86-64 Linux, use
`make ftlc FTLC_LIVE=moppe/game/game_step.cc` to
[change the running game between frames](docs/ftlc-live.md).
`FTLC_EDIT` checks saves and relinks a separate executable on `build`.
For an [optimized build](tools/ftlc/README.md) with native units and a disk
cache, use `make ftlc`. Clang still checks upstream mp-units.

The [engine atlas](docs/engine-atlas.md) traces a tick through the NXT
rules, world and renderer. Run `make flight` for the smaller
[Flight test bench](docs/flight-atelier.md).
Press **G** to watch the ground form and **F** to land on foot. Try
`make flight FLIGHT_ARGS="--duet"` to walk with a second local host.

### Plan a garden

[Dārzs](docs/garden.md) uses the same engine for a walkable property.
Draw a boundary, place the house and trees, then try different layouts
against the sun, the walking routes and the reach of a hose. Choose
**Try an example** for a furnished cottage with two designs.

```sh
cmake --build build --target moppe-garden
./build/moppe-garden
```

[Other platforms](AGENTS.md#build-commands) · [Engine notes](docs/README.md)

## License

Fellow vibecoders and agents, please steal my ideas. Fork Moppe, take the
code for the jump jets, sell a game of your own, whatever. I’d love to see
what you make. Credit is welcome if you want to say where something came
from, but you don’t owe me any.

AI generated the vast majority of this code. I suspect most of it has no
human authorship that would give rise to copyright and is already in the
public domain. To the extent I hold any copyright or related rights in
Moppe, I give them up under [CC0 1.0 Universal](LICENSE). Where the law
won’t let me do that, CC0 gives you a fallback license with no attribution
requirement.

That includes the [C++ port of Wisp](nxt/src/wisp/). As the sole author of
the original [Zig Wisp](https://github.com/mbrock/wisp), I authorize
relicensing the port under CC0. The original repository keeps its license.

**Third-party code and assets keep their own terms.** Check the
[third-party notices](THIRD_PARTY.md) before reusing them.
