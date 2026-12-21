// QuickParts.jsx — the sheets of the ribbon's Quick Parts (ribbon/insert.jsx; quickpartsmodel.js has the rules):
// naming the selection that is saved, and managing the saved ones (rename, reorder, remove).
import { View, Text, useTheme, t, Button, TextInput, ScrollView } from '@lordos/sdk';
import { useState } from 'react';
import { Sheet } from './Setup.jsx';
import { insertStore, useInsertStore } from './quickparts.js';
import { addPart, renamePart, removePart, movePart, partPreview, QP_MAX } from './quickpartsmodel.js';

// piece: the selection as a richdoc doc (already checked with partProblem)
export function SavePartSheet({ piece, onClose, onSaved }) {
  const th = useTheme();
  const [name, setName] = useState(piece.text.replace(/[\s￼]+/g, ' ').trim().slice(0, 30));
  const save = () => { insertStore.set((s) => addPart(s, name, piece)); onSaved?.(); onClose(); };
  return (
    <Sheet width={400}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t('mail.ribbon.insert.parts.saveTitle')}</Text>
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.ribbon.insert.parts.saveHint')}</Text>
      <TextInput value={name} onChange={setName} autoFocus selectAll placeholder={t('mail.ribbon.insert.parts.name')} onSubmit={save} />
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.close')} onClick={onClose} />
        <Button primary label={t('mail.ribbon.insert.parts.save')} onClick={save} />
      </View>
    </Sheet>
  );
}

function Arrow({ up, disabled, onClick, label }) {
  const th = useTheme();
  const c = disabled ? th.separator : th.textDim;
  return (
    <View onClick={disabled ? undefined : onClick} accessibilityRole="button" accessibilityLabel={label} title={label} accessibilityState={{ disabled: !!disabled }}
      style={{ width: 24, height: 24, borderRadius: 6, alignItems: 'center', justifyContent: 'center', backgroundColor: th.control }}>
      <View style={{ width: 7, height: 7, marginTop: up ? 3 : -3, borderLeftWidth: 1.6, borderTopWidth: 1.6, borderColor: c, transform: up ? 'rotate(45deg)' : 'rotate(225deg)' }} />
    </View>
  );
}

export function ManagePartsSheet({ onClose }) {
  const th = useTheme();
  const st = useInsertStore();
  const [del, setDel] = useState(null);
  return (
    <Sheet width={560}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t('mail.ribbon.insert.parts.manageTitle')}</Text>
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.ribbon.insert.parts.manageHint', { n: st.parts.length, max: QP_MAX })}</Text>
      {st.parts.length ? (
        <ScrollView style={{ maxHeight: 340 }}>
          <View style={{ gap: 6 }}>
            {st.parts.map((p, i) => (
              <View key={p.id} style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
                <View style={{ width: 180 }}><TextInput value={p.name} onChange={(v) => insertStore.set((s) => renamePart(s, p.id, v))} /></View>
                <Text style={{ flex: 1, minWidth: 0, fontSize: 12, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{partPreview(p, 80)}</Text>
                <Arrow up disabled={i === 0} label={t('mail.ribbon.insert.parts.moveUp')} onClick={() => insertStore.set((s) => movePart(s, p.id, -1))} />
                <Arrow disabled={i === st.parts.length - 1} label={t('mail.ribbon.insert.parts.moveDown')} onClick={() => insertStore.set((s) => movePart(s, p.id, 1))} />
                {del === p.id
                  ? <Button small destructive final label={t('mail.ribbon.insert.parts.removeSure')} onClick={() => { insertStore.set((s) => removePart(s, p.id)); setDel(null); }} />
                  : <Button small label={t('mail.ribbon.insert.parts.remove')} onClick={() => setDel(p.id)} />}
              </View>
            ))}
          </View>
        </ScrollView>
      ) : <Text style={{ fontSize: 13, color: th.textDim, textAlign: 'start' }}>{t('mail.ribbon.insert.parts.empty')}</Text>}
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end' }}>
        <Button primary label={t('mail.close')} onClick={onClose} />
      </View>
    </Sheet>
  );
}
