// gtk_defaults_test.mjs — the window-button layout GTK apps get when the session can't give its own
// (#52; assets/gtk/90_lordos.gschema.override and settings.ini, installed by tools/iso/mkdeb.sh). The
// three places that name the default layout must agree: the schema override, settings.ini, the SDK's
// default (sdk/theme.js) and lord-server's portal (ui/portal.c). With glib-compile-schemas, gsettings
// and Debian's org.gnome.desktop.wm.preferences schema, the override is also compiled in a temporary
// folder and read back the way GLib reads it.
//
//   (cd server && node tests/gtk_defaults_test.mjs)
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const REPO = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const read = (p) => fs.readFileSync(path.join(REPO, p), 'utf8');
let okN = 0, bad = 0;
function eq(name, got, want) {
  if (JSON.stringify(got) === JSON.stringify(want)) { okN++; return; }
  bad++;
  console.log(`✗ ${name}\n    got  ${JSON.stringify(got)}\n    want ${JSON.stringify(want)}`);
}

const WANT = 'close,minimize,maximize:';
// a GTK layout: names left of the colon go on the left; only GTK's button names
const LAYOUT_RE = /^(?:(?:appmenu|menu|icon|minimize|maximize|close|spacer)(?:,(?=[a-z]))?)*:(?:(?:appmenu|menu|icon|minimize|maximize|close|spacer)(?:,(?=[a-z]))?)*$/;

const ov = read('assets/gtk/90_lordos.gschema.override');
const groups = {};
let group = null;
for (const raw of ov.split('\n')) {
  const line = raw.trim();
  if (!line || line.startsWith('#')) continue;
  const g = /^\[([a-z0-9.-]+)\]$/i.exec(line);
  if (g) { group = groups[g[1]] = {}; continue; }
  const kv = /^([a-z0-9-]+)\s*=\s*(.+)$/.exec(line);
  eq(`override line in a group and key=value: ${line}`, !!(group && kv), true);
  if (group && kv) group[kv[1]] = kv[2];
}
eq('override: only the window preferences group', Object.keys(groups), ['org.gnome.desktop.wm.preferences']);
const wm = groups['org.gnome.desktop.wm.preferences'] || {};
eq('override: button-layout only', Object.keys(wm), ['button-layout']);
eq('override: Flow\'s layout', wm['button-layout'], `'${WANT}'`);

const ini = read('assets/gtk/settings.ini').split('\n').map((l) => l.trim()).filter((l) => l && !l.startsWith('#'));
eq('settings.ini: one group and one key', ini, ['[Settings]', `gtk-decoration-layout=${WANT}`]);

// the theme's own layout or this default, unless Settings → Desktop & Dock → Title bars chose a side (#58)
const theme = /themeLayout \|\| '([^']*)'/.exec(read('sdk/windowbuttons.js'));
eq('sdk/windowbuttons.js default', theme && theme[1], WANT);
const portal = /buttons\[64\] = "([^"]*)"/.exec(read('server/src/ui/portal.c'));
eq('portal.c default', portal && portal[1], WANT);
const classic = /gtkButtons:\s*'([^']*)'/.exec(read('themes/classic/tokens.js'));
eq('Classic asks for a valid layout', !!(classic && LAYOUT_RE.test(classic[1])), true);
eq('the default is a valid layout', LAYOUT_RE.test(WANT), true);

const mk = read('tools/iso/mkdeb.sh');
for (const dst of ['/usr/share/glib-2.0/schemas/90_lordos.gschema.override', '/etc/gtk-3.0/settings.ini', '/etc/gtk-4.0/settings.ini'])
  eq(`mkdeb.sh installs ${dst}`, mk.includes(`"$PKG${dst}"`), true);

