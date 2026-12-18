// Draws a palm silhouette as an SVG path. Own work, GPL-3.0, as the mod.
function palm(x, y, h, lean, seed) {
  let r = seed; const rnd = () => (r = (r * 16807) % 2147483647) / 2147483647;
  const tx = x + lean * h, ty = y - h, w = h * 0.015, mx = x + lean * h * 0.15, my = y - h * 0.55;
  let d = `M${x - w * 1.6} ${y}Q${mx - w} ${my} ${tx - w * 0.6} ${ty}L${tx + w * 0.6} ${ty}Q${mx + w} ${my} ${x + w * 1.6} ${y}Z`;
  const n = 9;
  for (let i = 0; i < n; i++) {
    const a = Math.PI * (-0.14 + 1.28 * i / (n - 1)) + (rnd() - 0.5) * 0.14;
    const L = h * (0.36 + rnd() * 0.1), dx = Math.cos(a) * L, dy = -Math.sin(a) * L * 0.62;
    const droop = L * (0.28 + 0.35 * Math.abs(Math.cos(a)));
    const at = t => [tx + dx * t, ty + dy * t * (2 - t) * 0.95 + droop * t * t];
    const tip = at(1), m = 22;
    for (let k = 1; k < m; k++) {               // leaflets, hanging from the rib
      const t = k / m, [px, py] = at(t), [qx, qy] = at(t + 0.07);
      const len = L * 0.2 * Math.sin(Math.PI * Math.min(1, t * 0.85 + 0.18)), s = Math.sign(dx) || 1;
      d += `M${px} ${py}L${qx} ${qy}L${px + s * len * 0.55 + dx * 0.05} ${py + len}Z`;
      d += `M${px} ${py}L${qx} ${qy}L${px + s * len * 0.8 + dx * 0.05} ${py - len * 0.28}Z`;
    }
    const c = at(0.5);
    d += `M${tx} ${ty - w}Q${c[0]} ${c[1] - h * 0.015} ${tip[0]} ${tip[1]}Q${c[0]} ${c[1] + h * 0.005} ${tx} ${ty + w}Z`;
  }
  return d;
}
