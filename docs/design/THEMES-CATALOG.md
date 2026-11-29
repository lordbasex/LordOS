# The desktop styles catalog (design)

Status: design approved in outline by the maintainer on 2026-11-28 (the mockups and the points below); the tool, the
schema and the website are built on `feat/themes-catalog`. (2026-11-28) The two exceptions of §3.2 and §3.5 were
approved and phases 3 and 4 are built on `feat/appearance-catalog` (`server/src/ui/themecat.c`, `server/src/fetch/tcsvc.c`,
`apps/settings/Appearance.jsx`); the screenshots are kept in the protected `themes-catalog/shots/` folder rather than
`~/.cache` (§9), and the Privacy switch of §10 is not built yet. Everything marked **NEEDS MAINTAINER APPROVAL** is a new
security exception in the sense of AGENTS.md and must not be built until it is approved. Related: [THEMES-PLAN.md](../THEMES-PLAN.md)
(stage 3, "a theme store"), [THEMES-GUIDE.md](../THEMES-GUIDE.md) §6 (community themes from a file), [SIGNING.md](../SIGNING.md),
[WALLPAPERS.md](../WALLPAPERS.md).

## 1. What it is

**One catalog** lists every desktop style LordOS offers, official and community:

```
https://lordos.org/themes/catalog.json       the catalog (JSON, at most 256 KB)
https://lordos.org/themes/catalog.json.sig   base64 of the Ed25519 signature over its exact bytes (release key)
```

Two readers use it, the same file:

- **The website** builds the home's carousel and `/themes/` from it at build time (`web/lib/themes.mjs`).
- **LordOS, Settings → Appearance** (a later phase) fetches it, verifies it in C, caches the last good copy for offline
  use, shows the community styles next to the installed ones, and installs a community style's zip by its SHA-256 through
  the existing install-from-file path (lord-themec, `themestore.c`).

The styles themselves live in two repositories:

| Repository | Holds | In the catalog |
|---|---|---|
| `lordbasex/LordOS-themes-official` (renamed from LordOS-themes on 2026-11-28) | Flow (`default`), Classic, Workspaces, Luna: made by LordOS, vendored into LordOS by `tools/themes-sync.mjs` and signed by the code manifest | `official: true`, no zip: they come with LordOS |
| `lordbasex/LordOS-themes-community` (new) | Celeste (u/ExcuseOutside4981), Meridian (TarsiusDev), then anyone's | `official: false`, a zip: a GitHub release asset of that repository |

## 2. Format

The schema is [`themes-catalog.schema.json`](themes-catalog.schema.json) (JSON Schema 2020-12). `tools/themes-catalog.mjs`
validates every catalog it writes or checks against that file, plus the checks a schema can't express (§2.3).

### 2.1 Top level

| Field | Value |
|---|---|
| `format` | `1` |
| `kind` | `"lordos-themes-catalog"`: binds the signature to this purpose. The release key also signs `SHA256SUMS`, `code-manifest.json` and the hardware snapshot; a `kind` check keeps one of those from passing as a catalog and back. |
| `sequence` | an integer, one more at every publication; the rollback guard (§3.3) |
| `updated` | UTC, `YYYY-MM-DDThh:mm:ssZ`; the newest commit time of the two repositories when built |
| `expires` | `updated` + 90 days; after it LordOS still uses the copy but says it may be out of date (freeze guard) |
| `categories` | `[{ id, name: {lang…} }]`, at most 32; thematic only (Familiar, Productivity, Minimal, Retro, Anime). "Official" and "Community" are the `official` flag, not categories. |
| `themes` | at most 256 entries, the official ones first in the repository's order, then the community ones by id |
| `revoked` | optional: `[{ id, sha256, reason }]`, community archives withdrawn after review (`security`, `broken`, `license`, `author-request`) |

### 2.2 A style

