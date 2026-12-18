// Run the game's actual temporal passes on an 8x8 offscreen drawable.
// xcrun swift tools/metal-temporal-test.swift [build/nhal-world]
import Foundation
import Metal

func fail(_ message: String) -> Never {
  fputs("metal-temporal-test: \(message)\n", stderr)
  exit(1)
}

guard let device = MTLCreateSystemDefaultDevice(),
      let queue = device.makeCommandQueue() else {
  fail("no Metal device")
}
let directory = URL(fileURLWithPath:
  CommandLine.arguments.dropFirst().first ?? "build/nhal-world")

// Read Luv's layout so adding an unrelated Frame member cannot silently
// shift the uniforms in the fixture.
struct Program: Decodable {
  struct Resource: Decodable {
    struct Member: Decodable {
      let name: String
      let offset: Int
    }
    let name: String
    let size: Int?
    let members: [Member]?
  }
  let resources: [Resource]
}
let layout = try JSONDecoder().decode(Program.self,
  from: Data(contentsOf: directory.appendingPathComponent("resolve.json")))
let frame = layout.resources.first { $0.name == "frame" }!
let uniforms = device.makeBuffer(length: frame.size!, options: .storageModeShared)!
func set(_ name: String, _ values: SIMD4<Float>) {
  guard let member = frame.members?.first(where: { $0.name == name }) else {
    fail("missing Frame.\(name)")
  }
  uniforms.contents().storeBytes(of: values, toByteOffset: member.offset,
                                 as: SIMD4<Float>.self)
}

func shader(_ name: String, _ stage: String) throws -> MTLFunction {
  let path = directory.appendingPathComponent("\(name).\(stage).metal")
  let source = try String(contentsOf: path, encoding: .utf8)
  let library = try device.makeLibrary(source: source, options: nil)
  return library.makeFunction(name: "\(name)_\(stage)")!
}
let vertex = try shader("resolve", "vertex")
func pipeline(_ name: String, _ targets: Int) throws -> MTLRenderPipelineState {
  let desc = MTLRenderPipelineDescriptor()
  desc.vertexFunction = vertex
  desc.fragmentFunction = try shader(name, "fragment")
  for i in 0..<targets { desc.colorAttachments[i].pixelFormat = .rgba16Float }
  return try device.makeRenderPipelineState(descriptor: desc)
}
let gather = try pipeline("neighbourhood", 2)
let resolve = try pipeline("resolve", 1)
let linear = MTLSamplerDescriptor()
linear.minFilter = .linear
linear.magFilter = .linear
let sampler = device.makeSamplerState(descriptor: linear)!

let side = 8
let region = MTLRegionMake2D(0, 0, side, side)
func texture(_ format: MTLPixelFormat = .rgba16Float) -> MTLTexture {
  let desc = MTLTextureDescriptor.texture2DDescriptor(
    pixelFormat: format, width: side, height: side, mipmapped: false)
  desc.usage = [.shaderRead, .renderTarget]
  desc.storageMode = format == .depth32Float ? .private : .shared
  return device.makeTexture(descriptor: desc)!
}
typealias Pixel = SIMD4<Float16>
func fill(_ target: MTLTexture, _ value: (Int, Int) -> Pixel) {
  let pixels = (0..<(side * side)).map { value($0 % side, $0 / side) }
  target.replace(region: region, mipmapLevel: 0, withBytes: pixels,
                 bytesPerRow: side * MemoryLayout<Pixel>.stride)
}
func read(_ target: MTLTexture, _ x: Int, _ y: Int) -> SIMD4<Float> {
  var pixel = Pixel.zero
  target.getBytes(&pixel, bytesPerRow: MemoryLayout<Pixel>.stride,
                  from: MTLRegionMake2D(x, y, 1, 1), mipmapLevel: 0)
  return SIMD4<Float>(pixel)
}

