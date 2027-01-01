// Grid coordinates, in cells, measured from the upper left sample.
export type Point = { x: number; y: number }
export type Grid = {
  width: number; height: number; samples: Float32Array
  step: number; datum: number
}

export function elevation(g: Grid, p: Point) {
  const i = Math.min(Math.floor(p.x), g.width - 2)
  const j = Math.min(Math.floor(p.y), g.height - 2)
  const k = i + j * g.width, x = p.x - i, y = p.y - j
  const h = g.samples
  return g.datum + (x + y <= 1
    ? h[k] * (1 - x - y) + h[k + 1] * x + h[k + g.width] * y
    : h[k + 1] * (1 - y) + h[k + g.width] * (1 - x)
      + h[k + g.width + 1] * (x + y - 1))
}

export function along(a: Point, b: Point, t: number): Point {
  return { x: a.x * (1 - t) + b.x * t, y: a.y * (1 - t) + b.y * t }
}

// garden/levels.cc: changes of slope occur at grid edges and SW–NE diagonals.
export function section(g: Grid, a: Point, b: Point) {
  const run = g.step * Math.hypot(b.x - a.x, b.y - a.y)
  const stops: number[] = []
  for (const [u, v] of [[a.x, b.x], [a.y, b.y], [a.x + a.y, b.x + b.y]]) {
    for (let i = Math.floor(Math.min(u, v)) + 1; i < Math.max(u, v); i++)
      stops.push((i - u) / (v - u))
  }
  const start = elevation(g, a)
  const points = [{ t: 0, h: start }]
  let surface = 0, rise = 0
  if (run >= 0.0001) {
    for (const t of [...stops.sort((a, b) => a - b), 1]) {
      const prev = points[points.length - 1]
      const d = run * (t - prev.t)
      if (t !== 1 && (d <= 1e-5 || run * (1 - t) <= 1e-5)) continue
      const h = elevation(g, along(a, b, t))
      surface += Math.hypot(d, h - prev.h)
      points.push({ t, h })
      rise = h - start
    }
  }
  return { points, run, rise, surface, grade: run ? 100 * rise / run : 0 }
}
