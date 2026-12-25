#include "Parameters.h"

namespace sensu
{

namespace
{
    using Range = juce::NormalisableRange<float>;

    /** The position of LOW MONO nearest to a frequency (by ratio); under 40 Hz: off. */
    int nearestLowMono (double hz)
    {
        if (hz < 40.0)
            return 0;
        int best = 1;
        for (int i = 2; i < kNumLowMono; ++i)
            if (std::abs (std::log (hz / kLowMonoHz[i])) < std::abs (std::log (hz / kLowMonoHz[best])))
                best = i;
        return best;
    }

    juce::String wholeOrOne (float v)
    {
        const float r = std::round (v);
        return std::abs (v - r) < 0.05f ? juce::String (juce::roundToInt (r)) : juce::String (v, 1);
    }

    /** Equal steps of the knob are equal ratios. Values are kept to `step`. */
    Range ratioRange (float lo, float hi, float step)
    {
        return { lo, hi,
                 [] (float a, float b, float p) { return a * std::pow (b / a, p); },
                 [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); },
                 [step] (float a, float b, float v) { return juce::jlimit (a, b, step * std::round (v / step)); } };
    }

    juce::AudioParameterFloatAttributes attributes (const juce::String& id, float defaultValue)
    {
        // (no withLabel(): the texts end in their unit, a host that adds the label would show "6.0 dB dB")
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([id] (float v, int) { return textForValue (id, v); })
            .withValueFromStringFunction ([id, defaultValue] (const juce::String& s) { return plainValueForText (id, s).value_or (defaultValue); });
    }

    // version hint 1 = the parameters of Sensu 1.0 (later additions get 2, 3 ...: keeps the Audio Unit order)
    juce::ParameterID idOf (const juce::String& s) { return { s, 1 }; }
}

//==============================================================================
juce::StringArray lowMonoTexts()
{
    juce::StringArray a { "Off" };
    for (int i = 1; i < kNumLowMono; ++i)
        a.add (juce::String (juce::roundToInt (kLowMonoHz[i])) + " Hz");
    return a;
}

juce::StringArray listenTexts() { return { "Stereo", "Mono", "Side" }; }

bool parseNumber (const juce::String& text, float& value)
{
    auto t = text.replaceCharacter ((juce::juce_wchar) 0x2212, '-')    // minus sign
                 .replaceCharacter ((juce::juce_wchar) 0x2013, '-');   // en dash
    if (t.containsChar (',') && ! t.containsChar ('.'))
        t = t.replaceCharacter (',', '.');                              // decimal comma
    t = t.retainCharacters ("+-0123456789.");
    if (! t.containsAnyOf ("0123456789"))
        return false;
    t = t.removeCharacters ("+");
    value = t.getFloatValue();
    return true;
}

juce::String signedDbText (float v)
{
    const auto t = juce::String (std::abs (v), 1);
    return (t == "0.0" ? t : (v > 0.0f ? "+" : "-") + t) + " dB";
}

juce::String textForValue (const juce::String& id, float v)
{
    if (id == pid::shuffle)
        return juce::String (juce::roundToInt (v)) + " Hz";
    if (id == pid::length)
        return wholeOrOne (v) + " ms";
    if (id == pid::drive)
        return wholeOrOne (v) + " %";
    if (id == pid::focus)
    {
        const auto t = wholeOrOne (std::abs (v));
        return t == "0" ? t : (v < 0.0f ? "Low " : "High ") + t;
    }
    if (id == pid::lowMono)
        return lowMonoTexts()[juce::jlimit (0, kNumLowMono - 1, juce::roundToInt (v))];
    return signedDbText (v);
}

