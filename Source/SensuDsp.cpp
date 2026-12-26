#include "SensuDsp.h"

#include <algorithm>

#if defined (_M_X64) || defined (__x86_64__)
 #include <emmintrin.h>
#elif defined (__aarch64__) || defined (_M_ARM64)
 #include <arm_neon.h>
#endif

namespace sensu
{

namespace
{
    constexpr double kDbToNeper = 0.11512925464970228;             // ln (10) / 20
    constexpr double kPowerFix = 274877906944.0;                   // 2^38: powers as whole numbers
    constexpr double kSmoothFix = 17592186044416.0;                // 2^44
    constexpr double kQuietEnv = 1.0e-4;                           // a tail this far down is over (0.001 dB of 12 dB)
    constexpr double kBoxPerPeriod = 0.31885;                      // sinc^4 = 1/2 at pi f n / fs = 1.0017

    double smooth01 (double v) noexcept
    {
        v = std::min (1.0, std::max (0.0, v));
        return v * v * (3.0 - 2.0 * v);
    }

    double dbToGain (double db) noexcept { return db == 0.0 ? 1.0 : std::exp (db * kDbToNeper); }

    int samples (double seconds, double fs) noexcept { return std::max (1, (int) std::floor (seconds * fs + 0.5)); }

    /** Two of these low-passes in a row (SHUFFLE, LOW MONO, the bands' limits) are nearly one whose square of the length is
        the sum of the two's squares: its gain is 0.016 off at most. */
    double bothHz (double a, double b) noexcept { return 1.0 / std::sqrt (1.0 / (a * a) + 1.0 / (b * b)); }
}

std::int64_t toWhole (double v) noexcept
{
   #if defined (_M_X64) || defined (__x86_64__)
    return (std::int64_t) _mm_cvtsd_si64 (_mm_set_sd (v));
   #elif defined (__aarch64__) || defined (_M_ARM64)
    return (std::int64_t) vcvtnd_s64_f64 (v);
   #else
    return (std::int64_t) std::llrint (v);
   #endif
}

//==============================================================================
void MovingSum::prepare (int longest)
{
    ring.assign ((size_t) std::max (1, longest), 0);
    setLength (1);
}

void MovingSum::setLength (int length) noexcept
{
    n = std::max (1, std::min ((int) ring.size(), length));
    inv = 1.0 / n;
    clear();
}

void MovingSum::fill (std::int64_t v) noexcept
{
    std::fill (ring.begin(), ring.begin() + n, v);
    pos = 0;
    sum = v * n;
}

//==============================================================================
void SmoothLowpass::lengths (double hz, double sampleRate, int& a, int& b) noexcept
{
    const double n = kBoxPerPeriod * sampleRate / hz;
    a = std::max (1, (int) std::floor (n));
    b = n - a >= 0.5 ? a + 1 : a;
}

void SmoothLowpass::prepare (double lowestHz, double sampleRate)
{
    int a = 1, b = 1;
    lengths (lowestHz, sampleRate, a, b);
    for (auto& x : box)
        x.prepare (b);
    set (lowestHz, sampleRate);
}

void SmoothLowpass::set (double hz, double sampleRate) noexcept
{
    int a = 1, b = 1;
    lengths (hz, sampleRate, a, b);
    box[0].setLength (a);
    box[1].setLength (a);
    box[2].setLength (b);
    box[3].setLength (b);
}

void SmoothLowpass::clear() noexcept
{
    for (auto& x : box)
        x.clear();
}

double SmoothLowpass::process (double x) noexcept
{
    auto v = toWhole (x * kFix);
    v = toWhole ((double) box[0].add (v) * box[0].inv);
    v = toWhole ((double) box[1].add (v) * box[1].inv);
    v = toWhole ((double) box[2].add (v) * box[2].inv);
    return (double) box[3].add (v) * box[3].inv * (1.0 / kFix);
}

//==============================================================================
void History::prepare (int longest)
{
    int size = 1;
    while (size < longest + 1)
        size *= 2;
    d.assign ((size_t) size, 0.0);
    mask = size - 1;
    w = 0;
}

void History::clear() noexcept
{
    std::fill (d.begin(), d.end(), 0.0);
    w = 0;
}

//==============================================================================
void Ramp::setup (double sampleRate, double seconds)
{
    const int half = samples (0.5 * seconds, sampleRate);
    for (auto& b : box)
    {
        b.prepare (half);
        b.setLength (half);
    }
    setCurrentAndTarget (target);
}

void Ramp::setCurrentAndTarget (double v) noexcept
{
    current = target = v;
    left = 0;
    for (auto& b : box)
        b.fill (toWhole (v * kFix));
}

//==============================================================================
Biquad Biquad::highPass (double fc, double fs) noexcept
{
    const double k = std::tan (kPi * fc / fs), q = std::sqrt (0.5), a0 = 1.0 + k / q + k * k;
    Biquad b;
    b.b0 = 1.0 / a0;
    b.b1 = -2.0 / a0;
    b.b2 = 1.0 / a0;
    b.a1 = 2.0 * (k * k - 1.0) / a0;
    b.a2 = (1.0 - k / q + k * k) / a0;
    return b;
}

// The two filters of BS.1770 (given there for 48 kHz) as analogue prototypes: a shelf of +4 dB over about 1.7 kHz and
// a high-pass at 38 Hz.
void KWeighting::prepare (double fs) noexcept
{
    {
        const double f0 = 1681.974450955533, g = 3.999843853973347, q = 0.7071752369554196;
        const double k = std::tan (kPi * std::min (f0, 0.45 * fs) / fs);
        const double vh = std::pow (10.0, g / 20.0), vb = std::pow (vh, 0.4996667741545416), a0 = 1.0 + k / q + k * k;
        shelf.b0 = (vh + vb * k / q + k * k) / a0;
        shelf.b1 = 2.0 * (k * k - vh) / a0;
        shelf.b2 = (vh - vb * k / q + k * k) / a0;
        shelf.a1 = 2.0 * (k * k - 1.0) / a0;
        shelf.a2 = (1.0 - k / q + k * k) / a0;
    }
    {
        const double f0 = 38.13547087602444, q = 0.5003270373238773;
        const double k = std::tan (kPi * f0 / fs), a0 = 1.0 + k / q + k * k;
        highPass.b0 = 1.0;
        highPass.b1 = -2.0;
        highPass.b2 = 1.0;
        highPass.a1 = 2.0 * (k * k - 1.0) / a0;
        highPass.a2 = (1.0 - k / q + k * k) / a0;
    }
    reset();
}

//==============================================================================
void focusWeights (double focus, double (&w)[kNumBands]) noexcept
{
    const double f = std::min (1.0, std::max (-1.0, focus));
    w[0] = 1.0 - std::max (f, 0.0);
    w[1] = 1.0 - 0.5 * std::abs (f);
    w[2] = 1.0 + std::min (f, 0.0);
}

double DriveCurve::shape (double u) noexcept
{
    static const double tb = std::tanh (kDriveBias), slope = 1.0 - tb * tb;
    return (std::tanh (u + kDriveBias) - tb) / slope;
}

DriveCurve DriveCurve::forAmount (double amount) noexcept
{
    DriveCurve c;
    const double p = std::min (1.0, std::max (0.0, amount));
    c.gain = 0.42 * std::pow (12.0, p);
    c.weight = std::min (1.0, p / 0.1);
    // the first harmonic of a sine of the reference level
    const double a = c.gain * kDriveLevel;
    double first = 0.0;
    constexpr int kPoints = 64;
    for (int i = 0; i < kPoints; ++i)
    {
        const double s = std::sin (2.0 * kPi * (i + 0.5) / kPoints);
        first += shape (a * s) * s;
    }
    first *= 2.0 / kPoints;
    c.makeUp = a / first;
    return c;
}

//==============================================================================
void SideFilters::prepare (double sampleRate, int latencySamples)
{
    fs = sampleRate;
    latency = latencySamples;
    shelf.prepare (kShuffleMinHz, fs);
    low.prepare (kLowMonoHz[1], fs);
    both.prepare (bothHz (kShuffleMinHz, kLowMonoHz[1]), fs);
    for (int k = 0; k < 2; ++k)
        shelfIn[k].prepare (bothHz (kShuffleMinHz, kSplitHz[k]), fs);
    lowIn.prepare (bothHz (kLowMonoHz[1], kSplitHz[0]), fs);
    bothIn.prepare (bothHz (bothHz (kShuffleMinHz, kLowMonoHz[1]), kSplitHz[0]), fs);
}

void SideFilters::clear() noexcept
{
    for (auto* f : { &shelf, &low, &both, &shelfIn[0], &shelfIn[1], &lowIn, &bothIn })
        f->clear();
}

void SideFilters::set (double hz, int mono, const History& side) noexcept
{
    shuffleHz = hz;
    lowMono = std::min (kNumLowMono - 1, std::max (0, mono));
    auto start = [&] (SmoothLowpass& f, double frequency)
    {
        f.set (frequency, fs);
        const int late = latency - f.delay();
        for (int k = f.length(); k >= 0; --k)
            f.process (side.ago (late + k));
    };
    start (shelf, shuffleHz);
    for (int k = 0; k < 2; ++k)
        start (shelfIn[k], bothHz (shuffleHz, kSplitHz[k]));
    if (lowMono > 0)
    {
        const double lowHz = kLowMonoHz[lowMono], together = bothHz (shuffleHz, lowHz);
        start (low, lowHz);
        start (both, together);
        start (lowIn, bothHz (lowHz, kSplitHz[0]));
        start (bothIn, bothHz (together, kSplitHz[0]));
    }
}

double SideFilters::process (const History& side, double shelfMinusOne, double (&changed)[kNumBands]) noexcept
{
    auto run = [this, &side] (SmoothLowpass& f) { return f.process (side.ago (latency - f.delay())); };
    const double below = run (shelf), upTo2500 = run (shelfIn[1]);
    double y = side.ago (latency) + shelfMinusOne * below;
    changed[0] = shelfMinusOne * run (shelfIn[0]);
    changed[1] = shelfMinusOne * upTo2500;
    changed[2] = shelfMinusOne * (below - upTo2500);
    if (lowMono > 0)
    {
        const double taken = run (low) + shelfMinusOne * run (both);      // (300 Hz at most: none of it lies over 2.5 kHz)
        y -= taken;
        changed[0] -= run (lowIn) + shelfMinusOne * run (bothIn);
        changed[1] -= taken;
    }
    changed[1] -= changed[0];
    return y;
}

//==============================================================================
void OnsetBand::Level::process (double x, double& now, double& before, int hold, double fall) noexcept
{
    now = (double) mean.add (toWhole (x * kPowerFix)) * mean.inv * (1.0 / kPowerFix);
    const double v = ring[(size_t) pos];
    ring[(size_t) pos] = now;
    if (++pos == (int) ring.size())
        pos = 0;
    if (v >= top)
    {
        top = v;
        held = hold;
    }
    else if (held > 0)
        --held;
    else
        top = top > 1.0e-30 ? top * fall : 0.0;
    before = top;
}

void OnsetBand::Level::clear() noexcept
{
    mean.clear();
    std::fill (ring.begin(), ring.end(), 0.0);
    pos = held = 0;
    top = 0.0;
}

double OnsetBand::Smoother::process (double x) noexcept
{
    if (x == 0.0)
    {
        if (quiet >= 3 * box[0].n)
            return 0.0;
        ++quiet;
    }
    else
        quiet = 0;
    auto v = toWhole (x * kSmoothFix);
    v = toWhole ((double) box[0].add (v) * box[0].inv);
    v = toWhole ((double) box[1].add (v) * box[1].inv);
    return (double) box[2].add (v) * box[2].inv * (1.0 / kSmoothFix);
}

void OnsetBand::Smoother::clear() noexcept
{
    for (auto& b : box)
        b.clear();
    quiet = 3 * box[0].n;
}

void OnsetBand::prepare (double sampleRate, int whichBand)
{
    fs = sampleRate;
    band = whichBand;
    ahead = samples (kAheadSeconds[band], fs);
    hold = samples (kHoldSeconds, fs);
    fall = std::exp (-1.0 / (kFallSeconds[band] * fs));
    fromRatio = std::pow (10.0, kOnsetFromDb[band] / 10.0);
    toRatio = std::pow (10.0, kOnsetToDb[band] / 10.0);
    const int boxLength = samples (kRiseSeconds[band] / 3.0, fs) | 1;     // odd: late by a whole number of samples
    rise = 3 * (boxLength - 1) / 2;
    for (auto& l : level)
    {
        const int fast = samples (kFastSeconds[band], fs);
        l.mean.prepare (fast);
        l.mean.setLength (fast);
        l.ring.assign ((size_t) samples (kGapSeconds[band], fs), 0.0);
    }
    for (auto& s : smoother)
        for (auto& b : s.box)
        {
            b.prepare (boxLength);
            b.setLength (boxLength);
        }
    setLength (kLengthDefaultMs * 0.001);
    clear();
}

void OnsetBand::clear() noexcept
{
    for (auto& l : level)
        l.clear();
    for (auto& s : smoother)
        s.clear();
    env[0] = env[1] = 0.0;
}

void OnsetBand::setLength (double seconds) noexcept { tail = std::exp (-1.0 / (seconds * kTailFactor[band] * fs)); }

double OnsetBand::strength (double now, double before) const noexcept
{
    const double ratio = (now + kPowerFloor) / (before + kPowerFloor);
    if (ratio <= fromRatio)
        return 0.0;
    if (ratio >= toRatio)
        return 1.0;
    return smooth01 ((10.0 * std::log10 (ratio) - kOnsetFromDb[band]) / (kOnsetToDb[band] - kOnsetFromDb[band]));
}

void OnsetBand::process (double m, double s, double& mid, double& side) noexcept
{
    double now[2], before[2];
    level[0].process (m * m, now[0], before[0], hold, fall);
    level[1].process (s * s, now[1], before[1], hold, fall);

    // what rises in the side as much as in the mid comes from one side: that is left alone. What rises in the side a little
    // lies between the centre and a side: there the side is raised with the mid
    double a = strength (now[0], before[0]), b = 0.0;
    if (a > 0.0)
    {
        const double across = std::max (now[1] - before[1], 0.0) / std::max (now[0] - before[0], 1.0e-30);
        a *= 1.0 - smooth01 ((across - kCentreFrom) / (kCentreTo - kCentreFrom));
        if (a > 0.0)
            b = a * strength (now[1], before[1]);
    }
    env[0] = std::max (env[0] * tail, a);
    env[1] = std::max (env[1] * tail, b);
    for (auto& e : env)
        if (e < kQuietEnv)
            e = 0.0;
    mid = smoother[0].process (env[0]);
    side = smoother[1].process (env[1]);
}

//==============================================================================
Engine::Engine() noexcept
{
    // (a std::atomic without a value holds whatever was in the memory before: the display would read that)
    for (auto& channel : scope)
        for (auto& v : channel)
            v.store (0.0f, std::memory_order_relaxed);
    for (auto& q : power)
        for (auto& half : q)
            for (auto& v : half)
                v.store (0.0f, std::memory_order_relaxed);
}

void Engine::prepare (double hostRate, int maxBlock, bool stereo, int oversampling, int driveDelaySamples, int driveTopUpSamples)
{
    fs = hostRate;
    blockMax = std::max (1, maxBlock);
    isStereo = stereo;
    driveFactor = std::max (1, oversampling);
    driveDelay = std::max (0, driveDelaySamples);
    driveTopUp = std::max (0, driveTopUpSamples);

    for (auto& q : split)
        for (int k = 0; k < 2; ++k)
            q[k].prepare (kSplitHz[k], fs);
    splitDelay = split[0][0].delay();
    splitLate = splitDelay - split[0][1].delay();
    look = 0;
    for (int k = 0; k < kNumBands; ++k)
    {
        onset[k].prepare (fs, k);
        look = std::max (look, onset[k].delay());
    }
    for (int k = 0; k < kNumBands; ++k)
        onsetWait[k] = look - onset[k].delay();

    // the latency: what the mid needs, or the side's longest filter if that is longer
    SmoothLowpass longest;
    longest.prepare (bothHz (bothHz (kShuffleMinHz, kLowMonoHz[1]), kSplitHz[0]), fs);
    latency = std::max (splitDelay + look + driveDelay, longest.delay());
    midWait = shareWait = latency - splitDelay - look;

    for (auto& f : filters)
        f.prepare (fs, latency);
    midPast.prepare (splitDelay + look + 1);
    sidePast.prepare (latency + longest.length() + 1);
    midDone.prepare (midWait + 1);
    for (int k = 0; k < kNumBands; ++k)
    {
        shareGain[k].prepare (shareWait + 1);
        bandPast[0][k].prepare (look + 1);
        bandPast[1][k].prepare (look + shareWait + 1);
    }
    for (auto& q : onsetPast)
        for (int k = 0; k < kNumBands; ++k)
            q[k].prepare (onsetWait[k] + 1);
    for (auto& d : dry)
        d.prepare (latency + 1);

    for (auto* r : { &width, &space, &attack[0], &attack[1], &attack[2], &output, &listenMid, &listenLeft, &listenRight, &driveGain,
                     &driveMakeUp, &driveWeight })
        r->setup (fs, kRampSeconds);
    fadeSamples = samples (kRampSeconds, fs);

    for (auto* v : { &mid, &side, &gainNow, &makeUpNow, &weightNow })
        v->assign ((size_t) blockMax, 0.0);
    midLate.assign ((size_t) blockMax, 0.0);
    for (auto& v : dryLate)
        v.assign ((size_t) blockMax, 0.0);
    topUp.assign ((size_t) std::max (1, driveTopUp), 0.0);
    driveHp = Biquad::highPass (10.0, fs * driveFactor);

    for (auto& q : weigh)
        for (auto& k : q)
            k.prepare (fs);
    hopSamples = samples (kHopSeconds, fs);
    scopeStep = std::max (1, (int) std::floor (fs / 48000.0 + 0.5));
    reset (EngineSettings());
}

void Engine::reset (const EngineSettings& s) noexcept
{
    for (auto* h : { &midPast, &sidePast, &midDone, &shareGain[0], &shareGain[1], &shareGain[2], &dry[0], &dry[1] })
        h->clear();
    for (int q = 0; q < 2; ++q)
    {
        for (int k = 0; k < kNumBands; ++k)
        {
            bandPast[q][k].clear();
            onsetPast[q][k].clear();
        }
        for (auto& f : split[q])
            f.clear();
        for (auto& w : weigh[q])
            w.reset();
        hopSum[q][0] = hopSum[q][1] = 0.0;
    }
    for (auto& o : onset)
        o.clear();
    hopFill = scopeCount = 0;
    std::fill (topUp.begin(), topUp.end(), 0.0);
    topUpPos = 0;
    driveHp.reset();
    fadeLeft = 0;
    current = 0;
    filters[0].clear();
    filters[0].set (s.shuffleHz, s.lowMono, sidePast);
    set (s);
    for (auto* r : { &width, &space, &attack[0], &attack[1], &attack[2], &output, &listenMid, &listenLeft, &listenRight, &driveGain,
                     &driveMakeUp, &driveWeight })
        r->setCurrentAndTarget (r->getTarget());
    attackDb = 0.0;
    drivenDb = -120.0;
}

void Engine::set (const EngineSettings& s) noexcept
{
    width.setTarget (dbToGain (s.widthDb));
    space.setTarget (dbToGain (s.spaceDb) - 1.0);
    double w[kNumBands];
    focusWeights (s.focus, w);
    for (int k = 0; k < kNumBands; ++k)
    {
        attack[k].setTarget (s.attackDb * w[k]);
        onset[k].setLength (s.lengthMs * 0.001);
    }
    if (s.drive != driveAmount)
    {
        driveAmount = s.drive;
        const auto c = DriveCurve::forAmount (s.drive);
        driveGain.setTarget (c.gain);
        driveMakeUp.setTarget (c.makeUp);
        driveWeight.setTarget (c.weight);
    }
    output.setTarget (dbToGain (s.outputDb));
    listenMid.setTarget (s.listen == 2 ? 0.0 : 1.0);
    listenLeft.setTarget (s.listen == 1 ? 0.0 : 1.0);
    listenRight.setTarget (s.listen == 1 ? 0.0 : s.listen == 2 ? 1.0 : -1.0);

    // the side's filters: the new ones start as if they had been running all along and take over in 20 ms
    const auto& now = filters[current];
    if (fadeLeft == 0 && isStereo && (now.shuffleHz != s.shuffleHz || now.lowMono != s.lowMono))
    {
        current = 1 - current;
        filters[current].set (s.shuffleHz, s.lowMono, sidePast);
        fadeLeft = fadeSamples;
    }

    // MATCH compares the input and the output from the last change of the sound on (stored in this order: once hasPlayed()
    // knows the new settings, nothing that was measured before them counts any more)
    if (! hasPlayed (s))
    {
        hopsValidFrom.store (hopsWritten.load() + 1);
        const auto sound = soundOf (s);
        for (size_t k = 0; k < kSoundValues; ++k)
            lastSound[k].store (sound[k]);
    }
}

std::array<double, Engine::kSoundValues> Engine::soundOf (const EngineSettings& s) noexcept
{
    return { s.widthDb, s.spaceDb, s.shuffleHz, (double) s.lowMono, s.attackDb, s.lengthMs, s.focus, s.drive };
}

bool Engine::hasPlayed (const EngineSettings& s) const noexcept
{
    const auto sound = soundOf (s);
    for (size_t k = 0; k < kSoundValues; ++k)
        if (sound[k] != lastSound[k].load())
            return false;
    return true;
}

const double* Engine::processInput (const double* const* in, int n) noexcept
{
    double largest = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double l = in[0][i], r = isStereo ? in[1][i] : l;
        dry[0].push (l);
        dry[1].push (r);
        dryLate[0][(size_t) i] = dry[0].ago (latency);
        dryLate[1][(size_t) i] = dry[1].ago (latency);

        midPast.push (isStereo ? 0.5 * (l + r) : l);
        sidePast.push (isStereo ? 0.5 * (l - r) : 0.0);

        // three bands that add up to the signal itself, `splitDelay` samples ago
        double now[2][kNumBands] {};
        for (int q = 0; q < (isStereo ? 2 : 1); ++q)
        {
            const auto& past = q == 0 ? midPast : sidePast;
            const double a = split[q][0].process (past.ago (0)), b = split[q][1].process (past.ago (splitLate));
            now[q][0] = a;
            now[q][1] = b - a;
            now[q][2] = past.ago (splitDelay) - b;
            for (int k = 0; k < kNumBands; ++k)
                bandPast[q][k].push (now[q][k]);
        }

        // the onsets: what is added to the mid, and by how much the side is raised for sounds that lie between the centre and a side
        double centre = midPast.ago (splitDelay + look);
        for (int k = 0; k < kNumBands; ++k)
        {
            double em = 0.0, es = 0.0;
            onset[k].process (now[0][k], now[1][k], em, es);
            onsetPast[0][k].push (em);
            onsetPast[1][k].push (es);
            em = onsetPast[0][k].ago (onsetWait[k]);
            es = onsetPast[1][k].ago (onsetWait[k]);
            const double db = attack[k].next();
            shareGain[k].push (db != 0.0 && es > 0.0 ? dbToGain (db * es) - 1.0 : 0.0);
            if (db == 0.0)
                continue;
            if (em > 0.0)
            {
                centre += (dbToGain (db * em) - 1.0) * bandPast[0][k].ago (look);
                if (std::abs (db * em) > std::abs (largest))
                    largest = db * em;
            }
        }
        midDone.push (centre);
        mid[(size_t) i] = midDone.ago (midWait - driveDelay);
        midLate[(size_t) i] = midDone.ago (midWait);

        if (isStereo)
        {
            const double shelf = space.next(), w = width.next();
            double changed[kNumBands] = {};
            double y = filters[current].process (sidePast, shelf, changed);
            if (fadeLeft > 0)
            {
                double before[kNumBands] = {};
                const double old = filters[1 - current].process (sidePast, shelf, before);
                const double f = smooth01 ((double) fadeLeft / (fadeSamples + 1));
                y += (old - y) * f;
                for (int k = 0; k < kNumBands; ++k)
                    changed[k] += (before[k] - changed[k]) * f;
                --fadeLeft;
            }
            double share = 0.0;
            for (int k = 0; k < kNumBands; ++k)
                share += shareGain[k].ago (shareWait) * (bandPast[1][k].ago (look + shareWait) + changed[k]);
            side[(size_t) i] = w * (y + share);
        }

        gainNow[(size_t) i] = driveGain.next();
        makeUpNow[(size_t) i] = driveMakeUp.next();
        weightNow[(size_t) i] = driveWeight.next();
    }
    attackDb = largest;
    return mid.data();
}

