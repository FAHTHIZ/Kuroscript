const syllables = ["ka", "ro", "mi", "su", "te", "no", "ha", "ru"];
let seed = 12345;
const counts = new Map();
for (let i = 0; i < 300000; i++) {
  let w = "";
  for (let k = 0; k < 3; k++) { seed = (Math.imul(seed, 1103515245) + 12345) & 0x7fffffff; w += syllables[(seed >>> 16) % 8]; }
  counts.set(w, (counts.get(w) || 0) + 1);
}
let best = "", bestN = 0;
for (const w of [...counts.keys()].sort()) { const c = counts.get(w); if (c > bestN) { best = w; bestN = c; } }
console.log(`${counts.size} ${best} ${bestN}`);
