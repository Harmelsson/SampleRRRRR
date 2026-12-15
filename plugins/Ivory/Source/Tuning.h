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
#include "xen/Dissonance.h"
#include "IvoryParams.h"
#include "Models.h"
#include <algorithm>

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
    // "Fits the piano's timbre": notes found from the dissonance curve of the current piano type (message thread)
    int timbreCount = 0;                     // notes incl. the unison
    std::array<double, 64> timbreCents {};   // rising, [0] = 0
    double timbrePeriod = 1200.0;
};

struct TuningParams
{
    int mode = 0, edoSteps = 12, refKey = 69, root = 60, harmonic = 8, layout = 0;
    double period = 1200.0, refHz = 440.0, generator = 696.58;
    bool operator== (const TuningParams& o) const
    {
        return mode == o.mode && edoSteps == o.edoSteps && refKey == o.refKey && root == o.root && harmonic == o.harmonic
            && layout == o.layout && std::abs (period - o.period) < 1e-9 && std::abs (refHz - o.refHz) < 1e-9
            && std::abs (generator - o.generator) < 1e-9;
    }
};

/// A scale as notes within one period: notes[0] = 0 (the root), rising; `period` = where it repeats.
struct ScaleDef
{
    int count = 0;
    std::array<double, 256> notes {};
    double period = 1200.0;
    void add (double c) { if (count < 256) notes[(size_t) count++] = c; }
    void setRatios (std::initializer_list<double> ratios, double per)
    {
        count = 0; add (0.0);
        for (double r : ratios) add (1200.0 * std::log2 (r));
        period = per;
    }
    void setCents (std::initializer_list<double> cents, double per)
    {
        count = 0;
        for (double c : cents) add (c);
        period = per;
    }
    double degree (long d) const
    {
        const long N = std::max (1, count);
        const long oct = d >= 0 ? d / N : -((-d + N - 1) / N);
        return (double) oct * period + notes[(size_t) (d - oct * N)];
    }
};

/// Generator stack (MOS): N notes made of k * generator (folded into the period), k from -N/4 .. 3N/4.
/// 12 notes with a 701.955 c generator = Pythagorean, 696.578 c = 1/4-comma meantone (wolf between G# and Eb).
inline void mosScale (ScaleDef& s, int N, double gen, double period)
{
    N = std::clamp (N, 1, 256);
    std::vector<double> c;
    const int lo = -(N / 4);
    for (int k = lo; k < lo + N; ++k)
    {
        double x = std::fmod (k * gen, period);
        if (x < 0) x += period;
        if (x > period - 1e-6) x = 0.0;
        c.push_back (x);
    }
    std::sort (c.begin(), c.end());
    s.count = 0;
    for (double x : c) s.add (x);
    s.period = period;
}

