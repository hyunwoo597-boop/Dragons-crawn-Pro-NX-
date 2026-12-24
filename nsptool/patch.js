'use strict';
// xdelta3(VCDIFF, 보조 압축 없음) 패치 적용. 패치 안에 든 구역별 검사값(Adler-32)으로 결과를 확인한다.
const PATCH = (() => {
const adler = d => { let a = 1, b = 0; for (let i = 0; i < d.length;) { const e = Math.min(i + 3800, d.length); for (; i < e; i++) { a += d[i]; b += a; } a %= 65521; b %= 65521; } return (b * 65536 + a) >>> 0; };
const table = (() => { const T = [[[2, 0, 0]]], A = 1, C = 3; for (let z = 0; z < 18; z++) T.push([[A, z, 0]]); for (let m = 0; m < 9; m++) { T.push([[C, 0, m]]); for (let z = 4; z < 19; z++) T.push([[C, z, m]]); }
  for (let m = 0; m < 6; m++) for (let a = 1; a < 5; a++) for (let c = 4; c < 7; c++) T.push([[A, a, 0], [C, c, m]]); for (let m = 6; m < 9; m++) for (let a = 1; a < 5; a++) T.push([[A, a, 0], [C, 4, m]]); for (let m = 0; m < 9; m++) T.push([[C, 4, m], [A, 1, 0]]); return T; })();
function rd(b, p, e) { const r = { p, u8() { if (r.p >= e) throw Error('패치 자료가 손상됐습니다'); return b[r.p++]; }, vi() { let v = 0, c; do { c = r.u8(); v = v * 128 + (c & 127); } while (c & 128); return v; }, end: () => r.p >= e }; return r; }
function windows(b) {
  if (b[0] !== 0xd6 || b[1] !== 0xc3 || b[2] !== 0xc4) throw Error('xdelta 패치가 아닙니다'); const r = rd(b, 4, b.length), hi = r.u8(); if (hi & 3) throw Error('지원하지 않는 패치 형식입니다'); if (hi & 4) { const n = r.vi(); r.p += n; }
  const W = []; let at = 0; while (!r.end()) { const f = r.u8(); if (f & 2) throw Error('지원하지 않는 패치 형식입니다'); const w = { at, sl: 0, sp: 0 }; if (f & 1) { w.sl = r.vi(); w.sp = r.vi(); } const n = r.vi(), e = r.p + n; w.n = r.vi(); if (r.u8()) throw Error('지원하지 않는 패치 형식입니다'); const l = [r.vi(), r.vi(), r.vi()]; if (!(f & 4)) throw Error('패치에 검사값이 없습니다'); w.sum = ((r.u8() << 24 | r.u8() << 16) | r.u8() << 8 | r.u8()) >>> 0; w.s = l.map(k => { const a = r.p; r.p += k; return [a, r.p]; }); if (r.p !== e) throw Error('패치 자료가 손상됐습니다'); at += w.n; W.push(w); }
  return W;
}
const size = W => W.length ? W[W.length - 1].at + W[W.length - 1].n : 0, need = W => Math.max(...W.map(w => w.sp + w.sl));
const wrong = (d, W) => d.length !== size(W) ? W.length : W.filter(w => adler(d.subarray(w.at, w.at + w.n)) !== w.sum).length; // 결과와 다른 구역 수
function apply(b, W, src) { // 원본이 달라도 끝까지 만든다. 맞는지는 wrong으로 본다
  if (src.length < need(W)) return null; const out = new Uint8Array(size(W));
  for (const w of W) {
    const dt = rd(b, ...w.s[0]), ins = rd(b, ...w.s[1]), ad = rd(b, ...w.s[2]), near = [0, 0, 0, 0], same = new Uint32Array(768), t = out.subarray(w.at, w.at + w.n), S = src.subarray(w.sp, w.sp + w.sl); let ni = 0, o = 0;
    while (!ins.end()) for (let [k, z, m] of table[ins.u8()]) {
      if (!z) z = ins.vi(); if (o + z > w.n) throw Error('패치 자료가 손상됐습니다');
      if (k === 1) { t.set(b.subarray(dt.p, dt.p + z), o); dt.p += z; } else if (k === 2) t.fill(dt.u8(), o, o + z);
      else { let a = m === 0 ? ad.vi() : m === 1 ? w.sl + o - ad.vi() : m < 6 ? near[m - 2] + ad.vi() : same[(m - 6) * 256 + ad.u8()]; near[ni] = a; ni = ni + 1 & 3; same[a % 768] = a; if (a + z <= w.sl) t.set(S.subarray(a, a + z), o); else for (let i = 0; i < z; i++, a++) t[o + i] = a < w.sl ? S[a] : t[a - w.sl]; }
      o += z;
    }
    if (o !== w.n) throw Error('패치 자료가 손상됐습니다');
  }
  return out;
}
return { windows, apply, wrong, adler };
})();
if (typeof module !== 'undefined') module.exports = PATCH;
