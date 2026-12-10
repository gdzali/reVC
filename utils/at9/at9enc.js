#!/usr/bin/env node
// Small ATRAC9 encoder for the PS5 home screen sound (sce_sys/snd0.at9).
//
// Usage: node at9enc.js huffCodes.c in.raw out.at9
//   huffCodes.c  the code tables from LibAtrac9 (MIT, github.com/Thealexbarney/LibAtrac9)
//   in.raw       48 kHz stereo signed 16-bit little-endian samples
//
// Writes 192 kbit/s, 4 frames of 256 samples per superframe of 512 bytes, with
// the whole file as the loop. Both channels are coded separately, without band
// extension, so every frame stands alone.
'use strict';
const fs = require('fs');
const N = 256, UNITS = 30, SUPER = 512, FRAMES = 4;
const WIDTH = [2,2,2,2,2,2,2,2,4,4,4,4,8,8,8,8,8,8,8,8,16,16,16,16,16,16,16,16,16,16];
const START = [0]; WIDTH.forEach(w => START.push(START[START.length-1] + w));
const BOOK = WIDTH.map(w => Math.log2(w) - 1);
const WEIGHTS = [
[0,0,0,1,1,2,2,2,2,2,2,3,2,3,3,4,4,4,4,4,4,5,5,6,6,7,7,8,10,12,12,12],
[3,2,2,1,1,1,1,1,0,1,1,1,0,0,0,1,0,1,1,1,1,1,1,2,3,3,4,5,7,10,10,10],
[0,2,4,5,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,7,7,7,7,8,9,12,12,12],
[0,1,1,2,2,2,3,3,3,3,3,4,4,4,5,5,5,6,6,6,6,7,8,8,10,11,11,12,13,13,13,13],
[0,2,2,3,3,4,4,5,4,5,5,5,5,6,7,8,8,8,8,9,9,9,10,10,11,12,12,13,13,14,14,14],
[1,1,0,0,0,0,1,0,0,1,1,1,1,1,2,2,2,2,2,3,3,3,4,4,5,6,7,7,9,11,11,11],
[0,5,8,10,11,11,12,12,12,13,13,13,13,13,13,13,13,13,13,13,13,13,13,13,12,12,12,12,13,15,15,15],
[0,2,3,4,5,6,6,7,7,8,8,8,9,9,10,10,10,11,11,11,11,11,11,12,12,12,12,13,13,15,15,15]];
const CURVE = [1,1,1,1,2,2,2,2,3,3,3,4,4,5,5,6,7,8,9,10,11,12,13,15,16,18,19,20,21,22,23,24,25,26,26,27,27,28,28,28,29,29,29,29,30,30,30,30];

// Huffman tables
const src = fs.readFileSync(process.argv[2], 'utf8');
function table(name){
	const m = new RegExp(name + '\\[\\d+\\]\\s*=\\s*\\{([^}]*)\\}').exec(src);
	return m && m[1].split(',').map(x => x.trim()).filter(Boolean).map(Number);
}
const spec = [[], []];
for(let s = 0; s < 2; s++)
	for(let p = 2; p <= 7; p++){
		spec[s][p] = [];
		for(let b = 0; b < 4; b++){
			const n = 'Spectrum' + 'AB'[s] + p + (b+1), bits = table(n + 'Bits');
			if(bits) spec[s][p][b] = {bits, codes: table(n + 'Codes'), vb: p, vc: p === 2 ? (b ? 4 : 2) : p <= 4 ? 2 : 1};
		}
	}
const sfBook = [];
for(let l = 3; l <= 5; l++)
	sfBook[l] = {bits: table('ScaleFactorsA' + l + 'Bits'), codes: table('ScaleFactorsA' + l + 'Codes')};

// The analysis window and transform (the mirror image of the decoder's)
const win = new Float64Array(N), cos = new Float64Array(N * N);
for(let i = 0; i < N; i++) win[i] = (Math.sin(((i + .5) / N - .5) * Math.PI) + 1) / 2;
for(let k = 0; k < N; k++) for(let n = 0; n < N; n++)
	cos[k*N+n] = Math.cos(Math.PI / N * (n + .5) * (k + .5)) * 2 / N;
