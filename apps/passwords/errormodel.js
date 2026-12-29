// errormodel.js — the text of each reason lord-vault, the place dialog or a security key gives (pure: no import).
// tools/native-err-check.mjs reads the reasons in server/src/vault and fails when one that can get here has no text.
const same = (prefix, codes) => Object.fromEntries(codes.map((c) => [c, `${prefix}${c}`]));

export const ERROR_TEXTS = Object.freeze({
  ...same('passwords.err.', ['bad-key', 'locked', 'not-found', 'corrupt', 'truncated', 'not-a-vault', 'unsupported-version', 'no-device', 'keyfile-read',
    'keyfile-short', 'keyfile-write', 'unknown-format', 'bad-password', 'encrypted-export', 'unsupported-cipher', 'unsupported-kdf',
    'too-big', 'no-qr', 'not-an-image', 'last-slot', 'exists', 'busy', 'file', 'fido-timeout', 'fido-pin-required', 'fido-pin-unset', 'fido-pin-invalid',
    'fido-pin-blocked', 'fido-no-credential', 'fido-no-hmac', 'fido-denied', 'fido-restricted', 'unavailable', 'bad-keyfile', 'new-key',
    'too-many', 'missing-factor', 'no-slot', 'old-format', 'kdf-memory', 'fido-pin-short', 'fido-pin-has', 'not-here', 'asks-less']),
  ...same('passwords.file.err.', ['ways-stale', 'read-only', 'waiting', 'changed-now', 'unconfirmed', 'read-back', 'different', 'prove', 'that-key', 'cancelled',
    'not-saved', 'changed-outside', 'no-disk', 'missing', 'readonly', 'full', 'io', 'place-name', 'place-gone', 'place-notfile', 'place-nofolder',
    'place-exists', 'place-network', 'place-cloud', 'place-temp', 'place-outside', 'place-trash', 'place-hidden', 'place-protected', 'place-shared',
    'place-others', 'place-readonly', 'place-restricted', 'place-home', 'place-safe', 'join-key', 'join-other', 'ways-ask', 'need-both', 'weak-cost', 'same-password', 'need-key', 'key-out', 'keys-away']),
  // several vaults (server/src/sec/brokervaults.c, vault/vplace.c)
  'vaults-many': 'passwords.vaults.many',
  'vaults-full': 'passwords.vaults.full',
  'vaults-waiting': 'passwords.vaults.removeWaiting',
  'vaults-no-file': 'passwords.vaults.removeNoFile',
  'vaults-failed': 'passwords.vaults.failed',
  'vaults-bad-request': 'passwords.vaults.failed',
  'vaults-missing': 'passwords.vaults.failed',
  'vaults-not-found': 'passwords.vaults.failed',
  'vaults-main': 'passwords.vaults.failed',
  'vaults-denied': 'passwords.file.err.place-restricted',
  'vaults-io': 'passwords.file.err.io',
  'lvault-main': 'passwords.err.not-a-vault',
  other: 'passwords.vaults.failed',
  many: 'passwords.vaults.many',
  failed: 'passwords.vaults.failed',
  main: 'passwords.vaults.failed',
  copy: 'passwords.vaults.failed',
  'place-big': 'passwords.err.too-big',
  'place-io': 'passwords.file.err.io',
  // a file opened from outside (vplace_offer)
  'place-empty': 'passwords.vaults.offer_empty',
  'place-notvault': 'passwords.vaults.offer_notvault',
  'place-kdb1': 'passwords.vaults.offer_kdb1',
  'place-remote': 'passwords.vaults.offer_remote',
  notvault: 'passwords.vaults.offer_notvault',
  kdb1: 'passwords.vaults.offer_kdb1',
  remote: 'passwords.vaults.offer_remote',
  'place-full': 'passwords.vaults.full',
  'ways-renew': 'passwords.file.waysStale',
  'other-key': 'passwords.file.err.ways-stale',              // the file's password is another one now
  prepare: 'passwords.file.err.prove',                       // what was shown is too old, or was for something else
  damaged: 'passwords.err.corrupt',
  'not-key': 'passwords.err.fido-no-credential',             // it answered, and with none of the vault's keys (vkdbx.c try_both)
  empty: 'passwords.err.unknown-format',
  'bad-kdf': 'passwords.err.unsupported-kdf',
  'no-password': 'passwords.err.no-password',
  'no-keyfile': 'passwords.err.no-keyfile',
  'no-attachment': 'passwords.err.not-found',
  'qr-too-long': 'passwords.err.too-big',
  'too-many-fields': 'passwords.err.too-big',
  'no-place': 'passwords.err.unavailable',
  crash: 'passwords.err.unavailable',
  'vault-unreadable': 'passwords.unlock.unreadable',
  helper: 'passwords.mailkeys.err.helper',
  write: 'passwords.mailkeys.err.write',
  read: 'passwords.mailkeys.err.malformed',
  'no-file': 'passwords.mailkeys.err.malformed',
  'key-lost': 'passwords.mailkeys.lost',
  save: 'passwords.file.err.not-saved',
  'bad-text': 'passwords.file.err.not-saved',
  'too-deep': 'passwords.file.err.not-saved',
  random: 'passwords.file.err.not-saved',
  memory: 'errors.sys.outOfMemory',
  thread: 'errors.sys.outOfMemory',
  'fido-no-hmac-secret': 'passwords.err.fido-no-hmac',       // ctap2.c's word for it
  'fido-cancelled': 'passwords.file.err.cancelled',
  'fido-io': 'passwords.err.fido-failed',
  'kept-salt': 'passwords.err.missing-factor',      // a file whose key has a YubiKey's answer in it, and another key for it
  'fido-protocol': 'passwords.err.fido-failed',
  'fido-error': 'passwords.err.fido-failed',
  'no-access': 'passwords.err.fido-failed',
});
// Mail's keys: lord-mailpriv's reasons come through lord-vault as they are (vault/mailkeys.c). The rest is ERROR_TEXTS'
export const MAIL_KEY_TEXTS = Object.freeze({
  ...same('passwords.mailkeys.err.', ['bad-pass', 'need-pass', 'malformed', 'unsupported', 'bad-key', 'locked', 'helper', 'busy', 'write']),
  'no-key': 'passwords.mailkeys.err.unsupported',            // the kept key, which the helper can't read
  'too-large': 'passwords.err.too-big',
  internal: 'passwords.mailkeys.err.helper',
  request: 'passwords.mailkeys.err.helper',
});
export const mailKeyErrorKeyOf = (code) => (Object.hasOwn(MAIL_KEY_TEXTS, code) ? MAIL_KEY_TEXTS[code] : null);
export const errorKeyOf = (code) => (Object.hasOwn(ERROR_TEXTS, code) ? ERROR_TEXTS[code] : null);
