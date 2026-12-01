// Runs entries of a langc Wasm module and prints each result as `langc eval`
// does: a number, or `trap` when the module traps.
// Usage: node test/run-wasm.mjs FILE NAME [ARGS...]
//        node test/run-wasm.mjs FILE -   (one `NAME [ARGS...]` line on stdin per call)
import { readFileSync } from "node:fs";

const [file, name, ...args] = process.argv.slice(2);
if (file === undefined || name === undefined) {
  process.stderr.write("usage: node test/run-wasm.mjs FILE NAME [ARGS...] | FILE -\n");
  process.exit(2);
}
const instance = new WebAssembly.Instance(new WebAssembly.Module(readFileSync(file)), {});

// A Word argument (S8) has the eval form 31w or 0x1fw: the w is dropped.
const call = ([entry, ...words]) => {
  const fn = instance.exports[entry];
  if (typeof fn !== "function") throw new Error(`no exported entry '${entry}'`);
  try {
    // S9a: a last word `out:N` is not an argument. The entry is in the host
    // form: at the status 0, the N out words of the memory follow the status.
    // S9c u1a (Q-S9c-10 (a)): a word `mem:B:N` is not an argument. At the
    // status 0, the N u64 words at the byte B of the memory follow the out
    // words. `out:N` is the last word that is not a `mem:` word.
    const mems = words.filter((x) => /^mem:\d+:\d+$/.test(x));
    const plain = words.filter((x) => !/^mem:\d+:\d+$/.test(x));
    const last = plain.at(-1) ?? "";
    const host = /^out:\d+$/.test(last);
    const rest = host ? plain.slice(0, -1) : plain;
    // S9b u7b (Q-S9b-u7-3 (b), D-u6-1): a slot call (a row with an `at:`
    // word) starts on a zero memory. The module has no data section
    // (wasm.c), thus a zero memory is the memory of a new instance, and
    // the cells that earlier rows leave do not change the result of a row.
    if (rest.some((x) => x.startsWith("at:"))) new Uint8Array(instance.exports.memory.buffer).fill(0);
    // S9a (D41): a word `at:B:W,W,...` is not an argument. Before the call,
    // the harness writes the u64 words W at the byte B of the memory.
    for (const w of rest.filter((x) => x.startsWith("at:"))) {
      const [, at, list] = w.split(":");
      const vals = list.split(",").map((x) => BigInt(x));
      new BigUint64Array(instance.exports.memory.buffer, Number(at), vals.length).set(vals);
    }
    const argv = rest.filter((x) => !x.startsWith("at:"));
    const status = BigInt.asUintN(64, fn(...argv.map((w) => BigInt(w.replace(/w$/, "")))));
    const outs = host && status === 0n ? [...new BigUint64Array(instance.exports.memory.buffer, 0, Number(last.slice(4)))] : [];
    const span = (w) => w.split(":").slice(1).map(Number);
    const image = status === 0n
      ? mems.flatMap((w) => [...new BigUint64Array(instance.exports.memory.buffer, ...span(w))])
      : [];
    return [status, ...outs, ...image].join(" ");
  } catch (e) {
    if (e instanceof WebAssembly.RuntimeError) return "trap";
    throw e;
  }
};

const calls = name === "-"
  ? readFileSync(0, "utf8").split("\n").filter((line) => line !== "").map((line) => line.split(" "))
  : [[name, ...args]];
process.stdout.write(calls.map((c) => call(c) + "\n").join(""));
