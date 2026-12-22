// Setup.jsx — adding and managing accounts: the setup sheet (our provider table, app
// passwords, manual servers, CalDAV/CardDAV, Microsoft sign-in), the certificate warning, the password prompt, the
// "sign in again" sheet and the accounts panel. Passwords go to the system keyring (Passwords), never to a file; a
// Microsoft sign-in happens in the person's own browser and its tokens never reach this app (docs/MAIL.md "OAuth").
import { View, Text, useTheme, useStore, Button, TextInput, PasswordField, usePassword, mailSecretOk, stripsSpaces, Segmented, Toggle, Checkbox, ScrollView, t, mailAccounts, mailStatus, mailConfig, autoconfig, OAUTH_PROVIDERS, DAV_PRESETS, davPreset, guideFor, cleanAppPassword, openGuidePage,
  isOauthAccount, microsoftAccount, oauthErrorKey, SIGNIN_TIMEOUT_MS, accountNames, accountColor, wm, Portal, DenyView, useKeyboard } from '@lordos/sdk';
import { createContext, useContext, useEffect, useRef, useState } from 'react';
import { CATEGORY_COLORS } from './util.js';
import { CalendarPicker, ServicesBox } from './Calendars.jsx';

// handsDeny: every sheet of this file (adding an account, its servers and password, trusting a certificate, the
// accounts panel) is the person's own, never an AI agent's at any Hands level ('never': a sign-in; docs/HANDS.md;
// security scan 0.8.9.6.2, F3). Isolated,
// Mail draws in its own process, so lord-server's broker refuses the save itself too (brokermail.c).
// Inside Mail's Settings window a page's sheet is drawn in the pane's own host (SheetHostContext, Settings.jsx): it
// dims the whole pane and stands over it, whatever the height of the page it was opened from (QA ws216).
export const SheetHostContext = createContext(null);
export function Sheet({ children, onClose, width = 460, handsDeny = false }) {
  const th = useTheme();
  const host = useContext(SheetHostContext);
  return (
    <Portal host={host}>
      <DenyView handsDeny={handsDeny || undefined} onMouseDown={(e) => { e.stopPropagation?.(); }} onClick={(e) => e.stopPropagation?.()}
        style={{ position: 'absolute', left: 0, right: 0, top: 0, bottom: 0, backgroundColor: 'rgba(0,0,0,0.32)', alignItems: 'center', justifyContent: 'center', zIndex: 50 }}>
        <View style={{ width, maxWidth: '94%', maxHeight: '92%', padding: 18, gap: 10, borderRadius: 14, backgroundColor: th.windowBg,
          border: `1px solid ${th.separator}`, boxShadow: '0 20px 50px rgba(0,0,0,0.45)' }}>
          {children}
          {onClose ? null : null}
        </View>
      </DenyView>
    </Portal>
  );
}

function Field({ label, children }) {
  const th = useTheme();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
      <Text style={{ width: 110, fontSize: 12, color: th.textDim, textAlign: 'end' }}>{label}</Text>
      <View style={{ flex: 1 }}>{children}</View>
    </View>
  );
}

function ServerFields({ value, onChange, label }) {
  const th = useTheme();
  const opts = [['ssl', 'SSL/TLS'], ['starttls', 'STARTTLS']];
  return (
    <View style={{ gap: 6 }}>
      <Text style={{ fontSize: 12, fontWeight: 600, color: th.text }}>{label}</Text>
      <Field label={t('mail.setup.server')}><TextInput spellCheck={false} value={value.host} onChange={(host) => onChange({ ...value, host })} placeholder="imap.example.com" /></Field>
      <Field label={t('mail.setup.port')}><TextInput spellCheck={false} value={String(value.port || '')} onChange={(p) => onChange({ ...value, port: Number(p.replace(/\D/g, '')) || 0 })} /></Field>
      <Field label={t('mail.setup.security')}>
        <Segmented options={opts} value={value.security} onChange={(security) => onChange({ ...value, security, port: value.port === 993 || value.port === 143 ? (security === 'ssl' ? 993 : 143) : value.port === 465 || value.port === 587 ? (security === 'ssl' ? 465 : 587) : value.port })} />
      </Field>
    </View>
  );
}

// How to make the provider's app password (sdk/mailguidemodel.js): numbered steps, a button for each step
// that has a page (the default browser opens it; the isolated Mail asks the session), and the provider's notes.
// `lead` is the line above them. A provider without a guide shows only `lead`.
export function ProviderGuide({ id, lead }) {
  const th = useTheme();
  const g = guideFor(id);
  return (
    <View style={{ padding: 10, borderRadius: 8, backgroundColor: th.control, gap: 6 }}>
      {lead ? <Text style={{ fontSize: 12, color: th.text }}>{lead}</Text> : null}
      {g ? g.steps.map((st, i) => (
        <View key={st.text} style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
          <Text style={{ width: 18, fontSize: 12, fontWeight: 600, color: th.accent, textAlign: 'end' }}>{`${i + 1}.`}</Text>
          <Text style={{ flex: 1, fontSize: 12, color: th.text }}>{t(`mail.guide.${st.text}`, g.vars)}</Text>
          {st.page ? <Button small label={t('mail.guide.openPage')} onClick={() => openGuidePage(st.page)} /> : null}
        </View>
      )) : null}
      {g ? g.notes.map((n) => <Text key={n} style={{ fontSize: 11, color: th.textDim }}>{t(`mail.guide.${n}`, g.vars)}</Text>) : null}
    </View>
  );
}

const validEmail = (e) => /^[^@\s]+@[^@\s]+\.[^@\s]+$/.test(String(e || '').trim());
const microsoftOn = () => !!OAUTH_PROVIDERS.microsoft?.enabled;
// Mail's sign-in text: the provider's names are data ({name}, {suite}), like PROVIDERS' names
const MS = () => ({ name: OAUTH_PROVIDERS.microsoft?.name || '', suite: OAUTH_PROVIDERS.microsoft?.suite || '' });
const tm = (k, v = {}) => t(`mail.oauth.${k}`, { ...MS(), ...v });