| Field | Official | Community | Notes |
|---|---|---|---|
| `id` | ✓ | ✓ | `[a-z][a-z0-9_-]{0,25}`: lord-themec's id rule, lowercase. Flow's id is `default`. |
| `name`, `author`, `organization`? | ✓ | ✓ | one line, ≤ 80 (organization ≤ 60), no control or bidi-override characters (as `sdk/thememeta.js`) |
| `official` | `true` | `false` | |
| `license` | ✓ | ✓ | an SPDX expression |
| `version`, `minLordOS` | the LordOS release | the theme's own | `minLordOS` gates Install exactly like `theme.json`'s does today |
| `categories` | ✓ | ✓ | 1–6 ids from `categories` |
| `description` | ✓ | ✓ | `{ en, es, pt, … }`, ≤ 280 characters each |
| `points` | ✓ | ✓ | `{ en: [..], … }`, 1–5 lines of ≤ 90; every language the same count |
| `wallpaper` | ✓ | optional | the id in LordOS's wallpaper catalog the style shows until the person chooses one (§7) |
| `sketch` | optional | optional | `theme.json`'s sketch flags (`menubar`, `dock`, `taskbar`, `rail`, `pills`, `frame`), for drawn previews |
| `shots` | `{ dark?, light? }` | same | each `{ url, size, sha256 }`; the URL is `raw.githubusercontent.com/<repo>/<40-hex commit>/<folder>/screenshots/{dark,light}.{png,jpg}`, pinned to a commit so the bytes never change under the hash; ≤ 4 MB |
| `gallery` | optional `{ dark?: [..], light?: [..] }` | same | (0.8.9.6.3, additive) up to 8 more real screenshots per mode for lordos.org/themes/, each `{ url, size, sha256 }` like a shot, the URL ending `/screenshots/<mode>-<n>.{png,jpg}` with `n` counting from 1 in order (no gap); ≤ 4 MB each. lord-server checks them (`TC_GALLERY_MAX`) and leaves them out of Appearance's copy; `shots` stays the cover |
| `repo` | ✓ | ✓ | `https://github.com/<repo>/tree/<commit>/<folder>` in the right repository |
| `zip` | — (refused) | required | `{ url, size, sha256 }`; the URL is exactly `https://github.com/lordbasex/LordOS-themes-community/releases/download/<id>-<version>/<id>-<version>.zip`; ≤ 32 MB (lord-themec's limit) |

No field can carry anything else: the schema says `additionalProperties: false` everywhere, so the writer
(`tools/themes-catalog.mjs`) never publishes a tracking parameter, remote script, or "install hook". URLs are only ever
to the two repositories, by pattern.

**Compatibility: readers ignore unknown fields; incompatible changes bump `format`.** The writer is strict, the readers
are tolerant (0.8.9.6.3). lord-server (`server/src/ui/themecat.c`) ignores a field it doesn't know in any object of the
catalog (the top level, a category, a style, `shots`, `gallery`, a `{ url, size, sha256 }`, a `revoked` entry) and a
language it doesn't know in a text or `points`, so a catalog published with a new additive field (as `gallery` was)
still verifies on every LordOS already installed instead of being refused whole. Ignored means neither checked nor
kept: the copy for Appearance (`tc_clean_json`) has the known fields and languages only, never an unknown one. Every
known field keeps its strict check, a known field never gets looser because an unknown one is beside it, and every
limit still covers what is ignored (256 KB for the whole catalog, the reader's nesting depth, a key given twice
refused). This is safe because the catalog is Ed25519-signed with the release key and its `sequence` and `expires` are
checked (§3): only the maintainer can add a field. A change that older readers must not accept (a field whose meaning
they would get wrong if they skipped it, a new required check) bumps `format`, which stays the hard break: a catalog
of any other `format` is refused whole. Appearance's model (`sdk/themecatalog.js` `mergeStyles`) reads only the fields
it knows too.

### 2.3 Checks beyond the schema (`checkCatalog`)

Unique theme and category ids; categories that exist; an official style has no zip and a community one must have one;
the zip URL names the same id and version; `repo`, `shots` and `gallery` in the repository that matches `official`
(each gallery picture `screenshots/<mode>-<n>` in its place in the list); `points` the
same length in every language; the order (official first, then community by id); a revoked archive is not listed;
`expires` after `updated`; at most 256 KB. `--release` adds: every text in all 35 languages, at least one screenshot,
every file committed at the clone's HEAD, every zip present, no `--extra` folders.

### 2.4 Translations (the "all languages" rule)

The business rule (2026-11-12, docs/TRANSLATING.md) is that every interface language is complete. The catalog's texts
are interface text in Appearance, so:

- Each style's texts live **with the style**, in its folder: `listing.json` (`categories`, `description`, `points`, and
  `wallpaper`/`sketch` when `theme.json` doesn't say them), in all 35 languages; it is repository data, never packaged
  (lordos-theme-kit ignores it) nor copied into LordOS (`tools/catalog.mjs` in LordOS-themes-official lists it as a doc).
  A draft under review can be passed with `--listings <dir>` (`<dir>/<id>.json`). The category names are in
  `tools/themes-catalog/categories.json` here.
- **en, es and pt are required** for any catalog (the website's languages; the author writes en, the review adds es/pt).
- **A published catalog (`--release`) needs all 35.** For an official style that is LordOS's own translation work, in
  the same piece of work as any text change. For a community style the author writes English (and any language they
  know); LordOS's maintainers fill the rest when they accept it (the same agent translation pass as `assets/locales`),
  and the PR isn't merged until `check --release` passes.
- Appearance shows the person's language, else English: a fallback for safety only, never a planned state.
- The website uses en, es and pt only, like every site page.

### 2.5 What a style's settings show (`supports`, 0.8.9.6.3)

A style's page in Appearance (General, Windows, "‹Style› Options", About) and Desktop & Dock offer LordOS's generic
settings only when the style's `theme.json` `"supports"` lists them (the vocabulary and what each name asks of the code:
`THEMES-GUIDE.md`, "theme.json"). The catalog doesn't carry the field: it is the installed theme's word, read from its
own `theme.json`, so a style listed here but not installed shows only the settings every style follows (mode, Reduce
motion, scroll bars, wallpaper, ❖ + drag, desktops), as does a community style made before 0.8.9.6.3. The hero's
**Preview: Dark / Light** control (it replaced the "Mode" control of the first mockup, which looked like the system's
mode) switches only the pictures of the hero and the cards; the system's mode stays in General.

## 3. Signing and verification

### 3.1 The key

The **LordOS release key** (Ed25519; public key `tools/release/lordos-release.pub.pem`, compiled into lord-server as
`codesig_release_key`). No new key: the catalog is the same trust decision as the release itself, and the maintainer
signs on his LordOS with `tools/release/sign-themes-catalog.sh` (written; never run by an agent), which first runs
`themes-catalog.mjs check --release`, then signs and checks the signature with the public key. The private key never
leaves that machine.

THEMES-PLAN stage 3 suggested a separate store sub-key. It isn't needed for this design: the catalog doesn't sign theme
**code**, it lists hashes of source zips that LordOS still builds and confines itself (§4); a compromise of the catalog
alone can't run anything with more than a community theme's rights. If the maintainer prefers a sub-key anyway, it is
one more compiled-in key and nothing else changes.

### 3.2 Where it is verified: C, never JS

**NEEDS MAINTAINER APPROVAL** (new native API and a new use of `lord-fetch`):

- `lord.themes.catalog()` (in `server/src/ui/js_theme.c`, desktop session only, never through the broker, never a
  community theme's `lord`): lord-server fetches both files through the existing **`lord-fetch`** helper (OpenSSL lives
  there, never in lord-server), from the fixed URL compiled in (`https://lordos.org/themes/catalog.json` and `.sig`;
  no URL from JS), at most 256 KB and 128 bytes, a 20 s timeout.
- It verifies the Ed25519 signature over the exact bytes with the compiled-in key (`server/src/pkg/crypto.c`, as
  `codesig.c` does), then parses with the strict reader (`server/src/sec/json.c`) and re-checks in C the limits of
  §2: kind, format, sizes, the id, URL and hash patterns, `official` against the repository, a zip only for community.
  A field or language it doesn't know is ignored (§2.2); another `format` is refused.
- JS receives a **cleaned copy** (plain values, known fields only, no URLs it can use to make LordOS fetch anything; the
  screenshot and zip fields are reduced to an opaque index). JS never sees a catalog that didn't verify.

### 3.3 Rollback and freeze

- lord-server keeps, per user, `~/.local/share/lordos/themes-catalog/` (0700): `catalog.json`, `catalog.json.sig`
  (the last good pair, re-verified at every read) and `state.json` (`{ "sequence": N, "sha256": … }`, the highest
  accepted). This folder joins `fsops_protected` (a JS write could otherwise put an older signed pair back).
- A fetched catalog is accepted only if `sequence` > the stored one, or equal **and** byte-identical. Lower: refused
  ("an older catalog"), the cached one stays.
- `updated` later than now + 1 day (a wrong clock): accepted but logged. `expires` in the past: shown with "This list
  may be out of date" and Install still works (hashes are still exact); `revoked` is always applied.

### 3.4 A bad signature, or none

Nothing from it is shown or used. Appearance keeps the cached catalog (if any) and says "Couldn't check the list of
styles; showing the last one checked" (or, with no cache, "Couldn't load the list of styles"), with Try Again. It is
logged (`themes-catalog: signature doesn't verify`). No retry storm: at most one fetch per 6 hours unless the person
presses Try Again.

### 3.5 Installing a community style from the catalog

**NEEDS MAINTAINER APPROVAL** (`lord.themes.installFromCatalog(id)`): JS names an id only. lord-server looks it up in
the verified catalog it holds, takes the zip's URL, size and SHA-256 from there (never from JS), refuses if
`minLordOS` is newer than this LordOS or the id is an official one or revoked, downloads through `lord-fetch` (only
`github.com/lordbasex/LordOS-themes-community/releases/download/…` and GitHub's redirect host for release assets),
at most the catalog's size, into a 0600 temporary file, compares the SHA-256, and only then hands the descriptor to the
**existing** path: lord-themec (sandboxed, builds from source) and `themestore.c`. Everything after the download is
today's install-from-file: the trust sheet ("This theme isn't from LordOS"), the restricted realm, the watchdog.
`install.json` gains `source: "catalog"`, the zip's SHA-256 and the catalog sequence, so Appearance can offer
**Update** (a newer version listed) and act on `revoked` (turn it off with a notice, as THEMES-PLAN stage 3 says).

Screenshots shown in Appearance are fetched the same way (by index, size and hash from the catalog) and decoded by the
image decoder lord-server already uses for wallpapers only after the hash matches, so a hostile server can't feed the
decoder arbitrary bytes.

## 4. Threat model in one table

| Attack | Result |
|---|---|
| lordos.org or its CDN serves a modified catalog | the signature fails; the cached one stays |
| an older, validly signed catalog is replayed (to resurrect a revoked theme) | refused by `sequence` |
| GitHub serves a different zip or screenshot | the SHA-256 differs; nothing is kept or decoded |
| the catalog's signer is compromised | the worst it can list is a community zip, which LordOS still checks with the kit's static checks, builds itself and runs in the restricted realm after the person confirms; official styles never come from the catalog |
| a community author pushes a malicious update | it is not in the catalog until review re-runs the checks and the maintainer signs a new catalog; revocation turns installed copies off |
| JS asks for another URL | there is no parameter for one |

## 5. Publishing flow

1. **Author PR** to `LordOS-themes-community`: the theme's folder (`theme.json` with `"community": true`, source,
   `locales/`, `LICENSE`, `PROVENANCE.md`, `listing.json` in English at least, `screenshots/dark.png` and
   `light.png`: 1280×800 or larger, 16:10, **with an app window open**, not an empty desktop).
2. **CI** in that repository (GitHub Actions, no secrets): lordos-theme-kit's `check.mjs --strict` on the folder,
   `package.mjs` to prove it packages, the listing's shape (`themes-catalog.mjs check` on a dry-run catalog), the
   screenshots' size and format. No code from the PR runs with any secret.
3. **Review and approval** by the maintainer (the human review THEMES-PLAN stage 3 requires: provenance, licence,
   what it draws, what it reads). Maintainers add the missing languages.
4. **Release asset**: after merge, a maintainer runs the kit's `package.mjs` on the merged commit (reproducible: sorted
   entries, fixed timestamps) and creates the release `<id>-<version>` with `<id>-<version>.zip` (`gh release create`
   in that repository; a maintainer action, not CI with a token, so a PR can never publish).
