// androidentries.js — whether the launcher lists the Android entries lord-droid-wm wrote (androidsysmodel.js
// androidEntriesShown), set by androidsys.js after each read of lord.android.state() and read by apps.js. A module of
// its own, with no imports but the store: apps.js can't import androidsys.js (androidsys → notify → privacy →
// appstatus → packages → apps is a cycle). true until the state was first read.
import { createStore } from './store.js';

export const androidEntries = createStore(true);
