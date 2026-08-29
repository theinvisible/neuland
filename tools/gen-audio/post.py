#!/usr/bin/env python3
"""Macht aus tools/gen-audio/raw/*.wav die fertigen assets/audio/**/*.ogg.

Braucht nur die Standardbibliothek plus ffmpeg (mit libvorbis).
Unter Windows liegt ein passendes ffmpeg bei Pinokio:
    H:\\pinokio\\bin\\miniforge\\Library\\bin\\ffmpeg.exe
Sonst genuegt ein ffmpeg auf dem PATH oder --ffmpeg <pfad>.

Drei Verarbeitungswege je nach clip["kind"]:

  music  Hochpass -> loudnorm -> Ein-/Ausblendung -> OGG (stereo)
  loop   Hochpass -> loudnorm -> LOOP-FOLD -> OGG
  shot   Hochpass -> loudnorm -> auf 'trim' Sekunden kuerzen + Ausblendung -> OGG

LOOP-FOLD: MusicGen und AudioGen liefern keine nahtlosen Schleifen. Aus einem Clip
der Laenge T mit Crossfade X wird

    concat( acrossfade(tail[T-X..T], head[0..X], d=X), body[X..T-X] )

Das Ergebnis ist T-X lang: sein Ende blendet in seinen eigenen Anfang, die Schleife
laeuft ohne Knacken durch.
"""
import argparse
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RAW = os.path.join(HERE, "raw")
ASSETS = os.path.abspath(os.path.join(HERE, "..", "..", "assets", "audio"))

FFMPEG_CANDIDATES = [
    r"H:\pinokio\bin\miniforge\Library\bin\ffmpeg.exe",
    os.path.expanduser(r"~\pinokio\bin\miniforge\Library\bin\ffmpeg.exe"),
]

# Gemeinsame Vorstufe: DC/Rumpeln raus, dann auf ein einheitliches Mass normalisieren.
# -18 LUFS laesst genug Luft, damit mehrere Ambiente-Layer gleichzeitig nicht clippen.
PRE = "highpass=f=35,loudnorm=I=-18:TP=-2.0:LRA=11"


def find_ffmpeg(explicit):
    if explicit:
        return explicit
    for c in FFMPEG_CANDIDATES:
        if os.path.exists(c):
            return c
    found = shutil.which("ffmpeg")
    if found:
        return found
    sys.exit("ffmpeg nicht gefunden - mit --ffmpeg <pfad> angeben")


def probe_duration(ffmpeg, path):
    """Laenge in Sekunden. ffprobe liegt neben ffmpeg, sonst aus dem ffmpeg-Log lesen."""
    probe = os.path.join(os.path.dirname(ffmpeg), "ffprobe" + (".exe" if os.name == "nt" else ""))
    if os.path.exists(probe):
        out = subprocess.run([probe, "-v", "error", "-show_entries", "format=duration",
                              "-of", "default=nw=1:nk=1", path],
                             capture_output=True, text=True, check=True)
        return float(out.stdout.strip())
    out = subprocess.run([ffmpeg, "-i", path], capture_output=True, text=True)
    for line in out.stderr.splitlines():
        if "Duration:" in line:
            h, m, s = line.split("Duration:")[1].split(",")[0].strip().split(":")
            return int(h) * 3600 + int(m) * 60 + float(s)
    raise RuntimeError("Dauer von %s nicht ermittelbar" % path)


def filter_for(clip, dur):
    """Filtergraph + Ziel-Kanalzahl fuer einen Clip."""
    kind = clip["kind"]
    if kind == "loop":
        x = float(clip["crossfade"])
        if dur < 2 * x + 1.0:
            raise RuntimeError("Clip zu kurz (%.1fs) fuer Crossfade %.1fs" % (dur, x))
        # split in head/body/tail, tail->head ueberblenden, davor stellen
        return (
            "[0:a]" + PRE + ",asplit=3[a][b][c];"
            "[a]atrim=start=0:end={x},asetpts=N/SR/TB[head];"
            "[b]atrim=start={t0},asetpts=N/SR/TB[tail];"
            "[c]atrim=start={x}:end={t0},asetpts=N/SR/TB[body];"
            "[tail][head]acrossfade=d={x}:c1=tri:c2=tri[xf];"
            "[xf][body]concat=n=2:v=0:a=1[out]"
        ).format(x=x, t0=dur - x)
    if kind == "music":
        f = float(clip.get("fade", 3.0))
        return ("[0:a]" + PRE + ",afade=t=in:st=0:d={f},afade=t=out:st={o}:d={f}[out]"
                ).format(f=f, o=max(0.0, dur - f))
    # shot: auf die gewuenschte Laenge kuerzen, letzte 0.15 s ausblenden
    t = min(float(clip.get("trim", dur)), dur)
    return ("[0:a]" + PRE + ",atrim=start=0:end={t},asetpts=N/SR/TB,"
            "afade=t=out:st={o}:d=0.15[out]").format(t=t, o=max(0.0, t - 0.15))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--clips", default=os.path.join(HERE, "clips.json"))
    ap.add_argument("--ffmpeg", default=None)
    ap.add_argument("--only", default="")
    ap.add_argument("--kind", default="")
    ap.add_argument("--force", action="store_true")
    args = ap.parse_args()

    ffmpeg = find_ffmpeg(args.ffmpeg)
    with open(args.clips, "r", encoding="utf-8") as f:
        clips = json.load(f)["clips"]

    wanted = [s.strip() for s in args.only.split(",") if s.strip()]
    if wanted:
        clips = [c for c in clips if c["id"] in wanted]
    if args.kind:
        clips = [c for c in clips if c["kind"] == args.kind]

    print("[post] ffmpeg: %s" % ffmpeg, flush=True)
    total = 0
    missing, fails = [], []
    for clip in clips:
        src = os.path.join(RAW, clip["id"] + ".wav")
        dst = os.path.join(ASSETS, clip["out"].replace("/", os.sep))
        if not os.path.exists(src):
            missing.append(clip["id"])
            continue
        if os.path.exists(dst) and not args.force and os.path.getmtime(dst) >= os.path.getmtime(src):
            print("  %-16s aktuell" % clip["id"], flush=True)
            total += os.path.getsize(dst)
            continue
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        dur = probe_duration(ffmpeg, src)
        # 'stereo effect' aus AudioCraft ist bereits stereo; Punktquellen bleiben mono.
        channels = "1" if clip["channels"] == "mono" else "2"
        cmd = [ffmpeg, "-y", "-hide_banner", "-loglevel", "error", "-i", src,
               "-filter_complex", filter_for(clip, dur), "-map", "[out]",
               "-ac", channels, "-ar", str(clip["sr"]),
               "-c:a", "libvorbis", "-q:a", str(clip["quality"]), dst]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0 or not os.path.exists(dst):
            print("  %-16s FEHLER: %s" % (clip["id"], r.stderr.strip()[:300]), flush=True)
            fails.append(clip["id"])
            continue
        size = os.path.getsize(dst)
        total += size
        print("  %-16s %5.1fs -> %-22s %6.0f KB" % (clip["id"], probe_duration(ffmpeg, dst),
                                                    clip["out"], size / 1024), flush=True)

    print("[post] gesamt %.2f MB in %s" % (total / 1e6, ASSETS), flush=True)
    if missing:
        print("[post] kein raw/<id>.wav (erst gen.py laufen lassen): %s" % ", ".join(missing), flush=True)
    if fails:
        print("[post] fehlgeschlagen: %s" % ", ".join(fails), flush=True)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
