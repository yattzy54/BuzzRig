// post cab <in.bin> <out without extension>             opaque picture, ppm and png, averaged 2 x 2
// post mic <in.bin> <out.png>                           cut-out with straight alpha, averaged 2 x 2
// post shadow <with.bin> <without.bin> <out.png>        black with alpha: how much light the microphone takes away, averaged 4 x 4
import Metal
import Foundation
import CoreGraphics
import ImageIO
import UniformTypeIdentifiers
let a = CommandLine.arguments, MODE = a[1]
let dev = MTLCreateSystemDefaultDevice()!, q = dev.makeCommandQueue()!, lib = try! dev.makeLibrary(source: String(contentsOfFile: "grade.metal", encoding: .utf8), options: nil)
func pipe(_ n: String) -> MTLComputePipelineState { try! dev.makeComputePipelineState(function: lib.makeFunction(name: n)!) }
let dn = pipe("dn"), bl = pipe("blur"), cp = pipe("comp"); typealias F4 = SIMD4<Float>
struct Raw { var w: Int, h: Int, buf: [MTLBuffer] }
func nb(_ n: Int) -> MTLBuffer { dev.makeBuffer(length: n*16, options: .storageModeShared)! }
func P(_ b: MTLBuffer) -> UnsafeMutablePointer<F4> { b.contents().bindMemory(to: F4.self, capacity: b.length/16) }
func load(_ path: String) -> Raw { let d = try! Data(contentsOf: URL(fileURLWithPath: path), options: .alwaysMapped); let h = d.prefix(16).withUnsafeBytes { Array($0.bindMemory(to: Int32.self)) }; let n = Int(h[0])*Int(h[1]), inv = 1/Float(h[2])
  return Raw(w: Int(h[0]), h: Int(h[1]), buf: (0..<3).map { k in let b = nb(n); d.withUnsafeBytes { _ = memcpy(b.contents(), $0.baseAddress! + 16 + k*n*16, n*16) }; let p = P(b); for i in 0..<n { p[i] *= inv }; return b }) }
func half(_ r: Raw) -> Raw { let w = r.w/2, h = r.h/2; return Raw(w: w, h: h, buf: r.buf.map { b in let o = nb(w*h), s = P(b), d = P(o); for y in 0..<h { for x in 0..<w { let i = 2*y*r.w + 2*x; d[y*w+x] = (s[i]+s[i+1]+s[i+r.w]+s[i+r.w+1])*0.25 } }; return o }) }
struct G { var w: UInt32, h: UInt32, ka: Float, ke: Float, bloom: Float, exposure: Float, pass: UInt32, r: Float }
func run(_ p: MTLComputePipelineState, _ g: G, _ bs: [(MTLBuffer, Int)]) { var g = g; let c = q.makeCommandBuffer()!, e = c.makeComputeCommandEncoder()!; e.setComputePipelineState(p); e.setBytes(&g, length: MemoryLayout<G>.stride, index: 0); for (b, i) in bs { e.setBuffer(b, offset: 0, index: i) }
  e.dispatchThreads(MTLSize(width: Int(g.w), height: Int(g.h), depth: 1), threadsPerThreadgroup: MTLSize(width: 16, height: 8, depth: 1)); e.endEncoding(); c.commit(); c.waitUntilCompleted(); if let x = c.error { print(x); exit(2) } }
func png(_ px: [UInt8], _ w: Int, _ h: Int, _ path: String, alpha: Bool) {
  let im = CGImage(width: w, height: h, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: w*4, space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGBitmapInfo(rawValue: (alpha ? CGImageAlphaInfo.last : .noneSkipLast).rawValue), provider: CGDataProvider(data: Data(px) as CFData)!, decode: nil, shouldInterpolate: false, intent: .defaultIntent)!
  let d = CGImageDestinationCreateWithURL(URL(fileURLWithPath: path) as CFURL, UTType.png.identifier as CFString, 1, nil)!; CGImageDestinationAddImage(d, im, nil); CGImageDestinationFinalize(d) }
let EXPO = Float(ProcessInfo.processInfo.environment["EXPO"] ?? "1")!
// denoise, tone and gamma are those of the amplifier (grade.metal)
func grade(_ r: Raw, _ den: Float) -> [UInt8] { let n = r.w*r.h, g0 = G(w: UInt32(r.w), h: UInt32(r.h), ka: 1.35, ke: 1, bloom: 1, exposure: EXPO, pass: 0, r: den), A = nb(n), E = nb(n)
  run(dn, g0, [(r.buf[0],1),(r.buf[2],2),(A,3)]); run(dn, g0, [(r.buf[1],1),(r.buf[2],2),(E,3)]); var glow: [MTLBuffer] = []
  for rad in [Float(5),18,70] { var g = g0; g.r = rad*0.45; let t = nb(n), o = nb(n); run(bl, g, [(E,1),(t,3)]); g.pass = 1; run(bl, g, [(t,1),(o,3)]); glow.append(o) }
  let o = dev.makeBuffer(length: n*4, options: .storageModeShared)!; run(cp, g0, [(A,1),(E,2),(o,3),(glow[0],4),(glow[1],5),(glow[2],6)])
  return Array(UnsafeBufferPointer(start: o.contents().bindMemory(to: UInt8.self, capacity: n*4), count: n*4)) }
if MODE == "cab" { let r = half(load(a[2])); let px = grade(r, 0.10); png(px, r.w, r.h, a[3]+".png", alpha: false)
  var o = Data("P6\n\(r.w) \(r.h)\n255\n".utf8); var b = [UInt8](repeating: 0, count: r.w*r.h*3); for i in 0..<r.w*r.h { b[3*i] = px[4*i]; b[3*i+1] = px[4*i+1]; b[3*i+2] = px[4*i+2] }; o.append(contentsOf: b); try! o.write(to: URL(fileURLWithPath: a[3]+".ppm"))
} else if MODE == "mic" { let r = half(load(a[2])), n = r.w*r.h, p = P(r.buf[0]), x = P(r.buf[2]), al = (0..<n).map { p[$0].w }; for i in 0..<n where al[i] > 0 { p[i] /= al[i]; x[i] /= al[i] }
  var px = grade(r, 0.10); for i in 0..<n { px[4*i+3] = UInt8((min(1, al[i])*255).rounded()); if al[i] <= 0.002 { for c in 0..<4 { px[4*i+c] = 0 } } }; png(px, r.w, r.h, a[3], alpha: true)
} else { let s = half(half(load(a[2]))), k = half(half(load(a[3]))), n = s.w*s.h, g = G(w: UInt32(s.w), h: UInt32(s.h), ka: 1, ke: 1, bloom: 1, exposure: 1, pass: 0, r: 1.2)
  func soft(_ r: Raw) -> UnsafeMutablePointer<F4> { var g = g; let t = nb(n), o = nb(n); run(bl, g, [(r.buf[0],1),(t,3)]); g.pass = 1; run(bl, g, [(t,1),(o,3)]); return P(o) }
  let x = soft(s), y = soft(k); var px = [UInt8](repeating: 0, count: n*4)
  for j in 0..<s.h { for i in 0..<s.w { let m = j*s.w+i, l = (x[m].x+x[m].y+x[m].z)/max(y[m].x+y[m].y+y[m].z, 1e-4), f = min(1, Float(min(min(i, j), min(s.w-1-i, s.h-1-j)))/12); px[4*m+3] = UInt8(max(0, min(1, (1-pow(max(l, 0), 0.62))*f))*255) } }; png(px, s.w, s.h, a[4], alpha: true) }
