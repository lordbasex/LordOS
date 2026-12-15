// forcequit_skin_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): Force Quit with its list stubbed
// (tests/app_skin_helpers.js). Force Quit stays disabled until a listed app is chosen; quitting is Force Quit's own.
// (QA Round 11, HF-1) a skin's Force Quit command never ends an app on an AI agent's input below `full`
// (sdk/appcontrol.js forceQuit): the call is told hidden-from-agent, the app keeps running.
import React from 'react';
import { mountStubbed, commonChecks, check, flush } from './app_skin_helpers.js';
import { registerBuiltinApp, wm, windows } from '../../sdk/windows.js';
import App from '../../apps/forcequit/index.jsx';

registerBuiltinApp({ id: 'qanotes', Component: () => React.createElement('View', null) });
const st = await mountStubbed('forcequit', App);
const m = () => st.seen.list;
check('forcequit: the list and Force Quit, disabled', m() && Array.isArray(m().items) && m().commands[0].id === 'quit' && m().commands[0].disabled);
m().actions.select('nosuchapp');
await flush();
check('forcequit: an app not listed is refused', !m().items.some((x) => x.selected) && m().commands[0].disabled);

const open = () => windows.get().some((w) => w.app === 'qanotes');
const said = [];
let agent = false, full = false;
const prevHands = globalThis.lord.hands;
globalThis.lord.hands = { injecting: () => agent, agentOpen: () => full, refuseInput: (w) => { said.push(w); } };
const quitIt = async () => {
  wm.open('qanotes');
  await flush();
  const key = m().items.find((x) => x.key === 'qanotes')?.key;
  m().actions.select(key);
  await flush();
  const ready = !!key && !m().commands[0].disabled;
  m().actions.command('quit');
  await flush();
  return ready;
};
agent = true;
check('forcequit: the agent picks a running app', await quitIt());
check('forcequit: the agent\'s Force Quit below full is refused: the app keeps running', open() && said.join() === 'hidden-from-agent' && m().error, said.join());
full = true;
said.length = 0;
check('forcequit: at full it is the agent\'s too (a person-only window it reached, counted danger)', (await quitIt()) && !open() && !said.length);
agent = false;
full = false;
check('forcequit: the person\'s own Force Quit ends the app', (await quitIt()) && !open() && !said.length);
globalThis.lord.hands = prevHands;
await commonChecks('forcequit', st, { bar: 'list' });
process.exit(0);
