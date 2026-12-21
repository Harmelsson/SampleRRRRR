// Windows video encoding with Media Foundation's Sink Writer (see VideoEncoder.h). Only compiled on Windows.
// H.264 (NV12 in) + AAC (16-bit PCM in), .mp4. Everything runs on the exporter's encoder thread, which
// owns COM / Media Foundation for the lifetime of this object.
#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mfapi.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
 #include <mferror.h>
 #include <codecapi.h>
 #pragma comment(lib, "mfplat.lib")
 #pragma comment(lib, "mfreadwrite.lib")
 #pragma comment(lib, "mfuuid.lib")
 #pragma comment(lib, "ole32.lib")
 #include <algorithm>
 #include <cstring>
 #include <vector>
 #include "VideoEncoder.h"

namespace maya
{
namespace
{
template <typename T> void safeRelease (T*& p) { if (p != nullptr) { p->Release(); p = nullptr; } }

std::wstring widen (const std::string& s)
{
    const int n = MultiByteToWideChar (CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w ((size_t) std::max (0, n), L'\0');
    if (n > 0) MultiByteToWideChar (CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    if (! w.empty() && w.back() == L'\0') w.pop_back();
    return w;
}

class MfEncoder : public VideoEncoder
{
public:
    ~MfEncoder() override
    {
        safeRelease (writer);
        if (mf) MFShutdown();
        if (comInit) CoUninitialize();
    }

    bool open (const EncoderSettings& s, std::string& error) override
    {
        settings = s;
        const HRESULT co = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
        comInit = SUCCEEDED (co);
        mf = SUCCEEDED (MFStartup (MF_VERSION, MFSTARTUP_NOSOCKET));
        if (! mf) { error = "Media Foundation is not available on this Windows"; return false; }
        // The graphics card's encoder first (fast); some refuse odd sizes (1080x1350...) or formats:
        // then Windows' own software encoder, which takes everything.
        if (openWith (s, true, error))
            return true;
        safeRelease (writer);
        DeleteFileW (widen (s.path).c_str());
        return openWith (s, false, error);
    }

    bool openWith (const EncoderSettings& s, bool hardware, std::string& error)
    {
        IMFAttributes* attr = nullptr;
        HRESULT hr = MFCreateAttributes (&attr, 2);
        if (SUCCEEDED (hr)) attr->SetUINT32 (MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, hardware ? TRUE : FALSE);
        if (SUCCEEDED (hr)) attr->SetUINT32 (MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);         // we feed as fast as we render
        if (SUCCEEDED (hr)) hr = MFCreateSinkWriterFromURL (widen (s.path).c_str(), nullptr, attr, &writer);
        safeRelease (attr);
        if (FAILED (hr)) { error = "can't create the video file (folder writable? file open elsewhere?)"; return false; }

        // ---- video: H.264 out, NV12 in ----
        IMFMediaType* out = nullptr;
        IMFMediaType* in = nullptr;
        hr = MFCreateMediaType (&out);
        if (SUCCEEDED (hr)) hr = out->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Video);
        if (SUCCEEDED (hr)) hr = out->SetGUID (MF_MT_SUBTYPE, MFVideoFormat_H264);
        if (SUCCEEDED (hr)) hr = out->SetUINT32 (MF_MT_AVG_BITRATE, (UINT32) s.videoBitrate);
        if (SUCCEEDED (hr)) hr = out->SetUINT32 (MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        if (SUCCEEDED (hr)) out->SetUINT32 (MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);   // sharper at the same size
        if (SUCCEEDED (hr)) hr = MFSetAttributeSize (out, MF_MT_FRAME_SIZE, (UINT32) s.width, (UINT32) s.height);
        if (SUCCEEDED (hr)) hr = MFSetAttributeRatio (out, MF_MT_FRAME_RATE, (UINT32) s.fps, 1);
        if (SUCCEEDED (hr)) hr = MFSetAttributeRatio (out, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        if (SUCCEEDED (hr)) hr = writer->AddStream (out, &videoStream);
        if (SUCCEEDED (hr)) hr = MFCreateMediaType (&in);
        if (SUCCEEDED (hr)) hr = in->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Video);
        if (SUCCEEDED (hr)) hr = in->SetGUID (MF_MT_SUBTYPE, MFVideoFormat_NV12);
        if (SUCCEEDED (hr)) hr = in->SetUINT32 (MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        if (SUCCEEDED (hr)) hr = MFSetAttributeSize (in, MF_MT_FRAME_SIZE, (UINT32) s.width, (UINT32) s.height);
        if (SUCCEEDED (hr)) hr = MFSetAttributeRatio (in, MF_MT_FRAME_RATE, (UINT32) s.fps, 1);
        if (SUCCEEDED (hr)) hr = MFSetAttributeRatio (in, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        if (SUCCEEDED (hr)) in->SetUINT32 (MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
        if (SUCCEEDED (hr)) in->SetUINT32 (MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
        if (SUCCEEDED (hr)) hr = writer->SetInputMediaType (videoStream, in, nullptr);
        safeRelease (out);
        safeRelease (in);
        if (FAILED (hr)) { error = "Windows' H.264 encoder refused this size / frame rate"; return false; }

        // ---- audio: AAC out, 16-bit PCM in ----
        if (s.audio)
        {
            hr = MFCreateMediaType (&out);
            if (SUCCEEDED (hr)) hr = out->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            if (SUCCEEDED (hr)) hr = out->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_AAC);
            if (SUCCEEDED (hr)) hr = out->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            if (SUCCEEDED (hr)) hr = out->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, (UINT32) s.sampleRate);
            if (SUCCEEDED (hr)) hr = out->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, 2);
            if (SUCCEEDED (hr)) hr = out->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);   // 192 kbit/s
            if (SUCCEEDED (hr)) hr = writer->AddStream (out, &audioStream);
            if (SUCCEEDED (hr)) hr = MFCreateMediaType (&in);
            if (SUCCEEDED (hr)) hr = in->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            if (SUCCEEDED (hr)) hr = in->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_PCM);
            if (SUCCEEDED (hr)) hr = in->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            if (SUCCEEDED (hr)) hr = in->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, (UINT32) s.sampleRate);
            if (SUCCEEDED (hr)) hr = in->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, 2);
            if (SUCCEEDED (hr)) hr = in->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
            if (SUCCEEDED (hr)) hr = in->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, (UINT32) s.sampleRate * 4);
            if (SUCCEEDED (hr)) hr = writer->SetInputMediaType (audioStream, in, nullptr);
            safeRelease (out);
            safeRelease (in);
            if (FAILED (hr)) { error = "Windows' AAC encoder refused the audio format"; return false; }
        }