// compiled the way GLib's dpkg trigger compiles it, next to Debian's schema
const SYS = '/usr/share/glib-2.0/schemas/org.gnome.desktop.wm.preferences.gschema.xml';
const ENUMS = '/usr/share/glib-2.0/schemas/org.gnome.desktop.enums.xml';   // the schema's enums
const has = (cmd) => { try { execFileSync('sh', ['-c', `command -v ${cmd}`], { stdio: 'ignore' }); return true; } catch { return false; } };
if (!fs.existsSync(SYS) || !fs.existsSync(ENUMS) || !has('glib-compile-schemas') || !has('gsettings')) {
  console.log('  skipped the compiled check: needs gsettings-desktop-schemas and libglib2.0-bin');
} else {
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'gtk-defaults-'));
  try {
    for (const f of [SYS, ENUMS]) fs.copyFileSync(f, path.join(tmp, path.basename(f)));
    const env = { ...process.env, GSETTINGS_SCHEMA_DIR: tmp, GSETTINGS_BACKEND: 'memory' };
    const get = () => execFileSync('gsettings', ['get', 'org.gnome.desktop.wm.preferences', 'button-layout'], { env, encoding: 'utf8' }).trim();
    execFileSync('glib-compile-schemas', ['--strict', tmp], { stdio: 'pipe' });
    eq('without the override: Debian\'s lone close button', get(), "'appmenu:close'");
    fs.copyFileSync(path.join(REPO, 'assets/gtk/90_lordos.gschema.override'), path.join(tmp, '90_lordos.gschema.override'));
    const out = execFileSync('glib-compile-schemas', ['--strict', tmp], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'] });
    eq('the override compiles without warnings', out.trim(), '');
    eq('with the override: Flow\'s layout', get(), `'${WANT}'`);
    // a value the user stored still wins (keyfile backend, as in a LordOS session)
    const kdir = path.join(tmp, 'cfg', 'glib-2.0', 'settings');
    fs.mkdirSync(kdir, { recursive: true });
    fs.writeFileSync(path.join(kdir, 'keyfile'), "[org/gnome/desktop/wm/preferences]\nbutton-layout=':minimize,maximize,close'\n");
    const user = execFileSync('gsettings', ['get', 'org.gnome.desktop.wm.preferences', 'button-layout'],
      { env: { ...env, GSETTINGS_BACKEND: 'keyfile', XDG_CONFIG_HOME: path.join(tmp, 'cfg') }, encoding: 'utf8' }).trim();
    eq('a stored value wins over the default', user, "':minimize,maximize,close'");
  } finally { fs.rmSync(tmp, { recursive: true, force: true }); }
}

// The text the settings portal and the GSettings keyfile give GTK (ui/portal.c; docs/FLATPAK.md, "Fonts"): the fonts it
// names are where the package installs them, and its antialiasing, hinting and rgba order are values of Debian's schema.
const pc = read('server/src/ui/portal.c');
const macro = (n) => { const m = new RegExp(`#define ${n}\\s+"([^"]*)"`).exec(pc); return m && m[1]; };
const fontDir = macro('LORDOS_FONT_DIR');
eq('portal.c: LordOS\'s font folder is fontconfig\'s', fontDir, '/usr/share/fonts/truetype/lordos');
eq('mkdeb.sh installs the fonts there', mk.includes(`"$PKG${fontDir}/"`) && /assets\/fonts\/Inter-\*\.ttf/.test(mk) && /assets\/fonts\/JetBrainsMono-\*\.ttf/.test(mk), true);
for (const f of ['Inter-Regular.ttf', 'JetBrainsMono-Regular.ttf'])
  eq(`portal.c checks ${f}, which assets/fonts has`, pc.includes(`LORDOS_FONT_DIR "/${f}"`) && fs.existsSync(path.join(REPO, 'assets/fonts', f)), true);
const IFACE = '/usr/share/glib-2.0/schemas/org.gnome.desktop.interface.gschema.xml';
if (!fs.existsSync(IFACE) || !has('gsettings')) {
  console.log('  skipped the font enum check: needs gsettings-desktop-schemas and libglib2.0-bin');
} else {
  for (const [key, m] of [['font-antialiasing', 'FONT_AA'], ['font-hinting', 'FONT_HINT'], ['font-rgba-order', 'FONT_RGBA']]) {
    const range = execFileSync('gsettings', ['range', 'org.gnome.desktop.interface', key], { encoding: 'utf8' });
    eq(`${key} '${macro(m)}' is one of the schema's values`, range.split('\n').map((l) => l.trim()).includes(`'${macro(m)}'`), true);
  }
}

