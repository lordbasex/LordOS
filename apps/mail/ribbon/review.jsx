// review.jsx — ribbon commands (see registry.js for the shape): Check accessibility (a11ymodel.js, A11yPanel.jsx), the
// Editor menu (what Mail's spelling already does), Print draft and Download (the draft as a file the person saves
// through the system's own save dialog: emlmodel.js).
import { View, useTheme, t, wm, saveFile, print } from '@lordos/sdk';
import { A11yPanel } from '../A11yPanel.jsx';
import { mailPrefs, setMailPref } from '../prefs.js';
import { docToHtml, docToText } from '../richdoc.js';
import { buildEml, fileName, htmlPage } from '../emlmodel.js';

// ---- icons: our own shapes, in the theme's color ----

const box = (s) => ({ width: s, height: s, alignItems: 'center', justifyContent: 'center', direction: 'ltr' });
const ink = (color, th) => color || th.textDim;

// a person with open arms inside a ring
function A11yIcon({ size = 18, color }) {
  const th = useTheme();
  const c = ink(color, th), s = size, w = Math.max(1.4, s * 0.09);
  return (
    <View style={{ ...box(s), borderRadius: s / 2, border: `${w}px solid ${c}` }}>
      <View style={{ width: s * 0.17, height: s * 0.17, borderRadius: s * 0.09, backgroundColor: c }} />
      <View style={{ marginTop: s * 0.05, width: s * 0.56, height: w, borderRadius: w / 2, backgroundColor: c }} />
      <View style={{ width: w, height: s * 0.2, backgroundColor: c }} />
      <View style={{ flexDirection: 'row', gap: s * 0.04, marginTop: -1 }}>
        <View style={{ width: w, height: s * 0.2, backgroundColor: c, transform: 'rotate(22deg)' }} />
        <View style={{ width: w, height: s * 0.2, backgroundColor: c, transform: 'rotate(-22deg)' }} />
      </View>
    </View>
  );
}
// lines of text with a check mark: the text was looked over
function EditorIcon({ size = 18, color }) {
  const th = useTheme();
  const c = ink(color, th), s = size, w = Math.max(1.4, s * 0.09);
  return (
    <View style={{ ...box(s), alignItems: 'flex-start', gap: s * 0.13, paddingLeft: s * 0.06 }}>
      <View style={{ width: s * 0.84, height: w, borderRadius: w / 2, backgroundColor: c }} />
      <View style={{ width: s * 0.6, height: w, borderRadius: w / 2, backgroundColor: c }} />
      <View style={{ width: s * 0.36, height: w, borderRadius: w / 2, backgroundColor: c }} />
      <View style={{ position: 'absolute', right: s * 0.08, bottom: s * 0.16, width: s * 0.2, height: s * 0.38, borderRightWidth: w + 0.4, borderBottomWidth: w + 0.4, borderColor: th.accent, transform: 'rotate(45deg)' }} />
    </View>
  );
}
// a printer: the paper going in, the body, the page coming out
function PrintIcon({ size = 18, color }) {
  const th = useTheme();
  const c = ink(color, th), s = size, w = Math.max(1.4, s * 0.09);
  return (
    <View style={box(s)}>
      <View style={{ width: s * 0.5, height: s * 0.22, borderWidth: w, borderBottomWidth: 0, borderColor: c, borderTopLeftRadius: 2, borderTopRightRadius: 2 }} />
      <View style={{ width: s * 0.9, height: s * 0.4, borderRadius: s * 0.1, border: `${w}px solid ${c}` }} />
      <View style={{ marginTop: -s * 0.14, width: s * 0.5, height: s * 0.3, borderWidth: w, borderColor: c, backgroundColor: th.windowBg, borderRadius: 1 }} />
    </View>
  );
}
// an arrow coming down onto a tray
function DownloadIcon({ size = 18, color }) {
  const th = useTheme();
  const c = ink(color, th), s = size, w = Math.max(1.4, s * 0.09);
  return (
    <View style={box(s)}>
      <View style={{ width: w, height: s * 0.5, backgroundColor: c }} />
      <View style={{ marginTop: -s * 0.3, width: s * 0.32, height: s * 0.32, borderRightWidth: w, borderBottomWidth: w, borderColor: c, transform: 'rotate(45deg)' }} />
      <View style={{ marginTop: s * 0.12, width: s * 0.8, height: w, borderRadius: w / 2, backgroundColor: c }} />
    </View>
  );
}

// ---- what the commands do ----

const openA11y = (ctx) => ctx.sheet?.(<A11yPanel ctx={ctx} onClose={() => ctx.sheet?.(null)} />);

// the draft's body as { html, text }: Compose's own (with the quoted original and the signature as they will be sent)
// when it gives one, else the editor's document
function body(ctx) {
  const own = ctx.actions?.docHtml?.();
  if (own && (own.html || own.text)) return { html: own.html || '', text: own.text || '' };
  const d = ctx.d || {};
  if (d.format === 'rich' && d.doc) return { html: docToHtml(d.doc), text: docToText(d.doc) };
  return { html: '', text: typeof d.body === 'string' ? d.body : d.doc ? docToText(d.doc) : '' };
}
const fromOf = (ctx) => ctx.actions?.from?.() || ctx.d?.from || null;