// A Microsoft sign-in error or an account's issue, for the person (sdk/mailoauthmodel.js oauthErrorKey)
function OauthError({ error, code }) {
  const th = useTheme();
  return (
    <View style={{ gap: 4 }}>
      <Text style={{ fontSize: 12, color: '#ff453a' }}>{t(oauthErrorKey(error), MS())}</Text>
      {code ? <Text style={{ fontSize: 11, color: th.textDim }}>{tm('code', { code })}</Text> : null}
    </View>
  );
}

// The Microsoft sign-in in progress for one account: lord-server opened the person's default browser; this waits for
// lord-maild's answer (the "oauth" events in mailStatus) for at most SIGNIN_TIMEOUT_MS. Nothing is typed here.
export function SignInProgress({ acct, onDone, onUsePassword }) {
  const th = useTheme();
  const st = useStore(mailStatus);
  const o = st.oauth[acct] || { phase: 'browser', error: '', code: '' };
  const [late, setLate] = useState(false);
  const [tries, setTries] = useState(0);
  useEffect(() => {
    setLate(false);
    if (o.phase !== 'browser') return undefined;
    const tm = setTimeout(() => setLate(true), SIGNIN_TIMEOUT_MS);
    return () => clearTimeout(tm);
  }, [o.phase, acct, tries]);
  useEffect(() => { if (o.phase === 'done' && onDone) onDone(); }, [o.phase]);
  const err = o.phase === 'error' ? o.error : late ? 'timeout' : o.phase === 'cancelled' ? 'denied' : '';
  const again = () => { setTries((n) => n + 1); mailAccounts.signIn(acct, tm('page')); };
  return (
    <View style={{ gap: 8, paddingVertical: 4 }}>
      {!err && <Text style={{ fontSize: 13, color: th.text }}>{tm(o.phase === 'exchanging' || o.phase === 'done' ? 'exchanging' : 'waiting')}</Text>}
      {err ? <OauthError error={err} code={o.code} /> : null}
      {err === 'admin' || err === 'mailbox' ? <Text style={{ fontSize: 11, color: th.textDim }}>{tm('work')}</Text> : null}
      {err ? (
        <View style={{ flexDirection: 'row', gap: 8, flexWrap: 'wrap' }}>
          <Button handsDeny label={tm('tryAgain')} onClick={again} />
          {onUsePassword ? <Button plain label={tm('usePassword')} onClick={onUsePassword} /> : null}
        </View>
      ) : null}
    </View>
  );
}

// Why the password was not kept in the keyring (sdk/mailauthmodel.js keyringTrouble), for the person
const keyringNote = (trouble) => t(`mail.password.${trouble === 'locked' ? 'notSavedLocked' : trouble === 'missing' ? 'notSavedMissing' : 'notSavedError'}`);

// Waits for the new account's first status: connected, wrong password, certificate or offline.
function useAccountResult(id) {
  const st = useStore(mailStatus);
  const s = id ? st.accounts[id]?.status : null;
  const cert = id ? st.certs.find((c) => c.acct === id) : null;
  const authFailed = id ? st.authFailed[id] : false;
  if (!id) return null;
  if (cert) return 'cert';
  if (authFailed || s === 'auth') return 'auth';
  // signed in: resting, or already downloading the mailbox (a big one stays in 'sync' for minutes; the sheet said
  // "Connecting…" and offered Remove Account all that time: maintainer's report on 0.8.9.6.4~ws200)
  if (s === 'idle' || s === 'sync') return 'ok';
  if (s === 'offline') return 'offline';
  return 'working';
}

// Calendars & Contacts: a generic CalDAV/CardDAV server, or a provider preset (DAV_PRESETS). A
// provider that needs OAuth shows "not available yet" instead of a form.
function DavFields({ dav, setDav, preset }) {
  const th = useTheme();
  const p = davPreset(preset);
  if (p.oauth && !OAUTH_PROVIDERS[p.oauth]?.enabled) {
    return (
      <View style={{ padding: 10, borderRadius: 8, backgroundColor: th.control, gap: 6 }}>
        <Text style={{ fontSize: 13, fontWeight: 600, color: th.text }}>{t('mail.setup.davNotYetTitle', { name: p.name })}</Text>
        <Text style={{ fontSize: 12, color: th.textDim }}>{t('mail.setup.davNotYet', { name: p.name })}</Text>
      </View>
    );
  }
  const toggles = (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 14, marginTop: 2 }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
        <Toggle small on={dav.cal} onChange={(cal) => setDav({ ...dav, cal })} /><Text style={{ fontSize: 12, color: th.text }}>{t('mail.setup.syncCalendars')}</Text>
      </View>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
        <Toggle small on={dav.card} onChange={(card) => setDav({ ...dav, card })} /><Text style={{ fontSize: 12, color: th.text }}>{t('mail.setup.syncContacts')}</Text>
      </View>
    </View>
  );
  if (p.id !== 'other') {
    return (
      <View style={{ gap: 8 }}>
        <ProviderGuide id={p.guide} lead={t(p.guide ? 'mail.setup.davAppPasswordGuide' : 'mail.setup.davAppPassword', { name: p.name })} />
        <Field label={t('mail.setup.davAccountEmail')}><TextInput spellCheck={false} value={dav.user} onChange={(user) => setDav({ ...dav, user })} placeholder={t('mail.setup.emailPh')} /></Field>
        {toggles}
      </View>
    );
  }
  return (
    <View style={{ gap: 8 }}>
      <Field label={t('mail.setup.url')}><TextInput spellCheck={false} value={dav.url} onChange={(url) => setDav({ ...dav, url })} placeholder="https://cloud.example.com/remote.php/dav" /></Field>
      <Field label={t('mail.setup.cardUrl')}><TextInput spellCheck={false} value={dav.carddav} onChange={(carddav) => setDav({ ...dav, carddav })} placeholder={t('mail.setup.cardUrlPh')} /></Field>
      <Field label={t('mail.setup.user')}><TextInput spellCheck={false} value={dav.user} onChange={(user) => setDav({ ...dav, user })} /></Field>
      {toggles}
    </View>
  );
}

