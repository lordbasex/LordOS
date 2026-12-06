/* webselect.c — selecting text by dragging the mouse (docs/WEBAPPS.md, "Editing").
 *
 * WPE WebKit 2.48 is built without ENABLE_DRAG_SUPPORT (OptionsWPE.cmake leaves it off), and in WebCore that switch
 * also holds the code that extends a selection while the left button is dragged (EventHandler's
 * handleMouseDraggedEvent and updateSelectionForMouseDrag): a press places the caret, a double click selects a word,
 * a triple click the paragraph, Shift+click extends, but dragging across text selects nothing. A script of lord-web's
 * own, in an isolated world (the page's scripts can't see or change it), in every frame, does what WebCore would:
 *
 *   - a left press with no Ctrl, Alt or Meta, one click, on something that can be selected (not user-select: none,
 *     not a link, an image or a draggable element: those drag in a browser), whose default the page didn't prevent:
 *     the selection WebKit placed there is the anchor;
 *   - each move with the button held, past 4 px from the press, extends the selection to the point:
 *     document.caretRangeFromPoint for text and editable content (a contenteditable editor), and for a text field
 *     (input, textarea), whose inside caretRangeFromPoint can't reach, the character under the point measured with
 *     the field's own font (a canvas of the script's, never added to the page), lines wrapped as the field wraps them;
 *   - the release ends it. A drag near the top or bottom edge scrolls the page a little.
 *
 * Nothing else: no event is made or prevented, nothing is added to the page, and the selection is the page's own,
 * the one Copy (Ctrl+C, the Edit menu, the context menu) copies.
 *
 * The same script reports a right click the page left alone (its contextmenu event, trusted, not prevented by the
 * page's listeners on the element or the document) to lord-web, with what is under the pointer: an editable field, a
 * selection, a link's address, an image's, and prevents the event's default. WebKit 2.48's WPE port never asks its
 * embedder for a menu (the view's "context-menu" signal doesn't come) and, once its default action asked for one,
 * the view takes no more mouse input (seen on VM 127): so WebKit is never left to ask, and lord-web shows LordOS's
 * own menu from here (webengine.c, web_context_menu). The message handler exists only in this isolated world: the page's scripts can't post to it,
 * and lord-web takes a message only right after the person's own click or key in the window.
 *
 * The report also carries the selected text (at most 16384 characters: Search the web, Copy Link to Highlight), and,
 * in the top frame, the video or audio element under the pointer with its state; the script keeps a weak reference
 * to that element for the menu's Play, Pause, Mute, Loop and Show Controls (webselect_media). Once the person's
 * selection settles (300 ms after its last change) the script reports it too, never a password field's, and lord-web
 * makes it the session's primary selection (webwin_set_primary): LordOS's Speech reads that one aloud.
 *
 * And Ctrl+C (Ctrl+Insert) and Ctrl+A outside an editable field: WPE's WebEditorClient runs its key bindings only
 * where the page can be edited (handleKeyboardEvent returns when !canEdit()), so text the page shows could be
 * selected but never copied from the keyboard. The script reports the key (not prevented by the page) and lord-web
 * runs Copy or Select All.
 *
 * And a copy the page makes itself: a page that handles the copy (or cut) event, puts its own text in the event's
 * clipboardData and prevents the default (a chat that copies messages with their sender and time, or its emoji
 * pictures as text) writes nothing in WPE 2.48: its Pasteboard::writeCustomData, where WebCore commits that data,
 * is empty. The script watches the event (trusted only: WebKit made it for a Copy the person asked for, or for the
 * page's execCommand('copy') right after a click) at every node on its path, in both phases, after the page's
 * listeners there (so a listener that stops the propagation is seen too, unless it stops it at once), and
 * once it is over, if the page prevented the default and left text in it, reports that text (and its HTML) to
 * lord-web, which offers it to the session only right after the person's own key or click in the window. */
#include "web.h"
#include "webwin.h"
#include "websearch.h"
#include "../sec/json.h"

#include <stdio.h>
#include <string.h>

#define SELECT_WORLD "lordos-web-select"
#define WEBSELECT_PRIMARY_MAX (256 * 1024)   /* bytes of the page's selection offered as the primary selection */