func submit(_ encode: (MTLCommandBuffer) -> Void) {
  let command = queue.makeCommandBuffer()!
  encode(command)
  command.commit()
  command.waitUntilCompleted()
  if let error = command.error { fail(error.localizedDescription) }
}
func draw(_ pipeline: MTLRenderPipelineState, _ size: Int,
          _ inputs: [MTLTexture], _ targets: [MTLTexture]) {
  submit { command in
    let pass = MTLRenderPassDescriptor()
    for (i, target) in targets.enumerated() {
      let attachment = pass.colorAttachments[i]!
      attachment.texture = target
      attachment.loadAction = .dontCare
      attachment.storeAction = .store
    }
    let encoder = command.makeRenderCommandEncoder(descriptor: pass)!
    encoder.setRenderPipelineState(pipeline)
    encoder.setViewport(MTLViewport(originX: 0, originY: 0, width: Double(size),
                                    height: Double(size), znear: 0, zfar: 1))
    encoder.setFragmentBuffer(uniforms, offset: 0, index: 0)
    encoder.setFragmentSamplerState(sampler, index: 0)
    for (i, input) in inputs.enumerated() {
      encoder.setFragmentTexture(input, index: i)
    }
    encoder.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)
    encoder.endEncoding()
  }
}
func expect(_ label: String, _ actual: Float, _ expected: Float) {
  guard abs(actual - expected) < 0.005 else {
    fail("\(label) got \(actual), expected \(expected)")
  }
}

// The scene uses only the top-left 4x4 of an 8x8 allocation. Poison the
// rest so reads past the active rectangle show up at the bottom and right.
let scene = texture(), low = texture(), high = texture()
let velocity = texture(.rg16Float), depth = texture(.depth32Float)
let history = texture(), output = texture()
set("temporal", [4, 4, 0, 0])
set("scene_extent", [0.5, 0.5, 0.125, 0.125])
fill(scene) { x, y in
  Pixel(repeating: x < 4 && y < 4 ? Float16(x + 1) : 1024)
}
var z = [Float](repeating: 0.2, count: side * side)
var motion = [SIMD2<Float16>](repeating: .zero, count: side * side)
z[1] = 0.9
motion[1] = [-0.5, 0.25]
velocity.replace(region: region, mipmapLevel: 0, withBytes: motion,
                 bytesPerRow: side * MemoryLayout<SIMD2<Float16>>.stride)
let plane = device.makeBuffer(bytes: z, length: z.count * 4)!
submit { command in
  let copy = command.makeBlitCommandEncoder()!
  copy.copy(from: plane, sourceOffset: 0, sourceBytesPerRow: side * 4,
            sourceBytesPerImage: z.count * 4,
            sourceSize: MTLSize(width: side, height: side, depth: 1),
            to: depth, destinationSlice: 0, destinationLevel: 0,
            destinationOrigin: MTLOrigin(x: 0, y: 0, z: 0))
  copy.endEncoding()
}
draw(gather, 4, [scene, velocity, depth], [low, high])
expect("nearest reversed depth, X", read(low, 1, 1).w, -0.5)
expect("nearest reversed depth, Y", read(high, 1, 1).w, 0.25)
expect("active bounds", read(high, 3, 3).x, 4)

func run(reset: Float = 0, hardware: Float = 0) {
  set("temporal_blend", [reset, hardware, 8, 8])
  draw(resolve, side, [scene, low, high, history], [output])
}
fill(history) { _, _ in Pixel(repeating: .nan) }
run(reset: 1)
expect("cut uses linear colour", read(output, 3, 5).x, 2.25)
expect("cut starts at one sample", read(output, 3, 5).w, 1)
expect("active corner", read(output, 7, 7).x, 4)

fill(history) { _, _ in [2, 2, 2, .nan] }
run(hardware: 1)
let handoff = read(output, 3, 5)
expect("offscreen motion rejects history", read(output, 3, 3).w, 1)
expect("hardware alpha ignored", handoff.w, 1.765625)
if !(2..<2.03).contains(handoff.x) { fail("unexpected handoff colour") }

