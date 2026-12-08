# Tests still to do

Run these in the game with the mod loaded. Each walk can be run and checked with:

    .\tools\walktest.ps1 "name" x y height [maxSeconds]

It starts the auto walk to that exact spot and reports the route, the outcome, how close it arrived, and how many stops, jumps and door openings happened. Get coordinates from `.\tools\dev.ps1 agents` (things near you) or the walking map tools.

## Doors and gates

Auto walk should open a door or gate in the way, then carry on. No walk in Queensdale has met one yet.

- Pick a walk through a closed door or gate, such as a gated farm, a fort, or a building with a door between you and the target.
- Look for in the result: "opened 1" or more, and "Arrived".
- Check in the log (`walk: opening`) that it pressed F on the door itself, not on an NPC standing next to it.
- Also try a door with an NPC standing close by, to make sure the walk never talks to the NPC by mistake.

## Swimming

Routes avoid water when there's a bridge or a way round, but some walks have to swim.

- Pick a target across water with no bridge nearby, such as an island or the far side of a lake.
- Look for: the route swims only where it must, the character climbs out on the far bank, and "Arrived".
- Also pick a target across water where a bridge is close, and check the route uses the bridge.
- Try a target that is itself under water or on the lake bed, to see what the walk says.

## Other things not yet checked

- **Tamini Death Marker:** it was 161 m from Lexi Price's heart. Check whether it now shows in the objectives list for that heart.
- **Black Citadel and Crossroads Haven:** walking map links between their waypoints may have gaps.
- **Interact prompts:** the "[F]" prompt is sometimes not picked up. Note when it misses.
- **Character select:** the mod's Enter can click the middle of the screen before its list is ready, which hides the Play panel.
