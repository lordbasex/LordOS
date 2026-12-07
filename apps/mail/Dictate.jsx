// Dictate.jsx — Mail's Dictate button in a compose window (docs/VOICE.md "Dictation", docs/MAIL.md; the microphone for
// dictation approved by the maintainer on 2026-11-30). Pressing it asks for Mail's microphone permission (the system's
// prompt), then lord-server listens until Stop and lord-stt writes what was said at the caret piece by piece: at each
// pause while the person goes on speaking, and the rest at Stop. The
// microphone is lord-server's, open only while the button says it listens; Mail gets the text, never the audio. The
// button is person-only (handsDeny): an AI agent never starts a dictation (lord-server refuses it anyway).
import { View, Text, Button, useStore, useTheme, t, locale, dictation, dictationAvailable, startDictation, stopDictation, cancelDictation,
  dictateClock, insertDictation } from '@lordos/sdk';
import { useEffect } from 'react';

// what the editor API (BodyEditor's or RichEditor's apiRef) needs: the text, the selection, a way to insert
function putAtCaret(api, heard) {
  if (!api) return false;
  const text = api.textNow ? api.textNow() : '';
  const [lo, hi] = api.selRange ? api.selRange() : [text.length, text.length];
  const r = insertDictation(text.slice(0, lo), text.slice(hi), heard);
  const piece = r.text.slice(lo, r.text.length - (text.length - hi));
  if (!piece) return false;
  if (api.insertText) api.insertText(piece);           // RichEditor: the typing style at the caret
  else if (api.insert) api.insert(piece);              // BodyEditor (plain text, Markdown)
  else return false;
  setTimeout(() => api.focus?.(), 0);
  return true;
}

export function DictateButton({ edRef, onError }) {
  const th = useTheme();
  const st = useStore(dictation);
  const lang = useStore(locale).lang;
  useEffect(() => () => { if (dictation.get().phase === 'listening') cancelDictation(); }, []);   // the window closed
  let can = false;
  try { can = typeof lord !== 'undefined' && !!lord.voice && typeof lord.voice.dictateStart === 'function'; } catch (e) { can = false; }
  if (!can) return null;
  const start = async () => {
    if (!dictationAvailable()) { onError?.(t('shell.voice.dictate.noModel')); return; }
    onError?.('');
    const r = await startDictation('mail', lang, ({ text }) => { if (text) putAtCaret(edRef.current, text); });
    if (!r.ok) onError?.(t(r.key));
  };
  if (st.phase === 'listening') {
    return (
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
        <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: '#ff453a', opacity: 0.4 + st.level / 170 }} />
        <Text style={{ fontSize: 12, color: st.working ? th.accent : th.textDim, textAlign: 'start' }}>
          {t(st.working ? 'mail.dictate.listeningWriting' : 'mail.dictate.listening', { time: dictateClock(st.seconds) })}
        </Text>
        <Button small primary handsDeny label={t('mail.dictate.stop')} onClick={stopDictation} />
        <Button small plain handsDeny label={t('mail.dictate.cancel')} onClick={cancelDictation} />
      </View>
    );
  }
  if (st.phase === 'transcribing') {
    return (
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
        <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.dictate.transcribing')}</Text>
        <Button small plain handsDeny label={t('mail.dictate.cancel')} onClick={cancelDictation} />
      </View>
    );
  }
  return <Button small plain handsDeny label={`🎙 ${t('mail.dictate.start')}`} onClick={start} />;
}
