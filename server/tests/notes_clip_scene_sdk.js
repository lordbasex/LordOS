// notes_clip_scene_sdk.js — '@lordos/sdk' for tests/notes_clip_scene.mjs: what Notes' editor (apps/notes/NoteEditor.jsx)
// imports, from the SDK's own modules (the clipboard is sdk/clipboard.js's, which the panel uses too).
export { View, Text, addListener } from '@lordos/runtime';
export { ime } from '../../sdk/ime.js';
export { takeTextFocus, keepTextFocus, releaseTextFocus, textFocusOwner } from '../../sdk/components.jsx';
export { clipboard } from '../../sdk/clipboard.js';
export { useTheme } from '../../sdk/theme.js';
export { useEditorSpell, EditorSquiggles, squiggleColorFor, spellHitAt } from '../../sdk/editorextras.jsx';
export { editorValue as handsEditorValue, editorText as handsEditorText } from '../../sdk/handsmodel.js';
