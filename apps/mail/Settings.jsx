// Settings.jsx — Mail's Settings window (Mail roadmap stage 1): one section per subject, in the order of the roadmap
// (General, Accounts, Reading, Composing, Signatures, Spelling & languages, Notifications, Rules, Automatic replies,
// Privacy & security, Alma, Calendar, Keyboard shortcuts). Only the sections with something to set today are listed: a
// later stage adds its own row to SECTIONS with its component, never a section that promises what isn't there.
//
// Hands: Accounts (labels, colors, sending names, profiles, which account notifies) and Privacy & security (whose remote
// images load) are the person's own (handsDeny), like the accounts panel; lord-server's broker refuses an agent's
// change to those fields of the accounts file anyway (brokermail.c, security scan 0.8.9.6.2 F3).
import { withoutBlocked } from './safetymodel.js';
import {
  View, Text, useTheme, useStore, useAppWindow, t, wm, ScrollView, Hairline, Button, TextInput, TextArea, Toggle, Segmented, Checkbox, GroupBox, FormRow,
  mailConfig, mailAccounts, mailStatus, mailRequest, pickFileFd, closeFileFd, isolatedPim, accountNames, accountColor, accountInitials, mailProfiles, addMailProfile, updateMailProfile, removeMailProfile,
  MAX_MAIL_PROFILES, formatDate, MenuButton, ConfirmDialog, clipboard, requestPermission, Dropdown, SidebarItem, SearchField,
  DenyView,
} from '@lordos/sdk';
import { saveCfg, updateAccount, saveNotice, clearSaveNotice } from './saving.js';
import { SheetHostContext, AccountsPanel, AccountSetup, PasswordPrompt, SignInAgain } from './Setup.jsx';
import { useEffect, useState } from 'react';
import { CATEGORY_COLORS } from './util.js';
import { Glyph, RailGlyph, RibbonIcon } from './glyphs.jsx';
import { useMailPrefs, setMailPref } from './prefs.js';
import { cryptoError } from './Reading.jsx';
import { accountKeyState, howSteps, expiresSoon, shortFingerprint, shareKeyBody, isArmoredPublicKey } from './cryptomodel.js';
import { Composing, Signatures, Templates, Spelling } from './SettingsWrite.jsx';
import { AlmaSettings } from './Alma.jsx';
import { LabelsSettings } from './Labels.jsx';
import { MsSettings } from './MsSettings.jsx';
import { Rules, AutoReplies, InboxCare, FocusMode } from './Care.jsx';
import { Sorting, Transfer, AccountExtras } from './Tools.jsx';
import { accountServers } from './caremodel.js';
import { DiskSpace } from './DiskSpace.jsx';
import { saySettingsPage } from './handsevents.js';

// the sections there are today, in the sidebar's groups (as LordOS's Settings draws its own): a stage that brings a
// section adds its row here. icon: [tile color, glyph (a character) or a drawing from glyphs.jsx]; label: another
// catalog key than mail.settings.section.<id>; words: catalog keys the search also reads.
export const GROUPS = [
  [
    { id: 'general', Comp: General, icon: ['#8e8e93', 'i'], words: ['mail.settings.focused', 'mail.settings.myDay'] },
    { id: 'appearance', Comp: Appearance, label: 'mail.settings.appearance', icon: ['#3a3a3c', '◐'],
      words: ['mail.settings.appearance.light', 'mail.settings.appearance.dark', 'mail.layout.title', 'mail.layout.grid', 'mail.view.right', 'mail.view.bottom', 'mail.settings.searchPlace'] },
    { id: 'notifications', Comp: Notifications, icon: ['#ff453a', '◉'] },
    { id: 'shortcuts', Comp: Shortcuts, icon: ['#8e8e93', '⌨'] },
  ],
  [
    { id: 'accounts', Comp: Accounts, handsDeny: 'never', icon: ['#0a84ff', (c) => <RailGlyph kind="mail" size={13} color={c} />], words: ['mail.settings.sendingName', 'mail.setup.incoming', 'mail.setup.outgoing', 'mail.setup.port'] },
    { id: 'microsoft', Comp: MsSettings, handsDeny: 'never', icon: ['#0a84ff', '◫'] },        // stage 5: Microsoft Graph (MsSettings.jsx)
    { id: 'identities', Comp: Identities, handsDeny: true, icon: ['#5e5ce6', (c) => <RailGlyph kind="contacts" size={13} color={c} />] },
    { id: 'transfer', Comp: Transfer, handsDeny: true, icon: ['#30b0c7', '⇄'] },
    { id: 'storage', Comp: DiskSpace, icon: ['#8e8e93', '▤'] },        // (#449) what each account and folder takes here
  ],
  [
    { id: 'reading', Comp: Reading, icon: ['#30b0c7', (c) => <RibbonIcon kind="preview" size={13} color={c} />] },
    { id: 'composing', Comp: Composing, icon: ['#0a84ff', (c) => <RibbonIcon kind="styles" size={13} color={c} />] },
    { id: 'signatures', Comp: Signatures, icon: ['#ff9f0a', (c) => <RibbonIcon kind="sign" size={13} color={c} />] },
    { id: 'templates', Comp: Templates, icon: ['#bf5af2', (c) => <RibbonIcon kind="copy" size={13} color={c} />] },
    { id: 'spelling', Comp: Spelling, icon: ['#30b0c7', 'A'] },
  ],
  [
    // (stage 6) the accounts file's rules and automatic replies: lord-server refuses an AI agent's change to them
    { id: 'rules', Comp: Rules, handsDeny: true, icon: ['#ff9f0a', (c) => <RibbonIcon kind="bullets" size={13} color={c} />] },
    { id: 'autoReplies', Comp: AutoReplies, handsDeny: true, icon: ['#30d158', '↩'] },
    { id: 'inbox', Comp: InboxCare, handsDeny: true, icon: ['#32ade6', (c) => <Glyph kind="tray" size={13} color={c} />] },
    // Mail stage 7: sorting (screener, receipts, VIP, quick steps)
    { id: 'sorting', Comp: Sorting, icon: ['#5e5ce6', '⇅'] },
    { id: 'labels', Comp: LabelsSettings, icon: ['#ff375f', '◆'], words: ['mail.labels.almaNew', 'mail.labels.speak', 'mail.labels.auto'] },   // labels, what Alma applies by itself and what is said aloud
    { id: 'alma', Comp: AlmaSettings, icon: ['#bf5af2', '✦'] },
  ],
  [
    { id: 'privacy', Comp: Privacy, handsDeny: true, icon: ['#0a84ff', (c) => <RibbonIcon kind="lock" size={13} color={c} />] },
    { id: 'security', Comp: Security, handsDeny: 'never', icon: ['#30d158', (c) => <RibbonIcon kind="sign" size={13} color={c} />] },
  ],
];
export const SECTIONS = GROUPS.flat();

