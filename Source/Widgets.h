#pragma once

#include <functional>

#include <juce_audio_processors/juce_audio_processors.h>

#include "Faceplate.h"

namespace sensu
{

/** Repaints a moving part of the panel and counts it (the UI test checks that nothing is redrawn at rest). */
void redraw (juce::Component&);
int getRedrawCount() noexcept;

/** The left button (or a touch). A right or a middle click changes nothing in this window. (Not isPopupMenu(): on a Mac that is true
    for Ctrl with the left button too, and Ctrl is fine movement.) */
inline bool isPrimaryClick (const juce::MouseEvent& e) noexcept { return ! e.mods.isRightButtonDown() && ! e.mods.isMiddleButtonDown(); }
/** A pause as long as this ends a run of wheel messages: the parts of a notch that were left over do not count any more. */
constexpr juce::int64 kWheelPauseMs = 700;

//==============================================================================
/** LOW MONO: a knob with detents. Click a number or a dot = that position; drag up or right = more (one position per
    few pixels); wheel = one position per notch (the parts of a notch a touchpad or a fine wheel sends add up);
    double-click the cap = the default. The numbers by it are engraved on the panel; this draws the cap and the dots. */
class SteppedKnob : public juce::Component
{
public:
    explicit SteppedKnob (juce::AudioProcessorValueTreeState&);
    ~SteppedKnob() override;

    void paint (juce::Graphics&) override;
    bool hitTest (int x, int y) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    void tick (float dtSeconds);
    void setAnimationForTesting (bool shouldAnimate);

    int getIndex() const noexcept { return index; }
    static constexpr int getNumPositions() noexcept { return kNumLowMono; }
    float getShownAngleDeg() const noexcept { return shownDeg; }
    juce::RangedAudioParameter* getParameter() const noexcept { return param; }
    /** In this component's coordinates. */
    juce::Point<float> capCentre() const;
    juce::Point<float> labelCentre (int k) const;
    juce::Point<float> dotCentre (int position) const;
    /** Logical pixels of drag per position. */
    static constexpr float kPixelsPerStep = 24.0f;
    /** Where this knob goes in the view: around all of its click areas. */
    static juce::Rectangle<int> panelBounds();

    std::function<void()> onEdited;       // after every edit that ended (the editor updates Undo / Redo at once)

    static constexpr float kSmoothWheelStep = 0.25f;

private:
    enum class Hit { none, cap, label, dot };
    Hit hitAt (juce::Point<float>, int& which) const;
    void setIndexAsCompleteGesture (int);
    void shown (float value);

    juce::RangedAudioParameter* param = nullptr;
    int index = 0, downIndex = 0;
    float shownDeg = 0.0f, speedDegPerS = 0.0f;
    bool animate = true, moved = false, gestureOpen = false;
    float wheelSum = 0.0f;                // trackpad (macOS)
    int wheelUnits = 0;                   // Windows: messages smaller than a notch, in WHEEL_DELTA units (120 = a notch)
   #if JUCE_WINDOWS
    juce::int64 lastWheelMs = 0;
   #endif
    bool ignoring = false;                // pressed with another button than the left one
    juce::ParameterAttachment attachment;
};

//==============================================================================
/** The other knobs: a cap that turns 270 degrees. Drag, wheel (the parts of a notch a touchpad or a fine wheel sends add
    up), Ctrl / Cmd / Shift + drag = fine, double-click = the default. The scale is engraved on the panel. */
class Knob : public juce::Slider
{
public:
    Knob (juce::AudioProcessorValueTreeState&, int knob);
    ~Knob() override;

    bool hitTest (int x, int y) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::RangedAudioParameter* getParameter() const noexcept { return param; }
    static constexpr float kFineDrag = 0.1f;      // Ctrl / Cmd / Shift + drag: a tenth of the movement
    // Whose wheel it is (the UI test tries both). Windows gives a notch as 120 units, and less for a part of one. A Mac marks what
    // a trackpad sends as smooth; a mouse's notch it gives by how fast the wheel is turned, down to a sixtieth of Windows' one
   #if JUCE_MAC
    static inline bool macWheel = true;
   #else
    static inline bool macWheel = false;
   #endif
    /** Angle of the pointer now, radians clockwise from 12 o'clock (7 o'clock = 1.25 pi). */
    float getPointerAngle();
    void setPlace (const KnobPlace&);

