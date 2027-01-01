'use strict';
// xdelta3(VCDIFF) 패치 적용. 패치 안에 든 구역별 검사값(Adler-32)이 있으면 그것으로 결과를 확인한다. 보조 압축은 LZMA(xz)만 안다.
const XZ = (() => {
  // xz 흐름 풀기. 구역마다 끊겨 들어오지만 한 흐름이라 모두 이어 붙인 것을 받는다 (끝맺음이 없어도 된다). total: 나올 크기
  const bad = () => Error('패치 자료가 손상됐습니다');
  return (b, total) => {
    if (b.length < 24 || b[0] !== 0xfd || b[1] !== 0x37 || b[2] !== 0x7a || b[3] !== 0x58 || b[4] !== 0x5a || b[5]) throw bad();
    const o = new Uint8Array(total); let n = 0, p = 12 + (b[12] + 1) * 4;
    const P = k => new Uint16Array(k).fill(1024), LP = new Uint16Array(0x3000); let lc = 0, lp = 0, pb = 0, st = 0, r0 = 0, r1 = 0, r2 = 0, r3 = 0, M, R, R0, R1, R2, RL, SL, SP, AL, LN, RN, range = 0, code = 0, base = 0;
    const lens = () => ({ c: P(2), lo: P(128), mid: P(128), hi: P(256) });
    const reset = () => { LP.fill(1024); M = P(192); R = P(12); R0 = P(12); R1 = P(12); R2 = P(12); RL = P(192); SL = [P(64), P(64), P(64), P(64)]; SP = P(128); AL = P(16); LN = lens(); RN = lens(); st = r0 = r1 = r2 = r3 = 0; };
    const norm = () => { if (range < 0x1000000) { range = range * 256 >>> 0; code = (code * 256 | b[p++]) >>> 0; } };
    const bit = (T, i) => { norm(); const v = T[i], x = (range >>> 11) * v; if (code < x) { range = x; T[i] = v + (2048 - v >> 5); return 0; } range = range - x >>> 0; code = code - x >>> 0; T[i] = v - (v >> 5); return 1; };
    const tree = (T, at, k) => { let m = 1; for (let i = 0; i < k; i++) m = m << 1 | bit(T, at + m); return m - (1 << k); };
    const rtree = (T, at, k) => { let m = 1, v = 0; for (let i = 0; i < k; i++) { const c = bit(T, at + m); m = m << 1 | c; v |= c << i; } return v; };
    const direct = k => { let v = 0; while (k--) { norm(); range >>>= 1; if (code >= range) { code = code - range >>> 0; v = v * 2 + 1; } else v *= 2; } return v; };
    const length = (L, ps) => bit(L.c, 0) ? bit(L.c, 1) ? 18 + tree(L.hi, 0, 8) : 10 + tree(L.mid, ps << 3, 3) : 2 + tree(L.lo, ps << 3, 3);
    const chunk = end => {
      while (n < end) {
        const ps = (n - base) & (1 << pb) - 1;
        if (!bit(M, st * 16 + ps)) {
          const prev = n > base ? o[n - 1] : 0, at = 0x300 * ((((n - base) & (1 << lp) - 1) << lc) + (prev >> 8 - lc)); let m = 1;
          if (st >= 7) { let q = o[n - r0 - 1]; do { const mb = q >> 7 & 1; q <<= 1; const c = bit(LP, at + (1 + mb << 8) + m); m = m << 1 | c; if (mb !== c) break; } while (m < 256); }
          while (m < 256) m = m << 1 | bit(LP, at + m); o[n++] = m; st = st < 4 ? 0 : st < 10 ? st - 3 : st - 6; continue;
        }
        let k;
        if (bit(R, st)) {
          if (!bit(R0, st)) { if (!bit(RL, st * 16 + ps)) { if (r0 >= n) throw bad(); o[n] = o[n - r0 - 1]; n++; st = st < 7 ? 9 : 11; continue; } }
          else { let d; if (!bit(R1, st)) d = r1; else { if (!bit(R2, st)) d = r2; else { d = r3; r3 = r2; } r2 = r1; } r1 = r0; r0 = d; }
          k = length(RN, ps); st = st < 7 ? 8 : 11;
        } else {
          r3 = r2; r2 = r1; r1 = r0; k = length(LN, ps); st = st < 7 ? 7 : 10; const z = tree(SL[Math.min(k - 2, 3)], 0, 6);
          if (z < 4) r0 = z; else { const f = (z >> 1) - 1; r0 = (2 | z & 1) * 2 ** f; if (z < 14) r0 += rtree(SP, r0 - z, f); else r0 += direct(f - 4) * 16 + rtree(AL, 0, 4); }
        }
        if (r0 >= n || n + k > end) throw bad(); for (let a = n - r0 - 1; k--;) o[n++] = o[a++];
      }
    };
    while (n < total) {
      const c = b[p++]; if (!c || c === undefined) throw bad();
      if (c < 0x80) { if (c > 2) throw bad(); const k = (b[p] << 8 | b[p + 1]) + 1; p += 2; if (n + k > total || p + k > b.length) throw bad(); if (c === 1) base = n; o.set(b.subarray(p, p + k), n); n += k; p += k; continue; }
      const k = ((c & 31) << 16 | b[p] << 8 | b[p + 1]) + 1, z = (b[p + 2] << 8 | b[p + 3]) + 1, f = c >> 5 & 3; p += 4; if (f === 3) base = n;
      if (f >= 2) { let v = b[p++]; if (v >= 225) throw bad(); pb = Math.floor(v / 45); v %= 45; lp = Math.floor(v / 9); lc = v % 9; if (lc + lp > 4) throw bad(); } if (f) reset(); if (!M || n + k > total || p + z > b.length) throw bad();
      const e = p + z; range = 0xFFFFFFFF; code = (b[p + 1] << 24 | b[p + 2] << 16 | b[p + 3] << 8 | b[p + 4]) >>> 0; p += 5; chunk(n + k); norm(); if (p !== e) throw bad();
    }
    return o;
  };
})();
const PATCH = (() => {
const adler = d => { let a = 1, b = 0; for (let i = 0; i < d.length;) { const e = Math.min(i + 3800, d.length); for (; i < e; i++) { a += d[i]; b += a; } a %= 65521; b %= 65521; } return (b * 65536 + a) >>> 0; };
const table = (() => { const T = [[[2, 0, 0]]], A = 1, C = 3; for (let z = 0; z < 18; z++) T.push([[A, z, 0]]); for (let m = 0; m < 9; m++) { T.push([[C, 0, m]]); for (let z = 4; z < 19; z++) T.push([[C, z, m]]); }
  for (let m = 0; m < 6; m++) for (let a = 1; a < 5; a++) for (let c = 4; c < 7; c++) T.push([[A, a, 0], [C, c, m]]); for (let m = 6; m < 9; m++) for (let a = 1; a < 5; a++) T.push([[A, a, 0], [C, 4, m]]); for (let m = 0; m < 9; m++) T.push([[C, 4, m], [A, 1, 0]]); return T; })();
function rd(b, p, e) { const r = { p, u8() { if (r.p >= e) throw Error('패치 자료가 손상됐습니다'); return b[r.p++]; }, vi() { let v = 0, c; do { c = r.u8(); v = v * 128 + (c & 127); } while (c & 128); return v; }, end: () => r.p >= e }; return r; }
function windows(b) {
  if (b[0] !== 0xd6 || b[1] !== 0xc3 || b[2] !== 0xc4) throw Error('xdelta 패치가 아닙니다'); const r = rd(b, 4, b.length), hi = r.u8(); if (hi & 2 || (hi & 1 && r.u8() !== 2)) throw Error('지원하지 않는 패치 형식입니다'); if (hi & 4) { const n = r.vi(); r.p += n; }
  const W = []; let at = 0; while (!r.end()) { const f = r.u8(); if (f & 2) throw Error('지원하지 않는 패치 형식입니다'); const w = { at, sl: 0, sp: 0 }; if (f & 1) { w.sl = r.vi(); w.sp = r.vi(); } const n = r.vi(), e = r.p + n; w.n = r.vi(); w.z = r.u8(); if (w.z && !(hi & 1) || w.z > 7) throw Error('지원하지 않는 패치 형식입니다'); const l = [r.vi(), r.vi(), r.vi()]; w.sum = f & 4 ? ((r.u8() << 24 | r.u8() << 16) | r.u8() << 8 | r.u8()) >>> 0 : null; w.s = l.map(k => { const a = r.p; r.p += k; return [a, r.p]; }); if (r.p !== e) throw Error('패치 자료가 손상됐습니다'); at += w.n; W.push(w); }
  // 구역 셋(자료, 명령, 주소)마다 모든 창의 것을 이어 한 흐름으로 압축해 두었다
  for (let k = 0; k < 3; k++) { const L = W.filter(w => w.z >> k & 1).map(w => { const q = rd(b, ...w.s[k]); return { w, n: q.vi(), a: q.p, e: w.s[k][1] }; }); if (!L.length) continue;
    const c = new Uint8Array(L.reduce((s, x) => s + x.e - x.a, 0)); let p = 0, q = 0; for (const x of L) { c.set(b.subarray(x.a, x.e), p); p += x.e - x.a; } const o = XZ(c, L.reduce((s, x) => s + x.n, 0)); for (const x of L) { (x.w.d = x.w.d || [])[k] = o.subarray(q, q += x.n); } }
  return W;
}
const size = W => W.length ? W[W.length - 1].at + W[W.length - 1].n : 0, need = W => Math.max(...W.map(w => w.sp + w.sl));
const wrong = (d, W) => d.length !== size(W) ? W.length : W.filter(w => w.sum !== null && adler(d.subarray(w.at, w.at + w.n)) !== w.sum).length; // 결과와 다른 구역 수
function apply(b, W, src) { // 원본이 달라도 끝까지 만든다. 맞는지는 wrong으로 본다
  if (src.length < need(W)) return null; const out = new Uint8Array(size(W));
  for (const w of W) {
    const sec = k => w.d && w.d[k] ? [w.d[k], rd(w.d[k], 0, w.d[k].length)] : [b, rd(b, ...w.s[k])], [db, dt] = sec(0), ins = sec(1)[1], ad = sec(2)[1], near = [0, 0, 0, 0], same = new Uint32Array(768), t = out.subarray(w.at, w.at + w.n), S = src.subarray(w.sp, w.sp + w.sl); let ni = 0, o = 0;
    while (!ins.end()) for (let [k, z, m] of table[ins.u8()]) {
      if (!z) z = ins.vi(); if (o + z > w.n) throw Error('패치 자료가 손상됐습니다');
      if (k === 1) { t.set(db.subarray(dt.p, dt.p + z), o); dt.p += z; } else if (k === 2) t.fill(dt.u8(), o, o + z);
      else { let a = m === 0 ? ad.vi() : m === 1 ? w.sl + o - ad.vi() : m < 6 ? near[m - 2] + ad.vi() : same[(m - 6) * 256 + ad.u8()]; near[ni] = a; ni = ni + 1 & 3; same[a % 768] = a; if (a + z <= w.sl) t.set(S.subarray(a, a + z), o); else for (let i = 0; i < z; i++, a++) t[o + i] = a < w.sl ? S[a] : t[a - w.sl]; }
      o += z;
    }
    if (o !== w.n) throw Error('패치 자료가 손상됐습니다');
  }
  return out;
}
return { windows, apply, wrong, adler, checked: W => W.every(w => w.sum !== null) };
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
// 롬 머리에 적힌 검사값(시작 1MB)이 맞는가. 검사값이 없는 패치가 이 롬에 맞는지 보는 데 쓴다
function header(d) {
  if (d.length < 0x101000) return false; const w = i => (d[i] << 24 | d[i + 1] << 16 | d[i + 2] << 8 | d[i + 3]) >>> 0, want = [w(16), w(20)];
  for (const [seed, cic] of [[0xF8CA4DDC, 2], [0xA3886759, 3], [0xDF26F436, 5], [0x1FEA617A, 6]]) {
    let t1 = seed, t2 = seed, t3 = seed, t4 = seed, t5 = seed, t6 = seed;
    for (let i = 0x1000; i < 0x101000; i += 4) { const v = w(i), k = v & 31, r = (k ? v << k | v >>> 32 - k : v) >>> 0, s = (t6 + v) >>> 0; if (s < t6) t4 = (t4 + 1) >>> 0; t6 = s; t3 = (t3 ^ v) >>> 0; t5 = (t5 + r) >>> 0; t2 = (t2 > v ? t2 ^ r : t2 ^ t6 ^ v) >>> 0; t1 = (t1 + ((cic === 5 ? w(0x750 + (i & 0xff)) ^ v : t5 ^ v) >>> 0)) >>> 0; }
    const a = cic === 3 ? ((t6 ^ t4) >>> 0) + t3 >>> 0 : cic === 6 ? Math.imul(t6, t4) + t3 >>> 0 : (t6 ^ t4 ^ t3) >>> 0, c = cic === 3 ? ((t5 ^ t2) >>> 0) + t1 >>> 0 : cic === 6 ? Math.imul(t5, t2) + t1 >>> 0 : (t5 ^ t2 ^ t1) >>> 0; if (a === want[0] && c === want[1]) return true;
  }
  return false;
}
function apply(p, src) { // 결과를 돌려주고, 이 롬에 맞지 않으면 까닭을 던진다
  const k = kind(p); if (k === 'ips') return ips(p, src); if (k === 'bps') return bps(p, src); if (k !== 'xdelta') throw Error('지원하지 않는 패치 형식입니다');
  const w = PATCH.windows(p), o = PATCH.apply(p, w, src); if (!o || PATCH.wrong(o, w) || (!PATCH.checked(w) && header(src) && !header(o))) { const e = Error('이 롬에 맞는 패치가 아닙니다'); e.near = o; throw e; } return o; // near: 원본이 조금 다른 판일 때 쓸 수도 있는 결과
}
return { kind, apply, crc, header };
})();
if (typeof module !== 'undefined') module.exports = { PATCH, ANYPATCH };
