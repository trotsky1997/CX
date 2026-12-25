"""Source-ready contract fixture for Lane 16A.

This deliberately does not simulate cx.model or invent a native CLI. It checks
that the real focused C++ fixture still contains the documented controls. Run
the native fixture only when the owning lane supplies its real compiler/runner.
"""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "tests" / "model_u8string_json.cpp"


class ModelJsonOwnershipSourceContract(unittest.TestCase):
    def setUp(self):
        self.source = SOURCE.read_text(encoding="utf-8")

    def test_positive_owning_round_trip_controls_are_present(self):
        for marker in (
            "validate_json<TextRecord>(input)",
            "input.assign(input.size(), 'x')",
            "model->label == u8\"é😃\"",
            "validate_json<TextRecord>(*output)",
            "R\"(\"a\\u0000b\")\"",
            "schema_.find(\"\\\"minLength\\\":2\")",
        ):
            self.assertIn(marker, self.source)

    def test_negative_type_length_and_utf8_controls_are_present(self):
        for marker in (
            '"string_too_short"',
            '"string_too_long"',
            '"string_type"',
            '"string_unicode"',
            "invalid.error().errors[0].offset == 2",
            "location({std::size_t(1)})",
        ):
            self.assertIn(marker, self.source)


if __name__ == "__main__":
    unittest.main()
