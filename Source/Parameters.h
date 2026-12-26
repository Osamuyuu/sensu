#pragma once

#include <optional>

#include <juce_audio_processors/juce_audio_processors.h>

#include "SensuDsp.h"

namespace sensu
{

namespace pid
{
    inline const juce::String width   { "width" };
    inline const juce::String space   { "space" };
    inline const juce::String shuffle { "shuffle" };
    inline const juce::String lowMono { "lowMono" };
    inline const juce::String attack  { "attack" };
    inline const juce::String length  { "length" };
    inline const juce::String focus   { "focus" };
    inline const juce::String drive   { "drive" };
    inline const juce::String output  { "output" };
    inline const juce::String listen  { "listen" };
    inline const juce::String bypass  { "bypass" };
}

constexpr int kNumParameters = 11;

/** "Off", "80 Hz" ... : the positions of LOW MONO, as the host and the value well show them. */
juce::StringArray lowMonoTexts();
/** "Stereo", "Mono", "Side". */
juce::StringArray listenTexts();

/** The first number in typed text: full-width digits and signs count as plain ones, the minus sign and the dashes as '-', a
    decimal comma as a point. thousands: a comma or a blank with exactly three digits after it belongs to a whole number
    ("1,200", but not "0,600"). False if the text has no digit. */
bool parseNumber (const juce::String& text, float& value, bool thousands = false);

/** The plain value (position index for LOW MONO) that typed text stands for, or nothing when the text has no value in
    it (then a value well changes nothing). */
std::optional<float> plainValueForText (const juce::String& paramID, const juce::String& text);

/** "+1.5 dB", "0.0 dB", "-3.0 dB" (no "-0.0"). */
juce::String signedDbText (float v);

/** What the host and the value wells show for a value. */
juce::String textForValue (const juce::String& paramID, float plainValue);

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

} // namespace sensu
