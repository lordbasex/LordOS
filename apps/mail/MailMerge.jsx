// MailMerge.jsx — the mail merge sheet (the ribbon's Options → Mail merge; the logic is mergemodel.js): one message
// written once, sent as separate copies, each with only its own person in To.
//
// Three steps: the people (pasted CSV / TSV text, a file where Mail can read one, or the draft's To field), the fields
// (buttons that put {{field}} in the subject or at the caret of the body), and the preview (each person's copy, what
// must be fixed first, how many). Sending is the person's own action: the Send and the confirmation buttons are
// `handsDeny final`, so an AI agent's input can never start a mass send. Copies go one after another through the window's
// normal send path (ctx.actions.sendOne), with progress, Stop, and a summary that keeps who failed for Retry.
//
// What Compose gives through ctx.actions (all optional; without sendOne the Send button says why it is off):
//   draftNow()                 the draft as it is now (the sheet outlives the draw that opened it); default ctx.d
//   editorNow()                the rich editor's handle now; default ctx.ed
//   sendOne(patch, opts)       sends ONE copy of the draft with patch = { to, cc, bcc, subject, doc | body } over it, through
//                              the normal path (attachments, signature, signing as chosen), without closing the window,
//                              touching the draft or holding it for Undo; opts.encrypt: false sends this copy signed
//                              only. Resolves { ok: true } or rejects / resolves { ok: false, error } (a code or text).
//   keysFor(emails)            resolves { 'lowercase address': bool }: whose public key is known (only asked when
//                              ctx.crypto.encrypt is on; without it nothing is sent while Encrypted is on)
import {
  View, Text, useTheme, t, Button, TextArea, Dropdown, Checkbox, ScrollView, ConfirmDialog, FilePicker, fs, isolatedPim, accountNames, mailAccounts,
  direction,
} from '@lordos/sdk';
import { useMemo, useRef, useState } from 'react';
import { Sheet } from './Setup.jsx';
import { docToText } from './richdoc.js';
import {
  parseTable, fromRecipients, addressField, nameField, mergeRecipients, usedFields, copyFor, mergeProblems, mergeReady, fieldToken,
  emptyRun, runNote, retryList, splitByKey, MERGE_MAX_ROWS, MERGE_MAX_COLS, MERGE_MAX_BYTES,
} from './mergemodel.js';

// Our own drawing for the command: two envelopes, one behind the other, and a person's mark on the front one.
export function MergeGlyph({ size = 18, color }) {
  const th = useTheme();
  const c = color || th.textDim, s = size, line = Math.max(1.2, s * 0.085);
  const env = { position: 'absolute', width: s * 0.66, height: s * 0.48, borderRadius: s * 0.08, border: `${line}px solid ${c}` };
  return (
    <View style={{ width: s, height: s }}>
      <View style={{ ...env, left: s * 0.28, top: s * 0.12, opacity: 0.55 }} />
      <View style={{ ...env, left: s * 0.06, top: s * 0.36, backgroundColor: th.windowBg, alignItems: 'center', justifyContent: 'center' }}>
        <View style={{ width: s * 0.16, height: s * 0.16, borderRadius: s * 0.08, backgroundColor: c }} />
        <View style={{ width: s * 0.3, height: s * 0.1, marginTop: s * 0.03, borderTopLeftRadius: s * 0.1, borderTopRightRadius: s * 0.1, backgroundColor: c }} />
      </View>
    </View>
  );
}

// previous / next in the preview: a drawn chevron that follows the reading direction
function Chevron({ back }) {
  const th = useTheme();
  const left = (direction() === 'rtl') !== !!back;
  return (
    <View style={{ width: 12, height: 12, alignItems: 'center', justifyContent: 'center' }}>
      <View style={{ width: 6, height: 6, borderTopWidth: 1.6, borderRightWidth: 1.6, borderColor: th.text, transform: `rotate(${left ? -135 : 45}deg)` }} />
    </View>
  );
}

const tableErr = (code) => t(`mail.ribbon.merge.err.${{ empty: 'empty', 'too-big': 'tooBig', 'too-many-rows': 'tooManyRows', 'too-many-columns': 'tooManyCols', 'unclosed-quote': 'quote' }[code] || 'empty'}`,
  { rows: MERGE_MAX_ROWS, cols: MERGE_MAX_COLS, kb: MERGE_MAX_BYTES / 1024 });

