# Judging the physics in the headset

For [the prototype](physics-prototype.md). It takes two people and about 20 minutes: one wears the headset, the other switches and
doesn't tell which setting is on. Say what you see before you ask.

**The settings:** `A` is the game as it is (`do=reset`). `B` is `do=set steps=frame solver=true timedSleep=true`. If there is time, `C` is
`do=set steps=between`.

**Before:** switch SteamVR's motion smoothing off and check that the frame rate stays at 90. `do=status` must name the hook of `B` and
nobody under `stepsKeptOffBy`: with ROCK in the profile, `A` and `B` have the same steps, and only the solver differs.

1. **Hold a mug** at arm's length. Move it slowly left and right. Does it shake or show double at the edges? Turn the hand: does it
   follow, late, or trembling?
2. **Hold it against a wall**, then push. Does it buzz, sink in, or lie still?
3. **Drop ten things on a table.** Do they come to rest? Does any stop while it leans, as if glued?
4. **Throw a ball** past you and follow it with your eyes. One ball, or a stuttering one?
5. **Build a stack of four boxes** and nudge the lowest.
6. **Shoot something that hangs** (a sign, a chain). Does it swing evenly? Does it break when it should?
7. **A body on stairs.** Pull it by a limb, let go. Does it lie still?
8. **Walk through clutter**, up stairs, jump on something you know you can reach. Anything different under your feet?
9. **Ride an elevator.** Do you or the things on the floor shake?
10. **VATS with a pile near the enemy.** Does anything jump apart?
11. **Hit a thing with a bat.** Does it fly as far as you expect?
12. **A flag or a coat in the wind.** Stiffer, or as always?

For each: better, worse, the same, can't tell. Worse in 3, 6, 8, 9 or 10 counts more than better in 1.

**What the numbers let you expect** ([measured on VR](physics-prototype.md#what-it-brings-measured)):

- 8: a jump is 0.35 m higher with `B`, 1.22 m against 0.87. That one can't be missed. Walking measured the same.
- 1 and 4: smoother with `B`, but on VR by little: a held ball is off by 1.0 mm without it and 0.3 with it. Perhaps nobody sees it.
- 6: steadier, the joints don't open any more (2.1 mm, then 0.25).
- 3, 7, 10 and 11: the same.
- Stairs, elevators and a real sign that breaks were not measured: only you can tell.
