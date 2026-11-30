// Pane.jsx — the folder pane (Mail roadmap stage 1): the profile switcher, Favorites, "All accounts" (Inbox, Sent, Drafts
// over every account of the active profile), each account under its label and color dot with its folder tree, the
// calendar and contacts accounts, the categories, and the rail at the bottom (Mail, Calendar, Contacts, Tasks, More).
import { View, Text, useTheme, t, ScrollView, Hairline, Dropdown, MenuButton, direction, isOauthAccount, accountColor, davAccountBase, paneServiceRows, Disclosure as SdkDisclosure } from '@lordos/sdk';
import { useState } from 'react';
import { folderTree, accountUnread } from './foldertree.js';
import { CATEGORY_COLORS, categoryName, folderName } from './util.js';
import { Glyph, FolderIcon, RailGlyph } from './glyphs.jsx';
import { favoriteRows, unifiedRows, paneAccounts, sameSrc, RAIL } from './panemodel.js';

// The unread figure a folder shows: drafts count them all, Sent and Trash none.
export const folderCount = (f) => (f.noselect ? 0 : f.special === 'drafts' ? f.total || 0 : f.special === 'sent' || f.special === 'trash' ? 0 : f.unread || 0);

function Caption({ children, first }) {
  const th = useTheme();
  return <Text style={{ fontSize: 11, fontWeight: 600, color: th.textDim, marginHorizontal: 8, marginTop: first ? 4 : 16, marginBottom: 4, textAlign: 'start' }}>{children}</Text>;
}

// A folder's disclosure triangle: the SDK's drawn chevron (issue #143, 12 px in a 16 px hit box), down when open,
// toward the text when closed. Its box overlaps the gap before the icon by 6 px, so the folders move only 2 px.
function Disclosure({ state, color, onClick }) {
  const rtl = direction() === 'rtl';
  return <SdkDisclosure state={state} color={color} onToggle={onClick} style={{ [rtl ? 'marginLeft' : 'marginRight']: -6 }} />;
}

// Source-list row. icon: a glyph (drawn in the accent color), { kind } for a drawn shape,
// { folder } for a mail folder, or an element. disclosure: null (no column), 'none' (an empty
// column, to line up with the folders that have one), 'open' or 'closed'.
export function SideRow({ icon, label, count, selected, onClick, indent = 0, dim = false, disclosure = null, onDisclose }) {
  const th = useTheme();
  const [hover, setHover] = useState(false);
  const c = selected ? '#fff' : th.accent;
  let ic;
  if (typeof icon === 'string') ic = <Text style={{ fontSize: icon === '●' ? 10 : 13, color: c, textAlign: 'center' }}>{icon}</Text>;
  else if (icon && icon.kind) ic = <Glyph kind={icon.kind} size={16} color={c} />;
  else if (icon && icon.folder) ic = <FolderIcon f={icon.folder} color={c} />;
  else ic = icon;
  const rtl = direction() === 'rtl';
  return (
    <View onClick={onClick} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)} accessibilityRole="button" accessibilityState={{ selected: !!selected }}
      style={{ flexDirection: 'row', alignItems: 'center', gap: 8, height: 28, [rtl ? 'paddingRight' : 'paddingLeft']: (disclosure ? 2 : 8) + indent * 14, [rtl ? 'paddingLeft' : 'paddingRight']: 8, borderRadius: 6,
        backgroundColor: selected ? th.accent : hover && onClick ? th.hover : 'transparent', opacity: dim ? 0.6 : 1 }}>
      {disclosure ? <Disclosure state={disclosure} color={selected ? '#fff' : th.textDim} onClick={onDisclose} /> : null}
      <View style={{ width: 18, alignItems: 'center', justifyContent: 'center' }}>{ic}</View>
      <Text style={{ flex: 1, fontSize: 13, color: selected ? '#fff' : th.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{label}</Text>
      {count ? <Text style={{ fontSize: 11, fontWeight: 500, color: selected ? 'rgba(255,255,255,0.85)' : th.textDim }}>{String(count)}</Text> : null}
    </View>
  );
}

const UNIFIED_ICON = { scheduled: '🕘', inbox: { kind: 'tray' }, sent: { folder: { special: 'sent' } }, drafts: { folder: { special: 'drafts' } } };
const FAV_ICON = { unread: '●', flagged: '⚑' };