void Engine::processDrive (double* x, int nInternal) noexcept
{
    double addedSum = 0.0, inSum = 0.0;
    for (int j = 0; j < nInternal; ++j)
    {
        const auto i = (size_t) (j / driveFactor);
        const double u = x[j], w = weightNow[i];
        double y = w > 0.0 ? DriveCurve::added (u, gainNow[i], makeUpNow[i], w) : 0.0;
        y = driveHp.process (y);
        if (driveTopUp > 0)
        {
            std::swap (y, topUp[(size_t) topUpPos]);
            if (++topUpPos == driveTopUp)
                topUpPos = 0;
        }
        addedSum += y * y;
        inSum += u * u;
        x[j] = y;
    }
    drivenDb = inSum > 1.0e-12 * nInternal && addedSum > 0.0 ? std::max (-120.0, 10.0 * std::log10 (addedSum / inSum)) : -120.0;
    if (! (std::isfinite (driveHp.z1) && std::isfinite (driveHp.z2)))
        driveHp.reset();
}

void Engine::processOutput (const double* added, double* const* out, int n) noexcept
{
    for (int i = 0; i < n; ++i)
    {
        const double m = midLate[(size_t) i] + (added != nullptr ? added[i] : 0.0);
        const double s = isStereo ? side[(size_t) i] : 0.0;
        const double g = output.next(), cm = listenMid.next(), cl = listenLeft.next(), cr = listenRight.next();
        const double l = m + s, r = m - s;
        out[0][i] = g * (cm * m + cl * s);
        if (isStereo)
            out[1][i] = g * (cm * m + cr * s);

        // for MATCH and the display: the input and the output before OUTPUT and the listening switch
        const double pair[2][2] = { { dryLate[0][(size_t) i], dryLate[1][(size_t) i] }, { l, r } };
        for (int q = 0; q < 2; ++q)
        {
            const double a = weigh[q][0].process (pair[q][0]), b = isStereo ? weigh[q][1].process (pair[q][1]) : a;
            hopSum[q][0] += 0.25 * (a + b) * (a + b);
            hopSum[q][1] += 0.25 * (a - b) * (a - b);
        }
        if (++hopFill >= hopSamples)
        {
            const auto h = hopsWritten.load (std::memory_order_relaxed);
            for (int q = 0; q < 2; ++q)
                for (int k = 0; k < 2; ++k)
                {
                    power[q][k][h % (std::uint32_t) kHops].store ((float) (hopSum[q][k] / hopFill), std::memory_order_relaxed);
                    hopSum[q][k] = 0.0;
                }
            hopFill = 0;
            hopsWritten.store (h + 1);
        }
        if (++scopeCount >= scopeStep)
        {
            scopeCount = 0;
            const auto w = scopeWritten.load (std::memory_order_relaxed);
            for (int q = 0; q < 2; ++q)
                for (int c = 0; c < 2; ++c)
                    scope[q * 2 + c][w & (std::uint32_t) (kScopeLength - 1)].store ((float) pair[q][c], std::memory_order_relaxed);
            scopeWritten.store (w + 1);
        }
    }
    for (auto& q : weigh)
        for (auto& k : q)
            if (! (std::isfinite (k.shelf.z1) && std::isfinite (k.highPass.z1)))
                k.reset();
}

