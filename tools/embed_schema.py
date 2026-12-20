"""Render the same schema header as the stage-zero CMake build."""

from pathlib import Path
import json
import sys

schema = Path("schema/cx.schema.json").read_text(encoding="utf-8")
json.loads(schema)
if ')cx_schema"' in schema:
    raise ValueError("invalid raw string delimiter in schema")
template = Path("src/schema.hpp.in").read_text(encoding="utf-8")
sys.stdout.write(template.replace("@CX_SCHEMA@", schema))