/// The scale a (non-file) tuning mode plays. Returns false for the file modes.
inline bool scaleFor (const TuningSource& src, const TuningParams& p, ScaleDef& s)
{
    switch (p.mode)
    {
        case Equal:
        {
            const int N = std::max (1, p.edoSteps);
            s.count = 0;
            for (int i = 0; i < N; ++i) s.add (p.period * i / N);
            s.period = p.period;
            return true;
        }
        case JustIntonation: s.setRatios ({ 16./15, 9./8, 6./5, 5./4, 4./3, 45./32, 3./2, 8./5, 5./3, 9./5, 15./8 }, 1200.0); return true;
        case Pythagorean: mosScale (s, 12, 701.955, 1200.0); return true;
        case Meantone: mosScale (s, 12, 696.578, 1200.0); return true;
        case Werckmeister: s.setCents ({ 0, 90.225, 192.18, 294.135, 390.225, 498.045, 588.27, 696.09, 792.18, 888.27, 996.09, 1092.18 }, 1200.0); return true;
        case Vallotti: s.setCents ({ 0, 94.135, 196.09, 298.045, 392.18, 501.955, 592.18, 698.045, 796.09, 894.135, 1000.0, 1090.225 }, 1200.0); return true;
        case HarmonicSeries:
        {
            const int h = std::max (1, p.harmonic);
            s.count = 0;
            for (int j = 0; j < h; ++j) s.add (1200.0 * std::log2 ((double) (h + j) / h));
            s.period = 1200.0;
            return true;
        }
        case SubharmonicSeries:
        {
            const int h = std::max (1, p.harmonic);
            s.count = 0;
            for (int j = 0; j < h; ++j) s.add (1200.0 * std::log2 (2.0 * h / (2.0 * h - j)));
            s.period = 1200.0;
            return true;
        }
        case GeneratorMos: mosScale (s, p.edoSteps, p.generator, p.period); return true;
        case TimbreMatched:
            if (src.timbreCount > 0)
            {
                s.count = 0;
                for (int i = 0; i < src.timbreCount; ++i) s.add (src.timbreCents[(size_t) i]);
                s.period = src.timbrePeriod;
            }
            else { s.count = 0; for (int i = 0; i < 12; ++i) s.add (100.0 * i); s.period = 1200.0; }
            return true;
        case Slendro: s.setCents ({ 0, 231, 474, 717, 955 }, 1200.0); return true;
        case Pelog: s.setCents ({ 0, 120, 258, 539, 675, 785, 943 }, 1200.0); return true;
        case BohlenPierce: s.setRatios ({ 27./25, 25./21, 9./7, 7./5, 75./49, 5./3, 9./5, 49./25, 15./7, 7./3, 63./25, 25./9 }, 1200.0 * std::log2 (3.0)); return true;
        case MaqamRast: s.setCents ({ 0, 200, 350, 500, 700, 900, 1050 }, 1200.0); return true;
        case ScalaFile:
            if (src.sclCount > 0 && ! src.kbm.valid)
            {
                s.count = 0; s.add (0.0);
                for (int i = 0; i < src.sclCount - 1; ++i) s.add (src.sclCents[(size_t) i]);
                s.period = src.sclCents[(size_t) src.sclCount - 1];
                return true;
            }
            return false;
        default: return false;
    }
}

inline bool isWhite (int key) { const int n = key % 12; return ! (n == 1 || n == 3 || n == 6 || n == 8 || n == 10); }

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

