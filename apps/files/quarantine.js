// quarantine.js — a file a Machines guest sent (docs/VIRTUALIZATION.md 6.21; lord.fs.stat's quarantine, which what comes
// out of such an archive carries too): one that would run or install something here when opened (a program, an
// installer, a desktop entry, a package, a script for another system) is never opened by a double click; Open With still
// opens it when the person picks an app. Pure, tested in server/tests/vm_xfer_test.mjs.
import { isProgram, isForeignProgram } from '../../sdk/filekinds.js';

const INSTALLS = /\.(deb|rpm|appimage|run|flatpak|flatpakref|flatpakrepo|snap|desktop|lpk|exe|msi|bat|cmd|com|scr|ps1|vbs|jar)$/i;
export function quarantineBlocks(e, st) {
  return !!(e && st && st.quarantine && !e.dir && (INSTALLS.test(String(e.name || '')) || isProgram(e) || isForeignProgram(e)));
}

// A file under ~/Android: Android apps can write there (LordBridge's container binds it as /sdcard/LordOS), so it is
// treated like a file from a machine: one that would run or install something is never opened by a double click (Open
// With still opens it when the person picks an app). home: the person's home folder.
export function underAndroid(path, home) {
  if (typeof path !== 'string' || typeof home !== 'string' || !home) return false;
  const root = `${home.replace(/\/+$/, '')}/Android/`;
  return path.startsWith(root) && !path.slice(root.length).split('/').includes('..');
}
export function androidBlocks(e, home) {
  return !!(e && !e.dir && underAndroid(e.path, home) && (INSTALLS.test(String(e.name || '')) || isProgram(e) || isForeignProgram(e)));
}
