#!/usr/bin/env node
// Runs IDS-Bolt compiled to WASI (idsbolt.wasm) under Node's built-in WASI runtime.
// Usage: node wasm/run_cli.mjs <model.ifc> <spec.ids> [--json out.json] [--quiet] ...
// Relative paths are resolved against the current working directory, which is preopened read-write.
import { readFileSync } from "node:fs";
import { WASI } from "node:wasi";
import { fileURLToPath } from "node:url";
import { dirname, resolve } from "node:path";

const here = dirname(fileURLToPath(import.meta.url));
const wasmPath = resolve(here, "..", "idsbolt.wasm");
const rawArgs = process.argv.slice(2);
const isSubcommand = rawArgs.length > 0 && ["check", "version", "--version", "help", "-h", "--help"].includes(rawArgs[0]);
const cliArgs = isSubcommand ? rawArgs : ["check", ...rawArgs];
const wasi = new WASI({
  version: "preview1",
  args: ["idsbolt", ...cliArgs],
  env: { LC_ALL: "C" },
  preopens: { "/": process.cwd() },
  returnOnExit: true,
});
const module = await WebAssembly.compile(readFileSync(wasmPath));
const instance = await WebAssembly.instantiate(module, wasi.getImportObject());
const code = wasi.start(instance);
process.exit(typeof code === "number" ? code : 0);
