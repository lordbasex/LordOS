// mail_accounts_esc_scene.mjs — the scene of `node tests/menubar_test.mjs mail_accounts_esc_scene.mjs` (QA 0.8.10.3 R11):
// Escape closes Mail's accounts sheet, as it closes the password one; in "Remove this account?" it is Cancel, back to
// the list; with the name field focused it closes too. The real AccountsPanel (apps/mail/Setup.jsx) over one account.
// Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { t } from '../../sdk/index.js';
import { AccountsPanel, SheetHostContext } from '../../apps/mail/Setup.jsx';

const { texts, removed, parents } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shown = (s) => [...texts].filter(([id, v]) => v === s && inTree(id)).map(([id]) => id);
const click = async (textId) => { const id = parents.get(textId); __lordEvent('down', id, 1, 1, 0); __lordEvent('up', id, 1, 1, 0); await flush(); };
const esc = async () => { __lordKey(1, 1, 'Escape', '', '', 0); __lordKey(1, 0, 'Escape', '', '', 0); await flush(); };

const acct = { id: 'a1', kind: 'mail', name: 'ana@mail.test', email: 'ana@mail.test', user: 'ana@mail.test', imap: { host: 'h', port: 993 }, smtp: { host: 'h', port: 587 } };
lord.mail = new Proxy({ config: () => JSON.stringify({ accounts: [acct] }), saveConfig: () => {}, available: () => true }, { get: (o, k) => (k in o ? o[k] : () => undefined) });
let closed = 0;
function Win({ confirm }) {
  const [host, setHost] = React.useState(null);
  return h(rt.View, { style: { width: 900, height: 700 } },
    h(AppWindowContext.Provider, { value: { id: 'mail-1', args: {}, focused: true, overlayHost: host } },
      host ? h(SheetHostContext.Provider, { value: host }, h(AccountsPanel, { confirm, onClose: () => { closed++; }, onAdd: () => {}, onPassword: () => {} })) : null),
    h(rt.View, { ref: setHost }));
}
// one root for the whole scene (each rt.render makes a new one, and the old one stays)
let show = null;
function Root() { const [c, set] = React.useState(false); show = set; return h(Win, { key: String(c), confirm: c }); }
rt.render(h(Root));
await flush();
check('the accounts sheet shows', shown(t('mail.accounts.title')).length === 1);
await esc();
check('Escape closes it', closed === 1, `${closed}`);

closed = 0;
const remove = shown(t('mail.accounts.remove'))[0];
check('the account has Remove', !!remove);
if (remove) await click(remove);
check('the question shows', shown(t('mail.accounts.removeConfirm')).length === 1);
await esc();
check('Escape in the question goes back to the list', closed === 0 && shown(t('mail.accounts.title')).length === 1 && shown(t('mail.accounts.removeConfirm')).length === 0, `${closed}`);

closed = 0;
show(true);
await flush();
await esc();
check('a question opened by itself (Settings) closes', closed === 1, `${closed}`);
process.exit(0);
