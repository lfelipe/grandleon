// SPDX-License-Identifier: MIT

// Scan the original spelling of keys after syntax validation. The parsed
// object has already lost any duplicate, including an equivalent escaped key.
export function rejectDuplicateKeys(text) {
  const objects = [];
  for (let cursor = 0; cursor < text.length; ++cursor) {
    const character = text[cursor];
    if (character === "{") {
      objects.push(new Set());
    } else if (character === "}") {
      objects.pop();
    } else if (character === '"') {
      const start = cursor++;
      while (cursor < text.length && text[cursor] !== '"') {
        if (text[cursor] === "\\") ++cursor;
        ++cursor;
      }
      let after = cursor + 1;
      while (after < text.length && " \r\n\t".includes(text[after])) ++after;
      if (text[after] !== ":" || objects.length === 0) continue;
      const key = JSON.parse(text.slice(start, cursor + 1));
      const keys = objects.at(-1);
      if (keys.has(key)) {
        const error = new SyntaxError(`duplicate object key ${JSON.stringify(key)} in JSON at position ${start}`);
        error.code = "SOURCE_JSON_DUPLICATE_KEY";
        error.position = start;
        throw error;
      }
      keys.add(key);
    }
  }
}

export function sourceLocation(text, offset) {
  const prefix = text.slice(0, offset);
  const lines = prefix.split("\n");
  return { line: lines.length - 1, column: lines.at(-1).length };
}
