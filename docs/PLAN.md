# The plan

A playable French horn from the offline model in 10d6/instrument-research
(`docs/brass/french_horn_model.md` there, commit `d053c6a`). There is no
deadline: the aim is to make it as good as we can. Each PR has a preview to
play, and PRs 3, 4 and 5 end in a round of listening.

| PR | What | Done when |
|---|---|---|
| **1. Identity, tables, references** (this one) | `synth.json`; every fingering's bore, slide and lip settings as C++ tables; what the research model plays, as numbers | The tables regenerate identically; CI passes |
| **2. The horn in C++** | Lips, bore, steepening, bell and tone correction in `src/model/`, without synthkit | All 129 notes sound and match `tests/reference/` within limits set there |
| **3. First playable horn** | Separate notes, B1–F5, with releases. Velocity sets the attack; breath (CC 2), expression (CC 11) or a knob sets the loudness. Settling, wander and grain as controls | It plays in the preview; every note stops. *Listening* |
| **4. One set of rules across C4** | Replaces `kLow` and `kHigh`. Gentler loud starts at E♭3–B3; steadier pitch on low notes | No audible step in a chromatic scale at any loudness. *Listening* |
| **5. Slurs and legato** | Crossfade bores while the lips keep moving: lip slurs, valve slurs, changes of side. Low leaps first | Every slur up to an octave lands, at every loudness. *Listening* |
| **6. Bend, vibrato, glide, tunings** | Bore and lips move together | Notes stay in tune and don't jump to a neighbouring harmonic |
| **7. Hand-stopping** | A continuous hand, open to stopped, on the smaller hand of KB §6.6 | The stopped note sits about a semitone up and sounds stopped. The least certain PR: the model won't give the metallic edge by itself |
| **8. Room and placement** | synthkit's reverb and EQ. The bell faces away from the listener, so the default needs some room | |
| **9. Page, presets, section** | Final layout; solo and section presets; articulation keyswitches. In Poly each voice is another player, slightly different | |
| **10. Performance and v0.1.0** | Worst case in the browser; the voice limit; Ableton Live 11 | Tagged release |

Gaps found in synthkit become small PRs there. What is learned here goes back
to instrument-research.

## Decided

- **Name** French Horn, id `french-horn`, plugin code `Horn`. Permanent once released.
- **Legato by default,** then Mono (every note tongued) and Poly (a section).
- **No sustain pedal and no kit envelope:** the player's breath holds and shapes the note.
- **Hand-stopping is part of the first release,** since there is no hurry.
- **The tables are public; recordings are not included.** No licence chosen yet.
  Iowa's samples have no formal licence: get written confirmation before a
  commercial release.

## Known before starting

Measured on 29 December 2026 with throwaway scripts on the Python model, by
numbers only, not by ear.

- **Speed.** The lip and bore loop at 176.4 kHz runs at about 50× real time
  natively and 32× in WebAssembly under Node (38× and 21× with two bores, as in
  a slur), on one cloud core. The bell, resampling and synthkit are not included.
- **Rate.** Keep 176.4 kHz (4×). At 88.2 kHz some notes move by up to 2.4 dB
  and 3 cents; at 44.1 kHz by 8.5 dB and 11 cents.
- **Loudness can be continuous.** Between pp, mf and ff, with breath, opening
  and mass mixed on a log scale, 10 notes from B1 to F5 all sounded at 9 steps,
  and none got quieter or duller on the way up. At C4 the first step above pp is 10 dB: PR 4.
- **The outgoing wave.** The research filters mouthpiece pressure by a response
  that rings for ≈ 120 ms. Pressure *and* flow at the lips, taken through the
  mouthpiece's own matrix, give the same wave directly: identical below 1.1 kHz,
  within 4 dB on average above (4 notes tried). That stays right while the bore
  changes. The tone correction needs refitting for it.
- **Slurs.** Crossfading two bores while the lip settings glide, over 40 ms:
  35 of 39 slurs reached their note (13 intervals at pp, mf and ff). F2→C3
  never did, nor D4→F4 at ff. Over 15 ms, 32 did: A3→B♭3 and C3→D3 also fail
  at mf and ff.
- **Slides.** `Tables.h` has slide settings rounded to 0.01 semitone, as
  published. The research's own table was measured before rounding, so its
  pitches differ from `tests/reference/notes.csv` by up to 1 cent.
