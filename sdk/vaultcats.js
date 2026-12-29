// vaultcats.js — the built-in categories of Passwords, in its order: apps/passwords/templates.js adds each one's fields, and
// LordOS's question "Save this account?" offers them (sdk/webpwprompt.jsx). Their names: t(`passwords.cat.${id}`). lord-vault
// has the same list of ids (server/src/vault/vmodel.c vm_cat_offered; server/tests/webpw_model_test.mjs checks they agree).
export const VAULT_CATS = {
  general: { id: 'general', icon: 'folder', color: '#8e8e93' },
  internet: { id: 'internet', icon: 'globe', color: '#0a84ff' },
  email: { id: 'email', icon: 'mail', color: '#5e5ce6' },
  finance: { id: 'finance', icon: 'bank', color: '#30d158' },
  cards: { id: 'cards', icon: 'card', color: '#ff9f0a' },
  network: { id: 'network', icon: 'network', color: '#64d2ff' },
  wifi: { id: 'wifi', icon: 'wifi', color: '#32ade6' },
  ssh: { id: 'ssh', icon: 'terminal', color: '#636366' },
  database: { id: 'database', icon: 'database', color: '#bf5af2' },
  apps: { id: 'apps', icon: 'apps', color: '#ff375f' },
  licenses: { id: 'licenses', icon: 'key', color: '#ffd60a' },
  api: { id: 'api', icon: 'braces', color: '#ac8e68' },
  identity: { id: 'identity', icon: 'id', color: '#ff6961' },
  crypto: { id: 'crypto', icon: 'coin', color: '#f5a623' },
  vpn: { id: 'vpn', icon: 'shield', color: '#34c759' },
  notes: { id: 'notes', icon: 'note', color: '#ffcc00' },
};
