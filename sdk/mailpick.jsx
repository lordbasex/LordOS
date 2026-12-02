// mailpick.jsx — the session's own sheet for Mail's local search (meeting prep; docs/MAIL.md "Beyond the classic client",
// server/src/mail/mailxjobs.c). Trusted UI drawn by the shell, like the system file dialog (powerbox.jsx): lord-server
// searched the home folder and shows the hits here, never to Mail. The person ticks; Mail gets only the ticked hits' name
// and excerpt (lord.mail.localPickResolve), nothing of the others, and nothing at all on Cancel. The person's own
// (handsDeny): an AI agent's input can't answer it, and lord-server refuses its answer too.
import { createElement as h, useState } from 'react';
import { View, Text, mainBox } from '@lordos/runtime';
import { createStore, useStore } from './store.js';
import { useLocale, appName } from './i18n.js';
import { useTheme } from './theme.js';
import { Button, ScrollView } from './components.jsx';
import { Checkbox } from './controls.jsx';
import { getApp } from './windows.js';

const queue = createStore([]);           // [{ id, app, query, hits: [{ name, path, excerpt }] }]

if (typeof globalThis !== 'undefined') {
  globalThis.__lordMailPick = (data) => {
    if (!data || !Number.isInteger(data.id)) return;
    if (data.closed) { queue.set((q) => q.filter((x) => x.id !== data.id)); return; }
    const hits = (Array.isArray(data.hits) ? data.hits : []).slice(0, 30)
      .map((x) => ({ name: String(x?.name || ''), path: String(x?.path || ''), excerpt: String(x?.excerpt || '') }));
    queue.set((q) => [...q.filter((x) => x.id !== data.id), { id: data.id, app: String(data.app || 'mail'), query: String(data.query || ''), hits }]);
  };
}

function finish(item, picked) {
  queue.set((q) => q.filter((x) => x.id !== item.id));
  try { lord.mail.localPickResolve(item.id, picked); } catch (e) { /* lord-server gives the search up by itself */ }
}

function Sheet({ item }) {
  const th = useTheme();
  const { t } = useLocale();
  const [on, setOn] = useState({});
  const app = appName(getApp(item.app)) || item.app;
  const picked = item.hits.map((x, i) => i).filter((i) => on[i]);
  return h(View, { handsDeny: 'never', style: { position: 'absolute', ...mainBox(), alignItems: 'center', justifyContent: 'center', backgroundColor: 'rgba(0,0,0,0.35)', zIndex: 100000 } },
    h(View, { style: { width: 620, maxWidth: '94%', maxHeight: '86%', padding: 18, gap: 10, borderRadius: 14, backgroundColor: th.windowBg, border: `1px solid ${th.separator}`,
      boxShadow: '0 20px 60px rgba(0,0,0,0.5)' } },
    h(Text, { style: { fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' } }, t('powerbox.pick.title', { app, query: item.query })),
    h(Text, { style: { fontSize: 12, color: th.textDim, textAlign: 'start' } }, t(item.hits.length ? 'powerbox.pick.body' : 'powerbox.pick.none', { app })),
    item.hits.length ? h(ScrollView, { style: { maxHeight: 380 } },
      item.hits.map((x, i) => h(View, { key: i, style: { flexDirection: 'row', alignItems: 'flex-start', gap: 8, paddingVertical: 4 } },
        h(Checkbox, { checked: !!on[i], onChange: (v) => setOn((o) => ({ ...o, [i]: v })) }),
        h(View, { style: { flex: 1 } },
          h(Text, { style: { fontSize: 12, color: th.text, textAlign: 'start' } }, x.path || x.name),
          x.excerpt ? h(Text, { style: { fontSize: 11, color: th.textDim, textAlign: 'start' } }, x.excerpt) : null)))) : null,
    h(View, { style: { flexDirection: 'row', justifyContent: 'flex-end', gap: 8 } },
      h(Button, { label: t('powerbox.cancel'), handsDeny: 'never', onClick: () => finish(item, null) }),
      item.hits.length ? h(Button, { primary: true, final: true, handsDeny: 'never', disabled: !picked.length, label: t('powerbox.pick.share', { count: picked.length }), onClick: () => finish(item, picked) }) : null)));
}

// Mounted in the shell with the other system prompts. One sheet at a time.
export function MailPickPrompt() {
  const q = useStore(queue);
  if (!q.length) return null;
  return h(Sheet, { item: q[0], key: q[0].id });
}
