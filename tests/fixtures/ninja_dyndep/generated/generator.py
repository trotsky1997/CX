"""Fixture action, never launched by migration unit/CLI cases."""
from pathlib import Path
import sys

seed, source, header = map(Path, sys.argv[1:])
value = int(seed.read_text(encoding="utf-8"))
header.write_text("#pragma once\n#define GENERATED_ANSWER " + str(value) + "\n", encoding="utf-8")
source.write_text('#include "generated.hpp"\n#include "config.hpp"\n'
                  'int main() { return GENERATED_ANSWER - DECLARED_ANSWER; }\n', encoding="utf-8")
