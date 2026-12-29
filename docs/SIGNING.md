# Signing `.lpk` packages (M8)

Every LordOS app package (`.lpk`) can be **signed**. LordOS verifies the signature in C, at
install time and at load time, to detect modifications and to show where the app comes from. See
also [NATIVE-APPS.md](NATIVE-APPS.md) and [PRIVACY.md](PRIVACY.md).

## What's inside

Besides its files (`manifest.json`, `app.js`, `icon.png`…), a signed `.lpk` carries:

- **`contenido.json`** — the list of all files with their path, size and **SHA-256**:

  ```json
  {
    "format": 1,
    "id": "fractal",
    "version": "1.0.0",
    "signer": { "name": "LordOS (desarrollo)", "key": "3deb6836…" },
    "files": [
      { "path": "manifest.json", "size": 321, "sha256": "…" },
      { "path": "app.js",        "size": 2411, "sha256": "…" }
    ]
  }
  ```

- **`firma.json`** — that manifest signed with **Ed25519**:

  ```json
  { "format": 1, "alg": "ed25519", "key": "3deb6836…", "sig": "…" }
  ```

An **unsigned** `.lpk` can still carry `contenido.json` (hashes only) to detect damage; without
it, it is "Unsigned" and has no hashes.

## Our own cryptography (`server/src/sec` + `server/src/pkg/crypto.c`)

SHA-256 and Ed25519 are **our own code**, small and readable. Ed25519 follows the arithmetic of
**TweetNaCl** (public domain; field 2^255-19 in 16 words of 16 bits); **signing**
(`ed25519_sign`/`ed25519_public`) was added on top of the verification the package engine already
had. The JSON reader is our own and strict (`server/src/sec/json.c`).

**No OpenSSL:** by policy only `lord-sessiond`, `lord-maild` and (0.8.5) `lord-fetch` and `lord-tls` link it (`lord-rdesk` loads it through libfreerdp), never
`lord-server`. `.lpk` verification happens in C, at
install time (`lpk_check` in `js_sys.c`) and at load time (modification detection via
`pkg_status`).

### Tests (`make -C server test`)

- `build/sign-test` (**64/64**): SHA-256 against the **NIST** vectors (including the million
  `a`s), Ed25519 against tests 1–3 of **RFC 8032** (public key, byte-for-byte signature,
  verification, rejection of altered signature/message), the JSON reader (valid and invalid), and
  package verification: valid signature, altered file, extra file, mismatched id/version,
  signature from another key and broken signature; plus the signed catalog and revocation, and (0.8.10)
  which packages may be installed: only a LordOS-signed, unrevoked one (`sig_install_allowed`), never an unsigned,
  another author's or a Verified author's package.
- `build/pkgstate-test` (**11/11**, VM): the full flow install → "Modified by you" → restore →
  share (signed derivative) → update-by-key rule; since 0.8.10 also that the original kept at install is checked
  again (`pkg_keep_original_verified`: a file swapped after the check, or one that isn't LordOS's own, is not kept, so
  "Restore original" can't install it). Built with `LORD_SIGN_TEST`, `PKG_TEST_OFFICIAL=<key hex>` makes a test
  key official: 15/15 with a package signed by it, 14/14 with another author's, 12/12 unsigned (2026-11-30, in a
  scratch `HOME`).

## Trust levels

They are shown in the Store and in the install dialog:

| Level | When | Text |
|---|---|---|
| **LordOS** | signed with the official key (`server/src/sec/keys.h`) | "LordOS" (green) |
| **Verified author** | key listed in the signed catalog | "Verified author: <name>" (blue) |
| **Signed by <name>** | signed with an unknown key | "Signed by <name>" (gray) |
| **Unsigned** | has no `firma.json` | "Unsigned — only install from people you trust" (orange, warning) |

| | |
|---|---|
| ![unsigned](signing-unsigned.png) | ![revoked](signing-revoked.png) |
| An unsigned package warns before installing (until 0.8.9.6.3; see below) | A revoked package is not installed, with a clear message |

