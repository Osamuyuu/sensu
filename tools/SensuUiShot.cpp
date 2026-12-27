// Renders the real Sensu editor (the same sources as the plug-in) to PNG while feeding audio, and runs interaction
// and geometry tests on it, so the GUI can be checked without a DAW or a window.
// The displays are driven with a simulated clock (MainView::tick), not the 60 Hz timer, and the processors' own
// millisecond clock (Undo steps, a reset() during the fade to Bypass) is replaced by fakeMs below: no check depends
// on the wall clock or on how fast the machine is. settle() is the one real wait (a dismissed window closing).
// usage: SensuUiShot out_prefix [settle ms]
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iostream>
#include <new>
#include <string>
#include <vector>
#if JUCE_WINDOWS
 #include <share.h>
#endif

#include "../Source/PluginEditor.h"
#include "../Source/PluginProcessor.h"
#include "SensuUiMeasure.h"

// Every new object starts from bytes that make a NaN of a float and nonsense of a number: a member that nobody has set shows
// up here on every machine, not only on the one whose memory happened not to be empty.
void* operator new (std::size_t size)
{
    auto* p = std::malloc (size > 0 ? size : 1);
    if (p == nullptr)
        throw std::bad_alloc();
    return std::memset (p, 0xff, size);
}
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }

using namespace juce;
using namespace sensu;

static void say (const String& s) { std::cout << s.toStdString() << std::endl; }

#if JUCE_WINDOWS
std::vector<std::string> sensuHostArguments();   // tools/SensuHostArgs.cpp: the command line as UTF-8 (main()'s argv is in the system code page)
#endif

// the processors' clock in these tests: it moves only when a test moves it
static uint32 fakeMs = 5000000;
static uint32 fakeClock() { return fakeMs; }

static Image snapshot (Component& c) { return c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f); }

static bool savePng (const Image& img, const File& f)
{
    FileOutputStream os (f);
    if (! os.openedOk())
        return false;
    os.setPosition (0);
    os.truncate();
    PNGImageFormat png;
    if (! png.writeImageToStream (img, os))
        return false;
    os.flush();
    if (os.getStatus().failed())
        return false;
    say ("wrote " + f.getFullPathName() + " (" + String (img.getWidth()) + "x" + String (img.getHeight()) + ")");
    return true;
}

// Music-like test signal: hits in the centre, a voice-like tone, and on the sides two pads that have little in common.
static AudioBuffer<float> makeSignal (double sr, double seconds)
{
    const int n = (int) (sr * seconds);
    AudioBuffer<float> b (2, n);
    const double tau = MathConstants<double>::twoPi;
    Random rng (7);
    double ph = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr, k = std::fmod (t, 0.5), s = std::fmod (t + 0.25, 0.5);
        const double kick = 0.55 * std::sin (tau * (50.0 * k + 2.7 * (1.0 - std::exp (-k / 0.03)))) * std::exp (-k / 0.08);
        const double snare = (0.2 * std::sin (tau * 190.0 * s) + 0.16 * (2.0 * rng.nextDouble() - 1.0)) * std::exp (-s / 0.05);
        ph += tau * (196.0 + 4.0 * std::sin (tau * 5.0 * t)) / sr;
        double voice = 0.0, padL = 0.0, padR = 0.0;
        for (int h = 1; h <= 10; ++h)
            voice += std::sin (h * ph) / h;
        for (double f : { 261.6, 329.6, 392.0, 523.3 })
        {
            padL += std::sin (tau * f * 1.002 * t + f);
            padR += std::sin (tau * f * 0.998 * t + 2.0 * f);
        }
        const double c = kick + snare + 0.09 * voice;
        b.setSample (0, i, (float) (c + 0.03 * padL));
        b.setSample (1, i, (float) (c + 0.03 * padR));
    }
    return b;
}

struct GestureCounter : AudioProcessorParameter::Listener
{
    int begun = 0, ended = 0;
    void parameterValueChanged (int, float) override {}
    void parameterGestureChanged (int, bool starting) override { (starting ? begun : ended)++; }
};

/** Counts how often the host is told that the saved state has changed (what is saved but is no parameter). */
struct HostListener : AudioProcessorListener
{
    int stateChanges = 0;
    void audioProcessorParameterChanged (AudioProcessor*, int, float) override {}
    void audioProcessorChanged (AudioProcessor*, const ChangeDetails& d) override { if (d.nonParameterStateChanged) ++stateChanges; }
};

/** Runs something whenever one parameter changes, from inside the change. */
struct OnChange : AudioProcessorParameter::Listener
{
    std::function<void()> run;
    void parameterValueChanged (int, float) override { if (run) run(); }
    void parameterGestureChanged (int, bool) override {}
};

static void collectLabels (Component& c, Array<Label*>& out)
{
    for (auto* ch : c.getChildren())
    {
        if (auto* l = dynamic_cast<Label*> (ch))
            out.add (l);
        collectLabels (*ch, out);
    }
}

// names of products and companies that must not appear, put together here from pieces so that this file does not contain them
static StringArray brandPieces()
{
    StringArray s;
    s.add (String ("S") + "SL");
    s.add (String ("Solid") + " State");
    s.add (String ("Fus") + "ion");
    s.add (String ("Ne") + "ve");
    s.add (String ("Wav") + "es");
    s.add (String ("Izo") + "tope");
    s.add (String ("Oz") + "one");
    return s;
}

static int brandHits (const String& text)
{
    int n = 0;
    for (const auto& b : brandPieces())
        if (text.containsIgnoreCase (b))
            ++n;
    return n;
}

static int processorTests();      // at the end of this file

