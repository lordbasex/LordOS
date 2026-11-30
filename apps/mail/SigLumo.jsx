// SigLumo.jsx — "✨ Create with Lumo" for a signature (Settings → Signatures, Mail roadmap stage 2): the person types
// their details, Lumo writes a short signature from them (writing.c's fixed "signature" action, on this computer; in the
// isolated Mail through the broker, sdk/writing.jsx writingRun), and only Use puts it into the signature being edited.
import { View, Text, useTheme, t, Button, TextInput, Spinner, writingReady, writingRun } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { Sheet } from './Setup.jsx';
import { sigLumoText } from './siglumomodel.js';

export function SigLumoSheet({ name: name0 = '', onUse, onCancel }) {
  const th = useTheme();
  const [f, setF] = useState({ name: name0, role: '', company: '', contact: '' });
  const [st, setSt] = useState(null);                 // null, or writingmodel's { phase, text, error }
  const cancel = useRef(null);
  const ready = useRef(writingReady()).current;
  useEffect(() => () => cancel.current?.(), []);
  const text = sigLumoText(f);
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
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{`✨ ${t('mail.sig.lumo.title')}`}</Text>
      {!ready ? <Text style={{ fontSize: 12, color: th.textDim, lineHeight: 1.4, textAlign: 'start' }}>{t('mail.sig.lumo.unavailable')}</Text> : (
        <>
          <Text style={{ fontSize: 12, color: th.textDim, lineHeight: 1.4, textAlign: 'start' }}>{t('mail.sig.lumo.hint')}</Text>
          {field('name', t('mail.sig.lumo.name'), true)}
          <View style={{ flexDirection: 'row', gap: 8 }}>
            <View style={{ flex: 1 }}>{field('role', t('mail.sig.lumo.role'))}</View>
            <View style={{ flex: 1 }}>{field('company', t('mail.sig.lumo.company'))}</View>
          </View>
          {field('contact', t('mail.sig.lumo.contact'))}
          {st ? (
            <View style={{ minHeight: 84, borderRadius: 8, borderWidth: 1, borderColor: th.separator, backgroundColor: th.inputBg, padding: 10, gap: 6 }}>
              {st.text ? <Text style={{ fontSize: 13, lineHeight: 19, color: th.text, textAlign: 'start', whiteSpace: 'pre-wrap' }}>{st.text}</Text> : null}
              {busy && !st.text ? <View style={{ flexDirection: 'row', gap: 6, alignItems: 'center' }}><Spinner size={13} /><Text style={{ fontSize: 12, color: th.textDim }}>{t('mail.sig.lumo.writing')}</Text></View> : null}
              {st.phase === 'error' ? <Text style={{ fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{t(st.error === 'writing.off' ? 'mail.sig.lumo.unavailable' : 'mail.sig.lumo.failed')}</Text> : null}
            </View>
          ) : null}
        </>
      )}
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.close')} onClick={onCancel} />
        {ready ? <Button label={st ? t('mail.sig.lumo.again') : t('mail.sig.lumo.create')} disabled={!text || busy} primary={!st || st.phase === 'error'} onClick={create} /> : null}
        {st && st.phase === 'done' && st.text ? <Button primary label={t('mail.sig.lumo.use')} onClick={() => onUse(st.text)} /> : null}
      </View>
    </Sheet>
  );
}
