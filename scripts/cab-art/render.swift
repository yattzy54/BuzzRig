// render <out.bin> <samples> <scale> <x> <y> <w> <h> <originX> <originY> NAME=VALUE...   region in px at 100 %; origin: where world (0,0,0) stands
import Metal
import Foundation
let a = CommandLine.arguments, OUT = a[1], SPP = Int(a[2])!, SC = Float(a[3])!, R = a[4...9].map { Float($0)! }
var d = ["CAB": "0", "PAIR": "0", "CLOTH": "0", "MIC": "-1", "SHADOW": "0", "DIST": "0.", "KEY": "1.15"]
for s in a[10...] { let k = s.split(separator: "="); d[String(k[0])] = String(k[1]) }
let defs = d.sorted { $0.key < $1.key }.map { "#define \($0.key) \($0.value)\n" }.joined()
let dev = MTLCreateSystemDefaultDevice()!, q = dev.makeCommandQueue()!, opt = MTLCompileOptions(); opt.mathMode = .fast
let lib: MTLLibrary
do { lib = try dev.makeLibrary(source: defs + String(contentsOfFile: "scene.metal", encoding: .utf8), options: opt) } catch { print(error); exit(1) }
let ps = try! dev.makeComputePipelineState(function: lib.makeFunction(name: "pt")!)
let W = Int(R[2]*SC), H = Int(R[3]*SC), N = W*H
struct U { var frame: UInt32, w: UInt32, h: UInt32, pad: UInt32 = 0, x0: Float, y0: Float, px: Float, ox: Float, oy: Float, row: UInt32 }
let bufs = (0..<3).map { _ in dev.makeBuffer(length: N*16, options: .storageModeShared)! }; for b in bufs { memset(b.contents(), 0, N*16) }
let t0 = Date()
for f in 0..<SPP { let cb = q.makeCommandBuffer()!; var y = 0
  while y < H { let e = cb.makeComputeCommandEncoder()!, n = min(160, H-y); var u = U(frame: UInt32(f), w: UInt32(W), h: UInt32(H), x0: R[0], y0: R[1], px: 1/SC, ox: R[4], oy: R[5], row: UInt32(y))
    e.setComputePipelineState(ps); e.setBytes(&u, length: MemoryLayout<U>.stride, index: 0); for i in 0..<3 { e.setBuffer(bufs[i], offset: 0, index: 2+i) }
    e.dispatchThreads(MTLSize(width: W, height: n, depth: 1), threadsPerThreadgroup: MTLSize(width: 16, height: 8, depth: 1)); e.endEncoding(); y += n }
  cb.commit(); cb.waitUntilCompleted(); if let er = cb.error { print(er); exit(2) } }
print("\(OUT.split(separator: "/").last!) \(W)x\(H), \(SPP) samples, \(String(format: "%.1f", Date().timeIntervalSince(t0))) s")
FileManager.default.createFile(atPath: OUT, contents: nil); let fh = FileHandle(forWritingAtPath: OUT)!
var hdr: [Int32] = [Int32(W), Int32(H), Int32(SPP), 0]; fh.write(Data(bytes: &hdr, count: 16)); for b in bufs { fh.write(Data(bytesNoCopy: b.contents(), count: N*16, deallocator: .none)) }
