// Traces one amplifier and stores raw light sums. Usage:
//   render <amp 0-3> <samples> <scale> <knobs 0|1> <out.bin> [first row] [rows]     rows in canvas pixels of the stage
// The same tube table is in scene.metal (TB, kp): change both.
import Metal
import Foundation
typealias V3 = SIMD3<Float>
let args = CommandLine.arguments
let AMP = Int(args[1])!, SPP = Int(args[2])!, SC = Int(args[3])!, KNOBS = Int(args[4])!, OUT = args[5]
let geo = try! JSONSerialization.jsonObject(with: Data(contentsOf: URL(fileURLWithPath: "../geometry.json"))) as! [String: Any]
func num(_ path: String) -> Float { var o: Any = geo; for k in path.split(separator: ".") { o = (o as! [String: Any])[String(k)]! }; return (o as! NSNumber).floatValue }
let stageW = Int(num("stage.w")), stageH = Int(num("stage.h")), stageY = num("stage.y")
let ROW0 = args.count > 6 ? Int(args[6])! : 0, ROWS = args.count > 7 ? Int(args[7])! : stageH
func wx(_ x: Float) -> Float { (x - 570) / 100 }
func wy(_ y: Float) -> Float { (400 - y) / 100 }
let bx = num("badge.plate.x"), by = num("badge.plate.y"), bw = num("badge.plate.w"), bh = num("badge.plate.h")
let defs = """
#define AMP \(AMP)
#define KNOBS \(KNOBS)
#define KX0 (\(wx(num("knobs.firstX"))))
#define KS (\(num("knobs.step") / 100))
#define KY (\(wy(num("knobs.y"))))
#define JACKX (\(wx(num("input.x"))))
#define LAMPX (\(wx(num("power.x"))))
#define BADGE V2(\(wx(bx + bw / 2)),\(wy(by + bh / 2)))
#define BADGEH V2(\(bw / 200),\(bh / 200))

"""
struct Light { var a: SIMD4<Float>, b: SIMD4<Float>, c: SIMD4<Float> }
let CH: [V3] = [V3(0.02,0.80,1), V3(0.012,0.20,1), V3(0.40,0.025,1), V3(0.02,0.80,1)], CH2 = V3(0.42,0.02,1)
func neon(_ x: Float) -> V3 { if AMP != 3 { return CH[AMP] }; let t = max(0, min(1, (x + 1.6) / 5.2)); let s = t*t*(3-2*t); return CH[3]*(1-s) + CH2*s }
var Ls: [Light] = []
func add(_ a: V3, _ b: V3, _ r: Float, _ c: V3) { Ls.append(Light(a: SIMD4(a,r), b: SIMD4(b,0), c: SIMD4(c,0))) }
for i in 0..<12 { // edge lighting of the glass sheet, chassis edge, top of the back wall
  let x0 = -4.75 + 9.5*Float(i)/12, x1 = -4.75 + 9.5*Float(i+1)/12, c = neon((x0+x1)/2)
  add(V3(x0,-1.50,-0.12), V3(x1,-1.50,-0.12), 0.03, c*5); add(V3(x0,1.30,-0.16), V3(x1,1.30,-0.16), 0.03, c*8 + V3(2.6,2.6,2.8))
  add(V3(x0,-0.26,-0.42), V3(x1,-0.26,-0.42), 0.03, c*11); add(V3(x0,1.2,-2.6), V3(x1,1.2,-2.6), 0.03, c*8) }
// tubes: x, z, scale, kind (0 slim twin triode, 1 shouldered, 2 directly heated triode, 3 beam tetrode)
let T: [[(Float,Float,Float,Int)]] = [
  [(-1.15,-1.45,1.05,2),(1.15,-1.45,1.05,2)],
  [(-2.85,-1.4,0.98,3),(-1.88,-1.4,0.98,3),(-0.91,-1.4,0.98,3),(0.06,-1.4,0.98,3)],
  [(-2.95,-1.4,0.50,0),(-2.10,-1.4,0.57,0),(-1.15,-1.4,0.65,0),(-0.10,-1.4,0.735,0),(1.08,-1.4,0.825,0),(2.40,-1.4,0.92,0)],
  [(-2.40,-2.0,0.93,1),(-0.80,-2.0,0.93,1),(0.80,-2.0,0.93,1),(2.40,-2.0,0.93,1),(-1.60,-1.0,0.70,1),(0,-1.0,0.70,1),(1.60,-1.0,0.70,1)]]
