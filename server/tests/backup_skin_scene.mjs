// backup_skin_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): Backups with its three pages stubbed
// (tests/app_skin_helpers.js); the jobs, restoring and the settings stay the app's.
import { mountStubbed, commonChecks, check, flush } from './app_skin_helpers.js';
import App from '../../apps/backup/index.jsx';

const st = await mountStubbed('backup', App);
const m = () => st.seen.toolbar;
check('backup: three pages', m() && m().commands.map((c) => c.id).join() === 'jobs,restore,settings');
m().actions.command('restore');
await flush();
check('backup: a page', m().commands[1].active);
await commonChecks('backup', st, {});
process.exit(0);
