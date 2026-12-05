"""Exports xavriley's guitar model (guitar-gaps.pth, MIT) to ONNX for FretLogic.

The network is Kong et al.'s Regress_onset_offset_frame_velocity_CRNN from
piano_transcription_inference (MIT), log-mel front end included: input (batch, 160000)
audio at 16 kHz (10 s segments), outputs (batch, 1001, 88) reg_onset, reg_offset, frame
and velocity rolls at 100 frames/s, bin 0 = MIDI 21. The note post-processing
(RegressionPostProcessor) is ported to C++ in src/analysis/guitar_model.cpp.

Checks that ONNX Runtime reproduces PyTorch on a real recording segment and writes
resources/models/guitar_gaps.onnx (about 99 MB, gitignored).

    sh tools/fetch_guitar_model.sh   (from the repo root)
"""
import sys
from pathlib import Path

import numpy as np
import torch
from huggingface_hub import hf_hub_download

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
OUT = ROOT / "resources" / "models" / "guitar_gaps.onnx"
REPO = "xavriley/midi-transcription-models"
REVISION = "b7bec65a2b860aca72856b0feef58b5df407b777"  # the snapshot measured in ideas/takmaling-resultat.md
SEGMENT = 160000
NAMES = ["reg_onset", "reg_offset", "frame", "velocity"]


class Wrapper(torch.nn.Module):
    def __init__(self, model):
        super().__init__()
        self.model = model

    def forward(self, audio):
        d = self.model(audio)
        return d["reg_onset_output"], d["reg_offset_output"], d["frame_output"], d["velocity_output"]


def main():
    from piano_transcription_inference.models import Regress_onset_offset_frame_velocity_CRNN

    ckpt = hf_hub_download(REPO, "guitar-gaps.pth", revision=REVISION)
    model = Regress_onset_offset_frame_velocity_CRNN(frames_per_second=100, classes_num=88)
    state = torch.load(ckpt, map_location="cpu", weights_only=False)["model"]
    # strict=False exactly like PianoTranscription; report what does not match.
    res = model.load_state_dict(state, strict=False)
    print("missing keys:", res.missing_keys)
    print("unexpected keys:", res.unexpected_keys)
    model.eval()
    wrapped = Wrapper(model).eval()

    OUT.parent.mkdir(parents=True, exist_ok=True)
    dummy = torch.zeros(1, SEGMENT)
    torch.onnx.export(wrapped, (dummy,), str(OUT), input_names=["audio"], output_names=NAMES,
                      dynamic_axes={"audio": {0: "batch"}, **{n: {0: "batch"} for n in NAMES}},
                      opset_version=17, dynamo=False)
    print(f"wrote {OUT} ({OUT.stat().st_size / 1e6:.1f} MB)")

    # Verify on two real segments (or noise when the clips are missing).
    import onnxruntime as ort
    clip = HERE.parent / "_out" / "clips" / "fireflies.wav"
    if clip.exists():
        import librosa
        audio, _ = librosa.load(str(clip), sr=16000)
        x = np.stack([audio[SEGMENT:2 * SEGMENT], audio[2 * SEGMENT:3 * SEGMENT]]).astype(np.float32)
    else:
        x = (np.random.default_rng(0).standard_normal((2, SEGMENT)) * 0.1).astype(np.float32)
    with torch.no_grad():
        ref = [t.numpy() for t in wrapped(torch.from_numpy(x))]
    sess = ort.InferenceSession(str(OUT), providers=["CPUExecutionProvider"])
    got = sess.run(NAMES, {"audio": x})
    worst = 0.0
    for n, a, b in zip(NAMES, ref, got):
        d = float(np.abs(a - b).max())
        worst = max(worst, d)
        print(f"{n}: shape {b.shape}, max |torch - onnx| = {d:.2e}")
    if worst > 1e-3:
        sys.exit("ONNX output differs from PyTorch")


if __name__ == "__main__":
    main()