async function download(ctx, kind) {
  const d = ctx.d || {};
  const { html, text } = body(ctx);
  const name = fileName(d.subject, kind, t('mail.ribbon.review.fileName'));
  const data = kind === 'eml'
    ? buildEml({ from: fromOf(ctx), to: d.to, cc: d.cc, bcc: d.bcc, subject: d.subject, text, html, date: Date.now(), boundary: `${Date.now().toString(36)}${Math.random().toString(36).slice(2, 10)}` })
    : kind === 'html' ? htmlPage(d.subject, html || `<pre>${text.replace(/[&<>]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;' }[c]))}</pre>`)
      : `${text}\n`;
  try {
    const r = await saveFile(name, data);
    if (!r) return;                                  // cancelled
    if (!r.ok) { ctx.fail?.(t('mail.ribbon.review.saveFailed')); return; }
    const extra = kind === 'eml' && ((d.attachments || []).length || /￼/.test(d.doc?.text || '')) ? ` ${t('mail.ribbon.review.emlNote')}` : '';
    ctx.say?.(`${t('mail.ribbon.review.saved', { name: r.name || name })}${extra}`);
  } catch (e) { ctx.fail?.(t('mail.ribbon.review.saveFailed')); }
}

// Printing is lord.print (sdk/print.js). An isolated app has no lord.print: the broker has no print verb, so the command
// is shown switched off with the reason until the maintainer approves one (see docs: the report of this piece of work).
const canPrint = () => typeof lord !== 'undefined' && typeof lord.print !== 'undefined';
async function printDraft(ctx) {
  const d = ctx.d || {};
  const { text } = body(ctx);
  const head = [d.subject, (d.to || []).map((a) => a.email).filter(Boolean).join(', ')].filter(Boolean).join('\n');
  try { await print.open({ title: d.subject || t('mail.ribbon.review.fileName'), text: `${head}\n\n${text}` }); } catch (e) { ctx.fail?.(e.message || String(e)); }
}

const openSpelling = (ctx) => {
  if (ctx.actions?.openSettings) ctx.actions.openSettings('spelling');
  else wm.open('mail', { new: true, args: { settings: 'spelling' } });
};
function editorItems(ctx) {
  const p = mailPrefs.get();
  const n = ctx.ed?.spellCount ? ctx.ed.spellCount() : null;
  const items = [];
  if (n !== null) items.push({ label: n > 0 ? t('mail.ribbon.review.ed.count', { count: n }) : t('mail.ribbon.review.ed.clean'), disabled: true }, '-');
  if (ctx.ed?.spellNext) items.push({ label: t('mail.ribbon.review.ed.next'), disabled: !n, onClick: () => { ctx.ed.spellNext(); ctx.focus?.(); } });
  items.push(
    { label: t('mail.ribbon.review.ed.auto'), checked: !!p.autocorrect, onClick: () => setMailPref('autocorrect', !p.autocorrect) },
    { label: t('mail.ribbon.review.ed.caps'), checked: !!p.capitalize, onClick: () => setMailPref('capitalize', !p.capitalize) },
    { label: t('mail.ribbon.review.ed.warn'), checked: !!p.warnSpelling, onClick: () => setMailPref('warnSpelling', !p.warnSpelling) },
    '-',
    { label: t('mail.ribbon.review.a11y'), onClick: () => openA11y(ctx) },
    { label: t('mail.ribbon.review.ed.settings'), onClick: () => openSpelling(ctx) },
  );
  return items;
}

export const commands = [
  { id: 'review.editor', tab: 'message', also: ['options'], group: 'review', order: 10, label: 'mail.ribbon.review.editor',
    icon: EditorIcon, kind: 'menu', simple: true, big: true, items: editorItems },
  { id: 'review.a11y', tab: 'message', also: ['options'], group: 'review', order: 20, label: 'mail.ribbon.review.a11y',
    icon: A11yIcon, kind: 'button', big: true, run: openA11y },
  { id: 'review.print', tab: 'message', also: ['options'], group: 'print', order: 10, label: 'mail.ribbon.review.print',
    hint: canPrint() ? 'mail.ribbon.review.print' : 'mail.ribbon.review.printNo', icon: PrintIcon, kind: 'button', simple: true, big: true,
    enabled: () => canPrint(), run: printDraft },
  { id: 'review.download', tab: 'message', also: ['options'], group: 'save', order: 30, label: 'mail.ribbon.review.download',
    icon: DownloadIcon, kind: 'menu', big: true, items: (ctx) => [
      { label: t('mail.ribbon.review.downloadEml'), onClick: () => download(ctx, 'eml') },
      { label: t('mail.ribbon.review.downloadHtml'), onClick: () => download(ctx, 'html') },
      { label: t('mail.ribbon.review.downloadTxt'), onClick: () => download(ctx, 'txt') },
    ] },
];
