// pre.js — goes before the theme bundle in tests/app_scene_headless.sh installer_advanced_scene (a test tool, never shipped):
// a made-up administration helper in place of lord.admin, so the installer's Disk step, its Advanced editor and the
// summary's dry run can be looked at with nothing real read or written. install-disks answers two disks shaped like
// GitHub #333 (Legacy BIOS, GPT: bios_grub, an unused EFI partition, Zorin OS, two data partitions, free space at the
// end) and, once the driver flips `firmware` to "uefi", a laptop disk with Windows encrypted by BitLocker (W1, W2); install-run answers only dry runs
// (contract §5 of the 0.8.10 plan; the laptop's image has xfs and btrfs, #333's has ext4 only), with the writes it reads from the plan, and keeps every plan it got. A real
// install is never answered. It also keeps which text each node shows and where it hangs, so driver.js can click them.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  // 8 GiB of RAM, whatever this computer has: the templates' swap is then 4 GiB
  const realInfo = lord.system.info;
  lord.system.info = (...a) => ({ ...realInfo(...a), memTotalKB: 8 * 1024 * 1024, firstAccount: false });

  const MIB = 2048, GIB = 2097152;      // 512-byte sectors
  const st = { firmware: 'bios', plans: [] };
  const part = (name, num, start, sizeSec, extra) => ({ name, num, start, end: start + sizeSec - 1, size: sizeSec * 512, fstype: '', label: '', fs: '', esp: false, biosboot: false, ...extra });
  function disk333() {
    const total = 250069680;               // 128 GB
    const p3 = 515 * MIB, p4 = p3 + 93 * GIB, p5 = p4 + 10 * GIB, end5 = p5 + 10 * GIB;
    return {
      name: 'sda', path: '/dev/sda', size: total * 512, model: 'ST3500418AS', vendor: 'ATA', transport: 'sata', removable: false, usable: true,
      ptable: 'gpt', esp: true, espPart: '/dev/sda2', freeStart: end5, freeEnd: total - 34 - 1, freeBytes: (total - 34 - end5) * 512, freeOk: true, freeWhy: '',
      lsec: 512, first: 34, last: total - 34, tableTag: 'scene-333', manualOk: true, manualWhy: '',
      firmware: st.firmware, biosPart: 1, biosNeeded: false, fsAvail: ['ext4'], warnings: [],
      parts: [
        part('sda1', 1, MIB, MIB, { biosboot: true }),
        part('sda2', 2, 2 * MIB, 513 * MIB, { esp: true, fstype: 'vfat', fs: 'vfat', loaders: ['ubuntu'] }),
        part('sda3', 3, p3, 93 * GIB, { fstype: 'ext4', fs: 'ext4', os: 'Zorin OS 17' }),
        part('sda4', 4, p4, 10 * GIB, { fstype: 'ext4', fs: 'ext4', label: 'data' }),
        part('sda5', 5, p5, 10 * GIB, { fstype: 'ext4', fs: 'ext4', label: 'media' }),
      ],
    };
  }
  function diskWin() {
    const total = 1000215216;              // 512 GB
    const p3 = 317 * MIB, p4 = p3 + 200 * GIB, end4 = p4 + 700 * MIB;
    return {
      name: 'nvme0n1', path: '/dev/nvme0n1', size: total * 512, model: 'PC SN740 NVMe', vendor: '', transport: 'nvme', removable: false, usable: true,
      ptable: 'gpt', esp: true, espPart: '/dev/nvme0n1p1', freeStart: end4, freeEnd: total - 34 - 1, freeBytes: (total - 34 - end4) * 512, freeOk: true, freeWhy: '',
      lsec: 512, first: 34, last: total - 34, tableTag: 'scene-win', manualOk: true, manualWhy: '',
      firmware: 'uefi', biosPart: 0, biosNeeded: false, fsAvail: ['ext4', 'xfs', 'btrfs'], warnings: ['W1', 'W2'], windows: true,
      parts: [
        part('nvme0n1p1', 1, MIB, 300 * MIB, { esp: true, fstype: 'vfat', fs: 'vfat', label: 'SYSTEM', loaders: ['Microsoft', 'Boot'] }),
        part('nvme0n1p2', 2, 301 * MIB, 16 * MIB, {}),
        part('nvme0n1p3', 3, p3, 200 * GIB, { fstype: 'BitLocker', fs: 'BitLocker', label: '', win: 'encrypted', enc: 'bitlocker', hib: null, dirty: null }),
        part('nvme0n1p4', 4, p4, 700 * MIB, { fstype: 'ntfs', fs: 'ntfs', label: 'WINRE', win: 'recovery' }),
      ],
    };
  }
  // a dry run, from the plan's own fields (what install.c would list; the shapes of contract §5)
  function dryWrites(pl) {
    const d = pl.disk === 'sda' ? disk333() : diskWin();
    const dev = (n) => `${d.path}${d.name.startsWith('nvme') ? 'p' : ''}${n}`;
    const out = [];
    // erase (install.c dry_run mode 0, x86-64): the same lines as tests/install_plan_test.c's golden list
    if (pl.mode === 'erase') {
      out.push({ op: 'wipe', argv: ['/usr/sbin/wipefs', '-a', d.path] }, { op: 'table', argv: ['/usr/sbin/sgdisk', '--zap-all', d.path] },
        { op: 'table', layout: 'biosboot+efi+root', dev: d.path }, { op: 'format', dev: dev(2), fs: 'vfat', role: 'esp', erases: '' },
        { op: 'format', dev: dev(3), fs: 'ext4', role: 'root', erases: '' }, { op: 'copy', dev: dev(3) });
      if (pl.swap > 0) out.push({ op: 'swapfile', mib: pl.swap });
      out.push({ op: 'efi', dev: dev(2), folder: 'EFI/BOOT' }, { op: 'bootcode', dev: d.path, offset: 0, length: 440 });
      return out;
    }
    const argv = ['/usr/sbin/sgdisk'];
    const del = String(pl.delete || '').split(',').filter(Boolean);
    for (const n of del) argv.push('-d', n);
    const free = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10].filter((n) => !d.parts.some((p) => p.num === n) || del.includes(String(n)));
    const creates = String(pl.create || '').split(',').filter(Boolean).map((c) => c.split(':'));
    const fsOf = Object.fromEntries(String(pl.fs || '').split(',').filter(Boolean).map((x) => x.split(':')));
    const made = creates.map(([role, s, e], i) => ({ role, s, e, num: free[i] }));
    for (const m of made) argv.push('-n', `${m.num}:${m.s}:${m.e}`, '-t', `${m.num}:${{ root: '8304', esp: 'ef00', home: '8302', swap: '8200', bios: 'ef02' }[m.role] || '8300'}`);
    if (made.length || del.length) out.push({ op: 'table', argv: [...argv, d.path] });
    const erased = (n) => { const p = d.parts.find((x) => x.num === Number(n)); return p ? p.name : ''; };
    for (const m of made) if (m.role !== 'bios') out.push({ op: 'format', dev: dev(m.num), fs: m.role === 'swap' ? 'swap' : m.role === 'esp' ? 'vfat' : fsOf[m.role] || 'ext4', role: m.role, erases: '' });
    for (const role of ['root', 'boot', 'var', 'varlib', 'varlog', 'srv', 'opt', 'swap']) if (pl[`${role}Part`]) out.push({ op: 'format', dev: dev(pl[`${role}Part`]), fs: role === 'swap' ? 'swap' : fsOf[role] || 'ext4', role, erases: erased(pl[`${role}Part`]) });
    if (pl.homePart && pl.homeFormat) out.push({ op: 'format', dev: dev(pl.homePart), fs: fsOf.home || 'ext4', role: 'home', erases: erased(pl.homePart) });
    if (pl.mode === 'free') out.push({ op: 'table', argv: ['/usr/sbin/sgdisk', '-n', `6:${pl.freeStart}:${pl.freeEnd}`, '-t', '6:8304', '-c', '6:LordOS', d.path] }, { op: 'format', dev: dev(6), fs: 'ext4', role: 'root', erases: '' });
    const root = made.find((m) => m.role === 'root');
    out.push({ op: 'copy', dev: root ? dev(root.num) : pl.rootPart ? dev(pl.rootPart) : dev(6) });
    for (const m of made) if (m.role !== 'bios' && m.role !== 'root') out.push({ op: 'fstab', mount: { boot: '/boot', esp: '/boot/efi', home: '/home', var: '/var', varlib: '/var/lib', varlog: '/var/log', srv: '/srv', opt: '/opt', swap: 'swap' }[m.role], dev: dev(m.num), fs: m.role === 'swap' ? 'swap' : 'ext4' });
    if (pl.boot === 'bios') out.push({ op: 'bootcode', dev: d.path, offset: 0, length: 440 }, { op: 'biosgrub', dev: dev(1), bytes: 1048576 });
    else out.push({ op: 'efi', dev: dev(1), folder: 'EFI/LordOS' }, { op: 'nvram', entry: 'LordOS' });
    return out;
  }
  let next = 1;
  const answer = (id, kind, text, ms) => setTimeout(() => globalThis.__lordAdmin(id, kind, text), ms);
  lord.admin = {
    available: () => true,
    request(action, arg) {
      const id = next++;
      if (action === 'install-disks') {
        st.diskCalls = (st.diskCalls || 0) + 1;
        const list = st.firmware === 'bios' ? [disk333()] : [diskWin()];
        list.forEach((d, i) => answer(id, 'LOG', JSON.stringify(d), 100 + i * 10));
        answer(id, 'OK', String(list.length), 200);
      } else if (action === 'install-run') {
        let pl = null;
        try { pl = JSON.parse(arg); } catch (e) { /* refused below */ }
        st.plans.push(pl);
        // never a real install here: a few progress lines (the window must still show them), then refused
        if (!pl || pl.dryRun !== true) {
          answer(id, 'LOG', 'progress partition 1 4', 300); answer(id, 'LOG', 'progress copy 2 10', 900);
          answer(id, 'ERR', 'install.badPlan', 5000); return id;
        }
        dryWrites(pl).forEach((w, i) => answer(id, 'LOG', `write ${JSON.stringify(w)}`, 150 + i * 5));
        answer(id, 'OK', 'install.dryRun', 400);
      } else answer(id, 'ERR', 'admin.unknownAction', 50);
      return id;
    },
  };
  globalThis.__appScene = { texts, parent, inst: st };
})();