        hr = writer->BeginWriting();
        if (FAILED (hr)) { error = "can't start writing the video"; return false; }
        nv12.resize ((size_t) s.width * (size_t) s.height * 3 / 2);
        return true;
    }

    bool addFrame (const uint8_t* rgba) override
    {
        if (writer == nullptr) return false;
        rgbaToNV12 (rgba, settings.width, settings.height, nv12.data());
        const LONGLONG t0 = (LONGLONG) (frames * 10000000LL / settings.fps);
        const LONGLONG t1 = (LONGLONG) ((frames + 1) * 10000000LL / settings.fps);
        ++frames;
        return write (videoStream, nv12.data(), (DWORD) nv12.size(), t0, t1 - t0);
    }

    bool addAudio (const int16_t* data, int numFrames) override
    {
        if (writer == nullptr || ! settings.audio || numFrames <= 0) return false;
        const LONGLONG t0 = (LONGLONG) (audioFrames * 10000000LL / settings.sampleRate);
        audioFrames += numFrames;
        const LONGLONG t1 = (LONGLONG) (audioFrames * 10000000LL / settings.sampleRate);
        return write (audioStream, reinterpret_cast<const uint8_t*> (data), (DWORD) numFrames * 4, t0, t1 - t0);
    }

    bool finish (std::string& error) override
    {
        if (writer == nullptr) { error = "not open"; return false; }
        const HRESULT hr = writer->Finalize();
        safeRelease (writer);
        if (FAILED (hr)) { error = "Windows could not finish the video file"; return false; }
        return true;
    }

private:
    bool write (DWORD stream, const uint8_t* bytes, DWORD size, LONGLONG time, LONGLONG duration)
    {
        IMFMediaBuffer* buf = nullptr;
        IMFSample* sample = nullptr;
        BYTE* dst = nullptr;
        HRESULT hr = MFCreateMemoryBuffer (size, &buf);
        if (SUCCEEDED (hr)) hr = buf->Lock (&dst, nullptr, nullptr);
        if (SUCCEEDED (hr))
        {
            std::memcpy (dst, bytes, size);
            buf->Unlock();
        }
        if (SUCCEEDED (hr)) hr = buf->SetCurrentLength (size);
        if (SUCCEEDED (hr)) hr = MFCreateSample (&sample);
        if (SUCCEEDED (hr)) hr = sample->AddBuffer (buf);
        if (SUCCEEDED (hr)) hr = sample->SetSampleTime (time);
        if (SUCCEEDED (hr)) hr = sample->SetSampleDuration (duration);
        if (SUCCEEDED (hr)) hr = writer->WriteSample (stream, sample);
        safeRelease (sample);
        safeRelease (buf);
        return SUCCEEDED (hr);
    }

    EncoderSettings settings;
    bool comInit = false, mf = false;
    IMFSinkWriter* writer = nullptr;
    DWORD videoStream = 0, audioStream = 0;
    long long frames = 0, audioFrames = 0;
    std::vector<uint8_t> nv12;
};
} // namespace

std::unique_ptr<VideoEncoder> createVideoEncoder() { return std::make_unique<MfEncoder>(); }
} // namespace maya
#endif
