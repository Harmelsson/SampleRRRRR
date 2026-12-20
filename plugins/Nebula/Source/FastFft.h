#pragma once
// Nebula — a small, fast inverse complex FFT (written for Nebula v0.2).
//
// Why: v0.1 spent ~60 % of its engine time inside juce::dsp::FFT, whose built-in fallback (what JUCE uses on Windows
// unless Intel IPP is linked) is generic scalar code. Marc: "two instances push FL to ~15 %".
//
// How: radix-2, decimation in time, data in two separate arrays (re[], im[]) so every butterfly stage from the
// third on is a straight run of 4-wide SSE operations (x64 always has SSE2; other CPUs get the same loop in plain
// C++). The input is written straight into bit-reversed slots (put), so there is no separate permutation pass.
// The first two stages are done together as one radix-4 pass. Not scaled: the result is n times the true inverse
// (callers fold 1/n into their window gain). Tested against juce::dsp::FFT in the tests (error ~1e-6).
#include <cmath>
#include <vector>
#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
 #include <emmintrin.h>
 #define NEBULA_FFT_SSE 1
#else
 #define NEBULA_FFT_SSE 0
#endif

namespace nebula
{
class InverseFft
{
public:
    explicit InverseFft (int order) : n (1 << order), logN (order)
    {
        re.assign ((size_t) n, 0.0f);
        im.assign ((size_t) n, 0.0f);
        rev.assign ((size_t) n, 0);
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < logN; ++b) r |= ((i >> b) & 1) << (logN - 1 - b);
            rev[(size_t) i] = r;
        }
        // stage with half-size m uses twiddles exp(+i pi j / m), j < m, stored at [m, 2m)
        twr.assign ((size_t) (2 * n), 0.0f);
        twi.assign ((size_t) (2 * n), 0.0f);
        for (int m = 1; m < n; m <<= 1)
            for (int j = 0; j < m; ++j)
            {
                const double a = 3.141592653589793 * (double) j / (double) m;
                twr[(size_t) (m + j)] = (float) std::cos (a);
                twi[(size_t) (m + j)] = (float) std::sin (a);
            }
    }

    int size() const { return n; }
    /// Spectrum bin k (0..n-1).
    void put (int k, float r, float i)
    {
        const int p = rev[(size_t) k];
        re[(size_t) p] = r;
        im[(size_t) p] = i;
    }
    /// Runs the transform in place; afterwards real() / imag() hold the time signal (natural order, n x scaled).
    void run()
    {
        float* R = re.data();
        float* I = im.data();
        // stages 1 + 2 as one radix-4 pass (inverse: the second stage's odd twiddle is +i)
        for (int k = 0; k < n; k += 4)
        {
            const float ar = R[k] + R[k + 1], ai = I[k] + I[k + 1];
            const float br = R[k] - R[k + 1], bi = I[k] - I[k + 1];
            const float cr = R[k + 2] + R[k + 3], ci = I[k + 2] + I[k + 3];
            const float dr = R[k + 2] - R[k + 3], di = I[k + 2] - I[k + 3];
            // second stage: (a, c) with twiddle 1, (b, d) with twiddle +i: i * d = (-di, dr)
            R[k] = ar + cr;     I[k] = ai + ci;
            R[k + 2] = ar - cr; I[k + 2] = ai - ci;
            R[k + 1] = br - di; I[k + 1] = bi + dr;
            R[k + 3] = br + di; I[k + 3] = bi - dr;
        }
        for (int m = 4; m < n; m <<= 1)
        {
            const float* wr = twr.data() + m;
            const float* wi = twi.data() + m;
            for (int k = 0; k < n; k += 2 * m)
            {
                float* ar = R + k;
                float* ai = I + k;
                float* br = R + k + m;
                float* bi = I + k + m;
#if NEBULA_FFT_SSE
                for (int j = 0; j < m; j += 4)
                {
                    const __m128 xr = _mm_loadu_ps (br + j), xi = _mm_loadu_ps (bi + j);
                    const __m128 c = _mm_loadu_ps (wr + j), d = _mm_loadu_ps (wi + j);
                    const __m128 tr = _mm_sub_ps (_mm_mul_ps (xr, c), _mm_mul_ps (xi, d));
                    const __m128 ti = _mm_add_ps (_mm_mul_ps (xr, d), _mm_mul_ps (xi, c));
                    const __m128 yr = _mm_loadu_ps (ar + j), yi = _mm_loadu_ps (ai + j);
                    _mm_storeu_ps (ar + j, _mm_add_ps (yr, tr));
                    _mm_storeu_ps (ai + j, _mm_add_ps (yi, ti));
                    _mm_storeu_ps (br + j, _mm_sub_ps (yr, tr));
                    _mm_storeu_ps (bi + j, _mm_sub_ps (yi, ti));
                }
#else
                for (int j = 0; j < m; ++j)
                {
                    const float tr = br[j] * wr[j] - bi[j] * wi[j], ti = br[j] * wi[j] + bi[j] * wr[j];
                    const float yr = ar[j], yi = ai[j];
                    ar[j] = yr + tr; ai[j] = yi + ti;
                    br[j] = yr - tr; bi[j] = yi - ti;
                }
#endif
            }
        }
    }
    const float* real() const { return re.data(); }
    const float* imag() const { return im.data(); }

private:
    int n, logN;
    std::vector<float> re, im, twr, twi;
    std::vector<int> rev;
};
} // namespace nebula
