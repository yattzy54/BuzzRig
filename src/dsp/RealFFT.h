#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

#if defined(__APPLE__)
#include <Accelerate/Accelerate.h>
#endif

namespace polypitch {

/**
 * High-performance Real-to-Complex / Complex-to-Real FFT.
 * Uses Apple Accelerate (vDSP SIMD) on macOS for maximum performance,
 * with a clean radix-2 Cooley-Tukey fallback for portability.
 *
 * Scaling convention (exact DFT):
 *   Forward: X[k] = sum_{n=0}^{N-1} x[n] * exp(-j * 2*pi*k*n / N), k = 0..N/2
 *   Inverse: x[n] = (1/N) * sum_{k=0}^{N-1} X[k] * exp(+j * 2*pi*k*n / N)
 *
 * Round-trip inverse(forward(x)) == x exactly (within float precision).
 */
class RealFFT {
public:
    RealFFT() = default;
    explicit RealFFT(int fftSize) { resize(fftSize); }

    ~RealFFT() { releaseSetup(); }

    RealFFT(const RealFFT&) = delete;
    RealFFT& operator=(const RealFFT&) = delete;

    void resize(int fftSize) {
        if (fftSize == size_ && fftSize > 0)
            return;

        releaseSetup();
        size_ = fftSize;
        halfSize_ = fftSize / 2;
        log2N_ = 0;
        for (int n = fftSize; n > 1; n >>= 1)
            ++log2N_;

#if defined(__APPLE__)
        setup_ = vDSP_create_fftsetup(static_cast<vDSP_Length>(log2N_), kFFTRadix2);
        splitReal_.allocate(static_cast<size_t>(halfSize_));
        splitImag_.allocate(static_cast<size_t>(halfSize_));
        splitBuf_.realp = splitReal_.data();
        splitBuf_.imagp = splitImag_.data();
#else
        complexBuf_.assign(static_cast<size_t>(size_), {0.0f, 0.0f});
        twiddles_.resize(static_cast<size_t>(halfSize_));
        constexpr double twoPi = 6.283185307179586476925286766559;
        for (int k = 0; k < halfSize_; ++k) {
            double angle = -twoPi * static_cast<double>(k) / static_cast<double>(size_);
            twiddles_[static_cast<size_t>(k)] = {
                static_cast<float>(std::cos(angle)),
                static_cast<float>(std::sin(angle))
            };
        }
#endif
    }

    int size() const noexcept { return size_; }
    int numBins() const noexcept { return halfSize_ + 1; }

    /**
     * Forward real FFT.
     * @param timeIn  N real samples
     * @param reOut   N/2 + 1 real parts (k = 0..N/2)
     * @param imOut   N/2 + 1 imag parts (k = 0..N/2; imOut[0] = imOut[N/2] = 0)
     */
    void forward(const float* timeIn, float* reOut, float* imOut) noexcept {
#if defined(__APPLE__)
        // Pack real input into split complex (even -> realp, odd -> imagp)
        vDSP_ctoz(reinterpret_cast<const DSPComplex*>(timeIn), 2, &splitBuf_, 1,
                  static_cast<vDSP_Length>(halfSize_));

        vDSP_fft_zrip(setup_, &splitBuf_, 1, static_cast<vDSP_Length>(log2N_), kFFTDirection_Forward);

        // vDSP_fft_zrip scales forward by 2.0f; multiply by 0.5f for exact DFT.
        const float half = 0.5f;
        vDSP_vsmul(splitBuf_.realp, 1, &half, reOut, 1, static_cast<vDSP_Length>(halfSize_));
        vDSP_vsmul(splitBuf_.imagp, 1, &half, imOut, 1, static_cast<vDSP_Length>(halfSize_));

        // Unpack DC (bin 0) and Nyquist (bin N/2)
        reOut[halfSize_] = imOut[0];
        imOut[0] = 0.0f;
        imOut[halfSize_] = 0.0f;
#else
        for (int n = 0; n < size_; ++n)
            complexBuf_[static_cast<size_t>(n)] = {timeIn[n], 0.0f};
        fftRadix2(complexBuf_, false);
        for (int k = 0; k <= halfSize_; ++k) {
            reOut[k] = complexBuf_[static_cast<size_t>(k)].real();
            imOut[k] = complexBuf_[static_cast<size_t>(k)].imag();
        }
        imOut[0] = 0.0f;
        imOut[halfSize_] = 0.0f;
#endif
    }

