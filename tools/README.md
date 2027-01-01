# Tools

What each script answers, and what it needs. *Research* is a checkout of 10d6/instrument-research (private) beside this repo, as
`../instrument-research`; the recordings are in it. *Build* is `cmake -S . -B build -G Ninja && cmake --build build`.

## Does it still sound right?

| Question | Command | Needs |
|---|---|---|
| Did this change alter the sound at all? | `python3 tools/builds.py null OLD` | build, research |
| How soon does a note speak after the key? | `python3 tools/builds.py response [OLD build/horn_render]` | build |
| The same for half-stopped and stopped notes | `python3 tools/builds.py stopped …` | build |
| How much Wander can it take? | `python3 tools/builds.py unrest …` | build |
| How loud is it? | `python3 tools/builds.py level` | build, research |
| Does every slur land? | `python3 tools/slurs.py`, then with `hand=.6`, `hand=1`, `hand=0 after=1` and `hand=1 after=0` | build |
| Does any note go on for ever? | `python3 synthkit/tools/stress.py build/horn_render 300 room.on=0` | build |

`OLD` is a `horn_render` built from another commit. Make one before a change, and keep it:

```
git worktree add /tmp/old main && git -C /tmp/old submodule update --init
cmake -S /tmp/old -B /tmp/old/build -G Ninja && cmake --build /tmp/old/build --target horn_render
```

## Is it like the real horn?

| Question | Command | Needs |
|---|---|---|
| Is a held note as unsteady, as noisy and as bright? | `python3 tools/recordings.py ../instrument-research held [OLD build/horn_render]` | build, research |
| Does it start the same way? | `python3 tools/recordings.py ../instrument-research starts …` | build, research |
| What in the recordings is only hiss? | `python3 tools/recordings.py ../instrument-research floor` | research |
| Can the owner tell it from the real horn? | `python3 tools/listen.py real ../instrument-research OUT.html "Horn test 4"` | build, research |
| Which build do they like best? | `python3 tools/listen.py versions ../instrument-research OUT.html "Which is best?" before=OLD now=build/horn_render` | builds, research |
| Each note's level and brightness against the targets | `python3 tools/fit_range.py ../instrument-research show` | build, research |

**A `real` page has Iowa's recordings inside.** Send it to the listener, but never commit or publish it.
Any setting can be tried without a build: `… held wander=0 air=200`.
Starts differ by chance: before acting on a small difference, try a few draws with `player=1`, `player=2`, …

## Making the tables

| Script | Writes | Run it after changing |
|---|---|---|
| `tables.py` | `src/model/Tables.h`, `tests/reference/` | the research model |
| `hand.py` | `src/model/Hand.h` | the hand. Then `fit_range.py x write` |
| `mics.py` | `src/model/BellDirections.h` | the bell's directions |
| `fit_range.py x write` | `src/model/Range.h` | `range.json`, the lips, the bore or the bell: it tunes every note |

`range.json` holds the player's settings. `fit_range.py … fit` moves all of them, the starts too, by a simpler measure than the one the starts
were set with in PR 13: after a fit, look at `recordings.py … starts` again.

`horn_play` (`play.cpp`) plays the model alone; `horn_probe` (`probe.cpp`) is what `fit_range.py` and `slurs.py` play it with.