static const char SELECT_JS[] =
    "(() => {\n"
    "  if (globalThis.__lordosSelect) return;\n"
    "  globalThis.__lordosSelect = true;\n"
    "  const TEXT_TYPES = ['', 'text', 'search', 'url', 'tel', 'email', 'password'];\n"
    "  const TEXT_MAX = 16384, PRIMARY_MAX = 65536;   // the menu's selection (websearch.h); the primary selection\n"
    "  const fieldOf = (t) => (t instanceof HTMLTextAreaElement || (t instanceof HTMLInputElement && TEXT_TYPES.includes(t.type))) ? t : null;\n"
    "  // where a browser drags rather than selects (a link, an image, a draggable element), or nothing selects\n"
    "  const blocked = (t) => { if (t.closest('a[href], img, [draggable=\"true\"]')) return true; const cs = getComputedStyle(t); return (cs.webkitUserSelect || cs.userSelect) === 'none'; };\n"
    "  let canvas = null;\n"
    "  const widths = new Map();\n"
    "  // the character index under (x, y) in a text field: its font, padding, scroll and wrapping\n"
    "  const fieldIndex = (f, x, y) => {\n"
    "    const cs = getComputedStyle(f), r = f.getBoundingClientRect();\n"
    "    canvas = canvas || document.createElement('canvas');\n"
    "    const ctx = canvas.getContext('2d');\n"
    "    const font = cs.font || `${cs.fontStyle} ${cs.fontWeight} ${cs.fontSize} ${cs.fontFamily}`;\n"
    "    if (ctx.font !== font) { ctx.font = font; widths.clear(); }\n"
    "    const pw = f.type === 'password';\n"
    "    const cw = (ch) => { const c = pw ? '\\u2022' : ch; let w = widths.get(c); if (w === undefined) { w = ctx.measureText(c).width; widths.set(c, w); } return w; };\n"
    "    const px = (v) => parseFloat(v) || 0;\n"
    "    const left = px(cs.paddingLeft) + px(cs.borderLeftWidth), top = px(cs.paddingTop) + px(cs.borderTopWidth);\n"
    "    const inner = f.clientWidth - px(cs.paddingLeft) - px(cs.paddingRight);\n"
    "    let lx = x - r.left - left + f.scrollLeft;\n"
    "    const ly = y - r.top - top + f.scrollTop;\n"
    "    if (cs.direction === 'rtl') lx = inner - lx;\n"
    "    const v = f.value;\n"
    "    const lines = [];\n"
    "    if (!(f instanceof HTMLTextAreaElement)) lines.push([0, v.length]);\n"
    "    else {\n"
    "      const wrap = cs.whiteSpace !== 'pre' && cs.whiteSpace !== 'nowrap';\n"
    "      let i = 0;\n"
    "      for (const para of v.split('\\n')) {\n"
    "        const end = i + para.length;\n"
    "        let ls = i, brk = -1, acc = 0;\n"
    "        for (let k = i; wrap && k < end; k++) {\n"
    "          const w = cw(v[k]);\n"
    "          if (acc + w > inner && k > ls) {\n"
    "            const cut = brk > ls ? brk : k;\n"
    "            lines.push([ls, cut]);\n"
    "            ls = cut; brk = -1; acc = 0;\n"
    "            for (let j = cut; j <= k; j++) acc += cw(v[j]);\n"
    "          } else acc += w;\n"
    "          if (v[k] === ' ' || v[k] === '\\t') brk = k + 1;\n"
    "        }\n"
    "        lines.push([ls, end]);\n"
    "        i = end + 1;\n"
    "      }\n"
    "    }\n"
    "    const lh = px(cs.lineHeight) || px(cs.fontSize) * 1.2;\n"
    "    const li = Math.max(0, Math.min(lines.length - 1, Math.floor(ly / lh)));\n"
    "    if (ly < 0 && lines.length > 1) return 0;\n"
    "    const [ls, le] = lines[li];\n"
    "    let acc = 0;\n"
    "    for (let k = ls; k < le; k++) { const w = cw(v[k]); if (acc + w / 2 > lx) return k; acc += w; }\n"
    "    return li < lines.length - 1 && le > ls && v[le - 1] === ' ' ? le - 1 : le;\n"
    "  };\n"
    "  let st = null;\n"
    "  addEventListener('mousedown', (e) => {\n"
    "    st = null;\n"
    "    if (!e.isTrusted || e.button !== 0 || e.detail > 1 || e.ctrlKey || e.altKey || e.metaKey) return;\n"
    "    const t = e.target instanceof Element ? e.target : e.target && e.target.parentElement;\n"
    "    if (!t || blocked(t)) return;\n"
    "    st = { down: e, x: e.clientX, y: e.clientY, field: fieldOf(t), on: false, anchor: null };\n"
    "  }, true);\n"
    "  addEventListener('mousemove', (e) => {\n"
    "    if (!st) return;\n"
    "    if (!(e.buttons & 1) || st.down.defaultPrevented) { st = null; return; }\n"
    "    if (!st.on) {\n"
    "      if (Math.abs(e.clientX - st.x) < 4 && Math.abs(e.clientY - st.y) < 4) return;\n"
    "      st.on = true;\n"
    "      // the anchor: where WebKit put the caret at the press (the other end after a Shift+click)\n"
    "      if (st.field) {\n"
    "        const f = st.field;\n"
    "        if (document.activeElement !== f) { st = null; return; }\n"
    "        st.anchor = f.selectionDirection === 'backward' ? f.selectionEnd : f.selectionStart;\n"
    "      } else {\n"
    "        const s = getSelection();\n"
    "        if (!s || !s.anchorNode) { st = null; return; }\n"
    "        st.anchor = { node: s.anchorNode, off: s.anchorOffset };\n"
    "      }\n"
    "    }\n"
    "    if (e.clientY < 6) scrollBy(0, -16);\n"
    "    else if (e.clientY > innerHeight - 6) scrollBy(0, 16);\n"
    "    if (st.field) {\n"
    "      const f = st.field, a = st.anchor, i = fieldIndex(f, e.clientX, e.clientY);\n"
    "      if (i < a) f.setSelectionRange(i, a, 'backward'); else f.setSelectionRange(a, i, 'forward');\n"
    "      return;\n"
    "    }\n"
    "    const x = Math.max(0, Math.min(innerWidth - 1, e.clientX)), y = Math.max(0, Math.min(innerHeight - 1, e.clientY));\n"
    "    const r = document.caretRangeFromPoint(x, y);\n"
    "    if (!r || !st.anchor.node.isConnected) return;\n"
    "    try { getSelection().setBaseAndExtent(st.anchor.node, st.anchor.off, r.startContainer, r.startOffset); } catch (err) { st = null; }\n"
    "  }, true);\n"
    "  addEventListener('mouseup', () => { st = null; }, true);\n"
    "  const h = window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lordosMenu;\n"
    "  // after the page's own listeners on the element and the document (registered first, this one runs before any\n"
    "  // the page adds to the window later); its default is always prevented: WPE 2.48's own menu never shows and, once\n"
    "  // asked for, leaves the view taking no more mouse input\n"
    "  if (h) addEventListener('contextmenu', (e) => {\n"
    "    if (!e.isTrusted) return;\n"
    "    const mine = !e.defaultPrevented;\n"
    "    const t = e.target instanceof Element ? e.target : e.target && e.target.parentElement;\n"
    "    const f = t && fieldOf(t);\n"
    "    const editable = !!t && !!(f ? !f.readOnly && !f.disabled : t.isContentEditable);\n"
    "    // in a text field WebKit 2.54 (WPEPlatform) may ask for its own menu: lord-web takes its spelling items from it\n"
    "    if (!(mine && editable && LORD_WK_MENU)) e.preventDefault();\n"
    "    if (!mine || !t) return;\n"
    "    const sel = f ? (f.type === 'password' ? '' : f.value.slice(f.selectionStart, f.selectionEnd)) : String(getSelection() || '');\n"
    "    const a = t.closest('a[href]'), img = t.closest('img');\n"
    "    // a video or audio element, in the top frame only (lord-web runs Play, Mute, Loop… there): kept for them\n"
    "    const med = window === window.top ? t.closest('video, audio') : null;\n"
    "    menuMedia = med ? new WeakRef(med) : null;\n"
    "    const media = med ? { paused: med.paused, muted: med.muted, loop: med.loop, controls: med.controls, src: String(med.currentSrc || ''), video: med instanceof HTMLVideoElement } : null;\n"
    "    h.postMessage(JSON.stringify({ editable, selection: sel.length > 0, text: sel.slice(0, TEXT_MAX), cut: sel.length > TEXT_MAX, top: window === window.top,\n"
    "      link: a ? a.href : '', image: img ? (img.currentSrc || img.src || '') : '', media }));\n"
    "  });\n"
    "  // the context menu's Play, Pause, Mute, Unmute, Loop and Show Controls, on the element it was opened on\n"
    "  let menuMedia = null;\n"
    "  if (h && window === window.top) globalThis.__lordosMediaDo = (what) => {\n"
    "    const m = menuMedia && menuMedia.deref();\n"
    "    if (!m || !m.isConnected) return;\n"
    "    if (what === 'play') { const p = m.play(); if (p && p.catch) p.catch(() => {}); }\n"
    "    else if (what === 'pause') m.pause();\n"
    "    else if (what === 'mute' || what === 'unmute') m.muted = what === 'mute';\n"
    "    else if (what === 'loop') m.loop = !m.loop;\n"
    "    else if (what === 'controls') m.controls = !m.controls;\n"
    "  };\n"
    "  // the person's selection, once it settles, as the session's primary selection (what LordOS's Speech reads and a\n"
    "  // middle click pastes); never a password field's\n"
    "  const selected = () => {\n"
    "    const e = document.activeElement, f = e && fieldOf(e);\n"
    "    if (f) return f.type === 'password' ? '' : f.value.slice(f.selectionStart, f.selectionEnd);\n"
    "    return String(getSelection() || '');\n"
    "  };\n"
    "  let primaryTimer = 0;\n"
    "  const primary = () => {\n"
    "    clearTimeout(primaryTimer);\n"
    "    primaryTimer = setTimeout(() => { const s = selected(); if (s.trim()) h.postMessage(JSON.stringify({ primary: s.slice(0, PRIMARY_MAX) })); }, 300);\n"
    "  };\n"
    "  if (h) { document.addEventListener('selectionchange', primary); addEventListener('select', primary, true); }\n"
    "  // Ctrl+C, Ctrl+Insert and Ctrl+A outside an editable field: WPE's key bindings run only where the page can be\n"
    "  // edited, so a message's text couldn't be copied from the keyboard; lord-web runs the command (after the page's\n"
    "  // own listeners, unless one prevented the key)\n"
    "  if (h) addEventListener('keydown', (e) => {\n"
    "    if (!e.isTrusted || e.defaultPrevented || !e.ctrlKey || e.altKey || e.metaKey || e.shiftKey) return;\n"
    "    const k = String(e.key).toLowerCase();\n"
    "    const key = k === 'c' || k === 'insert' ? 'copy' : k === 'a' ? 'selectAll' : '';\n"
    "    const t = e.target instanceof Element ? e.target : null;\n"
    "    if (!key || (t && fieldOf(t))) return;\n"
    "    // WebKit's own binding runs where the selection can be edited (a copy with the focus in a message box but the\n"
    "    // selection on the messages is lord-web's to run)\n"
    "    const sel = getSelection(), an = sel && sel.anchorNode, ae = an && (an instanceof Element ? an : an.parentElement);\n"
    "    if (key === 'copy' ? ae && ae.isContentEditable : t && t.isContentEditable) return;\n"
    "    h.postMessage(JSON.stringify({ key }));\n"
    "  });\n"
    "  // a copy or cut the page handled itself (preventDefault and clipboardData.setData): WPE 2.48 drops that data, so\n"
    "  // it is read at each node of the event's path, in both phases, after the page's listeners there (added now, they\n"
    "  // come last; the last read wins, also when a listener stopped the propagation) and, once the event is over,\n"
    "  // given to lord-web\n"
    "  const ch = window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.lordosCopy;\n"
    "  const onCopy = (e) => {\n"
    "    if (!e.isTrusted || !e.clipboardData) return;\n"
    "    let text = '', html = '';\n"
    "    const take = (ev) => {\n"
    "      if (ev !== e) return;\n"
    "      try { const d = ev.clipboardData; text = d.getData('text/plain') || ''; html = d.getData('text/html') || ''; } catch (x) { }\n"
    "    };\n"
    "    const path = e.composedPath();\n"
    "    for (const n of path) { n.addEventListener(e.type, take, true); n.addEventListener(e.type, take); }\n"
    "    setTimeout(() => {\n"
    "      for (const n of path) { n.removeEventListener(e.type, take, true); n.removeEventListener(e.type, take); }\n"
    "      if (!e.defaultPrevented) return;\n"
    "      if (!text && html) { try { text = new DOMParser().parseFromString(html, 'text/html').body.innerText || ''; } catch (x) { } }\n"
    "      if (text) ch.postMessage(JSON.stringify({ type: e.type, text, html, href: String(location.href) }));\n"
    "    }, 0);\n"
    "  };\n"
    "  if (ch && window === window.top) { addEventListener('copy', onCopy, true); addEventListener('cut', onCopy, true); }\n"
    "})();\n";

