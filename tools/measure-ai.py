#!/usr/bin/env python3
"""Measure how the AI gets on over many seeds, and compare two measurements.

    tools/measure-ai.py --out docs/messungen/<name>.json          # measure
    tools/measure-ai.py --compare old.json new.json               # difference, paired by seed

Runs sim_headless without a scenario, party 1 does nothing: on the first three setups one AI settles alone, on the "x2", "x3" and "x5"
ones several share the map and its few warm islands (Devlog 101); there every party counts as a run of its own. Everything except the tick times is
deterministic, so two runs of the same build give the same file. Needs a release build (--bin for another one).
"""
import argparse
import concurrent.futures as cf
import json
import os
import re
import statistics as st
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFS = os.path.join(ROOT, "assets", "defs")
PROFILES = ("easy", "normal", "hard")
AT = (30, 60, 90)
# (name, map, starting islands of the AIs, share of the seeds)
SETUPS = (
    ("160", "islands.json", (3,), 1.0),       # cold island: grain and wool at home, tobacco and sugar overseas
    ("160 warm", "islands.json", (2,), 1.0),  # warm island: the other way round
    ("512", "islands_512.json", (3,), 0.25),
    ("160 x2", "islands.json", (2, 3), 0.5),  # the second one founds its colony on the home island of the first
    ("512 x5", "islands_512.json", (2, 3, 4, 5, 6), 0.125),
    ("512 x3", "islands_512.json", (2, 3, 5), 0.125),  # two islands stay empty: does everybody find one of their own (Devlog 103)?
    ("768 x6", "islands_768.json", (2, 3, 5, 6, 8, 9), 0.125),  # as many opponents as fit, four islands stay empty (Devlog 106)
)
ROW = re.compile(r"^ *(\d+) +(\d+) +(-?\d+) +([+-][\d.]+) +(\d+) +(\d+) +(\d+) +(\d+) +(\d+)/(\d+)")
DECLINES = re.compile(r"Partei (\d+): (\d+) Abstiege")
PARTY = re.compile(r"== Partei (\d+) ")
COLONY = re.compile(r"Kolonie Insel (\d+): (\d+) Gebaeude(?:, (\d+) andere)?")
FLEET = re.compile(r"Flotte: (\d+) Schiffe, (\d+) Werften")
WALK = re.compile(r"Wege (\w+) +Einwohner zu ([\d.]+) % unterwegs, hoechstens ([\d.]+) %, (\d+) von (\d+)")


def run(task):
    exe, setup, map_file, islands, profile, seed, tmp, defs = task
    path = os.path.join(tmp, f"{setup.replace(' ', '_')}_{seed}.json")
    out = subprocess.run([exe, *(["--defs", defs] if defs else []), "--map", path, "--no-scenario", "--minutes", str(AT[-1]),
                          "--report-all", "--walkers", *(a for i in islands for a in ("--opponent", f"{i}:{profile}"))], capture_output=True, text=True, check=True).stdout
    # declines: houses that fell back a tier in the whole run (Devlog 086; older measurements do not have it)
    # colony: buildings overseas beside trading post, pier, market houses and fields, None without a colony (Devlog 101)
    # colonies: [island, buildings] of each of them, `colony` is the last; ships and yards at the end (Devlog 108)
    runs = {p: {"setup": setup, "profile": profile, "seed": seed, "party": p, "firstSettler": None, "firstCitizen": None, "at": {},
                "walk": {}, "declines": 0, "colony": None, "colonyAt": None, "sharedWith": None,
                "colonies": [], "ships": None, "yards": None} for p in range(2, 2 + len(islands))}
    cur = None  # party of the final table the line belongs to
    for line in out.splitlines():
        if m := ROW.match(line):
            party, minute = int(m[1]), int(m[2])
            if party not in runs:
                continue
            r = runs[party]
            tiers = [int(m[k]) for k in (5, 6, 7)]
            if tiers[1] + tiers[2] and r["firstSettler"] is None:
                r["firstSettler"] = minute
            if tiers[2] and r["firstCitizen"] is None:
                r["firstCitizen"] = minute
            if minute in AT:
                r["at"][str(minute)] = {"gold": int(m[3]), "net": float(m[4]), "tiers": tiers, "houses": int(m[8])}
        elif m := DECLINES.search(line):
            if int(m[1]) in runs:
                runs[int(m[1])]["declines"] = int(m[2])
        elif m := PARTY.search(line):
            cur = runs.get(int(m[1]))
        elif cur and (m := COLONY.search(line)):
            cur["colony"], cur["colonyAt"] = int(m[2]), int(m[1])
            cur["colonies"].append([int(m[1]), int(m[2])])
            cur["sharedWith"] = int(m[3]) if m[3] else None  # other parties on that island; older binaries do not say
        elif cur and (m := FLEET.search(line)):
            cur["ships"], cur["yards"] = int(m[1]), int(m[2])
        elif cur and (m := WALK.search(line)):
            cur["walk"][m[1]] = {"mean": float(m[2]), "max": float(m[3]), "over80": int(m[4]), "houses": int(m[5])}
        elif line.startswith("worldHash"):
            for r in runs.values():
                r["hash"] = line.split()[1]
    return list(runs.values())


