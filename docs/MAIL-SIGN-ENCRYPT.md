# Signing and encrypting mail: design (Mail roadmap stage 3, part 3)

**Status: approved by the maintainer on 2026-11-30, with all six exceptions below (#3 changed at approval: key files
are parsed in `lord-mailpriv`, not in `lord-vault`). Built on 2026-11-30 (since 0.8.10), see "What was built" at the end.** It builds on the verification of received
signatures (`lord-mailsig`, docs/MAIL.md "Signatures"), which is built. The UX follows the mockup the maintainer approved
on 2026-11-30 (https://claude.ai/artifact/FrKZ7aFzjoaEmS9Brq7vjx, private to the maintainer). The exceptions are listed
under [Approved exceptions](#approved-exceptions); each goes into AGENTS.md as it is built.

## Goals and limits

- Sign the mail you send (OpenPGP, RFC 9580 with PGP/MIME, RFC 3156; S/MIME 4.0, RFC 8551) and encrypt it when every
  recipient has a public key. Decrypt mail sent to you.
- **Nothing that can read a private key runs where mail content is parsed for display, or where JavaScript runs.**
  `lord-server`'s JS, the isolated Mail app and `lord-maild` never see a private key, a passphrase or the vault's master
  password, and neither does an agent (Hands or Alma).
- The person decides every time a key is used for the first time in a session (the vault's own unlock prompt), and
  nothing is ever signed or decrypted without a person-initiated action (sending, opening a message).
- OpenPGP keys made in LordOS are Ed25519 (signing) with a Curve25519 (X25519) encryption subkey, RFC 9580 v6 when the
  recipient side supports it and v4 otherwise (v4 is what other clients read today; the default stays v4 until
  measured). S/MIME keys are imported (.p12), never generated: they need a certificate authority.

## Where the keys live: the vault

The private keys live in the person's **Passwords vault** (`lord-vault`, docs/PASSWORDS.md), in a new **system
category "Mail keys"** (`mailkeys`, next to `keyring` and `secrets` in `apps/passwords/templates.js` `SYSTEM_CATS`):

| Field | Kind | Shown in Passwords |
|---|---|---|
| Account (address) | text | yes |
| Kind | OpenPGP / S/MIME | yes |
| Fingerprint | text | yes |
| Created, expires | date | yes; a warning 30 days before expiry (the vault's reminders) |
| Public key / certificate | multiline | yes, with **Copy Public Key** |
| Private key | secret blob | **never**: no reveal, no copy, no export as text |

- **Only Mail creates these entries** (through the new vault verbs below). Passwords lists them and offers only:
  Copy Public Key; **Export Encrypted Backup** (the person types a passphrase in the vault's own person-only window;
  `lord-vault` hands the key bytes and that passphrase, each by fd, to `lord-mailpriv` for this one job, which writes
  the backup: an OpenPGP secret-key packet with S2K Argon2 for OpenPGP keys, a PKCS #12 with AES-256 and PBKDF2 for
  S/MIME; the vault itself never builds or parses these formats); **Revoke** (OpenPGP: makes a revocation signature first, offered to copy or attach; then the
  entry goes to the vault's Trash like any item). Editing the private key field is refused by `lord-vault`.
- The private key is stored the way the vault stores every secret (encrypted in the vault file, in `smem` memory while
  unlocked). It is never written anywhere else, never in Mail's cache, never in the accounts file.
- Other people's **public** keys are not secrets: they live in Mail's own keyring file (`~/.local/share/lordos/mail/
  keys/`, the pubring kept by `lord-mailsig` for verification), saved automatically from signed mail (the key attached
  or in an Autocrypt header) with their fingerprint shown, and editable in Settings → Security.

## Who does what

```
 Mail (isolated app, JS)        lord-server                     lord-vault (sandboxed)        lord-mailpriv (new, sandboxed, per job)
 ─────────────────────          ───────────                     ─────────────────────         ──────────────────────────────────────
 "send signed/encrypted" ──▶  checks the request (Mail only,  ─▶ is the vault unlocked? ─no─▶ the vault's own unlock prompt
                               a person action, which key)       (person-only window)
                                spawns lord-mailpriv with:  ◀── writes the key into fd K ──▶  reads K (key), I (input), writes O
                                 K = pipe from lord-vault          (lord-server only passes      signs / encrypts / decrypts
                                 I = the MIME to sign (memfd       the pipe; never reads it)     exits; K is wiped
                                     from lord-maild)
                                 O = memfd back to lord-maild ─────────────────────────────────▶ lord-maild sends / shows O
```

- **A new helper, `lord-mailpriv`, does the signing and decrypting** — not `lord-mailsig`. `lord-mailsig` (built)
  verifies received signatures: it parses hostile mail all day and holds only public keys. Giving it private keys
  would put a key next to the parser that sees the most hostile input for the longest time. `lord-mailpriv` is spawned
  for one job and exits: it receives the key on fd K, the input on fd I and writes the result on fd O, under
  `sandbox_apply_helper()` (no network, no exec, no clone, no socket, no files; fds only), with OpenSSL (S/MIME: CMS)
  and our own OpenPGP code (RFC 9580 packets over OpenSSL's Ed25519/X25519/AES; no GnuPG, no gpgme, no Sequoia).
- **Decrypting** also parses hostile input (the sender's ciphertext). `lord-mailpriv` therefore only unwraps: it
  checks the packet structure, decrypts and writes the plaintext MIME, nothing else; the plaintext goes back to
  `lord-maild`, which parses it with the same MIME and HTML sanitizer as any message (and keeps it only in memory, never
  in its cache: an encrypted message stays encrypted on disk). The session key is never returned.
- **The key never passes through `lord-server`'s memory as data**: lord-server creates the pipe and hands its two ends
  to `lord-vault` and `lord-mailpriv`. `lord-vault` writes the key only on a request that names a `mailkeys` entry and
  comes from lord-server's mail path (a new closed verb, below), never from the Secret Service D-Bus API, `lord.keyring`
  or Hands.
- **What `lord-maild` sees:** the MIME it built and the signed/encrypted MIME that comes back (it sends it with SMTP and
  files it in Sent), and the decrypted plaintext of a message being read. Never a key, a passphrase or a session key.
- **The passphrase.** Keys made in LordOS have no separate passphrase: the vault's master password (or FIDO2 key) is
  what protects them, and unlocking is the vault's own person-only window. An imported key with a passphrase: the
  passphrase is typed in a `lord-vault` window (person-only, like unlock), and `lord-vault` passes it by fd to
  `lord-mailpriv` for that one import job, which parses the file, decrypts the key and returns the bare key bytes by fd
  for the vault to store (protected like every vault secret from then on). The passphrase never reaches Mail,
  lord-server's JS or an agent, and is wiped in both processes after the job. Hands' `handoff` marks the window
  person-only.

## Settings → Security (Mail)

**The page as built (2026-12-01, after the maintainer's first try: "I don't understand the procedure";
`apps/mail/Settings.jsx` `Security`, the pure part in `cryptomodel.js`):**

- **How it works**, three numbered steps in plain words, each with a check mark once it is true (`howSteps`): create a
  key for your account, once; signing then works with anyone; to encrypt you need the other person's public key, and
  they need yours.
- **One card per mail account** (`accountKeyState`): the address with its color, its state in words ("No key yet: you
  can't sign or read encrypted mail" / "Ready to sign and to receive encrypted mail" / out of date / revoked), the key
  Mail uses (the newest usable one, OpenPGP before S/MIME, as Compose chooses) with its fingerprint and its end date with
  the year, and the keys it still keeps under "Older keys, kept to open old mail". The one action that fits: **Create
  OpenPGP Key** when there is none, otherwise a menu: **Send My Public Key by Mail** (a new plain-text message from that
  account with the armored public key in it), **Copy My Public Key**, **Show in Passwords**, **Create a New Key…**.
  A second key is never made silently (`createNeedsConfirm`): the dialog says the new one is used from now on and the
  old one stays in Passwords. Mail deletes no key.
- **A locked keyring** shows the reason with **Open Passwords**; the page asks again every 3 s until it opens. Mail is an
  isolated app and cannot raise the session's unlock prompt itself.
- **When sending**: each switch has a line saying what it does (signing proves it is yours and anyone can still read it;
  encrypting needs every recipient's public key; Autocrypt sends your public key along).
- **Contacts' keys**: what goes there and why when it is empty; each key with its kind and the date it was added;
  **Paste Key from Clipboard** (only an armored public key block, `isArmoredPublicKey`) next to Import; Remove asks.
  lord-maild's `key-list` gives a key's file name and date only, so the address, fingerprint and expiry of a contact's
  key are not shown yet (that needs a change in lord-maild).
- **In the compose window** an account with no key shows the Signed / Encrypted pills dimmed with "This account has no
  key yet: create one to sign and encrypt"; a click opens this page. A send that fails says why in a sentence
  (`sendErrorKey`: "outbox" is the message not being saved on this computer).

The design it follows:


- **Create an OpenPGP Key…** for an account: Ed25519 + Curve25519, expiry in 2 years (changeable), made inside
  `lord-mailpriv`, the secret part written straight into the vault through the same pipe in the other direction
  (lord-mailpriv → lord-vault), the public part shown with its fingerprint.
- **Import…**: `.asc` (OpenPGP secret key) or `.p12` / `.pfx` (S/MIME), through the system file picker. The file's fd
  goes to `lord-mailpriv` (an import job), never to `lord-vault`: the helper parses the hostile file in its sandbox
  (fuzzed), takes the passphrase by fd from `lord-vault` when the key has one, and returns only the key bytes, the
  public part and the fingerprint; `lord-vault` stores the bytes through `mailkey-put`. The vault gains no parser.
- Switches, per account: **Sign every message**; **Encrypt when every recipient has a public key**; **Attach my public
  key** (OpenPGP: as an attachment and an Autocrypt header); **Add the LordOS line to encrypted mail** (on by default,
  below).
- Other people's keys: the list saved from signed mail, each with its fingerprint, the address it belongs to, where it
  came from and when; Remove; Import a public key.

## Compose

- In the header, two pills: **Signed · OpenPGP** (or S/MIME) and **Encrypted**, each a toggle with the account's
  defaults.
- Each recipient chip shows whether Mail has a public key for that address (a small lock, or a crossed lock).
- When Encrypted is on and a recipient has no key, a banner names them with **Send Signed Only** and **Remove
  Recipient**. Mail never sends a message encrypted for some recipients and in clear to others.
- Sending with the vault locked brings up the vault's own unlock prompt; Mail waits. Cancelling it cancels the send.

## The LordOS line and the outside legend

1. **Inside the encrypted (and signed) content**, appended at the end of the body before signing/encrypting, in plain
   text and in HTML: `—\nCifrado con OpenPGP · Enviado con Mail de LordOS — lordos.org` (S/MIME: `Cifrado con S/MIME ·
   …`), in the sender's interface language through `t()` (every locale), controlled by **Add the LordOS line to
   encrypted mail** (on by default). Only the recipient who can decrypt sees it.
2. **Outside, for anyone who cannot decrypt**: a PGP/MIME message is `multipart/encrypted`, whose MIME preamble (the
   text before the first boundary, RFC 2046 §5.1.1) is shown by clients without OpenPGP. Mail writes there: `Este
   mensaje está cifrado con OpenPGP (RFC 9580, RFC 3156). Solo quien tiene la clave puede leerlo. Enviado con Mail de
   LordOS — https://lordos.org`, in the sender's language, followed by the same sentence in English. S/MIME's
   `application/pkcs7-mime` is a single part with no preamble, so for S/MIME the line exists only inside; this is a
   limit of the format, not a choice.
3. **Header protection (RFC 9788).** The real Subject (and the other protected header fields) go inside the encrypted
   part as RFC 9788 describes; the outer Subject becomes `[...]`, the value RFC 9788 recommends for an obscured Subject.
   It is the same in every language on purpose: it tells nothing about the sender (not even their language), and every
   client that implements RFC 9788 recognises it. Signed-only mail keeps its Subject outside (nothing is secret) and
   also protects it inside the signature.

## What other people's clients see

- Signed OpenPGP: a `multipart/signed` with `application/pgp-signature` (RFC 3156); Thunderbird, Apple Mail with GPG
  Suite, mutt and others verify it; clients without OpenPGP show the message and an attachment `signature.asc`.
- Encrypted OpenPGP: clients with OpenPGP decrypt it; others show the legend.
- S/MIME: Outlook, Apple Mail and Thunderbird read it natively when the certificate chains to a CA they trust.

## Tests (when built)

- Round trips with known vectors: OpenPGP RFC 9580 test vectors, interop fixtures made with GnuPG and Sequoia on the
  dev machine (committed as files, not run at build time), S/MIME fixtures made with OpenSSL's `cms`.
- `lord-mailpriv` fuzzed on hostile ciphertext and hostile keys (ASan/UBSan), and its seccomp profile checked by the
  sandbox test (`sandbox-test`).
- A test that the key bytes never appear in `lord-server`'s or `lord-maild`'s memory snapshots during a sign job
  (`/proc/<pid>/mem` scan in the VM e2e).
- e2e on the VM: create a key, sign, encrypt to a second local account, decrypt, revoke; vault locked and unlocked.

## Approved exceptions

1. **`lord-mailpriv`**, a new sandboxed helper (`sandbox_apply_helper`, scope `lordos-mailpriv`, memory limit 128 MB,
   no extra syscalls), linking **OpenSSL** (libcrypto only), spawned by lord-server per job with fds only (key,
   input, output, and for import/export the passphrase from `lord-vault`). Its jobs: create, sign, encrypt, decrypt,
   import (parse `.asc` / `.p12`) and export (build the encrypted backup). Not `lord-maild`, not `lord-server`.
2. **New closed `lord-vault` verbs**: `mailkey-put` (store key bytes `lord-mailpriv` made or imported, from its fd),
   `mailkey-take` (write one `mailkeys` entry's private key into a pipe lord-server gives it, for one job),
   `mailkey-backup` (hand the key bytes and the passphrase typed in the vault's window to `lord-mailpriv`'s export job,
   each by fd; since 0.8.10.4 the encrypted copy comes back to the vault, which writes it once its file is chosen), `mailkey-revoke`; and the vault refusing every other way to read that field (reveal, copy, Secret
   Service, `lord.keyring`, Hands). `lord-vault` only stores and hands out key bytes.
3. **Key files are parsed in `lord-mailpriv`, not in `lord-vault`** (changed at approval): OpenPGP secret keys (`.asc`)
   and PKCS #12 (`.p12` / `.pfx`) at import, and the encrypted-backup formats at export; the passphrase typed in the
   vault's person-only window reaches the helper by fd for that one job only.
4. **A system category in Passwords** that the app shows but cannot edit (`mailkeys`).
5. **lord-server's mail path** gaining sign / encrypt / decrypt requests from the Mail app (closed broker verbs
   `BOP_MAIL_SIGN`, `BOP_MAIL_DECRYPT`, system Mail only), each tied to a person action (Send pressed, a message
   opened) and refused while Hands drives the window.
6. **An agent never triggers a signature or a decryption.** Hands' and Alma's tool paths get a fixed deny for these
   verbs (`handsDeny`), recorded in AGENTS.md with the rest.

Approved by the maintainer on 2026-11-30. Each goes into AGENTS.md as it is built.

## What was built (2026-11-30)

- `server/src/mail/mailpriv.c` (the helper), `pgpw.c` (OpenPGP), `mailprivp.c` (its request and answer lines),
  `mailprivc.c` (lord-server starts it), `mailkeys.c` (lord-server: grants, lord-maild's and lord-vault's jobs),
  `cryptod.c` (lord-maild: the MIME), `server/src/vault/mailkeys.c` (the vault verbs), `apps/mail/cryptomodel.js`,
  `apps/passwords/MailKeys.jsx`.
- Where it differs from the text above:
  - The OpenPGP backup uses iterated-and-salted S2K (SHA-256, AES-256, usage 254), not Argon2: GnuPG 2.4 reads only the
    former, and RFC 9580 allows Argon2 only with AEAD-protected secret keys, which GnuPG does not import.
  - The vault's own unlock prompt is the Passwords app: when it is locked, Mail says so and the person unlocks it there.
  - Importing a key is done in Passwords (Mail's Settings point there), so the passphrase is typed only in Passwords.
  - Header protection follows RFC 9788 for encrypted mail (outer Subject `[...]`); signed-only mail carries the protected
    fields inside the signed part too.
  - The "attach my public key" choice sends an Autocrypt header (not an attachment).
  - People's public keys are imported by hand in Settings → Security (OpenPGP and S/MIME certificates); keys arriving in
    mail are not saved automatically yet.
  - Bcc (security review, 2026-11-30): one message goes to everyone, so a Bcc recipient's key must not be named in it.
    OpenPGP: each Bcc recipient gets a hidden recipient's PKESK (the wildcard key ID 0, RFC 9580 5.1; GnuPG's
    `--hidden-recipient`), so To and Cc see only that some keys are hidden, not whose; the recipient's client tries its
    keys. S/MIME names every recipient (CMS RecipientInfo), so an encrypted S/MIME message with Bcc is refused with a clear
    reason (move them to To or Cc, or send them a separate message) instead of revealing them.
  - The signature inside a decrypted OpenPGP message is shown as valid only when the signing key certifies the From address
    (lord-mailpriv gets the From address and answers the key's certified address); otherwise "signed by another" or "names
    none of the sender's addresses", the same rules as a multipart/signed message (`safetymodel.js` `signedState`).
- Not done yet: the memory-scan e2e on the VM, the RFC 9580 v6 key format, S/MIME keys made by a certificate authority
  from Mail.
