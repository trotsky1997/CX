#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure importer trace/refusal contracts, no simulated compiler success."""
from pathlib import Path
import tempfile
import unittest

from s18_native_importer_cli import source_diagnostic, strict_policy_diagnostic
from s18_native_importer_trace import importer_trace, no_new_importer_artifacts


class ImporterGate(unittest.TestCase):
    def test_importer_action_exact_mapping_sdk_source_and_mode(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            sdk = root / "sdk"
            driver = sdk / "bin/cxc"
            source = root / "app/main.cpp"
            bmi, obj, facts = (root / name for name in ("provider.bmi", "importer.o", "importer.json"))
            argv = [str(driver), "--backend=native", "-nostdinc", "-nostdinc++", "-std=c++26",
                    f"--sysroot={sdk / 'sysroot'}", f"--module-import=sdk_provider={bmi}",
                    f"--module-import-facts={facts}", "-c", str(source), "-o", str(obj)]
            def check(row, strict=False):
                return importer_trace([{"exe": str(driver), "argv": row}], driver, root, sdk,
                                      source, obj, facts, ("sdk_provider", bmi), strict)
            self.assertEqual(check(argv)["argv"], argv)
            self.assertEqual(check(argv + ["--strict"], True)["argv"], argv + ["--strict"])
            for invalid in (argv + ["--strict"], argv + ["--module-provider=sdk_provider"],
                            argv + ["--module-import=other=unknown.bmi"], argv + ["-fmodule-file=fake.gcm"],
                            argv + ["--linker=cxclinker"], argv + [str(root / "provider.cppm")],
                            [a.replace("sdk_provider=", "other=") for a in argv],
                            [a.replace("importer.json", "other.json") for a in argv]):
                with self.assertRaises(AssertionError):
                    check(invalid)

    def test_precise_source_refusal(self):
        src = Path("/actual/app/main.cpp")
        reason = "no explicit native module BMI mapping for other_provider"
        row = f"ERROR: {src}:2:1: {reason}"
        self.assertEqual(source_diagnostic(row, src, 2, reason), [row])
        pretty = f"error {reason}\n  --> app/main.cpp:2:1"
        self.assertEqual(source_diagnostic(pretty, src, 2, reason), [pretty])
        for invalid in (pretty.replace(":2:1", ":3:1"),
                        pretty.replace("app/main.cpp", "other/main.cpp"),
                        pretty.replace(reason, "unrelated"),
                        pretty.replace("\n  -->", "\nerror unrelated\n  -->")):
            self.assertFalse(source_diagnostic(invalid, src, 2, reason))
        for invalid in (row.replace(":2:1", ":3:1"), row.replace(reason, "unrelated"),
                        row.replace(str(src), "/other/not-main.cpp")):
            self.assertFalse(source_diagnostic(invalid, src, 2, reason))

    def test_exact_strict_policy_refusal_without_invented_location(self):
        src = Path("/actual/app/main.cpp")
        reason = "native module importer cannot prove imported body safety in Strict mode"
        row = f"cx[safety] Native ABI/symbol Strict rejected {src}: ERROR: {reason}"
        self.assertEqual(strict_policy_diagnostic(row, src, reason), [row])
        for invalid in (row.replace(str(src), "/elsewhere/app/main.cpp"),
                        row.replace(reason, "unrelated"), row.replace("cx[safety]", "cx[other]"),
                        row + " unrelated suffix"):
            self.assertFalse(strict_policy_diagnostic(invalid, src, reason))

    def test_refused_import_has_no_new_artifacts(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            obj, facts, safety = [root / name for name in ("importer.o", "facts.json", "safety.jsonl")]
            no_new_importer_artifacts(obj, facts, safety)
            for path in (obj, facts, safety):
                path.write_text("inert test marker, not an artifact")
                with self.assertRaises(AssertionError):
                    no_new_importer_artifacts(obj, facts, safety)
                path.unlink()


if __name__ == "__main__":
    unittest.main()
