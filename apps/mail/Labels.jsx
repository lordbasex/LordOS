// Labels.jsx — Mail's labels (labelsmodel.js has the rules; docs/MAIL.md "Labels"): the store (labels.json in Mail's own
// data folder, like the view file: display choices, nothing another program reads), the chip and its icon, the menu's
// items, Settings → Labels, "Label with Alma", and Alma labelling new mail with its spoken alert.
//
// Alma: the mail is data in a fixed request (lord-server's writing.c "label"); the answer is read as numbers of the
// person's own list (parseLabelAnswer) and can only ever add a label, which Undo takes off again. Scam and Spam only
// mark. The spoken alert is a fixed sentence with a count and the label's own name: never anything from a message.
import {
  View, Text, useTheme, useStore, t, tOptional, Button, TextInput, Toggle, Checkbox, GroupBox, FormRow, ConfirmDialog, mailRequest, mailConfig, onMailEvent,
  writingReady, writingRun, speak, speakAvailable, dndActive, mailFocusModeOf, mailFocusActive,
} from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { fileStore } from './store.js';
import { Sheet } from './Setup.jsx';
import { addActivity } from './almastore.js';
import {
  normalizeLabels, labelName, bySlot, shown, labelFlag, addLabel, renameLabel, recolorLabel, moveLabel, removeLabel, setLabelFlag, COLORS, MAX_SLOT,
  almaList, labelRequest, proposals, autoSlots, pending, alertQueue, alertPush, alertTake, alertSentence, MARK_ONLY, dropSuspect, needsSafety, isSuspectSlot, trustSender, almaPlan, almaRequest, almaProposals, almaSeen, almaPick, almaOrders, almaAgree } from './labelsmodel.js';

const legacy = () => { try { return mailConfig.get()?.categories || null; } catch (e) { return null; } };
export const mailLabels = fileStore('labels.json', 'mailLabels', (raw) => normalizeLabels(raw, legacy()));
export const useLabels = () => useStore(mailLabels);
const tr = (k, v) => tOptional(k, v) || '';
export const nameOf = (l) => labelName(l, tr);

// ---- the icon and the chip ----

