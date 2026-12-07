// SettingsWrite.jsx — Mail's Settings sections for writing and sending (Mail roadmap stage 2): Composing (the format,
// Undo send, the warning before sending), Signatures (several, with pictures, a contact card, links; one per account
// for new messages and one for replies; above or below the quote), Templates, and Spelling & languages (autocorrect,
// capitals, the person's replacements and dictionary). Everything here is Mail's own data (prefs.js, store.js); the
// person's dictionary is LordOS's, shared with every field (sdk/spell.js).
import {
  View, Text, useTheme, useStore, t, Button, TextInput, Segmented, Dropdown, GroupBox, FormRow, Toggle, ConfirmDialog, FilePicker,
  mailConfig, mailStatus, mailRequest, accountNames, isolatedPim, pickFileFd, closeFileFd, spellOn, spellWordsList, spellRemoveWord, spellAddWord, spellVersion,
} from '@lordos/sdk';
import { useRef, useState } from 'react';
import { useMailPrefs, setMailPref } from './prefs.js';
import { mailSignatures, mailTemplates, useSignatures, useTemplates } from './store.js';
import { addSignature, updateSignature, removeSignature, setSigDefault, removeTemplate, renameTemplate } from './sigmodel.js';
import { normalizeReplacements } from './autocorrect.js';
import { UNDO_CHOICES } from './schedulemodel.js';
import { RichEditor } from './RichEditor.jsx';
import { FormatBar, ToolButton, LinkSheet } from './FormatBar.jsx';
import { InlinePicture, pictureFileOk } from './Pictures.jsx';
import { SigAlmaSheet } from './SigAlma.jsx';
import { docParse, docFromText, docEdit, docImages, docToText, emptyDoc, intern } from './richdoc.js';

function Toggled({ label, on, onChange, detail }) {
  const th = useTheme();
  return (
    <FormRow label={label}>
      <View style={{ alignItems: 'flex-end', gap: 2 }}>
        <Toggle on={on} onChange={onChange} />
        {detail ? <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'end' }}>{detail}</Text> : null}
      </View>
    </FormRow>
  );
}

export function Composing() {
  const p = useMailPrefs();
  return (
    <>
      <GroupBox>
        <FormRow label={t('mail.settings.composeFormat')}>
          <Segmented small value={p.compose} onChange={(v) => setMailPref('compose', v)}
            options={[['rich', t('mail.compose.rich')], ['markdown', t('mail.compose.markdown')], ['plain', t('mail.compose.plain')]]} />
        </FormRow>
      </GroupBox>
      <GroupBox footer={t('mail.settings.undoSendHint')}>
        <FormRow label={t('mail.settings.undoSend')}>
          <Dropdown small width={150} value={p.undoSend} onChange={(v) => setMailPref('undoSend', v)}
            options={UNDO_CHOICES.map((s) => [s, s ? t('mail.settings.undoSeconds', { count: s }) : t('mail.settings.undoOff')])} />
        </FormRow>
        <Toggled label={t('mail.settings.warnSpelling')} on={p.warnSpelling} onChange={(v) => setMailPref('warnSpelling', v)} />
      </GroupBox>
    </>
  );
}

// ---- signatures ----

const editorColors = (th) => ({ text: th.text, dim: th.textDim, accent: th.accent, link: th.mode === 'dark' ? '#6cb4ff' : '#1a63d8', italic: th.mode === 'dark' ? '#d9cffb' : '#5b4aa3',
  selection: `${th.accent}55`, caret: th.accent, quoteBar: th.separator });

// a contact card from the account: the sending name in bold, then the address as a link (the rest is the person's)
function contactCard(acct) {
  let d = emptyDoc();
  const name = acct?.fullName || acct?.name || '';
  if (name) { d = docEdit(d, 0, 0, name, intern(d, { b: true })); d = docEdit(d, d.text.length, d.text.length, '\n', 0); }
  if (acct?.email) d = docEdit(d, d.text.length, d.text.length, acct.email, intern(d, { a: `mailto:${acct.email}`, u: true }));
  return d;
}

