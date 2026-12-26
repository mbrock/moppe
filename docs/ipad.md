# Moppe on iPad

For a family iPad, try [the lighter Safari build](https://mbrock.github.io/moppe/play/?args=--graphics-quality+low&MOPPE_PIXELDENSITY=1)
first. Open the link in Safari, tap Share, Add to Home Screen, leave
Open as Web App on, then tap Add. If Add to Home Screen is missing, look
under Edit Actions. Keep the iPad online. The shortcut checks for a new
release at launch; it isn't an offline install.

Safari needs iPadOS 26 or newer, WebGPU and `float32-filterable`. The link
requests low graphics and one pixel per point. The web build downloads
the land and routes and builds the rest of the world each visit. A tab
that reloads on its own may be running out of memory. Adding it to the
Home Screen doesn't change GPU support or remove memory limits.

## Native hardware requirements

Look in Settings → General → About for Model Name and iPadOS Version.
The app needs iPadOS 26 or newer and [Metal 4](https://support.apple.com/en-us/102894):

| Family | Earliest eligible model |
| --- | --- |
| iPad | 10th generation (2022) |
| iPad Air | 4th generation (2020) |
| iPad mini | 6th generation (2021) |
| iPad Pro | 11-inch 3rd generation or 12.9-inch 5th generation (2021) |

These are hardware requirements, not performance results. The simulator
doesn't implement the Metal 4 queue in Xcode 27.3. Test the oldest actual
iPad first. Check cold launch, walking, riding, getting off, suspending
mid-ride and launching again.
Check peak memory in Xcode and frame pacing after several minutes of play.

## Touch controls and graphics

The native app starts in adventure mode. Tap the ground to walk, double-tap
to run, or hold for a moment and drag to steer. Tap a vehicle and choose
Ride. Drag to turn the camera, use two fingers to pan on foot and pinch to
zoom. Tap **•••** for extra actions. Flight and other direct controls use
the left thumb to steer and the right to look around.

The native app keeps the low preset's effects but starts the 3D scene at
one pixel per point. It can lower resolution to target 30 fps.
Both install scripts run `tools/bake-world 1024 play 123` on
the Mac. That keeps the 10 km square world but uses a quarter of the
former 2048² grid cells. The app reads the finished world from its bundle
without needing a network or a previous launch. `MOPPE_IOS_BAKED_WORLD`
can name an existing bake. A plain CMake build without the bundle
generates the world on first launch and can reuse its local cache.

## Installing the native app

For a local test, sign in to Xcode with a development team, connect and
unlock one iPad, trust the Mac, pair in Xcode and enable Developer Mode
under Privacy & Security. With CMake, Ninja and Nix on PATH, run
`make phone` from the checkout. With multiple devices, use
`MOPPE_IOS_DEVICE="name of the iPad" make phone`. The script uses automatic
signing. A development install expires with its profile.

For remote family devices, use TestFlight. Confirm the App Store Connect
record for `se.brockman.moppe` and the team's signing access first.
`tools/testflight archive` creates and verifies a signed archive locally.
`make testflight` **uploads** a new archive. After processing, add the
build to an external group, complete Beta App Review as required and
invite the adult managing the iPads. They install Apple's TestFlight app,
accept the invitation and tap Install. Builds expire after 90 days.
Ad hoc distribution instead needs each iPad's registered UDID and a
separate distribution profile; the TestFlight script doesn't do that.
