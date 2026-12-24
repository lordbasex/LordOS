// placeicons.jsx — the desktop's icons for Home, the Trash, disks and network places (GitHub #410): LordOS's own
// drawings (assets/icons/desktop/*.png, rendered from assets/brand/desktop/*.svg by tools/gen-desktop-icons.sh, and the
// Dock's Trash, assets/icons/trash-*.png), the same in light and dark.
// A disk with a system on it (sdk/diskicon.js) carries a small mark: ours too, never another system's logo
// (docs/TRADEMARKS.md). A theme's style pack can bring its own (icons.files, sdk/appskins.jsx) under the names
// 'place-home', 'place-trash-empty', 'place-trash-full', 'disk-<kind>' and 'disk-network'.
//
//   <DesktopPlaceIcon place="home" | "trash" | "drive" | "network" size={48} full disk={diskIconOf(…)} />
import { View, Image } from '@lordos/runtime';
import { PackIcon } from './appskins.jsx';

const KINDS = ['internal', 'external', 'stick', 'card', 'optical', 'image'];
const MARK_MIN = 24;
const MARKS = ['windows', 'linux', 'lordos', 'other'];

function Drawn({ name, size }) {
  return <Image src={`asset:icons/desktop/${name}.png`} style={{ width: size, height: size }} />;
}

export function DesktopPlaceIcon({ place, size = 48, full = false, disk }) {
  if (place === 'home') return <PackIcon group="files" name="place-home" size={size} fallback={<Drawn name="home" size={size} />} />;
  if (place === 'trash') {
    const s = full ? 'full' : 'empty';
    return <PackIcon group="files" name={`place-trash-${s}`} size={size}
      fallback={<Image src={`asset:icons/trash-${s}.png`} style={{ width: size, height: size }} />} />;
  }
  const kind = place === 'network' ? 'network' : KINDS.includes(disk?.kind) ? disk.kind : 'external';
  // under MARK_MIN a mark is a blot: the disk alone (its label still names the system)
  const mark = size >= MARK_MIN && place === 'drive' && MARKS.includes(disk?.system) ? disk.system : null;
  const m = Math.round(size * 0.46);
  return (
    <View style={{ width: size, height: size }}>
      <PackIcon group="files" name={`disk-${kind}`} size={size} fallback={<Drawn name={`disk-${kind}`} size={size} />} />
      {mark ? <View style={{ position: 'absolute', right: -Math.round(size * 0.04), bottom: 0, width: m, height: m }}><Drawn name={`system-${mark}`} size={m} /></View> : null}
    </View>
  );
}
