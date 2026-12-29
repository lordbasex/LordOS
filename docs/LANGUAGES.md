# Language and region in LordOS

LordOS handles language across the whole system, not just in the interface. It ships complete in
**English, Spanish, Portuguese, French, Italian and Lithuanian**, and, since 0.8.8.9-beta, in 29 more
languages, each one complete too (every one of the 12,486 keys; see "26 languages from lordos.org's visitors" and
"Catalan, Filipino and Swahili":
Indonesian, Japanese, German, Hindi, Malay, Bengali, Simplified and Traditional Chinese, Ukrainian, Polish, Arabic,
Vietnamese, Swedish, Greek, Dutch, Turkish, Hungarian, Persian, Russian, Romanian, Finnish, Urdu, Bulgarian, Korean,
Thai and Azerbaijani; then Catalan, Filipino and Swahili), and since 0.8.10.3 in **Spanish (Spain)**,
`es-ES` (see "Spanish (Spain)" below): 36 languages. The project's rule (maintainer's business rule, 2026-11-15) is that a language
ships complete, never partial, and that every text added or changed in English reaches every language in the same
release or pre-release. More languages are added with packs, without touching code.

**Settings → Language & Region → Preferred languages** lists English, Español (Argentina) and Português by
default. The section's header says how many languages LordOS is in ("LordOS is in 36 languages"), counted from the
languages the session really has (the bundled ones translated in full, the number lordos.org/language gives; never a
number written in the page). Each row names the language in itself and in English, and says its place: **Primary**,
**Second**, **Third**, and nothing from the fourth on (the SDK has no ordinal numbers). Under the rows, buttons with
their names (since 0.8.10; until then two unlabeled **+** and **−** icons and two arrows, and five requests in three
days for languages LordOS already had): **Add language…** opens the list of the other bundled languages (such as
Français, Deutsch or 日本語) and the installed packs, with a search field that has the keys; the one picked goes first
and becomes LordOS's language. **Remove** takes the selected one out (off when it is the only one), **Use as primary**
puts the selected one first (off when it already is), and **↑ ↓** (Move up, Move down for a screen reader and for
Hands) reorder them. In a narrow window the bar wraps onto a second line. The first language is the one of
LordOS and its apps (the login screen keeps the one chosen on it); when a text isn't translated the next ones are tried in
order, then English (`settings.languages`, `sdk/i18n.js`). The **Add language…** list also names the languages
LordOS isn't translated into yet (`sdk/langnames.js`): picking one says so and where to ask for it.
Until the person picks a region with **Region → Change…**, the region follows the first language: when the first
language changes, a `LANG` of the person's own in `~/.config/locale.conf` moves to a region of the new language (one
already in that language stays, es_MX for Spanish; else the computer's `LANG` when it is in that language; else the
language's own region, it_IT for Italian), and that is never saved as a choice, so making Spanish first again brings
es_AR back (`apps/settings/langmodel.js` `followRegion`; until build 228 of 0.8.10 the first move was saved and the
region stayed on the added language's). A region picked with Change… is saved (`settings.region`) and no language
change moves it.
The card under the list, **Isn't your language here?**, has two links: **See all 36 languages** opens the same list
with every language, the ones already in the person's list too (marked "already in the list"; picking one only selects
its row), and **Ask for a language** opens [lordos.org/language](https://lordos.org/language/) in the default browser,
at the part that explains how languages are chosen and holds the request form's button; without a browser the page
says so and gives the address. The rules (the count, the places, when each button is on) are
`apps/settings/langmodel.js`, tested by `server/tests/lang_model_test.mjs`; the page is checked by the headless scene
`server/tests/settings_language_scene` (es, en, ar, fr and de).
The login screen's language button (a globe and the language's name) shows English, Español (Argentina) and
Português first and then the other languages LordOS ships. The list is never taller than the main display
allows and scrolls (the wheel, its bar, ↑ ↓, Home, End, Page Up and Page Down, a name's first letters; Enter
chooses, Esc closes), and it opens with the language in use in sight (`themes/greeter/popup.js`; since
0.8.10, GitHub #337: with 35 languages the first rows were above the top of a 768 or 1080 px display).

**The login and lock screen's language** (`themes/greeter/language.js`, since 0.8.10, GitHub #341) is the
computer's: `LANG` of `/etc/default/locale`, which the installer, the Raspberry Pi's first start and Settings →
Language & Region → System write and lord-sessiond sends in every hello, so a change there shows on the login
screen within 10 seconds, without a restart. A language picked from the screen's own button wins over it and is
kept in the screen's settings as `loginLanguage` (the screen runs as `lordos-greeter`, home
`/var/lib/lordos-greeter`); picking the computer's own language there removes the pick, so the screen follows the
computer again. English is shown when the computer's language is one LordOS doesn't ship, or a partial one
without the screen's texts yet. Before, the first language the screen worked out was saved as if it had been
picked, and the computer's was never read again. After the update a saved language without `loginLanguage` counts
as worked out, not picked: the screen shows the computer's language, also where someone had picked another one on
the login screen before (nothing told the two apart; they pick it once more).

| Layer | What it does | Where |
|---|---|---|
| LordOS interface | Theme, app and SDK text with `t('key')`; plurals; dates and numbers | `sdk/i18n.js`, `assets/locales/` |
| User region | `LANG`/`LC_*` in `~/.config/locale.conf`; inherited by shells (and by Linux apps in M6) | `server/src/ui/js_sys.c` |
| glibc regions | generates `es_AR.UTF-8`, `pt_BR.UTF-8`… (`locale-gen`), system default region | helper `server/src/admin.c` |
| Program messages | Debian's translations (gettext): `ls`, `date`, `man`… come out in the chosen language | Debian |
| Keyboard | every XKB layout via libxkbcommon: variants, AltGr, dead keys, compose | `server/src/keyboard.c`, `sdk/keyboard.js` |
| Time zone | `timedatectl set-timezone` (or `/etc/localtime`) | helper `server/src/admin.c` |
| Debian language packages | manpages, hunspell, aspell, hyphen, mythes, fonts for the script and the input method dictionary | helper `server/src/admin.c` |
| Complex scripts | right to left (bidi), Arabic forms, marks, CJK, per-script font fallback | `server/src/ui/bidi.c`, `shape.c`, `otf.c`, `textlayout.c` |
| Mirrored interface | with Arabic, Hebrew, Persian… the whole interface runs right to left | `direction` in `layout.c`, `sdk/i18n.js` |
| Input methods | Korean (hangul), Japanese (kana + SKK), Chinese (pinyin) | `server/src/ime.c`, `sdk/ime.js` |
| On-screen keyboard | shows the active XKB layout and sends real key codes, so layouts, dead keys and input methods work on it | `sdk/osk.js`, `ON-SCREEN-KEYBOARD.md` |

Everything is managed from **Settings → Language & Region** and **Settings → Keyboard**.

