"""Source-only CLI fixture. Supply a previously built executable with --cxlint."""
import argparse
import json
import pathlib
import subprocess
import tempfile


def invoke(executable, *args, data=None):
    return subprocess.run([str(executable), *args], input=data, text=True,
                          capture_output=True, check=False)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxlint", required=True, type=pathlib.Path)
    args = parser.parse_args()
    exe = args.cxlint
    with tempfile.TemporaryDirectory() as directory:
        source = pathlib.Path(directory) / "sample.cpp"
        source.write_text("int main(){\treturn 1/2;}\n", encoding="utf-8")
        result = invoke(exe, "--json", str(source))
        assert result.returncode == 0, result.stderr
        report = json.loads(result.stdout)
        assert report["format"] == "cxlint/1"
        assert all(isinstance(f["offset"], int) and isinstance(f["severity"], str)
                   for f in report["findings"])
        checks = invoke(exe, "--list-checks", "--json")
        assert checks.returncode == 0
        assert "checks" in json.loads(checks.stdout)
        piped = invoke(exe, "--json", "-", data="int main() {}\n")
        assert piped.returncode == 0 and json.loads(piped.stdout)["file"] == "<stdin>"
        assert invoke(exe, "--version").returncode == 0
        capability = invoke(exe, "--capabilities")
        assert capability.returncode == 0 and json.loads(capability.stdout)["externalProvider"] is False

        source.write_text("void f() { maybe.value(); certain.value(); }\n", encoding="utf-8")
        maybe_access = source.read_text(encoding="utf-8").index("maybe.value()")
        facts = pathlib.Path(directory) / "typed-facts.json"
        facts.write_text(json.dumps({
            "format": "cx-lint-typed-facts/1",
            "facts": [
                {
                    "path": str(source),
                    "kind": "optional-value-access",
                    "access": {"offset": maybe_access, "length": len("maybe.value()")},
                    "receiverIsOptional": True,
                    "directValueCall": True,
                    "engagedOnAllPaths": False,
                },
                {
                    "path": str(source),
                    "kind": "optional-value-access",
                    "access": {"offset": source.read_text(encoding="utf-8").index("certain.value()"),
                               "length": len("certain.value()")},
                    "receiverIsOptional": True,
                    "directValueCall": True,
                    "engagedOnAllPaths": True,
                },
            ],
        }), encoding="utf-8")
        typed = invoke(exe, "--json", "--checks", "cx.optional.unchecked-value",
                       "--typed-facts", str(facts), "--typed-facts-format", "normalized", str(source))
        assert typed.returncode == 0, typed.stderr
        typed_report = json.loads(typed.stdout)
        assert typed_report["diagnostics"] == []
        optional_findings = [f for f in typed_report["findings"]
                             if f["rule"] == "cx.optional.unchecked-value"]
        assert len(optional_findings) == 1
        assert optional_findings[0]["offset"] == maybe_access
        assert optional_findings[0]["length"] == len("maybe.value()")

        # Native report boundary: the call point and the member's physical
        # identifier range are distinct; only proven disengaged state is used.
        value_offset = maybe_access + len("maybe.")
        member = {"file": str(source), "line": 1, "column": value_offset + 1,
                  "extent": "byte-range", "range": {"file": str(source),
                  "beginByte": value_offset, "endByte": value_offset + 5}}
        observation = {"file": str(source), "line": 1, "column": maybe_access + 1,
                       "optionalValueAccess": {"state": "disengaged-temporary",
                           "receiverTypeId": 1, "member": member}}
        report = {"format": "cxc.editor-facts.v1", "columnUnit": "byte",
                  "types": [{"id": 1, "spelling": "optional<int>", "typeKindName": "class"}],
                  "observations": [observation, observation]}
        def native_findings():
            facts.write_text(json.dumps(report), encoding="utf-8")
            result = invoke(exe, "--json", "--checks", "cx.optional.unchecked-value",
                            "--typed-facts", str(facts), "--typed-facts-format", "cxc", str(source))
            assert result.returncode == 0, result.stderr
            result = json.loads(result.stdout)
            assert result["diagnostics"] == [], result
            return result["findings"]
        actual = native_findings()
        assert len(actual) == 1 and actual[0]["offset"] == value_offset and actual[0]["length"] == 5
        assert "edit" not in actual[0]
        observation["optionalValueAccess"]["state"] = "unknown"
        assert native_findings() == []
        observation["optionalValueAccess"]["state"] = "disengaged-temporary"
        observation["optionalValueAccess"]["receiverTypeId"] = 999
        assert native_findings() == []
        observation["optionalValueAccess"]["receiverTypeId"] = 1
        member["range"]["file"] = str(source.with_name("foreign.cpp"))
        assert native_findings() == []
        member["range"]["file"] = str(source)
        member["column"] -= 1
        assert native_findings() == []


if __name__ == "__main__":
    main()
