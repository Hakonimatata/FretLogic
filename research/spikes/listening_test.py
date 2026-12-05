"""Listening test: built-in Karplus-Strong voice (A) vs FluidSynth + GM SoundFont (B).

Renders the same guitar phrase with both approaches to spikes/out/ as WAV files
with matched loudness. Option B is only used here for comparison; FluidSynth and
the SoundFont are not part of the application.

Run:  uv run python spikes/listening_test.py
"""

from __future__ import annotations

import struct
import subprocess
import sys
from pathlib import Path

import numpy as np
import soundfile as sf

from fretlogic.domain.instrument import FretPosition, Instrument
from fretlogic.playback.karplus import PROFILES, KarplusStrongGuitar
from fretlogic.playback.performance import PerformanceNote, render_performance

ROOT = Path(__file__).resolve().parent
OUT = ROOT / "out"
FLUIDSYNTH = next((ROOT / "_downloads" / "fluidsynth").rglob("fluidsynth.exe"), None)
SOUNDFONT = ROOT / "_downloads" / "sf2" / "GeneralUser-GS.sf2"
SR = 44100
GUITAR = Instrument()

# (string, fret) shapes, low to high strings
C = [(5, 3), (4, 2), (3, 0), (2, 1), (1, 0)]
AM = [(5, 0), (4, 2), (3, 2), (2, 1), (1, 0)]
F = [(4, 3), (3, 2), (2, 1), (1, 1)]
G = [(6, 3), (5, 2), (4, 0), (3, 0), (2, 0), (1, 3)]
E = [(6, 0), (5, 2), (4, 2), (3, 1), (2, 0), (1, 0)]


def phrase() -> list[PerformanceNote]:
    notes: list[PerformanceNote] = []
    t = 0.0
    eighth = 0.25  # 120 BPM

    def add(string: int, fret: int, start: float, dur: float, vel: float = 0.75) -> None:
        pitch = GUITAR.pitch_at(FretPosition(string, fret))
        notes.append(PerformanceNote(string, fret, pitch, start, dur, vel))

    # 1) Fingerpicked arpeggios C - Am - F - G
    for shape in (C, AM, F, G):
        order = [0, 2, 1, 3, 4 % len(shape), 2, 3, 1]
        for k, idx in enumerate(order):
            s, f = shape[min(idx, len(shape) - 1)]
            add(s, f, t + k * eighth, 4 * eighth, 0.65 + 0.1 * (k % 2 == 0))
        t += 8 * eighth
    # 2) Strummed chords: E major down, down-up pattern
    for k, (direction, vel) in enumerate([(1, 0.9), (1, 0.8), (-1, 0.6), (1, 0.85)]):
        shape = E if direction > 0 else list(reversed(E))
        for j, (s, f) in enumerate(shape):
            add(s, f, t + k * 2 * eighth + j * 0.012, 2 * eighth, vel)
    t += 8 * eighth + 0.5
    # 3) Single-note lick in 5th position (A minor pentatonic)
    lick = [(1, 5), (1, 8), (2, 5), (2, 8), (3, 5), (3, 7), (4, 5), (4, 7), (3, 7), (2, 5), (1, 5)]
    for k, (s, f) in enumerate(lick):
        add(s, f, t + k * eighth / 2 * 1.0, eighth / 2 * 1.4, 0.8)
    t += len(lick) * eighth / 2 + 0.25
    add(3, 7, t, 1.5, 0.85)  # D on G string, held
    return notes


def normalize(x: np.ndarray, rms_db: float = -20.0) -> np.ndarray:
    rms = np.sqrt(np.mean(x**2)) or 1.0
    y = x * (10 ** (rms_db / 20.0) / rms)
    peak = np.max(np.abs(y))
    return y / peak * 0.98 if peak > 0.98 else y


def write_midi(notes: list[PerformanceNote], path: Path, program: int) -> None:
    """Minimal Standard MIDI File (format 0) writer, for this spike only."""
    ppq, bpm = 480, 120.0

    def ticks(seconds: float) -> int:
        return int(round(seconds * bpm / 60.0 * ppq))

    def varlen(v: int) -> bytes:
        buf = [v & 0x7F]
        v >>= 7
        while v:
            buf.append((v & 0x7F) | 0x80)
            v >>= 7
        return bytes(reversed(buf))

    events: list[tuple[int, int, bytes]] = []
    for n in notes:
        vel = max(1, min(127, int(n.velocity * 127)))
        events.append((ticks(n.start_s), 1, bytes([0x90, n.pitch, vel])))
        events.append((ticks(n.start_s + n.duration_s), 0, bytes([0x80, n.pitch, 0])))
    events.sort(key=lambda e: (e[0], e[1]))
    tempo = int(60_000_000 / bpm)
    track = b"\x00\xff\x51\x03" + tempo.to_bytes(3, "big") + b"\x00" + bytes([0xC0, program])
    now = 0
    for tick, _, data in events:
        track += varlen(tick - now) + data
        now = tick
    track += b"\x00\xff\x2f\x00"
    path.write_bytes(
        b"MThd"
        + struct.pack(">IHHH", 6, 0, 1, ppq)
        + b"MTrk"
        + struct.pack(">I", len(track))
        + track
    )


def main() -> int:
    OUT.mkdir(parents=True, exist_ok=True)
    notes = phrase()
    for profile in PROFILES:
        voice = KarplusStrongGuitar(profile, SR)
        audio = render_performance(notes, voice, GUITAR.string_count)
        name = f"A_builtin_{profile.name.lower().replace(' ', '_')}.wav"
        sf.write(OUT / name, normalize(audio), SR, subtype="PCM_16")
        print("wrote", OUT / name)

    if FLUIDSYNTH is None or not SOUNDFONT.exists():
        print("FluidSynth or SoundFont missing; skipping option B")
        return 0
    for program, label in ((25, "steel"), (27, "clean_electric"), (24, "nylon")):
        mid = OUT / f"phrase_{label}.mid"
        raw = OUT / f"_raw_{label}.wav"
        write_midi(notes, mid, program)
        subprocess.run(
            [
                str(FLUIDSYNTH),
                "-ni",
                "-q",
                "-g",
                "0.6",
                "-r",
                str(SR),
                "-F",
                str(raw),
                str(SOUNDFONT),
                str(mid),
            ],
            check=True,
        )
        audio, _ = sf.read(raw, dtype="float32")
        mono = audio.mean(axis=1) if audio.ndim == 2 else audio
        out = OUT / f"B_fluidsynth_gm_{label}.wav"
        sf.write(out, normalize(mono), SR, subtype="PCM_16")
        raw.unlink()
        print("wrote", out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
