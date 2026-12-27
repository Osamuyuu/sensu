#include "SensuLookAndFeel.h"

#include "Faceplate.h"

namespace sensu
{

namespace
{
    float gStretch = 1.0f;
}

void setFontStretchForTesting (float stretch) { gStretch = stretch; }
float getFontStretch() noexcept { return gStretch; }

juce::FontOptions centredOnCapitals (const juce::FontOptions& options, float lifted)
{
    const juce::Font f (options.withHeight (100.0f));
    juce::GlyphArrangement letter;
    letter.addLineOfText (f, "H", 0.0f, 0.0f);
    juce::Path outline;
    letter.createPath (outline);
    // (all in the size of the letters' square; ascent + descent stays, or the letters would change their size. The middle of the
    //  letter as it is drawn, over the baseline: the capitals of Apple SD Gothic Neo do not stand on it, but a little above)
    const float square = f.getHeightInPoints(), middle = lifted - outline.getBounds().getCentreY() / square;
    const float line = (f.getAscentInPoints() + f.getDescentInPoints()) / square;
    return options.withAscentOverride (0.5f * line + middle).withDescentOverride (0.5f * line - middle);
}

juce::Font uiFont (float height, bool bold)
{
    auto options = [] (float h, bool b) { return juce::FontOptions (uiTypefaceName(), h, b ? juce::Font::bold : juce::Font::plain); };
   #if JUCE_MAC
    // Apple SD Gothic Neo keeps its capitals and digits above the middle of the line: in buttons and wells they sat too high
    static const juce::FontOptions centred[] { centredOnCapitals (options (100.0f, false)), centredOnCapitals (options (100.0f, true)) };
    const juce::Font f (centred[bold ? 1 : 0].withHeight (height));
   #else
    const juce::Font f (options (height, bold));
   #endif
    return gStretch != 1.0f ? f.withHorizontalScale (gStretch) : f;
}

float textWidth (const juce::Font& f, const juce::String& s)
{
    return juce::GlyphArrangement::getStringWidth (f, s);
}

SensuLookAndFeel::SensuLookAndFeel()
{
    setDefaultSansSerifTypefaceName (uiTypefaceName());
    applyPalette (pal());
}

void SensuLookAndFeel::applyPalette (const Palette& p)
{
    // start from JUCE's matching scheme so anything not themed below fits the background
    setColourScheme (p.light ? getLightColourScheme() : getDarkColourScheme());

    setColour (juce::ResizableWindow::backgroundColourId, p.plateBottom);
    setColour (juce::Label::textColourId, p.wellText);
    setColour (juce::TextButton::buttonColourId, p.wellBg);
    setColour (juce::TextButton::buttonOnColourId, p.buttonOn);
    setColour (juce::TextButton::textColourOffId, p.wellText);
    setColour (juce::TextButton::textColourOnId, p.buttonOnText);
    setColour (juce::PopupMenu::backgroundColourId, p.popupBg);
    setColour (juce::PopupMenu::textColourId, p.popupText);
    setColour (juce::PopupMenu::headerTextColourId, p.popupHeader);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, p.popupHighlight);
    setColour (juce::PopupMenu::highlightedTextColourId, p.popupHighlightText);
    setColour (juce::TextEditor::backgroundColourId, p.editorBg);
    setColour (juce::TextEditor::textColourId, p.popupText);
    setColour (juce::TextEditor::outlineColourId, p.wellLine);
    setColour (juce::TextEditor::focusedOutlineColourId, p.accent);
    setColour (juce::TextEditor::highlightColourId, p.accent.withAlpha (0.3f));
    setColour (juce::TextEditor::highlightedTextColourId, p.popupText);
    setColour (juce::CaretComponent::caretColourId, p.popupText);
    setColour (juce::Label::textWhenEditingColourId, p.popupText);
    setColour (juce::Label::backgroundWhenEditingColourId, p.editorBg);
    setColour (juce::Label::outlineWhenEditingColourId, p.accent);
}

void SensuLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                                          float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
    const float fallback = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f - 4.0f;
    const float radius = slider.getProperties().getWithDefault ("capRadius", fallback);
    drawCap (g, pal(), bounds.getCentre(), radius, startAngle + pos * (endAngle - startAngle));
}

void SensuLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                              bool over, bool down)
{
    const auto& p = pal();
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    auto c = b.getToggleState() ? p.buttonOn : p.wellBg;
    if (b.isEnabled())
    {
        if (down)       c = c.interpolatedWith (p.accent, 0.30f);
        else if (over)  c = c.interpolatedWith (p.accent, 0.15f);
    }
    auto shape = [&b] (juce::Rectangle<float> q)              // (the two halves of the view's switch are joined)
    {
        const float corner = 5.0f;
        const bool left = ! b.isConnectedOnLeft(), right = ! b.isConnectedOnRight();
        juce::Path s;
        s.addRoundedRectangle (q.getX(), q.getY(), q.getWidth(), q.getHeight(), corner, corner, left, right, left, right);
        return s;
    };
    g.setColour (c.withMultipliedAlpha (b.isEnabled() ? 1.0f : kOffAlpha));
    g.fillPath (shape (r));
    // what is on has an edge of its own, not only another shade
    g.setColour (b.getToggleState() ? p.buttonOnLine : p.wellLine);
    g.strokePath (shape (b.getToggleState() ? r.reduced (0.5f) : r), juce::PathStrokeType (b.getToggleState() ? 2.0f : 1.0f));
}

// JUCE squeezes button text sideways (down to 70 %) when it thinks it might not fit; draw it at its true width
void SensuLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const auto& p = pal();
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour ((b.getToggleState() ? p.buttonOnText : p.wellText).withMultipliedAlpha (b.isEnabled() ? 1.0f : kOffAlpha));
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred, false);
}

juce::Font SensuLookAndFeel::getTextButtonFont (juce::TextButton& b, int) { return uiFont (b.getProperties().getWithDefault ("textSize", kButtonText), true); }
juce::Font SensuLookAndFeel::getLabelFont (juce::Label& l) { return uiFont (l.getFont().getHeight(), l.getFont().isBold()); }
juce::Font SensuLookAndFeel::getPopupMenuFont() { return uiFont (kButtonText); }

// JUCE draws a line that cannot be chosen (the version) at half its colour: too faint to read on the light menu
void SensuLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted,
                                          bool isTicked, bool hasSubMenu, const juce::String& text, const juce::String& shortcutKeyText,
                                          const juce::Drawable* icon, const juce::Colour* textColour)
{
    const auto faint = findColour (juce::PopupMenu::textColourId).withMultipliedAlpha (kOffAlpha);
    const bool off = ! isActive && ! isSeparator;
    LookAndFeel_V4::drawPopupMenuItem (g, area, isSeparator, isActive || off, isHighlighted && ! off, isTicked, hasSubMenu, text, shortcutKeyText,
                                       icon, off ? &faint : textColour);
}

} // namespace sensu
