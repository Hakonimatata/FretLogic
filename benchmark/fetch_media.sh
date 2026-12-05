#!/bin/sh
# Downloads the benchmark recordings (not in git: copyrighted) into benchmark/media/.
# Needs uv (https://docs.astral.sh/uv/); yt-dlp and ffmpeg (imageio-ffmpeg) are fetched by uvx.
#
#   sh benchmark/fetch_media.sh
set -e
ROOT="$(cd "$(dirname "$0")" && pwd)"
MEDIA="$ROOT/media"
mkdir -p "$MEDIA"

fetch() {  # name youtube-id
    name="$1"; id="$2"
    if [ -f "$MEDIA/$name.wav" ]; then echo "$name.wav already present"; return; fi
    echo "Downloading $name ..."
    uvx yt-dlp -f 140 -o "$MEDIA/$name.m4a" "https://www.youtube.com/watch?v=$id"
    FFMPEG="$(uvx --from imageio-ffmpeg python -c 'import imageio_ffmpeg; print(imageio_ffmpeg.get_ffmpeg_exe())')"
    "$FFMPEG" -y -loglevel error -i "$MEDIA/$name.m4a" -ac 1 -ar 44100 "$MEDIA/$name.wav"
    echo "Wrote $MEDIA/$name.wav"
}

fetch army_dreamers PJILKqIUPh4
fetch loneliness 3QX1X1RdF3U
fetch twenty_one_guns s0mHMk0m1Lk
fetch the_odyssey THM8liAy6kM
fetch fireflies CDHjy3hCu1E
fetch sadness_and_sorrow 1e6F_Ud_q4E