    std::function<void()> onEdited;

private:
    juce::RangedAudioParameter* param = nullptr;
    int knob = 0;
    float radius = 28.0f;
    bool dragging = false, replaced = false;      // replaced: put at another place (the other view) in the middle of a drag
    bool ignoring = false;                        // pressed with another button than the left one
    juce::Point<float> downPos, lastPos, fedPos;  // the mouse (at the press, last), and the position the slider is handed instead
    double downProportion = 0.0;                  // where the knob was at the press
    double wheelPos = 0.0, wheelValue = 0.0;      // small wheel messages: where they have come to, 0 .. 1; the value they left
    juce::int64 lastWheelMs = 0;
    bool wheelUp = false;
    std::unique_ptr<juce::SliderParameterAttachment> attachment;
};

//==============================================================================
/** The value under a knob; double-click to type one (Enter = apply, Esc = cancel). Text with no value in it
    changes nothing. */
class ValueWell : public juce::Label
{
public:
    ValueWell (juce::AudioProcessorValueTreeState&, const juce::String& paramID);
    void paint (juce::Graphics&) override;
    void applyThemeColours();
    void setTextSize (float height);
    juce::RangedAudioParameter* getParameter() const noexcept { return param; }
    /** Shows the parameter's value; not while one is being typed (that would close the box and lose what is typed):
        then the editor's next tick after the typing does it (refreshIfStale). */
    void refresh();
    void refreshIfStale() { if (stale && ! isBeingEdited()) refresh(); }

    std::function<void()> onEdited;

private:
    juce::RangedAudioParameter* param = nullptr;
    float textSize = kValueText;
    bool stale = false;
    juce::ParameterAttachment attachment;
};

/** A well that only shows something: how much louder the sound has become. */
class ReadingWell : public juce::Component
{
public:
    ReadingWell() { setInterceptsMouseClicks (true, false); }
    void paint (juce::Graphics&) override;
    void setText (const juce::String&);
    const juce::String& getText() const noexcept { return text; }
    void setTextSize (float height) { textSize = height; repaint(); }

private:
    juce::String text;
    float textSize = kValueText;
};

//==============================================================================
/** The bat-handle lever IN: up = in circuit (Bypass off). A click (released over it) flips it. */
class Lever : public juce::Component
{
public:
    explicit Lever (juce::AudioProcessorValueTreeState&);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override { ignoring = ! isPrimaryClick (e); }
    void mouseUp (const juce::MouseEvent&) override;

    bool isUp() const noexcept { return up; }
    juce::RangedAudioParameter* getParameter() const noexcept { return param; }
    /** In this component's coordinates. */
    juce::Point<float> leverCentre() const { return lever - getPosition().toFloat(); }
    void setPlace (juce::Point<float> leverCentre, juce::Point<float> lampCentre, float size);

    std::function<void()> onEdited;

private:
    juce::RangedAudioParameter* param = nullptr;
    juce::Point<float> lever, lamp;             // on the panel
    float size = 1.0f;
    bool up = true, ignoring = false;
    juce::ParameterAttachment attachment;
};

//==============================================================================
/** The OVER lamp. Rises in 30 ms, falls in 400 ms. */
class Lamp : public juce::Component
{
public:
    explicit Lamp (float lensRadius) : radius (lensRadius) { setInterceptsMouseClicks (true, false); }
    void paint (juce::Graphics&) override;
    bool hitTest (int x, int y) override;    // the lens and its rim (the glow around it is not a target)
    float getLensRadius() const noexcept { return radius + 2.0f; }
    void setPlace (juce::Point<float> centre, float lensRadius);
    void setTarget (float t) noexcept { target = juce::jlimit (0.0f, 1.0f, t); }
    void tick (float dtSeconds);
    float getBrightness() const noexcept { return brightness; }
    float getTarget() const noexcept { return target; }
    void setBrightnessForTesting (float b) { brightness = target = b; repaint(); }

private:
    float radius = 6.0f, brightness = 0.0f, target = 0.0f;
};

/** The word OVER on a red ground, over the engraved one: it lights up with the lamp. */
class LitWord : public juce::Component
{
public:
    explicit LitWord (juce::String word) : text (std::move (word)) { setInterceptsMouseClicks (true, false); }
    void paint (juce::Graphics&) override;
    /** Over the engraved word: its box, its lettering. */
    void setPlace (juce::Rectangle<float> word, bool centred, float height);
    void setBrightness (float);
    float getBrightness() const noexcept { return brightness; }

private:
    juce::String text;
    float textSize = kScaleText, brightness = 0.0f;
};

//==============================================================================
/** The ring around ATTACK: how far the gain goes at each onset, on the knob's own scale. Follows at once, falls back
    in about a third of a second. */
class AttackRing : public juce::Component
{
public:
    AttackRing() { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics&) override;
    void setReading (float db) noexcept;              // dB with its sign, from the audio since the last call
    void tick (float dtSeconds);
    float getShownDb() const noexcept { return shown; }
    void setPlace (const KnobPlace&);

private:
    float shown = 0.0f, drawn = 0.0f, size = 1.0f;
};

//==============================================================================
/** What the fan shows: read from the engine's memory of the last samples. */
struct ScopeReading
{
    static constexpr int kPoints = 1400;              // dots
    static constexpr int kPowerSamples = 2048;        // for the correlation
    static constexpr int kWidthHops = 4;              // for the widths: 0.4 s
    std::vector<juce::Point<float>> points;           // side (left negative) and mid, newest first
    double cross = 0.0, left = 0.0, right = 0.0;      // the sums of L R, L L and R R (after)
    double mid[2] {}, side[2] {};                     // before / after, weighted like loudness (the low bass counts little)
    void read (const Engine&, bool bypassed);
};

/** The window over the panel's middle: a folding fan that opens as wide as the sound is (the angle whose tangent is the
    side's level over the mid's, both weighted like loudness: 0 = mono, 45 degrees to each side = left and right have
    nothing in common), two marks at the width the sound came in with, and the sound's samples as dots: up = the centre,
    45 degrees = one side alone. */
class FanDisplay : public juce::Component
{
public:
    FanDisplay() { setInterceptsMouseClicks (true, false); }
    void paint (juce::Graphics&) override;
    void setReading (const ScopeReading&);
    /** Nothing plays: the dots fade, the fan stays as it was for a moment and closes. */
    void setSilent();
    void setBypassed (bool);
    void setPlace (const PanelLayout&);
    void tick (float dtSeconds);

