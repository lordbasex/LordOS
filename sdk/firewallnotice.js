// firewallnotice.js — "Your firewall rules aren't in force" (GitHub #636, docs/FIREWALL.md): one notification per session
// when there are saved rules and lord-netperm can't apply them (no BPF in this kernel, or the service isn't running). It
// only says so: the rules stay saved, and Settings → Privacy shows why.
//
// It looks a few seconds after the session starts, and again when a rule changes. "Nobody answers" counts only when seen
// twice in a row (the service may still be starting), and lord.fw's first answer can come before the service has said
// anything: then it looks again, a few times. lord-server keeps "already said" (loginonce.js), so a theme switch doesn't
// say it again.
import { t } from './i18n.js';
import { notify } from './notify.js';
import { wm } from './windows.js';
import { loginFirst } from './loginonce.js';
import { firewall, firewallState } from './monitor.js';
import { savedRules, notInForce } from './firewallnoticemodel.js';

const FIRST = 12000, AGAIN = 20000, TRIES = 6;
let started = false, said = false, before = '', timer = 0, tries = 0;

const later = (ms) => { clearTimeout(timer); timer = setTimeout(look, ms); };
function look() {
  if (said) return;
  const why = notInForce(firewall.status());
  if (!why || !savedRules({ state: firewall.state(), ruleApps: firewall.ruleApps(), lists: firewall.lists() })) { before = ''; return; }
  // not known yet, or the service may still be starting: looked at again, a few times
  if (why === '?' || (why === 'daemon' && before !== 'daemon')) { before = why; if (tries++ < TRIES) later(why === '?' ? 3000 : AGAIN); return; }
  said = true;
  if (!loginFirst('firewall')) return;
  const open = () => wm.open('settings', { args: { section: 'privacy', page: 'network' } });
  notify({
    app: 'settings', title: t('firewall.notice.title'), body: t('firewall.notice.body'), whole: true, timeout: 20000,
    defaultAction: { id: 'open', run: open }, actions: [{ id: 'open', label: t('monitor.desc.openSettings'), run: open }],
  });
}

export function startFirewallNotice() {
  if (started || !firewall.available() || typeof lord.appId === 'string' || typeof lord.greeter !== 'undefined') return;
  started = true;
  later(FIRST);
  let rev = firewallState.get().rev;
  firewallState.subscribe(() => { const r = firewallState.get().rev; if (r !== rev) { rev = r; tries = 0; if (!said) later(2000); } });
}