function Identities() {
  useCfg();
  return mailAccounts.list().filter((a) => a.kind === 'mail').map((a) => <AccountExtras key={a.id} acct={a.id} />);
}

// provider names are data, never words in the catalogs ({name}, {suite}: Settings → Microsoft's title)
const SECTION_ARGS = { name: 'Microsoft', suite: 'Microsoft 365' };

function useCfg() {
  useStore(mailStatus);                 // saving bumps it (sdk/mail.js), so every section reads the file again
  return mailConfig.get();
}

// handsDeny: a switch whose change lord-server refuses to an AI agent's input (brokermail.c), marked so for Hands.
// 'never' for the ones saved in the accounts file: no level changes them, so Hands refuses the click and set_value up
// front instead of answering "done" for a save that is then refused (QA ws219, AUD-2). The row's label is outside the
// mark: an agent still reads which switch it is.
function Toggled({ label, on, onChange, detail, handsDeny }) {
  const th = useTheme();
  return (
    <FormRow label={label}>
      <View style={{ alignItems: 'flex-end', gap: 2 }}>
        <Toggle on={on} onChange={onChange} handsDeny={handsDeny} />
        {detail ? <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'end' }}>{detail}</Text> : null}
      </View>
    </FormRow>
  );
}

function General() {
  const p = useMailPrefs();
  return (
    <>
      <GroupBox footer={t('mail.settings.focusedHint')}>
        <Toggled label={t('mail.settings.focused')} on={p.focused} onChange={(v) => setMailPref('focused', v)} />
      </GroupBox>
      <GroupBox>
        <Toggled label={t('mail.settings.myDay')} on={p.myDay} onChange={(v) => setMailPref('myDay', v)} />
      </GroupBox>
    </>
  );
}

function Appearance() {
  const p = useMailPrefs();
  return (
    <>
      {/* Mail light or dark whatever the system's mode (sdk AppAppearance, index.jsx) */}
      <GroupBox footer={t('mail.settings.appearanceHint')}>
        <FormRow label={t('mail.settings.appearance')}>
          <Segmented small value={p.appearance} onChange={(v) => setMailPref('appearance', v)}
            options={[['system', t('mail.settings.appearance.system')], ['light', t('mail.settings.appearance.light')], ['dark', t('mail.settings.appearance.dark')]]} />
        </FormRow>
      </GroupBox>
      {/* (GitHub #449) the search field in the colored title band, or in the command bar with no band (prefsmodel.js search) */}
      <GroupBox footer={t('mail.settings.searchPlaceHint')}>
        <FormRow label={t('mail.settings.searchPlace')}>
          <Segmented small value={p.search} onChange={(v) => setMailPref('search', v)}
            options={[['band', t('mail.settings.searchPlace.band')], ['toolbar', t('mail.settings.searchPlace.toolbar')]]} />
        </FormRow>
      </GroupBox>
      {/* the window's layout (layoutmodel.js): three panes, the message below, the list as a grid, or no reading pane */}
      <GroupBox footer={t('mail.layout.hint')}>
        <FormRow label={t('mail.layout.title')}>
          <LayoutChoice value={p.reading} />
        </FormRow>
      </GroupBox>
    </>
  );
}

// the layouts, also in the window's View menu (Main.jsx)
function LayoutChoice({ value }) {
  return (
    <Dropdown small width={260} value={value} onChange={(v) => setMailPref('reading', v)}
      options={[['right', t('mail.view.right')], ['bottom', t('mail.view.bottom')], ['grid', t('mail.layout.grid')], ['off', t('mail.view.off')]]} />
  );
}

function Reading() {
  const p = useMailPrefs();
  return (
    <GroupBox>
      <FormRow label={t('mail.settings.readingPane')}>
        <LayoutChoice value={p.reading} />
      </FormRow>
      <Toggled label={t('mail.settings.threaded')} on={p.threaded} onChange={(v) => setMailPref('threaded', v)} />
      <FormRow label={t('mail.settings.markRead')}>
        <Segmented small value={p.markRead} onChange={(v) => setMailPref('markRead', v)}
          options={[['delay', t('mail.settings.markRead.delay')], ['open', t('mail.settings.markRead.open')], ['never', t('mail.settings.markRead.never')]]} />
      </FormRow>
    </GroupBox>
  );
}


// the account's icon: its initials on its color (the theme's accent without one)
export function AccountBadge({ a, title, size = 28 }) {
  const th = useTheme();
  return (
    <View style={{ width: size, height: size, borderRadius: size / 2, backgroundColor: accountColor(a) || th.accent, alignItems: 'center', justifyContent: 'center' }}>
      <Text style={{ fontSize: size * 0.42, fontWeight: 600, color: '#fff' }}>{accountInitials(title)}</Text>
    </View>
  );
}

