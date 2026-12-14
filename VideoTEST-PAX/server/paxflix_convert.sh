#!/bin/bash
# paxflix_convert.sh - lehci verze filmu ESPFLIX pro PAX S920 (VideoTEST)
# Spoustet na serveru ok1kpi.cz (ucet ok1vhb):  nohup nice -n 15 bash ~/paxflix_convert.sh > ~/paxflix_convert.log 2>&1 &
#
# Vstup : ~/public_html/media/<slug>/video.ts (MPEG-1 352x192 + SBC) a audio.mp3 (48 kHz mono)
# Vystup: ~/public_html/paxflix/<slug>/video.ts
#   MPEG-TS, video PID 0x100 = MPEG-1 320x176, max 25 fps, ~450 kbit/s, jen I+P snimky (bez B), klicovy snimek 1x/s
#           zvuk  PID 0x101 = MP2 mono 32 kHz 64 kbit/s (PAX hraje 32 kHz -> bez prevzorkovani)
# Celkem ~520 kbit/s (puvodne ~1000-1450) -> asi 2,9 GB pro vsech 14 filmu.
# Hotove filmy se preskakuji (lze spustit znovu po preruseni). Prubeh: ~/paxflix_convert.log
set -u
SRC=~/public_html/media
DST=~/public_html/paxflix
mkdir -p "$DST"
for d in "$SRC"/*/; do
    slug=$(basename "$d")
    [ -f "$d/video.ts" ] && [ -f "$d/audio.mp3" ] || { echo "== $slug: chybi video.ts nebo audio.mp3, preskakuji"; continue; }
    out="$DST/$slug/video.ts"
    [ -s "$out" ] && { echo "== $slug: uz hotovo"; continue; }
    mkdir -p "$DST/$slug"
    # snimkova frekvence zdroje -> 24 nebo 25 (MPEG-1 jine nizke hodnoty neumi; 30 fps zbytecne zatezuje PAX)
    fr=$(ffprobe -v error -select_streams v:0 -show_entries stream=r_frame_rate -of csv=p=0 "$d/video.ts" | head -n1)
    fps=24; case "$fr" in 25/1|50/1) fps=25 ;; esac
    echo "== $slug: zdroj $fr fps -> $fps fps, start $(date +%T)"
    ffmpeg -hide_banner -nostdin -loglevel error -y \
        -i "$d/video.ts" -i "$d/audio.mp3" -map 0:v:0 -map 1:a:0 \
        -vf "scale=320:176,fps=$fps" -c:v mpeg1video -b:v 450k -maxrate 650k -bufsize 900k -bf 0 -g $fps \
        -c:a mp2 -ac 1 -ar 32000 -b:a 64k \
        -f mpegts -mpegts_start_pid 0x100 "$out.part" \
      && mv "$out.part" "$out" \
      && echo "   hotovo $(date +%T), $(du -h "$out" | cut -f1)" \
      || { echo "   CHYBA"; rm -f "$out.part"; }
done
echo "== vse hotovo $(date)"; du -sh "$DST"
