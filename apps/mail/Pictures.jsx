// Pictures.jsx — inline pictures of the rich text editor (Mail roadmap stage 2): a picture chosen for a message (a file
// the person picked, decoded by lord-maild in its sandbox: `image-file`) or a signature's logo (kept by lord-maild in its
// cache: `sig-image`). This process only draws the pixels lord-maild sends back.
import { View, Text, Image, useTheme, mailRequest, isolatedPim, pickFileFd } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';

export const PIC_MAX = 480;               // the widest a picture is drawn in the editor (the sent one keeps its size)

// key 'sig:<id>' → a signature picture; else a file in pics[key].file
export function decodePicture(key, pic, maxw = PIC_MAX * 2) {
  if (key.startsWith('sig:')) return mailRequest('sig-image', { id: key.slice(4), maxw });
  return mailRequest('image-file', { maxw }, { files: [pic.file] });
}

// the size to draw a decoded picture at
export const drawSize = (w, h) => (w > PIC_MAX ? { w: PIC_MAX, h: Math.round((h * PIC_MAX) / w) } : { w, h });

export function InlinePicture({ k, pic, w, h, onSize }) {
  const th = useTheme();
  const ref = useRef(null);
  const [img, setImg] = useState(null);
  useEffect(() => {
    let live = true;
    decodePicture(k, pic).then((r) => {
      if (!live) return;
      setImg(r);
      if (r && r.w && onSize) onSize(k, drawSize(r.w, r.h));
    }).catch(() => { if (live) setImg({ error: true }); });
    return () => { live = false; };
  }, [k]);
  useEffect(() => { if (ref.current && img?.image) { lord.mail.bind(ref.current.id, img.image); lord.mail.release(img.image); } }, [img?.image]);
  if (img?.image) return <Image ref={ref} style={{ width: w, height: h, objectFit: 'contain' }} />;
  return (
    <View style={{ width: w, height: h, borderRadius: 4, borderWidth: 1, borderColor: th.separator, alignItems: 'center', justifyContent: 'center', backgroundColor: 'rgba(127,127,127,0.10)' }}>
      <Text style={{ fontSize: 13, color: th.textDim }}>{img?.error ? '🖼' : '⋯'}</Text>
    </View>
  );
}

// a picture file from the person: isolated, the system's dialog (an fd); else onPath opens Mail's own file sheet
export function pickPicture() {
  if (!isolatedPim()) return null;
  return pickFileFd();
}
export const pictureFileOk = (name) => /\.(png|jpe?g|gif|bmp)$/i.test(String(name || ''));