#define MENU_MSG_MAX (512 * 1024)     /* a primary selection of 64K characters, as JSON */

/* the script's report of a right click, { editable, selection, text, cut, top, link, image, media }, of a key,
 * { key: copy|selectAll }, or of the person's selection once it settled, { primary }, as JSON text */
static void on_menu_msg(WebKitUserContentManager *m, JSCValue *v, gpointer d) {
    (void)m;
    Web *w = d;
    if (!w->win || !webwin_user_active(w->win) || !jsc_value_is_string(v)) return;      /* only right after a click */
    char *s = jsc_value_to_string(v);
    JDoc doc;
    size_t n = s ? strlen(s) : 0;
    if (!s || n > MENU_MSG_MAX || json_parse(s, n, &doc, NULL, 0)) { g_free(s); return; }
    const JVal *r = doc.root;
    const char *key = r && r->type == J_OBJ ? json_str(r, "key") : NULL;
    const char *prim = r && r->type == J_OBJ ? json_str(r, "primary") : NULL;
    if (key) {
        if (!strcmp(key, "copy")) web_edit(w, WEBEDIT_COPY);
        else if (!strcmp(key, "selectAll")) web_edit(w, WEBEDIT_SELECT_ALL);
    } else if (prim) {
        if (strlen(prim) <= WEBSELECT_PRIMARY_MAX) webwin_set_primary(w->win, prim);
    } else if (r && r->type == J_OBJ) {
        WebMenuAt a = { 0 };
        const JVal *e = json_get(r, "editable"), *sel = json_get(r, "selection"), *l = json_get(r, "link"), *i = json_get(r, "image");
        const JVal *cut = json_get(r, "cut"), *top = json_get(r, "top"), *md = json_get(r, "media");
        if (e && e->type == J_BOOL && e->num) a.at |= WEBMENU_AT_EDITABLE;
        if (sel && sel->type == J_BOOL && sel->num) a.at |= WEBMENU_AT_SELECTION;
        if (l && l->type == J_STR && l->str[0]) a.link = l->str;
        if (i && i->type == J_STR && i->str[0]) a.image = i->str;
        a.text = json_str(r, "text");
        a.text_cut = (cut && cut->type == J_BOOL && cut->num) || (a.text && strlen(a.text) > WEBSEARCH_SELECTION_MAX);
        /* a selection in a frame: no link to it from the top page's address */
        if (!(top && top->type == J_BOOL && top->num)) a.text_cut = 1;
        if (md && md->type == J_OBJ) {
            static const struct { const char *k; unsigned bit; } flags[] = {
                { "paused", WEBMENU_AT_PAUSED }, { "muted", WEBMENU_AT_MUTED }, { "loop", WEBMENU_AT_LOOP }, { "controls", WEBMENU_AT_CONTROLS },
                { "video", WEBMENU_AT_VIDEO } };
            a.at |= WEBMENU_AT_MEDIA;
            for (size_t k = 0; k < sizeof flags / sizeof flags[0]; k++) {
                const JVal *f = json_get(md, flags[k].k);
                if (f && f->type == J_BOOL && f->num) a.at |= flags[k].bit;
            }
            a.media = json_str(md, "src");
        }
        web_context_menu(w, &a);
    }
    json_free(&doc);
    g_free(s);
}