function mdct(x, at, out){
	// fold 2N samples to N, then a DCT-IV
	const H = N/2, f = new Float64Array(N);
	const a = i => i >= 0 && i < x.length ? x[i] : 0;
	for(let i = 0; i < H; i++){
		f[i] = win[H-1-i] * a(at + N + H + i) + win[H+i] * a(at + N + H - 1 - i);
		f[H+i] = -win[i] * a(at + i) + win[N-1-i] * a(at + N - 1 - i);
	}
	for(let k = 0; k < N; k++){
		let s = 0;
		for(let n = 0; n < N; n++) s += f[n] * cos[k*N+n];
		out[k] = s;
	}
}

class Bits {
	constructor(size){ this.b = Buffer.alloc(size); this.p = 0; }
	put(v, n){ for(let i = n-1; i >= 0; i--, this.p++) if(v >> i & 1) this.b[this.p>>3] |= 128 >> (this.p & 7); }
	align(){ this.p = this.p + 7 & ~7; }
}

// The cheapest way to write the scale factors
function packScale(sf){
	let best = null;
	for(let w = 0; w < 8; w++){
		const v = sf.map((s, i) => s + WEIGHTS[w][i]), lo = Math.min(...v), hi = Math.max(...v);
		for(let l = 3; l <= 5; l++){
			if(hi - lo >= 1 << l || lo > 31) continue;
			let n = 12 + l;
			for(let i = 1; i < UNITS; i++) n += sfBook[l].bits[(v[i] - v[i-1]) & (1<<l)-1] || 99;
			if(!best || n < best.n) best = {n, w, l, lo, v};
		}
	}
	return best;
}
function codebookSet(sf){
	const set = new Array(UNITS).fill(0), s = sf.concat(sf[UNITS-1]);
	let avg = 0; for(let i = 0; i < 12; i++) avg += s[i];
	avg = Math.floor((avg + 6) / 12);
	for(let i = 8; i < UNITS; i++)
		if(s[i] - Math.min(s[i-1], s[i+1]) >= 3 || 2*s[i] - s[i-1] - s[i+1] >= 3) set[i] = 1;
	for(let i = 12; i < UNITS; i++)
		if(!set[i] && s[i] - Math.min(s[i-1], s[i+1]) >= 2 && s[i] >= avg - (WIDTH[i] === 16 ? 1 : 0)) set[i] = 1;
	return set;
}
function analyse(c){
	const sf = [], mask = new Array(UNITS).fill(0), norm = new Float64Array(N), energy = [];
	for(let u = 0; u < UNITS; u++){
		let m = 0, e = 0;
		for(let i = START[u]; i < START[u+1]; i++){ m = Math.max(m, Math.abs(c[i])); e += c[i]*c[i]; }
		let s = 0; while(s < 31 && m >= Math.pow(2, s-15)) s++;
		sf.push(s); energy.push(e / WIDTH[u]);
		for(let i = START[u]; i < START[u+1]; i++) norm[i] = c[i] / Math.pow(2, s-15);
	}
	for(let i = 1; i < UNITS; i++){
		const d = sf[i] - sf[i-1];
		if(d > 1) mask[i] += Math.min(d-1, 5); else if(d < -1) mask[i-1] += Math.min(-d-1, 5);
	}
	return {sf, mask, norm, energy, set: codebookSet(sf), scale: packScale(sf), cost: []};
}
// Bits and quantized values of one unit at one precision (remembered)
function unit(ch, u, p){
	const key = u * 32 + p;
	if(ch.cost[key]) return ch.cost[key];
	const P = Math.min(p, 15), fine = p - P, inv = Math.pow(2, P) - .5, max = (1<<P) - 1;
	const q = [], f = [];
	let err = 0, bits = 0;
	const fstep = fine ? 1 / (32767.5 * (Math.pow(2, fine+1) - 1)) : 0;
	for(let i = START[u]; i < START[u+1]; i++){
		const v = Math.max(-max, Math.min(max, Math.round(ch.norm[i] * inv)));
		let r = ch.norm[i] - v / inv;
		if(fine){ const w = Math.max(-(1<<fine), Math.min((1<<fine)-1, Math.round(r / fstep))); f.push(w); r -= w * fstep; }
		q.push(v); err += r * r;
	}
	// The tables have no code for a band of only zeros (the scale factor would
	// have been lower); silence becomes one inaudible step.
	if(q.every(v => v === 0)) q[0] = 1;
	const book = P + 1 <= 7 ? spec[ch.set[u]][P+1][BOOK[u]] : null, codes = [];
	if(book){
		for(let i = 0; i < q.length; i += book.vc){
			let v = 0;
			for(let j = 0; j < book.vc; j++) v |= (q[i+j] & (1<<book.vb)-1) << j*book.vb;
			if(!book.bits[v]) throw new Error('no code for ' + v + ' unit ' + u + ' precision ' + P);
			bits += book.bits[v]; codes.push([book.codes[v], book.bits[v]]);
		}
	}else{
		bits = (P+1) * q.length;
		for(const v of q) codes.push([v & (1<<P+1)-1, P+1]);
	}
	if(fine) bits += (fine+1) * q.length;
	return ch.cost[key] = {bits, codes, f, fine, noise: err / q.length * Math.pow(4, ch.sf[u]-15)};
}
// All useful settings of the precision curve
const settings = [];
function addSetting(mode, su, eu, sv, ev){
	const g = new Array(UNITS+1), d = ev - sv, n = eu - su;
	for(let i = 0; i <= UNITS; i++) g[i] = i < eu ? sv : ev;
	if(n > 0 && d !== 0)
		for(let i = su; i < eu && i <= UNITS; i++){
			const c = CURVE[Math.floor((i-su) * 48 / n)];
			g[i] = d > 0 ? sv + 1 + Math.trunc(c * (d-1) / 31) : sv - 1 - Math.trunc(c * (-d-1) / 31);
		}
	settings.push({mode, su, eu, sv, ev, g});
}
for(let sv = 0; sv < 26; sv++){
	for(const mode of [1, 2]) for(const su of [0, 12, 20, 26]) addSetting(mode, su, 31, sv, 31);
	for(let d = -6; d <= 4; d += 2) if(sv + d >= 0 && sv + d < 32) addSetting(0, 0, UNITS, sv, sv + d);
}
function precision(s, ch, u){
	let p = ch.sf[u] - s.g[u];
	if(s.mode){ p += ch.mask[u]; if(p > 0) p = Math.floor(s.mode === 1 ? p/2 : 3*p/8); }
	return Math.min(Math.max(p, 1), 30);
}
const HEAD = 2 + 9 + 2 + 10 + 4 + 2 + 1;
function frameCost(s, frame, limit){
	let bits = HEAD + (s.mode ? 0 : 12), score = 0;
	for(const ch of frame){
		bits += 2 + ch.scale.n;
		for(let u = 0; u < UNITS; u++){
			const c = unit(ch, u, precision(s, ch, u));
			bits += c.bits;
			// noise against what the band's own sound hides
			score += Math.log2(1 + c.noise / (ch.hide[u])) * ch.weight[u];
		}
		if(bits > limit) return null;
	}
	return {bytes: Math.ceil(bits / 8), score, s};
}
function writeFrame(w, s, frame, first){
	w.put(first ? 0 : 1, 1); w.put(0, 1);
	w.put(15, 4); w.put(15, 4); w.put(0, 1);
	w.put(s.mode, 2);
	if(s.mode){ w.put(s.su, 5); w.put(s.sv, 5); }
	else{ w.put(s.su, 6); w.put(s.eu - 1, 6); w.put(s.sv, 5); w.put(s.ev, 5); }
	w.put(0, 4);
	w.put(0, 2);
	w.put(0, 1);
	for(const ch of frame){
		const k = ch.scale;
		w.put(0, 2); w.put(k.w, 3); w.put(k.lo, 5); w.put(k.l - 3, 2);
		w.put(k.v[0] - k.lo, k.l);
		for(let i = 1; i < UNITS; i++){ const d = (k.v[i] - k.v[i-1]) & (1<<k.l)-1; w.put(sfBook[k.l].codes[d], sfBook[k.l].bits[d]); }
		const us = ch.sf.map((_, u) => unit(ch, u, precision(s, ch, u)));
		for(const c of us) for(const [v, n] of c.codes) w.put(v, n);
		for(const c of us) if(c.fine) for(const v of c.f) w.put(v & (1<<c.fine+1)-1, c.fine+1);
	}
	w.align();
}

