// EmojiPicker.jsx — the ribbon's Emoji button (ribbon/insert.jsx): search by name, the ones used lately, and the list by
// category (emojidata.js). onPick(emoji) inserts it; the picker stays open for the next one.
import { View, Text, useTheme, t, TextInput, ScrollView, locale } from '@lordos/sdk';
import { useState } from 'react';
import { EMOJI } from './emojidata.js';
import { searchEmoji, emojiOf, emojiName, emojiInfo } from './emojimodel.js';
import { useInsertStore } from './quickparts.js';

const COLS = 8, CELL = 32;
export const EMOJI_PICKER_WIDTH = COLS * CELL + 20;

export function EmojiPicker({ onPick }) {
  const th = useTheme();
  const st = useInsertStore();
  const [q, setQ] = useState('');
  const [cat, setCat] = useState(EMOJI[0].id);
  let lang = 'en';
  try { lang = locale.get().lang || 'en'; } catch (e) { lang = 'en'; }
  const found = q.trim() ? searchEmoji(q, lang) : null;
  const cell = (e, name) => (
    <View key={e} onClick={() => onPick(e)} title={name} accessibilityRole="button" accessibilityLabel={name || e}
      style={{ width: CELL, height: CELL, borderRadius: 6, alignItems: 'center', justifyContent: 'center' }}>
      <Text style={{ fontSize: 20 }}>{e}</Text>
    </View>
  );
  const grid = (list) => <View style={{ direction: 'ltr', flexDirection: 'row', flexWrap: 'wrap', width: COLS * CELL }}>{list}</View>;
  const title = (s) => <Text style={{ fontSize: 11, fontWeight: 600, color: th.textDim, textAlign: 'start', paddingVertical: 4 }}>{s}</Text>;
  return (
    <View style={{ gap: 6, padding: 4, width: COLS * CELL + 8 }}>
      <TextInput value={q} onChange={setQ} autoFocus placeholder={t('mail.ribbon.insert.emoji.search')} spellCheck={false} writing={false} />
      {found ? null : (
        <View accessibilityRole="tablist" style={{ direction: 'ltr', flexDirection: 'row', justifyContent: 'space-between' }}>
          {EMOJI.map((c) => (
            <View key={c.id} onClick={() => setCat(c.id)} title={t(`mail.ribbon.insert.emoji.cat.${c.id}`)} accessibilityRole="tab"
              accessibilityLabel={t(`mail.ribbon.insert.emoji.cat.${c.id}`)} accessibilityState={{ selected: cat === c.id }}
              style={{ width: 30, height: 28, borderRadius: 6, alignItems: 'center', justifyContent: 'center', backgroundColor: cat === c.id ? th.hover : 'transparent' }}>
              <Text style={{ fontSize: 16 }}>{c.list[0].e}</Text>
            </View>
          ))}
        </View>
      )}
      <ScrollView style={{ height: 232 }}>
        {found ? (
          found.length ? grid(found.map((it) => cell(it.e, emojiName(it, lang))))
            : <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start', padding: 6 }}>{t('mail.ribbon.insert.emoji.none')}</Text>
        ) : (
          <>
            {st.recent.length ? title(t('mail.ribbon.insert.emoji.recent')) : null}
            {st.recent.length ? grid(st.recent.map((e) => { const it = emojiInfo(e); return cell(e, it ? emojiName(it, lang) : ''); })) : null}
            {title(t(`mail.ribbon.insert.emoji.cat.${cat}`))}
            {grid(emojiOf(cat).map((it) => cell(it.e, emojiName(it, lang))))}
          </>
        )}
      </ScrollView>
    </View>
  );
}