    /**
     * Inverse real FFT.
     * @param reIn    N/2 + 1 real parts
     * @param imIn    N/2 + 1 imag parts
     * @param timeOut N real samples
     */
    void inverse(const float* reIn, const float* imIn, float* timeOut) noexcept {
#if defined(__APPLE__)
        std::copy(reIn, reIn + halfSize_, splitBuf_.realp);
        std::copy(imIn, imIn + halfSize_, splitBuf_.imagp);
        // Pack Nyquist real part into imagp[0]
        splitBuf_.imagp[0] = reIn[halfSize_];

        vDSP_fft_zrip(setup_, &splitBuf_, 1, static_cast<vDSP_Length>(log2N_), kFFTDirection_Inverse);

        vDSP_ztoc(&splitBuf_, 1, reinterpret_cast<DSPComplex*>(timeOut), 2,
                  static_cast<vDSP_Length>(halfSize_));

        // vDSP inverse after 0.5x-scaled forward has factor N -> divide by N.
        const float invN = 1.0f / static_cast<float>(size_);
        vDSP_vsmul(timeOut, 1, &invN, timeOut, 1, static_cast<vDSP_Length>(size_));
#else
        complexBuf_[0] = {reIn[0], 0.0f};
        complexBuf_[static_cast<size_t>(halfSize_)] = {reIn[halfSize_], 0.0f};
        for (int k = 1; k < halfSize_; ++k) {
            complexBuf_[static_cast<size_t>(k)] = {reIn[k], imIn[k]};
            complexBuf_[static_cast<size_t>(size_ - k)] = {reIn[k], -imIn[k]};
        }
        fftRadix2(complexBuf_, true);
        const float invN = 1.0f / static_cast<float>(size_);
        for (int n = 0; n < size_; ++n)
            timeOut[n] = complexBuf_[static_cast<size_t>(n)].real() * invN;
#endif
    }

private:
    void releaseSetup() {
#if defined(__APPLE__)
        if (setup_ != nullptr) {
            vDSP_destroy_fftsetup(setup_);
            setup_ = nullptr;
        }
#endif
    }

#if !defined(__APPLE__)
    void fftRadix2(std::vector<std::complex<float>>& a, bool inverse) const {
        const int n = size_;
        for (int i = 1, j = 0; i < n; ++i) {
            int bit = n >> 1;
            for (; j & bit; bit >>= 1)
                j ^= bit;
            j ^= bit;
            if (i < j)
                std::swap(a[static_cast<size_t>(i)], a[static_cast<size_t>(j)]);
        }
        for (int len = 2; len <= n; len <<= 1) {
            int half = len >> 1;
            int step = n / len;
            for (int i = 0; i < n; i += len) {
                for (int j = 0; j < half; ++j) {
                    auto w = twiddles_[static_cast<size_t>(j * step)];
                    if (inverse)
                        w = std::conj(w);
                    auto u = a[static_cast<size_t>(i + j)];
                    auto v = a[static_cast<size_t>(i + j + half)] * w;
                    a[static_cast<size_t>(i + j)] = u + v;
                    a[static_cast<size_t>(i + j + half)] = u - v;
                }
            }
        }
    }
#endif

    int size_ = 0;
    int halfSize_ = 0;
    int log2N_ = 0;

#if defined(__APPLE__)
    struct AlignedFloatBuffer {
        static constexpr size_t kAlignment = 64;
        float* ptr = nullptr;
        size_t count = 0;

        AlignedFloatBuffer() = default;
        ~AlignedFloatBuffer() { reset(); }

        AlignedFloatBuffer(const AlignedFloatBuffer&) = delete;
        AlignedFloatBuffer& operator=(const AlignedFloatBuffer&) = delete;

        void reset() noexcept {
            if (ptr != nullptr) {
                std::free(ptr);
                ptr = nullptr;
                count = 0;
            }
        }

        void allocate(size_t n) {
            reset();
            if (n == 0)
                return;
            const size_t bytes = n * sizeof(float);
            const size_t padded = (bytes + kAlignment - 1) & ~(kAlignment - 1);
            void* raw = nullptr;
            if (posix_memalign(&raw, kAlignment, padded) != 0 || raw == nullptr)
                throw std::bad_alloc();
            std::memset(raw, 0, padded);
            ptr = static_cast<float*>(raw);
            count = n;
        }

        float* data() noexcept { return ptr; }
        const float* data() const noexcept { return ptr; }
    };

    FFTSetup setup_ = nullptr;
    AlignedFloatBuffer splitReal_;
    AlignedFloatBuffer splitImag_;
    DSPSplitComplex splitBuf_{nullptr, nullptr};
#else
    std::vector<std::complex<float>> complexBuf_;
    std::vector<std::complex<float>> twiddles_;
#endif
};

} // namespace polypitch
