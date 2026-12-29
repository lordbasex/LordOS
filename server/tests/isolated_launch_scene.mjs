// isolated_launch_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): Passwords runs as its own process
// (sdk/isolatedlaunch.js, isolatedApp in sdk/packages.js). When that process can't open a window, because the session's runtime
// folder is gone, the person is told why, the empty window closes, and the app never runs inside the desktop instead.
// Prints "ok <name>" or "FAIL <name> <detail>".
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { launchIsolated, isStarting } from '../../sdk/isolatedlaunch.js';
import { windows } from '../../sdk/windows.js';
import { notifications } from '../../sdk/notify.js';
import errorsEn from '../../assets/locales/en/errors.json';

const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const list = () => { const v = notifications.get(); return Array.isArray(v) ? v : v.list || v.items || []; };
const said = () => list().filter((x) => x.body === errorsEn['apps.sessionFolder'] || x.body === 'apps.sessionFolder').length;
let works = true, code = '';
lord.apps = { ...(lord.apps || {}), launchPackage: () => works, lastError: () => code };

check('it opens: nothing said', launchIsolated('passwords') === 'started' && said() === 0);
check('it is starting: one with a single window isn\'t started again', isStarting('passwords') && !isStarting('mail'));
windows.set((ws) => [...ws, { id: 'linux#1', args: { pkg: true, appId: 'passwords' } }]);
check('until its window is there', !isStarting('passwords'));
windows.set((ws) => ws.filter((w) => w.id !== 'linux#1'));
works = false; code = 'apps.sessionFolder';
check('the folder is gone: told', launchIsolated('passwords') === 'told' && said() === 1 && list()[0].whole && list()[0].sticky, JSON.stringify(list()));
code = '';
check('no process here (a build without it): no reason, and the caller may do without', launchIsolated('passwords') === 'no' && said() === 1);
delete lord.apps.launchPackage;
check('a server without isolated apps', launchIsolated('passwords') === 'no');
process.exit(0);
void React; void rt;
