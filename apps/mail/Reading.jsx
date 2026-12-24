// Reading.jsx — the reading pane's parts: a message (its header, the scam warning, the remote-images and deceptive-links banners, an
// invitation, the attachments, the body as our own views), the other messages of its conversation, and the sheet a
// link opens (there is no web engine in Mail; the address is shown and can be copied).
import { View, Text, useTheme, Button, t, wm, fs, monthName, formatDate, formatTime, textDirection, mailRequest, isolatedPim, saveFile, clipboard, DenyView } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { HtmlView, TextView } from './HtmlView.jsx';
import { Sheet } from './Setup.jsx';
import { listDate, fullDate, addrShort, formatSize, openPath, revealPath, safeName } from './util.js';
import { banner as safetyBanner, blocks as safetyBlocks, trackerNote, signedState, verifiedText } from './safetymodel.js';
import { MessageAlma, langName } from './Alma.jsx';
import { WhenChip, AddWhenSheet, MeetingPrepSheet } from './AlmaPanel.jsx';
import { useMailAlma } from './almastore.js';
import { findOwnCopy } from './almamodel.js';
import { UnsubscribeLine, ReadAloud } from './Care.jsx';

function Banner({ color, children }) {
  return <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, padding: 8, paddingHorizontal: 12, borderRadius: 8, backgroundColor: color }}>{children}</View>;
}

