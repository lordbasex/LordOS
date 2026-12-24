// Safes.jsx — Passwords → Safes (docs/ENCRYPTED-DISKS.md section 4.4): the safes of this computer, open or closed, with New,
// Open, Close, Ways to open and When it closes. Shown only where LordOS has safes (sdk/safe.js safesListed). This app only
// lists them and asks: the desktop draws each sheet and does the work (askSafe → SafePrompt), so no password, recovery key
// or security key of a safe comes here. A password kept in Passwords is an item of the category `safe` that lord-vault made.
import { View, Text, useTheme, useStore, Button, ScrollView, EmptyState, SafeIcon, useSafeRows, SafeMeter, askSafe, safeModel, t } from '@lordos/sdk';
import { app } from './api.js';
import { Group } from './ui.jsx';

export const isSafeItem = (e) => !!e && e.cat === 'safe' && !e.trash;

const STATE = { closed: 'safes.state.closed', error: 'safes.state.closed', open: 'safes.state.open', opening: 'safes.open.opening', touch: 'safes.open.opening', closing: 'safes.state.closing', busy: 'safes.state.busy' };

function SafeRow({ r, kept, onOpenItem }) {
  const th = useTheme();
  const open = safeModel.isOpenState(r), working = safeModel.isWorking(r);
  return (
    <View style={{ gap: 8, paddingVertical: 12 }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 12 }}>
        <SafeIcon size={38} open={open} />
        <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
          <Text style={{ fontSize: 14, fontWeight: 600, color: th.text, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{r.name}</Text>
          <View style={{ flexDirection: 'row', gap: 5 }}>
            <Text style={{ fontSize: 12, color: open ? '#30a14e' : th.textDim, whiteSpace: 'nowrap' }}>{t(STATE[r.state] || STATE.closed)}</Text>
            <Text style={{ fontSize: 12, color: th.textDim }}>·</Text>
            <Text style={{ flex: 1, minWidth: 0, fontSize: 12, color: th.textDim, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{r.where}</Text>
          </View>
        </View>
        {open ? <Button small label={t('safes.list.show')} onClick={() => askSafe('show', r.path)} /> : null}
        <Button small primary={!open} disabled={working} label={t(open ? 'files.close' : 'files.menu.open')} onClick={() => askSafe(open ? 'close' : 'open', r.path)} />
      </View>
      {r.space ? <View style={{ paddingInlineStart: 50 }}><SafeMeter space={r.space} /></View> : null}
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 6, paddingInlineStart: 40 }}>
        <Button small plain label={t('safes.menu.ways')} onClick={() => askSafe('ways', r.path)} />
        <Button small plain label={t('safes.menu.closing')} onClick={() => askSafe('closing', r.path)} />
        {kept ? <Button small plain label={t('safes.list.kept')} onClick={() => onOpenItem(kept.id)} /> : null}
      </View>
    </View>
  );
}

// onOpenItem(id): show the item that holds a safe's password
export function SafesView({ onOpenItem }) {
  const th = useTheme();
  const rows = useSafeRows();
  const entries = useStore(app, (s) => s.entries);
  const items = entries.filter(isSafeItem);
  return (
    <ScrollView style={{ flex: 1 }}>
      <View style={{ width: '100%', maxWidth: 720, alignSelf: 'center', paddingHorizontal: 24, paddingTop: 20, paddingBottom: 24, gap: 14 }}>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 12 }}>
          <View style={{ flex: 1, minWidth: 0, gap: 3 }}>
            <Text style={{ fontSize: 17, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t('safes.list.title')}</Text>
            <Text style={{ fontSize: 12, lineHeight: 17, color: th.textDim, textAlign: 'start' }}>{t('safes.new.what')}</Text>
          </View>
          <Button primary label={t('safes.menu.new')} onClick={() => askSafe('new')} />
        </View>
        {rows.length ? <Group>{rows.map((r) => <SafeRow key={r.path} r={r} kept={items.find((e) => e.sub === r.path)} onOpenItem={onOpenItem} />)}</Group>
          : <EmptyState icon={<SafeIcon size={56} />} title={t('safes.list.none')} hint={t('safes.list.noneHint')} />}
      </View>
    </ScrollView>
  );
}
