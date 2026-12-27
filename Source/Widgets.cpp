#include "Widgets.h"

namespace sensu
{

namespace
{
    int redraws = 0;

    float plainValue (juce::RangedAudioParameter* p) { return p->convertFrom0to1 (p->getValue()); }

    juce::Path makeGear (float cx, float cy, float outerR)
    {
        juce::Path gear;
        const int teeth = 8;
        const float innerR = outerR * 0.74f, holeR = outerR * 0.36f;
        const float step = juce::MathConstants<float>::twoPi / (float) teeth;
        for (int k = 0; k < teeth; ++k)
        {
            const float a = (float) k * step;
            const auto p0 = polar ({ cx, cy }, innerR, a - step * 0.30f);
            if (k == 0) gear.startNewSubPath (p0);
            else        gear.lineTo (p0);
            gear.lineTo (polar ({ cx, cy }, outerR, a - step * 0.17f));
            gear.lineTo (polar ({ cx, cy }, outerR, a + step * 0.17f));
            gear.lineTo (polar ({ cx, cy }, innerR, a + step * 0.30f));
        }
        gear.closeSubPath();
        gear.addEllipse (cx - holeR, cy - holeR, holeR * 2.0f, holeR * 2.0f);
        gear.setUsingNonZeroWinding (false);
        return gear;
    }

    juce::Rectangle<float> circle (juce::Point<float> c, float r) { return juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (c); }

    /** A share of the way to a value, for a time constant. */
    float towards (float from, float to, float dt, float tau) { return from + (1.0f - std::exp (-dt / tau)) * (to - from); }

