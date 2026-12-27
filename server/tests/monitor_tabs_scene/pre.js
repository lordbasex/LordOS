// pre.js — goes before the theme bundle in tests/app_scene_headless.sh monitor_tabs_scene (a test tool, never shipped):
// Monitor's numbers are made up and always the same, 260 samples given at once (its minute of history) and then still, so
// two builds' screenshots can be compared pixel by pixel. No real process, connection or disk is read or touched.
(function () {
  const MB = 1048576, SAMPLES = 260, T0 = 1766000000000;
  let seed = 7;
  const rnd = () => { seed = (seed * 1103515245 + 12345) >>> 0; return seed / 4294967296; };
  const wave = (i, a, b, k) => Math.max(0, Math.min(1, a + b * Math.sin(i / k) + (rnd() - 0.5) * 0.08));
  let n = 0;
  const lm = lord.monitor, info = lm.info();
  lm.info = () => ({ ...info, cpuModel: 'Example CPU', cores: 20, geo: true, home: { zone: 'UTC', cc: 'US', lat: 38, lon: -97 } });
  lm.sample = () => {
    if (n >= SAMPLES) return null;
    const i = n++;
    const cores = Array.from({ length: 20 }, (_, c) => wave(i, 0.3 + c / 50, 0.25, 9 + c));
    return { t: T0 + i * 250, dt: 250, cpu: cores.reduce((a, x) => a + x, 0) / 20, cores, temp: 61, fan: 1180, load: [1.25, 1.5, 0.75], uptime: 100000,
      mem: { total: 32768 * MB, used: (9000 + 900 * Math.sin(i / 30)) * MB, cache: 7000 * MB, apps: 6000 * MB, system: 3000 * MB, swapTotal: 4096 * MB, swapUsed: 128 * MB },
      net: { rx: 2e6 * wave(i, 0.4, 0.4, 12), tx: 4e5 * wave(i, 0.3, 0.3, 7), rxTotal: 9.1e9, txTotal: 1.2e9 }, tasks: { total: 912, running: 3 },
      disk: { read: 6e7 * wave(i, 0.2, 0.3, 15), write: 9e7 * wave(i, 0.3, 0.2, 21), disks: [['nvme0n1', 'Example NVMe', 1e12, 0, 'nvme', 41], ['sda', 'Example Disk', 8e12, 1, 'drivetemp', 36]].map(([name, model, size, rota, sensor, temp]) => (
        { name, model, size, rota, sensor, temp, tempT: T0, tempMax: 70, tempCrit: 80, tempIdle: false, awake: true, read: 1.5e6, write: 2.5e5, readTotal: 1e9 + i * 1e5, writeTotal: 2e9 + i * 1e5 })) } };
  };
  const me = 1000;
  const list = Array.from({ length: 300 }, (_, i) => ({ pid: 2000 + i, ppid: i % 7 ? 2000 + i - (i % 7) : 1, name: `program-${i % 40}`, uid: me, user: 'alex', cmd: `program-${i % 40}`, exe: `/usr/bin/program-${i % 40}`, state: 'S',
    cpu: Math.round(5000 / (i + 3)) / 10000, rss: (20 + ((i * 37) % 300)) * MB, threads: 1 + (i % 9), start: 100 + i, st: 10000 + i * 100, self: i === 0, prot: null }));
  let pn = 0;
  lm.processes = () => (pn++ < 3 ? { t: T0 + pn * 1000, total: 912, hz: 100, list: list.map((p) => ({ ...p })) } : null);
  let cn = 0;
  const cc = ['US', 'DE', 'BR', 'JP', 'AU', 'ZA'];
  lm.connections = () => (cn++ < 3 ? { t: T0 + cn * 1000, ok: true, others: 4, list: Array.from({ length: 36 }, (_, i) => ({ id: i + 1, proto: i % 5 ? 'tcp' : 'udp', fam: 4, state: 'established', dir: i % 11 ? 'out' : 'listen',
    local: '10.0.0.2', lport: 40000 + i, remote: `198.51.100.${i + 1}`, rport: 443, scope: 'internet', cc: cc[i % 6], pid: 2000 + i, self: false, name: `program-${i % 8}`, exe: `/usr/bin/program-${i % 8}`,
    sent: 5000 * (i + 1), recv: 90000 * (36 - i) })) } : null);
  lm.exeOwners = (paths) => Object.fromEntries(paths.map((p) => [p, 'coreutils']));
  lm.gpu = () => null;
  if (lord.fw) { lord.fw.poll = () => ({ counts: {}, events: [] }); lord.fw.status = () => null; }
  // the quarter-second poll runs at once while the history fills
  const every = globalThis.setInterval;
  globalThis.setInterval = (fn, ms, ...a) => every(ms === 250 ? () => { fn(); for (let k = 0; k < 40 && n && n < SAMPLES; k++) fn(); } : fn, ms, ...a);
  globalThis.__tabsScene = { filled: () => n >= SAMPLES };
})();