int main ([[maybe_unused]] int argc, [[maybe_unused]] char* argv[])
{
    ScopedJuceInitialiser_GUI init;
    StringArray args;
   #if JUCE_WINDOWS
    for (const auto& s : sensuHostArguments())
        args.add (String::fromUTF8 (s.c_str()));
   #else
    for (int i = 0; i < argc; ++i)
        args.add (String::fromUTF8 (argv[i]));
   #endif
    if (args.size() < 2) { say ("usage: SensuUiShot out_prefix [settle ms]"); return 1; }
    const String prefix (args[1]);
    const int settleMs = args.size() > 2 ? jmax (1, args[2].getIntValue()) : 60;

    // the settings the test saves go to a temp file, not to the user's real settings
    const File realSettings = ThemeManager::getSettingsFile();
    const bool realExisted = realSettings.existsAsFile();
    const Time realTime = realSettings.getLastModificationTime();
    say ("real settings file (not touched): " + realSettings.getFullPathName() + (realExisted ? " (exists)" : " (none)"));
    const File testRoot = File::getSpecialLocation (File::tempDirectory)
                              .getChildFile ("SensuUiShot_" + String::toHexString (Random::getSystemRandom().nextInt64()));
    testRoot.createDirectory();
    const File testSettings = testRoot.getChildFile ("Sensu.settings");
    ThemeManager::setSettingsFileForTesting (testSettings);
    // the size of this computer's screen has no say in the pictures and sizes measured here
    SensuAudioProcessorEditor::setWorkAreaForTesting ({ 0, 0, 10000, 10000 });

    const double sr = 48000.0;
    const int block = 512;
    auto signal = makeSignal (sr, 8.0);
    const int len = signal.getNumSamples();

    int fails = 0;
    auto num = [] (float v) { return v != 0.0f && std::abs (v) < 5.0e-4f ? String (v, 2, true) : String (v, 3); };
    auto check = [&] (const String& what, float got, float want, float tol)
    {
        const bool ok = std::abs (got - want) <= tol;
        if (! ok) ++fails;
        say (String (ok ? "  PASS " : "  FAIL ") + what + ": got " + num (got) + ", want " + num (want));
    };
    auto check1 = [&] (const String& what, bool ok)
    {
        if (! ok) ++fails;
        say (String (ok ? "  PASS " : "  FAIL ") + what);
    };
    auto checkText = [&] (const String& what, const String& got, const String& want)
    {
        const bool ok = got == want;
        if (! ok) ++fails;
        say (String (ok ? "  PASS " : "  FAIL ") + what + ": '" + got + "'" + (ok ? String() : ", want '" + want + "'"));
    };

    //==========================================================================================================
    say ("processor tests:");
    {
        SensuAudioProcessor raw;
        AudioBuffer<float> buf (2, 300);
        for (int i = 0; i < 300; ++i)
            for (int c = 0; c < 2; ++c)
                buf.setSample (c, i, 0.25f);
        MidiBuffer m;
        raw.processBlock (buf, m);
        check ("processBlock before prepareToPlay returns, audio untouched", buf.getMagnitude (0, 300), 0.25f, 0.0f);
        check ("no presets: one entry", (float) raw.getNumPrograms(), 1.0f, 0.0f);
        checkText ("... named", raw.getProgramName (0), "None");
        checkText ("tail length", String (raw.getTailLengthSeconds(), 2), "0.50");
    }

    auto makeProc = [&] (int blk, std::function<void (SensuAudioProcessor&)> setup)
    {
        auto p = std::make_unique<SensuAudioProcessor>();
        p->setPlayConfigDetails (2, 2, sr, blk);
        p->setClockForTesting (fakeClock);
        if (setup) setup (*p);
        p->prepareToPlay (sr, blk);
        return p;
    };
    auto setRaw = [] (SensuAudioProcessor& p, const String& id, float plain)
    {
        auto* prm = p.apvts.getParameter (id);
        prm->setValueNotifyingHost (prm->convertTo0to1 (plain));
    };

    // U17 reset(): what a host calls between two renders without prepareToPlay(). Nothing of the earlier audio is left.
    {
        struct Setting { const char* name; std::function<void (SensuAudioProcessor&)> fn; };
        const Setting settings[] = {
            { "WIDTH +9, SPACE +9, LOW MONO", [&] (SensuAudioProcessor& p) { setRaw (p, pid::width, 9.0f); setRaw (p, pid::space, 9.0f); setRaw (p, pid::lowMono, 1.0f); } },
            { "Bypass", [&] (SensuAudioProcessor& p) { setRaw (p, pid::bypass, 1.0f); setRaw (p, pid::width, 9.0f); } },
            { "ATTACK +12, LENGTH 100", [&] (SensuAudioProcessor& p) { setRaw (p, pid::attack, 12.0f); setRaw (p, pid::length, 100.0f); } },
            { "DRIVE 100", [&] (SensuAudioProcessor& p) { setRaw (p, pid::drive, 100.0f); } },
            { "everything, OUTPUT +6, Bypass", [&] (SensuAudioProcessor& p) { for (auto* id : { &pid::width, &pid::attack, &pid::output }) setRaw (p, *id, 6.0f);
                                                                             setRaw (p, pid::drive, 50.0f); setRaw (p, pid::bypass, 1.0f); } } };
        for (const auto& st : settings)
        {
            auto used = makeProc (block, st.fn), fresh = makeProc (block, st.fn);
            AudioBuffer<float> buf (2, block);
            MidiBuffer m;
            for (int k = 0; k < 200; ++k)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < block; ++i)
                        buf.setSample (c, i, (c == 0 ? 0.8f : 0.3f) * (float) std::sin (0.03 * (k * block + i)));
                fakeMs += 11;
                used->processBlock (buf, m);
            }
            check1 (String ("U17 ") + st.name + ": the earlier audio came out (the test has something to forget)", buf.getMagnitude (0, block) > 1.0e-4f);
            used->reset();
            AudioBuffer<float> a (2, block), b (2, block);
            a.clear();
            b.clear();
            used->processBlock (a, m);
            fresh->processBlock (b, m);
            check (String ("U17 ") + st.name + ": silence after reset(): nothing of the earlier audio (peak)", a.getMagnitude (0, block), 0.0f, 0.0f);
            float diff = 0.0f;
            for (int k = 0; k < 60; ++k)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < block; ++i)
                    {
                        const float v = 0.5f * (float) std::sin (0.07 * (k * block + i)) * (c == 0 ? 1.0f : 0.6f);
                        a.setSample (c, i, v);
                        b.setSample (c, i, v);
                    }
                used->processBlock (a, m);
                fresh->processBlock (b, m);
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < block; ++i)
                        diff = jmax (diff, std::abs (a.getSample (c, i) - b.getSample (c, i)));
            }
            check (String ("U17 ") + st.name + ": after reset() the output of a new instance (max difference)", diff, 0.0f, 0.0f);
        }
    }
    // reset() while the audio runs, right after Bypass was switched on (JUCE's Audio Unit wrapper does this when the
    // host bypasses through the Audio Unit's bypass property): the 20 ms cross-fade stays as it is, no gap, no jump
    {
        auto setup = [&] (SensuAudioProcessor& p) { setRaw (p, pid::width, 9.0f); setRaw (p, pid::drive, 40.0f); };
        auto withReset = makeProc (block, setup), without = makeProc (block, setup);
        const int lat = withReset->getLatencySamples();
        AudioBuffer<float> a (2, block), b (2, block);
        MidiBuffer m;
        auto feed = [&] (int k)
        {
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < block; ++i)
                {
                    const float v = 0.8f * (float) std::sin (0.1 * (k * block + i));
                    a.setSample (c, i, c == 0 ? v : -0.4f * v);
                    b.setSample (c, i, c == 0 ? v : -0.4f * v);
                }
            fakeMs += 12;   // the blocks come in real time (512 samples = 10.7 ms)
            withReset->processBlock (a, m);
            without->processBlock (b, m);
        };
        float steadyJump = 0.0f, last = 0.0f;
        for (int k = 0; k < 400; ++k)
        {
            feed (k);
            if (k >= 300)
                for (int i = 0; i < block; ++i)
                {
                    if (k > 300 || i > 0)
                        steadyJump = jmax (steadyJump, std::abs (a.getSample (0, i) - last));
                    last = a.getSample (0, i);
                }
        }
        withReset->apvts.getParameter (pid::bypass)->setValueNotifyingHost (1.0f);
        without->apvts.getParameter (pid::bypass)->setValueNotifyingHost (1.0f);
        withReset->reset();
        float diff = 0.0f, jump = 0.0f, headPeak = 0.0f, dryErr = 0.0f;
        for (int k = 400; k < 406; ++k)
        {
            feed (k);
            for (int i = 0; i < block; ++i)
            {
                const int pos = (k - 400) * block + i;
                diff = jmax (diff, std::abs (a.getSample (0, i) - b.getSample (0, i)), std::abs (a.getSample (1, i) - b.getSample (1, i)));
                jump = jmax (jump, std::abs (a.getSample (0, i) - last));
                last = a.getSample (0, i);
                if (pos < lat)
                    headPeak = jmax (headPeak, std::abs (a.getSample (0, i)));
                if (k == 405)
                    dryErr = jmax (dryErr, std::abs (a.getSample (0, i) - 0.8f * (float) std::sin (0.1 * (k * block + i - lat))));
            }
        }
        check1 ("U17 Bypass on + reset() while playing: no gap in the first " + String (lat) + " samples (peak " + String (headPeak, 3) + ")", headPeak > 0.05f);
        check1 ("U17 ... no jump: largest step " + String (jump, 4) + " against " + String (steadyJump, 4) + " before",
                jump <= jmax (steadyJump, 0.8f * 0.1f) * 1.05f);
        check ("U17 ... the same output as the switch without reset() (max difference)", diff, 0.0f, 0.0f);
        check ("U17 ... 60 ms later the output is the input, delayed by the latency (max error)", dryErr, 0.0f, 1.0e-6f);
    }
    // The same reset() (Bypass on, its fade not finished) also comes while the audio is stopped. The next block tells
    // the two apart: less than half a second more than one block after the last one, the audio has carried on and
    // nothing is cleared; later, the audio had stopped and everything is cleared before that block. If nothing has
    // been processed since an earlier reset(), it is carried out at once.
    {
        struct Case { const char* name; int blk; uint32 resetAfterMs, nextBlockAfterMs; bool cleared; bool hostResetFirst = false; };
        const Case cases[] = {
            { "audio stopped, Bypass on + reset() at once, next render 2 s later", 512, 0, 2000, true },
            { "audio stopped for 60 s, Bypass on + reset() just before the next render", 512, 60000, 60000, true },
            { "Bypass on + reset(), next block 0.6 s after the last (blocks of 512)", 512, 0, 600, true },
            { "Bypass on + reset(), next block 0.4 s after the last (blocks of 512): a late block", 512, 0, 400, false },
            { "Bypass on + reset(), blocks of 32768 (0.68 s), next block 1.0 s after the last", 32768, 0, 1000, false },
            { "Bypass on + reset(), blocks of 32768 (0.68 s), next block 1.3 s after the last", 32768, 0, 1300, true },
            { "host reset() with Bypass off, then Bypass on + reset(), next block 0.1 s after the last", 512, 0, 100, true, true } };
        for (const auto& cs : cases)
        {
            const int blk = cs.blk;
            const uint32 blkMs = (uint32) std::ceil (1000.0 * blk / sr);
            auto make = [&] (bool bypassOn)
            {
                return makeProc (blk, [&] (SensuAudioProcessor& p)
                {
                    setRaw (p, pid::width, 9.0f);
                    setRaw (p, pid::attack, 12.0f);
                    setRaw (p, pid::drive, 60.0f);
                    setRaw (p, pid::bypass, bypassOn ? 1.0f : 0.0f);
                });
            };
            auto used = make (false), ref = make (cs.cleared);
            const String name (cs.name);
            const int lat = used->getLatencySamples();
            AudioBuffer<float> a (2, blk), b (2, blk);
            MidiBuffer m;
            auto sine = [&] (AudioBuffer<float>& buf, int k, float amp, double w)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < blk; ++i)
                        buf.setSample (c, i, (c == 0 ? amp : -0.4f * amp) * (float) std::sin (w * ((double) k * blk + i)));
            };
            float diff = 0.0f;
            auto compare = [&]
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < blk; ++i)
                        diff = jmax (diff, std::abs (a.getSample (c, i) - b.getSample (c, i)));
            };
            const int nIn = (int) std::ceil (2.3 * sr / blk);
            for (int k = 0; k < nIn; ++k)
            {
                fakeMs += blkMs;
                sine (a, k, 0.8f, 0.1);
                used->processBlock (a, m);
                if (! cs.cleared)
                {
                    sine (b, k, 0.8f, 0.1);
                    ref->processBlock (b, m);
                }
            }
            check1 ("U17 " + name + ": the earlier audio came out (the test has something to forget)", a.getMagnitude (0, blk) > 1.0e-4f);
            fakeMs += cs.resetAfterMs;
            if (cs.hostResetFirst)
                used->reset();
            used->apvts.getParameter (pid::bypass)->setValueNotifyingHost (1.0f);
            used->reset();
            if (! cs.cleared)
                ref->apvts.getParameter (pid::bypass)->setValueNotifyingHost (1.0f);
            fakeMs += cs.nextBlockAfterMs - cs.resetAfterMs;
            if (cs.cleared)
            {
                if (! cs.hostResetFirst)
                {
                    const int nSilent = (lat + (int) std::ceil (0.02 * sr)) / blk + 1;
                    float peak = 0.0f;
                    for (int k = 0; k < nSilent; ++k)
                    {
                        a.clear();
                        b.clear();
                        used->processBlock (a, m);
                        ref->processBlock (b, m);
                        peak = jmax (peak, a.getMagnitude (0, blk));
                        fakeMs += blkMs;
                    }
                    check ("U17 " + name + ": silence in gives silence out (peak)", peak, 0.0f, 0.0f);
                }
                for (int k = 0; k < (int) std::ceil (0.5 * sr / blk); ++k)
                {
                    sine (a, k, 0.5f, 0.07);
                    sine (b, k, 0.5f, 0.07);
                    used->processBlock (a, m);
                    ref->processBlock (b, m);
                    compare();
                    fakeMs += blkMs;
                }
                check ("U17 " + name + ": then the output of a new instance with Bypass on (max difference)", diff, 0.0f, 0.0f);
            }
            else
            {
                for (int k = nIn; k < nIn + (int) std::ceil (0.1 * sr / blk) + 1; ++k)
                {
                    sine (a, k, 0.8f, 0.1);
                    sine (b, k, 0.8f, 0.1);
                    used->processBlock (a, m);
                    ref->processBlock (b, m);
                    compare();
                    fakeMs += blkMs;
                }
                check ("U17 " + name + ": nothing cleared, the output of the switch without reset() (max difference)", diff, 0.0f, 0.0f);
            }
        }
    }

    // K4 state: a parameter missing from a saved state goes to its default; both A / B slots are saved and restored;
    // data that is not a Sensu state changes nothing
    {
        auto p = makeProc (block, nullptr);
        setRaw (*p, pid::lowMono, 3.0f);
        setRaw (*p, pid::listen, 2.0f);
        setRaw (*p, pid::drive, 60.0f);
        MemoryBlock mb;
        p->getStateInformation (mb);
        auto xml = AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        check1 ("K4 the state is a SensuState (version 1)", xml != nullptr && xml->hasTagName ("SensuState") && xml->getIntAttribute ("version") == 1);
        if (xml != nullptr)
            if (auto* st = xml->getChildByName ("SENSU"))
                for (auto* e : st->getChildIterator())
                    if (e->getStringAttribute ("id") == pid::drive)
                    {
                        st->removeChildElement (e, true);
                        break;
                    }
        MemoryBlock edited;
        AudioProcessor::copyXmlToBinary (*xml, edited);
        auto q = makeProc (block, nullptr);
        setRaw (*q, pid::drive, 90.0f);
        setRaw (*q, pid::listen, 1.0f);
        q->setStateInformation (edited.getData(), (int) edited.getSize());
        auto getQ = [&] (const String& id) { auto* prm = q->apvts.getParameter (id); return prm->convertFrom0to1 (prm->getValue()); };
        check ("K4 a state without Drive: Drive to its default (%)", getQ (pid::drive), 0.0f, 1.0e-4f);
        check ("K4 ... the rest as saved (Low Mono position)", getQ (pid::lowMono), 3.0f, 0.0f);
        check ("K4 ... LISTEN was on SIDE when it was saved, and on MONO here: a project opens in stereo", getQ (pid::listen), 0.0f, 0.0f);
        check ("K4 ... saving it did not switch the listening off", p->apvts.getRawParameterValue (pid::listen)->load(), 2.0f, 0.0f);

        // A / B: two slots in the state
        auto r = makeProc (block, nullptr);
        r->setActiveSlot (1);
        setRaw (*r, pid::lowMono, 4.0f);
        setRaw (*r, pid::shuffle, 400.0f);
        r->setActiveSlot (0);
        setRaw (*r, pid::lowMono, 0.0f);
        MemoryBlock ab;
        r->getStateInformation (ab);
        auto s2 = makeProc (block, nullptr);
        s2->setStateInformation (ab.getData(), (int) ab.getSize());
        auto getS = [&] (const String& id) { auto* prm = s2->apvts.getParameter (id); return prm->convertFrom0to1 (prm->getValue()); };
        check1 ("K4 a loaded state has no undo history", ! s2->canUndo() && ! s2->canRedo() && s2->getHistorySizeForTesting() == 0);
        check ("K4 A / B: slot A loaded (Low Mono position)", getS (pid::lowMono), 0.0f, 0.0f);
        check ("K4 ... active slot A", (float) s2->getActiveSlot(), 0.0f, 0.0f);
        s2->setActiveSlot (1);
        check ("K4 ... switching to B gives B's position", getS (pid::lowMono), 4.0f, 0.0f);
        check ("K4 ... and B's Shuffle (Hz)", getS (pid::shuffle), 400.0f, 1.0f);

        MemoryBlock before;
        s2->getStateInformation (before);
        Random rng (99);
        for (int k = 0; k < 20; ++k)
        {
            MemoryBlock junk ((size_t) (1 + rng.nextInt (400)));
            for (size_t i = 0; i < junk.getSize(); ++i)
                junk[i] = (char) rng.nextInt (256);
            s2->setStateInformation (junk.getData(), (int) junk.getSize());
        }
        juce::XmlElement other ("OtherState");
        other.setAttribute ("version", 1);
        MemoryBlock otherData;
        AudioProcessor::copyXmlToBinary (other, otherData);
        s2->setStateInformation (otherData.getData(), (int) otherData.getSize());
        MemoryBlock after;
        s2->getStateInformation (after);
        check1 ("K4 20 blocks of random bytes and a state of another kind change nothing", before == after);
    }
    // K4 a state (or a host) with NaN for a value: the default is taken, there is sound, and nothing passes the NaN on
    {
        auto p = makeProc (block, nullptr);
        MemoryBlock mb;
        p->getStateInformation (mb);
        auto xml = AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        int planted = 0;
        for (auto* e : xml->getChildByName ("SENSU")->getChildWithTagNameIterator ("PARAM"))
            if (StringArray { pid::drive, pid::width, pid::output, pid::shuffle }.contains (e->getStringAttribute ("id")))
            {
                e->setAttribute ("value", "nan");
                ++planted;
            }
        auto* compare = xml->getChildByName ("Compare");
        auto* slotB = compare->createNewChildElement ("Slot");
        slotB->setAttribute ("index", 1);
        slotB->setAttribute (pid::width, "nan");
        slotB->setAttribute (pid::drive, "nan");
        slotB->setAttribute (pid::shuffle, 300.0);
        AudioProcessor::copyXmlToBinary (*xml, mb);
        check ("K4 a state with NaN for four parameters and in slot B (values planted)", (float) planted, 4.0f, 0.0f);
        auto peakAfter = [&] (SensuAudioProcessor& q)
        {
            AudioBuffer<float> buf (2, block);
            MidiBuffer m;
            for (int k = 0; k < 20; ++k)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < block; ++i)
                        buf.setSample (c, i, 0.25f * (float) std::sin (0.05 * (k * block + i)));
                fakeMs += 11;
                q.processBlock (buf, m);
            }
            return buf.getMagnitude (0, block);
        };
        p->setStateInformation (mb.getData(), (int) mb.getSize());
        auto text = [&] (const String& id) { return p->apvts.getParameter (id)->getCurrentValueAsText(); };
        checkText ("K4 ... the four parameters are at their defaults", text (pid::drive) + ", " + text (pid::width) + ", " + text (pid::output) + ", " + text (pid::shuffle),
                   "0 %, 0.0 dB, 0.0 dB, 600 Hz");
        check1 ("K4 ... there is sound", peakAfter (*p) > 0.1f);
        p->setActiveSlot (1);
        checkText ("K4 ... slot B: defaults for the NaNs, its own Shuffle", text (pid::drive) + ", " + text (pid::width) + ", " + text (pid::shuffle), "0 %, 0.0 dB, 300 Hz");
        check1 ("K4 ... and sound", peakAfter (*p) > 0.05f);
        MemoryBlock again;
        p->getStateInformation (again);
        check1 ("K4 ... the state saved again holds no NaN",
                ! AudioProcessor::getXmlFromBinary (again.getData(), (int) again.getSize())->toString().containsIgnoreCase ("nan"));
        for (const auto& id : { pid::drive, pid::width, pid::output, pid::attack, pid::length, pid::shuffle, pid::lowMono, pid::focus })
            p->apvts.getParameter (id)->setValue (std::numeric_limits<float>::quiet_NaN()),
            p->apvts.getRawParameterValue (id)->store (std::numeric_limits<float>::quiet_NaN());
        check1 ("K4 a host setting NaN itself: still sound", peakAfter (*p) > 0.05f);
    }
    // K15 an A / B switch writes its parameters one after the other. A block that is processed in the middle of it (by
    // the audio thread; here, to the same effect every time, from inside the first change) still has the old settings
    // whole: the output is that of the same block processed just before the switch.
    {
        std::vector<float> outputs[2];
        for (int way = 0; way < 2; ++way)
        {
            auto p = makeProc (block, nullptr);
            for (const auto& [id, v] : std::initializer_list<std::pair<String, float>> { { pid::width, 9.0f }, { pid::lowMono, 2.0f }, { pid::drive, 80.0f }, { pid::output, 3.0f } })
                setRaw (*p, id, v);
            p->setActiveSlot (1);
            for (const auto& [id, v] : std::initializer_list<std::pair<String, float>> { { pid::width, -9.0f }, { pid::lowMono, 0.0f }, { pid::drive, 0.0f }, { pid::output, -3.0f } })
                setRaw (*p, id, v);
            p->setActiveSlot (0);
            int pos = 0;
            auto feed = [&] (int blocks)
            {
                AudioBuffer<float> buf (2, block);
                MidiBuffer m;
                for (int k = 0; k < blocks; ++k)
                {
                    for (int i = 0; i < block; ++i, ++pos)
                        for (int c = 0; c < 2; ++c)
                            buf.setSample (c, i, 0.4f * (float) std::sin ((c == 0 ? 0.13 : 0.09) * pos));
                    fakeMs += 11;
                    p->processBlock (buf, m);
                    for (int i = 0; i < block; ++i)
                        outputs[way].push_back (buf.getSample (0, i));
                }
            };
            feed (60);
            OnChange onChange;
            int inside = 0;
            if (way == 0)
                onChange.run = [&] { if (inside++ == 0) feed (1); };
            else
                feed (1);
            p->apvts.getParameter (pid::width)->addListener (&onChange);
            p->setActiveSlot (1);
            p->apvts.getParameter (pid::width)->removeListener (&onChange);
            if (way == 0)
                check ("K15 A / B switch: one block processed between two of its parameter changes", (float) jmin (inside, 1), 1.0f, 0.0f);
            feed (20);
        }
        float diff = 0.0f;
        for (size_t i = 0; i < outputs[0].size(); ++i)
            diff = jmax (diff, std::abs (outputs[0][i] - outputs[1][i]));
        check1 ("K15 ... equally long outputs", outputs[0].size() == outputs[1].size());
        check ("K15 ... that block has the settings from before the switch, whole (max difference)", diff, 0.0f, 0.0f);
    }
    // K16 the sound after an A / B switch, an Undo and a loaded state is, a moment later, the one the plug-in would make had it had
    // these settings all along; on the way there it goes from the one to the other without anything louder than both.
    {
        using Values = std::vector<std::pair<String, float>>;
        struct Case { const char* name; int how; Values a, b; };      // how: 0 A / B, 1 Undo, 2 a state loaded
        const Case cases[] {
            { "A / B: narrow with DRIVE to wide with LOW MONO", 0, { { pid::width, -6.0f }, { pid::drive, 60.0f } }, { { pid::width, 6.0f }, { pid::lowMono, 4.0f }, { pid::space, 6.0f } } },
            { "A / B: ATTACK -12 to +12, OUTPUT -3", 0, { { pid::attack, -12.0f } }, { { pid::attack, 12.0f }, { pid::output, -3.0f } } },
            { "Undo of SPACE 0 to +9", 1, { { pid::space, 9.0f }, { pid::shuffle, 1200.0f } }, { { pid::space, 0.0f }, { pid::shuffle, 1200.0f } } },
            { "state loaded: SHUFFLE 1500 to 150", 2, { { pid::space, 9.0f }, { pid::shuffle, 1500.0f } }, { { pid::space, 9.0f }, { pid::shuffle, 150.0f } } } };
        const int before = 100, after = 100;      // blocks (1.1 s each)
        for (const auto& k : cases)
        {
            auto put = [&] (SensuAudioProcessor& p, const Values& v) { for (const auto& [id, x] : v) setRaw (p, id, x); };
            std::vector<float> y[3][2];                      // switched, A all along, B all along
            for (int way = 0; way < 3; ++way)
            {
                auto p = makeProc (block, nullptr);
                MemoryBlock stateB;
                put (*p, k.b);
                p->getStateInformation (stateB);
                if (way == 0 && k.how == 0)
                {
                    p->setActiveSlot (1);
                    for (auto* prm : p->getParameters())
                        prm->setValueNotifyingHost (prm->getDefaultValue());
                    put (*p, k.a);
                }
                else if (way == 1 || (way == 0 && k.how == 2))
                {
                    p = makeProc (block, nullptr);
                    put (*p, k.a);
                }
                else if (way == 0)      // Undo: the first value is turned from b's to a's before the audio starts
                {
                    auto* prm = p->apvts.getParameter (k.a[0].first);
                    prm->beginChangeGesture();
                    prm->setValueNotifyingHost (prm->convertTo0to1 (k.a[0].second));
                    prm->endChangeGesture();
                }
                p->reset();
                AudioBuffer<float> buf (2, block);
                MidiBuffer m;
                for (int b = 0; b < before + after; ++b)
                {
                    if (b == before && way == 0)
                    {
                        if (k.how == 0) p->setActiveSlot (0);
                        else if (k.how == 1) p->undo();
                        else p->setStateInformation (stateB.getData(), (int) stateB.getSize());
                    }
                    for (int c = 0; c < 2; ++c)
                        buf.copyFrom (c, 0, signal, c, b * block, block);
                    fakeMs += 11;
                    p->processBlock (buf, m);
                    for (int c = 0; c < 2; ++c)
                        y[way][c].insert (y[way][c].end(), buf.getReadPointer (c), buf.getReadPointer (c) + block);
                }
            }
            const size_t at = (size_t) (before * block), later = at + (size_t) (0.12 * sr);
            float apart = 0.0f, off = 0.0f, past = 0.0f;
            for (int c = 0; c < 2; ++c)
                for (size_t i = at; i < y[0][c].size(); ++i)
                {
                    apart = jmax (apart, std::abs (y[1][c][i] - y[2][c][i]));
                    if (i >= later)
                        off = jmax (off, std::abs (y[0][c][i] - y[2][c][i]));
                    else
                        past = jmax (past, y[0][c][i] - jmax (y[1][c][i], y[2][c][i]), jmin (y[1][c][i], y[2][c][i]) - y[0][c][i]);
                }
            check1 (String ("K16 ") + k.name + ": the two settings do differ (by up to " + String (apart, 3) + ")", apart > 0.02f);
            check (String ("K16 ... from 0.12 s on the sound is the new settings' own (largest difference)"), off, 0.0f, 3.0e-4f);
            check (String ("K16 ... and on the way there between the two (furthest past either)"), past, 0.0f, 0.02f);
        }
    }

    //==========================================================================================================
    auto proc = makeProc (block, nullptr);
    GestureCounter gestures;
    for (auto* p : proc->getParameters())
        p->addListener (&gestures);
    std::unique_ptr<AudioProcessorEditor> edOwner (proc->createEditorAndMakeActive());
    auto* ed = dynamic_cast<SensuAudioProcessorEditor*> (edOwner.get());
    auto* view = &ed->getView();
    view->useManualClockForTesting();
    check1 ("first open: the Simple view", currentView() == ViewId::Simple && view->getShownView() == ViewId::Simple && ! testSettings.existsAsFile());
    checkText ("... whose hint bar says what the plug-in is for", view->hintLabel.getText(), ko (u8"Sensu — 좌우를 넓히고, 가운데에서 때리는 소리를 또렷하게 살립니다"));
    // the checks from here to U23 are about the Full view, where everything is
    SharedResourcePointer<ThemeManager>()->setView (ViewId::Full);

    double simMs = 1000.0;
    int audioPos = 0;
    float audioGain = 1.0f;
    auto tickView = [&] (double ms)
    {
        simMs += ms;
        view->tick (simMs);
    };
    auto runAudio = [&] (double seconds)
    {
        AudioBuffer<float> buf (2, block);
        MidiBuffer midi;
        const int total = (int) (seconds * sr);
        for (int done = 0; done < total; done += block)
        {
            if (audioPos + block > len) audioPos = 0;
            for (int c = 0; c < 2; ++c)
                buf.copyFrom (c, 0, signal, c, audioPos, block);
            buf.applyGain (audioGain);
            proc->processBlock (buf, midi);
            audioPos += block;
            fakeMs += 11;
            tickView (1000.0 * block / sr);
        }
    };
    auto settle = [&] { MessageManager::getInstance()->runDispatchLoopUntil (settleMs); };
    auto param = [&] (const String& id) { return proc->apvts.getParameter (id); };
    auto setP = [&] (const String& id, float v) { auto* p = param (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
    auto get = [&] (const String& id) { auto* p = param (id); return p->convertFrom0to1 (p->getValue()); };

    auto src = Desktop::getInstance().getMainMouseSource();
    int64 clock = 1000000;
    auto mk = [&] (Component& c, Point<float> pos, Point<float> down, int clicks, bool dragged, ModifierKeys mods)
    {
        const Time t (++clock);
        return MouseEvent (src, pos, mods, MouseInputSource::defaultPressure, MouseInputSource::defaultOrientation,
                           MouseInputSource::defaultRotation, MouseInputSource::defaultTiltX, MouseInputSource::defaultTiltY,
                           &c, &c, t, down, t, clicks, dragged);
    };
    const ModifierKeys left (ModifierKeys::leftButtonModifier);
    auto dragRaw = [&] (Component& c, Point<float> a, Point<float> b, ModifierKeys mods = ModifierKeys (ModifierKeys::leftButtonModifier))
    {
        c.mouseDown (mk (c, a, a, 1, false, mods));
        for (int s = 1; s <= 8; ++s)
            c.mouseDrag (mk (c, a + (b - a) * ((float) s / 8.0f), a, 1, true, mods));
        c.mouseUp (mk (c, b, a, 1, true, mods));
    };
    auto clickRaw = [&] (Component& c, Point<float> a, ModifierKeys mods = ModifierKeys (ModifierKeys::leftButtonModifier), int clicks = 1)
    {
        c.mouseDown (mk (c, a, a, clicks, false, mods));
        c.mouseUp (mk (c, a, a, clicks, false, mods));
    };
    auto doubleClickRaw = [&] (Component& c, Point<float> a)
    {
        clickRaw (c, a, left, 1);
        clickRaw (c, a, left, 2);
        c.mouseDoubleClick (mk (c, a, a, 2, false, left));
    };
    auto wheelRaw = [&] (Component& c, float delta, bool smooth = false)
    {
        MouseWheelDetails w;
        w.deltaX = 0.0f;
        w.deltaY = delta;
        w.isReversed = false;
        w.isSmooth = smooth;
        w.isInertial = false;
        const auto centre = c.getLocalBounds().toFloat().getCentre();
        c.mouseWheelMove (mk (c, centre, centre, 0, false, ModifierKeys()), w);
    };
    auto typeInto = [&] (ValueWell& v, const String& text)
    {
        v.showEditor();
        if (auto* te = v.getCurrentTextEditor())
            te->setText (text, false);
        v.hideEditor (false);       // what Enter does
    };
    auto centreOf = [] (Component& c) { return c.getLocalBounds().toFloat().getCentre(); };
    auto deg = [] (float radians) { return radians * 180.0f / MathConstants<float>::pi; };

    say ("editor tests (settle " + String (settleMs) + " ms):");

    // ================================================================ U1 sizes
    {
        auto& theme = *SharedResourcePointer<ThemeManager>();
        const int want[5][2] = { { 900, 450 }, { 1200, 600 }, { 1500, 750 }, { 1800, 900 }, { 2400, 1200 } };
        for (int i = 0; i < 5; ++i)
        {
            theme.setScale (kScales[i]);
            const auto img = snapshot (*ed);
            check1 ("U1 scale " + String (juce::roundToInt (kScales[i] * 100.0f)) + " %: window " + String (ed->getWidth()) + " x " + String (ed->getHeight())
                        + ", snapshot " + String (img.getWidth()) + " x " + String (img.getHeight()),
                    ed->getWidth() == want[i][0] && ed->getHeight() == want[i][1] && img.getWidth() == want[i][0] && img.getHeight() == want[i][1]
                        && ed->getWidth() == 2 * ed->getHeight());
        }
        theme.setScale (1.0f);
    }

    // ================================================================ U14 nothing is redrawn at rest
    {
        settle();
        for (int k = 0; k < 20; ++k)
            tickView (16.7);
        const int before = getRedrawCount();
        for (int k = 0; k < 100; ++k)
            tickView (16.7);
        check ("U14 at rest (no audio): redraws of moving parts in 100 ticks", (float) (getRedrawCount() - before), 0.0f, 0.0f);
        check1 ("first open: Sakura theme", currentTheme() == ThemeId::Sakura);
        check1 ("first open: Undo and Redo greyed out", ! view->undoButton.isEnabled() && ! view->redoButton.isEnabled());
        checkText ("version in the hint bar", view->versionLabel.getText(), "Sensu " JucePlugin_VersionString);
        // nothing in the window keeps the keyboard after a click (Enter would press a button instead of reaching the host)
        int keep = 0;
        for (auto* c : view->getChildren())
            if (c->getWantsKeyboardFocus())
                ++keep;
        check ("no button, knob, lever or well wants the keyboard focus", (float) keep, 0.0f, 0.0f);
        checkText ("first open: default hint", view->hintLabel.getText(), MainView::defaultHint());
    }
    view->lowMono->setAnimationForTesting (false);

    // ================================================================ U2 / U2b lettering
    auto textChecks = [&] (const String& label)
    {
        // the panel is drawn again here at the current font width
        {
            Image img (Image::RGB, geo::kWidth, geo::kHeight, true);
            Graphics g (img);
            drawFaceplate (g, pal(), panelLayout (view->getShownView()));
        }
        const auto& texts = engraveLog();
        const auto& at = panelLayout (view->getShownView());
        auto solids = solidsLog();
        for (auto* b : std::initializer_list<Component*> { &view->aButton, &view->bButton, &view->copyButton, &view->undoButton,
                                                           &view->redoButton, &view->simpleButton, &view->fullButton, &view->gearButton,
                                                           &view->monoButton, &view->sideButton, &view->matchButton })
            if (b->isVisible())
                solids.push_back ({ b->getBounds().toFloat(), false, "button" });
        float worstFit = 1.0e9f, minFont = 1.0e9f;
        String worstText;
        for (const auto& t : texts)
        {
            if (t.box.getWidth() - t.neededWidth < worstFit)
            {
                worstFit = t.box.getWidth() - t.neededWidth;
                worstText = t.text;
            }
            minFont = jmin (minFont, t.fontHeight);
        }
        check1 (label + " every text has its room (" + String ((int) texts.size()) + " texts, tightest '" + worstText + "' "
                    + String (worstFit, 1) + " px to spare)", worstFit >= 0.0f);
        check1 (label + " smallest text " + String (minFont, 1) + " px >= " + String (kMinFontHeight, 0), minFont >= kMinFontHeight - 1.0e-3f);
        int overlaps = 0;
        for (size_t i = 0; i < texts.size(); ++i)
            for (size_t j = i + 1; j < texts.size(); ++j)
                if (texts[i].ink.expanded (1.0f).intersects (texts[j].ink))
                {
                    ++overlaps;
                    say ("    text overlap: '" + texts[i].text + "' / '" + texts[j].text + "'");
                }
        check1 (label + " no two texts overlap", overlaps == 0);
        int hits = 0;
        for (const auto& t : texts)
            for (const auto& s : solids)
            {
                if (t.group == "fan" && s.name == "window")
                    continue;
                bool hit;
                if (s.circle)
                {
                    const auto cc = s.r.getCentre();
                    const float rr = s.r.getWidth() * 0.5f + (s.name == "cap" ? 2.0f : 0.0f);
                    const float nx = jlimit (t.ink.getX(), t.ink.getRight(), cc.x), ny = jlimit (t.ink.getY(), t.ink.getBottom(), cc.y);
                    hit = Point<float> (nx, ny).getDistanceFrom (cc) < rr;
                }
                else
                {
                    hit = t.ink.intersects (s.r.expanded (1.0f));
                }
                if (hit)
                {
                    ++hits;
                    say ("    text '" + t.text + "' touches " + s.name + " at " + s.r.toString());
                }
            }
        check1 (label + " no text touches a cap, lever, lamp, screw, well, button, or the window's frame", hits == 0);
        int outside = 0;
        for (const auto& t : texts)
            if (t.ink.getX() < geo::kEar || t.ink.getRight() > (float) geo::kWidth - geo::kEar || t.ink.getBottom() > geo::kHintTop)
            {
                ++outside;
                say ("    outside the panel: " + t.text);
            }
        check1 (label + " every text between the ears and above the hint bar", outside == 0);
        // the longest values fit their wells
        float worstWell = 1.0e9f;
        String worstWellText;
        auto fits = [&] (const String& t, float room, float height)
        {
            const float spare = room - 8.0f - textWidth (uiFont (height, true), t);
            if (spare < worstWell)
            {
                worstWell = spare;
                worstWellText = t;
            }
        };
        for (int k = 0; k < kNumKnobs; ++k)
            for (int i = 0; i <= 200 && view->wells[k]->isVisible(); ++i)
                fits (textForValue (knobSpec (k).paramID, param (knobSpec (k).paramID)->convertFrom0to1 ((float) i / 200.0f)), (float) view->wells[k]->getWidth(), at.knobs[k].valueText);
        if (view->lowMonoWell().isVisible())
            for (const auto& t : lowMonoTexts())
                fits (t, (float) view->lowMonoWell().getWidth(), at.knobs[kNumKnobs].valueText);
        for (auto t : { "+12.0 dB", "-12.0 dB", "-" })
            fits (t, (float) view->loudness.getWidth(), at.valueText);
        check1 (label + " every value fits its well (tightest '" + worstWellText + "' " + String (worstWell, 1) + " px to spare)", worstWell >= 0.0f);
        const auto widest = String::fromUTF8 (u8"180\u00B0");
        check1 (label + " the texts under the fan fit", textWidth (uiFont (at.fan.text, true), (at.simple() ? ko (u8"지금 폭 ") : String ("OUT ")) + widest) <= at.fan.widthBox (true).getWidth()
                                                            && textWidth (uiFont (at.fan.text, true), (at.simple() ? ko (u8"원음 폭 ") : String ("IN ")) + widest) <= at.fan.widthBox (false).getWidth()
                                                            && (! at.simple() || textWidth (uiFont (at.fan.text), FanDisplay::restText()) <= at.fan.row.getWidth()));
        for (auto* b : { &view->undoButton, &view->redoButton, &view->copyButton, &view->simpleButton, &view->fullButton, &view->monoButton, &view->sideButton, &view->matchButton })
            for (const auto& t : { b->getButtonText(), String (b == &view->copyButton ? "Copy to A" : "Full (7)") })
            {
                if (! b->isVisible() || (t == "Full (7)" && b != &view->fullButton))
                    continue;
                const float need = textWidth (view->getLookAndFeel().getTextButtonFont (*b, b->getHeight()), t);
                check1 (label + " '" + t + "' fits its button (" + String (need, 1) + " of " + String (b->getWidth()) + " px)", need <= (float) b->getWidth() - 8.0f);
            }
        for (const auto& t : texts)
            if (t.text.startsWith ("STEREO WIDTH") && view->aButton.isVisible())
                check1 (label + " the line in the header ends well before the buttons (" + String ((float) view->aButton.getX() - t.ink.getRight(), 1) + " px)",
                        (float) view->aButton.getX() - t.ink.getRight() >= 12.0f);
        const float over = textWidth (nameFont (at.nameText), "OVER");
        check1 (label + " OVER fits its red ground (" + String (over, 1) + " of " + String (view->overWord.getWidth()) + " px)", over <= (float) view->overWord.getWidth());
    };
    textChecks ("U2");
    {
        Array<Label*> labels;
        collectLabels (*ed, labels);
        bool allOne = true;
        for (auto* l : labels)
            allOne = allOne && l->getMinimumHorizontalScale() == 1.0f;
        check1 ("U2 no label is squeezed (" + String (labels.size()) + " labels, minimum horizontal scale 1)", allOne);
    }
    setFontStretchForTesting (1.12f);
    textChecks ("U2b font 12 % wider:");
    setFontStretchForTesting (1.0f);
    check1 ("U2b font width back to normal", getFontStretch() == 1.0f
                && std::abs (textWidth (uiFont (16.0f), "LOW MONO") - GlyphArrangement::getStringWidth (Font (FontOptions (uiTypefaceName(), 16.0f, Font::plain)), "LOW MONO")) < 0.01f);
    {
        // drawn again at the normal width for the tests below
        Image img (Image::RGB, geo::kWidth, geo::kHeight, true);
        Graphics g (img);
        drawFaceplate (g, pal(), panelLayout (view->getShownView()));
    }

    // ================================================================ hints (U2: they fit; U13: they start with the name)
    auto allHints = [&] (bool mac)
    {
        StringArray h;
        std::function<void (Component&)> walk = [&] (Component& c)
        {
            if (c.getProperties().contains ("hint"))
                h.add (keyNames (c.getProperties()["hint"].toString(), mac));
            for (auto* ch : c.getChildren())
                walk (*ch);
        };
        walk (*view);
        h.add (MainView::defaultHint());
        h.add (ko (u8"Copy to A — 지금 설정을 A에 그대로 복사합니다 (Undo로 되돌릴 수 있습니다)"));
        h.add (ko (u8"화면에 다 들어오지 않아 창을 100 %로 줄였습니다. 고른 배율(200 %)은 그대로 저장됩니다"));
        h.add (ko (u8"모노 트랙에는 좌우가 없어 쓰이지 않습니다. 스테레오 트랙이나 버스에 걸어 주세요"));
        h.add (ko (u8"MATCH — 소리를 1초 넘게 재생한 뒤에 눌러 주세요 (설정을 바꾸면 그때부터 다시 잽니다)"));
        h.add (ko (u8"MATCH — OUTPUT을 끝까지(-12.0 dB) 돌렸지만 크기 차이가 더 큽니다"));
        h.add (ko (u8"MATCH — OUTPUT을 -12.0 dB로 맞췄습니다. IN을 내렸을 때와 같은 크기입니다"));
        return h;
    };
   #if JUCE_MAC
    constexpr float kWider = 1.0f;            // (this is the wider font)
   #else
    constexpr float kWider = 1.12f;           // room for the wider letters of a Mac's font
   #endif
    {
        const float room = (float) view->hintLabel.getWidth();
        for (bool mac : { false, true })
        {
            const auto hints = allHints (mac);
            float longest = 0.0f;
            String longestText;
            for (const auto& t : hints)
            {
                const float w = textWidth (uiFont (kHintText), t);
                if (w > longest) { longest = w; longestText = t; }
            }
            check1 (String ("U2 hints (") + (mac ? "Mac" : "Windows") + " keys, " + String (hints.size()) + "): longest " + String (longest, 0) + " of "
                        + String (room, 0) + " px (" + String (100.0f * longest / room, 1) + " %), letters " + String (kWider, 2) + " times as wide fit", kWider * longest <= room);
            if (kWider * longest > room)
                say ("    longest: " + longestText);
        }
    }

    // ================================================================ U13 hints name their control
    {
        struct H { Component* c; String name; };
        std::vector<H> want;
        for (int k = 0; k < kNumKnobs; ++k)
        {
            want.push_back ({ view->knobs[k], knobSpec (k).caption });
            want.push_back ({ view->wells[k], knobSpec (k).caption });
        }
        want.push_back ({ view->lowMono.get(), "LOW MONO" });
        want.push_back ({ &view->lowMonoWell(), "LOW MONO" });
        want.push_back ({ view->inLever.get(), "IN" });
        want.push_back ({ &view->overLamp, "OVER" });
        want.push_back ({ &view->loudness, "LOUDNESS" });
        want.push_back ({ &view->matchButton, "MATCH" });
        want.push_back ({ &view->monoButton, "MONO" });
        want.push_back ({ &view->sideButton, "SIDE" });
        want.push_back ({ &view->aButton, "A / B" });
        want.push_back ({ &view->bButton, "A / B" });
        want.push_back ({ &view->copyButton, "Copy to B" });
        want.push_back ({ &view->undoButton, "Undo" });
        want.push_back ({ &view->redoButton, "Redo" });
        want.push_back ({ &view->gearButton, ko (u8"설정(톱니)") });
        int bad = 0;
        for (const auto& w : want)
        {
            const auto h = view->hintFor (w.c);
            if (! h.startsWith (w.name + " "))
            {
                ++bad;
                say ("    hint of " + w.name + ": " + h);
            }
        }
        check1 ("U13 every control's hint starts with its name (" + String ((int) want.size()) + " controls)", bad == 0);
        check1 ("U13 the fan and the bar have hints too", view->hintFor (&view->fan) != MainView::defaultHint() && view->hintFor (&view->correlation) != MainView::defaultHint());
        const auto outHint = view->hintFor (view->knobs[kOutputKnob]);
       #if JUCE_MAC
        check1 ("U13 the Mac build names Cmd", outHint.contains ("Cmd+") && ! outHint.contains ("Ctrl"));
       #else
        check1 ("U13 the Windows build names Ctrl", outHint.contains ("Ctrl+") && ! outHint.contains ("Cmd"));
       #endif
    }

    // where the mouse reaches a control, no other control is in the way: asked pixel by pixel, as the window does it
    auto clickAreas = [&] (const String& label)
    {
        int wrong = 0, reached = 0;
        for (auto* c : view->getChildren())
        {
            if (c == &view->hintLabel || c == &view->versionLabel || c == &view->attackRing || ! c->isVisible())
                continue;
            for (int y = 0; y < c->getHeight(); ++y)
                for (int x = 0; x < c->getWidth(); ++x)
                {
                    if (! c->hitTest (x, y))
                        continue;
                    ++reached;
                    auto* at = view->getComponentAt (c->getPosition() + Point<int> (x, y));
                    if (at != c && ! c->isParentOf (at) && ++wrong <= 5)
                        say ("    " + c->getBounds().toString() + " is covered at " + String (c->getX() + x) + ", " + String (c->getY() + y) + " by "
                             + (at != nullptr ? at->getBounds().toString() : String ("nothing")));
                }
        }
        check1 (label + " no control covers another one's click area (" + String (reached) + " pixels)", wrong == 0 && reached > 50000);
    };
    // where a text engraved on the panel is
    auto engravedInk = [] (const String& start)
    {
        for (const auto& t : engraveLog())
            if (t.text.startsWith (start))
                return t.ink;
        return Rectangle<float>();
    };

    // ================================================================ U3 LOW MONO, the knob with detents
    {
        auto& kn = *view->lowMono;
        int bad = 0;
        for (int i = 0; i < kNumLowMono; ++i)
        {
            setP (pid::lowMono, (float) i);
            if (std::abs (kn.getShownAngleDeg() - lowMonoAngleDeg (i)) > 0.01f || kn.getIndex() != i)
                ++bad;
        }
        check1 ("U3 every position of LOW MONO at its angle, its dot lit", bad == 0);
        bad = 0;
        for (int j = 0; j < 3; ++j)
        {
            setP (pid::lowMono, (float) (kLowMonoLabelAt[j] == 0 ? kNumLowMono - 1 : 0));
            fakeMs += 1000;
            clickRaw (kn, kn.labelCentre (j));
            bad += juce::roundToInt (get (pid::lowMono)) != kLowMonoLabelAt[j] ? 1 : 0;
        }
        check1 ("U3 a click on each number goes there", bad == 0);
        bad = 0;
        for (int i = 0; i < kNumLowMono; ++i)
        {
            setP (pid::lowMono, (float) (i == 0 ? kNumLowMono - 1 : 0));
            fakeMs += 1000;
            clickRaw (kn, kn.dotCentre (i));
            bad += juce::roundToInt (get (pid::lowMono)) != i ? 1 : 0;
        }
        check1 ("U3 a click on each dot goes there", bad == 0);
        setP (pid::lowMono, 2.0f);
        clickRaw (kn, kn.capCentre());
        check ("U3 a click on the cap changes nothing", get (pid::lowMono), 2.0f, 0.0f);
        const float px = SteppedKnob::kPixelsPerStep;
        setP (pid::lowMono, 1.0f);
        dragRaw (kn, kn.capCentre(), kn.capCentre() + Point<float> (0.0f, -2.0f * px - 1.0f));
        check ("U3 dragged up two steps: two positions up", get (pid::lowMono), 3.0f, 0.0f);
        dragRaw (kn, kn.capCentre(), kn.capCentre() + Point<float> (px + 1.0f, 0.0f));
        check ("U3 dragged right one step: one more", get (pid::lowMono), 4.0f, 0.0f);
        dragRaw (kn, kn.capCentre(), kn.capCentre() + Point<float> (0.0f, 40.0f * px));
        check ("U3 dragged far down: OFF", get (pid::lowMono), 0.0f, 0.0f);
        dragRaw (kn, kn.capCentre(), kn.capCentre() + Point<float> (0.0f, -40.0f * px));
        check ("U3 dragged far up: the last", get (pid::lowMono), (float) (kNumLowMono - 1), 0.0f);
        setP (pid::lowMono, 2.0f);
        fakeMs += 1000;
        wheelRaw (kn, 0.5f);
        check ("U3 wheel up one notch", get (pid::lowMono), 3.0f, 0.0f);
        wheelRaw (kn, -0.5f);
        check ("U3 wheel down one notch", get (pid::lowMono), 2.0f, 0.0f);
        for (int j = 0; j < 3; ++j)
            wheelRaw (kn, 0.1f, true);
        check ("U3 a trackpad's 3 x 0.1: one position", get (pid::lowMono), 3.0f, 0.0f);
       #if JUCE_WINDOWS
        // a touchpad's scroll comes as many messages under one notch (120 units; JUCE: 0.5 * units / 256 each)
        auto units = [&] (int u) { wheelRaw (kn, 0.5f * (float) u / 256.0f); };
        setP (pid::lowMono, 2.0f);
        for (int j = 0; j < 9; ++j)
            units (12);
        check ("U3 nine tenths of a notch: nothing yet", get (pid::lowMono), 2.0f, 0.0f);
        units (12);
        check ("U3 the tenth: one position", get (pid::lowMono), 3.0f, 0.0f);
        clock += 2000;
       #endif
        doubleClickRaw (kn, kn.capCentre());
        check ("U3 double-click = OFF", get (pid::lowMono), 0.0f, 0.0f);

        clickAreas ("U3");
    }

    // ================================================================ U4 the turning knobs and their wells
    {
        for (int k = 0; k < kNumKnobs; ++k)
        {
            const auto& s = knobSpec (k);
            int bad = 0;
            for (const auto& [v, text] : s.labels)
            {
                setP (s.paramID, v);
                const float want = geo::kRotaryStart + (geo::kRotaryEnd - geo::kRotaryStart) * param (s.paramID)->getValue();
                const float engraved = knobAngle (k, v) + 2.0f * MathConstants<float>::pi;
                if (std::abs (deg (view->knobs[k]->getPointerAngle() - want)) > 0.1f || std::abs (deg (view->knobs[k]->getPointerAngle() - engraved)) > 0.5f)
                    ++bad;
            }
            check1 ("U4 " + s.caption + ": the pointer stands at each engraved number (" + String ((int) s.labels.size()) + ")", bad == 0);
        }
        struct T { int k; const char* typed; const char* shown; };
        for (auto t : { T { kWidthKnob, "+1.5", "+1.5 dB" }, T { kWidthKnob, "-0", "0.0 dB" }, T { kSpaceKnob, "99", "+9.0 dB" }, T { kShuffleKnob, "1.2k", "1200 Hz" },
                        T { kAttackKnob, "-20", "-12.0 dB" }, T { kLengthKnob, "45", "45 ms" }, T { kFocusKnob, "-30", "Low 30" }, T { kFocusKnob, "high 12", "High 12" },
                        T { kDriveKnob, "37.5", "37.5 %" }, T { kDriveKnob, "150", "100 %" }, T { kOutputKnob, "-1,5 dB", "-1.5 dB" } })
        {
            typeInto (*view->wells[t.k], t.typed);
            checkText ("U4 " + knobSpec (t.k).caption + " typed '" + t.typed + "'", view->wells[t.k]->getText(), t.shown);
        }
        typeInto (view->lowMonoWell(), "105");
        checkText ("U4 LOW MONO typed 105: the nearest position", view->lowMonoWell().getText(), "100 Hz");
        typeInto (view->lowMonoWell(), "off");
        checkText ("U4 LOW MONO typed off", view->lowMonoWell().getText(), "Off");
        auto& dw = *view->wells[kDriveKnob];
        typeInto (dw, "60");
        for (const char* junk : { "", "abc", " ", "-", "%" })
        {
            typeInto (dw, junk);
            check ("U4 DRIVE typed '" + String (junk) + "': unchanged", get (pid::drive), 60.0f, 0.01f);
        }
        checkText ("U4 ... and the well shows the value again", dw.getText(), "60 %");
        // automation moves the parameter while a value for it is being typed: the box stays open and the typed value counts
        {
            dw.showEditor();
            if (auto* te = dw.getCurrentTextEditor())
                te->setText ("42", false);
            setP (pid::drive, 80.0f);
            tickView (16.7);
            check1 ("U4 DRIVE moved by the host while a value is typed: the text box stays", dw.isBeingEdited() && dw.getCurrentTextEditor()->getText() == "42");
            dw.hideEditor (false);
            check ("U4 ... Enter: the typed value", get (pid::drive), 42.0f, 0.01f);
            dw.showEditor();
            if (auto* te = dw.getCurrentTextEditor())
                te->setText ("13", false);
            setP (pid::drive, 70.0f);
            dw.hideEditor (true);      // Esc
            tickView (16.7);
            checkText ("U4 ... Esc: the host's value stays and is shown", dw.getText(), "70 %");
        }
        // Ctrl (Cmd on a Mac) + drag: a tenth of the movement; the key pressed in the middle of a drag: no jump
        for (int k = 0; k < kNumKnobs; ++k)
        {
            auto& kn = *view->knobs[k];
            const String id = knobSpec (k).paramID, nm = "U4 " + knobSpec (k).caption;
            const ModifierKeys fine (ModifierKeys::leftButtonModifier | ModifierKeys::commandModifier);
            auto prop = [&] { return param (id)->getValue(); };
            auto dragUp = [&] (int events, float px, std::function<ModifierKeys (int)> mods)
            {
                param (id)->setValueNotifyingHost (0.3f);
                const float from = prop();
                const auto a = centreOf (kn);
                kn.mouseDown (mk (kn, a, a, 1, false, mods (0)));
                float largest = 0.0f, last = from;
                for (int j = 1; j <= events; ++j)
                {
                    kn.mouseDrag (mk (kn, a + Point<float> (0.0f, -px * (float) j), a, 1, true, mods (j)));
                    largest = jmax (largest, std::abs (prop() - last));
                    last = prop();
                }
                kn.mouseUp (mk (kn, a + Point<float> (0.0f, -px * (float) events), a, 1, true, mods (events)));
                return std::pair<float, float> { prop() - from, largest };
            };
            const float coarse = dragUp (8, 5.0f, [&] (int) { return left; }).first, slow = dragUp (40, 1.0f, [&] (int) { return fine; }).first;
            const auto mid = dragUp (40, 1.0f, [&] (int j) { return j <= 20 ? left : fine; });
            const float tol = 0.007f;            // (steps of 0.1 dB, 1 ms ...)
            check1 (nm + ": 40 px = 16 % of the way, with Ctrl / Cmd a tenth of that, pressed half way 8.8 %, no jump (" + String (coarse, 3) + ", " + String (slow, 3)
                        + ", " + String (mid.first, 3) + ", largest step " + String (mid.second, 3) + ")",
                    std::abs (coarse - 0.16f) < tol && std::abs (slow - 0.016f) < tol && std::abs (mid.first - 0.088f) < tol && mid.second <= 0.0125f);
            fakeMs += 1000;
            setP (id, knobSpec (k).lo);
            kn.mouseDoubleClick (mk (kn, centreOf (kn), centreOf (kn), 2, false, left));
            check (nm + ": double-click = the default", param (id)->getValue(), param (id)->getDefaultValue(), 1.0e-4f);
            fakeMs += 1000;
        }
    }

    // ================================================================ U5 the lever, LISTEN, a mono track
    {
        auto& lv = *view->inLever;
        clickRaw (lv, lv.leverCentre());
        check1 ("U5 IN: a click bypasses, the lever is down", get (pid::bypass) > 0.5f && ! lv.isUp());
        setP (pid::bypass, 0.0f);
        check1 ("U5 ... and follows the host", lv.isUp());
        const int steps = proc->getHistorySizeForTesting();
        auto listen = [&] { return juce::roundToInt (get (pid::listen)); };
        view->monoButton.onClick();
        check1 ("U5 MONO: on, its button lit", listen() == 1 && view->monoButton.getToggleState() && ! view->sideButton.getToggleState());
        view->sideButton.onClick();
        check1 ("U5 SIDE instead", listen() == 2 && ! view->monoButton.getToggleState() && view->sideButton.getToggleState());
        view->sideButton.onClick();
        check1 ("U5 SIDE again: stereo", listen() == 0 && ! view->sideButton.getToggleState());
        setP (pid::listen, 1.0f);
        tickView (16.7);
        check1 ("U5 the host switches it: the button follows", view->monoButton.getToggleState());
        view->monoButton.onClick();
        check ("U5 listening is no undo step", (float) (proc->getHistorySizeForTesting() - steps), 0.0f, 0.0f);
        // on a mono track there are no sides: their controls are greyed and say why; the centre's work
        auto pm = std::make_unique<SensuAudioProcessor>();
        pm->setPlayConfigDetails (1, 1, sr, block);
        pm->prepareToPlay (sr, block);
        std::unique_ptr<AudioProcessorEditor> em (pm->createEditorAndMakeActive());
        auto& vm = dynamic_cast<SensuAudioProcessorEditor*> (em.get())->getView();
        vm.useManualClockForTesting();
        vm.tick (1000.0);
        int wrong = 0;
        for (auto* c : std::initializer_list<Component*> { vm.knobs[kWidthKnob], vm.knobs[kSpaceKnob], vm.knobs[kShuffleKnob], vm.wells[kWidthKnob], vm.lowMono.get(),
                                                           &vm.lowMonoWell(), &vm.monoButton, &vm.sideButton })
            if (c->getAlpha() > kOffAlpha + 0.01f || ! vm.hintFor (c).startsWith (ko (u8"모노 트랙에는")))
                ++wrong;
        for (auto* c : std::initializer_list<Component*> { vm.knobs[kAttackKnob], vm.knobs[kLengthKnob], vm.knobs[kFocusKnob], vm.knobs[kDriveKnob], vm.knobs[kOutputKnob],
                                                           &vm.matchButton, vm.inLever.get() })
            if (c->getAlpha() < 1.0f)
                ++wrong;
        check ("U5 mono track: the sides' controls greyed with a hint that says why, the others clear (wrong ones)", (float) wrong, 0.0f, 0.0f);
        AudioBuffer<float> one (1, block);
        MidiBuffer m;
        for (int k = 0; k < 100; ++k)
        {
            one.copyFrom (0, 0, signal, 0, k * block, block);
            pm->processBlock (one, m);
            vm.tick (1000.0 + 10.7 * (k + 1));
        }
        check ("U5 mono track: the fan stays shut (half its opening, degrees)", vm.fan.getWidthAfter(), 0.0f, 0.01f);
        check ("U5 ... the correlation is +1", vm.correlation.getValue(), 1.0f, 1.0e-4f);
        pm->editorBeingDeleted (em.get());
    }

    // ================================================================ U6 OVER, and a window that is opened later
    {
        for (int k = 0; k < 30; ++k)
            tickView (16.7);
        proc->outPeak.store (1.2f);
        proc->blockCount.fetch_add (1);
        const double t0 = simMs + 1.0;
        view->tick (t0);
        for (int k = 0; k < 60; ++k)
        {
            simMs = t0 + 1499.0 * (k + 1) / 60.0;
            view->tick (simMs);
        }
        check ("U6 OVER at 1499 ms: still full", view->overLamp.getBrightness(), 1.0f, 0.0f);
        simMs = t0 + 1501.0;
        view->tick (simMs);
        check1 ("U6 OVER at 1501 ms: falling (" + String (view->overLamp.getBrightness(), 3) + ")", view->overLamp.getBrightness() < 1.0f);
        auto po = makeProc (block, nullptr);
        AudioBuffer<float> buf (2, block);
        MidiBuffer m;
        int pos = 0;
        auto play = [&] (float gain)
        {
            for (int c = 0; c < 2; ++c)
                buf.copyFrom (c, 0, signal, c, pos, block);
            buf.applyGain (gain);
            pos += block;
            fakeMs += 11;
            po->processBlock (buf, m);
        };
        setRaw (*po, pid::output, 12.0f);
        setRaw (*po, pid::attack, 12.0f);
        for (int k = 0; k < 60; ++k)
            play (1.0f);
        check1 ("U6 the output was over 0 dBFS before the window opened (" + String (po->outPeak.load(), 2) + ")", po->outPeak.load() > 1.0f);
        std::unique_ptr<AudioProcessorEditor> eo (po->createEditorAndMakeActive());
        auto& vo = dynamic_cast<SensuAudioProcessorEditor*> (eo.get())->getView();
        vo.useManualClockForTesting();
        for (int k = 1; k <= 3; ++k)
            vo.tick (1000.0 + 16.7 * k);
        check1 ("U6 ... the window opens with OVER dark, the ring empty and the fan closed",
                vo.overLamp.getTarget() == 0.0f && vo.overLamp.getBrightness() == 0.0f && vo.attackRing.getShownDb() == 0.0f && vo.fan.getWidthAfter() < 0.0f);
        bool lit = false;
        for (int k = 0; k < 60 && ! lit; ++k)
        {
            play (1.0f);
            vo.tick (1100.0 + 10.7 * k);
            lit = vo.overLamp.getTarget() == 1.0f;
        }
        check1 ("U6 ... the next hit over 0 dBFS lights OVER", lit);
        po->editorBeingDeleted (eo.get());
        float lum[3];
        const float levels[3] = { 0.0f, 0.25f, 1.0f };
        for (int k = 0; k < 3; ++k)
        {
            view->overLamp.setBrightnessForTesting (levels[k]);
            const auto img = snapshot (view->overLamp);
            lum[k] = img.getPixelAt (img.getWidth() / 2, img.getHeight() / 2 + 2).getPerceivedBrightness();
        }
        check1 ("U6 the lamp is drawn brighter the brighter it is (" + String (lum[0], 2) + ", " + String (lum[1], 2) + ", " + String (lum[2], 2) + ")", lum[0] < lum[1] && lum[1] < lum[2]);
        view->overLamp.setBrightnessForTesting (0.0f);
    }

    // ================================================================ U20 the fan and the bar under it show what is so
    {
        Random rng (3);
        struct Sound { const char* name; int kind; float half, correlation; };
        const Sound sounds[] = { { "the same on both sides", 0, 0.0f, 1.0f }, { "the left side alone", 1, 45.0f, 0.0f }, { "two sides with nothing in common", 2, 45.0f, 0.0f },
                                 { "left turned round on the right", 3, 90.0f, -1.0f }, { "the right side 6 dB down", 4, 18.4f, 1.0f } };
        for (const auto& s : sounds)
            for (float width : { 0.0f, 6.0f })
            {
                auto p = makeProc (block, [&] (SensuAudioProcessor& q) { setRaw (q, pid::width, width); });
                std::unique_ptr<AudioProcessorEditor> e (p->createEditorAndMakeActive());
                auto& v = dynamic_cast<SensuAudioProcessorEditor*> (e.get())->getView();
                v.useManualClockForTesting();
                AudioBuffer<float> buf (2, block);
                MidiBuffer m;
                for (int k = 0; k < 280; ++k)
                {
                    for (int i = 0; i < block; ++i)
                    {
                        const float a = 0.3f * (rng.nextFloat() - 0.5f), b = 0.3f * (rng.nextFloat() - 0.5f);
                        buf.setSample (0, i, a);
                        buf.setSample (1, i, s.kind == 0 ? a : s.kind == 1 ? 0.0f : s.kind == 2 ? b : s.kind == 3 ? -a : 0.5012f * a);
                    }
                    fakeMs += 11;
                    p->processBlock (buf, m);
                    v.tick (1000.0 + 10.7 * k);
                }
                // WIDTH raises the side by its dB: the angle whose tangent is side over mid follows
                const float want = s.half >= 90.0f ? 90.0f : deg (std::atan (std::tan (s.half * MathConstants<float>::pi / 180.0f) * std::pow (10.0f, width / 20.0f)));
                check1 (String ("U20 ") + s.name + ", WIDTH " + String (width, 0) + ": the fan opens " + String (v.fan.getWidthAfter(), 1) + " degrees to each side (want " + String (want, 1)
                            + "), its marks stand at " + String (v.fan.getWidthBefore(), 1) + " (want " + String (s.half, 1) + ")",
                        std::abs (v.fan.getWidthAfter() - want) < 1.2f && std::abs (v.fan.getWidthBefore() - s.half) < 1.2f);
                if (width == 0.0f)
                    check (String ("U20 ") + s.name + ": the correlation", v.correlation.getValue(), s.correlation, 0.05f);
                check1 (String ("U20 ") + s.name + ": it has dots, all in the upper half", v.fan.getNumDots() > 1000);
                if (s.kind == 2 && width > 0.0f)
                {
                    checkText ("U20 the widths are written under it", v.fan.widthText (false) + v.fan.widthText (true),
                               String::fromUTF8 (u8"IN 90\u00B0OUT ") + String (juce::roundToInt (2.0f * v.fan.getWidthAfter())) + String::fromUTF8 (u8"\u00B0"));
                    setRaw (*p, pid::bypass, 1.0f);
                    for (int k = 0; k < 100; ++k)
                    {
                        for (int c = 0; c < 2; ++c)
                            for (int i = 0; i < block; ++i)
                                buf.setSample (c, i, 0.3f * (rng.nextFloat() - 0.5f));
                        p->processBlock (buf, m);
                        v.tick (4000.0 + 10.7 * k);
                    }
                    check ("U20 bypassed: the fan shows the input (half its opening, degrees)", v.fan.getWidthAfter(), 45.0f, 3.0f);
                }
                const float dotsBefore = (float) v.fan.getNumDots();
                for (int k = 0; k < 90; ++k)
                    v.tick (6000.0 + 16.7 * k);
                check1 (String ("U20 ") + s.name + ": the sound stops: the fan folds up, the dots and the correlation go", dotsBefore > 0.0f && v.fan.getNumDots() == 0
                            && v.fan.getWidthAfter() < 0.0f && ! v.correlation.isLit());
                const int still = getRedrawCount();
                for (int k = 0; k < 60; ++k)
                    v.tick (8000.0 + 16.7 * k);
                check (String ("U20 ") + s.name + ": then nothing is redrawn", (float) (getRedrawCount() - still), 0.0f, 0.0f);
                p->editorBeingDeleted (e.get());
            }
    }

    // ================================================================ U21 the ring shows what ATTACK does
    for (float attack : { 12.0f, -8.0f, 0.0f })
    {
        auto p = makeProc (block, [&] (SensuAudioProcessor& q) { setRaw (q, pid::attack, attack); });
        std::unique_ptr<AudioProcessorEditor> e (p->createEditorAndMakeActive());
        auto& v = dynamic_cast<SensuAudioProcessorEditor*> (e.get())->getView();
        v.useManualClockForTesting();
        AudioBuffer<float> buf (2, block);
        MidiBuffer m;
        float most = 0.0f, least = 99.0f;
        for (int k = 0; k < 280; ++k)
        {
            for (int c = 0; c < 2; ++c)
                buf.copyFrom (c, 0, signal, c, k * block, block);
            fakeMs += 11;
            p->processBlock (buf, m);
            v.tick (1000.0 + 10.7 * k);
            if (k > 60)
            {
                if (std::abs (v.attackRing.getShownDb()) > std::abs (most)) most = v.attackRing.getShownDb();
                least = jmin (least, std::abs (v.attackRing.getShownDb()));
            }
        }
        check1 ("U21 ATTACK " + signedDbText (attack) + ", hits twice a second each: the ring goes to " + signedDbText (most) + " and back to " + String (least, 1),
                attack == 0.0f ? most == 0.0f : std::abs (most - attack) < 0.35f * std::abs (attack) && most * attack > 0.0f && least < 0.35f * std::abs (attack));
        p->editorBeingDeleted (e.get());
    }

    // ================================================================ U22 LOUDNESS and MATCH
    {
        auto p = makeProc (block, [&] (SensuAudioProcessor& q) { setRaw (q, pid::width, 9.0f); setRaw (q, pid::attack, 9.0f); setRaw (q, pid::space, 6.0f); });
        std::unique_ptr<AudioProcessorEditor> e (p->createEditorAndMakeActive());
        auto& v = dynamic_cast<SensuAudioProcessorEditor*> (e.get())->getView();
        v.useManualClockForTesting();
        double t = 1000.0;
        v.tick (t);
        checkText ("U22 nothing has played: the loudness well", v.loudness.getText(), "-");
        v.matchButton.onClick();
        check1 ("U22 MATCH now: says that it needs sound, changes nothing", v.hintLabel.getText().startsWith ("MATCH") && v.hintLabel.getText().contains (ko (u8"재생한 뒤에"))
                    && p->apvts.getRawParameterValue (pid::output)->load() == 0.0f);
        const int lat = p->getLatencySamples();
        double power[2] {};
        KWeighting kw[2][2];
        for (auto& q : kw)
            for (auto& f : q)
                f.prepare (sr);
        int pos = 0;
        auto play = [&] (int blocks, bool measure)
        {
            AudioBuffer<float> buf (2, block);
            MidiBuffer m;
            power[0] = power[1] = 0.0;
            for (int k = 0; k < blocks; ++k)
            {
                for (int i = 0; i < block; ++i)
                    for (int c = 0; c < 2; ++c)
                        buf.setSample (c, i, signal.getSample (c, (pos + i) % len));
                fakeMs += 11;
                t += 10.7;
                p->processBlock (buf, m);
                v.tick (t);
                for (int i = 0; i < block; ++i)
                    for (int c = 0; c < 2; ++c)
                    {
                        const double x = kw[0][c].process (signal.getSample (c, (pos + i + 8 * len - lat) % len)), y = kw[1][c].process (buf.getSample (c, i));
                        if (measure) { power[0] += x * x; power[1] += y * y; }
                    }
                pos = (pos + block) % len;
            }
            return 10.0 * std::log10 (power[1] / power[0]);
        };
        play (100, false);
        const double before = play ((int) (8.0 * sr / block), true);          // the signal is 8 s long: one round
        play ((int) (2.2 * sr / block), false);
        check ("U22 the loudness well against a K-weighted measurement of input and output (dB)", v.loudness.getText().getFloatValue(), (float) before, 0.3f);
        const int steps = p->getHistorySizeForTesting();
        v.matchButton.onClick();
        check1 ("U22 MATCH turns OUTPUT the other way (" + v.wells[kOutputKnob]->getText() + ") and says so", v.hintLabel.getText().contains (v.wells[kOutputKnob]->getText()) && v.wells[kOutputKnob]->getText() != "0.0 dB");
        check ("U22 ... one undo step", (float) (p->getHistorySizeForTesting() - steps), 1.0f, 0.0f);
        play (100, false);
        check ("U22 ... and the output is as loud as the input (dB)", (float) play ((int) (8.0 * sr / block), true), 0.0f, 0.3f);
        checkText ("U22 the well goes on to show the change before OUTPUT", v.loudness.getText().substring (0, 1), "+");
        v.undoButton.onClick();
        check ("U22 Undo: OUTPUT back", p->apvts.getRawParameterValue (pid::output)->load(), 0.0f, 0.0f);
        // the answer stays in the hint bar for 4 s
        v.matchButton.onClick();
        const auto said = v.hintLabel.getText();
        v.tick (t += 3900.0);
        const bool there = v.hintLabel.getText() == said;
        v.tick (t += 200.0);
        check1 ("U22 the answer stays for 4 s, then the hints are back", there && v.hintLabel.getText() != said);
        // more than OUTPUT can take back
        setRaw (*p, pid::output, 0.0f);
        for (auto [id, x] : std::initializer_list<std::pair<const String*, float>> { { &pid::width, 9.0f }, { &pid::space, 9.0f } })
            setRaw (*p, *id, x);
        AudioBuffer<float> buf (2, block);
        MidiBuffer m;
        for (int k = 0; k < 400; ++k)
        {
            for (int i = 0; i < block; ++i)
            {
                buf.setSample (0, i, 0.1f * (float) std::sin (0.02 * (k * block + i)));
                buf.setSample (1, i, -buf.getSample (0, i));
            }
            p->processBlock (buf, m);
            v.tick (t += 10.7);
        }
        v.matchButton.onClick();
        check ("U22 a sound that lies on the sides only, 18 dB louder: OUTPUT to its end", p->apvts.getRawParameterValue (pid::output)->load(), -12.0f, 0.0f);
        check1 ("U22 ... and MATCH says that it is not enough", v.hintLabel.getText().contains (ko (u8"끝까지")));
        p->editorBeingDeleted (e.get());
    }

    // ================================================================ U10 the host moves every parameter
    {
        setP (pid::width, 3.5f);
        setP (pid::space, -4.0f);
        setP (pid::shuffle, 300.0f);
        setP (pid::lowMono, 5.0f);
        setP (pid::attack, -2.5f);
        setP (pid::length, 80.0f);
        setP (pid::focus, 40.0f);
        setP (pid::drive, 33.3f);
        setP (pid::output, -4.4f);
        setP (pid::listen, 2.0f);
        setP (pid::bypass, 1.0f);
        tickView (16.7);
        String shown;
        for (auto* w : view->wells)
            shown << w->getText() << " | ";
        checkText ("U10 the nine wells follow", shown, "+3.5 dB | -4.0 dB | 300 Hz | -2.5 dB | 80 ms | High 40 | 33.3 % | -4.4 dB | 200 Hz | ");
        int bad = 0;
        for (int k = 0; k < kNumKnobs; ++k)
            bad += std::abs (view->knobs[k]->getPointerAngle() - (geo::kRotaryStart + (geo::kRotaryEnd - geo::kRotaryStart) * param (knobSpec (k).paramID)->getValue())) > 0.002f ? 1 : 0;
        check1 ("U10 the knobs, LOW MONO, the lever and SIDE follow", bad == 0 && view->lowMono->getIndex() == 5 && ! view->inLever->isUp() && view->sideButton.getToggleState());
        for (auto* p : proc->getParameters())
            p->setValueNotifyingHost (p->getDefaultValue());
        tickView (16.7);
    }

    // ================================================================ U11 Undo / Redo
    say ("Undo / Redo:");
    {
        // (Undo leaves alone what setP, the stand-in for host automation, has moved: that is put back by hand)
        auto undoAll = [&]
        {
            while (proc->canUndo())
                proc->undo();
            for (auto* p : proc->getParameters())
                p->setValueNotifyingHost (p->getDefaultValue());
        };
        undoAll();
        fakeMs += 10000;
        auto& driveWell = *view->wells[kDriveKnob];
        // Each way of changing a setting is one undo step, and Undo works the moment the edit ends (no message loop,
        // no timer tick). Another control (DRIVE, typed) is moved first: one Undo must take back the later move only.
        auto oneStep = [&] (const String& what, const String& id, const std::function<void()>& move)
        {
            fakeMs += 1000;
            typeInto (driveWell, "70");
            fakeMs += 1000;
            const float before = get (id);
            const int steps = proc->getHistorySizeForTesting();
            move();
            const float after = get (id);
            check1 (what + " changes the value (" + String (before, 2) + " -> " + String (after, 2) + ")", std::abs (after - before) > 1.0e-3f);
            check ("  ... adds one undo step", (float) (proc->getHistorySizeForTesting() - steps), 1.0f, 0.0f);
            check1 ("  ... at once: the Undo button is lit", proc->canUndo() && view->undoButton.isEnabled());
            view->undoButton.onClick();
            check ("  Undo button takes back that move", get (id), before, 0.001f);
            check ("  ... and not the move before it (DRIVE still 70 %)", get (pid::drive), 70.0f, 0.001f);
            check1 ("  ... Redo is lit at once", view->redoButton.isEnabled());
            view->redoButton.onClick();
            check ("  Redo button brings it back", get (id), after, 0.001f);
            proc->undo();
            proc->undo();
            check ("  second Undo: DRIVE back to 0 %", get (pid::drive), 0.0f, 0.001f);
            fakeMs += 1000;
        };
        auto& wk = *view->knobs[kWidthKnob];
        auto& lm = *view->lowMono;
        oneStep ("WIDTH dragged", pid::width, [&] { dragRaw (wk, centreOf (wk), centreOf (wk) + Point<float> (0.0f, -40.0f)); });
        oneStep ("LOW MONO wheel run (3 notches)", pid::lowMono, [&]
        {
            for (int k = 0; k < 3; ++k)
            {
                wheelRaw (lm, 0.5f);
                fakeMs += 100;
            }
        });
        oneStep ("SHUFFLE typed 300", pid::shuffle, [&] { typeInto (*view->wells[kShuffleKnob], "300"); });
        setP (pid::attack, 5.0f);         // (automation: not a step of its own)
        oneStep ("ATTACK double-clicked to its default from +5", pid::attack, [&] { doubleClickRaw (*view->knobs[kAttackKnob], centreOf (*view->knobs[kAttackKnob])); });
        oneStep ("LOW MONO number clicked", pid::lowMono, [&] { clickRaw (lm, lm.labelCentre (2)); });
        // B holds another WIDTH, set before the step
        view->bButton.onClick();
        setP (pid::width, 3.0f);
        view->aButton.onClick();
        oneStep ("A / B switch to B (WIDTH +3 there)", pid::width, [&] { view->bButton.onClick(); });

        // two drags = two steps
        {
            fakeMs += 1000;
            const float v0 = get (pid::width);
            dragRaw (wk, centreOf (wk), centreOf (wk) + Point<float> (0.0f, -25.0f));
            const float v1 = get (pid::width);
            fakeMs += 1000;
            dragRaw (wk, centreOf (wk), centreOf (wk) + Point<float> (0.0f, -25.0f));
            check1 ("two drags move WIDTH twice (" + String (v0, 1) + " -> " + String (v1, 1) + " -> " + String (get (pid::width), 1) + ")", get (pid::width) > v1 && v1 > v0);
            view->undoButton.onClick();
            check ("  Undo once: after the first drag", get (pid::width), v1, 0.0f);
            view->undoButton.onClick();
            check ("  Undo twice: before both", get (pid::width), v0, 0.0f);
        }
        // a number clicked twice 399 ms apart = one step, 400 ms apart = two
        for (uint32 gap : { 399u, 400u })
        {
            fakeMs += 1000;
            typeInto (driveWell, "70");
            fakeMs += 1000;
            const int steps = proc->getHistorySizeForTesting();
            clickRaw (lm, lm.labelCentre (1));
            fakeMs += gap;
            clickRaw (lm, lm.labelCentre (2));
            check ("two clicks on LOW MONO " + String ((int) gap) + " ms apart: undo steps", (float) (proc->getHistorySizeForTesting() - steps), gap < 400 ? 1.0f : 2.0f, 0.0f);
            undoAll();
        }
        // what the host moves belongs to no step: Undo and Redo leave it alone, reach the steps before it, and Redo stays there
        {
            auto ph = makeProc (block, nullptr);
            GestureCounter widthGestures;
            ph->apvts.getParameter (pid::width)->addListener (&widthGestures);
            HostListener host;
            ph->addListener (&host);
            std::unique_ptr<AudioProcessorEditor> eh (ph->createEditorAndMakeActive());
            auto& vh = dynamic_cast<SensuAudioProcessorEditor*> (eh.get())->getView();
            vh.useManualClockForTesting();
            auto getH = [&] (const String& id) { auto* prm = ph->apvts.getParameter (id); return prm->convertFrom0to1 (prm->getValue()); };
            fakeMs += 1000;
            typeInto (*vh.wells[kDriveKnob], "50");
            fakeMs += 1000;
            typeInto (*vh.wells[kAttackKnob], "6");
            setRaw (*ph, pid::width, 3.0f);
            vh.undoButton.onClick();
            check ("two moves, then the host sets WIDTH; Undo: ATTACK back", getH (pid::attack), 0.0f, 0.001f);
            check ("  ... WIDTH stays where the host put it", getH (pid::width), 3.0f, 0.001f);
            setRaw (*ph, pid::width, 4.0f);
            vh.refreshButtons();
            check1 ("  the host goes on: Redo and Undo stay lit", vh.redoButton.isEnabled() && vh.undoButton.isEnabled());
            vh.undoButton.onClick();
            check ("  second Undo reaches the first move (DRIVE)", getH (pid::drive), 0.0f, 0.001f);
            check1 ("  ... nothing left to undo", ! vh.undoButton.isEnabled());
            setRaw (*ph, pid::width, 5.0f);
            vh.redoButton.onClick();
            setRaw (*ph, pid::width, 6.0f);
            vh.redoButton.onClick();
            check ("  Redo twice, the host moving in between: DRIVE", getH (pid::drive), 50.0f, 0.001f);
            check ("  ... ATTACK", getH (pid::attack), 6.0f, 0.001f);
            check ("  ... WIDTH still the host's", getH (pid::width), 6.0f, 0.001f);
            check ("  no edit of WIDTH was sent to the host", (float) widthGestures.begun, 0.0f, 0.0f);
            check ("  and none of this marked the saved state changed apart from its parameters", (float) host.stateChanges, 0.0f, 0.0f);
            // a new move after an Undo: the Redo steps no longer follow
            vh.undoButton.onClick();
            fakeMs += 1000;
            typeInto (*vh.wells[kOutputKnob], "2");
            vh.refreshButtons();
            check1 ("  Undo, then a new move: Redo is gone", ! vh.redoButton.isEnabled());
            // the slots are saved with the project but are no parameters: the host is told
            vh.copyButton.onClick();
            check ("Copy to B: the host is told once that the project has changed", (float) host.stateChanges, 1.0f, 0.0f);
            vh.bButton.onClick();
            check ("  a switch to B with the same values: told", (float) host.stateChanges, 2.0f, 0.0f);
            vh.bButton.onClick();
            check ("  B clicked again: nothing changed, not told", (float) host.stateChanges, 2.0f, 0.0f);
            vh.undoButton.onClick();
            check ("  Undo of the switch: back on A (slot), told", (float) (ph->getActiveSlot() * 10 + host.stateChanges), 3.0f, 0.0f);
            vh.redoButton.onClick();
            check ("  Redo: B again (slot), told", (float) (ph->getActiveSlot() * 10 + host.stateChanges), 14.0f, 0.0f);
            ph->editorBeingDeleted (eh.get());
            ph->removeListener (&host);
            ph->apvts.getParameter (pid::width)->removeListener (&widthGestures);
        }
        // Bypass and host automation are not undo steps
        {
            fakeMs += 1000;
            const int steps = proc->getHistorySizeForTesting();
            clickRaw (*view->inLever, view->inLever->leverCentre());
            check1 ("the IN lever bypasses", get (pid::bypass) > 0.5f);
            check ("  ... and is not an undo step", (float) (proc->getHistorySizeForTesting() - steps), 0.0f, 0.0f);
            clickRaw (*view->inLever, view->inLever->leverCentre());
            for (int k = 0; k < 300; ++k)
            {
                setP (pid::width, (float) (k % 7));
                setP (pid::drive, (float) (k % 5));
            }
            check ("600 automation moves: no undo steps", (float) (proc->getHistorySizeForTesting() - steps), 0.0f, 0.0f);
            setP (pid::width, 0.0f);
            setP (pid::drive, 0.0f);
        }
        // a move of the same control less than 0.4 s after the last is only one step with that one if nothing came in between
        {
            auto p4 = makeProc (block, nullptr);
            std::unique_ptr<AudioProcessorEditor> e4 (p4->createEditorAndMakeActive());
            auto& v4 = dynamic_cast<SensuAudioProcessorEditor*> (e4.get())->getView();
            v4.useManualClockForTesting();
            auto width4 = [&] { auto* prm = p4->apvts.getParameter (pid::width); return prm->convertFrom0to1 (prm->getValue()); };
            fakeMs += 1000;
            wheelRaw (*v4.knobs[kWidthKnob], 0.5f);             // A: WIDTH up a notch
            const float widthA = width4();
            fakeMs += 150;
            v4.bButton.onClick();                                 // B (a copy of A)
            fakeMs += 150;
            const int steps = p4->getHistorySizeForTesting();
            wheelRaw (*v4.knobs[kWidthKnob], 0.5f);             // B: WIDTH up again, 0.3 s after the first
            check1 ("WIDTH moved on B 0.3 s after a move on A and the switch to B (" + String (widthA, 1) + " -> " + String (width4(), 1) + ")",
                    width4() > widthA + 0.01f && p4->getActiveSlot() == 1);
            check ("  ... a step of its own", (float) (p4->getHistorySizeForTesting() - steps), 1.0f, 0.0f);
            v4.undoButton.onClick();
            check ("  Undo: still on B (slot)", (float) p4->getActiveSlot(), 1.0f, 0.0f);
            check ("  ... WIDTH as before the move on B", width4(), widthA, 0.001f);
            v4.undoButton.onClick();
            check ("  second Undo: back to A (the switch)", (float) p4->getActiveSlot(), 0.0f, 0.0f);
            p4->editorBeingDeleted (e4.get());
        }
    }

    // ================================================================ U12 A / B (a new instance: B used for the first time)
    {
        auto p3 = makeProc (block, nullptr);
        std::unique_ptr<AudioProcessorEditor> e3 (p3->createEditorAndMakeActive());
        auto& v3 = dynamic_cast<SensuAudioProcessorEditor*> (e3.get())->getView();
        v3.useManualClockForTesting();
        auto get3 = [&] (const String& id) { auto* prm = p3->apvts.getParameter (id); return prm->convertFrom0to1 (prm->getValue()); };
        auto set3 = [&] (const String& id, float v) { setRaw (*p3, id, v); };
        set3 (pid::lowMono, 4.0f);
        set3 (pid::drive, 30.0f);
        checkText ("U12 slot A: the copy button names B", v3.copyButton.getButtonText(), "Copy to B");
        v3.bButton.onClick();
        check ("U12 B the first time: a copy of A (Low Mono position)", get3 (pid::lowMono), 4.0f, 0.0f);
        check ("U12 ... (drive)", get3 (pid::drive), 30.0f, 0.001f);
        check1 ("U12 B lit, A not", v3.bButton.getToggleState() && ! v3.aButton.getToggleState());
        checkText ("U12 slot B: the copy button names A", v3.copyButton.getButtonText(), "Copy to A");
        set3 (pid::lowMono, 6.0f);
        v3.aButton.onClick();
        check ("U12 back to A: A's position", get3 (pid::lowMono), 4.0f, 0.0f);
        v3.bButton.onClick();
        check ("U12 B kept its own", get3 (pid::lowMono), 6.0f, 0.0f);
        v3.copyButton.onClick();
        v3.aButton.onClick();
        check ("U12 Copy to A, then A: B's position", get3 (pid::lowMono), 6.0f, 0.0f);
        set3 (pid::lowMono, 2.0f);
        MemoryBlock mb;
        p3->getStateInformation (mb);
        auto q = makeProc (block, nullptr);
        q->setStateInformation (mb.getData(), (int) mb.getSize());
        auto* qt = q->apvts.getParameter (pid::lowMono);
        check ("U12 the state: slot A as it was", qt->convertFrom0to1 (qt->getValue()), 2.0f, 0.0f);
        q->setActiveSlot (1);
        check ("U12 ... and slot B (its position after loading)", qt->convertFrom0to1 (qt->getValue()), 6.0f, 0.0f);
        p3->editorBeingDeleted (e3.get());
    }

    // ================================================================ U16 closed in the middle of a drag
    {
        auto p2 = makeProc (block, nullptr);
        GestureCounter g2;
        for (auto* prm : p2->getParameters())
            prm->addListener (&g2);
        {
            std::unique_ptr<AudioProcessorEditor> e2 (p2->createEditorAndMakeActive());
            auto& v2 = dynamic_cast<SensuAudioProcessorEditor*> (e2.get())->getView();
            auto& kn = *v2.lowMono;
            kn.mouseDown (mk (kn, kn.capCentre(), kn.capCentre(), 1, false, left));
            kn.mouseDrag (mk (kn, kn.capCentre() + Point<float> (0.0f, -40.0f), kn.capCentre(), 1, true, left));
            auto& dk = *v2.knobs[kDriveKnob];
            dk.mouseDown (mk (dk, centreOf (dk), centreOf (dk), 1, false, left));
            dk.mouseDrag (mk (dk, centreOf (dk) + Point<float> (0.0f, -30.0f), centreOf (dk), 1, true, left));
            check1 ("U16 two drags under way (" + String (g2.begun) + " gestures begun)", g2.begun == 2 && g2.ended == 0);
            p2->editorBeingDeleted (e2.get());
        }
        check ("U16 the window closed in the middle: every gesture ended", (float) (g2.begun - g2.ended), 0.0f, 0.0f);
        for (auto* prm : p2->getParameters())
            prm->removeListener (&g2);
    }

    // ================================================================ U9 theme and scale; U15 the panel drawn only when needed
    {
        auto& theme = *SharedResourcePointer<ThemeManager>();
        auto menu = view->createSettingsMenu();
        String text;
        for (PopupMenu::MenuItemIterator it (menu); it.next();)
        {
            const auto& item = it.getItem();
            text << (item.isSectionHeader ? "#" : "") << (item.isSeparator ? String() : item.text) << "|";
        }
        checkText ("U9 settings menu", text, "#Theme|Sakura|Dark||#UI Scale|75 %|100 %|125 %|150 %|200 %||Sensu " JucePlugin_VersionString "|");
        (void) snapshot (*ed);
        const int draws0 = getFaceplateDrawCount();
        (void) snapshot (*ed);
        for (int k = 0; k < 30; ++k)
            tickView (16.7);
        (void) snapshot (*ed);
        check ("U15 painted again, nothing changed: the panel not drawn again", (float) (getFaceplateDrawCount() - draws0), 0.0f, 0.0f);
        auto plateLevel = [&]
        {
            const auto img = snapshot (*ed);
            float s = 0.0f;
            int n = 0;
            for (int y = 336; y <= 340; ++y)
                for (int x = 60; x <= 68; ++x, ++n)
                    s += img.getPixelAt (x, y).getPerceivedBrightness();
            return s / (float) n;
        };
        const float sakura = plateLevel();
        view->settingsMenuChosen (2);
        check1 ("U9 Dark chosen", currentTheme() == ThemeId::Dark);
        const float dark = plateLevel();
        check1 ("U15 a new theme: the panel drawn once more (" + String (getFaceplateDrawCount() - draws0) + ")", getFaceplateDrawCount() - draws0 == 1);
        check1 ("U9 panel brightness: Sakura " + String (sakura, 3) + " > 0.7, Dark " + String (dark, 3) + " < 0.2", sakura > 0.7f && dark < 0.2f);
        view->settingsMenuChosen (13);    // 150 %
        check ("U9 150 % chosen: window width", (float) ed->getWidth(), 1800.0f, 0.0f);
        (void) snapshot (*ed);
        check1 ("U15 a new scale: the panel drawn once more", getFaceplateDrawCount() - draws0 == 2);
        // saved: another editor opens the same way
        {
            std::unique_ptr<AudioProcessorEditor> e2 (proc->createEditor());
            check1 ("U9 a new window opens Dark at 150 % (" + String (e2->getWidth()) + " x " + String (e2->getHeight()) + ")",
                    currentTheme() == ThemeId::Dark && e2->getWidth() == 1800);
            proc->editorBeingDeleted (e2.get());
        }
        check1 ("U9 the settings went to the test file", testSettings.existsAsFile());
        check1 ("U9 the real settings file untouched", realSettings.existsAsFile() == realExisted
                    && (! realExisted || realSettings.getLastModificationTime() == realTime));
        // another copy of the plug-in (its own memory) saved Sakura at 100 %: one sync picks it up
        {
            PropertiesFile::Options o;
            o.storageFormat = PropertiesFile::storeAsXML;
            PropertiesFile other (testSettings, o);
            other.setValue ("theme", "Sakura");
            other.setValue ("scale", 1.0);
            other.saveIfNeeded();
            testSettings.setLastModificationTime (Time::getCurrentTime() + RelativeTime::seconds (5.0));
            theme.syncWithFile();
            check1 ("U9 a theme saved by another copy: picked up by one sync", currentTheme() == ThemeId::Sakura && std::abs (theme.getScale() - 1.0f) < 1.0e-4f);
            check ("U9 ... and the window follows its scale", (float) ed->getWidth(), 1200.0f, 0.0f);
        }
        // a damaged settings file: Sakura
        {
            const File damaged = testRoot.getChildFile ("Damaged.settings");
            damaged.replaceWithText ("<?xml version=\"1.0\"?><PROPERTIES><VALUE name=\"theme\" val=\"Purple");
            ThemeManager::setSettingsFileForTesting (damaged);
            check1 ("U9 a damaged settings file: Sakura", ThemeManager::loadSaved() == ThemeId::Sakura);
            ThemeManager::setSettingsFileForTesting (testSettings);
        }
    }

    // ================================================================ U23 the two views and the switch between them
    {
        auto& theme = *SharedResourcePointer<ThemeManager>();
        auto savedView = [&]
        {
            PropertiesFile::Options o;
            o.storageFormat = PropertiesFile::storeAsXML;
            return PropertiesFile (testSettings, o).getValue ("view");
        };
        HostListener host;
        proc->addListener (&host);
        for (const auto& [id, v] : std::initializer_list<std::pair<String, float>> { { pid::width, 3.0f }, { pid::space, 4.0f }, { pid::drive, 20.0f } })
            setP (id, v);
        tickView (16.7);
        // everything that a change of the view must leave alone
        auto state = [&]
        {
            MemoryBlock mb;
            proc->getStateInformation (mb);
            return String (proc->getHistorySizeForTesting()) + " steps, " + String ((int) proc->canUndo()) + String ((int) proc->canRedo()) + ", " + String (gestures.begun + gestures.ended)
                       + " gestures, told " + String (host.stateChanges) + " times, " + String (ed->getWidth()) + " x " + String (ed->getHeight()) + ", " + mb.toBase64Encoding();
        };
        auto places = [&]
        {
            String s;
            for (auto* c : std::initializer_list<Component*> { &view->undoButton, &view->redoButton, &view->simpleButton, &view->fullButton, &view->gearButton, &view->hintLabel, &view->versionLabel })
                s << c->getBounds().toString() << (c->isVisible() ? " | " : " hidden | ");
            return s;
        };
        auto shows = [&] (ViewId v) { return currentView() == v && view->getShownView() == v && view->simpleButton.getToggleState() == (v == ViewId::Simple)
                                              && view->fullButton.getToggleState() == (v == ViewId::Full); };
        const auto before = state(), header = places();
        view->simpleButton.onClick();
        check1 ("U23 Simple clicked: the window shows it, its half of the switch is lit", shows (ViewId::Simple));
        checkText ("U23 ... and it is saved", savedView(), "Simple");
        int wrong = 0;
        for (auto* c : std::initializer_list<Component*> { view->knobs[kWidthKnob], view->knobs[kAttackKnob], view->knobs[kOutputKnob], view->wells[kWidthKnob], view->wells[kAttackKnob],
                                                           view->wells[kOutputKnob], &view->matchButton, &view->loudness, view->inLever.get(), &view->overLamp, &view->fan, &view->correlation })
            wrong += c->isVisible() ? 0 : 1;
        for (auto* c : std::initializer_list<Component*> { view->knobs[kSpaceKnob], view->knobs[kShuffleKnob], view->knobs[kLengthKnob], view->knobs[kFocusKnob], view->knobs[kDriveKnob],
                                                           view->wells[kSpaceKnob], view->wells[kShuffleKnob], view->wells[kLengthKnob], view->wells[kFocusKnob], view->wells[kDriveKnob],
                                                           view->lowMono.get(), &view->lowMonoWell(), &view->monoButton, &view->sideButton, &view->aButton, &view->bButton, &view->copyButton })
            wrong += c->isVisible() ? 1 : 0;
        check ("U23 Simple shows WIDTH, ATTACK, OUTPUT, MATCH, LOUDNESS, IN, OVER, the fan and the bar, and nothing else (wrong ones)", (float) wrong, 0.0f, 0.0f);
        checkText ("U23 the buttons both views have stay where they are", places(), header);
        view->fullButton.onClick();
        check1 ("U23 Full clicked: all of it is there again", shows (ViewId::Full) && view->lowMono->isVisible() && view->sideButton.isVisible() && view->wells[kFocusKnob]->isVisible());
        checkText ("U23 ... and it is saved", savedView(), "Full");
        check1 ("U23 no setting, undo step, gesture or size of the window has changed, the host was told nothing", state() == before);
        for (int k = 0; k < 100; ++k)
        {
            (k % 2 == 0 ? view->simpleButton : view->fullButton).onClick();
            tickView (5.0);
        }
        check1 ("U23 100 clicks in half a second: the last one counts, and still nothing else has changed", shows (ViewId::Full) && state() == before);
        proc->removeListener (&host);
        (void) snapshot (*ed);
        const int draws = getFaceplateDrawCount();
        theme.setView (ViewId::Simple);
        for (int k = 0; k < 3; ++k)
            (void) snapshot (*ed);
        check ("U15 another view: the panel drawn once more", (float) (getFaceplateDrawCount() - draws), 1.0f, 0.0f);
        theme.setView (ViewId::Full);

        // a second window: opens as the first, follows it at once, and may be closed right after a click
        {
            auto other = makeProc (block, nullptr);
            std::unique_ptr<AudioProcessorEditor> eo (other->createEditorAndMakeActive());
            auto& vo = dynamic_cast<SensuAudioProcessorEditor*> (eo.get())->getView();
            vo.useManualClockForTesting();
            check1 ("U23 a second window opens in Full like the first", vo.getShownView() == ViewId::Full && vo.lowMono->isVisible());
            vo.simpleButton.onClick();
            check1 ("U23 Simple clicked there: the first follows at once", shows (ViewId::Simple) && vo.getShownView() == ViewId::Simple && ! view->lowMono->isVisible());
            vo.fullButton.onClick();
            other->editorBeingDeleted (eo.get());
            eo.reset();
            settle();
            check1 ("U23 closed right after a click: the first window shows Full and goes on", shows (ViewId::Full));
            tickView (16.7);
        }
        // a value that is being typed when the view changes
        auto typing = [&] (ValueWell& w, const String& text)
        {
            w.showEditor();
            if (auto* te = w.getCurrentTextEditor())
                te->setText (text, false);
        };
        typing (*view->wells[kDriveKnob], "42");
        view->simpleButton.onClick();
        check ("U23 DRIVE being typed when Simple is clicked: applied", get (pid::drive), 42.0f, 0.01f);
        check1 ("U23 ... and its box is closed", ! view->wells[kDriveKnob]->isBeingEdited());
        typing (*view->wells[kWidthKnob], "-7");
        view->fullButton.onClick();
        check ("U23 WIDTH being typed when Full is clicked: applied", get (pid::width), -7.0f, 0.01f);
        checkText ("U23 ... and shown", view->wells[kWidthKnob]->getText(), "-7.0 dB");
        // the view changes in the middle of a drag (another window's click arrives): the drag goes on from there
        for (int k : { (int) kWidthKnob, (int) kLengthKnob })
        {
            auto& kn = *view->knobs[k];
            auto* prm = param (knobSpec (k).paramID);
            prm->setValueNotifyingHost (0.3f);
            const auto down = centreOf (kn), onPanel = down + kn.getPosition().toFloat();
            float largest = 0.0f, last = prm->getValue();
            auto moveTo = [&] (float up)
            {
                kn.mouseDrag (mk (kn, onPanel + Point<float> (0.0f, -up) - kn.getPosition().toFloat(), down, 1, true, left));
                largest = jmax (largest, std::abs (prm->getValue() - last));
                last = prm->getValue();
            };
            const int open = gestures.begun - gestures.ended;
            kn.mouseDown (mk (kn, down, down, 1, false, left));
            for (int j = 1; j <= 20; ++j)
                moveTo ((float) j);
            theme.setView (ViewId::Simple);
            for (int j = 20; j <= 40; ++j)
                moveTo ((float) j);
            kn.mouseUp (mk (kn, onPanel + Point<float> (0.0f, -40.0f) - kn.getPosition().toFloat(), down, 1, true, left));
            check1 ("U23 " + knobSpec (k).caption + ", the view changes half way through a drag of 40 px: 16 % of the way as ever (" + String (last - 0.3f, 3) + "), no jump (largest step "
                        + String (largest, 3) + "), its gesture ended", std::abs (last - 0.46f) < 0.007f && largest <= 0.0125f && gestures.begun - gestures.ended == open);
            theme.setView (ViewId::Full);
        }
        // a settings menu that is open meanwhile still answers
        {
            auto menu = view->createSettingsMenu();
            theme.setView (ViewId::Simple);
            view->settingsMenuChosen (2);
            check1 ("U23 a settings menu opened before the view changed: its answer counts", currentTheme() == ThemeId::Dark && shows (ViewId::Simple));
            theme.setTheme (ThemeId::Sakura);
        }
        // the settings file
        theme.setView (ViewId::Simple);
        {
            PropertiesFile::Options o;
            o.storageFormat = PropertiesFile::storeAsXML;
            PropertiesFile other (testSettings, o);
            other.setValue ("view", "Full");
            other.saveIfNeeded();
            testSettings.setLastModificationTime (Time::getCurrentTime() + RelativeTime::seconds (20.0));
            for (int k = 0; k < 61; ++k)
                tickView (16.7);
            check1 ("U23 Full saved by another copy of the plug-in: this window shows it within a second", shows (ViewId::Full));
        }
        {
            ThemeManager started;                 // (as in a host that has just been started)
            check1 ("U23 a new start: Full as saved", currentView() == ViewId::Full);
        }
        for (const char* text : { "", "no settings at all", "<?xml version=\"1.0\"?><PROPERTIES><VALUE name=\"view\" val=\"Ful", "<?xml version=\"1.0\"?><PROPERTIES><VALUE name=\"view\" val=\"Fuller\"/></PROPERTIES>",
                                  "<?xml version=\"1.0\"?><PROPERTIES><VALUE name=\"theme\" val=\"Dark\"/></PROPERTIES>" })
        {
            const File damaged = testRoot.getChildFile ("DamagedView.settings");
            damaged.replaceWithText (text);
            ThemeManager::setSettingsFileForTesting (damaged);
            check1 ("U23 a settings file with '" + String (text).substring (0, 60).replace ("\"", "'") + "': Simple", ThemeManager::loadSavedView() == ViewId::Simple);
        }
        {
            const File locked = testRoot.getChildFile ("Locked.settings");
            testSettings.copyFileTo (locked);
            locked.setReadOnly (true);
            ThemeManager::setSettingsFileForTesting (locked);
            double quickest = 1.0e9;
            for (int k = 0; k < 3; ++k)
            {
                view->fullButton.onClick();
                const double from = Time::getMillisecondCounterHiRes();
                view->simpleButton.onClick();
                quickest = jmin (quickest, Time::getMillisecondCounterHiRes() - from);
            }
            check1 ("U23 a settings file that cannot be written: a click does not wait for it (" + String (quickest, 1) + " ms)", quickest < 200.0);
            const bool changed = shows (ViewId::Simple);
            for (int k = 0; k < 130; ++k)
                tickView (16.7);
            check1 ("U23 a settings file that cannot be written: the view changes all the same, and stays", changed && shows (ViewId::Simple));
            locked.setReadOnly (false);
            ThemeManager::setSettingsFileForTesting (testSettings);
        }
        // the file is damaged, half written or gone while a window is open: the window stays as it is
        {
            theme.setTheme (ThemeId::Dark);
            theme.setScale (1.25f);
            theme.setView (ViewId::Full);
            const File shared = testRoot.getChildFile ("Shared.settings");
            testSettings.copyFileTo (shared);
            ThemeManager::setSettingsFileForTesting (shared);
            const auto good = shared.loadFileAsString();
            auto unchanged = [&] { return currentTheme() == ThemeId::Dark && theme.getScale() == 1.25f && shows (ViewId::Full); };
            auto wait = [&] { for (int k = 0; k < 61; ++k) tickView (16.7); };
            shared.setLastModificationTime (Time::getCurrentTime() + RelativeTime::seconds (30.0));
            wait();
            bool stayed = unchanged();
            shared.replaceWithText (good.substring (0, good.length() / 2));
            wait();
            stayed = stayed && unchanged();
            shared.replaceWithText ({});
            wait();
            stayed = stayed && unchanged();
            shared.moveFileTo (testRoot.getChildFile ("Shared.gone"));
            wait();
            check1 ("U23 the settings file is half written, empty or gone while a window is open: it stays Dark, 125 % and Full", stayed && unchanged());
            shared.replaceWithText (good.replace ("val=\"Full\"", "val=\"Simple\""));
            wait();
            check1 ("U23 ... whole again, with Simple in it: followed", currentTheme() == ThemeId::Dark && theme.getScale() == 1.25f && shows (ViewId::Simple));
            shared.replaceWithText ("damaged");
            view->fullButton.onClick();
            check1 ("U23 a choice while the file is damaged saves the others with it, as the window shows them",
                    ThemeManager::loadSaved() == ThemeId::Dark && ThemeManager::loadSavedScale() == 1.25f && ThemeManager::loadSavedView() == ViewId::Full);
            ThemeManager::setSettingsFileForTesting (testSettings);
            theme.setTheme (ThemeId::Sakura);
            theme.setScale (1.0f);
        }
        theme.setView (ViewId::Full);
        for (auto* p : proc->getParameters())
            p->setValueNotifyingHost (p->getDefaultValue());
    }

    // ================================================================ U24 the controls of the Simple view
    {
        auto& theme = *SharedResourcePointer<ThemeManager>();
        float fullRadius[kNumKnobs];
        for (int k = 0; k < kNumKnobs; ++k)
            fullRadius[k] = view->knobs[k]->getProperties()["capRadius"];
        theme.setView (ViewId::Simple);
        tickView (16.7);
        textChecks ("U24 Simple:");
        setFontStretchForTesting (1.12f);
        textChecks ("U24 Simple, font 12 % wider:");
        setFontStretchForTesting (1.0f);
        textChecks ("U24 Simple, at its width again:");
        clickAreas ("U24 Simple:");
        for (int k : { (int) kWidthKnob, (int) kAttackKnob, (int) kOutputKnob })
        {
            auto& kn = *view->knobs[k];
            const String id = knobSpec (k).paramID, nm = "U24 Simple, " + knobSpec (k).caption;
            const float larger = (float) kn.getProperties()["capRadius"] / fullRadius[k];
            check1 (nm + ": " + String (larger, 2) + " times as large as in Full", larger >= 1.15f && larger <= 1.5f);
            fakeMs += 1000;
            param (id)->setValueNotifyingHost (0.3f);
            dragRaw (kn, centreOf (kn), centreOf (kn) + Point<float> (0.0f, -40.0f));
            check (nm + ": a drag of 40 px turns it as far as in Full", param (id)->getValue() - 0.3f, 0.16f, 0.007f);
            fakeMs += 1000;
            const float was = param (id)->getValue();
            wheelRaw (kn, 0.5f);
            const float up = param (id)->getValue();
            wheelRaw (kn, -0.5f);
            check1 (nm + ": the wheel turns it up and back", up > was + 0.001f && std::abs (param (id)->getValue() - was) < 0.006f);
            fakeMs += 1000;
            kn.mouseDoubleClick (mk (kn, centreOf (kn), centreOf (kn), 2, false, left));
            check (nm + ": double-click = the default", param (id)->getValue(), param (id)->getDefaultValue(), 1.0e-4f);
            typeInto (*view->wells[k], "-2.5");
            check (nm + ": typed -2.5", get (id), -2.5f, 1.0e-4f);
            setP (id, 5.0f);            // the host moves it
            checkText (nm + ": the host's +5 dB is shown", view->wells[k]->getText(), "+5.0 dB");
            check (nm + ": ... and the pointer stands there (degrees)", deg (kn.getPointerAngle() - 2.0f * MathConstants<float>::pi), deg (knobAngle (k, 5.0f)), 0.1f);
            setP (id, 0.0f);
        }
        clickRaw (*view->inLever, view->inLever->leverCentre());
        check1 ("U24 Simple, IN: a click bypasses, the lever is down", get (pid::bypass) > 0.5f && ! view->inLever->isUp());
        clickRaw (*view->inLever, view->inLever->leverCentre());
        check1 ("U24 ... another one: in again", get (pid::bypass) < 0.5f && view->inLever->isUp());
        setP (pid::width, 6.0f);
        setP (pid::attack, 9.0f);
        runAudio (3.0);
        fakeMs += 1000;
        view->matchButton.onClick();
        check1 ("U24 Simple, MATCH turns OUTPUT (" + view->wells[kOutputKnob]->getText() + ") against LOUDNESS (" + view->loudness.getText() + ")",
                std::abs (get (pid::output) + view->loudness.getText().getFloatValue()) < 0.25f && get (pid::output) < -0.5f);
        view->undoButton.onClick();
        check ("U24 ... and Undo takes it back", get (pid::output), 0.0f, 0.0f);
        // over 0 dBFS: the lamp and the word
        for (auto v : { ViewId::Simple, ViewId::Full })
        {
            theme.setView (v);
            for (int k = 0; k < 300; ++k)
                tickView (16.7);
            const bool dark = view->overLamp.getBrightness() == 0.0f && view->overWord.getBrightness() == 0.0f;
            proc->outPeak.store (1.2f);
            proc->blockCount.fetch_add (1);
            for (int k = 0; k < 30; ++k)
                tickView (16.7);
            const auto lit = snapshot (view->overWord);
            const auto ground = lit.getPixelAt (3, lit.getHeight() / 2);
            check1 (String ("U24 ") + viewName (v) + ", over 0 dBFS: OVER lights up with its lamp, the word on red", dark && view->overLamp.getBrightness() == 1.0f
                        && view->overWord.getBrightness() == 1.0f && measure::contrast (ground, pal().alarm) < 1.02f && view->overWord.isVisible());
            for (auto t : { ThemeId::Sakura, ThemeId::Dark })
            {
                theme.setTheme (t);
                float least = 99.0f, at = 0.0f;
                for (float b : { 0.9f, 0.7f, 0.65f, 0.6f, 0.5f, 0.35f, 0.2f })
                {
                    view->overWord.setBrightness (b);
                    for (const auto& q : measure::look ([&] (Graphics& g) { drawFaceplate (g, pal(), panelLayout (v)); }, *view, 2.0f).texts)
                        if (q.owner == &view->overWord && q.contrast < least)
                        {
                            least = q.contrast;
                            at = b;
                        }
                }
                check1 (String ("U24 ... ") + themeName (t) + ": while the red goes out the word stays clear, at least " + String (least, 2) + " : 1 (3 wanted, at " + String (at, 2) + ")", least >= 3.0f && least < 90.0f);
            }
            theme.setTheme (ThemeId::Sakura);
        }
        theme.setView (ViewId::Simple);
        // nothing is redrawn at rest here either
        for (int k = 0; k < 300; ++k)
            tickView (16.7);
        const int still = getRedrawCount();
        for (int k = 0; k < 100; ++k)
            tickView (16.7);
        check ("U14 Simple at rest: redraws of moving parts in 100 ticks", (float) (getRedrawCount() - still), 0.0f, 0.0f);
        // and while sound plays the same parts are, as often as in Full
        int played[2] {};
        for (auto v : { ViewId::Simple, ViewId::Full })
        {
            theme.setView (v);
            runAudio (0.5);
            audioPos = 0;
            const int from = getRedrawCount();
            runAudio (1.0);
            played[(int) v] = getRedrawCount() - from;
        }
        check1 ("U14 one second of sound: " + String (played[0]) + " redraws of moving parts in Simple, " + String (played[1]) + " in Full", std::abs (played[0] - played[1]) <= played[1] / 10);
        for (auto* p : proc->getParameters())
            p->setValueNotifyingHost (p->getDefaultValue());
    }

    // ================================================================ U25 Simple says what was changed in Full
    {
        auto& theme = *SharedResourcePointer<ThemeManager>();
        theme.setView (ViewId::Simple);
        struct S { const char* what; std::vector<std::pair<String, float>> set; const char* button; const char* list; };
        const std::vector<S> cases {
            { "everything at its default", {}, "Full", "" },
            { "WIDTH, ATTACK, OUTPUT and Bypass, which Simple shows", { { pid::width, 5.0f }, { pid::attack, 5.0f }, { pid::output, -3.0f }, { pid::bypass, 1.0f } }, "Full", "" },
            { "SPACE", { { pid::space, 3.0f } }, "Full (1)", "SPACE +3.0 dB" },
            { "SHUFFLE while SPACE is 0", { { pid::shuffle, 300.0f } }, "Full", "" },
            { "SHUFFLE with SPACE", { { pid::shuffle, 300.0f }, { pid::space, -2.0f } }, "Full (2)", "SPACE -2.0 dB, SHUFFLE 300 Hz" },
            { "LOW MONO", { { pid::lowMono, 2.0f } }, "Full (1)", "LOW MONO 100 Hz" },
            { "LENGTH and FOCUS while ATTACK is 0", { { pid::length, 60.0f }, { pid::focus, -30.0f } }, "Full", "" },
            { "LENGTH with ATTACK", { { pid::length, 60.0f }, { pid::attack, 4.0f } }, "Full (1)", "LENGTH 60 ms" },
            { "FOCUS with ATTACK", { { pid::focus, -30.0f }, { pid::attack, -4.0f } }, "Full (1)", "FOCUS Low 30" },
            { "DRIVE", { { pid::drive, 25.0f } }, "Full (1)", "DRIVE 25 %" },
            { "MONO", { { pid::listen, 1.0f } }, "Full (1)", "LISTEN MONO" },
            { "SIDE", { { pid::listen, 2.0f } }, "Full (1)", "LISTEN SIDE" },
            { "three of them", { { pid::space, 3.0f }, { pid::lowMono, 2.0f }, { pid::drive, 25.0f } }, "Full (3)", "SPACE +3.0 dB, LOW MONO 100 Hz, DRIVE 25 %" },
            { "all of them", { { pid::attack, 12.0f }, { pid::space, -9.0f }, { pid::shuffle, 1500.0f }, { pid::lowMono, 4.0f }, { pid::length, 100.0f }, { pid::focus, 100.0f }, { pid::drive, 100.0f }, { pid::listen, 1.0f } },
              "Full (7)", "SPACE -9.0 dB, SHUFFLE 1500 Hz, LOW MONO 160 Hz, LENGTH 100 ms, FOCUS High 100, DRIVE 100 %, LISTEN MONO" } };
        for (const auto& c : cases)
        {
            for (auto* p : proc->getParameters())
                p->setValueNotifyingHost (p->getDefaultValue());
            for (const auto& [id, v] : c.set)
                setP (id, v);
            tickView (16.7);
            checkText (String ("U25 ") + c.what, view->fullButton.getButtonText(), c.button);
            const auto n = view->hiddenSettings().size();
            const auto start = ko (u8"Full에서 바꾼 설정 ") + String (n) + ko (u8"개: ");
            // (where the system's letters are much wider than on Windows the longest list is the names alone)
            const bool roomForAll = textWidth (uiFont (kHintText), start + c.list) <= (float) view->hintLabel.getWidth();
            if (n > 0)
                checkText ("U25 ... its hint lists them", view->hintFor (&view->fullButton), start + (roomForAll ? String (c.list) : view->hiddenSettings (false).joinIntoString (", ")));
            else
                check1 ("U25 ... its hint says what Full is", view->hintFor (&view->fullButton).startsWith ("Full "));
            check1 ("U25 ... LISTEN's mark is there only while LISTEN is on", view->listenMark.isVisible() == (get (pid::listen) > 0.5f));
        }
        // the longest list has its room; with a wider font it leaves the values out rather than being cut
        auto room = [&] { return (float) view->hintLabel.getWidth() - textWidth (uiFont (kHintText), view->hintFor (&view->fullButton)); };
        check1 ("U25 the longest list fits the hint bar (" + String (room(), 0) + " px to spare)", room() >= 0.0f);
        setFontStretchForTesting (1.25f);
        setP (pid::space, -8.9f);           // (the text is laid out anew when the list changes)
        tickView (16.7);
        checkText ("U25 ... font a quarter wider: the names alone", view->hintFor (&view->fullButton), ko (u8"Full에서 바꾼 설정 7개: SPACE, SHUFFLE, LOW MONO, LENGTH, FOCUS, DRIVE, LISTEN"));
        check1 ("U25 ... which fit (" + String (room(), 0) + " px to spare)", room() >= 0.0f);
        setFontStretchForTesting (1.0f);
        theme.setView (ViewId::Full);
        checkText ("U25 in Full itself there is nothing to count", view->fullButton.getButtonText(), "Full");
        check1 ("U25 ... and no mark: LISTEN's own button is lit", ! view->listenMark.isVisible() && view->monoButton.getToggleState());
        theme.setView (ViewId::Simple);
        // the mark: what it says, and a click on it
        for (float which : { 1.0f, 2.0f })
        {
            setP (pid::listen, which);
            tickView (16.7);
            const auto text = String ("LISTEN: ") + (which == 1.0f ? "MONO" : "SIDE") + ko (u8" — 누르면 끕니다");
            checkText ("U25 the mark says so", view->listenMark.getButtonText(), text);
            check1 ("U25 ... in full (" + String (textWidth (uiFont (kValueText, true), text), 0) + " of " + String (view->listenMark.getWidth()) + " px), over the line in the header",
                    1.12f * textWidth (uiFont (kValueText, true), text) <= (float) view->listenMark.getWidth() - 8.0f && view->listenMark.getBounds().toFloat().contains (engravedInk ("STEREO WIDTH")));
            const int steps = proc->getHistorySizeForTesting();
            view->listenMark.onClick();
            check1 ("U25 ... a click on it: stereo again, no undo step, the mark gone", get (pid::listen) == 0.0f && proc->getHistorySizeForTesting() == steps && ! view->listenMark.isVisible());
        }
        // on a mono track what lies on the sides has no effect: not counted, no mark
        {
            auto pm = std::make_unique<SensuAudioProcessor>();
            pm->setPlayConfigDetails (1, 1, sr, block);
            pm->prepareToPlay (sr, block);
            for (const auto& [id, v] : cases.back().set)
                setRaw (*pm, id, v);
            std::unique_ptr<AudioProcessorEditor> em (pm->createEditorAndMakeActive());
            auto& vm = dynamic_cast<SensuAudioProcessorEditor*> (em.get())->getView();
            vm.useManualClockForTesting();
            vm.tick (1000.0);
            checkText ("U25 all of them on a mono track: only the centre's", vm.hintFor (&vm.fullButton), ko (u8"Full에서 바꾼 설정 3개: LENGTH 100 ms, FOCUS High 100, DRIVE 100 %"));
            check1 ("U25 ... no mark; WIDTH greyed in Simple as in Full, and its hint says why", ! vm.listenMark.isVisible() && vm.knobs[kWidthKnob]->getAlpha() < 1.0f
                        && vm.wells[kWidthKnob]->getAlpha() < 1.0f && vm.knobs[kAttackKnob]->getAlpha() == 1.0f && vm.hintFor (vm.knobs[kWidthKnob]).startsWith (ko (u8"모노 트랙에는")));
            pm->editorBeingDeleted (em.get());
        }
        for (auto* p : proc->getParameters())
            p->setValueNotifyingHost (p->getDefaultValue());
        theme.setView (ViewId::Full);
    }

    // ================================================================ U26 measured in the picture: how large every text is, how well everything stands out
    {
        auto& theme = *SharedResourcePointer<ThemeManager>();
        // a mono track beside the stereo one: what it does not use is greyed
        auto pm = std::make_unique<SensuAudioProcessor>();
        pm->setPlayConfigDetails (1, 1, sr, block);
        pm->prepareToPlay (sr, block);
        std::unique_ptr<AudioProcessorEditor> em (pm->createEditorAndMakeActive());
        auto& vm = dynamic_cast<SensuAudioProcessorEditor*> (em.get())->getView();
        vm.useManualClockForTesting();
        vm.tick (1000.0);

        auto look = [&] (MainView& w, float scale, bool contrasts)
        {
            return measure::look ([&] (Graphics& g) { drawFaceplate (g, pal(), panelLayout (w.getShownView())); }, w, scale, contrasts);
        };
        // what lies under LISTEN's mark, and under OVER while it is lit, is covered on purpose
        auto covered = [&] (MainView& w, const measure::Text& t)
        {
            for (auto* c : std::initializer_list<Component*> { &w.listenMark, &w.overWord })
                if (t.owner == nullptr && c->isVisible() && (c != &w.overWord || w.overWord.getBrightness() > 0.0f) && c->getBounds().toFloat().expanded (1.0f).contains (t.ink))
                    return true;
            return false;
        };
        auto kindOf = [&] (MainView& w, const measure::Text& t) -> String
        {
            if (t.owner == nullptr)
            {
                for (const auto& r : engraveLog())
                    if (r.box.expanded (2.0f).contains (t.ink.getCentre()))
                        return r.group == "caption" || r.group == "lamp" ? "name" : r.group == "words" ? "words" : r.group == "scale" || r.group == "fan" ? "number" : "other";
                return "other";
            }
            if (dynamic_cast<ValueWell*> (t.owner) != nullptr || t.owner == &w.loudness)  return "value";
            if (t.owner == &w.overWord || (t.owner == &w.matchButton && w.getShownView() == ViewId::Simple)) return "name";
            return t.owner == &w.hintLabel ? "words" : t.owner == &w.fan ? "number" : "other";
        };
        auto faint = [] (const measure::Text& t) { return t.owner != nullptr && (! t.owner->isEnabled() || t.owner->getAlpha() < 1.0f); };

        for (auto v : { ViewId::Simple, ViewId::Full })
            for (auto t : { ThemeId::Sakura, ThemeId::Dark })
            {
                theme.setView (v);
                theme.setTheme (t);
                const bool simple = v == ViewId::Simple;
                const String label = String ("U26 ") + viewName (v) + " " + themeName (t);
                const auto& at = panelLayout (v);
                std::map<String, measure::Text> smallest;
                measure::Text dimmest, dimmestFaint;
                dimmest.contrast = dimmestFaint.contrast = 99.0f;
                int texts = 0, small = 0, dim = 0, thin = 0;
                auto judge = [&] (MainView& w, const char* when)
                {
                    const auto pic = look (w, 2.0f, true);
                    for (const auto& q : pic.texts)
                    {
                        if (covered (w, q))
                            continue;
                        ++texts;
                        const auto kind = kindOf (w, q);
                        // the sizes a web page would call 18, 15 ... px, at 100 %: the letters' square, not JUCE's height (a third more)
                        const float least = kind == "value" ? (simple ? 20.0f : 14.0f) : kind == "name" ? (simple ? 18.0f : 14.0f) : kind == "words" ? 15.0f : simple ? 14.0f : 13.0f;
                        if (smallest.count (kind) == 0 || q.em < smallest[kind].em)
                            smallest[kind] = q;
                        const bool isFaint = faint (q);
                        auto& d = isFaint ? dimmestFaint : dimmest;
                        if (q.contrast < d.contrast)
                            d = q;
                        auto tell = [&] (const String& what) { say ("    " + String (when) + ": '" + q.text + "' (" + kind + ", " + String (q.em, 1) + " px, " + String (q.contrast, 2) + " : 1) " + what); };
                        if (q.em < least - 0.01f)                                       { ++small; tell ("under " + String (least, 0) + " px"); }
                        if (q.contrast < (isFaint ? 3.0f : 4.5f))                       { ++dim; tell ("too faint"); }
                        if ((kind == "name" || kind == "value") && ! q.bold)            { ++thin; tell ("not bold"); }
                    }
                    return pic;
                };
                // music plays: WIDTH and ATTACK up, three settings from Full
                for (auto* p : proc->getParameters())
                    p->setValueNotifyingHost (p->getDefaultValue());
                for (const auto& [id, x] : std::initializer_list<std::pair<String, float>> { { pid::width, 5.0f }, { pid::attack, 9.0f }, { pid::space, 3.0f }, { pid::lowMono, 2.0f }, { pid::drive, 25.0f } })
                    setP (id, x);
                audioGain = 0.3f;
                runAudio (3.6);
                for (int k = 0; k < 200 && std::abs (view->attackRing.getShownDb()) < 6.0f; ++k)
                    runAudio (0.011);
                check1 (label + ": music plays, the ring is on, OVER is out", std::abs (view->attackRing.getShownDb()) >= 6.0f && view->overLamp.getBrightness() == 0.0f);
                const auto pic = judge (*view, "playing");

                // the shapes that say something: each against what it lies on
                std::vector<std::pair<String, float>> shapes;
                auto median = [] (std::vector<float> x) { std::sort (x.begin(), x.end()); return x[x.size() / 2]; };
                for (int k = 0; k < kNumKnobs; ++k)
                    if (at.knobs[k].shown)
                    {
                        const auto c = at.knobs[k].centre;
                        const float R = view->knobs[k]->getProperties()["capRadius"], a = view->knobs[k]->getPointerAngle();
                        shapes.push_back ({ knobSpec (k).caption + "'s pointer", jmin (pic.between (polar (c, 0.62f * R, a), polar (c, 0.62f * R, a + 0.4f)),
                                                                                       pic.between (polar (c, 0.62f * R, a), polar (c, 0.62f * R, a - 0.4f)),
                                                                                       pic.between (polar (c, 0.88f * R, a), polar (c, 0.88f * R, a + 0.3f))) });
                        const float r = (knobSpec (k).scaleRadius() + 4.0f) * at.knobs[k].size, mark = knobAngle (k, knobSpec (k).labels[1].first);
                        shapes.push_back ({ knobSpec (k).caption + "'s scale", pic.between (polar (c, r, mark), polar (c, r, mark + 0.07f)) });
                    }
                if (at.knobs[kNumKnobs].shown)
                {
                    const auto c = lowMonoCentre(), dot = view->lowMono->dotCentre (view->lowMono->getIndex()) + view->lowMono->getPosition().toFloat();
                    shapes.push_back ({ "LOW MONO's lit dot", pic.between (dot, dot + (dot - c) * (9.0f / dot.getDistanceFrom (c))) });
                }
                {
                    const auto& q = at.knobs[kAttackKnob];
                    const float r = geo::kRingR * q.size, end = view->attackRing.getShownDb();
                    shapes.push_back ({ "the ring around ATTACK on its track", pic.between (polar (q.centre, r, knobAngle (kAttackKnob, 0.5f * end)), polar (q.centre, r, knobAngle (kAttackKnob, -6.0f))) });
                }
                {
                    const auto bar = at.correlation;
                    const float x = bar.getCentreX() + 0.5f * (bar.getWidth() - 6.0f) * view->correlation.getValue(), y = bar.getCentreY();
                    shapes.push_back ({ "the correlation's marker on its bar", jmin (pic.between ({ x, y }, { x - 7.0f * at.correlationSize, y }), pic.between ({ x, y }, { x + 7.0f * at.correlationSize, y })) });
                    shapes.push_back ({ "the marker on the red part", measure::contrast (pal().barMark, pal().barRed) });
                    shapes.push_back ({ "the part under 0", pic.between ({ bar.getX() + 0.25f * bar.getWidth(), y }, { bar.getX() + 0.58f * bar.getWidth(), y }) });
                }
                {
                    const auto& f = at.fan;
                    std::vector<float> in, out, marks;
                    const float half = rad (view->fan.getWidthAfter()), before = rad (view->fan.getWidthBefore());
                    // a line across: the strongest of a few places on it, against a place beside it
                    auto across = [&] (float r, float angle, float reach, float beside)
                    {
                        float most = 1.0f;
                        const auto base = polar (f.pivot, r, angle + beside / r);
                        for (float d = -reach; d <= reach; d += 0.5f)
                            most = jmax (most, pic.between (polar (f.pivot, r, angle + d / r), base));
                        return most;
                    };
                    for (float r = 0.5f * f.radius; r < 0.95f * f.radius; r += 2.0f)
                    {
                        in.push_back (across (r, half, 1.5f, -6.0f));
                        out.push_back (across (r, half, 1.5f, 6.0f));
                        marks.push_back (across (r, before, 1.0f, 5.0f));
                    }
                    std::sort (marks.begin(), marks.end());
                    shapes.push_back ({ "the fan's edge on its leaf", median (in) });
                    shapes.push_back ({ "the fan's edge on the glass", median (out) });
                    shapes.push_back ({ "the dashes of the width before", marks[marks.size() * 3 / 4] });
                    float dots = 1.0f;                                                   // the newest dots, beside the fan
                    const auto glass = pic.at (polar (f.pivot, 0.8f * f.radius, rad (62.0f)));
                    for (float a = half + 0.12f; a < rad (80.0f); a += 0.01f)
                        for (float r = 0.15f * f.radius; r < 0.7f * f.radius; r += 0.75f)
                            dots = jmax (dots, measure::contrast (pic.at (polar (f.pivot, r, a)), glass));
                    shapes.push_back ({ "the dots on the glass", dots });
                }
                {
                    const auto& on = simple ? view->simpleButton : view->fullButton;
                    const auto& off = simple ? view->fullButton : view->simpleButton;
                    shapes.push_back ({ "the lit half of the switch, its edge", pic.between ({ (float) on.getBounds().getCentreX(), (float) on.getY() + 1.0f }, { (float) off.getBounds().getCentreX(), (float) off.getY() + 5.0f }) });
                }
                for (const auto& lamp : std::initializer_list<std::pair<const char*, Colour>> { { "IN's lamp, on against off", pal().lampOn }, { "OVER's lamp, on against off", pal().lampRedOn } })
                {
                    Colour seen[2];
                    for (int on = 0; on < 2; ++on)
                    {
                        Image img (SoftwareImageType().create (Image::RGB, 60, 60, true));
                        {
                            Graphics g (img);
                            g.fillAll (pal().plateBottom);
                            drawLamp (g, pal(), { 30.0f, 30.0f }, 14.0f, (float) on, lamp.second);
                        }
                        seen[on] = img.getPixelAt (30, 33);
                    }
                    shapes.push_back ({ lamp.first, measure::contrast (seen[0], seen[1]) });
                }
                int weak = 0;
                std::pair<String, float> weakest { String(), 99.0f };
                for (const auto& s : shapes)
                {
                    if (s.second < weakest.second)
                        weakest = s;
                    if (s.second < 3.0f)
                    {
                        ++weak;
                        say ("    " + s.first + ": " + String (s.second, 2) + " : 1");
                    }
                }

                // LISTEN on, over 0 dBFS; bypassed; nothing playing; a mono track
                setP (pid::listen, 1.0f);
                proc->outPeak.store (1.2f);
                proc->blockCount.fetch_add (1);
                for (int k = 0; k < 20; ++k)
                    tickView (11.0);
                (void) judge (*view, "LISTEN on, over");
                setP (pid::listen, 0.0f);
                setP (pid::bypass, 1.0f);
                runAudio (2.6);
                (void) judge (*view, "bypassed");
                setP (pid::bypass, 0.0f);
                for (int k = 0; k < 300; ++k)
                    tickView (16.7);
                (void) judge (*view, "at rest");
                vm.tick (2000.0);
                (void) judge (vm, "mono track");

                String sizes;
                for (const auto& [kind, q] : smallest)
                    sizes << (sizes.isEmpty() ? "" : ", ") << kind << " " << String (q.em, 1) << " (" << String (q.height, 1) << ") '" << q.text << "'";
                say ("  measured, " + label.substring (4) + ": smallest text in px (JUCE's height): " + sizes);
                check1 (label + ": every text large enough (" + String (texts) + " texts in five states, too small: " + String (small) + ", names and values not bold: " + String (thin) + ")", small == 0 && thin == 0);
                check1 (label + ": every text stands out, the least '" + dimmest.text + "' with " + String (dimmest.contrast, 2) + " : 1 (4.5 wanted); switched off '" + dimmestFaint.text + "' "
                            + String (dimmestFaint.contrast, 2) + " (3 wanted)", dim == 0 && dimmestFaint.contrast < 90.0f);
                check1 (label + ": every shape that says something stands out, the least " + weakest.first + " with " + String (weakest.second, 2) + " : 1 (3 wanted, " + String ((int) shapes.size()) + " measured)", weak == 0);
            }

        // the settings menu: its lines as the look-and-feel draws them (a line that cannot be chosen: the version)
        for (auto t : { ThemeId::Sakura, ThemeId::Dark })
        {
            theme.setTheme (t);
            Component page;
            page.setSize (240, 400);
            page.setLookAndFeel (&view->getLookAndFeel());
            int lines = 0, bad = 0;
            const auto pic = measure::look ([&] (Graphics& g)
            {
                auto& lf = view->getLookAndFeel();
                g.fillAll (lf.findColour (PopupMenu::backgroundColourId));
                int y = 0;
                auto menu = view->createSettingsMenu();
                for (PopupMenu::MenuItemIterator it (menu); it.next();)
                {
                    const auto& item = it.getItem();
                    const Rectangle<int> area (0, y, 240, 32);
                    if (item.isSectionHeader)
                        lf.drawPopupMenuSectionHeader (g, area, item.text);
                    else
                        lf.drawPopupMenuItem (g, area, item.isSeparator, item.isEnabled, false, item.isTicked, false, item.text, {}, nullptr, nullptr);
                    y += item.isSeparator ? 8 : 32;
                }
            }, page, 2.0f);
            for (const auto& q : pic.texts)
            {
                ++lines;
                const bool version = q.text.startsWith ("Sensu");
                if (q.em < 14.0f || q.contrast < (version ? 3.0f : 4.5f))
                {
                    ++bad;
                    say ("    menu line '" + q.text + "': " + String (q.em, 1) + " px, " + String (q.contrast, 2) + " : 1");
                }
            }
            page.setLookAndFeel (nullptr);
            check1 (String ("U26 ") + themeName (t) + ": the settings menu's lines are large enough and stand out (" + String (lines) + ")", bad == 0 && lines >= 10);
        }
        theme.setTheme (ThemeId::Sakura);

        // no text over another one, none cut off, at every UI scale
        for (auto v : { ViewId::Simple, ViewId::Full })
        {
            theme.setView (v);
            setP (pid::space, 3.0f);
            runAudio (0.6);
            int bad = 0, looked = 0;
            float closest = 1.0e6f;
            for (float s : kScales)
                for (int state = 0; state < 2; ++state)
                {
                    setP (pid::listen, (float) state);
                    tickView (16.7);
                    const auto pic = look (*view, s, false);
                    std::vector<measure::Text> texts;
                    for (const auto& t : pic.texts)
                        if (! covered (*view, t))
                            texts.push_back (t);
                    looked += (int) texts.size();
                    for (size_t i = 0; i < texts.size(); ++i)
                    {
                        const auto& t = texts[i];
                        const auto room = t.owner != nullptr ? t.owner->getBounds().toFloat() : Rectangle<float> (geo::kEar, 0.0f, (float) geo::kWidth - 2.0f * geo::kEar, geo::kHintTop);
                        if (! room.expanded (0.5f).contains (t.ink))
                        {
                            ++bad;
                            say ("    " + String (roundToInt (100.0f * s)) + " %: '" + t.text + "' at " + t.ink.toString() + " reaches past " + room.toString());
                        }
                        for (size_t j = i + 1; j < texts.size(); ++j)
                        {
                            const auto& u = texts[j];
                            if (t.ink.expanded (1.0f).intersects (u.ink))
                            {
                                ++bad;
                                say ("    " + String (roundToInt (100.0f * s)) + " %: '" + t.text + "' over '" + u.text + "'");
                            }
                            // two scales side by side must not read as one number: "+9 150"
                            const bool sameRow = t.ink.getY() < u.ink.getBottom() && u.ink.getY() < t.ink.getBottom();
                            if (t.owner == nullptr && u.owner == nullptr && sameRow)
                                closest = jmin (closest, jmax (u.ink.getX() - t.ink.getRight(), t.ink.getX() - u.ink.getRight()));
                        }
                    }
                }
            check1 (String ("U26 ") + viewName (v) + ", all five UI scales: no text over another one, none cut off (" + String (looked) + " texts)", bad == 0 && looked > 100);
            check1 (String ("U26 ") + viewName (v) + ": two texts side by side on the panel are at least 12 px apart (" + String (closest, 1) + ")", closest >= 12.0f);
        }
        pm->editorBeingDeleted (em.get());
        em.reset();
        audioGain = 1.0f;
        for (auto* p : proc->getParameters())
            p->setValueNotifyingHost (p->getDefaultValue());
        theme.setTheme (ThemeId::Sakura);
        theme.setView (ViewId::Full);
        look (*view, 1.0f, false);          // (the lettering's list is the Full view's again)
    }

    // ================================================================ U28 nothing of a knob is cut off, its shadow included
    for (auto v : { ViewId::Full, ViewId::Simple })
    {
        SharedResourcePointer<ThemeManager>()->setView (v);
        int cut = 0, knobs = 0;
        for (auto* kn : view->knobs)
        {
            if (! kn->isVisible())
                continue;
            ++knobs;
            const auto place = kn->getBounds().withPosition (50, 50);
            Image img (Image::RGB, place.getWidth() + 100, place.getHeight() + 100, true);
            {
                Graphics g (img);
                g.fillAll (Colours::white);
                drawCap (g, pal(), place.toFloat().getCentre(), kn->getProperties()["capRadius"], 0.0f);
            }
            for (int y = 0; y < img.getHeight(); ++y)
                for (int x = 0; x < img.getWidth(); ++x)
                    if (! place.contains (x, y) && img.getPixelAt (x, y).getBrightness() < 0.99f)
                        ++cut;
        }
        check (String ("U28 ") + viewName (v) + ": pixels of the " + String (knobs) + " knobs outside their components", (float) cut, 0.0f, 0.0f);
    }
    SharedResourcePointer<ThemeManager>()->setView (ViewId::Full);

    // ================================================================ U18 no product or company name anywhere
    {
        int hits = 0;
        for (const auto& t : engraveLog())
            hits += brandHits (t.text);
        for (const auto& t : allHints (false))
            hits += brandHits (t);
        for (auto* p : proc->getParameters())
        {
            hits += brandHits (p->getName (100));
            for (int i = 0; i < p->getNumSteps() && i < 64; ++i)
                hits += brandHits (p->getText ((float) i / (float) jmax (1, p->getNumSteps() - 1), 100));
        }
        auto menu = view->createSettingsMenu();
        for (PopupMenu::MenuItemIterator it (menu); it.next();)
            hits += brandHits (it.getItem().text);
        check ("U18 names of products or companies in the lettering, hints, parameters, menu", (float) hits, 0.0f, 0.0f);
    }

    // ================================================================ U30 LOUDNESS is the reading of the sound that is set
    {
        auto p = makeProc (block, [&] (SensuAudioProcessor& q) { setRaw (q, pid::width, 9.0f); setRaw (q, pid::space, 6.0f); });
        std::unique_ptr<AudioProcessorEditor> e (p->createEditorAndMakeActive());
        auto& v = dynamic_cast<SensuAudioProcessorEditor*> (e.get())->getView();
        v.useManualClockForTesting();
        double t = 1000.0;
        int pos = 0;
        auto play = [&] (int blocks)
        {
            AudioBuffer<float> buf (2, block);
            MidiBuffer m;
            for (int k = 0; k < blocks; ++k, pos = (pos + block) % (len - block))
            {
                for (int c = 0; c < 2; ++c)
                    buf.copyFrom (c, 0, signal, c, pos, block);
                fakeMs += 11;
                p->processBlock (buf, m);
                v.tick (t += 10.7);
            }
        };
        play (300);
        const auto before = v.loudness.getText();
        // the host stops calling the plug-in; WIDTH and SPACE go back to 0
        setRaw (*p, pid::width, 0.0f);
        setRaw (*p, pid::space, 0.0f);
        for (int k = 0; k < 30; ++k)
            v.tick (t += 16.7);
        check1 ("U30 WIDTH and SPACE set to 0 while nothing plays: LOUDNESS, " + before + " until then, says nothing now ('" + v.loudness.getText() + "')",
                before.getFloatValue() > 1.0f && v.loudness.getText() == "-");
        play (120);
        check ("U30 ... when it plays again: the new sound's (dB)", v.loudness.getText().getFloatValue(), 0.0f, 0.15f);
        p->editorBeingDeleted (e.get());
    }

    // ================================================================ U31 a fine wheel or a touchpad: the parts of a notch add up to a notch
    // (the wheels of both systems: a Mac marks such parts as smooth)
    const bool ownWheel = Knob::macWheel;
    for (const bool mac : { false, true })
    {
        Knob::macWheel = mac;
        const String whose = mac ? "U31 a Mac's wheel, " : "U31 ";
        for (int k = 0; k < kNumKnobs; ++k)
        {
            auto& kn = *view->knobs[k];
            const String id = knobSpec (k).paramID;
            const float interval = (float) kn.getInterval();
            for (float way : { 1.0f, -1.0f })
            {
                float ends[4];
                int i = 0;
                for (int parts : { 1, 3, 40, 120 })
                {
                    fakeMs += 1000;
                    clock += 2000;
                    param (id)->setValueNotifyingHost (0.4f);
                    for (int j = 0; j < parts; ++j)
                        wheelRaw (kn, way * 0.5f * (120.0f / (float) parts) / 256.0f, mac && parts > 1);
                    ends[i++] = get (id);
                }
                const float moved = std::abs (ends[0] - param (id)->convertFrom0to1 (0.4f)), tol = jmax (1.01f * interval, 0.002f * std::abs (ends[0]));
                check1 (whose + knobSpec (k).caption + (way > 0.0f ? " up" : " down") + ": a notch in one, 3, 40 or 120 messages ends at " + String (ends[0], 2) + ", "
                            + String (ends[1], 2) + ", " + String (ends[2], 2) + ", " + String (ends[3], 2),
                        moved > 0.0f && std::abs (ends[1] - ends[0]) <= tol && std::abs (ends[2] - ends[0]) <= tol && std::abs (ends[3] - ends[0]) <= tol);
                if (mac)
                {
                    // a mouse's wheel turned slowly sends less than a step of the value for a notch there: a step it is all the same,
                    // one and not two (OUTPUT has finer steps than the others: the message is worth one and a half of them)
                    fakeMs += 1000;
                    clock += 2000;
                    param (id)->setValueNotifyingHost (0.4f);
                    const float from = get (id);
                    const float step = id == pid::shuffle || id == pid::focus ? 1.0f : id == pid::output ? 0.01f : 0.1f, most = id == pid::output ? 2.0f : 1.0f;
                    int moves = 0;
                    for (int j = 0; j < 10; ++j)
                    {
                        const float before = get (id);
                        wheelRaw (kn, way * 1.0f / 256.0f);
                        const float steps = (get (id) - before) * way / step;
                        moves += steps > 0.9f && steps < most + 0.1f ? 1 : 0;
                    }
                    check1 (whose + knobSpec (k).caption + (way > 0.0f ? " up" : " down") + ", turned slowly: " + String (moves) + " of ten notches are a step, " + String (from, 2)
                                + " -> " + String (get (id), 2), moves == 10);
                }
            }
        }
        // a slow swipe is one step of the history
        auto& kn = *view->knobs[kWidthKnob];
        fakeMs += 1000;
        param (pid::width)->setValueNotifyingHost (param (pid::width)->convertTo0to1 (0.0f));
        const float from = get (pid::width);
        const int steps = proc->getHistorySizeForTesting();
        for (int j = 0; j < 100; ++j)
        {
            wheelRaw (kn, 0.5f * 6.0f / 256.0f, mac);
            fakeMs += 10;
        }
        const float to = get (pid::width);
        check1 (whose + "WIDTH swiped five notches in a second: " + String (from, 1) + " -> " + String (to, 1) + ", one undo step",
                to > from + 1.0f && to < from + 5.0f && proc->getHistorySizeForTesting() - steps == 1);
        proc->undo();
        check (whose + "... Undo: back", get (pid::width), from, 1.0e-4f);
    }
    Knob::macWheel = ownWheel;

    // ================================================================ U32 OVER is about what goes out, bypassed or not
    {
        auto p = makeProc (block, [&] (SensuAudioProcessor& q) { setRaw (q, pid::bypass, 1.0f); });
        std::unique_ptr<AudioProcessorEditor> e (p->createEditorAndMakeActive());
        auto& v = dynamic_cast<SensuAudioProcessorEditor*> (e.get())->getView();
        v.useManualClockForTesting();
        AudioBuffer<float> buf (2, block);
        MidiBuffer m;
        float peak = 0.0f;
        for (int k = 0; k < 60; ++k)
        {
            for (int c = 0; c < 2; ++c)
                buf.copyFrom (c, 0, signal, c, k * block, block);
            buf.applyGain (1.5f / jmax (0.1f, buf.getMagnitude (0, block)));
            fakeMs += 11;
            p->processBlock (buf, m);
            peak = jmax (peak, buf.getMagnitude (0, block));
            v.tick (1000.0 + 10.7 * k);
        }
        check1 ("U32 bypassed and over 0 dBFS (output peak " + String (peak, 2) + "): OVER is lit", peak > 1.0f && v.overLamp.getTarget() == 1.0f);
        p->editorBeingDeleted (e.get());
    }

    // ================================================================ U33 hints that say how it is
    {
        check1 ("U33 the fan and the bar show the stereo sound, and their hints say so: LISTEN does not change them",
                view->hintFor (&view->fan).contains (ko (u8"LISTEN과 상관없이")) && view->hintFor (&view->correlation).contains (ko (u8"LISTEN과 상관없이")));
        // the means over the whole signal, played with LISTEN at stereo, MONO and SIDE
        double means[3][2] {};
        for (int which = 0; which < 3; ++which)
        {
            setP (pid::listen, (float) which);
            runAudio (1.0);
            const int blocks = len / block;
            for (int k = 0; k < blocks; ++k)
            {
                runAudio ((double) block / sr);
                means[which][0] += view->fan.getWidthAfter() / (double) blocks;
                means[which][1] += view->correlation.getValue() / (double) blocks;
            }
        }
        for (int which : { 1, 2 })
            check1 (String ("U33 ... LISTEN ") + (which == 1 ? "MONO" : "SIDE") + ": the fan (" + String (means[0][0], 1) + " -> " + String (means[which][0], 1)
                        + " degrees) and the bar (" + String (means[0][1], 2) + " -> " + String (means[which][1], 2) + ") stay as they were",
                    std::abs (means[which][0] - means[0][0]) < 1.0 && std::abs (means[which][1] - means[0][1]) < 0.03);
        setP (pid::listen, 0.0f);
        for (int k = 0; k < 300; ++k)
            tickView (16.7);
        const auto copy = view->hintFor (&view->copyButton);
        check1 ("U33 Copy's hint says that Undo takes it back", copy.contains ("Undo"));
        for (auto* b : { &view->monoButton, &view->sideButton })
            check1 ("U33 " + b->getButtonText() + ": the hint says to switch it off before an export in real time", view->hintFor (b).contains (ko (u8"실시간으로 내보낼 때는 꺼")));
        check1 ("U33 OUTPUT: fine movement with Ctrl (Cmd) or Shift", view->hintFor (view->knobs[kOutputKnob]).contains ("Shift"));
    }

    // ================================================================ U34 Ctrl, Cmd and Shift: a tenth of the movement, on every knob
    for (int k = 0; k < kNumKnobs; ++k)
    {
        auto& kn = *view->knobs[k];
        const String id = knobSpec (k).paramID;
        float moved[4];
        int i = 0;
        for (int key : { 0, (int) ModifierKeys::commandModifier, (int) ModifierKeys::shiftModifier, (int) ModifierKeys::ctrlModifier })
        {
            param (id)->setValueNotifyingHost (0.3f);
            const float from = param (id)->getValue();
            const ModifierKeys mods (ModifierKeys::leftButtonModifier | key);
            const auto a = centreOf (kn);
            kn.mouseDown (mk (kn, a, a, 1, false, mods));
            for (int j = 1; j <= 40; ++j)
                kn.mouseDrag (mk (kn, a + Point<float> (0.0f, -(float) j), a, 1, true, mods));
            kn.mouseUp (mk (kn, a + Point<float> (0.0f, -40.0f), a, 1, true, mods));
            moved[i++] = param (id)->getValue() - from;
            fakeMs += 1000;
        }
        check1 ("U34 " + knobSpec (k).caption + " dragged 40 px: " + String (moved[0], 3) + ", with Ctrl / Cmd " + String (moved[1], 3) + ", with Shift " + String (moved[2], 3)
                    + ", with Ctrl on any system " + String (moved[3], 3),
                std::abs (moved[0] - 0.16f) < 0.007f && std::abs (moved[1] - 0.016f) < 0.007f && std::abs (moved[2] - 0.016f) < 0.007f && std::abs (moved[3] - 0.016f) < 0.007f);
    }
    // a wheel turned up while Shift is down: a Mac tells it as a turn to the side
    {
        int wrong = 0;
        String which;
        for (int k = 0; k <= kNumKnobs; ++k)
        {
            auto& c = k < kNumKnobs ? static_cast<Component&> (*view->knobs[k]) : *view->lowMono;
            const String id = k < kNumKnobs ? knobSpec (k).paramID : String (pid::lowMono), nm = k < kNumKnobs ? knobSpec (k).caption : String ("LOW MONO");
            fakeMs += 1000;
            param (id)->setValueNotifyingHost (k < kNumKnobs ? 0.4f : param (id)->convertTo0to1 (3.0f));
            const float from = param (id)->getValue();
            MouseWheelDetails w {};
            w.deltaX = 120.0f / 512.0f;
            const auto a = centreOf (c);
            c.mouseWheelMove (mk (c, a, a, 0, false, ModifierKeys (ModifierKeys::shiftModifier)), w);
            if (param (id)->getValue() <= from)
            {
                ++wrong;
                which << " " << nm;
            }
        }
        check1 ("U34 one notch up with Shift down, told as a turn to the side: knobs that did not go up: " + String (wrong) + which, wrong == 0);
    }

    // ================================================================ U35 the wheel during a drag does nothing
    {
        auto wheelHeld = [&] (Component& c, float delta)
        {
            MouseWheelDetails w {};
            w.deltaY = delta;
            const auto a = centreOf (c);
            c.mouseWheelMove (mk (c, a, a, 0, false, left), w);
        };
        for (int k = 0; k <= kNumKnobs; ++k)
        {
            auto& c = k < kNumKnobs ? static_cast<Component&> (*view->knobs[k]) : *view->lowMono;
            const String id = k < kNumKnobs ? knobSpec (k).paramID : String (pid::lowMono), nm = k < kNumKnobs ? knobSpec (k).caption : String ("LOW MONO");
            fakeMs += 1000;
            param (id)->setValueNotifyingHost (k < kNumKnobs ? 0.4f : param (id)->convertTo0to1 (3.0f));
            const auto a = k < kNumKnobs ? centreOf (c) : view->lowMono->capCentre();
            const int begun = gestures.begun, ended = gestures.ended;
            c.mouseDown (mk (c, a, a, 1, false, left));
            c.mouseDrag (mk (c, a + Point<float> (0.0f, -30.0f), a, 1, true, left));
            const float before = param (id)->getValue();
            const int during = gestures.begun;
            for (float d : { -0.5f, -0.02f, -0.02f, -0.2f, 0.5f })
                wheelHeld (c, d);
            const bool same = param (id)->getValue() == before && gestures.begun == during && gestures.ended == ended;
            c.mouseUp (mk (c, a + Point<float> (0.0f, -30.0f), a, 1, true, left));
            check1 ("U35 " + nm + ": wheel turned while it is dragged: the value stays, no gesture of its own; one gesture in all",
                    same && param (id)->getValue() == before && gestures.begun - begun == 1 && gestures.ended - ended == 1);
        }
    }

    // ================================================================ U36 a right or a middle click changes nothing
    for (int button : { (int) ModifierKeys::rightButtonModifier, (int) ModifierKeys::middleButtonModifier })
    {
        const ModifierKeys mods (button);
        const String with (button == ModifierKeys::rightButtonModifier ? "right" : "middle");
        fakeMs += 1000;
        auto start = [&]                  // none of the knobs at its default: a double-click would show
        {
            for (int k = 0; k < kNumKnobs; ++k)
                proc->apvts.getParameter (knobSpec (k).paramID)->setValueNotifyingHost (0.3f);
            setP (pid::lowMono, 1.0f);
            setP (pid::bypass, 0.0f);
        };
        start();
        auto values = [&]
        {
            std::vector<float> v;
            for (auto* p : proc->getParameters())
                v.push_back (p->getValue());
            return v;
        };
        const auto before = values();
        const int begun = gestures.begun;
        int moved = 0;
        for (auto* kn : view->knobs)
        {
            dragRaw (*kn, centreOf (*kn), centreOf (*kn) + Point<float> (0.0f, -40.0f), mods);
            clickRaw (*kn, centreOf (*kn), mods, 1);
            clickRaw (*kn, centreOf (*kn), mods, 2);
            kn->mouseDoubleClick (mk (*kn, centreOf (*kn), centreOf (*kn), 2, false, mods));
            if (values() != before)
            {
                ++moved;
                start();
            }
        }
        check ("U36 " + with + " button on the knobs: dragged, clicked, double-clicked: knobs that moved", (float) moved, 0.0f, 0.0f);
        auto& lm = *view->lowMono;
        clickRaw (lm, lm.labelCentre (2), mods);
        clickRaw (lm, lm.dotCentre (4), mods);
        dragRaw (lm, lm.capCentre(), lm.capCentre() + Point<float> (0.0f, -60.0f), mods);
        clickRaw (lm, lm.capCentre(), mods, 2);
        lm.mouseDoubleClick (mk (lm, lm.capCentre(), lm.capCentre(), 2, false, mods));
        check ("U36 " + with + " button on LOW MONO: a number, a dot, a drag, a double-click: still at", get (pid::lowMono), 1.0f, 0.0f);
        clickRaw (*view->inLever, view->inLever->leverCentre(), mods);
        check ("U36 " + with + " click on the lever IN: Bypass", get (pid::bypass), 0.0f, 0.0f);
        check ("U36 " + with + " button: gestures begun", (float) (gestures.begun - begun), 0.0f, 0.0f);
        // the buttons (a click is a press and a release over it: whether the press counts is what can be asked here)
        int press = 0, pressLeft = 0, menus = 0;
        const auto openMenu = view->gearButton.onClick;
        view->gearButton.onClick = [&menus] { ++menus; };
        String which;
        setP (pid::listen, 1.0f);
        SharedResourcePointer<ThemeManager>()->setView (ViewId::Simple);
        tickView (16.7);
        auto pressed = [&] (Button& b, ModifierKeys m)
        {
            const auto a = centreOf (b);
            Component& c = b;
            c.mouseDown (mk (c, a, a, 1, false, m));
            const bool down = b.isDown();
            c.mouseDrag (mk (c, { -50.0f, -50.0f }, a, 1, true, m));       // (let go beside it: no click, no menu)
            c.mouseUp (mk (c, { -50.0f, -50.0f }, a, 1, true, m));
            return down;
        };
        auto pressAll = [&] (std::initializer_list<Button*> buttons)
        {
            for (auto* b : buttons)
            {
                if (pressed (*b, mods)) { ++press; which << " " << b->getName(); }
                pressLeft += pressed (*b, left) ? 1 : 0;
            }
        };
        pressAll ({ &view->listenMark });
        setP (pid::listen, 0.0f);
        SharedResourcePointer<ThemeManager>()->setView (ViewId::Full);
        tickView (16.7);
        pressAll ({ &view->monoButton, &view->sideButton, &view->matchButton, &view->aButton, &view->bButton, &view->copyButton, &view->simpleButton, &view->fullButton, &view->gearButton });
        view->gearButton.onClick = openMenu;
        check1 ("U36 " + with + " button on the buttons: pressed " + String (press) + which + " (with the left one all " + String (pressLeft) + ")", press == 0 && pressLeft == 10 && menus == 0);
        // JUCE's buttons go down with every move while a button of the mouse is held (which only a real mouse over them shows), so
        // what counts is what they get to hear
        struct Hearing : public Button
        {
            explicit Hearing (const String& n) : Button (n) {}
            void paintButton (Graphics&, bool, bool) override {}
            void mouseDown (const MouseEvent&) override { heard << "down "; }
            void mouseDrag (const MouseEvent&) override { heard << "move "; }
            void mouseUp (const MouseEvent&) override   { heard << "up "; }
            String heard;
        };
        static_assert (std::is_base_of_v<LeftButtonOnly<TextButton>, PanelButton> && std::is_base_of_v<LeftButtonOnly<Button>, ListenMark>
                       && std::is_base_of_v<LeftButtonOnly<Button>, GearButton>);
        LeftButtonOnly<Hearing> one ("one");
        one.setBounds (0, 0, 60, 30);
        auto unsteady = [&] (ModifierKeys down, ModifierKeys then)
        {
            one.heard.clear();
            Component& c = one;
            const auto a = centreOf (one);
            c.mouseDown (mk (c, a, a, 1, false, down));
            c.mouseDrag (mk (c, a + Point<float> (1.0f, 0.0f), a, 1, true, then));
            c.mouseUp (mk (c, a + Point<float> (1.0f, 0.0f), a, 1, true, then));
            return one.heard.trim();
        };
        checkText ("U36 " + with + " click by a hand that moves by a pixel: the button hears", unsteady (mods, mods), "");
        checkText ("U36 ... the left one", unsteady (left, left), "down move up");
        checkText ("U36 ... the left one, and the " + with + " one as well before it is let go", unsteady (left, mods), "down move up");
    }

    // ================================================================ U37 a pause of 0.7 s ends a run of wheel steps: two runs, two undo steps
    for (int k : { (int) kWidthKnob, (int) kNumKnobs })
    {
        auto& c = k < kNumKnobs ? static_cast<Component&> (*view->knobs[k]) : *view->lowMono;
        const String id = k < kNumKnobs ? knobSpec (k).paramID : String (pid::lowMono), nm = k < kNumKnobs ? knobSpec (k).caption : String ("LOW MONO");
        fakeMs += 10000;
        param (id)->setValueNotifyingHost (k < kNumKnobs ? 0.5f : 0.0f);
        const float start = get (id);
        const int steps = proc->getHistorySizeForTesting();
        for (int j = 0; j < 2; ++j) { wheelRaw (c, 0.5f); fakeMs += 100; }
        const float first = get (id);
        fakeMs += 600;                    // (0.7 s after the last step)
        for (int j = 0; j < 2; ++j) { wheelRaw (c, 0.5f); fakeMs += 100; }
        const float second = get (id);
        check1 ("U37 " + nm + ": two runs of the wheel, 0.7 s between them (" + String (start, 1) + " -> " + String (first, 1) + " -> " + String (second, 1) + "): two undo steps",
                proc->getHistorySizeForTesting() - steps == 2 && first > start && second > first);
        proc->undo();
        check ("U37 ... Undo: after the first run", get (id), first, 1.0e-4f);
        proc->undo();
        check ("U37 ... again: before both", get (id), start, 1.0e-4f);
    }

    // ================================================================ U38 a settings file that cannot be read, or says something that is no choice
    {
        auto& theme = *SharedResourcePointer<ThemeManager>();
        theme.setTheme (ThemeId::Dark);
        theme.setScale (1.5f);
        theme.setView (ViewId::Full);
        const File shared = testRoot.getChildFile ("Shared2.settings");
        testSettings.copyFileTo (shared);
        ThemeManager::setSettingsFileForTesting (shared);
        const auto good = shared.loadFileAsString();
        check1 ("U38 (the file is as this test expects it)", good.contains ("name=\"scale\" val=\"1.5\"") && good.contains ("Dark"));
        auto wait = [&] { for (int k = 0; k < 61; ++k) tickView (16.7); };
        auto shown = [&] { return String (themeName (currentTheme())) + " " + String (theme.getScale(), 2) + " " + viewName (currentView()); };
        int bad = 0;
        for (const char* scale : { "nan", "inf", "-1", "1.1", "abc", "" })
        {
            shared.replaceWithText (good.replace ("name=\"scale\" val=\"1.5\"", String ("name=\"scale\" val=\"") + scale + "\""));
            wait();
            if (shown() != "Dark 1.50 Full")
            {
                ++bad;
                say ("    scale \"" + String (scale) + "\": " + shown());
                theme.setTheme (ThemeId::Dark);
                theme.setScale (1.5f);
                theme.setView (ViewId::Full);
            }
        }
        check ("U38 scales that are none (nan, inf, -1, 1.1, abc, nothing) in the settings file: windows that changed", (float) bad, 0.0f, 0.0f);
        shared.replaceWithText (good.replace ("Dark", "Sakura").replace ("name=\"scale\" val=\"1.5\"", "name=\"scale\" val=\"nan\""));
        wait();
        checkText ("U38 ... what else it says counts", shown(), "Sakura 1.50 Full");
        shared.replaceWithText (good);
        wait();
        checkText ("U38 whole again", shown(), "Dark 1.50 Full");
       #if JUCE_WINDOWS
        // another program holds the file at the moment the first window opens
        {
            const File held = testRoot.getChildFile ("Held.settings");
            held.replaceWithText (good);
            ThemeManager::setSettingsFileForTesting (held);
            FILE* f = nullptr;
            f = _wfsopen (held.getFullPathName().toWideCharPointer(), L"r", _SH_DENYRW);
            check1 ("U38 (the file can be locked here)", f != nullptr);
            {
                ThemeManager first;                          // (what the first window makes)
                const auto while_ = String (themeName (currentTheme()));
                if (f != nullptr)
                    std::fclose (f);
                first.syncWithFile();                        // the look once a second
                checkText ("U38 the settings file is locked when the window opens (" + while_ + "); a second after the lock is gone", String (themeName (currentTheme())) + " " + String (first.getScale(), 2) + " " + viewName (currentView()),
                           "Dark 1.50 Full");
            }
        }
       #endif
        ThemeManager::setSettingsFileForTesting (testSettings);
        theme.setTheme (ThemeId::Sakura);
        theme.setScale (1.0f);
        theme.setView (ViewId::Full);
    }

    // ================================================================ U39 audio that arrives in large parts: the displays do not fall down in between
    for (int samples : { 16384, 32768 })
    {
        auto p = makeProc (samples, [&] (SensuAudioProcessor& q) { setRaw (q, pid::width, 3.0f); });
        std::unique_ptr<AudioProcessorEditor> e (p->createEditorAndMakeActive());
        auto& v = dynamic_cast<SensuAudioProcessorEditor*> (e.get())->getView();
        v.useManualClockForTesting();
        AudioBuffer<float> buf (2, samples);
        MidiBuffer m;
        const double every = 1000.0 * samples / sr;
        double t = 1000.0, nextBlock = 1000.0;
        float least = 1.0f;
        bool lit = true, known = true;
        for (; t < 13000.0; t += 16.7)
        {
            if (t >= nextBlock)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < samples; ++i)
                        buf.setSample (c, i, signal.getSample (c, (int) (((int64) (nextBlock / every) * samples + i) % len)));
                fakeMs += (uint32) every;
                p->processBlock (buf, m);
                nextBlock += every;
            }
            v.tick (t);
            if (t > 5000.0)
            {
                least = jmin (least, v.fan.getFade());
                lit = lit && v.correlation.isLit();
                known = known && v.loudness.getText() != "-";
            }
        }
        check1 ("U39 one block of " + String (samples) + " samples every " + String (every, 0) + " ms: the fan's dots stay at " + String (100.0f * least, 0) + " %, the bar and LOUDNESS stay", least >= 0.999f && lit && known);
        double gone = -1.0;
        for (const double from = t; t < from + 6000.0 && gone < 0.0; t += 16.7)
        {
            v.tick (t);
            if (v.fan.getWidthAfter() < 0.0f && ! v.correlation.isLit())
                gone = t - from;
        }
        check1 ("U39 ... and when it stops, both have gone to rest " + String (gone, 0) + " ms later", gone > 0.0 && gone < 3200.0);
        p->editorBeingDeleted (e.get());
    }

    // ================================================================ U40 wherever the mouse is on the panel, the hint bar says what is there
    for (auto vw : { ViewId::Full, ViewId::Simple })
    {
        auto& theme = *SharedResourcePointer<ThemeManager>();
        theme.setView (vw);
        tickView (16.7);
        {
            Image img (Image::RGB, geo::kWidth, geo::kHeight, true);
            Graphics g (img);
            drawFaceplate (g, pal(), panelLayout (vw));
        }
        float widest = 0.0f;
        auto hintAt = [&] (Point<float> pos)
        {
            const auto h = view->hintAt (pos);
            widest = jmax (widest, textWidth (uiFont (kHintText), h));
            return h;
        };
        int without = 0, looked = 0;
        for (const auto& t : engraveLog())
        {
            if (t.group == "title")
                continue;
            ++looked;
            const auto h = hintAt (t.ink.getCentre());
            if (h == MainView::defaultHint() || h.isEmpty())
            {
                ++without;
                say ("    no hint: '" + t.text + "' (" + t.group + ") at " + t.ink.getCentre().toString());
            }
        }
        check1 (String ("U40 ") + viewName (vw) + ": every piece of lettering on the panel has a hint (" + String (looked) + ", without: " + String (without) + ")", without == 0 && looked > 20);
        // the places by name: a caption's middle, a scale's numbers, a ring, a lamp, the ends of the bar
        struct Place { String what; Point<float> at; String starts; };
        std::vector<Place> places;
        const auto& at = panelLayout (vw);
        for (int k = 0; k <= kNumKnobs; ++k)
        {
            const auto& q = at.knobs[k];
            if (! q.shown)
                continue;
            const auto nm = k < kNumKnobs ? knobSpec (k).caption : String ("LOW MONO");
            places.push_back ({ nm + "'s caption", q.name.getCentre(), nm });
            if (! q.words.isEmpty())
                places.push_back ({ nm + "'s words", q.words.getCentre(), nm });
            for (int i = 0; k < kNumKnobs && i < (int) knobSpec (k).labels.size(); ++i)
                places.push_back ({ nm + "'s number " + knobSpec (k).labels[(size_t) i].second, knobLabelBox (q, k, i).getCentre(), nm });
        }
        for (float db : { -9.0f, -3.0f, 3.0f, 9.0f })
            places.push_back ({ "the ring around ATTACK", polar (at.knobs[kAttackKnob].centre, geo::kRingR * at.knobs[kAttackKnob].size, knobAngle (kAttackKnob, db)), "ATTACK" });
        places.push_back ({ "the lamp of IN", at.inLamp, "IN " });
        places.push_back ({ "the word IN", at.inName.getCentre(), "IN " });
        places.push_back ({ "the lamp OVER", at.over, "OVER" });
        places.push_back ({ "the word OVER", at.overName.getCentre(), "OVER" });
        places.push_back ({ "the word LOUDNESS", at.loudnessName.getCentre(), "LOUDNESS" });
        for (const auto& b : at.barEnds)
            places.push_back ({ "an end of the bar", b.getCentre(), ko (u8"좌우가 얼마나") });
        if (! at.listenName.isEmpty())
            places.push_back ({ "the word LISTEN", at.listenName.getCentre(), "LISTEN" });
        if (vw == ViewId::Full)
            for (const auto& t : engraveLog())
                if (t.text == "SIDES" || t.text == "CENTER")
                    places.push_back ({ "the word " + t.text, t.ink.getCentre(), t.text });
        int wrong = 0;
        for (const auto& q : places)
            if (const auto h = hintAt (q.at); ! h.startsWith (q.starts))
            {
                ++wrong;
                say ("    " + q.what + ": " + h.substring (0, 40));
            }
        check1 (String ("U40 ") + viewName (vw) + ": the captions, numbers, words, rings and lamps have the hint of their control (" + String ((int) places.size()) + ", wrong: " + String (wrong) + ")", wrong == 0);
        check1 (String ("U40 ") + viewName (vw) + ": the longest of these hints: " + String (widest, 0) + " of " + String (view->hintLabel.getWidth()) + " px, letters " + String (kWider, 2) + " times as wide fit", kWider * widest <= (float) view->hintLabel.getWidth());
        theme.setView (ViewId::Full);
        tickView (16.7);
    }

    // ================================================================ U41 no window larger than the screen; the choice stays as it is
    {
        auto& theme = *SharedResourcePointer<ThemeManager>();
        const auto wide = Rectangle<int> (0, 0, 10000, 10000);
        struct Screen { int w, h; float chosen; int wantW, wantH; };
        for (const auto& s : { Screen { 1366, 768, 2.0f, 1366, 683 }, Screen { 1366, 728, 1.25f, 1296, 648 }, Screen { 2560, 1400, 2.0f, 2400, 1200 }, Screen { 1024, 728, 1.0f, 1024, 512 },
                               Screen { 1920, 1040, 1.5f, 1800, 900 }, Screen { 1920, 1040, 2.0f, 1920, 960 }, Screen { 1366, 768, 0.75f, 900, 450 } })
        {
            SensuAudioProcessorEditor::setWorkAreaForTesting ({ 0, 0, s.w, s.h });
            theme.setScale (s.chosen == 1.0f ? 0.75f : 1.0f);
            theme.setScale (s.chosen);
            const auto r = ed->getLocalBounds();
            check1 ("U41 on a screen with " + String (s.w) + " x " + String (s.h) + " free, " + String (roundToInt (100.0f * s.chosen)) + " % chosen: the window is " + String (r.getWidth()) + " x " + String (r.getHeight())
                        + ", 80 px of the height are left for the host", std::abs (r.getWidth() - s.wantW) <= 1 && std::abs (r.getHeight() - s.wantH) <= 1 && r.getHeight() <= s.h - 80);
            PopupMenu menu = view->createSettingsMenu();
            String ticked;
            for (PopupMenu::MenuItemIterator it (menu); it.next();)
                if (it.getItem().isTicked && it.getItem().text.endsWith (" %"))
                    ticked = it.getItem().text;
            check1 ("U41 ... the choice stays " + ticked, theme.getScale() == s.chosen && ticked == String (roundToInt (100.0f * s.chosen)) + " %" && ThemeManager::loadSavedScale() == s.chosen);
            const bool smaller = r.getWidth() < roundToInt (1200.0f * s.chosen) - 1;
            check1 ("U41 ... the hint bar tells when the window is smaller than chosen", view->hintLabel.getText().contains (ko (u8"화면")) == smaller);
        }
        // a window opened on a small screen, and one opened later on a large one
        theme.setScale (2.0f);
        for (bool small : { true, false })
        {
            SensuAudioProcessorEditor::setWorkAreaForTesting (small ? Rectangle<int> (0, 0, 1366, 768) : Rectangle<int> (0, 0, 2560, 1440));
            auto p = makeProc (block, nullptr);
            std::unique_ptr<AudioProcessorEditor> e (p->createEditorAndMakeActive());
            check1 (String ("U41 opened with 200 % saved on a ") + (small ? "small" : "large") + " screen: " + String (e->getWidth()) + " x " + String (e->getHeight()),
                    small ? e->getWidth() <= 1366 && e->getHeight() <= 688 && e->getWidth() > 1200 : e->getWidth() == 2400 && e->getHeight() == 1200);
            p->editorBeingDeleted (e.get());
        }
        SensuAudioProcessorEditor::setWorkAreaForTesting (wide);
        theme.setScale (0.75f);
        theme.setScale (1.0f);
        tickView (5000.0);
    }

    // ================================================================ U42 the measuring itself: the same text, a fraction of a pixel lower, has the same contrast
    {
        Component page;
        page.setSize (240, 60);
        float least = 99.0f, most = 0.0f;
        for (int i = 0; i < 16; ++i)
        {
            const auto pic = measure::look ([&] (Graphics& g)
            {
                g.fillAll (Colour (0xfff4eef1));
                g.setColour (Colour (0xff33242b));
                GlyphArrangement a;
                a.addLineOfText (uiFont (19.0f), ko (u8"좌우 넓이 +6"), 20.0f, 30.0f + 0.25f * (float) i);
                a.draw (g);
            }, page, 2.0f);
            for (const auto& t : pic.texts)
            {
                least = jmin (least, t.contrast);
                most = jmax (most, t.contrast);
            }
        }
        check1 ("U42 a text drawn at sixteen heights a quarter of a pixel apart: its contrast is measured as " + String (least, 2) + " to " + String (most, 2) + " : 1", least > 4.5f && most - least < 0.05f);
    }

    // ================================================================ U43 the middle of a capital letter is the middle of the line (on a Mac)
    for (bool bold : { false, true })
    {
        // where the middle of an "H" lies in a box, above (-) or below the box's own, in the size of the letters' square. (Large:
        // the renderer puts a line on whole pixels)
        static constexpr int kBox = 400;
        static constexpr float kSize = 320.0f;
        auto middle = [] (const Font& font)
        {
            Image img (SoftwareImageType().create (Image::RGB, kBox, kBox, true));
            {
                Graphics g (img);
                g.setColour (Colours::white);
                g.setFont (font);
                g.drawText ("H", Rectangle<int> (0, 0, kBox, kBox), Justification::centred, false);
            }
            const Image::BitmapData d (img, Image::BitmapData::readOnly);
            int top = kBox, bottom = 0;
            for (int y = 0; y < kBox; ++y)
                for (int x = 0; x < kBox; ++x)
                    if (d.getPixelColour (x, y).getRed() > 128)
                    {
                        top = jmin (top, y);
                        bottom = jmax (bottom, y + 1);
                    }
            return 0.5f * (float) (top + bottom - kBox) / font.getHeightInPoints();
        };
        const auto options = FontOptions (uiTypefaceName(), kSize, bold ? Font::bold : Font::plain);
        const Font plain (options), centred (centredOnCapitals (options)), used (uiFont (kSize, bold));
        const String label = String ("U43 ") + (bold ? "bold" : "plain");
        check (label + ": the middle of a capital letter against the middle of its line, centred (font sizes; as it comes: " + String (middle (plain), 3) + ")", middle (centred), 0.0f, 0.012f);
        check (label + " ... and the letters stay as large as they are", centred.getHeightInPoints(), plain.getHeightInPoints(), 0.01f);
        // letters that stand above the baseline, as those of the Mac's font do, have their middle that much higher, and come down as far
        check (label + " ... taken for standing 0.04 above the baseline they are brought down by 0.04", middle (Font (centredOnCapitals (options, 0.04f))), 0.04f, 0.006f);
       #if JUCE_MAC
        check (label + " ... the window's font on a Mac", middle (used), 0.0f, 0.012f);
       #else
        check (label + " ... the window's font on Windows is the system's as it comes", used.getAscent(), plain.getAscent(), 0.0f);
       #endif
    }

    // ================================================================ U44 after a Copy the Undo button is lit at once, and takes the Copy back
    {
        auto p = makeProc (block, nullptr);
        std::unique_ptr<AudioProcessorEditor> e (p->createEditorAndMakeActive());
        auto& v = dynamic_cast<SensuAudioProcessorEditor*> (e.get())->getView();
        v.useManualClockForTesting();
        v.tick (1000.0);
        v.bButton.onClick();
        setRaw (*p, pid::width, 5.0f);
        MemoryBlock project;
        p->getStateInformation (project);
        p->setStateInformation (project.getData(), (int) project.getSize());
        v.tick (1100.0);
        const bool before = v.undoButton.isEnabled();
        v.copyButton.onClick();
        check1 ("U44 a project is opened (Undo lit: " + String ((int) before) + "), Copy to A: Undo is lit at once", ! before && v.undoButton.isEnabled());
        v.undoButton.onClick();
        v.aButton.onClick();
        check ("U44 ... Undo: A's WIDTH is its own again", p->apvts.getRawParameterValue (pid::width)->load(), 0.0f, 0.0f);
        p->editorBeingDeleted (e.get());
    }

    // ================================================================ U14 again after all that, and the gestures balance
    {
        for (int k = 0; k < 300; ++k)      // 5 s: everything has come to rest
            tickView (16.7);
        const int before = getRedrawCount();
        for (int k = 0; k < 100; ++k)
            tickView (16.7);
        check ("U14 at rest again: redraws in 100 ticks", (float) (getRedrawCount() - before), 0.0f, 0.0f);
        check ("U10 every gesture begun was ended (" + String (gestures.begun) + " begun)", (float) (gestures.begun - gestures.ended), 0.0f, 0.0f);
    }

    // ================================================================ U19 pictures
    {
        auto& theme = *SharedResourcePointer<ThemeManager>();
        for (auto* p : proc->getParameters())
            p->setValueNotifyingHost (p->getDefaultValue());
        setP (pid::width, 4.0f);
        setP (pid::attack, 6.0f);
        auto setFull = [&] (bool on)      // three settings that only Full shows
        {
            setP (pid::space, on ? 3.0f : 0.0f);
            setP (pid::lowMono, on ? 2.0f : 0.0f);
            setP (pid::drive, on ? 25.0f : 0.0f);
        };
        audioGain = 0.7f;                 // (OVER stays dark)
        auto picture = [&] (const String& suffix)
        {
            const File f = File::getCurrentWorkingDirectory().getChildFile (prefix + "_" + suffix + ".png");
            check1 ("U19 picture " + f.getFileName() + " written", savePng (snapshot (*ed), f));
        };
        auto play = [&]
        {
            runAudio (2.6);
            for (int k = 0; k < 200 && std::abs (view->attackRing.getShownDb()) < 4.0f; ++k)     // a moment with the ring out
                runAudio (0.011);
        };
        for (auto v : { ViewId::Simple, ViewId::Full })
            for (auto t : { ThemeId::Sakura, ThemeId::Dark })
            {
                theme.setView (v);
                theme.setTheme (t);
                setFull (v == ViewId::Full);
                play();
                for (float s : { 1.0f, 2.0f, 0.75f })
                {
                    theme.setScale (s);
                    picture (String (v == ViewId::Simple ? "simple" : "full") + (t == ThemeId::Dark ? "_dark" : "") + (s == 1.0f ? "" : s == 2.0f ? "_200" : "_75"));
                }
                theme.setScale (1.0f);
            }
        // Simple in its other states: settings changed in Full (the hint bar as with the mouse over the switch), LISTEN on and
        // over 0 dBFS, bypassed, nothing playing, a value being typed, a mono track
        theme.setView (ViewId::Simple);
        setFull (true);
        auto pm = std::make_unique<SensuAudioProcessor>();
        pm->setPlayConfigDetails (1, 1, sr, block);
        pm->prepareToPlay (sr, block);
        std::unique_ptr<AudioProcessorEditor> em (pm->createEditorAndMakeActive());
        dynamic_cast<SensuAudioProcessorEditor*> (em.get())->getView().useManualClockForTesting();
        dynamic_cast<SensuAudioProcessorEditor*> (em.get())->getView().tick (1000.0);
        for (auto t : { ThemeId::Sakura, ThemeId::Dark })
        {
            const String suffix (t == ThemeId::Dark ? "_dark" : "");
            theme.setTheme (t);
            audioGain = 0.7f;
            play();
            view->hintLabel.setText (view->hintFor (&view->fullButton), dontSendNotification);
            picture ("simple_count" + suffix);
            audioGain = 1.0f;
            setP (pid::listen, 1.0f);
            setP (pid::output, 6.0f);
            play();
            picture ("simple_listen" + suffix);
            setP (pid::listen, 0.0f);
            setP (pid::output, 0.0f);
            setP (pid::bypass, 1.0f);
            runAudio (2.6);
            picture ("simple_bypass" + suffix);
            setP (pid::bypass, 0.0f);
            for (int k = 0; k < 300; ++k)
                tickView (16.7);
            view->wells[kAttackKnob]->showEditor();
            picture ("simple_rest" + suffix);
            view->wells[kAttackKnob]->hideEditor (true);
            const File f = File::getCurrentWorkingDirectory().getChildFile (prefix + "_simple_mono" + suffix + ".png");
            check1 ("U19 picture " + f.getFileName() + " written", savePng (snapshot (*em), f));
        }
        pm->editorBeingDeleted (em.get());
        em.reset();
        audioGain = 1.0f;
        theme.setTheme (ThemeId::Sakura);
        theme.setView (ViewId::Full);
    }

    for (auto* p : proc->getParameters())
        p->removeListener (&gestures);
    proc->editorBeingDeleted (edOwner.get());
    edOwner.reset();
    fails += processorTests();
    // the settings the tests saved go with them
    ThemeManager::setSettingsFileForTesting ({});
    check1 ("the temp folder of the tests is gone", testRoot.getFileName().startsWith ("SensuUiShot_") && testRoot.deleteRecursively() && ! testRoot.exists());
    say (fails == 0 ? "UI TESTS: ALL PASS" : "UI TESTS: " + String (fails) + " FAILED");
    return fails == 0 ? 0 : 1;
}

