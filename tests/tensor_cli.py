import argparse
import json
import pathlib
import subprocess
import tempfile
import unittest


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True)
    args = parser.parse_args()
    executable = str(pathlib.Path(args.cx).resolve())

    class TensorCommandTests(unittest.TestCase):
        def command(self, *args, success=True):
            result = subprocess.run([executable, "tensor", *args], capture_output=True,
                                    text=True, timeout=20)
            if success:
                self.assertEqual(result.returncode, 0, result.stderr)
                return json.loads(result.stdout)
            self.assertNotEqual(result.returncode, 0)
            return result

        def test_cpu_matrix_product(self):
            with tempfile.TemporaryDirectory() as folder:
                source = pathlib.Path(folder) / "matrices.json"
                source.write_text(json.dumps({"a": [[1, 2, 3], [4, 5, 6]],
                                              "b": [[7, 8], [9, 10], [11, 12]]}),
                                  encoding="utf-8")
                response = self.command("matmul", "--from", str(source))
                self.assertEqual(response["backend"], "cpu")
                self.assertEqual(response["shape"], [2, 2])
                self.assertEqual(response["values"], [[58, 64], [139, 154]])

        def test_broadcast_add(self):
            with tempfile.TemporaryDirectory() as folder:
                source = pathlib.Path(folder) / "matrices.json"
                source.write_text(json.dumps({"a": [[1, 2], [3, 4]], "b": [[5, 6]]}),
                                  encoding="utf-8")
                response = self.command("add", "--from", str(source))
                self.assertEqual(response["values"], [[6, 8], [8, 10]])

        def test_cpu_multiply_two_axis_broadcast(self):
            with tempfile.TemporaryDirectory() as folder:
                source = pathlib.Path(folder) / "matrices.json"
                request = {"a": [[2], [-3]], "b": [[4, 5, 6]]}
                source.write_text(json.dumps(request), encoding="utf-8")
                response = self.command("mul", "--from", str(source), "--backend", "cpu")
                self.assertEqual((response["format"], response["backend"]),
                                 ("cx-tensor-result/1", "cpu"))
                self.assertEqual(response["shape"], [2, 3])
                self.assertEqual(response["values"], [[8, 10, 12], [-12, -15, -18]])
                # Independent reversed operands and a second real command
                # after replacing the source document check dispatch/isolation.
                request["a"], request["b"] = request["b"], request["a"]
                source.write_text(json.dumps(request), encoding="utf-8")
                self.assertEqual(self.command("mul", "--from", str(source),
                                              "--backend", "cpu"), response)
                source.write_text(json.dumps({"a": [[1, 2], [3, 4]], "b": [[1, 2, 3]]}),
                                  encoding="utf-8")
                self.command("mul", "--from", str(source), "--backend", "cpu", success=False)

        def test_cpu_reductions(self):
            with tempfile.TemporaryDirectory() as folder:
                source = pathlib.Path(folder) / "matrix.json"
                source.write_text(json.dumps({"a": [[1, 2], [3, 4]], "op": "sum", "axis": 0}), encoding="utf-8")
                response = self.command("reduce", "--from", str(source))
                self.assertEqual(response["shape"], [2])
                self.assertEqual(response["values"], [4, 6])
                source.write_text(json.dumps({"a": [[1, 2], [3, 4]], "op": "mean"}), encoding="utf-8")
                response = self.command("reduce", "--from", str(source))
                self.assertEqual(response["shape"], [])
                self.assertEqual(response["values"], 2.5)

        def test_activation_softmax_and_normalization(self):
            with tempfile.TemporaryDirectory() as folder:
                source = pathlib.Path(folder) / "matrix.json"
                source.write_text(json.dumps({"a": [[-2, 3]], "op": "relu"}), encoding="utf-8")
                result = self.command("activate", "--from", str(source))
                self.assertEqual(result["values"], [[0, 3]])
                source.write_text(json.dumps({"a": [[1, 1]], "axis": 1}), encoding="utf-8")
                result = self.command("softmax", "--from", str(source))
                self.assertEqual(result["values"], [[0.5, 0.5]])
                source.write_text(json.dumps({"a": [[2, 2]], "axis": 1, "op": "layer"}), encoding="utf-8")
                self.assertEqual(self.command("normalize", "--from", str(source))["values"], [[0, 0]])
                self.command("gguf-shards-info", "--shard", str(source), success=False)

        def test_capabilities_and_bad_request(self):
            self.assertIn("cpu", self.command("capabilities")["backends"])
            with tempfile.TemporaryDirectory() as folder:
                source = pathlib.Path(folder) / "invalid.json"
                source.write_text('{"a": [[1], [2, 3]], "b": [[8]]}', encoding="utf-8")
                self.command("matmul", "--from", str(source), success=False)

    suite = unittest.defaultTestLoader.loadTestsFromTestCase(TensorCommandTests)
    return 0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1


if __name__ == "__main__":
    raise SystemExit(main())
