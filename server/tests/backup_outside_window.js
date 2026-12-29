// backup_outside_window.js — goes between the theme's bundle and the driver of tests/backup_outside_vm.py (a test tool, never shipped): Backups' real window over the
// real lord.backup, in the virtual machine with real disks. Its orders: open, click, seen, all, shot.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk'), P = globalThis.__appScene;
  const nap = (ms) => new Promise((r) => setTimeout(r, ms));
  const bare = (s) => String(s).replace(/[\u2068\u2069]/g, '');
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const nodes = (label, part) => [...P.texts].filter(([, s]) => (part ? bare(s).includes(bare(label)) : bare(s) === bare(label))).map(([raw]) => P.parent.get(raw)).filter((id) => id && box(id));
  // at: from the top, -1 the last one, 'new' the one made last (a dialog over a sheet)
  const find = (label, at = -1) => { const l = nodes(label).sort(at === 'new' ? (x, y) => x - y : (x, y) => box(x)[1] - box(y)[1] || x - y); return l.length ? l.at(at === 'new' ? -1 : at) : null; };
  const W = {
    t: sdk.t,
    all: () => [...P.texts].filter(([raw]) => { const id = P.parent.get(raw); return id && box(id); }).map(([, s]) => bare(s)),
    seen: async (label, s = 10) => { for (let i = 0; i < s * 20; i++) { if (nodes(label, true).length) return true; await nap(50); } return false; },
    async click(label, at, ms = 400) {
      let id = null;
      for (let i = 0; i < 100 && !(id = find(label, at)); i++) await nap(50);
      if (!id) throw new Error(`"${label}" isn't there: ${W.all().join(' | ').slice(-1500)}`);
      const r = box(id), p = [r[0] + r[2] / 2, r[1] + r[3] / 2];
      for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, ...p, 0);
      await nap(ms);
      return true;
    },
    async open() {
      await nap(2500);
      sdk.wm.open('backup');
      await nap(1500);
      const w = (sdk.windows.get() || []).filter((x) => x.app === 'backup' || String(x.id).startsWith('backup')).pop();
      if (w) { sdk.wm.resize(w.id, 1120, 820); sdk.wm.center(w.id); sdk.wm.focus(w.id); }
      await nap(600);
      return !!w;
    },
    async shot(name) { await nap(300); const id = await sdk.media.screenshot('screenshots'); const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shots/${name}.png`, { format: 'png' }) : null; return (!!r && r.ok !== false) || JSON.stringify([id, r]); },
  };
  globalThis.W = W;
})();
