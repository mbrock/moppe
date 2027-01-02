# How Moppe should feel

You should be able to point at where you expect to land, miss by a
little, and know what to try next. Test that on the same patch of ground
before adding speed, shake or another button.

![A bike in flight. Where will the tyres meet the ground?](../screenshots/jump.jpg)

## Give the player the first move

1. **Answer on the next simulation step.** Show the boot planting or the
   bars turning before the whole body changes course. Count from the input
   edge to the first response, then separately to the settled heading.
   A replay starts after device sampling. Film the hand and display together
   to measure actual latency.
2. **Let the run-up pay off.** A light forward touch in flight should carry
   as far as neutral. Pulling back deliberately should shorten the jump.
   On the ground, pressing back should stop you sooner than coasting.
3. **Forgive timing, keep the line earned.** Boots already allow 120 ms
   after leaving a ledge and remember a jump for 140 ms before landing.
   Try either side of each window. A held key must not buy a second jump.
4. **Give weight a beginning and an end.** Load the pegs, extend off the
   lip, then let the fork and knees absorb one landing. Put surface sound,
   dust or spray and a short rumble at contact, scaled by closing speed.
   Keep the horizon still through little bumps. Mute one cue at a time.
5. **Make a better second attempt possible.** Compare coasting over a lip,
   a well-timed pump and one 200 ms late at the same entry speed. A hose
   should read as a bump. The player should know when they made it a jump.

![The hiker choosing a target in the clearing](../screenshots/scan.jpg)

6. **Show the next decision.** Keep the destination under the pointer as
   the hiker approaches. Lead a committed run or ride far enough to see
   the exit. Give manual look priority. On release watch the target, the
   feet and the background separately: which one kept moving?

## Replay a mistake

```sh
tools/record clean.mp4 gait-road
tools/record thumb.mp4 feel
tools/record takeover.mp4 sweep
```

`feel` is a five-second side view. Walk at 0.30 s, sprint at 0.72, jump
at 1.40. At 1.48 relax to 24% forward with ±3.5 percentage points of
wobble. Correct sideways 200 ms later, overcorrect the other way at 1.92,
resume full drive at 2.14, pull back at 3.10 and release at 4.25.
These are invented inputs, not data from a player. Replay the same scene
on both builds. Watch at speed first, then step through the miss against
a fixed landmark. Repeat with a person who hasn't seen the script.

### What to fix first

1. **Lost range.** On flat ground at 120 Hz, a 5.7 m/s launch followed by
   1.37 m/s forward intent travelled 2.36 m versus 4.18 m at neutral.
   With momentum preserved along the requested line both travel 4.18 m.
   Pulling back still gives 2.32 m. The wavering correction travels 3.86 m
   instead of 2.73 m. These are capsule measurements, not film estimates.
2. **Late reversal.** From that sprint, pressing back used to take 400 ms
   to cross zero versus 375 ms on release. It now takes 267 ms. Leave the
   launch, ordinary stopping and top speed alone.
3. **Check steering recovery before adding lock.** On a flat test field,
   settle for 1 s, drive at 90% for 3 s, steer at 42% ±3 points for 1 s,
   centre for 200 ms, then counter at 32% for 25 frames at 60 Hz. Use
   open water for boats and start aircraft in flight. The table shows
   absolute heading change at the end of the first turn, rounded to a
   degree. Each machine reached its own speed. This doesn't rank grip.

   | Machine | Turn |
   | --- | ---: |
   | Motocross / Mountain Bike / Long John | 43° / 25° / 18° |
   | Jeep / Tractor / Caddy / Snowmobile | 20° / 17° / 22° / 7° |
   | Pickup / Ice Cream Truck | 17° each |
   | Rally Car / Police Car / Forest Machine | 21° / 18° / 18° |
   | Fire, Garbage, Timber, Monster and Crane Trucks, School Bus | 18° each |
   | Boat / Jet Ski | 11° / 24° |
   | Helicopter / Plane / Survey Shuttle | 7° each |
   | NASA Space Shuttle | 10° |

   The jet ski turned another 5° after centring. Try lifting the throttle
   there: the jet needs thrust, while the boat's skeg still sees flow.
   The five trucks grouped with the bus share its rig. Try a loaded turn
   before deciding whether their personalities need to diverge.
4. **Check the handoff.** In `sweep`, break away from guidance and take
   over with WASD. On foot, hold beyond 5.5 m for 320 ms, then bring the
   pointer inside 3 m. Check for a single run-to-walk transition and no
   camera chase. Repeat across a [clearing](adventure.md) with manual look.

## What to borrow

In [Rolly at 4:57](https://kick.com/xqc/videos/01a2b494-36f0-74d4-bf6b-2214af12c764?t=17822),
xQc circles broken platforms, then asks to drop Q/E, allow a little air
strafe and make speed matter to range. He wants the challenge in timing.
In the [pipe at 3:01](https://kick.com/xqc/videos/01a2c408-c5d8-7399-a5ae-94aa744f8f2f?t=10865)
he calls out oversteer and tries the narrow exit again. In the same
[stream at 9:47](https://kick.com/xqc/videos/01a2c408-c5d8-7399-a5ae-94aa744f8f2f?t=35177)
he races through boosts and a loop, then says he didn't have fun.
Those are reactions and requests from the footage and captions, not
evidence that a particular change shipped. Ask what made the next attempt
different even when the run looked spectacular.

- [Swink's Game Feel and the later survey](https://doi.org/10.1109/TG.2021.3072241):
  separate control, physical context and emphasis. [Juice It or Lose It](https://youtu.be/Fy0aCDmgnxg)
  and [The Art of Screenshake](https://youtu.be/AJdEqssNZ-U) build feedback
  one layer at a time. Try removing each layer too.
- [Mario 64, pp. 10–13](https://www.nintendo.com/eu/media/downloads/games_8/emanuals/nintendo_8/Manual_Nintendo64_SuperMario64_EN.pdf)
  rewards a run-up. [Celeste](https://maddymakesgames.com/articles/celeste_and_forgiveness)
  widens timing windows. [Keren](https://www.gamedeveloper.com/design/scroll-back-the-theory-and-practice-of-cameras-in-side-scrollers)
  shows how little of a jump the camera needs to follow.
- [Trials](https://www.destructoid.com/interview-redlynx-talks-bringing-trials-hd-to-xbla)
  makes rider weight a control. [Road Redemption](https://www.roadredemption.com/single-post/2013/10/01/motorcycle-physics-in-road-redemption)
  pairs visible lean with front-wheel steering. [Forza Horizon](https://support.forza.net/hc/en-us/articles/360002007867-FH4-Wheel-Setup-and-Tuning)
  treats rapid reversals and wheel versus stick inputs differently.