function Step({ n, label, on, done }) {
  const th = useTheme();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6, opacity: on || done ? 1 : 0.5 }}>
      <View style={{ width: 18, height: 18, borderRadius: 9, alignItems: 'center', justifyContent: 'center', backgroundColor: on ? th.accent : th.hover }}>
        <Text style={{ fontSize: 11, fontWeight: '700', color: on ? '#fff' : th.text }}>{String(n)}</Text>
      </View>
      <Text style={{ fontSize: 12, fontWeight: on ? '700' : '400', color: th.text }}>{label}</Text>
    </View>
  );
}

function Note({ children, warn }) {
  const th = useTheme();
  return <Text style={{ fontSize: 12, color: warn ? '#d9822b' : th.textDim, textAlign: 'start' }}>{children}</Text>;
}

// the first rows of the table, the address column marked
function TablePreview({ table, addr }) {
  const th = useTheme();
  const cols = table.fields.slice(0, 6), rows = table.rows.slice(0, 5);
  const cell = { flex: 1, minWidth: 0, fontSize: 11, paddingHorizontal: 6, paddingVertical: 3, textAlign: 'start' };
  return (
    <View style={{ borderRadius: 8, border: `1px solid ${th.separator}`, overflow: 'hidden' }}>
      <View style={{ flexDirection: 'row', backgroundColor: th.hover }}>
        {cols.map((f) => <Text key={f} numberOfLines={1} style={{ ...cell, fontWeight: '700', color: f === addr ? th.accent : th.text }}>{f}</Text>)}
      </View>
      {rows.map((r, i) => (
        <View key={i} style={{ flexDirection: 'row', borderTopWidth: 1, borderColor: th.separator }}>
          {cols.map((f) => <Text key={f} numberOfLines={1} style={{ ...cell, color: th.text }}>{String(r[f] || '').replace(/\n/g, ' ')}</Text>)}
        </View>
      ))}
    </View>
  );
}

