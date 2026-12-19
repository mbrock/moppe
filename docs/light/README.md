# Look at What the Light Did Now

**Try 17:06, fair, looking west over water.** The sun lays a path right
through the reeds. Wait an hour and the trees become cutouts against pink.

![Fair, 17:06, looking west across the lake](gold.jpg)

Open [the gallery](index.html) in a local checkout for full-size pairs, or
browse below. These are game frames, scaled by the renderer to 960 × 540
and saved here as JPEGs without colour edits. See also the
[landscape photographs](../landscapes/README.md).

## The low sun wins

I ranked these views by the picture they make and how well the light explains
the place. S means I'd stop riding to look. A sells the weather, B needs the
right angle, C needs a caption to distinguish it from its neighbour.

| Tier | Light | What to look at |
|---|---|---|
| S | Fair evening, mist at sunrise, pink alpine dawn | The light separates near grass, middle trees and far hills. Snow turns lavender in shadow. |
| A | Clear sunrise, afterglow, fair afternoon, moonlight | The sky reaches the ground through reflections, moving shade or silver leaf edges. The moon is bright enough to ride by. |
| A | Night storm during a flash | The rain and far shore appear together. The flash lights the whole view, so there's no telling where it struck. |
| B | Clear noon, overcast, summit snow, cloud tops | Distinct silhouettes and colours, but noon feels cool and the high view loses the land in haze. |
| B | Steady rain, storm between flashes, moonless night | Convincing in silhouette. A still loses much of the movement and the darkest ground is hard to read. |
| C | Drizzle | Nearly identical to rain even with the same reeds for scale. |

| 05:45 · east before sunrise | 18:15 · east after sunset |
|---|---|
| ![Pink light under the stars](firstlight.jpg) | ![Blue twilight over the bay](east.jpg) |
| **06:39 · clear** | **07:00 · mist** |
| ![Sun through the tree on the east bank](sunrise.jpg) | ![Backlit mist swallows the far shore](mist2.jpg) |
| **12:00 · clear** | **14:00 · rain** |
| ![Sunlit meadow](noon.jpg) | ![Rain across the grass](rain2.jpg) |
| **06:48 · clear** | **14:00 · rain at the summit** |
| ![Pink alpine dawn](ridge.jpg) | ![Snow over the tarn](snow.jpg) |
| **14:48 · fair, below the clouds** | **15:00 · fair, above** |
| ![Cloud shadows over forest](clouds.jpg) | ![Cloud tops and daytime stars](skyline.jpg) |
| **16:36 · fair** | **17:45 · clear** |
| ![Shafts over the waterfall](falls.jpg) | ![Last sunlight at the lake](late.jpg) |
| **21:30 · waxing gibbous** | **04:00 · moon down, clouds set to zero** |
| ![Moonlit trees](moon.jpg) | ![Stars and the Milky Way](stars.jpg) |

## Fifteen minutes after sunset

| 18:15 · before | 18:15 · with afterglow |
|---|---|
| ![Pale gap in the western clouds](before.jpg) | ![Rose light in sky and water](rose.jpg) |

The old golden glow faded with the direct sun. Now the high air keeps a
little red light toward the sun through twilight, including before sunrise.
The [sky and reflections](../../moppe/renderer/shaders/core/sky.lisp) share
the colour. The ground lighting, exposure and opposite sky stay as they were.
The two shots use the same camera, weather, clock and opening cue.

The [almanac](../../moppe/shared/daylight.cc) runs an equinox day in 48 real
minutes. The sun rises east at 06:00, peaks just under 30° above the southern
horizon and sets west at 18:00. Direct light goes from warm orange to ivory.
The sky grades from cobalt to pale blue with a faint rose band opposite the
low sun. The moon takes over shadows, waxes and wanes over about 29.5 days,
and sets around 02:30 on the first night. The star field turns about the pole.

## One lake at noon, all seven presets

