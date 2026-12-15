#pragma once
// Ivory — tuning: which frequency each MIDI key plays.
//
// Layers, from bottom to top (the processor builds a 128-entry Hz table from these every block,
// so every change is heard live, on held notes too):
//   1. MODE (parameter):  Equal steps  (N steps per period, the reference key plays the reference Hz)
//                         Scala file   (.scl scale, optionally mapped by a .kbm keyboard mapping)
//                         .tun file    (AnaMark tuning: one frequency per key)
//   2. STRETCH (parameter, applied in the engine): the octave stretch a piano tuner applies, NOT here.
//   3. PER-KEY OVERRIDES: any key can be given its own frequency by hand (user: "manually attach different
//      frequencies to different keys on MIDI"). An override always wins and is played exactly as typed.
// A key with frequency 0 is unmapped (a .kbm 'x'): it plays nothing.
//
// Everything here is plain data in fixed arrays: the audio thread copies a TuningSource when its version
// changes (under a try-lock) and never allocates.
#include <array>
#include <cmath>
#include <string>
#include <vector>
#include "xen/Scala.h"

namespace ivory
{
struct Kbm
{
    bool valid = false;
    int mapSize = 0, firstNote = 0, lastNote = 127, middleNote = 60, refNote = 69;
    double refFreq = 440.0;
    int octaveDegree = 0;
    std::array<int, 128> map {}; // scale degree per map slot, -1 = unmapped
};

/// Parses .kbm text (Scala keyboard mapping). Lines starting with '!' are comments; the numbered fields
/// follow in order: map size, first note, last note, middle note, reference note, reference frequency,
/// degree of the formal octave, then one entry per map slot ('x' = key not mapped).
inline Kbm parseKbm (const std::string& text)
{
    Kbm k;
    std::vector<std::string> toks;
    size_t start = 0;
    while (start <= text.size())
    {
        size_t end = text.find ('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr (start, end - start);
        start = end + 1;
        if (! line.empty() && line.back() == '\r') line.pop_back();
        const auto first = line.find_first_not_of (" \t");
        if (first == std::string::npos || line[first] == '!') continue;
        const auto last = line.find_first_of (" \t", first);
        toks.push_back (line.substr (first, last == std::string::npos ? std::string::npos : last - first));
    }
    if (toks.size() < 7) return k;
    try
    {
        k.mapSize = std::clamp (std::stoi (toks[0]), 0, 128);
        k.firstNote = std::clamp (std::stoi (toks[1]), 0, 127);
        k.lastNote = std::clamp (std::stoi (toks[2]), 0, 127);
        k.middleNote = std::clamp (std::stoi (toks[3]), 0, 127);
        k.refNote = std::clamp (std::stoi (toks[4]), 0, 127);
        k.refFreq = std::stod (toks[5]);
        k.octaveDegree = std::stoi (toks[6]);
    }
    catch (...) { return k; }
    k.map.fill (-1);
    for (int i = 0; i < k.mapSize; ++i)
    {
        const size_t t = 7 + (size_t) i;
        if (t >= toks.size()) { k.map[(size_t) i] = -1; continue; } // missing entries = unmapped
        if (toks[t] == "x" || toks[t] == "X") continue;
        try { k.map[(size_t) i] = std::stoi (toks[t]); } catch (...) {}
    }
    k.valid = k.refFreq > 0.0;
    return k;
}

/// Parses an AnaMark .tun file into 128 frequencies (0 = not given).
/// [Exact Tuning]: "note N = <Hz>"  (preferred when present; "basefreq = Hz" is ignored, Hz are absolute)
/// [Tuning]:       "note N = <cents>" above 8.1757989156 Hz (MIDI key 0 in 12-TET at A = 440).
inline bool parseTun (const std::string& text, std::array<double, 128>& hzOut)
{
    std::array<double, 128> exact {}, tuning {};
    bool anyExact = false, anyTuning = false;
    enum { None, Exact, Tun } section = None;
    double base = 8.1757989156;
    size_t start = 0;
    while (start <= text.size())
    {
        size_t end = text.find ('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr (start, end - start);
        start = end + 1;
        if (const auto c = line.find (';'); c != std::string::npos) line = line.substr (0, c);
        std::string low;
        for (char ch : line) if (ch != ' ' && ch != '\t' && ch != '\r') low += (char) std::tolower ((unsigned char) ch);
        if (low.empty()) continue;
        if (low[0] == '[')
        {
            section = low == "[exacttuning]" ? Exact : (low == "[tuning]" ? Tun : None);
            continue;
        }
        const auto eq = low.find ('=');
        if (eq == std::string::npos || section == None) continue;
        const std::string key = low.substr (0, eq), val = low.substr (eq + 1);
        try
        {
            if (key == "basefreq" && section == Exact) { base = std::stod (val); continue; }
            if (key.rfind ("note", 0) != 0) continue;
            const int n = std::stoi (key.substr (4));
            if (n < 0 || n > 127) continue;
            const double v = std::stod (val);
            if (section == Exact) { exact[(size_t) n] = v; anyExact = true; }
            else { tuning[(size_t) n] = 8.1757989156 * std::pow (2.0, v / 1200.0); anyTuning = true; }
        }
        catch (...) {}
    }
    juce::ignoreUnused (base);
    if (! anyExact && ! anyTuning) return false;
    hzOut = anyExact ? exact : tuning;
    // [Exact Tuning] may list only some notes: fill the rest from [Tuning] if it had them.
    if (anyExact && anyTuning)
        for (size_t i = 0; i < 128; ++i)
            if (hzOut[i] <= 0.0) hzOut[i] = tuning[i];
    return true;
}

/// Everything the tuning needs besides the parameters. Fixed-size, copyable without allocation.
struct TuningSource
{
    static constexpr int kMaxScale = 512;
    int sclCount = 0;                        // notes in the .scl (incl. the period, excl. the unison)
    std::array<double, kMaxScale> sclCents {}; // rising, last = period
    Kbm kbm;                                 // .kbm mapping (valid = use it)
    bool tunValid = false;
    std::array<double, 128> tunHz {};
    std::array<double, 128> overrideHz {};   // > 0 = this key plays exactly this (hand-set)
};

struct TuningParams
{
    int mode = 0, edoSteps = 12, refKey = 69;
    double period = 1200.0, refHz = 440.0;
};

/// Cents of scale degree D (any integer, may be negative) of a Scala scale.
inline double sclDegreeCents (const TuningSource& s, long D)
{
    const int N = s.sclCount;
    const double per = s.sclCents[(size_t) N - 1];
    long oct = D >= 0 ? D / N : -((-D + N - 1) / N);
    const long idx = D - oct * N;
    return (double) oct * per + (idx == 0 ? 0.0 : s.sclCents[(size_t) idx - 1]);
}

/// The scale degree key k plays under a .kbm (or -1 if unmapped). Linear when mapSize == 0.
inline bool kbmDegree (const Kbm& k, int N, int key, long& degree)
{
    if (key < k.firstNote || key > k.lastNote) return false;
    const int off = key - k.middleNote;
    if (k.mapSize == 0) { degree = off; return true; }
    const int m = k.mapSize;
    const int oct = off >= 0 ? off / m : -((-off + m - 1) / m);
    const int idx = off - oct * m;
    const int d = k.map[(size_t) idx];
    if (d < 0) return false;
    degree = (long) oct * (k.octaveDegree > 0 ? k.octaveDegree : N) + d;
    return true;
}

/// Frequency per key BEFORE overrides (0 = unmapped). Falls back to Equal if the chosen file is missing.
inline void baseTable (const TuningSource& s, const TuningParams& p, std::array<double, 128>& hz)
{
    const bool scl = p.mode == 1 && s.sclCount > 0;
    const bool tun = p.mode == 2 && s.tunValid;
    for (int key = 0; key < 128; ++key)
    {
        double f = 0.0;
        if (tun)
            f = s.tunHz[(size_t) key];
        else if (scl)
        {
            const int N = s.sclCount;
            if (s.kbm.valid)
            {
                long d = 0, dRef = 0;
                if (kbmDegree (s.kbm, N, key, d))
                {
                    // The reference note may itself be unmapped: then measure from the middle note.
                    double refC = 0.0;
                    if (kbmDegree (s.kbm, N, s.kbm.refNote, dRef)) refC = sclDegreeCents (s, dRef);
                    else refC = sclDegreeCents (s, s.kbm.refNote - s.kbm.middleNote);
                    f = s.kbm.refFreq * std::pow (2.0, (sclDegreeCents (s, d) - refC) / 1200.0);
                }
            }
            else // no .kbm: degree 0 on the reference key, which plays the reference Hz
                f = p.refHz * std::pow (2.0, sclDegreeCents (s, key - p.refKey) / 1200.0);
        }
        else
            f = p.refHz * std::pow (2.0, (double) (key - p.refKey) * p.period / (std::max (1, p.edoSteps) * 1200.0));
        hz[(size_t) key] = std::isfinite (f) && f > 0.0 ? f : 0.0;
    }
}

/// Final table: base + hand overrides. Frequencies are kept in a playable range (1 Hz .. 20 kHz).
inline void buildTable (const TuningSource& s, const TuningParams& p, std::array<double, 128>& hz)
{
    baseTable (s, p, hz);
    for (size_t k = 0; k < 128; ++k)
    {
        if (s.overrideHz[k] > 0.0) hz[k] = s.overrideHz[k];
        if (hz[k] > 0.0) hz[k] = std::clamp (hz[k], 1.0, 20000.0);
    }
}

/// Fills the scale part of a TuningSource from .scl text. False if the text is not a usable scale.
inline bool loadScl (TuningSource& s, const std::string& text)
{
    const auto sc = xen::parseScl (text);
    if (! sc.valid()) return false;
    s.sclCount = std::min ((int) sc.cents.size(), TuningSource::kMaxScale);
    for (int i = 0; i < s.sclCount; ++i) s.sclCents[(size_t) i] = sc.cents[(size_t) i];
    // Scala allows unsorted pitches; keep them as given (that is what the file means), but the period
    // must be the last entry and positive, which valid() already checked.
    return true;
}

/// 12-TET name of a MIDI key ("C4" = 60).
inline juce::String keyName (int key)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[key % 12]) + juce::String (key / 12 - 1);
}
} // namespace ivory
