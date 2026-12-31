"""
Generates src/model/Hand.h: every note's bore with the player's hand further into the bell than in Tables.h.

  half      the hand nearly fills the bell. The open note's own fingering: its resonances sink by about a semitone.
  stopped   the hand closes it 15 cm in, as in Ebihara & Yoshikawa's model of a stopped horn (JASA 133:3094, 2013). Theirs
            leaves one hole, 6 mm across and 25 mm long, which whistles near 7 kHz. This one leaves ten thin, uneven gaps, as
            fingers do: the same resonances, no whistle, and a peak near 3 kHz as measured stopped notes have. Fingered on the F side, where the resonance above the
            open one ends up about a semitone over it.

It uses the research model's bore, like tools/tables.py, and needs the same checkout:
  python3 tools/hand.py ../instrument-research [--check]      about 7 minutes on two cores
"""
import os, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tables as T                       # first: it sets the threads
from multiprocessing import Pool
import numpy as np

FILE = "src/model/Hand.h"
OPEN = dict(y=.13, length=.26, free=.70)                 # tables.py's: the research's fitted hand
HALF = dict(y=.13, length=.26, free=.18)                 # the same hand, filling 82 % of the bell's area
STOP = dict(y=.152, leak_l=.040, leaks=[(2.1e-3, l) for l in np.linspace(.010, .050, 10)])      # gaps: across, long (m)
BELL_HZ = T.BELL_HZ + [7000., 7500., 8000., 8500., 9000., 9500., 10000., 11000., 12000.]


def bores(W, hand):
    """Give the research's bore this hand. Its own functions then do the rest."""
    hb = W.hb
    if not hasattr(hb, "plain"): hb.plain, hb.chained = hb.segments, hb.chain
    def segments(side, m, bell="open", mouthpiece=True, hand=None):
        if "leaks" not in STATE: return hb.plain(side, m, "hand", mouthpiece, STATE)
        x, d = hb.profile(side, m); y = x[-1] - x; a, b = STATE["y"], STATE["y"] - STATE["leak_l"]
        cut = lambda keep: [(x[i + 1] - x[i], d[i], d[i + 1]) for i in range(len(x) - 1) if keep(i) and x[i + 1] > x[i]]
        at = lambda q: float(np.interp(-q, -y, d)); i, j = np.searchsorted(-y, -a), np.searchsorted(-y, -b)      # the tube to the hand, the leak, the bell outside
        segs = cut(lambda k: k + 1 < i) + [(y[i - 1] - a, d[i - 1], at(a)), (a - b, STATE["leaks"], None), (b - y[j], at(b), d[j])] + cut(lambda k: k >= j)
        return (hb.MOUTHPIECE if mouthpiece else []) + segs, d[-1] / 2
    def chain(f, segs, A):
        """The research's, but for the leaks: tubes side by side, so their admittances add."""
        at = [i for i, q in enumerate(segs) if q[2] is None]
        if not at: return hb.chained(f, segs, A)
        i = at[0]; Y = np.zeros((4, len(f)), complex)
        for across, long in segs[i][1]: a, b, c, d = hb.cone(f, long + .6 * across, across, across, A); Y += np.array([d / b, (b * c - a * d) / b, -1 / b, a / b])
        leaks = -Y[3] / Y[2], -1 / Y[2], (Y[1] * Y[2] - Y[0] * Y[3]) / Y[2], -Y[0] / Y[2]
        times = lambda P, Q: [P[0] * Q[0] + P[1] * Q[2], P[0] * Q[1] + P[1] * Q[3], P[2] * Q[0] + P[3] * Q[2], P[2] * Q[1] + P[3] * Q[3]]
        return times(times(hb.chained(f, segs[:i], A), leaks), hb.chained(f, segs[i + 1:], A))
    STATE = hand; hb.segments, hb.chain = segments, chain


def tube(W, side, semitones):
    """Lengthen that side by the valves and slide, as horn_lip3.init does. Returns the lengths to put back."""
    hb = W.hb; was = hb.L_F, hb.L_BFLAT; x = W.L.st.A["c"] / (2 * hb.F_NOM[side]) * (2 ** (semitones / 12) - 1)
    if side == "F": hb.L_F += x
    else: hb.L_BFLAT += x
    return was


def resonances(W, side, semitones, f=np.arange(15, 1100, .5)):
    hb = W.hb; was = tube(W, side, semitones)
    p = [q[0] for q in hb.peaks(f, hb.impedance(f, side, W.L.st.M, "hand", W.L.st.A)[0], 1090, .1)]
    hb.L_F, hb.L_BFLAT = was; return np.array(p)