function Invite({ msg }) {
  const th = useTheme();
  const [inv, setInv] = useState(null);
  const [done, setDone] = useState('');
  const [busy, setBusy] = useState(false);
  const [prep, setPrep] = useState(false);
  useEffect(() => {
    let live = true;
    setInv(null); setDone('');
    mailRequest('invite', { acct: msg.acct, folder: msg.folder, uid: msg.uid }).then((r) => { if (live) setInv(r); }).catch(() => {});
    return () => { live = false; };
  }, [msg.uid, msg.folder]);
  if (!inv) return null;
  const ev = inv.event;
  const when = ev.allDay ? formatDate(new Date(ev.start), 'long') : `${fullDate(ev.start)} – ${formatTime(new Date(ev.end))}`;
  const answer = async (ps) => {
    setBusy(true);
    try { await mailRequest('invite-respond', { acct: msg.acct, folder: msg.folder, uid: msg.uid, partstat: ps }); setDone(ps); } catch (e) { setDone(`error:${e.message}`); }
    setBusy(false);
  };
  const status = done || inv.myStatus || '';
  const isReply = inv.method === 'REPLY', isCancel = inv.method === 'CANCEL';
  return (
    <View style={{ padding: 12, borderRadius: 10, backgroundColor: th.control, gap: 6 }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
        <View style={{ width: 44, height: 48, borderRadius: 8, backgroundColor: '#fff', overflow: 'hidden', alignItems: 'center' }}>
          <View style={{ height: 14, alignSelf: 'stretch', backgroundColor: '#ff453a', alignItems: 'center', justifyContent: 'center' }}>
            <Text style={{ fontSize: 9, color: '#fff', fontWeight: 700 }}>{monthName(new Date(ev.start).getMonth(), true).toUpperCase()}</Text>
          </View>
          <Text style={{ fontSize: 20, fontWeight: 700, color: '#222' }}>{String(new Date(ev.start).getDate())}</Text>
        </View>
        <View style={{ flex: 1, gap: 2 }}>
          <Text style={{ fontSize: 14, fontWeight: 600, color: th.text }}>{ev.title || t('mail.invite.untitled')}</Text>
          <Text style={{ fontSize: 12, color: th.textDim }}>{when}</Text>
          {ev.loc ? <Text style={{ fontSize: 12, color: th.textDim }}>{ev.loc}</Text> : null}
          {ev.org ? <Text style={{ fontSize: 12, color: th.textDim }}>{t('mail.invite.organizer', { name: ev.org.name || ev.org.email })}</Text> : null}
        </View>
      </View>
      {isReply ? <Text style={{ fontSize: 12, color: th.textDim }}>{t('mail.invite.reply')}</Text>
        : isCancel ? <Text style={{ fontSize: 12, color: '#ff453a' }}>{t('mail.invite.cancelled')}</Text>
          : (
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
              <Button primary={status !== 'ACCEPTED'} label={status === 'ACCEPTED' ? `✓ ${t('mail.invite.accepted')}` : t('mail.invite.accept')} disabled={busy} onClick={() => answer('ACCEPTED')} />
              <Button label={status === 'TENTATIVE' ? `✓ ${t('mail.invite.maybe')}` : t('mail.invite.maybe')} disabled={busy} onClick={() => answer('TENTATIVE')} />
              <Button destructive label={status === 'DECLINED' ? `✓ ${t('mail.invite.declined')}` : t('mail.invite.decline')} disabled={busy} onClick={() => answer('DECLINED')} />
              {inv.inCalendar || done === 'ACCEPTED' || done === 'TENTATIVE' ? <Text onClick={() => wm.open('calendar', { args: { at: ev.start, uid: ev.uid, nonce: Date.now() } })} style={{ fontSize: 12, color: th.accent }}>{t('mail.invite.show')}</Text> : null}
            </View>
          )}
      {done.startsWith('error:') ? <Text style={{ fontSize: 12, color: '#ff453a' }}>{done.slice(6)}</Text> : null}
      {!isCancel ? <Text onClick={() => setPrep(true)} style={{ fontSize: 12, color: th.accent, textAlign: 'start' }}>{`✦ ${t('mail.alma.prep')}`}</Text> : null}
      {prep ? <MeetingPrepSheet event={ev} onClose={() => setPrep(false)} /> : null}
    </View>
  );
}

function Attachments({ msg, blocked }) {
  const th = useTheme();
  const [busy, setBusy] = useState(null);
  const atts = (msg.atts || []).filter((a) => !(a.inline && a.cid && msg.html));
  if (!atts.length) return null;
  const rel = async (a) => (await mailRequest('attachment', { acct: msg.acct, folder: msg.folder, uid: msg.uid, idx: a.idx })).path;
  const fetch = async (a) => `${lord.mail.cacheDir()}/${await rel(a)}`;
  const open = async (a) => {
    setBusy(a.idx);
    // in its own process Mail cannot open files: lord-server checks the cached attachment and the
    // session opens it with the user's apps
    try { if (isolatedPim()) lord.mail.openAttachment(await rel(a), a.name); else openPath(await fetch(a), a.name); } catch (e) { /* shown in the row */ }
    setBusy(null);
  };
  const save = async (a) => {
    setBusy(a.idx);
    if (isolatedPim()) {
      // a read-only fd of the cached attachment, then the system's save dialog
      try {
        const fd = lord.mail.attachmentFd(await rel(a));
        if (fd >= 0) { const data = lord.broker.fdRead(fd); lord.broker.fdClose(fd); await saveFile(safeName(a.name), data); }
      } catch (e) { /* cancelled or restricted */ }
      setBusy(null);
      return;
    }
    try {
      const p = await fetch(a);
      const dir = ['Descargas', 'Downloads', 'Transferências'].map((d) => `${fs.home()}/${d}`).find((d) => { try { return fs.stat(d); } catch (e) { return false; } }) || fs.home();
      const name = safeName(a.name);
      let dst = `${dir}/${name}`;
      for (let k = 2; k < 100; k++) { let ex = false; try { ex = !!fs.stat(dst); } catch (e) { ex = false; } if (!ex) break; dst = `${dir}/${name.replace(/(\.[^.]*)?$/, ` (${k})$1`)}`; }
      if (fs.parent(dst) !== dir) return;              /* never outside the downloads folder */
      fs.copy(p, dst);
      setTimeout(() => revealPath(dst), 300);
    } catch (e) { /* ignore */ }
    setBusy(null);
  };
  return (
    <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 8 }}>
      {atts.map((a) => (
        <View key={a.idx} style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingVertical: 6, paddingHorizontal: 8, borderRadius: 8, backgroundColor: th.control,
          border: `1px solid ${th.separator}`, maxWidth: 360, flexShrink: 1, minWidth: 0 }}>
          <DocGlyph name={a.name} type={a.type} />
          <View style={{ flex: 1, minWidth: 40 }}>
            <Text onClick={() => { if (!blocked) open(a); }} style={{ fontSize: 12, fontWeight: 500, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden' }}>{safeName(a.name)}</Text>
            <Text style={{ fontSize: 11, color: th.textDim }}>{busy === a.idx ? t('mail.working') : formatSize(a.size)}</Text>
          </View>
          <Button small plain label={t('mail.att.open')} disabled={blocked} onClick={() => open(a)} />
          <Button small plain label={t('mail.att.save')} disabled={blocked} onClick={() => save(a)} />
        </View>
      ))}
    </View>
  );
}

