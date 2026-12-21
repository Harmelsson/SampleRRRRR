// Video encoding on Linux / macOS through the `ffmpeg` command-line tool (see VideoEncoder.h).
// Used by the agent's headless tests and demo renders; the product itself targets Windows (VideoEncoderWin.cpp).
// Video goes through a pipe as raw RGBA; audio collects in a temp file and is muxed in at the end.
#if ! defined(_WIN32)
 #include <juce_core/juce_core.h>
 #include <cstdio>
 #include "VideoEncoder.h"

namespace maya
{
namespace
{
class FfmpegEncoder : public VideoEncoder
{
public:
    ~FfmpegEncoder() override
    {
        if (pipe != nullptr) pclose (pipe);
        videoTmp.deleteFile();
        audioTmp.deleteFile();
    }

    bool open (const EncoderSettings& s, std::string& error) override
    {
        settings = s;
        const juce::File out (juce::String::fromUTF8 (s.path.c_str()));
        videoTmp = out.getSiblingFile (out.getFileNameWithoutExtension() + ".video-tmp.mp4");
        audioTmp = out.getSiblingFile (out.getFileNameWithoutExtension() + ".audio-tmp.raw");
        const juce::String cmd = "ffmpeg -v error -y -f rawvideo -pix_fmt rgba -s " + juce::String (s.width) + "x" + juce::String (s.height)
                               + " -r " + juce::String (s.fps) + " -i - -an -c:v libx264 -pix_fmt yuv420p -b:v " + juce::String (s.videoBitrate)
                               + " " + videoTmp.getFullPathName().quoted();
        pipe = popen (cmd.toRawUTF8(), "w");
        if (pipe == nullptr) { error = "ffmpeg not found"; return false; }
        if (s.audio)
        {
            audio = audioTmp.createOutputStream();
            if (audio == nullptr) { error = "can't write next to the video"; return false; }
        }
        return true;
    }

    bool addFrame (const uint8_t* rgba) override
    {
        const size_t n = (size_t) settings.width * (size_t) settings.height * 4;
        return pipe != nullptr && std::fwrite (rgba, 1, n, pipe) == n;
    }

    bool addAudio (const int16_t* data, int numFrames) override
    {
        return audio != nullptr && audio->write (data, (size_t) numFrames * 4);
    }

    bool finish (std::string& error) override
    {
        if (pipe == nullptr) { error = "not open"; return false; }
        const int rc = pclose (pipe);
        pipe = nullptr;
        if (rc != 0) { error = "ffmpeg failed to encode"; return false; }
        const juce::File out (juce::String::fromUTF8 (settings.path.c_str()));
        if (audio != nullptr)
        {
            audio.reset();
            juce::ChildProcess mux;
            if (! mux.start (juce::StringArray { "ffmpeg", "-v", "error", "-y", "-i", videoTmp.getFullPathName(),
                                                 "-f", "s16le", "-ar", juce::String (settings.sampleRate), "-ac", "2", "-i", audioTmp.getFullPathName(),
                                                 "-c:v", "copy", "-c:a", "aac", "-b:a", "192k", out.getFullPathName() }))
            { error = "ffmpeg not found"; return false; }
            mux.waitForProcessToFinish (600000);
            if (mux.getExitCode() != 0) { error = "ffmpeg failed to add the audio"; return false; }
        }
        else if (! videoTmp.moveFileTo (out))
        {
            error = "can't write the file";
            return false;
        }
        return out.existsAsFile();
    }

private:
    EncoderSettings settings;
    std::FILE* pipe = nullptr;
    juce::File videoTmp, audioTmp;
    std::unique_ptr<juce::FileOutputStream> audio;
};
} // namespace

std::unique_ptr<VideoEncoder> createVideoEncoder() { return std::make_unique<FfmpegEncoder>(); }
} // namespace maya
#endif