def bore(W, side, semitones, near):
    L = W.L; key = f"{side}+{semitones:.4f}"; L.init((key,)); G = L._G[key]; k = int(np.argmin(np.abs(np.log(np.array(G["fn"]) / near))))
    hb = W.hb; was = tube(W, side, semitones); g = np.array(BELL_HZ); m = L.st.M; A = L.st.A       # the way out, higher than the research takes it
    segs, rad = hb.segments(side, m, "hand", mouthpiece=False); a, b, c, d = hb.chain(g, segs, A); zr = hb.z_rad(g, rad, A); Z0 = A["rho"] * A["c"] / (np.pi * (hb.D_MIN / 2) ** 2)
    out = 2j * np.pi * g * A["rho"] / (4 * np.pi * 1.5) / ((a * zr + b + Z0 * (c * zr + d)) / 2) * np.exp(2j * np.pi * g * sum(s[0] for s in segs) / A["c"])
    hb.L_F, hb.L_BFLAT = was
    return dict(hz=float(G["fn"][k]), harmonic=k + 1, steepen=float(G["K"]), bell=out, modes=[(float(s.real), float(s.imag), float(q.real), float(q.imag)) for s, q in zip(G["S"], G["C"])])


def note(job):
    path, midi, trim = job; W = T.research(path); side, k, valves = W.FULL[midi]
    bores(W, OPEN); want = resonances(W, side, valves + trim)[k - 1]
    bores(W, HALF); near = resonances(W, side, valves + trim)[k - 1]; half = bore(W, side, valves + trim, near); half.update(midi=midi, side=side, valves=valves, trim=trim)
    # Stopped: the fewest valves that need little of the slide.
    bores(W, STOP); best = None
    for v in range(7):
        p = resonances(W, "F", v); off = 12 * np.log2(p / want); i = int(np.argmin(np.abs(off)))
        if i < 1: continue                                # the lowest is no note
        if best is None or abs(off[i]) < abs(best[1]) - .15: best = v, off[i], p[i]
        if abs(best[1]) < .45: break
    v, slide, _ = best
    for _ in range(4):
        p = resonances(W, "F", v + slide, np.arange(max(15, want * .85), want * 1.18, .05)); slide += 12 * np.log2(p[np.argmin(np.abs(np.log(p / want)))] / want)
    stop = bore(W, "F", v + slide, want); stop.update(midi=midi, side="F", valves=v, trim=float(slide))
    return half, stop


def table(name, B):
    g = lambda x: "%.9g" % x; o = [f"inline constexpr Bore {name}[{len(B)}] = {{"]
    for b in B:
        if len(b["modes"]) > T.MAX_MODES: sys.exit("raise MAX_MODES")
        o += [f"  {{{b['midi']}, {'true' if b['side'] == 'Bb' else 'false'}, {b['harmonic']}, {b['valves']}, {g(b['trim'])}, {g(b['hz'])}, {g(b['steepen'])}, {len(b['modes'])}, {{"]
        o += ["    {" + ", ".join(g(x) for x in m) + "}," for m in b["modes"]] + ["  }},"]
    return o + ["};", ""]


def bells(name, B):
    o = [f"inline constexpr Response {name}[{len(B)}][kHandBellPoints] = {{"]
    for b in B: o += ["{"] + ["  " + ", ".join("{%.7g, %.7g}" % (z.real, z.imag) for z in b["bell"][i:i + 5]) + "," for i in range(0, len(BELL_HZ), 5)] + ["},"]
    return o + ["};", ""]


def make(path):
    commit = subprocess.run(["git", "-C", path, "rev-parse", "--short=10", "HEAD"], capture_output=True, text=True, check=True).stdout.strip()
    W = T.research(path); import csv
    with open(os.path.join(path, "data/brass_model/horn_full_range.csv")) as f: trims = {int(r["midi"]): float(r["trim_semitones"]) for r in csv.DictReader(f)}
    with Pool(os.cpu_count()) as P: R = P.map(note, [(path, m, trims[m]) for m in sorted(trims)], 1)
    half, stop = [r[0] for r in R], [r[1] for r in R]
    return "\n".join(["// Generated by tools/hand.py from the research model: don't edit by hand.", f"// instrument-research {commit}", "#pragma once", "", '#include "Tables.h"', "", "namespace horn {", "",
                      "// Each note's bore with the hand nearly filling the bell, on the fingering of kBores.", *table("kHalf", half),
                      "// And with the bell stopped, on the F side.", *table("kStopped", stop),
                      "// Their ways out, as kBell has it for kBores.", f"inline constexpr int kHandBellPoints = {len(BELL_HZ)};",
                      "inline constexpr double kHandBellHz[kHandBellPoints] = {" + ", ".join("%g" % x for x in BELL_HZ) + "};", *bells("kHalfBell", half), *bells("kStoppedBell", stop), "}  // namespace horn", ""])


if __name__ == "__main__":
    a = [x for x in sys.argv[1:] if x != "--check"]
    if len(a) != 1: sys.exit(__doc__)
    text = make(os.path.abspath(a[0]))
    if "--check" in sys.argv: bad = T.compare(FILE, text); print(bad or "OK: the tables are what the research model gives"); sys.exit(bool(bad))
    with open(os.path.join(T.ROOT, FILE), "w") as f: f.write(text)
    print(FILE, len(text) // 1024, "KB")
