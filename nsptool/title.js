'use strict';
// 타이틀 로고 그림(LH5로 압축된 RGBA 260x94)에서 오른쪽 아래 글자만 투명하게 만든다. 그림 자료는 롬에서 읽고, 여기에는 위치만 있다.
const TITLE = (() => {
const AT = 0x8EE82C, W = 260, H = 94, X = 205, Y = 79;
function unpack(d, n) { // LH5 풀기
  let bp = 0; const bit = () => { const v = d[bp >> 3] >> (7 - (bp & 7)) & 1; bp++; return v; }, bits = k => { let v = 0; while (k--) v = v << 1 | bit(); return v; };
  const tree = L => { const m = new Map(); let c = 0; for (let l = 1; l <= 16; l++) { for (let i = 0; i < L.length; i++) if (L[i] === l) m.set(l << 16 | c++, i); c <<= 1; } return () => { let v = 0; for (let l = 1; l <= 16; l++) { v = v << 1 | bit(); const s = m.get(l << 16 | v); if (s !== undefined) return s; } throw Error('압축 자료가 이상합니다'); }; };
  const pt = (nb, sp) => { const c = bits(nb); if (!c) { const s = bits(nb); return () => s; } const L = []; while (L.length < c) { let k = bits(3); if (k === 7) while (bit()) k++; L.push(k); if (L.length === sp) for (let z = bits(2); z--;) L.push(0); } return tree(L); };
  const o = new Uint8Array(n); let p = 0;
  while (p < n) {
    let c = bits(16) || 65536; const t = pt(5, 3); let C; const cn = bits(9); if (!cn) { const s = bits(9); C = () => s; } else { const L = []; while (L.length < cn) { const k = t(); if (k > 2) L.push(k - 2); else for (let z = k === 0 ? 1 : k === 1 ? bits(4) + 3 : bits(9) + 20; z--;) L.push(0); } C = tree(L); }
    const P = pt(4, -1); for (; c-- && p < n;) { const s = C(); if (s < 256) { o[p++] = s; continue; } const k = P(), q = k ? (1 << (k - 1)) + bits(k - 1) : 0; for (let l = s - 253; l-- && p < n; p++) o[p] = o[p - q - 1]; }
  }
  return o;
}
function lens(f, max) { // 길이 제한 허프만
  const n = f.length, L = new Uint8Array(n); let u = []; for (let i = 0; i < n; i++) if (f[i]) u.push(i); if (u.length < 2) { return { L, one: u.length ? u[0] : 0 }; }
  for (let g = f.slice(); ; g = g.map(v => v ? (v >> 1) + 1 : 0)) {
    const N = u.map(i => ({ w: g[i], i })); const q = N.slice(); while (q.length > 1) { q.sort((a, b) => b.w - a.w); const a = q.pop(), b = q.pop(); q.push({ w: a.w + b.w, a, b }); }
    let m = 0; const go = (t, d) => { if (t.a) { go(t.a, d + 1); go(t.b, d + 1); } else { L[t.i] = d; if (d > m) m = d; } }; go(q[0], 0); if (m <= max) return { L, one: -1 };
  }
}
const codes = L => { const c = new Uint32Array(L.length); let v = 0; for (let l = 1; l <= 16; l++) { for (let i = 0; i < L.length; i++) if (L[i] === l) c[i] = v++; v <<= 1; } return c; };
const plen = p => 32 - Math.clz32(p);
function pack(s, per) { // LH5 묶기. per = 한 묶음에 넣는 기호 수
  const n = s.length, head = new Int32Array(65536).fill(-1), prev = new Int32Array(n), key = i => (s[i] << 8 ^ s[i + 1] << 4 ^ s[i + 2] * 157) & 65535, T = []; const put = i => { if (i + 2 < n) { const k = key(i); prev[i] = head[k]; head[k] = i; } };
  const best = i => { let L = 0, D = 0; if (i + 2 < n) for (let j = head[key(i)], c = 4096; j >= 0 && i - j <= 8192 && c--; j = prev[j]) { if (s[j + L] !== s[i + L]) continue; let l = 0; while (l < 256 && i + l < n && s[j + l] === s[i + l]) l++; if (l > L) { L = l; D = i - j - 1; if (l === 256) break; } } return L < 3 || (L === 3 && D > 2048) ? [0, 0] : [L, D]; };
  let i = 0, cur = best(0); while (i < n) { put(i); const nx = i + 1 < n ? best(i + 1) : [0, 0]; if (cur[0] && nx[0] <= cur[0]) { T.push([cur[0] + 253, cur[1]]); const e = i + cur[0]; for (i++; i < e; i++) put(i); cur = i < n ? best(i) : [0, 0]; } else { T.push([s[i], 0]); i++; cur = nx; } }
  const o = []; let acc = 0, nb = 0; const w = (v, k) => { while (k--) { acc = acc << 1 | v >>> k & 1; if (++nb === 8) { o.push(acc); acc = nb = 0; } } };
  const wpt = (h, max, nbit, sp) => { if (h.one >= 0) { w(0, nbit); w(h.one, nbit); return; } let c = max; while (c && !h.L[c - 1]) c--; w(c, nbit); for (let i = 0; i < c;) { const k = h.L[i++]; if (k < 7) w(k, 3); else w((1 << (k - 3)) - 2, k - 3); if (i === sp) { let z = 0; while (z < 3 && i < 6 && !h.L[i]) { i++; z++; } w(z, 2); } } };
  for (let b = 0; b < T.length; b += per) {
    const B = T.slice(b, b + per), fc = Array(510).fill(0), fp = Array(14).fill(0); for (const [c, d] of B) { fc[c]++; if (c > 255) fp[plen(d)]++; } const C = lens(fc, 16), P = lens(fp, 16); w(B.length & 65535, 16);
    if (C.one >= 0) { w(0, 5); w(0, 5); w(0, 9); w(C.one, 9); } else {
      let c = 510; while (!C.L[c - 1]) c--; const R = [], ft = Array(19).fill(0); for (let i = 0; i < c;) { const k = C.L[i++]; if (k) { R.push([k + 2]); continue; } let z = 1; while (i < c && !C.L[i]) { i++; z++; } while (z) { if (z < 3 || z === 19) { R.push([0]); z--; } else if (z <= 18) { R.push([1, z - 3, 4]); z = 0; } else { R.push([2, z - 20, 9]); z = 0; } } }
      for (const r of R) ft[r[0]]++; const t = lens(ft, 16), tc = codes(t.L); wpt(t, 19, 5, 3); w(c, 9); for (const r of R) { if (t.one < 0) w(tc[r[0]], t.L[r[0]]); if (r.length > 1) w(r[1], r[2]); }
    }
    wpt(P, 14, 4, -1); const cc = codes(C.L), pc = codes(P.L); for (const [c, d] of B) { if (C.one < 0) w(cc[c], C.L[c]); if (c > 255) { const k = plen(d); if (P.one < 0) w(pc[k], P.L[k]); if (k > 1) w(d & (1 << (k - 1)) - 1, k - 1); } }
  }
  w(0, 7 + 16); return Uint8Array.from(o);
}
function clean(rom) { // 바꾼 롬을 새로 만들어 준다. 그림이 예상과 다르면 null
  const h = rom.subarray(AT, AT + 64), u = i => h[i] | h[i + 1] << 8 | h[i + 2] << 16 | h[i + 3] << 24; if (String.fromCharCode(...h.subarray(2, 7)) !== '-lh5-' || u(11) !== 8 + W * H * 4) return null;
  const at = AT + (h[0] | h[1] << 8), size = u(7), img = unpack(rom.subarray(at, at + size), u(11)); if ((img[4] << 8 | img[5]) !== W || (img[6] << 8 | img[7]) !== H) return null;
  let k = 0; for (let y = Y; y < H; y++) for (let x = X; x < W; x++) { const p = 8 + (y * W + x) * 4; if (img[p + 3]) k++; img.fill(0, p, p + 4); } if (!k) return rom;
  let b = null; for (const per of [65535, 16384, 12000, 8192, 6000, 4096]) { const t = pack(img, per); if (!b || t.length < b.length) b = t; } if (b.length > size) return null;
  const o = rom.slice(); o.fill(0, at, at + size); o.set(b, at); const v = unpack(o.subarray(at, at + size), img.length); for (let i = 0; i < v.length; i++) if (v[i] !== img[i]) return null; clean.info = [size, b.length, k]; return o;
}
return { clean, unpack, pack };
})();
if (typeof module !== 'undefined') module.exports = TITLE;