// A document page with its extension on a colored band (instead of the color emoji).
function DocGlyph({ name, type }) {
  const ext = (/\.([a-z0-9]{1,4})$/i.exec(name || '') || [])[1] || '';
  const color = /pdf/.test(type) ? '#e5483f' : /^image/.test(type) ? '#30a46c' : /calendar|ics/.test(`${type}${name}`) ? '#f2463d' : /zip|compress/.test(type) ? '#8e8e93' : '#2f7cf6';
  return (
    <View style={{ width: 24, height: 30, borderRadius: 3, backgroundColor: '#ffffff', border: '1px solid rgba(0,0,0,0.15)', justifyContent: 'flex-end', overflow: 'hidden' }}>
      <View style={{ height: 11, backgroundColor: color, alignItems: 'center', justifyContent: 'center' }}>
        <Text style={{ fontSize: 7, fontWeight: 700, color: '#fff' }}>{ext.toUpperCase()}</Text>
      </View>
    </View>
  );
}

// The scam warning: why, and what the person can do. While it is "danger" and not shown anyway, the message's links
// and attachments are blocked (safetymodel.js).
function SafetyBanner({ warn, onSafety, msg }) {
  const th = useTheme();
  const danger = warn.level === 'danger';
  return (
    <View style={{ gap: 6, padding: 10, paddingHorizontal: 12, borderRadius: 8, backgroundColor: danger ? '#ff453a26' : '#ff9f0a33', border: `1px solid ${danger ? '#ff453a88' : '#ff9f0a88'}` }}>
      <Text style={{ fontSize: 13, fontWeight: 600, color: th.text }}>{`⚠ ${t(danger ? 'mail.safety.dangerTitle' : 'mail.safety.cautionTitle')}`}</Text>
      {warn.reasons.map((r) => (
        <Text key={r.code} style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{`• ${t(`mail.safety.r.${r.code}`, r.params)}`}</Text>
      ))}
      {danger && !warn.shown ? <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.safety.blockedHint')}</Text> : null}
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 8 }}>
        <Button small destructive label={t('mail.safety.junkBlock')} onClick={() => onSafety?.junkBlock(msg)} />
        <Button small label={t('mail.safety.report')} onClick={() => onSafety?.report(msg)} />
        {danger && !warn.shown ? <Button small plain label={t('mail.safety.show')} onClick={() => onSafety?.show(msg)} /> : null}
      </View>
    </View>
  );
}

