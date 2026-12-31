"""
Tries every slur up to an octave, at pp, mf and ff, on the built horn: does it arrive, how soon, how deep is the hole in
between, and how much do the highs flare. The buzz for slurs ("slur" in range.json) was set with this.

Usage (needs numpy, scipy and a build):
  python3 tools/slurs.py [seconds ...]                     how long the slur takes; default .02
  python3 tools/slurs.py hand=1 [after=0] [seconds ...]    the same with the hand in the bell (.6 half-stopped, 1 stopped), and where it moves with the slur

This plays the model alone (horn_probe). A miss here may still land in the synth, where chance differs.
"""
import os, sys
from collections import Counter
from multiprocessing import Pool
import numpy as np
from scipy.signal import butter, sosfiltfilt
import fit_range as F

SR = F.SR; HIGHS = butter(4, 1500, "high", fs=SR, output="sos"); AT = .6     # s: when horn_probe slurs, in 1.3
name = lambda m: "C Db D Eb E F Gb G Ab A Bb B".split()[m % 12] + str(m // 12 - 1)


def judge(x, a, b):
    """Arrived?, ms until the wanted harmonics have their share, deepest hole (dB), highest rise above 1.5 kHz (dB)."""
    hz = F.hz(b); s = x[int(1.0 * SR):int(1.28 * SR)]; n = 1 << 16; A = np.abs(np.fft.rfft(s * np.hanning(len(s)), n)); w = SR / n; k = np.arange(1, 25) * hz; k = k[k < 5000]
    near = lambda q: max(.015 * q, 7)     # Hz: 0.28 s can't tell any finer
    share = sum((A[int((q - near(q)) / w):int((q + near(q)) / w) + 1] ** 2).sum() for q in k) / (A[int(30 / w):int(5000 / w)] ** 2).sum(); ok = share > .85 and abs(1200 * np.log2(F.pitch(s, hz) / hz)) < 40
    L = int(max(.03, 3.5 / hz) * SR); h = np.hanning(L); E = np.exp(-2j * np.pi * np.outer(k[:12], np.arange(L)) / SR) * h; got = lambda i: np.linalg.norm(E @ x[i:i + L]); part = lambda i: got(i) / (np.linalg.norm(x[i:i + L] * h) + 1e-12)
    i0 = int(1.05 * SR); g0, p0 = got(i0), part(i0); when = next((1000 * (i + L / 2) / SR - 1000 * AT for i in range(int((AT - .04) * SR), SR, int(.005 * SR)) if got(i) > .8 * g0 and part(i) > .8 * p0), np.nan)
    e = F.envelope(x, max(12, 1500 / hz)); hole = 20 * np.log10(e[int(AT * SR):int(.8 * SR)].min() / min(e[int(.5 * SR)], e[int(1.1 * SR)]))
    z = F.envelope(sosfiltfilt(HIGHS, x), max(8, 1200 / min(F.hz(a), hz))); flare = 20 * np.log10(z[int(AT * SR):int(.8 * SR)].max() / max(np.median(z[int(.45 * SR):int(.57 * SR)]), np.median(z[int(1.0 * SR):int(1.25 * SR)])))
    return ok, when, hole, flare


def some(jobs): return [(j, *judge(x, j[0], j[1])) for j, x in zip(jobs, F.play(["S %d %d %g %g %g %g" % j for j in jobs], 1.3))]


if __name__ == "__main__":
    given = dict(q.split("=") for q in sys.argv[1:] if "=" in q); hand = float(given.get("hand", 0)); after = float(given.get("after", hand)); notes = [m for m in F.NOTES if m >= 41 or not hand + after]     # below F2 the bell only half closes
    for seconds in [float(v) for v in sys.argv[1:] if "=" not in v] or [.02]:
        J = [(a, b, l, seconds, hand, after) for a in notes for b in notes if 0 < abs(a - b) <= 12 for l in range(3)]
        with Pool(os.cpu_count()) as P: R = [r for q in P.imap(some, [J[i:i + 20] for i in range(0, len(J), 20)]) for r in q]
        bad = [r[0] for r in R if not r[1]]; w, h, f = (np.array([r[i] for r in R if r[1]]) for i in (2, 3, 4))
        print("%.0f ms: %d of %d miss | arrives in %.0f ms (90 %%: %.0f) | hole %.1f dB (worst 5 %%: %.1f) | highs %+.1f dB (90 %%: %+.1f)" % (1000 * seconds, len(bad), len(R), np.nanmedian(w), np.nanpercentile(w, 90), np.median(h), np.percentile(h, 5), np.median(f), np.percentile(f, 90)))
        if bad: print("   ", [(name(a), name(b), F.LOUD[l]) for a, b, l, *_ in bad][:20])
