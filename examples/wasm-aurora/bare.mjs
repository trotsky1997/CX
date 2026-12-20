// SPDX-License-Identifier: Apache-2.0
// node bare.mjs path/to/aurora.wasm
import { readFile } from "node:fs/promises";

if (!process.argv[2]) throw new Error("Expected the path to the bare WebAssembly module");
const { instance } = await WebAssembly.instantiate(await readFile(process.argv[2]), {});
const { blend } = instance.exports;
if (typeof blend !== "function" || blend(16, 240, 128) !== 128) {
  throw new Error("Unexpected pixel");
}
console.log("aurora", blend(16, 240, 128));
