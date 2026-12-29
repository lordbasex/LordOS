// options.js — the extension's settings, as the browser's own page of extensions opens them: one (own.js).
import { own } from './own.js';

const api = globalThis.browser ?? globalThis.chrome;
document.documentElement.lang = api.i18n.getUILanguage();
document.documentElement.dir = api.i18n.getMessage('@@bidi_dir') || 'ltr';
document.title = document.querySelector('h1').textContent = api.i18n.getMessage('name');
own(document.getElementById('own'));
