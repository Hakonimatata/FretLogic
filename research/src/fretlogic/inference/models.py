"""Locating bundled model files (works from source and from a packaged build)."""

from __future__ import annotations

from pathlib import Path

from fretlogic.resources import resource_path


class ModelMissingError(FileNotFoundError):
    """A required model file is not installed."""


def model_path(relative: str) -> Path:
    return resource_path("models") / relative
