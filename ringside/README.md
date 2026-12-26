# Ringside

An original one-on-one wrestling match for the first PlayStation, as it was sold: 2 MB of memory, no overclock, 60
pictures a second. No menus, just the match. Everything in it (wrestlers, moves, arena, sounds) is made by the tools in
this folder; it shares no code or data with the rest of this repository or with any other game.

## Playing

In DuckStation: leave memory and CPU at their defaults and turn on **Settings > BIOS > Fast Boot** (the disc has no
Sony logo on it). Open `ringside.cue`.

| Button | On your feet | Holding him | He is down |
| --- | --- | --- | --- |
| D-pad | walk | choose the move | walk |
| Cross | tap: quick blow, hold: heavy blow, with Down: kick to the gut | strike or second throw | tap: stomp, hold: drop |
| Circle | grapple; from behind: bridge suplex; as he runs in: throw him | throw (with Up, Down, Left/Right, or none) | tap: pin, hold: submission |
| Triangle | run | whip into the ropes | pick him up |
| Square | taunt; **finisher** when SPECIAL shows | **finisher** when SPECIAL shows | taunt; Vale: the Encore Elbow |
| L1 | block a blow (well timed: he is left open) | | |
| R1 | | when he holds or lifts you: reverse it | |

Running: Cross to strike, Circle for the other running attack. Down, groggy, pinned or held: press buttons fast to get
out. Orange bar: momentum. Full, it gives SPECIAL for 15 seconds. You start as Vale; Select changes that to
neither, to watch, and then to Buck. Start on the second pad joins as the other man. Start after a match: rematch.

| | Buck Holloran, the brawler | Adrian Vale, the Regent |
| --- | --- | --- |
| Throws: none / Up / Down / side | Vertical Suplex / Hammer Backbreaker / Foundation Piledriver / Body Slam | Body Slam / Curtain Drop DDT / Spotlight Suplex / Stage Left Leg Sweep |
| Cross in a hold: none / direction | Short Right Hands / Spinebuster | Vertical Suplex / Centre Stage Drop |
| Running: Cross / Circle | clothesline / Runaway Press with punches | big boot / clothesline |
| Submission | Night Shift Chin Lock | Encore Leg Lock |
| Signature | fist drop | the Encore Elbow, off the ropes |
| Finisher | **The Demolition Notice** | **Final Curtain** |

## Building

`make` needs `mipsel-linux-gnu-gcc`, [PSn00bSDK](https://github.com/Lameguy64/PSn00bSDK) (`PSN00BSDK=`, default
`/opt/psn00bsdk`) and Python 3 with numpy and Pillow. It writes `build/disc/ringside.cue`. `EXTRA=-DSTATS` shows what a
frame costs, in lines of the picture: 263 make one retrace.

- `tools/rig.py`, `skins.py`: the bodies and their painted textures. `arena.py`: the ring, crowd and lettering.
- `tools/anim.py`, `moves.py`: the animation engine and every move. A key can plant a foot, close a hand on a point of
  the other body or fix one body to the other. `see.py OUT.png NAME...` draws any of them on the PC.
- `tools/sound.py`: the sounds and their ADPCM. `bake.py`: all of it as data for the PS1. `disc.py`: the disc.
- `src/gfx.c`: drawing. `match.c`: the match. `ai.c`: the opponent, who plays by pressing the same buttons.

A wrestler is data: a model (with a texture, or of flat coloured triangles), and a row in `match.c`'s `style` table that names his moves.

## Wrestler models in Blender

`models/wrestlers.py` builds three original wrestlers out of flat triangles (under 700 each), with no textures, on the game's own
skeleton; `models/blend.py` puts them into Blender with an armature and renders them. Adrian Vale
(`regent`) is in the game: `bake.py` takes him straight from there, 664 triangles, each lit once and drawn in one colour.
Moose Garrity and Kid Comet are not in it yet. `see.py` and `preview.py` still draw the moves on the older bodies.

    pip install bpy
    python3 ringside/models/blend.py OUTDIR moose comet regent