std::optional<float> plainValueForText (const juce::String& id, const juce::String& text)
{
    const auto t = text.trim().toLowerCase();
    float v = 0.0f;
    const bool number = parseNumber (text, v);

    if (id == pid::lowMono)
    {
        if (number)
            return (float) nearestLowMono (std::abs (v));
        if (t.startsWith ("o") || t.contains (juce::String::fromUTF8 (u8"\uB044")))      // off, 끄
            return 0.0f;
        return std::nullopt;
    }
    if (! number)
        return std::nullopt;
    if (id == pid::shuffle)
    {
        if (t.containsChar ('k'))                                   // "1.2 kHz", "1.2k"
            v *= 1000.0f;
        return juce::jlimit ((float) kShuffleMinHz, (float) kShuffleMaxHz, std::abs (v));
    }
    if (id == pid::length)
    {
        const bool ofSecond = t.containsChar ('s') || t.containsChar ((juce::juce_wchar) 0xCD08);
        const bool milli = t.containsChar ('m') || t.containsChar ((juce::juce_wchar) 0xBC00);
        if (ofSecond && ! milli)                                    // "0.05 s", "0.05초"
            v *= 1000.0f;
        return juce::jlimit ((float) kLengthMinMs, (float) kLengthMaxMs, std::abs (v));
    }
    if (id == pid::focus)
    {
        if (t.startsWith ("l"))                                     // "Low 30", "l30": towards the lows
            v = -std::abs (v);
        return juce::jlimit ((float) kFocusMin, (float) kFocusMax, v);
    }
    if (id == pid::drive)
        return juce::jlimit (0.0f, (float) kDriveMax, v);
    if (id == pid::width)
        return juce::jlimit ((float) kWidthMinDb, (float) kWidthMaxDb, v);
    if (id == pid::space)
        return juce::jlimit ((float) kSpaceMinDb, (float) kSpaceMaxDb, v);
    if (id == pid::attack)
        return juce::jlimit ((float) kAttackMinDb, (float) kAttackMaxDb, v);
    return juce::jlimit ((float) kOutputMinDb, (float) kOutputMaxDb, v);
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto number = [&l] (const juce::String& id, const char* name, Range range, float def)
    {
        l.add (std::make_unique<juce::AudioParameterFloat> (idOf (id), name, std::move (range), def, attributes (id, def)));
    };
    number (pid::width, "Width", { (float) kWidthMinDb, (float) kWidthMaxDb, 0.1f }, 0.0f);
    number (pid::space, "Space", { (float) kSpaceMinDb, (float) kSpaceMaxDb, 0.1f }, 0.0f);
    number (pid::shuffle, "Shuffle", ratioRange ((float) kShuffleMinHz, (float) kShuffleMaxHz, 1.0f), (float) kShuffleDefaultHz);
    l.add (std::make_unique<juce::AudioParameterChoice> (idOf (pid::lowMono), "Low Mono", lowMonoTexts(), 0,
        juce::AudioParameterChoiceAttributes().withValueFromStringFunction ([] (const juce::String& s)
        {
            return juce::roundToInt (plainValueForText (pid::lowMono, s).value_or (0.0f));
        })));
    number (pid::attack, "Attack", { (float) kAttackMinDb, (float) kAttackMaxDb, 0.1f }, 0.0f);
    number (pid::length, "Length", ratioRange ((float) kLengthMinMs, (float) kLengthMaxMs, 0.1f), (float) kLengthDefaultMs);
    number (pid::focus, "Focus", { (float) kFocusMin, (float) kFocusMax, 1.0f }, 0.0f);
    number (pid::drive, "Drive", { 0.0f, (float) kDriveMax, 0.1f }, 0.0f);
    number (pid::output, "Output", { (float) kOutputMinDb, (float) kOutputMaxDb, 0.01f }, 0.0f);
    l.add (std::make_unique<juce::AudioParameterChoice> (idOf (pid::listen), "Listen", listenTexts(), 0));
    l.add (std::make_unique<juce::AudioParameterBool> (idOf (pid::bypass), "Bypass", false));
    return l;
}

} // namespace sensu