// The look of the GTK apps' window buttons (0.8.9.6.3): each style's tokens declare gtkButtonStyle, the SDK sends it
// (sdk/theme.js syncPortal), lord-server only compares it with its list (src/ui/gtktheme.h) and names Flat(-dark)
// for 'flat', LordOS(-dark) for anything else. Every theme it can name ships in assets/gtk and the package.
const gh = read('server/src/ui/gtktheme.h');
const styleOf = (id) => { const m = /gtkButtonStyle:\s*'([^']*)'/.exec(read(`themes/${id}/tokens.js`)); return m && m[1]; };
eq('Classic: flat like its frame', styleOf('classic'), 'flat');
eq('Workspaces: flat like its frame', styleOf('workspaces'), 'flat');
eq('Luna: round', styleOf('luna'), 'round');
eq('Flow: no look of its own (round)', styleOf('default'), null);
const wbs = /GTK_BUTTON_STYLES = \[([^\]]*)\]/.exec(read('sdk/windowbuttons.js'));
eq('the SDK\'s looks', wbs && wbs[1].replace(/\s/g, ''), "'round','flat'");
eq('gtktheme.h knows "flat" and nothing else by name', (gh.match(/!strcmp\(s, "([a-z]+)"\)/g) || []).length, 1);
eq('gtktheme.h: flat', /!strcmp\(s, "flat"\)\) return GTK_BTN_FLAT/.test(gh), true);
eq('sdk/theme.js sends the look', /buttonStyle: gtkButtonStyle\(value\.gtkButtonStyle\)/.test(read('sdk/theme.js')), true);
eq('js_wm.c reads it as a short lowercase word', /get_word\(c, argv\[0\], "buttonStyle", style, sizeof style, "abcdefghijklmnopqrstuvwxyz"\)/.test(read('server/src/ui/js_wm.c')), true);
const named = [...new Set([...gh.matchAll(/ "((?:LordOS|Flat)(?:-dark)?)"/g)].map((m) => m[1]))].sort();
eq('the themes gtktheme.h can name', named, ['Flat', 'Flat-dark', 'LordOS', 'LordOS-dark']);
for (const name of named) {
  const dir = `assets/gtk/${name}`;
  const dark = name.endsWith('-dark');
  eq(`${name}: index.theme names it`, /\nName=([^\n]*)/.exec(read(`${dir}/index.theme`))?.[1], name);
  eq(`${name}: index.theme's GtkTheme`, /\nGtkTheme=([^\n]*)/.exec(read(`${dir}/index.theme`))?.[1], name);
  const g3 = read(`${dir}/gtk-3.0/gtk.css`), g4own = read(`${dir}/gtk-4.0/gtk.css`);
  // (0.8.10) the window controls are a sheet of their own, which the GTK 4 user style sheet imports too (gtktheme.h):
  // gtk.css imports it, the round themes LordOS's and the flat ones Flat's
  const wc = `${name.includes('Flat') ? 'Flat' : 'LordOS'}/gtk-4.0/windowcontrols.css`;
  const wcUrl = name === 'LordOS' || name === 'Flat' ? 'windowcontrols.css' : `../../${wc}`;
  eq(`${name}: GTK 4 imports its window controls`, g4own.includes(`@import url("${wcUrl}");`), true);
  const g4 = g4own + read(`assets/gtk/${wc}`);
  eq(`${name}: GTK 3 Adwaita in its mode`, /Adwaita\/(gtk-contained(?:-dark)?)\.css/.exec(g3)?.[1], dark ? 'gtk-contained-dark' : 'gtk-contained');
  eq(`${name}: GTK 4 default in its mode`, /Default\/(Default-(?:light|dark))\.css/.exec(g4)?.[1], dark ? 'Default-dark' : 'Default-light');
  eq(`${name}: the LordOS bar's radius`, /decoration \{ border-radius: 12px 12px 0 0; \}/.test(g3), true);
  // only GTK's own resources: an image file needs gdk-pixbuf's SVG loader (librsvg2-common), not always installed
  eq(`${name}: no image files`, [...g3.matchAll(/url\("([^"]+)"\)/g), ...g4.matchAll(/url\("([^"]+)"\)/g)].every((m) => m[1].startsWith('resource:///org/gtk/') || m[1] === wcUrl), true);
  if (name.includes('Flat')) {
    // a generic name: the portal takes it only with the lordos package's line (gtktheme.h gtk_theme_ours)
    eq(`${name}: index.theme has the lordos marker`, read(`${dir}/index.theme`).split('\n').includes(`X-LordOS-Theme=${name}`), true);
    eq(`${name}: index.theme fits what portal.c reads`, read(`${dir}/index.theme`).length < 2048, true);
    eq(`${name}: GTK's own icons in the glyph color`, /titlebutton \{[^}]*background-image: none;[^}]*color: @lordos_glyph;[^}]*-gtk-icon-transform: none;/.test(g3), true);
    eq(`${name}: square buttons`, /titlebutton \{[^}]*border-radius: 0;/.test(g3) && /windowcontrols > button \{[^}]*border-radius: 0;/.test(g4), true);
    eq(`${name}: close red under the pointer`, /close:hover[^{]*\{\s*background-color: @lordos_close;/.test(g3) && /button\.close:hover \{ background-color: #d83b33;/.test(g4), true);
    eq(`${name}: dimmed when not in front`, /titlebutton:backdrop \{ opacity: 0\.55; \}/.test(g3) && /button:backdrop \{ opacity: 0\.55; \}/.test(g4), true);
    // the glyphs read on the bar: dark in light mode, light in dark mode, white on the red close
    const glyph = /@define-color lordos_glyph (#[0-9a-f]{6});/.exec(g3)?.[1];
    const lum = (h) => (parseInt(h.slice(1, 3), 16) + parseInt(h.slice(3, 5), 16) + parseInt(h.slice(5, 7), 16)) / 3;
    eq(`${name}: glyphs contrast with the bar`, !!glyph && (lum(glyph) > 128) === dark, true);
    eq(`${name}: white close on red`, /close:hover[^{]*\{\s*background-color: @lordos_close; color: #ffffff; \}/.test(g3), true);
  }
}
const cp = /\ncp -r ((?:assets\/gtk\/[A-Za-z-]+ )+)"\$PKG\/usr\/share\/themes\/"/.exec(mk);
eq('mkdeb.sh installs every theme the portal can name', cp && cp[1].trim().split(' ').map((d) => d.slice('assets/gtk/'.length)).sort(), named);

console.log(`gtk-defaults-test: ${okN} ok, ${bad} failed`);
process.exit(bad ? 1 : 0);
