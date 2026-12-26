#pragma once

#include <vector>

#include "Parameters.h"
#include "SensuLookAndFeel.h"

namespace sensu
{

/** Where everything on the front panel sits, in logical pixels (the editor scales the whole view): the Full view. The
    Simple view takes its knobs, its fan and so on from here, at another place and size (see PanelLayout). */
namespace geo
{
    constexpr int kWidth = 1200, kHeight = 600;
    constexpr float kHintTop = 562.0f, kEar = 40.0f;
    constexpr float kGrooveL = 394.0f, kGrooveR = 806.0f, kGrooveTop = 84.0f, kGrooveBottom = 550.0f, kGrooveY = 338.0f;
    constexpr float kLeft = 56.0f, kRight = 1144.0f;

    // SIDES on the left, CENTER on the right: a large knob each over three small ones
    constexpr float kSidesX = 220.0f, kCentreX = 980.0f, kPitch = 110.0f;
    constexpr float kBigY = 196.0f, kSmallY = 430.0f, kBigR = 50.0f, kSmallR = 28.0f;
    constexpr float kTitleY = 78.0f, kTitleH = 28.0f;

    // knob units: distances from the knob's centre
    constexpr float kLabelH = 19.0f, kWellH = 26.0f, kCaptionH = 22.0f;
    constexpr float kBigWellW = 100.0f, kBigWellDy = 72.0f, kBigCaptionDy = 101.0f;
    constexpr float kSmallWellW = 90.0f, kSmallWellDy = 53.0f, kSmallCaptionDy = 82.0f;
    constexpr float kDotR = 38.0f;                            // the detent dots of LOW MONO
    constexpr float kRingR = 58.0f, kRingW = 4.0f;            // the ring around ATTACK that shows what it does
    constexpr float kEndLabelIn = 5.0f, kEndLabelDy = 42.5f;  // the numbers at the ends of a small scale: how far in, how far down
    constexpr float kRotaryHalf = 135.0f;
    constexpr float kRotaryStart = 3.9269908169872414f, kRotaryEnd = 8.6393797973719312f;   // 1.25 pi .. 2.75 pi (7 to 5 o'clock)

    // the fan's window, the correlation under it
    constexpr float kWinX = 402.0f, kWinY = 84.0f, kWinW = 396.0f, kWinH = 264.0f, kFaceInset = 5.0f;
    constexpr float kFanX = 600.0f, kFanY = 316.0f, kFanR = 184.0f, kFanInner = 78.0f;
    constexpr float kCorrX = 438.0f, kCorrW = 324.0f, kCorrY = 356.0f, kCorrH = 8.0f;

    // under the window: LISTEN, OUTPUT, MATCH with the loudness, IN
    constexpr float kListenX = 442.0f, kOutputX = 548.0f, kMatchX = 657.0f, kInX = 752.0f;
    constexpr float kListenW = 78.0f, kMonoY = 420.0f, kSideY = 460.0f, kMatchW = 84.0f, kMatchY = 428.0f, kButtonH = 32.0f;
    constexpr float kLeverY = 452.0f;
    constexpr float kOverX = 640.0f, kOverY = 402.0f, kLampR = 6.0f, kInLampX = 784.0f;
    constexpr float kLeverHalfW = 12.0f, kLeverHalfH = 26.0f;

