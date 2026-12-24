import argparse
import json
import pathlib
import subprocess
import tempfile
import unittest


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True)
    parser.add_argument("--require-cuda", action="store_true")
    args = parser.parse_args()
    executable = str(pathlib.Path(args.cx).resolve())

    class TensorGraphTests(unittest.TestCase):
        def graph(self, request, backend="cpu", success=True):
            with tempfile.TemporaryDirectory() as folder:
                source = pathlib.Path(folder) / "graph.json"
                source.write_text(json.dumps(request, allow_nan=False), encoding="utf-8")
                result = subprocess.run(
                    [executable, "tensor", "graph", "--from", str(source), "--backend", backend],
                    capture_output=True, text=True, timeout=20)
            if success:
                self.assertEqual(result.returncode, 0, result.stderr)
                return json.loads(result.stdout)
            self.assertNotEqual(result.returncode, 0)
            return result

        @staticmethod
        def example():
            return {"nodes": [
                {"id": "a", "op": "input", "value": [[1, -2], [3, 4]]},
                {"id": "b", "op": "constant", "shape": [2, 2], "values": [2, 0, 0, 3]},
                {"id": "product", "op": "matmul", "inputs": ["a", "b"]},
                {"id": "positive", "op": "relu", "inputs": ["product"]},
                {"id": "total", "op": "sum", "inputs": ["positive"]},
                {"id": "columns", "op": "sum", "inputs": ["positive"], "axis": 0}
            ], "outputs": ["total", "positive", "columns", "product"]}

        def assert_example_outputs(self, result):
            outputs = result["outputs"]
            self.assertEqual([o["id"] for o in outputs], ["total", "positive", "columns", "product"])
            self.assertEqual(outputs[0]["shape"], [])
            self.assertEqual(outputs[0]["values"], [20])
            self.assertEqual(outputs[1]["shape"], [2, 2])
            self.assertEqual(outputs[1]["values"], [2, 0, 6, 12])
            self.assertEqual(outputs[2]["shape"], [2])
            self.assertEqual(outputs[2]["values"], [8, 12])
            self.assertEqual(outputs[3]["values"], [2, -6, 6, 12])

        def test_cpu_matmul_activation_reduction(self):
            result = self.graph(self.example())
            self.assertEqual(result["backend"], "cpu")
            self.assert_example_outputs(result)

        def test_graph_errors(self):
            cases = [
                {"nodes": [], "outputs": ["a"]},
                {"nodes": [{"id": "a", "op": "input", "value": [[1], [2, 3]]}], "outputs": ["a"]},
                {"nodes": [{"id": "a", "op": "input", "shape": [2], "values": [1]}], "outputs": ["a"]},
                {"nodes": [{"id": "a", "op": "relu", "inputs": ["missing"]}], "outputs": ["a"]},
                {"nodes": [{"id": "a", "op": "input", "value": [1]},
                           {"id": "a", "op": "input", "value": [2]}], "outputs": ["a"]},
                {"nodes": [{"id": "a", "op": "input", "value": [1]}], "outputs": ["missing"]},
                {"nodes": [{"id": "a", "op": "input", "shape": [1048577], "values": []}], "outputs": ["a"]}
            ]
            for request in cases:
                with self.subTest(request=request):
                    self.graph(request, success=False)
            self.graph(self.example(), backend="ggml", success=False)

        def test_optional_cuda(self):
            result = subprocess.run([executable, "tensor", "capabilities"], capture_output=True,
                                    text=True, timeout=20)
            self.assertEqual(result.returncode, 0, result.stderr)
            cuda = json.loads(result.stdout)["backends"].get("cuda", {})
            if not cuda.get("available") or not cuda.get("graph"):
                if args.require_cuda:
                    self.fail("CUDA graph device unavailable")
                self.skipTest("CUDA graph device unavailable")
            result = self.graph(self.example(), backend="cuda")
            self.assertEqual(result["backend"], "cuda")
            self.assert_example_outputs(result)


    suite = unittest.defaultTestLoader.loadTestsFromTestCase(TensorGraphTests)
    return 0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1


if __name__ == "__main__":
    raise SystemExit(main())
