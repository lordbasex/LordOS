// templates.js — the built-in categories, each with its field template and its glyph (sdk/vaultcats.js, sdk/vaultglyphs.jsx),
// and the field types. Names are translated when drawn (t('passwords.cat.<id>'),
// t('passwords.field.<key>')): that is why they are functions and not constants with text.
import { t, VAULT_CATS, VAULT_GLYPHS } from '@lordos/sdk';

// Fields of each template: k = key (stable, lord-vault uses it: "password" goes into the report,
// "totp" gives codes, "expiry" warns before it expires), t = type.
const F = (k, type = 'text', extra = {}) => ({ k, t: type, ...extra });

export const BUILTIN = [
  { ...VAULT_CATS.general, fields: [F('username'), F('password', 'hidden'), F('url', 'url')] },
  { ...VAULT_CATS.internet, fields: [F('url', 'url'), F('username'), F('password', 'hidden'), F('totp', 'totp')] },
  { ...VAULT_CATS.email, fields: [F('email', 'email'), F('password', 'hidden'), F('imap_host'), F('imap_port', 'number'),
    F('smtp_host'), F('smtp_port', 'number'), F('app_password', 'hidden')] },
  { ...VAULT_CATS.finance, fields: [F('bank'), F('client'), F('username'), F('password', 'hidden'), F('transfer_key', 'hidden'),
    F('pin', 'pin'), F('coords', 'hidden', { multiline: true })] },
  { ...VAULT_CATS.cards, fields: [F('holder'), F('number', 'hidden'), F('expiry'), F('cvv', 'pin'), F('pin', 'pin'), F('phone')] },
  { ...VAULT_CATS.network, fields: [F('device'), F('host'), F('port', 'number'), F('username'), F('password', 'hidden')] },
  { ...VAULT_CATS.wifi, fields: [F('ssid'), F('security', 'text', { choices: ['WPA3', 'WPA2', 'WPA', 'WEP', 'none'] }), F('password', 'hidden'),
    F('hidden', 'bool')] },
  { ...VAULT_CATS.ssh, fields: [F('host'), F('port', 'number'), F('username'), F('password', 'hidden'),
    F('private_key', 'hidden', { multiline: true }), F('fingerprint')] },
  { ...VAULT_CATS.database, fields: [F('engine', 'text', { choices: ['PostgreSQL', 'MySQL', 'MariaDB', 'SQLite', 'MongoDB', 'Redis', 'SQL Server', 'Oracle'] }),
    F('host'), F('port', 'number'), F('database'), F('username'), F('password', 'hidden')] },
  { ...VAULT_CATS.apps, fields: [F('app'), F('account'), F('password', 'hidden'), F('totp', 'totp'), F('recovery_codes', 'hidden', { multiline: true })] },
  { ...VAULT_CATS.licenses, fields: [F('product'), F('version'), F('license_key', 'hidden', { multiline: true }), F('email', 'email'),
    F('purchase_date', 'date'), F('expiry', 'date')], attachments: true },
  { ...VAULT_CATS.api, fields: [F('service'), F('key', 'hidden'), F('secret', 'hidden'), F('expiry', 'date'), F('scopes')] },
  { ...VAULT_CATS.identity, fields: [F('doc_type', 'text', { choices: ['dni', 'passport', 'license', 'health'] }), F('number'),
    F('holder'), F('issued', 'date'), F('expiry', 'date'), F('issuer')], attachments: true, photos: true },
  { ...VAULT_CATS.crypto, fields: [F('wallet'), F('address'), F('seed', 'hidden', { multiline: true }), F('password', 'hidden')], warning: true },
  { ...VAULT_CATS.vpn, fields: [F('server'), F('vpn_type', 'text', { choices: ['WireGuard', 'OpenVPN', 'IPsec/IKEv2', 'AnyConnect'] }),
    F('username'), F('password', 'hidden')], attachments: true, settingsLink: true },
  { ...VAULT_CATS.notes, fields: [], attachments: true, notesFirst: true },
];

// The session keyring's categories (never created by hand)
export const SYSTEM_CATS = [
  { id: 'keyring', icon: 'lock', color: '#8e8e93', fields: [F('service'), F('username'), F('password', 'hidden')] },
  { id: 'secrets', icon: 'key', color: '#8e8e93', fields: [F('url', 'url'), F('username'), F('password', 'hidden')] },
  // Mail's keys (docs/MAIL-SIGN-ENCRYPT.md): only lord-vault's mailkey verbs make them; never edited here
  { id: 'mailkeys', icon: 'mail', color: '#5e5ce6', fields: [F('account', 'email'), F('mk_kind'), F('mk_fingerprint'), F('mk_created', 'date'), F('mk_expires', 'date'),
    F('public_key', 'text', { multiline: true }), F('private_key', 'hidden')] },
  // a safe's password (docs/ENCRYPTED-DISKS.md 4.4): only lord-vault makes one, when a safe is made with "Also keep the
  // password in Passwords" (sdk/safe.js)
  { id: 'safe', icon: 'lock', color: '#64748f', fields: [F('password', 'hidden'), F('safe_file')] },
];

export const FIELD_TYPES = ['text', 'hidden', 'url', 'date', 'number', 'email', 'totp', 'file', 'pin', 'multiline'];

// The glyphs a user category can pick (drawn in sdk/vaultglyphs.jsx; no color emoji).
export const ICONS = VAULT_GLYPHS;
export const COLORS = ['#0a84ff', '#5e5ce6', '#bf5af2', '#ff375f', '#ff453a', '#ff9f0a', '#ffd60a', '#30d158', '#64d2ff', '#ac8e68', '#8e8e93'];

export const builtinById = (id) => BUILTIN.find((c) => c.id === id) || SYSTEM_CATS.find((c) => c.id === id);

// Visible name of a category (built-in or the user's)
export function catName(cat) {
  if (!cat) return '';
  if (cat.builtin || builtinById(cat.id) && !cat.name) return t(`passwords.cat.${cat.id}`);
  return cat.name || cat.id;
}

// A field's label: its own (added fields) or the template's
export function fieldLabel(f) {
  if (f.l) return f.l;
  const k = String(f.k || '');
  return /^c\d+$/.test(k) ? t('passwords.field.custom') : t(`passwords.field.${k}`);
}

// Every category: built-in + the user's (a tree by "parent")
export function allCategories(userCats = []) {
  const builtins = BUILTIN.map((c) => ({ ...c, builtin: true }));
  const users = (userCats || []).filter((c) => c && c.id && !builtinById(c.id)).map((c) => ({ ...c, builtin: false }));
  return [...builtins, ...users];
}

// Fields for a new item of the category (user categories inherit their template's)
export function templateFields(cat, cats) {
  if (!cat) return BUILTIN[0].fields;
  if (cat.fields && cat.fields.length) return cat.fields;
  const base = builtinById(cat.template || '') || (cat.parent && cats ? templateFields(cats.find((c) => c.id === cat.parent), cats) : null);
  return Array.isArray(base) ? base : base?.fields || BUILTIN[0].fields;
}

// The names a new .kdbx gives to its fields and folders, so that another program shows them in the person's language: kept in
// the file from then on (vault/kdbxmap.h kmap_names)
export function vaultNames() {
  const f = {}, c = { trash: t('passwords.side.trash') };
  for (const cat of [...BUILTIN, SYSTEM_CATS.find((x) => x.id === 'safe')]) { c[cat.id] = t(`passwords.cat.${cat.id}`); for (const x of cat.fields) f[x.k] = t(`passwords.field.${x.k}`); }
  return JSON.stringify({ f, c });
}