The Region list names each glibc region by its language and its country in the interface language, "Basque · France
(eu_FR)" (GitHub #239; `sdk/localename.js` `regionLabel`), so the regions of one country can be told apart. The
country names are the `countries` catalog; the language names are the `languages` catalog, written for every interface
language by `tools/gen-language-names.mjs` from Unicode CLDR (Node.js's ICU) for each language glibc has a region for.
Run it again with the newest Node.js when a language is added.

## Screenshots (VM, real lord-server)

| | |
|---|---|
| ![pt](terminal-portuguese-locale.png) | ![shell](language-region-portuguese-shell.png) |
| Terminal in Portuguese (menus adjust to the text length) | With `pt_BR.UTF-8`: `date`, `ls` and `printf` respond as in Brazil |
| ![en](language-region-english.png) | ![terminal-en](terminal-english-locale.png) |
| English interface with pt_BR region: English names, Brazilian numbers and date | Terminal preferences in English |
| ![packages](language-pack-install.png) | ![xkb](keyboard-layouts.png) |
| Installing the Debian packages for pt_BR (live apt output) | Brazilian layout (XKB): ´+a = á, ç, ~+a = ã |
| ![fr](language-pack-french.png) | |
| A language pack built with `i18n-pack` and added from Settings (French, before it became a built-in language) | |

## Interface text

```js
import { t, useLocale, formatDate, formatTime, formatNumber } from '@lordos/sdk';

t('files.items', { count: 3 })     // "3 elementos" / "3 items" / "3 itens"
t('about.version', { v: '0.5.0', m: 'M5' })
formatDate(new Date(), 'long')     // "jueves, 15 de octubre de 2026"
formatNumber(1234.5, 2)            // "1.234,50" (es_AR) / "1,234.50" (en_US)
```

- The key is `namespace.rest`; the namespace is the file: `t('terminal.action.newTab')` lives in
  `assets/locales/<language>/terminal.json` under `"action.newTab"`.
- A value can be text or a plurals object (`{ "one": "…", "other": "…" }`, plus
  `few`/`many`/`two`/`zero` depending on the language). The forms are exactly the ones the language's rule
  gives (`sdk/plurals.js`; `other` is always allowed): Japanese writes only `{ "other": "…" }`, Russian
  `one`/`few`/`many`, Arabic all six. `node tools/i18n-check.mjs` fails on a missing or foreign form. Variables: `{name}`.
- If a key is missing in the chosen language, English is used; if it's missing there too, the key itself.
- App names come from `apps.json` (`appName(app)`); if there is no translation, from
  `manifest.json` (whose `name` and `description` are English).
- **English is the default language** and the fallback: a new user, the greeter, the live system
  (unless GRUB's Español (Argentina), Português or Français entry passes `lordos.lang`; Italian is chosen in Settings, the boot menu has no room for another entry) and the installer start in English.
  A language saved in `settings.json` is always kept.
- Changing the language remounts the whole interface. Windows, tabs and sessions live in stores
  and are kept. That's why lists containing text can't be module-level constants: they are built
  in a function or at render time.
- QuickJS has no `Intl`: the plural rules (`sdk/i18n.js`) and the formats (`format.json`) are our
  own.

### Error and status messages

The server never sends prose to the interface. Every error that can reach the UI (an `ERR` line of
the privileged helper, a `lord.*` exception, an error field of an event) is a **code line**
(`server/src/errcode.h`):

```
pkg.removeEssential name=dpkg
sys.writeFailed path=/etc/locale.gen
fs.readFailed path=/home/ana/a%20b.txt errno=ENOENT
```

`code` is `module.camelCase`; parameter values are percent-encoded (space, `%`, `=`, `"`, control
characters). The UI shows `t('errors.<code>', params)` (`assets/locales/<lang>/errors.json`);
statuses (`OK`/`LOG` lines) use `status.json`. Two parameters are special: `errno=ENOENT` becomes
the translated description (`errors.errno.ENOENT`) and `reason=<code line>` is a nested code.

- C: `admin_err("pkg.x", "name", n, NULL)` / `admin_ok(…)` / `admin_log(…)` in the helper,
  `lerr_set(err, sizeof err, "pkg.x", "name", n, NULL)` for error buffers, and
  `js_throw_code(c, "fs.x", "path", p, NULL)` / `js_throw_line(c, err)` (`server/src/ui/js_err.h`)
  for exceptions. Numbers with `lerr_int(n)`, errno with `lerr_errno(errno)`.
- JS (`sdk/errors.js`): `admin.run()` rejects with an `Error` whose message is already translated
  and that has `.code` and `.params`; `lord.*` exceptions too (the SDK registers
  `globalThis.__lordErrorText`). For other channels, `errorText(lineOrError)` and
  `statusText(line)`. Code that needs to react to an error compares `e.code`, never the text.
- Logs and the journal stay English prose, for developers.
- Tests match codes (`lerr_has(err, "pkg.removeAlso")`), not text.
- `node tools/i18n-check.mjs` fails if a code used in C has no English string, or if an `ERR`
  line or a JS exception is written as prose.

### Formats

Each language's `format.json` has month and day names, date patterns (`short`, `long`,
`numeric`), decimal and thousands separators, and 12- or 24-hour clock, with per-region variants
(`regions.en_GB`, `regions.pt_PT`…). As on popular desktop systems, the **names** come from the interface language
and the **order, separators and clock** from the region: English with region pt_BR gives
«Thursday, October 15, 2026 · 21:56» and «15/10/2026 · 1.234.567,89».

A language that writes its own digits says so with `"native": { "digits": "۰۱۲۳۴۵۶۷۸۹", "decimal": "٫",
"group": "٬" }` (Persian, Arabic and Bengali today; `decimal` and `group` are optional). Dates, times and numbers
use them only when the region is of that language: Persian gives «پنجشنبه ۱۲ نوامبر ۲۰۲۶ · ۲۱:۰۵ ·
۱٬۲۳۴٬۵۶۷٫۸۹», English with region fa_IR keeps «1,234,567.89», and a region can turn them off
(`"regions": { "ar_MA": { "native": null, "decimal": ",", "group": "." } }`: Morocco, Algeria and Tunisia write
0–9). Urdu, Hindi and the others use 0–9, as CLDR does for them.

A region whose language has no `format.json` (English with `lt_LT`, `de_DE`, `pl_PL`…) takes its clock,
numeric date order and separators from glibc's own data for that region (`LC_TIME` and `LC_NUMERIC`,
read with `nl_langinfo_l` by `lord.locale.formats`, converted in `sdk/regionformat.js`): English with
region `de_DE` gives «08.11.2026 · 21:05 · 1.234.567,89». Before 0.8.8.6 such a region fell back to
the interface language's formats, so English with `lt_LT` showed a 12-hour clock (#45). It needs the
region generated (`locale-gen`), which Settings does when the region is chosen.

When no region was chosen in Settings, the region is the session's: the user's `LC_TIME` or `LANG`
(`~/.config/locale.conf`, which the installer writes), else the computer's (`/etc/default/locale`). The
login screen has no region of its own: it follows the computer's, so a computer installed with `lt_LT`
shows a 24-hour clock there too. **Settings → Date & Time → Time format** can still force 12 or 24 hours.

## Language packs

Translators: [TRANSLATING.md](TRANSLATING.md) is the step-by-step guide, from the English files to the pull
request; this section is the reference.

A language is a `<id>/` folder with `meta.json`, `format.json` and one JSON per namespace:

```
assets/locales/pt/meta.json   { "id": "pt", "name": "Português", "english": "Portuguese",
                                "plural": "zero-one-other", "region": "pt_BR", "direction": "ltr" }
```