#define COPY_MSG_MAX (40 * 1024 * 1024)    /* text and HTML of at most 16 MB each, as JSON */
#define COPY_PART_MAX (16 * 1024 * 1024)

/* the script's report of a copy the page handled, { type: copy|cut, text, html }, as JSON text */
static void on_copy_msg(WebKitUserContentManager *m, JSCValue *v, gpointer d) {
    (void)m;
    Web *w = d;
    if (!w->win || !jsc_value_is_string(v)) return;
    if (!webwin_user_active(w->win)) { web_note("page copy refused (copy event): no key or click in the window in the last seconds"); return; }
    char *s = jsc_value_to_string(v);
    size_t n = s ? strlen(s) : 0;
    JDoc doc;
    if (!s || n > COPY_MSG_MAX || json_parse(s, n, &doc, NULL, 0)) { web_note("page copy refused (copy event): too big or not readable"); g_free(s); return; }
    g_free(s);
    const JVal *r = doc.root;
    const char *text = r && r->type == J_OBJ ? json_str(r, "text") : NULL, *html = r && r->type == J_OBJ ? json_str(r, "html") : NULL;
    const char *href = r && r->type == J_OBJ ? json_str(r, "href") : NULL;
    /* the same gate as the clipboard API's writes (webxfer.c): the app's own top-level document, in scope */
    if (!webxfer_in_scope(w, href)) web_note("page copy refused (copy event): not the app's own page");
    else if (!text || !text[0] || strlen(text) > COPY_PART_MAX) web_note("page copy refused (copy event): %s", text && text[0] ? "too long" : "no text");
    else webwin_offer_text(w->win, g_strdup(text), html && html[0] && strlen(html) <= COPY_PART_MAX ? g_strdup(html) : NULL);
    json_free(&doc);
}

