# French Horn — notes for Claude

French Horn is a synth built on synthkit (the `synthkit/` submodule, pinned).
The owner plays it and gives feedback; Claude writes the code and opens PRs.
The owner tests via the PR's GitHub Pages preview, and installs the plugin zips
from CI at milestones.

**Read [`docs/PLAN.md`](docs/PLAN.md) first:** the PRs in order, what each has
to achieve, and what is already known. Update it in every PR.

## The model

- `src/model/` is the horn: plain C++20, no synthkit, no allocation while
  playing. `src/Synth.cpp` connects it to the kit. One voice is one player.
  `Horn.h` has the signal path; `Player.h` what the player does; `Lips.h` the
  oscillation; `Glissando.h` which notes a glide runs through; `Filters` everything linear, shared by all players.
- `tests/model_test.cpp` holds it to the research model. Where a later PR
  improves on the research (PR 4 on), change the limit or the reference on
  purpose and say so, rather than loosening it.
- `src/model/Range.h` (the player's settings over the range) is generated too, by
  `tools/fit_range.py` from `tools/range.json`. After changing the lips, bore or bell, run its
  `write` (tunes every note), then `show`.
- `build/horn_play` plays the model alone: `horn_play out.f32 44100 "53:1 65:2"`.
- `src/model/Tables.h` and `tests/reference/` are generated. Never edit them:
  change `tools/tables.py` and run it. It needs a checkout of
  10d6/instrument-research (private, so CI can't run it):
  `pip install numba scipy`, then `python3 tools/tables.py ../instrument-research`
  (about 5 minutes); `--check` compares instead of writing.
- `src/model/Hand.h` (the bores with the hand further in) is generated the same way, by
  `tools/hand.py` (about 7 minutes). Then run `tools/fit_range.py x write`.
- The physics, the listening log and what was tried and dropped are in that
  repo: start with `docs/brass/french_horn_model.md`.
- This repo is public. Don't add recordings: the Iowa samples have no formal
  licence. Measured numbers are fine, with their source.
- Run a new measurement on the real horn's numbers before trusting it on the
  model.

## Ground rules

1. **`synthkit/API.md` is the contract.** Work in this repo needs only that
   page plus this repo (`synthkit/PAGE.md` says what the kit's page already
   gives a player). Don't read synthkit's source to build the synth; if the
   page is missing something, note it and fix the doc in a synthkit PR.
2. **Don't edit `synthkit/` here.** Kit changes go to the synthkit repo; this
   repo then moves the submodule to the new commit in its own PR.
3. **Real-time safety** (API.md §4a): no allocation, locks, I/O or exceptions
   in `start`, `release`, `render`, `processGlobal`, `processEvents`, `tune`,
   `allocateVoice`. Allocate in `prepare`. No `throw`/`catch` anywhere.
4. **Stable identifiers.** Parameter IDs, `synth.json` `id`, `pluginCode`,
   `vendorCode` and `bundleId`, and the order of `links`, never change once
   released. Patches store real
   units.
5. **Verify by rendering** before every PR: `--check` passes, and listen to
   (or look at) the renders when the change is audible.
6. Escape hatches and custom state (API.md §4, §5a) are the way to do unusual
   things. A feature moves into the kit when a second synth needs it. The
   kit's key settings are features in `synth.json` (API.md §2): this synth
   has transpose, scale and interval on and counter and echo off.
   Decide before the first release; turning one off afterwards breaks saved
   projects.
7. **Porting a browser sketch?** Use the Web Audio blocks (`sk::wa`, API.md
   §8a), which match the browser's nodes sample for sample, and compare the
   port's renders with the sketch's. Input from the page that isn't a
   parameter is a message (§9b); a look of the synth's own is `ui/page.js`
   (§9a), with `ui/style.css` for styling either page.

## Fresh workspace

A new session starts without the toolchains. Install them first (Ubuntu; the
same script CI uses):

```
git submodule update --init
synthkit/tools/ci/deps.sh native && synthkit/tools/ci/deps.sh web && synthkit/tools/ci/deps.sh plugin
```

Playwright/Chromium for the browser test: usually preinstalled (try
`NODE_PATH=$(npm root -g)`), else `npm install --no-save playwright@1.48.2 &&
npx playwright install --with-deps chromium`. synthkit's CLAUDE.md has more
(pluginval, a local JUCE checkout).

## Commands

```
cmake -S . -B build -G Ninja && cmake --build build
./build/horn_render --check . --out build/renders
ctest --test-dir build -R '^horn_' -E '_check$' --output-on-failure   # the model's own tests
./build/horn_render tests/phrase.json --out x.wav
./build/horn_render --params
python3 synthkit/tools/stress.py build/horn_render 300 room.on=0   # random playing: every note must stop (API.md §10; effects' mix at 0)

# browser page (API.md §11)
cmake -S . -B build-web -G Ninja -DCMAKE_TOOLCHAIN_FILE=synthkit/cmake/wasm32-wasi.cmake && cmake --build build-web
node synthkit/web/test/browser-test.cjs build-web/web/horn.html build-web/test tests/phrase.json
node synthkit/web/test/bench-web.cjs build-web/web/horn.html tests/phrase.json   # browser speed

# plugins (API.md §12)
cmake -S . -B build-plugin -G Ninja -DSYNTHKIT_PLUGIN=ON -DSYNTHKIT_WEB_UI_DIR=$PWD/build-web/web && cmake --build build-plugin
```

## CI

Every PR: native checks, the browser page (Chromium test + browser-vs-native
comparison), a Pages preview linked on the PR, and plugin builds for Windows,
macOS and Linux (plugin check, pluginval, auval) with a zip per OS. A `v*` tag
publishes a release. The steps live in `synthkit/tools/ci/`.
