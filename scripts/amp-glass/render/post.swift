// Turns the raw light sums of one amplifier into the shipped layers. Usage:
//   post <amp 0-3> <body.bin> <knobs.bin> <out dir>
// body.bin: whole stage without knobs and pilot lamp. knobs.bin: a strip of rows of the same scene with them.
// Writes for 4x and 2x: body-<id>-<on|off>@<n>x.ppm (opaque), knobs-…png and lamp-…png (straight alpha).
import Metal
import Foundation
import CoreGraphics
import ImageIO
import UniformTypeIdentifiers
let a = CommandLine.arguments, AMP = Int(a[1])!, OUT = a[4]
let geo = try! JSONSerialization.jsonObject(with: Data(contentsOf: URL(fileURLWithPath: "../geometry.json"))) as! [String: Any]
func at(_ p: String) -> Any { var o: Any = geo; for k in p.split(separator: ".") { o = (o as! [String: Any])[String(k)]! }; return o }
func num(_ p: String) -> Double { (at(p) as! NSNumber).doubleValue }
let id = (at("amps") as! [[String: Any]])[AMP]["id"] as! String, stageY = num("stage.y")
let dev = MTLCreateSystemDefaultDevice()!, q = dev.makeCommandQueue()!
let lib = try! dev.makeLibrary(source: String(contentsOfFile: "grade.metal", encoding: .utf8), options: nil)
func pipe(_ n: String) -> MTLComputePipelineState { try! dev.makeComputePipelineState(function: lib.makeFunction(name: n)!) }
let dn = pipe("dn"), bl = pipe("blur"), cp = pipe("comp")
typealias F4 = SIMD4<Float>
struct Raw { var w: Int, h: Int, row0: Int, buf: [MTLBuffer] }
func load(_ path: String) -> Raw {
  let d = try! Data(contentsOf: URL(fileURLWithPath: path), options: .alwaysMapped); let h = d.prefix(16).withUnsafeBytes { Array($0.bindMemory(to: Int32.self)) }
  let n = Int(h[0])*Int(h[1]), inv = 1/Float(h[2])
  let bufs = (0..<3).map { k -> MTLBuffer in let b = dev.makeBuffer(length: n*16, options: .storageModeShared)!
    d.withUnsafeBytes { _ = memcpy(b.contents(), $0.baseAddress! + 16 + k*n*16, n*16) }
    let p = b.contents().bindMemory(to: F4.self, capacity: n); for i in 0..<n { p[i] *= inv }; return b }
  return Raw(w: Int(h[0]), h: Int(h[1]), row0: Int(h[3]), buf: bufs) }
func paste(_ base: Raw, _ strip: Raw) -> Raw { var r = base
  r.buf = zip(base.buf, strip.buf).map { b, s in let o = dev.makeBuffer(bytes: b.contents(), length: b.length, options: .storageModeShared)!
    memcpy(o.contents() + strip.row0*base.w*16, s.contents(), s.length); return o }; return r }
func half(_ r: Raw) -> Raw { let w = r.w/2, h = r.h/2
  return Raw(w: w, h: h, row0: 0, buf: r.buf.map { b in let o = dev.makeBuffer(length: w*h*16, options: .storageModeShared)!
    let s = b.contents().bindMemory(to: F4.self, capacity: r.w*r.h), d = o.contents().bindMemory(to: F4.self, capacity: w*h)
    for y in 0..<h { for x in 0..<w { let i = 2*y*r.w + 2*x; d[y*w+x] = (s[i] + s[i+1] + s[i+r.w] + s[i+r.w+1])*0.25 } }; return o }) }
struct G { var w: UInt32, h: UInt32, ka: Float, ke: Float, bloom: Float, exposure: Float, pass: UInt32, r: Float }
func run(_ p: MTLComputePipelineState, _ g: G, _ bs: [(MTLBuffer, Int)]) { var g = g; let c = q.makeCommandBuffer()!, e = c.makeComputeCommandEncoder()!
  e.setComputePipelineState(p); e.setBytes(&g, length: MemoryLayout<G>.stride, index: 0); for (b, i) in bs { e.setBuffer(b, offset: 0, index: i) }
  e.dispatchThreads(MTLSize(width: Int(g.w), height: Int(g.h), depth: 1), threadsPerThreadgroup: MTLSize(width: 16, height: 8, depth: 1)); e.endEncoding(); c.commit(); c.waitUntilCompleted()
  if let x = c.error { print(x); exit(2) } }
