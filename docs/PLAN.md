# The plan

A playable French horn from the offline model in 10d6/instrument-research
(`docs/brass/french_horn_model.md` there, commit `d053c6a`). There is no
deadline: the aim is to make it as good as we can. Each PR has a preview to
play, and PRs 3, 4 and 5 end in a round of listening.

| PR | What | Done when |
|---|---|---|
| **1. Identity, tables, references** (done) | `synth.json`; every fingering's bore, slide and lip settings as C++ tables; what the research model plays, as numbers | The tables regenerate identically; CI passes |
| **2. The horn in C++** (done) | Lips, bore, steepening, bell and tone correction in `src/model/`, without synthkit | All 129 notes sound and match `tests/reference/` within limits set there |
| **3. First playable horn** (done) | Separate notes, B1–F5, with releases. Velocity sets the attack; breath (CC 2), expression (CC 11) or a knob sets the loudness. Settling, wander and grain as controls. The release's burst of noise (below) | It plays in the preview; every note stops. *Listening* |
| **4. One set of rules across C4** (done) | `Range.h` replaces `kLow` and `kHigh`. Gentler loud starts at E♭3–B3; steadier pitch on low notes | No audible step in a chromatic scale at any loudness. *Listening* |
| **5. Slurs and legato** (done) | Crossfade bores while the lips keep moving: lip slurs, valve slurs, changes of side. Low leaps first | Every slur up to an octave lands, at every loudness. *Listening* |
| **6. Soft high notes** (done) | Added after listening to PR 5: pp goes on being soft above C4 | About 15 dB from pp to ff up to D5, and soft notes hold steady |
| **7. Bend, vibrato, glide, tunings** (done) | Bore and lips move together: PR 3 has it for scales, A4 and ±2 semitones of bend. Wide bends, glide between fingerings, a vibrato worth having | Notes stay in tune and don't jump to a neighbouring harmonic |
| **8. The lips' vibrato and glissando** (done) | Added after listening to PR 7: vibrato made by the embouchure, and Glide by way of the natural notes instead of a slide | It sounds like a horn player, not a trombone. *Listening* |
| **9. Hand-stopping** (done) | A continuous hand, open to half-stopped to stopped, on the smaller hand of KB §6.6 | A stopped note is in tune, sounds stopped and has the metallic edge. *Listening* |
| **10. Room, placement, level** (done) | synthkit's reverb and EQ. The bell faces away from the listener, so the default needs some room. The whole synth louder | Level with other instruments, no clipping; a default room that suits it. *Listening* |
| **11. Players, presets, keyswitches** (done) | Ensembles as synthkit multis, each player a different person in a different seat; solo presets; articulation keyswitches; the page in order | Four horns sound like four players. *Listening* |
| **12. Speed** (done) | The same sound for less work | Twice as fast; renders match PR 11's |
| **13. More like a person** (done) | Added after a blind test against the recordings: flutter, quicker starts, breath noise, more highs when loud | As near the recordings as they can be measured. *Blind tests, other notes* |
| **14. Docs and tools** (done) | The docs checked against the code; the scripts used along the way kept in `tools/` | The sound is bit for bit the same |
| **15. Two starts put right** (this one) | Soft stopped notes that spoke late, and rough loud ones from C4 up | Soft stopped notes as quick as in PR 9; the roughness halfway to the real horn or better |
| **16. v0.1.0** (next) | The voice limit, Ableton Live 11, the last look at names that can't change afterwards | Tagged release |

Gaps found in synthkit become small PRs there. What is learned here goes back
to instrument-research.

## Decided

- **Name** French Horn, id `french-horn`, plugin code `Horn`. Permanent once released.
- **Legato by default,** then Mono (every note tongued) and Poly (a section).
- **No sustain pedal and no kit envelope:** the player's breath holds and shapes the note.
- **Hand-stopping is part of the first release,** since there is no hurry.
- **Four versions of PR 13's starts were compared blind, and the last was kept** (listening log).
- **The tables are public; recordings are not included.** No licence chosen yet.
  Iowa's samples have no formal licence: get written confirmation before a
  commercial release.

