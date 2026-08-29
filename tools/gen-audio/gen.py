#!/usr/bin/env python3
"""Erzeugt die Roh-WAVs fuer assets/audio mit AudioCraft Plus (Pinokio, lokal).

Braucht nur die Python-Standardbibliothek. Die laufende AudioCraft-Plus-Instanz
(Gradio 3.50) wird ueber /run/predict angesprochen; der Queue-Websocket ist dafuer
nicht noetig. Beide Endpunkte rufen dieselbe Funktion predict_full mit 49 Inputs:

    fn_index  8 -> MusicGen  (gen_type "music")
    fn_index 14 -> AudioGen  (gen_type "audio")

Die App schreibt die Datei lokal, die Antwort liefert den Pfad -> wir kopieren nur.

Beispiele:
    python gen.py                       # alles, was in raw/ noch fehlt
    python gen.py --only amb_sea        # einen Clip
    python gen.py --kind loop --force   # alle Loops neu
    python gen.py --only wrk_mill --seed 4711
"""
import argparse
import json
import os
import shutil
import sys
import time
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
RAW = os.path.join(HERE, "raw")

FN_MUSICGEN = 8
FN_AUDIOGEN = 14


def build_data(clip, defaults, seed):
    """Die 49 Inputs von predict_full. Reihenfolge exakt wie in app.py."""
    music = clip["kind"] == "music" or clip["model"] != "medium"
    data = [
        "music" if music else "audio",   # 0  gen_type
        clip["model"],                   # 1  model
        "Default",                       # 2  decoder
        "No models found",               # 3  custom_model
        1,                               # 4  prompt_amount
        False,                           # 5  struc_prompt
        120,                             # 6  bpm
        "C",                             # 7  key
        "Major",                         # 8  scale
        "",                              # 9  global_prompt
    ]
    data += [clip["prompt"]] + [""] * 9  # 10-19 p0..p9
    data += [1] * 10                     # 20-29 d0..d9 (repeat)
    data += [
        None,                            # 30 input audio
        "sample",                        # 31 mode
        0, 0,                            # 32-33 trim start/end
        clip["duration"],                # 34 duration
        defaults["topk"],                # 35
        defaults["topp"],                # 36
        defaults["temperature"],         # 37
        clip["cfg"],                     # 38
        seed,                            # 39
        clip["overlap"],                 # 40
        None, 512, 768,                  # 41-43 background image/height/width
        "#0f0f0f", "#84cc16", "#10b981", # 44-46 waveform colors
        clip["channels"],                # 47
        str(clip["sr"]),                 # 48
    ]
    assert len(data) == 49, len(data)
    return data


def generate(clip, defaults, url, seed, timeout):
    fn = FN_MUSICGEN if (clip["kind"] == "music" or clip["model"] != "medium") else FN_AUDIOGEN
    payload = {
        "fn_index": fn,
        "data": build_data(clip, defaults, seed),
        "session_hash": "annopoc%d" % (time.time() * 1000 % 1e9),
    }
    req = urllib.request.Request(
        url.rstrip("/") + "/run/predict",
        data=json.dumps(payload).encode("utf-8"),
        headers={"Content-Type": "application/json"},
    )
    with urllib.request.urlopen(req, timeout=timeout) as r:
        out = json.loads(r.read().decode("utf-8"))
    if "data" not in out:
        raise RuntimeError("unerwartete Antwort: %s" % json.dumps(out)[:400])
    # outputs: [0] waveform-video, [1] audio_only, [2] backup, [3] file list, [4] seed
    audio = out["data"][1]
    if not audio or not audio.get("name"):
        raise RuntimeError("kein Audio in der Antwort: %s" % json.dumps(out["data"])[:400])
    return audio["name"], out["data"][4]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--clips", default=os.path.join(HERE, "clips.json"))
    ap.add_argument("--url", default=None, help="ueberschreibt defaults.url aus clips.json")
    ap.add_argument("--only", default="", help="Komma-Liste von Clip-IDs")
    ap.add_argument("--kind", default="", help="nur music | loop | shot")
    ap.add_argument("--seed", type=int, default=None, help="Seed ueberschreiben (-1 = zufaellig)")
    ap.add_argument("--force", action="store_true", help="vorhandene raw/<id>.wav neu erzeugen")
    ap.add_argument("--timeout", type=int, default=3600)
    args = ap.parse_args()

    with open(args.clips, "r", encoding="utf-8") as f:
        cfg = json.load(f)
    defaults = cfg["defaults"]
    url = args.url or defaults["url"]

    wanted = [s.strip() for s in args.only.split(",") if s.strip()]
    clips = cfg["clips"]
    if wanted:
        known = {c["id"] for c in clips}
        for w in wanted:
            if w not in known:
                sys.exit("unbekannte Clip-ID: %s" % w)
        clips = [c for c in clips if c["id"] in wanted]
    if args.kind:
        clips = [c for c in clips if c["kind"] == args.kind]

    os.makedirs(RAW, exist_ok=True)
    todo = [c for c in clips if args.force or not os.path.exists(os.path.join(RAW, c["id"] + ".wav"))]
    skipped = len(clips) - len(todo)
    print("[gen] %s | %d Clips, %d zu erzeugen, %d vorhanden" % (url, len(clips), len(todo), skipped),
          flush=True)

    fails = []
    t_all = time.time()
    for i, clip in enumerate(todo, 1):
        seed = args.seed if args.seed is not None else clip["seed"]
        dst = os.path.join(RAW, clip["id"] + ".wav")
        print("[%d/%d] %-16s %3ds seed=%s ..." % (i, len(todo), clip["id"], clip["duration"], seed),
              end=" ", flush=True)
        t0 = time.time()
        try:
            src, used = generate(clip, defaults, url, seed, args.timeout)
            shutil.copyfile(src, dst)
            with open(os.path.join(RAW, clip["id"] + ".meta.json"), "w", encoding="utf-8") as f:
                json.dump({"id": clip["id"], "seed": seed, "seedUsed": used, "prompt": clip["prompt"],
                           "model": clip["model"], "duration": clip["duration"], "sr": clip["sr"],
                           "channels": clip["channels"], "source": src}, f, indent=2)
            print("ok %.0fs -> %s (%.1f MB)" % (time.time() - t0, os.path.basename(dst),
                                                os.path.getsize(dst) / 1e6), flush=True)
        except Exception as e:  # noqa: BLE001 - Sammelbericht ist hier nuetzlicher als ein Abbruch
            print("FEHLER nach %.0fs: %s: %s" % (time.time() - t0, type(e).__name__, e), flush=True)
            fails.append(clip["id"])

    print("[gen] fertig in %.0fs, %d ok, %d Fehler" % (time.time() - t_all, len(todo) - len(fails),
                                                       len(fails)), flush=True)
    if fails:
        print("[gen] fehlgeschlagen: %s" % ", ".join(fails), flush=True)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
