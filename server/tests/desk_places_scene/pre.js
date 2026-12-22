// pre.js — goes before the theme bundle in tests/app_scene_headless.sh desk_places_scene (a test tool, never shipped): keeps
// which text each node shows and where it hangs, so driver.js can find and click them.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  // the pictures shown, by their src
  const images = new Map();
  wrap('setProp', (id, k, s) => { if (k === 'src' && typeof s === 'string') images.set(id, s); });
  wrap('destroy', (id) => images.delete(id));
  // made-up disks, mounted: lord.fs.volumes and lord.disks.list answer these, nothing real is read
  const M = '/media/ana/', GB = 1e9;
  const part = (name, fstype, size, o) => ({ name, fstype, size, start: +name.replace(/\D/g, '') || 1, label: '', partlabel: '', parttype: '', mountpoint: '', reserved: false, inuse: false, ...o });
  const disk = (name, transport, size, partitions) => ({ name, transport, size, partitions, removable: transport !== 'nvme' && transport !== 'loop', system: false, model: '', table: 'gpt' });
  const list = [
    disk('nvme1n1', 'nvme', 1000 * GB, [part('p1', 'ntfs', 300 * GB, { mountpoint: `${M}Main` }), part('p2', 'ntfs', GB, { parttype: 'de94bba4-06d1-4d40-a16a-bfd50179d6ac', reserved: true }),
      part('p3', 'ntfs', 300 * GB, { mountpoint: `${M}Games` }), part('p4', 'ext4', 100 * GB, { mountpoint: `${M}root`, parttype: '4f68bce3-e8cd-4db1-96e7-fbcaf984b709', label: 'Debian' })]),
    disk('sda', 'usb', 2000 * GB, [part('p1', 'hfsplus', 1900 * GB, { mountpoint: `${M}Studio` }), part('p2', 'hfsplus', GB, { parttype: '426f6f74-0000-11aa-aa11-00306543ecac' })]),
    disk('sdb', 'usb', 32 * GB, [part('p1', 'exfat', 32 * GB, { mountpoint: `${M}Stick` })]),
    disk('sdc', 'usb', 16 * GB, [part('p1', 'iso9660', 4 * GB, { mountpoint: `${M}LordOS`, label: 'LordOS' })]),
    disk('mmcblk0', 'mmc', 64 * GB, [part('p1', 'exfat', 64 * GB, { mountpoint: `${M}Camera` })]),
    { ...disk('sr0', 'optical', 4 * GB, []), fstype: 'udf', mountpoint: `${M}Film` },
  ];
  const vols = list.flatMap((d) => (d.partitions.length ? d.partitions : [d])).filter((p) => p.mountpoint).map((p) => ({ path: p.mountpoint, name: p.mountpoint.slice(M.length), fs: p.fstype, total: p.size, free: 1 }));
  vols.push({ path: `${M}share`, name: 'share', fs: 'cifs', total: 0, free: 0 });
  lord.fs.volumes = () => vols;
  if (lord.disks) lord.disks.list = () => list;
  globalThis.__appScene = { texts, parent, images };
})();
