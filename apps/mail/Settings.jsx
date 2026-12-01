// Settings.jsx — Mail's Settings window (Mail roadmap stage 1): one section per subject, in the order of the roadmap
// (General, Accounts, Reading, Composing, Signatures, Spelling & languages, Notifications, Rules, Automatic replies,
// Privacy & security, Lumo, Calendar, Keyboard shortcuts). Only the sections with something to set today are listed: a
// later stage adds its own row to SECTIONS with its component, never a section that promises what isn't there.
//
// Hands: Accounts (labels, colors, sending names, profiles, which account notifies) and Privacy & security (whose remote
// images load) are the person's own (handsDeny), like the accounts panel; lord-server's broker refuses an agent's
// change to those fields of the accounts file anyway (brokermail.c, security scan 0.8.9.6.2 F3).
import { withoutBlocked } from './safetymodel.js';
import {
  View, Text, useTheme, useStore, useAppWindow, t, wm, ScrollView, Hairline, Button, TextInput, TextArea, Toggle, Segmented, Checkbox, GroupBox, FormRow,
  mailConfig, mailAccounts, mailStatus, mailRequest, pickFileFd, closeFileFd, isolatedPim, accountNames, accountColor, accountInitials, mailProfiles, addMailProfile, updateMailProfile, removeMailProfile,
  MAX_MAIL_PROFILES, formatDate,
} from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { CATEGORY_COLORS } from './util.js';
import { useMailPrefs, setMailPref } from './prefs.js';
import { cryptoError } from './Reading.jsx';
import { Composing, Signatures, Templates, Spelling } from './SettingsWrite.jsx';
import { LumoSettings } from './Lumo.jsx';
import { MsSettings } from './MsSettings.jsx';
import { Rules, AutoReplies, InboxCare, FocusMode } from './Care.jsx';
import { Sorting, Transfer, AccountExtras } from './Tools.jsx';

// the sections there are today; a stage that brings Rules, Lumo, Calendar… adds its row here
export const SECTIONS = [
  { id: 'general', Comp: General },
  { id: 'accounts', Comp: Accounts, handsDeny: true },
  { id: 'reading', Comp: Reading },
  { id: 'composing', Comp: Composing },
  { id: 'signatures', Comp: Signatures },
  { id: 'templates', Comp: Templates },
  { id: 'spelling', Comp: Spelling },
  { id: 'notifications', Comp: Notifications },
  // (stage 6) the accounts file's rules and automatic replies: lord-server refuses an AI agent's change to them
  { id: 'rules', Comp: Rules, handsDeny: true },
  { id: 'autoReplies', Comp: AutoReplies, handsDeny: true },
  { id: 'inbox', Comp: InboxCare, handsDeny: true },
  { id: 'privacy', Comp: Privacy, handsDeny: true },
  { id: 'security', Comp: Security, handsDeny: true },
  { id: 'lumo', Comp: LumoSettings },
  { id: 'microsoft', Comp: MsSettings, handsDeny: true },        // stage 5: Microsoft Graph (MsSettings.jsx)
  // Mail stage 7: sorting (screener, receipts, VIP, quick steps), identities and network per account, import & export
  { id: 'sorting', Comp: Sorting },
  { id: 'identities', Comp: Identities, handsDeny: true },
  { id: 'transfer', Comp: Transfer, handsDeny: true },
  { id: 'shortcuts', Comp: Shortcuts },
];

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
const saveCfg = (fn) => mailConfig.save(fn(mailConfig.get()));

function Toggled({ label, on, onChange, detail }) {
  const th = useTheme();
  return (
    <FormRow label={label}>
      <View style={{ alignItems: 'flex-end', gap: 2 }}>
        <Toggle on={on} onChange={onChange} />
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
      {/* Mail light or dark whatever the system's mode (sdk AppAppearance, index.jsx) */}
      <GroupBox footer={t('mail.settings.appearanceHint')}>
        <FormRow label={t('mail.settings.appearance')}>
          <Segmented small value={p.appearance} onChange={(v) => setMailPref('appearance', v)}
            options={[['system', t('mail.settings.appearance.system')], ['light', t('mail.settings.appearance.light')], ['dark', t('mail.settings.appearance.dark')]]} />
        </FormRow>
      </GroupBox>
    </>
  );
}

