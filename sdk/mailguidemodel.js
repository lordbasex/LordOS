// mailguidemodel.js — how to make an app password, per built-in provider (Mail's Add Account sheet; docs/MAIL.md,
// "Providers"). Pure data and logic, no lord.* (server/tests/mail_guide_model_test.mjs).
//
//   guideFor(id)                  { steps: [{ text, page? }], notes: [text], vars } or null (a provider without one: the
//                                 sheet keeps its generic line). `text` is a key under mail.guide.*; `vars` are the brand
//                                 and app names the texts take as {name}, {site}, {app}, {work} (brands are data, never
//                                 words in the catalogs: tools/brand-check.mjs).
//   guidePageUrl(key)             the fixed web address of a guide's page, or null for anything else. The session opens
//                                 only these for an isolated Mail (sdk/sysopen.js openGuidePage, `guidePage` args).
//   cleanAppPassword(id, pw)      the password to keep: Gmail shows its 16 letters in groups of four, so spaces pasted
//                                 with them go away; every other password is kept exactly as typed.

const APP = 'LordOS Mail';

const PAGES = Object.freeze({
  'google-2sv': 'https://myaccount.google.com/signinoptions/two-step-verification',
  'google-apppasswords': 'https://myaccount.google.com/apppasswords',
  'yahoo-apppasswords': 'https://login.yahoo.com/account/security/app-passwords',
  'apple-account': 'https://account.apple.com',
  'microsoft-apppassword': 'https://account.live.com/proofs/AppPassword',
});

const GUIDES = Object.freeze({
  gmail: {
    steps: [{ text: 'gmail.step1', page: 'google-2sv' }, { text: 'gmail.step2', page: 'google-apppasswords' }, { text: 'gmail.step3' }, { text: 'gmail.step4' }],
    notes: ['gmail.note'], vars: { name: 'Google', work: 'Google Workspace', app: APP }, stripSpaces: true,
  },
  yahoo: {
    steps: [{ text: 'yahoo.step1', page: 'yahoo-apppasswords' }, { text: 'yahoo.step2' }],
    notes: [], vars: { name: 'Yahoo', app: APP },
  },
  icloud: {
    steps: [{ text: 'icloud.step1' }, { text: 'icloud.step2', page: 'apple-account' }, { text: 'icloud.step3' }],
    notes: [], vars: { name: 'Apple', site: 'account.apple.com', app: APP },
  },
  outlook: {
    steps: [{ text: 'outlook.step1' }, { text: 'outlook.step2', page: 'microsoft-apppassword' }, { text: 'outlook.step3' }],
    notes: ['outlook.note'], vars: { name: 'Microsoft', app: APP },
  },
});

const own = (o, k) => typeof k === 'string' && Object.prototype.hasOwnProperty.call(o, k);

export const guideFor = (id) => (own(GUIDES, id) ? GUIDES[id] : null);
export const guidePageUrl = (key) => (own(PAGES, key) ? PAGES[key] : null);
export const guideIds = () => Object.keys(GUIDES);

// does that provider show its app password in groups (so its spaces are not part of it)? The rule cleanAppPassword
// applies to a password's text, for a password typed into a secret field, whose text only the session has
export const stripsSpaces = (id) => !!guideFor(id)?.stripSpaces;

export function cleanAppPassword(id, pw) {
  const s = typeof pw === 'string' ? pw : '';
  return guideFor(id)?.stripSpaces ? s.replace(/\s+/g, '') : s;
}