// The rail: the views of Mail's window, then More (a menu). vertical: a column at the start edge (the Calendar,
// Contacts and Tasks views, where the folder pane makes room for theirs).
export function Rail({ rail, onRail, more, vertical }) {
  const th = useTheme();
  const items = RAIL.map((k) => {
    const on = rail === k;
    return (
      <View key={k} onClick={() => onRail(k)} accessibilityRole="tab" accessibilityLabel={t(`mail.rail.${k}`)} accessibilityState={{ selected: on }}
        style={{ width: 34, height: 30, borderRadius: 7, alignItems: 'center', justifyContent: 'center', backgroundColor: on ? th.hover : 'transparent' }}>
        <RailGlyph kind={k} size={18} color={on ? th.accent : th.textDim} />
      </View>
    );
  });
  return (
    <View accessibilityRole="tablist" style={vertical ? { width: 52, alignItems: 'center', gap: 6, paddingTop: 10, backgroundColor: th.sidebarBg }
      : { height: 44, flexDirection: 'row', alignItems: 'center', justifyContent: 'space-around', paddingHorizontal: 6 }}>
      <Hairline edge={vertical ? 'end' : 'top'} />
      {items}
      <MenuButton icon={<RailGlyph kind="more" size={18} />} title={t('mail.rail.more')} items={more} />
    </View>
  );
}

