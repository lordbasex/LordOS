// MOCK-UP: what each section's menu holds. Spanish, invented data.
import { useStore, useCloud, cloudModel, AccountBadge, handsStatus } from '@lordos/sdk';
import { subPage } from './subpage.js';
import { handsPlaceFor } from './handsnav.js';
import { mock, setMenuPage } from './menu.jsx';
import { cloudView } from './Cloud.jsx';
globalThis.__menuCloud = cloudView;

const OK = '#30d158', WARN = '#ff9f0a', OFF = '#8e8e93';
const PRIVACY = [
  { title: 'Lo que ven y oyen', rows: [{ id: 'screen', icon: 'display', label: 'Pantalla' }, { id: 'camera', icon: 'camera', label: 'Cámara' }, { id: 'mic', icon: 'mic', label: 'Micrófono' }] },
  { title: 'Tus cosas', rows: [{ id: 'files', icon: 'folder', label: 'Archivos y carpetas' }, { id: 'clipboard', icon: 'clipboard', label: 'Portapapeles' }] },
  { title: 'Control de la computadora', rows: [{ id: 'remote', icon: 'remote', label: 'Control remoto' }, { id: 'keys', icon: 'keyboard', label: 'Atajos de teclado' }, { id: 'apps', icon: 'launch', label: 'Abrir otras apps' },
    { id: 'usb', icon: 'usb', label: 'Dispositivos USB' }, { id: 'bt', icon: 'bluetooth', label: 'Bluetooth' }, { id: 'vr', icon: 'headset', label: 'Realidad virtual' }] },
  { title: 'Conexión', rows: [{ id: 'net', icon: 'globe', label: 'Red' }, { id: 'rules', icon: 'rules', label: 'Reglas de red' }, { id: 'lists', icon: 'block', label: 'Listas de bloqueo' }, { id: 'activity', icon: 'activity', label: 'Actividad de red' }, { id: 'place', icon: 'location', label: 'Ubicación' }] },
  { title: 'Avisos', rows: [{ id: 'notif', icon: 'bell', label: 'Notificaciones' }, { id: 'baritem', icon: 'baritem', label: 'Ícono junto al reloj' }, { id: 'idle', icon: 'away', label: 'Saber si no estás' }] },
  { title: 'Seguridad', rows: [{ id: 'ai', icon: 'sparkle', label: 'Inteligencia artificial' }, { id: 'history', icon: 'history', label: 'Historial' }] },
];

export function useMenu(section) {
  const m = useStore(mock), sub = useStore(subPage), v = useStore(cloudView), st = useCloud(), hs = useStore(handsStatus);
  // the counts and the dots are the scene's (server/tests/settings_menus_scene/driver.js)
  if (section === 'privacy') return { groups: PRIVACY.map((g) => ({ ...g, rows: g.rows.map((r) => ({ ...r, ...(m.rows || {})[r.id] })) })), page: m.page.privacy, pick: (p) => setMenuPage('privacy', p) };
  if (section === 'ai') {
    const on = (hs.clients || []).some((c) => c.kind === 'claude' && c.state === 'granted');
    const groups = [
      { rows: [{ id: 'home', icon: 'overview', label: 'Resumen' }] },
      { title: 'Funciones', rows: [{ id: 'writing', icon: 'pencil', label: 'Escritura' }, { id: 'sentinela', icon: 'shield', label: 'Sentinela' }] },
      { title: 'Lo que sabe hacer', rows: [{ id: 'brain', icon: 'brain', label: 'Cerebro' }, { id: 'ear', icon: 'ear', label: 'Oído' }, { id: 'voice', icon: 'voice', label: 'Voz' }, { id: 'eye', icon: 'eye', label: 'Visión' }, { id: 'img', icon: 'image', label: 'Imagen' }] },
      { title: 'Manos: mouse y teclado', never: true, rows: [{ id: 'hands/claude', icon: 'terminal', label: 'Claude Code', detail: on ? 'conectado' : 'sin conectar', dot: on ? OK : undefined }, { id: 'hands/alma', icon: 'hand', label: 'Alma' }, { id: 'hands/other', icon: 'apps', label: 'Otros programas' },
        { id: 'hands/installed', icon: 'list', label: 'Habilidades instaladas', detail: '22' }, { id: 'hands/available', icon: 'download', label: 'Habilidades disponibles' }, { id: 'hands/settings', icon: 'gear', label: 'Ajustes de Manos' }, { id: 'hands/audit', icon: 'logs', label: 'Registro de acciones' }] },
    ];
    return { groups, page: sub || 'home', pick: (p) => { mock.set({ list: false }); subPage.set(p === 'home' ? null : handsPlaceFor(p)); } };
  }
  if (section === 'cloud') {
    const accs = cloudModel.sortAccounts((st && st.accounts) || []);
    const groups = [
      { rows: [{ id: 'home', icon: 'overview', label: 'Resumen' }] },
      { title: 'Cuentas', rows: accs.map((a) => ({ id: a.id, badge: <AccountBadge color={cloudModel.accountColor((st && st.accounts) || [], a.id)} size={18} />, label: a.name, detail: null,
        dot: a.disabled ? OFF : a.state === 'signin' ? WARN : OK })) },
      { title: 'Para todas', rows: [{ id: 'space', icon: 'computer', label: 'En esta computadora' }, { id: 'speed', icon: 'speed', label: 'Velocidad y pausas' }, { id: 'service', icon: 'info', label: 'Servicio y rclone' }] },
    ];
    return { groups, page: v.page || m.page.cloud, pick: (p) => { if (accs.some((a) => a.id === p)) cloudView.set({ page: p, sheet: null }); else { cloudView.set({ page: null, sheet: null }); setMenuPage('cloud', p); } } };
  }
  if (section === 'network') {
    const ifs = (lord.net ? lord.net.interfaces() : []).filter((i) => i.type !== 'loopback' && i.type !== 'wireguard' && i.type !== 'wifi');
    const vpns = lord.net ? lord.net.vpnList() : [];
    const groups = [
      { title: 'Conexiones', rows: [{ id: 'wifi', icon: 'wifi', label: 'Wi-Fi', detail: 'Casa', dot: OK },
        ...ifs.filter((i) => i.type === 'ethernet').map((i) => ({ id: `if:${i.name}`, icon: 'ethernet', label: 'Cable de red', detail: i.carrier ? i.name : 'sin cable', dot: i.carrier ? OK : OFF })),
        ...ifs.filter((i) => i.type !== 'ethernet').map((i) => ({ id: `if:${i.name}`, icon: 'share', label: i.name, detail: 'puente', dot: OK }))] },
      { title: 'Redes privadas', rows: [{ id: 'vpn', icon: 'vpn', label: 'VPN', detail: String(vpns.length) }] },
    ];
    return { groups, page: m.page.network, pick: (p) => setMenuPage('network', p) };
  }
  return null;
}