The ones shipped with LordOS are in `assets/locales/`; the user's in
`~/.local/share/lordos/locales/` (they don't need root and win if both exist).

To create one:

```sh
node tools/i18n-pack.mjs new it "Italiano" Italian one-other it_IT    # lordos-lang-it.json, in English
# translate the file's strings…
node tools/i18n-check.mjs lordos-lang-it.json                           # missing keys and variables
```

Then copy `lordos-lang-it.json` to your Downloads folder and use **Settings → Language & Region →
Add**. Available plural rules (`sdk/plurals.js`, CLDR 45 for whole numbers, tested in `server/tests/locales_test.mjs`):

| Rule | Forms | Languages |
|---|---|---|
| `one-other` | one (1), other | en, es, it, de, nl, sv, el, tr, hu, fi, bg, az, ur, ca, sw |
| `zero-one-other` | one (0, 1), other | pt, fr, hi, bn, fa |
| `none` | other | ja, zh-Hans, zh-Hant, ko, th, vi, id, ms |
| `east-slavic` | one (1, 21), few (2–4, 22), many (0, 5–20) | ru, uk |
| `polish` | one (1), few (2–4, 22), many (0, 5–21) | pl |
| `czech-slovak` | one, few (2–4), other | cs, sk (packs) |
| `lithuanian` | one (1, 21), few (2–9, 22), other (0, 10–20) | lt |
| `romanian` | one (1), few (0, 2–19, 101–119), other (20–100) | ro |
| `arabic` | zero, one, two, few (3–10), many (11–99), other (100–102) | ar |
| `filipino` | one (0–3, 5, 7, 8, 10–13, 21…), other (ending in 4, 6, 9: 4, 14, 26, 104) | fil |

`node tools/i18n-pack.mjs export pt` exports an existing language in the same format.

`node tools/i18n-check.mjs` with no arguments checks every bundled language and also the keys the
code uses (`t('…')` in apps, themes and SDK) that don't exist in English. Today (0.8.8.9-beta): 12,486 keys, complete in all 35 languages (en, es, pt, fr, it, lt, the 26 new ones and ca, fil and sw, since 2026-11-15), and 583 error codes from the server (earlier: 2026-11-15, 12,436 keys and 577 codes; 2026-11-12, 12,415 keys with 26 partial languages; 0.8.5, 8,002 keys and 496 codes; 0.8.8.2, 9,342 keys; 0.8.8.6, 11,075 keys, lt partial with 961, and 574 codes; 0.8.8.7, 11,909 keys). It also runs `tools/brand-check.mjs`, which fails when a third-party
brand or product name (another system, its apps or features) shows up in the catalogs,
the Help articles, the app manifests, README.md or CHANGELOG.md: LordOS uses its own names
(Search, Apps, Night Light, Quick Preview…) and generic wording. Real exceptions go in its
`ALLOW` list.

### Partial languages

A language ships only when it is complete: that is the project's rule, and every bundled language is complete
today. `"partial"` is how a **new** language gets there: it lets a translator try the work on LordOS, and the
check pass, while the translation is still under way. It is dropped before the language is released.

A language that translates only part of LordOS says so in its `meta.json` with `"partial": true`. Its
missing texts are shown in the next preferred language or in English, Settings lists it as "partly
translated", and `node tools/i18n-check.mjs` prints its coverage (complete namespaces and the started
ones) instead of failing on the missing keys; its `{x}` variables must still match English.

