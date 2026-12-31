"""
Makes blind listening tests of the horn, each one HTML page to open in a browser.

  python3 tools/listen.py real ../instrument-research OUT.html "NAME" [note ...]          the Iowa horn or the synth? Notes as dynamic:midi, such as pp:60 mf:41 ff:63.
                                                                                            Without any, 12 at random that no test has used yet
  python3 tools/listen.py versions ../instrument-research OUT.html "QUESTION" label=BUILD ...   two to four builds playing five phrases: best and worst?

The page maker is tools/evaluation/blind_test in instrument-research. A `real` page has Iowa's recordings inside, which have no formal
licence: send it to the listener, but never commit or publish it. BUILD is a horn_render; `real` uses build/horn_render. Needs numpy, scipy, soundfile.

Notes used so far are in USED: use others, as the listener has heard those, and add yours. Results go in the listening log in docs/PLAN.md.
"""
import os, random, sys
import numpy as np
import recordings as R

USED = {"pp": [60, 61, 62, 64, 66, 67, 69, 71, 73], "mf": [38, 40, 41, 43, 45, 46, 60, 62, 64, 65, 67, 69, 71, 72, 74], "ff": [47, 48, 50, 53, 55, 56, 58, 61, 63, 66, 68, 69]}
LOUD = {"pp": "soft", "mf": "medium loud", "ff": "loud"}; SR = R.SR


def pitch(x, f0):
    """Hz, from the correlation some periods away."""
    n = len(x); X = np.fft.irfft(np.abs(np.fft.rfft(x * np.hanning(n), 2 * n)) ** 2)[:n]; k = 8 if f0 > 100 else 5; c = int(k * SR / f0); r = int(c * .03) + 2; i = c - r + np.argmax(X[c - r:c + r]); a, b, d = X[i - 1:i + 2]
    return k * SR / (i + .5 * (a - d) / (a - 2 * b + d))


def edges(x):
    """Where the note passes 10 dB below its level, at both ends."""
    e = R.level(x, .02); m = np.median(e[int(.35 * len(x)):int(.7 * len(x))]); on = e > .3 * m; return int(np.argmax(on)), len(x) - 1 - int(np.argmax(on[::-1]))


def pair(note):
    """The recording and the synth, in step: same pitch, start and length."""
    d, m, f0, x, name = note; on, off = edges(x); lead = int(.35 * SR); real = np.concatenate([np.zeros(max(lead - on, 0)), x[max(on - lead, 0):off + int(.12 * SR)]]); mid = lambda z: z[lead + int(.3 * (off - on)):lead + int(.75 * (off - on))]
    f = pitch(mid(real), f0); hold = (off - on) / SR; bend = 12 * np.log2(f / 440) + 69 - m; best = None
    for _ in range(9):      # its pitch and length both drift a little by chance: try until they fit
        y = R.render(os.path.join(R.ROOT, "build", "horn_render"), [{"t": .8, "on": m, "vel": 64}, {"t": .8 + hold, "off": m}], {**R.DRY, "dynamics": R.DYNAMICS[d], "dynamics.vel": 0, "attack.vel": 0, "sk.pitch": float(np.clip(bend, -12, 12))}, hold + 2.1)
        a, b = edges(y); z = y[a - lead:a - lead + len(real)]; z = np.pad(z, (0, len(real) - len(z))); miss = 12 * np.log2(f / pitch(mid(z), f)); bad = abs(miss) + abs((off - on) - (b - a)) / SR
        if best is None or bad < best[0]: best = (bad, z, miss)
        hold += float(np.clip(((off - on) - (b - a)) / SR, -.3, .3)); bend += .7 * miss
    print("%s %-4s %.1f s, %.1f Hz, pitch matched within %.0f cents" % (d, name, len(real) / SR, f, abs(100 * best[2]) + .5)); return real, best[1]


def phrase(notes, vel, gap):
    t = .1; e = []
    for i, (n, d) in enumerate(notes): e += [{"t": round(t, 3), "on": n, "vel": vel[i % len(vel)]}, {"t": round(t + d - gap, 3), "off": n}]; t += d
    return e, t + 1.2


PHRASES = [("Separate notes, medium loud", phrase([(60, .7), (64, .7), (67, .7), (65, .7), (62, .7), (60, 1.3)], [70, 64, 75, 66, 62, 68], .1)),
           ("Fast repeated notes", phrase([(67, .18), (67, .18), (67, .36), (65, .18), (65, .18), (65, .36), (64, .18), (65, .18), (67, .18), (69, .18), (67, 1.1)], [85, 70, 95, 85, 70, 90, 75, 80, 85, 92, 90], .05)),
           ("Loud fanfare", phrase([(53, .45), (60, .3), (60, .15), (65, .9), (60, .3), (65, .3), (69, 1.5)], [112, 105, 100, 118, 105, 110, 120], .05)),
           ("Soft and high", phrase([(69, .9), (72, .9), (71, .6), (67, .6), (69, 1.5)], [35, 40, 34, 30, 36], .12)),
           ("Low and strong", phrase([(41, .8), (48, .8), (46, .5), (43, .5), (41, 1.5)], [100, 105, 95, 95, 102], .1))]


def main():
    a = sys.argv[1:]
    if len(a) < 4 or a[0] not in ("real", "versions"): raise SystemExit(__doc__)
    sys.path.insert(0, os.path.join(a[1], "tools", "evaluation", "blind_test")); import blind_test as B
    if a[0] == "versions":
        builds = dict(q.rsplit("=", 1) for q in a[4:]); T = []
        for name, (events, length) in PHRASES: T.append((name, dict(zip(builds, B.match([R.render(b, events, {}, length) for b in builds.values()], SR, -20))), SR))
        B.versions(a[2], a[3], a[3], {k: k for k in builds}, T); return
    notes = {(r[0], r[1]): r for r in R.recorded(a[1]) if r[1] >= R.RANGES[0][0]}; want = [(q.split(":")[0], int(q.split(":")[1])) for q in a[4:]]
    if not want: want = [q for d in LOUD for q in random.sample([k for k in notes if k[0] == d and k[1] not in USED[d]], 4)]; print("notes:", " ".join("%s:%d" % q for q in want), "(add them to USED)")
    T = []
    for q in want:
        if q not in notes: raise SystemExit("Iowa has no %s:%d" % q)
        if q[1] in USED[q[0]]: print("%s:%d has been used before" % q)
        real, synth = B.match(pair(notes[q]), SR); T.append((notes[q][4].replace("b", "♭") + ", " + LOUD[q[0]], real, synth, SR))
    B.pairs(a[2], a[3], "French horn", T)


if __name__ == "__main__": main()
