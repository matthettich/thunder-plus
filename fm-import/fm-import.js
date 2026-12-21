/* FM PATCH IMPORTERS (20 Dec 2026): reads other people's FM patch files and turns them into Thunder Plus layer presets for the chip engines.
   REMOVABLE: this file is the whole parser side (no DOM, no audio); index.html has one clearly marked block ("FM PATCH IMPORT") that calls it, and sw.js lists it as OPTIONAL.
   Delete both and the app is exactly as it was. Nothing here is a factory preset: imported patches are the user's own library, kept in the song (S.presets.layers).

   Formats (every offset below was checked against the project's own documentation / source, see docs/FM-IMPORT.md):
     MEGAfm SysEx (.syx)   Twisted Electrons MEGAfm firmware (ISC): SYSEX.md / NRPN.md / src/sysex.cpp: full-preset dump 0x5C / load 0x5B (NRPN entries) and the old 0x64 bank dump (79 bytes a preset)
     VOPM (.opm)           text, the VOPM / MAME / X68000 voice format: OPM (YM2151)
     TFI (.tfi)            TFM Music Maker, 42 bytes: OPN family
     DMP (.dmp)            DefleMask preset: Genesis (OPN2) and Arcade (OPM) FM instruments
     Furnace (.fui)        Furnace instrument "FINS" with an FM feature: OPN family (type 1), OPM (33), OPZ (19), OPL (14), OPLL (13, ROM voices only)
     WOPN (.wopn, .opni)   libOPNMIDI bank (OPN2 / OPNA), versions 1 and 2
     WOPL (.wopl, .opli)   libADLMIDI bank (OPL2 / OPL3), versions 1 to 3

   A parsed patch is neutral ("fam" = opn | opm | opl | opll) and in the operator order of the chain 1>2>3>4 that the layer fields use (index.html: nkoPatch / nkmPatch / oplPatch):
     opn: {a, fb, lfo, ams, fms, ops:[[mul, dt(-3..3), tl, ks, ar, d1r, d2r, d1l, rr, am, ssg(0 off, 1..8 = mode 0..7)] x4]}
     opm: {a, fb, lfr, lfw, pmd, amd, pms, ams, noi, nfq, w:[8 waves, OPZ], ops:[[mul, dt1(-3..3), dt2, tl, ks, ar, d1r, d2r, d1l, rr, am] x4]}
     opl: {a (0 2-op FM, 1 2-op AM, 2..5 the four 4-op types), fb, am, vb, ops:[[mult, wave, tl, ksl, ar, dr, sl, rr, sustain, ksr, am, vib] x2 or x4]}
   The chips list their operators in the register order 1, 3, 2, 4 (the YM2612 / YM2151 slots; WOPN, TFI, DMP, Furnace and WOPL keep that order): "hw" below. */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) module.exports = factory();
  else root.FMI = factory();
})(typeof self !== 'undefined' ? self : this, function () {
  'use strict';
  const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
  const u8 = (b, i) => b[i] === undefined ? 0 : b[i];
  const u16le = (b, i) => u8(b, i) | (u8(b, i + 1) << 8), u16be = (b, i) => (u8(b, i) << 8) | u8(b, i + 1);
  const s16be = (b, i) => { const v = u16be(b, i); return v & 0x8000 ? v - 0x10000 : v; };
  const cstr = (b, i, n) => { let s = ''; for (let k = 0; k < n && b[i + k]; k++) s += String.fromCharCode(b[i + k]); return s.replace(/[^\x20-\x7e\u00a0-\u00ff]/g, '').trim(); };
  const base = n => String(n || '').replace(/^.*[\\/]/, '').replace(/\.[^.]*$/, '');
  const hw2tp = o => [o[0], o[2], o[1], o[3]];   // hardware (slot) order 1, 3, 2, 4  ->  chain order 1, 2, 3, 4 (an involution)
  const DT_REG = v => (v & 4) ? -(v & 3) : (v & 3);   // the register's DT1: bit 2 = minus (4 is -0)
  const DT_FUR = [-3, -2, -1, 0, 1, 2, 3, 0];   // Furnace / DefleMask / TFI detune 0..6 (3 = none)
  const DT_MEGA = [-3, -2, -1, 0, 0, 1, 2, 3];   // the MEGAfm's detune fader (its detuneFix table 7, 6, 5, 4, 0, 1, 2, 3)
  const SSG = v => (v & 8) ? 1 + (v & 7) : 0;
  const NKO_LFO_HZ = [3.82, 5.33, 5.77, 6.11, 6.60, 9.23, 46.11, 69.22];   // the YM2612 LFO, as index.html NKO_LFO_HZ
  const nkmLfoHz = r => (16 + (r & 15)) * (1 << (r >> 4)) * 3579545 / 68719476736;   // as index.html nkmLfoHz
  const opn0 = () => [1, 0, 127, 0, 31, 0, 0, 0, 15, 0, 0];
  const mk = (name, fam, patch, o) => Object.assign({ name: name || 'Imported', group: '', fam, patch, drum: false, tune: 0, notes: [] }, o || {});
  const result = (format, presets, skipped, lost) => ({ format, presets, skipped: skipped || [], lost: lost || [] });
  const bytesOf = b => b instanceof Uint8Array ? b : new Uint8Array(b);

  /* ---------- MEGAfm ---------- */
  const MEGAFM_LOST = ['Fat (the unison / chorus spread)', 'Voice mode (Wide / Dual Ch3 / Unison)', 'The three firmware LFOs and their links', 'Arpeggiator', 'Glide', 'Fine tune', 'Octave offset', 'Preset volume', 'Note priority and the panel settings'];
  const MEGAFM_MAPPED = ['Algorithm, Feedback', 'All four operators: Detune, Multiplier, Level, Rate scaling, Attack, Decay, Sustain level and rate, Release', 'Envelope mode (SSG-EG: Forward = mode 6, Ping pong = mode 0)', 'Vibrato rate and depth (approximately, as the chip LFO: Vibrato depth -> FMS, rate -> LFO speed)'];
  function megafmFromNrpn(map, name, group) {
    const v = (n, d) => map.has(n) ? map.get(n) & 255 : d;
    const ops = [];
    for (let k = 1; k <= 4; k++) {
      const b = 1000 * (k + 1), m = v(b + 8, 0);   // 2000 OP1, 3000 OP2, 4000 OP3, 5000 OP4 (panel order = the chip's operator numbers)
      ops.push([v(b + 1, 16) >> 4, DT_MEGA[v(b, 0) >> 5], 127 - (v(b + 2, 0) >> 1), v(b + 9, 0) >> 6,
        31 - (v(b + 3, 255) >> 3), 31 - (v(b + 4, 255) >> 3), 31 - (v(b + 6, 255) >> 3), 15 - (v(b + 5, 255) >> 4), 15 - (v(b + 7, 255) >> 4), 0, m === 1 ? 7 : m === 2 ? 1 : 0]);
    }
    const p = { a: v(231, 0) >> 5, fb: v(230, 0) >> 5, lfo: 0, ams: 0, fms: 0, ops };
    const vd = v(502, 0), vr = v(501, 0);
    if (vd >= 8) { p.fms = clamp(Math.round(vd / 255 * 7), 1, 7); p.lfo = 1 + clamp(Math.round(vr / 255 * 4), 0, 4); }
    return mk(name, 'opn', p, { group });
  }
  function megafmLegacy(b, i0, i1, name, out) {   // F0 64 { lo7, flag }... F7: 3950 bytes of EEPROM, 79 a preset (src/dump.cpp sendDump, src/preset.cpp loadPreset)
    const raw = []; for (let i = i0; i + 1 < i1; i += 2) raw.push(b[i] + (b[i + 1] ? 128 : 0));
    const n = Math.floor(raw.length / 79);
    for (let p = 0; p < n; p++) {
      const d = raw.slice(p * 79, p * 79 + 79), blk = [];
      for (let i = 0; i < 4; i++) { const t = d.slice(i * 6, i * 6 + 6); blk.push({ dt: t[0] >> 4 & 7, mul: t[0] & 15, s0: t[0] >> 7 & 1, tl: t[1] & 127, rs: t[2] >> 6 & 3, ar: t[2] & 31, s1: t[2] >> 5 & 1, d1r: t[3] & 31, d2r: t[4] & 31, d1l: t[5] >> 4, rr: t[5] & 15 }); }
      if (d.slice(0, 24).every(x => x === 0 || x === 255) || (d[30] & 255) > 7) continue;   // an empty slot
      // storage order: OP1, OP3, OP2, OP4 (YM slot order); the chip's rate scaling of OP2 / OP3 comes from the other block (src/FM.cpp cases 12 and 21)
      const o = (bi, rsBi) => { const q = blk[bi], r = blk[rsBi]; return [q.mul, DT_MEGA[q.dt], 127 - q.tl, r.rs, 31 - q.ar, 31 - q.d1r, 31 - q.d2r, 15 - q.d1l, 15 - q.rr, 0, q.s1 ? (q.s0 ? 1 : 7) : 0]; };
      const ops = [o(0, 0), o(2, 1), o(1, 2), o(3, 3)];   // chain order OP1, OP2, OP3, OP4
      const vd = d[37] & 255, vr = d[36] & 255, pp = { a: d[30] & 7, fb: d[31] & 7, lfo: 0, ams: 0, fms: 0, ops };
      if (vd >= 8) { pp.fms = clamp(Math.round(vd / 255 * 7), 1, 7); pp.lfo = 1 + clamp(Math.round(vr / 255 * 4), 0, 4); }
      out.push(mk(name + ' ' + String(p + 1).padStart(2, '0'), 'opn', pp, { group: name }));
    }
    return n;
  }
  function parseMegafm(bytes, fileName) {
    const b = bytesOf(bytes), name = base(fileName) || 'MEGAfm', out = [], skipped = []; let msgs = 0;
    for (let i = 0; i < b.length; i++) {
      if (b[i] !== 0xF0) continue;
      let e = i + 1; while (e < b.length && b[e] !== 0xF7) e++;
      if (e >= b.length) break;
      msgs++;
      if (b[i + 1] === 0 && b[i + 2] === 0x21 && b[i + 3] === 0x44) {
        const cmd = b[i + 4];
        if (cmd === 0x5B || cmd === 0x5C) {
          const alen = b[i + 5], s = i + 6 + 2 * alen, map = new Map();
          if (alen > 16 || s > e || (e - s) % 4) { skipped.push('preset ' + msgs + ': the length is not a whole number of NRPN entries'); i = e; continue; }
          for (let k = s; k < e; k += 4) map.set((b[k] << 7) | b[k + 1], (b[k + 2] << 7) | b[k + 3]);
          out.push(megafmFromNrpn(map, name + ' ' + String(out.length + 1).padStart(2, '0'), name));
        } else if (cmd === 0x5D || cmd === 0x5E) skipped.push('an arpeggiator sequence (not a sound)');
        else skipped.push('a message with an unknown MEGAfm command (' + cmd + ')');
      } else if (b[i + 1] === 0x64) { const n = megafmLegacy(b, i + 2, e, name, out); if (!n) skipped.push('an old-style bank dump with no whole preset in it'); }
      else skipped.push('a SysEx message that is not a MEGAfm preset (this may be a firmware update)');
      i = e;
    }
    if (!msgs) skipped.push('no SysEx message found');
    return result('MEGAfm SysEx', out, skipped, MEGAFM_LOST);
  }

  /* ---------- VOPM (.opm) ---------- */
  function parseVopm(bytes, fileName) {
    const txt = typeof bytes === 'string' ? bytes : new TextDecoder('utf-8').decode(bytesOf(bytes)), out = [], skipped = [], grp = base(fileName) || 'VOPM';
    let cur = null;
    const fin = () => { if (!cur) return; const miss = ['LFO', 'CH', 'M1', 'C1', 'M2', 'C2'].filter(k => !cur[k]);
      if (miss.length) { skipped.push('“' + cur.name + '”: missing ' + miss.join(', ')); cur = null; return; }
      const [lfrq, amd, pmd, wf, nfrq] = cur.LFO, [, fl, con, ams, pms, , ne] = cur.CH;
      const op = a => [a[7], (a[8] & 4) ? -(a[8] & 3) : (a[8] & 3), a[9] & 3, a[5], a[6], a[0], a[1], a[2], a[4], a[3], a[10] & 1];   // AR D1R D2R RR D1L TL KS MUL DT1 DT2 AMS-EN
      out.push(mk(cur.name, 'opm', { a: con & 7, fb: fl & 7, lfr: clamp(lfrq, 0, 255), lfw: wf & 3, pmd: clamp(pmd, 0, 127), amd: clamp(amd, 0, 127), pms: pms & 7, ams: ams & 3, noi: ne & 1, nfq: nfrq & 31, w: [0, 0, 0, 0], ops: [op(cur.M1), op(cur.C1), op(cur.M2), op(cur.C2)] }, { group: grp }));
      cur = null; };
    for (const raw of txt.split(/\r?\n/)) {
      const l = raw.replace(/\/\/.*$/, '').trim(); if (!l) continue;
      let m = /^@\s*:\s*(\d+)\s*(.*)$/.exec(l);
      if (m) { fin(); cur = { name: (m[2] || '').trim().slice(0, 60) || ('Voice ' + m[1]) }; continue; }
      m = /^(LFO|CH|M1|C1|M2|C2)\s*:\s*([-\d\s]+)$/i.exec(l);
      if (m && cur) { const a = m[2].trim().split(/\s+/).map(Number); const need = { LFO: 5, CH: 7 }[m[1].toUpperCase()] || 11; if (a.length >= need && a.every(Number.isFinite)) cur[m[1].toUpperCase()] = a; }
    }
    fin();
    if (!out.length && !skipped.length) skipped.push('no voices found (a VOPM file has @:n lines)');
    return result('VOPM (.opm)', out, skipped, ['PAN, the SLOT mask and the CH note-enable are ignored']);
  }

  /* ---------- TFI, DMP ---------- */
  function opnOpsFrom(rows) { return hw2tp(rows).map(r => r); }
  function parseTfi(bytes, fileName) {
    const b = bytesOf(bytes);
    if (b.length !== 42) return result('TFI', [], ['a TFI file is exactly 42 bytes (this one is ' + b.length + ')']);
    const rows = [];
    for (let i = 0; i < 4; i++) { const o = 2 + i * 10;   // mult, dt, tl, rs, ar, dr, sr (d2r), rr, sl, ssg
      rows.push([b[o] & 15, DT_FUR[b[o + 1] & 7], b[o + 2] & 127, b[o + 3] & 3, b[o + 4] & 31, b[o + 5] & 31, b[o + 6] & 31, b[o + 8] & 15, b[o + 7] & 15, 0, SSG(b[o + 9])]); }
    return result('TFI', [mk(base(fileName) || 'TFI', 'opn', { a: b[0] & 7, fb: b[1] & 7, lfo: 0, ams: 0, fms: 0, ops: opnOpsFrom(rows) })], [], ['TFI has no LFO, AMS or FMS, and no per-operator AM']);
  }
  function parseDmp(bytes, fileName) {
    const b = bytesOf(bytes), name = base(fileName) || 'DMP'; let i = 0;
    const ver = b[i++]; if (ver > 11) return result('DMP', [], ['unknown DMP version ' + ver]);
    let sys = 2;
    if (ver >= 11) { sys = b[i++]; if (sys !== 2 && sys !== 8 && sys !== 9 && sys !== 1) return result('DMP', [], ['a DMP for another system (' + sys + '), not an OPN / OPM voice']); if (sys === 1) return result('DMP', [], ['a YMU759 DMP: not supported']); }
    let mode = 1; if (ver > 1) mode = b[i++];
    if (!mode) return result('DMP', [], ['a DMP “standard” (non-FM) instrument']);
    let fourOp = true;
    if (ver < 10) { if (ver > 1) { if (b.length === 51) { i++; } else fourOp = !!b[i++]; } else { if (b.length === 49) i++; else fourOp = !b[i++]; } }
    const fms = ver > 1 ? b[i++] : 0, fb = b[i++], alg = b[i++], ams = b[i++];
    if (!fourOp) return result('DMP', [], ['a 2-operator DMP: not supported']);
    const rows = [];
    for (let k = 0; k < 4; k++) { const o = b.slice(i + k * 11, i + k * 11 + 11); if (o.length < 11) return result('DMP', [], ['the file ends early']);
      rows.push({ mul: o[0] & 15, tl: o[1] & 127, ar: o[2] & 31, dr: o[3] & 31, sl: o[4] & 15, rr: o[5] & 15, am: o[6] & 1, rs: o[7] & 3, dt: o[8], d2r: o[9] & 31, ssg: o[10] & 15 }); }
    if (sys === 8) {   // Arcade: YM2151; the DT byte is DT2 << 4 | DT
      const op = r => [r.mul, DT_FUR[r.dt & 7], (r.dt >> 4) & 3, r.tl, r.rs, r.ar, r.dr, r.d2r, r.sl, r.rr, r.am];
      return result('DMP (Arcade)', [mk(name, 'opm', { a: alg & 7, fb: fb & 7, lfr: 0xC8, lfw: 2, pmd: fms ? 40 : 0, amd: ams ? 40 : 0, pms: fms & 7, ams: ams & 3, noi: 0, nfq: 16, w: [0, 0, 0, 0], ops: hw2tp(rows.map(op)) })], [], ['DMP keeps no LFO speed or depth: PMD / AMD are set to a default when PMS / AMS is on']);
    }
    const op = r => [r.mul, DT_FUR[r.dt & 7], r.tl, r.rs, r.ar, r.dr, r.d2r, r.sl, r.rr, r.am, SSG(r.ssg)];
    return result('DMP', [mk(name, 'opn', { a: alg & 7, fb: fb & 7, lfo: fms || ams ? 5 : 0, ams: ams & 3, fms: fms & 7, ops: hw2tp(rows.map(op)) })], [], ['DMP keeps no LFO speed: the LFO is set to 6.6 Hz when FMS / AMS is on']);
  }

  /* ---------- Furnace instrument (.fui) ---------- */
  const FUR_TYPES = { 1: 'opn', 13: 'opll', 14: 'opl', 19: 'opz', 33: 'opm' };
  function parseFui(bytes, fileName) {
    const b = bytesOf(bytes);
    if (String.fromCharCode(b[0], b[1], b[2], b[3]) !== 'FINS') return result('Furnace instrument', [], ['not a Furnace instrument (FINS) file' + (String.fromCharCode(...b.slice(0, 8)).startsWith('-Furnace') ? '; this is the pre-0.6 format, open it in Furnace and save it again' : '')]);
    const type = u16le(b, 6); let i = 8, name = '', fm = null;
    while (i + 4 <= b.length) {
      const code = String.fromCharCode(b[i], b[i + 1]), len = u16le(b, i + 2), s = i + 4; i = s + len;
      if (code === 'EN') break;
      if (code === 'NA') name = cstr(b, s, len);
      else if (code === 'FM') {
        let p = s; const oc = u8(b, p++), cnt = oc & 15, en = [!!(oc & 16), !!(oc & 32), !!(oc & 64), !!(oc & 128)];
        const t1 = u8(b, p++), t2 = u8(b, p++), t3 = u8(b, p++); p++;   // t4: block (older files have none: read it only if the length says so)
        fm = { alg: (t1 >> 4) & 7, fb: t1 & 7, ams: (t2 >> 3) & 3, fms: t2 & 7, ops4: !!(t3 & 32), preset: t3 & 31, ops: [], en };
        for (let k = 0; k < cnt && p + 8 <= s + len + 8; k++, p += 8) {
          const o = b.slice(p, p + 8);
          fm.ops.push({ mult: o[0] & 15, dt: (o[0] >> 4) & 7, ksr: o[0] >> 7, tl: o[1] & 127, sus: o[1] >> 7, ar: o[2] & 31, vib: (o[2] >> 5) & 1, rs: (o[2] >> 6) & 3, dr: o[3] & 31, ksl: (o[3] >> 5) & 3, am: o[3] >> 7,
            d2r: o[4] & 31, sl: o[5] >> 4, rr: o[5] & 15, ssg: o[6] & 15, ws: o[7] & 7, dt2: (o[7] >> 3) & 3 });
        }
      }
    }
    name = name || base(fileName) || 'Furnace instrument';
    const fam = FUR_TYPES[type];
    if (!fam) return result('Furnace instrument', [], ['“' + name + '”: instrument type ' + type + ' is not an OPN / OPM / OPZ / OPL / OPLL voice']);
    if (!fm) return result('Furnace instrument', [], ['“' + name + '”: no FM data in the file']);
    const dtt = d => DT_FUR[d & 7];
    if (fam === 'opn' && fm.ops.length === 4) {
      const ops = fm.ops.map((o, k) => [o.mult, dtt(o.dt), fm.en[k] ? o.tl : 127, o.rs, o.ar, o.dr, o.d2r, o.sl, o.rr, o.am, SSG(o.ssg)]);
      return result('Furnace instrument', [mk(name, 'opn', { a: fm.alg, fb: fm.fb, lfo: fm.fms || fm.ams ? 5 : 0, ams: fm.ams, fms: fm.fms, ops: hw2tp(ops) })], [], ['Furnace keeps no LFO speed: 6.6 Hz when FMS / AMS is on']);
    }
    if ((fam === 'opm' || fam === 'opz') && fm.ops.length === 4) {
      const ops = fm.ops.map((o, k) => [o.mult, dtt(o.dt), o.dt2, fm.en[k] ? o.tl : 127, o.rs, o.ar, o.dr, o.d2r, o.sl, o.rr, o.am]);
      const pm = { a: fm.alg, fb: fm.fb, lfr: 0xC8, lfw: 2, pmd: fm.fms ? 40 : 0, amd: fm.ams ? 40 : 0, pms: fm.fms, ams: fm.ams, noi: 0, nfq: 16, w: fm.ops.map(o => fam === 'opz' ? o.ws : 0), ops: hw2tp(ops) };
      pm.w = hw2tp(pm.w);
      return result('Furnace instrument', [mk(name, 'opm', pm, { notes: fam === 'opz' ? ['OPZ voice: best on the OPZ (ymfm) chip, which has the per-operator waves'] : [], opz: fam === 'opz' })], [], ['Furnace keeps no LFO speed or depth: defaults when PMS / AMS is on']);
    }
    if (fam === 'opl' && (fm.ops.length === 2 || fm.ops.length === 4)) {
      const four = fm.ops.length === 4 && fm.ops4;
      const f = o => [o.mult, o.ws, clamp(o.tl, 0, 63), o.ksl, o.ar & 15, o.dr & 15, o.sl, o.rr, o.sus, o.ksr, o.am, o.vib];
      const ops = four ? [f(fm.ops[0]), f(fm.ops[2]), f(fm.ops[1]), f(fm.ops[3])] : [f(fm.ops[0]), f(fm.ops[1])];   // Furnace 4-op order: mod 1, mod 2, car 1, car 2 (orderedOpsL = 0, 2, 1, 3)
      const a = four ? 2 + (fm.alg & 1) + 2 * ((fm.alg >> 1) & 1) : fm.alg & 1;
      return result('Furnace instrument', [mk(name, 'opl', { a, fb: fm.fb, am: 0, vb: 0, ops })], [], ['Tremolo / vibrato depth is a chip-wide switch: left at normal']);
    }
    if (fam === 'opll') {
      if (fm.preset >= 1 && fm.preset <= 15) return result('Furnace instrument', [mk(name, 'opll', { inst: fm.preset })]);
      return result('Furnace instrument', [], ['“' + name + '”: a custom OPLL voice (only the 15 ROM instruments are imported)']);
    }
    return result('Furnace instrument', [], ['“' + name + '”: unsupported operator count']);
  }

  /* ---------- WOPN (OPN2 / OPNA bank) ---------- */
  const isMagic = (b, s) => { for (let i = 0; i < s.length; i++) if (b[i] !== s.charCodeAt(i)) return false; return b[s.length] === 0; };
  function wopnIns(d, off, lfoOn, lfoFreq, group, nm, drum) {
    const hasMs = d.size === 69, ins = d.b.slice(off, off + d.size), ops = [];
    const blank = hasMs ? (u16be(ins, 65) === 0 && u16be(ins, 67) === 0) : (!cstr(ins, 0, 32) && ins.slice(37, 65).every(x => !x));
    if (blank) return null;
    const lfo = u8(ins, 36); let fmsv = lfo & 7, amsv = (lfo >> 4) & 3;
    for (let k = 0; k < 4; k++) { const o = 37 + k * 7;
      ops.push([ins[o] & 15, DT_REG((ins[o] >> 4) & 7), ins[o + 1] & 127, ins[o + 2] >> 6 & 3, ins[o + 2] & 31, ins[o + 3] & 31, ins[o + 4] & 31, ins[o + 5] >> 4 & 15, ins[o + 5] & 15, ins[o + 3] >> 7 & 1, SSG(ins[o + 6])]); }
    const tune = clamp(s16be(ins, 32), -48, 48);
    return mk(cstr(ins, 0, 32) || nm, 'opn', { a: ins[35] & 7, fb: (ins[35] >> 3) & 7, lfo: lfoOn ? lfoFreq + 1 : 0, ams: amsv, fms: fmsv, ops: hw2tp(ops) }, { group, drum, tune: drum ? 0 : tune });
  }
  function parseWopn(bytes, fileName) {
    const b = bytesOf(bytes), file = base(fileName) || 'WOPN';
    let ver = 1, p;
    if (isMagic(b, 'WOPN2-BANK')) p = 11; else if (isMagic(b, 'WOPN2-B2NK')) { ver = u16le(b, 11); p = 13; } else if (isMagic(b, 'WOPN2-INST') || isMagic(b, 'WOPN2-IN2T')) {
      let q = 11, v = 1; if (b[10] === 0 && String.fromCharCode(b[7], b[8], b[9]) === 'N2T') { v = u16le(b, 11); q = 13; }
      const d = { b, size: 65 }, pr = wopnIns(d, q + 1, false, 0, '', file, !!b[q]);
      return result('WOPN instrument', pr ? [pr] : [], pr ? [] : ['a blank instrument']);
    } else return result('WOPN', [], ['not a WOPN bank']);
    if (ver > 2) return result('WOPN', [], ['WOPN version ' + ver + ' is newer than this importer knows (1 and 2)']);
    const mb = u16be(b, p), pb = u16be(b, p + 2), flags = u8(b, p + 4); p += 5;
    if (mb < 1 || pb < 0 || mb > 64 || pb > 64) return result('WOPN', [], ['the bank counts look wrong']);
    const lfoOn = !!(flags & 8), lfoFreq = flags & 7, size = ver >= 2 ? 69 : 65, names = [];
    if (ver >= 2) for (let i = 0; i < mb + pb; i++) { names.push(cstr(b, p, 32)); p += 34; }
    const need = p + size * 128 * (mb + pb);
    if (b.length < need) return result('WOPN', [], ['the file is shorter than its header says (' + b.length + ' of ' + need + ' bytes)']);
    const out = [], d = { b, size }, multi = mb + pb > 1;
    for (let bk = 0; bk < mb + pb; bk++) {
      const drum = bk >= mb, nm = names[bk] || ((drum ? 'Percussion ' : 'Melodic ') + (drum ? bk - mb : bk));
      const group = (multi ? file + ': ' + nm : file).slice(0, 60);
      for (let i = 0; i < 128; i++) { const pr = wopnIns(d, p + (bk * 128 + i) * size, lfoOn, lfoFreq, group, nm + ' ' + i, drum); if (pr) out.push(pr); }
    }
    return result('WOPN', out, [], ['Bank LFO flag: applied to every instrument', 'MIDI key offsets become the layer’s Tune; sound-delay and velocity data are ignored']);
  }

  /* ---------- WOPL (OPL2 / OPL3 bank) ---------- */
  function woplIns(b, off, size, ver, drum, group, nm, am, vb) {
    const ins = b.slice(off, off + size), flags = ins[39], four = !!(flags & 1), pseudo = !!(flags & 2);
    const blank = ver >= 3 ? ((flags & 4) || (u16be(ins, 62) === 0 && u16be(ins, 64) === 0)) : (!cstr(ins, 0, 32) && !ins.slice(42, 62).some(x => x));
    if (blank) return null;
    const fo = k => { const o = 42 + k * 5; return [ins[o] & 15, ins[o + 4] & 7, ins[o + 1] & 63, (ins[o + 1] >> 6) & 3, ins[o + 2] >> 4 & 15, ins[o + 2] & 15, ins[o + 3] >> 4 & 15, ins[o + 3] & 15, (ins[o] >> 5) & 1, (ins[o] >> 4) & 1, (ins[o] >> 7) & 1, (ins[o] >> 6) & 1]; };
    const c1 = ins[40], c2 = ins[41], notes = [];
    let ops, a;
    if (four) { ops = [fo(1), fo(0), fo(3), fo(2)]; a = 2 + (c1 & 1) + 2 * (c2 & 1); }
    else { ops = [fo(1), fo(0)]; a = c1 & 1; if (pseudo) notes.push('Pseudo 4-op (two 2-op voices): only the first voice is imported'); }
    return mk(cstr(ins, 0, 32) || nm, 'opl', { a, fb: (c1 >> 1) & 7, am, vb, ops }, { group, drum, tune: drum ? 0 : clamp(s16be(ins, 32), -48, 48), notes });
  }
  function parseWopl(bytes, fileName) {
    const b = bytesOf(bytes), file = base(fileName) || 'WOPL';
    if (isMagic(b, 'WOPL3-INST')) {
      const ver = u16le(b, 11), pr = woplIns(b, 14, 62, 2, !!b[13], '', file, 0, 0);
      return result('WOPL instrument', pr ? [pr] : [], pr ? [] : ['a blank instrument']);
    }
    if (!isMagic(b, 'WOPL3-BANK')) return result('WOPL', [], ['not a WOPL bank']);
    const ver = u16le(b, 11); if (ver > 3) return result('WOPL', [], ['WOPL version ' + ver + ' is newer than this importer knows (1 to 3)']);
    const mb = u16be(b, 13), pb = u16be(b, 15), flags = u8(b, 17); let p = 19;
    if (mb < 1 || mb > 64 || pb > 64) return result('WOPL', [], ['the bank counts look wrong']);
    const names = []; if (ver >= 2) for (let i = 0; i < mb + pb; i++) { names.push(cstr(b, p, 32)); p += 34; }
    const size = ver >= 3 ? 66 : 62, need = p + size * 128 * (mb + pb);
    if (b.length < need) return result('WOPL', [], ['the file is shorter than its header says (' + b.length + ' of ' + need + ' bytes)']);
    const out = [], multi = mb + pb > 1, am = flags & 1, vb = (flags >> 1) & 1;
    for (let bk = 0; bk < mb + pb; bk++) {
      const drum = bk >= mb, nm = names[bk] || ((drum ? 'Percussion ' : 'Melodic ') + (drum ? bk - mb : bk)), group = (multi ? file + ': ' + nm : file).slice(0, 60);
      for (let i = 0; i < 128; i++) { const pr = woplIns(b, p + (bk * 128 + i) * size, size, ver, drum, group, nm + ' ' + i, am, vb); if (pr) out.push(pr); }
    }
    return result('WOPL', out, [], ['Deep tremolo / vibrato flags come from the bank header', 'Volume-scaling model, delays and velocity offsets are ignored; MIDI key offsets become the layer’s Tune']);
  }

  /* ---------- family conversion (VOPM and DMP-Arcade onto OPN engines, and back) ---------- */
  function convert(p, fam) {
    if (p.fam === fam) return p;
    const q = Object.assign({}, p, { fam, notes: p.notes.slice() }), s = p.patch;
    if (p.fam === 'opm' && fam === 'opn') {
      const ops = s.ops.map(o => [o[0], o[1], o[3], o[4], o[5], o[6], o[7], o[8], o[9], o[10], 0]);
      let lfo = 0; if (s.pms > 0 || s.ams > 0) { const hz = nkmLfoHz(s.lfr); let best = 1e9; NKO_LFO_HZ.forEach((f, i) => { const d = Math.abs(Math.log(f / hz)); if (d < best) { best = d; lfo = i + 1; } }); }
      q.patch = { a: s.a, fb: s.fb, lfo, ams: s.ams, fms: s.pms, ops };
      const lost = []; if (s.ops.some(o => o[2])) lost.push('DT2 (coarse detune)'); if (s.noi) lost.push('the noise generator'); if (s.pmd || s.amd) lost.push('LFO depth (PMD / AMD)'); if (s.lfw !== 2 && (s.pms || s.ams)) lost.push('LFO wave (the OPN LFO is a triangle)');
      if (lost.length) q.notes.push('Lost on the OPN family: ' + lost.join(', '));
    } else if (p.fam === 'opn' && fam === 'opm') {
      const ops = s.ops.map(o => [o[0], o[1], 0, o[2], o[3], o[4], o[5], o[6], o[7], o[8], o[9]]);
      let lfr = 0xC8; if (s.lfo > 0) { let best = 1e9; for (let r = 0; r < 256; r++) { const d = Math.abs(Math.log(nkmLfoHz(r) / NKO_LFO_HZ[s.lfo - 1])); if (d < best) { best = d; lfr = r; } } }
      q.patch = { a: s.a, fb: s.fb, lfr, lfw: 2, pmd: s.fms ? 60 : 0, amd: s.ams ? 60 : 0, pms: s.fms, ams: s.ams, noi: 0, nfq: 16, w: [0, 0, 0, 0], ops };
      if (s.ops.some(o => o[10])) q.notes.push('Lost on the OPM family: SSG-EG');
    } else return null;
    return q;
  }

  /* ---------- layer fields ---------- */
  const OPN_OPK = ['M', 'D', 'L', 'K', 'A', 'R', 'S', 'E', 'Q', 'T', 'G'], OPM_OPK = ['M', 'D', 'E', 'L', 'K', 'A', 'R', 'S', 'Y', 'Q', 'T'], OPL_OPK = ['M', 'W', 'L', 'K', 'A', 'D', 'S', 'R', 'E', 'Q', 'T', 'V'];
  // target id -> {fam, name, type, f: extra layer fields}
  const TARGETS = {
    'nkopn2': { fam: 'opn', name: 'OPN2 (Nuked): the Mega Drive / MEGAfm chip, with its DAC grit', type: 'nkopn2', f: {} },
    'ymopn:3': { fam: 'opn', name: 'OPN2 (ymfm)', type: 'ymopn', f: { ynC: 3, ynD: 0 } },
    'ymopn:1': { fam: 'opn', name: 'OPNA (ymfm)', type: 'ymopn', f: { ynC: 1, ynD: 0 } },
    'ymopn:2': { fam: 'opn', name: 'OPNB (ymfm)', type: 'ymopn', f: { ynC: 2, ynD: 0 } },
    'ymopn:4': { fam: 'opn', name: 'OPN2C / YM3438 (ymfm)', type: 'ymopn', f: { ynC: 4, ynD: 0 } },
    'nkopm': { fam: 'opm', name: 'OPM (Nuked)', type: 'nkopm', f: {} },
    'ymopm:0': { fam: 'opm', name: 'OPM (ymfm)', type: 'ymopm', f: { ymC: 0 } },
    'ymopm:1': { fam: 'opm', name: 'OPZ (ymfm)', type: 'ymopm', f: { ymC: 1 } },
    'nkopl': { fam: 'opl', name: 'OPL3 (Nuked): the Blast Beats / Sound Blaster chip', type: 'nkopl', f: { oDac: 0 } },
    'ymopl:2': { fam: 'opl', name: 'OPL3 (ymfm)', type: 'ymopl', f: { yoC: 2, oDac: 0 } },
    'ymopl:1': { fam: 'opl', name: 'OPL2 (ymfm): 2-op, waves 1-4', type: 'ymopl', f: { yoC: 1, oDac: 0 } },
    'opl': { fam: 'opl', name: 'FM OPL (built in)', type: 'opl', f: {} },
    'ymopll': { fam: 'opll', name: 'OPLL (ymfm)', type: 'ymopll', f: {} },
  };
  const ORDER = { opn: ['nkopn2', 'ymopn:3', 'ymopn:1', 'ymopn:2', 'ymopn:4'], opm: ['nkopm', 'ymopm:0', 'ymopm:1'], opl: ['nkopl', 'ymopl:2', 'ymopl:1', 'opl'], opll: ['ymopll'] };
  /* Which engines a patch of this family can go to, best first. OPN and OPM patches go to each other's engines too (the loss is noted on the preset). */
  function targetsFor(fam) {
    const ids = fam === 'opn' ? ORDER.opn.concat(ORDER.opm) : fam === 'opm' ? ORDER.opm.concat(ORDER.opn) : ORDER[fam] || [];
    return ids.map(id => ({ id, name: TARGETS[id].name, fam: TARGETS[id].fam }));
  }
  function layerOf(p, target, o) {
    o = o || {}; const T = TARGETS[target]; if (!T) throw new Error('unknown target ' + target);
    const q = convert(p, T.fam); if (!q) throw new Error('a ' + p.fam + ' patch can not go to ' + target);
    const s = q.patch, L = {};
    if (T.fam === 'opn') { Object.assign(L, { type: T.type, a: s.a / 7, b: s.fb / 7, nLfo: s.lfo | 0, nAms: s.ams | 0, nFms: s.fms | 0 }); s.ops.forEach((op, k) => OPN_OPK.forEach((c, i) => { L['n' + (k + 1) + c] = op[i]; })); }
    else if (T.fam === 'opm') { Object.assign(L, { type: T.type, a: s.a / 7, b: s.fb / 7, mLfr: s.lfr, mLfw: s.lfw, mPmd: s.pmd | 0, mAmd: s.amd | 0, mPms: s.pms | 0, mAms: s.ams | 0, mNoi: s.noi | 0, mNfq: s.nfq }); s.ops.forEach((op, k) => OPM_OPK.forEach((c, i) => { L['m' + (k + 1) + c] = op[i]; })); if (T.type === 'ymopm') for (let k = 1; k <= 4; k++) L['m' + k + 'W'] = T.f.ymC ? (s.w && s.w[k - 1]) | 0 : 0; }
    else if (T.fam === 'opl') { Object.assign(L, { type: T.type, a: s.a / 5, b: s.fb / 7, oAmD: s.am | 0, oVbD: s.vb | 0 }); s.ops.forEach((op, k) => OPL_OPK.forEach((c, i) => { L['o' + (k + 1) + c] = op[i]; })); }
    else Object.assign(L, { type: T.type, a: s.inst / 15, b: 0 });
    Object.assign(L, T.f);
    const env = q.drum ? { mode: 'AHD', atk: 0.1, dec: 400 } : { mode: 'ADSR', atk: 0.5, dec: 600, sus: 1, rel: 300 };
    const out = Object.assign(env, L, { level: q.drum ? 0.8 : 0.7 });
    if (q.tune) out.tune = q.tune;
    return out;
  }

  /* ---------- detection ---------- */
  const EXT = /\.(syx|opm|tfi|dmp|fui|wopn|opni|wopl|opli)$/i;
  function parse(bytes, fileName) {
    const b = bytesOf(bytes), n = String(fileName || '').toLowerCase();
    if (b.length >= 4 && String.fromCharCode(b[0], b[1], b[2], b[3]) === 'FINS') return parseFui(b, fileName);
    if (isMagic(b, 'WOPN2-BANK') || isMagic(b, 'WOPN2-B2NK') || isMagic(b, 'WOPN2-INST') || isMagic(b, 'WOPN2-IN2T')) return parseWopn(b, fileName);
    if (isMagic(b, 'WOPL3-BANK') || isMagic(b, 'WOPL3-INST')) return parseWopl(b, fileName);
    if (/\.syx$/.test(n) || b[0] === 0xF0) return parseMegafm(b, fileName);
    if (/\.opm$/.test(n)) return parseVopm(b, fileName);
    if (/\.tfi$/.test(n)) return parseTfi(b, fileName);
    if (/\.dmp$/.test(n)) return parseDmp(b, fileName);
    if (/\.fui$/.test(n)) return parseFui(b, fileName);
    if (/\.(wopn|opni)$/.test(n)) return parseWopn(b, fileName);
    if (/\.(wopl|opli)$/.test(n)) return parseWopl(b, fileName);
    return result('unknown', [], ['not a file this importer knows (.syx .opm .tfi .dmp .fui .wopn .wopl)']);
  }
  return { parse, parseMegafm, parseVopm, parseTfi, parseDmp, parseFui, parseWopn, parseWopl, convert, layerOf, targetsFor, TARGETS, EXT, MEGAFM_LOST, MEGAFM_MAPPED, OPN_OPK, OPM_OPK, OPL_OPK, DT_FUR, DT_MEGA };
});
