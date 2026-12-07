// registry.js — the compose window's ribbon: what a command is, and the list of every command.
//
// A command is a plain object. Each feature file in this folder exports `commands` (an array of them); this file joins
// them, and Ribbon.jsx draws them in either layout (the one-row bar or the classic ribbon with labelled groups).
//
//   { id: 'insert.table',            unique, '<file>.<name>'
//     tab: 'message' | 'insert' | 'format' | 'draw' | 'options',
//     also: ['message'],             other tabs that show it too (optional)
//     group: one of GROUPS' keys,    its labelled group in the classic layout
//     order: 10,                     position inside the group (ascending)
//     label: 'mail.ribbon.insert.table',   a t() key; the hint, when it differs: hint: '…'
//     icon: ({ size, color }) => node,     our own drawing (apps/mail/glyphs.jsx style), never a text glyph or an emoji
//     kind: 'button' | 'toggle' | 'menu' | 'popover' | 'custom',
//     simple: true,                  shown in the one-row bar (otherwise only in its overflow menu and the classic ribbon)
//     big: true,                     drawn large (icon over label) in the classic layout
//     rich: true,                    needs the rich text editor (disabled in Markdown and plain text)
//     enabled: (ctx) => bool,        default true
//     active: (ctx) => bool,         toggle: pressed
//     run: (ctx) => void,            button, toggle
//     items: (ctx) => [{ label, checked, disabled, onClick } | '-'],     menu
//     popover: (ctx, close) => node, popoverWidth: 220,                  popover (a grid, a picker)
//     render: (ctx, layout) => node  custom (a dropdown such as the font's); layout: 'simple' | 'classic'
//     -- optional, added with Ribbon.jsx (ribbonmodel.js has the rules) --
//     visible: (ctx) => bool,        not drawn at all when false (Markdown's preview switch outside Markdown)
//     compact: true,                 classic layout: the icon alone, no label next to it (B, I, U…)
//     row: 1 | 2 | 3,                classic layout: its row in the group (a group with no `row` fills columns of three)
//     width: 96,                     custom: how wide it is drawn (the one-row bar needs it to know what fits)
//     keepFocus: true,               button, toggle: the editor does not take the keyboard back after run
//   }
// A command that breaks these rules, or repeats an id, is left out (ribbonmodel.js cleanCommands): it never breaks the bar.
//
// ctx, made by Compose.jsx for every draw:
//   ed       the rich editor's handle (RichEditor apiRef.current) or null; see RichEditor.jsx for its methods
//   md       the Markdown editor's handle (BodyEditor: wrap, insert, list, quote, link) in Markdown mode, else null
//   body     the handle of whichever editor is shown (textNow, selRange, focus, cut, copy, paste…), or null
//   format   'rich' | 'markdown' | 'plain': the body's mode
//   view     { preview, togglePreview() }: Markdown's side preview
//   fmt      the format at the caret (ed.state()): { b, i, u, s, c, h, f, z, a, l, q, al, hd, sub, sup, ls, dir, inTable }
//   d, set   the draft (Compose's state: to, cc, bcc, subject, doc, format, options: {…}) and its patch function
//   th       the theme's colors
//   sheet    (node | null) => void: a modal sheet over the compose window (the node gets its own onClose from the caller)
//   say      (text) => void: a line in the status bar for a moment; fail: (text) => void, the error line
//   focus    () => void: back to the editor
//   crypto   { kind, sign, encrypt, hasKey, toggleSign(), toggleEncrypt(), openSecurity() }
//   actions  { attach(), picture(), link(), signatureItems() → menu items, templatesItems() → menu items, sendLater(),
//              saveDraft() → Promise<bool>, setFormat('rich' | 'md' | 'plain'), openSettings(section),
//              sendOne(draft) → Promise (one copy of a draft like `d`, through the normal send path; mail merge),
//              docHtml() → { html, text } of the body as it would be sent }
//   d.options  { importance: 'high' | 'low' | null, readReceipt, deliveryReceipt, noReactions, replyTo }: kept with the
//              draft and sent as `options` in the send and draft requests (ribbonmodel.js normOptions)
import { commands as core } from './core.jsx';
import { commands as insert } from './insert.jsx';
import { commands as options } from './options.jsx';
import { commands as draw } from './draw.jsx';
import { commands as merge } from './merge.jsx';
import { commands as review } from './review.jsx';
import { cleanCommands, commandsOf as tabCommands } from './ribbonmodel.js';

export const TABS = ['message', 'insert', 'format', 'draw', 'options'];
// group → its order in a tab and its title's t() key ('mail.ribbon.group.<key>')
export const GROUPS = ['clipboard', 'text', 'paragraph', 'insert', 'table', 'voice', 'review', 'tags', 'send', 'fields', 'tracking',
  'formatting', 'save', 'print', 'drawTools', 'drawInsert', 'merge'];

export const COMMANDS = cleanCommands([...core, ...insert, ...options, ...draw, ...merge, ...review]);

export const commandsOf = (tab) => tabCommands(COMMANDS, tab, GROUPS);
export const simpleCommands = () => commandsOf('message').filter((c) => c.simple);
