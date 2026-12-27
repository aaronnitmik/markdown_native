// MDN: UTF-8 byte offsets → JS UTF-16 string indices (offsets
// in source coordinates are UTF-8 byte positions; JS `String.prototype.slice`
// uses UTF-16 code units, so non-ASCII text needs an explicit conversion).

// Converts each byte offset to a JS string index. Offsets outside the string
// clamp to text.length; a byte offset inside a multi-byte code point advances
// to the next code point boundary.
export function utf8ByteOffsetsToCharIndices(text, offsets) {
  const result = new Array(offsets.length);
  const order = offsets
    .map((offset, index) => ({ offset: Math.max(0, Number(offset) || 0), index }))
    .sort((a, b) => a.offset - b.offset || a.index - b.index);
  let bytes = 0;
  let charIndex = 0;
  for (const { offset, index } of order) {
    while (charIndex < text.length && bytes < offset) {
      const codePoint = text.codePointAt(charIndex);
      bytes += codePoint <= 0x7f ? 1 : codePoint <= 0x7ff ? 2 : codePoint <= 0xffff ? 3 : 4;
      charIndex += codePoint > 0xffff ? 2 : 1;
    }
    result[index] = charIndex;
  }
  return result;
}

// Slices sections [{id, startOffset, endOffset}] (UTF-8 byte offsets) out of
// the decoded text and returns [{id, startOffset, text}] for the section
// pipeline. MDN: startOffset is preserved (byte offset) — M4 taskToggle maps
// a checkbox click back to a source byte offset (section.startOffset +
// marker offset inside the section).
export function sliceSectionsByUtf8Offsets(text, sections) {
  const offsets = [];
  for (const section of sections) {
    offsets.push(section.startOffset || 0, section.endOffset || 0);
  }
  const indices = utf8ByteOffsetsToCharIndices(text, offsets);
  return sections.map((section, i) => ({
    id: section.id !== undefined ? section.id : i,
    startOffset: section.startOffset || 0,
    text: text.slice(indices[i * 2], indices[i * 2 + 1]),
  }));
}