func grade(_ r: Raw, denoise: Float) -> (on: [UInt8], off: [UInt8]) {
  let n = r.w*r.h; func nb() -> MTLBuffer { dev.makeBuffer(length: n*16, options: .storageModeShared)! }
  let base = G(w: UInt32(r.w), h: UInt32(r.h), ka: 1.35, ke: 1, bloom: 1, exposure: 1, pass: 0, r: denoise)
  let A = nb(), E = nb(); run(dn, base, [(r.buf[0],1),(r.buf[2],2),(A,3)]); run(dn, base, [(r.buf[1],1),(r.buf[2],2),(E,3)])
  var glow: [MTLBuffer] = []
  for rad in [Float(5),18,70] { var g = base; g.r = rad*Float(r.w)/2280; let t = nb(), o = nb(); run(bl, g, [(E,1),(t,3)]); g.pass = 1; run(bl, g, [(t,1),(o,3)]); glow.append(o) }
  func comp(_ g: G) -> [UInt8] { let o = dev.makeBuffer(length: n*4, options: .storageModeShared)!
    run(cp, g, [(A,1),(E,2),(o,3),(glow[0],4),(glow[1],5),(glow[2],6)]); return Array(UnsafeBufferPointer(start: o.contents().bindMemory(to: UInt8.self, capacity: n*4), count: n*4)) }
  var off = base; off.ke = 0; off.ka *= 0.8; return (comp(base), comp(off)) }

func ppm(_ px: [UInt8], _ w: Int, _ h: Int, _ path: String) { var o = Data("P6\n\(w) \(h)\n255\n".utf8); var b = [UInt8](repeating: 0, count: w*h*3)
  for i in 0..<w*h { b[3*i] = px[4*i]; b[3*i+1] = px[4*i+1]; b[3*i+2] = px[4*i+2] }; o.append(contentsOf: b); try! o.write(to: URL(fileURLWithPath: path)) }
func png(_ px: [UInt8], _ w: Int, _ h: Int, _ path: String) {
  let im = CGImage(width: w, height: h, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: w*4, space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.last.rawValue), provider: CGDataProvider(data: Data(px) as CFData)!, decode: nil, shouldInterpolate: false, intent: .defaultIntent)!
  let d = CGImageDestinationCreateWithURL(URL(fileURLWithPath: path) as CFURL, UTType.png.identifier as CFString, 1, nil)!; CGImageDestinationAddImage(d, im, nil); CGImageDestinationFinalize(d) }

// Opaque inside the outline of the part; outside it the least alpha that turns the empty panel into the panel with the
// part's shadow and reflected light.
func layer(_ with: [UInt8], _ without: [UInt8], _ W: Int, _ sc: Int, _ rect: String, _ fade: Int, _ solid: (Double, Double) -> Double) -> ([UInt8], Int, Int) {
  let x0 = Int(num(rect+".x"))*sc, y0 = (Int(num(rect+".y")) - Int(stageY))*sc, w = Int(num(rect+".w"))*sc, h = Int(num(rect+".h"))*sc
  var o = [UInt8](repeating: 0, count: w*h*4)
  for y in 0..<h { for x in 0..<w { let i = 4*((y0+y)*W + x0+x), j = 4*(y*w+x)
    let k = (0..<3).map { Double(with[i+$0]) }, n = (0..<3).map { Double(without[i+$0]) }
    let e0 = min(1, Double(min(min(x, y), min(w-1-x, h-1-y)))/Double(fade*sc)), edge = e0*e0*(3-2*e0)
    var al = 0.0; for c in 0..<3 { let d = k[c]-n[c]; if abs(d) > 1.5 { al = max(al, d > 0 ? d/max(255-n[c],1) : -d/max(n[c],1)) } }
    al = min(1, al)*edge; al = max(al, solid(Double(x0+x)+0.5, Double(y0+y)+0.5)); al = (al*255).rounded(.up)/255
    if al <= 0 { continue }
    for c in 0..<3 { let t = n[c] + (k[c]-n[c])*(al >= 1 ? 1 : edge); o[j+c] = UInt8(max(0, min(255, ((t - n[c]*(1-al))/al).rounded()))) }; o[j+3] = UInt8(al*255) } }
  return (o, w, h) }
