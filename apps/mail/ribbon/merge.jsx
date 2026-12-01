// merge.jsx — the ribbon's mail merge command (see registry.js for the shape): Options → Mail merge opens the sheet
// (MailMerge.jsx) over the compose window. The sheet's Send is the person's own action (handsDeny final).
import { MailMergeSheet, MergeGlyph } from '../MailMerge.jsx';

export const commands = [
  {
    id: 'merge.start',
    tab: 'options',
    group: 'merge',
    order: 10,
    label: 'mail.ribbon.merge.command',
    hint: 'mail.ribbon.merge.hint',
    icon: MergeGlyph,
    kind: 'button',
    big: true,
    run: (ctx) => ctx.sheet(<MailMergeSheet ctx={ctx} onClose={() => ctx.sheet(null)} />),
  },
];
