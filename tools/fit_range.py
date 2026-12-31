"""
Fits the player's settings from B1 to F5 as one smooth set, and writes src/model/Range.h (docs/PLAN.md, PR 4).

Breath, opening, lip tension, lip mass, closing range, the swell of the breath and the tongue's buzz are each a line
through ten points, evenly spaced in pitch, at pp, mf and ff. They are moved at random, a point or two at a time, and
kept when the notes come nearer the University of Iowa horn's: its level, brightness, overtones and build-up. Every
note is compared, and also its step from its neighbour. Where Iowa has no recording (pp C2 to B3, mf C3 to B3) the
targets run straight across the gap.

The buzz for slurs ("slur" in range.json) was set by hand from tools/slurs.py: the gentlest that makes every slur land.

Usage (needs numpy, scipy, soundfile, a build of this repo, and a checkout of 10d6/instrument-research with its audio):
  python3 tools/fit_range.py ../instrument-research targets     write tests/reference/targets.csv
  python3 tools/fit_range.py ../instrument-research fit ff 1100 [seed [first point]]    go on from tools/range.json for 1100 s (pp, mf or ff)
  python3 tools/fit_range.py ../instrument-research write       tune every note and write src/model/Range.h; build again after
  python3 tools/fit_range.py ../instrument-research show        every note against its targets
"""
import csv, json, os, re, subprocess, sys, time
import numpy as np
from scipy.signal import butter, hilbert, sosfilt, sosfiltfilt

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); at = lambda *p: os.path.join(ROOT, *p)
SR = 44100; NOTES = range(35, 78); LOUD = ("pp", "mf", "ff"); hz = lambda m: 440 * 2 ** ((m - 69) / 12)
FIRST_HZ, SPACING, POINTS = 57., .4, 10       # the points: 57 Hz and every 0.4 octave
AT = np.log2(FIRST_HZ) + SPACING * np.arange(POINTS)
FITTED = 7                                    # of the nine settings: log breath, log opening, tension (of the resonance), log mass,
                                              # log closing, log swell, log buzz; then buzz centre (swells) and length (periods)
TIGHTER = (50., 100.)                         # cents
RANGE, DULLER = 16., .012                     # dB from pp to ff at least; how much duller per dB softer
RESONANCE = {}
for l in open(at("src/model/Tables.h")):
    m_ = re.match(r"  \{(\d+), (?:true|false), \d+, \d+, [-\d.e]+, ([-\d.e]+)", l)
    if m_: RESONANCE[int(m_[1])] = float(m_[2])