const raw = fs.readFileSync(process.argv[3]), samples = raw.length >> 2;
const pcm = [new Float64Array(samples), new Float64Array(samples)];
for(let i = 0; i < samples; i++){ pcm[0][i] = raw.readInt16LE(i*4); pcm[1][i] = raw.readInt16LE(i*4+2); }
const supers = Math.ceil((samples + N) / (N * FRAMES)), out = Buffer.alloc(supers * SUPER);
const used = {};
for(let sup = 0; sup < supers; sup++){
	const frames = [];
	for(let f = 0; f < FRAMES; f++) frames.push(pcm.map(x => {
		const c = new Float64Array(N);
		mdct(x, (sup * FRAMES + f - 1) * N, c);
		const ch = analyse(c);
		// threshold: 18 dB under the band and its neighbours, never below a quiet floor
		ch.hide = ch.energy.map((e, u) => Math.max(e, (ch.energy[u-1] || 0) * .1, (ch.energy[u+1] || 0) * .02) * .016 + .3);
		ch.weight = WIDTH.map((w, u) => u > 27 ? .5 : 1 + (w === 16 ? 1 : 0));
		return ch;
	}));
	// the best setting for each frame at a few sizes, sharing the superframe
	const choices = frames.map(fr => {
		const all = settings.map(s => frameCost(s, fr, SUPER * 8 * .6)).filter(Boolean).sort((a, b) => a.bytes - b.bytes || a.score - b.score);
		const list = []; let best = Infinity;
		for(const c of all) if(c.score < best){ best = c.score; list.push(c); }
		return list;
	});
	const pick = choices.map(() => 0);
	let total = choices.reduce((t, c) => t + c[0].bytes, 0);
	if(total > SUPER) throw new Error('superframe ' + sup + ' does not fit: ' + total);
	for(;;){
		let bf = -1, bi = 0, bg = 0;
		choices.forEach((list, f) => {
			for(let i = pick[f] + 1; i < list.length; i++){
				const db = list[i].bytes - list[pick[f]].bytes;
				if(total + db > SUPER) break;
				const gain = (list[pick[f]].score - list[i].score) / Math.max(db, 1);
				if(gain > bg){ bg = gain; bf = f; bi = i; }
			}
		});
		if(bf < 0) break;
		total += choices[bf][bi].bytes - choices[bf][pick[bf]].bytes;
		pick[bf] = bi;
	}
	const w = new Bits(SUPER);
	frames.forEach((fr, f) => { const s = choices[f][pick[f]].s; used[s.mode] = (used[s.mode] || 0) + 1; writeFrame(w, s, fr, f === 0); });
	if(w.p > SUPER * 8) throw new Error('overrun');
	w.b.copy(out, sup * SUPER);
}
const h = Buffer.alloc(168);
h.write('RIFF', 0); h.writeUInt32LE(160 + out.length, 4); h.write('WAVEfmt ', 8); h.writeUInt32LE(52, 16);
h.writeUInt16LE(0xfffe, 20); h.writeUInt16LE(2, 22); h.writeUInt32LE(48000, 24); h.writeUInt32LE(24000, 28);
h.writeUInt16LE(SUPER, 32); h.writeUInt16LE(0, 34); h.writeUInt16LE(34, 36); h.writeUInt16LE(N * FRAMES, 38); h.writeUInt32LE(3, 40);
Buffer.from('d242e147ba368d4d88fc61654f8c836c', 'hex').copy(h, 44);
h.writeUInt32LE(1, 60); Buffer.from('fe740ff0', 'hex').copy(h, 64);
h.write('fact', 72); h.writeUInt32LE(12, 76); h.writeUInt32LE(samples, 80); h.writeUInt32LE(N, 84); h.writeUInt32LE(N, 88);
h.write('smpl', 92); h.writeUInt32LE(60, 96);
h.writeUInt32LE(20833, 108); h.writeUInt32LE(60, 112); h.writeUInt32LE(1, 128); h.writeUInt32LE(24, 132);
h.writeUInt32LE(N, 144); h.writeUInt32LE(N + samples - 1, 148);
h.write('data', 160); h.writeUInt32LE(out.length, 164);
fs.writeFileSync(process.argv[4], Buffer.concat([h, out]));
console.log(samples / 48000 + ' s, ' + supers + ' superframes, curve modes', used);