**Only the LordOS level installs (since 0.8.10).** For now LordOS doesn't install native apps from other
authors (maintainer's decision, 2026-11-30): `lpk_check` (`server/src/ui/js_sys.c`) refuses, in C and before anything
is written, every home `.lpk` whose level isn't **LordOS** or which is revoked (`sig_install_allowed`,
`server/src/sec/sign.c`), with `lpk.notLordOS` ("Apps from other authors can't be installed yet. This is planned for
LordOS 1.0."). That covers a first install and an update. Inspecting a package still works and reports
`installable`, so the Store shows the level and the reason with no Install button. The original kept for "Restore
original" is checked again once copied (`pkg_keep_original_verified`): it must be the package that was verified and be
installable, otherwise it isn't kept, so a file swapped between the check and the copy can't be installed later through
Restore. The other three levels are still
computed and shown, for apps installed before, which keep working and can be opened, restored and removed.
**Installing apps from other authors is planned for LordOS 1.0.** Packaged apps in `/usr/lib/lordos-apps/` (below)
are a separate path: a `.deb` installs them, and only for a key LordOS's own signed catalog lists.

A **packaged app** in `/usr/lib/lordos-apps/<id>/` must be a Verified author's: a key the catalog lists, not revoked, checked at every load over every file
([PACKAGED-APPS.md](PACKAGED-APPS.md)). Signed by any other key, or by the official one, or with no catalog, it doesn't load.

## Rules

- **Updates**: a new version must be signed with the **same key** as the installed one (like
  Android). An update with a different key is rejected (`pkg_check_update`).
- **Signed catalog** (`catalog.json` + `catalog.sig`): signed by the LordOS key, it carries the
  versions, sizes, hashes, the keys of verified authors and a **revocation list** of keys and
  packages. A revoked package is disabled with a clear message (`catalog_revoked`). The catalog in
  force is the valid one with the highest `serial` between `/usr/share/lordos/catalog.json` and
  `~/.local/share/lordos/catalog/catalog.json`.

## Modify, restore and share (the "business" idea)

- At install time, the **original `.lpk` is kept** in `~/.local/share/lordos/apps/.orig/<id>.lpk`.
- If the user **edits** the installed app, LordOS detects it through the hashes and marks it
  "**Modified by you**", showing which files changed (`pkg_status`).
- "**Restore original**" puts it back exactly as it was (`pkg_restore`).
- "**Share my version**" builds a new `.lpk` signed with the **user's own key** (generated the
  first time in `~/.local/share/lordos/keys/user.json`, permissions 600), with
  `basedOn: <id>@<version> by <author>` in the manifest, so credit is preserved (`pkg_share`). Since 0.8.10 such
  a version can't be installed (it isn't signed with the LordOS key) until apps from other authors are, in 1.0.

| | |
|---|---|
| ![modified by you](signing-modified.png) | ![restored](signing-restored.png) |
| "Modified by you": what changed, Restore and Share | "Fractal restored to the original" |

## Tools (`tools/lpk.mjs`)

```sh
node tools/lpk.mjs keygen [--name "Nombre"] [--out archivo]   # Ed25519 key pair
node tools/lpk.mjs <carpeta> [salida.lpk] [--key clave.json | --unsigned]   # package and sign
node tools/lpk.mjs sign <paquete.lpk> --key clave.json        # (re)sign
node tools/lpk.mjs verify <paquete.lpk>                       # show signature and hashes
node tools/lpk.mjs catalog <fuente.json> --key oficial.json [carpeta]   # signed catalog
```

`lpk.mjs` signs while packaging if given `--key`, `$LPK_KEY`, or if
`~/.config/lordos/lpk-key.json` exists. With `--unsigned` the result is "Unsigned" (still with
hashes).

### The LordOS key

Official packages (bundled apps, catalog) are signed with the **LordOS key**. Today there is only
one, the **development** key:

- its **public key** is in the repository: `packaging/keys/lordos-dev.pub`, and compiled into the
  binary in `server/src/sec/keys.h` (on purpose: no file in the home folder can add an official
  key);
- its **private key is NOT in the repository**: it lives on the development machine, in
  `~/.config/lordos-dev/lordos-dev.key` (permissions 600). **Do not commit private keys.**

For a public release, the final key is added to `keys.h` and the development one is removed.

### Release files

Every GitHub release file (the `.deb`, the ISO, the Raspberry Pi image) is listed with its SHA-256
in `SHA256SUMS`, and `SHA256SUMS` is signed with the LordOS release key:

- `SHA256SUMS.sig` = base64 of the 64-byte Ed25519 signature over the exact bytes of `SHA256SUMS`.
- Public key: `tools/release/lordos-release.pub.pem`, also embedded as `RELEASE_PUBKEY_PEM` in
  `tools/install/install.sh`.