function AccountList({ list, sel, onSel, names }) {
  const th = useTheme();
  return (
    <View style={{ width: 200, gap: 2, backgroundColor: th.sidebarBg, borderRadius: 8, padding: 6 }}>
      {list.map((x) => (
        <View key={x.id} onClick={() => onSel(x.id)} accessibilityRole="button" accessibilityState={{ selected: x.id === sel }}
          style={{ flexDirection: 'row', alignItems: 'center', gap: 8, padding: 6, borderRadius: 6, backgroundColor: x.id === sel ? th.accent : 'transparent' }}>
          <AccountBadge a={x} title={names.get(x.id) || x.email} size={22} />
          <View style={{ flex: 1, overflow: 'hidden' }}>
            <Text style={{ fontSize: 13, color: x.id === sel ? '#fff' : th.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{names.get(x.id) || x.email}</Text>
            <Text style={{ fontSize: 11, color: x.id === sel ? '#ffffffcc' : th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{x.kind === 'dav' ? t('mail.setup.kindDav') : x.email}</Text>
          </View>
        </View>
      ))}
    </View>
  );
}

function ColorRow({ value, onChange }) {
  const th = useTheme();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
      <View onClick={() => onChange('')} accessibilityRole="radio" accessibilityLabel={t('mail.accounts.noColor')} accessibilityState={{ checked: !value }}
        style={{ width: 18, height: 18, borderRadius: 9, borderWidth: value ? 1 : 2, borderColor: value ? th.separator : th.accent, alignItems: 'center', justifyContent: 'center' }}>
        <Text style={{ fontSize: 10, color: th.textDim }}>✕</Text>
      </View>
      {CATEGORY_COLORS.map((c) => (
        <View key={c} onClick={() => onChange(c)} accessibilityRole="radio" accessibilityLabel={c} accessibilityState={{ checked: value === c }}
          style={{ width: 18, height: 18, borderRadius: 9, backgroundColor: c, borderWidth: 2, borderColor: value === c ? th.text : 'transparent' }} />
      ))}
    </View>
  );
}

function Accounts() {
  const th = useTheme();
  const cfg = useCfg();
  const list = cfg.accounts;
  const names = accountNames(list);
  const [sel, setSel] = useState(list[0]?.id || null);
  const a = list.find((x) => x.id === sel);
  const [label, setLabel] = useState('');
  const [sender, setSender] = useState('');
  // the label field shows the person's own name for it, empty while it is only the address or a preset's name
  const ownLabel = (x) => (x && x.name && names.get(x.id) === String(x.name).trim() && x.name.trim() !== (x.email || x.user || '').trim() ? x.name.trim() : '');
  useEffect(() => { setLabel(ownLabel(a)); setSender(a?.fullName || ''); }, [sel]);
  const saveLabel = () => { if (a) updateAccount(a.id, { name: label.trim() || (a.kind === 'dav' ? a.name : a.email || a.user || a.name) }); };
  const saveSender = () => { if (a) updateAccount(a.id, { fullName: sender.trim() }); };
  // (GitHub #449) Password, Sign-in and Removal: the accounts panel (Setup.jsx) as a sheet of this window. It asked Mail's
  // main window for it (wm.open with { accounts }), but an isolated app can't raise one of its own windows over another
  // (lord.appWindows has no raise), so the panel opened behind this one and the button seemed to do nothing.
  const [manage, setManage] = useState(null);       // null | { panel: id } | { password: id } | { signin: id } | 'setup'
  const sheets = (
    <>
      {manage && manage.panel ? (
        <AccountsPanel key={manage.panel} initial={manage.panel} onClose={() => setManage(null)} onAdd={() => setManage('setup')}
          onPassword={(id) => setManage({ password: id })} onSignIn={(id) => setManage({ signin: id })} />
      ) : null}
      {manage === 'setup' ? <AccountSetup onClose={() => setManage(null)} /> : null}
      {manage && manage.password ? <PasswordPrompt acct={manage.password} onClose={() => setManage(null)} /> : null}
      {manage && manage.signin ? <SignInAgain acct={manage.signin} onClose={() => setManage(null)} /> : null}
    </>
  );
  return (
    <>
      {sheets}
      {list.length ? (
        <View style={{ flexDirection: 'row', gap: 14 }}>
          <AccountList list={list} sel={sel} onSel={setSel} names={names} />
          {a ? (
            <View style={{ flex: 1, gap: 10 }}>
              <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
                <AccountBadge a={a} title={names.get(a.id) || a.email} size={40} />
                <View style={{ flex: 1 }}>
                  <Text style={{ fontSize: 15, fontWeight: 600, color: th.text, textAlign: 'start' }}>{names.get(a.id) || a.email}</Text>
                  <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{a.kind === 'dav' ? a.user : a.email}</Text>
                </View>
              </View>
              <GroupBox>
                <FormRow label={t('mail.accounts.label')}>
                  <View style={{ flexDirection: 'row', gap: 6, width: 300 }}>
                    <View style={{ flex: 1 }}><TextInput value={label} onChange={setLabel} onSubmit={saveLabel} placeholder={a.kind === 'dav' ? a.name : a.email || a.user} /></View>
                    <Button small label={t('mail.accounts.saveLabel')} onClick={saveLabel} />
                  </View>
                </FormRow>
                {a.kind === 'mail' ? (
                  <FormRow label={t('mail.settings.sendingName')}>
                    <View style={{ flexDirection: 'row', gap: 6, width: 300 }}>
                      <View style={{ flex: 1 }}><TextInput value={sender} onChange={setSender} onSubmit={saveSender} placeholder={t('mail.settings.sendingNamePh')} /></View>
                      <Button small label={t('mail.accounts.saveLabel')} onClick={saveSender} />
                    </View>
                  </FormRow>
                ) : null}
                <FormRow label={t('mail.accounts.color')}><ColorRow value={accountColor(a)} onChange={(c) => updateAccount(a.id, { color: c })} /></FormRow>
                {a.kind === 'mail' ? (
                  <Toggled label={t('mail.settings.notifyAccount')} on={a.notify !== false} onChange={(v) => updateAccount(a.id, { notify: v })} />
                ) : null}
              </GroupBox>
              <Servers a={a} />
              <View style={{ flexDirection: 'row', gap: 8 }}>
                {/* the password, the sign-in and removing stay in the accounts panel (Setup.jsx), here as a sheet */}
                <Button label={t('mail.settings.manage')} onClick={() => setManage({ panel: a.id })} />
              </View>
            </View>
          ) : null}
        </View>
      ) : <Text style={{ fontSize: 13, color: th.textDim, textAlign: 'start' }}>{t('mail.accounts.none')}</Text>}
      <Profiles cfg={cfg} names={names} />
    </>
  );
}

// (GitHub #449) where the account connects, to read only: changing a server is adding the account again (Setup.jsx), since
// its password goes to it. No password and no certificate here.
const SECURITY = { ssl: 'SSL/TLS', starttls: 'STARTTLS' };           // the protocols' own names, as in Add Account
const SERVER_LABEL = { imap: 'mail.setup.incoming', smtp: 'mail.setup.outgoing' };
function Servers({ a }) {
  const th = useTheme();
  const list = accountServers(a);
  if (!list.length) return null;
  const value = (text) => <Text selectable style={{ flexShrink: 1, fontSize: 13, color: th.textDim, textAlign: 'end' }}>{text}</Text>;
  return (
    <>
      {list.map((s) => (
        <GroupBox key={`${s.kind}|${s.host}|${s.port}`} title={SERVER_LABEL[s.kind] ? t(SERVER_LABEL[s.kind]) : t('mail.setup.kindDav')}>
          <FormRow label={t('mail.setup.server')}>{value(s.host)}</FormRow>
          <FormRow label={t('mail.setup.port')}>{value(String(s.port))}</FormRow>
          <FormRow label={t('mail.setup.security')}>{value(SECURITY[s.security] || t('mail.accounts.noSecurity'))}</FormRow>
          {s.kind !== 'smtp' && a.user ? <FormRow label={t('mail.setup.user')}>{value(a.user)}</FormRow> : null}
        </GroupBox>
      ))}
    </>
  );
}

function Profiles({ cfg, names }) {
  const th = useTheme();
  const profiles = mailProfiles(cfg);
  const mail = cfg.accounts.filter((a) => a.kind === 'mail');
  const [draft, setDraft] = useState({});           // id → the name being typed
  const add = () => saveCfg((c) => addMailProfile(c, t('mail.profiles.newName', { n: mailProfiles(c).length + 1 }), []).cfg);
  return (
    <View style={{ gap: 8, marginTop: 6 }}>
      <Text style={{ fontSize: 14, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t('mail.profiles.title')}</Text>
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.profiles.hint')}</Text>
      {profiles.map((p) => {
        const name = draft[p.id] ?? p.name;
        // the name typed stays in the field when the save is refused or fails
        const saveName = async () => { if (await saveCfg((c) => updateMailProfile(c, p.id, { name }))) setDraft((d) => { const n = { ...d }; delete n[p.id]; return n; }); };
        return (
          <GroupBox key={p.id}>
            <FormRow label={t('mail.profiles.name')}>
              <View style={{ flexDirection: 'row', gap: 6, width: 300 }}>
                <View style={{ flex: 1 }}><TextInput value={name} onChange={(v) => setDraft((d) => ({ ...d, [p.id]: v }))} onSubmit={saveName} /></View>
                <Button small label={t('mail.accounts.saveLabel')} onClick={saveName} />
              </View>
            </FormRow>
            <FormRow label={t('mail.profiles.accounts')}>
              <View style={{ alignItems: 'flex-start', gap: 4 }}>
                {mail.map((a) => (
                  <Checkbox key={a.id} checked={p.accts.includes(a.id)} label={names.get(a.id) || a.email}
                    onChange={(on) => saveCfg((c) => updateMailProfile(c, p.id, { accts: on ? [...p.accts, a.id] : p.accts.filter((x) => x !== a.id) }))} />
                ))}
              </View>
            </FormRow>
            <Toggled label={t('mail.profiles.notify')} on={p.notify} onChange={(v) => saveCfg((c) => updateMailProfile(c, p.id, { notify: v }))} />
            <View style={{ flexDirection: 'row', justifyContent: 'flex-end', paddingVertical: 8 }}>
              <Button small label={t('mail.profiles.remove')} onClick={() => saveCfg((c) => removeMailProfile(c, p.id))} />
            </View>
          </GroupBox>
        );
      })}
      <View style={{ flexDirection: 'row' }}>
        <Button label={t('mail.profiles.add')} disabled={profiles.length >= MAX_MAIL_PROFILES || !mail.length} onClick={add} />
      </View>
    </View>
  );
}


// Which account and which profile notifies, and the focus mode, are fields of the accounts file that lord-server lets
// only the person change (brokermail.c) at every Hands level: their controls are handsDeny 'never', so an agent's click
// or set_value is refused by Hands itself, and said so, before the app is asked (QA ws219, AUD-2: at level `full` the
// click went through, the save was refused, and the agent was told "done"). The first switch (all of Mail's
// notifications) is one an agent may flip.
function Notifications() {
  const cfg = useCfg();
  const names = accountNames(cfg.accounts);
  const mail = cfg.accounts.filter((a) => a.kind === 'mail');
  const profiles = mailProfiles(cfg);
  const on = cfg.notify ?? true;
  return (
    <>
      <GroupBox>
        <Toggled label={t('mail.accounts.notify')} on={on} onChange={(v) => saveCfg((c) => ({ ...c, notify: v }))} />
      </GroupBox>
      {mail.length ? (
        <GroupBox title={t('mail.settings.perAccount')}>
          {mail.map((a) => <Toggled key={a.id} handsDeny="never" label={names.get(a.id) || a.email} on={on && a.notify !== false} onChange={(v) => updateAccount(a.id, { notify: v })} />)}
        </GroupBox>
      ) : null}
      {profiles.length ? (
        <GroupBox title={t('mail.profiles.title')} footer={t('mail.settings.profileNotifyHint')}>
          {profiles.map((p) => <Toggled key={p.id} handsDeny="never" label={p.name || t('mail.profiles.untitled')} on={p.notify} onChange={(v) => saveCfg((c) => updateMailProfile(c, p.id, { notify: v }))} />)}
        </GroupBox>
      ) : null}
      <FocusMode />
    </>
  );
}

function Privacy() {
  return <View style={{ gap: 16 }}><Trusted /><Blocked /><DomainAge /></View>;
}

// Signing and encrypting (docs/MAIL-SIGN-ENCRYPT.md): the person's keys live in Passwords → System → Mail keys; Mail sees
// only their public parts. Creating one is the person's own action (handsDeny, and lord-server gives the one-job grant).
// The page (maintainer's report on ws196: "I don't understand the procedure"): how it works in three steps with what is
// done, one card per account with the one action that fits, what each sending choice means, and the contacts' keys.
function Security() {
  const cfg = useCfg();
  const accts = (cfg.accounts || []).filter((a) => (a.kind || 'mail') === 'mail' && a.email);
  const [keys, setKeys] = useState(null);           // the person's keys (public parts), null while loading
  const [contacts, setContacts] = useState(null);   // the contacts' public keys
  const [err, setErr] = useState(null);             // { text, locked }
  const loadKeys = () => mailRequest('crypto-keys', {}).then((r) => { setKeys(r.keys || []); setErr(null); })
    .catch((e) => { setKeys([]); setErr({ text: cryptoError(e), locked: cryptoCode(e) === 'locked' }); });
  const loadContacts = () => mailRequest('key-list', {}).then((r) => setContacts(r.keys || [])).catch(() => setContacts([]));
  useEffect(() => { loadKeys(); loadContacts(); }, []);
  const states = accts.map((a) => accountKeyState(keys, a.email));
  return (
    <View style={{ gap: 16 }}>
      <HowItWorks done={howSteps(states, (contacts || []).length)} />
      <MailKeys accts={accts} states={states} loaded={!!keys} err={err} onErr={setErr} reload={loadKeys} />
      <SendChoices />
      <PgpKeys keys={contacts} reload={loadContacts} />
    </View>
  );
}

const cryptoCode = (e) => (e && (e.code === 'decrypt' || e.code === 'crypto') ? e.message : e?.code || e?.message || '');
const keyDate = (secs) => formatDate(new Date(secs * 1000), 'numeric');        // with the year

function HowItWorks({ done }) {
  const th = useTheme();
  return (
    <GroupBox title={t('mail.sec.how')}>
      {[1, 2, 3].map((n) => (
        <View key={n} style={{ flexDirection: 'row', alignItems: 'flex-start', gap: 10, paddingVertical: 7 }}>
          <View style={{ width: 20, height: 20, borderRadius: 10, alignItems: 'center', justifyContent: 'center', backgroundColor: done[n - 1] ? '#30a46c' : th.hover }}>
            <Text style={{ fontSize: 11, fontWeight: 700, color: done[n - 1] ? '#fff' : th.textDim }}>{done[n - 1] ? '✓' : String(n)}</Text>
          </View>
          <Text style={{ flex: 1, fontSize: 13, color: th.text, textAlign: 'start' }}>{t(`mail.sec.how${n}`)}</Text>
        </View>
      ))}
    </GroupBox>
  );
}

// The locked keyring: the reason and a button that opens Passwords, where the person unlocks it (Mail is an isolated app:
// the system's unlock prompt belongs to the session, and Mail has no way to raise it). While the note shows, the page
// asks again every few seconds, so it clears by itself once Passwords is open.
function LockedNote({ err, reload }) {
  useEffect(() => {
    if (!err || !err.locked) return undefined;
    const id = setInterval(reload, 3000);
    return () => clearInterval(id);
  }, [err && err.locked]);
  if (!err) return null;
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, paddingVertical: 8 }}>
      <Text style={{ flex: 1, fontSize: 12, color: '#ff9f0a', textAlign: 'start' }}>{err.text}</Text>
      {err.locked ? <Button small label={t('mail.sec.unlock', { app: t('apps.passwords') })} onClick={() => wm.open('passwords')} /> : null}
    </View>
  );
}

function MailKeys({ accts, states, loaded, err, onErr, reload }) {
  const th = useTheme();
  return (
    <GroupBox title={t('mail.crypto.keysTitle')} footer={`${t('mail.crypto.keysHint')} ${t('mail.crypto.importHint')}`}>
      <LockedNote err={err} reload={reload} />
      {!accts.length ? <View style={{ paddingVertical: 10 }}><Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.sec.noAccounts')}</Text></View> : null}
      {/* while the keys can't be read nothing is said of each account: "no key yet" would be untrue, and Create would make a second one */}
      {loaded && !err ? accts.map((a, i) => <KeyCard key={a.id} a={a} st={states[i]} reload={reload} onErr={onErr} />) : null}
    </GroupBox>
  );
}

// One account: its state in plain words, the key it uses, and the one action that fits (Create, or the key's menu)
function KeyCard({ a, st, reload, onErr }) {
  const th = useTheme();
  const [busy, setBusy] = useState(false);
  const [ask, setAsk] = useState(false);
  const [note, setNote] = useState('');
  const k = st.current;
  const create = async () => {
    setAsk(false); setBusy(true); setNote('');
    try {
      await mailRequest('crypto-create', { acct: a.id, name: a.name && a.name !== a.email ? a.name : '', days: 730 });
      setNote(t('mail.crypto.created')); onErr(null); reload();
    } catch (e) {
      if (cryptoCode(e) === 'locked') onErr({ text: cryptoError(e), locked: true }); else setNote(cryptoError(e));
    }
    setBusy(false);
  };
  const pub = k && isArmoredPublicKey(k.pub) ? k.pub : '';
  const menu = k ? [
    ...(pub ? [
      { label: t('mail.sec.shareMail'), onClick: () => wm.open('mail', { new: true, args: { compose: { acct: a.id, kind: 'new', format: 'plain', subject: t('mail.sec.shareSubject'), body: shareKeyBody(t('mail.sec.shareIntro'), pub), noSignature: true } } }) },
      { label: t('mail.sec.shareCopy'), onClick: () => { try { clipboard.set(pub); setNote(t('mail.sec.copied')); } catch (e) { setNote(String(e.message || e)); } } },
      '-',
    ] : []),
    { label: t('mail.sec.showPasswords', { app: t('apps.passwords') }), onClick: () => wm.open('passwords') },
    { label: t('mail.sec.createNew'), onClick: () => setAsk(true) },
  ] : [];
  const proto = (x) => (x.kind === 'smime' ? 'S/MIME' : 'OpenPGP');
  const soon = expiresSoon(k);
  return (
    <View style={{ paddingVertical: 10, gap: 4 }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
        <View style={{ width: 10, height: 10, borderRadius: 5, backgroundColor: accountColor(a) || th.textDim }} />
        <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
          <Text numberOfLines={1} style={{ fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{a.email}</Text>
          <Text style={{ fontSize: 12, color: st.state === 'ready' ? '#30a46c' : st.state === 'none' ? th.textDim : '#ff9f0a', textAlign: 'start' }}>{t(st.state === 'lost' ? 'mail.crypto.err.key-lost' : `mail.sec.state.${st.state}`)}</Text>
        </View>
        {k ? <MenuButton small items={menu} title={a.email} />
          : <Button small primary handsDeny="never" final disabled={busy} label={busy ? t('mail.crypto.creating') : t('mail.crypto.create')} onClick={create} />}
      </View>
      {k ? (
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 8, marginLeft: 20 }}>
          <Text style={{ fontSize: 12, color: th.textDim, fontFamily: 'monospace' }}>{`${proto(k)} · ${shortFingerprint(k.id)}`}</Text>
          {k.expires ? <Text style={{ fontSize: 12, color: soon ? '#ff9f0a' : th.textDim }}>{t('mail.sec.validUntil', { date: keyDate(k.expires) })}</Text> : null}
        </View>
      ) : null}
      {st.older.length ? (
        <View style={{ marginLeft: 20, gap: 2 }}>
          <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.sec.older')}</Text>
          {st.older.map((o) => (
            <Text key={o.eid || o.id} style={{ fontSize: 11, color: th.textDim, textAlign: 'start', fontFamily: 'monospace' }}>
              {`${proto(o)} · ${shortFingerprint(o.id)}  ·  ${o.revoked ? t('mail.crypto.revoked') : o.expires ? t('mail.sec.validUntil', { date: keyDate(o.expires) }) : ''}`}
            </Text>
          ))}
        </View>
      ) : null}
      {note ? <Text style={{ fontSize: 12, color: th.text, textAlign: 'start', marginLeft: 20 }}>{note}</Text> : null}
      {ask ? (
        <ConfirmDialog handsDeny="never" final cautious title={t('mail.sec.newTitle', { email: a.email })} detail={t('mail.sec.newDetail', { app: t('apps.passwords') })}
          okLabel={t('mail.sec.newOk')} onOk={create} onCancel={() => setAsk(false)} />
      ) : null}
    </View>
  );
}

function SendChoices() {
  const th = useTheme();
  const p = useMailPrefs();
  const row = (k, label, hint) => (
    <View style={{ paddingVertical: 2 }}>
      <FormRow label={t(label)}><Toggle on={!!p[k]} onChange={(v) => setMailPref(k, v)} /></FormRow>
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start', marginBottom: 6, marginRight: 60 }}>{t(hint)}</Text>
    </View>
  );
  return (
    <GroupBox title={t('mail.crypto.whenSending')}>
      {row('signAll', 'mail.crypto.signAll', 'mail.sec.signHint')}
      {row('encryptWhenAll', 'mail.crypto.encryptWhenAll', 'mail.sec.encryptHint')}
      {row('attachKey', 'mail.crypto.attachKey', 'mail.sec.attachHint')}
      {row('brandLine', 'mail.crypto.brandLine', 'mail.crypto.brandHint')}
    </GroupBox>
  );
}

// the public keys of the people the person writes to (lord-maild's keys/ folder; docs/MAIL.md "Signatures"): what
// lord-mailsig checks signed mail with and what a message is encrypted to
function PgpKeys({ keys, reload }) {
  const th = useTheme();
  const [err, setErr] = useState('');
  const [drop, setDrop] = useState(null);
  const failed = (e) => setErr(e.code === 'not-a-key' || e.message === 'not-a-key' ? t('mail.settings.keysNotKey') : e.message);
  const add = async () => {
    setErr('');
    let f = null;
    try { f = pickFileFd(); } catch (e) { setErr(e.message); }
    if (!f) return;
    try { await mailRequest('key-import', { name: f.name }, { files: [f] }); reload(); }
    catch (e) { failed(e); }
    closeFileFd(f);
  };
  const paste = async () => {
    setErr('');
    let txt = '';
    // The isolated Mail reads the clipboard after the person's own Ctrl+V or with the clipboard permission, and a press
    // on this button is neither: the read was refused, swallowed, and the button always said "no public key" (QA
    // ws226). As the editors' Paste menu does: ask for the permission, then read; a refusal is said as what it is.
    try { txt = String(clipboard.get() || ''); } catch (e) {
      let allowed = false;
      try { allowed = await requestPermission('mail', 'clipboard'); } catch (e2) { allowed = false; }
      if (!allowed) { setErr(e.message || t('mail.sec.pasteNone')); return; }
      try { txt = String(clipboard.get() || ''); } catch (e2) { setErr(e2.message || t('mail.sec.pasteNone')); return; }
    }
    if (!isArmoredPublicKey(txt)) { setErr(t('mail.sec.pasteNone')); return; }
    try { await mailRequest('key-import', { name: 'clipboard.asc', data: txt }); reload(); }
    catch (e) { failed(e); }
  };
  return (
    <GroupBox title={t('mail.settings.keys')} footer={t('mail.settings.keysHint')}>
      {(keys || []).map((k) => (
        <FormRow key={k.id} label={k.name}>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
            <Text style={{ fontSize: 12, color: th.textDim }}>{`${k.kind === 'smime' ? 'S/MIME' : 'OpenPGP'}${k.added ? ` · ${t('mail.sec.added', { date: formatDate(new Date(k.added), 'numeric') })}` : ''}`}</Text>
            <Button small label={t('mail.settings.forget')} onClick={() => setDrop(k)} />
          </View>
        </FormRow>
      ))}
      {keys && !keys.length ? <View style={{ paddingVertical: 10 }}><Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.sec.contactsEmpty')}</Text></View> : null}
      {err ? <Text style={{ fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{err}</Text> : null}
      {isolatedPim() ? (
        <FormRow label="">
          <View style={{ flexDirection: 'row', gap: 8, flexWrap: 'wrap' }}>
            <Button small label={t('mail.sec.paste')} onClick={paste} />
            <Button small label={t('mail.settings.keysImport')} onClick={add} />
          </View>
        </FormRow>
      ) : null}
      {drop ? (
        <ConfirmDialog destructive title={t('mail.sec.dropTitle', { name: drop.name })} detail={t('mail.sec.dropDetail')} okLabel={t('mail.settings.forget')}
          onOk={() => { const id = drop.id; setDrop(null); mailRequest('key-remove', { id }).then(reload).catch(() => {}); }} onCancel={() => setDrop(null)} />
      ) : null}
    </GroupBox>
  );
}

// the optional domain-age lookup (rdap.h): off by default; it sends only a link's registrable domain to the registry
function DomainAge() {
  const cfg = useCfg();
  return (
    <GroupBox title={t('mail.settings.rdap')} footer={t('mail.settings.rdapHint')}>
      <FormRow label={t('mail.settings.rdapSwitch')}>
        <Toggle on={!!cfg.rdapLookups} onChange={(v) => saveCfg((c) => { const n = { ...c }; if (v) n.rdapLookups = true; else delete n.rdapLookups; return n; })} />
      </FormRow>
    </GroupBox>
  );
}

function Trusted() {
  const th = useTheme();
  const cfg = useCfg();
  const senders = cfg.trustedSenders || [];
  return (
    <GroupBox title={t('mail.settings.trusted')} footer={t('mail.settings.trustedHint')}>
      {senders.length ? senders.map((s) => (
        <FormRow key={s} label={s}>
          <Button small label={t('mail.settings.forget')} onClick={() => saveCfg((c) => ({ ...c, trustedSenders: (c.trustedSenders || []).filter((x) => x !== s) }))} />
        </FormRow>
      )) : <View style={{ paddingVertical: 10 }}><Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.settings.trustedNone')}</Text></View>}
    </GroupBox>
  );
}

// the senders blocked from a scam warning (their new mail goes to Junk) and the impersonations reported (safetymodel.js)
function Blocked() {
  const th = useTheme();
  const cfg = useCfg();
  const list = cfg.blockedSenders || [];
  const reports = (cfg.scamReports || []).length;
  return (
    <GroupBox title={t('mail.settings.blocked')} footer={reports ? t('mail.settings.reports', { count: reports }) : t('mail.settings.blockedHint')}>
      {list.length ? list.slice(-200).reverse().map((s) => (
        <FormRow key={s} label={s}>
          <Button small label={t('mail.settings.unblock')} onClick={() => saveCfg((c) => withoutBlocked(c, s))} />
        </FormRow>
      )) : <View style={{ paddingVertical: 10 }}><Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.settings.blockedNone')}</Text></View>}
      {reports ? <FormRow label={t('mail.settings.reportsClear')}><Button small label={t('mail.settings.clear')} onClick={() => saveCfg((c) => ({ ...c, scamReports: [] }))} /></FormRow> : null}
    </GroupBox>
  );
}

// the keys Mail answers to (index.jsx useKeyboard); ❖ is the system's command key
const KEYS = [['❖N', 'mail.new'], ['❖R', 'mail.reply'], ['❖⇧R', 'mail.replyAll'], ['❖J', 'mail.forward'], ['❖E', 'mail.archive'], ['⌦', 'mail.delete'],
  ['↑ ↓', 'mail.settings.keyNext'], ['❖,', 'mail.settings.title']];
function Shortcuts() {
  const th = useTheme();
  return (
    <GroupBox>
      {KEYS.map(([k, label]) => (
        <FormRow key={k} label={t(label)}><Text style={{ fontSize: 13, color: th.textDim, fontFamily: 'monospace' }}>{k}</Text></FormRow>
      ))}
    </GroupBox>
  );
}

export function MailSettings({ initial }) {
  const th = useTheme();
  const { id: wid } = useAppWindow();
  const [cur, setCur] = useState(SECTIONS.some((s) => s.id === initial) ? initial : 'general');
  useEffect(() => { wm.setTitle(wid, t('mail.settings.title')); }, []);
  const sec = SECTIONS.find((s) => s.id === cur) || SECTIONS[0];
  const Comp = sec.Comp;
  // told to Hands' events bus: the page shown, unless it is one of the person's own (handsDeny)
  useEffect(() => { saySettingsPage(sec.id, !!sec.handsDeny); }, [sec.id]);
  // what a page's save said belongs to that page
  useEffect(() => { clearSaveNotice(); return clearSaveNotice; }, [sec.id]);
  // where a page's sheet is drawn: over the whole pane (its title too), not over the column it was opened from
  const [sheetHost, setSheetHost] = useState(null);
  const [query, setQuery] = useState('');
  const q = fold(query.trim());
  const groups = GROUPS.map((g) => g.filter((s) => fold(sectionWords(s)).includes(q))).filter((g) => g.length);
  return (
    <View style={{ flex: 1, flexDirection: 'row', backgroundColor: th.windowBg }}>
      <View style={{ width: 230, backgroundColor: th.sidebarBg, paddingTop: 12 }}>
        <Hairline edge="end" />
        <View style={{ paddingHorizontal: 10 }}>
          <SearchField value={query} onChange={setQuery} placeholder={t('mail.search.placeholder')} onSubmit={() => groups[0] && setCur(groups[0][0].id)} />
        </View>
        <ScrollView style={{ flex: 1, marginTop: 8 }}>
          <View style={{ paddingHorizontal: 10, paddingBottom: 12 }}>
            {groups.map((g, i) => (
              <View key={g[0].id} style={{ gap: 1, marginTop: i ? 12 : 0 }}>
                {g.map((s) => (
                  <SidebarItem key={s.id} label={sectionLabel(s)} selected={s.id === cur} onClick={() => setCur(s.id)} icon={<SectionTile icon={s.icon} />} />
                ))}
              </View>
            ))}
            {!groups.length ? <Text style={{ fontSize: 13, color: th.textDim, margin: 8, textAlign: 'start' }}>{t('mail.search.none')}</Text> : null}
          </View>
        </ScrollView>
      </View>
      <DenyView handsDeny={sec.handsDeny || undefined} handsSurface={sec.handsDeny ? `mail:settings:${sec.id}` : undefined} style={{ flex: 1, minWidth: 0 }}>
        <View style={{ height: 48, flexDirection: 'row', alignItems: 'center', gap: 10, paddingHorizontal: 24 }}>
          <Hairline edge="bottom" />
          <SectionTile icon={sec.icon} size={24} />
          <Text style={{ flex: 1, minWidth: 0, fontSize: 17, fontWeight: 600, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{sectionLabel(sec)}</Text>
        </View>
        <ScrollView resetKey={sec.id} style={{ flex: 1 }}>
          <View style={{ paddingHorizontal: 24, paddingTop: 20, paddingBottom: 24, alignItems: 'center' }}>
            <View style={{ width: '100%', maxWidth: 720, gap: 14 }}>
              <SheetHostContext.Provider value={sheetHost}><Comp /></SheetHostContext.Provider>
            </View>
          </View>
        </ScrollView>
        <View ref={setSheetHost} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, pointerEvents: 'box-none' }} />
        <SaveNotice />
      </DenyView>
    </View>
  );
}

// The window's status line: what the last save answered when it was refused (an AI agent's input: lord-server lets only
// the person change most of the accounts file) or failed. Over the page and over its sheet, until the next save that
// goes well, another page or its ✕.
function SaveNotice() {
  const th = useTheme();
  const n = useStore(saveNotice);
  if (!n.text) return null;
  return (
    <View accessibilityRole="alert" style={{ position: 'absolute', left: 24, right: 24, bottom: 16, flexDirection: 'row', alignItems: 'center', gap: 10, paddingVertical: 8, paddingHorizontal: 12,
      borderRadius: 10, backgroundColor: th.mode === 'dark' ? '#3a1d1b' : '#fdecea', border: '1px solid #ff453a', boxShadow: '0 6px 18px rgba(0,0,0,0.3)' }}>
      <Text style={{ fontSize: 13, fontWeight: 700, color: '#ff453a' }}>!</Text>
      <Text style={{ flex: 1, minWidth: 0, fontSize: 13, color: th.text, textAlign: 'start' }}>{n.text}</Text>
      <Button small plain label="✕" accessibilityLabel={t('mail.close')} onClick={clearSaveNotice} />
    </View>
  );
}

const fold = (s) => String(s || '').normalize('NFD').replace(/[\u0300-\u036f]/g, '').toLowerCase();
const sectionLabel = (s) => t(s.label || `mail.settings.section.${s.id}`, SECTION_ARGS);
// what the sidebar's search reads of a section: its name and a few of its settings' names
const sectionWords = (s) => [sectionLabel(s), ...(s.words || []).map((k) => String(t(k)).replace(/\{[^}]*\}/g, ' '))].join(' ');

// a section's icon: a rounded tile of its color with a white glyph, as in LordOS's Settings
function SectionTile({ icon, size = 20 }) {
  const [color, g] = icon || ['#8e8e93', ''];
  return (
    <View style={{ width: size, height: size, borderRadius: Math.round(size * 0.28), backgroundColor: color, alignItems: 'center', justifyContent: 'center' }}>
      {typeof g === 'string' ? <Text style={{ fontSize: Math.round(size * 0.6), fontWeight: 600, color: '#fff', textAlign: 'center', lineHeight: size }}>{g}</Text> : g('#fff')}
    </View>
  );
}
