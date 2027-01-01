"""
Compares builds of this synth with each other. Keep the horn_render of the last version to compare with (build it from main in a folder of its
own, or copy build/horn_render aside before a change).

  python3 tools/builds.py null OLD [NEW]          every scenario in tests/: the same, or how far apart, and how peak and loudness moved
  python3 tools/builds.py response BUILD ...      from key to sound, ms, by how hard the key is hit; and how bright the start is
  python3 tools/builds.py stopped BUILD ...       the same for half-stopped and stopped notes, by dynamics
  python3 tools/builds.py unrest BUILD ...        Wander turned up: do held notes stay on pitch, and how much does their level swing?
  python3 tools/builds.py level BUILD ...         loudness (LUFS) and peak of a line, by dynamics and hand; the volume to compare with other synths

BUILD and NEW default to build/horn_render. Needs numpy, scipy, soundfile; `level` and `null` also need ../instrument-research (for its
loudness meter), or RESEARCH=path.
"""
import glob, json, os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np
import recordings as R

SR = R.SR; HERE = os.path.join(R.ROOT, "build", "horn_render"); hz = lambda m: 440 * 2 ** ((m - 69) / 12)


def meter():
    sys.path.insert(0, os.path.join(os.environ.get("RESEARCH", os.path.join(R.ROOT, "..", "instrument-research")), "tools", "evaluation", "blind_test"))
    import blind_test
    return blind_test.lufs


def every(f, jobs):
    with ThreadPoolExecutor(os.cpu_count()) as p: return list(p.map(f, jobs))


def null(old, new=HERE):
    import soundfile as sf
    lufs = meter(); worst = -999
    for path in sorted(glob.glob(os.path.join(R.ROOT, "tests", "*.json"))):
        x = []
        with tempfile.TemporaryDirectory() as d:
            for k, b in enumerate((old, new)):
                w = os.path.join(d, "%d.wav" % k); subprocess.run([b, path, "--out", w], check=True, capture_output=True); y, rate = sf.read(w, always_2d=True); x.append(y)
        a, b = x; peak = [R.db(np.abs(v).max()) for v in x]; loud = [lufs(v.mean(1), rate) for v in x]
        if a.shape != b.shape: far = "different lengths"; worst = 0
        elif (a == b).all(): far = "the same"
        else: q = 20 * np.log10(np.std(a - b) / (np.std(a) + 1e-20) + 1e-20); worst = max(worst, q); far = "%.0f dB apart" % q
        print("%-20s %-18s peak %6.1f > %6.1f dBFS   loudness %6.1f > %6.1f LUFS" % (os.path.basename(path)[:-5], far, *peak, *loud))
    print("all the same" if worst == -999 else "furthest apart: %.0f dB" % worst)


def start(build, midi, vel, params):
    """ms from the key to 10 and 3 dB below the held level; the brightest of the first 120 ms against the held note, dB."""
    x = R.render(build, [{"t": .1, "on": midi, "vel": vel}, {"t": 1.4, "off": midi}], {**R.DRY, **params}, 1.6); e, h = R.level(x, .012), R.level(R.highs(x), .012); s = slice(int(.7 * SR), int(1.3 * SR)); m = np.median(e[s])
    when = [(np.argmax(e > m * g) / SR - .1) * 1000 for g in (.316, .708)]; on = int(np.argmax(e > .316 * m)); return when + [R.db(h[on:on + int(.12 * SR)].max() / np.median(h[s]))]


def report(name, build, notes, vel, params):
    v = np.array(every(lambda m: start(build, m, vel, params), notes)); print("  %-10s to -10 dB %3.0f ms, to -3 dB %3.0f ms (slowest %3.0f) | highs at the start %+.1f dB (most %+.1f)" % (name, *np.median(v[:, :2], 0), v[:, 1].max(), np.median(v[:, 2]), v[:, 2].max()))


def response(*builds):
    for vel in (40, 64, 90, 115):
        print("velocity %d, C3 to E5" % vel)
        for k, b in enumerate(builds): report("build %d" % (k + 1), b, range(48, 77, 2), vel, {})


def stopped(*builds):
    for hand in (60, 100):
        for dyn in (0, 50, 100):
            print("hand %d %%, dynamics %d %%, F#3 to E5" % (hand, dyn))
            for k, b in enumerate(builds): report("build %d" % (k + 1), b, range(54, 77, 2), 64, {"hand": hand, "dynamics": dyn, "dynamics.vel": 0})


def unrest(*builds):
    def one(j):
        build, wander, m, dyn = j; x = R.render(build, [{"t": 0, "on": m, "vel": 80}, {"t": 3, "off": m}], {**R.DRY, "dynamics": dyn, "dynamics.vel": 0, "wander": wander}, 3.2); f = hz(m); n = int(max(.15, 8 / f) * SR); off = 0; e = []
        for i in range(int(.4 * SR), int(2.9 * SR) - n, int(.05 * SR)):
            s = x[i:i + n]; P = np.abs(np.fft.rfft(s * np.hanning(n), 1 << 17)) ** 2; w = SR / (1 << 17); near = sum(P[int((k * f - .25 * f) / w):int((k * f + .25 * f) / w)].sum() for k in range(1, 12) if k * f < 5000); off += near / P[int(30 / w):int(5000 / w)].sum() < .9; e.append(np.mean(s ** 2))
        return off > 1, 10 * np.log10(max(e) / min(e))
    for k, b in enumerate(builds):
        for w in (0, 1, 2, 3):
            v = every(one, [(b, w, m, d) for m in range(35, 78, 2) for d in (0, 50, 100)]); print("build %d, Wander %d: %2d of %d notes leave their harmonics at times | level swings by %.1f dB (median), %.1f at most" % (k + 1, w, sum(a for a, _ in v), len(v), np.median([q for _, q in v]), max(q for _, q in v)))


def level(*builds):
    lufs = meter(); line = ((0, 60, .65), (.6, 65, .45), (1, 67, .45), (1.4, 69, .9), (2.25, 67, .4), (2.6, 65, 1.2))
    for k, b in enumerate(builds):
        for hand in (0, 60, 100):
            v = [R.render(b, [e for s, n, q in line for e in ({"t": s, "on": n, "vel": 80}, {"t": s + q, "off": n})], {"hand": hand, "dynamics": d}, 4.2) for d in (0, 25, 50, 75, 100)]
            print("build %d, hand %3d %%, dynamics 0 25 50 75 100: " % (k + 1, hand) + "  ".join("%5.1f LUFS, peak %5.1f" % (lufs(x, SR), R.db(np.abs(x).max())) for x in v))


if __name__ == "__main__":
    do = {"null": null, "response": response, "stopped": stopped, "unrest": unrest, "level": level}
    if len(sys.argv) < 2 or sys.argv[1] not in do or (sys.argv[1] == "null" and len(sys.argv) < 3): raise SystemExit(__doc__)
    do[sys.argv[1]](*(sys.argv[2:] or [HERE]))