void webselect_media(Web *w, const char *what) {
    static const char *const ok[] = { "play", "pause", "mute", "unmute", "loop", "controls" };
    char js[96];
    if (!w->view || !what) return;
    for (size_t i = 0; i < sizeof ok / sizeof ok[0]; i++)
        if (!strcmp(ok[i], what)) {
            snprintf(js, sizeof js, "globalThis.__lordosMediaDo && __lordosMediaDo('%s')", ok[i]);
            webkit_web_view_evaluate_javascript(w->view, js, -1, SELECT_WORLD, NULL, NULL, NULL, NULL);
        }
}

void webselect_init(Web *w) {
    WebKitUserContentManager *ucm = webkit_web_view_get_user_content_manager(w->view);
    if (!ucm) return;
    if (webkit_user_content_manager_register_script_message_handler(ucm, "lordosCopy", SELECT_WORLD))
        g_signal_connect(ucm, "script-message-received::lordosCopy", G_CALLBACK(on_copy_msg), w);
    if (webkit_user_content_manager_register_script_message_handler(ucm, "lordosMenu", SELECT_WORLD))
        g_signal_connect(ucm, "script-message-received::lordosMenu", G_CALLBACK(on_menu_msg), w);
    /* WebKit asks for its own menu (its spelling items) only on WPEPlatform; 2.48's WPE port, once asked, takes no
     * more mouse input, so there the default is always prevented */
    char *js = g_strdup_printf("var LORD_WK_MENU = %s;\n%s", web_menu_webkit_asks() ? "true" : "false", SELECT_JS);
    WebKitUserScript *s = webkit_user_script_new_for_world(js, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START,
                                                           SELECT_WORLD, NULL, NULL);
    g_free(js);
    webkit_user_content_manager_add_script(ucm, s);
    webkit_user_script_unref(s);
}