5. **Regenerate**: `node tools/themes-catalog.mjs build --official <clone> --community <clone> --dist <zips> --release`
   in LordOS, which writes `web/content/themes/catalog.json` with `sequence` + 1 and prints its SHA-256 and what to sign.
   `--site-shots <dir>` copies the captures for the site (`web/content/themes/shots/<id>-{dark,light}` and the gallery's
   `<id>-<mode>-<n>`, kept as WebP: convert the copied PNGs with `cwebp -q 88` and remove them). The gallery pictures
   are taken with `server/tests/theme_gallery_headless.sh <id or community folder> <out> en dark|light`
   (`SCENE_SIZE` 1920x1080 by default): the real lord-server-test, headless on the CPU path, runs the real theme (a
   community one installed as LordOS installs its zip, in its restricted realm) with a demo identity (no real account,
   host name, disks, network addresses, Linux apps or downloaded wallpapers), and `theme_gallery_scene/conduct.py`
   opens the launcher and the quick settings with a real pointer and keyboard through the test hooks (per-theme steps
   in `theme_gallery_scene/plans.json`). Every picture is looked at before it is committed.
   URLs are pinned to each clone's HEAD, which `--release` requires to be on a remote-tracking branch (pushed), or with
   `--pin-official <commit>` / `--pin-community <commit>` to an older published commit when HEAD only adds texts that
   aren't pushed yet: the pin must be an ancestor of HEAD and every screenshot the same blob at both (the first catalog,
   sequence 1, was built that way: listings at local commits, URLs at the published `7e899f8` and `df80879`). Commit it.
