# Model evaluation (round 3)

Compares two pretrained guitar transcription models with FretLogic's Basic Pitch chain. The
scoring is `fl_bench`'s own `scoreTab`; model notes are read with `fl_bench --notes`.
Results and the recommendation: [ideas/takmaling-resultat.md](../../ideas/takmaling-resultat.md).

Gitignored folders: `_ext/` (cloned code), `_weights/` (checkpoints), `_data/` (datasets),
`_out/` (clips, note CSVs, results), `*/.venv/`.

| Model | Code | Weights | Trained on |
|---|---|---|---|
| xavriley guitar model (`guitar-gaps.pth`, 99 MB) | [hf_midi_transcription](https://github.com/xavriley/hf_midi_transcription) @ `96f6797`, MIT | MIT | GAPS (classical guitar) |
| guitab E25 (24.8 MB) | [DanieleMorotti/guitab](https://github.com/DanieleMorotti/guitab) @ `b2537dc`, MIT | CC BY-NC-SA 4.0 | GuitarSet players 00-03, GAPS, SynthTab, private data |
| MuScriptor small / medium (412 MB / 1.2 GB) | [muscriptor](https://github.com/muscriptor/muscriptor) 0.4.0 (PyPI), MIT | CC BY-NC 4.0, gated: accept the terms on Hugging Face | Multi-instrument (MuScriptor paper, arXiv 2607.08168) |

## Setup (once)

```sh
# xavriley: the uv project in xavriley/ pins the GitHub package (not on PyPI)
cd research/model_eval/xavriley && uv sync && cd ../../..

# guitab: clone and make its own Python 3.11 venv (its README)
git clone https://github.com/DanieleMorotti/guitab research/model_eval/_ext/guitab
cd research/model_eval/_ext/guitab
git checkout b2537dcd1ad68fa2c1cde35496a353b0a33081d6
uv venv .venv --python 3.11
uv pip install --python .venv/Scripts/python.exe -r requirements.txt
uv pip install --python .venv/Scripts/python.exe -e . --no-deps
cd ../../../..

# MuScriptor: accept the terms on huggingface.co/MuScriptor/muscriptor-small (and -medium) with
# your own account, log in once (the token stays in your Hugging Face cache), then
cd research/model_eval/muscriptor && uv sync --python 3.12 && uvx hf auth login && cd ../../..
```

## Benchmark songs

From the repo root, after `.\build.cmd` and `sh benchmark/fetch_media.sh`:

```sh
uv run --no-project --with soundfile --with numpy python research/model_eval/prep_clips.py
(cd research/model_eval/xavriley && PYTHONUTF8=1 HF_HOME=../_weights/hf uv run python run.py)
research/model_eval/_ext/guitab/.venv/Scripts/python.exe research/model_eval/guitab_run.py
(cd research/model_eval/muscriptor && uv run python run.py small && uv run python run.py medium)
uv run --no-project python research/model_eval/evaluate.py      # table + _out/results.json
```

Levels (`fl_bench --notes-level`):

- `raw`: the notes as they come; onsets within 35 ms = one event.
- `quant`: no clean-up rules, but techniques, dynamics, tempo, quantisation and fingering.
- `full`: today's whole chain.

## GuitarSet subset

1. Download `annotation.zip` and `audio_mono-mic.zip` from Zenodo record 3371780 (CC BY 4.0)
   to `_data/guitarset/`.
2. Unpack the 10 tracks `05_{BN1-129-Eb,Funk1-97-C,Jazz1-130-D,Rock1-90-C#,SS1-68-E}_{comp,solo}`
   (`.jams` and `_mic.wav`) into `_data/guitarset/sub/`.
3. Prepare the references and audio, and run the models:

   ```sh
   G="uv run --no-project --with mir_eval --with numpy --with scipy python research/model_eval/guitarset.py"
   $G prep
   (cd research/model_eval/xavriley && FL_EVAL_SET=gs PYTHONUTF8=1 HF_HOME=../_weights/hf uv run python run.py)
   FL_EVAL_SET=gs research/model_eval/_ext/guitab/.venv/Scripts/python.exe research/model_eval/guitab_run.py
   ```

4. Export the Basic Pitch notes. Do the same with `--notes <model csv> --notes-level quant|full`
   for the `<model>_quant` and `<model>_full` folders.

   ```sh
   mkdir -p research/model_eval/_out/gs_notes/basic_pitch_raw research/model_eval/_out/gs_notes/basic_pitch_full
   cd build && for d in ../research/model_eval/_out/guitarset/*/; do t=$(basename $d)
     ./fl_bench.exe "$d/reference.json" --notes-level raw --export-notes "../research/model_eval/_out/gs_notes/basic_pitch_raw/$t.csv"
     ./fl_bench.exe "$d/reference.json" --export-notes "../research/model_eval/_out/gs_notes/basic_pitch_full/$t.csv"
   done; cd ..
   ```

5. Score: `$G score` (mir_eval onset ±50 ms, no offset, plus inner-voice recall).

Timing files: `_out/notes/<model>/timing_clean.json` holds the run that had the machine to
itself. `timing_contended.json` (both models running at once) is not used in the report.