//==============================================================================
// What the processor does for the window's buttons and value boxes, tested without a window: Copy in the history, MATCH,
// LISTEN on a mono track, typed numbers. Returns how many checks have failed.
static int processorTests()
{
    int fails = 0;
    auto check = [&fails] (const String& what, bool ok, const String& detail = {})
    {
        if (! ok) ++fails;
        say (String (ok ? "  PASS " : "  FAIL ") + what + (detail.isEmpty() ? String() : " (" + detail + ")"));
    };
    const double sr = 48000.0;
    const int block = 512;
    auto make = [&] (int channels)
    {
        auto p = std::make_unique<SensuAudioProcessor>();
        p->setPlayConfigDetails (channels, channels, sr, block);
        p->setClockForTesting (fakeClock);
        p->prepareToPlay (sr, block);
        return p;
    };
    auto play = [&] (SensuAudioProcessor& p, const AudioBuffer<float>& sound, double seconds, int from = 0)
    {
        AudioBuffer<float> buf (p.getTotalNumOutputChannels(), block);
        MidiBuffer m;
        float peak = 0.0f;
        for (int at = from; at + block <= sound.getNumSamples() && at < from + (int) (seconds * sr); at += block)
        {
            for (int c = 0; c < buf.getNumChannels(); ++c)
                buf.copyFrom (c, 0, sound, c, at, block);
            p.processBlock (buf, m);
            peak = jmax (peak, buf.getMagnitude (0, block));
        }
        return peak;
    };
    auto get = [] (SensuAudioProcessor& p, const String& id) { auto* q = p.apvts.getParameter (id); return q->convertFrom0to1 (q->getValue()); };
    // one move of a control, as a knob makes it; the clock goes on by `after` ms
    auto move = [] (SensuAudioProcessor& p, const String& id, float v, uint32 after = 2000)
    {
        auto* q = p.apvts.getParameter (id);
        q->beginChangeGesture();
        q->setValueNotifyingHost (q->convertTo0to1 (v));
        q->endChangeGesture();
        fakeMs += after;
    };
    // both slots and which one is active, from the saved state (a slot that is not in use yet has no entry)
    struct Slots
    {
        int active = -1;
        std::vector<float> v[2];
        bool operator== (const Slots& o) const
        {
            if (active != o.active)
                return false;
            for (int k = 0; k < 2; ++k)
            {
                if (v[k].size() != o.v[k].size())
                    return false;
                for (size_t i = 0; i < v[k].size(); ++i)
                    if (std::abs (v[k][i] - o.v[k][i]) > 1.0e-3f * jmax (1.0f, std::abs (v[k][i])))
                        return false;
            }
            return true;
        }
        float width (int k) const { return v[k].empty() ? -99.0f : v[k][0]; }
    };
    auto slotsOf = [] (SensuAudioProcessor& p)
    {
        Slots s;
        MemoryBlock data;
        p.getStateInformation (data);
        const auto xml = AudioProcessor::getXmlFromBinary (data.getData(), (int) data.getSize());
        if (auto* compare = xml != nullptr ? xml->getChildByName ("Compare") : nullptr)
        {
            s.active = compare->getIntAttribute ("active", -1);
            for (auto* slot : compare->getChildWithTagNameIterator ("Slot"))
                for (const auto& id : { pid::width, pid::space, pid::shuffle, pid::lowMono, pid::attack, pid::length, pid::focus, pid::drive, pid::output })
                    s.v[slot->getIntAttribute ("index") & 1].push_back ((float) slot->getDoubleAttribute (id));
        }
        return s;
    };
    // the state as a project has it, without a history: A with WIDTH 3, B with WIDTH -4, A active
    auto twoSlots = [&]
    {
        auto p = make (2);
        move (*p, pid::width, 3.0f);
        p->setActiveSlot (1);
        move (*p, pid::width, -4.0f);
        p->setActiveSlot (0);
        MemoryBlock data;
        p->getStateInformation (data);
        auto q = make (2);
        q->setStateInformation (data.getData(), (int) data.getSize());
        return q;
    };
    auto texts = [] (const Slots& s) { return String (s.active == 0 ? "A" : "B") + " active, WIDTH A " + String (s.width (0), 1) + " B " + String (s.width (1), 1); };

    say ("processor tests, part 2:");
    // ================================================================ U20 Copy to B / A is a step of the history
    {
        auto p = twoSlots();
        HostListener host;
        p->addListener (&host);
        const auto before = slotsOf (*p);
        check ("U20 a project with two slots opens as it was saved", before.active == 0 && before.width (0) == 3.0f && before.width (1) == -4.0f && ! p->canUndo(), texts (before));
        p->copyActiveSlotToOther();
        const auto copied = slotsOf (*p);
        check ("U20 Copy to B: B is A", copied.active == 0 && copied.width (0) == 3.0f && copied.width (1) == 3.0f && host.stateChanges == 1, texts (copied));
        check ("U20 ... one step to undo, none to redo", p->canUndo() && ! p->canRedo() && p->getHistorySizeForTesting() == 1);
        p->undo();
        check ("U20 Undo: B as it was, A active", slotsOf (*p) == before, texts (slotsOf (*p)));
        check ("U20 ... the host was told", host.stateChanges == 2, String (host.stateChanges - 1) + " times");
        check ("U20 ... nothing left to undo, one to redo", ! p->canUndo() && p->canRedo());
        p->redo();
        check ("U20 Redo: copied again", slotsOf (*p) == copied && host.stateChanges == 3 && p->canUndo() && ! p->canRedo(), texts (slotsOf (*p)));
        p->copyActiveSlotToOther();
        check ("U20 Copy with both slots alike: no step, and nothing to tell the host", p->getHistorySizeForTesting() == 1 && host.stateChanges == 3, String (p->getHistorySizeForTesting()) + " steps");
        p->removeListener (&host);
    }
    {
        // step by step through moves, switches and Copy, all the way back and forth again
        auto p = twoSlots();
        std::vector<Slots> path { slotsOf (*p) };
        auto step = [&] (std::function<void()> f) { f(); path.push_back (slotsOf (*p)); };
        step ([&] { move (*p, pid::width, 5.0f); });
        step ([&] { p->copyActiveSlotToOther(); });
        step ([&] { p->setActiveSlot (1); });
        step ([&] { move (*p, pid::output, -2.0f); });
        step ([&] { move (*p, pid::width, 7.0f); });
        step ([&] { p->copyActiveSlotToOther(); });
        step ([&] { p->setActiveSlot (0); });
        step ([&] { move (*p, pid::lowMono, 3.0f); });
        int wrong = 0;
        for (size_t k = path.size() - 1; k-- > 0;)
        {
            p->undo();
            wrong += slotsOf (*p) == path[k] ? 0 : 1;
        }
        check ("U20 moves, switches and Copy: every Undo goes one step back", wrong == 0 && ! p->canUndo(), String (wrong) + " of " + String ((int) path.size() - 1) + " wrong");
        wrong = 0;
        for (size_t k = 1; k < path.size(); ++k)
        {
            p->redo();
            wrong += slotsOf (*p) == path[k] ? 0 : 1;
        }
        check ("U20 ... every Redo one step forth", wrong == 0 && ! p->canRedo(), String (wrong) + " of " + String ((int) path.size() - 1) + " wrong");
    }
    {
        // B not in use yet: Undo makes it unused again, so that it still starts as a copy of A
        auto p = make (2);
        p->copyActiveSlotToOther();
        const bool used = ! slotsOf (*p).v[1].empty();
        p->undo();
        const bool unused = slotsOf (*p).v[1].empty();
        move (*p, pid::width, 5.0f);
        p->setActiveSlot (1);
        check ("U20 Copy to a B that is not in use yet, Undo: B starts as a copy of A again", used && unused && get (*p, pid::width) == 5.0f, "WIDTH " + String (get (*p, pid::width), 1));
    }
    {
        // two quick moves of one control are one step, unless a Copy comes between them
        auto p = twoSlots();
        move (*p, pid::width, 1.0f, 100);
        move (*p, pid::width, 2.0f, 100);
        const int together = p->getHistorySizeForTesting();
        p->copyActiveSlotToOther();
        move (*p, pid::width, 6.0f, 100);
        const int all = p->getHistorySizeForTesting();
        p->undo();
        const auto a = slotsOf (*p);
        p->undo();
        const auto b = slotsOf (*p);
        check ("U20 Copy between two quick moves of a knob: the second one is a step of its own", together == 1 && all == 3 && a.width (0) == 2.0f && a.width (1) == 2.0f && b.width (0) == 2.0f && b.width (1) == -4.0f,
               String (together) + " step, then " + String (all) + "; " + texts (a) + "; " + texts (b));
    }
    {
        // a step that was undone can be redone only as long as nothing else has been done: a Copy is something
        auto p = twoSlots();
        move (*p, pid::width, 5.0f);
        p->undo();
        const bool can = p->canRedo();
        p->copyActiveSlotToOther();
        const bool after = p->canRedo();
        p->setActiveSlot (1);
        p->setActiveSlot (0);
        check ("U20 no Redo of older steps after a Copy, nor after going to B and back", can && ! after && ! p->canRedo());
    }
    {
        Random rng (20);
        int runs = 0, wrongUndo = 0, wrongRedo = 0, steps = 0;
        for (; runs < 60; ++runs)
        {
            auto p = twoSlots();
            std::vector<Slots> path { slotsOf (*p) };
            for (int k = 0; k < 12; ++k)
            {
                const int what = rng.nextInt (6);
                if (what == 0)
                    p->setActiveSlot (1 - p->getActiveSlot());
                else if (what <= 2)
                    p->copyActiveSlotToOther();
                else
                {
                    const String ids[] = { pid::width, pid::space, pid::attack, pid::output };
                    move (*p, ids[rng.nextInt (4)], (float) (rng.nextInt (17) - 8));
                }
                const auto now = slotsOf (*p);
                if (! (now == path.back()))         // (a move to the value it had, a Copy of equal slots: nothing to undo)
                    path.push_back (now);
            }
            steps += (int) path.size() - 1;
            bool back = true, forth = true;
            for (size_t k = path.size() - 1; k-- > 0;)
            {
                p->undo();
                back = back && slotsOf (*p) == path[k];
            }
            back = back && ! p->canUndo();
            for (size_t k = 1; k < path.size(); ++k)
            {
                p->redo();
                forth = forth && slotsOf (*p) == path[k];
            }
            wrongUndo += back ? 0 : 1;
            wrongRedo += forth ? 0 : 1;
        }
        check ("U20 random moves, switches and Copy: all undone, all redone", wrongUndo == 0 && wrongRedo == 0,
               String (runs) + " runs, " + String (steps) + " steps; wrong: " + String (wrongUndo) + " back, " + String (wrongRedo) + " forth");
    }

    // ================================================================ U21 MATCH: what it counts
    {
        const auto music = makeSignal (sr, 6.0);
        AudioBuffer<float> hits (2, (int) (9.0 * sr));      // one hit every two seconds, silence between them
        hits.clear();
        for (int i = 0; i < hits.getNumSamples(); ++i)
        {
            const double t = std::fmod (i / sr, 2.0);
            const auto v = (float) (0.5 * std::sin (MathConstants<double>::twoPi * 180.0 * t) * std::exp (-t / 0.05));
            hits.setSample (0, i, v);
            hits.setSample (1, i, 0.5f * v);
        }
        auto p = make (2);
        move (*p, pid::width, 6.0f);
        play (*p, hits, 9.0);
        const auto r = p->matchOutput();
        check ("U21 one hit every two seconds, 9 s: MATCH has enough", r == SensuAudioProcessor::Match::done && get (*p, pid::output) < -0.3f, "OUTPUT " + String (get (*p, pid::output), 2) + " dB");
        p = make (2);
        move (*p, pid::width, 6.0f);
        play (*p, hits, 0.5);
        check ("U21 half a second is too short", p->matchOutput() == SensuAudioProcessor::Match::tooShort && get (*p, pid::output) == 0.0f);
        p = make (2);
        move (*p, pid::width, 6.0f);
        play (*p, hits, 1.4, (int) (0.5 * sr));
        check ("U21 silence alone is nothing to match", p->matchOutput() == SensuAudioProcessor::Match::tooShort && get (*p, pid::output) == 0.0f);

        // the host has stopped: what was measured belongs to the settings that have played
        p = make (2);
        move (*p, pid::width, 9.0f);
        move (*p, pid::space, 6.0f);
        play (*p, music, 3.0);
        move (*p, pid::width, 0.0f);
        move (*p, pid::space, 0.0f);
        const auto changed = p->matchOutput();
        check ("U21 WIDTH and SPACE set to 0 after the host has stopped: MATCH waits for the new sound", changed == SensuAudioProcessor::Match::tooShort && get (*p, pid::output) == 0.0f, "OUTPUT " + String (get (*p, pid::output), 2) + " dB");
        play (*p, music, 2.0, (int) (3.0 * sr));
        const auto played = p->matchOutput();
        check ("U21 ... and once that has played it matches it", played == SensuAudioProcessor::Match::done && std::abs (get (*p, pid::output)) < 0.05f, "OUTPUT " + String (get (*p, pid::output), 2) + " dB");
        p = make (2);
        move (*p, pid::width, 9.0f);
        play (*p, music, 3.0);
        move (*p, pid::width, 2.0f);
        move (*p, pid::width, 9.0f);
        move (*p, pid::output, 5.0f);
        p->apvts.getParameter (pid::listen)->setValueNotifyingHost (1.0f);
        const auto same = p->matchOutput();
        check ("U21 changed and changed back, OUTPUT and LISTEN moved: it is still the sound that has played", same == SensuAudioProcessor::Match::done && get (*p, pid::output) < -0.3f, "OUTPUT " + String (get (*p, pid::output), 2) + " dB");
    }

    // ================================================================ U22 LISTEN on a mono track
    {
        const auto music = makeSignal (sr, 2.0);
        for (float listen : { 1.0f, 2.0f })
        {
            auto p = make (1), q = make (1);
            auto* prm = p->apvts.getParameter (pid::listen);
            prm->setValueNotifyingHost (prm->convertTo0to1 (listen));
            const float got = play (*p, music, 1.5), want = play (*q, music, 1.5);
            check (String ("U22 mono track, LISTEN on ") + (listen < 1.5f ? "MONO" : "SIDE") + ": the sound stays", got == want && want > 0.1f, "peak " + String (got, 4) + ", without it " + String (want, 4));
        }
    }

    // ================================================================ U23 typed numbers
    {
        struct Typed { String id; const char* text; float want; };
        const Typed typed[] = {
            { pid::shuffle, "600", 600.0f }, { pid::shuffle, "600 Hz", 600.0f }, { pid::shuffle, "1.2", 1200.0f }, { pid::shuffle, "1.2k", 1200.0f },
            { pid::shuffle, "1.2 kHz", 1200.0f }, { pid::shuffle, "1,2 kHz", 1200.0f }, { pid::shuffle, "0.6", 600.0f }, { pid::shuffle, "0,6", 600.0f }, { pid::shuffle, "1", 1000.0f }, { pid::shuffle, "1200", 1200.0f },
            { pid::shuffle, "1,200", 1200.0f }, { pid::shuffle, "1,200 Hz", 1200.0f }, { pid::shuffle, "1,000", 1000.0f }, { pid::shuffle, "1 200", 1200.0f }, { pid::shuffle, "1 200 Hz", 1200.0f },
            { pid::shuffle, "1,200.5", 1200.5f }, { pid::shuffle, "0,600", 600.0f }, { pid::shuffle, "0,600 kHz", 600.0f }, { pid::shuffle, "1,200 kHz", 1200.0f }, { pid::shuffle, "1,20", 1200.0f },
            { pid::shuffle, u8"\uFF11\uFF12\uFF10\uFF10", 1200.0f }, { pid::shuffle, u8"\uFF11\uFF0C\uFF12\uFF10\uFF10", 1200.0f }, { pid::shuffle, u8"\uFF11\uFF0E\uFF12\uFF4B", 1200.0f },
            { pid::width, "3", 3.0f }, { pid::width, "+3.5 dB", 3.5f }, { pid::width, "-3", -3.0f }, { pid::width, "- 3", -3.0f }, { pid::width, "-3,5", -3.5f }, { pid::width, "3,5 dB", 3.5f }, { pid::width, ".5", 0.5f }, { pid::width, "-.5", -0.5f },
            { pid::width, u8"\u22123", -3.0f }, { pid::width, u8"\u20133", -3.0f }, { pid::width, u8"\u20143", -3.0f }, { pid::width, u8"\uFF0D3", -3.0f }, { pid::width, u8"\uFF0D\uFF13", -3.0f }, { pid::width, u8"\uFF13", 3.0f }, { pid::width, u8"\uFF0B\uFF13\uFF0E\uFF15", 3.5f },
            { pid::width, "1/3", 1.0f }, { pid::width, "3 4", 3.0f }, { pid::width, "1,234", 1.234f }, { pid::output, "-1,500", -1.5f },
            { pid::attack, "6 dB", 6.0f }, { pid::attack, u8"\u2212 6 dB", -6.0f }, { pid::length, "30 ms", 30.0f }, { pid::length, "12,5", 12.5f }, { pid::drive, "50%", 50.0f }, { pid::drive, u8"50\uFF05", 50.0f }, { pid::drive, u8"\uFF15\uFF10\uFF05", 50.0f },
            { pid::lowMono, "100", 2.0f }, { pid::lowMono, "100 Hz", 2.0f }, { pid::lowMono, "90", 2.0f }, { pid::lowMono, "OFF", 0.0f }, { pid::lowMono, u8"\uFF11\uFF16\uFF10", 4.0f }, { pid::lowMono, "0", 0.0f }
        };
        int wrong = 0;
        String which;
        for (const auto& t : typed)
        {
            const auto text = String (CharPointer_UTF8 (t.text));
            const auto got = plainValueForText (t.id, text);
            if (! got.has_value() || std::abs (*got - t.want) > 1.0e-3f * jmax (1.0f, std::abs (t.want)))
            {
                ++wrong;
                which << "  " << t.id << " '" << text << "' = " << (got.has_value() ? String (*got, 3) : String ("nothing")) << ", want " << String (t.want, 3) << ";";
            }
        }
        check ("U23 typed numbers (" + String ((int) numElementsInArray (typed)) + ")", wrong == 0, String (wrong) + " read wrongly" + which);
        // the host's own text fields: a text with no number in it leaves the control where it is
        auto p = make (2);
        move (*p, pid::width, 4.0f);
        move (*p, pid::shuffle, 300.0f);
        move (*p, pid::lowMono, 3.0f);
        wrong = 0;
        for (const auto& id : { pid::width, pid::shuffle, pid::lowMono })
            for (const char* text : { "", "abc", "-", "dB", ".", "k" })
            {
                auto* q = p->apvts.getParameter (id);
                wrong += std::abs (q->getValueForText (text) - q->getValue()) < 1.0e-6f ? 0 : 1;
                wrong += plainValueForText (id, text).has_value() ? 1 : 0;
            }
        check ("U23 no number in the text: nothing changes, in the value boxes and in the host's fields", wrong == 0, String (wrong) + " of 36 changed");
    }
    return fails;
}
