// mailoauthmodel.js — Mail's Microsoft sign-in, the pure part (docs/MAIL.md "OAuth"; server/tests/mail_oauth_model_test.mjs).
// The sign-in itself is lord-server's (mail/mailoauth.c, the browser, lord-oauthcb) and lord-maild's (the tokens): this
// only follows its events and says what to show. No token, code or address of a page ever comes here.
//
//   isOauthAccount(a)                 a mail account that signs in with Microsoft
//   microsoftAccount(fields)          the account record for an address (auth "oauth2", oauth "microsoft"): the servers
//                                     given (a personal address's preset, sdk/mail.js) or Microsoft 365's
//   oauthAfterEvent(map, ev)          the sign-in state per account after an "oauth" event: { phase, error, code }
//   oauthIssueAfterEvent(map, ev)     why an account needs the person after "auth-failed" / "need-auth" / "status":
//                                     'signin' | 'admin' | 'mailbox' | 'keyring' (or no entry)
//   oauthErrorKey(error)              the catalog key of a sign-in error ('mail.oauth.err.<kind>')
//   SIGNIN_TIMEOUT_MS                 how long the setup sheet waits for the browser (lord-oauthcb's own 5 minutes)

export const SIGNIN_TIMEOUT_MS = 5 * 60 * 1000 + 15000;

// Microsoft 365 (work or school) mailboxes: outlook.office365.com and smtp.office365.com (Microsoft's "Authenticate an
// IMAP, POP or SMTP connection using OAuth"). A personal address keeps its preset's servers (Outlook.com in sdk/mail.js).
export const MICROSOFT_SERVERS = Object.freeze({
  imap: Object.freeze({ host: 'outlook.office365.com', port: 993, security: 'ssl' }),
  smtp: Object.freeze({ host: 'smtp.office365.com', port: 587, security: 'starttls' }),
});

export const isOauthAccount = (a) => !!a && a.kind !== 'dav' && a.auth === 'oauth2' && a.oauth === 'microsoft';

export function microsoftAccount({ id, name, email, fullName = '', imap, smtp }) {
  const addr = String(email || '').trim();
  return {
    ...(id ? { id } : {}), kind: 'mail', name: name || addr, email: addr, fullName, user: addr,
    imap: { ...(imap || MICROSOFT_SERVERS.imap) }, smtp: { ...(smtp || MICROSOFT_SERVERS.smtp) }, sentSaved: true, auth: 'oauth2', oauth: 'microsoft',
  };
}

const PHASES = ['browser', 'exchanging', 'done', 'error', 'cancelled'];
const ERRORS = ['admin', 'denied', 'signin', 'mailbox', 'timeout', 'state', 'network', 'browser', 'helper', 'hands', 'account', 'maild', 'keyring', 'error'];

export function oauthAfterEvent(map, ev) {
  if (!ev || ev.ev !== 'oauth' || typeof ev.acct !== 'string' || !PHASES.includes(ev.phase)) return map;
  const error = ev.phase === 'error' ? (ERRORS.includes(ev.error) ? ev.error : 'error') : '';
  const code = typeof ev.code === 'string' && /^AADSTS\d{1,8}$/.test(ev.code) ? ev.code : '';
  return { ...(map || {}), [ev.acct]: { phase: ev.phase, error, code } };
}

export function oauthIssueAfterEvent(map, ev) {
  if (!ev || typeof ev.acct !== 'string') return map;
  const set = (v) => ({ ...(map || {}), [ev.acct]: v });
  if (ev.ev === 'auth-failed' && ev.oauth) return set(['signin', 'admin', 'mailbox'].includes(ev.kind) ? ev.kind : 'signin');
  if (ev.ev === 'need-auth' && ev.oauth) return set(ev.keyring === 'none' ? 'signin' : 'keyring');
  if (ev.ev === 'oauth' && ev.phase === 'done') return clear(map, ev.acct);
  if (ev.ev === 'status' && (ev.status === 'idle' || ev.status === 'sync')) return clear(map, ev.acct);
  return map;
}

function clear(map, acct) {
  if (!map || !(acct in map)) return map;
  const m = { ...map };
  delete m[acct];
  return m;
}

export const oauthErrorKey = (error) => `mail.oauth.err.${ERRORS.includes(error) ? error : 'error'}`;
