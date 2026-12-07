// draw.jsx — the ribbon's Draw tab (see registry.js for the shape of a command): the drawing canvas (DrawCanvas.jsx),
// opened by its own button or by a tool's (the canvas then starts with that tool). A drawing lives in the canvas until
// it is inserted: there is no ink over the message's text, so the tools have nothing to act on outside the canvas.
//
// Insert needs the compose window to take a picture this process made: ctx.actions.pictureBytes(bytes, name, size),
// which puts the PNG in the message as an inline picture, exactly like one chosen from a file. Where the compose window
// doesn't give it, the canvas says so and offers Save as Picture (the system's save dialog) instead.
import { DrawCanvas, DrawIcon } from '../DrawCanvas.jsx';

const icon = (kind) => ({ size, color }) => <DrawIcon kind={kind} size={size} color={color} />;

function open(ctx, tool) {
  const give = ctx.actions && typeof ctx.actions.pictureBytes === 'function' ? ctx.actions.pictureBytes : null;
  const close = () => { ctx.sheet(null); ctx.focus?.(); };
  ctx.sheet(
    <DrawCanvas tool={tool} onClose={close}
      onInsert={give ? (f) => give(f.bytes, f.name, { w: f.pointW, h: f.pointH, pxW: f.width, pxH: f.height }) : null} />,
  );
}

const tool = (name, order) => ({
  id: `draw.${name}`, tab: 'draw', group: 'drawTools', order, label: `mail.ribbon.draw.${name}`, hint: `mail.ribbon.draw.hint.${name}`,
  icon: icon(name), kind: 'button', rich: true, run: (ctx) => open(ctx, name),
});

export const commands = [
  tool('select', 10), tool('lasso', 20), tool('eraser', 30), tool('pen', 40), tool('highlighter', 50),
  { id: 'draw.canvas', tab: 'draw', also: ['insert'], group: 'drawInsert', order: 10, label: 'mail.ribbon.draw.canvas', hint: 'mail.ribbon.draw.canvasHint',
    icon: icon('canvas'), kind: 'button', big: true, rich: true, run: (ctx) => open(ctx, 'pen') },
];
