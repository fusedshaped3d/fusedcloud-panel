const fs = require("fs");
const { makeWasi } = require("./wasi_shim.js");
(async () => {
  let mem;
  const { instance } = await WebAssembly.instantiate(fs.readFileSync("demo.wasm"), { wasi_snapshot_preview1: makeWasi(() => mem) });
  mem = instance.exports.memory; const e = instance.exports; e._initialize(); e.demo_init(330, 0);
  const shot = (name) => { const px = new Uint8Array(mem.buffer, e.demo_fb(), 800*480*4); const out = Buffer.alloc(800*480*3);
    for (let i = 0; i < 800*480; i++) { out[i*3]=px[i*4]; out[i*3+1]=px[i*4+1]; out[i*3+2]=px[i*4+2]; }
    fs.writeFileSync(name + ".ppm", Buffer.concat([Buffer.from("P6\n800 480\n255\n"), out])); };
  const run = (ms) => { for (let t = 0; t < ms; t += 16) e.demo_step(16); };
  const tap = (x, y) => { e.demo_touch(x, y, 1); run(80); e.demo_touch(x, y, 0); run(400); };
  for (const step of JSON.parse(process.argv[2])) { if (step[0] === "tap") tap(step[1], step[2]); else if (step[0] === "run") run(step[1]); else if (step[0] === "shot") shot(step[1]); else if (step[0] === "call") e[step[1]](step[2] ?? 0, step[3] ?? 0); else if (step[0] === "open") e.demo_open(step[1]); else if (step[0] === "switch") e.demo_switch(step[1]); }
})();