## Listening log

| Round | The owner heard | What was measured | Change |
|---|---|---|---|
| PR 3 | "Most of it sounds great!" A big change in the attack from B3 to C4; perhaps a quirk of the samples? | Not the samples: the real horn takes 27 ms on B3 and 22 ms on C4 to reach half its level (ff). The model took 7 and 52, because two separately fitted sets of settings met there. Level jumped too: 9 dB at mf, 20 dB at pp | PR 4: one set |
| PR 4 | Approved, no comments on the sound | | |
| PR 5 | "The slurs sound good!" Around F♯4 softer notes don't sound as soft, which makes it a little hard to play; perhaps inherent in the horn? | It is in the recordings: that player's pp rises from 68 dB at C4 to 78 at F♯4 and 84 at C5, while ff rises only 6 dB. From pp to ff is 19 dB at C4 and 9 at C5. The model followed | PR 6: high pp made softer than recorded |
| PR 6 | "That works" | | |
| PR 7 | Vibrato "sounds close", but the technique is with the embouchure. Slides sound like a horn, but one associates them with a trombone | The vibrato was the tube's length and a little loudness, with the lips following. The slide stretched one tube: a trombone's way | PR 8: both made by the lips |
| PR 8 | "Sounds good!" | | |
| PR 9, first version | Stopped notes "aren't that loud but they have the quality of the horn being played loud" as they start; is that expected? | Partly: stopped horn is buzzy even when soft. But at mf a stopped note was as brilliant as an open one at ff, spoke in 56 ms instead of 80, and A2 burst by 33 dB for 0.3 s | Less extra breath below ff, a lighter tongue, none extra on the lowest |
| PR 9 | "That sounds better!" But the voice is very quiet overall | A line at the default Dynamics was at -22 LUFS, peaks -15.5 dBFS (synthkit's Basic: -19 and -8) | PR 10: 8 dB louder |
| PR 10, first version | Could be a little louder still; reverb at 30 %; Bell Away is subtle, and string-model's modelled mics would be better | Bell Away took under 4 dB off the treble at its default, 12.5 at most. A horn's bell differs by 20 dB and more from side to side | 3 dB louder, 30 %, and mics |
| PR 10 | "The mics and their defaults sound great!" Will the ensemble be a synthkit multi? | | PR 11: yes |
| PR 11 | "See if you can get it to run faster without changing the sound" | One horn took 10 % of a core in the browser, eight took over half | PR 12: about twice as fast |
| Blind test 1, after PR 12: 12 pairs, a recording and the model matched in pitch, length and level | Told them apart in 7 of 12 (chance is 6), but in all 5 where they were "fairly sure" (the other 7: 2). What gave it away: the fake was too steady (D4 mf, A♭3 ff), the start (D5 mf, E♭4 ff), the tone (C4 pp) | The real pitch flutters by 1 to 2 cents between 4 and 12 Hz, the model's by 0.2. From C4 to G4 the real horn builds up in about 24 ms at mf and ff, the model in 45 to 53. Real loud notes have 10 dB more from 4 to 8 kHz | PR 13 |
| Blind test 2, first version of PR 13: 12 other notes | 8 of 12, 2 of the 3 "fairly sure". One of those, D2 mf, was spoiled: Iowa's own recording clicks 0.12 s into the note. Nobody mentioned steadiness or tone; what was named each time was the start | After 10 to 20 ms the model's start sagged, its highs by up to 16 dB (C♯5 and up, pp), and then filled in. The real horn's don't | The tongue's buzz lasts longer |
| Blind test 3, second version of PR 13: 12 other notes | 9 of 12, 6 of 7 "fairly sure", and playing it: "some regression. I wonder if the attack ends too soon" | It did: full brightness at 50 ms, then 2 to 3 dB down until 400 ms, where the real horn goes on growing. The pitch at the start had become too tidy (6 to 15 cents of unrest from C4 up; real 16 to 23), and the real horn's puff of air was missing | Settling without the dip, a buzz a little off the note, the puff |
| Blind comparison of four builds, five phrases each: before PR 13, and its three versions | Best: the third version twice (low and strong, fast repeats), the first once (soft and high), all alike twice (fanfare, separate notes). Worst: the second version twice, before PR 13 once | | The third version stays. PR 13 approved |

## Known faults

Found when the docs were checked after PR 13 (`tools/builds.py`, `tools/recordings.py`). None has been heard yet, or asked about.

- **Loud notes from C4 to G4 are still a little noisy at first:** 4 dB more between the harmonics than on the Iowa horn from 30 to 80 ms, 7 to 8 on C4 and
  C♯4 (averages of 8 random starts; PR 15 took off 2.5). At mf the puff is about 12 dB too strong for the first 10 ms.
- **Loud notes below C3 brighten too early,** by 6 to 13 dB between 40 and 120 ms.
- **Five presets can touch the limiter** at full velocity, by up to 1 dB (`--check` warns): most of all *Stopped, Biting*.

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
  mouthpiece's own matrix, give the same wave directly, and stay right while the
  bore changes. PR 2 does this.
- **Slurs.** Crossfading two bores while the lip settings glide, over 40 ms:
  35 of 39 slurs reached their note (13 intervals at pp, mf and ff). F2→C3
  never did, nor D4→F4 at ff. Over 15 ms, 32 did: A3→B♭3 and C3→D3 also fail
  at mf and ff.
- **Slides.** `Tables.h` has slide settings rounded to 0.01 semitone, as
  published. The research's own table was measured before rounding, so its
  pitches differ from `tests/reference/notes.csv` by up to 1 cent.

## Learned in PR 2

- **The lips are the same,** to 2 parts in 10 million, for six notes over 360 ms.
- **The whole horn is as close to the Iowa horn as the research model,** without
  refitting the tone correction. Overtone misfit by range and loudness (medians):
  1.9–4.6 dB, against 2.0–5.1. Against the research model itself, all 129 notes
  are within 1 dB in level, 3 cents and 3 dB rms over the harmonics. About
  0.4 dB of the level is a constant.
- **Steepening makes nearly all the sound above 1 kHz.** Without it, 1–2.5 kHz
  drops by 7–34 dB. Its 80 steps can each run with one sample of look-ahead
  and give the research's result exactly. At half the rate it aliases, and
  with too few steps loud low notes break (a crest at B1 ff moves 51 samples).
- **The bell filter differs by fingering,** by up to 9 dB in the treble: longer
  tubes lose more. A slur has to crossfade these too (PR 5).
- **Cost, one player at 48 kHz:** 25× real time natively, 17× in WebAssembly under
  Node, 28× with SIMD (one cloud core). Nearly all of it is the lips and the
  steepening. The delay is 2.8 ms.
- **"Attack" as time from 3 to 70 % of the level can mislead.** On some notes the
  tongue's buzz carries the level to about 70 %, where it pauses, so a trace of
  difference moves the figure by 6–14 periods. Compare the whole build-up.
- **Notes end with a short burst of noise up to 6 kHz,** in both models. The
  research never looked at releases. Fixed in PR 3.

## Learned in PR 3

- **How the real horn's notes end** (96 Iowa notes): from −3 to −20 dB in 52–91 ms
  (medians by range and loudness), then 15 dB more in about 25 ms. The highs never
  rise by more than about 2 dB on the way.
- **The burst came from lips left pressed together** when the breath stopped: they
  snapped shut on a ringing tube, and soft notes' highs jumped by 27 dB. Now the
  lips relax with the breath and narrow to half. A release of 0.2 s fades
  in about 50 ms, 0.3 s in about 70 ms. Below 0.1 s the burst comes back on soft notes.
- **Expression doesn't break notes.** From breathed to hard-tongued attacks, and moving
  between pp, mf and ff while sounding, all 43 notes hold their pitch.
- **Tuning by scaling the whole bore,** lips and all, keeps every note tried in tune
  over ±2 semitones when set at the start. At ±4, two low-harmonic notes (C♯4,
  D♯4) drop to another resonance. Bending down 2 semitones *while sounding*,
  three low notes measured an octave or more low: unknown yet whether that is real or the
  measurement (a gliding low pitch over 80 ms). For PR 7.
- **Settling and grain** match the research: +5 cents at 200 ms with the full
  settling, about 2–4 cents of grain with the default, varying by chance from note to note.
- **Filters are shared by the whole process.** Each part of a multi used to build its
  own, which made the first note take 535 ms in the browser; now 160 ms.
- **Browser speed** (Chromium, one cloud core): one player 11× real time, eight at ff
  2.2×. Eight at ff also push the limiter by 2 dB. For PR 12.

## Learned in PR 4

- **One smooth set of settings plays the whole range.** Just blending the two old sets
  between D3 and G♯4 already sounded every note; `tools/fit_range.py` then fitted ten points
  per setting to the Iowa horn (`tests/reference/targets.csv`).
- **It is nearer the real horn everywhere, not just at the join.** Every note is within
  2.2 dB of its level and 11 % of its brightness at pp, mf and ff. Before, B3 at mf was 8 dB too loud and
  ff was up to 20 % too dull. From note to note the level varies by about 1 dB rms around the
  trend, as much as the real player's.
- **The gaps are guesses:** Iowa has no pp from C2 to B3 and no mf from C3 to B3, so the targets
  run straight across.
- **What steps are left** (up to 3 dB, and attacks up to 1.65 times as long) come where the
  fingering moves to another harmonic: F2 to F♯2, C3 to C♯3.
- **Pitch no longer drifts with loudness.** Left alone, notes would be up to 22 cents sharp at pp
  and 13 flat at ff. `kDrift` cancels it, as a player would.
- **Attacks between E♭3 and B3 are gentler:** at ff they now take about as long as the real horn's.
- **PR 3's low notes "an octave low" when bent down** were the measurement, on F2: there is nothing
  between its harmonics. B1 at ff does get rough 2 semitones down. For PR 7.
- The research's settings live on in `tests/research_rules.h`, to keep holding the engine to
  `tests/reference/notes.csv`.

## Learned in PR 5

- **Every slur up to an octave lands,** 2,628 of them (pp, mf, ff), at 20 and 40 ms; so did every leap
  of 13 to 24 semitones. `tools/slurs.py` tries them all.
- **The tube and the lips' settings alone aren't enough.** Moving only those, 12 % missed
  (most of them up, at ff) and the rest left a hole of 17 to 19 dB for 150 ms. The lips have to keep
  vibrating towards the new note: a buzz at its pitch just as the change is done. Arrival is now 50 ms
  and the hole 7.5 dB (medians).
- **How strong the buzz is matters.** Too weak misses; too strong flares like an accent. Low and
  loud notes need more, high soft ones less (`slur` in `tools/range.json`). At 0.7 of the strength
  first tried, the highs rise 1.4 to 2.2 dB at a slur (median) instead of 4 to 5. Leaps into the lowest notes at pp keep
  the full strength, and flare more.
- **Slower is not smoother.** Past 40 ms the lips linger between the notes and the hole deepens
  (11 dB at 60 ms), so the control stops there.
- **Notes can slip after they have arrived,** to the harmonic below or to two at once: 5 or so in 750
  random lines. The player now listens (`Ear`) and buzzes towards the note again. In 2,000 lines it did
  so in 13, and none ended on a wrong note. It never fired on 644 of 645 tongued notes.
- **No recording of a slurred horn has been compared.** The size of the hole and the flare are judged
  against tongued notes only. *Sources to obtain* in instrument-research lists slurs.
- **Glide** still slides from the old fingering's pitch and stops at 4 semitones: PR 7.

## Learned in PR 6

- **High pp is ours, not Iowa's.** From D4 up the pp targets are held at 16 dB below ff, easing to about 10 at
  F5 (`RANGE` in `tools/fit_range.py`), and are a little duller to go with it. mf and ff are still as recorded,
  so the horn still gets about 8 dB louder from C4 to C5.
- **What came out:** F♯4 at pp is 73 dB instead of 77, C5 79 instead of 84. From pp to ff: 17 dB at F♯4, 15 at
  C5, 11 at F5.
- **Soft and steady is harder than soft.** The first fit got pp a little lower still, by holding the lips
  at the edge of sounding. With settling and wander on, 58 of 1,088 soft high notes then swung by more than 4 dB, some
  by 12. The fit now also plays every note with the lips 50 and 100 cents tighter, and it must hold there.
  Afterwards none did.
- **Fit with the player's unsteadiness in mind, and test with it on.** Every earlier check of pp had it off.

## Learned in PR 7

- **A tube can be stretched a long way.** Every fingering plays cleanly up to 3 semitones off, and nearly all
  do an octave off (13 of 186 break, all downward). So bends, scales and vibrato just tune the tube.
- **Past 3.5 semitones the horn takes a nearer fingering without a seam:** the new tube is blown along unheard for
  50 ms until it rings, then takes over in 50 to 100 ms. Over 130 glides the highs rose by a median 0.8 dB
  (0.6 with no change at all); on some low notes it is more, over 6 dB in about one glide in eight.
- **All 390 bends and glides of 0.3 or 1 s, 2 to 12 semitones, arrive.** At 1 s they stay within 16 cents of
  the path. An octave in 0.3 s lags more and can thin out on the lowest notes; anything wide in under 0.1 s dips
  like a slur.
- **Stretched tubes were up to 13 cents out** (90 % of notes, 3 semitones off). `kPull` in `Range.h` corrects it: now
  6, and 4 at 2 semitones.
- **Vibrato** is the tube's length plus a little loudness (about 0.6 dB either way at 25 cents), with rate and depth not
  quite regular. It is a design, not a measurement: no recording of a horn's vibrato has been compared. Off by default, as
  orchestral players mostly play; aftertouch adds it.
- **PR 3's and PR 6's rough low bends** (B1 at ff, 2 semitones down) don't show in the stretch trials.

## Learned in PR 8

- **The lips can make the vibrato by themselves.** The tube stays as it is. Per cent of their tension the pitch moves by 0.15 cents (C5)
  to 0.31 (F2), nearly in proportion on every note; `kLean` in `Range.h` holds it. It holds to 200 cents of tension, 150 from C♯5 up, which
  is about 30 cents of pitch up there and 50 low down. Beyond it notes break, so the depth stops there.
- **Tension alone pumps the loudness,** by about 2 dB either way for 20 cents. Tightening has to take some of the lip out of
  motion too (`kLighter`): then it is about 1 dB, up to 4 on the top notes. Mostly the sound is darkest when the pitch is highest.
  PR 7's was loudest there.
- **No recording of a horn's vibrato has been compared.** A search found no measurement of one either.
- **A glissando is a run of natural notes.** Players tighten the embouchure and blow harder, flicking the valves or not
  (Berv, quoted on hornmatters.com). In the model, tightening alone chokes the note: each harmonic needs lips of its own.
  So `Glissando` picks the notes, on the F side with the last note's fingering, and each step is a slur from PR 5. A short glide skips some.
- **Between neighbours there is nothing to run through,** so Glide is just a slur there.
- **Every glide between two notes up to two octaves apart arrives** in tune, 13,176 of them (pp, mf, ff; 0.1, 0.3 and 1 s),
  with at worst a 22 dB hole at a step, as in slurs. Random playing left no note sounding (160 passages).
- **The pitch wheel still stretches the tube,** as PR 7 has it. A real player bends a note this far only by hand or half-valve.

## Learned in PR 9

- **The bore model stops right.** With the hand where Ebihara & Yoshikawa put it (JASA 133:3094, 2013: 15 cm in, a 6 mm hole), the F side's
  stopped resonances are 98, 144, 187, 234, 279, 327, 374 and 420 Hz; they give 95, 141, 185, 231, 277, 322, 366 and 411. Nothing was fitted.
  Stopped notes come out 1.1 to 1.3 semitones up on the F side from the 4th harmonic on, 1.4 to 1.8 on the B♭ side: why players stop on the F side.
- **The metallic edge comes by itself, if the player blows hard enough.** This plan expected it not to. With the open horn's settings a stopped note
  is dull. With twice the breath and lips twice as far apart (at ff; 1.7 times at mf and 1.4 at pp, by judgement, and not below A♯2), the mouthpiece pressure at ff climbs by 34 to 39 MPa/s (medians, middle and high notes; they measured
  about 40), the wave steepens into a shock on the way, and the harmonics run to 16 kHz.
- **One round hole whistles at 7 kHz.** Ten uneven 2 mm gaps, as between fingers, leave the resonances alone, don't whistle, and give a peak near
  3 kHz with a dip near 2: both are in Meyer's measured stopped F4.
- **What is judgement:** how loud a stopped note is (the gaps' total size, +9 dB), and how much a half-stopping hand swallows
  the highs (`kHalfTone`; the bore model lets them straight past). No recording was found: neither Iowa nor VSCO has stopped notes.
- **Every stopped note has its own fingering** (`tools/hand.py`), so the key you play is the pitch you hear. The horn goes over to it as the hand passes 75 %.
- **B1 to E2 don't stop.** Up to C♯2 they don't sound, and D2 and E2 aren't reliable. The hand goes only halfway there.
- **Half-stopped, F♯3 to B3 fell off their resonance at ff.** Easing off made it worse; lips 100 cents tighter cured it.
- **Opening the bell flares,** by 8 dB (median), up to 17, unless the player eases off first. Now 1 dB. Slurs from stopped to open can still flare by up to 8 dB.
- **Of 3,492 slurs, glides and bends with the hand in, 7 missed,** mostly to or from F5. `tests/model_test.cpp` has a smaller set, and
  `tools/slurs.py hand=1` tries all the slurs (after PR 13: 3 to 5 of 2,196 miss for each way of using the hand).
- **Start-up** would have tripled with the filters for two more hands (49 to 146 ms); writing out the filter design's arithmetic brought it to 77.
- **Stopped attacks** need 0.6 of the open tongue to speak as gently. Low stopped notes slip with lips even 60 cents tighter, and burst if overblown.

## Learned in PR 10

- **Level.** The dry default line is now at -14 LUFS, 8 dB up; ff rises by 5.5 (2.5 less, or one loud note would clip), so pp to ff is 13 LU
  instead of 16. Stopped notes got 3 dB more on top and half-stopped 2. Sounding voices give way by 2 dB for every doubling, as eight players at ff would push
  the limiter hard. Four at full force still reach it (under 4 dB).
- **Microphones instead of a tone control** (`Mics.h`, after 10d6/string-model's, with the same angles). The first version turned the bell away with one
  gentle shelf, and its 12 dB came from the oboe's section of Pätynen & Lokki, not the horn's: a mistake. Now each of a pair of mics hears
  the bell from its own direction, distance and time.
- **The bell as a cap on a sphere gives the measured beam** (`tools/mics.py`): directivity index 4.7, 8.6 and 13.4 dB at 500 Hz, 1 and 3 kHz; Meyer measured
  4.5, 7.5 and 13.6 on a horn (*Acoustics and the Performance of Music*, 4.2.4), a beam about 60 degrees wide at 1 kHz (68 here) and almost 20 dB between
  front and back near 1.7 kHz (24 here). Above 3 kHz a cap spreads again and a real bell doesn't, so there the pattern goes on narrowing by a rule of thumb.
- **The room hears the bell from every side at once,** which is the horn as the model has always sounded. At about 50 degrees off its axis the direct
  sound is nearly the same, so the default place (the player's right, 1.5 m) keeps the approved tone. Where Iowa's microphone stood isn't documented.
- **Second round of level:** another 3 dB, so a default line is at -11.5 LUFS with the room at 30 %. Mics are matched in level wherever they stand.
- **Open data for later:** TU Berlin's directivity database has a horn (CC BY-SA 4.0, SOFA files); it can't be reached from here.
- **`dsp::Reverb::Settings`:** give every field, as API.md's example does. With only some set, the room was silent (which one was to blame wasn't looked into).
- **Scenarios that check a note's end turn the room off,** and so must `stress.py` (`room.on=0`).

## Learned in PR 11

- **Ensembles are multis:** each player is a whole part with its own lips, seat and mics, in the shared room, and zones hand out a chord
  (highest, rest, lowest). Poly stays for chords on one set of mics.
- **Four copies of a part were one horn, four times as loud** (they differed by -46 dB). `player` picks a person and `player.loose` says how far
  that person's tuning, strength, vibrato and timing differ. At 50 %, four players on C4 were up to 6.5 cents and 17 ms apart, and uncorrelated.
  The sizes are judgement. At 0 (the default) nothing changes: PR 10's renders come out bit for bit the same.
- **A late player must start on its own sample.** Rounded to a control block, an ensemble's loudness depended on the host's buffer by up to 7 dB,
  since the players' phases met differently. `Player::render` now splits its block there. `--check` caught it.
- **Omnis a metre apart hardly place a seat** left or right by level (1 to 3 dB), so the ensembles also pan their parts.
- **Keyswitches** (C1 to G1) set controls, so the page shows what they did.
- **`links` is in `synth.json`:** its order is permanent once released.
- **The kit's reverb is about 1.4 dB louder at 96 kHz** than at 48, dry levels being equal. For synthkit.

## Learned in PR 12

- **Where the time went** (ns per output sample at 48 kHz, one horn): lips 305, steepening about 430, the note's drift 76, filters 110. Now about 190, 110, 25 and 105.
- **What did it:** `Simd.h`, by hand, for the steepening (the compiler had left it one sample at a time, with branches) and the resonances; one pass over the
  resonances instead of two; the lips' contact from a table (`SoftGap`) instead of three `exp` and two `log1p` a step; the settling as running products;
  no copying of the wave between the 80 steps; a short way through when there is one tube.
- **The sound is the same.** The first half of this left 18 of 19 test renders bit for bit as they were. The table and series then differ by -124 dB or less in every dry
  render. With the kit's reverb it is -94 or less: its FFT works in single precision, and that is its own rounding.
- **The room rests** once nobody plays and it has rung out. It drifts slowly by design, so after a long silence its tail takes up the drift at another point.
- **WebAssembly SIMD is on:** the page needs Chrome, Edge, Firefox, or Safari from 16.4.
- **A build without a build type is not optimised** and about five times slower: `CMakeLists.txt` now defaults to Release. CI always was.
- **Benchmark long clips.** `bench-web.cjs` counts starting up (about 0.2 s), which hid half the gain on 4 s scenarios.
- **Not done, as it would change the sound:** fewer steepening steps, a lower inner rate, fewer resonances.

## Learned in PR 13

All 96 Iowa notes were measured against the same notes from the model (medians by range and loudness).

- **The pitch never moved between 4 and 12 Hz.** Wander was slower than that and grain faster, and nothing lay between. A
  third movement, a new value 14 times a second, brings the flutter to 1.2 to 1.6 cents from C3 up (real: 1.1 to 1.9) and 2.3 to 5.9
  below (2.9 to 4.2). It is part of Wander, where 1 is now the real horn.
- **Wander overdid the loudness on low notes.** It moved the lips' tension alone, by the same amount everywhere, and the sound swelled
  and faded with it. Now it goes by each note's `kLean` and takes less of the lips as they tighten, as the vibrato
  does. Held notes swing by a median 0.6 dB instead of 2.9 (`tools/builds.py unrest`). Above 3 notes break, so the control stops there (it was 6).
- **The tongue's buzz has to last until the bell answers.** A sound takes about 20 ms to the bell and back (F horn), but above C4 the buzz was over
  in 8 to 14 ms. In between, nothing held the lips and the start sagged. Now it lasts 1.4 to 2.1 times as long up there and is 1.3 to 3 times as strong.
  It was at first too long and too exact: closer in level and brightness over 80 ms, yet easier to tell from a real horn. A start has to be
  judged by its pitch, its noise and the next 400 ms too.
- **Starts have a puff of air.** For the first 20 to 40 ms the Iowa horn has about 10 dB more noise between its harmonics than later (C4 and up, pp and mf; at ff
  only 3 to 7).
- **Nobody buzzes exactly the note.** The tongue's buzz is off by a random amount, about 40 cents rms at the default Variation. Missing with the lips' tension
  instead sounded as real, but sharp misses spoke up to 40 ms late.
- **Settling dimmed the sound.** Its sharp part (to 0.4 s) tightened the lips without taking less of them, so the highs sank by 2 to 3 dB.
- **Measure from the key as well.** Lining notes up by their start hides how late they speak. From the key to 3 dB below its level a note now takes 40 to 50 ms at velocity 64 and up,
  and 83 at 40 (before PR 13: 70 to 80, and 110).
- **Slurs keep their own length of buzz** (`slurPeriods`), so they sound as they did. Stopped notes get a lighter tongue and slower breath, to start
  about as gently as in PR 9.
- **Breath noise** is made at the lips by the flow squared, dark (three low-passes at 500 Hz), and brightened by the steepening like the rest. That
  one rule fits the noise between the harmonics from 0.5 to 8 kHz to about 5 dB at mf and ff, over the whole range. With the
  noise added after the steepening it did not fit both.
- **Most of what the recordings have above 4 kHz in soft notes is the recorder.** At pp there is -95 to -100 dBFS from 8 to 15 kHz in every
  range, however loud the note itself (16 bits), so soft notes can't say how much air there is up there. At ff it is -76 to -92: loud ones can.
- **The open bell's tone correction goes on above 4 kHz** now: 14 dB more at 6 kHz, 17 at 9. At ff 4 to 8 kHz is within 1 to 5 dB of the real
  horn (it was 8 to 12 under); above that up to 5 under (it was 20). More would make mf too bright. The half-stopped and stopped bells are as they were.
- **`tests/room.json` allows 2.5 dB more peak.** The room answers steady notes differently a few cents apart. Over 12 tunings the peaks and
  levels are as before.
- **A test can be the thing that's wrong.** With the hand in, `slurs.py` first called 282 of 2,196 slurs missed. It also failed 19 of 111 held notes, which can't
  miss: it looked closer around each low harmonic than 0.28 s of sound can show.

## Learned in PR 15

- **Soft stopped notes were late because PR 13 slowed the breath of every stopped note,** to keep them from starting hard. At pp they never did. The
  slowing now grows from nothing at pp to all of it at mf: 100 ms from the key instead of 164, and mf and ff as before.
- **The noise in loud starts was not air.** With Breath, Grain and Variation at 0 most of it was still there; with Settling at 0 it went. A loud note that
  starts well off its pitch beats against the echo from the bell, about 40 times a second, for up to 0.2 s. So at ff, from C4 up, notes now start half as
  flat as before and the tongue's worst misses are left out. What is usual stays: too tidy is worse (blind test 3).
- **One random start can mislead.** The fault was first put at 14 to 19 dB. That was one draw: over 8 it is 6, and 10 to 12 on C4 and C♯4. `player=0` to `7`
  gives `tools/recordings.py` another draw.
- **The same change below C4 made notes brighten 3 dB sooner,** where they already do so too soon. It fades in from A3 to C4.
