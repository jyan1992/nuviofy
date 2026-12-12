// Casa (2026-12-12): builds the clip of the audio sync check (src/audcalib.c), deploy/app/art/prova/audio.mkv.
// A ball bounces every 90 frames (1.5 s at 60 fps) and a dry knock starts on the exact sample of the frame
// where it touches the floor. FLAC keeps the audio sample exact; AAC would add its own priming delay.
// Films go to the receiver as Dolby, which decodes it with its own delay: the first track is E-AC3 5.1 so the
// check measures the same path. FLAC stays as the fallback where Dolby is not supported.
// Usage: node tools/prova-audio.mjs <scratch folder>    (needs ffmpeg with libx264)
import { writeFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
const dir = process.argv[2], W = 1280, H = 720, N = 90, HIT = 45, LOOPS = 40, SR = 48000;
const R = 42, FLOOR = 440, TOP = 300, CX = W / 2;
const clamp = (v) => Math.max(0, Math.min(1, v)), mix = (a, b, t) => a + (b - a) * t;
const raw = Buffer.alloc(W * H * 3 * N);
for (let n = 0; n < N; n++) {
  const tau = ((n - HIT + N) % N) / N, up = TOP * 4 * tau * (1 - tau);
  const age = tau * N, flash = Math.exp(-age / 7);                        // light of the hit, gone in ~0.3 s
  const sq = Math.max(0, 1 - Math.min(tau, 1 - tau) * N / 2.5) * 0.22;    // squash only around the contact
  const rx = R * (1 + sq), ry = R * (1 - sq), by = FLOOR - ry - up, near = 1 - up / TOP;
  for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) {
    const dx = x + .5 - CX, dy = y + .5 - by, o = (n * H * W + y * W + x) * 3;
    let r = 11, g = 9, b = 12;
    const gl = Math.exp(-(dx * dx) / 90000 - ((y - FLOOR) ** 2) / 5200) * (0.10 + 0.75 * flash);   // glow
    r += 225 * gl; g += 62 * gl; b += 44 * gl;
    const fl = clamp(1.6 - Math.abs(y + .5 - FLOOR - 2)) * clamp(1.15 - Math.abs(dx) / 420);       // floor line
    r = mix(r, mix(120, 255, flash), fl); g = mix(g, mix(52, 214, flash), fl); b = mix(b, mix(50, 190, flash), fl);
    if (y > FLOOR + 3) {                                                                           // reflection
      const m = Math.hypot(dx / rx, (y - (2 * FLOOR + 4 - by)) / ry), k = clamp((1 - m) * 6) * 0.10 * near;
      r += 235 * k; g += 120 * k; b += 100 * k;
    }
    const wave = age < 24 ? clamp(1.5 - Math.abs(Math.hypot(dx, (y - FLOOR) * 4) - 50 - age * 15) / 2) * (1 - age / 24) * .6 : 0;
    r += 240 * wave; g += 110 * wave; b += 80 * wave;
    const d = Math.hypot(dx / rx, dy / ry), a = clamp((1 - d) * Math.min(rx, ry) + .5);            // ball
    if (a > 0) {
      const l = clamp(1 - Math.hypot(dx / rx + .35, dy / ry + .42) / 1.5);
      r = mix(r, mix(150, 255, l), a); g = mix(g, mix(28, 208, l * l), a); b = mix(b, mix(34, 186, l * l), a);
    }
    const dith = ((x * 7 + y * 13) % 16) / 16 - .5;                                                // no banding
    raw[o] = Math.min(255, Math.max(0, r + dith)); raw[o + 1] = Math.min(255, Math.max(0, g + dith)); raw[o + 2] = Math.min(255, Math.max(0, b + dith));
  }
}
writeFileSync(`${dir}/q.rgb`, raw);
const tot = SR * N / 60 * LOOPS, pcm = Buffer.alloc(tot * 4);
for (let k = 0; k < LOOPS; k++) {
  const s0 = (k * N + HIT) * SR / 60;
  for (let i = 0; i < SR * 0.12; i++) {
    const t = i / SR, v = 0.62 * Math.exp(-t * 55) * Math.cos(2 * Math.PI * 1150 * t) + 0.30 * Math.exp(-t * 150) * Math.cos(2 * Math.PI * 2900 * t);
    const q = Math.round(v * 30000); pcm.writeInt16LE(q, (s0 + i) * 4); pcm.writeInt16LE(q, (s0 + i) * 4 + 2);
  }
}
writeFileSync(`${dir}/a.pcm`, pcm);
execFileSync('ffmpeg', ['-v', 'error', '-y', '-stream_loop', String(LOOPS - 1), '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', `${W}x${H}`, '-r', '60', '-i', `${dir}/q.rgb`,
  '-f', 's16le', '-ar', String(SR), '-ac', '2', '-i', `${dir}/a.pcm`, '-filter_complex', '[1:a]asplit[s][d];[d]pan=5.1(side)|FL=0.5*c0|FR=0.5*c1|FC=0.7*c0[e]',
  '-map', '0:v', '-map', '[e]', '-map', '[s]',
  '-vf', 'scale=out_color_matrix=bt709:out_range=tv,format=yuv420p', '-c:v', 'libx264', '-preset', 'slow', '-crf', '20', '-bf', '0', '-g', '90',
  '-color_primaries', 'bt709', '-color_trc', 'bt709', '-colorspace', 'bt709', '-c:a:0', 'eac3', '-b:a:0', '384k', '-c:a:1', 'flac', '-disposition:a:0', 'default', '-disposition:a:1', '0', '-map_metadata', '-1', '-fflags', '+bitexact',
  'deploy/app/art/prova/audio.mkv'], { stdio: 'inherit' });
