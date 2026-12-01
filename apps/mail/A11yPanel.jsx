// A11yPanel.jsx — the sheet of the ribbon's "Check accessibility" (a11ymodel.js has the checks): the findings by
// severity, each one with Show (its place in the message) and, where the fix is mechanical, a button that does it.
import { View, Text, ScrollView, Button, TextInput, useTheme, t } from '@lordos/sdk';
import { useState } from 'react';
import { Sheet } from './Setup.jsx';
import { checkDraft, fixDoc, countBySeverity, SEVERITIES } from './a11ymodel.js';

const SEV_COLOR = { error: '#e5484d', warning: '#f5a524', tip: '#3b82f6' };
const FIX_LABEL = { alt: 'alt', caps: 'caps', heading: 'heading', blanks: 'blanks', tableHeader: 'tableHeader' };

// what the editor's handle can do for a finding (the handle grows: every call is optional)
const canFix = (ed, f) => {
  if (!f.fix) return false;
  if (f.fix.type === 'alt') return typeof ed?.imageAlt === 'function';
  if (f.fix.type === 'tableHeader') return typeof ed?.tableOp === 'function';
  return true;
};
function select(ed, a, b) {
  if (!ed || a < 0) return;
  if (ed.select) ed.select(a, b);
  else if (ed.setSelection) ed.setSelection(a, b);
  else if (ed.replaceDoc && ed.docNow) ed.replaceDoc(ed.docNow(), a);        // the caret at least
}

export function A11yPanel({ ctx, onClose }) {
  const th = useTheme();
  const ed = ctx.ed;
  // the editor's handle is made again on each of its draws: the one of now, for anything done after a selection settles
  const now = () => ctx.edRef?.current || ctx.ed;
  const after = (fn) => setTimeout(() => { fn(now()); setTimeout(() => again(), 0); }, 40);
  const [tick, setTick] = useState(0);
  const [alt, setAlt] = useState(null);                // { f, text }: the description being typed for a picture
  const [doc, setDoc] = useState(() => ed?.docNow?.() || ctx.d.doc || null);
  const findings = checkDraft({ subject: ctx.d.subject, doc });
  const counts = countBySeverity(findings);
  const again = (d = null) => { setDoc(d || ed?.docNow?.() || ctx.d.doc || null); setTick(tick + 1); };
  const show = (f) => { onClose(); if (f.a < 0) { ctx.actions?.focusSubject?.(); return; } select(now(), f.a, f.b); ctx.focus?.(); };
  const fix = (f) => {
    if (f.fix.type === 'alt') { setAlt({ f, text: '' }); return; }
    if (f.fix.type === 'tableHeader') { select(now(), f.a, f.a); after((e) => e?.tableOp?.('header')); return; }
    const d = fixDoc(doc, f);
    if (!d) return;
    if (ed?.replaceDoc) ed.replaceDoc(d, Math.max(0, Math.min(f.a, d.text.length)));
    else ctx.set?.({ doc: d });
    again(d);
  };
  const saveAlt = () => {
    const text = alt.text.trim();
    if (!text) return;
    select(now(), alt.f.a, alt.f.a + 1);            // the picture itself: imageAlt works on the selected one
    after((e) => e?.imageAlt?.(text));
    setAlt(null);
  };
  return (
    <Sheet width={520}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t('mail.ribbon.review.a11yTitle')}</Text>
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.ribbon.review.a11yIntro')}</Text>
      {alt ? (
        <View style={{ gap: 8 }}>
          <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t('mail.ribbon.review.altTitle')}</Text>
          <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.ribbon.review.altHint')}</Text>
          <TextInput value={alt.text} onChange={(text) => setAlt({ ...alt, text })} autoFocus onSubmit={saveAlt} />
          <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
            <Button label={t('mail.ribbon.review.back')} onClick={() => setAlt(null)} />
            <Button primary disabled={!alt.text.trim()} label={t('mail.ribbon.review.save')} onClick={saveAlt} />
          </View>
        </View>
      ) : findings.length === 0 ? (
        <View style={{ alignItems: 'center', gap: 6, paddingVertical: 22 }}>
          <View style={{ width: 34, height: 34, borderRadius: 17, backgroundColor: '#30a46c', alignItems: 'center', justifyContent: 'center', direction: 'ltr' }}>
            <View style={{ marginTop: -3, width: 9, height: 16, borderRightWidth: 2.4, borderBottomWidth: 2.4, borderColor: '#fff', transform: 'rotate(45deg)' }} />
          </View>
          <Text style={{ fontSize: 14, fontWeight: 600, color: th.text }}>{t('mail.ribbon.review.none')}</Text>
          <Text style={{ fontSize: 12, color: th.textDim }}>{t('mail.ribbon.review.noneDetail')}</Text>
        </View>
      ) : (
        <ScrollView style={{ maxHeight: 380 }}>
          <View style={{ gap: 12 }}>
            {SEVERITIES.filter((s) => counts[s]).map((s) => (
              <View key={s} style={{ gap: 6 }}>
                <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
                  <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: SEV_COLOR[s] }} />
                  <Text style={{ fontSize: 12, fontWeight: 700, color: th.textDim, textAlign: 'start' }}>{`${t(`mail.ribbon.review.sev.${s}`)} · ${counts[s]}`}</Text>
                </View>
                {findings.filter((f) => f.severity === s).map((f) => (
                  <View key={`${f.id}:${tick}`} accessibilityRole="listitem" style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingVertical: 8, paddingHorizontal: 10, borderRadius: 8,
                    backgroundColor: th.control }}>
                    <View style={{ width: 3, alignSelf: 'stretch', borderRadius: 2, backgroundColor: SEV_COLOR[s] }} />
                    <Text style={{ flex: 1, minWidth: 0, fontSize: 13, color: th.text, textAlign: 'start' }}>{t(`mail.ribbon.review.why.${f.kind}`, f.vars)}</Text>
                    {canFix(ed, f) ? <Button small label={t(`mail.ribbon.review.fix.${FIX_LABEL[f.kind]}`, f.vars)} onClick={() => fix(f)} /> : null}
                    <Button small label={t('mail.ribbon.review.show')} onClick={() => show(f)} />
                  </View>
                ))}
              </View>
            ))}
          </View>
        </ScrollView>
      )}
      {alt ? null : (
        <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
          <Button label={t('mail.ribbon.review.recheck')} onClick={() => again()} />
          <Button primary label={t('mail.close')} onClick={onClose} />
        </View>
      )}
    </Sheet>
  );
}