function Reading() {
  const p = useMailPrefs();
  return (
    <GroupBox>
      <FormRow label={t('mail.settings.readingPane')}>
        <Segmented small value={p.reading} onChange={(v) => setMailPref('reading', v)}
          options={[['right', t('mail.view.right')], ['bottom', t('mail.view.bottom')], ['off', t('mail.view.off')]]} />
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
  const saveLabel = () => { if (a) mailAccounts.update(a.id, { name: label.trim() || (a.kind === 'dav' ? a.name : a.email || a.user || a.name) }); };
  const saveSender = () => { if (a) mailAccounts.update(a.id, { fullName: sender.trim() }); };
  return (
    <>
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
                <FormRow label={t('mail.accounts.color')}><ColorRow value={accountColor(a)} onChange={(c) => mailAccounts.update(a.id, { color: c })} /></FormRow>
                {a.kind === 'mail' ? (
                  <Toggled label={t('mail.settings.notifyAccount')} on={a.notify !== false} onChange={(v) => mailAccounts.update(a.id, { notify: v })} />
                ) : null}
              </GroupBox>
              <View style={{ flexDirection: 'row', gap: 8 }}>
                {/* the password, the sign-in and removing stay in the accounts panel (Setup.jsx), in Mail's window */}
                <Button label={t('mail.settings.manage')} onClick={() => wm.open('mail', { args: { accounts: a.id, nonce: Date.now() } })} />
              </View>
            </View>
          ) : null}
        </View>
      ) : <Text style={{ fontSize: 13, color: th.textDim, textAlign: 'start' }}>{t('mail.accounts.none')}</Text>}
      <Profiles cfg={cfg} names={names} />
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
        const saveName = () => { saveCfg((c) => updateMailProfile(c, p.id, { name })); setDraft((d) => { const n = { ...d }; delete n[p.id]; return n; }); };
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
          {mail.map((a) => <Toggled key={a.id} label={names.get(a.id) || a.email} on={on && a.notify !== false} onChange={(v) => mailAccounts.update(a.id, { notify: v })} />)}
        </GroupBox>
      ) : null}
      {profiles.length ? (
        <GroupBox title={t('mail.profiles.title')} footer={t('mail.settings.profileNotifyHint')}>
          {profiles.map((p) => <Toggled key={p.id} label={p.name || t('mail.profiles.untitled')} on={p.notify} onChange={(v) => saveCfg((c) => updateMailProfile(c, p.id, { notify: v }))} />)}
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
function Security() {
  return <View style={{ gap: 16 }}><MailKeys /><SendChoices /><PgpKeys /></View>;
}

const shortFpr = (id) => (id.length === 40 ? `${id.slice(0, 4)} … ${id.slice(-4)}` : `${id.slice(0, 8)}…`).toUpperCase();

function MailKeys() {
  const th = useTheme();
  const cfg = useCfg();
  const accts = (cfg.accounts || []).filter((a) => (a.kind || 'mail') === 'mail' && a.email);
  const [keys, setKeys] = useState(null);
  const [acct, setAcct] = useState('');
  const [busy, setBusy] = useState(false);
  const [msg, setMsg] = useState('');
  const load = () => mailRequest('crypto-keys', {}).then((r) => setKeys(r.keys || [])).catch((e) => { setKeys([]); setMsg(cryptoError(e)); });
  useEffect(() => { load(); }, []);
  const a = accts.find((x) => x.id === acct) || accts[0];
  const create = async () => {
    if (!a) return;
    setBusy(true); setMsg('');
    try { await mailRequest('crypto-create', { acct: a.id, name: a.name && a.name !== a.email ? a.name : '', days: 730 }); setMsg(t('mail.crypto.created')); load(); }
    catch (e) { setMsg(cryptoError(e)); }
    setBusy(false);
  };
  const list = (keys || []).filter((k) => !k.trash);
  return (
    <GroupBox title={t('mail.crypto.keysTitle')} footer={t('mail.crypto.keysHint')}>
      {list.map((k) => (
        <FormRow key={k.eid} label={`${k.kind === 'smime' ? 'S/MIME' : 'OpenPGP'} · ${k.email}`}>
          <Text style={{ fontSize: 12, color: k.revoked ? '#ff453a' : th.textDim, fontFamily: 'monospace' }}>
            {k.revoked ? t('mail.crypto.revoked') : `${shortFpr(k.id)}${k.expires ? ` · ${t('mail.crypto.expires', { date: formatDate(new Date(k.expires * 1000)) })}` : ''}`}
          </Text>
        </FormRow>
      ))}
      {keys && !list.length ? <View style={{ paddingVertical: 10 }}><Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.crypto.noKeys')}</Text></View> : null}
      {accts.length > 1 ? (
        <FormRow label={t('mail.crypto.account')}>
          <Segmented small value={a?.id} onChange={setAcct} options={accts.slice(0, 4).map((x) => [x.id, x.email])} />
        </FormRow>
      ) : null}
      <FormRow label="">
        <View style={{ flexDirection: 'row', gap: 8, flexWrap: 'wrap' }}>
          <Button small primary handsDeny final disabled={busy || !a} label={busy ? t('mail.crypto.creating') : t('mail.crypto.create')} onClick={create} />
        </View>
      </FormRow>
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.crypto.importHint')}</Text>
      {msg ? <Text style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{msg}</Text> : null}
    </GroupBox>
  );
}

function SendChoices() {
  const p = useMailPrefs();
  const row = (k, label) => <FormRow label={t(label)}><Toggle on={!!p[k]} onChange={(v) => setMailPref(k, v)} /></FormRow>;
  return (
    <GroupBox title={t('mail.crypto.whenSending')} footer={t('mail.crypto.brandHint')}>
      {row('signAll', 'mail.crypto.signAll')}
      {row('encryptWhenAll', 'mail.crypto.encryptWhenAll')}
      {row('attachKey', 'mail.crypto.attachKey')}
      {row('brandLine', 'mail.crypto.brandLine')}
    </GroupBox>
  );
}

// the OpenPGP public keys lord-mailsig checks signed mail with (lord-maild's keys/ folder; docs/MAIL.md "Signatures")
function PgpKeys() {
  const th = useTheme();
  const [keys, setKeys] = useState(null);
  const [err, setErr] = useState('');
  const load = () => mailRequest('key-list', {}).then((r) => setKeys(r.keys || [])).catch(() => setKeys([]));
  useEffect(() => { load(); }, []);
  const add = async () => {
    setErr('');
    let f = null;
    try { f = pickFileFd(); } catch (e) { setErr(e.message); }
    if (!f) return;
    try { await mailRequest('key-import', { name: f.name }, { files: [f] }); load(); }
    catch (e) { setErr(e.code === 'not-a-key' || e.message === 'not-a-key' ? t('mail.settings.keysNotKey') : e.message); }
    closeFileFd(f);
  };
  return (
    <GroupBox title={t('mail.settings.keys')} footer={t('mail.settings.keysHint')}>
      {(keys || []).map((k) => (
        <FormRow key={k.id} label={k.name}>
          <Button small label={t('mail.settings.forget')} onClick={() => mailRequest('key-remove', { id: k.id }).then(load).catch(() => {})} />
        </FormRow>
      ))}
      {keys && !keys.length ? <View style={{ paddingVertical: 10 }}><Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.settings.keysNone')}</Text></View> : null}
      {err ? <Text style={{ fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{err}</Text> : null}
      {isolatedPim() ? <FormRow label=""><Button small label={t('mail.settings.keysImport')} onClick={add} /></FormRow> : null}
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
  return (
    <View style={{ flex: 1, flexDirection: 'row', backgroundColor: th.windowBg }}>
      <View style={{ width: 210, backgroundColor: th.sidebarBg, paddingHorizontal: 10, paddingTop: 12, gap: 1 }}>
        <Hairline edge="end" />
        {SECTIONS.map((s) => (
          <View key={s.id} onClick={() => setCur(s.id)} accessibilityRole="tab" accessibilityState={{ selected: s.id === cur }}
            style={{ height: 28, paddingHorizontal: 10, borderRadius: 6, justifyContent: 'center', backgroundColor: s.id === cur ? th.accent : 'transparent' }}>
            <Text style={{ fontSize: 13, color: s.id === cur ? '#fff' : th.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{t(`mail.settings.section.${s.id}`, SECTION_ARGS)}</Text>
          </View>
        ))}
      </View>
      <View handsDeny={sec.handsDeny || undefined} handsSurface={sec.handsDeny ? `mail:settings:${sec.id}` : undefined} style={{ flex: 1, minWidth: 0 }}>
        <ScrollView style={{ flex: 1 }}>
          <View style={{ padding: 22, gap: 14 }}>
            <Text style={{ fontSize: 20, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t(`mail.settings.section.${sec.id}`, SECTION_ARGS)}</Text>
            <Comp />
          </View>
        </ScrollView>
      </View>
    </View>
  );
}