let KP: [(Float,Float)] = [(0.63,0.29),(0.57,0.22),(0.68,0.20),(0.58,0.29)]
let warm = V3(1,0.30,0.055)
for t in T[AMP] { let k = KP[t.3], s = t.2, y0 = -0.315+(k.0-k.1-0.05)*s, y1 = -0.315+(k.0+k.1+0.05)*s
  add(V3(t.0,y1,t.1), V3(t.0,y1+0.07*s,t.1), 0.03*s, warm*55); add(V3(t.0,y0-0.07*s,t.1), V3(t.0,y0,t.1), 0.03*s, warm*55); add(V3(t.0,y0,t.1), V3(t.0,y1,t.1), 0.027*s, warm*14) }
func len(_ l: Light) -> Float { let d = l.b - l.a; return (d.x*d.x + d.y*d.y + d.z*d.z).squareRoot() }
let pw = Ls.map { len($0) * $0.a.w * ($0.c.x + $0.c.y + $0.c.z) }, sum = pw.reduce(0, +); var acc: Float = 0
for i in Ls.indices { acc += pw[i]/sum; Ls[i].b.w = acc; Ls[i].c.w = pw[i]/sum/len(Ls[i]) }
Ls[Ls.count-1].b.w = 1.0001

let dev = MTLCreateSystemDefaultDevice()!, q = dev.makeCommandQueue()!
let opt = MTLCompileOptions(); opt.mathMode = .fast
let lib: MTLLibrary
do { lib = try dev.makeLibrary(source: defs + String(contentsOfFile: "scene.metal", encoding: .utf8), options: opt) } catch { print(error); exit(1) }
let ps = try! dev.makeComputePipelineState(function: lib.makeFunction(name: "pt")!)
let W = stageW*SC, H = ROWS*SC, N = W*H
struct U { var frame: UInt32, w: UInt32, h: UInt32, nl: UInt32; var y0: Float, px: Float, p0: Float, p1: Float = 0 }
let bufs = (0..<3).map { _ in dev.makeBuffer(length: N*16, options: .storageModeShared)! }
for b in bufs { memset(b.contents(), 0, N*16) }
let lb = dev.makeBuffer(bytes: Ls, length: Ls.count*48, options: .storageModeShared)!
let t0 = Date()
for f in 0..<SPP { let step = 98*SC*(SC > 2 ? 1 : 2)/2; var y = 0; let cb = q.makeCommandBuffer()!
  while y < H { let e = cb.makeComputeCommandEncoder()!; let abs = y + ROW0*SC // seeds follow the whole picture, so a strip has the same noise as the full frame
    var u = U(frame: UInt32(f), w: UInt32(W), h: UInt32(stageH*SC), nl: UInt32(Ls.count), y0: stageY, px: 1/Float(SC), p0: Float(abs))
    e.setComputePipelineState(ps); e.setBytes(&u, length: MemoryLayout<U>.stride, index: 0); e.setBuffer(lb, offset: 0, index: 1)
    for i in 0..<3 { e.setBuffer(bufs[i], offset: 0, index: 2+i) }
    u.p1 = Float(ROW0*SC); e.setBytes(&u, length: MemoryLayout<U>.stride, index: 0)
    e.dispatchThreads(MTLSize(width: W, height: min(step, H-y), depth: 1), threadsPerThreadgroup: MTLSize(width: 16, height: 8, depth: 1)); e.endEncoding(); y += step }
  cb.commit(); cb.waitUntilCompleted(); if let er = cb.error { print(er); exit(2) } }
print("amp \(AMP) knobs \(KNOBS) \(W)x\(H), \(SPP) samples, \(String(format: "%.1f", Date().timeIntervalSince(t0))) s")
FileManager.default.createFile(atPath: OUT, contents: nil); let fh = FileHandle(forWritingAtPath: OUT)!
var hdr: [Int32] = [Int32(W), Int32(H), Int32(SPP), Int32(ROW0*SC)]; fh.write(Data(bytes: &hdr, count: 16))
for b in bufs { fh.write(Data(bytesNoCopy: b.contents(), count: N*16, deallocator: .none)) }