6. **Sign** on the maintainer's LordOS: `tools/release/sign-themes-catalog.sh` → `catalog.json.sig`. Commit the
   signature (it is public).
7. **Deploy**: `node web/build.mjs` verifies the signature with Node's Ed25519 and copies the pair into
   `dist/themes/` (an unsigned catalog builds the pages but is never copied); `tools/web/deploy.sh` verifies it once
   more with `openssl`, uploads it with `no-cache`, and never deletes it in its `--delete` pass, so a later build without
   a signature keeps the published one.

The same flow covers official styles, minus the zip: a release of LordOS-themes-official updates its entries.

## 6. The official `lordos-themes` APT package (plan)

Today the official styles are vendored in `themes/<id>/` (`tools/themes-sync.mjs`), bundled by `tools/build-theme.mjs`
(each bundle carries React, the SDK and every native app), listed in `code-manifest.json`, and shipped inside the
`lordos` package. To update a style between releases, the plan is a separate `lordos-themes` package
(`Architecture: all`), like `lordos-hwdata`.

**NEEDS MAINTAINER APPROVAL — per-package signed code manifests in `codesig.c`:**

- Next to `code-manifest.json`, a folder `code-manifest.d/` under `/usr/lib/lordos/` holds one pair per package:
  `lordos-themes.json` + `lordos-themes.sig`, `kind: "lordos-system-code"`, plus `"package": "lordos-themes"`.