bool Engine::loudnessChange (double& db, double& seconds) const noexcept
{
    const auto written = hopsWritten.load(), from = hopsValidFrom.load();
    db = seconds = 0.0;
    if ((std::int32_t) (written - from) <= 0)
        return false;
    const int count = (int) std::min<std::uint32_t> (written - from, (std::uint32_t) kHops);
    double in[kHops], out[kHops], loudest = 0.0;
    for (int k = 0; k < count; ++k)
    {
        const auto h = (written - 1 - (std::uint32_t) k) % (std::uint32_t) kHops;
        in[k] = (double) power[0][0][h].load (std::memory_order_relaxed) + (double) power[0][1][h].load (std::memory_order_relaxed);
        out[k] = (double) power[1][0][h].load (std::memory_order_relaxed) + (double) power[1][1][h].load (std::memory_order_relaxed);
        loudest = std::max (loudest, in[k]);
    }
    // the parts that are playing: over -70 LUFS and at most 20 dB under the loudest
    double a = 0.0, b = 0.0;
    int since = 0;                                    // how many parts ago the first of them began
    for (int k = 0; k < count; ++k)
        if (in[k] > 0.5 * 1.17e-7 && in[k] > 0.01 * loudest)      // (left and right together have twice this power)
        {
            a += in[k];
            b += out[k];
            since = k + 1;
        }
    seconds = since * kHopSeconds;
    if (since == 0 || ! (b > 0.0))
        return false;
    db = 10.0 * std::log10 (b / a);
    return true;
}

} // namespace sensu
