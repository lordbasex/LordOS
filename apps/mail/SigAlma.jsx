// SigAlma.jsx — "✨ Create with Alma" for a signature (Settings → Signatures, Mail roadmap stage 2): the person types
// their details, Alma writes a short signature from them (writing.c's fixed "signature" action, on this computer; in the
// isolated Mail through the broker, sdk/writing.jsx writingRun), and only Use puts it into the signature being edited.
import { View, Text, useTheme, t, Button, TextInput, Spinner, writingReady, writingRun } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { Sheet } from './Setup.jsx';
import { sigAlmaText } from './sigalmamodel.js';

export function SigAlmaSheet({ name: name0 = '', onUse, onCancel }) {
  const th = useTheme();
  const [f, setF] = useState({ name: name0, role: '', company: '', contact: '' });
  const [st, setSt] = useState(null);                 // null, or writingmodel's { phase, text, error }
  const cancel = useRef(null);
  const ready = useRef(writingReady()).current;
  useEffect(() => () => cancel.current?.(), []);
  const text = sigAlmaText(f);
  const create = () => {
    cancel.current?.();
    setSt({ phase: 'waiting', text: '', error: null });
    cancel.current = writingRun({ action: 'signature', text }, setSt);
    if (!cancel.current) setSt({ phase: 'error', text: '', error: 'writing.off' });
  };
  const busy = st && (st.phase === 'waiting' || st.phase === 'writing');
  const set = (k) => (v) => setF((x) => ({ ...x, [k]: v }));
  const field = (k, label, autoFocus) => (
    <View style={{ gap: 3 }}>
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{label}</Text>
      <TextInput value={f[k]} onChange={set(k)} autoFocus={autoFocus} writing={false} />
    </View>
  );
  return (
    <Sheet width={460}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{`✨ ${t('mail.sig.alma.title')}`}</Text>
      {!ready ? <Text style={{ fontSize: 12, color: th.textDim, lineHeight: 1.4, textAlign: 'start' }}>{t('mail.sig.alma.unavailable')}</Text> : (
        <>
          <Text style={{ fontSize: 12, color: th.textDim, lineHeight: 1.4, textAlign: 'start' }}>{t('mail.sig.alma.hint')}</Text>
          {field('name', t('mail.sig.alma.name'), true)}
          <View style={{ flexDirection: 'row', gap: 8 }}>
            <View style={{ flex: 1 }}>{field('role', t('mail.sig.alma.role'))}</View>
            <View style={{ flex: 1 }}>{field('company', t('mail.sig.alma.company'))}</View>
          </View>
          {field('contact', t('mail.sig.alma.contact'))}
          {st ? (
            <View style={{ minHeight: 84, borderRadius: 8, borderWidth: 1, borderColor: th.separator, backgroundColor: th.inputBg, padding: 10, gap: 6 }}>
              {st.text ? <Text style={{ fontSize: 13, lineHeight: 19, color: th.text, textAlign: 'start', whiteSpace: 'pre-wrap' }}>{st.text}</Text> : null}
              {busy && !st.text ? <View style={{ flexDirection: 'row', gap: 6, alignItems: 'center' }}><Spinner size={13} /><Text style={{ fontSize: 12, color: th.textDim }}>{t('mail.sig.alma.writing')}</Text></View> : null}
              {st.phase === 'error' ? <Text style={{ fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{t(st.error === 'writing.off' ? 'mail.sig.alma.unavailable' : 'mail.sig.alma.failed')}</Text> : null}
            </View>
          ) : null}
        </>
      )}
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.close')} onClick={onCancel} />
        {ready ? <Button label={st ? t('mail.sig.alma.again') : t('mail.sig.alma.create')} disabled={!text || busy} primary={!st || st.phase === 'error'} onClick={create} /> : null}
        {st && st.phase === 'done' && st.text ? <Button primary label={t('mail.sig.alma.use')} onClick={() => onUse(st.text)} /> : null}
      </View>
    </Sheet>
  );
}