- A compiled-in table says which package may list which paths: `lordos-themes` → `themes/<id>/theme.bundle.js` for ids
  other than `greeter` (the login screen stays in `lordos`). A package manifest listing anything else is refused whole.
- A path may be listed by exactly one manifest (the main one stops listing the official theme bundles). Each pair is
  read with today's rules (O_NOFOLLOW, root-owned, size limits, the same signature check with the release key), and the
  "not older" rule of `codesig_reload` applies per package.
- `lord-server --check-code` checks every pair; `tools/code-manifest.mjs` writes them; `tools/release/sign-code.sh`
  signs them all.

**Coupling, honestly:** a theme bundle contains the SDK and the apps of the release it was built with, so
`lordos-themes` must be built from the same LordOS tree as the `lordos` it runs with: `lordos-themes` version
`<lordos version>+t<N>` with `Depends: lordos (= <lordos version>)`, and `lordos` `Depends: lordos-themes (>= <its
version>), lordos-themes (<< <next>)`. A between-release update of a style is then a rebuild of the same tree with the
newer `themes/<id>/` snapshot, a new `+t<N+1>`, signed and published alone to the APT repository (as a newer hardware
snapshot is). The packaging scripts (`tools/iso/mkdeb.sh`, a new `mkdeb-themes.sh`, `apt-repo.sh`) follow.

## 7. A default wallpaper per style

Coordinated with the agent moving Celeste (decision of 2026-11-28): **`theme.json` declares
`"wallpaper": { "id": "<LordOS wallpaper catalog id>" }`**, applied only while the person hasn't chosen a wallpaper
(`settings.wallpaper` is `null`, per display `settings.wallpapers[connector]` absent). That agent implements it in the
theme repositories and in LordOS. Notes for that work:

- `sdk/thememeta.js` reads `wallpaper.default` today (Workspaces: `{ "default": "cyberpunk-panorama", "slideshow": true }`);
  it should read `id` and keep `default` as an alias, and the tool here reads both.
- Proposed defaults (in the catalog fixture): Flow `lumo-celestial`, Classic `royal-waves`, Workspaces
  `cyberpunk-panorama`, Luna `abstract-07-paper-hills`, Celeste `anime-15-shooting-stars`. Meridian uses its own
  pictures (its option `wallpaper: meridian`), so its entry has no `wallpaper`.
