#!/usr/bin/env python3
"""Macht aus tools/gen-audio/raw/*.wav die fertigen assets/audio/**/*.ogg.

Braucht nur die Standardbibliothek plus ffmpeg (mit libvorbis).
Unter Windows liegt ein passendes ffmpeg bei Pinokio:
    H:\\pinokio\\bin\\miniforge\\Library\\bin\\ffmpeg.exe
Sonst genuegt ein ffmpeg auf dem PATH oder --ffmpeg <pfad>.

Drei Verarbeitungswege je nach clip["kind"]:

  music  Hochpass -> loudnorm -> Ein-/Ausblendung -> Pegeldecke -> OGG (stereo)
  loop   Hochpass -> loudnorm -> LOOP-FOLD -> Pegeldecke -> OGG
  shot   Hochpass -> loudnorm -> Stueck ab 'start' auf 'trim' + Ausblendung -> Pegeldecke -> OGG

LOOP-FOLD: kein Generator liefert nahtlose Schleifen. Aus einem Clip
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

# libvorbis kann bei transientem Mono-Material (Axtschlag, Hammer, Webstuhl) deutlich ueber
# den Eingangspegel hinausschiessen - gemessen bis +3,4 dB. Das ist keine Kosmetik: die
# Schleifen und One-Shots gehen im Spiel durch stb_vorbis_decode_filename(), also durch
# int16, und alles ueber Vollaussteuerung wird dort hart abgeschnitten. Deshalb wird der
# Spitzenwert an der FERTIGEN Datei gemessen und bei Bedarf einmal mit statischer
# Verstaerkung nachgezogen - vor dem Kodieren zu messen hilft nicht, der Ausschlag entsteht
# erst im Encoder.
CEIL_DB = -1.0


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


def peak_db(ffmpeg, path):
    """Hoechster Sample-Wert einer fertigen Datei in dBFS (nicht True Peak)."""
    r = subprocess.run([ffmpeg, "-hide_banner", "-nostats", "-i", path,
                        "-af", "astats=metadata=1:reset=0", "-f", "null", "-"],
                       capture_output=True, text=True)
    peaks = []
    for line in r.stderr.splitlines():
        if "Peak level dB:" in line:
            try:
                peaks.append(float(line.rsplit(":", 1)[1]))
            except ValueError:
                pass
    return max(peaks) if peaks else None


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
    # shot: das brauchbare Stueck herausschneiden, letzte 0.15 s ausblenden.
    # 'start' > 0 braucht z. B. die Fanfare, die ACE-Step erst nach dem Vorlauf spielt.
    s = max(0.0, min(float(clip.get("start", 0.0)), dur))
    t = min(float(clip.get("trim", dur - s)), dur - s)
    return ("[0:a]" + PRE + ",atrim=start={s}:end={e},asetpts=N/SR/TB,"
            "afade=t=out:st={o}:d=0.15[out]").format(s=s, e=s + t, o=max(0.0, t - 0.15))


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
        # Punktquellen bleiben mono - Stereo liesse sich zur Laufzeit nicht mehr schwenken.
        channels = "1" if clip["channels"] == "mono" else "2"
        base = filter_for(clip, dur)

        def encode(trim_db):
            graph, label = base, "[out]"
            if trim_db:
                graph += ";[out]volume=%.2fdB[outc]" % trim_db
                label = "[outc]"
            return subprocess.run([ffmpeg, "-y", "-hide_banner", "-loglevel", "error", "-i", src,
                                   "-filter_complex", graph, "-map", label,
                                   "-ac", channels, "-ar", str(clip["sr"]),
                                   "-c:a", "libvorbis", "-q:a", str(clip["quality"]), dst],
                                  capture_output=True, text=True)

        r, trim = encode(0.0), 0.0
        if r.returncode == 0 and os.path.exists(dst):
            peak = peak_db(ffmpeg, dst)
            if peak is not None and peak > CEIL_DB:
                trim = CEIL_DB - peak
                r = encode(trim)
        if r.returncode != 0 or not os.path.exists(dst):
            print("  %-16s FEHLER: %s" % (clip["id"], r.stderr.strip()[:300]), flush=True)
            fails.append(clip["id"])
            continue
        size = os.path.getsize(dst)
        total += size
        note = "" if not trim else "  (%.1f dB Reserve)" % trim
        print("  %-16s %5.1fs -> %-22s %6.0f KB%s" % (clip["id"], probe_duration(ffmpeg, dst),
                                                      clip["out"], size / 1024, note), flush=True)

    print("[post] gesamt %.2f MB in %s" % (total / 1e6, ASSETS), flush=True)
    if missing:
        print("[post] kein raw/<id>.wav (erst gen.py laufen lassen): %s" % ", ".join(missing), flush=True)
    if fails:
        print("[post] fehlgeschlagen: %s" % ", ".join(fails), flush=True)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
