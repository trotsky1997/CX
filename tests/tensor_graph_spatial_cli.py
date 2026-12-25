"""Source tests for the normal cx tensor graph entry; not run by authoring."""
import argparse
import copy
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

    class SpatialGraphTests(unittest.TestCase):
        def graph(self, request, success=True):
            with tempfile.TemporaryDirectory() as folder:
                source = pathlib.Path(folder) / "spatial-graph.json"
                source.write_text(json.dumps(request, allow_nan=False), encoding="utf-8")
                result = subprocess.run([executable, "tensor", "graph", "--from", str(source),
                                         "--backend", "cpu"], capture_output=True, text=True, timeout=20)
            if not success:
                self.assertNotEqual(result.returncode, 0)
                return result
            self.assertEqual(result.returncode, 0, result.stderr)
            return json.loads(result.stdout)

        @staticmethod
        def example():
            return {"nodes": [
                {"id": "x", "op": "input", "shape": [1, 1, 3, 3], "values": list(range(1, 10))},
                {"id": "w", "op": "input", "shape": [1, 1, 2, 2], "values": [1, 2, 0, -1]},
                {"id": "b", "op": "input", "shape": [1], "values": [2]},
                {"id": "conv", "op": "conv2d", "inputs": ["x", "w", "b"],
                 "stride": [1, 1], "dilation": [1, 1], "padding": [0, 0, 0, 0], "groups": 1},
                {"id": "transposed", "op": "transpose", "inputs": ["conv"], "permutation": [0, 1, 3, 2]},
                {"id": "matrix", "op": "reshape", "inputs": ["transposed"], "shape": [2, 2]},
                {"id": "rows", "op": "mean", "inputs": ["matrix"], "axis": 1},
                {"id": "loss", "op": "mean", "inputs": ["rows"]}
            ], "outputs": ["conv", "transposed", "matrix", "rows", "loss"],
                "gradients": {"loss": "loss", "wrt": ["x", "w", "b", "x"]}}

        def test_cpu_spatial_chain_and_real_gradients(self):
            result = self.graph(self.example())
            self.assertEqual(result["format"], "cx-tensor-result/1")
            self.assertEqual(result["backend"], "cpu")
            outputs = result["outputs"]
            self.assertEqual([item["id"] for item in outputs], ["conv", "transposed", "matrix", "rows", "loss"])
            self.assertEqual(outputs[0]["shape"], [1, 1, 2, 2])
            self.assertEqual(outputs[0]["values"], [2, 4, 8, 10])
            self.assertEqual(outputs[1]["values"], [2, 8, 4, 10])
            self.assertEqual(outputs[2]["shape"], [2, 2])
            self.assertEqual(outputs[3]["values"], [5, 7])
            self.assertEqual(outputs[4]["shape"], [])
            self.assertEqual(outputs[4]["values"], [6])
            self.assertEqual(result["gradients"]["loss"], "loss")
            gradients = result["gradients"]["values"]
            self.assertEqual([item["id"] for item in gradients], ["x", "w", "b", "x"])
            self.assertEqual(gradients[0]["values"], [.25, .75, .5, .25, .5, .25, 0, -.25, -.25])
            self.assertEqual(gradients[1]["shape"], [1, 1, 2, 2])
            self.assertEqual(gradients[1]["values"], [3, 4, 6, 7])
            self.assertEqual(gradients[2]["values"], [1])
            self.assertEqual(gradients[3], gradients[0])

        def test_conv_bias_gradient_finite_residual_and_overflow(self):
            request = {"nodes": [
                {"id": "x", "op": "input", "shape": [1, 1, 1, 3], "values": [0, 0, 0]},
                {"id": "w", "op": "input", "shape": [1, 1, 1, 1], "values": [0]},
                {"id": "b", "op": "input", "shape": [1], "values": [0]},
                {"id": "coeff", "op": "constant", "shape": [1, 1, 1, 3], "values": [1e10, 1, -1e10]},
                {"id": "y", "op": "conv2d", "inputs": ["x", "w", "b"]},
                {"id": "weighted", "op": "mul", "inputs": ["y", "coeff"]},
                {"id": "loss", "op": "sum", "inputs": ["weighted"]}],
                "outputs": ["loss"], "gradients": {"loss": "loss", "wrt": ["x", "w", "b"]}}
            result = self.graph(request)
            self.assertEqual(result["outputs"][0]["values"], [0])
            gradients = result["gradients"]["values"]
            self.assertEqual([g["values"] for g in gradients], [[0, 0, 0], [0], [1]])
            request["nodes"][3]["values"] = [3e38, 3e38, 0]
            self.graph(request, success=False)

        def test_old_outputs_shape_and_mean_keep_dims(self):
            request = {"nodes": [
                {"id": "x", "op": "input", "value": [[1, 3], [5, 7]]},
                {"id": "rows", "op": "mean", "inputs": ["x"], "axis": 1, "keepDims": True},
                {"id": "sum", "op": "sum", "inputs": ["x"]}], "outputs": ["rows", "sum"]}
            result = self.graph(request)
            self.assertNotIn("gradients", result)
            self.assertEqual(result["outputs"][0]["shape"], [2, 1])
            self.assertEqual(result["outputs"][0]["values"], [2, 6])
            self.assertEqual(result["outputs"][1]["shape"], [])
            self.assertEqual(result["outputs"][1]["values"], [16])

        def test_empty_convolution_output_and_zero_gradient(self):
            result = self.graph({"nodes": [
                {"id": "x", "op": "input", "shape": [1, 1, 1, 1], "values": [2]},
                {"id": "w", "op": "constant", "shape": [1, 1, 2, 2], "values": [1, 2, 3, 4]},
                {"id": "empty", "op": "conv2d", "inputs": ["x", "w"]},
                {"id": "loss", "op": "sum", "inputs": ["empty"]}], "outputs": ["empty", "loss"],
                "gradients": {"loss": "loss", "wrt": ["x", "w"]}})
            self.assertEqual(result["outputs"][0]["shape"], [1, 1, 0, 0])
            self.assertEqual(result["outputs"][0]["values"], [])
            self.assertEqual(result["outputs"][1]["values"], [0])
            self.assertEqual(result["gradients"]["values"][0]["values"], [0])
            self.assertEqual(result["gradients"]["values"][1]["values"], [0, 0, 0, 0])

        def test_parameter_and_gradient_errors_are_real_errors(self):
            modifications = [(3, "stride", [0, 1]), (3, "padding", [1, 2, 3]),
                             (3, "groups", 0), (4, "permutation", [0, 1, 2, 2]),
                             (5, "shape", [5]), (6, "axis", 9), (6, "keepDims", "true")]
            for index, key, value in modifications:
                request = self.example()
                request["nodes"][index][key] = value
                with self.subTest(key=key):
                    self.graph(request, success=False)
            for gradients in [{"loss": "matrix", "wrt": ["x"]}, {"loss": "missing", "wrt": ["x"]},
                              {"loss": "loss", "wrt": ["missing"]}, {"loss": "loss", "wrt": []}]:
                request = copy.deepcopy(self.example())
                request["gradients"] = gradients
                with self.subTest(gradients=gradients):
                    self.graph(request, success=False)

        @staticmethod
        def pooling_example(include=False):
            return {"nodes": [
                {"id": "x", "op": "input", "shape": [1, 1, 2, 2], "values": [1, 2, 3, 4]},
                {"id": "maximum", "op": "max_pool2d", "inputs": ["x"], "kernel": [2, 2],
                 "stride": [1, 1], "padding": [1, 0, 1, 0]},
                {"id": "average", "op": "average_pool2d", "inputs": ["x"], "kernel": [2, 2],
                 "stride": [1, 1], "padding": [1, 0, 1, 0], "countIncludePad": include},
                {"id": "max_mean", "op": "mean", "inputs": ["maximum"]},
                {"id": "average_mean", "op": "mean", "inputs": ["average"]},
                {"id": "loss", "op": "add", "inputs": ["max_mean", "average_mean"]}],
                "outputs": ["maximum", "average", "loss"], "gradients": {"loss": "loss", "wrt": ["x"]}}

        def test_pooling_forward_and_shared_input_gradients(self):
            for include in [False, True, None]:
                with self.subTest(include=include):
                    result = self.graph(self.pooling_example(include))
                    outputs = result["outputs"]
                    self.assertEqual(outputs[0]["shape"], [1, 1, 2, 2])
                    self.assertEqual(outputs[0]["values"], [1, 2, 3, 4])
                    self.assertEqual(outputs[1]["values"], [.25, .75, 1, 2.5] if include else [1, 1.5, 2, 2.5])
                    self.assertEqual(outputs[2]["values"], [3.625] if include else [4.25])
                    gradient = result["gradients"]["values"][0]
                    self.assertEqual(gradient["shape"], [1, 1, 2, 2])
                    self.assertEqual(gradient["values"], [.5, .375, .375, .3125] if include else [.8125, .4375, .4375, .3125])

        def test_pooling_overlapping_weighted_gradients_preserve_residual(self):
            max_f32 = float.fromhex("0x1.fffffep127")
            # CLI gradients take scalar loss, so multiplying pooled values by
            # these coefficients supplies the actual overlapping upstream VJP.
            # Keep pooled magnitudes <= .5 so intermediate products stay finite.
            for op, forward, expected in [
                ("max_pool2d", .5, 1),
                ("average_pool2d", 1.0 / 6.0, 1.0 / 3.0),
            ]:
                with self.subTest(op=op):
                    request = {"nodes": [
                        {"id": "x", "op": "input", "shape": [1, 1, 1, 5],
                         "values": [0, 0, .5, 0, 0]},
                        {"id": "pool", "op": op, "inputs": ["x"], "kernel": [1, 3],
                         "stride": [1, 1]},
                        {"id": "seed", "op": "constant", "shape": [1, 1, 1, 3],
                         "values": [max_f32, 1, -max_f32]},
                        {"id": "weighted", "op": "mul", "inputs": ["pool", "seed"]},
                        {"id": "loss", "op": "sum", "inputs": ["weighted"]}],
                        "outputs": ["pool", "loss", "pool"],
                        "gradients": {"loss": "loss", "wrt": ["x", "x"]}}
                    result = self.graph(request)
                    self.assertEqual((result["format"], result["backend"]),
                                     ("cx-tensor-result/1", "cpu"))
                    outputs = result["outputs"]
                    self.assertEqual([item["id"] for item in outputs], ["pool", "loss", "pool"])
                    self.assertEqual(outputs[0]["shape"], [1, 1, 1, 3])
                    self.assertEqual(len(outputs[0]["values"]), 3)
                    for actual in outputs[0]["values"]:
                        self.assertAlmostEqual(actual, forward, places=7)
                    self.assertEqual(outputs[2], outputs[0])
                    self.assertEqual(outputs[1]["shape"], [])
                    # Scalar loss may itself round the weighted sum; the
                    # independent seeded gradient is the exact contract here.
                    self.assertEqual(result["gradients"]["loss"], "loss")
                    gradients = result["gradients"]["values"]
                    self.assertEqual([grad["id"] for grad in gradients], ["x", "x"])
                    self.assertEqual(gradients[0]["shape"], [1, 1, 1, 5])
                    self.assertEqual(gradients[1], gradients[0])
                    if op == "max_pool2d":
                        self.assertEqual(gradients[0]["values"], [0, 0, 1, 0, 0])
                    else:
                        self.assertAlmostEqual(gradients[0]["values"][2], expected, places=7)

        def test_max_pooling_first_tie_and_empty_results(self):
            request = {"nodes": [
                {"id": "x", "op": "input", "shape": [1, 1, 2, 2], "values": [5, 5, 5, 5]},
                {"id": "pooled", "op": "max_pool2d", "inputs": ["x"], "kernel": [2, 2]},
                {"id": "loss", "op": "sum", "inputs": ["pooled"]}], "outputs": ["pooled", "loss"],
                "gradients": {"loss": "loss", "wrt": ["x"]}}
            result = self.graph(request)
            self.assertEqual(result["outputs"][0]["values"], [5])
            self.assertEqual(result["gradients"]["values"][0]["values"], [1, 0, 0, 0])
            request["nodes"][1]["kernel"] = [3, 3]
            result = self.graph(request)
            self.assertEqual(result["outputs"][0]["shape"], [1, 1, 0, 0])
            self.assertEqual(result["outputs"][0]["values"], [])
            self.assertEqual(result["outputs"][1]["values"], [0])
            self.assertEqual(result["gradients"]["values"][0]["values"], [0, 0, 0, 0])

        def test_pooling_rejects_unavailable_or_malformed_parameters(self):
            for key, value in [("kernel", [0, 2]), ("kernel", [2]), ("stride", [1, 0]),
                               ("padding", [1, 2, 3]), ("padding", [4, 0, 0, 0]),
                               ("dilation", [1, 1]), ("countIncludePad", "yes")]:
                request = self.pooling_example()
                request["nodes"][2][key] = value
                with self.subTest(key=key, value=value):
                    self.graph(request, success=False)

    suite = unittest.defaultTestLoader.loadTestsFromTestCase(SpatialGraphTests)
    return 0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1


if __name__ == "__main__":
    raise SystemExit(main())