- The last two are **catalog stills**, not shipped pictures: they are downloaded on demand (`wallpaper-get`). Until
  the file is there the style must show a shipped fallback (its tokens' default), and Appearance can start the
  download when the style is applied. Shipping those two stills in the package is the simpler alternative (≈ 2 MB).
- A person's choice always wins: choosing a style never writes `settings.wallpaper`; the style's default is computed at
  draw time (`wallpaperIdFor(s, d, tokens.defaultWallpaper)`, as today).

## 8. Migration from today's bundled styles

- **Official styles** keep shipping in `lordos` until the `lordos-themes` package is approved and built (§6); nothing
  changes for people meanwhile.
- **Celeste** leaves the official styles (the other agent's branch `feat/celeste-community`). A person whose
  `settings.theme` is `celeste` after the upgrade has no official Celeste: a per-user migration in `sdk/settings.js`
  `MIGRATIONS` should switch them to Flow once and show one notification, "Celeste is now a community style", with
  **Install** (the catalog path, once built; until then a link to `/themes/#theme-celeste` and the .zip). Their
  `themeOptions.celeste` stay, so a later install picks them up.
- **Community styles installed from a file** keep working; Appearance matches them to catalog entries by id and
  SHA-256 when it can (to offer updates), and never replaces one without the person's Update.

## 9. Offline and caching

- Appearance works fully offline with the installed styles; the catalog part shows the cached copy, or nothing with
  one line saying it needs the network.
- The cache is refreshed when the person opens the community part of Appearance, at most every 6 hours (an
  `If-None-Match`/`If-Modified-Since` request when the server supports it), never in the background, never at login.
- Screenshots are cached by SHA-256 (`~/.cache/lordos/themes-catalog/<sha256>.png`, at most 64 MB, oldest first).

## 10. Privacy

- No account, no identifier, no cookie, no query string, a fixed `User-Agent: LordOS` (as other `lord-fetch` uses).
  The site and the catalog have no analytics fields (the schema the writer checks forbids unknown fields; a reader
  ignores one and never hands it on, §2.2).
- Nothing is fetched until the person opens the community part of Appearance; a zip is downloaded **only** when they
  press Install. GitHub sees the download as any download (its own privacy terms); lordos.org's CloudFront logs see
  the catalog request like a page view (docs/legal "Cookies and statistics").
- Settings → Privacy gets one switch, "Show community styles from lordos.org" (on by default, off hides the section
  and stops the fetch). The firewall attributes the requests to `lordos:store`, like the Store's.

## 11. Phased plan (agent hours, at our pace)

| Phase | What | Estimate |
|---|---|---|
| 0 (done here) | schema, tool, tests, fixture, signing script, deploy and build checks, the website (carousel + `/themes/`) | — |
| 1 | community repo: CONTRIBUTING, listing.json per style, CI workflow, the first two release assets (Celeste, Meridian after TarsiusDev agrees), the first signed catalog (maintainer signs) | 3–4 h |
| 2 | `theme.json` `wallpaper.id` and the default-wallpaper logic (other agent, in progress) | 2–3 h |
| 3 | C side: fetch, verify, cache, rollback state, `lord.themes.catalog()` + tests (`build/themecat-test`: good, altered, other key, other kind, older sequence, oversized, expired) — **needs approval** | 6–8 h |
| 4 | Appearance: community section, cards from the catalog, Install / Update / revoked notice, offline states, Privacy switch, 35 languages; `installFromCatalog` + tests — **needs approval** | 8–10 h |
| 5 | `lordos-themes` package and per-package code manifests in `codesig.c` + packaging scripts + tests — **needs approval** | 8–12 h |
| 6 | QA on the VM (Hands, human mode): install, update, revoke, offline, bad signature, RTL; real captures | 3–4 h |

## 12. Files

| Path | What |
|---|---|
| `docs/design/themes-catalog.schema.json` | the format |
| `tools/themes-catalog.mjs` | build and check (`server/tests/themes_catalog_test.mjs`) |
| `<theme folder>/listing.json` (in the theme repositories), `tools/themes-catalog/categories.json` | each style's texts; the category names |
| `tools/release/sign-themes-catalog.sh` | signs on the maintainer's machine |
| `web/content/themes/catalog.json` (+ `.sig` when signed) | the catalog the site builds from and publishes |
| `web/content/themes/shots/` | the site's copies of the captures and the gallery (`--site-shots`, as WebP) |
| `server/tests/theme_gallery_headless.sh`, `server/tests/theme_gallery_scene/` | the gallery pictures, taken headless |
| `web/lib/themes.mjs`, `web/src/themes.{html,css,js}` | the carousel and `/themes/` |
