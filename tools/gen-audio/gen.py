#!/usr/bin/env python3
"""Erzeugt die Roh-WAVs fuer assets/audio aus zwei lokalen Pinokio-Apps.

    backend "acestep"  ACE-Step 1.5 (MIT)                    -> Musik, Aufstiegs-Fanfare
    backend "sa3"      Stable Audio 3 small-sfx (Stability)  -> Ambiente, Effekte

Braucht nur die Python-Standardbibliothek; beide Apps sprechen HTTP.

ACE-Step nutzt die FastAPI-Routen, die "--enable-api" auf den Gradio-Server legt:
POST /release_task liefert eine task_id, POST /query_result wird gepollt, die fertige
Datei haengt an GET /v1/audio?path=... . Den Port vergibt Pinokio dynamisch, deshalb
wird er ueber /v1/models gesucht (--acestep-url schlaegt die Suche).

Stable Audio 3 ist Gradio 6 mit api_name "/generate" auf festem Port 7860. Die
Argumentliste wird NICHT hart verdrahtet, sondern aus /gradio_api/info aufgebaut und
nur ueber Parameternamen ueberschrieben: eine feste Positionsliste bricht bei jedem
UI-Update der App, ohne dass man es merkt.

Beispiele:
    python gen.py                              # alles, was in raw/ noch fehlt
    python gen.py --backend acestep            # nur die ACE-Step-Clips
    python gen.py --backend sa3                # nur die Stable-Audio-Clips
    python gen.py --only amb_sea
    python gen.py --only wrk_mill --seed 4711 --force
"""
import argparse
import json
import os
import shutil
import sys
import time
import urllib.parse
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
RAW = os.path.join(HERE, "raw")

BACKENDS = ("acestep", "sa3")


# ---------------------------------------------------------------- HTTP-Grundlagen

def http_json(url, payload=None, timeout=60):
    data, headers = None, {}
    if payload is not None:
        data = json.dumps(payload).encode("utf-8")
        headers["Content-Type"] = "application/json"
    req = urllib.request.Request(url, data=data, headers=headers)
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return json.loads(r.read().decode("utf-8"))


def http_download(url, dst, timeout=600):
    with urllib.request.urlopen(urllib.request.Request(url), timeout=timeout) as r:
        with open(dst, "wb") as f:
            shutil.copyfileobj(r, f)


# ---------------------------------------------------------------- ACE-Step 1.5

def acestep_base(cfg, override):
    """Pinokio vergibt den Port dynamisch - die App an ihrer eigenen Route erkennen."""
    if override:
        return override.rstrip("/")
    if cfg.get("url"):
        return cfg["url"].rstrip("/")
    lo, hi = cfg.get("portRange", [42000, 42020])
    for port in range(int(lo), int(hi) + 1):
        base = "http://127.0.0.1:%d" % port
        try:
            out = http_json(base + "/v1/models", timeout=2)
        except Exception:  # noqa: BLE001 - jeder Fehlschlag heisst nur "hier nicht"
            continue
        if isinstance(out, dict) and "data" in out:
            return base
    sys.exit("ACE-Step nicht gefunden (Ports %s-%s). Laeuft die App? Sonst --acestep-url setzen." % (lo, hi))


def acestep_generate(base, clip, cfg, seed, timeout):
    body = {
        "prompt": clip["prompt"],
        "lyrics": "",                       # leer = instrumental
        "audio_duration": clip["duration"],
        "audio_format": "wav",
        "batch_size": 1,
        "use_random_seed": False,
        "seed": seed,
        "model": cfg.get("model", "acestep-v15-turbo"),
        "inference_steps": cfg.get("inferenceSteps", 8),
        "thinking": bool(cfg.get("thinking", True)),
        # Der Prompt ist Vorgabe, nicht Vorschlag: mit use_cot_* schreibt ihn das 5Hz-LM um,
        # und derselbe Seed liefert beim naechsten Lauf etwas anderes.
        "use_cot_caption": False,
        "use_cot_language": False,
    }
    for field, key in (("bpm", "bpm"), ("keyScale", "key_scale"), ("timeSignature", "time_signature")):
        if clip.get(field) is not None:
            body[key] = clip[field]

    out = http_json(base + "/release_task", body, timeout=180)
    if out.get("code") != 200:
        raise RuntimeError("release_task: %s" % (out.get("error") or json.dumps(out)[:300]))
    task = out["data"]["task_id"]

    deadline = time.time() + timeout
    while time.time() < deadline:
        time.sleep(3.0)
        q = http_json(base + "/query_result", {"task_id_list": [task]}, timeout=60)
        rows = q.get("data") or []
        if not rows:
            continue
        row = rows[0]
        if row.get("status") == 2:
            raise RuntimeError("Task fehlgeschlagen: %s" % json.dumps(row)[:300])
        if row.get("status") != 1:
            continue
        res = row.get("result")
        if isinstance(res, str):                    # result ist ein JSON-String im JSON
            res = json.loads(res)
        if isinstance(res, dict):
            res = [res]
        if not res:
            raise RuntimeError("leeres Ergebnis: %s" % json.dumps(row)[:300])
        item = res[0]
        # "file" ist mal eine fertige Route, mal der nackte Pfad auf dem Server.
        ref = item.get("file") or ""
        if ref.startswith(("http://", "https://")):
            url = ref
        elif ref.startswith("/v1/"):
            url = base + ref
        else:
            url = base + "/v1/audio?path=" + urllib.parse.quote(ref, safe="")
        return url, {"seedUsed": item.get("seed_value"), "ditModel": item.get("dit_model"),
                     "lmModel": item.get("lm_model")}
    raise RuntimeError("Zeitueberschreitung nach %ds" % timeout)