export function Signatures() {
  const th = useTheme();
  useStore(mailStatus);
  const sigs = useSignatures();
  const cfg = mailConfig.get();
  const mail = cfg.accounts.filter((a) => a.kind === 'mail');
  const names = accountNames(cfg.accounts);
  const [sel, setSel] = useState(sigs.list[0]?.id || '');
  const [doc, setDoc] = useState(() => (sigs.list[0] ? docParse(sigs.list[0].doc) : emptyDoc()));
  const [fmt, setFmt] = useState(null);
  const [imgs, setImgs] = useState({});
  const [sheet, setSheet] = useState(null);
  const [picker, setPicker] = useState(false);
  const [err, setErr] = useState('');
  const ed = useRef(null);
  const cur = sigs.list.find((s) => s.id === sel) || null;
  const open = (id) => { const s = mailSignatures.get().list.find((x) => x.id === id); setSel(id); setDoc(s ? docParse(s.doc) : emptyDoc()); setErr(''); };
  const save = (d) => { setDoc(d); if (sel) mailSignatures.set((x) => updateSignature(x, sel, { doc: d })); };
  const add = () => {
    const before = new Set(mailSignatures.get().list.map((s) => s.id));
    mailSignatures.set((x) => addSignature(x, t('mail.sig.newName', { n: x.list.length + 1 }), docFromText('')));
    const made = mailSignatures.get().list.find((s) => !before.has(s.id));
    if (made) open(made.id);
  };
  const remove = () => {
    if (!cur) return;
    // its pictures go from lord-maild's cache unless another signature uses them
    const others = new Set(mailSignatures.get().list.filter((s) => s.id !== cur.id).flatMap((s) => docImages(docParse(s.doc))));
    for (const k of docImages(docParse(cur.doc))) if (k.startsWith('sig:') && !others.has(k)) mailRequest('sig-image-del', { id: k.slice(4) }).catch(() => {});
    mailSignatures.set((x) => removeSignature(x, cur.id));
    const next = mailSignatures.get().list[0];
    if (next) open(next.id); else { setSel(''); setDoc(emptyDoc()); }
  };
  // a picture or logo: kept by lord-maild (sig-image-put), so the signature file holds only its id
  const putPicture = async (file) => {
    setErr('');
    try {
      const r = await mailRequest('sig-image-put', {}, { files: [file] });
      if (r && r.id) ed.current?.insertImage?.(`sig:${r.id}`);
    } catch (e) { setErr(t('mail.sig.pictureFailed')); }
    closeFileFd(file);
  };
  const pickPicture = () => {
    if (!isolatedPim()) { setPicker(true); return; }
    let f = null;
    try { f = pickFileFd(); } catch (e) { setErr(e.message); }
    if (f) { if (pictureFileOk(f.name)) putPicture(f); else { closeFileFd(f); setErr(t('mail.fmt.notPicture')); } }
  };
  const sigOpts = [['', t('mail.sig.none')], ...sigs.list.map((s) => [s.id, s.name])];
  return (
    <>
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.sig.hint')}</Text>
      <View style={{ flexDirection: 'row', gap: 14, minHeight: 300 }}>
        <View style={{ width: 180, gap: 2 }}>
          <View style={{ flex: 1, borderRadius: 8, borderWidth: 1, borderColor: th.separator, padding: 4, gap: 1, minHeight: 240 }}>
            {sigs.list.map((s) => (
              <View key={s.id} onClick={() => open(s.id)} style={{ height: 26, paddingHorizontal: 8, borderRadius: 5, justifyContent: 'center', backgroundColor: s.id === sel ? th.accent : 'transparent' }}>
                <Text style={{ fontSize: 13, color: s.id === sel ? '#fff' : th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{s.name}</Text>
              </View>
            ))}
            {!sigs.list.length ? <Text style={{ fontSize: 12, color: th.textDim, padding: 6, textAlign: 'start' }}>{t('mail.sig.empty')}</Text> : null}
          </View>
          <View style={{ flexDirection: 'row', gap: 4 }}>
            <Button small label="＋" onClick={add} />
            <Button small label="－" disabled={!cur} onClick={() => setSheet('remove')} />
          </View>
        </View>
        <View style={{ flex: 1, gap: 8, minWidth: 0 }}>
          {cur ? (
            <>
              <FormRow label={t('mail.sig.name')}>
                <View style={{ width: 240 }}><TextInput value={cur.name} onChange={(v) => mailSignatures.set((x) => updateSignature(x, cur.id, { name: v }))} /></View>
              </FormRow>
              <View style={{ borderRadius: 8, borderWidth: 1, borderColor: th.separator, overflow: 'hidden' }}>
                <FormatBar api={ed} fmt={fmt} onLink={() => setSheet({ link: ed.current?.linkAt?.() || null })} onPicture={pickPicture} pictureLabel={t('mail.sig.logo')}>
                  <ToolButton label="👤" hint={t('mail.sig.card')} onClick={() => {
                    const acct = mail.find((a) => mailSignatures.get().defaults[a.id]?.new === cur.id) || mail[0];
                    ed.current?.insertDoc?.(contactCard(acct));
                  }} />
                  <ToolButton label="✨" hint={t('mail.sig.alma.button')} onClick={() => setSheet('alma')} />
                </FormatBar>
                <View style={{ height: 1, backgroundColor: th.separator }} />
                <View style={{ height: 200 }}>
                  <RichEditor key={cur.id} doc={doc} onChange={save} colors={editorColors(th)} apiRef={ed} imgs={imgs} padding={12} label={t('mail.sig.menu')}
                    onSel={() => setFmt(ed.current?.state?.() || null)} onLinkRequest={(link) => setSheet({ link })}
                    renderImage={(k, w, h) => <InlinePicture k={k} pic={null} w={w} h={h} onSize={(key, sz) => setImgs((m) => (m[key] && m[key].w === sz.w ? m : { ...m, [key]: sz }))} />} />
                </View>
              </View>
              {err ? <Text style={{ fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{err}</Text> : null}
            </>
          ) : <Text style={{ fontSize: 13, color: th.textDim, textAlign: 'start' }}>{t('mail.sig.pick')}</Text>}
        </View>
      </View>
      {mail.map((a) => (
        <GroupBox key={a.id} title={names.get(a.id) || a.email}>
          <FormRow label={t('mail.sig.forNew')}>
            <Dropdown small width={220} value={sigs.defaults[a.id]?.new || ''} options={sigOpts} onChange={(v) => mailSignatures.set((x) => setSigDefault(x, a.id, 'new', v))} />
          </FormRow>
          <FormRow label={t('mail.sig.forReply')}>
            <Dropdown small width={220} value={sigs.defaults[a.id]?.reply || ''} options={sigOpts} onChange={(v) => mailSignatures.set((x) => setSigDefault(x, a.id, 'reply', v))} />
          </FormRow>
        </GroupBox>
      ))}
      <GroupBox>
        <FormRow label={t('mail.sig.place')}>
          <Dropdown small width={220} value={sigs.place} onChange={(v) => mailSignatures.set((x) => ({ ...x, place: v === 'below' ? 'below' : 'above' }))}
            options={[['above', t('mail.sig.placeAbove')], ['below', t('mail.sig.placeBelow')]]} />
        </FormRow>
      </GroupBox>
      {sheet === 'remove' && cur && (
        <ConfirmDialog destructive title={t('mail.sig.removeTitle', { name: cur.name })} okLabel={t('mail.sig.remove')} cancelLabel={t('mail.close')}
          onCancel={() => setSheet(null)} onOk={() => { setSheet(null); remove(); }} />
      )}
      {sheet === 'alma' && cur && (
        <SigAlmaSheet name={(mail.find((a) => mailSignatures.get().defaults[a.id]?.new === cur.id) || mail[0])?.fullName || ''} onCancel={() => setSheet(null)}
          onUse={(text) => { setSheet(null); ed.current?.insertDoc?.(docFromText(text)); }} />
      )}
      {sheet && typeof sheet === 'object' && 'link' in sheet && <LinkSheet link={sheet.link} onCancel={() => setSheet(null)} onDone={(href, label) => { setSheet(null); ed.current?.link?.(href, label); }} />}
      {picker && <FilePicker title={t('mail.fmt.pictureTitle')} onClose={() => setPicker(false)} onPick={(paths) => { setPicker(false); const p = [].concat(paths)[0]; if (p && pictureFileOk(p)) putPicture(p); else if (p) setErr(t('mail.fmt.notPicture')); }} />}
    </>
  );
}

// ---- templates ----

export function Templates() {
  const th = useTheme();
  const tpls = useTemplates();
  const [del, setDel] = useState(null);
  if (!tpls.list.length) return <Text style={{ fontSize: 13, color: th.textDim, textAlign: 'start' }}>{t('mail.tpl.empty')}</Text>;
  return (
    <>
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.tpl.hint')}</Text>
      <GroupBox>
        {tpls.list.map((tp) => (
          <View key={tp.id} style={{ flexDirection: 'row', alignItems: 'center', gap: 10, paddingVertical: 6 }}>
            <View style={{ width: 200 }}><TextInput value={tp.name} onChange={(v) => mailTemplates.set((x) => renameTemplate(x, tp.id, v))} /></View>
            <View style={{ flex: 1, minWidth: 0 }}>
              <Text style={{ fontSize: 12, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{tp.subject || t('mail.tpl.noSubject')}</Text>
              <Text style={{ fontSize: 11, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{docToText(docParse(tp.doc)).replace(/\s+/g, ' ').slice(0, 140)}</Text>
            </View>
            <Button small destructive label={t('mail.tpl.remove')} onClick={() => setDel(tp)} />
          </View>
        ))}
      </GroupBox>
      {del && <ConfirmDialog destructive title={t('mail.tpl.removeTitle', { name: del.name })} okLabel={t('mail.tpl.remove')} cancelLabel={t('mail.close')}
        onCancel={() => setDel(null)} onOk={() => { mailTemplates.set((x) => removeTemplate(x, del.id)); setDel(null); }} />}
    </>
  );
}

// ---- spelling & languages ----

export function Spelling() {
  const th = useTheme();
  const p = useMailPrefs();
  useStore(spellVersion);
  const [from, setFrom] = useState('');
  const [to, setTo] = useState('');
  const [word, setWord] = useState('');
  const checker = spellOn();
  const words = checker ? spellWordsList().slice().sort((a, b) => a.localeCompare(b)) : [];
  const addRepl = () => {
    const list = normalizeReplacements([...p.replacements.filter((r) => r.from.toLowerCase() !== from.trim().toLowerCase()), { from, to }]);
    setMailPref('replacements', list);
    setFrom(''); setTo('');
  };
  return (
    <>
      <GroupBox footer={checker ? t('mail.spell.hint') : t('mail.spell.noChecker')}>
        <Toggled label={t('mail.spell.autocorrect')} on={p.autocorrect} onChange={(v) => setMailPref('autocorrect', v)} detail={t('mail.spell.autocorrectDetail')} />
        <Toggled label={t('mail.spell.capitalize')} on={p.capitalize} onChange={(v) => setMailPref('capitalize', v)} />
        <Toggled label={t('mail.settings.warnSpelling')} on={p.warnSpelling} onChange={(v) => setMailPref('warnSpelling', v)} />
      </GroupBox>
      <GroupBox title={t('mail.spell.replacements')} footer={t('mail.spell.replacementsHint')}>
        {p.replacements.map((r) => (
          <View key={r.from} style={{ flexDirection: 'row', alignItems: 'center', gap: 10, paddingVertical: 4 }}>
            <Text style={{ width: 160, fontSize: 13, color: th.text, textAlign: 'start' }}>{r.from}</Text>
            <Text style={{ fontSize: 13, color: th.textDim }}>→</Text>
            <Text style={{ flex: 1, fontSize: 13, color: th.text, textAlign: 'start' }}>{r.to}</Text>
            <Button small label={t('mail.spell.remove')} onClick={() => setMailPref('replacements', p.replacements.filter((x) => x.from !== r.from))} />
          </View>
        ))}
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingVertical: 6 }}>
          <View style={{ width: 160 }}><TextInput value={from} onChange={setFrom} placeholder={t('mail.spell.replaceFrom')} spellCheck={false} writing={false} /></View>
          <Text style={{ fontSize: 13, color: th.textDim }}>→</Text>
          <View style={{ flex: 1 }}><TextInput value={to} onChange={setTo} placeholder={t('mail.spell.replaceTo')} spellCheck={false} writing={false} onSubmit={addRepl} /></View>
          <Button small disabled={!from.trim() || !to.trim() || /\s/.test(from.trim())} label={t('mail.spell.add')} onClick={addRepl} />
        </View>
      </GroupBox>
      {checker ? (
        <GroupBox title={t('mail.spell.dictionary')} footer={t('mail.spell.dictionaryHint')}>
          {words.map((w) => (
            <View key={w} style={{ flexDirection: 'row', alignItems: 'center', gap: 10, paddingVertical: 3 }}>
              <Text style={{ flex: 1, fontSize: 13, color: th.text, textAlign: 'start' }}>{w}</Text>
              <Button small label={t('mail.spell.remove')} onClick={() => spellRemoveWord(w)} />
            </View>
          ))}
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingVertical: 6 }}>
            <View style={{ flex: 1 }}><TextInput value={word} onChange={setWord} placeholder={t('mail.spell.newWord')} spellCheck={false} writing={false}
              onSubmit={() => { if (word.trim() && !/\s/.test(word.trim())) { spellAddWord(word.trim()); setWord(''); } }} /></View>
            <Button small disabled={!word.trim() || /\s/.test(word.trim())} label={t('mail.spell.add')} onClick={() => { spellAddWord(word.trim()); setWord(''); }} />
          </View>
        </GroupBox>
      ) : null}
    </>
  );
}