    /** Half the opening in degrees, before and after; negative: nothing to show. */
    float getWidthBefore() const noexcept { return known ? shownDeg[0] : -1.0f; }
    float getWidthAfter() const noexcept { return known ? shownDeg[1] : -1.0f; }
    float getFade() const noexcept { return fade; }
    int getNumDots() const noexcept { return (int) dots.size(); }
    juce::String widthText (bool after) const;
    /** What stands under the fan while nothing plays (Simple): what it shows. */
    static juce::String restText();

private:
    void changed();
    const PanelLayout* at = &panelLayout (ViewId::Full);
    std::vector<juce::Point<float>> dots;             // mid up, side to the right; relative to the pivot, 1 = the fan's radius
    float shownDeg[2] {}, wantedDeg[2] {}, fade = 0.0f, peak = 1.0e-3f;
    bool known = false, silent = true, bypassed = false, dirty = false;
};

/** The bar under the fan: how alike left and right are, -1 .. +1 (under 0 the sound gets thin in mono). */
class CorrelationBar : public juce::Component
{
public:
    CorrelationBar() { setInterceptsMouseClicks (true, false); }
    void paint (juce::Graphics&) override;
    void setReading (const ScopeReading&);
    void setSilent() noexcept { silent = true; }
    void tick (float dtSeconds);
    float getValue() const noexcept { return shown; }
    bool isLit() const noexcept { return fade > 0.0f; }
    void setPlace (juce::Rectangle<float> bar, float markerSize);

private:
    juce::Rectangle<float> place;                     // the bar on the panel
    float size = 1.0f;
    double cross = 0.0, left = 0.0, right = 0.0;
    float shown = 1.0f, wanted = 1.0f, fade = 0.0f;
    bool silent = true;
};

/** A button that only the left button of the mouse presses. JUCE's own ones answer to the right and the middle one as well, and not
    to the press alone: every move with a button held pushes them down, and a hand is never quite still. */
template <class ButtonType>
class LeftButtonOnly : public ButtonType
{
public:
    explicit LeftButtonOnly (const juce::String& name) : ButtonType (name) {}
    void mouseDown (const juce::MouseEvent& e) override
    {
        ignoring = ! isPrimaryClick (e);
        if (! ignoring)
            ButtonType::mouseDown (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (! ignoring) ButtonType::mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override   { if (! ignoring) ButtonType::mouseUp (e); }

private:
    bool ignoring = false;
};

/** A button of the window. */
class PanelButton : public LeftButtonOnly<juce::TextButton>
{
public:
    explicit PanelButton (const juce::String& name) : LeftButtonOnly<juce::TextButton> (name) {}
};

/** Simple: LISTEN is on (one hears MONO or SIDE only). Says so in the header; a click goes back to stereo. */
class ListenMark : public LeftButtonOnly<juce::Button>
{
public:
    ListenMark() : LeftButtonOnly<juce::Button> ("Listen") {}
    void paintButton (juce::Graphics&, bool isMouseOver, bool isButtonDown) override;
};

/** Settings (gear) button: theme and UI scale. */
class GearButton : public LeftButtonOnly<juce::Button>
{
public:
    GearButton() : LeftButtonOnly<juce::Button> ("Settings") {}
    void paintButton (juce::Graphics&, bool isMouseOver, bool isButtonDown) override;
};

} // namespace sensu
