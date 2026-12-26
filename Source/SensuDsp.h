#pragma once

// Sensu's signal processing: the sides of a stereo signal get wider (WIDTH, and SPACE below SHUFFLE), the attack of
// what lies in the centre comes forward (ATTACK), with some saturation for the centre (DRIVE). Plain C++ (no JUCE):
// the plug-in wraps it with JUCE's oversampling.
//
//   mid  = (L + R) / 2:  three bands that add up to the mid again; each is raised at the onsets that lie in the centre
//                        -> DRIVE (4x oversampled; only what it adds passes through the oversampling's filters)
//   side = (L - R) / 2:  SPACE and LOW MONO (linear phase), WIDTH; onsets that come from a place between the centre and
//                        a side are raised here by as much as in the mid, so that they stay where they are: what is raised
//                        is the side as SPACE and LOW MONO leave it
//
// Every filter has linear phase and everything is late by the same number of samples (the latency), so nothing turns the
// phase of the sides against the centre's. WIDTH, SPACE and LOW MONO do not touch L + R at all. With every control at its
// middle the output is the delayed input, bit for bit.

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sensu
{

constexpr double kPi = 3.14159265358979323846;
constexpr double kInputLimit = 32.0;                  // the wet path is cut to +-32 (+30 dBFS); the dry path (Bypass) is not

//==============================================================================
// Controls (the parameters, the panel and the hint texts are all built from these)
constexpr double kWidthMinDb = -9.0, kWidthMaxDb = 9.0;
constexpr double kSpaceMinDb = -9.0, kSpaceMaxDb = 9.0;
constexpr double kShuffleMinHz = 150.0, kShuffleMaxHz = 1500.0, kShuffleDefaultHz = 600.0;
constexpr int kNumLowMono = 7;                        // the first is "off"
constexpr double kLowMonoHz[kNumLowMono] = { 0.0, 80.0, 100.0, 120.0, 160.0, 200.0, 300.0 };
constexpr double kAttackMinDb = -12.0, kAttackMaxDb = 12.0;
constexpr double kLengthMinMs = 10.0, kLengthMaxMs = 100.0, kLengthDefaultMs = 30.0;
constexpr double kFocusMin = -100.0, kFocusMax = 100.0;
constexpr double kDriveMax = 100.0;
constexpr double kOutputMinDb = -12.0, kOutputMaxDb = 12.0;

//==============================================================================
// The onset detector, per band: low, mid, high. An onset is a short-time power well over the highest it has been
// shortly before (that level is held for a period of the lowest voices and then falls): a steady tone, a voice's
// pulses, vibrato and hum stay under kOnsetFromDb and are not touched at all.
constexpr int kNumBands = 3;
constexpr double kSplitHz[2] = { 160.0, 2500.0 };
constexpr double kFastSeconds[kNumBands] = { 0.008, 0.004, 0.0015 };      // length of the short-time power
constexpr double kAheadSeconds[kNumBands] = { 0.006, 0.003, 0.0015 };     // how much of it lies after the sample in question
constexpr double kGapSeconds[kNumBands] = { 0.012, 0.008, 0.004 };        // "before" ends this long before it
constexpr double kHoldSeconds = 0.025;                                    // "the highest" is kept this long,
constexpr double kFallSeconds[kNumBands] = { 0.100, 0.045, 0.035 };       // and then falls with this time constant (power)
constexpr double kOnsetFromDb[kNumBands] = { 3.0, 2.5, 2.5 };             // over it: from no gain ...
constexpr double kOnsetToDb[kNumBands] = { 8.0, 7.0, 7.0 };               // ... to the full gain
constexpr double kCentreFrom = 0.10, kCentreTo = 0.60;                    // the side's onset against the mid's (power): from all to nothing
constexpr double kTailFactor[kNumBands] = { 1.4, 1.0, 0.7 };              // LENGTH, for each band
constexpr double kRiseSeconds[kNumBands] = { 0.003, 0.0015, 0.0008 };     // the gain's own smoothing
constexpr double kPowerFloor = 1.0e-8;                                    // -80 dBFS: quieter than this is no onset

// DRIVE
constexpr double kDriveBias = 0.12;                   // a little asymmetry: some 2nd harmonic with the 3rd
constexpr double kDriveLevel = 0.25;                  // a mid of this peak level (-12 dBFS) keeps its level

constexpr double kRampSeconds = 0.020;
constexpr double kHopSeconds = 0.1;                   // the readings of loudness (MATCH) and width (the fan)
constexpr int kHops = 100;                            // ... of the last ten seconds
constexpr int kScopeLength = 8192;                    // samples of the display's memory (a power of two)

//==============================================================================
/** To the nearest whole number (ties to even), the same on every processor. */
std::int64_t toWhole (double) noexcept;

/** The sum of the last n values, in whole numbers: a value that has left the window leaves nothing behind. */
struct MovingSum
{
    std::vector<std::int64_t> ring;
    int n = 1, pos = 0;
    std::int64_t sum = 0;
    double inv = 1.0;

    void prepare (int longest);
    void setLength (int length) noexcept;             // also clears
    void clear() noexcept { fill (0); }
    void fill (std::int64_t v) noexcept;              // as if it had been v for long
    std::int64_t add (std::int64_t v) noexcept
    {
        sum += v - ring[(size_t) pos];
        ring[(size_t) pos] = v;
        if (++pos == n)
            pos = 0;
        return sum;
    }
};

/** A linear-phase low-pass with a smooth, gentle slope: four moving averages, a, a, b and b samples long. Half its gain at
    the frequency it is set to, no ripple over 0.02 dB, -53 dB from three times that frequency on. It is late by a + b - 2
    samples. */
class SmoothLowpass
{
public:
    void prepare (double lowestHz, double sampleRate);
    void set (double hz, double sampleRate) noexcept; // also clears
    void clear() noexcept;
    static void lengths (double hz, double sampleRate, int& a, int& b) noexcept;
    int delay() const noexcept { return box[0].n + box[2].n - 2; }
    int length() const noexcept { return 2 * (box[0].n + box[2].n); }
    double process (double x) noexcept;

private:
    static constexpr double kFix = 17592186044416.0;  // 2^44
    MovingSum box[4];
};

/** The last values of a signal (a ring whose length is a power of two). */
class History
{
public:
    void prepare (int longest);
    void clear() noexcept;
    void push (double v) noexcept
    {
        w = (w + 1) & mask;
        d[(size_t) w] = v;
    }
    double ago (int k) const noexcept { return d[(size_t) ((w - k) & mask)]; }

private:
    std::vector<double> d;
    int mask = 0, w = 0;
};

/** A value that follows its target within a fixed time and without corners (two moving averages of half that time), so
    that a control thrown from one end to the other makes no click, and one that moves with every block follows as fast. */
class Ramp
{
public:
    void setup (double sampleRate, double seconds);
    void setCurrentAndTarget (double v) noexcept;
    void setTarget (double v) noexcept
    {
        if (v != target)
            left = 2 * box[0].n - 1;
        target = v;
    }
    double next() noexcept
    {
        if (left <= 0)
            return target;
        const auto a = toWhole ((double) box[0].add (toWhole (target * kFix)) * box[0].inv);
        current = (double) box[1].add (a) * box[1].inv * (1.0 / kFix);
        if (--left == 0)
            current = target;
        return current;
    }
    double getTarget() const noexcept { return target; }
    double getCurrent() const noexcept { return left > 0 ? current : target; }
    bool isMoving() const noexcept { return left > 0; }

private:
    static constexpr double kFix = 17592186044416.0;  // 2^44
    MovingSum box[2];
    double current = 0.0, target = 0.0;
    int left = 0;
};

/** Second order section, transposed direct form II. */
struct Biquad
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0, z1 = 0.0, z2 = 0.0;
    double process (double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() noexcept { z1 = z2 = 0.0; }
    static Biquad highPass (double fc, double fs) noexcept;       // Butterworth
};

/** Loudness as ITU-R BS.1770 weighs it, for any sample rate: a high shelf and a high-pass. */
struct KWeighting
{
    Biquad shelf, highPass;
    void prepare (double sampleRate) noexcept;
    void reset() noexcept { shelf.reset(); highPass.reset(); }
    double process (double x) noexcept { return highPass.process (shelf.process (x)); }
};

//==============================================================================
struct EngineSettings
{
    double widthDb = 0.0, spaceDb = 0.0, shuffleHz = kShuffleDefaultHz;
    int lowMono = 0;                                  // index into kLowMonoHz
    double attackDb = 0.0, lengthMs = kLengthDefaultMs, focus = 0.0;   // focus: -1 (low) .. 1 (high)
    double drive = 0.0;                               // 0 .. 1
    double outputDb = 0.0;
    int listen = 0;                                   // 0 stereo, 1 mono (the mid on both sides), 2 the side on both sides
};

/** How much of ATTACK each band gets for a FOCUS. */
void focusWeights (double focus, double (&w)[kNumBands]) noexcept;

/** DRIVE's curve for the mid: gain (d) into a soft limit, and a make-up that keeps the level of a -12 dBFS mid. */
struct DriveCurve
{
    double gain = 1.0, makeUp = 1.0, weight = 0.0;
    static DriveCurve forAmount (double amount) noexcept;         // 0 .. 1
    static double shape (double u) noexcept;                      // slope 1 at 0, no offset for no input
    /** What the curve adds to x. */
    static double added (double x, double gain, double makeUp, double weight) noexcept
    {
        return weight * (makeUp * shape (gain * x) / gain - x);
    }
};

//==============================================================================
/** The side's filters for one setting of SHUFFLE and LOW MONO. All the low-passes have linear phase and end up late by
    the engine's latency. */
struct SideFilters
{
    void prepare (double sampleRate, int latency);
    /** New settings, as if the filters had been running with them all along: they are run over the side's past. */
    void set (double shuffleHz, int lowMono, const History& side) noexcept;
    void clear() noexcept;
    /** The side with the shelf (its gain minus one) and the high-pass on it. `side`: its newest value is the newest input.
        changed: what the two of them have changed in it, taken apart into the onsets' three bands. */
    double process (const History& side, double shelfMinusOne, double (&changed)[kNumBands]) noexcept;

    double shuffleHz = kShuffleDefaultHz;
    int lowMono = 0;

private:
    double fs = 48000.0;
    int latency = 0;
    SmoothLowpass shelf, low, both;                   // SHUFFLE, LOW MONO, and the two of them in a row
    SmoothLowpass shelfIn[2], lowIn, bothIn;          // each in a row with the bands' 160 Hz (the shelf also with 2.5 kHz)
};

/** The onsets of one band. */
struct OnsetBand
{
    void prepare (double sampleRate, int band);
    void clear() noexcept;
    /** One sample of the band's mid and side. mid, side: how strong the centre's onset is (0 .. 1), and the part of it that
        the sides take part in; both already with the tail of LENGTH and smoothed, late by delay(). */
    void process (double m, double s, double& mid, double& side) noexcept;
    void setLength (double seconds) noexcept;
    int delay() const noexcept { return ahead + rise; }

private:
    struct Level                                      // the short-time power, and the highest it has been before
    {
        MovingSum mean;
        std::vector<double> ring;
        int pos = 0, held = 0;
        double top = 0.0;
        void process (double x, double& now, double& before, int hold, double fall) noexcept;
        void clear() noexcept;
    };
    struct Smoother                                   // three moving averages
    {
        MovingSum box[3];
        int quiet = 0;                                // samples of nothing so far: at rest it is skipped
        double process (double x) noexcept;
        void clear() noexcept;
    };
    double strength (double now, double before) const noexcept;

    double fs = 48000.0;
    int band = 0, ahead = 0, rise = 0, hold = 0;
    double fall = 1.0, tail = 1.0, fromRatio = 1.0, toRatio = 1.0;
    Level level[2];
    double env[2] {};
    Smoother smoother[2];
};

//==============================================================================
class Engine
{
public:
    Engine() noexcept;
    /** oversampling: the factor the caller applies around processDrive (1, 2, 4 or 8); driveDelay: how many samples of the
        host's rate the audio takes through it and back, driveTopUp: samples at the internal rate that processDrive adds to
        make that a whole number. */
    void prepare (double hostRate, int maxBlock, bool stereo, int oversampling, int driveDelay, int driveTopUp);
    /** Everything that remembers audio is cleared, the smoothed values start at the settings. */
    void reset (const EngineSettings&) noexcept;
    /** The settings for the audio that follows. Everything moves there in 20 ms. */
    void set (const EngineSettings&) noexcept;
    int getLatency() const noexcept { return latency; }

    /** 1) The input (host rate, up to maxBlock samples; one or two channels). Returns the mid for the oversampling. */
    const double* processInput (const double* const* in, int n) noexcept;
    /** 2) What DRIVE adds (internal rate, in place): the oversampled mid goes in. */
    void processDrive (double* x, int nInternal) noexcept;
    /** 3) The output (host rate): `added` is processDrive's result, back at the host's rate (nullptr: nothing). */
    void processOutput (const double* added, double* const* out, int n) noexcept;

    /** How much louder the output (before OUTPUT) is than the input, over the audio since the sound was last changed, at
        most ten seconds (any thread). seconds: how much has played since the first of it, pauses and all. False if there was none. */
    bool loudnessChange (double& db, double& seconds) const noexcept;
    /** True if what loudnessChange() measures is the sound of these settings (any thread). */
    bool hasPlayed (const EngineSettings&) const noexcept;

    // read after a block
    double attackDb = 0.0;                            // the largest gain change at an onset (dB, with its sign)
    double drivenDb = -120.0;                         // what DRIVE has added against the mid (dB)

    // for the display and MATCH, read from another thread
    /** The delayed input and the output before OUTPUT and the listening switch: left and right, of the last samples. */
    std::atomic<float> scope[4][kScopeLength];
    std::atomic<std::uint32_t> scopeWritten { 0 };
    /** Mean K-weighted power of the input and of the output before OUTPUT: of the mid and of the side, for each tenth of a second. */
    std::atomic<float> power[2][2][kHops];
    std::atomic<std::uint32_t> hopsWritten { 0 }, hopsValidFrom { 0 };

private:
    static constexpr std::size_t kSoundValues = 8;
    /** What the sound depends on: every setting but OUTPUT and the listening switch. */
    static std::array<double, kSoundValues> soundOf (const EngineSettings&) noexcept;

    double fs = 48000.0;
    int latency = 0, blockMax = 512, scopeStep = 1;
    bool isStereo = true;

    History midPast, sidePast, midDone, bandPast[2][kNumBands];
    History shareGain[kNumBands];                     // by how much the onsets raise the side's bands (the gain minus one)
    SmoothLowpass split[2][2];                        // mid / side; 160 Hz / 2.5 kHz
    int splitDelay = 0, splitLate = 0;                // of the 160 Hz filter; how much later the other one gets its input
    OnsetBand onset[kNumBands];
    History onsetPast[2][kNumBands];
    int onsetWait[kNumBands] {}, look = 0;
    int driveDelay = 0, driveTopUp = 0, driveFactor = 1, midWait = 0, shareWait = 0;

    Ramp width, space, attack[kNumBands], output, listenMid, listenLeft, listenRight;
    SideFilters filters[2];
    int current = 0, fadeLeft = 0, fadeSamples = 1;

    Ramp driveGain, driveMakeUp, driveWeight;
    double driveAmount = -1.0;
    std::vector<double> mid, midLate, side, dryLate[2], gainNow, makeUpNow, weightNow, topUp;
    int topUpPos = 0;
    Biquad driveHp;                                   // takes the offset away that the curve's asymmetry gives

    KWeighting weigh[2][2];
    double hopSum[2][2] {};
    std::atomic<double> lastSound[kSoundValues] {};   // what the sound depended on when it was last changed
    int hopSamples = 4800, hopFill = 0;
    History dry[2];
    int scopeCount = 0;
};

} // namespace sensu
