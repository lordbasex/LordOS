// driverkernels.js — says when Broadcom's Wi-Fi, LordOS Studio's camera or Apple disks stop working on a newer kernel
// (docs/PACKAGES.md, "Drivers that don't build on a newer kernel"). DKMS builds those drivers for each kernel; one that
// doesn't build is left out there so that the update goes on (packaging/dkms). Said after the update that brought the
// kernel, before the restart that would use it, and once more on that kernel. startShell calls startDriverKernels().
import { settings } from './settings.js';
import { notify } from './notify.js';
import { admin } from './admin.js';
import { t } from './i18n.js';
import { DRIVER_NAMES, driverNotices, kernelNumber } from './driverkernelsmodel.js';

const told = () => { const v = settings.get().driverKernelsTold; return Array.isArray(v) ? v : []; };

export function checkDriverKernels() {
  let st = null;
  try { st = lord.hwinfo.driverKernels(); } catch (e) { return; }
  const news = driverNotices(st, told());
  if (!news.length) return;
  settings.set((s) => ({ ...s, driverKernelsTold: [...told(), ...news.map((n) => n.key)].slice(-40) }));
  for (const n of news) {
    const vars = { kernel: kernelNumber(n.kernel), old: kernelNumber(n.back) };
    notify({
      app: 'settings',
      sticky: true,
      title: t(n.when === 'next' ? 'shell.drivers.nextTitle' : 'shell.drivers.nowTitle', { name: t(DRIVER_NAMES[n.id]) }),
      body: t(n.when === 'next' ? 'shell.drivers.next' : n.back ? 'shell.drivers.now' : 'shell.drivers.nowhere', vars),
    });
  }
}

let started = false;
export function startDriverKernels() {
  if (started || typeof lord === 'undefined' || !lord.hwinfo || typeof lord.hwinfo.driverKernels !== 'function') return;
  started = true;
  setTimeout(checkDriverKernels, 20 * 1000);
  admin.onEvent((text) => { if (text === 'pkg changed') setTimeout(checkDriverKernels, 2000); });
}
