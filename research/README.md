# FretLogic research workspace

Python reference implementation and technical spikes used to design the C++ application.
This code is **not shipped**. Use it for offline evaluation and experiments.

- `src/fretlogic/` holds the reference algorithms (pitch, fretboard, timing, synth, Basic Pitch decoding).
- `spikes/basic_pitch_spike.py` validates Basic Pitch over ONNX Runtime on Windows (speed and accuracy).
- `spikes/listening_test.py` renders A/B WAVs to `spikes/out/`: built-in Karplus-Strong
  vs. FluidSynth with a GM SoundFont.

```bash
uv sync
uv run pytest
uv run python spikes/listening_test.py
```
