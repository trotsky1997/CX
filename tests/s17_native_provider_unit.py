#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure provider-only trace/BMI refusal guards; no synthetic accepted BMI."""
from pathlib import Path
import tempfile
import unittest

from s17_native_provider_cli import NEGATIVE, exact_provider_diagnostic
from s17_native_provider_observe import read_bmi, MAGIC
from s17_native_provider_trace import provider_trace, reject_provider_publication


class ProviderGateUnit(unittest.TestCase):
    def test_exact_provider_only_action_and_distinct_paths(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            driver = root / "sdk/bin/cxc"
            sdk = root / "sdk"
            out = root / ".cx/native-provider/fresh"
            argv = [str(driver), "--backend=native", "--strict", "-nostdinc", "-nostdinc++",
                    "-std=c++26", f"--sysroot={sdk / 'sysroot'}", "--module-provider=sdk_provider",
                    f"--module-bmi={out / 'provider.bmi'}", f"--module-facts={out / 'provider.json'}",
                    f"--safety-report={out / 'safety.jsonl'}", "-c", str(root / "provider.cppm"),
                    "-o", str(out / "provider.o")]
            row = {"exe": str(driver), "argv": argv}
            action = provider_trace([row], driver, root, sdk)
            self.assertEqual(action["bmi"], out / "provider.bmi")
            self.assertEqual(action["object"], out / "provider.o")
            reject_provider_publication(action)
            for invalid in (argv + ["--module-import=other"], argv + ["--linker=cxclinker"],
                            [a.replace("sdk_provider", "wrong") if a.startswith("--module-provider=") else a for a in argv],
                            [a.replace("provider.bmi", "provider.o") if a.startswith("--module-bmi=") else a for a in argv]):
                with self.assertRaises(AssertionError):
                    provider_trace([{"exe": str(driver), "argv": invalid}], driver, root, sdk)
            out.mkdir(parents=True)
            (out / "provider.bmi").write_bytes(b"inert receipt, not a BMI")
            with self.assertRaises(AssertionError):
                reject_provider_publication(action)

    def test_bounded_inert_malformed_bmi_reader_data(self):
        for data in (b"", MAGIC, b"text instead of BMI" + bytes(30),
                     MAGIC + bytes(28), MAGIC + (2).to_bytes(4, "little") + bytes(24)):
            with self.assertRaises(ValueError):
                read_bmi(data)

    def test_target_header_rejects_before_record_read(self):
        # Inert invalid target tag, not a fabricated accepted BMI.
        header = MAGIC + (1).to_bytes(4, "little") + (2).to_bytes(4, "little") + bytes(20)
        with self.assertRaisesRegex(ValueError, "unsupported provider BMI target"):
            read_bmi(header)

    def test_precise_provider_source_diagnostics(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = root / "provider.cppm"
            for _, line, message in NEGATIVE:
                row = f"ERROR: {source}:{line}:12: {message}"
                self.assertEqual(exact_provider_diagnostic(row, source, line, message), [row])
                self.assertFalse(exact_provider_diagnostic(row, source, line + 1, message))
                self.assertFalse(exact_provider_diagnostic(
                    row.replace(str(source), str(root / "wrong.cppm")), source, line, message))
                self.assertFalse(exact_provider_diagnostic(
                    row.replace(message, "unrelated provider error"), source, line, message))


if __name__ == "__main__":
    unittest.main()