// Outline: discs of the knob at several depths, seen by the camera at (0, 5, 30).
func disc(_ px: Double, _ py: Double, _ sc: Double, _ cx: Double, _ cy: Double, _ r: Double, _ z: Double) -> Double {
  let k = 30/(30-z), wx = (cx-570)/100*k, wy = 5-(5-(400-cy)/100)*k; let sx = (570+100*wx)*sc, sy = (400-100*wy-stageY)*sc
  return max(0, min(1, r*100*k*sc - ((px-sx)*(px-sx)+(py-sy)*(py-sy)).squareRoot() + 0.5)) }
let skirtR = num("knobs.skirtDiameter")/200-0.006, knobR = num("knobs.diameter")/200-0.008, lampX = num("power.x"), lampR = num("power.d")/200-0.006
let fx = num("knobs.firstX"), step = num("knobs.step"), ky = num("knobs.y"), zp = num("knobs.plateZ")
func knobMask(_ sc: Double) -> (Double, Double) -> Double { { x, y in let i = max(0, min(7, ((x/sc-fx)/step).rounded())), cx = fx+step*i
  if abs(x/sc-cx) > 40 || abs(y/sc+stageY-ky) > 44 { return 0 }
  var m = disc(x, y, sc, cx, ky, skirtR, zp+0.045)
  for s in 0...16 { m = max(m, disc(x, y, sc, cx, ky, knobR, zp+0.04+0.31*Double(s)/16)) }; return m } }
func lampMask(_ sc: Double) -> (Double, Double) -> Double { { x, y in max(disc(x, y, sc, lampX, ky, lampR, zp), disc(x, y, sc, lampX, ky, lampR, zp+0.08)) } }

var body = load(a[2]); let strip = load(a[3]); var full = paste(body, strip)
// The knobs also shade the lower lip of the case, below their layer: take those rows from the render with knobs.
do { let end = num("knobs.strip.y") + num("knobs.strip.h") - stageY, sc = Double(body.w)/num("stage.w"), right = Int((num("knobs.strip.x")+num("knobs.strip.w")+20)*sc)
  for (b, s) in zip(body.buf, strip.buf) { let d = b.contents().bindMemory(to: F4.self, capacity: body.w*body.h), k = s.contents().bindMemory(to: F4.self, capacity: strip.w*strip.h)
    for y in 0..<strip.h { let t0 = max(0, min(1, (Double(strip.row0+y)/sc - end + 6)/6)), t = Float(t0*t0*(3-2*t0)); if t == 0 { continue }
      for x in 0..<right { let i = (strip.row0+y)*body.w + x; d[i] += (k[y*body.w+x] - d[i])*t } } } }
for (sc, den) in [(4, Float(0.20)), (2, Float(0.12))] {
  if sc == 2 { body = half(body); full = half(full) }
  let N = grade(body, denoise: den), K = grade(full, denoise: den), W = body.w
  for (state, n, k) in [("on", N.on, K.on), ("off", N.off, K.off)] {
    ppm(n, W, body.h, "\(OUT)/body-\(id)-\(state)@\(sc)x.ppm")
    let kn = layer(k, n, W, sc, "knobs.strip", 6, knobMask(Double(sc))), la = layer(k, n, W, sc, "power.layer", 44, lampMask(Double(sc)))
    png(kn.0, kn.1, kn.2, "\(OUT)/knobs-\(id)-\(state)@\(sc)x.png"); png(la.0, la.1, la.2, "\(OUT)/lamp-\(id)-\(state)@\(sc)x.png")
  } }
