import { expect, test } from 'bun:test'
import { section } from './profile'

const grid = { width: 3, height: 2, step: 2, datum: 11,
  samples: new Float32Array([0, 3, 1, 5, 2, 8]) }

test('a ridge on a diagonal contributes to ground distance', () => {
  const a = { x: 0, y: 0 }, b = { x: 1, y: 1 }
  const line = section(grid, a, b)
  expect(line.points).toEqual([{t: 0, h: 11}, {t: 0.5, h: 15}, {t: 1, h: 13}])
  expect(line.surface).toBeCloseTo(Math.sqrt(18) + Math.sqrt(6))
  expect(section(grid, b, a).grade).toBeCloseTo(-100 / Math.sqrt(2))
  expect(section(grid, a, a).points).toHaveLength(1)
})

test('coincident row and diagonal crossings count once on the last row', () => {
  const line = section(grid, { x: 2, y: 1 }, { x: 0, y: 1 })
  expect(line.points.map(p => p.h)).toEqual([19, 13, 16])
  expect(line.run).toBe(4)
  expect(line.rise).toBe(-3)
})
