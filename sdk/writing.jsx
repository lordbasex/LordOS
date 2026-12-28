// writing.jsx — "✨ AI" on selected text (docs/AI.md "Writing"): the shell's panel and its job. A text field hands the
// selection to openWriting's panel and gets the final text back only through onReplace, after the person's click;
// a third-party app never reaches the model. (0.8.10) An isolated system app (Mail) has its own lord.writing, through the
// broker (BOP_WRITING, server/src/sec/brokerspell.c): the same calls, lord-server's model and switch. The prompts are fixed in
// lord-server (server/src/llm/writing.c); the model's answer is plain text (writingmodel.js cleanOutput), shown as it
// streams in and inserted only on Replace. On whenever a model is installed, unless the person turned it off in
// Settings → AI → Writing (settings.writing.on === false, never turned back on by itself; writingmodel.js writingEnabled).
import { useEffect, useRef, useState } from 'react';
import { View, Text } from '@lordos/runtime';
import { useTheme } from './theme.js';
import { t as tr, tOptional, locale } from './i18n.js';
import { settings } from './settings.js';
import { Overlay } from './layers.js';
import { Button, Spinner, ScrollView, takeTextFocus, releaseTextFocus, focusToken, restoreFocus, textFocusOwner } from './components.jsx';
import { writingModel, writingEnabled, writingStart, writingStep, canReplace, translateTargets, writingMenuItem, tooLong, offersWriting } from './writingmodel.js';
import { spellLangs } from './spell.js';

const api = () => (typeof lord !== 'undefined' && lord.writing && typeof lord.writing.start === 'function' ? lord.writing : null);
const engine = () => (typeof lord !== 'undefined' && lord.sentinela) || null;

// the person's choice (Settings → AI → Writing): true, false, or null when never made; on by default with a model
export const writingChoice = () => { const w = settings.get().writing || {}; return typeof w.on === 'boolean' ? w.on : null; };
export const writingOn = () => writingChoice() !== false;
export function setWritingOn(on) { settings.set((s) => ({ ...s, writing: { ...(s.writing || {}), on: !!on } })); }

// The `alma` command (docs/AI.md "Writing from the terminal") follows the same switch and model: lord-server is told
// them (lord.writing.serve) and picks the installed model itself when a command asks.
function serveTerminal() {
  // an older lord-server, or refused (a community theme's code on the stack): skipped, told on the next change
  try {
    const w = api();
    if (!w || typeof w.serve !== 'function') return;
    w.serve(writingOn(), (settings.get().sentinela || {}).model || null);
  } catch (e) { /* skipped */ }
}
serveTerminal();
settings.subscribe(serveTerminal);

// the model to write with, or null (Writing off, no engine, no model); checked when a menu opens
export function writingReady() {
  const a = api();
  if (!a) return null;
  // an isolated system app: lord-server says the model (the shell's choice and switch), the person's switch is checked too
  if (a.appMode) { if (!writingOn()) return null; try { return a.ready() || null; } catch (e) { return null; } }
  const e = engine();
  let available = false, models = [];
  try { available = !!e?.available(); models = e?.models() || []; } catch (err) { available = false; }
  return writingModel({ on: writingEnabled(writingChoice(), models.length > 0), available, models, chosen: (settings.get().sentinela || {}).model });
}

// The ✨ AI row for a field's menu, or null when it isn't offered. open(action, target) opens the panel.
export function writingMenuFor({ secure, selected, allowed = true, open }) {
  const model = offersWriting({ secure, selected, allowed, ready: true }) ? writingReady() : null;
  if (!model) return null;
  const langName = (c) => tOptional(`languages.${c}`) || c;
  return writingMenuItem({ tr, langName, targets: translateTargets(locale.get().lang, spellLangs()), long: tooLong(selected),
    onAction: (action, target) => open({ action, target, model }) });
}

// The job: lord.writing.start, then its text as it streams (peek) and the end (take); onState(state) each time.
// Returns a function that cancels it.
function runJob({ model, action, target, text }, onState) {
  const a = api();
  let st = writingStart(), id = 0, stop = false;
  try { id = a.start(model, action, target || null, text); } catch (e) { onState(writingStep(st, { type: 'take', result: { ok: false, error: e.code || 'llm.failed' } })); return () => {}; }
  const until = Date.now() + 200000;
  const tick = () => {
    if (stop) return;
    let r = null;
    try { r = a.take(id); } catch (e) { r = { ok: false, error: 'llm.failed' }; }
    if (r) { st = writingStep(st, { type: 'take', result: r }); onState(st); return; }
    if (Date.now() > until) { try { a.cancel(id); } catch (e) { /* gone */ } st = writingStep(st, { type: 'take', result: { ok: false, error: 'llm.timeout' } }); onState(st); return; }
    let p = null;
    try { p = a.peek(id); } catch (e) { p = null; }
    if (p) { const n = writingStep(st, { type: 'peek', state: p.state, text: p.text }); if (n !== st) { st = n; onState(st); } }
    setTimeout(tick, 120);
  };
  setTimeout(tick, 60);
  return () => { stop = true; try { a.cancel(id); } catch (e) { /* gone */ } };
}

// One job outside the panel (Mail's "Create with Alma" for a signature): onState(state) as it streams, a function that
// cancels it, or null when Writing isn't ready. action is one of writing.c's fixed ones.
export function writingRun({ action, target = null, text }, onState) {
  const model = writingReady();
  if (!model || !api()) return null;
  return runJob({ model, action, target, text }, onState);
}

