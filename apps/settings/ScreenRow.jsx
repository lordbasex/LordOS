// ScreenRow.jsx — Settings → Privacy, a Linux program's row under the screen: choose each time, without asking, or no
// (privacymodel.js; server/src/sec/castperm.h). "Without asking" gives away the chooser, which is what stands between the
// person's screen and a program, so it is never one click: it opens under the row what it means, and only the button there
// turns it on. What it means stays there while it is on. Every control is the person's (final: never an agent's).
import { useState } from 'react';
import { View, Text, t, useLocale, useTheme, Segmented, Button, Spinner, useStore, perms, permsRev, permWhole, spacing, typeScale } from '@lordos/sdk';
import { Note } from './ui.jsx';
import { rowChoices, screenValue, screenSet } from './privacymodel.js';

export function ScreenRow({ id, name, Row }) {
  const { t: tr } = useLocale();
  const th = useTheme();
  useStore(permsRev);
  const [ask, setAsk] = useState(false);
  const [unsaved, setUnsaved] = useState(false);
  const [asked, setAsked] = useState(false);          // turned on, and root hasn't answered yet
  const value = screenValue(perms, id);
  const said = useStore(permWhole);         // root's answer: not kept, and the row says so
  const set = (v) => { setAsk(false); permWhole.set(null); const ok = screenSet(perms, id, v); setUnsaved(!ok); setAsked(ok && v === 'whole'); };
  const waiting = asked && value !== 'whole' && !(said && said.id === id);
  return (
    <View>
      <Row app={id} name={name}>
        {waiting ? <Spinner size={14} /> : null}
        <Segmented small final value={ask || waiting ? 'whole' : value} onChange={(v) => { if (v !== 'whole') set(v); else if (value !== 'whole') { setUnsaved(false); setAsk(true); } }}
          options={rowChoices(id, 'screen').map(([k, label]) => [k, tr(label)])} />
      </Row>
      {ask || value === 'whole' ? (
        <View style={{ gap: spacing.s, paddingBottom: 10 }}>
          <View style={{ gap: 2 }}>
            <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: th.text, textAlign: 'start' }}>{tr('privacy.wholeTitle')}</Text>
            <Text style={{ fontSize: typeScale.caption, color: th.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr('privacy.wholeBody', { app: name })}</Text>
          </View>
          {ask ? (
            <View style={{ flexDirection: 'row', flexWrap: 'wrap', justifyContent: 'flex-end', gap: spacing.s }}>
              <Button small label={t('shell.cast.cancel')} onClick={() => setAsk(false)} />
              <Button small final label={tr('privacy.allow')} onClick={() => set('whole')} />
            </View>
          ) : null}
        </View>
      ) : null}
      {unsaved || (said && said.id === id && !said.ok) ? <Note tone="warn" style={{ marginHorizontal: 0, paddingBottom: 10 }}>{t('shell.cast.unsavedBody')}</Note> : null}
    </View>
  );
}
