#!/bin/sh
# Creates resources/models/guitar_gaps.onnx (about 99 MB, not in git): downloads
# xavriley's guitar model (MIT) from Hugging Face at a pinned snapshot, exports it to
# ONNX and checks the export against PyTorch. Needs uv. The next build copies the file
# to build/models/, where FretLogic and fl_bench find it.
set -e
cd "$(dirname "$0")/../research/model_eval/xavriley"
PYTHONUTF8=1 HF_HOME=../_weights/hf uv run --with onnx --with onnxruntime python export_onnx.py
