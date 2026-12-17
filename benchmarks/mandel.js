let inside = 0;
for (let py = 0; py < 400; py++) for (let px = 0; px < 400; px++) {
  const cx = px / 200 - 1.5, cy = py / 200 - 1.0;
  let x = 0, y = 0, i = 0;
  while (i < 100 && x * x + y * y <= 4.0) { const t = x * x - y * y + cx; y = 2 * x * y + cy; x = t; i++; }
  if (i === 100) inside++;
}
console.log(inside);
