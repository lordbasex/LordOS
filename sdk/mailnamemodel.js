// mailnamemodel.js — what an account is called in Mail's sidebar, its accounts panel and the From pop-up, the pure part
// (server/tests/mail_name_model_test.mjs).
//
//   accountTitle(a, presets)        the account's own name (its label, set in the accounts panel) unless it is empty or
//                                   just a provider's preset name ("Outlook.com", "Gmail"…, what Mail used to save), then
//                                   its address
//   accountTitles(accounts, presets) id → title for every account; two that would read the same get their address
//                                   added ("Work (ana@example.com)"), so two Outlook.com accounts never look alike
//   accountColor(a)                 the color dot the person chose, or '' (only #rrggbb is taken)
//
// A display rule: nothing stored changes, so accounts saved before (named "Outlook.com") read as their address too.

const addrOf = (a) => String(a?.email || a?.user || '').trim();

export function accountTitle(a, presets = []) {
  if (!a) return '';
  const name = String(a.name || '').trim();
  const addr = addrOf(a);
  if (!name) return addr;
  if (addr && a.kind !== 'dav' && presets.some((p) => String(p).toLowerCase() === name.toLowerCase())) return addr;
  return name;
}

export function accountTitles(accounts, presets = []) {
  const list = Array.isArray(accounts) ? accounts.filter((a) => a && a.id != null) : [];
  const out = new Map();
  for (const a of list) out.set(a.id, accountTitle(a, presets));
  const seen = new Map();
  for (const a of list) { const k = out.get(a.id).toLowerCase(); seen.set(k, (seen.get(k) || 0) + 1); }
  for (const a of list) {
    const tt = out.get(a.id), addr = addrOf(a);
    if (seen.get(tt.toLowerCase()) > 1 && addr && tt.toLowerCase() !== addr.toLowerCase()) out.set(a.id, `${tt} (${addr})`);
  }
  return out;
}

export const accountColor = (a) => (typeof a?.color === 'string' && /^#[0-9a-fA-F]{6}$/.test(a.color) ? a.color : '');

// The account's icon (Mail roadmap stage 1): up to two letters from its title, the first of its first two words
// ("Work Mail" → "WM", "ana@example.com" → "A"), upper case; '?' for none. Letters are whole characters, never half of
// an emoji or an accented letter written as two code points.
export function accountInitials(title) {
  const s = String(title || '').trim();
  if (!s) return '?';
  const local = s.includes('@') && !/\s/.test(s) ? s.split('@')[0] : s;
  const words = local.split(/[\s._-]+/).filter((w) => /[\p{L}\p{N}]/u.test(w));
  const first = (w) => (w.match(/[\p{L}\p{N}]\p{M}*/u) || [''])[0];
  const out = words.length > 1 && !s.includes('@') ? first(words[0]) + first(words[1]) : first(words[0] || local);
  return (out || '?').toLocaleUpperCase();
}
