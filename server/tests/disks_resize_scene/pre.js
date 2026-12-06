// pre.js — goes before the theme bundle in tests/app_scene_headless.sh disks_resize_scene (a test tool, never shipped):
// a made-up list of disks in place of lord.disks and a made-up administration helper in place of lord.admin, answering
// disk-resize-probe and disk-resize as agent R's api.md v1 says (/var/tmp/lordos-disks-gparted/api.md, 0.8.9.6.4).
// Nothing real is read or written: no disk is listed from this computer and no action reaches the real helper.
//   nvme0n1  a Windows laptop (GPT): ESP, MSR, C: (NTFS, 200 GiB) with 30 GiB free right after it, recovery, free at the end
//   sda      a data disk (GPT): ext4 with room after it, BitLocker, a hibernated NTFS, a dirty NTFS
//   sdb      a USB stick with an MBR table
//   vda      the running system's disk
// It also keeps which text each node shows and where it hangs, so driver.js can click them, and every request it got.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  // an administrator, whatever this computer's user is
  const realInfo = lord.system.info;
  lord.system.info = (...a) => ({ ...realInfo(...a), admin: true });

  // (until agent R's branch is merged) English stand-ins for R's errors.disk.resize.* / status.disk.resize.* codes, only
  // where the real catalog has none: the scene shows a sentence, not a code. R's own texts replace them once merged.
  const STAND_IN = {
    errors: {
      'disk.resize.bitlocker': 'This partition is encrypted with BitLocker. Suspend or decrypt it in Windows first.',
      'disk.resize.hibernated': 'Windows is hibernated or used Fast Startup on this partition. Shut Windows down fully first.',
      'disk.resize.ntfsDirty': 'Windows marked this partition as needing a disk check (chkdsk).',
      'disk.resize.notGpt': 'This disk has an MBR partition table. Resizing works on GPT disks only in this version.',
      'disk.resize.battery': 'On battery at {pct} %: resizing needs at least 50 % or the charger.',
      'disk.systemDisk': '{name} is the system disk',
      'disk.alreadyMounted': '{name} is already mounted',
    },
    status: {
      'disk.resize.windowsChkdsk': 'Windows will check this disk the next time it starts. That is normal.',
      'disk.resize.backupFirst': 'Back up important files before shrinking.',
      'disk.resize.plugIn': 'The computer is on battery: plug it in before you apply.',
      'disk.resize.batteryLow': 'On battery below 50 %: Apply will be refused until you plug in.',
      'disk.resize.shrinkingFs': 'Shrinking the file system…',
      'disk.resize.writingTable': 'Writing the partition table…',
    },
  };
  const realCat = lord.locale.catalog;
  lord.locale.catalog = (lang, ns) => {
    const txt = realCat(lang, ns);
    if (lang !== 'en' || !STAND_IN[ns]) return txt;
    let o = {};
    try { o = txt ? JSON.parse(txt) : {}; } catch (e) { return txt; }
    for (const [k, v] of Object.entries(STAND_IN[ns])) if (!(k in o)) o[k] = v;
    return JSON.stringify(o);
  };

  const MIB = 1048576, GIB = 1024 * MIB;
  const P = (name, number, start, size, extra) => ({ name, number, start, size, partlabel: '', parttype: '', fstype: '', fsversion: '', label: '', uuid: '', mountpoint: '',
    used: null, avail: null, fssize: null, inuse: false, reserved: false, ...extra });
  const st = {
    c: 200 * GIB, battery: false, requests: [], dryRuns: 0, applies: 0,
    disks() {
      return [
        { name: 'nvme0n1', model: 'PC SN740 NVMe', vendor: '', serial: 'S1', transport: 'nvme', table: 'gpt', size: 512 * GIB, removable: false, ro: false, rotational: false, system: false,
          fstype: '', label: '', partitions: [
            P('nvme0n1p1', 1, MIB, 300 * MIB, { fstype: 'vfat', label: 'SYSTEM', partlabel: 'EFI system partition', reserved: true }),
            P('nvme0n1p2', 2, 301 * MIB, 16 * MIB, { partlabel: 'Microsoft reserved partition', reserved: true }),
            P('nvme0n1p3', 3, 317 * MIB, this.c, { fstype: 'ntfs', label: 'Windows', partlabel: 'Basic data partition' }),
            P('nvme0n1p4', 4, 317 * MIB + 230 * GIB, 700 * MIB, { fstype: 'ntfs', label: 'WINRE', reserved: true }),
          ] },
        { name: 'sda', model: 'WDC WD10EZEX', vendor: 'ATA', serial: 'S2', transport: 'sata', table: 'gpt', size: 1000 * GIB, removable: false, ro: false, rotational: true, system: false,
          fstype: '', label: '', partitions: [
            P('sda1', 1, MIB, 300 * GIB, { fstype: 'ext4', label: 'Ubuntu' }),
            P('sda2', 2, MIB + 400 * GIB, 300 * GIB, { fstype: 'BitLocker', label: '' }),
            P('sda3', 3, MIB + 700 * GIB, 150 * GIB, { fstype: 'ntfs', label: 'Games' }),
            P('sda4', 4, MIB + 850 * GIB, 100 * GIB, { fstype: 'ntfs', label: 'Photos' }),
          ] },
        { name: 'sdb', model: 'SanDisk Ultra', vendor: 'SanDisk', serial: 'S3', transport: 'usb', table: 'dos', size: 64 * GIB, removable: true, ro: false, rotational: false, system: false,
          fstype: '', label: '', partitions: [P('sdb1', 1, MIB, 64 * GIB - MIB, { fstype: 'ntfs', label: 'STICK' })] },
        { name: 'vda', model: 'QEMU HARDDISK', vendor: '', serial: '', transport: 'virtio', table: 'gpt', size: 64 * GIB, removable: false, ro: false, rotational: false, system: true,
          fstype: '', label: '', partitions: [P('vda1', 1, MIB, 512 * MIB, { fstype: 'vfat', reserved: true, mountpoint: '/boot/efi' }), P('vda2', 2, 513 * MIB, 63 * GIB, { fstype: 'ext4', mountpoint: '/', inuse: true })] },
      ];
    },
  };
  lord.disks = { list: () => st.disks(), tools: () => ({ fat32: 1, exfat: 1, ext4: 1, ntfs: 1 }), watch: () => true, smart: () => null };
  const tag = (d) => `${d}-scene-${st.c}`;
  const probe = (name) => {
    const all = st.disks();
    const d = all.find((x) => x.partitions.some((p) => p.name === name));
    const p = d && d.partitions.find((x) => x.name === name);
    if (!p) return { err: 'disk.noDevice' };
    if (d.system) return { err: `disk.systemDisk name=${d.name}` };
    const base = { part: name, disk: d.name, num: p.number, fs: p.fstype, table: d.table, lsec: 512, start: p.start, size: p.size, align: MIB, tag: tag(d.name), refuse: '', refuseParams: {},
      warn: [], power: { battery: st.battery, pct: st.battery ? 38 : -1 }, program: '' };
    if (name === 'nvme0n1p3') return { ...base, used: 61 * GIB, min: 68 * GIB, max: p.size + 30 * GIB, canShrink: true, canGrow: true, program: '/usr/sbin/ntfsresize', warn: ['disk.resize.windowsChkdsk', 'disk.resize.backupFirst'] };
    if (name === 'sda1') return { ...base, used: 120 * GIB, min: 132 * GIB, max: 400 * GIB, canShrink: true, canGrow: true, program: '/usr/sbin/resize2fs', warn: st.battery ? ['disk.resize.batteryLow'] : [] };
    if (name === 'sda2') return { ...base, used: -1, min: p.size, max: p.size, canShrink: false, canGrow: false, refuse: 'disk.resize.bitlocker' };
    if (name === 'sda3') return { ...base, used: -1, min: p.size, max: p.size, canShrink: false, canGrow: false, refuse: 'disk.resize.hibernated' };
    if (name === 'sda4') return { ...base, used: -1, min: p.size, max: p.size, canShrink: false, canGrow: false, refuse: 'disk.resize.ntfsDirty' };
    return { ...base, used: -1, min: p.size, max: p.size, canShrink: false, canGrow: false, refuse: 'disk.resize.fsUnsupported', refuseParams: { fs: p.fstype } };
  };
  let next = 1;
  const answer = (id, kind, text, ms) => setTimeout(() => globalThis.__lordAdmin(id, kind, text), ms);
  const q = (s) => (/\s/.test(s) ? `'${s}'` : s);
  lord.admin = {
    available: () => true,
    request(action, arg) {
      const id = next++;
      st.requests.push([action, String(arg)]);
      if (action === 'disk-resize-probe') {
        const r = probe(String(arg));
        if (r.err) answer(id, 'ERR', r.err, 80); else answer(id, 'OK', JSON.stringify(r), 300);
      } else if (action === 'disk-resize') {
        const [part, size, tg, mode] = String(arg).split('\n');
        const pr = probe(part);
        const n = Number(size);
        if (pr.err) { answer(id, 'ERR', pr.err, 80); return id; }
        if (pr.refuse) { answer(id, 'ERR', pr.refuse, 80); return id; }
        if (tg !== pr.tag) { answer(id, 'ERR', 'disk.resize.diskChanged', 80); return id; }
        if (!(n >= pr.min && n <= pr.max) || mode !== 'dry' && mode !== 'apply') { answer(id, 'ERR', 'admin.invalidArgument', 80); return id; }
        const dry = mode === 'dry';
        if (!dry && st.battery) { answer(id, 'ERR', 'disk.resize.battery pct=38', 120); return id; }
        if (dry) st.dryRuns++; else st.applies++;
        const sect = (b) => Math.round(b / 512);
        const lines = [];
        const tool = pr.fs === 'ntfs' ? '/usr/sbin/ntfsresize' : '/usr/sbin/resize2fs';
        lines.push('progress phase=check');
        if (pr.fs === 'ntfs') lines.push(`cmd ${tool} --info --no-progress-bar /proc/self/fd/3`, 'out ntfsresize v2022.10.3 (libntfs-3g)', `out Space in use       : ${Math.round(pr.used / 1e6)} MB (30.5%)`, 'exit 0');
        else lines.push('cmd /usr/sbin/e2fsck -f ' + (dry ? '-n' : '-p') + ' /proc/self/fd/3', 'out Ubuntu: 412345/19660800 files (0.4% non-contiguous)', 'exit 0');
        lines.push('progress phase=backup');
        if (!dry) lines.push(`cmd /usr/sbin/sgdisk ${q(`--backup=/run/lordos/disk-${pr.disk}.gpt`)} /dev/${pr.disk}`, 'exit 0', `backup gpt-${pr.disk}-20261206-010203.backup RUZJIFBBUlQAAAEAXAAAAA==`);
        const shrink = n < pr.size;
        const fsLine = pr.fs === 'ntfs' ? `cmd ${tool}${dry ? ' --no-action' : ''} --no-progress-bar -s ${n} /proc/self/fd/3` : `cmd /usr/sbin/resize2fs${dry ? ' -P' : ''} /proc/self/fd/3${dry ? '' : ` ${n / 1024}K`}`;
        const tableLines = [`write ${JSON.stringify({ op: 'gpt', entry: pr.num, copy: 'primary', field: 'endLBA', from: sect(pr.start + pr.size) - 1, to: sect(pr.start + n) - 1 })}`,
          `write ${JSON.stringify({ op: 'gpt', entry: pr.num, copy: 'backup', field: 'endLBA', from: sect(pr.start + pr.size) - 1, to: sect(pr.start + n) - 1 })}`];
        if (shrink) lines.push('progress phase=fs', 'disk.resize.shrinkingFs', fsLine, 'out Needed relocations : 0 (0 MB)', 'exit 0', 'progress phase=table', 'disk.resize.writingTable', ...tableLines);
        else lines.push('progress phase=table', 'disk.resize.writingTable', ...tableLines, 'progress phase=grow', fsLine, 'exit 0');
        lines.push('progress phase=kernel', `cmd BLKPG_RESIZE_PARTITION /dev/${pr.disk} ${pr.num} start=${pr.start} length=${n}`, 'exit 0', 'progress phase=verify', 'progress phase=done');
        lines.forEach((l, i) => answer(id, 'LOG', l, 150 + i * (dry ? 20 : 120)));
        setTimeout(() => {
          if (!dry && part === 'nvme0n1p3') { st.c = n; if (typeof globalThis.__lordDisks === 'function') globalThis.__lordDisks(); }
          globalThis.__lordAdmin(id, 'OK', JSON.stringify({ part, size: n, dry }));
        }, 200 + lines.length * (dry ? 20 : 120));
      } else answer(id, 'ERR', 'admin.unknownAction', 50);
      return id;
    },
  };
  globalThis.__appScene = { texts, parent, st };
})();
