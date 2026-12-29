// driverkernelsmodel.js — what to say when a driver that DKMS builds isn't there for one of the kernels
// (sdk/driverkernels.js, lord.hwinfo.driverKernels(), packaging/dkms). Pure: server/tests/driver_kernels_test.mjs.

// id (DKMS's module) → its name's key in the shell catalog
export const DRIVER_NAMES = {
  'broadcom-sta': 'shell.drivers.wifi',
  v4l2loopback: 'shell.drivers.camera',
  'linux-apfs-rw': 'shell.drivers.apfs',
};

// "6.12.122" of "6.12.122+deb13-amd64"
export const kernelNumber = (k) => (/^\d+(\.\d+)*/.exec(String(k || '')) || [''])[0];

// The driver isn't for that kernel (its compiler refused it, or its own files say so) — or its build was cut short, or
// nobody has tried: then it can still come, and "isn't available yet" would be false.
export const notForIt = (why) => why === 'build' || why === 'no';

// What to say of a notice, as the ends of the shell.drivers.* keys: next, now or nowhere, and nextAgain, nowAgain, nowhereAgain.
export const noticeText = (n) => `shell.drivers.${n.when === 'next' ? 'next' : n.back ? 'now' : 'nowhere'}${n.again ? 'Again' : ''}`;

// [{ id, kernel, when, back, again, key }], only what told (the keys said before) hasn't: when 'next' is a kernel that the next
// start will use, while the driver works on this one; 'now' is the running kernel. back: the kernel to choose in the boot
// menu to keep the driver, '' when it works on none. again: it wasn't built this time and is tried again.
export function driverNotices(st, told = []) {
  if (!st || !st.running || !Array.isArray(st.kernels) || !Array.isArray(st.drivers)) return [];
  const newest = st.kernels[st.kernels.length - 1] || '';
  const out = [];
  for (const d of st.drivers) {
    if (!DRIVER_NAMES[d.id] || !Array.isArray(d.built)) continue;
    let n = null;
    if (!d.built.includes(st.running)) n = { id: d.id, kernel: st.running, when: 'now', back: d.built[d.built.length - 1] || '' };
    else if (newest !== st.running && st.kernels.includes(st.running) && !d.built.includes(newest)) n = { id: d.id, kernel: newest, when: 'next', back: st.running };
    if (!n) continue;
    n.again = !notForIt((d.why || {})[n.kernel]);
    n.key = `${n.id} ${n.kernel} ${n.when}${n.again ? ' again' : ''}`;
    if (!told.includes(n.key)) out.push(n);
  }
  return out;
}