// folders: lord-maild's accounts with their folders; cfg: Mail's accounts file; names: id → title; scope: the active
// profile's account ids (null: every account); profiles: [{ id, name }] and the active one's id.
export function FolderPane({ folders, cfg, st, src, onSrc, names, scope, profiles, profile, onProfile, onToggleAccount, onToggleFolder, onSheet,
  rail, onRail, more, width, fill, scheduled = 0 }) {
  const th = useTheme();
  const rtl = direction() === 'rtl';
  const accounts = cfg.accounts.filter((a) => a.kind === 'mail');
  const shown = paneAccounts(folders, scope);
  const go = (s) => onSrc(s);
  const profileOptions = [['', t('mail.profiles.all')], ...profiles.map((p) => [p.id, p.name || t('mail.profiles.untitled')])];
  return (
    <View style={{ width, flex: fill ? 1 : undefined, backgroundColor: th.sidebarBg }}>
      <Hairline edge="end" />
      {profiles.length ? (
        <View style={{ paddingHorizontal: 10, paddingTop: 10 }}>
          <Dropdown small width={width - 20} value={profile || ''} options={profileOptions} onChange={onProfile} />
        </View>
      ) : null}
      <ScrollView style={{ flex: 1 }}>
        <View style={{ paddingHorizontal: 10, paddingTop: 10, paddingBottom: 10, gap: 1 }}>
          <Caption first>{t('mail.favorites')}</Caption>
          {favoriteRows().map((r) => (
            <SideRow key={r.key} icon={FAV_ICON[r.icon]} label={t(r.label)} selected={sameSrc(src, r.src)} onClick={() => go(r.src)} />
          ))}
          <Caption>{t('mail.allAccounts')}</Caption>
          {unifiedRows(folders, scope, scheduled ? { scheduled: { count: scheduled } } : {}).map((r) => (
            <SideRow key={r.key} icon={UNIFIED_ICON[r.icon]} label={t(r.label)} count={r.count} selected={sameSrc(src, r.src)} onClick={() => go(r.src)} />
          ))}
          {/* An account's name is a header over its folders, in their font and size (13 px, #191), set apart by weight */}
          {shown.map((a) => {
            const saved = accounts.find((x) => x.id === a.id);
            // its label, else its address: two Outlook.com accounts never read alike (sdk/mailnamemodel.js)
            const title = names.get(a.id) || a.name;
            const dot = accountColor(saved);
            const folded = !!saved?.folded;
            const tree = folded ? [] : folderTree(a.folders, 8, saved?.collapsed);
            const nested = tree.some((x) => x.kids);          // a column for the triangles only when something nests
            const status = st.accounts[a.id]?.status || a.status;
            const bad = st.authFailed[a.id] || status === 'auth' || status === 'cert' || status === 'offline';
            // folded with one of its folders open: the header stands in for the selected row
            const onHere = folded && src.kind === 'folder' && src.acct === a.id;
            const unread = folded ? accountUnread(a.folders) : 0;
            const dimC = onHere ? 'rgba(255,255,255,0.85)' : th.textDim;
            return (
              <View key={a.id} style={{ gap: 1 }}>
                <View onClick={() => onToggleAccount(a)} style={{ flexDirection: 'row', alignItems: 'center', height: 26, marginHorizontal: 2, [rtl ? 'paddingLeft' : 'paddingRight']: 8,
                  marginTop: 12, marginBottom: folded ? 0 : 2, gap: 6, borderRadius: 6, backgroundColor: onHere ? th.accent : 'transparent' }}>
                  <Disclosure state={folded ? 'closed' : 'open'} color={dimC} onClick={() => onToggleAccount(a)} />
                  <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: dot || 'transparent', border: dot ? 'none' : `1px solid ${dimC}` }} />
                  {/* a long address ends with "…" and leaves room for the unread count after it (QA ws188) */}
                  <Text style={{ flex: 1, flexShrink: 1, minWidth: 0, fontSize: 13, fontWeight: 600, color: onHere ? '#fff' : th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{title}</Text>
                  {status === 'sync' || status === 'connecting' ? <Text style={{ fontSize: 10, color: dimC }}>⟳</Text> : null}
                  {bad ? <Text onClick={(e) => { e.stopPropagation?.(); onSheet(st.authFailed[a.id] || status === 'auth' ? (isOauthAccount(a) ? { signin: a.id } : { password: a.id }) : st.certs.find((c) => c.acct === a.id) ? { cert: st.certs.find((c) => c.acct === a.id) } : 'accounts'); }}
                    style={{ fontSize: 11, color: '#ff9f0a' }}>⚠</Text> : null}
                  {unread ? <Text style={{ flexShrink: 0, fontSize: 11, fontWeight: 500, color: dimC }}>{String(unread)}</Text> : null}
                </View>
                {tree.map(({ f, depth, kids, open, hidden }) => (
                  <SideRow key={f.name} icon={{ folder: f }} label={folderName(f)} count={hidden.reduce((n, x) => n + folderCount(x), folderCount(f))}
                    indent={depth} dim={f.noselect} disclosure={nested ? (kids ? (open ? 'open' : 'closed') : 'none') : null}
                    onDisclose={() => onToggleFolder(a, f.name)}
                    selected={src.kind === 'folder' && src.acct === a.id && src.folder === f.name}
                    onClick={f.noselect ? (kids ? () => onToggleFolder(a, f.name) : undefined) : () => go({ kind: 'folder', acct: a.id, folder: f.name })} />
                ))}
              </View>
            );
          })}
          {/* calendars-and-contacts accounts: a row for each thing synced, "iCloud – Calendar", "iCloud – Contacts" (#241); a
              click opens that view in the window. No Mail row: an account that syncs mail is listed above with its folders. */}
          {cfg.accounts.filter((a) => a.kind === 'dav').flatMap((a) => {
            const s2 = st.accounts[a.id]?.status;
            const bad = st.authFailed[a.id] || s2 === 'auth' || s2 === 'cert' || s2 === 'offline';
            const base = davAccountBase(names.get(a.id) || a.name);
            return paneServiceRows(a, base).map((r, i) => (
              <View key={`${a.id}:${r.kind}`} onClick={() => onRail(r.kind)} accessibilityRole="button"
                style={{ flexDirection: 'row', alignItems: 'center', gap: 6, marginHorizontal: 8, marginTop: i ? 4 : 16, marginBottom: 4 }}>
                <RailGlyph kind={r.kind} size={12} color={accountColor(a) || th.textDim} />
                <Text style={{ flex: 1, flexShrink: 1, minWidth: 0, fontSize: 13, fontWeight: 600, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>
                  {t(r.kind === 'calendar' ? 'mail.svc.calendar' : 'mail.svc.contacts', { name: r.name })}
                </Text>
                {s2 === 'sync' ? <Text style={{ fontSize: 10, color: th.textDim }}>⟳</Text> : null}
                {bad && i === 0 ? <Text onClick={(e) => { e.stopPropagation?.(); onSheet(st.certs.find((c) => c.acct === a.id) ? { cert: st.certs.find((c) => c.acct === a.id) } : isOauthAccount(a) ? { signin: a.id } : { password: a.id }); }} style={{ fontSize: 11, color: '#ff9f0a' }}>⚠</Text> : null}
              </View>
            ));
          })}
          <Caption>{t('mail.categories')}</Caption>
          {CATEGORY_COLORS.map((c, i) => (
            <SideRow key={c} icon={<View style={{ width: 10, height: 10, borderRadius: 5, backgroundColor: c }} />} label={categoryName(i + 1, cfg)}
              selected={src.kind === 'unified' && src.label === i + 1} onClick={() => go({ kind: 'unified', label: i + 1 })} />
          ))}
        </View>
      </ScrollView>
      <Rail rail={rail} onRail={onRail} more={more} />
    </View>
  );
}
