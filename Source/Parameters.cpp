#include "Parameters.h"

#include <functional>
#include <memory>
#include <string>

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

    // now: the parameter's value at this moment. A text without a value in it (typed into a field of the host) leaves it there
    juce::AudioParameterFloatAttributes attributes (const juce::String& id, std::function<float()> now)
    {
        // (no withLabel(): the texts end in their unit, a host that adds the label would show "6.0 dB dB")
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([id] (float v, int) { return textForValue (id, v); })
            .withValueFromStringFunction ([id, now] (const juce::String& s)
            {
                const auto v = plainValueForText (id, s);
                return v.has_value() ? *v : now();
            });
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

bool parseNumber (const juce::String& text, float& value, bool thousands)
{
    // full-width 0 .. 9 + , - . and blank; minus sign, en dash, em dash
    const auto t = text.replaceCharacters (juce::String::fromUTF8 (u8"\uFF10\uFF11\uFF12\uFF13\uFF14\uFF15\uFF16\uFF17\uFF18\uFF19"
                                                                   u8"\uFF0B\uFF0C\uFF0D\uFF0E\u3000\u2212\u2013\u2014"),
                                           "0123456789+,-. ---").toStdString();
    auto digit = [&t] (size_t k) { return k < t.size() && t[k] >= '0' && t[k] <= '9'; };
    auto point = [&t, &digit] (size_t k) { return k < t.size() && (t[k] == '.' || t[k] == ',') && digit (k + 1); };

    size_t i = 0;
    while (i < t.size() && ! digit (i) && ! point (i))
        ++i;
    if (i == t.size())
        return false;
    bool negative = false;                                          // "-3", "- 3"
    for (size_t k = i; k > 0 && (t[k - 1] == '-' || t[k - 1] == '+' || t[k - 1] == ' '); --k)
        negative = negative || t[k - 1] == '-';

    std::string number;
    while (digit (i))
        number += t[i++];
    if (thousands && number != "0" && ! number.empty() && number.size() <= 3)
        while (i < t.size() && (t[i] == ',' || t[i] == ' ') && digit (i + 1) && digit (i + 2) && digit (i + 3) && ! digit (i + 4))
        {
            number.append (t, i + 1, 3);
            i += 4;
        }
    if (point (i))
    {
        number += '.';
        while (digit (++i))
            number += t[i];
    }
    value = juce::String (number).getFloatValue();
    if (negative)
        value = -value;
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
    // SHUFFLE is the only control that reaches 1000 ("1,200" is 1200 Hz; "1,200 kHz" is a decimal comma)
    const bool number = parseNumber (text, v, id == pid::shuffle && ! t.containsChar ('k'));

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
        if (t.containsChar ('k') || std::abs (v) < 10.0f)           // "1.2 kHz", "1.2k"; and so small a number can only be kHz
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
        auto self = std::make_shared<juce::AudioParameterFloat*> (nullptr);
        auto p = std::make_unique<juce::AudioParameterFloat> (idOf (id), name, std::move (range), def,
                                                              attributes (id, [self, def] { return *self != nullptr ? (*self)->get() : def; }));
        *self = p.get();
        l.add (std::move (p));
    };
    number (pid::width, "Width", { (float) kWidthMinDb, (float) kWidthMaxDb, 0.1f }, 0.0f);
    number (pid::space, "Space", { (float) kSpaceMinDb, (float) kSpaceMaxDb, 0.1f }, 0.0f);
    number (pid::shuffle, "Shuffle", ratioRange ((float) kShuffleMinHz, (float) kShuffleMaxHz, 1.0f), (float) kShuffleDefaultHz);
    auto self = std::make_shared<juce::AudioParameterChoice*> (nullptr);
    auto low = std::make_unique<juce::AudioParameterChoice> (idOf (pid::lowMono), "Low Mono", lowMonoTexts(), 0,
        juce::AudioParameterChoiceAttributes().withValueFromStringFunction ([self] (const juce::String& s)
        {
            const auto v = plainValueForText (pid::lowMono, s);
            return v.has_value() ? juce::roundToInt (*v) : *self != nullptr ? (*self)->getIndex() : 0;
        }));
    *self = low.get();
    l.add (std::move (low));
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