/// Frequency per key BEFORE overrides (0 = unmapped).
/// Degree 0 of the scale sits on the ROOT key, which keeps its normal concert pitch (12-tone, A4 = refHz), so
/// a C-based scale on C4 plays in tune with other instruments. Consecutive keys play consecutive scale notes
/// (or only the white keys do, for 7-note scales, LAYOUT = white keys). Files: a .kbm brings its own mapping
/// and reference; .tun gives the frequencies directly.
inline void baseTable (const TuningSource& s, const TuningParams& p, std::array<double, 128>& hz)
{
    const bool tun = p.mode == TunFile && s.tunValid;
    const bool kbmScl = p.mode == ScalaFile && s.sclCount > 0 && s.kbm.valid;
    ScaleDef sc;
    bool haveScale = ! tun && ! kbmScl && scaleFor (s, p, sc);
    if (! tun && ! kbmScl && ! haveScale) // a file mode without its file: play 12-tone
    {
        TuningParams e; e.root = p.root; e.refHz = p.refHz; e.refKey = p.refKey;
        scaleFor (s, e, sc);
        haveScale = true;
    }
    const double rootHz = p.refHz * std::pow (2.0, (p.root - p.refKey) / 12.0);
    const bool white = p.layout == 1;
    for (int key = 0; key < 128; ++key)
    {
        double f = 0.0;
        if (tun)
            f = s.tunHz[(size_t) key];
        else if (kbmScl)
        {
            const int N = s.sclCount;
            long d = 0, dRef = 0;
            if (kbmDegree (s.kbm, N, key, d))
            {
                double refC = 0.0;
                if (kbmDegree (s.kbm, N, s.kbm.refNote, dRef)) refC = sclDegreeCents (s, dRef);
                else refC = sclDegreeCents (s, s.kbm.refNote - s.kbm.middleNote);
                f = s.kbm.refFreq * std::pow (2.0, (sclDegreeCents (s, d) - refC) / 1200.0);
            }
        }
        else
        {
            long d;
            bool mapped = true;
            if (white)
            {
                if (! isWhite (key)) mapped = false;
                long n = 0;
                if (key >= p.root) { for (int k = p.root; k < key; ++k) n += isWhite (k) ? 1 : 0; }
                else { for (int k = key; k < p.root; ++k) n -= isWhite (k) ? 1 : 0; }
                d = n;
            }
            else d = key - p.root;
            if (mapped) f = rootHz * std::pow (2.0, sc.degree (d) / 1200.0);
        }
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
/// "Fits the piano's timbre" (Sethares): the notes where THIS piano type's overtones beat least against each
/// other. Builds the overtones of a mid key (C4) for the model + stiffness, computes the dissonance curve over a bit
/// more than an octave, takes its deepest valleys as notes, and the deepest valley near 1200 c as the period (a
/// stiff string gives a stretched "pseudo-octave"; bells give strange ones). maxNotes = notes per period.
inline void computeTimbreScale (const ModelSpec& m, double stiffness, int maxNotes, TuningSource& out)
{
    const double f0 = 261.6256;
    const double B = 3.5e-4 * stiffness * m.bScale; // realB(C4) ~ 3.5e-4
    const double inh = (m.law == Law::String) ? B : (m.law == Law::Tine ? 2e-5 * stiffness : stiffness);
    std::vector<xen::SinePartial> parts;
    const int N = m.law == Law::String ? 14 : (m.law == Law::Tine ? 6 : 5);
    for (int n = 1; n <= N; ++n)
    {
        double a;
        if (m.law == Law::String) a = std::abs (std::sin (3.14159265 * n * m.strike)) / std::pow ((double) n, 0.9);
        else if (m.law == Law::Tine) a = n == 1 ? 1.0 : 0.3 / n;
        else a = barWeight (m.law, n);
        parts.push_back ({ f0 * modeRatio (m.law, n, inh), a });
    }
    if (m.extra == Extra::Tine) parts.push_back ({ f0 * modeRatio (Law::ClampedBar, 2, 1.0), 0.25 });
    xen::DissonanceCalculator calc;
    constexpr int kMax = 1320;
    std::vector<double> D ((size_t) kMax + 1);
    for (int c = 0; c <= kMax; ++c) D[(size_t) c] = calc.dissonanceAt (parts, std::pow (2.0, c / 1200.0));
    // Valleys with their prominence (how much higher the curve gets on both sides within 80 c).
    struct V { int c; double prom; };
    std::vector<V> vs;
    for (int c = 8; c <= kMax - 8; ++c)
    {
        bool isMin = true;
        for (int k = 1; k <= 6 && isMin; ++k) isMin = D[(size_t) c] <= D[(size_t) (c - k)] && D[(size_t) c] < D[(size_t) (c + k)];
        if (! isMin) continue;
        double hl = D[(size_t) c], hr = D[(size_t) c];
        for (int k = 1; k <= 80; ++k) { if (c - k >= 0) hl = std::max (hl, D[(size_t) (c - k)]); if (c + k <= kMax) hr = std::max (hr, D[(size_t) (c + k)]); }
        vs.push_back ({ c, std::min (hl, hr) - D[(size_t) c] });
    }
    // Period: the most prominent valley in 1140..1290 c.
    double period = 1200.0, best = -1.0;
    for (auto& v : vs) if (v.c >= 1140 && v.c <= 1290 && v.prom > best) { best = v.prom; period = v.c; }
    std::vector<V> inside;
    for (auto& v : vs) if (v.c > 25 && v.c < period - 25) inside.push_back (v);
    std::sort (inside.begin(), inside.end(), [] (const V& a, const V& b) { return a.prom > b.prom; });
    const int want = std::clamp (maxNotes, 2, 64) - 1;
    std::vector<double> notes { 0.0 };
    for (auto& v : inside)
    {
        if ((int) notes.size() > want) break;
        bool tooClose = false;
        for (double n : notes) tooClose = tooClose || std::abs (n - v.c) < 30.0;
        if (! tooClose) notes.push_back (v.c);
    }
    std::sort (notes.begin(), notes.end());
    out.timbreCount = (int) notes.size();
    for (size_t i = 0; i < notes.size(); ++i) out.timbreCents[i] = notes[i];
    out.timbrePeriod = period;
}
} // namespace ivory
