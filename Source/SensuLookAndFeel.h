#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "SensuTheme.h"

namespace sensu
{

/** A system font that has Hangul glyphs. */
inline juce::String uiTypefaceName()
{
   #if JUCE_MAC || JUCE_IOS
    return "Apple SD Gothic Neo";
   #else
    return "Malgun Gothic";
   #endif
}

/** Tests only: draws every text this much wider (the UI test's stand-in for a wider system font). 1 = normal. */
void setFontStretchForTesting (float stretch);
float getFontStretch() noexcept;

juce::Font uiFont (float height, bool bold = false);

/** The same font with the middle of its capital letters and digits in the middle of the line (JUCE centres a line by the
    font's ascent and descent, and not every font has its letters halfway between them). The size of the letters stays.
    Tests only: `lifted` takes the letters for standing that much higher over the baseline than they do. */
juce::FontOptions centredOnCapitals (const juce::FontOptions&, float lifted = 0.0f);

/** Width of a text in a font (not squeezed: what drawText needs to draw it whole). */
float textWidth (const juce::Font&, const juce::String&);

// Text sizes in logical pixels, as juce::Font takes them (ascent + descent: 4/3 of the size of the letters' square).
constexpr float kScaleText = 17.5f;                       // the numbers by the knobs and the bar
constexpr float kNameText = 19.0f, kBigNameText = 22.0f;  // the controls' names
constexpr float kValueText = 19.0f;                       // the wells
constexpr float kButtonText = 19.0f;
constexpr float kGlassText = 18.0f;                       // in the fan's window
constexpr float kHintText = 20.0f;
/** Smallest text anywhere in the editor. */
constexpr float kMinFontHeight = 17.5f;

/** A button that cannot be pressed now, a control without effect: how much of its colour is left (the text stays readable). */
constexpr float kOffAlpha = 0.62f;

inline juce::String ko (const char* utf8) { return juce::String::fromUTF8 (utf8); }

/** The text shown in the hint bar while the mouse is over a component (looked up through its parents). */
inline void setHint (juce::Component& c, const juce::String& text) { c.getProperties().set ("hint", text); }

/** The hint texts name the Windows keys; on a Mac the same modifiers are Cmd and Option. */
inline juce::String keyNames (const juce::String& text, bool mac)
{
    return mac ? text.replace ("Ctrl", "Cmd").replace ("Alt", "Option") : text;
}

class SensuLookAndFeel : public juce::LookAndFeel_V4
{
public:
    SensuLookAndFeel();

    /** Re-colours everything drawn through this look-and-feel (call sendLookAndFeelChange() afterwards). */
    void applyPalette (const Palette&);

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool isMouseOverButton, bool isButtonDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool isMouseOverButton, bool isButtonDown) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    juce::Font getLabelFont (juce::Label&) override;
    juce::Font getPopupMenuFont() override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
                            bool hasSubMenu, const juce::String& text, const juce::String& shortcutKeyText, const juce::Drawable* icon,
                            const juce::Colour* textColour) override;
};

} // namespace sensu
