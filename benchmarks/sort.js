let seed = 42;
const xs = [];
for (let i = 0; i < 1000000; i++) { seed = (Math.imul(seed, 1103515245) + 12345) & 0x7fffffff; xs.push(seed); }
xs.sort((a, b) => a - b);
console.log(`${xs[0]} ${xs[500000]} ${xs[999999]}`);
