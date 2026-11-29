// H9: Playwright-style key names ('Alt+Shift+KeyL', 'Control+Comma', 'F5') to (a) the fields of a DOM KeyboardEvent on a US keyboard, (b) the macOS virtual key code and the characters an NSEvent carries.
// Only the keys the sweeps press (and the usual neighbours) are here. Playwright resolves `key` from `code` the same way (US layout).
const L = 'abcdefghijklmnopqrstuvwxyz';
const DIG_SHIFT = ')!@#$%^&*(';
const PUNCT = { Minus: ['-', '_', 27, 189], Equal: ['=', '+', 24, 187], BracketLeft: ['[', '{', 33, 219], BracketRight: [']', '}', 30, 221], Backslash: ['\\', '|', 42, 220], Semicolon: [';', ':', 41, 186], Quote: ["'", '"', 39, 222],
  Comma: [',', '<', 43, 188], Period: ['.', '>', 47, 190], Slash: ['/', '?', 44, 191], Backquote: ['`', '~', 50, 192] };
// macOS ANSI virtual key codes (HIToolbox Events.h)
const MAC = { KeyA: 0, KeyS: 1, KeyD: 2, KeyF: 3, KeyH: 4, KeyG: 5, KeyZ: 6, KeyX: 7, KeyC: 8, KeyV: 9, KeyB: 11, KeyQ: 12, KeyW: 13, KeyE: 14, KeyR: 15, KeyY: 16, KeyT: 17, Digit1: 18, Digit2: 19, Digit3: 20, Digit4: 21, Digit6: 22, Digit5: 23,
  Digit9: 25, Digit7: 26, Digit8: 28, Digit0: 29, KeyO: 31, KeyU: 32, KeyI: 34, KeyP: 35, Enter: 36, KeyL: 37, KeyJ: 38, KeyK: 40, KeyN: 45, KeyM: 46, Tab: 48, Space: 49, Backspace: 51, Escape: 53, Delete: 117, Home: 115, End: 119, PageUp: 116, PageDown: 121,
  ArrowLeft: 123, ArrowRight: 124, ArrowDown: 125, ArrowUp: 126, F1: 122, F2: 120, F3: 99, F4: 118, F5: 96, F6: 97, F7: 98, F8: 100, F9: 101, F10: 109, F11: 103, F12: 111, Insert: 114 };
for (const [c, v] of Object.entries(PUNCT)) MAC[c] = v[2];
// NSEvent characters for named keys (private-use code points AppKit uses)
const NS = { Enter: '\r', Tab: '\t', Space: ' ', Backspace: '\x7f', Escape: '\x1b', Delete: '', Home: '', End: '', PageUp: '', PageDown: '', ArrowLeft: '', ArrowRight: '', ArrowUp: '', ArrowDown: '', Insert: '' };
for (let i = 1; i <= 12; i++) NS['F' + i] = String.fromCharCode(0xF703 + i);
// US-layout Option characters (non-dead keys only): what a real Mac keyboard puts in `characters` for Option+key, which WebKit turns into KeyboardEvent.key
const OPT = { KeyA: 'å', KeyB: '∫', KeyC: 'ç', KeyD: '∂', KeyF: 'ƒ', KeyG: '©', KeyH: '˙', KeyJ: '∆', KeyK: '˚', KeyL: '¬', KeyM: 'µ', KeyO: 'ø', KeyP: 'π', KeyQ: 'œ', KeyR: '®', KeyS: 'ß', KeyT: '†', KeyV: '√', KeyW: '∑', KeyX: '≈', KeyY: '¥', KeyZ: 'Ω',
  Digit1: '¡', Digit2: '™', Digit3: '£', Digit4: '¢', Digit5: '∞', Digit6: '§', Digit7: '¶', Digit8: '•', Digit9: 'ª', Digit0: 'º', Minus: '–', Equal: '≠', BracketLeft: '“', BracketRight: '‘', Backslash: '«', Semicolon: '…', Quote: 'æ', Comma: '≤', Period: '≥', Slash: '÷', Backquote: '`' };
const OPT_SHIFT = { KeyA: 'Å', KeyB: 'ı', KeyC: 'Ç', KeyD: 'Î', KeyF: 'Ï', KeyG: '˝', KeyH: 'Ó', KeyJ: 'Ô', KeyK: '', KeyL: 'Ò', KeyM: 'Â', KeyO: 'Ø', KeyP: '∏', KeyQ: 'Œ', KeyR: '‰', KeyS: 'Í', KeyT: 'ˇ', KeyV: '◊', KeyW: '„', KeyX: '˛', KeyY: 'Á', KeyZ: '¸',
  Digit1: '⁄', Digit2: '€', Digit3: '‹', Digit4: '›', Digit5: 'ﬁ', Digit6: 'ﬂ', Digit7: '‡', Digit8: '°', Digit9: '·', Digit0: '‚', Minus: '—', Equal: '±', BracketLeft: '”', BracketRight: '’', Backslash: '»', Semicolon: 'Ú', Quote: 'Æ', Comma: '¯', Period: '˘', Slash: '¿' };
