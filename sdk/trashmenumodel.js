// trashmenumodel.js — the Trash's quick menu (GitHub #303): the same items on Files' sidebar Trash and on the Dock's
// or taskbar's Trash (sdk/dock.js trashMenu). Open, Open in a new tab or window, Empty Trash… (the person's own: an
// agent's input can't press it), Put Back All…, a dim line with how much the Trash holds, and Trash Settings… (Files →
// Settings → Advanced, where the 30-day emptying is). Every action is the caller's: this only builds the list.
// Pure: node-tested by server/tests/trash_menu_model_test.mjs.
//
// o: { t, full, info: { count, size } | null (not counted yet), formatBytes, open, openNew, openNewLabel, empty,
//      restoreAll, settings }
export function trashMenuItems(o) {
  const { t } = o;
  const full = !!o.full;
  const items = [{ label: t('shell.dock.open'), onClick: o.open }];
  if (o.openNew) items.push({ label: o.openNewLabel || t('files.menu.openTab'), onClick: o.openNew });
  items.push('-');
  // the Trash's own confirmation comes first (the caller's empty()); final: Hands' agents never press it
  items.push({ label: t('files.trash.emptyAsk'), destructive: true, danger: true, final: true, disabled: !full || !o.empty, onClick: o.empty });
  if (o.restoreAll) items.push({ label: t('files.trash.restoreAll'), disabled: !full, onClick: o.restoreAll });
  const line = trashInfoLine(o.info, full, t, o.formatBytes);
  if (line || o.settings) items.push('-');
  if (line) items.push({ label: line, disabled: true, info: true });
  if (o.settings) items.push({ label: t('files.trash.settings'), onClick: o.settings });
  return items;
}

// "12 items · 3.4 MB", "The Trash is empty", or null while it isn't counted yet
export function trashInfoLine(info, full, t, formatBytes) {
  if (!info || typeof info.count !== 'number') return full ? null : t('files.trash.isEmpty');
  if (!info.count) return full ? null : t('files.trash.isEmpty');      // only the disks' trashes hold something
  const items = t('files.items', { count: info.count });
  return typeof info.size === 'number' && formatBytes ? `${items} · ${formatBytes(info.size)}` : items;
}
