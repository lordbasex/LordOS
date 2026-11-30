// siglumomodel.js — the details "✨ Create with Lumo" sends for a signature (SigLumo.jsx): pure, for tests
// (server/tests/mail_siglumo_test.mjs). Only what the person typed, one line each, trimmed and capped, so the model has
// nothing else to go on (writing.c's task tells it never to invent contact details).
export const SIG_FIELD_MAX = 200;
const clean = (s) => String(s || '').replace(/[\u0000-\u001f\u007f]/g, ' ').replace(/\s+/g, ' ').trim().slice(0, SIG_FIELD_MAX);

export function sigLumoText(f) {
  const parts = [clean(f?.name), clean(f?.role), clean(f?.company), clean(f?.contact)].filter(Boolean);
  return parts.length && clean(f?.name) ? parts.join('\n') : '';
}