# ---------------------------------------------------------------- Stable Audio 3

_SA3_SIG = {}


def sa3_signature(base, timeout=30):
    """Parameterliste aus /gradio_api/info plus die Zahl der versteckten gr.State-Eingaenge.

    /gradio_api/info laesst State-Komponenten weg, der Handler zaehlt sie aber mit und
    lehnt die Anfrage sonst ab ("didn't receive enough input values"). /config kennt die
    wahre Eingangszahl; die Differenz wird mit None aufgefuellt. Fuer den einen State hier
    (dist_shift) ist None genau richtig: stable_audio_3/model.py faellt dann auf
    model.sampling_dist_shift zurueck, also auf das, was die Oberflaeche ohnehin mitschickt.
    """
    if base not in _SA3_SIG:
        info = http_json(base + "/gradio_api/info", timeout=timeout)
        ep = (info.get("named_endpoints") or {}).get("/generate")
        if not ep:
            raise RuntimeError("kein /generate in /gradio_api/info - laeuft auf %s die richtige App?" % base)
        params = ep["parameters"]
        pad = 0
        cfg = http_json(base + "/config", timeout=timeout)
        for dep in cfg.get("dependencies") or []:
            if dep.get("api_name") == "generate":
                pad = max(0, len(dep.get("inputs") or []) - len(params))
                break
        _SA3_SIG[base] = (params, pad)
    return _SA3_SIG[base]


def sa3_payload(params, overrides):
    """Argumentliste in der vom Server gemeldeten Reihenfolge, Defaults ausser fuer overrides."""
    names = [p.get("parameter_name") or p.get("label") for p in params]
    unknown = [k for k in overrides if k not in names]
    if unknown:
        raise RuntimeError("unbekannte /generate-Parameter: %s" % ", ".join(sorted(unknown)))
    data = []
    for name, p in zip(names, params):
        if name in overrides:
            data.append(overrides[name])
        else:
            data.append(p.get("parameter_default") if p.get("parameter_has_default") else None)
    return data


def sa3_generate(base, clip, cfg, seed, timeout):
    params, pad = sa3_signature(base)
    names = {p.get("parameter_name") or p.get("label") for p in params}
    overrides = {
        "prompt": clip["prompt"],
        "seconds_total": clip["duration"],
        "cfg_scale": float(clip.get("cfg", cfg.get("cfg", 6.0))),
        "steps": int(clip.get("steps", cfg.get("steps", 100))),
        "seed": seed,
        "file_format": "wav",
        "batch_size": 1,
    }
    if "cut_to_seconds_total" in names:
        overrides["cut_to_seconds_total"] = True
    if "sampler_type" in names and cfg.get("sampler"):
        overrides["sampler_type"] = cfg["sampler"]
    overrides = {k: v for k, v in overrides.items() if k in names}

    data = sa3_payload(params, overrides) + [None] * pad
    out = http_json(base + "/gradio_api/call/generate", {"data": data}, timeout=120)
    event = out.get("event_id") or (out.get("data") or [None])[0]
    if not event:
        raise RuntimeError("keine event_id: %s" % json.dumps(out)[:300])

    payload, ev = None, None
    req = urllib.request.Request(base + "/gradio_api/call/generate/" + str(event))
    with urllib.request.urlopen(req, timeout=timeout) as r:
        for raw in r:
            line = raw.decode("utf-8", "replace").rstrip("\r\n")
            if line.startswith("event:"):
                ev = line.split(":", 1)[1].strip()
            elif line.startswith("data:"):
                body = line.split(":", 1)[1].strip()
                if ev == "error":
                    raise RuntimeError("Gradio meldet einen Fehler: %s" % body[:300])
                if ev == "complete":
                    payload = json.loads(body)
                    break
    if payload is None:
        raise RuntimeError("kein 'complete' im Ereignisstrom")

    item = payload[0] if isinstance(payload, list) and payload else payload
    while isinstance(item, list) and item:
        item = item[0]
    # Das mitgelieferte "url" traegt den Dateinamen ungekodiert (Leerzeichen, Backslashes)
    # und ist damit fuer urllib unbrauchbar - die Adresse deshalb selbst aus "path" bauen.
    if isinstance(item, dict):
        ref = item.get("path") or item.get("url") or ""
    else:
        ref = str(item or "")
    if not ref:
        raise RuntimeError("kein Audio in der Antwort: %s" % json.dumps(payload)[:300])
    if ref.startswith(("http://", "https://")):
        return ref, {"seedUsed": seed}
    return base + "/gradio_api/file=" + urllib.parse.quote(ref, safe=""), {"seedUsed": seed}


