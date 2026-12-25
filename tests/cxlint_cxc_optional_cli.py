"""Run the real native compiler and real CXLINT on a declaration-only fixture."""
import argparse
import json
import pathlib
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxc", type=pathlib.Path, required=True)
    parser.add_argument("--cxlint", type=pathlib.Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        src = pathlib.Path(tmp) / "optional.cpp"
        facts = pathlib.Path(tmp) / "facts.json"
        text = (
            "namespace std { struct nullopt_t {}; template<class T> struct optional {"
            " optional(); optional(nullopt_t); optional(T); T value() const; }; }\n"
            "namespace other { template<class T> struct optional { optional(); T value() const; }; }\n"
            "int empty() { return std::optional<int>{}.value(); }\n"
            "int null_value() { return std::optional<int>(std::nullopt_t{}).value(); }\n"
            "int engaged() { return std::optional<int>{1}.value(); }\n"
            "int foreign() { return other::optional<int>{}.value(); }\n"
        )
        src.write_text(text, encoding="utf-8")
        native = subprocess.run([str(args.cxc.resolve()), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
                                 "-std=c++29", str(src)], text=True, capture_output=True)
        assert native.returncode == 0, native.stderr
        facts.write_text(native.stdout, encoding="utf-8")
        lint = subprocess.run([str(args.cxlint.resolve()), "--json", "--checks", "cx.optional.unchecked-value",
                               "--typed-facts", str(facts), "--typed-facts-format", "cxc", str(src)],
                              text=True, capture_output=True)
        assert lint.returncode == 0, lint.stderr
        result = json.loads(lint.stdout)
        assert not result["diagnostics"], result
        findings = result["findings"]
        expected = {text.index(".value()", text.index("int " + name)) + 1 for name in ("empty", "null_value")}
        assert len(findings) == 2, findings
        assert {f["offset"] for f in findings} == expected, findings
        assert all(f["length"] == 5 and "edit" not in f for f in findings), findings


if __name__ == "__main__":
    main()
