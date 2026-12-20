"""Keep local samples, requests, downloaded weights and optimizer state out of distributions."""
from pathlib import Path
import shutil

EXAMPLE = Path(__file__).resolve().parents[1] / "examples/lfm2-dapo"
SOURCE = {"README.md", "cx.toml", ".gitignore", "model.sha256", "UNICODE-LICENSE.txt"}
FIXTURES = {"eval.jsonl", "math.jsonl", "smoke.jsonl"}


def local_input(file):
    file = Path(file)
    if file.suffix in (".safetensors", ".partial"):
        return True
    if not file.is_relative_to(EXAMPLE):
        return False
    parts = file.relative_to(EXAMPLE).parts
    if not parts:
        return False
    if parts[0] == "data":
        return len(parts) > 1 and (len(parts) != 2 or file.name not in FIXTURES)
    if parts[0] in ("src", "tools", "tests"):
        return len(parts) > 1 and file.suffix not in (".cpp", ".cu", ".cuh", ".hpp")
    return len(parts) != 1 or parts[0] not in SOURCE


def ignore_patterns(*patterns):
    standard = shutil.ignore_patterns(*patterns)

    def ignore(folder, names):
        return standard(folder, names) | {name for name in names if local_input(Path(folder) / name)}

    return ignore