# ---------------------------------------------------------------- Ablauf

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--clips", default=os.path.join(HERE, "clips.json"))
    ap.add_argument("--backend", default="", choices=("",) + BACKENDS)
    ap.add_argument("--acestep-url", default=None, help="ueberschreibt die Portsuche")
    ap.add_argument("--sa3-url", default=None, help="ueberschreibt defaults.sa3.url")
    ap.add_argument("--only", default="", help="Komma-Liste von Clip-IDs")
    ap.add_argument("--kind", default="", help="nur music | loop | shot")
    ap.add_argument("--seed", type=int, default=None, help="Seed ueberschreiben (-1 = zufaellig)")
    ap.add_argument("--force", action="store_true", help="vorhandene raw/<id>.wav neu erzeugen")
    ap.add_argument("--timeout", type=int, default=3600)
    args = ap.parse_args()

    with open(args.clips, "r", encoding="utf-8") as f:
        cfg = json.load(f)
    defaults = cfg["defaults"]

    clips = cfg["clips"]
    wanted = [s.strip() for s in args.only.split(",") if s.strip()]
    if wanted:
        known = {c["id"] for c in clips}
        for w in wanted:
            if w not in known:
                sys.exit("unbekannte Clip-ID: %s" % w)
        clips = [c for c in clips if c["id"] in wanted]
    if args.kind:
        clips = [c for c in clips if c["kind"] == args.kind]
    if args.backend:
        clips = [c for c in clips if c["backend"] == args.backend]

    os.makedirs(RAW, exist_ok=True)
    todo = [c for c in clips if args.force or not os.path.exists(os.path.join(RAW, c["id"] + ".wav"))]
    print("[gen] %d Clips, %d zu erzeugen, %d vorhanden"
          % (len(clips), len(todo), len(clips) - len(todo)), flush=True)

    bases = {}
    for backend in sorted({c["backend"] for c in todo}):
        if backend == "acestep":
            bases[backend] = acestep_base(defaults["acestep"], args.acestep_url)
        else:
            bases[backend] = (args.sa3_url or defaults["sa3"]["url"]).rstrip("/")
        print("[gen] %-8s %s" % (backend, bases[backend]), flush=True)

    fails = []
    t_all = time.time()
    for i, clip in enumerate(todo, 1):
        backend = clip["backend"]
        seed = args.seed if args.seed is not None else clip["seed"]
        dst = os.path.join(RAW, clip["id"] + ".wav")
        print("[%d/%d] %-16s %-8s %3ds seed=%s ..."
              % (i, len(todo), clip["id"], backend, clip["duration"], seed), end=" ", flush=True)
        t0 = time.time()
        try:
            run = acestep_generate if backend == "acestep" else sa3_generate
            url, meta = run(bases[backend], clip, defaults[backend], seed, args.timeout)
            http_download(url, dst)
            side = {"id": clip["id"], "backend": backend, "seed": seed, "prompt": clip["prompt"],
                    "duration": clip["duration"], "sr": clip["sr"], "channels": clip["channels"],
                    "source": url}
            side.update({k: v for k, v in meta.items() if v is not None})
            with open(os.path.join(RAW, clip["id"] + ".meta.json"), "w", encoding="utf-8") as f:
                json.dump(side, f, indent=2)
            print("ok %.0fs -> %s (%.1f MB)"
                  % (time.time() - t0, os.path.basename(dst), os.path.getsize(dst) / 1e6), flush=True)
        except Exception as e:  # noqa: BLE001 - Sammelbericht ist hier nuetzlicher als ein Abbruch
            print("FEHLER nach %.0fs: %s: %s" % (time.time() - t0, type(e).__name__, e), flush=True)
            fails.append(clip["id"])

    print("[gen] fertig in %.0fs, %d ok, %d Fehler"
          % (time.time() - t_all, len(todo) - len(fails), len(fails)), flush=True)
    if fails:
        print("[gen] fehlgeschlagen: %s" % ", ".join(fails), flush=True)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
