// themechildmodel.js — how a child a community theme hands to an element crosses the facade (sdk/themeapi.js), pure:
// no lord.* calls. Tests in server/tests/theme_child_model_test.mjs.
//
// A function as children is a render prop (`<Tile>{(color) => <Glyph color={color} />}</Tile>`): the component calls it,
// it never reaches a node. The facade used to clean every child as a node, so a function child became null and the
// theme's component threw "not a function" (Celeste's Sidebar tile, 0.8.9.6.3): the theme was taken off at its first
// click on the rail's quick block. Now:
//   - to the theme's own function component (realm 2): the function as it is (theme code calling theme code, under the
//     theme's policy either way: its frame is on the stack); to a facade component the same, since the facade's
//     wrapper sanitizes its own props again (themeProps: wrapped for a component, dropped for a host node);
//   - to any other component that takes children (a memo or forwardRef of the theme's, LordOS's own): wrapped as every
//     other function prop is (wrap: called tainted, its arguments handed to the theme as copies, what it returns
//     sanitized as a node);
//   - to a host element: never; a host element's children stay nodes only (the caller cleans them, a function is
//     dropped);
//   - anything else: cleaned as a node (clean).
// own: the element's type is the theme's own function or the facade's; host: it is a host element (a string type).
export function themeChild(c, { own = false, host = false, clean, wrap }) {
  if (typeof c === 'function') {
    if (host) return null;
    return own ? c : wrap(c);
  }
  return clean(c);
}