// the 1.7B model barely changes a text it is asked to improve and translates loosely (docs/AI.md "Writing", measured):
// a hint toward 4B under those two actions
const tip4b = (job) => /^qwen3-1\.7b/.test(String(job.model || '')) && (job.action === 'improve' || job.action === 'translate');

const TITLE = { fix: 'writing.action.fix', improve: 'writing.action.improve', shorter: 'writing.action.shorter',
  // (0.8.10) Mail's Alma menu (apps/mail/Alma.jsx): the same panel for a tone or for "answer every question"
  formal: 'writing.action.formal', friendly: 'writing.action.friendly', answer: 'writing.action.answer' };

// The panel, at { x, y } of the field's box (anchor), above the windows; bounds as the field's menu has them.
// job: { action, target, text, model }; onReplace(text) → false when the field's text changed meanwhile (none: no
// Replace, as for a page's text that isn't in a field). Without anchor it is drawn where the caller's layer is.
export function WritingPanel({ anchor, at, bounds, job, onReplace, onClose }) {
  const t = useTheme();
  const [st, setSt] = useState(writingStart);
  const [note, setNote] = useState(null);           // 'copied' | 'changed'
  const cancel = useRef(null);
  const view = useRef({});
  view.current = { st, onClose, onReplace };
  useEffect(() => {
    cancel.current = runJob(job, setSt);
    return () => cancel.current?.();
  }, []);
  const copy = () => { const s = view.current.st; if (s.text) { lord.clipboard.set(s.text, { origin: 'lordos' }); setNote('copied'); } };
  const replace = () => {
    const s = view.current.st;
    if (!canReplace(s)) return;
    if (!view.current.onReplace) return;
    if (view.current.onReplace(s.text) === false) { setNote('changed'); return; }
    view.current.onClose();
  };
  const discard = () => { cancel.current?.(); view.current.onClose(); };
  // the keys while it is open: Esc discards, Enter replaces (as its buttons), the field gets them back after
  useEffect(() => {
    const prev = focusToken();
    const tok = {};
    takeTextFocus(tok, (e) => {
      if (e.key === 'Escape') discard();
      else if (e.key === 'Enter' && !e.shift) replace();
      else if ((e.ctrl || e.meta) && e.base === 'c') copy();
    });
    return () => { const mine = textFocusOwner() === tok; releaseTextFocus(tok); if (mine) restoreFocus(prev); };
  }, []);
  const W = 400;
  const b = bounds || { w: 4000, h: 4000 };
  const left = Math.max(4, Math.min(at.x, b.w - W - 4)), top = Math.max(4, Math.min(at.y + 6, b.h - 300));
  const title = job.action === 'translate'
    ? tr('writing.action.translateTo', { language: tOptional(`languages.${job.target}`) || job.target }) : tr(TITLE[job.action]);
  const busy = st.phase === 'waiting' || st.phase === 'writing';
  const errText = st.phase === 'error' ? (st.error === 'llm.timeout' ? tr('writing.panel.timeout') : st.error === 'llm.language' ? tr('writing.panel.language') : tr('writing.panel.failed')) : '';
  const box = (
      <View keepFocus style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, pointerEvents: 'box-none' }}>
        <View onMouseDown={(e) => e?.stopPropagation?.()} style={{ position: 'absolute', left, top, width: W, padding: 12, gap: 10, borderRadius: 12,
          backgroundColor: t.mode === 'dark' ? '#2c2c31' : '#ffffff', border: `1px solid ${t.separator}`, boxShadow: '0 12px 34px rgba(0,0,0,0.35)' }}>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
            <Text style={{ fontSize: 15 }}>✨</Text>
            <Text style={{ flex: 1, fontSize: 13, fontWeight: 600, color: t.text, textAlign: 'start' }}>{title}</Text>
            {busy ? <Spinner size={13} /> : null}
          </View>
          <View style={{ minHeight: 60, maxHeight: 220, borderRadius: 8, backgroundColor: t.inputBg, border: `1px solid ${t.separator}`, overflow: 'hidden' }}>
            <ScrollView style={{ maxHeight: 218 }} contentStyle={{ padding: 9 }}>
              {st.text ? <Text style={{ fontSize: 13, lineHeight: 19, color: t.text, textAlign: 'start', whiteSpace: 'normal' }}>{st.text}</Text>
                : <Text style={{ fontSize: 12, color: t.textDim, textAlign: 'start' }}>{st.phase === 'error' ? errText : tr('writing.panel.waiting')}</Text>}
            </ScrollView>
          </View>
          {st.phase === 'error' && st.text ? <Text style={{ fontSize: 11, color: '#ff453a', textAlign: 'start' }}>{errText}</Text> : null}
          {tip4b(job) ? <Text style={{ fontSize: 11, color: t.textDim, textAlign: 'start' }}>{tr('writing.panel.tip4b')}</Text> : null}
          {note ? <Text style={{ fontSize: 11, color: note === 'changed' ? '#ff9f0a' : t.textDim, textAlign: 'start' }}>{tr(`writing.panel.${note}`)}</Text> : null}
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
            <Text style={{ flex: 1, fontSize: 11, color: t.textDim, textAlign: 'start' }}>{tr('writing.panel.local')}</Text>
            <Button small label={tr('writing.panel.discard')} onClick={discard} />
            <Button small label={tr('writing.panel.copy')} onClick={copy} disabled={!st.text || busy} />
            {onReplace ? <Button small primary label={tr('writing.panel.replace')} onClick={replace} disabled={!canReplace(st)} /> : null}
          </View>
        </View>
      </View>
  );
  // no anchor: the caller's own layer (a web app's page menu, at screen coordinates); no onReplace: Copy only
  return anchor ? <Overlay panel anchor={anchor}>{box}</Overlay> : box;
}
