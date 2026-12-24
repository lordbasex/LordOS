// kvmready.js — hardware virtualization ready when Machines is (GitHub #308; the maintainer's decision of 2026-12-02:
// after installing Machines nothing is asked for inside the app, and /dev/kvm works without logging out).
//
// Once per session, when lordos-machines is installed (at login, or when the Store installs it during the session): if
// this computer has /dev/kvm and this account can't open it yet, the closed admin action vm-kvm is asked for, quietly.
// It is the action the app's own buttons ask for (First run's Turn On, What Machines Needs, the window's Allow): it adds
// the account to the kvm group for the next logins and gives it an access list on /dev/kvm now. The admin helper answers
// only an administrator; for anyone else, or when it fails, nothing is said here and the app's own controls remain.
import { admin, loginFirst } from '@lordos/sdk';
import { kvmNotAllowed } from './model.js';

let asked = false;
export function kvmReadyOnce() {
  if (asked) return;
  try {
    if (typeof lord === 'undefined' || !lord.vm || !lord.vm.host || !admin.available()) return;
    if (!kvmNotAllowed(lord.vm.host())) return;
    asked = true;
    if (!loginFirst('kvm')) return;      // asked already in this session, before a theme switch (sdk/loginonce.js)
    admin.run('vm-kvm', '', null, { quiet: true }).catch(() => {});
  } catch (e) { /* the app's own controls remain */ }
}