- Fingerprint (SHA-256 of the DER public key):
  `c7155b8e6bbbb180f907381994d06af76d333016cd6f3facf67cadd053ea108e`
- Signing: `tools/release/sign-release.sh <release-dir>` writes `SHA256SUMS` and `SHA256SUMS.sig`
  and checks the result against the public key. The private key lives only on the maintainer's
  machine (`~/.config/lordos-release/release-ed25519.key.pem`, mode 0600), never in the repository
  or on a build VM. Keep an offline backup of it.
- The Debian installer refuses to install when the signature is missing or invalid, before the
  `.deb` is downloaded.
- Installed systems update from the signed APT repository on lordos.org (0.8.1), which has its own
  OpenPGP key (`packaging/keys/lordos-archive-keyring.gpg`), because APT needs OpenPGP; see
  [UPDATES.md](UPDATES.md).

Checking a download by hand (OpenSSL 3):

```sh
base64 -d SHA256SUMS.sig > SHA256SUMS.sig.bin
openssl pkeyutl -verify -pubin -inkey lordos-release.pub.pem -rawin -in SHA256SUMS -sigfile SHA256SUMS.sig.bin
sha256sum -c --ignore-missing SHA256SUMS
```

Each release also carries an SPDX SBOM (`lordos_<version>_<arch>.spdx.json`, from
`tools/release/make-sbom.sh`). It goes into the release folder before signing, so `SHA256SUMS` and
its signature cover it too. See [COMPLIANCE.md](COMPLIANCE.md).

The whole release process (changelog, tag, build, SBOM, signing and `gh release create`) is in
[RELEASING.md](RELEASING.md).

### The browser extension

(In development; `docs/PASSWORDS-BROWSER.md`, "Installing from Passwords".) LordOS's Passwords extension reaches Chromium and Google Chrome as
a CRX3 package signed with **a key of its own** (RSA 2048), which decides its id, `jdkpbifmlakdgfakopchnlcdolcaldka`. Whoever has it can
publish as us, so it is kept with the release keys, on the maintainer's machine only.

- **It signs once for each content, not at each build:** `tools/release/sign-extension.sh KEY.pem` says what it is going to sign (id, version,
  pages, permissions, the hash of every file), waits for "yes", signs and checks the result with the public half, the `key` of
  `assets/browser/passwords/manifest.json`. The signature is `assets/browser/passwords.sig.json`, in the repository.
- **A new content needs a new version** in that manifest, or it isn't signed: the browsers only replace a package for a higher one.
- **Every build** (`npm run build`) puts the package together from the files and checks it. The same files give the same bytes. Not signed,
  changed after or signed with another key: there is no package, and `REQUIRE_SIGNED_CODE=1 tools/iso/mkdeb.sh` stops.
- Firefox ESR takes the folder from a system folder of root's, without a signature.
- Tests make keys of their own (`server/tests/passwords_ext_test.mjs`).

## Verified system code (0.8.2)