export function MailMergeSheet({ ctx, onClose }) {
  const th = useTheme();
  const acts = ctx.actions || {};
  const draftNow = () => (acts.draftNow ? acts.draftNow() : ctx.d) || ctx.d;
  const [step, setStep] = useState('people');           // people | fields | preview | run | done
  const [src, setSrc] = useState('paste');              // paste | to
  const [text, setText] = useState('');
  const [picker, setPicker] = useState(false);
  const [fileErr, setFileErr] = useState('');
  const [addrPick, setAddrPick] = useState(null);       // the person's own choice of the address column
  const [draft, setDraft] = useState(draftNow);         // the draft the fields and the preview work on
  const [at, setAt] = useState(0);
  const [keepCc, setKeepCc] = useState(false);
  const [clearToo, setClearToo] = useState(false);
  const [confirm, setConfirm] = useState(false);
  const [run, setRun] = useState(emptyRun);
  const [prog, setProg] = useState({ i: 0, n: 0 });
  const [keyErr, setKeyErr] = useState('');
  const stop = useRef(false);

  const table = useMemo(() => (src === 'to' ? fromRecipients(draft.to) : parseTable(text)), [src, text, draft.to]);
  const addr = addrPick && table.fields.includes(addrPick) ? addrPick : addressField(table);
  const nameF = nameField(table, addr);
  const who = useMemo(() => mergeRecipients(table, addr), [table, addr]);
  const problems = useMemo(() => mergeProblems(draft, table, who.ok, { name: nameF }), [draft, table, who, nameF]);
  const ready = mergeReady(problems, who.ok.length);
  const hasCc = (draft.cc || []).length + (draft.bcc || []).length;
  const encrypting = !!ctx.crypto?.encrypt;
  const account = useMemo(() => {
    try { return accountNames(mailAccounts.list().filter((a) => a.kind === 'mail'))[draft.acct] || draft.fromEmail || draft.acct || ''; } catch (e) { return draft.fromEmail || draft.acct || ''; }
  }, [draft.acct, draft.fromEmail]);
  const canFile = !isolatedPim() && typeof fs?.read === 'function';

  const refresh = () => setDraft(draftNow());
  const go = (s) => { refresh(); setAt(0); setStep(s); };
  const readFile = (paths) => {
    setPicker(false);
    const p = [].concat(paths || [])[0];
    if (!p) return;
    try {
      const size = fs.stat(p)?.size || 0;
      if (size > MERGE_MAX_BYTES) { setFileErr(tableErr('too-big')); return; }
      setText(String(fs.read(p) || ''));
      setSrc('paste');
      setFileErr('');
    } catch (e) { setFileErr(t('mail.ribbon.merge.err.file')); }
  };

  // a field into the subject (at its end) or the body (at the caret, or at its end outside the rich editor)
  const putField = (f, where) => {
    const d = draftNow(), token = fieldToken(f);
    if (where === 'subject') ctx.set({ subject: `${d.subject || ''}${d.subject && !/\s$/.test(d.subject) ? ' ' : ''}${token}` });
    else {
      const ed = acts.editorNow ? acts.editorNow() : ctx.ed;
      if (d.format === 'rich' && ed?.insertText) ed.insertText(token);
      else if (d.format !== 'rich') ctx.set({ body: `${d.body || ''}${token}` });
    }
    setTimeout(refresh, 0);
    setTimeout(refresh, 120);
  };

  const sendAll = async (list, base = run) => {
    setConfirm(false);
    stop.current = false;
    setKeyErr('');
    const d = draftNow();
    let groups = { encrypt: [], clear: list, held: [] };
    if (encrypting) {
      let states = null;
      try { states = acts.keysFor ? await acts.keysFor(list.map((r) => r.email)) : null; } catch (e) { states = null; }
      if (!states) { setKeyErr(t('mail.ribbon.merge.noKeyCheck')); return; }
      groups = splitByKey(list, states, clearToo);
    }
    const enc = new Set(groups.encrypt.map((r) => r.index)), held = new Set(groups.held.map((r) => r.index));
    setStep('run');
    setProg({ i: 0, n: list.length });
    let r = base;
    setRun(r);
    for (let i = 0; i < list.length; i++) {
      if (stop.current) break;
      const rc = list[i];
      setProg({ i: i + 1, n: list.length });
      let res;
      if (held.has(rc.index)) res = { skipped: 'no-key' };
      else {
        const c = copyFor(d, rc, table, { name: nameF });
        const patch = { to: c.to, cc: keepCc ? d.cc : [], bcc: keepCc ? d.bcc : [], subject: c.subject, ...(d.format === 'rich' ? { doc: c.doc } : { body: c.body }) };
        try {
          const out = await acts.sendOne(patch, encrypting ? { encrypt: enc.has(rc.index) } : {});
          res = out && out.ok === false ? { error: out.error || 'error' } : { ok: true };
        } catch (e) { res = { error: e?.code || e?.message || 'error' }; }
      }
      r = runNote(r, rc, res);
      setRun(r);
    }
    setStep('done');
  };

  const left = step === 'done' ? retryList(who.ok, run) : [];
  const copy = step === 'preview' && who.ok.length ? copyFor(draft, who.ok[Math.min(at, who.ok.length - 1)], table, { name: nameF }) : null;
  const used = usedFields(draft);
  const whyOff = !acts.sendOne ? t('mail.ribbon.merge.noSend') : !who.ok.length ? t('mail.ribbon.merge.nobody') : !ready ? t('mail.ribbon.merge.fixFirst') : '';

  return (
    <Sheet width={640} onClose={onClose}>
      <Text style={{ fontSize: 15, fontWeight: '700', color: th.text, textAlign: 'start' }}>{t('mail.ribbon.merge.title')}</Text>
      <Note>{t('mail.ribbon.merge.lead')}</Note>
      <View style={{ flexDirection: 'row', gap: 16 }}>
        <Step n={1} label={t('mail.ribbon.merge.stepPeople')} on={step === 'people'} done />
        <Step n={2} label={t('mail.ribbon.merge.stepFields')} on={step === 'fields'} done={step !== 'people'} />
        <Step n={3} label={t('mail.ribbon.merge.stepPreview')} on={step === 'preview' || step === 'run' || step === 'done'} />
      </View>

      {step === 'people' && (
        <View style={{ gap: 8 }}>
          <View style={{ flexDirection: 'row', gap: 8, alignItems: 'center', flexWrap: 'wrap' }}>
            <Button small label={t('mail.ribbon.merge.paste')} primary={src === 'paste'} onClick={() => setSrc('paste')} />
            <Button small label={t('mail.ribbon.merge.useTo', { count: (draft.to || []).length })} primary={src === 'to'} disabled={!(draft.to || []).length}
              onClick={() => { refresh(); setSrc('to'); }} />
            {canFile ? <Button small label={t('mail.ribbon.merge.file')} onClick={() => setPicker(true)} /> : null}
          </View>
          {src === 'paste' ? (
            <>
              <TextArea value={text} onChange={setText} minRows={6} spellCheck={false} writing={false} placeholder={t('mail.ribbon.merge.pasteHint')}
                style={{ maxHeight: 160 }} />
              <Note>{t('mail.ribbon.merge.limits', { rows: MERGE_MAX_ROWS, cols: MERGE_MAX_COLS, kb: MERGE_MAX_BYTES / 1024 })}</Note>
            </>
          ) : null}
          {fileErr ? <Note warn>{fileErr}</Note> : null}
          {table.error && (src === 'to' || text.trim()) ? <Note warn>{tableErr(table.error)}</Note> : null}
          {!table.error ? (
            <>
              <TablePreview table={table} addr={addr} />
              <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
                <Text style={{ fontSize: 12, color: th.text }}>{t('mail.ribbon.merge.addrColumn')}</Text>
                <Dropdown small width={200} value={addr || ''} options={table.fields.map((f) => [f, f])} onChange={setAddrPick} />
              </View>
              <Note>{t('mail.ribbon.merge.count', { count: who.ok.length })}</Note>
              {who.invalid.length ? <Note warn>{t('mail.ribbon.merge.invalid', { count: who.invalid.length, rows: who.invalid.slice(0, 8).map((x) => x.index + 1).join(', ') })}</Note> : null}
              {who.duplicate.length ? <Note warn>{t('mail.ribbon.merge.duplicate', { count: who.duplicate.length, rows: who.duplicate.slice(0, 8).map((x) => x.index + 1).join(', ') })}</Note> : null}
            </>
          ) : null}
        </View>
      )}

      {step === 'fields' && (
        <View style={{ gap: 8 }}>
          <Note>{t('mail.ribbon.merge.fieldsLead')}</Note>
          <ScrollView style={{ maxHeight: 220 }}>
            <View style={{ gap: 6 }}>
              {table.fields.map((f) => (
                <View key={f} style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
                  <Text numberOfLines={1} style={{ flex: 1, minWidth: 0, fontSize: 12, color: th.text, fontFamily: 'monospace', textAlign: 'start', direction: 'ltr' }}>{fieldToken(f)}</Text>
                  {used.some((u) => u.trim().toLowerCase() === f.toLowerCase()) ? <Text style={{ fontSize: 11, color: '#30a46c' }}>{t('mail.ribbon.merge.used')}</Text> : null}
                  <Button small label={t('mail.ribbon.merge.toSubject')} onClick={() => putField(f, 'subject')} />
                  <Button small label={t('mail.ribbon.merge.toBody')} onClick={() => putField(f, 'body')} />
                </View>
              ))}
            </View>
          </ScrollView>
          <Note>{t('mail.ribbon.merge.fallbackHint', { example: `{{${table.fields[0] || 'name'}|…}}` })}</Note>
          <Text numberOfLines={1} style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{`${t('mail.compose.subject')} ${draft.subject || ''}`}</Text>
        </View>
      )}

      {step === 'preview' && (
        <View style={{ gap: 8 }}>
          {problems.unknown.length ? <Note warn>{t('mail.ribbon.merge.unknown', { fields: problems.unknown.map(fieldToken).join(' ') })}</Note> : null}
          {problems.raw ? <Note warn>{t('mail.ribbon.merge.raw')}</Note> : null}
          {problems.rows.length ? (
            <Note warn>{t('mail.ribbon.merge.emptyFor', { count: problems.rows.length, who: problems.rows.slice(0, 4).map((x) => `${x.email} (${x.fields.join(', ')})`).join('; ') })}</Note>
          ) : null}
          {problems.noFields && who.ok.length ? <Note>{t('mail.ribbon.merge.noFields')}</Note> : null}
          {copy ? (
            <View style={{ gap: 4, padding: 10, borderRadius: 8, border: `1px solid ${th.separator}` }}>
              <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
                <Button small icon={<Chevron back />} disabled={at <= 0} onClick={() => setAt(at - 1)} />
                <Text style={{ fontSize: 12, color: th.textDim }}>{t('mail.ribbon.merge.nOf', { n: Math.min(at, who.ok.length - 1) + 1, count: who.ok.length })}</Text>
                <Button small icon={<Chevron />} disabled={at >= who.ok.length - 1} onClick={() => setAt(at + 1)} />
              </View>
              <Text numberOfLines={1} style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{`${t('mail.compose.to')} ${copy.to[0].name ? `${copy.to[0].name} <${copy.to[0].email}>` : copy.to[0].email}`}</Text>
              <Text numberOfLines={1} style={{ fontSize: 12, fontWeight: '700', color: th.text, textAlign: 'start' }}>{`${t('mail.compose.subject')} ${copy.subject}`}</Text>
              <ScrollView style={{ maxHeight: 170 }}>
                <Text style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{draft.format === 'rich' ? docToText(copy.doc) : copy.body}</Text>
              </ScrollView>
            </View>
          ) : <Note warn>{t('mail.ribbon.merge.nobody')}</Note>}
          {hasCc ? <Checkbox checked={keepCc} onChange={setKeepCc} label={t('mail.ribbon.merge.keepCc', { count: hasCc })} /> : null}
          {encrypting ? <Checkbox checked={clearToo} onChange={setClearToo} label={t('mail.ribbon.merge.clearToo')} /> : null}
          {encrypting ? <Note>{t('mail.ribbon.merge.encryptNote')}</Note> : null}
          {(draft.attachments || []).length ? <Note>{t('mail.ribbon.merge.attachments', { count: draft.attachments.length })}</Note> : null}
          {keyErr ? <Note warn>{keyErr}</Note> : null}
          {whyOff ? <Note warn>{whyOff}</Note> : null}
        </View>
      )}

      {step === 'run' && (
        <View style={{ gap: 8 }}>
          <Text style={{ fontSize: 13, color: th.text, textAlign: 'start' }}>{t('mail.ribbon.merge.progress', { n: prog.i, count: prog.n })}</Text>
          <View style={{ height: 6, borderRadius: 3, backgroundColor: th.hover, overflow: 'hidden' }}>
            <View style={{ height: 6, width: `${prog.n ? Math.round((prog.i / prog.n) * 100) : 0}%`, backgroundColor: th.accent }} />
          </View>
          <Note>{t('mail.ribbon.merge.keepOpen')}</Note>
        </View>
      )}

      {step === 'done' && (
        <View style={{ gap: 6 }}>
          <Text style={{ fontSize: 13, color: th.text, textAlign: 'start' }}>{t('mail.ribbon.merge.summary', { sent: run.sent.length, failed: run.failed.length, left: left.length - run.failed.length })}</Text>
          {run.skipped.length ? <Note warn>{t('mail.ribbon.merge.heldNoKey', { count: run.skipped.length, who: run.skipped.slice(0, 6).map((x) => x.email).join(', ') })}</Note> : null}
          {run.failed.length ? (
            <ScrollView style={{ maxHeight: 140 }}>
              <View style={{ gap: 2 }}>
                {run.failed.map((f) => <Text key={f.index} style={{ fontSize: 12, color: '#e5484d', textAlign: 'start' }}>{`${f.email}: ${f.error}`}</Text>)}
              </View>
            </ScrollView>
          ) : null}
        </View>
      )}

      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8, marginTop: 4 }}>
        {step === 'run' ? <Button label={t('mail.dictate.stop')} onClick={() => { stop.current = true; }} /> : null}
        {step === 'people' || step === 'fields' || step === 'preview' ? <Button label={t('mail.cancel')} onClick={onClose} /> : null}
        {step === 'fields' ? <Button label={t('mail.ribbon.merge.back')} onClick={() => go('people')} /> : null}
        {step === 'preview' ? <Button label={t('mail.ribbon.merge.back')} onClick={() => go('fields')} /> : null}
        {step === 'people' ? <Button primary label={t('mail.setup.next')} disabled={!!table.error || !who.ok.length} onClick={() => go('fields')} /> : null}
        {step === 'fields' ? <Button primary label={t('mail.setup.next')} onClick={() => go('preview')} /> : null}
        {step === 'preview' ? (
          <Button primary final handsDeny label={t('mail.ribbon.merge.send', { count: who.ok.length })} disabled={!!whyOff} onClick={() => { refresh(); setConfirm(true); }} />
        ) : null}
        {step === 'done' && left.length && acts.sendOne ? (
          <Button final handsDeny label={t('mail.ribbon.merge.retry', { count: left.length })} onClick={() => sendAll(left, { ...run, failed: [] })} />
        ) : null}
        {step === 'done' ? <Button primary label={t('mail.cals.done')} onClick={onClose} /> : null}
      </View>

      {confirm && (
        <ConfirmDialog final handsDeny cautious title={t('mail.ribbon.merge.confirmTitle', { count: who.ok.length })}
          detail={t('mail.ribbon.merge.confirmDetail', { count: who.ok.length, account })} okLabel={t('mail.compose.send')} cancelLabel={t('mail.cancel')}
          onCancel={() => setConfirm(false)} onOk={() => sendAll(who.ok)} />
      )}
      {picker && <FilePicker title={t('mail.ribbon.merge.file')} onClose={() => setPicker(false)} onPick={readFile} />}
    </Sheet>
  );
}