// Our own small shapes, one per kind of label; drawn with views, in the label's color.
export function LabelGlyph({ icon = 'tag', color, size = 12 }) {
  const s = size, c = color, w = Math.max(1.2, s * 0.13);
  const box = { width: s, height: s, alignItems: 'center', justifyContent: 'center', direction: 'ltr' };
  const ring = (d, extra) => ({ width: d, height: d, borderRadius: d / 2, border: `${w}px solid ${c}`, ...extra });
  if (icon === 'shield') {
    return <View style={box}><View style={{ width: s * 0.72, height: s * 0.84, borderTopLeftRadius: s * 0.14, borderTopRightRadius: s * 0.14, borderBottomLeftRadius: s * 0.4, borderBottomRightRadius: s * 0.4, border: `${w}px solid ${c}`, alignItems: 'center', justifyContent: 'center' }}><View style={{ width: w, height: s * 0.3, backgroundColor: c }} /></View></View>;
  }
  if (icon === 'ban') return <View style={box}><View style={{ ...ring(s * 0.84), alignItems: 'center', justifyContent: 'center' }}><View style={{ width: s * 0.6, height: w, backgroundColor: c, transform: 'rotate(45deg)' }} /></View></View>;
  if (icon === 'clock') return <View style={box}><View style={{ ...ring(s * 0.84), alignItems: 'center' }}><View style={{ marginTop: s * 0.12, width: w, height: s * 0.28, backgroundColor: c }} /></View></View>;
  if (icon === 'check') return <View style={box}><View style={{ marginTop: -s * 0.12, width: s * 0.34, height: s * 0.6, borderRightWidth: w + 0.3, borderBottomWidth: w + 0.3, borderColor: c, transform: 'rotate(45deg)' }} /></View>;
  if (icon === 'person' || icon === 'people') {
    return (
      <View style={{ ...box, gap: 1 }}>
        <View style={ring(s * 0.38)} />
        <View style={{ width: s * (icon === 'people' ? 0.9 : 0.66), height: s * 0.28, borderTopLeftRadius: s * 0.33, borderTopRightRadius: s * 0.33, borderWidth: w, borderBottomWidth: 0, borderColor: c }} />
      </View>
    );
  }
  if (icon === 'coin') return <View style={box}><View style={{ ...ring(s * 0.84), alignItems: 'center', justifyContent: 'center' }}><View style={{ width: w, height: s * 0.4, backgroundColor: c }} /></View></View>;
  if (icon === 'help') return <View style={box}><View style={{ ...ring(s * 0.84), alignItems: 'center', justifyContent: 'center' }}><View style={ring(s * 0.3)} /></View></View>;
  if (icon === 'bell') return <View style={{ ...box, gap: 1 }}><View style={{ width: s * 0.6, height: s * 0.56, borderTopLeftRadius: s * 0.3, borderTopRightRadius: s * 0.3, border: `${w}px solid ${c}` }} /><View style={{ width: s * 0.84, height: w, backgroundColor: c }} /></View>;
  if (icon === 'home') return <View style={{ ...box, gap: 0 }}><View style={{ width: s * 0.5, height: s * 0.5, borderLeftWidth: w, borderTopWidth: w, borderColor: c, transform: 'rotate(45deg)', marginBottom: -s * 0.2 }} /><View style={{ width: s * 0.6, height: s * 0.4, borderWidth: w, borderTopWidth: 0, borderColor: c }} /></View>;
  if (icon === 'news') return <View style={{ ...box, gap: s * 0.12 }}>{[0.84, 0.84, 0.5].map((k, i) => <View key={i} style={{ width: s * k, height: w, backgroundColor: c, alignSelf: 'flex-start' }} />)}</View>;
  if (icon === 'box') return <View style={box}><View style={{ width: s * 0.84, height: s * 0.7, borderRadius: s * 0.1, border: `${w}px solid ${c}`, alignItems: 'center' }}><View style={{ width: s * 0.3, height: w, marginTop: s * 0.14, backgroundColor: c }} /></View></View>;
  if (icon === 'cart') return <View style={{ ...box, gap: 1 }}><View style={{ width: s * 0.8, height: s * 0.44, borderBottomLeftRadius: s * 0.14, borderBottomRightRadius: s * 0.14, borderWidth: w, borderTopWidth: 0, borderColor: c }} /><View style={{ flexDirection: 'row', gap: s * 0.24 }}><View style={{ width: s * 0.16, height: s * 0.16, borderRadius: s * 0.08, backgroundColor: c }} /><View style={{ width: s * 0.16, height: s * 0.16, borderRadius: s * 0.08, backgroundColor: c }} /></View></View>;
  if (icon === 'spark') return <View style={box}><View style={{ width: s * 0.56, height: s * 0.56, backgroundColor: c, transform: 'rotate(45deg)', borderRadius: s * 0.08 }} /></View>;
  // the tag: a rounded label with its hole
  return <View style={box}><View style={{ width: s * 0.86, height: s * 0.6, borderRadius: s * 0.16, border: `${w}px solid ${c}`, justifyContent: 'center', paddingLeft: s * 0.1 }}><View style={{ width: s * 0.16, height: s * 0.16, borderRadius: s * 0.08, backgroundColor: c }} /></View></View>;
}