def timing(exe):
    """Tick times, one run at a time: best of five, the demo settlement plus the AI."""
    res = {}
    for name, args in (("160", []), ("512", ["--map", os.path.join(DEFS, "islands_512.json"), "--scenario",
                                             os.path.join(ROOT, "assets", "scenarios", "demo_512.json")])):
        best = None
        for _ in range(5):
            out = subprocess.run([exe, "--minutes", "60", *args], capture_output=True, text=True, check=True).stdout
            us = 1e6 / float(re.search(r"= (\d+) Ticks/s", out)[1])
            peak = float(re.search(r"teuerster Tick \d+: ([\d.]+) us", out)[1])
            carts = int(re.search(r"(\d+) Karren", out)[1])
            mem = float(re.search(r"Peak Working Set ([\d.]+)", out)[1])
            cur = {"usPerTick": round(us, 2), "maxTickUs": peak, "carts": carts, "peakMiB": mem,
                   "sizeofBuilding": int(re.search(r"sizeof\(Building\) (\d+)", out)[1])}
            if best is None or us < best["usPerTick"]:
                best = cur
        res[name] = best
    return res


def measure(args):
    tasks = []
    with tempfile.TemporaryDirectory() as tmp:
        for setup, map_name, islands, share in SETUPS:
            if args.setups and setup not in args.setups:
                continue
            with open(os.path.join(args.defs or DEFS, map_name), encoding="utf-8") as f:
                base = json.load(f)
            for k in range(max(1, int(args.seeds * share))):
                seed = 1000 + k
                with open(os.path.join(tmp, f"{setup.replace(' ', '_')}_{seed}.json"), "w", encoding="utf-8") as f:
                    json.dump({**base, "seed": seed}, f)
                tasks += [(args.bin, setup, map_name, islands, p, seed, tmp, args.defs) for p in PROFILES]
        with cf.ThreadPoolExecutor(args.jobs) as pool:
            jobs = {}  # the longest first, or the last few runs would keep a single core busy for minutes
            for i in sorted(range(len(tasks)), key=lambda i: (-len(tasks[i][3]), tasks[i][1][:3] not in ("512", "768"))):
                jobs[i] = pool.submit(run, tasks[i])
            runs = [r for i in range(len(tasks)) for r in jobs[i].result()]
    commit = subprocess.run(["git", "-C", ROOT, "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()
    doc = {"commit": commit, "seeds": args.seeds, "timing": timing(args.bin)}
    with open(args.out, "w", encoding="utf-8") as f:  # one run per line: a diff stays readable
        head = json.dumps(doc, indent=1)[:-2]
        f.write(head + ',\n "runs": [\n  ' + ",\n  ".join(json.dumps(r, separators=(",", ":")) for r in runs) + "\n ]\n}\n")
    summary(json.load(open(args.out, encoding="utf-8")))


def mean_se(v):
    return (st.fmean(v), st.stdev(v) / len(v) ** 0.5 if len(v) > 1 else 0.0) if v else (float("nan"), 0.0)


def groups(doc):
    g = {}
    for r in doc["runs"]:
        g.setdefault((r["setup"], r["profile"]), []).append(r)
    return g


def total(r, minute="90"):
    return sum(r["at"][minute]["tiers"])


def declines(rs):
    v = [r["declines"] for r in rs if "declines" in r]
    return f"{st.fmean(v):.1f}" if len(v) == len(rs) else "–"


def colonies(rs):
    """Parties with a colony, and how many of those never got a building (older measurements do not have it)."""
    if not all("colony" in r for r in rs):
        return "–"
    v = [r["colony"] for r in rs if r["colony"] is not None]
    shared = [r["sharedWith"] for r in rs if r.get("sharedWith") is not None]
    return f"{len(v)}/{len(rs)}, {sum(n == 0 for n in v)} empty" + (f", {sum(n > 0 for n in shared)} shared" if shared else "")


def fleet(rs):
    """Parties with a second colony (and how many of those never got a building), ships per party, parties with a yard (Devlog 108)."""
    if not all(r.get("ships") is not None for r in rs):
        return "–"
    second = [r["colonies"] for r in rs if len(r["colonies"]) > 1]
    return (f"{len(second)} ({sum(any(n == 0 for _, n in c) for c in second)} empty), "
            f"{st.fmean(r['ships'] for r in rs):.2f}, {sum(r['yards'] > 0 for r in rs)}")


def pair_key(r):
    return r["seed"], r.get("party", 2)


def summary(doc):
    print(f"commit {doc['commit']}, {doc['seeds']} seeds\n")
    print("| map | AI | residents 30 / 60 / 90 min | tiers at 90 min | gold 90 | gold/min | first settler | first citizen | declines | colonies | 2nd colony, ships, yards |")
    print("|---|---|---|---|---|---|---|---|---|---|---|")
    for (setup, prof), rs in groups(doc).items():
        res = " / ".join(f"{mean_se([total(r, str(m)) for r in rs])[0]:.0f}" for m in AT)
        tiers = " / ".join(f"{st.fmean(r['at']['90']['tiers'][t] for r in rs):.0f}" for t in range(3))
        def first(key):
            v = [r[key] for r in rs if r[key] is not None]
            return f"{st.median(v):.0f} min ({100 * len(v) // len(rs)} %)" if v else "never"
        print(f"| {setup} | {prof} | {res} (±{mean_se([total(r) for r in rs])[1]:.0f}) | {tiers} | "
              f"{st.fmean(r['at']['90']['gold'] for r in rs):.0f} | {st.fmean(r['at']['90']['net'] for r in rs):+.0f} | "
              f"{first('firstSettler')} | {first('firstCitizen')} | {declines(rs)} | {colonies(rs)} | {fleet(rs)} |")
    print("\n| map | AI | tier | under way, mean | busiest house, mean | houses at 80 % or more |\n|---|---|---|---|---|---|")
    for (setup, prof), rs in groups(doc).items():
        for tier in ("Pioneers", "Settlers", "Citizens"):
            w = [r["walk"][tier] for r in rs if tier in r["walk"]]
            n = sum(x["houses"] for x in w)
            if n:
                print(f"| {setup} | {prof} | {tier} | {sum(x['mean'] * x['houses'] for x in w) / n:.0f} % | "
                      f"{st.fmean(x['max'] for x in w):.0f} % | {100 * sum(x['over80'] for x in w) / n:.0f} % |")
    print("\n| map | µs per tick | slowest tick | carts | memory | sizeof(Building) |\n|---|---|---|---|---|---|")
    for name, t in doc["timing"].items():
        print(f"| {name} | {t['usPerTick']:.1f} | {t['maxTickUs'] / 1000:.1f} ms | {t['carts']} | {t['peakMiB']:.0f} MiB | {t['sizeofBuilding']} |")


def compare(a, b):
    a, b = (json.load(open(p, encoding="utf-8")) for p in (a, b))
    print(f"{a['commit']} -> {b['commit']}; difference ± standard error, paired by seed\n")
    print("| map | AI | residents 60 | residents 90 | citizens 90 | gold 90 | declines | colonies | 2nd colony, ships, yards | same hash |\n|---|---|---|---|---|---|---|---|---|---|")
    gb = groups(b)
    for key, ra in groups(a).items():
        other = {pair_key(r): r for r in gb.get(key, [])}
        pairs = [(r, other[pair_key(r)]) for r in ra if pair_key(r) in other]
        def delta(f):
            m, se = mean_se([f(y) - f(x) for x, y in pairs])
            return f"{st.fmean(f(x) for x, _ in pairs):.0f} {m:+.0f} ±{se:.0f}"
        if pairs:
            print(f"| {key[0]} | {key[1]} | {delta(lambda r: total(r, '60'))} | {delta(total)} | {delta(lambda r: r['at']['90']['tiers'][2])} | "
                  f"{delta(lambda r: r['at']['90']['gold'])} | {declines([x for x, _ in pairs])} -> {declines([y for _, y in pairs])} | "
                  f"{colonies([x for x, _ in pairs])} -> {colonies([y for _, y in pairs])} | {fleet([y for _, y in pairs])} | "
                  f"{sum(x['hash'] == y['hash'] for x, y in pairs)}/{len(pairs)} |")
    for name, t in a["timing"].items():
        if name not in b["timing"]:
            continue
        u = b["timing"][name]
        print(f"\n{name}: {t['usPerTick']:.1f} -> {u['usPerTick']:.1f} µs per tick, slowest {t['maxTickUs'] / 1000:.1f} -> {u['maxTickUs'] / 1000:.1f} ms")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out")
    ap.add_argument("--compare", nargs=2, metavar=("OLD", "NEW"))
    ap.add_argument("--show", metavar="FILE", help="print the tables of an existing measurement")
    ap.add_argument("--seeds", type=int, default=96)
    ap.add_argument("--setups", nargs="+", metavar="NAME", choices=[s[0] for s in SETUPS], help="only these setups (default: all)")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 2))
    ap.add_argument("--defs", help="defs directory for sim_headless (default: the one it finds itself), e.g. an older state")
    ap.add_argument("--bin", default=os.path.join(ROOT, "build", "linux-gcc-release", "bin", "sim_headless"))
    args = ap.parse_args()
    if args.compare:
        compare(*args.compare)
    elif args.show:
        summary(json.load(open(args.show, encoding="utf-8")))
    elif args.out:
        measure(args)
    else:
        ap.print_help()
        sys.exit(2)
