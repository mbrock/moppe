import { along, elevation, section, type Point } from './profile'

const el = (id: string) => document.getElementById(id)!
const grid = JSON.parse(el('data').textContent!)
grid.samples = new Float32Array(Uint8Array.from(atob(grid.samples),
  c => c.charCodeAt(0)).buffer)
el('credit').textContent = grid.credit
const line = el('line') as HTMLCanvasElement
const chart = el('chart') as HTMLCanvasElement
const reverse = el('reverse') as HTMLButtonElement
const w = grid.width - 1, h = grid.height - 1
const clamp = (n: number) => Math.max(0, Math.min(1, n))
const num = (n: number, digits = 1) => n.toFixed(digits).replace('.', ',')
const signed = (n: number, digits = 1) => {
  const rounded = Number(n.toFixed(digits))
  return (rounded > 0 ? '+' : '') + num(rounded, digits)
}
let a = { x: w * .41, y: h * .69 }, b = { x: w * .32, y: h * .22 }
let t = .5, pending = false
const pad = 14

function canvas(node: HTMLCanvasElement) {
  const { width, height } = node.getBoundingClientRect()
  node.width = Math.round(width * devicePixelRatio)
  node.height = Math.round(height * devicePixelRatio)
  const ctx = node.getContext('2d')!
  ctx.scale(node.width / width, node.height / height)
  ctx.font = 'bold 13px system-ui'
  ctx.textBaseline = 'middle'
  return ctx
}

function pin(ctx: CanvasRenderingContext2D, x: number, y: number, label = '') {
  ctx.beginPath()
  ctx.arc(x, y, label ? 12 : 6, 0, 2 * Math.PI)
  ctx.fillStyle = label ? '#113f37' : '#ff7135'
  ctx.fill()
  ctx.strokeStyle = 'white'
  ctx.lineWidth = 2
  ctx.stroke()
  ctx.fillStyle = 'white'
  ctx.textAlign = 'center'
  ctx.fillText(label, x, y)
}

function draw() {
  const map = canvas(line), graph = canvas(chart)
  const sx = line.clientWidth / w, sy = line.clientHeight / h
  const { points, run, rise, grade, surface } = section(grid, a, b)
  const valid = run >= .1
  pending = !valid
  reverse.disabled = !valid
  el('help').textContent = pending ? 'Tryck där linjen ska sluta.' :
    'Dra en linje på kartan eller flytta A och B.'
  el('rise').textContent = valid ? signed(rise, 2) + ' m' : '—'
  el('run').textContent = valid ? num(run) + ' m' : '—'
  el('grade').textContent = valid ? signed(grade) + ' %' : '—'
  el('surface').textContent = valid ? num(surface) + ' m' : '—'
  map.beginPath()
  map.moveTo(a.x * sx, a.y * sy)
  map.lineTo(b.x * sx, b.y * sy)
  map.lineWidth = 6
  map.strokeStyle = '#12352e'
  map.stroke()
  map.lineWidth = 3
  map.strokeStyle = '#fff'
  map.stroke()
  pin(map, a.x * sx, a.y * sy, 'A')
  if (valid) pin(map, b.x * sx, b.y * sy, 'B')
  const p = along(a, b, t), value = elevation(grid, p)
  const delta = Number((value - points[0].h).toFixed(2))
  const change = delta === 0 ? 'i höjd med A' :
    `${num(Math.abs(delta), 2)} m ${delta > 0 ? 'över' : 'under'} A`
  const read = valid ? `${num(run * t)} m från A · ${change}` : 'Välj punkt B'
  el('position').textContent = read
  chart.setAttribute('aria-valuenow', String(Math.round(t * 100)))
  chart.setAttribute('aria-valuetext', read)
  if (!valid) return
  pin(map, p.x * sx, p.y * sy)
  const heights = points.map(p => p.h)
  const low = Math.min(...heights), high = Math.max(...heights)
  const bottom = chart.clientHeight - 29
  const x = (fraction: number) => pad + (chart.clientWidth - 2 * pad) * fraction
  const y = (height: number) => bottom - 10 - (bottom - 38) *
    (height - low) / Math.max(.25, high - low)
  graph.strokeStyle = '#c2cec2'
  graph.lineWidth = 1
  for (const v of [0, .25, .5, .75, 1]) {
    graph.beginPath()
    graph.moveTo(x(v), 22)
    graph.lineTo(x(v), bottom)
    graph.stroke()
  }
  graph.beginPath()
  for (const p of points) graph.lineTo(x(p.t), y(p.h))
  graph.strokeStyle = '#185a47'
  graph.lineWidth = 2.5
  graph.stroke()
  graph.lineTo(x(1), bottom)
  graph.lineTo(x(0), bottom)
  graph.fillStyle = '#9ac7a67a'
  graph.fill()
  graph.fillStyle = '#173d34'
  graph.fillText(`A  ${num(points[0].h, 2)} m`, x(0), 10)
  graph.fillText('0 m', x(0), bottom + 15)
  graph.textAlign = 'right'
  graph.fillText(`B  ${num(points[0].h + rise, 2)} m`, x(1), 10)
  graph.fillText(num(run) + ' m', x(1), bottom + 15)
  graph.beginPath()
  graph.moveTo(x(t), 22)
  graph.lineTo(x(t), bottom)
  graph.strokeStyle = '#d45725'
  graph.lineWidth = 1.5
  graph.stroke()
  pin(graph, x(t), y(value))
}

function point(e: PointerEvent) {
  const r = line.getBoundingClientRect()
  return { x: clamp((e.clientX - r.left) / r.width) * w,
    y: clamp((e.clientY - r.top) / r.height) * h }
}
let movingA = false
line.onpointerdown = e => {
  if (!e.isPrimary) return
  line.setPointerCapture(e.pointerId)
  const p = point(e)
  const distance = (q: Point) => Math.hypot(p.x - q.x, p.y - q.y) *
    line.clientWidth / w
  movingA = !pending && distance(a) < 24 && distance(a) < distance(b)
  if (!pending && !movingA && distance(b) >= 24) a = p
  if (!movingA) b = p
  t = .5
  draw()
}
line.onpointermove = line.onpointerup = e => {
  if (!line.hasPointerCapture(e.pointerId)) return
  if (movingA) a = point(e)
  else b = point(e)
  draw()
}
chart.onpointerdown = chart.onpointermove = e => {
  if (!e.isPrimary) return
  if (e.type === 'pointerdown') chart.setPointerCapture(e.pointerId)
  if (!chart.hasPointerCapture(e.pointerId)) return
  const r = chart.getBoundingClientRect()
  t = clamp((e.clientX - r.left - pad) / (r.width - 2 * pad))
  draw()
}
chart.onkeydown = e => {
  if (e.key !== 'ArrowLeft' && e.key !== 'ArrowRight') return
  e.preventDefault()
  t = clamp(t + (e.key === 'ArrowLeft' ? -.01 : .01))
  draw()
}
reverse.onclick = () => {
  ;[a, b] = [b, a]
  t = 1 - t
  draw()
}
new ResizeObserver(draw).observe(el('map'))
window.addEventListener('resize', draw)
draw()