| Clear | Fair |
|---|---|
| ![Clear](dry.jpg) | ![Fair](fair.jpg) |
| **Mist** | **Overcast** |
| ![Mist](haze.jpg) | ![Overcast](overcast.jpg) |
| **Drizzle** | **Rain** |
| ![Drizzle](drizzle.jpg) | ![Rain](rain.jpg) |
| **Storm** | **Same bank at 07:00 in mist** |
| ![Storm](storm.jpg) | ![Morning mist](mist.jpg) |
| **20:00 · between flashes** | **20:00 · lightning** |
| ![Storm at night](nightstorm.jpg) | ![Flash lights up the rain](flash.jpg) |

**Can it rain on the other shore while you're dry?** At the same elevation,
no. The [forecast](../../moppe/game/weather.cc) uses seed and time, with no
horizontal position. Overcast can lead to drizzle or rain, rain to thunder.
Spells blend over one to two game hours. But cloud shadows travel across the
land, and haze gathers low in valleys. The cloud deck spans 1.35–3.35 km
with higher wisps of ice. Clear still allows a few clouds.

The renderer draws falling streaks in a 44 m box around the eye. Drizzle,
rain and storm have relative rates of 1, 1.8 and 2.5. Drops become flakes
near the alpine freeze line. [Precipitation](../../moppe/game/frame_view.cc)
thins above 2,250 m and stops at 3,100 m. A lightning pulse brightens the
fog and ambient light. There's no distant rain curtain to ride into.

## What I'd try next

1. **A shower on the other shore.** Sample one slow, seeded rain field under
   the cloud deck. Draw distant shafts from it and start drops when the rider
   crosses the same edge. Test with two players on opposite shores and swap
   places. Both should point to the same shower.
2. **Make drizzle legible.** Give it finer, shorter streaks. Reserve dark wet
   rock and dense rings on the lake for sustained rain. Repeat the noon pair
   without labels and ask which is heavier.
3. **Scorching noon.** Try a summer solar arc and a little heat shimmer over
   dry roads. Check the length of a tree shadow against the current noon;
   raising exposure alone would bleach the grass and leave that shadow long.

## Take the same pictures

Use the published **10 km** land, seed 123, play, 4096 samples. The 80 km
world has different terrain. From the repository root on Linux:

```sh
tools/fetch-land
MOPPE_OPENING=none MOPPE_HUD=none MOPPE_DAY=0 MOPPE_STUDIO=1 \
  ./build/moppe --seed 123 --world-size 10 --terrain-resolution 4096 \
  --windowed --window-size 960x540 --render-scale 1 \
  --graphics-disable motion-blur,depth-of-field
```

Once the world is ready, in a second shell:

```sh
tools/moppe-studio camera --eye 4994 148 1100 --heading -94 --pitch 3 --fov 46 --no-hud
tools/moppe-studio sky --clock 17.1 --weather fair --clear-overrides
tools/moppe-studio shot lake.png --settle 7
```

Hours are decimal. Substitute `--clock 18.25 --weather clear` for afterglow
or `--clock 12 --weather drizzle` for fine rain. The clock freezes but clouds,
wind and lightning continue. For the stars add `--clouds 0`. To return to
play, use `sky --clock 9.25 --no-freeze --weather auto --clear-overrides`
and `camera --release`. On launch the equivalents are `MOPPE_CLOCK`,
`MOPPE_DAY` and `MOPPE_WEATHER` (see [weather](../features.md)).

| View | Eye X Y Z (m) | Heading | Pitch | FOV |
|---|---|---:|---:|---:|
| Lake | 4994 148 1100 | −94 | 3 | 46 |
| Moon / stars | 4994 148 1100 | −40 / −94 | 12 / 17 | 59 / 60 |
| East bank | 8600 55 2900 | 68 | 3 | 43 |
| Summit dawn / snow | 7221.7 450 6696.8 | 69 | −4 / −14 | 42 / 52 |
| Forest | 5100 650 6100 | 78 | −10 | 60 |
| Cloud tops | 5200 3600 6100 | 67 | −17 | 60 |
| Falls | 8627.94 109.9 6816.27 | −67 | 0 | 55 |
