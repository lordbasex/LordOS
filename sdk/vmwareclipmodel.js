// vmwareclipmodel.js — Settings → Clipboard's "Share the clipboard with the VMware host" (GitHub #76): what the
// page shows and what a click on its switch does. Pure logic; tests in server/tests/vmware_clip_model_test.mjs.
// lord-server reads settings.json "vmwareClipboard" itself (server/src/wl/vmuser.h); this only decides the UI.

// shown only in a VMware guest, as lord-server reports it (DMI, read in C: lord.wayland.vmware())
export const vmwareClipShown = (info) => !!(info && info.guest === true);

// the switch: turning it on asks first (the warning, in a dialog); turning it off never does
export function vmwareClipToggle(want, on) {
  if (!!want === !!on) return { kind: 'none' };
  return want ? { kind: 'confirm' } : { kind: 'set', value: false };
}

// a line under the switch while it is on: 'noTools' (open-vm-tools-desktop is missing), 'stopped' (the agent
// isn't running: it ended, or lord-server hasn't read the setting yet), or null
export function vmwareClipStatus(info, on) {
  if (!on || !vmwareClipShown(info)) return null;
  if (info.tools !== true) return 'noTools';
  if (info.enabled === true && info.running !== true) return 'stopped';
  return null;
}