// A label on a message: its color, its icon and its name. compact: a row of the list (the name only when it fits).
export function LabelChip({ chip, selected, compact, onClick }) {
  const th = useTheme();
  const name = chip.name || nameOf(chip);
  const fg = selected ? '#fff' : th.text;
  return (
    <View onClick={onClick} accessibilityRole="text" accessibilityLabel={name}
      style={{ flexDirection: 'row', alignItems: 'center', gap: 3, height: compact ? 15 : 20, paddingHorizontal: compact ? 5 : 8, borderRadius: 10, flexShrink: 0, maxWidth: compact ? 110 : 220,
        backgroundColor: selected ? 'rgba(255,255,255,0.22)' : `${chip.color}33`, border: selected ? '1px solid rgba(255,255,255,0.6)' : `1px solid ${chip.color}66` }}>
      <LabelGlyph icon={chip.icon} color={selected ? '#fff' : chip.color} size={compact ? 9 : 12} />
      {name ? <Text style={{ fontSize: compact ? 10 : 11, fontWeight: 600, color: fg, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{name}</Text> : null}
    </View>
  );
}

// ---- acting on messages ----

// it: a list item; the conversation's messages in its own folder (as Main.jsx's actions do)
const targets = (it) => {
  const list = it.thread?.length ? it.thread : [{ acct: it.acct, folder: it.folder, uid: it.uid }];
  return { acct: it.acct, folder: it.folder, uids: list.filter((x) => x.folder === it.folder && x.acct === it.acct).map((x) => x.uid) };
};
// by: who labels it, for Hands' events (handseventsmodel.js byOf): the person's own menu, or Alma's labelling
export async function setLabel(it, slot, on, by = 'person') {
  if (!it || !bySlot(mailLabels.get(), slot)) return;
  await mailRequest('flag', { ...targets(it), ...(on ? { add: [labelFlag(slot)] } : { remove: [labelFlag(slot)] }) }, { by }).catch(() => {});
}

// The "Labels ▸" submenu of a message. onChange(slot, on) after each change; onManage opens Settings → Labels.
export function labelMenuItems(it, st, { onChange, onAlma, onManage } = {}) {
  const have = it?.labels || [];
  const rows = shown(st).concat(st.labels.filter((l) => !l.pane && have.includes(l.slot)));
  return [
    ...rows.map((l) => ({ label: nameOf(l), dot: l.color, checked: have.includes(l.slot), onClick: () => {
      const on = !have.includes(l.slot);
      // the person takes Scam or Spam off: its sender is fine from now on (labelsmodel.js trustSender)
      if (!on && it?.email && isSuspectSlot(mailLabels.get(), l.slot)) mailLabels.set((x) => trustSender(x, it.email));
      setLabel(it, l.slot, on).then(() => onChange?.(l.slot, on));
    } })),
    ...(rows.length ? ['-'] : []),
    ...(onAlma ? [{ label: `✦ ${t('mail.labels.alma')}`, onClick: onAlma }] : []),
    ...(onManage ? [{ label: t('mail.labels.manage'), onClick: onManage }] : []),
  ];
}

// A label removed: taken off every message that has it (each folder of each account, in pages)
async function stripLabel(slot) {
  let folders = [];
  try { folders = (await mailRequest('folders', {})).accounts || []; } catch (e) { folders = []; }
  for (const a of folders) {
    for (const f of a.folders || []) {
      if (f.noselect) continue;
      for (let page = 0; page < 20; page++) {
        let r = null;
        try { r = await mailRequest('list', { acct: a.id, folder: f.name, threaded: false, filter: 'all', label: slot, offset: 0, count: 200 }); } catch (e) { r = null; }
        const uids = (r?.items || []).map((x) => x.uid);
        if (!uids.length) break;
        try { await mailRequest('flag', { acct: a.id, folder: f.name, uids, remove: [labelFlag(slot)] }); } catch (e) { break; }
      }
    }
  }
}

// ---- Alma ----

const ask = (text) => new Promise((resolve, reject) => {
  const stop = writingRun({ action: 'label', target: '', text }, (s) => {
    if (s.phase === 'done') resolve(s.text);
    else if (s.phase === 'error') reject(new Error(s.error || 'llm.failed'));
  });
  if (!stop) reject(new Error('writing.off'));
});

// One message → the slots proposed (labels it doesn't have yet). forNew: only the ones ticked "Alma applies it".
// Mail's own facts decide what they can (labelsmodel.js almaPlan: Scam only from lord-maild's checks, never from the
// model; Newsletters, Notifications and Invoices from the list's marks and the subject); Alma is asked about the rest
// with "none" as an answer, and a label it gives to nearly every message is left out while it does (QA ws226).
let almaHistory = [];
export async function almaPropose(it, forNew = false) {
  const st = mailLabels.get();
  const list = almaList(st, forNew);
  if (!list.length) return [];
  let safety = '';
  try { safety = (await mailRequest('open', { acct: it.acct, folder: it.folder, uid: it.uid }))?.safety?.level || ''; } catch (e) { safety = ''; }
  const msg = { from: it.from, email: it.email, subject: it.subject, text: it.text, preview: it.preview, bulk: !!it.bulk, safety };
  const plan = almaPlan(st, list, msg);
  let answer = '';
  if (plan.ask.length) {
    // twice, the list the other way round the second time: only a label named both times counts (labelsmodel.js almaAgree)
    const [first, second] = almaOrders(plan.ask);
    answer = [await ask(almaRequest(first, msg, tr)), await ask(almaRequest(second, msg, tr))];
    const out = almaProposals(plan, answer, it.labels || [], almaHistory);
    almaHistory = almaSeen(almaHistory, almaAgree(almaPick(answer[0], first), almaPick(answer[1], second)));
    return out;
  }
  return almaProposals(plan, '', it.labels || []);
}

// what Alma did, for the activity list and its Undo (commandmodel.js undoOf, verb 'label')
function logLabelled(done) {
  const by = new Map();
  for (const d of done) for (const s of d.slots) {
    const k = `${s}|${d.it.acct}|${d.it.folder}`;
    if (!by.has(k)) by.set(k, { slot: s, acct: d.it.acct, from: d.it.folder, uids: [], keys: [] });
    by.get(k).uids.push(d.it.uid);
  }
  const slots = [...new Set([...by.values()].map((g) => g.slot))];
  for (const s of slots) {
    const groups = [...by.values()].filter((g) => g.slot === s);
    addActivity({ at: Date.now() + s / 1000, verb: 'label', to: nameOf(bySlot(mailLabels.get(), s)), slot: s, count: groups.reduce((n, g) => n + g.uids.length, 0), groups });
  }
}

// "Label with Alma" for the chosen messages: what it proposes for each, then Apply.
export function LabelAlmaSheet({ items, onClose, onDone }) {
  const th = useTheme();
  const st = useLabels();
  const [rows, setRows] = useState(() => items.map((it) => ({ it, slots: null, error: false })));
  const [busy, setBusy] = useState(true);
  const ready = !!writingReady();
  useEffect(() => {
    let alive = true;
    (async () => {
      if (!ready) { setBusy(false); return; }
      for (let i = 0; i < items.length && alive; i++) {
        let slots = [], error = false;
        try { slots = await almaPropose(items[i]); } catch (e) { error = true; }
        if (!alive) return;
        setRows((r) => r.map((x, k) => (k === i ? { ...x, slots, error } : x)));
      }
      if (alive) setBusy(false);
    })();
    return () => { alive = false; };
  }, []);
  const toggle = (i, s) => setRows((r) => r.map((x, k) => (k === i ? { ...x, slots: x.slots.includes(s) ? x.slots.filter((y) => y !== s) : [...x.slots, s] } : x)));
  const any = rows.some((r) => r.slots?.length);
  const apply = async () => {
    const done = rows.filter((r) => r.slots?.length);
    for (const r of done) for (const s of r.slots) await setLabel(r.it, s, true, 'alma');
    logLabelled(done);
    onDone?.();
    onClose();
  };
  return (
    <Sheet width={480}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{`✦ ${t('mail.labels.alma')}`}</Text>
      {!ready ? <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.alma.off')}</Text> : null}
      {/* measured (tests/mail_label_eval.mjs, the 1.7B model): what Mail decides by itself is right, what the model adds often is not */}
      {ready ? <Text style={{ fontSize: 11, color: '#ff9f0a', textAlign: 'start' }}>{t('mail.labels.almaSmall')}</Text> : null}
      <View style={{ gap: 8, maxHeight: 360, overflow: 'hidden' }}>
        {rows.slice(0, 12).map((r, i) => (
          <View key={`${r.it.acct}|${r.it.folder}|${r.it.uid}`} style={{ gap: 4 }}>
            <Text style={{ fontSize: 12, fontWeight: 600, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{r.it.subject || t('mail.noSubject')}</Text>
            <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 6, alignItems: 'center' }}>
              {r.slots === null && ready ? <Text style={{ fontSize: 12, color: th.textDim }}>{t('mail.labels.almaWorking')}</Text> : null}
              {r.slots && !r.slots.length ? <Text style={{ fontSize: 12, color: th.textDim }}>{t('mail.labels.almaNone')}</Text> : null}
              {(r.slots || []).map((s) => { const l = bySlot(st, s); return l ? <LabelChip key={s} chip={l} onClick={() => toggle(i, s)} /> : null; })}
            </View>
          </View>
        ))}
      </View>
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.cancel')} onClick={onClose} />
        <Button primary disabled={busy || !any} label={t('mail.labels.almaApply')} onClick={apply} />
      </View>
    </Sheet>
  );
}

// ---- Alma labels new mail, and says so ----

let front = true;                       // Mail's window is the one in front (Main.jsx tells)
export const setMailFront = (on) => { front = !!on; };
let queue = alertQueue();
let running = false;
let started = false;

const quietNow = () => {
  if (front) return 'drop';
  try { if (dndActive()) return true; } catch (e) { /* no session settings here: not quiet */ }
  try { if (mailFocusActive(mailFocusModeOf(mailConfig.get()))) return true; } catch (e) { /* no focus mode */ }
  return false;
};

function sayAlerts() {
  const st = mailLabels.get();
  const r = alertTake(queue, Date.now(), quietNow());
  queue = r.q;
  if (!r.batch) return;
  const sentence = alertSentence(r.batch, st, tr);
  if (!sentence) return;
  // the session already shows its own notification for new mail (sdk/mail.js); here only the voice, when one is
  // installed and the person kept spoken alerts on (BOP_VOICE "speak", as Read Aloud)
  try { if (st.speak && speakAvailable()) speak(sentence); } catch (e) { /* no voice */ }
}

// Scam and Spam are left out for a sender the person cleared, but only when lord-maild's own rules found nothing in this
// message (a forged From, failed authentication, lookalike domains or links: msgview.c safety). The From address alone
// can be forged, so a message those rules warn about, or one that can't be checked, keeps what Alma said.
async function clearedSlots(it, slots) {
  const st = mailLabels.get();
  if (!needsSafety(slots, st, it.email)) return slots;
  let level = '';
  try { level = (await mailRequest('open', { acct: it.acct, folder: it.folder, uid: it.uid }))?.safety?.level || ''; } catch (e) { level = ''; }
  return dropSuspect(slots, st, it.email, level);
}

async function classifyNew() {
  if (running) return;
  const st0 = mailLabels.get();
  if (!st0.almaNew || !writingReady()) return;
  running = true;
  try {
    // the newest of every Inbox; what is above each folder's mark is new
    const r = await mailRequest('list', { folder: '*inbox', threaded: false, filter: 'all', offset: 0, count: 40 });
    const p = pending(r.items || [], st0.marks);
    mailLabels.set((x) => ({ ...x, marks: p.marks }));
    const done = [];
    for (const it of p.todo) {
      if (!mailLabels.get().almaNew) break;
      let slots = [];
      try { slots = autoSlots(await almaPropose(it, true), mailLabels.get()); } catch (e) { break; }
      slots = await clearedSlots(it, slots);      // the model is busy or gone: next time
      if (!slots.length) continue;
      for (const s of slots) await setLabel(it, s, true, 'alma');
      done.push({ it, slots });
      queue = alertPush(queue, slots, mailLabels.get());
    }
    if (done.length) logLabelled(done);
  } catch (e) { /* offline or no accounts: the marks stay, the next sync tries again */ } finally { running = false; }
  sayAlerts();
}

// Called once by Mail's main window. New mail is labelled while this process lives: with the window open or minimized.
export function startLabels() {
  if (started) return;
  started = true;
  onMailEvent((ev) => { if (ev.ev === 'new') classifyNew(); });
  setInterval(sayAlerts, 30000);                       // what waited for the two minutes or for Do Not Disturb to end
}

// ---- Settings → Labels ----

function Swatches({ value, onPick }) {
  const th = useTheme();
  return (
    <View style={{ flexDirection: 'row', gap: 4 }}>
      {COLORS.map((c) => (
        <View key={c} onClick={() => onPick(c)} accessibilityRole="radio" accessibilityLabel={c} accessibilityState={{ checked: value === c }}
          style={{ width: 14, height: 14, borderRadius: 7, backgroundColor: c, borderWidth: 2, borderColor: value === c ? th.text : 'transparent' }} />
      ))}
    </View>
  );
}

export function LabelsSettings() {
  const th = useTheme();
  const st = useLabels();
  const [name, setName] = useState('');
  const [ask2, setAsk2] = useState(null);
  const [open, setOpen] = useState(0);
  const ready = !!writingReady();
  let voice = false;
  try { voice = !!speakAvailable(); } catch (e) { voice = false; }
  const set = (fn) => mailLabels.set((x) => fn(x));
  const add = () => { const r = addLabel(st, name, null, tr); if (r.slot) { mailLabels.set(() => r.st); setName(''); } };
  const full = st.labels.length >= MAX_SLOT;
  const head = (txt, w) => <Text style={{ width: w, fontSize: 10, fontWeight: 700, color: th.textDim, textAlign: 'center' }}>{txt}</Text>;
  return (
    <>
      <Text style={{ fontSize: 12, color: th.textDim, lineHeight: 1.4, textAlign: 'start' }}>{t('mail.labels.hint')}</Text>
      <GroupBox>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6, paddingHorizontal: 4, paddingBottom: 4 }}>
          <View style={{ flex: 1 }} />
          {head(t('mail.labels.inList'), 64)}{head(t('mail.labels.auto'), 64)}{head(t('mail.labels.speak'), 64)}
          <View style={{ width: 86 }} />
        </View>
        {st.labels.map((l, i) => (
          <View key={l.slot} style={{ gap: 6, paddingVertical: 4, paddingHorizontal: 4 }}>
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
              <View onClick={() => setOpen(open === l.slot ? 0 : l.slot)} accessibilityRole="button" accessibilityLabel={nameOf(l)} style={{ flex: 1, flexDirection: 'row', alignItems: 'center', gap: 8, minWidth: 0 }}>
                <LabelGlyph icon={l.icon} color={l.color} size={14} />
                <Text style={{ flex: 1, fontSize: 13, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{nameOf(l)}</Text>
              </View>
              <View style={{ width: 64, alignItems: 'center' }}><Checkbox checked={l.pane} onChange={(v) => set((x) => setLabelFlag(x, l.slot, 'pane', v))} accessibilityLabel={t('mail.labels.inList')} /></View>
              <View style={{ width: 64, alignItems: 'center' }}><Checkbox checked={l.auto} onChange={(v) => set((x) => setLabelFlag(x, l.slot, 'auto', v))} accessibilityLabel={t('mail.labels.auto')} /></View>
              <View style={{ width: 64, alignItems: 'center' }}><Checkbox checked={l.speak} onChange={(v) => set((x) => setLabelFlag(x, l.slot, 'speak', v))} accessibilityLabel={t('mail.labels.speak')} /></View>
              <View style={{ width: 86, flexDirection: 'row', gap: 2, justifyContent: 'flex-end' }}>
                <Button small plain label="↑" disabled={i === 0} onClick={() => set((x) => moveLabel(x, l.slot, -1))} />
                <Button small plain label="↓" disabled={i === st.labels.length - 1} onClick={() => set((x) => moveLabel(x, l.slot, 1))} />
                <Button small plain label="✕" title={t('mail.labels.remove')} onClick={() => setAsk2(l)} />
              </View>
            </View>
            {open === l.slot ? (
              <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, paddingInlineStart: 22 }}>
                <View style={{ width: 200 }}><TextInput value={l.name || nameOf(l)} placeholder={t('mail.labels.name')} onChange={(v) => set((x) => renameLabel(x, l.slot, v, tr))} /></View>
                <Swatches value={l.color} onPick={(c) => set((x) => recolorLabel(x, l.slot, c))} />
              </View>
            ) : null}
          </View>
        ))}
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, padding: 4 }}>
          <View style={{ flex: 1 }}><TextInput value={name} placeholder={t('mail.labels.new')} onChange={setName} onSubmit={add} /></View>
          <Button small label={t('mail.labels.add')} disabled={full || !name.trim()} onClick={add} />
        </View>
        {full ? <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.labels.full')}</Text> : null}
      </GroupBox>
      <GroupBox footer={t('mail.labels.almaNewHint')}>
        {!ready ? <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start', padding: 4 }}>{t('mail.alma.off')}</Text> : (
          <FormRow label={`✦ ${t('mail.labels.almaNew')}`}><Toggle on={st.almaNew} onChange={(v) => set((x) => ({ ...x, almaNew: !!v }))} /></FormRow>
        )}
        <FormRow label={t('mail.labels.speak')}><Toggle on={st.speak && voice} disabled={!voice} onChange={(v) => set((x) => ({ ...x, speak: !!v }))} /></FormRow>
        {!voice ? <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start', padding: 4 }}>{t('mail.labels.noVoice')}</Text> : null}
      </GroupBox>
      {ask2 ? (
        <ConfirmDialog destructive title={t('mail.labels.removeAsk', { name: nameOf(ask2) })} okLabel={t('mail.labels.remove')} cancelLabel={t('mail.cancel')}
          onCancel={() => setAsk2(null)} onOk={() => { const s = ask2.slot; setAsk2(null); set((x) => removeLabel(x, s)); stripLabel(s); }} />
      ) : null}
    </>
  );
}

export { MARK_ONLY };