The `.lpk` signing above covers apps installed by the user (for now only LordOS's own). LordOS's **own** code — the desktop,
the login screen and every native app — is checked too: lord-server refuses to run a bundle that no
longer matches the signed copy. This is phase 1 of 3 of "System apps immutable" (phase 3 brings
fs-verity and A/B system images).

### What is signed

`code-manifest.json`, at the root of the LordOS folder (`/usr/lib/lordos`; the repository root in a
development tree), lists the size and SHA-256 of every file LordOS runs as JavaScript:

| File | What it is |
|---|---|
| `themes/<theme>/assets/aquarium/*.glb` | (in development, the desktop cube) the Cube theme's fish models: lord-server reads them only through `codesig_load` (`server/src/cube/aquarium.c`, our glTF reader), so they are listed like code, in `lordos-themes`' manifest; only that folder and only `.glb` (docs/CUBE.md) |
| `themes/<theme>/theme.bundle.js` | the shell, the SDK, the React runtime and **every native app** (they are bundled into each theme), for `default` (Flow) and `greeter` (the login screen); since 0.8.9.6.3 Classic, Workspaces and Luna are listed by the `lordos-themes` package's own manifest instead (below, "Package manifests") |
| `assets/app-host.bundle.js` | React + SDK of isolated app processes (`lord-server --app <id>`) |
| `assets/browser/passwords/**`, `assets/browser/passwords.crx`, `.json` | (in development) LordOS's own extension for the browsers, which read it themselves: listed so that a changed file shows, not because lord-server loads it (below, "The browser extension") |
| `assets/sysapps/<id>/app.js` | system apps that run as their own sandboxed process (Passwords; Mail, Calendar, Contacts and Reminders since 0.8.2; System Information's Sandbox Probe `sysprobe` in 0.8.5) |

```json
{
  "format": 1,
  "kind": "lordos-system-code",
  "version": "0.8.2",
  "files": [
    { "path": "assets/app-host.bundle.js", "size": 433360, "sha256": "25d0b1ae…" },
    { "path": "themes/default/theme.bundle.js", "size": 1492265, "sha256": "f9546e6e…" }
  ]
}
```

`code-manifest.sig` is the base64 of the Ed25519 signature over the exact bytes of the manifest,
made with the **LordOS release key** (the same key as `SHA256SUMS.sig`, see "Release files" below).
The public key is compiled into lord-server (`codesig_release_key` in `server/src/sec/codesig.c`;
`build/codesig-test` checks it against `tools/release/lordos-release.pub.pem`), so no file on disk
can add a trusted key. The `kind` field keeps a signature made for another purpose from passing as
this one.

**Not listed, on purpose:** fonts, language catalogs, icons, images, Help articles, `theme.json`
and a system app's `manifest.json` (its window size; its permissions are decided by lord-server).
They are data read by bounded parsers, not code. A modified catalog can change what a text says
but cannot run anything; phase 3 (fs-verity over the whole system image) covers them.

`tools/code-manifest.mjs` writes the manifest (deterministic: the same bundles give the same bytes);
`npm run build` runs it after building, and removes a `code-manifest.sig` that no longer matches.

### Package manifests (0.8.9.6.3)

Approved by the maintainer on 2026-11-28 as a security exception (AGENTS.md, "Package manifests"). Classic,
Workspaces and Luna ship in their own Debian package, **`lordos-themes`** (`tools/iso/mkdeb-themes.sh`), so a newer
style can reach installed systems between LordOS releases, like `lordos-hwdata`. Its code is listed by its own
manifest, signed with **the same release key**:

```
/usr/lib/lordos/code-manifest.json              lordos: Flow, the login screen, the app hosts, the system apps
/usr/lib/lordos/code-manifest.sig
/usr/lib/lordos/code-manifest.d/lordos-themes.json   lordos-themes: themes/{classic,cube,luna,workspaces}/theme.bundle.js,
                                                      themes/cube/assets/aquarium/*.glb
/usr/lib/lordos/code-manifest.d/lordos-themes.sig
```

```json
{
  "format": 1,
  "kind": "lordos-system-code",
  "package": "lordos-themes",
  "version": "0.8.9.6.3+t1",
  "lordos": "0.8.9.6.3",
  "files": [
    { "path": "themes/classic/theme.bundle.js", "size": 4763211, "sha256": "a30f1fae…" }
  ]
}
```

The rules (`server/src/sec/codesig.c`, `pkgs`, `codesig_parse_pkg`, `pkg_login`, `pkg_reload_locked`, `check_rel`):

- **A fixed table compiled into lord-server** says which packages exist and where each may list code:
  `lordos-themes` → `themes/<id>/…` for `classic`, `cube` (in development), `luna` and `workspaces` only. Nothing in a file can add a package,
  an id or a path. Only `<root>/code-manifest.d/<package>.json` and `.sig` of a package in the table are read; any
  other file there is ignored. `tools/code-manifest.mjs` (`PACKAGES`) and `tools/iso/lordos-themes.ids` hold the same
  list, and `server/tests/codesig_pkgs_test.mjs` fails when they differ.
- **One path, one manifest.** A path in a package's territory is checked only against that package's manifest; every
  other path only against `code-manifest.json`. An entry of `code-manifest.json` inside a package's territory decides
  nothing (logged; `--check-code` fails on it).
- **Refused whole**, recorded as a modified component (`code: REFUSED code-manifest.d/lordos-themes.json: …`, the
  notification and About name it) and none of its files load, when a package manifest: lists a path outside its
  territory ("claims a core path", or one of another package's); has no `package` or another package's name; has no
  `lordos` version or a malformed `version`; has a bad signature, one by another key, or broken base64; is unsigned
  in a release build, or unsigned next to a signed `code-manifest.json`; is a link, not a regular file, over 1 MB, or
  its folder `code-manifest.d` is a link or not a folder. **The core state does not change**: Flow, the login screen
  and the apps keep loading.
- `code-manifest.json` may never carry `package` or `lordos`: a package's manifest, even well signed, never passes as
  the system's own (the whole system code is then invalid), and the system's never passes as a package's.
- **Coupling.** Each theme bundle embeds the SDK, the runtime and the native apps of the tree it was built from. A
  package's files are checked only while its `lordos` equals the `version` of the `code-manifest.json` in use;
  otherwise they are refused ("lordos-themes 0.8.9.6.3 was built for LordOS 0.8.9.6.3, not 0.8.10"). The packages
  say the same: `lordos-themes` Depends on `lordos (= <version>)` and Replaces/Breaks `lordos (<< <version>)`;
  `lordos` Recommends `lordos-themes` and Breaks `lordos-themes (<< <version>)`.
- **Why Flow stays in lordos.** With Flow and the login screen in `lordos` (which is `Protected: yes`), a desktop
  always starts: without `lordos-themes` (Recommends are optional, it can be removed), with it refused or built for
  another lordos, or halfway through an upgrade. Moving all four would leave a `lordos` without its recommends with
  nothing but the recovery screen. The session's fallback already goes to Flow, `Ctrl+Alt+Shift+Backspace`, the
  community themes' watchdog and the "theme moved" migration all go back to Flow, and lord-sessiond always asks for
  `themes/default`. A theme chosen in settings that is missing is simply not offered (`lord.themes.list` lists only
  readable bundles, `chosen_theme` keeps Flow); one that is refused falls back to Flow (`start_theme`); and since
  0.8.9.6.3 one that fails to start for any other reason (removed between the look and the read, or it threw) starts
  Flow instead of ending the session (`main.c`).
- **The policies match the core pair's:**

| `lord-server` build | `code-manifest.json` | Package manifest | Its themes |
|---|---|---|---|
| Release | signed, good | signed, good, built for this lordos | load (hashes checked) |
| Release | signed, good | missing (not installed) | not offered; refused if a bundle is there ("not installed"), Flow runs |
| Release | signed, good | unsigned, bad signature, outside its territory, not this lordos | refused whole, recorded; Flow runs |
| Release | missing, unsigned or bad | anything | nothing loads (state "invalid"), as before |
| Development | signed | unsigned | refused (a verified session never mixes in unsigned code) |
| Development | unsigned (`npm run build`) | unsigned | hashes checked, load |
| Development | unsigned | signed | the signature is checked; bad → refused |
| Development | none | anything | everything loads unchecked, as before |

- **Under a running session**, a package update replaces the pair: it is read again with the core pair's rules
  (`codesig_reload`): only in a verified session, from `code-manifest.d` under the root folder opened at login, both
  files and the folder root's and writable by nobody else, signed by the compiled-in key, inside its territory, never
  an older `version` than the one in use (dpkg's order: `0.8.9.6.3+t1` is newer than `0.8.9.6.3`), each pair read once,
  reads at least a second apart, and every accepted manifest counts towards the same 32 per session. A package
  installed after login is accepted the same way; one removed leaves its manifest in use (its files are gone).
  When the core moves to a new version first (dpkg's order), the package's themes wait, refused, until its own new
  manifest is read.
- **Version**: the package's (`<lordos version>`, or `<lordos version>+t<N>` for a rebuild of the same tree with newer
  themes between releases, `THEMES_SERIAL=N`).

`lord-server --check-code [<folder>]` checks the core pair and every package pair it finds (a refused one fails);
`--check-code <folder> --package lordos-themes [--require-signed]` checks only that package next to the core
manifest of the same tree (`mkdeb-themes.sh` does it). `lord.code.status()` gives `files` (every file in use) and
`packages: [{ name, version, signed, files, refused, reason }]`.

**Signing** is the same step as for the core manifest: `tools/release/sign-code.sh` writes and signs both, with the
same key. Between releases, `THEMES_SERIAL=<N> tools/release/sign-themes.sh` writes and signs only
`code-manifest.d/lordos-themes.json` as `+t<N>` and stops if `code-manifest.json` would change (then it is a release).
See [RELEASING.md](RELEASING.md), "lordos-themes".

### How lord-server checks it (`server/src/sec/codesig.c`)

- **Once per process**, before the first bundle: read `code-manifest.json` and `.sig` from the
  LordOS folder, verify the signature with the compiled-in key, then parse the manifest with the
  strict JSON reader (format 1, the right kind, relative paths without `.`/`..`, sorted and unique,
  64 lowercase hex digits, at most 4096 files and 1 MB). An isolated app's process does this before
  its sandbox is applied. Both files are read directly in that folder, never through a link
  (`O_NOFOLLOW`), regular files only.
- **After a package update under a running session** (since 0.8.9.5): before each
  bundle check lord-server compares the pair's identity (device, inode, size, change and modification
  times) with the one it read; when it changed, or when a bundle no longer matches, `codesig_reload`
  reads the pair again with the same reader and the same signature check, from the folder opened at
  login. The new manifest is used only if the session was verified, it is signed with the compiled-in
  key, the folder and both files are owned by root and writable by nobody else, and its `version` is
  not older (dpkg's order) than the one in use. Each pair on disk is read at most once, reads are at
  least a second apart, and at most 32 manifests replace the login one in a session. Otherwise the
  manifest read before stays and the refusal says why. The bundle is checked once more with the bytes
  already read. A development session (unsigned manifest) never reads a changed one: log in again.
- **Per bundle, lazily, when it is loaded:** the file is opened under the LordOS folder with
  `openat2(RESOLVE_BENEATH)` (no `..`, no link out of it), read whole from that one descriptor, and
  the SHA-256 of **exactly those bytes** is compared with the manifest; the same buffer is what
  QuickJS evaluates. Nothing is read twice, so there is no window to swap the file between the check
  and the use (no TOCTOU). Only the bundle that is used is hashed: the login screen hashes the greeter
  bundle, a session its theme, an isolated app the app host and its `app.js`.
- The SHA-256 is our own (`server/src/pkg/crypto.c`): portable C, unrolled, and on aarch64 the CPU's
  SHA-256 instructions when it has them (the Raspberry Pi 5; checked at run time, compared bit for bit
  with the C code by `build/codesig-test`). x86-64 uses the C code (its SHA extensions are not used
  until they are tested on such a CPU).

### States

| State | When | About shows |
|---|---|---|
| **Verified** | signed manifest, good signature, every loaded bundle matches | "Verified" (green) and "Signed by LordOS · N components" |
| **Development build** | no `.sig` (a development tree, `npm run build`), or no manifest at all, in a development build of lord-server | "Development build" (orange) and "Development build: the system code is not signed by LordOS." |
| **Modified** | a bundle does not match, or the manifest or its signature is bad | "Modified — not loaded" (red) |

In a development build with an unsigned manifest the hashes are still checked, so a modified bundle
is refused the same way. A **release build** (`make -C server RELEASE=1`) never accepts the
development state: without a valid signature nothing is loaded.

### When something does not match

- The bundle is **not run**. The refusal is logged (`code: REFUSED themes/default/theme.bundle.js:
  SHA-256 differs from the manifest — this LordOS component was modified and was not loaded` in the
  session log or the journal) and remembered for the session.
- **A theme:** at session start lord-server falls back to Flow (`default`), then Classic
  (`classic`); on a theme switch it keeps the last theme that loaded (since 0.8.5, so two refused
  switches in a row no longer leave the session without a theme). The desktop
  shows a notification: **"This LordOS component was modified and was not loaded"**, naming the file,
  with a Details button (About). The broken theme is not offered again in this session, unless a
  newer signed manifest is put in use (a package update, above).
- **Nothing left to load** (every theme, the login screen, or a bad manifest/signature): the built-in
  **recovery screen** — compiled into lord-server, so it is as trusted as lord-server itself — says
  what happened, lists the files and how to repair it (`sudo apt install --reinstall lordos`); in a
  session it has a Log Out button. Never a blank screen.
- **An isolated system app** (Passwords, Mail, Calendar, Contacts, Reminders): its window shows the same recovery screen instead of the app.

`lord.code.status()` (`ui/js_sec.c`) gives the SDK the state and the refusals; `sdk/codesig.js`
shows the notification. `lord-server --check-code [<folder>] [--require-signed]` checks a whole tree
the way a session would and exits 1 if anything is off (used by `tools/iso/mkdeb.sh`, and for
troubleshooting: `sudo /usr/lib/lordos/bin/lord-server --check-code`).

| | |
|---|---|
| ![modified](system-apps-modified.png) | ![recovery](system-apps-recovery.png) |
| One byte changed in the default theme: the Classic theme loads and says so | Every theme modified: the recovery screen |
| ![about verified](system-apps-about-verified-dark.png) | ![about development](system-apps-about-dev-light.png) |
| About: System app, Verified | About: Development build |
| ![app recovery](system-apps-app-recovery.png) | |
| Passwords' `app.js` modified: its window explains it | |

### System apps can't be removed

Every app in `apps/` is a **system app** (`system: true`, set by `tools/build-theme.mjs`; a
package can never claim it, `sdk/windows.js` `isSystemApp`). Store → Installed shows "System app —
part of LordOS" where a Linux app has Remove, and About shows a "System app" badge (since 0.8.8.8,
the ones LordOS can do without have Deactivate instead: they stay installed and verified,
see [PACKAGES.md](PACKAGES.md), "Store → Installed"). The `lordos`
Debian package is marked `Protected: yes` (Debian's field for packages the system needs), so the
Store's package engine refuses to remove it (`pkg.removeEssential`, the same rule as essential
packages) and dpkg wants `--force-remove-protected`. This part was checked in the code
(`status.c` reads the field into `IF_PROTECTED`, `resolve.c` refuses), not yet on an installed
0.8.2 `.deb`.

| | |
|---|---|
| ![store light](system-apps-store-light.png) | ![store dark](system-apps-store-dark.png) |
| Store → Installed: system apps can't be removed | The same in dark mode |

### Threat model

- **Protects against** a process running as the user (or as any non-root account) changing
  LordOS's code: it can't write `/usr/lib/lordos` anyway, and a copy elsewhere is never loaded
  (lord-server only runs files under its own folder, checked against the signed list). It also
  catches **offline modification** of the bundles or the manifest — a disk edited from another
  system, a corrupted or tampered image — and plain corruption, and it tells the user instead of
  running it.
- **Does not protect against root.** An attacker with root can replace lord-server itself (and its
  compiled-in key), or the kernel; no check inside lord-server can stop that. A development build of
  lord-server accepts an unsigned manifest by design, so swapping in a development build also needs
  root. Full protection of the system files against offline and root-level changes comes with phase 3
  (fs-verity and A/B system images, verified from boot).
- Fonts, catalogs and images are not covered (see above).

### Startup cost

Measured with the logs lord-server prints (`code: …`), 2026-10-19:

| Machine | Signature check (once per process) | Default theme (1.46 MB) | Login screen (431 KB) | Added to a session start |
|---|---|---|---|---|
| VM 118 (Xeon Silver 4108, 1.8 GHz; C SHA-256, 118 MB/s) | 5.1 ms | 13–26 ms | 3.9 ms | **18–34 ms** |
| Raspberry Pi 5 (Cortex-A76; SHA-256 instructions, 897 MB/s; C: 169 MB/s) | 5.3 ms | ≈1.6 ms | ≈0.5 ms | **≈7 ms** |

On the Pi the hashing speed and the Ed25519 time come from `build/codesig-test` run on the board;
the per-bundle figure follows from them. Evaluating the same theme takes 550–670 ms on the VM, so the
check adds 2–5 %. Wall-clock time from start to "theme loaded" on the VM (5 runs each) was within
noise of the build without the check (727–870 ms against 745–855 ms).

### The release flow

1. On the maintainer's machine: `npm run build`, then `tools/release/sign-code.sh` (regenerates
   `code-manifest.json`, signs it with `~/.config/lordos-release/release-ed25519.key.pem` into
   `code-manifest.sig` and verifies it against `lordos-release.pub.pem`; since 0.8.9.6.3 the same for
   `code-manifest.d/lordos-themes.json` into `.sig`). The bundles don't depend on
   the architecture, so one signature serves amd64 and arm64.
   (0.8.7) Then `tools/release/sign-hwsnapshot.sh`: it rebuilds
   `assets/hwreport/snapshot.json` (the tested-hardware catalogue's snapshot, `tools/hwreport/catalog.mjs`) and
   signs it the same way into `assets/hwreport/snapshot.json.sig`. lord-server verifies it in C
   (`sysreport/hwsnap.c`) before System Information shows any of it ([BENCHMARK.md](BENCHMARK.md), "0.8.7").
   It ships in its own package, `lordos-hwdata` (`tools/iso/mkdeb-hwdata.sh`; `REQUIRE_SIGNED_CODE=1` refuses a
   missing signature and checks it with `openssl` against `lordos-release.pub.pem`), which `lordos` depends on;
   `tools/release/apt-repo.sh` checks the signature again before adding that package to the repository, and a
   newer one can be published alone between releases ([RELEASING.md](RELEASING.md), "A newer hardware snapshot
   between releases").
2. The tree (with both files) goes to the build VMs; `make -C server RELEASE=1`.
3. `REQUIRE_SIGNED_CODE=1 tools/iso/mkdeb.sh` installs both files into `/usr/lib/lordos/` and runs
   `lord-server --check-code` on the staged tree: the `.deb` is not built if a bundle doesn't match
   or (release build) the signature is missing. (0.8.9.6.3) `REQUIRE_SIGNED_CODE=1 tools/iso/mkdeb-themes.sh <folder>`
   does the same for `lordos-themes` (`--check-code --package lordos-themes --require-signed`, next to the tree's
   signed `code-manifest.json`), and the ISO and the Raspberry Pi image install it with `lordos`. The ISO and the Raspberry Pi image install that `.deb`
   (`tools/rpi/build-img.sh` passes `RELEASE` and `REQUIRE_SIGNED_CODE` to its arm64 chroot), together with
   `lordos-hwdata` from `REQUIRE_SIGNED_CODE=1 tools/iso/mkdeb-hwdata.sh`. An x86-64
   host packaging an `server/build` already compiled for aarch64 can't run that `lord-server`, so it
   sets `CODE_CHECK_SERVER` to a `lord-server` built for the host from the same tree: the check reads
   only the bundles and the signature, which are the same on both architectures.

See [RELEASING.md](RELEASING.md), step 3.

### Testing it (development)

- `make -C server test` runs `build/codesig-test`: the parser, signatures (good, altered, other key,
  bad encodings, wrong kind), one modified byte, truncation, unlisted files, a link out of the folder,
  the development and release policies, the SHA-256 vectors on every path and the compiled-in key; since 0.8.9.6.3
  every refusal of a package manifest (each listed above), its policies and its reload; `build/codesig-fuzz` (ASan,
  UBSan) mutates core and package manifests and checks nothing outside the rules is ever accepted;
  `tests/codesig_pkgs_test.mjs` (the three tables agree, no overlap), `tests/themes_split_headless.sh` (a headless
  session with `lordos-themes` installed, missing, refused, not installed and built for another lordos: Flow always
  runs), `tests/mkdeb_themes_test.sh` (both `.deb`s from the tree, no file in both, the control fields, dpkg's upgrade
  in a scratch root) and `tests/sign_code_test.sh` (both signing scripts with a throwaway key).
- A **test build** can trust a throwaway key instead of the release key:
  `make -C server CODE_PUBKEY=<64 hex digits>` (refused together with `RELEASE=1`), and
  `CODE_PUB=test.pub.pem tools/release/sign-code.sh "$PWD" test.key.pem` signs with it. That is how the
  "Verified" screenshots above were taken on VM 118; the release key was not used.

## Files

| Path | What it is |
|---|---|
| `server/src/pkg/crypto.c` | SHA-256/512 and Ed25519 (verify and sign), our own |
| `server/src/sec/sign.c` | package and catalog verification, trust levels, revocation |
| `server/src/sec/pkgstate.c` | saved original, "Modified by you", restore, share, update rule |
| `server/src/sec/json.c` | strict JSON reader |
| `server/src/sec/keys.h` | official public keys |
| `server/src/ui/js_sec.c` | `lord.sign` for the SDK (status, restore, share, userKey) |
| `server/src/sec/pkgapp.c` | the third app root: the same check on a folder, a Verified author's key |
| `tools/lpk.mjs` | package, sign, verify, keygen, catalog and a signed tree for a packaged app |
| `packaging/keys/lordos-dev.pub` | development public key |
| `server/src/sec/codesig.c` | verified system code: the signed manifest and the check of each bundle at load time |
| `tools/code-manifest.mjs` | writes `code-manifest.json` (run by `npm run build`) |
| `tools/release/sign-code.sh` | signs it, and the package manifests, with the release key (maintainer's machine only) |
| `tools/release/sign-themes.sh` | (0.8.9.6.3) signs only `code-manifest.d/lordos-themes.json` as `+t<N>`, between releases |
| `tools/iso/mkdeb-themes.sh` | (0.8.9.6.3) builds `lordos-themes_<version>_all.deb` and checks it with `lord-server --check-code --package` |
| `tools/iso/lordos-themes.ids` | (0.8.9.6.3) the theme ids of `lordos-themes`, for the `.deb` builders |
| `sdk/codesig.js` | the "component was modified" notification and `codeStatus()` for About |
