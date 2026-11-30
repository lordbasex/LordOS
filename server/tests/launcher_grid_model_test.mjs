// launcher_grid_model_test.mjs — the launcher's grid leaves out terminal programs unless the person turns them on
// (sdk/launchergridmodel.js, 0.8.9.6.4).
import assert from 'node:assert';
import { isTerminalProgram, launcherGrid, TERMINAL_EMULATOR_IDS } from '../../sdk/launchergridmodel.js';

const linux = (desktopId, extra = {}) => ({ id: `desktop:${desktopId}`, desktopId, kind: 'linux', name: desktopId, categories: '', terminal: false, ...extra });

// (a) Terminal=true entries: fish, htop, mc and LordOS's own Toolkit Audit
for (const id of ['fish', 'htop', 'mc', 'mcedit', 'lordos-toolkit-audit']) assert.ok(isTerminalProgram(linux(id, { terminal: true })), id);

// (b) terminal emulators by category, whatever their id
assert.ok(isTerminalProgram(linux('my-new-term', { categories: 'System;TerminalEmulator;' })));
assert.ok(isTerminalProgram(linux('x', { categories: ' TerminalEmulator ' })));
assert.ok(!isTerminalProgram(linux('x', { categories: 'System;TerminalEmulatorish;' })));   // a whole category, not a prefix
// … and the known ones by desktop id, even with no category (any case, with or without ".desktop")
for (const id of ['foot', 'footclient', 'foot-server', 'xterm', 'uxterm', 'debian-xterm', 'debian-uxterm', 'org.gnome.Terminal', 'Alacritty', 'kitty.desktop'])
  assert.ok(isTerminalProgram(linux(id, { categories: 'System;' })), id);
assert.ok([...TERMINAL_EMULATOR_IDS].every((id) => id === id.toLowerCase()), 'the known ids are kept in lower case');

// never hidden: ordinary Linux apps, Test Bench (a window of its own, Terminal=false), LordOS's own Terminal and any other
// LordOS app, a package, a web app, a Flatpak terminal (installed on purpose from the Store), a machine's guest app
assert.ok(!isTerminalProgram(linux('firefox-esr', { categories: 'Network;WebBrowser;' })));
assert.ok(!isTerminalProgram(linux('lordos-testbench', { categories: 'System;Monitor;' })));
assert.ok(!isTerminalProgram(linux('footprint', { categories: 'Graphics;' })));             // only whole ids
const terminal = { id: 'terminal', kind: 'lordos', name: 'Terminal', category: 'System', categories: 'System;TerminalEmulator;' };
assert.ok(!isTerminalProgram(terminal));
assert.ok(!isTerminalProgram({ id: 'xterm', kind: 'package', terminal: true }));
assert.ok(!isTerminalProgram({ id: 'web:foot', kind: 'web', categories: 'TerminalEmulator' }));
assert.ok(!isTerminalProgram({ id: 'flatpak:org.wezfurlong.wezterm', flatpakId: 'org.wezfurlong.wezterm', kind: 'flatpak', categories: 'System;TerminalEmulator;' }));
assert.ok(!isTerminalProgram({ id: 'vmapp:m:1', kind: 'machine', name: 'xterm' }));
assert.ok(!isTerminalProgram(null) && !isTerminalProgram(undefined) && !isTerminalProgram({}));

// the grid: off (the default) leaves them out and keeps the order; on gives the same list back
const list = [terminal, linux('fish', { terminal: true }), linux('firefox-esr'), linux('foot', { categories: 'System;TerminalEmulator;' }),
  linux('debian-uxterm', { categories: 'System;TerminalEmulator;' }), linux('gimp'), linux('htop', { terminal: true })];
assert.deepEqual(launcherGrid(list, false).map((a) => a.id), ['terminal', 'desktop:firefox-esr', 'desktop:gimp']);
assert.equal(launcherGrid(list, true), list);
const plain = [terminal, linux('gimp')];
assert.equal(launcherGrid(plain, false), plain);               // nothing to leave out: the same array (the cached view)
assert.deepEqual(launcherGrid(null, false), []);
assert.deepEqual(launcherGrid(undefined, true), []);

console.log('launcher-grid-model-test: ok');