export const DEAD_OPTION = new Set(['KeyE', 'KeyI', 'KeyN', 'KeyU', 'Backquote']);   // Option+E ´, Option+I ˆ, Option+N ˜, Option+U ¨, Option+` `: dead keys (the DOM gets key 'Dead')

export function parse(spec) {
  const parts = spec.split('+'); let code = parts.pop(); if (code === '' ) { code = '+'; parts.pop(); }
  if (code.length === 1) {   // Playwright also takes the character: 'Alt+1', 'Alt+r'
    if (/\d/.test(code)) code = 'Digit' + code; else if (/[a-z]/i.test(code)) code = 'Key' + code.toUpperCase(); else if (code === ' ') code = 'Space';
    else { const hit = Object.entries(PUNCT).find(([, v]) => v[0] === code || v[1] === code); if (hit) code = hit[0]; }
  }
  const mods = new Set(parts.map(m => ({ Control: 'ctrl', Ctrl: 'ctrl', Alt: 'alt', Option: 'alt', Shift: 'shift', Meta: 'meta', Command: 'meta', ControlOrMeta: 'ctrl' }[m] || (() => { throw new Error('unknown modifier ' + m); })())));
  return { code, mods };
}
// The DOM fields (US layout): key and legacy keyCode for a code with/without Shift.
export function domKey(code, shift) {
  let m;
  if ((m = /^Key([A-Z])$/.exec(code))) return { key: shift ? m[1] : m[1].toLowerCase(), keyCode: m[1].charCodeAt(0) };
  if ((m = /^Digit(\d)$/.exec(code))) return { key: shift ? DIG_SHIFT[+m[1]] : m[1], keyCode: 48 + +m[1] };
  if (PUNCT[code]) return { key: PUNCT[code][shift ? 1 : 0], keyCode: PUNCT[code][3] };
  if ((m = /^F(\d+)$/.exec(code))) return { key: code, keyCode: 111 + +m[1] };
  const named = { Enter: ['Enter', 13], Tab: ['Tab', 9], Space: [' ', 32], Backspace: ['Backspace', 8], Escape: ['Escape', 27], Delete: ['Delete', 46], Insert: ['Insert', 45], Home: ['Home', 36], End: ['End', 35], PageUp: ['PageUp', 33], PageDown: ['PageDown', 34],
    ArrowLeft: ['ArrowLeft', 37], ArrowUp: ['ArrowUp', 38], ArrowRight: ['ArrowRight', 39], ArrowDown: ['ArrowDown', 40] }[code];
  if (named) return { key: named[0], keyCode: named[1] };
  throw new Error('no DOM key for ' + code);
}
// The NSEvent for a code: macOS key code, `characters` (with the modifiers applied, as AppKit does) and `charactersIgnoringModifiers`.
export function nsKey(code, mods) {
  const kc = MAC[code]; if (kc == null) throw new Error('no macOS key code for ' + code);
  const shift = mods.has('shift'), alt = mods.has('alt'), ctrl = mods.has('ctrl'), meta = mods.has('meta');
  const base = NS[code] != null ? NS[code] : (/^Key/.test(code) ? code[3].toLowerCase() : /^Digit/.test(code) ? code[5] : PUNCT[code] ? PUNCT[code][0] : '');
  const shifted = NS[code] != null ? NS[code] : (/^Key/.test(code) ? code[3] : /^Digit/.test(code) ? DIG_SHIFT[+code[5]] : PUNCT[code] ? PUNCT[code][1] : '');
  let chars = shift ? shifted : base;
  if (alt && !ctrl && !meta && NS[code] == null) chars = DEAD_OPTION.has(code) ? '' : (shift ? OPT_SHIFT[code] : OPT[code]) ?? chars;
  if (ctrl && NS[code] == null && /^Key/.test(code)) chars = String.fromCharCode(code.charCodeAt(3) - 64);   // Control+letter: a control character
  return { kc, chars, charsIm: shift ? shifted : base };   // AppKit's charactersIgnoringModifiers keeps Shift, drops Control / Option / Command
}
export const modNames = ['ctrl', 'alt', 'shift', 'meta'];
