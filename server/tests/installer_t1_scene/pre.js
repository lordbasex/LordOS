// pre.js — goes before the theme bundle in tests/app_scene_headless.sh installer_t1_scene (a test tool, never shipped): a
// made-up administration helper in place of lord.admin, so nothing real is read or written. install-disks answers one disk
// of a MacBook Pro with a T1 chip (server/src/install/t1mac.h: `appleEfi`), with free space or, when the driver sets
// inst.room = false, without; with inst.t1 = false the same disk on any other computer; inst.usb: a USB disk; inst.esp =
// false: no EFI partition; inst.mac = false: another system's partition. install-run answers dry runs only
// and keeps every plan it got.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  const kids = new Map();
  const put = (p, c) => { drop(c); parent.set(c, p); if (!kids.has(p)) kids.set(p, new Set()); kids.get(p).add(c); };
  const drop = (c) => { const p = parent.get(c); if (p !== undefined && kids.has(p)) kids.get(p).delete(c); parent.delete(c); };
  // a destroyed node takes everything under it along, and its number goes to the next one made
  const forget = (id) => { for (const c of [...(kids.get(id) || [])]) forget(c); kids.delete(id); texts.delete(id); drop(id); };
  wrap('appendChild', put);
  wrap('insertBefore', put);
  wrap('removeChild', (p, c) => forget(c));
  wrap('destroy', forget);
  const realInfo = lord.system.info;
  lord.system.info = (...a) => ({ ...realInfo(...a), firstAccount: false });
  lord.secret = undefined;              // the account's password in an ordinary field: a secret one takes only this computer's own keys
  const MIB = 2048, GIB = 2097152;      // 512-byte sectors
  const st = { t1: true, room: true, usb: false, esp: true, mac: true, plans: [] };
  function disk() {
    const total = 490234752, p2 = 301 * MIB, end2 = p2 + 180 * GIB;
    const part = (num, start, size, extra) => ({ name: `nvme0n1p${num}`, num, start, end: start + size - 1, size: size * 512, fstype: '', label: '', fs: '', esp: false, biosboot: false, ...extra });
    return {
      name: 'nvme0n1', path: '/dev/nvme0n1', size: total * 512, model: 'AP0256J', vendor: '', transport: st.usb ? 'usb' : 'nvme', removable: false, usable: true, ptable: 'gpt', esp: st.esp, espPart: st.esp ? '/dev/nvme0n1p1' : '',
      ...(st.room ? { freeStart: end2, freeEnd: total - 35, freeBytes: (total - 34 - end2) * 512, freeOk: true, freeWhy: '' } : { freeStart: 0, freeEnd: 0, freeBytes: 0, freeOk: false, freeWhy: st.esp ? 'install.free.noRoom' : 'install.free.noEsp' }),
      lsec: 512, first: 34, last: total - 34, tableTag: `scene-${st.room}-${st.usb}-${st.esp}-${st.mac}`, manualOk: true, manualWhy: '',
      firmware: 'uefi', biosPart: 0, biosNeeded: false, fsAvail: ['ext4'], warnings: [], ...(st.t1 ? { appleEfi: true } : {}),
      parts: [...(st.esp ? [part(1, MIB, 300 * MIB, { esp: true, fstype: 'vfat', fs: 'vfat', label: 'EFI', loaders: ['APPLE'] })] : []), part(2, p2, st.room ? 180 * GIB : total - 34 - p2, { fstype: st.mac ? 'apfs' : 'ext4', fs: st.mac ? 'apfs' : 'ext4' })],
    };
  }
  let next = 1;
  const answer = (id, kind, text, ms) => setTimeout(() => globalThis.__lordAdmin(id, kind, text), ms);
  lord.admin = {
    available: () => true,
    request(action, arg) {
      const id = next++;
      if (action === 'install-disks') { answer(id, 'LOG', JSON.stringify(disk()), 100); answer(id, 'OK', '1', 200); }
      else if (action === 'install-run') {
        const pl = JSON.parse(arg);
        st.plans.push(pl);
        if (pl.dryRun !== true) { answer(id, 'ERR', 'install.badPlan', 100); return id; }
        // the root side's own rule (install.c apple_efi_check)
        if (st.t1 && pl.mode === 'erase' && pl.eraseAppleEfi !== true) { answer(id, 'ERR', 'install.appleEfiNotAcknowledged', 200); return id; }
        answer(id, 'LOG', `write ${JSON.stringify({ op: 'wipe', argv: ['/usr/sbin/wipefs', '-a', '/dev/nvme0n1'] })}`, 150);
        answer(id, 'OK', 'install.dryRun', 300);
      } else answer(id, 'ERR', 'admin.unknownAction', 50);
      return id;
    },
  };
  globalThis.__appScene = { texts, parent, inst: st };
})();