export function AccountSetup({ onClose, kind: kind0 = 'mail', preset: preset0 = 'other' }) {
  const th = useTheme();
  const [kind, setKind] = useState(kind0);
  const [step, setStep] = useState('who');           // who → servers → result
  const [name, setName] = useState('');
  const [email, setEmail] = useState('');
  // the password: a secret field in Mail's own process (PasswordField, docs/TEXT-INPUT-SECRET.md "Isolated apps"): the
  // session keeps it in the keyring and signs lord-maild in; this code has the field's handle
  const pw = usePassword({ plain: !mailSecretOk() });
  // the text, or the field's handle with whether the provider's app password loses its spaces
  const passOf = (guide) => (pw.native ? { handle: pw.take(), strip: stripsSpaces(guide) } : cleanAppPassword(guide, pw.text));
  const [cfg, setCfg] = useState(null);
  const [cfgFor, setCfgFor] = useState('');            // the address cfg was found for (kept when the form comes back)
  const [manual, setManual] = useState(false);
  const [dav, setDav] = useState({ url: '', carddav: '', user: '', cal: true, card: true });
  const [preset, setPreset] = useState(DAV_PRESETS.some((p) => p.id === preset0) ? preset0 : 'other');
  const pre = davPreset(preset);
  const davBlocked = kind === 'dav' && !!pre.oauth && !OAUTH_PROVIDERS[pre.oauth]?.enabled;
  const [withDav, setWithDav] = useState(true);
  // #241: what a provider with mail, calendars and contacts (iCloud) syncs, each on its own
  const [svc, setSvc] = useState({ mail: true, cal: true, card: true });
  const [createdDav, setCreatedDav] = useState(null);  // the calendars-and-contacts account made here: its calendar list
  const pickSave = useRef(null);
  const [created, setCreated] = useState(null);
  const [createdAll, setCreatedAll] = useState([]);    // the account, and its calendars and contacts when added along
  const [err, setErr] = useState('');
  const [mode, setMode] = useState('oauth');           // 'oauth' (Microsoft sign-in) or 'password', where both work
  const [msGraph, setMsGraph] = useState(true);      // stage 5: calendars, contacts and To Do too, through Microsoft Graph
  const result = useAccountResult(created);
  const oauthIssue = useStore(mailStatus).oauthIssue[created];
  const resultError = useStore(mailStatus).accounts[created]?.error || '';
  const keyringError = useStore(mailStatus).keyringError;

  const next = () => {
    setErr('');
    if (kind === 'dav') return save();
    if (!/^[^@\s]+@[^@\s]+\.[^@\s]+$/.test(email.trim())) { setErr(t('mail.setup.badEmail')); return; }
    // back from a failed attempt with the same address: keep the servers as they were set
    if (cfg && cfgFor === email.trim()) { setStep('servers'); return; }
    const c = autoconfig(email.trim());
    setCfg({ ...c, user: email.trim() });
    setCfgFor(email.trim());
    setManual(!c.known);
    setStep('servers');
  };

  // The server said no (or could not be reached): the half-made account goes away and the form comes
  // back with everything as it was typed, to fix only the field that was wrong (issue #50).
  const discard = async () => {
    const ids = createdAll;
    setCreated(null);
    setCreatedDav(null);
    pickSave.current = null;
    setCreatedAll([]);
    for (const id of ids) await mailAccounts.remove(id).catch(() => {});
  };
  const edit = async () => { await discard(); setErr(''); setStep('who'); };

  const save = async () => {
    setErr('');
    try {
      if (kind === 'dav') {
        if (davBlocked) return;
        if (!dav.cal && !dav.card) { setErr(t('mail.setup.davNothing')); return; }
        const user = dav.user.trim();
        if (!user) { setErr(t('mail.setup.davNoUser')); return; }
        if (pre.userIsEmail && !/^[^@\s]+@[^@\s]+\.[^@\s]+$/.test(user)) { setErr(t('mail.setup.badEmail')); return; }
        if (!pw.filled) { setErr(t('mail.setup.davNoPassword')); return; }
        let url = pre.caldav || dav.url.trim(), carddav = pre.id === 'other' ? dav.carddav.trim() : pre.carddav || '';
        if (pre.id === 'other' && !dav.cal && carddav) url = carddav;        // contacts only, on their own address
        if (!/^https:\/\/[^/\s]+/i.test(url) || (carddav && !/^https:\/\/[^/\s]+/i.test(carddav))) { setErr(t('mail.setup.badUrl')); return; }
        // a preset's account is called by the provider's name: the sidebars add what it syncs ("iCloud – Calendar", #241);
        // its calendars are chosen once they are found (calendars: pick, nothing yet)
        const acct = { kind: 'dav', name: name.trim() || (pre.id === 'other' ? url.replace(/^https:\/\//i, '').split(/[/:]/)[0] : pre.name),
          url, user, cal: !!dav.cal, card: !!dav.card, ...(dav.cal ? { calendars: { mode: 'pick', on: [], known: [] } } : {}) };
        if (carddav && carddav !== url) acct.carddav = carddav;
        const id = await mailAccounts.add(acct, passOf(pre.guide));
        setCreated(id);
        setCreatedDav(dav.cal ? id : null);
        setCreatedAll([id]);
        setStep('result');
        return;
      }
      const acct = {
        kind: 'mail', name: email.trim(), email: email.trim(), fullName: name.trim(), user: cfg.user.trim(),
        imap: cfg.imap, smtp: cfg.smtp, sentSaved: !!cfg.sentSaved, auth: 'password',
      };
      const guide = cfg.known ? cfg.guide : null;                         // Gmail's 16 letters, without the spaces
      // #241: a provider with calendars and contacts too (iCloud) syncs what the person chose: mail, calendars, contacts
      const davOk = (cfg.caldav || cfg.carddav) && cfg.davNote !== 'oauth';
      const want = davOk ? { mail: svc.mail, cal: svc.cal && !!cfg.caldav, card: svc.card && !!cfg.carddav } : { mail: true, cal: false, card: false };
      if (!want.mail && !want.cal && !want.card) { setErr(t('mail.setup.servicesNothing')); return; }
      const ids = [];
      let davId = null;
      const davAcct = want.cal || want.card ? { kind: 'dav', name: cfg.name, url: want.cal ? cfg.caldav : cfg.carddav, user: cfg.user.trim(), cal: want.cal, card: want.card,
        ...(want.cal && want.card && cfg.carddav ? { carddav: cfg.carddav } : {}), ...(want.cal ? { calendars: { mode: 'pick', on: [], known: [] } } : {}) } : null;
      if (pw.native && pw.filled) {
        // one field, one use: the other account is added first, and the session gives both the password
        const secret = passOf(guide);
        if (davAcct && want.mail) davId = await mailAccounts.add(davAcct);
        if (want.mail) ids.push(await mailAccounts.add(acct, secret, davId));
        else if (davAcct) davId = await mailAccounts.add(davAcct, secret);
        if (davId) ids.push(davId);
      } else {
        const pass = cleanAppPassword(guide, pw.text);
        if (want.mail) ids.push(await mailAccounts.add(acct, pass));
        if (davAcct) { davId = await mailAccounts.add(davAcct, pass); ids.push(davId); }
        pw.clear();
      }
      setCreated(ids[0]);
      setCreatedDav(want.cal ? davId : null);
      setCreatedAll(ids);
      setStep('result');
    } catch (e) { setErr(`${t('mail.setup.failed')} ${e.message || ''}`); }
  };

  // Microsoft sign-in (docs/MAIL.md "OAuth"): the account is saved first (lord-server only signs in an account of the
  // accounts file), then lord-server opens the browser. A personal address keeps its preset's servers; any other one is
  // a Microsoft 365 work or school mailbox.
  const signInMs = async () => {
    setErr('');
    if (!validEmail(email)) { setErr(t('mail.setup.badEmail')); return; }
    const addr = email.trim();
    const c = autoconfig(addr);
    const personal = c && c.known && c.oauth === 'microsoft';
    try {
      const id = await mailAccounts.add({ ...microsoftAccount({ name: addr, email: addr, fullName: name.trim(),
        ...(personal ? { imap: c.imap, smtp: c.smtp } : {}) }), ...(msGraph ? { graph: true, cal: true, card: true, tasks: true } : {}) }, null);
      setCreated(id);
      setCreatedAll([id]);
      setStep('signin');
      mailAccounts.signIn(id, tm('page'));
    } catch (e) { setErr(`${t('mail.setup.failed')} ${e.message || ''}`); }
  };
  const leaveSignIn = async (toPassword) => {
    if (created) mailAccounts.cancelSignIn(created);
    await discard();
    if (toPassword) setMode('password');
    setStep('who');
  };

  // the address typed so far, when it is a built-in provider with a guide: its steps show before the password
  const typed = kind === 'mail' && validEmail(email) ? autoconfig(email.trim()) : null;
  const msOffered = kind === 'mail' && typed?.oauth === 'microsoft' && microsoftOn();
  const msFirst = msOffered && mode === 'oauth';
  // #241: with Mail switched off for a provider that also keeps calendars and contacts, the sheet adds only those, and
  // its title says which (both, or none yet: "Add Calendars and Contacts")
  const davOnly = kind === 'mail' && !svc.mail && !!cfg && !!(cfg.caldav || cfg.carddav) && cfg.davNote !== 'oauth';
  const davCal = davOnly && svc.cal && !!cfg.caldav, davCard = davOnly && svc.card && !!cfg.carddav;
  const title = kind === 'dav' ? t('mail.setup.titleDav')
    : !davOnly ? t('mail.setup.title')
    : davCal && !davCard ? t('mail.setup.titleCals')
    : davCard && !davCal ? t('mail.setup.titleContacts')
    : t('mail.setup.titleDav');
  const failed = step === 'result' && !!created && (result === 'auth' || result === 'offline' || result === 'cert');
  const davResult = useAccountResult(createdDav);
  const close = () => { if (step === 'result' && pickSave.current) pickSave.current(); onClose(); };
  return (
    <Sheet handsDeny="never">
      <Text style={{ fontSize: 17, fontWeight: 700, color: th.text }}>{title}</Text>
      {step === 'who' && (
        <View style={{ gap: 8 }}>
          <Segmented options={[['mail', t('mail.setup.kindMail')], ['dav', t('mail.setup.kindDav')]]} value={kind} onChange={setKind} />
          {kind === 'dav' && (
            <Field label={t('mail.setup.davService')}>
              <Segmented small options={DAV_PRESETS.map((p) => [p.id, p.id === 'other' ? t('mail.setup.davOther') : p.name])} value={preset} onChange={(v) => { setPreset(v); setErr(''); }} />
            </Field>
          )}
          {!davBlocked && <Field label={t('mail.setup.name')}><TextInput value={name} onChange={setName} placeholder={kind === 'dav' ? (pre.id === 'other' ? t('mail.setup.davNamePh') : `${pre.name} — ${t('mail.setup.calContacts')}`) : t('mail.setup.namePh')} autoFocus /></Field>}
          {kind === 'mail' ? (
            <Field label={t('mail.setup.email')}><TextInput spellCheck={false} value={email} onChange={setEmail} placeholder={t('mail.setup.emailPh')} onSubmit={next} /></Field>
          ) : <DavFields dav={dav} setDav={setDav} preset={preset} />}
          {msFirst ? (
            <View style={{ padding: 10, borderRadius: 8, backgroundColor: th.control, gap: 6 }}>
              <Text style={{ fontSize: 12, color: th.text }}>{tm('lead', { provider: typed.name })}</Text>
              <Text style={{ fontSize: 11, color: th.textDim }}>{tm('work')}</Text>
              <Checkbox checked={msGraph} onChange={setMsGraph} label={t('mail.ms.setupGraph', { name: 'Microsoft' })} />
              <View style={{ flexDirection: 'row', gap: 8, flexWrap: 'wrap' }}>
                <Button plain label={tm('usePassword')} onClick={() => setMode('password')} />
              </View>
            </View>
          ) : null}
          {kind === 'mail' && typed?.guide && !msFirst ? <ProviderGuide id={typed.guide} lead={t('mail.guide.lead', { name: typed.name })} /> : null}
          {msOffered && !msFirst ? <Button plain label={tm('useSignIn')} onClick={() => setMode('oauth')} /> : null}
          {kind === 'mail' && typed && !typed.known && microsoftOn() ? (
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
              <Text style={{ flex: 1, fontSize: 11, color: th.textDim }}>{tm('m365')}</Text>
              <Button small handsDeny label={tm('signIn')} onClick={signInMs} />
            </View>
          ) : null}
          {kind === 'mail' && typed && !typed.known && microsoftOn() ? (
            <Checkbox checked={msGraph} onChange={setMsGraph} label={t('mail.ms.setupGraph', { name: 'Microsoft' })} />
          ) : null}
          {!davBlocked && !msFirst && <Field label={kind === 'dav' && pre.id !== 'other' ? t('mail.setup.appSpecificPassword') : t('mail.setup.password')}><PasswordField field={pw} onSubmit={next} /></Field>}
          {!davBlocked && !msFirst && <Text style={{ fontSize: 11, color: th.textDim }}>{t('mail.setup.keyringNote')}</Text>}
        </View>
      )}
      {step === 'servers' && cfg && (
        <ScrollView style={{ maxHeight: 420 }}>
          <View style={{ gap: 10 }}>
            {cfg.known && (
              <View style={{ padding: 10, borderRadius: 8, backgroundColor: th.control, gap: 4 }}>
                <Text style={{ fontSize: 13, fontWeight: 600, color: th.text }}>{t('mail.setup.found', { name: cfg.name })}</Text>
                <Text style={{ fontSize: 12, color: th.textDim }}>{t('mail.setup.appPassword', { name: cfg.name })}</Text>
              </View>
            )}
            {cfg.oauth && !OAUTH_PROVIDERS[cfg.oauth]?.enabled && (
              <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
                <Button label={t('mail.setup.oauth', { name: cfg.name })} disabled onClick={() => {}} />
                <Text style={{ flex: 1, fontSize: 11, color: th.textDim }}>{t('mail.setup.oauthNeedsId')}</Text>
              </View>
            )}
            {(cfg.caldav || cfg.carddav) && cfg.davNote === 'oauth' && (
              <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
                <Toggle on={false} onChange={setWithDav} />
                <Text style={{ flex: 1, fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.setup.davOauth', { name: cfg.name })}</Text>
              </View>
            )}
            {/* #241: Mail, Calendars and Contacts, each on its own; which calendars comes once they are found */}
            {(cfg.caldav || cfg.carddav) && cfg.davNote !== 'oauth' && (
              <View style={{ padding: 10, borderRadius: 8, backgroundColor: th.control, gap: 8 }}>
                <Text style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{t('mail.setup.servicesLead', { name: cfg.name })}</Text>
                <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 16 }}>
                  {[['mail', 'syncMail', true], ['cal', 'syncCalendars', !!cfg.caldav], ['card', 'syncContacts', !!cfg.carddav]].filter((x) => x[2]).map(([k, label]) => (
                    <View key={k} style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
                      <Toggle small on={svc[k]} onChange={(v) => setSvc({ ...svc, [k]: v })} />
                      <Text style={{ fontSize: 12, color: th.text }}>{t(`mail.setup.${label}`)}</Text>
                    </View>
                  ))}
                </View>
                {svc.cal && cfg.caldav ? <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.setup.calsLater')}</Text> : null}
              </View>
            )}
            {svc.mail || !(cfg.caldav || cfg.carddav) || cfg.davNote === 'oauth' ? (
              <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
                <Toggle on={manual} onChange={setManual} />
                <Text style={{ fontSize: 12, color: th.text }}>{t('mail.setup.manual')}</Text>
              </View>
            ) : null}
            {manual && (svc.mail || !(cfg.caldav || cfg.carddav) || cfg.davNote === 'oauth') && (
              <>
                <Field label={t('mail.setup.user')}><TextInput spellCheck={false} value={cfg.user} onChange={(user) => setCfg({ ...cfg, user })} /></Field>
                <ServerFields label={t('mail.setup.incoming')} value={cfg.imap} onChange={(imap) => setCfg({ ...cfg, imap })} />
                <ServerFields label={t('mail.setup.outgoing')} value={cfg.smtp} onChange={(smtp) => setCfg({ ...cfg, smtp })} />
              </>
            )}
          </View>
        </ScrollView>
      )}
      {step === 'signin' && created && (
        <SignInProgress acct={created} onDone={() => setStep('result')} onUsePassword={() => leaveSignIn(true)} />
      )}
      {step === 'result' && (
        <View style={{ gap: 8, paddingVertical: 6 }}>
          <Text style={{ fontSize: 14, color: result === 'ok' ? '#30d158' : result === 'working' ? th.text : '#ff453a' }}>
            {t(`mail.setup.result.${result === 'ok' && (kind === 'dav' || mailAccounts.get(created)?.kind === 'dav') ? 'okDav' : result || 'working'}`)}
          </Text>
          {result === 'auth' && !isOauthAccount(mailAccounts.get(created)) && <Text style={{ fontSize: 12, color: th.textDim }}>{t('mail.setup.authHelp')}</Text>}
          {result === 'auth' && isOauthAccount(mailAccounts.get(created)) && <OauthError error={oauthIssue || 'signin'} />}
          {(result === 'offline' || result === 'cert') && resultError ? <Text style={{ fontSize: 12, color: th.textDim }}>{resultError}</Text> : null}
          {failed && <Text style={{ fontSize: 12, color: th.textDim }}>{t('mail.setup.editHelp')}</Text>}
          {created && keyringError ? <Text style={{ fontSize: 12, color: '#ff9f0a' }}>{keyringNote(keyringError)}</Text> : null}
          {/* #241: the calendars found, to choose which sync; saved when the sheet closes */}
          {createdDav && !failed && davResult !== 'auth' && davResult !== 'cert' && davResult !== 'offline'
            ? <CalendarPicker acct={createdDav} maxHeight={180} registerSave={(fn) => { pickSave.current = fn; }} /> : null}
        </View>
      )}
      {err ? <Text style={{ fontSize: 12, color: '#ff453a' }}>{err}</Text> : null}
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8, marginTop: 4 }}>
        {step === 'result' && created && result !== 'ok' ? <Button label={t('mail.setup.removeAccount')} onClick={async () => { await discard(); onClose(); }} /> : null}
        {step === 'signin'
          ? <Button label={t('mail.cancel')} onClick={() => leaveSignIn(false)} />
          : <Button primary={step === 'result' && result === 'ok'} label={step === 'result' ? (createdDav && result === 'ok' ? t('mail.cals.done') : t('mail.close')) : t('mail.cancel')} onClick={close} />}
        {failed ? <Button primary label={t('mail.setup.edit')} onClick={edit} /> : null}
        {step === 'who' && msFirst && <Button primary handsDeny label={tm('signIn')} onClick={signInMs} />}
        {step === 'who' && !msFirst && <Button primary disabled={davBlocked} label={kind === 'dav' ? t('mail.setup.add') : t('mail.setup.next')} onClick={next} />}
        {step === 'servers' && <Button primary label={t('mail.setup.add')} onClick={save} />}
      </View>
    </Sheet>
  );
}

// A certificate that did not verify: shown as is, never accepted without the user saying so.
export function CertDialog({ cert, onClose }) {
  const th = useTheme();
  const row = (k, v) => (
    <View style={{ flexDirection: 'row', gap: 8 }}>
      <Text style={{ width: 110, fontSize: 11, color: th.textDim, textAlign: 'end' }}>{k}</Text>
      <Text style={{ flex: 1, fontSize: 11, color: th.text, fontFamily: 'monospace' }}>{v}</Text>
    </View>
  );
  return (
    <Sheet width={520} handsDeny="never">
      <Text style={{ fontSize: 16, fontWeight: 700, color: '#ff453a' }}>{t('mail.cert.title')}</Text>
      <Text style={{ fontSize: 13, color: th.text }}>{t('mail.cert.body', { host: `${cert.host}:${cert.port}` })}</Text>
      <View style={{ padding: 10, borderRadius: 8, backgroundColor: th.control, gap: 3 }}>
        {row(t('mail.cert.reason'), cert.reason)}
        {row(t('mail.cert.subject'), cert.subject)}
        {row(t('mail.cert.issuer'), cert.issuer)}
        {cert.notAfter ? row(t('mail.cert.expires'), cert.notAfter) : null}
        {row('SHA-256', cert.sha256)}
      </View>
      <Text style={{ fontSize: 12, color: th.textDim }}>{t('mail.cert.advice')}</Text>
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.cancel')} onClick={onClose} />
        <Button label={t('mail.cert.trust')} onClick={() => { mailAccounts.trustCertificate(cert.acct, cert.smtp ? 'smtp' : mailAccounts.get(cert.acct)?.kind === 'dav' ? 'dav' : 'imap', cert.sha256); onClose(); }} />
      </View>
    </Sheet>
  );
}

export function PasswordPrompt({ acct, onClose }) {
  const th = useTheme();
  const pw = usePassword({ plain: !mailSecretOk() });      // a secret field in Mail's own process (see AccountSetup)
  const [busy, setBusy] = useState(false);
  const [notSaved, setNotSaved] = useState(null);     // the keyring did not keep it: say so instead of closing
  const a = mailAccounts.get(acct);
  const go = async () => {
    setBusy(true);
    // the account's provider by its address (Gmail: the pasted spaces go away, as when it was added)
    const known = a?.kind === 'mail' ? autoconfig(a.email || '') : null;
    const guide = known?.known ? known.guide : null;
    try {
      const trouble = await mailAccounts.setPassword(acct, pw.native ? { handle: pw.take(), strip: stripsSpaces(guide) } : cleanAppPassword(guide, pw.text));
      pw.clear();
      if (trouble) { setBusy(false); setNotSaved(trouble); } else onClose();
    } catch (e) { setBusy(false); pw.clear(); }
  };
  if (notSaved) {
    return (
      <Sheet handsDeny="never">
        <Text style={{ fontSize: 16, fontWeight: 700, color: th.text }}>{t('mail.password.title')}</Text>
        <Text style={{ fontSize: 13, color: th.textDim }}>{keyringNote(notSaved)}</Text>
        <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
          <Button primary label={t('mail.close')} onClick={onClose} />
        </View>
      </Sheet>
    );
  }
  return (
    <Sheet handsDeny="never">
      <Text style={{ fontSize: 16, fontWeight: 700, color: th.text }}>{t('mail.password.title')}</Text>
      <Text style={{ fontSize: 13, color: th.textDim }}>{t('mail.password.body', { user: a?.user || acct })}</Text>
      <PasswordField field={pw} autoFocus onSubmit={go} onCancel={onClose} />
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.cancel')} onClick={onClose} />
        <Button primary label={busy ? t('mail.working') : t('mail.password.save')} onClick={go} />
      </View>
    </Sheet>
  );
}

// The accounts: mail, and calendars and contacts (CalDAV/CardDAV). Calendar and Contacts open it on
// one of theirs (openMailAccounts), `confirm` straight on the question to remove it.
// A Microsoft sign-in account asks the person to sign in again (revoked, expired, a password change at Microsoft):
// one button, the browser does the rest.
export function SignInAgain({ acct, onClose }) {
  const th = useTheme();
  const a = mailAccounts.get(acct);
  const [started, setStarted] = useState(false);
  const [done, setDone] = useState(false);
  const go = () => { setStarted(true); mailAccounts.signIn(acct, tm('page')); };
  return (
    <Sheet handsDeny="never">
      <Text style={{ fontSize: 16, fontWeight: 700, color: th.text }}>{tm('againTitle', { email: a?.email || acct })}</Text>
      {!started && <Text style={{ fontSize: 13, color: th.textDim }}>{tm('againBody')}</Text>}
      {started && !done && <SignInProgress acct={acct} onDone={() => setDone(true)} />}
      {done && <Text style={{ fontSize: 13, color: '#30d158' }}>{tm('signedInNow')}</Text>}
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={done ? t('mail.close') : t('mail.cancel')} onClick={() => { if (started && !done) mailAccounts.cancelSignIn(acct); onClose(); }} />
        {!started && <Button primary handsDeny label={tm('signIn')} onClick={go} />}
      </View>
    </Sheet>
  );
}

// what a calendars-and-contacts account syncs, under its name in the accounts list
const davSummary = (x) => [x.cal !== false ? t('mail.setup.syncCalendars') : '', x.card !== false ? t('mail.setup.syncContacts') : ''].filter(Boolean).join(' · ');

export function AccountsPanel({ onClose, onAdd, onPassword, onSignIn, initial = null, confirm: confirm0 = false }) {
  const th = useTheme();
  const st = useStore(mailStatus);
  const [list, setList] = useState(mailAccounts.list());
  const [sel, setSel] = useState(list.some((x) => x.id === initial) ? initial : list[0]?.id || null);
  const a = list.find((x) => x.id === sel);
  const [label, setLabel] = useState('');
  const [confirm, setConfirm] = useState(confirm0 && !!a);
  const [confirmId, setConfirmId] = useState(null);     // #241: the linked account a Services switch asks to remove
  const [busy, setBusy] = useState(false);
  const names = accountNames(list);
  // the label field shows the person's own name for it, empty while it is only the address or a preset's name
  const ownLabel = (x) => (x && x.name && names.get(x.id) === String(x.name).trim() && x.name.trim() !== (x.email || x.user || '').trim() ? x.name.trim() : '');
  useEffect(() => { setLabel(ownLabel(a)); }, [sel]);
  const refresh = () => setList(mailAccounts.list());
  // the name in the sidebar (empty: its address) and the color of its dot; display fields only (brokermail.c)
  const saveLabel = () => { if (!a) return; mailAccounts.update(a.id, { name: label.trim() || (a.kind === 'dav' ? a.name : a.email || a.user || a.name) }); refresh(); };
  const setColor = (c) => { if (!a) return; mailAccounts.update(a.id, { color: c }); refresh(); };
  const cfg = mailConfig.get();
  // Removing: the account leaves the file, its password leaves the keyring, and lord-maild deletes
  // what it had downloaded (mail, calendars, contacts). Nothing is deleted on the server.
  const target = confirmId ? list.find((x) => x.id === confirmId) : a;
  const remove = async () => {
    setBusy(true);
    await mailAccounts.remove(target.id).catch(() => {});
    const l = mailAccounts.list();
    setList(l); setSel(l.some((x) => x.id === sel) ? sel : l[0]?.id || null); setConfirm(false); setConfirmId(null); setBusy(false);
  };
  // Escape: Cancel in the question, Close in the list (as in Mail's other sheets); not while an account is being removed
  const back = () => { if (busy) return; if (!(confirm && target) || confirm0) onClose(); else { setConfirm(false); setConfirmId(null); } };
  useKeyboard((e) => { if (e.key === 'Escape') back(); });
  if (confirm && target) {
    return (
      <Sheet width={420} handsDeny="never">
        <Text style={{ fontSize: 16, fontWeight: 700, color: th.text }}>{t('mail.accounts.removeTitle', { name: names.get(target.id) || target.name || target.email || target.user })}</Text>
        <Text style={{ fontSize: 13, color: th.textDim }}>{t(target.kind === 'dav' ? 'mail.accounts.removeBodyDav' : 'mail.accounts.removeBody')}</Text>
        <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8, marginTop: 4 }}>
          <Button label={t('mail.cancel')} onClick={back} />
          <Button destructive disabled={busy} label={busy ? t('mail.working') : t('mail.accounts.removeConfirm')} onClick={async () => { await remove(); if (confirm0) onClose(); }} />
        </View>
      </Sheet>
    );
  }
  return (
    <Sheet width={620} handsDeny="never">
      <Text style={{ fontSize: 17, fontWeight: 700, color: th.text }}>{t('mail.accounts.title')}</Text>
      <View style={{ flexDirection: 'row', gap: 12, height: 440 }}>
        <View style={{ width: 200, gap: 2, backgroundColor: th.sidebarBg, borderRadius: 8, padding: 6 }}>
          <ScrollView style={{ flex: 1 }}>
            {list.map((x) => (
              <View key={x.id} onClick={() => setSel(x.id)} style={{ padding: 6, borderRadius: 6, backgroundColor: x.id === sel ? th.accent : 'transparent' }}>
                <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
                  {accountColor(x) ? <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: accountColor(x) }} /> : null}
                  <Text style={{ flex: 1, fontSize: 13, color: x.id === sel ? '#fff' : th.text, whiteSpace: 'nowrap', overflow: 'hidden' }}>{names.get(x.id) || x.email}</Text>
                </View>
                <Text style={{ fontSize: 11, color: x.id === sel ? '#ffffffcc' : th.textDim }}>{x.kind === 'dav' ? davSummary(x) : x.email}</Text>
              </View>
            ))}
          </ScrollView>
          <Button label={t('mail.accounts.add')} onClick={onAdd} />
        </View>
        <View style={{ flex: 1, gap: 8 }}>
          {a ? (
            <>
              <ScrollView style={{ flex: 1 }}>
              <View style={{ gap: 8, paddingBottom: 4 }}>
              <Text style={{ fontSize: 14, fontWeight: 600, color: th.text }}>{names.get(a.id) || a.email}</Text>
              <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
                <Text style={{ width: 54, fontSize: 12, color: th.textDim }}>{t('mail.accounts.label')}</Text>
                <View style={{ flex: 1 }}><TextInput value={label} onChange={setLabel} onSubmit={saveLabel} onCancel={back} placeholder={a.kind === 'dav' ? a.name : a.email || a.user} /></View>
                <Button small label={t('mail.accounts.saveLabel')} onClick={saveLabel} />
              </View>
              <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
                <Text style={{ width: 54, fontSize: 12, color: th.textDim }}>{t('mail.accounts.color')}</Text>
                <View onClick={() => setColor('')} accessibilityRole="radio" accessibilityLabel={t('mail.accounts.noColor')} accessibilityState={{ checked: !accountColor(a) }}
                  style={{ width: 16, height: 16, borderRadius: 8, borderWidth: accountColor(a) ? 1 : 2, borderColor: accountColor(a) ? th.separator : th.accent, alignItems: 'center', justifyContent: 'center' }}>
                  <Text style={{ fontSize: 10, color: th.textDim }}>✕</Text>
                </View>
                {CATEGORY_COLORS.map((c) => (
                  <View key={c} onClick={() => setColor(c)} accessibilityRole="radio" accessibilityLabel={c} accessibilityState={{ checked: accountColor(a) === c }}
                    style={{ width: 16, height: 16, borderRadius: 8, backgroundColor: c, borderWidth: 2, borderColor: accountColor(a) === c ? th.text : 'transparent' }} />
                ))}
              </View>
              {isOauthAccount(a) ? (
                <>
                  <Text style={{ fontSize: 12, color: th.textDim }}>{`${t('mail.accounts.status')}: ${st.accounts[a.id]?.status === 'auth' ? tm('status') : t(`mail.status.${st.accounts[a.id]?.status || 'idle'}`)}`}</Text>
                  <Text style={{ fontSize: 12, color: th.text }}>{tm('signedIn', { email: a.email || a.user })}</Text>
                  {st.accounts[a.id]?.status === 'auth' || st.oauthIssue[a.id] ? <OauthError error={st.oauthIssue[a.id] || 'signin'} /> : null}
                </>
              ) : <Text style={{ fontSize: 12, color: th.textDim }}>{`${t('mail.accounts.status')}: ${t(`mail.status.${st.accounts[a.id]?.status || 'idle'}`)} ${st.accounts[a.id]?.error ? `· ${st.accounts[a.id].error}` : ''}`}</Text>}
              {a.kind === 'dav' && (
                <>
                  <Text style={{ fontSize: 12, color: th.textDim }}>{`${a.user} · ${a.url}`}</Text>
                  {a.carddav ? <Text style={{ fontSize: 12, color: th.textDim }}>{a.carddav}</Text> : null}
                </>
              )}
              {/* #241: Mail, Calendar and Contacts apart, and which calendars sync */}
              <ServicesBox a={a} onRemove={(id) => { setConfirmId(id); setConfirm(true); }} onChanged={refresh} />
              {a.kind === 'dav' && a.cal !== false ? <CalendarPicker key={a.id} acct={a.id} maxHeight={150} /> : null}
              {a.kind === 'mail' && (
                <>
                  <Text style={{ fontSize: 12, color: th.textDim }}>{`IMAP ${a.imap?.host}:${a.imap?.port} · SMTP ${a.smtp?.host}:${a.smtp?.port}`}</Text>
                  {/* signatures live in Settings → Signatures since Mail stage 2 (several per account; store.js) */}
                  <View style={{ flexDirection: 'row', marginTop: 6 }}><Button label={t('mail.sig.edit')} onClick={() => wm.open('mail', { new: true, args: { settings: 'signatures' } })} /></View>
                </>
              )}
              </View>
              </ScrollView>
              <View style={{ flexDirection: 'row', gap: 8 }}>
                {isOauthAccount(a)
                  ? <Button handsDeny label={tm('signInAgain')} onClick={() => (onSignIn ? onSignIn(a.id) : null)} />
                  : <Button label={t('mail.accounts.password')} onClick={() => onPassword(a.id)} />}
                <Button label={t('mail.accounts.remove')} onClick={() => setConfirm(true)} />
              </View>
            </>
          ) : <Text style={{ fontSize: 13, color: th.textDim }}>{t('mail.accounts.none')}</Text>}
        </View>
      </View>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
        <Toggle on={cfg.notify ?? true} onChange={(v) => { mailConfig.save({ ...mailConfig.get(), notify: v }); refresh(); }} />
        <Text style={{ flex: 1, fontSize: 12, color: th.text }}>{t('mail.accounts.notify')}</Text>
        <Button label={t('mail.close')} onClick={onClose} />
      </View>
    </Sheet>
  );
}