fill(history) { _, _ in [2, 2, 2, 1] }
run()
expect("one frame of history", read(output, 3, 5).x, handoff.x)
expect("a quarter-texel offset", read(output, 3, 5).w, 1.765625)
set("temporal", [4, 4, -0.125, 0.125])
run()
expect("centred jitter sample", read(output, 3, 5).w, 5)
expect("constant colour", read(output, 3, 5).x, 2)

// Follow a half-pixel translation on a linear ramp. Both directions must
// land between the reprojected colour and the centred current sample.
fill(history) { x, _ in
  let c = 1.25 + Float16(x) / 4
  return [c, c, c, 32]
}
func translated(_ dx: Float16) -> SIMD4<Float> {
  let field = [SIMD2<Float16>](repeating: [dx, 0], count: side * side)
  velocity.replace(region: region, mipmapLevel: 0, withBytes: field,
                   bytesPerRow: side * MemoryLayout<SIMD2<Float16>>.stride)
  draw(gather, 4, [scene, velocity, depth], [low, high])
  run()
  return read(output, 3, 5)
}
let left = translated(-0.0625), right = translated(0.0625)
if !(1.875 < left.x && left.x < 2 && 2 < right.x && right.x < 2.125) {
  fail("motion did not follow the ramp")
}
expect("symmetric motion weight", left.w, right.w)
if left.w >= 5 { fail("motion retained a stationary sample count") }

// The eight phases in core/resources.hh never move a vertical step
// across a scene texel centre. At 2x, bilinear filtering on its own
// retains half the contrast in the two output pixels astride the edge.
func check_edge() {
  // Offsets are in sixteenths of a scene pixel. Convert to NDC below.
  let phases: [(Float, Float)] = [
    (1, -3), (-5, 5), (-3, -5), (5, 1),
    (-7, -1), (3, 7), (7, -7), (-1, 3),
  ]
  let still = [SIMD2<Float16>](repeating: .zero, count: side * side)
  velocity.replace(region: region, mipmapLevel: 0, withBytes: still,
                   bytesPerRow: side * MemoryLayout<SIMD2<Float16>>.stride)
  fill(scene) { x, _ in Pixel(repeating: x < 2 ? 0 : 0.125) }
  draw(gather, 4, [scene, velocity, depth], [low, high])
  var prior = history, next = output
  var lowEdge = SIMD2<Float>(repeating: 1)
  var highEdge = SIMD2<Float>(repeating: 0)
  for frame in 0..<(8 * phases.count) {
    let (x, y) = phases[frame % phases.count]
    set("temporal", [4, 4, x / 32, y / 32])
    set("temporal_blend", [frame == 0 ? 1 : 0, 0, 8, 8])
    draw(resolve, side, [scene, low, high, prior], [next])
    swap(&prior, &next)
    if frame >= 7 * phases.count {
      let edge = SIMD2(read(prior, 3, 4).x, read(prior, 4, 4).x) / 0.125
      guard edge.x >= 0, edge.y <= 1, edge.y - edge.x > 0.60 else {
        fail("lost contrast or overshot the step at frame \(frame)")
      }
      lowEdge = pointwiseMin(lowEdge, edge)
      highEdge = pointwiseMax(highEdge, edge)
    }
  }
  if (highEdge - lowEdge).max() > 0.04 {
    fail("static edge flickers across the jitter cycle")
  }

  // Even a mature history must disappear on the first frame where the
  // neighbourhood no longer contains any trace of the edge.
  fill(scene) { _, _ in Pixel(repeating: 0.5) }
  draw(gather, 4, [scene, velocity, depth], [low, high])
  draw(resolve, side, [scene, low, high, prior], [next])
  expect("uncovered dark side", read(next, 3, 4).x, 0.5)
  expect("uncovered bright side", read(next, 4, 4).x, 0.5)
}
check_edge()
print("Temporal gather and resolve passed on \(device.name)")
