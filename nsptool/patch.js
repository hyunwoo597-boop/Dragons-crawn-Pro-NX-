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

// IPS와 BPS 패치. 형식은 내용으로 알아낸다
const ANYPATCH = (() => {
const tag = (d, s) => [...s].every((c, i) => d[i] === c.charCodeAt(0));
const crc = (() => { const T = new Uint32Array(256); for (let i = 0; i < 256; i++) { let c = i; for (let k = 0; k < 8; k++) c = c & 1 ? c >>> 1 ^ 0xEDB88320 : c >>> 1; T[i] = c; } return d => { let c = -1; for (let i = 0; i < d.length; i++) c = c >>> 8 ^ T[(c ^ d[i]) & 255]; return ~c >>> 0; }; })();
const kind = d => d[0] === 0xd6 && d[1] === 0xc3 && d[2] === 0xc4 ? 'xdelta' : tag(d, 'BPS1') ? 'bps' : tag(d, 'PATCH') ? 'ips' : '';
function ips(p, src) {
  let o = src.slice(), at = 5; const need = n => { if (n > 0x4000000) throw Error('패치 자료가 손상됐습니다'); if (n > o.length) { const b = new Uint8Array(n); b.set(o); o = b; } };
  for (;;) { if (at + 3 > p.length) throw Error('패치 자료가 손상됐습니다'); if (tag(p.subarray(at), 'EOF')) { at += 3; if (at + 3 <= p.length) { const n = p[at] << 16 | p[at + 1] << 8 | p[at + 2]; if (n && n < o.length) o = o.slice(0, n); } return o; }
    const a = p[at] << 16 | p[at + 1] << 8 | p[at + 2], n = p[at + 3] << 8 | p[at + 4]; at += 5; if (n) { if (at + n > p.length) throw Error('패치 자료가 손상됐습니다'); need(a + n); o.set(p.subarray(at, at + n), a); at += n; } else { const k = p[at] << 8 | p[at + 1]; need(a + k); o.fill(p[at + 2], a, a + k); at += 3; } }
}
function bps(p, src) {
  const u = o => (p[o] | p[o + 1] << 8 | p[o + 2] << 16 | p[o + 3] << 24) >>> 0, end = p.length - 12; if (crc(p.subarray(0, p.length - 4)) !== u(p.length - 4)) throw Error('패치 파일이 손상됐습니다');
  let at = 4; const num = () => { let v = 0, s = 1; for (;;) { const c = p[at++]; v += (c & 127) * s; if (c & 128) return v; s *= 128; v += s; } }, n = num(), m = num(), z = num(); at += z;
  if (src.length !== n || crc(src) !== u(end)) throw Error('이 롬에 맞는 패치가 아닙니다'); const o = new Uint8Array(m); let q = 0, rs = 0, rt = 0;
  while (at < end) { const d = num(), c = d % 4; let k = Math.floor(d / 4) + 1; if (q + k > m) throw Error('패치 자료가 손상됐습니다'); if (c === 0) { o.set(src.subarray(q, q + k), q); q += k; } else if (c === 1) { o.set(p.subarray(at, at + k), q); at += k; q += k; } else { const e = num(), v = (e & 1 ? -1 : 1) * Math.floor(e / 2); if (c === 2) { rs += v; o.set(src.subarray(rs, rs + k), q); rs += k; q += k; } else { rt += v; while (k--) o[q++] = o[rt++]; } } }
  if (crc(o) !== u(end + 4)) throw Error('패치 결과가 맞지 않습니다'); return o;
}
function apply(p, src) { // 결과를 돌려주고, 이 롬에 맞지 않으면 까닭을 던진다
  const k = kind(p); if (k === 'ips') return ips(p, src); if (k === 'bps') return bps(p, src); if (k !== 'xdelta') throw Error('지원하지 않는 패치 형식입니다');
  const w = PATCH.windows(p), o = PATCH.apply(p, w, src); if (!o || PATCH.wrong(o, w)) { const e = Error('이 롬에 맞는 패치가 아닙니다'); e.near = o; throw e; } return o; // near: 원본이 조금 다른 판일 때 쓸 수도 있는 결과
}
return { kind, apply, crc };
})();
if (typeof module !== 'undefined') module.exports = { PATCH, ANYPATCH };
