// Minimal WASI preview1 imports for the demo (no files, console output only).
function makeWasi(getMem) {
  const dec = new TextDecoder();
  let line = "";
  const ENOSYS = 52;
  const impl = {
    fd_write(fd, iovs, n, nwritten) {
      const m = new DataView(getMem().buffer);
      let total = 0;
      for (let i = 0; i < n; i++) {
        const p = m.getUint32(iovs + i * 8, true), l = m.getUint32(iovs + i * 8 + 4, true);
        line += dec.decode(new Uint8Array(getMem().buffer, p, l));
        total += l;
      }
      let k;
      while ((k = line.indexOf("\n")) >= 0) { console.log(line.slice(0, k)); line = line.slice(k + 1); }
      m.setUint32(nwritten, total, true);
      return 0;
    },
    clock_time_get(id, prec, out) {
      const m = new DataView(getMem().buffer);
      m.setBigUint64(out, BigInt(Math.round(Date.now() * 1e6)), true);
      return 0;
    },
    random_get(buf, len) {
      const a = new Uint8Array(getMem().buffer, buf, len);
      for (let i = 0; i < len; i++) a[i] = (Math.random() * 256) | 0;
      return 0;
    },
    environ_sizes_get(c, s) { const m = new DataView(getMem().buffer); m.setUint32(c, 0, true); m.setUint32(s, 0, true); return 0; },
    environ_get() { return 0; },
    args_sizes_get(c, s) { const m = new DataView(getMem().buffer); m.setUint32(c, 0, true); m.setUint32(s, 0, true); return 0; },
    args_get() { return 0; },
    proc_exit(code) { throw new Error("exit " + code); },
    fd_close() { return 0; },
    fd_fdstat_get(fd, out) { const m = new DataView(getMem().buffer); m.setUint8(out, 2); return 0; },
    fd_prestat_get() { return 8; },
  };
  return new Proxy(impl, { get: (t, k) => (k in t ? t[k] : () => ENOSYS) });
}
if (typeof module !== "undefined") module.exports = { makeWasi };
