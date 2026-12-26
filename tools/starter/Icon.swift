import AppKit

let image = NSImage(size: NSSize(width: 1024, height: 1024))
image.lockFocus()
let box = NSRect(x: 86, y: 86, width: 852, height: 852)
let tile = NSBezierPath(roundedRect: box, xRadius: 196, yRadius: 196)
NSGradient(starting: NSColor(srgbRed: 0.19, green: 0.25, blue: 0.4, alpha: 1),
           ending: NSColor(srgbRed: 0.04, green: 0.06, blue: 0.14, alpha: 1))!
  .draw(in: tile, angle: -90)
for (x, color) in [(260, NSColor.systemMint), (512, NSColor.systemOrange)] {
  let path = NSBezierPath()
  path.move(to: NSPoint(x: x, y: 332))
  path.line(to: NSPoint(x: x + 215, y: 512))
  path.line(to: NSPoint(x: x, y: 692))
  path.lineWidth = 105
  path.lineJoinStyle = .round
  path.lineCapStyle = .round
  color.setStroke()
  path.stroke()
}
image.unlockFocus()
let bitmap = NSBitmapImageRep(data: image.tiffRepresentation!)!
try bitmap.representation(using: .png, properties: [:])!
  .write(to: URL(fileURLWithPath: CommandLine.arguments[1]))