    /** A wheel message as it was meant: while Shift is down a Mac tells a turn up or down as one to the side. */
    juce::MouseWheelDetails upright (const juce::MouseEvent& e, juce::MouseWheelDetails w) noexcept
    {
        if (w.deltaY == 0.0f && e.mods.isShiftDown())
            std::swap (w.deltaX, w.deltaY);
        return w;
    }
}

void redraw (juce::Component& c)
{
    ++redraws;
    c.repaint();
}

int getRedrawCount() noexcept { return redraws; }

//==============================================================================
SteppedKnob::SteppedKnob (juce::AudioProcessorValueTreeState& state)
    : param (state.getParameter (pid::lowMono)), attachment (*param, [this] (float v) { shown (v); }, nullptr)
{
    jassert (param != nullptr);
    index = juce::jlimit (0, kNumLowMono - 1, juce::roundToInt (plainValue (param)));
    shownDeg = lowMonoAngleDeg (index);
    attachment.sendInitialUpdate();
}

SteppedKnob::~SteppedKnob()
{
    if (gestureOpen)       // closed in the middle of a drag: the host must not be left with an open gesture
        attachment.endGesture();
}

juce::Rectangle<int> SteppedKnob::panelBounds()
{
    auto r = circle (lowMonoCentre(), geo::kDotR + 6.0f);
    for (int k = 0; k < 3; ++k)
        r = r.getUnion (lowMonoLabelBox (k).expanded (3.0f));
    return r.expanded (2.0f).getSmallestIntegerContainer();
}

juce::Point<float> SteppedKnob::capCentre() const { return lowMonoCentre() - getPosition().toFloat(); }

juce::Point<float> SteppedKnob::labelCentre (int k) const { return lowMonoLabelBox (k).getCentre() - getPosition().toFloat(); }

juce::Point<float> SteppedKnob::dotCentre (int i) const
{
    return polar (lowMonoCentre(), geo::kDotR, rad (lowMonoAngleDeg (i))) - getPosition().toFloat();
}

SteppedKnob::Hit SteppedKnob::hitAt (juce::Point<float> local, int& which) const
{
    const auto p = local + getPosition().toFloat();
    if (p.y >= wellBox (lowMonoCentre(), false).getY())
        return Hit::none;                             // the value well's
    for (int k = 0; k < 3; ++k)
        if (lowMonoLabelBox (k).expanded (3.0f).contains (p))
        {
            which = kLowMonoLabelAt[k];
            return Hit::label;
        }
    for (int i = 0; i < kNumLowMono; ++i)
        if (local.getDistanceFrom (dotCentre (i)) <= 6.0f)
        {
            which = i;
            return Hit::dot;
        }
    if (p.getDistanceFrom (lowMonoCentre()) <= geo::kSmallR + 4.0f)
    {
        which = -1;
        return Hit::cap;
    }
    return Hit::none;
}

bool SteppedKnob::hitTest (int x, int y)
{
    int which = 0;
    return hitAt ({ (float) x + 0.5f, (float) y + 0.5f }, which) != Hit::none;
}

void SteppedKnob::shown (float value)
{
    const int i = juce::jlimit (0, kNumLowMono - 1, juce::roundToInt (value));
    if (i == index)
        return;
    index = i;
    const float to = lowMonoAngleDeg (index);
    if (animate)
        speedDegPerS = std::abs (to - shownDeg) / 0.060f;       // there in 60 ms
    else
        shownDeg = to;
    redraw (*this);
}

void SteppedKnob::tick (float dt)
{
    const float to = lowMonoAngleDeg (index);
    if (shownDeg == to)
        return;
    const float step = juce::jmax (0.5f, speedDegPerS * dt);
    shownDeg = shownDeg < to ? juce::jmin (to, shownDeg + step) : juce::jmax (to, shownDeg - step);
    redraw (*this);
}

void SteppedKnob::setAnimationForTesting (bool shouldAnimate)
{
    animate = shouldAnimate;
    if (! animate)
    {
        shownDeg = lowMonoAngleDeg (index);
        repaint();
    }
}

void SteppedKnob::setIndexAsCompleteGesture (int i)
{
    attachment.setValueAsCompleteGesture ((float) juce::jlimit (0, kNumLowMono - 1, i));
}

void SteppedKnob::paint (juce::Graphics& g)
{
    const auto& p = pal();
    for (int i = 0; i < kNumLowMono; ++i)
    {
        const auto d = dotCentre (i);
        if (i == index)
        {
            g.setColour (p.detentOn.withAlpha (0.30f));
            g.fillEllipse (d.x - 6.0f, d.y - 6.0f, 12.0f, 12.0f);
            g.setColour (p.detentOn);
            g.fillEllipse (d.x - 3.5f, d.y - 3.5f, 7.0f, 7.0f);
        }
        else
        {
            g.setColour (p.inkDim.withAlpha (0.75f));
            g.fillEllipse (d.x - 2.0f, d.y - 2.0f, 4.0f, 4.0f);
        }
    }
    drawCap (g, p, capCentre(), geo::kSmallR, rad (shownDeg));
}

// (the value changes on mouse-up or while dragging, not on mouse-down)
void SteppedKnob::mouseDown (const juce::MouseEvent& e)
{
    ignoring = ! isPrimaryClick (e);
    downIndex = index;
    moved = false;
    wheelSum = 0.0f;
    wheelUnits = 0;
}

void SteppedKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (ignoring)
        return;
    const auto d = e.position - e.mouseDownPosition;
    if (d.getDistanceFromOrigin() >= 4.0f)
        moved = true;
    const float travel = -d.y + d.x;       // up and right = more
    const int steps = (int) (travel / kPixelsPerStep);       // towards zero
    const int wanted = juce::jlimit (0, kNumLowMono - 1, downIndex + steps);
    if (wanted != index)
    {
        if (! gestureOpen)
        {
            attachment.beginGesture();
            gestureOpen = true;
        }
        attachment.setValueAsPartOfGesture ((float) wanted);
    }
}

void SteppedKnob::mouseUp (const juce::MouseEvent& e)
{
    if (ignoring)
        return;
    if (gestureOpen)
    {
        attachment.endGesture();
        gestureOpen = false;
        if (onEdited) onEdited();
        return;
    }
    if (moved)
        return;
    int which = 0;
    switch (hitAt (e.position, which))
    {
        case Hit::label:
        case Hit::dot:
            setIndexAsCompleteGesture (which);
            break;
        case Hit::cap:
        case Hit::none:
            return;
    }
    if (onEdited) onEdited();
}

void SteppedKnob::mouseDoubleClick (const juce::MouseEvent& e)
{
    int which = 0;
    if (! isPrimaryClick (e) || hitAt (e.position, which) != Hit::cap)
        return;      // a number or a dot double-clicked is still that number
    setIndexAsCompleteGesture (0);
    if (onEdited) onEdited();
}

