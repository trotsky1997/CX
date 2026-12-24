import argparse
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument("--output", required=True)
parser.add_argument("--omit-output", action="store_true")
arguments = parser.parse_args()
if not arguments.omit_output:
    output = Path(arguments.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text("export module math;\nexport int answer() { return 42; }\n", encoding="utf-8")
