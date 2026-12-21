# SPDX-License-Identifier: Apache-2.0
"""Exercise CX Formal's transform gate with a real hosted CXC and Lean kernel."""
import argparse
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "support/formal"))
import transform


def scale(term):
    return ("namespace math { unsigned char scale(unsigned char x) { "
            "return static_cast<unsigned char>(" + term + "); } }\n")


def test(root, cxc, tools):
    work, original, candidate = root / "scratch", root / "math.cpp", root / "candidate.cpp"
    binding = {"target": "math", "source": original.name, "symbol": "math::scale(unsigned char)",
               "candidate": candidate.name}
    row = {"id": "scale", "binding": binding}

    def run(*, optimize=True, test_file=candidate, **policy):
        result = transform.evaluate(root, row, cxc, work, test_file, optimize, tools, policy)
        assert not list(work.iterdir()), "transform leaked build artifacts"
        assert json.loads(json.dumps(result)) == result
        return result

    def rejected(result, status):
        assert not result["ok"] and result["status"] == status, result
        assert result["decision"] == "original" and result["achieved"] == "none", result
        assert "performance" not in result and result["diagnostics"], result

    def performance(result):
        assert result["ok"] and result["achieved"] == "transform", result
        assert result["verificationNs"] > 0
        assert result["instance"]["inputCount"] == 256
        assert result["instance"]["flags"] == ["-std=c++23", "-O2"]
        assert len(result["proofDigest"]) == len(result["bindingDigest"]) == 64
        p = result["performance"]
        assert p["checksum"] == p["callsPerSample"] * 127
        assert len(p["samplesNs"]) == 8
        for idx, s in enumerate(p["samplesNs"]):
            assert s["order"] == (["candidate", "original"] if idx % 2 else ["original", "candidate"])
            assert s["original"] > 0 and s["candidate"] > 0
        assert all(v > 0 for v in p["compileNs"].values())
        assert all(t["medianNs"] > 0 and t["madNs"] >= 0 for t in p["summary"].values())
        return p

    original.write_text(scale("x * 2"))
    candidate.write_text(scale("x + x"))
    fallback = run(min_speedup_percent=100)
    performance(fallback)
    assert fallback["decision"] == "original", fallback
    assert original.read_text() == scale("x * 2") and candidate.read_text() == scale("x + x")

    # Different generated code can give a real improvement on this host.
    # Do not assert a speedup on shared runners or require a particular backend.
    slow = scale("(x / 71) * 142 + ((x % 71) * 2)")
    original.write_text(slow)
    measured = run(test_file=Path(candidate.name))
    p = performance(measured)
    assert measured["bindingDigest"] != fallback["bindingDigest"]
    assert measured["proofDigest"] != fallback["proofDigest"]
    choose = (p["candidateWins"] >= 6 and p["reductionPercent"] > 5 and
              p["binaryDigests"]["original"] != p["binaryDigests"]["candidate"])
    assert measured["decision"] == ("candidate" if choose else "original")
    assert original.read_text() == slow and candidate.read_text() == scale("x + x")
    print(json.dumps({"verificationNs": measured["verificationNs"], "measurement": p}))

    # A simpler but incorrect candidate must never reach timing.
    with patch.object(transform, "_benchmark", side_effect=AssertionError("unexpected timing")):
        candidate.write_text(scale("0"))
        wrong = run()
        rejected(wrong, "failed")
        counterexample = wrong["counterexample"]
        assert counterexample["inputs"] == {"x": 1} and counterexample["actual"] == 0
        assert counterexample["expected"] == 2 and counterexample["location"]["file"] == candidate.name
        candidate.write_text(scale("x / x"))
        rejected(run(), "failed")
        candidate.write_text(scale("x + x").replace("scale", "other"))
        rejected(run(), "unsupported")
        candidate.write_text('#include <cstdlib>\n' + scale("x + x"))
        rejected(run(), "unsupported")
        candidate.write_text(scale("x + x"))
        rejected(run(test_file=original), "stale")
        rejected(run(test_file=Path("scratch/../candidate.cpp")), "unsupported")
        rejected(run(min_speedup_percent=-1), "blocked")
        rejected(run(output_bytes=1), "timeout")

        # Even an accepted Lean theorem about a weaker claim must fail the
        # independent comparison with the generated statement for this pair.
        checker = transform.check_source

        def weaken(spec, proof, names, tools, policy, *, expected):
            assert "(a / 71)" in expected and "(a + a)" in expected
            return checker("def Spec.equivalent : Prop := True\n",
                           "import Spec\ntheorem Proofs.equivalent : Spec.equivalent := True.intro\n",
                           names, tools, policy, expected=expected)

        with patch.object(transform, "check_source", weaken):
            mismatch = run()
            rejected(mismatch, "failed")
            assert "extracted proposition" in mismatch["diagnostics"][0]["message"], mismatch

        rejected(run(allowed_axioms=[]), "blocked")

        def drift(*args, **kwargs):
            verdict = checker(*args, **kwargs)
            assert verdict["status"] == "passed", verdict
            candidate.write_text(scale("0"))
            return verdict

        with patch.object(transform, "check_source", drift):
            rejected(run(), "stale")

    # Both execution paths and the equivalence must hold for all 65,536 pairs.
    binding.update(symbol="sum(unsigned char, unsigned char)", spec="sat_add_u8")
    pair = "unsigned char sum(unsigned char x, unsigned char y) { return TERM; }"
    original.write_text(pair.replace("TERM", "x+y > 255 ? 255 : x+y"))
    candidate.write_text(pair.replace("TERM", "x+y < 256 ? x+y : 255"))
    equivalent = run(optimize=False)
    assert equivalent["ok"] and equivalent["achieved"] == "transform", equivalent
    assert equivalent["instance"]["inputCount"] == 65536 and "performance" not in equivalent
    candidate.write_text(pair.replace("TERM", "x"))
    wrong = run()
    rejected(wrong, "failed")
    assert wrong["counterexample"]["inputs"] == {"x": 0, "y": 1}

    # Deterministic threshold and consistency decisions independent of noise.
    faster = [{"original": 100, "candidate": 80}] * 8
    assert transform._decision(faster, 5)["decision"] == "candidate"
    assert transform._decision(faster, 25)["decision"] == "original"
    noisy = faster[:5] + [{"original": 100, "candidate": 120}] * 3
    assert transform._decision(noisy, 5)["decision"] == "original"


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for flag in ("--cxc", "--lean", "--lake"):
        parser.add_argument(flag, required=True, type=Path)
    args = parser.parse_args()
    with TemporaryDirectory(prefix="cx transform 测试 ") as tmp:
        test(Path(tmp).resolve(), args.cxc.resolve(), {"lean": args.lean.resolve(), "lake": args.lake.resolve()})
    print("Formal equality, proof pinning, counterexamples and performance selection passed")