void SteppedKnob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto w = upright (e, wheel);
    if (w.deltaY == 0.0f || e.mods.isAnyMouseButtonDown())        // (a wheel turned in the middle of a drag: the drag goes on)
        return;
    const float delta = w.isReversed ? -w.deltaY : w.deltaY;
    int direction = 0;
    if (! w.isSmooth)
    {
       #if JUCE_WINDOWS
        // JUCE hands on every wheel message as 0.5 * its WHEEL_DELTA units / 256. A notch is one message of 120 (or
        // more) and moves one position; a precision touchpad or a fine wheel sends many small ones, which add up
        const int units = juce::roundToInt (delta * 512.0f);
        const auto now = e.eventTime.toMilliseconds();
        if (std::abs (units) >= 120)
        {
            direction = units > 0 ? 1 : -1;
            wheelUnits = 0;
        }
        else
        {
            if ((wheelUnits != 0 && (wheelUnits > 0) != (units > 0)) || now - lastWheelMs > kWheelPauseMs)
                wheelUnits = 0;                 // turned back, or a new scroll
            wheelUnits += units;
            if (std::abs (wheelUnits) >= 120)
            {
                direction = wheelUnits > 0 ? 1 : -1;
                wheelUnits -= direction * 120;
            }
        }
        lastWheelMs = now;
       #else
        juce::ignoreUnused (e);
        direction = delta > 0.0f ? 1 : -1;      // a wheel: every notch is a position
       #endif
    }
    else
    {
        // a trackpad: its small steps add up, a position for every quarter; turning back starts again
        if (wheelSum != 0.0f && (wheelSum > 0.0f) != (delta > 0.0f))
            wheelSum = 0.0f;
        wheelSum += delta;
        if (std::abs (wheelSum) >= kSmoothWheelStep)
        {
            direction = wheelSum > 0.0f ? 1 : -1;
            wheelSum -= (float) direction * kSmoothWheelStep;
        }
    }
    if (direction == 0)
        return;
    const int wanted = juce::jlimit (0, kNumLowMono - 1, index + direction);
    if (wanted == index)
        return;
    setIndexAsCompleteGesture (wanted);
    if (onEdited) onEdited();
}

//==============================================================================
Knob::Knob (juce::AudioProcessorValueTreeState& state, int which)
    : param (state.getParameter (knobSpec (which).paramID)), knob (which)
{
    jassert (param != nullptr);
    setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    setRotaryParameters (geo::kRotaryStart, geo::kRotaryEnd, true);
    attachment = std::make_unique<juce::SliderParameterAttachment> (*param, *this, nullptr);
    setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
    setPopupMenuEnabled (false);
    setVelocityModeParameters (1.0, 1, 0.0, false);      // (its Ctrl + drag hardly moves: see mouseDrag)
    onDragStart = [this] { dragging = true; };
    onDragEnd = [this] { dragging = false; };
}

Knob::~Knob()
{
    onDragStart = nullptr;
    onDragEnd = nullptr;
    if (dragging)       // closed in the middle of a drag: the host must not be left with an open gesture
        param->endChangeGesture();
}

void Knob::setPlace (const KnobPlace& at)
{
    radius = knobSpec (knob).radius() * at.size;
    getProperties().set ("capRadius", radius);
    setBounds (circle (at.centre, juce::jmax (radius + 6.0f, 1.13f * radius + 1.0f)).getSmallestIntegerContainer());      // (with its shadow)
    replaced = dragging;
}

bool Knob::hitTest (int x, int y)
{
    return getLocalBounds().toFloat().getCentre().getDistanceFrom ({ (float) x + 0.5f, (float) y + 0.5f }) <= radius + 4.0f;
}

void Knob::mouseDown (const juce::MouseEvent& e)
{
    ignoring = ! isPrimaryClick (e);
    if (ignoring)
        return;
    downPos = lastPos = fedPos = e.position;
    downProportion = valueToProportionOfLength (getValue());
    juce::Slider::mouseDown (e);
}

// juce::Slider works the value out from the distance to where the mouse went down. It is handed a position that
// follows the mouse, by a tenth of each movement while Ctrl, Cmd or Shift is down: pressing the key or letting it
// go in the middle of a drag changes the speed from there on, and the knob never jumps. What a drag went past the end stop
// is dropped before a fine movement: at a tenth of the speed the way back over it would be ten times as long.
void Knob::mouseDrag (const juce::MouseEvent& e)
{
    if (ignoring)
        return;
    if (replaced)           // (the same mouse is at another position in it now: that is no movement)
        lastPos = e.position;
    replaced = false;
    const bool fine = e.mods.isCtrlDown() || e.mods.isCommandDown() || e.mods.isShiftDown();
    if (fine)
    {
        const double range = getMouseDragSensitivity(), moved = (fedPos.x - downPos.x) + (downPos.y - fedPos.y);
        fedPos.y += (float) (moved - juce::jlimit (-downProportion * range, (1.0 - downProportion) * range, moved));
    }
    fedPos += (e.position - lastPos) * (fine ? kFineDrag : 1.0f);
    lastPos = e.position;
    juce::Slider::mouseDrag (e.withNewPosition (fedPos));
}

