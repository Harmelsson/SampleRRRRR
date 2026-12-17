// Windows video decoding with Media Foundation (see VideoDecoder.h). Only compiled on Windows.
#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mfapi.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
 #include <mferror.h>
 #pragma comment(lib, "mfplat.lib")
 #pragma comment(lib, "mfreadwrite.lib")
 #pragma comment(lib, "mfuuid.lib")
 #pragma comment(lib, "ole32.lib")
 #include <algorithm>
 #include <cmath>
 #include "VideoDecoder.h"

namespace maya
{
namespace
{
// Defined here (same values as mfreadwrite.h / mfapi.h) so the code doesn't depend on the SDK's WINVER
// switches. An attribute a Windows version doesn't know is simply ignored.
// MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING (Windows 8+): the newer converter (correct row order,
// hardware-capable). The old MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING is only the fallback.
const GUID kAdvancedVideoProcessing = { 0x0f81da2c, 0xb537, 0x4672, { 0xa8, 0xb2, 0xa6, 0x81, 0xb1, 0x73, 0x07, 0xa3 } };

template <typename T> void safeRelease (T*& p) { if (p != nullptr) { p->Release(); p = nullptr; } }

std::wstring widen (const std::string& s)
{
    const int n = MultiByteToWideChar (CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w ((size_t) std::max (0, n), L'\0');
    if (n > 0) MultiByteToWideChar (CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    if (! w.empty() && w.back() == L'\0') w.pop_back();
    return w;
}

struct ComScope
{
    bool doUninit = false, mf = false;
    ComScope()
    {
        const HRESULT hr = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
        doUninit = SUCCEEDED (hr); // S_OK or S_FALSE; RPC_E_CHANGED_MODE = someone else owns COM here: fine, don't uninit
        mf = SUCCEEDED (MFStartup (MF_VERSION, MFSTARTUP_NOSOCKET));
    }
    ~ComScope()
    {
        if (mf) MFShutdown();
        if (doUninit) CoUninitialize();
    }
};
} // namespace

bool decodeVideo (const std::string& utf8Path, int maxSide, size_t byteBudget,
                  std::atomic<bool>& cancel, std::atomic<float>& progress, DecodedVideo& out)
{
    out = {};
    progress = 0.0f;
    ComScope com;
    if (! com.mf) { out.error = "Media Foundation is not available on this Windows"; return false; }

    IMFAttributes* attr = nullptr;
    IMFSourceReader* reader = nullptr;
    IMFMediaType* want = nullptr;
    IMFMediaType* cur = nullptr;
    auto cleanup = [&] { safeRelease (cur); safeRelease (want); safeRelease (reader); safeRelease (attr); };

    // Open with the advanced converter first; if that can't give RGB32, reopen with the old one.
    HRESULT hr = E_FAIL;
    for (int attempt = 0; attempt < 2 && FAILED (hr); ++attempt)
    {
        cleanup();
        hr = MFCreateAttributes (&attr, 1);
        if (SUCCEEDED (hr)) hr = attr->SetUINT32 (attempt == 0 ? kAdvancedVideoProcessing : MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
        if (SUCCEEDED (hr)) hr = MFCreateSourceReaderFromURL (widen (utf8Path).c_str(), attr, &reader);
        if (FAILED (hr)) { if (attempt == 0) continue; out.error = "can't open this file (format / codec not supported by Windows)"; cleanup(); return false; }

        reader->SetStreamSelection ((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
        reader->SetStreamSelection ((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);
        hr = MFCreateMediaType (&want);
        if (SUCCEEDED (hr)) hr = want->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Video);
        if (SUCCEEDED (hr)) hr = want->SetGUID (MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        if (SUCCEEDED (hr)) hr = reader->SetCurrentMediaType ((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, want);
    }
    if (FAILED (hr)) { out.error = "no video stream Windows can decode"; cleanup(); return false; }

    UINT32 w = 0, h = 0, num = 0, den = 0;
    LONG typeStride = 0;   // the output type's row stride: NEGATIVE = rows stored bottom-up (old converter)
    auto readType = [&]
    {
        safeRelease (cur);
        if (FAILED (reader->GetCurrentMediaType ((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur))) return false;
        if (FAILED (MFGetAttributeSize (cur, MF_MT_FRAME_SIZE, &w, &h)) || w == 0 || h == 0) return false;
        if (FAILED (MFGetAttributeRatio (cur, MF_MT_FRAME_RATE, &num, &den)) || den == 0) { num = 30; den = 1; }
        UINT32 st = 0;
        if (SUCCEEDED (cur->GetUINT32 (MF_MT_DEFAULT_STRIDE, &st)))
            typeStride = (LONG) (INT32) st;   // stored as UINT32, meant as signed
        else
        {
            typeStride = (LONG) (w * 4);
            MFGetStrideForBitmapInfoHeader (MFVideoFormat_RGB32.Data1, w, &typeStride);
        }
        return true;
    };
    if (! readType()) { out.error = "can't read the video size"; cleanup(); return false; }

    double durationSec = 0.0;
    {
        PROPVARIANT var;
        PropVariantInit (&var);
        if (SUCCEEDED (reader->GetPresentationAttribute ((DWORD) MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &var)))
            durationSec = (double) var.uhVal.QuadPart / 1.0e7;
        PropVariantClear (&var);
    }

    // Output size + how many frames fit into the memory budget.
    const double s = std::min (1.0, (double) maxSide / (double) std::max (w, h));
    const int ow = std::max (2, (int) std::lround (w * s)), oh = std::max (2, (int) std::lround (h * s));
    const double nativeFps = (double) num / (double) den;
    const size_t frameBytes = (size_t) ow * (size_t) oh * 3;
    const size_t maxFrames = std::max<size_t> (1, byteBudget / frameBytes);
    double keepFps = nativeFps;
    if (durationSec > 0.0 && durationSec * nativeFps > (double) maxFrames)
        keepFps = (double) maxFrames / durationSec;
    out.width = ow;
    out.height = oh;
    out.fps = keepFps;

    double nextKeep = 0.0;
    while (! cancel.load())
    {
        DWORD stream = 0, flags = 0;
        LONGLONG ts = 0;
        IMFSample* sample = nullptr;
        hr = reader->ReadSample ((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &stream, &flags, &ts, &sample);
        if (FAILED (hr)) { safeRelease (sample); break; }
        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) { safeRelease (sample); break; }
        if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0 && ! readType()) { safeRelease (sample); break; }
        if (sample == nullptr) continue;
        const double t = (double) ts / 1.0e7;
        if (t + 0.5 / nativeFps >= nextKeep && out.frames.size() < maxFrames)
        {
            nextKeep += 1.0 / keepFps;
            IMFMediaBuffer* buf = nullptr;
            if (SUCCEEDED (sample->ConvertToContiguousBuffer (&buf)))
            {
                // Prefer the 2D interface: it gives the real row pitch (and its sign = bottom-up rows).
                IMF2DBuffer* buf2d = nullptr;
                BYTE* scan0 = nullptr;
                LONG pitch = 0;
                BYTE* data = nullptr;
                DWORD maxLen = 0, curLen = 0;
                std::vector<uint8_t> frame (frameBytes);
                bool ok = false;
                if (SUCCEEDED (buf->QueryInterface (IID_PPV_ARGS (&buf2d))) && SUCCEEDED (buf2d->Lock2D (&scan0, &pitch)))
                {
                    shrinkToRGB (scan0, (int) w, (int) h, pitch, 2, 1, 0, ow, oh, frame.data()); // BGRA
                    buf2d->Unlock2D();
                    ok = true;
                }
                else if (SUCCEEDED (buf->Lock (&data, &maxLen, &curLen)))
                {
                    // A plain buffer has no pitch of its own: the media type's stride says which way the rows
                    // go (until v0.4.1 this assumed top-down, and the old converter's bottom-up frames came out
                    // upside down).
                    const LONG stride = typeStride != 0 ? typeStride : (LONG) (w * 4);
                    const BYTE* first = stride < 0 ? data + (size_t) (-stride) * (h - 1) : data;
                    if (curLen >= (DWORD) (std::abs (stride) * (LONG) h))
                    {
                        shrinkToRGB (first, (int) w, (int) h, stride, 2, 1, 0, ow, oh, frame.data());
                        ok = true;
                    }
                    buf->Unlock();
                }
                safeRelease (buf2d);
                safeRelease (buf);
                if (ok) out.frames.push_back (std::move (frame));
            }
        }
        safeRelease (sample);
        if (durationSec > 0.0) progress = (float) std::min (1.0, t / durationSec);
    }
    cleanup();
    progress = 1.0f;
    if (out.frames.empty()) { if (out.error.empty()) out.error = "no frames could be decoded"; return false; }
    if (durationSec <= 0.0) out.fps = std::min (out.fps, nativeFps);
    return ! cancel.load();
}
} // namespace maya
#endif
