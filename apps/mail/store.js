// store.js — Mail's signatures and templates (sigmodel.js has the rules). Like the view file (prefs.js): isolated, in
// Mail's own data folder (~/.local/share/lordos/appdata/mail/signatures.json and templates.json, through lord.fs, the
// only folder it may write); run inside the theme's process (a test scene) in the session's settings under
// `mailSignatures` and `mailTemplates`. Display content only: no security meaning, nothing another program reads.
// A signature's picture is kept by lord-maild in its cache (sig-image-put); the file holds only its id.
import { createStore, useStore, isolatedPim, settings, mailAccounts } from '@lordos/sdk';
import { normalizeSignatures, normalizeTemplates } from './sigmodel.js';

export function fileStore(file, key, normalize) {
  const read = () => {
    try {
      if (isolatedPim()) {
        let raw = null;
        try { raw = JSON.parse(lord.fs.read(file)); } catch (e) { raw = null; }
        return normalize(raw);
      }
      return normalize(settings.get()[key]);
    } catch (e) { return normalize(null); }
  };
  const store = createStore(read());
  let timer = 0;
  store.subscribe(() => {
    clearTimeout(timer);
    timer = setTimeout(() => {
      const v = store.get();
      try {
        if (isolatedPim()) lord.fs.write(file, JSON.stringify(v));
        else settings.set((s) => ({ ...s, [key]: v }));
      } catch (e) { /* the disk is full or read-only: the change lasts this session */ }
    }, 300);
  });
  return store;
}

const mailAccts = () => { try { return mailAccounts.list().filter((a) => a.kind === 'mail'); } catch (e) { return []; } };
// with no file yet, signatures.json starts from the accounts file's signatures (sigmodel.js migrateSignatures)
export const mailSignatures = fileStore('signatures.json', 'mailSignatures', (raw) => normalizeSignatures(raw, mailAccts()));
export const mailTemplates = fileStore('templates.json', 'mailTemplates', normalizeTemplates);
export const useSignatures = () => useStore(mailSignatures);
export const useTemplates = () => useStore(mailTemplates);
