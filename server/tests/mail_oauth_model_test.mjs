// Mail's Microsoft sign-in, the pure part (sdk/mailoauthmodel.js), from server/: node tests/mail_oauth_model_test.mjs
import assert from 'node:assert/strict';
import { isOauthAccount, microsoftAccount, oauthAfterEvent, oauthIssueAfterEvent, oauthErrorKey, MICROSOFT_SERVERS } from '../../sdk/mailoauthmodel.js';

const a = microsoftAccount({ email: ' ana@contoso.com ', name: 'Work' });
assert.equal(a.email, 'ana@contoso.com');
assert.equal(a.user, 'ana@contoso.com');                    // XOAUTH2's user= is the address
assert.equal(a.auth, 'oauth2');
assert.equal(a.oauth, 'microsoft');
assert.deepEqual(a.imap, { host: 'outlook.office365.com', port: 993, security: 'ssl' });
assert.deepEqual(a.smtp, { host: 'smtp.office365.com', port: 587, security: 'starttls' });
assert.equal('password' in a, false);
assert.equal('id' in a, false);
assert.equal(microsoftAccount({ id: 'x', email: 'b@outlook.com' }).id, 'x');
const personal = microsoftAccount({ email: 'b@hotmail.com', imap: { host: 'outlook.office365.com', port: 993, security: 'ssl' }, smtp: { host: 'smtp-mail.outlook.com', port: 587, security: 'starttls' } });
assert.equal(personal.smtp.host, 'smtp-mail.outlook.com');   // a personal address keeps its preset's servers
a.imap.host = 'evil';                                       // a copy, not the shared constant
assert.equal(MICROSOFT_SERVERS.imap.host, 'outlook.office365.com');
assert.equal(isOauthAccount(microsoftAccount({ email: 'b@outlook.com' })), true);
assert.equal(isOauthAccount({ kind: 'mail', auth: 'password' }), false);
assert.equal(isOauthAccount({ kind: 'dav', auth: 'oauth2', oauth: 'microsoft' }), false);
assert.equal(isOauthAccount({ kind: 'mail', auth: 'oauth2', oauth: 'google' }), false);
assert.equal(isOauthAccount(null), false);

// the phases of one sign-in
let m = {};
m = oauthAfterEvent(m, { ev: 'oauth', acct: 'w', phase: 'browser', error: '' });
assert.deepEqual(m.w, { phase: 'browser', error: '', code: '' });
m = oauthAfterEvent(m, { ev: 'oauth', acct: 'w', phase: 'exchanging' });
assert.equal(m.w.phase, 'exchanging');
m = oauthAfterEvent(m, { ev: 'oauth', acct: 'w', phase: 'error', error: 'admin', code: 'AADSTS65001' });
assert.deepEqual(m.w, { phase: 'error', error: 'admin', code: 'AADSTS65001' });
m = oauthAfterEvent(m, { ev: 'oauth', acct: 'w', phase: 'error', error: '<b>x</b>', code: 'AADSTS1<script>' });
assert.deepEqual(m.w, { phase: 'error', error: 'error', code: '' });       // unknown errors and codes never shown as is
assert.equal(oauthAfterEvent(m, { ev: 'oauth', acct: 'w', phase: 'weird' }), m);
assert.equal(oauthAfterEvent(m, { ev: 'status', acct: 'w' }), m);
assert.equal(oauthAfterEvent(m, { ev: 'oauth', acct: 3, phase: 'done' }), m);
m = oauthAfterEvent(m, { ev: 'oauth', acct: 'w', phase: 'done', error: 'admin' });
assert.deepEqual(m.w, { phase: 'done', error: '', code: '' });

// what an account needs from the person
let i = {};
i = oauthIssueAfterEvent(i, { ev: 'auth-failed', acct: 'w', oauth: true, kind: 'admin' });
assert.equal(i.w, 'admin');
i = oauthIssueAfterEvent(i, { ev: 'auth-failed', acct: 'w', oauth: true, kind: 'mailbox', what: 'smtp' });
assert.equal(i.w, 'mailbox');
i = oauthIssueAfterEvent(i, { ev: 'auth-failed', acct: 'w', oauth: true, kind: 'nonsense' });
assert.equal(i.w, 'signin');
const same = oauthIssueAfterEvent(i, { ev: 'auth-failed', acct: 'p', detail: 'wrong password' });   // a password account
assert.equal(same, i);
i = oauthIssueAfterEvent(i, { ev: 'need-auth', acct: 'k', oauth: true, keyring: 'locked' });
assert.equal(i.k, 'keyring');
i = oauthIssueAfterEvent(i, { ev: 'need-auth', acct: 'n', oauth: true, keyring: 'none' });
assert.equal(i.n, 'signin');
i = oauthIssueAfterEvent(i, { ev: 'status', acct: 'k', status: 'sync' });
assert.equal('k' in i, false);
i = oauthIssueAfterEvent(i, { ev: 'status', acct: 'n', status: 'auth' });
assert.equal(i.n, 'signin');
i = oauthIssueAfterEvent(i, { ev: 'oauth', acct: 'n', phase: 'done' });
assert.equal('n' in i, false);
const before = i;
assert.equal(oauthIssueAfterEvent(i, { ev: 'status', acct: 'zz', status: 'idle' }), before);

assert.equal(oauthErrorKey('admin'), 'mail.oauth.err.admin');
assert.equal(oauthErrorKey('mailbox'), 'mail.oauth.err.mailbox');
assert.equal(oauthErrorKey('x'), 'mail.oauth.err.error');
assert.equal(oauthErrorKey(undefined), 'mail.oauth.err.error');
console.log('mail-oauth-model-test: ok');