void Knob::mouseUp (const juce::MouseEvent& e)
{
    if (ignoring)
        return;
    juce::Slider::mouseUp (e);
    if (onEdited) onEdited();
}

void Knob::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! isPrimaryClick (e))
        return;
    juce::Slider::mouseDoubleClick (e);
    if (onEdited) onEdited();
}

// A notch of the wheel turns the knob as juce::Slider does: 3.5 % of the way. A touchpad, a trackpad or a fine wheel sends
// many small messages instead, and the slider would go at least one step of the value for each: a swipe of a hand's width
// ran to the end stop, or, where a message is worth less than half a step, did not move at all. They add up here, and the
// knob is always where one notch of as many parts would have put it. Only a Mac's mouse has small messages that are whole
// notches, those of a wheel turned slowly: each of them is one step of the value at least.
void Knob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const auto w = upright (e, wheel);
    if (e.mods.isAnyMouseButtonDown())            // (turned in the middle of a drag: the drag goes on)
        return;
    // (JUCE hands on half of Windows' units / 256: 120 units are a notch)
    const double delta = (std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : w.deltaY) * (w.isReversed ? -1.0 : 1.0);
    if (std::abs (delta) * 512.0 > 119.0)
    {
        juce::Slider::mouseWheelMove (e, w);
        if (onEdited) onEdited();
        return;
    }
    const bool notch = macWheel && ! w.isSmooth;
    const auto now = e.eventTime.toMilliseconds();
    if (delta == 0.0 || (notch && now == lastWheelMs))                // (sometimes one is delivered twice: juce::Slider knows that, too)
        return;
    if (now - lastWheelMs > kWheelPauseMs || getValue() != wheelValue || (delta > 0.0) != wheelUp)       // a new scroll, turned back, or moved in between
        wheelPos = valueToProportionOfLength (getValue());
    lastWheelMs = now;
    wheelUp = delta > 0.0;
    wheelPos = juce::jlimit (0.0, 1.0, wheelPos + 0.15 * delta);
    double v = snapValue (proportionOfLengthToValue (wheelPos), notDragging);
    if (notch)
    {
        const auto range = getNormalisableRange();
        const double from = getValue(), at = valueToProportionOfLength (from);
        auto same = [&] { return std::abs (v - from) < 1.0e-3; };      // (the finest step is 0.01; the parameter keeps a float)
        v = range.snapToLegalValue (v);
        if (same())
        {
            // the first of these distances that reaches half a step lies under a whole one: it is one step, not two
            for (double way = 1.0e-4; way < 1.0 && same(); way *= 2.0)
                v = range.snapToLegalValue (proportionOfLengthToValue (juce::jlimit (0.0, 1.0, at + (wheelUp ? way : -way))));
            wheelPos = valueToProportionOfLength (v);
        }
    }
    if (std::abs (v - getValue()) > 1.0e-9)
    {
        {
            const juce::Slider::ScopedDragNotification drag (*this);
            setValue (v, juce::sendNotificationSync);
        }
        if (onEdited) onEdited();
    }
    wheelValue = getValue();
}

float Knob::getPointerAngle()
{
    return geo::kRotaryStart + (geo::kRotaryEnd - geo::kRotaryStart) * (float) valueToProportionOfLength (getValue());
}

//==============================================================================
ValueWell::ValueWell (juce::AudioProcessorValueTreeState& state, const juce::String& paramID)
    : param (state.getParameter (paramID)),
      attachment (*param, [this] (float) { refresh(); }, nullptr)
{
    setJustificationType (juce::Justification::centred);
    setTextSize (kValueText);
    setMinimumHorizontalScale (1.0f);       // not squeezed sideways
    setBorderSize ({ 0, 4, 0, 4 });
    setEditable (false, true, false);
    setWantsKeyboardFocus (false);          // (setEditable switched it on; while a value is typed the text box has it)
    onTextChange = [this]
    {
        // text with no value in it (an emptied well, a slip of the keyboard) changes nothing
        const auto v = plainValueForText (param->paramID, getText());
        if (! v.has_value())
        {
            refresh();
            return;
        }
        attachment.setValueAsCompleteGesture (*v);     // one gesture: begin, the value, end
        refresh();
        if (onEdited) onEdited();
    };
    applyThemeColours();
    attachment.sendInitialUpdate();
}

