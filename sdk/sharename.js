// sharename.js — the name a mounted network share is shown under, no screen. share-mount names its folder
// "<share> on <address>" (share_leaf in server/src/lan/lanaddr.c: a name is never resolved as root), so people read the
// server under the name it was found or typed under, kept by address in settings.netHostNames (Files, GitHub #88 and
// #490). Shared by Files and the Terminal (a tab opened in a share).

// "<share> on <host>" → { share, host } with the host's name when one is known, else null
export function shareParts(name, names) {
  const m = /^(.+) on ([^ ]+)$/.exec(name || '');
  if (!m) return null;
  const known = names && Object.prototype.hasOwnProperty.call(names, m[2]) ? names[m[2]] : '';
  return { share: m[1], host: typeof known === 'string' && known ? known : m[2] };
}

// path is a share's own folder (/media/<user>/<share> on <address>, or under /run/media/<user>): its parts, else null
export function shareFolderParts(path, names) {
  const m = /^(?:\/run)?\/media\/[^/]+\/([^/]+ on (?:\d{1,3}\.){3}\d{1,3})\/?$/.exec(String(path || ''));
  return m ? shareParts(m[1], names) : null;
}

// text (a terminal's title, a path) with each share folder's address replaced by its server's known name:
// "alex@pc: /media/alex/docs on 192.168.1.25/2026" → "alex@pc: /media/alex/docs on NAS-SALON/2026". Display only.
export function withShareNames(text, names) {
  if (!names || typeof text !== 'string') return text;
  return text.replace(/ on ((?:\d{1,3}\.){3}\d{1,3})(?=[/\s]|$)/g, (all, a) => {
    const n = Object.prototype.hasOwnProperty.call(names, a) ? names[a] : '';
    return typeof n === 'string' && n ? ` on ${n}` : all;
  });
}
