// NSP 만들기 (형식은 hacBrewPack과 PS4NX 이식기의 nsp.c를 따름). 브라우저와 Node에서 모두 동작하고, 아무것도 밖으로 보내지 않는다.
const NSP = (() => {
'use strict';
// ---- SHA-256 ----
const K = new Int32Array(64); { let n = 0; const frac = x => ((x - Math.floor(x)) * 4294967296) | 0; for (let p = 2; n < 64; p++) { let ok = true; for (let i = 2; i * i <= p; i++) if (p % i === 0) { ok = false; break; } if (ok) K[n++] = frac(Math.cbrt(p)); } }
const H0 = [0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19], W = new Int32Array(64);
function blocks(h, d, o, n) {
  for (let e = o + n * 64; o < e; o += 64) {
    for (let i = 0; i < 16; i++) W[i] = d[o + i * 4] << 24 | d[o + i * 4 + 1] << 16 | d[o + i * 4 + 2] << 8 | d[o + i * 4 + 3];
    for (let i = 16; i < 64; i++) { const a = W[i - 15], b = W[i - 2]; W[i] = (W[i - 16] + W[i - 7] + ((a >>> 7 | a << 25) ^ (a >>> 18 | a << 14) ^ a >>> 3) + ((b >>> 17 | b << 15) ^ (b >>> 19 | b << 13) ^ b >>> 10)) | 0; }
    let a = h[0], b = h[1], c = h[2], dd = h[3], e4 = h[4], f = h[5], g = h[6], hh = h[7];
    for (let i = 0; i < 64; i++) {
      const t1 = (hh + ((e4 >>> 6 | e4 << 26) ^ (e4 >>> 11 | e4 << 21) ^ (e4 >>> 25 | e4 << 7)) + (g ^ e4 & (f ^ g)) + K[i] + W[i]) | 0, t2 = (((a >>> 2 | a << 30) ^ (a >>> 13 | a << 19) ^ (a >>> 22 | a << 10)) + (a & b | c & (a | b))) | 0;
      hh = g; g = f; f = e4; e4 = dd + t1 | 0; dd = c; c = b; b = a; a = t1 + t2 | 0;
    }
    h[0] = h[0] + a | 0; h[1] = h[1] + b | 0; h[2] = h[2] + c | 0; h[3] = h[3] + dd | 0; h[4] = h[4] + e4 | 0; h[5] = h[5] + f | 0; h[6] = h[6] + g | 0; h[7] = h[7] + hh | 0;
  }
}
class Sha { // 이어서 넣기. 마지막 조각이 아니면 64의 배수로 넣는다
  constructor() { this.h = Int32Array.from(H0); this.n = 0; this.tail = new Uint8Array(0); }
  update(d) { const k = d.length >> 6; blocks(this.h, d, 0, k); this.n += d.length; this.tail = d.subarray(k * 64); return this; }
  digest() {
    const t = this.tail.length, p = new Uint8Array(t < 56 ? 64 : 128); p.set(this.tail); p[t] = 0x80; const v = new DataView(p.buffer); v.setUint32(p.length - 8, Math.floor(this.n / 536870912)); v.setUint32(p.length - 4, (this.n << 3) >>> 0);
    blocks(this.h, p, 0, p.length >> 6); const o = new Uint8Array(32), w = new DataView(o.buffer); for (let i = 0; i < 8; i++) w.setInt32(i * 4, this.h[i]); return o;
  }
}
const sha256 = d => new Sha().update(d).digest();
// ---- AES-128 ----
const S = new Uint8Array(256), T0 = new Int32Array(256), T1 = new Int32Array(256), T2 = new Int32Array(256), T3 = new Int32Array(256);
{ let p = 1, q = 1; do { p = p ^ p << 1 & 255 ^ (p & 128 ? 27 : 0); q ^= q << 1; q ^= q << 2; q ^= q << 4; q &= 255; if (q & 128) q ^= 9; S[p] = (q ^ (q << 1 | q >> 7) ^ (q << 2 | q >> 6) ^ (q << 3 | q >> 5) ^ (q << 4 | q >> 4)) & 255 ^ 99; } while (p !== 1); S[0] = 99;
  for (let i = 0; i < 256; i++) { const s = S[i], x = s << 1 & 255 ^ (s & 128 ? 27 : 0); T0[i] = x << 24 | s << 16 | s << 8 | (x ^ s); T1[i] = T0[i] >>> 8 | T0[i] << 24; T2[i] = T0[i] >>> 16 | T0[i] << 16; T3[i] = T0[i] >>> 24 | T0[i] << 8; } }
function expand(k) { const w = new Int32Array(44); for (let i = 0; i < 4; i++) w[i] = k[4 * i] << 24 | k[4 * i + 1] << 16 | k[4 * i + 2] << 8 | k[4 * i + 3]; let r = 1; for (let i = 4; i < 44; i++) { let t = w[i - 1]; if (i % 4 === 0) { t = S[t >>> 16 & 255] << 24 | S[t >>> 8 & 255] << 16 | S[t & 255] << 8 | S[t >>> 24]; t ^= r << 24; r = r << 1 ^ (r & 128 ? 0x11b : 0); } w[i] = w[i - 4] ^ t; } return w; }
const X = new Int32Array(4);
function enc(w, a, b, c, d) {
  a ^= w[0]; b ^= w[1]; c ^= w[2]; d ^= w[3]; let k = 4;
  for (let r = 0; r < 9; r++, k += 4) { const e = T0[a >>> 24] ^ T1[b >>> 16 & 255] ^ T2[c >>> 8 & 255] ^ T3[d & 255] ^ w[k], f = T0[b >>> 24] ^ T1[c >>> 16 & 255] ^ T2[d >>> 8 & 255] ^ T3[a & 255] ^ w[k + 1], g = T0[c >>> 24] ^ T1[d >>> 16 & 255] ^ T2[a >>> 8 & 255] ^ T3[b & 255] ^ w[k + 2], h = T0[d >>> 24] ^ T1[a >>> 16 & 255] ^ T2[b >>> 8 & 255] ^ T3[c & 255] ^ w[k + 3]; a = e; b = f; c = g; d = h; }
  X[0] = (S[a >>> 24] << 24 | S[b >>> 16 & 255] << 16 | S[c >>> 8 & 255] << 8 | S[d & 255]) ^ w[40]; X[1] = (S[b >>> 24] << 24 | S[c >>> 16 & 255] << 16 | S[d >>> 8 & 255] << 8 | S[a & 255]) ^ w[41]; X[2] = (S[c >>> 24] << 24 | S[d >>> 16 & 255] << 16 | S[a >>> 8 & 255] << 8 | S[b & 255]) ^ w[42]; X[3] = (S[d >>> 24] << 24 | S[a >>> 16 & 255] << 16 | S[b >>> 8 & 255] << 8 | S[c & 255]) ^ w[43];
}
const rd = (d, o) => d[o] << 24 | d[o + 1] << 16 | d[o + 2] << 8 | d[o + 3], wr = (d, o, v) => { d[o] = v >>> 24; d[o + 1] = v >>> 16; d[o + 2] = v >>> 8; d[o + 3] = v; };
function ecb(w, d, o) { enc(w, rd(d, o), rd(d, o + 4), rd(d, o + 8), rd(d, o + 12)); for (let i = 0; i < 4; i++) wr(d, o + i * 4, X[i]); }
function ctr(w, abs, d) { // abs: NCA 안에서의 위치 (16의 배수)
  let n = abs / 16, hi = Math.floor(n / 4294967296) | 0; n = n | 0;
  for (let o = 0; o < d.length; o += 16) { enc(w, 0, 0, hi, n); n = n + 1 | 0; if (n === 0) hi = hi + 1 | 0; if (o + 16 <= d.length) for (let i = 0; i < 4; i++) { const x = X[i], p = o + i * 4; d[p] ^= x >>> 24; d[p + 1] ^= x >>> 16; d[p + 2] ^= x >>> 8; d[p + 3] ^= x; } else for (let i = o; i < d.length; i++) d[i] ^= X[i - o >> 2] >>> 24 - (i - o & 3) * 8; }
}
function xts(key, d) { // NCA 머리말: 0x200마다 한 구역, 구역 번호는 빅엔디언
  const a = expand(key.subarray(0, 16)), b = expand(key.subarray(16, 32));
  for (let s = 0; s * 512 < d.length; s++) { const t = new Uint8Array(16); wr(t, 12, s); ecb(b, t, 0);
    for (let o = s * 512; o < s * 512 + 512; o += 16) { for (let i = 0; i < 16; i++) d[o + i] ^= t[i]; ecb(a, d, o); for (let i = 0; i < 16; i++) d[o + i] ^= t[i]; let c = 0; for (let i = 0; i < 16; i++) { const n = t[i] >> 7; t[i] = t[i] << 1 | c; c = n; } if (c) t[0] ^= 0x87; } }
}
// ---- 공통 ----
const al = (v, a) => Math.ceil(v / a) * a, u8 = s => new TextEncoder().encode(s);
const p32 = (d, o, v) => { d[o] = v; d[o + 1] = v >>> 8; d[o + 2] = v >>> 16; d[o + 3] = v >>> 24; }, p64 = (d, o, v) => { if (typeof v === 'bigint') { p32(d, o, Number(v & 0xffffffffn)); p32(d, o + 4, Number(v >> 32n)); } else { p32(d, o, v >>> 0); p32(d, o + 4, Math.floor(v / 4294967296)); } };
const hex = d => Array.from(d, x => x.toString(16).padStart(2, '0')).join('');
let random = n => crypto.getRandomValues(new Uint8Array(n));
function parseKeys(text) {
  const get = (name, n) => { const m = new RegExp('(?:^|[\\r\\n])\\s*' + name + '\\s*=\\s*([0-9a-fA-F]{' + n * 2 + '})').exec(text); return m ? Uint8Array.from(m[1].match(/../g), x => parseInt(x, 16)) : null; };
  return { header: get('header_key', 32), area: get('key_area_key_application_00', 16) };
}
function setNpdmTitle(n, tid) {
  const g = o => (n[o] | n[o + 1] << 8 | n[o + 2] << 16 | n[o + 3] << 24) >>> 0, aci = g(0x70), acid = g(0x78), tag = (o, s) => String.fromCharCode(...n.subarray(o, o + 4)) === s;
  if (!tag(0, 'META') || !tag(aci, 'ACI0') || !tag(acid + 0x200, 'ACID')) throw Error('권한 파일(npdm)이 이상합니다');
  p64(n, aci + 0x10, tid); const lo = BigInt(g(acid + 0x210)) | BigInt(g(acid + 0x214)) << 32n, hi = BigInt(g(acid + 0x218)) | BigInt(g(acid + 0x21c)) << 32n; if (tid < lo || tid > hi) { p64(n, acid + 0x210, tid); p64(n, acid + 0x218, tid); }
}
// ---- PFS0 / RomFS ----
function pfs0(files) {
  const names = files.map(f => u8(f[0])), st = al(names.reduce((a, n) => a + n.length + 1, 0), 0x20), head = 0x10 + files.length * 0x18 + st, b = new Uint8Array(head + files.reduce((a, f) => a + f[1].length, 0));
  b.set(u8('PFS0')); p32(b, 4, files.length); p32(b, 8, st); let data = 0, so = 0;
  files.forEach((f, i) => { const e = 0x10 + i * 0x18; p64(b, e, data); p64(b, e + 8, f[1].length); p32(b, e + 16, so); b.set(names[i], 0x10 + files.length * 0x18 + so); so += names[i].length + 1; b.set(f[1], head + data); data += f[1].length; }); return b;
}
function romfs(files) { // 폴더 없이 뿌리에 파일만 둔다 (이 게임은 그것으로 충분하다). 돌려주는 값: 크기와 "버퍼에 쓰기"
  files = files.map(f => ({ n: u8(f[0]), d: f[1], s: f[0] })).sort((a, b) => a.s < b.s ? -1 : 1); const count = n => { if (n < 3) return 3; if (n < 19) return n | 1; while ([2, 3, 5, 7, 11, 13, 17].some(p => n % p === 0)) n++; return n; };
  const hash = (par, n) => { let h = (par ^ 123456789) >>> 0; for (const c of n) { h = (h >>> 5 | h << 27) >>> 0; h = (h ^ c) >>> 0; } return h; };
  let data = 0, off = 0; for (const f of files) { data = al(data, 16); f.at = data; data += f.d.length; f.e = off; off += 0x20 + al(f.n.length, 4); }
  const dhc = 3, fhc = count(files.length), ds = 0x18, fs = off, tab = al(data + 0x200, 4), t = new Uint8Array(dhc * 4 + ds + fhc * 4 + fs), dt = dhc * 4, fh = dt + ds, ft = fh + fhc * 4; t.fill(255, 0, dt); t.fill(255, fh, ft);
  files.forEach((f, i) => { const e = ft + f.e, h = fh + hash(0, f.n) % fhc * 4; p32(t, e, 0); p32(t, e + 4, i + 1 < files.length ? files[i + 1].e : 0xffffffff); p64(t, e + 8, f.at); p64(t, e + 16, f.d.length); t.copyWithin(e + 24, h, h + 4); p32(t, h, f.e); p32(t, e + 28, f.n.length); t.set(f.n, e + 32); });
  p32(t, dt, 0); p32(t, dt + 4, 0xffffffff); p32(t, dt + 8, 0xffffffff); p32(t, dt + 12, files.length ? files[0].e : 0xffffffff); { const h = hash(0, []) % dhc * 4; t.copyWithin(dt + 16, h, h + 4); p32(t, h, 0); } p32(t, dt + 20, 0);
  const H = new Uint8Array(0x50); [0x50, tab, dhc * 4, tab + dt, ds, tab + fh, fhc * 4, tab + ft, fs, 0x200].forEach((v, i) => p64(H, i * 8, v));
  return { size: tab + t.length, write(b, o) { b.set(H, o); for (const f of files) b.set(f.d, o + 0x200 + f.at); b.set(t, o + tab); } };
}
// ---- NCA ----
const BS = 0x4000, PB = 0x8000;
class Nca {
  constructor(type, tid) { this.h = new Uint8Array(0xC00); this.h.set(u8('NCA3'), 0x200); this.h[0x205] = type; p64(this.h, 0x210, tid); this.h[0x21D] = 17; this.h[0x21E] = 12; this.key = random(16); this.w = expand(this.key); this.n = 0; }
  section(a, b) { const e = 0x240 + this.n++ * 16; p32(this.h, e, a / 512); p32(this.h, e + 4, b / 512); this.h[e + 8] = 1; }
  pfsHead(i, table, off, size) { const f = 0x400 + i * 512, h = this.h; h[f] = 2; h[f + 2] = 1; h[f + 3] = 2; h[f + 4] = 3; h.set(sha256(table), f + 8); p32(h, f + 0x28, PB); p32(h, f + 0x2C, 2); p64(h, f + 0x30, 0); p64(h, f + 0x38, table.length); p64(h, f + 0x40, off); p64(h, f + 0x48, size); }
  ivfcHead(i, g, master, how = 3) { const f = 0x400 + i * 512, h = this.h; h[f] = 2; h[f + 3] = 3; h[f + 4] = how; const v = f + 8; h.set(u8('IVFC'), v); p32(h, v + 4, 0x20000); p32(h, v + 8, 0x20); p32(h, v + 12, 7); for (let l = 0; l < 6; l++) { const o = v + 16 + l * 0x18; p64(h, o, g.lo[l]); p64(h, o + 8, g.hds[l]); p32(h, o + 16, 14); } h.set(master, v + 0xC0); }
  patchHead(i, tab, end, size) { const f = 0x500 + i * 512, h = this.h; [[tab, end - tab, 2], [end, size - end, 1]].forEach(([o, n, c], k) => { const e = f + k * 0x20; p64(h, e, o); p64(h, e + 8, n); h.set(u8('BKTR'), e + 16); p32(h, e + 20, 1); p32(h, e + 24, c); }); }
  finish(keys, size) { const h = this.h; p64(h, 0x208, size); for (let i = 0; i < this.n; i++) h.set(sha256(h.subarray(0x400 + i * 512, 0x600 + i * 512)), 0x280 + i * 32); h.set(this.key, 0x320); const k = expand(keys.area); for (let i = 0; i < 4; i++) ecb(k, h, 0x300 + i * 16); xts(keys.header, h); return h; }
}
const pfsLayout = n => { const ht = Math.ceil(n / PB) * 32, off = al(ht, 0x4000); return { ht, off, total: al(off + n, 512) }; };
function putPfs(b, o, p, nca, i, abs) { // 평문을 쓰고 표를 만든 뒤 그 자리에서 암호화
  const l = pfsLayout(p.length), t = b.subarray(o, o + l.ht); for (let k = 0; k * PB < p.length; k++) t.set(sha256(p.subarray(k * PB, Math.min(p.length, (k + 1) * PB))), k * 32); b.set(p, o + l.off); nca.pfsHead(i, t.slice(), l.off, p.length); ctr(nca.w, abs, b.subarray(o, o + l.total)); return l.total;
}
function geometry(size) { const g = { lo: [0], hds: [], pad: [] }; g.hds[5] = size; g.pad[5] = al(size, BS); for (let i = 4; i >= 0; i--) g.hds[i] = g.pad[i] = al(g.pad[i + 1] / BS * 32, BS); for (let i = 1; i < 6; i++) g.lo[i] = g.lo[i - 1] + g.hds[i - 1]; g.total = g.lo[5] + g.pad[5]; return g; }
async function putIvfc(b, o, r, g, nca, i, abs, tick) {
  r.write(b, o + g.lo[5]);
  for (let l = 5; l > 0; l--) for (let k = 0, n = g.pad[l] / BS; k < n; k++) { const s = o + g.lo[l] + k * BS; b.set(sha256(b.subarray(s, s + BS)), o + g.lo[l - 1] + k * 32); if (l === 5 && k % 128 === 127) await tick(128 * BS); }
  nca.ivfcHead(i, g, sha256(b.subarray(o, o + g.pad[0]))); const end = al(g.total, 512); for (let p = 0; p < end; p += 0x200000) { const n = Math.min(0x200000, end - p); ctr(nca.w, abs + p, b.subarray(o + p, o + p + n)); await tick(n); } return end;
}
// ---- 게임 정보 ----
const ICONS = ['AmericanEnglish', 'BritishEnglish', 'Japanese', 'French', 'German', 'LatinAmericanSpanish', 'Spanish', 'Italian', 'Dutch', 'CanadianFrench', 'Portuguese', 'Russian', 'Korean', 'TraditionalChinese', 'SimplifiedChinese', 'BrazilianPortuguese'], LANGS = 0xbff | 1 << 12;
const SAVE = 0x400000, JOURNAL = 0x100000; // 사용자별 세이브 공간 (엔진의 nsp_env.cpp와 같은 값)
function cut(s, n) { let t = u8(s); while (t.length > n - 1) { s = [...s].slice(0, -1).join(''); t = u8(s); } return t; }
function nacp(j) {
  const n = new Uint8Array(0x4000); for (let l = 0; l < 16; l++) { n.set(cut(j.title, 0x200), l * 0x300); n.set(cut(j.author, 0x100), l * 0x300 + 0x200); }
  p32(n, 0x3024, 0x100); p32(n, 0x302C, LANGS); p32(n, 0x3034, 0x10000); p64(n, 0x3038, j.tid); n.set([0x0C, 0xFF, 0xFF, 0x0A, 0xFF, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0D, 0x0D], 0x3040); n.fill(255, 0x304C, 0x3060);
  n.set(cut(j.version, 0x10), 0x3060); p64(n, 0x3070, j.tid + 0x1000n); p64(n, 0x3078, j.tid); p32(n, 0x3080, SAVE); p32(n, 0x3088, JOURNAL); p64(n, 0x30B0, j.tid); n[0x30F0] = 2; return n;
}
// ---- 합치기 ----
const hex16 = n => n.toString(16).padStart(16, '0');
const control = j => { const cf = [['control.nacp', nacp(j)]]; for (let l = 0; l < 16; l++) if (LANGS >> l & 1) cf.push(['icon_' + ICONS[l] + '.dat', j.icon]); const r = romfs(cf), g = geometry(r.size); return { r, g, size: 0xC00 + al(g.total, 512) }; };
async function putControl(j, c, out, o) { const n = new Nca(2, j.tid); await putIvfc(out, o + 0xC00, c.r, c.g, n, 0, 0xC00, async () => {}); n.section(0xC00, c.size); out.set(n.finish(j.keys, c.size), o); return sha256(out.subarray(o, o + c.size)); }
const metaName = (j, up) => (up ? 'Patch_' : 'Application_') + hex16(j.tid + (up ? 0x800n : 0n)) + '.cnmt', metaBytes = up => up ? 0xC8 : 0xC0;
const metaSize = (j, up) => 0xC00 + pfsLayout(pfs0([[metaName(j, up), new Uint8Array(metaBytes(up))]]).length).total;
function putMeta(j, up, files, out, o) { // files: [지문, 크기, 종류]. up: 업데이트 번호 (없으면 본편)
  const c = new Uint8Array(metaBytes(up)), id = j.tid + (up ? 0x800n : 0n), size = metaSize(j, up), x = up ? 0x18 : 0x10; p64(c, 0, id); p32(c, 8, up || 0); c[0xC] = up ? 0x81 : 0x80; c[0xE] = x; c[0x10] = files.length; p64(c, 0x20, up ? j.tid : j.tid + 0x800n);
  files.forEach(([h, n, t], i) => { const e = 0x20 + x + i * 0x38; c.set(h, e); c.set(h.subarray(0, 16), e + 32); p32(c, e + 48, n >>> 0); c[e + 52] = Math.floor(n / 4294967296); c[e + 54] = t; });
  const n = new Nca(1, id); putPfs(out, o + 0xC00, pfs0([[metaName(j, up), c]]), n, 0, 0xC00); n.section(0xC00, size); out.set(n.finish(j.keys, size), o); return sha256(out.subarray(o, o + size));
}
const HEAD = al(0x10 + 3 * 0x18 + 37 + 37 + 42, 0x20);
function putHead(out, list) { out.set(u8('PFS0')); p32(out, 4, 3); p32(out, 8, HEAD - 0x10 - 3 * 0x18); let at = 0, so = 0; list.forEach(([h, n, x], i) => { const e = 0x10 + i * 0x18, nm = u8(hex(h.subarray(0, 16)) + x); p64(out, e, at); p64(out, e + 8, n); p32(out, e + 16, so); out.set(nm, 0x10 + 3 * 0x18 + so); at += n; so += nm.length + 1; }); }
const ticker = (work, progress) => { let done = 0, last = 0; return async n => { done += n; const now = Date.now(); if (now - last > 60) { last = now; progress(Math.min(done / work, 1)); await new Promise(q => setTimeout(q)); } }; };
// j: { tid(BigInt), title, author, version, icon, main, npdm, files:[[이름, 바이트]], keys:{header, area} }
async function build(j, progress = () => {}) {
  const npdm = j.npdm.slice(); setNpdmTitle(npdm, j.tid); const exe = pfs0([['main', j.main], ['main.npdm', npdm]]), el = pfsLayout(exe.length), r = romfs(j.files), g = geometry(r.size), s1 = 0xC00 + el.total, progSize = s1 + al(g.total, 512);
  const c = control(j), out = new Uint8Array(HEAD + progSize + c.size + metaSize(j)), tick = ticker(g.pad[5] + al(g.total, 512) + progSize, progress);
  const prog = new Nca(0, j.tid); let o = HEAD; putPfs(out, o + 0xC00, exe, prog, 0, 0xC00); prog.section(0xC00, s1); await putIvfc(out, o + s1, r, g, prog, 1, s1, tick); prog.section(s1, progSize); out.set(prog.finish(j.keys, progSize), o);
  const sp = new Sha(); for (let p = 0; p < progSize; p += 0x200000) { const n = Math.min(0x200000, progSize - p); sp.update(out.subarray(o + p, o + p + n)); await tick(n); } const hp = sp.digest();
  o += progSize; const hc = await putControl(j, c, out, o); o += c.size; const hm = putMeta(j, 0, [[hp, progSize, 1], [hc, c.size, 3]], out, o);
  putHead(out, [[hp, progSize, '.nca'], [hc, c.size, '.nca'], [hm, metaSize(j), '.cnmt.nca']]); progress(1); return out;
}
// ---- 업데이트 ----
// 설치된 게임의 파일(롬)은 다시 넣지 않고 "본편의 것을 그대로 쓴다"는 표만 넣는다. 그래서 본편에 든 파일의 확인값(맨 위 해시 묶음)이 맞아야 열린다.
async function rootOf(files, progress = () => {}) { // 본편 파일의 크기와 맨 위 해시 묶음
  const r = romfs(files), g = geometry(r.size), b = new Uint8Array(g.total), tick = ticker(g.pad[5], progress); r.write(b, g.lo[5]);
  for (let l = 5; l > 0; l--) for (let k = 0, n = g.pad[l] / BS; k < n; k++) { const s = g.lo[l] + k * BS; b.set(sha256(b.subarray(s, s + BS)), g.lo[l - 1] + k * 32); if (l === 5 && k % 128 === 127) await tick(128 * BS); }
  let n = g.pad[0]; while (n && !b[n - 1]) n--; return { size: r.size, top: hex(b.subarray(0, al(n, 32))) };
}
// j: build와 같되 files 대신 root(rootOf의 결과)와 patch(업데이트 번호)
async function buildUpdate(j, progress = () => {}) {
  const npdm = j.npdm.slice(); setNpdmTitle(npdm, j.tid); const exe = pfs0([['main', j.main], ['main.npdm', npdm]]), el = pfsLayout(exe.length), g = geometry(j.root.size), s1 = 0xC00 + el.total, whole = al(g.total, 512);
  const top = new Uint8Array(g.pad[0]); top.set(Uint8Array.from(j.root.top.match(/../g), x => parseInt(x, 16)));
  // 구역: 새로 넣는 조각(맨 위 해시 묶음) | 어디서 읽을지 표 | 암호 표. 표는 0x4000짜리 마디 하나와 묶음 하나
  const tab = top.length, end = tab + 2 * BS, size = end + 2 * BS, x = new Uint8Array(size), node = (o, n, last) => { p32(x, o, 0); p32(x, o + 4, n); p64(x, o + 8, last); }; x.set(top);
  node(tab, 1, whole); node(tab + BS, 2, whole); const e = tab + BS + 16; p64(x, e, 0); p64(x, e + 8, 0); p32(x, e + 16, 1); p64(x, e + 20, top.length); p64(x, e + 28, top.length); p32(x, e + 36, 0); // 0 = 본편, 1 = 업데이트
  node(end, 1, end); node(end + BS, 1, end);
  const progSize = s1 + size, c = control(j), out = new Uint8Array(HEAD + progSize + c.size + metaSize(j, j.patch)); let o = HEAD;
  const prog = new Nca(0, j.tid); putPfs(out, o + 0xC00, exe, prog, 0, 0xC00); prog.section(0xC00, s1); progress(.4); await new Promise(q => setTimeout(q));
  ctr(prog.w, s1, x); out.set(x, o + s1); prog.ivfcHead(1, g, sha256(top), 4); prog.patchHead(1, tab, end, size); prog.section(s1, progSize); out.set(prog.finish(j.keys, progSize), o); const hp = sha256(out.subarray(o, o + progSize)); progress(.8); await new Promise(q => setTimeout(q));
  o += progSize; const hc = await putControl(j, c, out, o); o += c.size; const hm = putMeta(j, j.patch, [[hp, progSize, 1], [hc, c.size, 3]], out, o);
  putHead(out, [[hp, progSize, '.nca'], [hc, c.size, '.nca'], [hm, metaSize(j, j.patch), '.cnmt.nca']]); progress(1); return out;
}
// ---- 화면 필터 ----
// 실행 파일(NSO)의 빈자리에 사용자가 고른 필터를 써넣는다. 자리가 든 마지막 구역만 풀어서 압축하지 않은 채로 다시 넣고 확인값을 고친다
function lz4(d, size) { const o = new Uint8Array(size); let p = 0, q = 0; for (;;) { const t = d[p++]; let n = t >> 4; if (n === 15) { let c; do { c = d[p++]; n += c; } while (c === 255); } o.set(d.subarray(p, p + n), q); p += n; q += n; if (p >= d.length) break; const back = d[p] | d[p + 1] << 8; p += 2; n = (t & 15) + 4; if ((t & 15) === 15) { let c; do { c = d[p++]; n += c; } while (c === 255); } for (let i = 0; i < n; i++, q++) o[q] = o[q - back]; } if (q !== size) throw Error('실행 파일을 풀지 못했습니다'); return o; }
function withSlots(main, text, conf, flags = 0) { // text: 필터 (없으면 null). conf: 설정 글 (한 줄에 이름=값). flags: 오우거배틀 엔진의 설정
  const g = o => (main[o] | main[o + 1] << 8 | main[o + 2] << 16 | main[o + 3] << 24) >>> 0, at = g(0x30), size = g(0x38), packed = g(0x0C) & 4, find = m => { m = u8(m); for (let i = 0; i < size; i += 16) if (seg[i] === m[0] && m.every((v, k) => seg[i + k] === v)) return i; throw Error('이 엔진에는 설정을 넣을 자리가 없습니다'); }, seg = packed ? lz4(main.subarray(at, at + g(0x68)), size) : main.slice(at, at + size);
  const put = (mark, d, what) => { const i = find(mark), cap = seg[i + 16] | seg[i + 17] << 8 | seg[i + 18] << 16; if (d.length > cap) throw Error(what + ' 너무 큽니다'); p32(seg, i + 20, d.length); seg.fill(0, i + 24, i + 24 + cap); seg.set(d, i + 24); };
  if (text) put('OB64FILTERSLOT1\0', text, '필터 파일이'); if (conf) put('OB64CONFIGSLOT1\0', u8(conf), '설정이'); if (flags) p32(seg, find('OB64OPTIONSLOT1\0') + 16, flags);
  const o = new Uint8Array(at + size); o.set(main.subarray(0, at)); o.set(seg, at); p32(o, 0x0C, g(0x0C) & ~4); p32(o, 0x68, size); o.set(sha256(seg), 0xE0); return o;
}
// ---- 롬 ----
function normalizeRom(d) { // 덤프 방식이 달라도 .z64 순서로 맞춘다. 원본은 바꾸지 않는다
  if (d.length < 0x1000) return null; const m = (d[0] << 24 | d[1] << 16 | d[2] << 8 | d[3]) >>> 0; if (m === 0x80371240) return d; if (m !== 0x37804012 && m !== 0x40123780) return null; const o = d.slice(0, d.length & ~3);
  if (m === 0x37804012) for (let i = 0; i < o.length; i += 2) { const t = o[i]; o[i] = o[i + 1]; o[i + 1] = t; } else for (let i = 0; i < o.length; i += 4) { const a = o[i], b = o[i + 1]; o[i] = o[i + 3]; o[i + 1] = o[i + 2]; o[i + 2] = b; o[i + 3] = a; } return o;
}
const checkRom = (d, ranges) => ranges.filter(([a, b, h]) => b > d.length || hex(sha256(d.subarray(a, b))).slice(0, 16) !== h).length;
return { build, buildUpdate, rootOf, withSlots, parseKeys, normalizeRom, checkRom, sha256, hex, xts, ctr, expand, setRandom: f => { random = f; } };
})();
if (typeof module !== 'undefined') module.exports = NSP;