void ValueWell::refresh()
{
    stale = isBeingEdited();
    if (stale)
        return;
    setText (textForValue (param->paramID, plainValue (param)), juce::dontSendNotification);
}

void ValueWell::setTextSize (float height)
{
    textSize = height;
    setFont (uiFont (height, true));
}

void ValueWell::applyThemeColours()
{
    const auto& p = pal();
    setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, p.wellText);
    setColour (juce::TextEditor::outlineColourId, p.wellLine);
    repaint();
}

void ValueWell::paint (juce::Graphics& g)
{
    const auto& p = pal();
    const auto r = getLocalBounds().toFloat();
    g.setColour (p.wellBg);
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (p.wellLine);
    g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
    if (! isBeingEdited())
    {
        g.setFont (uiFont (textSize, true));
        g.setColour (p.wellText);
        g.drawText (getText(), r.reduced (2.0f, 0.0f), juce::Justification::centred, false);
    }
}

void ReadingWell::setText (const juce::String& t)
{
    if (t == text)
        return;
    text = t;
    redraw (*this);
}

void ReadingWell::paint (juce::Graphics& g)
{
    const auto& p = pal();
    const auto r = getLocalBounds().toFloat();
    g.setColour (p.wellBg.withMultipliedAlpha (0.55f));
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (p.wellLine);
    g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
    g.setFont (uiFont (textSize, true));
    g.setColour (p.wellText);
    g.drawText (text, r.reduced (2.0f, 0.0f), juce::Justification::centred, false);
}

//==============================================================================
Lever::Lever (juce::AudioProcessorValueTreeState& state)
    : param (state.getParameter (pid::bypass)),
      attachment (*param, [this] (float v)
                  {
                      if (const bool u = v < 0.5f; u != up)
                      {
                          up = u;
                          redraw (*this);
                      }
                  }, nullptr)
{
    jassert (param != nullptr);
    attachment.sendInitialUpdate();
}

void Lever::setPlace (juce::Point<float> leverCentre, juce::Point<float> lampCentre, float s)
{
    lever = leverCentre;
    lamp = lampCentre;
    size = s;
    const float glow = geo::kLampR * size * 2.3f + 1.0f;
    setBounds (juce::Rectangle<float> (28.0f * size, 56.0f * size).withCentre (lever)
                   .getUnion (circle (lamp, glow)).getSmallestIntegerContainer());
}

void Lever::mouseUp (const juce::MouseEvent& e)
{
    if (ignoring || ! getLocalBounds().toFloat().contains (e.position))
        return;
    attachment.setValueAsCompleteGesture (up ? 1.0f : 0.0f);
    if (onEdited) onEdited();
}

void Lever::paint (juce::Graphics& g)
{
    const auto& p = pal();
    drawLamp (g, p, lamp - getPosition().toFloat(), geo::kLampR * size, up ? 1.0f : 0.0f, p.lampOn);
    g.addTransform (juce::AffineTransform::scale (size, size, leverCentre().x, leverCentre().y));
    drawLever (g, p, leverCentre(), up);
}

//==============================================================================
void Lamp::tick (float dt)
{
    if (brightness == target)
        return;
    float b = towards (brightness, target, dt, target > brightness ? 0.030f : 0.400f);
    if (std::abs (target - b) < 0.004f)
        b = target;
    if (b != brightness)
    {
        brightness = b;
        redraw (*this);
    }
}

void Lamp::setPlace (juce::Point<float> centre, float lensRadius)
{
    radius = lensRadius;
    setBounds (circle (centre, radius * 2.3f + 1.0f).getSmallestIntegerContainer());
}

bool Lamp::hitTest (int x, int y)
{
    return getLocalBounds().toFloat().getCentre().getDistanceFrom ({ (float) x + 0.5f, (float) y + 0.5f }) <= getLensRadius();
}

void Lamp::paint (juce::Graphics& g)
{
    drawLamp (g, pal(), getLocalBounds().toFloat().getCentre(), radius, brightness, pal().lampRedOn);
}

void LitWord::setPlace (juce::Rectangle<float> word, bool centred, float height)
{
    textSize = height;
    const float w = textWidth (nameFont (height), text) + 10.0f;
    setBounds ((centred ? word.withSizeKeepingCentre (w, word.getHeight()) : word.withX (word.getX() - 5.0f).withWidth (w)).toNearestInt());
}

