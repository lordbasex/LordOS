// own.js — the browser's own manager also offers to keep each password: a second copy outside the vault. The person can turn that
// one offer off here, and back on (docs/PASSWORDS-BROWSER.md "The browser's own offer"; approved by the maintainer 2026-12-29,
// A13). The browser asks them for the `privacy` permission; passwordSavingEnabled is the only setting of it that is ever named,
// here and in the whole extension (server/tests/pwext_own_test.mjs). Given back: the setting is cleared, never set to true, and the
// permission goes; the browser does the same by itself when the extension goes. It is for the pages of the extension's own tabs:
// the browser's question closes a popup.
const api = globalThis.browser ?? globalThis.chrome;
const msg = (k) => api.i18n.getMessage(k) || k;
const WANT = { permissions: ['privacy'] };
const setting = () => api.privacy?.services?.passwordSavingEnabled;

// 'on': the browser offers; 'off': we turned that off; 'other': somebody else decides it (a policy, another extension)
export async function state() {
  if (!(await api.permissions.contains(WANT)) || !setting()) return 'on';
  const s = await setting().get({});
  if (s.levelOfControl === 'controlled_by_this_extension') return s.value ? 'on' : 'off';
  return s.levelOfControl === 'controllable_by_this_extension' ? 'on' : 'other';
}
export async function stop() {
  // (first of all, and before any wait: the browsers want the person's press for it)
  if (!(await api.permissions.request(WANT)) || !setting()) return;
  if ((await state()) === 'on') await setting().set({ value: false });
}
export async function giveBack() {
  if (setting()) await setting().clear({});
  await api.permissions.remove(WANT);
}

// the block of a page: what it is, and the one button
export async function own(box) {
  const h = (tag, cls, text) => { const e = document.createElement(tag); e.className = cls; e.textContent = text; return e; };
  const now = await state().catch(() => 'other');
  const b = h('button', 'act', msg(now === 'off' ? 'ownBack' : 'ownStop'));
  b.hidden = now === 'other';
  b.addEventListener('click', async (e) => {
    if (!e.isTrusted || b.disabled) return;
    b.disabled = true;
    try { await (now === 'off' ? giveBack() : stop()); } catch { /* the block says how it is */ }
    own(box);
  });
  box.replaceChildren(h('h2', '', msg('ownTitle')), h('p', '', msg({ on: 'ownBody', off: 'ownDone', other: 'ownOther' }[now])), b);
  box.hidden = false;
}
