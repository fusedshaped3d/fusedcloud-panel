const fs = require("fs");
const { makeWasi } = require("./wasi_shim.js");
(async () => {
  let mem;
  const { instance } = await WebAssembly.instantiate(fs.readFileSync("demo.wasm"), { wasi_snapshot_preview1: makeWasi(() => mem) });
  mem = instance.exports.memory; const e = instance.exports; e._initialize(); e.demo_init(330, 0);
  const r = e.demo_audit();
  process.exit(r ? 1 : 0);
})();