Lithuanian (`lt`, 0.8.8.6, #45) is the first: the login screen, the desktop (`shell`), Files, the
installer, About, the app names, the file dialogs, and Settings' sections, Language & Region and the
Date & Time formats, with Lithuanian plurals (`lithuanian`: 1, 21 → one; 2–9, 22 → few; 0, 10–20 →
other) and `format.json` (2026-11-08, «2026 m. lapkričio 8 d., sekmadienis», 24 hours, «1 234 567,89»).
Since 0.8.8.7 Lithuanian is complete (11,909 keys, `"partial"` dropped): the emoji names and keywords and the
country names come from CLDR 45 (`lt` annotations and territories), the rest was translated with the terms the first
part had set (Debesis, Parduotuvė, šiukšlinė, programų juosta…).

#### The core set

Lithuanian's first part is now the **core set** every new language translates first, kept in
`tools/i18n-core.json` (1,058 of 12,486 English keys today): the whole `greeter`, `shell`, `files`,
`installer`, `about`, `appabout`, `apps`, `powerbox`, `forcequit` and `calculator` namespaces, and in
`settings.json` only `section.*`, `lang.*`, `region.*`, `pack.*`, `system.*`, `tz.*`, `admin.*`, `change`, `light`,
`dark`, `mode`, `noResults` and `search`, and in `prefs.json` only `time.*`. For a partial language
`node tools/i18n-check.mjs` prints `core set (tools/i18n-core.json): N/1052` next to its coverage, and fails if a
core entry stops matching an English key.

#### 26 languages from lordos.org's visitors (0.8.8.9-beta)

The languages were chosen from lordos.org's own visit statistics (CloudWatch, the 30 days to 2026-11-12): every
language spoken in a country with at least 5 distinct visitors. Each one has its `meta.json`, its plural rule and a
`format.json` for its main region (names from glibc 2.41 or CLDR 45's format forms, the genitive or partitive
months a date needs: «12 ноября», «12. marraskuuta»; date patterns from CLDR 45's full dates; the 12- or 24-hour
clock as glibc has it for the region, so the region test agrees). They started on 2026-11-12 as partial languages
(`"partial": true`) with the core set; on 2026-11-15 the rest of their texts were translated, under the
maintainer's rule that a language ships complete, and `"partial"` was dropped: each one has all 12,486 keys today, and
`node tools/i18n-check.mjs` shows `12486/12486` for every one of them.

| Id | Name | Region | Plural | Direction | Digits | Script font |
|---|---|---|---|---|---|---|
| `id` | Bahasa Indonesia | id_ID | none | ltr | 0–9 | Inter |
| `ja` | 日本語 | ja_JP | none | ltr | 0–9 | Noto Sans CJK JP |
| `de` | Deutsch | de_DE (de_CH: «1’234.5») | one-other | ltr | 0–9 | Inter |
| `hi` | हिन्दी | hi_IN | zero-one-other | ltr | 0–9 | Noto Sans Devanagari |
| `ms` | Bahasa Melayu | ms_MY | none | ltr | 0–9 | Inter |
| `bn` | বাংলা | bn_BD | zero-one-other | ltr | ০–৯ | Noto Sans Bengali |
| `zh-Hans` | 简体中文 | zh_CN | none | ltr | 0–9 | Noto Sans CJK SC |
| `zh-Hant` | 繁體中文 | zh_TW | none | ltr | 0–9 | Noto Sans CJK TC |
| `uk` | Українська | uk_UA | east-slavic | ltr | 0–9 | Inter |
| `pl` | Polski | pl_PL | polish | ltr | 0–9 | Inter |
| `ar` | العربية | ar_EG (ar_MA, ar_DZ, ar_TN: 0–9) | arabic | rtl | ٠–٩ | Noto Sans Arabic |
| `vi` | Tiếng Việt | vi_VN | none | ltr | 0–9 | Inter |
| `sv` | Svenska | sv_SE | one-other | ltr | 0–9 | Inter |
| `el` | Ελληνικά | el_GR | one-other | ltr | 0–9 | Inter |
| `nl` | Nederlands | nl_NL (nl_BE: 12/11/2026) | one-other | ltr | 0–9 | Inter |
| `tr` | Türkçe | tr_TR | one-other | ltr | 0–9 | Inter |
| `hu` | Magyar | hu_HU | one-other | ltr | 0–9 | Inter |
| `fa` | فارسی | fa_IR | zero-one-other | rtl | ۰–۹ | Noto Sans Arabic |
| `ru` | Русский | ru_RU | east-slavic | ltr | 0–9 | Inter |
| `ro` | Română | ro_RO | romanian | ltr | 0–9 | Inter |
| `fi` | Suomi | fi_FI | one-other | ltr | 0–9 | Inter |
| `ur` | اردو | ur_PK | one-other | rtl | 0–9 | Noto Sans Arabic |
| `bg` | Български | bg_BG | one-other | ltr | 0–9 | Inter |
| `ko` | 한국어 | ko_KR | none | ltr | 0–9 | Noto Sans CJK KR |
| `th` | ไทย | th_TH | none | ltr | 0–9 | Noto Sans Thai |
| `az` | Azərbaycan | az_AZ | one-other | ltr | 0–9 | Inter |

- **Ids.** A language is its ISO 639 code; Chinese is split by script, BCP 47 style: `zh-Hans` and `zh-Hant`, and a
  language of one country has the country, as Spanish (Spain), `es-ES` (#405)
  (the same ids the CJK font choice already knew, `textlayout.c`). glibc regions keep their own names (`zh_CN`,
  `zh_TW`): a computer with `zh_TW.UTF-8`, `zh_HK` or `zh_MO` starts in `zh-Hant` and one with `zh_CN` or `zh_SG` in
  `zh-Hans` (`languageOfLocale` in `sdk/localename.js`), the installer lists every `zh_` region for both, and
  **Install language packages** sends `zh` or the region to the root side, as before.
- **Where they appear.** Nothing lists languages by hand: Settings → Language & Region (**+**), the installer and
  the login screen's language button read `assets/locales/*/meta.json`. A language is picked by itself (from LANG,
  without a choice in Settings) only once it has its `shell` texts, and on the login screen once it has `greeter`;
  all 26 have both, so a computer whose LANG is one of them starts in it.
- **Fonts.** Latin, Greek and Cyrillic (Vietnamese and Azerbaijani letters included) are Inter's. The others come from
  `fonts-noto-core` (Arabic for ar, fa and ur, Devanagari, Bengali, Thai) and `fonts-noto-cjk`, both in the ISO and
  the Raspberry Pi image; on a computer that lacks them, **Install language packages** adds them
  (`langpack`, `admin.c`), and Thai's word breaking uses `libthai-data`. Urdu uses Noto Sans Arabic, which has
  every Urdu letter; Noto Nastaliq Urdu is shaped like HarfBuzz but is not the interface font (its tall
  cascades don't fit the interface's line heights; pending a check on the VM).
- **What a translator needs to know** (the translators' guide on lordos.org repeats it): keep every `{variable}`
  exactly; write the plural forms of the language's rule (the table above); keep LordOS's own names in English
  where the language keeps product names (LordOS, Flow, Classic, Alma) and use generic words for the
  rest, never another system's brand (`tools/brand-check.mjs`); `textAlign: 'start'` is already handled by the
  code, so a right-to-left translation needs nothing special; and run `node tools/i18n-check.mjs <id>`.

#### Catalan, Filipino and Swahili (0.8.8.9-beta)

Chosen from lordos.org's visits too (2026-11-15): Spain (Catalan), the Philippines (Filipino) and Kenya (Swahili).
Same folder as the others: `meta.json`, `format.json` (glibc 2.41 and CLDR 45), and the texts.

| Id | Name | Region | Plural | Direction | Digits | Script font |
|---|---|---|---|---|---|---|
| `ca` | Català | ca_ES | one-other | ltr | 0–9 | Inter |
| `fil` | Filipino | fil_PH | filipino | ltr | 0–9 | Inter |
| `sw` | Kiswahili | sw_KE | one-other | ltr | 0–9 | Inter |

- **Formats.** Catalan writes the months with their «de» («diumenge, 15 de novembre de 2026», «d’abril»), 24 hours,
  «1.234.567,89». Filipino puts the month first («Linggo, Nobyembre 15, 2026», 11/15/2026), 12 hours with AM/PM,
  «1,234,567.89». Swahili: «Jumapili, 15 Novemba 2026», 15/11/2026, 12 hours as glibc has it for sw_KE and sw_TZ,
  «1,234,567.89»; its short days are glibc's J1–J5, Alh, Ij (Jumamosi is J1, Jumapili J2).
- **Filipino plurals** (`filipino`, CLDR 45 for whole numbers): `other` only for numbers ending in 4, 6 or 9 (4,
  14, 26, 109); `one` for the rest (0–3, 5, 7, 8, 10–13, 21, 100).
- **A three-letter id.** `fil` is the first language whose ISO 639 code has three letters, as glibc names its
  region (`fil_PH`). `languageOfLocale`, the folder names, `i18n-pack`, Settings, the installer and the login screen
  already took two or three letters; `lord-web` (`weblang.c`) took only the first two letters of `LANG`
  (`fil_PH` read as `fi`, Finnish) and now takes the whole language part, and Chinese by script as
  `languageOfLocale` does (`weblang_id` in `server/src/web/weblangid.h`, tested in `server/tests/webapp_test.c`).
- **Fonts.** All three use the Latin script: Inter.

#### Languages that already meet the rule (later)

With lordos.org's visits up to 2026-11-15 (people only; the statistics start on 2026-11-11), 96 countries had at
least 5 distinct visitors, and 16 of them speak a main language LordOS doesn't have yet: Norway (`nb`, 21), Czechia
(`cs`, 18), Sri Lanka (`si`, 16, and Tamil), Israel (`he`, 15), Serbia (`sr`, 13), Slovakia (`sk`, 10), Nepal (`ne`,
9), Myanmar (`my`, 8), Croatia (`hr`, 8), Rwanda (`rw`, 8), Cambodia (`km`, 7), Slovenia (`sl`, 7), Denmark (`da`, 6),
Estonia (`et`, 6), Uzbekistan (`uz`, 6) and Kazakhstan (`kk`, 5). Tamil (`ta`) is spoken in India, Sri Lanka and
Singapore. The maintainer's decision (2026-11-15): the 35 languages already done stay as they are, and these 17 are
added when people ask for them or in coming pre-releases, comparing the countries that visit with the languages
LordOS has, each one complete (`ROADMAP.md`). The Languages page on lordos.org lists every visiting country and
says more languages come that way. Hebrew is right to left; Burmese, Khmer, Sinhala and Tamil need their script,
font and shaping checked first.

## Privileged helper (`lord-admin`)

Whatever needs root is done by a small process that `lord-server` creates before dropping
privileges (`server/src/admin.c`). It has no screen, input or other descriptors. It only
understands a closed list of actions, each validated on its own side:

| Action | Validation | Does |
|---|---|---|
| `locale-gen es_AR.UTF-8` | the region is listed in `/usr/share/i18n/SUPPORTED` as UTF-8 | enables the line in `/etc/locale.gen` and runs `locale-gen` |
| `system-locale es_AR.UTF-8` | supported and already generated (`locale -a`) | writes `/etc/default/locale` |
| `timezone America/Sao_Paulo` | safe name and an existing file in `/usr/share/zoneinfo` | `timedatectl set-timezone` |
| `langpack pt_BR` | `ll` or `ll_CC` | `apt-get install` of the `manpages/hunspell/aspell/hyphen/mythes-<ll[-cc]>` that exist + fonts for the script (compiled-in list) |

- It only serves the request if the session user is an administrator: a member, primary or supplementary, of `sudo`,
  `admin` or `wheel`, the one closed list in `server/src/users/admingroups.h` (`user_is_admin`; `SESSIONS.md`, "Who is
  an administrator").
- Programs run with a fixed absolute path and a clean environment; a command is never built from user text.
- The package list is compiled into the binary, not kept in an editable file.
- It dies with `lord-server` (`PR_SET_PDEATHSIG`).
- From JS: `admin.run('locale-gen', 'pt_BR.UTF-8', onLog)` returns a promise. Progress
  (apt's lines, for example) arrives via `onLog` and via the `admin.busy` store.

Difference from polkit: it doesn't ask for a password. Being an administrator is enough, and the
actions are few and narrow.

## Keyboard

`server/src/keyboard.c` uses **libxkbcommon** with the **xkb-data** data, like GNOME and KDE.
Any layout and variant is available (`latam`, `br`, `pt`, `us(intl)`, `fr(oss)`…), up to 4 at a
time; the menu bar button switches to the next. A user who never chose one (no `keyboards` in
settings.json) types with the computer's layout, `XKBLAYOUT`/`XKBVARIANT` in `/etc/default/keyboard`
(`lord.keyboard.system()`), or `us` without it; the login screen and lord-server's first keymap use the
same file. Before 0.8.8.6 the default was `latam` whatever the computer had (#55); settings migration 4
drops that saved default. Dead keys and compose sequences use the region's
compose table (package `libx11-data`, which is data only). If XKB can't be loaded, the UI falls
back to its own tables (latam and us).

## Complex scripts (M5b)

No HarfBuzz, fribidi, ICU, ibus or fcitx: everything is our own C, verified against the
references (see "How it was verified").

### Right to left (bidi)

`server/src/ui/bidi.c` implements the **complete Unicode Bidirectional Algorithm** (UAX #9,
Unicode 15.1): explicit embeddings and overrides, isolates (LRI/RLI/FSI/PDI), isolating run
sequences, W rules, bracket pairs (N0), N1–N2, I1–I2 and, per line, L1–L2. It passes **all 91,707
cases of Unicode's `BidiCharacterTest.txt`** with no failures.

Each paragraph's direction is that of its first strong character (the "natural" direction): a file
name in Arabic looks right even when the interface is in Spanish, and "Informe (versión 2)
تقرير.pdf" mixes both directions correctly. Brackets are mirrored in RTL runs. In Arabic context,
"4.5%" is shown as "%4.5": that's what the algorithm says (digits following an Arabic letter are
Arabic numbers) and it's what Chrome does too.

### Arabic forms, marks and ligatures

`server/src/ui/shape.c` + `otf.c` shape each run like HarfBuzz: Arabic contextual forms (isol/init/medi/fina according to each
letter's joining type, with HarfBuzz's stages), required ligatures (لا), `ccmp`, `calt`, `liga`,
lookup flags with GDEF (ignore marks), reverse chaining substitution, GPOS kerning, cursive
(Urdu nastaliq) and marks anchored to the base, to ligatures and to other marks (harakat, niqqud,
combining accents).

### Indic scripts and Thai

`server/src/ui/shape_indic.c` reimplements HarfBuzz's Indic shaper for Devanagari (Hindi,
Marathi, Nepali), Bengali, Gurmukhi, Gujarati, Oriya, Tamil, Telugu, Kannada and Malayalam:
normalization (split matras, nukta), Unicode categories, each consonant's position according to
the font, syllables (with ◌ if the syllable is broken), initial reordering (base, reph, matras
that go before the consonant), each stage's features (nukt, akhn, rphf, rkrf, pref, blwf, abvf,
half, pstf, vatu, cjct) without crossing syllables, final reordering (matra after the half forms,
reph according to the script, pref, init) and the rest (pres, abvs, blws, psts, haln).
In Thai and Lao, SARA AM (ำ) is decomposed and NIKHAHIT moves before the tone marks, like HarfBuzz.
Syllables are kept whole when breaking lines.
Before shaping, marks are sorted by combining class (with HarfBuzz's adjustments for Hebrew and
Arabic) and invisibles (ZWJ, direction marks) are hidden.

### Khmer, Myanmar and the Universal Shaping Engine

| | |
|---|---|
| ![files](files-use-scripts.png) | ![terminal](terminal-use-scripts.png) |
| In the interface (file names in Files): Sinhala, Tibetan, Myanmar, Khmer, Mongolian, Tai Tham, Sundanese, Balinese and Javanese | In the Terminal, with Thai at the end (`docs/packs/escrituras-m5b.txt`) |

For the remaining scripts of South and Southeast Asia, LordOS follows HarfBuzz's other three
shapers:

| Shaper | Scripts | What it does |
|---|---|---|
| Khmer (`shape_khmer.c`) | Khmer | split vowels (ើ = េ + ើ), coeng + ro before the base (pref, and cfar for what follows), the left vowel at the start, ◌ in broken syllables; locl…cfar together per syllable and clig instead of liga |
| Myanmar (`shape_myanmar.c`) | Burmese, Mon, Shan, Karen… (fonts with the `mym2` tag; old `mymr` ones go through the default shaper, as in HarfBuzz) | kinzi (င်္) after the base, medial ra (ြ) and ေ before, the order of the below marks; rphf, pref, blwf and pstf one at a time; zero-width marks before GPOS |
| Universal Shaping Engine (`shape_use.c`) | Tibetan, Sinhala, Balinese, Javanese, Sundanese, Buginese, Batak, Cham, Lepcha, Limbu, Tai Tham, Tai Le, Chakma, Brahmi and the ~80 scripts HarfBuzz sends to the USE, among them Mongolian, N'Ko and Adlam (with Arabic joining forms) | The USE categories, syllables with their grammar (ignoring CGJ and the ZWNJ before a mark), rphf (a substituted reph becomes R), pref, the basic features per syllable, ◌ in broken syllables, the reph before the first post-base glyph and pre-base vowels at the start, isol/init/medi/fina per syllable |

The syllable grammars are HarfBuzz's Ragel ones, written as text in each shaper and compiled on
first use by `shape_syl.c` (a Thompson automaton walked with state sets; the longest alternative
wins and, at equal length, the first, like Ragel's scanner). Normalization is also HarfBuzz's: it
decomposes only what the font can show separately, sorts marks by combining class (with
HarfBuzz's adjustments for Telugu, Thai and Tibetan) and recomposes a mark with its base if the
font has the composite. GPOS skips invisibles (ZWJ, ZWNJ) when looking for kerning pairs, like
HarfBuzz.

The Unicode tables (bidi class, mirrors, brackets, joining type, script, combining class,
invisibles, line break, grapheme cluster break, marks, Indic, Khmer, Myanmar and USE categories) are generated with
`node tools/gen-unicode.mjs <UCD>` into `server/src/ui/unidata.h` and compiled only in
`unicode.c`. The USE categories follow HarfBuzz's `gen-use-table.py`: besides the UCD they need
`ArabicShaping.txt` and the two Universal Shaping Engine data files shipped with HarfBuzz
(`src/ms-use/IndicSyllabicCategory-Additional.txt` and
`IndicPositionalCategory-Additional.txt`).

### Fallback fonts and line breaking

Latin, Greek and Cyrillic text that Inter covers keeps going through the usual fast path
(`text.c`). Everything else goes through `textlayout.c`, which picks a font per character: Inter,
the Noto for its script (`Noto Sans Arabic`, `Noto Sans Hebrew`, `Noto Sans <script>` for any
other installed), `Noto Sans`/`DejaVu Sans`, symbols and the color emoji font. The same ideograph
is drawn differently in Chinese, Japanese and Korean: the CJK font (`Noto Sans CJK
JP/KR/SC/TC`) comes from the interface language. The terminal uses the same chain, with the
monospaced variant (`Noto Sans Mono CJK`).

For Chinese and Japanese, which don't separate words, lines can break between characters while
honoring the UAX #14 rules that matter (no break before 、。」！ or after 「). Marks, joiners and
variation selectors are never left alone at the start of a line.

**Thai is broken by words**, like in GNOME: `server/src/ui/thbrk.c` reads libthai's dictionary
(`/usr/share/libthai/thbrk.tri`, package `libthai-data`, a libdatrie double-array trie) with its
own reader and finds the segmentation with libthai's same "maximal matching" (the word path that
reaches furthest with the fewest characters outside the dictionary and the fewest breaks, and the
recovery after an unknown word), with its syllable-start hints, dotted abbreviations (พ.ศ.,
กอ.รมน.) and the rules for ๆ, digits and ฿. It doesn't link libthai or libdatrie. Without the
dictionary, it breaks wherever a syllable can start. Khmer and Myanmar (no dictionary in Debian)
break between syllables, without separating the final consonant (င် with asat, ញ់ with bantoc)
from the syllable it closes; Lao, only at spaces. To test breaks without a screen:
`LORD_WRAP=230 build/text-test salida.ppm "texto"…` (`tests/text_test.c`). If a word doesn't fit
on the line, it's broken anyway, but never inside a glyph cluster (a shaped syllable, a letter
with its marks).

Each text is shaped once and stored in a small cache (128 entries): layout measures it and every
repaint draws it without shaping it again.

### Truncation with an ellipsis

`textOverflow: 'ellipsis'` and `numberOfLines` (`themes/README.md`) cut a line with "…"
(`text_ellipsize` in `text.c`, `text_layout_ellipsize` in `textlayout.c`):

- **Where it may cut:** only between grapheme clusters, using the shaped line: never inside a glyph
  that covers several characters (lam-alef, an Indic syllable, an emoji ZWJ family), before a mark
  or a spacing mark (Thai and Lao SARA AM), after a ZWJ or a virama, inside a skin-tone sequence or
  between the two regional indicators of a flag. Trailing spaces before the "…" are dropped.
- **Shaping again:** the cut prefix plus "…" is shaped as a new text, so the last Arabic letter takes
  its final form; if that made it wider than the box, one more cluster goes.
- **Which side:** the "…" is the end of the paragraph for bidi, so it lands at the visual end: on the
  left of Arabic and Hebrew text, on the right of Latin text, whatever the interface direction (the
  text's own direction, like its alignment).
- **Cost:** the widths come from the cached shaping (a prefix sum), and each cut is remembered like a
  measurement, so a list repaints its labels without searching again.

`server/tests/engine_test.c` checks it for Latin, Arabic, Hebrew, Thai, combining accents and emoji
ZWJ sequences and flags at every box width from 8 to 400 px (`make -C server test`).

### The caret and the selection in text fields

`TextInput` and `TextArea` (`sdk/components.jsx`, `sdk/textfieldmodel.js`) place the caret and the selection
from the text as it is drawn, not by measuring prefixes as if it ran left to right:

- **`lord.text.carets(text, size, weight)`** (`js_sys.c`, `text_carets` in `text.c`, `caret.c`) returns, for the
  first line as `lord.measureText` draws it, the left and right edges of every code point (from the shaper's
  clusters after the bidi reordering), its bidi level, the grapheme breaks and the level runs in visual order. A
  glyph that draws several graphemes (lam-alef, "fi") is split evenly between them; the code points of one
  grapheme share their edges.
- **The caret** at a position sits where the character after it starts or where the one before it ends; between two
  runs, at the edge of the more deeply embedded one, so each gap on screen has its own position (in "שלום 123" the
  end of the text is right after the 3, the place before the 1 is the left edge).
- **The selection** is one rectangle per piece on screen: selecting "ם 1" in "שלום 123" draws two.
- **← and →** move on screen (to the next caret place to the left or right), as on other desktops; Ctrl or ⌥ with
  them still go by word in the text's order, and Home and End go to its start and end.
- **Grapheme clusters** (`grapheme.c`, UAX #29 extended clusters, `lord.text.graphemes`): the arrows, Backspace,
  Delete, a click, a drag and a double click never stop inside an emoji ZWJ sequence, a flag, a skin-tone sequence,
  a letter with its combining marks, a Hangul syllable or an Indic conjunct.

`server/tests/bidi_test.c` runs the Unicode `GraphemeBreakTest.txt` (1187 cases) and the caret cases (Hebrew and
Arabic with numbers, Latin with Hebrew, ligatures, emoji); `engine_test.c` checks the edges over real shaping;
`tests/textfield_cluster_test.mjs` the field model (emoji ZWJ, flags, skin tones, combining marks, Hebrew with
numbers).

### Mirrored interface

If the language is right to left (`meta.json` → `"direction": "rtl"`; `i18n-pack` sets it
automatically for ar, he, fa, ur…), **the whole interface flips**, as on popular desktop systems: menu bar, menus
(they open to the left), windows (buttons on the right), Dock, tabs, Settings, Files and the
Classic theme (start and taskbar on the right). The terminal's content stays left to right (see
"In the terminal" below).

The engine follows CSS: `direction: 'rtl' | 'ltr'` is inherited, flips the row axis and the
column start, and `textAlign` has `'start'`/`'end'` (default `'start'`). `left`, `right`, margins
and paddings remain physical, so absolute positions (windows, context menus) don't change.
Anything that computes positions from the mouse x (the Dock magnifier, the Terminal's pane
divider, the Slider) is laid out with `direction: 'ltr'`.

APIs: `direction()` (the interface direction), `textDirection(text)` (that of a standalone text;
`TextInput` uses it to put the cursor on the correct side), `useLocale().dir`.

### Input methods

`server/src/ime.c` has three methods on top of the Latin (us) keyboard. They are added as input
sources in **Settings → Keyboard → Input Methods**; the bar button (한, あ, 拼) and
**❖⌥Space** (or Ctrl+⌥Space) switch from one source to the next. ❖Space and Ctrl+Space open Search (`SPOTLIGHT.md`).

| Method | How you type | Dictionary (Debian) |
|---|---|---|
| Korean (hangul) | 2-set keyboard (dubeolsik): `gksrmf` → 한글, compound vowels and finals, the final moves to the next syllable; Backspace undoes one jamo at a time | none |
| Japanese (kana) | romaji → hiragana (Hepburn and kunrei, っ for a double consonant, nn/n' → ん, ー 、。「」); Space converts **the phrase**: it's split into words (dictionary, okurigana like 書く/行きます, particles and endings like です/ています that stay in hiragana) and the focused segment is highlighted; ←/→ change segment, Shift+←/→ shrink or grow it, Space/↓ cycle through its candidates (always with hiragana and katakana), 1–9 pick, Enter commits everything, Esc goes back to kana | `skkdic` (SKK-JISYO.L, EUC-JP, binary search over the mapped file, entries with and without okurigana) |
| Simplified Chinese (pinyin) | letters → candidates by frequency: the whole phrase, **initial-letter abbreviations** (`zg` → 这个/中国, `bjdx` → 北京大学, also `zhg`), phrases that start with what was typed (`zhongg` → 中国, 中国人) and those covering the beginning (the rest stays in composition); 1–9 or Space pick; − = turn the page; Enter leaves the letters | `rime-data-pinyin-simp` (65,000 characters and phrases) |

The Debian language pack for Japanese or Chinese also installs its dictionary (and the CJK
fonts).

**Your own dictionary** goes in `~/.local/share/lordos/ime/`, with the name of the one it replaces: `SKK-JISYO.L`
(SKK format, EUC-JP) or `pinyin_simp.dict.yaml` (Rime). It is read when the method is first used in the session, whole, however
many entries it has, up to 64 MB (4 bytes of memory per SKK entry, besides the file). Only one file is read, so it should hold the standard
one too. To add names, places and stations to Japanese, with Debian's `skkdic-extra` and `skktools`:

```sh
cd /usr/share/skk
skkdic-expr2 SKK-JISYO.L + SKK-JISYO.jinmei + SKK-JISYO.geo + SKK-JISYO.station + SKK-JISYO.propernoun \
  > ~/.local/share/lordos/ime/SKK-JISYO.L        # 302,364 entries, 8 MB
```

Settings → Keyboard says when a dictionary isn't used (over 64 MB, not readable, not in the format; the computer's one is
used instead) or is used only in part (entries out of order or repeated, as when files are put together with `cat`): `lord.ime.info()`,
`problem` and `file`. Checked by `build/ime-dict-test`.

**Loanwords and endings (Japanese).** SKK's dictionary has few loanwords. A reading that it doesn't have, with ー, ゔ or a small
ぁぃぅぇぉ, is taken as one word and offered in katakana first, without the particles and endings around it (`めーるの` → メール|の,
`このめーる` → この|メール); so is a whole reading nothing is known of (`あぷり` → アプリ). It costs more than words of the dictionary of three kana or
more, so those win. Auxiliaries and endings (ていく, なければ, ながら, たり, なら, ても…) stay in hiragana; なら, たり, ても and the like only after another
word, so 奈良, 足りない and 手も足も are still offered. What it can't know without word frequencies: whether と belongs to the loanword before
it when another loanword follows (すまーと|ふぉん, けーき|と|めーる); a drawn-out Japanese word (ながーい) is taken as a loanword; a loanword without
any of those marks inside a phrase (ぱそこんを) is still cut. Shift+arrows change where it is split. Checked by `build/ime-phrase-test`: a small
dictionary of its own, and the 279 phrases of `server/tests/ime-ja.txt` with Debian's (two of them known to come out wrong), and how many whole phrases come
out right at the first try: 261 of the 481 written for this (109 before) and 101 of 304 written afterwards and never used to tune it (78 before),
in `server/tests/ime-ja-sets.txt`. Whole sentences still often need a candidate picked by hand.

**Words you chose (Japanese).** The word chosen last for a reading is offered first the next time (`server/src/imelearn.c`). A word
with okurigana goes by its stem: after choosing 描く, 描き comes first too. Endings and particles (です, は) stay first in hiragana, and
the word chosen goes right after; なら, たり, ても, なければ… (the ones above) give way to it. Choosing the dictionary's own first word again ends it. Shift+arrows (where words split) aren't
remembered.

- **What is kept:** only choices that differ from the dictionary's first one, as lines `reading<TAB>word`, in
  `~/.local/share/lordos/ime/learned` (0600), at most 4,096, the least recently used leaving first, readings of up to 23 kana.
  Text typed and not converted is never kept. The file only changes the order of what the dictionary offers: a word that isn't in the
  dictionary is ignored.
- **Where it stays:** `lord.fs` can't read or write it (`fsprotect.h`; a copy can still be made, as of other protected files), and Backups leaves it out.
- **What is never remembered:** password fields don't compose at all; a password being shown, or a program asking for one in the
  Terminal, uses the words and adds none; a Linux app's field marked as password, PIN, hidden or sensitive (what GTK sends
  for a private one, and `lord-web` for a page's password field) doesn't compose; keys typed by an AI agent; the login screen and isolated apps. Once a safe has been open in the
  session, new words are kept in memory until it ends and never written, as with the clipboard's history. lord-server decides it when each word is confirmed (`ime_words_limit`), so what changed while the
  field kept the focus counts. One case can't be seen: a web page whose script turns the field being typed in into a password one,
  which WebKit doesn't say until the field takes the focus again.
- **Settings → Keyboard** has the switch (`settings.imeWords`, on; off, the words are neither used nor added) and Forget Learned Words.

Checked by `build/ime-learn-test` and `server/tests/ime_model_test.mjs`.

Composition only happens when a text field or a terminal has focus: otherwise keys pass through
as-is and app shortcuts keep working. With Ctrl/Alt/❖ whatever is pending is committed and the
key passes through. Committed text arrives as a key that types that text, so any app receives it
unchanged. `TextInput` shows the composition underlined in place; the terminal, over the cursor.
The candidate window (`<ImeOverlay />`) is mounted by `startShell`: every theme has it.

In a Linux app's field that speaks `zwp_text_input_v3` (since 0.8.8.8: GTK 3 and 4, Qt 6; checked on VM 127 with a
GTK 4 field) the composition goes to the app
instead, which draws it in place, and the finished text arrives as text, not as keys; the candidate
window opens at the app's caret. Password fields never compose. See `WAYLAND.md`, "Input methods".

For a custom text field: `ime.attach(token, () => ({ x, y, h }), { inline, words })` when taking focus
and `ime.detach(token)` when losing it (`words: 'keep'` for an ordinary field, `'use'` for one that holds something private; without it
the words chosen are neither used nor remembered); `useIme()` gives `{ preedit, candidates, selected }`.

Japanese segmentation uses the dictionary and rules, not a statistical model like Mozc: on the
phrase bank in `server/tests/ime-ja.txt` it gets 16 of 18 right (the two errors need to know
which word is more frequent, 昨日 versus 機能, and SKK has no frequencies); it's corrected with
Space or Shift+arrows. Pinyin doesn't convert punctuation to full width and there's no temporary
Latin mode with Shift (switch source with ❖⌥Space).

### In the terminal

A row with Arabic or Hebrew is shown in **visual order** (the same bidi, with a left-to-right
paragraph, like Konsole and mlterm) and Arabic, Hebrew, Indic, Thai, Tibetan, Myanmar, Khmer,
Sinhala and other USE-script words are shaped together (joined letters, لا, niqqud, conjuncts, matras) and drawn at their natural width
within the cells they occupy. The content doesn't change: copy, search and the program see the
logical order; the cursor, the selection and the mouse follow the visual order. It's not applied
on the alternate screen (vim, less, mc), because those programs lay out their own screen. It can
be turned off per profile in Preferences → Text → "Arabic and Hebrew". For these scripts the
terminal uses the script's Noto font first, so a word doesn't mix fonts.

### How it was verified

| Test | Result |
|---|---|
| `build/bidi-test BidiCharacterTest.txt` (Unicode 15.1) | 91,707 / 91,707 |
| `tests/hb_compare.py` against HarfBuzz (uharfbuzz 0.56, HarfBuzz 14.6): Arabic Sans, Naskh and Nastaliq with harakat, Hebrew with niqqud, Latin, Cyrillic, Greek, CJK, Inter, the 9 Indic scripts (words and phrases with conjuncts, reph, pref, chillus, ZWJ/ZWNJ), Thai and Lao; Khmer (Sans and Serif), Myanmar (Sans and Serif), Tibetan, Sinhala (with ZWJ), Balinese, Javanese, Mongolian (with variation selectors), Buginese, Tai Tham, Chakma, Brahmi, Sundanese, Cham, Batak, Lepcha, Limbu, N'Ko, Adlam, Tai Viet, Tai Lue and Tai Le, with broken syllables, CGJ and ZWJ/ZWNJ | 409 / 409 identical phrases (glyphs and positions) |
| `tests/thbrk_compare.sh` against libthai 0.1.29: breaks between Thai characters in `tests/th-break.txt` and in 705 paragraphs from Thai Wikipedia (191,000 characters) | 30 / 30 and 705 / 705 |
| Terminal ligatures (JetBrains Mono, Fira Code) against HarfBuzz | no differences (same as in M4) |
| `build/ime-test` (hangul, kana, pinyin) | 한글 안녕하세요, 日本/漢字/東京/新聞/きって/こんにちは, 你好/中国/我爱, zg/bjdx/zhongg |
| Japanese phrases (`tests/ime-ja.txt`) | 16 / 18 (私は日本語を勉強しています, 東京に行きます, 学校へ行きました…) |
| VM: Arabic interface with both themes, file names in 7 scripts, the three methods in the Terminal and in a text field | see screenshots |

Memory: with the CJK fonts and both dictionaries loaded, lord-server goes from ~43 to 55 MB of
RSS (36 MB anonymous; 19 MB are the mapped fonts and dictionaries, which the kernel shares and
can drop).

### M5b screenshots

| | |
|---|---|
| ![scripts](files-world-scripts.png) | ![arabic](ui-arabic.png) |
| Names in Arabic, Hebrew, Chinese, Japanese, Korean and mixed (bidi), with emoji | Arabic interface: bar, window, sidebar, columns and Dock mirrored |
| ![menu](menu-arabic.png) | ![classic](classic-theme-arabic.png) |
| Menu in Arabic: opens to the left, shortcut on the other side | Classic theme in Arabic; the terminal stays left to right |
| ![japanese](ime-japanese.png) | ![pinyin](ime-pinyin.png) |
| Japanese in the Terminal: にほんご → 日本語 / にほんご / ニホンゴ | Pinyin: zhongguo → 中国, 中古, 中… (page 1 of 7) |
| ![hangul](ime-hangul.png) | ![result](ime-terminal.png) |
| Korean: 한 committed, 국 in composition | `echo 日本語中国 한국` with the three methods |
| ![field](ime-text-field.png) | ![settings](settings-input-methods.png) |
| In a text field: 東京 in composition, candidates over the cursor | Settings → Keyboard with the input sources |
| ![indic](files-indic-scripts.png) | ![terminal](terminal-world-scripts.png) |
| Hindi, Bengali, Tamil, Malayalam, Thai and Urdu in Files | The terminal with Indic, Thai, Urdu, Arabic and Hebrew shaped and in visual order |
| ![phrase](ime-japanese-phrase.png) | |
| Phrase conversion: 私は日本語を勉強しています, with the 私は segment focused | |

The Arabic pack in the screenshots is a test pack (`docs/packs/lordos-lang-ar.json`): it
translates the desktop, Settings, Files, About and the Calculator; the Terminal stays in English.

## Pending

- HarfBuzz's vowel constraints (◌ before invalid vowel sequences in Devanagari, Sinhala and
  others): a misspelled sequence is shaped without the dotted circle.
- Word-based line breaking for Lao (there's no packaged dictionary in Debian; ICU ships one):
  today only at spaces. Khmer and Myanmar break by syllable, not by word.
- Japanese with frequencies: Debian has no lightweight dictionary with frequencies (Mozc's data,
  `mozc-data`, comes in its own binary format); zhuyin, cangjie and hanja.
- Translate the server's log messages (the ones that go to stderr, for developers).
- `lord.locale.available()` marks as "generated" only what the server process already saw at
  startup; Settings corrects it on screen after generating.
- The first day of the week is Monday in Calendar, Contacts and Reminders whatever the region (glibc's
  `first_weekday` isn't read yet).
- The installer lists only the regions of the chosen language (English with `lt_LT` is chosen afterwards
  in Settings → Language & Region), and the first-run file of the Raspberry Pi image takes only en, es,
  pt, fr and it (`firstrun.c` checks a closed list, and the image generates only those regions): a Pi set up in
  Lithuanian or one of the 29 new languages starts in English and changes it in Settings.
- The home folders (Desktop, Documents, Downloads…) are named in English for every language but es, pt, fr and
  it (`server/src/users/homedirs.c`).
- Formats the 29 new languages still lack: the Solar Hijri calendar for Persian and the Buddhist era for Thai
  (dates are Gregorian), Indian digit grouping for Hindi and Bengali («12,34,567»; LordOS groups by three), and
  Finnish's «21.05» clock (the clock always uses «:»).

## Packages in the VM (M5b)

| Package | What for |
|---|---|
| `libthai-data` | dictionary for Thai word breaking (it was already installed as a dependency; the `th` language pack installs it too) |
| `libthai-dev` | only for the `tests/thbrk_compare.sh` test (compares with libthai); LordOS doesn't use it |
| `fonts-noto-core` | already installed: provides Noto Sans Khmer, Myanmar, Sinhala, Balinese, Javanese, Mongolian…, Noto Serif Tibetan (the km, my, bo, si, mn, jv… language packs require it) |

## Spanish (Spain)

LordOS's Spanish (`es`) is Rioplatense: it uses vos ("Mantené", "arrastrá", "podés") and Argentina's words
(computadora, mouse, acá). Since 0.8.10.3 (GitHub #405) **Spanish (Spain)**, `es-ES`, is a language of
its own, complete like every other: tú ("Mantén", "arrastra", "puedes") and Spain's words (ordenador, ratón, aquí,
móvil, portátil, añadir, pulsar, vídeo, tarjeta gráfica).

| Id | Name | Region | Plural | Direction | Digits | Script font |
|---|---|---|---|---|---|---|
| `es` | Español (Argentina) | es_AR | one-other | ltr | 0–9 | Inter |
| `es-ES` | Español (España) | es_ES | one-other | ltr | 0–9 | Inter |

- **The names.** Since 0.8.10.3 `es` is called **Español (Argentina)**, "Spanish (Argentina)" in English,
  everywhere a language is picked or shown: the login screen, the installer and the first start, Settings, the Imager, the
  ISO's boot menu and lordos.org/language. Until then it was "Español". Only the name changed: the code is still `es`, and
  no saved setting changes. It comes from `assets/locales/es/meta.json`; its name in another language is
  `languages.es-AR` in that language's `languages.json` (`uiLanguageName` in `sdk/localename.js`, CLDR's name in its
  "language (country)" form, as `languages.es-ES` is too). `languages.es` stays plain "Spanish", for what isn't one
  country's: a region's row ("Spanish · Argentina (es_AR)"), a spelling dictionary (named with its own country), a voice,
  a text recognition package, the language a mail is written in, and ✨ AI's and Alma's translation into Spanish, whose
  request asks the model for Spanish, not for Argentina's.
- **Which one starts.** `es_ES.UTF-8` gives es-ES; every other Spanish country (`es_AR`, `es_MX`, `es_US`…) gives es
  (`languageOfLocale` in `sdk/localename.js`: the id of the language for that very country first, then the language;
  the same rule in C, `server/src/web/weblangid.h`, which the command-line tools, the web apps and a new account use;
  `tests/locale_language_test.mjs` compares them all, the live system's and the Pi's scripts included). A new account
  starts in the computer's language whichever of the 36 it is; its folders have names in es, es-ES, pt, fr and it, and
  English ones in any other (`server/src/users/homedirs.c`). The installer keeps the live system's region only when it
  means the language chosen (`regionOfLanguage`): es-ES chosen on a system started in es gets `es_ES`. Spanish without a region chosen gets `es_AR`, its own region.
- **The update.** Before 0.8.10.3, `es_ES` meant Spanish and was the region plain Spanish got. A login screen that
  showed Spanish keeps it: settings migration 13 sets `loginCarryEs`, and on an `es_ES` computer with no pick of its own
  the screen takes Spanish as its pick (`themes/greeter/language.js`, tested in `greeter_language_test.mjs`). The
  desktop keeps its saved language. A new account's first session and the command-line tools follow `es_ES` into es-ES.
- **Fallback.** A text es-ES lacks comes from es, then from the other preferred languages and English
  (`sdk/langchain.js` `lookupChain`: a regional id falls back to its language first; a script, as `zh-Hant`, doesn't).
  The Help app reads `assets/help/es-ES` and an article it lacks from `assets/help/es`.
- **Keeping it complete and up to date.** es-ES holds no text of its own: `node tools/es-es/convert.mjs` writes its
  catalogs and Help articles from es, from vos to tú, with `tools/es-es/words.mjs` and the per-key corrections in
  `tools/es-es/fixes.json`, and lists every text that changed, to be read. A correction goes in one of those two files,
  not in es-ES. `tools/i18n-check.mjs` fails when a text of es-ES isn't what es says now, converted (`--check` lists
  them), and, with `tools/voseo-check.mjs`, on a vos form or a Rioplatense word left in it.
- **Linux apps.** `LANGUAGE=es_ES:es` (`server/src/uilangenv.h`), so a program with only `es` texts still shows them.