// A signed message's badge (docs/MAIL.md "Signatures"): lord-mailsig checks it when the message opens, in its sandbox.
function SignedBadge({ msg, onResult }) {
  const th = useTheme();
  const [res, setRes] = useState(null);
  const [more, setMore] = useState(false);
  useEffect(() => {
    let live = true;
    setRes(null); setMore(false);
    if (msg.sig) mailRequest('sig-verify', { acct: msg.acct, folder: msg.folder, uid: msg.uid }).then((r) => { if (live) { const v = { ...(r.sig || { status: 'error' }), body: r.body }; setRes(v); onResult?.(v); } }).catch(() => { if (live) setRes({ status: 'error' }); });
    return () => { live = false; };
  }, [msg.uid, msg.folder, msg.acct]);
  if (!msg.sig) return null;
  const st = signedState(msg, res);
  const color = { ok: '#30a46c', warn: '#ff9f0a', bad: '#ff453a', dim: th.textDim }[st.tone];
  const text = `${st.tone === 'ok' ? '✓ ' : st.tone === 'warn' || st.tone === 'bad' ? '⚠ ' : ''}${t(st.key, st.params)}`;
  return (
    <View style={{ gap: 2 }}>
      <Text onClick={() => setMore((v) => !v)} style={{ fontSize: 12, color, textAlign: 'start' }}>{text}</Text>
      {more && res?.id ? <Text style={{ fontSize: 11, color: th.textDim, fontFamily: 'monospace', textAlign: 'start' }}>{t('mail.signed.fingerprint', { id: res.id.toUpperCase().replace(/(.{4})/g, '$1 ').trim() })}</Text> : null}
    </View>
  );
}

// the reason of a failed Decrypt or Send (lord-maild answers "decrypt"/"crypto" with lord-mailpriv's or the vault's reason)
export function cryptoError(e) {
  const r = e && (e.code === 'decrypt' || e.code === 'crypto') ? e.message : e?.code || e?.message || '';
  if (r === 'vault-unreadable') return t('passwords.unlock.unreadable');      // there is one: not "no key"
  const known = ['no-key', 'key-lost', 'locked', 'no-vault', 'not-for-me', 'bad-mdc', 'no-mdc', 'malformed', 'unsupported', 'recipient-key', 'no-grant', 'hands', 'no-signing-key', 'bcc-smime'];
  return known.includes(r) ? t(`mail.crypto.err.${r}`) : t('mail.crypto.err.other', { code: String(r || '?') });
}