void LitWord::setBrightness (float b)
{
    if (b != brightness)
    {
        brightness = b;
        redraw (*this);
    }
}

void LitWord::paint (juce::Graphics& g)
{
    if (brightness <= 0.0f)
        return;
    const auto& p = pal();
    const auto r = getLocalBounds().toFloat();
    g.setColour (p.alarm.withMultipliedAlpha (brightness));
    g.fillRoundedRectangle (r, 4.0f);
    // while the red goes out the word is written in whichever is the clearer of its two colours, never in a mixture of them
    g.setFont (nameFont (textSize));
    g.setColour (brightness > 0.64f ? p.alarmText : p.ink);
    g.drawText (text, r, juce::Justification::centred, false);
}

//==============================================================================
void AttackRing::setPlace (const KnobPlace& at)
{
    size = at.size;
    setBounds (circle (at.centre, (geo::kRingR + geo::kRingW) * size).getSmallestIntegerContainer());
}

void AttackRing::setReading (float db) noexcept
{
    if (std::abs (db) >= std::abs (shown))
        shown = db;
}

void AttackRing::tick (float dt)
{
    if (std::abs (shown - drawn) > 0.02f || (shown == 0.0f && drawn != 0.0f))
    {
        drawn = shown;
        redraw (*this);
    }
    shown = towards (shown, 0.0f, dt, 0.12f);
    if (std::abs (shown) < 0.05f)
        shown = 0.0f;
}

