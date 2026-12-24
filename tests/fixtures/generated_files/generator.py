# SPDX-License-Identifier: Apache-2.0
"""A deterministic file-producing tool used only by generated-file unit cases."""
import argparse
from pathlib import Path
import sys


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mode", choices=("seed", "source", "announce"), required=True)
    parser.add_argument("--input", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--source", type=Path)
    parser.add_argument("--header", type=Path)
    parser.add_argument("--depfile", type=Path)
    args = parser.parse_args()
    if args.mode == "announce":
        print("generator fixture")
        return 0
    value = args.input.read_text(encoding="utf-8").strip() if args.input else "42"
    if args.mode == "seed":
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(value + "\n", encoding="utf-8")
    else:
        args.source.parent.mkdir(parents=True, exist_ok=True)
        args.header.parent.mkdir(parents=True, exist_ok=True)
        args.header.write_text("int generated_value();\n", encoding="utf-8")
        args.source.write_text("int generated_value() { return " + str(int(value)) + "; }\n", encoding="utf-8")
    if args.depfile:
        output = args.source if args.mode == "source" else args.output
        args.depfile.write_text(str(output) + ": " + str(args.input) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