// An encrypted message (docs/MAIL-SIGN-ENCRYPT.md): Decrypt is the person's own action; lord-mailpriv decrypts it with the
// account's key from Passwords and Mail shows it like any other, from memory only. A decrypted one says so, and what its
// inline signature was.
function EncryptedBanner({ msg, onReplace }) {
  const th = useTheme();
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState('');
  useEffect(() => { setBusy(false); setErr(''); }, [msg.uid, msg.folder, msg.acct]);
  if (msg.decrypted) {
    const proto = msg.decrypted.kind === 'smime' ? 'S/MIME' : 'OpenPGP';
    const d = msg.decrypted;
    /* the signature inside covers the whole decrypted text, and is valid only for the From address (safetymodel.js) */
    const st = d.sig && d.sig !== 'none'
      ? signedState({ ...msg, sig: { kind: d.kind, whole: true } }, { status: d.sig, email: d.email, id: d.who }) : null;
    const color = st ? { ok: '#30a46c', warn: '#ff9f0a', bad: '#ff453a', dim: th.textDim }[st.tone] : th.textDim;
    return (
      <View style={{ gap: 2 }}>
        <Text style={{ fontSize: 12, color: '#30a46c', textAlign: 'start' }}>{`🔒 ${t('mail.crypto.decrypted', { proto })}`}</Text>
        {st ? <Text style={{ fontSize: 12, color, textAlign: 'start' }}>{`${st.tone === 'ok' ? '✓ ' : st.tone === 'warn' || st.tone === 'bad' ? '⚠ ' : ''}${t(st.key, st.params)}`}</Text> : null}
        {st && d.who ? <Text style={{ fontSize: 11, color: th.textDim, fontFamily: 'monospace', textAlign: 'start' }}>{t('mail.signed.fingerprint', { id: d.who.toUpperCase().replace(/(.{4})/g, '$1 ').trim() })}</Text> : null}
      </View>
    );
  }
  if (!msg.encrypted) return null;
  const proto = msg.encrypted === 'smime' ? 'S/MIME' : 'OpenPGP';
  const go = () => {
    setBusy(true); setErr('');
    mailRequest('decrypt', { acct: msg.acct, folder: msg.folder, uid: msg.uid })
      .then((r) => { setBusy(false); onReplace?.(r); })
      .catch((e) => { setBusy(false); setErr(cryptoError(e)); });
  };
  return (
    <View style={{ gap: 6, padding: 10, paddingHorizontal: 12, borderRadius: 8, backgroundColor: th.control }}>
      <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{`🔒 ${t('mail.crypto.encrypted', { proto })}`}</Text>
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.crypto.encryptedHint')}</Text>
      {err ? <Text style={{ fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{err}</Text> : null}
      <DenyView handsDeny handsSurface="mail:decrypt" style={{ flexDirection: 'row' }}>
        <Button small primary disabled={busy} label={busy ? t('mail.crypto.decrypting') : t('mail.crypto.decrypt')} onClick={go} />
      </DenyView>
    </View>
  );
}

// The person's own-language copy of a reply Alma translated (kept on this computer, never sent)
function OwnCopy({ copy }) {
  const th = useTheme();
  const [open, setOpen] = useState(false);
  return (
    <View style={{ gap: 4 }}>
      <Text onClick={() => setOpen(!open)} style={{ fontSize: 12, color: th.accent, textAlign: 'start' }}>{`✦ ${t(open ? 'mail.alma.ownHide' : 'mail.alma.ownShow', { lang: langName(copy.lang) })}`}</Text>
      {open ? <View style={{ padding: 10, borderRadius: 8, backgroundColor: th.control }}><Text style={{ fontSize: 13, lineHeight: 19, color: th.text, textAlign: 'start', whiteSpace: 'pre-wrap' }}>{copy.text}</Text></View> : null}
    </View>
  );
}

export function MessageView({ msg, width, onLink, cfg, onTrustSender, onSafety, collapsed, onExpand, onReplace, thread, onReply }) {
  const th = useTheme();
  const almaPrefs = useMailAlma();
  const [translated, setTranslated] = useState(null);     // Alma's translation shown instead of the original
  const [when, setWhen] = useState(null);                 // a date found in it, offered for Calendar or Tasks
  useEffect(() => { setTranslated(null); setWhen(null); }, [msg.uid, msg.folder, msg.acct]);
  const own = findOwnCopy(almaPrefs.own, msg);
  const [remote, setRemote] = useState(false);
  const sender = msg.from?.[0]?.email?.toLowerCase() || '';
  const trusted = (cfg.trustedSenders || []).includes(sender);
  useEffect(() => { setRemote(false); }, [msg.uid, msg.folder]);
  const showRemote = remote || trusted;
  // the grant has to exist before the images ask for their hosts (children's effects run first)
  const granted = useRef('');
  const gkey = `${msg.acct}|${msg.folder}|${msg.uid}`;
  if (showRemote && msg.html?.remote?.length && granted.current !== gkey) { lord.mail.allowImages(msg.html.remote); granted.current = gkey; }
  const from = msg.from?.[0] || {};
  const nRemote = msg.html?.stats?.remote || 0, nTrackers = msg.html?.stats?.trackers || 0;
  const warns = (msg.html?.links || []).filter((l) => l.w);
  const warn = safetyBanner(cfg, msg);
  const blocked = safetyBlocks(cfg, msg);
  const tracks = trackerNote(msg);
  const link = (l) => onLink(blocked ? { ...l, blocked: true } : l);
  // a clearsigned message signed as a whole shows the text exactly as verified (safetymodel.js verifiedText)
  const [sigRes, setSigRes] = useState(null);
  useEffect(() => { setSigRes(null); }, [msg.uid, msg.folder, msg.acct]);
  const shownText = verifiedText(msg, sigRes) ?? msg.text;
  if (collapsed) {
    return (
      <View onClick={onExpand} style={{ paddingVertical: 9, paddingHorizontal: 12, borderRadius: 8, backgroundColor: th.control, flexDirection: 'row', alignItems: 'center', gap: 10 }}>
        <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, whiteSpace: 'nowrap' }}>{from.name || from.email}</Text>
        <Text style={{ flex: 1, fontSize: 12, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', direction: textDirection(msg.text || '') }}>{(msg.text || '').slice(0, 140).replace(/\s+/g, ' ')}</Text>
        <Text style={{ fontSize: 11, color: th.textDim }}>{listDate(msg.date)}</Text>
      </View>
    );
  }
  return (
    <View style={{ gap: 12 }}>
      <View style={{ flexDirection: 'row', gap: 12, alignItems: 'flex-start' }}>
        <View style={{ width: 40, height: 40, borderRadius: 20, background: 'linear-gradient(180deg, #a5a5ad, #85858d)', alignItems: 'center', justifyContent: 'center' }}>
          <Text style={{ fontSize: 16, fontWeight: 600, color: '#fff' }}>{([...(from.name || from.email || '?')][0] || '?').toUpperCase()}</Text>
        </View>
        <View style={{ flex: 1, gap: 2, overflow: 'hidden' }}>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
            <Text style={{ flex: 1, fontSize: 14, fontWeight: 600, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden' }}>{from.name || from.email}</Text>
            {msg.safety?.verified ? <View style={{ paddingHorizontal: 7, height: 18, borderRadius: 9, justifyContent: 'center', backgroundColor: '#30a46c33' }}><Text style={{ fontSize: 11, color: th.text }}>{`✓ ${t('mail.safety.verified')}`}</Text></View> : null}
            {width > 420 ? <Text style={{ fontSize: 11, color: th.textDim, whiteSpace: 'nowrap' }}>{fullDate(msg.date)}</Text> : null}
          </View>
          {from.name ? <Text style={{ fontSize: 12, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden' }}>{from.email}</Text> : null}
          <Text style={{ fontSize: 12, color: th.textDim }}>{`${t('mail.to')}: ${(msg.to || []).map(addrShort).join(', ')}`}</Text>
          {msg.cc?.length ? <Text style={{ fontSize: 12, color: th.textDim }}>{`${t('mail.cc')}: ${msg.cc.map(addrShort).join(', ')}`}</Text> : null}
          {width > 420 ? null : <Text style={{ fontSize: 11, color: th.textDim }}>{fullDate(msg.date)}</Text>}
        </View>
      </View>
      <EncryptedBanner msg={msg} onReplace={onReplace} />
      <SignedBadge msg={msg} onResult={setSigRes} />
      <View style={{ height: 1, backgroundColor: th.separator }} />
      {warn ? <SafetyBanner warn={warn} onSafety={onSafety} msg={msg} /> : null}
      {nRemote > 0 && !showRemote && (
        <Banner color={th.control}>
          <Text style={{ fontSize: 12, color: th.text, flex: 1 }}>{t('mail.images.blocked', { count: nRemote })}{nTrackers ? ` ${t('mail.images.trackers', { count: nTrackers })}` : ''}{tracks.params + tracks.redirects ? ` ${t('mail.trackers.links', { count: tracks.params + tracks.redirects })}` : ''}</Text>
          <Button small label={t('mail.images.load')} onClick={() => setRemote(true)} />
          <Button small plain label={t('mail.images.always')} onClick={() => { onTrustSender(sender); setRemote(true); }} />
        </Banner>
      )}
      {!(nRemote > 0 && !showRemote) && tracks.params + tracks.redirects > 0 ? <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.trackers.links', { count: tracks.params + tracks.redirects })}</Text> : null}
      {warns.length > 0 && (
        <Banner color="#ff9f0a33">
          <Text style={{ fontSize: 12, color: th.text, flex: 1 }}>{`⚠ ${t('mail.links.warning', { count: warns.length })}`}</Text>
        </Banner>
      )}
      {own ? <OwnCopy copy={own} /> : null}
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end' }}><ReadAloud text={translated ? translated.text : shownText || msg.text || ''} /></View>
      <MessageAlma msg={msg} thread={thread} onTranslated={setTranslated} onReply={onReply} />
      {!msg.invite ? <View style={{ flexDirection: 'row' }}><WhenChip msg={msg} onOffer={setWhen} /></View> : null}
      {when ? <AddWhenSheet msg={msg} when={when} onClose={() => setWhen(null)} /> : null}
      {msg.invite ? <Invite msg={msg} /> : null}
      <Attachments msg={msg} blocked={blocked} />
      {translated ? <TextView text={translated.text} onLink={link} width={width} />
        : msg.html ? <HtmlView doc={msg.html} msg={{ acct: msg.acct, folder: msg.folder, uid: msg.uid }} remote={showRemote} width={width} onLink={link} text={msg.text} />
        : <TextView text={shownText} onLink={link} width={width} />}
      <UnsubscribeLine msg={msg} />
    </View>
  );
}

export function ThreadItem({ it, expanded, onToggle, width, onLink, cfg, onTrustSender, onSafety }) {
  const th = useTheme();
  const [m, setM] = useState(null);
  useEffect(() => { if (expanded && !m) mailRequest('open', { acct: it.acct, folder: it.folder, uid: it.uid }).then(setM).catch(() => {}); }, [expanded]);
  if (expanded && m) return <View style={{ gap: 6 }}><Text onClick={onToggle} style={{ fontSize: 11, color: th.accent }}>{t('mail.thread.collapse')}</Text><MessageView msg={m} width={width} onLink={onLink} cfg={cfg} onTrustSender={onTrustSender} onSafety={onSafety} onReplace={setM} /></View>;
  return (
    <View onClick={onToggle} style={{ paddingVertical: 9, paddingHorizontal: 12, borderRadius: 8, backgroundColor: th.control, flexDirection: 'row', alignItems: 'center', gap: 10 }}>
      <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, whiteSpace: 'nowrap' }}>{it.from || it.email}</Text>
      <Text style={{ flex: 1, fontSize: 12, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', direction: textDirection(it.preview || '') }}>{it.preview}</Text>
      <Text style={{ fontSize: 11, color: th.textDim }}>{listDate(it.date)}</Text>
    </View>
  );
}

// A link: there is no web engine in LordOS, so the address is shown and can be copied. A link
// whose visible text names another site is called out.
export function LinkSheet({ link, onClose }) {
  const th = useTheme();
  let host = '';
  try { host = link.h.replace(/^[a-z]+:\/\//i, '').split(/[/?#]/)[0]; } catch (e) { host = ''; }
  return (
    <Sheet width={500}>
      <Text style={{ fontSize: 16, fontWeight: 700, color: link.w ? '#ff453a' : th.text }}>{link.w ? t('mail.links.deceptiveTitle') : t('mail.links.title')}</Text>
      {link.w ? <Text style={{ fontSize: 13, color: th.text }}>{t('mail.links.deceptiveBody', { shown: (link.txt || '').trim(), host })}</Text> : null}
      {link.blocked ? <Text style={{ fontSize: 13, color: '#ff453a' }}>{t('mail.safety.linkBlocked')}</Text> : null}
      <View style={{ padding: 10, borderRadius: 8, backgroundColor: th.control }}><Text style={{ fontSize: 12, color: th.text, fontFamily: 'monospace' }}>{link.h}</Text></View>
      {link.o ? <Text style={{ fontSize: 11, color: th.textDim }}>{t('mail.trackers.cleaned')}</Text> : null}
      <Text style={{ fontSize: 12, color: th.textDim }}>{t('mail.links.noBrowser')}</Text>
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.close')} onClick={onClose} />
        {link.blocked ? null : <Button primary={!link.w} label={t('mail.links.copy')} onClick={() => { clipboard.set(link.h); onClose(); }} />}
      </View>
    </Sheet>
  );
}