void AttackRing::paint (juce::Graphics& g)
{
    if (drawn == 0.0f)
        return;
    const auto& p = pal();
    const auto c = getLocalBounds().toFloat().getCentre();
    const float r = geo::kRingR * size, w = geo::kRingW * size;
    const float a = knobAngle (kAttackKnob, juce::jlimit ((float) kAttackMinDb, (float) kAttackMaxDb, drawn));
    juce::Path arc;
    arc.addCentredArc (c.x, c.y, r, r, 0.0f, 0.0f, a, true);
    const juce::PathStrokeType stroke (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (p.ringOn.withAlpha (0.30f));
    g.strokePath (arc, juce::PathStrokeType (w + 3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (p.ringOn);
    g.strokePath (arc, stroke);
}

//==============================================================================
void ScopeReading::read (const Engine& e, bool bypassed)
{
    const auto written = e.scopeWritten.load();
    points.clear();
    points.reserve ((size_t) kPoints);
    mid[0] = mid[1] = side[0] = side[1] = cross = left = right = 0.0;
    auto at = [&e] (int k, juce::uint32 i) { return (double) e.scope[k][i & (juce::uint32) (kScopeLength - 1)].load (std::memory_order_relaxed); };
    for (int i = 0; i < kPowerSamples; ++i)
    {
        const auto n = written - 1 - (juce::uint32) i;
        const double l = at (bypassed ? 0 : 2, n), r = at (bypassed ? 1 : 3, n);
        cross += l * r;
        left += l * l;
        right += r * r;
        if (i < kPoints)
            points.push_back ({ (float) (0.5 * (r - l)), (float) (0.5 * (l + r)) });
    }
    if (! std::isfinite (left + right))               // (no display may hang on to a value that is no number)
    {
        points.clear();
        cross = left = right = 0.0;
    }
    const auto hops = e.hopsWritten.load();
    for (juce::uint32 i = 1; i <= (juce::uint32) kWidthHops && i <= hops; ++i)
        for (int k = 0; k < 2; ++k)
        {
            const int q = bypassed ? 0 : k;
            mid[k] += (double) e.power[q][0][(hops - i) % (juce::uint32) kHops].load (std::memory_order_relaxed);
            side[k] += (double) e.power[q][1][(hops - i) % (juce::uint32) kHops].load (std::memory_order_relaxed);
        }
}

//==============================================================================
namespace
{
    constexpr double kSilence = 1.0e-10;              // mean power (-100 dBFS)
    constexpr float kClosed = 1.6f;                   // degrees: a closed fan still has some thickness

    float openingDeg (double mid, double side)
    {
        return (float) (std::atan2 (std::sqrt (side), std::sqrt (mid)) * 180.0 / kPi);
    }
}

void FanDisplay::changed()
{
    dirty = false;
    redraw (*this);
}

void FanDisplay::setReading (const ScopeReading& r)
{
    if ((r.left + r.right) / ScopeReading::kPowerSamples < 2.0 * kSilence)
    {
        setSilent();
        return;
    }
    silent = false;
    for (int k = 0; k < 2; ++k)
    {
        wantedDeg[k] = openingDeg (r.mid[k], r.side[k]);
        if (! known)
            shownDeg[k] = 0.0f;               // it opens
    }
    known = true;

    // the dots: the loudest of the last moments reaches the rim; quieter ones are drawn nearer to it than they are
    float top = 0.0f;
    for (const auto& q : r.points)
        top = juce::jmax (top, q.x * q.x + q.y * q.y);
    top = std::sqrt (top);
    peak = juce::jmax (top, peak * 0.985f, 3.0e-4f);
    dots.clear();
    for (auto q : r.points)
    {
        if (q.y < 0.0f)
            q = -q;                                   // half a circle is enough: the other half says the same
        const float d = std::sqrt (q.x * q.x + q.y * q.y) / peak;
        if (d < 1.0e-3f)
            continue;
        const float scale = std::pow (d, -0.45f) / peak;
        dots.push_back ({ q.x * scale, -q.y * scale });
    }
    fade = 1.0f;
    dirty = true;
}

void FanDisplay::setSilent() { silent = true; }

void FanDisplay::setBypassed (bool b)
{
    if (b != bypassed)
    {
        bypassed = b;
        dirty = true;
    }
}

void FanDisplay::setPlace (const PanelLayout& layout)
{
    at = &layout;
    setBounds (layout.fan.face.toNearestInt());
    repaint();
}

void FanDisplay::tick (float dt)
{
    if (silent && known)
    {
        fade = juce::jmax (0.0f, fade - dt / 0.6f);
        if (fade <= 0.0f)
        {
            known = false;
            dots.clear();
        }
        dirty = true;
    }
    for (int k = 0; k < 2; ++k)
        if (known && std::abs (shownDeg[k] - wantedDeg[k]) > 0.01f)
        {
            shownDeg[k] = towards (shownDeg[k], wantedDeg[k], dt, 0.12f);
            dirty = true;
        }
    if (dirty)
        changed();
}

juce::String FanDisplay::widthText (bool after) const
{
    if (! known)
        return {};
    // the whole opening. (In Simple in plain words: IN is the name of the lever there)
    const auto name = at->simple() ? (after ? ko (u8"지금 폭 ") : ko (u8"원음 폭 ")) : juce::String (after ? "OUT " : "IN ");
    return name + juce::String (juce::roundToInt (2.0f * shownDeg[after ? 1 : 0])) + juce::String::fromUTF8 (u8"\u00B0");
}

juce::String FanDisplay::restText() { return ko (u8"재생하면 지금 소리의 폭만큼 펼쳐집니다"); }

void FanDisplay::paint (juce::Graphics& g)
{
    const auto& p = pal();
    const auto& f = at->fan;
    const auto off = -getPosition().toFloat();
    const auto c = f.pivot + off;
    const float R = f.radius;
    const juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (getLocalBounds());

    // closed at rest; it folds up while the dots fade
    const float open = known ? shownDeg[1] * (silent ? fade * fade : 1.0f) : 0.0f;
    const float half = rad (juce::jmax (kClosed, open));
    drawFanLeaf (g, p, c, f.inner, R, half);

    if (known)
    {
        // the dots, the newest strongest
        const int groups = 4, n = (int) dots.size();
        for (int k = groups - 1; k >= 0; --k)
        {
            juce::RectangleList<float> list;
            const int from = n * k / groups, to = n * (k + 1) / groups;
            list.ensureStorageAllocated (to - from);
            for (int i = from; i < to; ++i)
                list.addWithoutMerging ({ c.x + R * dots[(size_t) i].x - 0.8f, c.y + R * dots[(size_t) i].y - 0.8f, 1.6f, 1.6f });
            g.setColour (p.dots.withMultipliedAlpha (fade * (0.95f - 0.15f * (float) k)));
            g.fillRectList (list);
        }
    }
    drawFanSticks (g, p, c, f.inner, R, half);

    if (known && ! bypassed)
        for (float side : { -1.0f, 1.0f })            // where the fan would be without Sensu
        {
            const float a = side * rad (juce::jmax (kClosed, shownDeg[0]));
            const auto tip = polar (c, R + 1.0f, a), l = polar (c, R + 9.0f, a - 0.028f), r = polar (c, R + 9.0f, a + 0.028f);
            juce::Path mark;
            mark.addTriangle (tip.x, tip.y, l.x, l.y, r.x, r.y);
            g.setColour (p.glassText.withMultipliedAlpha (fade));
            g.fillPath (mark);
            const auto a0 = polar (c, f.inner, a), a1 = polar (c, R, a);
            const float dash[2] = { 5.0f, 4.0f };
            g.drawDashedLine ({ a0, a1 }, dash, 2, 2.0f);
        }

    if (known)
    {
        g.setFont (uiFont (f.text, true));
        g.setColour (p.glassText.withMultipliedAlpha (fade));
        if (! bypassed || at->simple())
            g.drawText (widthText (false), f.widthBox (false) + off, juce::Justification::centredLeft, false);
        if (! bypassed)
            g.drawText (widthText (true), f.widthBox (true) + off, juce::Justification::centredRight, false);
        else
            g.drawText (at->simple() ? ko (u8"바이패스") : widthText (true).replace ("OUT", "IN"), f.widthBox (true) + off, juce::Justification::centredRight, false);
    }
    else if (at->simple())
    {
        g.setFont (uiFont (f.text));
        g.setColour (p.glassText);
        g.drawText (restText(), f.row + off, juce::Justification::centred, false);
    }
}

//==============================================================================
void CorrelationBar::setPlace (juce::Rectangle<float> bar, float markerSize)
{
    place = bar;
    size = markerSize;
    setBounds (bar.withSizeKeepingCentre (bar.getWidth() + 8.0f, 22.0f * size).getSmallestIntegerContainer());
}

void CorrelationBar::setReading (const ScopeReading& r)
{
    if ((r.left + r.right) / ScopeReading::kPowerSamples < 2.0 * kSilence)
    {
        silent = true;
        return;
    }
    const double share = silent && fade <= 0.0f ? 1.0 : 0.08;
    silent = false;
    cross += share * (r.cross - cross);
    left += share * (r.left - left);
    right += share * (r.right - right);
    const double d = std::sqrt (left * right);
    wanted = d > 0.0 ? (float) juce::jlimit (-1.0, 1.0, cross / d) : 0.0f;
    if (fade <= 0.0f)
        shown = wanted;
}

void CorrelationBar::tick (float dt)
{
    const float f = silent ? juce::jmax (0.0f, fade - dt / 0.6f) : 1.0f;
    const float s = std::abs (shown - wanted) > 0.001f ? towards (shown, wanted, dt, 0.10f) : wanted;
    if (f != fade || s != shown)
    {
        fade = f;
        shown = s;
        redraw (*this);
    }
}

void CorrelationBar::paint (juce::Graphics& g)
{
    if (fade <= 0.0f)
        return;
    const auto& p = pal();
    const auto bar = place - getPosition().toFloat();
    const float x = bar.getCentreX() + 0.5f * (bar.getWidth() - 6.0f) * shown;
    const auto mark = juce::Rectangle<float> (7.0f * size, 16.0f * size).withCentre ({ x, bar.getCentreY() });
    g.setColour (juce::Colours::black.withAlpha (0.25f * fade));
    g.fillRoundedRectangle (mark.translated (0.0f, 1.0f), 2.5f);
    g.setColour (p.barMark.withMultipliedAlpha (fade));
    g.fillRoundedRectangle (mark, 2.5f);
    g.setColour (p.bar0.withMultipliedAlpha (fade));
    g.drawRoundedRectangle (mark, 2.5f, 1.2f);
}

//==============================================================================
void ListenMark::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto& p = pal();
    const auto r = getLocalBounds().toFloat();
    g.setColour (down ? p.alarm.darker (0.25f) : over ? p.alarm.darker (0.12f) : p.alarm);
    g.fillRoundedRectangle (r, 5.0f);
    g.setFont (uiFont (kValueText, true));
    g.setColour (p.alarmText);
    g.drawText (getButtonText(), r, juce::Justification::centred, false);
}

void GearButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    getLookAndFeel().drawButtonBackground (g, *this, findColour (juce::TextButton::buttonColourId), over, down);
    const auto r = getLocalBounds().toFloat();
    g.setColour (pal().wellText.withAlpha (over || down ? 1.0f : 0.8f));
    g.fillPath (makeGear (r.getCentreX(), r.getCentreY(), juce::jmin (r.getWidth(), r.getHeight()) * 0.31f));
}

} // namespace sensu