def envelope(x, ms):
    n = max(1, int(ms / 1000 * SR)); c = np.concatenate([[0], np.cumsum(x ** 2)]); i = np.arange(len(x)); a = np.maximum(i - n // 2, 0); b = np.minimum(i + n // 2 + 1, len(x))
    return np.sqrt(np.maximum(c[b] - c[a], 0) / (b - a))


def lateness(x, m):
    """How late a note builds up: the average shortfall over its first 0.35 s, in ms, from where it passes 5 %."""
    e = envelope(x, max(10, 1500 / hz(m))); on = np.flatnonzero(e > .25 * e.max()); n = on[-1] - on[0]; ref = np.median(e[on[0] + int(.4 * n):on[0] + int(.7 * n)]); a = np.flatnonzero(e > .05 * ref)[0]
    return 1000 * (1 - np.clip(e[a:a + int(.35 * SR)] / ref, 0, 1)).sum() / SR


def pitch(x, near):
    n = 1 << 17; a = np.abs(np.fft.rfft(x * np.hanning(len(x)), n)); w = SR / n; band = lambda k: (int(near * k * .94 / w), int(near * k * 1.06 / w) + 1)
    k = max(range(1, 7), key=lambda k: a[slice(*band(k))].max()); lo, hi = band(k); i = lo + int(np.argmax(a[lo:hi])); q = np.log(a[i - 1:i + 2] + 1e-30); return (i + .5 * (q[0] - q[2]) / (q[0] - 2 * q[1] + q[2])) * w / k


def measure(x, m, ratio=1.):
    f0 = hz(m) * ratio; n = len(x); s = x[int(.6 * n):int(.95 * n)]; level = np.std(s)
    if not np.isfinite(level) or level < 1e-4: return None
    f = pitch(s, f0); w = np.hanning(len(s)) * 4 / len(s); t = np.arange(len(s)) / SR; size = lambda k: abs(np.dot(s * w, np.exp(-2j * np.pi * f * k * t)))
    H = np.array([size(k) for k in range(1, min(30, int(5500 / f)) + 1)]); between = np.sqrt(sum(size(k + .5) ** 2 for k in range(8)) / (H[:8] ** 2).sum())
    r = envelope(x, 2000 / f0)[int(.6 * n):int(.9 * n)]
    return dict(cents=1200 * np.log2(f / f0), level=20 * np.log10(level / 2e-5), centroid=(np.arange(1, len(H) + 1) * f * H).sum() / H.sum(), H=20 * np.log10(H / H.max() + 1e-6),
                between=20 * np.log10(between + 1e-9), late=lateness(x, m), ripple=float(np.ptp(r) / np.median(r)))


def play(lines, seconds):
    o = subprocess.run([at("build", "horn_probe")], input=("\n".join(lines) + "\n").encode(), capture_output=True, check=True).stdout
    return np.frombuffer(o, np.float32).reshape(len(lines), int(seconds * SR)).astype(float)


def settings(K, m): x = np.clip((np.log2(RESONANCE[m]) - AT[0]) / SPACING, 0, POINTS - 1.0001); i = int(x); return K[i] * (1 - x + i) + K[i + 1] * (x - i)


def line(m, s, seconds=1.):
    f, e = RESONANCE[m], np.exp; v = (e(s[0]), e(s[1]), s[2] * f, e(s[3]), e(s[4]), e(s[5]), e(s[6]), s[7] * e(s[5]), s[8], 1, seconds); return f"{m} " + " ".join("%.9g" % a for a in v)


# --- the real horn ------------------------------------------------------------------------------------
def iowa(path):
    with open(os.path.join(path, "data/brass_measurements/horn_iowa_notes.csv")) as f: return {(r["dynamic"], int(r["midi"])): r for r in csv.DictReader(f)}


def smooth(ms, v):
    ms = np.array(ms, float); v = np.array(v, float); o = []
    for m in NOTES:
        d = np.abs(ms - m); h = max(2.5, np.sort(d)[min(3, len(d) - 1)] * 1.01); k = np.clip(1 - (d / (2 * h)) ** 2, 0, None) ** 2; o.append(np.polyval(np.polyfit(ms, v, 1, w=np.sqrt(k) + 1e-9), m))
    return np.array(o)


def make_targets(path):
    sys.path.insert(0, os.path.join(path, "tools/analysis")); import horn_iowa
    I = iowa(path); N = {(e[0], m): x for e, m, x, _ in horn_iowa.load(os.path.join(path, "audio/iowa_mis/horn_pre2012"))}; T = {}
    for d in LOUD:
        ms = [m for m in range(34, 78) if (d, m) in I]; gap = [m for m in NOTES if m not in ms]
        for name, v in (("level", [float(I[d, m]["level_dbfs"]) + 103 for m in ms]), ("centroid", [np.log(float(I[d, m]["centroid_hz"])) for m in ms]), ("late", [np.log(lateness(N[d, m], m)) for m in ms])):
            s = smooth(ms, v)
            if gap:                           # straight across, between the averages at the edges
                a, b = min(gap) - 1, max(gap) + 1; ya = np.mean([v[ms.index(m)] for m in ms if a - 4 <= m <= a]); yb = np.mean([v[ms.index(m)] for m in ms if b <= m <= b + 3])
                for m in gap: s[m - 35] = ya + (yb - ya) * (m - a + 1) / (b + 1.5 - a + 1)
            T[name, d] = s if name == "level" else np.exp(s)
    # That player's soft notes get louder on the way up, until pp is only 9 dB below ff: hard to play. Ours go on being
    # soft above C4: at least RANGE dB below ff, and duller with it. mf and ff stay as recorded.
    room = RANGE - .9 * np.maximum(0, np.array(NOTES) - 71)   # the highest won't hold steady so far down
    softer = np.maximum(0, (T["level", "pp"] - (T["level", "ff"] - room)) * (np.array(NOTES) > 60)); T["level", "pp"] = T["level", "pp"] - softer
    T["centroid", "pp"] = np.maximum(T["centroid", "pp"] * np.exp(-DULLER * softer), 1.06 * np.array([hz(m) for m in NOTES]))
    asis = lambda d, m: (d, m) in I and not (d == "pp" and softer[m - 35] > 1)
    with open(at("tests/reference/targets.csv"), "w") as f:
        f.write("# from the University of Iowa MIS French horn, smoothed over neighbouring notes, by tools/fit_range.py; recorded=0: no such recording, or (high pp) made softer than it\nmidi,loudness,level_db_1p5m,centroid_hz,lateness_ms,recorded\n")
        for m in NOTES:
            for d in LOUD: f.write(f"{m},{d},{T['level', d][m - 35]:.2f},{T['centroid', d][m - 35]:.1f},{T['late', d][m - 35]:.1f},{int(asis(d, m))}\n")


def targets():
    with open(at("tests/reference/targets.csv")) as f: r = list(csv.DictReader(l for l in f if l[0] != "#"))
    return {(n, d): np.array([float(q[c]) for q in r if q["loudness"] == d]) for n, c in (("level", "level_db_1p5m"), ("centroid", "centroid_hz"), ("late", "lateness_ms")) for d in LOUD}


# --- the fit ------------------------------------------------------------------------------------------
def fit(path, d, seconds, seed, first=0):
    T, I = targets(), iowa(path)
    with open(at("tests/reference/targets.csv")) as f: asis = {(r["loudness"], int(r["midi"])) for r in csv.DictReader(l for l in f if l[0] != "#") if r["recorded"] == "1"}
    L, C, S = T["level", d], T["centroid", d], T["late", d]; g = np.random.default_rng(seed); store = json.load(open(at("tools/range.json"))); K = np.array(store[d]); K0 = K.copy()

    def cost(m, x):
        f = measure(x, m); i = m - 35
        if f is None: return 60., None
        c = .5 * ((f["level"] - L[i]) / 1.5) ** 2 + .5 * (np.log(f["centroid"] / C[i]) / .1) ** 2 + .5 * (np.log(f["late"] / S[i]) / .35) ** 2
        c += .25 * max(0, f["between"] + 34) + 15 * max(0, f["ripple"] - .15) + .02 * max(0, abs(f["cents"]) - 20) ** 1.5
        if (d, m) in asis:
            n = min(len(f["H"]), 30, int(4000 / hz(m))); h = np.array([float(I[d, m][f"h{k}_db"] or -70) for k in range(1, n + 1)]); c += .6 * np.sqrt(np.mean((f["H"][:n].clip(-40) - h.clip(-40)) ** 2))
        else: c += 2
        return min(c, 60.), f

    def run(K, ms):
        """Each note, and again with the lips a little tighter, as settling and wander will have them: it must hold there too. A
        note can be had as soft as you like at the edge of sounding, but then it comes and goes."""
        lines = [line(m, settings(K, m)) for m in ms]
        for cents in TIGHTER:
            for m in ms: s = settings(K, m).copy(); s[2] *= 2 ** (cents / 1200); lines.append(line(m, s))
        X = play(lines, 1.).reshape(1 + len(TIGHTER), len(ms), -1); E = {}; level = lambda x: 20 * np.log10(np.std(x[int(.6 * SR):int(.95 * SR)]) / 2e-5 + 1e-9)
        for i, m in enumerate(ms):
            c, f = cost(m, X[0, i])
            if f: v = [f["level"]] + [level(x) for x in X[1:, i]]; c += sum(min(20, .5 * max(0, p - q - 1.2) ** 2 + 2 * max(0, q - p) ** 2) for p, q in zip(v, v[1:]))
            E[m] = c, f
        return E

    def total(E, K):
        c = sum(v[0] for v in E.values())
        for m in range(36, 78):
            p, q = E[m - 1][1], E[m][1]
            if p and q: c += .5 * min(9, ((q["level"] - p["level"]) - (L[m - 35] - L[m - 36])) ** 2 / 1.2 ** 2) + .5 * min(9, (np.log(q["late"] / p["late"]) / .25) ** 2)
        s = np.array([.3, .3, .08, .3, .3, .35, .6]); return c + .15 * (((K - K0)[:, :FITTED] / s) ** 2).sum() + .6 * (np.diff(K[:, :FITTED] / s, 2, axis=0) ** 2).sum()

    E = run(K, NOTES); best = total(E, K); print(d, "start %.1f" % best); end = time.time() + seconds; step = np.array([.12, .12, .03, .12, .15, .2, .35])
    while time.time() < end:
        k = int(g.integers(first, POINTS)); Q = K.copy(); w = 1 if g.random() < .7 else 2; Q[max(first, k - w + 1):k + w, :FITTED] += g.normal(size=FITTED) * (g.random(FITTED) < .4) * step * (2 if g.random() < .2 else 1)
        Q[:, 2] = Q[:, 2].clip(.42, .97); ms = [m for m in NOTES if np.any(settings(Q, m) != settings(K, m))]
        if not ms: continue
        E2 = {**E, **run(Q, ms)}; c = total(E2, Q)
        if c < best: K, E, best = Q, E2, c
    print(d, "end %.1f" % best); store = json.load(open(at("tools/range.json"))); store[d] = [[round(float(v), 4) for v in r] for r in K]; json.dump(store, open(at("tools/range.json"), "w"), indent=0)


STEPS = (0, .5, 1, 1.5, 2)                    # loudnesses each note is tuned at


STRETCH = (-4, -2, 0, 2, 4)                   # semitones each tube is stretched by, to be tuned there too


def swing(x, m):
    """How far the pitch swings each way at 5.2 Hz, in cents."""
    h = hz(m); z = hilbert(sosfiltfilt(butter(3, [h * .6, h * 1.4], "band", fs=SR, output="sos"), x)); s = slice(int(.6 * SR), int(1.75 * SR))
    c = 1200 * np.log2(np.maximum(np.diff(np.unwrap(np.angle(z))) * SR / 2 / np.pi, 1) / h)[s]; t = 2 * np.pi * 5.2 * np.arange(len(c)) / SR
    return float(np.hypot(*np.linalg.lstsq(np.c_[np.sin(t), np.cos(t), np.ones(len(t))], c, rcond=None)[0][:2]))


def write(tuning=None, pull=None, lean=None, hand=None):
    hand = np.zeros((3, len(NOTES), len(STEPS))) if hand is None else hand
    lean = np.full(len(NOTES), .2) if lean is None else lean
    K = json.load(open(at("tools/range.json"))); S = K.pop("slur"); P = K.pop("slurPeriods"); K = {d: np.array(v) for d, v in K.items()}; tuning = np.zeros((len(NOTES), len(STEPS))) if tuning is None else tuning; pull = np.zeros((len(NOTES), len(STRETCH))) if pull is None else pull; e = np.exp
    o = ["// Generated by tools/fit_range.py: don't edit by hand.", "#pragma once", "", "namespace horn {", "",
         "// The player's settings over the whole range, fitted to the University of Iowa horn. Between the points they run straight,", "// on a log scale of the resonance's frequency.",
         f"inline constexpr double kRangeFirstHz = {FIRST_HZ:g}, kRangeOctaves = {SPACING:g};   // the first point, and from one to the next", f"inline constexpr int kRangePoints = {POINTS};", "", "struct Setting {",
         "  double breath;        // Pa", "  double opening;       // m", "  double tension;       // the lips' frequency, as a fraction of the resonance", "  double mass;          // kg/m2", "  double closing;       // m over which the lips meet",
         "  double swell;         // s for the breath to come", "  double buzz;          // the tongue's strength", "  double buzzCentre;    // when it peaks, in swells", "  double buzzPeriods;   // how long it lasts, in lip periods", "  double slurBuzz;      // the lips' buzz towards this note when it is slurred to", "  double slurPeriods;   // and how long that lasts, in lip periods", "};", f"inline constexpr Setting kRange[3][kRangePoints] = {{"]
    for d in LOUD:
        o.append(f"  {{  // {d}"); o += ["    {" + ", ".join("%.5g" % v for v in (e(r[0]), e(r[1]), r[2], e(r[3]), e(r[4]), e(r[5]), e(r[6]), r[7], r[8], b, p)) + "}," for r, b, p in zip(K[d], S[d], P[d])]; o.append("  },")
    o += ["};", "", "// What the player corrects to stay in tune at pp, between, mf, between and ff: cents each note would be off. Left alone, low", "// notes go sharp when soft and flat when loud.",
          f"inline constexpr double kDrift[{len(NOTES)}][{len(STEPS)}] = {{"] + ["  {" + ", ".join("%.1f" % v for v in r) + f"}},  // {m}" for m, r in zip(NOTES, tuning)] 
    o += ["};", "", "// The same for its tube stretched by -4, -2, 0, 2 and 4 semitones: bends and glides.", f"inline constexpr double kPull[{len(NOTES)}][{len(STRETCH)}] = {{"]
    o += ["  {" + ", ".join("%.1f" % v for v in r) + f"}},  // {m}" for m, r in zip(NOTES, pull)] + ["};", "", "// What the lips' tension does to the pitch: cents for each cent of theirs, swinging at 5.2 Hz (the average of pp, mf and ff).",
         f"inline constexpr double kLean[{len(NOTES)}] = {{"] + ["  " + ", ".join("%.3f" % v for v in lean[i:i + 10]) + "," for i in range(0, len(NOTES), 10)] + ["};", "", "// How far off each note would be with the hand halfway to half-stopped, half-stopped, and stopping the bell (tools/hand.py), cents, at five loudnesses from pp to ff.",
         f"inline constexpr double kHandDrift[3][{len(NOTES)}][{len(STEPS)}] = {{"] + [l for h in hand for l in ["  {"] + ["    {" + ", ".join("%.1f" % v for v in r) + f"}},  // {m}" for m, r in zip(NOTES, h)] + ["  },"]] + ["};", "", "}  // namespace horn", ""]
    with open(at("src/model/Range.h"), "w") as f: f.write("\n".join(o))


def show():
    T = targets(); X = play([f"L {m} {k} 1 1" for m in NOTES for k in range(3)], 1.); print("note: level - target dB / centroid over target / lateness (target) ms / cents")
    for k, d in enumerate(LOUD):
        o = []
        for i, m in enumerate(NOTES): f = measure(X[3 * i + k], m); o.append("%d:%+.1f/%.2f/%.0f(%.0f)/%+.0f" % (m, f["level"] - T["level", d][i], f["centroid"] / T["centroid", d][i], f["late"], T["late", d][i], f["cents"]) if f else f"{m}: silent")
        print(d, "  ".join(o))


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[1:] == ["targets"]: make_targets(a[0])
    elif len(a) >= 4 and a[1] == "fit": fit(a[0], a[2], float(a[3]), int(a[4]) if len(a) > 4 else 1, int(a[5]) if len(a) > 5 else 0)
    elif a[1:] == ["write"]:
        D = np.zeros((len(NOTES), len(STEPS))); B = np.zeros((len(NOTES), len(STRETCH))); build = lambda: subprocess.run(["cmake", "--build", at("build"), "--target", "horn_probe"], check=True, capture_output=True)
        for turn in range(3):                 # tune, and tune what is left
            write(D, B); build()
            if turn < 2: D += np.array([measure(x, m)["cents"] for x, m in zip(play([f"L {m} {k} 1 1" for m in NOTES for k in STEPS], 1.), np.repeat(NOTES, len(STEPS)))]).reshape(D.shape)
        for turn in range(2):                 # and stretched, the average of pp, mf and ff (a note that breaks there doesn't count)
            for j, st in enumerate(STRETCH):
                if st == 0: continue
                r = 2 ** (st / 12); X = play([f"L {m} {k} {r} 1" for m in NOTES for k in range(3)], 1.); q = [measure(x, m, r) for x, m in zip(X, np.repeat(NOTES, 3))]
                for i in range(len(NOTES)): v = [f["cents"] for f in q[3 * i:3 * i + 3] if f and abs(f["cents"]) < 60]; B[i, j] += np.mean(v) if v else 0
            write(D, B); build()
        X = play([f"V {m} {k} 80 1.8" for m in NOTES for k in range(3)], 1.8); A = np.array([swing(x, m) / 80 for x, m in zip(X, np.repeat(NOTES, 3))]).reshape(-1, 3).mean(1); H = np.zeros((3, len(NOTES), len(STEPS)))
        for turn in range(3):                 # and with the hand in the bell
            write(D, B, A, H); build()
            if turn < 2:
                for j, closed in enumerate((.3, .6, 1)): q = [measure(x, m) for x, m in zip(play([f"H {m} {k} {closed} 1" for m in NOTES for k in STEPS], 1.), np.repeat(NOTES, len(STEPS)))]; H[j] += np.array([f["cents"] if f and abs(f["cents"]) < 80 else 0. for f in q]).reshape(H[j].shape)
    elif a[1:] == ["show"]: show()
    else: print(__doc__)
