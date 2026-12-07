// TablePicker.jsx — the ribbon's Table button (ribbon/insert.jsx): a 10 × 10 grid that lights up under the pointer
// and says "3 × 4", and "Insert table…", a sheet that asks for the rows, the columns and a header row.
import { View, Text, useTheme, t, Button, TextInput, Checkbox } from '@lordos/sdk';
import { useState } from 'react';
import { Sheet } from './Setup.jsx';
import { GRID, TABLE_ROWS, TABLE_COLS, cellTable, cellLit, clampTable, digits } from './quickpartsmodel.js';

const CELL = 16, GAP = 2;

// onPick({ rows, cols }) inserts; onMore() opens the sheet
export function TableGrid({ onPick, onMore }) {
  const th = useTheme();
  const [pick, setPick] = useState(null);
  const cells = [];
  for (let i = 0; i < GRID * GRID; i++) {
    const on = cellLit(i, pick);
    cells.push(
      <View key={i} onMouseEnter={() => setPick(cellTable(i))} onClick={() => onPick(cellTable(i))}
        style={{ width: CELL, height: CELL, borderRadius: 2, border: `1px solid ${on ? th.accent : th.separator}`, backgroundColor: on ? `${th.accent}55` : 'transparent' }} />);
  }
  return (
    <View style={{ gap: 8, padding: 6 }}>
      <Text style={{ fontSize: 12, fontWeight: 600, color: th.text, textAlign: 'start' }}>
        {pick ? t('mail.ribbon.insert.table.size', { rows: pick.rows, cols: pick.cols }) : t('mail.ribbon.insert.table.title')}
      </Text>
      <View accessibilityRole="grid" accessibilityLabel={t('mail.ribbon.insert.table.title')} onMouseLeave={() => setPick(null)}
        style={{ direction: 'ltr', flexDirection: 'row', flexWrap: 'wrap', gap: GAP, width: GRID * (CELL + GAP) - GAP }}>
        {cells}
      </View>
      <View style={{ height: 1, backgroundColor: th.separator }} />
      <View onClick={onMore} accessibilityRole="button" style={{ height: 26, paddingHorizontal: 6, borderRadius: 6, justifyContent: 'center' }}>
        <Text style={{ fontSize: 13, color: th.text, textAlign: 'start' }}>{t('mail.ribbon.insert.table.more')}</Text>
      </View>
    </View>
  );
}
export const TABLE_GRID_WIDTH = GRID * (CELL + GAP) - GAP + 24;

// onDone({ rows, cols, header })
export function InsertTableSheet({ onCancel, onDone }) {
  const th = useTheme();
  const [rows, setRows] = useState('3');
  const [cols, setCols] = useState('3');
  const [header, setHeader] = useState(true);
  const done = () => onDone({ ...clampTable(rows, cols), header });
  const field = (label, value, set, max, auto) => (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
      <Text style={{ flex: 1, fontSize: 13, color: th.text, textAlign: 'start' }}>{label}</Text>
      <Text style={{ fontSize: 11, color: th.textDim }}>{t('mail.ribbon.insert.table.upTo', { n: max })}</Text>
      <View style={{ width: 70 }}><TextInput value={value} onChange={(v) => set(digits(v))} autoFocus={auto} selectAll spellCheck={false} writing={false} onSubmit={done} /></View>
    </View>
  );
  return (
    <Sheet width={360}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t('mail.ribbon.insert.table.title')}</Text>
      {field(t('mail.ribbon.insert.table.rows'), rows, setRows, TABLE_ROWS, true)}
      {field(t('mail.ribbon.insert.table.cols'), cols, setCols, TABLE_COLS, false)}
      <Checkbox checked={header} onChange={setHeader} label={t('mail.ribbon.insert.table.headerRow')} />
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.close')} onClick={onCancel} />
        <Button primary label={t('mail.ribbon.insert.table.insert')} onClick={done} />
      </View>
    </Sheet>
  );
}