    // buttons and the hint bar
    constexpr float kButtonsRight = 1126.0f, kButtonsY = 22.0f, kVersionW = 110.0f;
}

constexpr float kPiF = 3.14159265358979f;
inline float rad (float deg) noexcept { return deg * kPiF / 180.0f; }
/** A point at `radius` from `c`, `angle` radians clockwise from 12 o'clock. */
inline juce::Point<float> polar (juce::Point<float> c, float radius, float angle)
{
    return { c.x + radius * std::sin (angle), c.y - radius * std::cos (angle) };
}

//==============================================================================
/** The knobs that turn freely. */
enum KnobId { kWidthKnob, kSpaceKnob, kShuffleKnob, kAttackKnob, kLengthKnob, kFocusKnob, kDriveKnob, kOutputKnob, kNumKnobs };
struct KnobSpec
{
    juce::String paramID, caption;
    juce::Point<float> centre;                 // in Full
    bool big = false;
    float lo = 0.0f, hi = 1.0f;
    bool ratio = false;                        // equal steps of the knob are equal ratios
    std::vector<float> ticks;                  // the small ticks
    std::vector<std::pair<float, juce::String>> labels;      // the large ticks and what is engraved there
    float radius() const noexcept { return big ? geo::kBigR : geo::kSmallR; }
    float scaleRadius() const noexcept { return big ? 65.0f : 36.0f; }        // where the ticks start
};
const KnobSpec& knobSpec (int knob);
/** Pointer angle of a value: -135 .. +135 degrees from 12 o'clock (radians). */
float knobAngle (int knob, float value) noexcept;
/** Value well and caption under a knob in Full. */
juce::Rectangle<float> wellBox (juce::Point<float> centre, bool big);
juce::Rectangle<float> captionBox (juce::Point<float> centre, bool big);

//==============================================================================
/** Where a knob stands in a view, how large it is, its value well and the boxes of its lettering. */
struct KnobPlace
{
    bool shown = false;
    juce::Point<float> centre;
    float size = 1.0f;                         // of the cap, its ticks and the distance of its numbers: 1 = as in Full
    float scaleText = kScaleText, valueText = kValueText, nameText = kNameText, nameSpacing = 0.05f;
    juce::Rectangle<float> well, name, words;  // words: what it does, in a few plain ones (Simple)
};

struct FanPlace
{
    juce::Rectangle<float> window, face;
    juce::Point<float> pivot;
    float inner = 0.0f, radius = 0.0f, text = kGlassText;
    juce::Rectangle<float> row;                // under the fan: the width before (left) and after (right)
    juce::Rectangle<float> widthBox (bool after) const { return after ? row.withLeft (row.getRight() - 150.0f) : row.withWidth (150.0f); }
};

/** One view of the panel: the picture of it (drawFaceplate) and the moving parts take their places from here. */
struct PanelLayout
{
    ViewId view = ViewId::Full;
    KnobPlace knobs[kNumKnobs + 1];            // KnobId order, then LOW MONO
    FanPlace fan;
    juce::Rectangle<float> correlation, barEnds[2];
    float correlationSize = 1.0f;              // of the marker
    float valueText = kValueText, nameText = kNameText;             // LOUDNESS, OVER, IN, LISTEN
    juce::Rectangle<float> loudness, loudnessName, loudnessWords, match, matchWords, mono, side, listenName;
    juce::Point<float> over, lever, inLamp;
    float overLampR = geo::kLampR, leverSize = 1.0f;
    juce::Rectangle<float> overName, overWords, inName, inWords;
    bool simple() const noexcept { return view == ViewId::Simple; }
};
const PanelLayout& panelLayout (ViewId);
/** The lettering of the controls' names. */
juce::Font nameFont (float height, float spacing = 0.05f);
/** The line of text in the header; LISTEN's mark lies over it (Simple). */
juce::Rectangle<float> subtitleBox();

/** Box of the k-th engraved label of a knob. */
juce::Rectangle<float> knobLabelBox (const KnobPlace&, int knob, int k);

/** LOW MONO: a knob with detents, its positions, and the ones that have a label engraved. */
juce::Point<float> lowMonoCentre();
float lowMonoAngleDeg (int position) noexcept;
constexpr int kLowMonoLabelAt[3] = { 0, 3, 6 };
juce::String lowMonoLabel (int k);
juce::Rectangle<float> lowMonoLabelBox (int k);

/** Radius at which a label of half size halfW x halfH centred on the ray at angle a (radians) stays outside `clear`. */
float labelRadius (float a, float halfW, float halfH, float clear) noexcept;

//==============================================================================
/** One piece of lettering and the room it has (for the UI test: nothing squeezed, cut off or overlapping). */
struct EngraveRecord
{
    juce::String text;
    juce::Rectangle<float> box, ink;
    float neededWidth = 0.0f, fontHeight = 0.0f;
    juce::String group;
};
std::vector<EngraveRecord>& engraveLog();

/** The solid parts of the panel (caps, levers, lamps, screws, wells, buttons, the window). */
struct SolidRecord
{
    juce::Rectangle<float> r;
    bool circle = false;
    juce::String name;
};
std::vector<SolidRecord>& solidsLog();

/** Counts how often the fixed panel was drawn (the UI test: only when the theme or the scale changes). */
int getFaceplateDrawCount() noexcept;

/** Engraved lettering: the text and, a fraction of a pixel away, its lit (or shaded) edge. Not squeezed. */
void engrave (juce::Graphics&, const Palette&, const juce::String& text, juce::Rectangle<float> box, const juce::Font&,
              juce::Justification, juce::Colour colour, const juce::String& group = {});
/** Adds a record for text a moving part draws. */
void recordText (const juce::String& text, juce::Rectangle<float> box, const juce::Font&, juce::Justification,
                 const juce::String& group);

/** A lacquered cap with a metal rim and an inlaid pointer at `angle` (radians, clockwise from 12 o'clock). */
void drawCap (juce::Graphics&, const Palette&, juce::Point<float> centre, float radius, float angle);
/** A jewel lamp, brightness 0 .. 1 in the colour `on`. */
void drawLamp (juce::Graphics&, const Palette&, juce::Point<float> centre, float radius, float brightness, juce::Colour on);
/** Bat-handle lever on a hex nut. */
void drawLever (juce::Graphics&, const Palette&, juce::Point<float> centre, bool up);
/** A screw head with its slot at the given angle (degrees). */
void drawScrew (juce::Graphics&, const Palette&, juce::Point<float> centre, float radius, float slotDeg);
/** A cherry blossom. */
juce::Path blossomPath (juce::Point<float> centre, float radius, float rotation);

/** A folding fan open by `half` radians to each side of 12 o'clock: the leaf, or its sticks and rivet. */
void drawFanLeaf (juce::Graphics&, const Palette&, juce::Point<float> pivot, float inner, float outer, float half);
void drawFanSticks (juce::Graphics&, const Palette&, juce::Point<float> pivot, float inner, float outer, float half);

/** Everything on the panel that does not move: plate, ears, grooves, screws, lettering, scales, the window. */
void drawFaceplate (juce::Graphics&, const Palette&, const PanelLayout&);

} // namespace sensu
