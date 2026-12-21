// unsaved.js — the parts of a Databases window holding work that isn't on the server or in the favorites file yet: a
// table's structure changes waiting for Apply, a cell being edited, a row being added, a connection form with changes,
// query text not run since it was typed. A theme switch discards the JS context, the connections with it, and these
// with them, so Settings asks first (QA Round 12 TL-1; index.jsx: useUnsavedWork). Nothing here goes to a new theme:
// applying an ALTER TABLE or saving a favorite is always the person's own step. A change of language keeps the
// connection form and the structure changes in memory (connect.jsx, structure.jsx) and the query text with its tab.
import { useEffect, useRef } from 'react';

const parts = new Set();
let seq = 0;

export const databasesUnsaved = () => parts.size > 0;

// A part says whether it holds unsaved work now; it stops counting when it goes.
export function useUnsavedPart(on) {
  const key = useRef(0);
  if (!key.current) key.current = ++seq;
  useEffect(() => {
    if (on) parts.add(key.current); else parts.delete(key.current);
  }, [!!on]);
  useEffect(() => () => { parts.delete(key.current); }, []);
}
