#include "Faceplate.h"

namespace sensu
{

namespace
{
    using Rect = juce::Rectangle<float>;
    using Pt = juce::Point<float>;
    using J = juce::Justification;

    constexpr int kFolds = 12;                 // of the fan's leaf
    int drawCount = 0;

    Rect inkRect (const Rect& box, float w, float h, J j)
    {
        float x = box.getCentreX() - w * 0.5f;
        if (j.testFlags (J::left)) x = box.getX();
        if (j.testFlags (J::right)) x = box.getRight() - w;
        return { x, box.getCentreY() - h * 0.5f, w, h };
    }

    Rect circle (Pt c, float r) { return Rect (2.0f * r, 2.0f * r).withCentre (c); }

    void solid (const Rect& r, bool isCircle, const juce::String& name) { solidsLog().push_back ({ r, isCircle, name }); }

    void tick (juce::Graphics& g, const Palette& p, Pt c, float r0, float r1, float angle, float thickness, juce::Colour colour)
    {
        const auto a = polar (c, r0, angle), b = polar (c, r1, angle);
        g.setColour (p.engraveHi);
        g.drawLine (a.x, a.y + p.engraveDy, b.x, b.y + p.engraveDy, thickness);
        g.setColour (colour);
        g.drawLine (a.x, a.y, b.x, b.y, thickness);
    }

    juce::Path sector (Pt c, float r0, float r1, float half)
    {
        juce::Path s;
        s.addCentredArc (c.x, c.y, r1, r1, 0.0f, -half, half, true);
        s.addCentredArc (c.x, c.y, r0, r0, 0.0f, half, -half, false);
        s.closeSubPath();
        return s;
    }

    juce::Font scaleFont (float height = kScaleText) { return uiFont (height, true); }

    Rect labelBox (Pt c, float angle, const juce::String& text, float clear, float height = kScaleText)
    {
        const float w = textWidth (scaleFont (height), text) + 4.0f, h = height + geo::kLabelH - kScaleText;
        return Rect (w, h).withCentre (polar (c, labelRadius (angle, 0.5f * w, 0.5f * h, clear), angle));
    }

    // the lettering of the header
    const char* const kTitle = "SENSU";
    const char* const kSubtitle = "STEREO WIDTH, CENTER ATTACK";
    constexpr float kTitleX = 140.0f, kSubtitleRight = 528.0f;
    juce::Font titleFont() { return uiFont (30.0f, true).withExtraKerningFactor (0.12f); }
    float subtitleX() { return kTitleX + textWidth (titleFont(), kTitle) + 22.0f; }
    // the line beside the name ends well before the buttons: where the system's letters are wider they stand closer together
    juce::Font subtitleFont()
    {
        const float room = kSubtitleRight - subtitleX(), letters = textWidth (uiFont (19.0f), kSubtitle) / 19.0f;
        const float height = juce::jlimit (kMinFontHeight, 19.0f, room / letters);
        return uiFont (height).withExtraKerningFactor (juce::jlimit (0.0f, 0.12f, (room / height - letters) / (float) juce::String (kSubtitle).length()));
    }

    // what the controls of the Simple view do, in a few words
    juce::String knobWords (int knob)
    {
        return knob == kWidthKnob ? ko (u8"좌우 넓이") : knob == kAttackKnob ? ko (u8"가운데 타격감") : knob == kOutputKnob ? ko (u8"나가는 크기") : juce::String();
    }
    constexpr float kWordsText = 20.0f, kBigWordsText = 21.0f;

    Rect across (float centreX, float top, float width, float height) { return { centreX - 0.5f * width, top, width, height }; }

    PanelLayout makeFull()
    {
        PanelLayout at;
        at.view = ViewId::Full;
        for (int k = 0; k <= kNumKnobs; ++k)
        {
            auto& q = at.knobs[k];
            const bool big = k < kNumKnobs && knobSpec (k).big;
            q.shown = true;
            q.centre = k < kNumKnobs ? knobSpec (k).centre : lowMonoCentre();
            q.nameText = big ? kBigNameText : kNameText;
            q.nameSpacing = big ? 0.10f : 0.05f;
            q.well = wellBox (q.centre, big);
            q.name = captionBox (q.centre, big);
        }
        auto& f = at.fan;
        f.window = { geo::kWinX, geo::kWinY, geo::kWinW, geo::kWinH };
        f.face = f.window.reduced (geo::kFaceInset);
        f.pivot = { geo::kFanX, geo::kFanY };
        f.inner = geo::kFanInner;
        f.radius = geo::kFanR;
        f.row = { f.face.getX() + 10.0f, f.face.getBottom() - 23.0f, f.face.getWidth() - 20.0f, 20.0f };
        const Rect bar (geo::kCorrX, geo::kCorrY, geo::kCorrW, geo::kCorrH);
        at.correlation = bar;
        at.barEnds[0] = { bar.getX() - 34.0f, bar.getCentreY() - 10.0f, 28.0f, 20.0f };
        at.barEnds[1] = { bar.getRight() + 6.0f, bar.getCentreY() - 10.0f, 28.0f, 20.0f };
        at.loudness = wellBox ({ geo::kMatchX, geo::kSmallY }, false);
        at.loudnessName = captionBox ({ geo::kMatchX, geo::kSmallY }, false);
        at.match = across (geo::kMatchX, geo::kMatchY, geo::kMatchW, geo::kButtonH);
        at.mono = across (geo::kListenX, geo::kMonoY, geo::kListenW, geo::kButtonH);
        at.side = across (geo::kListenX, geo::kSideY, geo::kListenW, geo::kButtonH);
        at.listenName = captionBox ({ geo::kListenX, geo::kSmallY }, false);
        at.over = { geo::kOverX, geo::kOverY };
        at.overName = { geo::kOverX + 14.0f, geo::kOverY - 10.0f, 64.0f, 20.0f };
        at.lever = { geo::kInX, geo::kLeverY };
        at.inLamp = { geo::kInLampX, geo::kLeverY };
        at.inName = across (geo::kInX, geo::kSmallY + geo::kSmallCaptionDy, 52.0f, geo::kCaptionH);
        return at;
    }

    // Two large knobs, the fan between them; under them, on one line each, what goes with the output: things, names, words.
    PanelLayout makeSimple()
    {
        PanelLayout at;
        at.view = ViewId::Simple;
        for (auto [k, x] : std::initializer_list<std::pair<int, float>> { { kWidthKnob, 201.0f }, { kAttackKnob, 999.0f } })
        {
            auto& q = at.knobs[k];
            q.shown = true;
            q.centre = { x, 207.0f };
            q.size = 1.4f;
            q.scaleText = 21.0f;
            q.valueText = 26.0f;
            q.nameText = 28.0f;
            q.nameSpacing = 0.10f;
            q.well = across (x, 308.0f, 140.0f, 36.0f);
            q.name = across (x, 347.0f, 220.0f, 32.0f);
            q.words = across (x, 378.0f, 240.0f, 26.0f);
        }

        auto& f = at.fan;
        f.window = { 362.0f, 78.0f, 476.0f, 294.0f };
        f.face = f.window.reduced (6.0f);
        f.pivot = { 600.0f, 337.0f };
        f.inner = 1.2f * geo::kFanInner;
        f.radius = 1.2f * geo::kFanR;
        f.text = 20.0f;
        f.row = { f.face.getX() + 13.0f, 344.0f, f.face.getWidth() - 26.0f, 22.0f };
        at.correlation = { 440.0f, 385.0f, 320.0f, 12.0f };
        at.correlationSize = 1.3f;
        at.barEnds[0] = { 338.0f, 380.0f, 94.0f, 22.0f };
        at.barEnds[1] = { 768.0f, 380.0f, 94.0f, 22.0f };

        constexpr float kThings = 453.0f, kNames = 484.0f, kNamesH = 28.0f, kWords = 512.0f, kWordsH = 26.0f;      // the three lines
        constexpr float kLoudnessX = 127.0f, kMatchX = 325.0f, kOutputX = 672.0f, kOverX = 872.0f, kInX = 1073.0f;
        auto name = [&] (float x) { return across (x, kNames, 150.0f, kNamesH); };
        auto words = [&] (float x) { return across (x, kWords, 172.0f, kWordsH); };
        auto well = [&] (float x) { return across (x, kThings - 18.0f, 120.0f, 36.0f); };
        at.valueText = 24.0f;
        at.nameText = 24.0f;
        at.loudness = well (kLoudnessX);
        at.loudnessName = name (kLoudnessX);
        at.loudnessWords = words (kLoudnessX);
        at.match = across (kMatchX, 443.0f, 140.0f, 52.0f);
        at.matchWords = words (kMatchX);
        {
            auto& q = at.knobs[kOutputKnob];
            q.shown = true;
            q.centre = { 530.0f, 489.0f };
            q.size = 1.2f;
            q.scaleText = 19.0f;
            q.valueText = at.valueText;
            q.nameText = at.nameText;
            q.well = well (kOutputX);
            q.name = name (kOutputX);
            q.words = words (kOutputX);
        }
        at.over = { kOverX, kThings };
        at.overLampR = 10.0f;
        at.overName = name (kOverX);
        at.overWords = words (kOverX);
        at.lever = { kInX - 22.0f, kThings };
        at.leverSize = 1.35f;
        at.inLamp = { kInX + 22.0f, kThings };
        at.inName = name (kInX);
        at.inWords = words (kInX);
        return at;
    }
}

juce::Font nameFont (float height, float spacing) { return uiFont (height, true).withExtraKerningFactor (spacing); }

const PanelLayout& panelLayout (ViewId view)
{
    static const PanelLayout full = makeFull(), simple = makeSimple();
    return view == ViewId::Full ? full : simple;
}

juce::Rectangle<float> subtitleBox()
{
    return { subtitleX(), 20.0f, textWidth (subtitleFont(), kSubtitle) + 8.0f, 46.0f };
}

//==============================================================================
std::vector<EngraveRecord>& engraveLog()
{
    static std::vector<EngraveRecord> log;
    return log;
}

std::vector<SolidRecord>& solidsLog()
{
    static std::vector<SolidRecord> log;
    return log;
}

int getFaceplateDrawCount() noexcept { return drawCount; }

void recordText (const juce::String& text, juce::Rectangle<float> box, const juce::Font& font, juce::Justification just,
                 const juce::String& group)
{
    const float w = textWidth (font, text);
    // ink height: about the cap height plus a little of the descent (the box check uses the font's full height)
    engraveLog().push_back ({ text, box, inkRect (box, w, font.getAscent() * 0.78f + font.getDescent() * 0.3f, just), w,
                              font.getHeight(), group });
}

void engrave (juce::Graphics& g, const Palette& p, const juce::String& text, juce::Rectangle<float> box, const juce::Font& font,
              juce::Justification just, juce::Colour colour, const juce::String& group)
{
    recordText (text, box, font, just, group);
    g.setFont (font);
    g.setColour (p.engraveHi);
    g.drawText (text, box.translated (0.0f, p.engraveDy), just, false);
    g.setColour (colour);
    g.drawText (text, box, just, false);
}

//==============================================================================
float labelRadius (float a, float halfW, float halfH, float clear) noexcept
{
    return clear + halfW * std::abs (std::sin (a)) + halfH * std::abs (std::cos (a));
}

const KnobSpec& knobSpec (int knob)
{
    static const std::vector<KnobSpec> specs = []
    {
        std::vector<KnobSpec> v ((size_t) kNumKnobs);
        auto set = [&] (int k, const juce::String& id, const char* caption, Pt c, bool big, double lo, double hi, bool ratio,
                        std::vector<float> ticks, std::vector<std::pair<float, juce::String>> labels)
        {
            v[(size_t) k] = { id, caption, c, big, (float) lo, (float) hi, ratio, std::move (ticks), std::move (labels) };
        };
        auto every = [] (double lo, double hi, double step)
        {
            std::vector<float> t;
            for (int i = 0; lo + i * step < hi + 0.001; ++i)
                t.push_back ((float) (lo + i * step));
            return t;
        };
        auto number = [] (double x) { return (x > 0.0 ? "+" : "") + juce::String (juce::roundToInt (x)); };
        auto numbers = [number] (std::initializer_list<double> at)
        {
            std::vector<std::pair<float, juce::String>> l;
            for (double x : at)
                l.push_back ({ (float) x, number (x) });
            return l;
        };
        const float l0 = geo::kSidesX - geo::kPitch, r0 = geo::kCentreX - geo::kPitch, y = geo::kSmallY;
        juce::ignoreUnused (l0);
        set (kWidthKnob, pid::width, "WIDTH", { geo::kSidesX, geo::kBigY }, true, kWidthMinDb, kWidthMaxDb, false,
             every (kWidthMinDb, kWidthMaxDb, 1.0), numbers ({ -9, -6, -3, 0, 3, 6, 9 }));
        set (kSpaceKnob, pid::space, "SPACE", { geo::kSidesX, y }, false, kSpaceMinDb, kSpaceMaxDb, false,
             every (kSpaceMinDb, kSpaceMaxDb, 3.0), numbers ({ -9, 0, 9 }));
        set (kShuffleKnob, pid::shuffle, "SHUFFLE", { geo::kSidesX + geo::kPitch, y }, false, kShuffleMinHz, kShuffleMaxHz, true,
             { 200, 300, 400, 500, 700, 800, 1000 }, { { 150.0f, "150" }, { 600.0f, "600" }, { 1500.0f, "1.5k" } });
        set (kAttackKnob, pid::attack, "ATTACK", { geo::kCentreX, geo::kBigY }, true, kAttackMinDb, kAttackMaxDb, false,
             every (kAttackMinDb, kAttackMaxDb, 1.0), numbers ({ -12, -9, -6, -3, 0, 3, 6, 9, 12 }));
        set (kLengthKnob, pid::length, "LENGTH", { r0, y }, false, kLengthMinMs, kLengthMaxMs, true,
             { 15, 20, 40, 50, 70 }, { { 10.0f, "10" }, { 30.0f, "30" }, { 100.0f, "100" } });
        set (kFocusKnob, pid::focus, "FOCUS", { geo::kCentreX, y }, false, kFocusMin, kFocusMax, false,
             every (kFocusMin, kFocusMax, 25.0), { { -100.0f, "LO" }, { 0.0f, "0" }, { 100.0f, "HI" } });
        set (kDriveKnob, pid::drive, "DRIVE", { geo::kCentreX + geo::kPitch, y }, false, 0.0, kDriveMax, false,
             every (0.0, kDriveMax, 10.0), { { 0.0f, "0" }, { 50.0f, "50" }, { 100.0f, "100" } });
        set (kOutputKnob, pid::output, "OUTPUT", { geo::kOutputX, y }, false, kOutputMinDb, kOutputMaxDb, false,
             every (kOutputMinDb, kOutputMaxDb, 3.0), numbers ({ -12, 0, 12 }));
        return v;
    }();
    return specs[(size_t) juce::jlimit (0, (int) kNumKnobs - 1, knob)];
}

float knobAngle (int knob, float value) noexcept
{
    const auto& s = knobSpec (knob);
    const float p = s.ratio ? std::log (value / s.lo) / std::log (s.hi / s.lo) : (value - s.lo) / (s.hi - s.lo);
    return rad (-geo::kRotaryHalf + 2.0f * geo::kRotaryHalf * p);
}

// The numbers at both ends of a small knob's scale stand right under their marks, because the next knob's are close by, and
// all of a row on one line.
static juce::Rectangle<float> endLabel (juce::Rectangle<float> box, juce::Point<float> knob, float angle, float size) noexcept
{
    if (std::abs (angle) < rad (geo::kRotaryHalf - 1.0f))
        return box;
    return box.withCentre ({ box.getCentreX() + (angle > 0.0f ? -geo::kEndLabelIn : geo::kEndLabelIn) * size, knob.y + geo::kEndLabelDy * size });
}

juce::Rectangle<float> knobLabelBox (const KnobPlace& at, int knob, int k)
{
    const auto& s = knobSpec (knob);
    const auto& l = s.labels[(size_t) k];
    const float a = knobAngle (knob, l.first);
    const auto box = labelBox (at.centre, a, l.second, (s.scaleRadius() + (s.big ? 11.0f : 9.0f)) * at.size, at.scaleText);
    return s.big ? box : endLabel (box, at.centre, a, at.size);
}

juce::Rectangle<float> wellBox (juce::Point<float> c, bool big)
{
    const float w = big ? geo::kBigWellW : geo::kSmallWellW;
    return { c.x - 0.5f * w, c.y + (big ? geo::kBigWellDy : geo::kSmallWellDy), w, geo::kWellH };
}

juce::Rectangle<float> captionBox (juce::Point<float> c, bool big)
{
    return { c.x - (big ? 75.0f : 62.0f), c.y + (big ? geo::kBigCaptionDy : geo::kSmallCaptionDy), big ? 150.0f : 124.0f, geo::kCaptionH };
}

juce::Point<float> lowMonoCentre() { return { geo::kSidesX - geo::kPitch, geo::kSmallY }; }

float lowMonoAngleDeg (int position) noexcept
{
    return -geo::kRotaryHalf + 2.0f * geo::kRotaryHalf * (float) position / (float) (kNumLowMono - 1);
}

juce::String lowMonoLabel (int k)
{
    const int at = kLowMonoLabelAt[k];
    return at == 0 ? juce::String ("OFF") : juce::String (juce::roundToInt (kLowMonoHz[at]));
}

juce::Rectangle<float> lowMonoLabelBox (int k)
{
    const float a = rad (lowMonoAngleDeg (kLowMonoLabelAt[k]));
    return endLabel (labelBox (lowMonoCentre(), a, lowMonoLabel (k), geo::kDotR + 7.0f), lowMonoCentre(), a, 1.0f);
}

//==============================================================================
void drawScrew (juce::Graphics& g, const Palette& p, juce::Point<float> c, float r, float slotDeg)
{
    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.fillEllipse (circle ({ c.x, c.y + 1.0f }, r));
    g.setGradientFill (juce::ColourGradient (p.screwHi, c.x - r * 0.5f, c.y - r * 0.7f, p.screwLo, c.x + r * 0.5f, c.y + r, true));
    g.fillEllipse (circle (c, r));
    g.setColour (p.screwSlot.withAlpha (0.55f));
    g.drawEllipse (circle (c, r), 0.8f);
    const float a = rad (slotDeg), dx = std::cos (a) * r * 0.82f, dy = std::sin (a) * r * 0.82f;
    g.setColour (p.screwSlot);
    g.drawLine (c.x - dx, c.y - dy, c.x + dx, c.y + dy, r * 0.30f);
}

void drawLamp (juce::Graphics& g, const Palette& p, juce::Point<float> c, float r, float brightness, juce::Colour on)
{
    const float b = juce::jlimit (0.0f, 1.0f, brightness);
    if (b > 0.01f)
    {
        const float gr = r * 2.3f;
        g.setGradientFill (juce::ColourGradient (on.withAlpha (0.45f * b), c.x, c.y, on.withAlpha (0.0f), c.x + gr, c.y, true));
        g.fillEllipse (circle (c, gr));
    }
    g.setColour (p.screwLo);
    g.fillEllipse (circle (c, r + 2.0f));
    g.setColour (p.screwSlot.withAlpha (0.6f));
    g.drawEllipse (circle (c, r + 2.0f), 0.8f);
    const auto lens = p.lampOff.interpolatedWith (on, b);
    g.setGradientFill (juce::ColourGradient (lens.brighter (0.25f + 0.35f * b), c.x - r * 0.3f, c.y - r * 0.4f,
                                             lens.darker (0.25f), c.x + r * 0.6f, c.y + r, true));
    g.fillEllipse (circle (c, r));
    g.setColour (juce::Colours::white.withAlpha (0.35f + 0.3f * b));
    g.fillEllipse (c.x - r * 0.55f, c.y - r * 0.62f, r * 0.55f, r * 0.4f);
}

void drawCap (juce::Graphics& g, const Palette& p, juce::Point<float> c, float R, float angle)
{
    // shadow: soft discs, no blur
    for (int k = 0; k < 3; ++k)
    {
        g.setColour (juce::Colours::black.withAlpha (p.light ? 0.07f : 0.20f));
        g.fillEllipse (circle ({ c.x, c.y + (0.05f + 0.04f * (float) k) * R }, R + 2.0f - (float) k));
    }
    // a thin metal rim
    g.setGradientFill (juce::ColourGradient (p.rimHi, c.x - 0.6f * R, c.y - 0.8f * R, p.rimLo, c.x + 0.6f * R, c.y + 0.9f * R, false));
    g.fillEllipse (circle (c, R));
    // the skirt, then the flat top: lacquer, lit from the upper left
    const float rs = R - juce::jmax (1.6f, 0.045f * R);
    g.setGradientFill (juce::ColourGradient (p.capHi, c.x - 0.5f * R, c.y - 0.7f * R, p.capLo, c.x + 0.5f * R, c.y + 0.9f * R, false));
    g.fillEllipse (circle (c, rs));
    const float rt = 0.80f * R;
    g.setGradientFill (juce::ColourGradient (p.capHi, c.x - 0.35f * rt, c.y - 0.6f * rt, p.cap, c.x + 0.35f * rt, c.y + 0.7f * rt, true));
    g.fillEllipse (circle (c, rt));
    g.setColour (p.capEdge);
    g.drawEllipse (circle (c, rt), 0.9f);
    // gloss
    {
        const juce::Graphics::ScopedSaveState save (g);
        juce::Path top;
        top.addEllipse (circle (c, rt - 0.5f));
        g.reduceClipRegion (top);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (p.gloss), c.x, c.y - rt, juce::Colours::white.withAlpha (0.0f),
                                                 c.x, c.y + 0.05f * rt, false));
        g.fillEllipse (c.x - 0.95f * rt, c.y - 1.25f * rt, 1.9f * rt, 1.35f * rt);
    }
    // pointer: an inlay from near the middle to the skirt
    const auto turn = juce::AffineTransform::rotation (angle).translated (c.x, c.y);
    juce::Path pointer;
    const float w = juce::jmax (3.4f, 0.095f * R);
    pointer.addRoundedRectangle (-0.5f * w, -0.93f * R, w, 0.56f * R, 0.45f * w);
    g.setColour (p.pointerEdge);
    g.strokePath (pointer, juce::PathStrokeType (1.4f), turn);
    g.setColour (p.pointer);
    g.fillPath (pointer, turn);
}

void drawLever (juce::Graphics& g, const Palette& p, juce::Point<float> c, bool up)
{
    juce::Path nut;
    for (int k = 0; k < 6; ++k)
    {
        const auto pt = polar (c, 11.0f, rad (30.0f + 60.0f * (float) k));
        if (k == 0) nut.startNewSubPath (pt);
        else        nut.lineTo (pt);
    }
    nut.closeSubPath();
    g.setColour (juce::Colours::black.withAlpha (0.22f));
    g.fillPath (nut, juce::AffineTransform::translation (0.0f, 1.5f));
    g.setGradientFill (juce::ColourGradient (p.screwHi, c.x, c.y - 11.0f, p.screwLo, c.x, c.y + 11.0f, false));
    g.fillPath (nut);
    g.setColour (p.screwSlot.withAlpha (0.6f));
    g.strokePath (nut, juce::PathStrokeType (0.8f));

    const float dir = up ? -1.0f : 1.0f;
    juce::Path lever;
    lever.startNewSubPath (c.x - 3.5f, c.y);
    lever.lineTo (c.x - 5.0f, c.y + dir * 20.0f);
    lever.quadraticTo (c.x, c.y + dir * 24.0f, c.x + 5.0f, c.y + dir * 20.0f);
    lever.lineTo (c.x + 3.5f, c.y);
    lever.closeSubPath();
    g.setColour (juce::Colours::black.withAlpha (0.22f));
    g.fillPath (lever, juce::AffineTransform::translation (1.5f, 2.0f));
    g.setGradientFill (juce::ColourGradient (p.screwHi, c.x - 5.0f, c.y, p.screwLo, c.x + 5.0f, c.y, false));
    g.fillPath (lever);
    g.setColour (p.screwSlot.withAlpha (0.6f));
    g.strokePath (lever, juce::PathStrokeType (0.8f));
    g.setColour (p.screwLo);
    g.fillEllipse (circle (c, 4.0f));
}

juce::Path blossomPath (juce::Point<float> c, float radius, float rotation)
{
    juce::Path all;
    for (int k = 0; k < 5; ++k)
    {
        juce::Path petal;
        const float w = radius * 0.46f;
        petal.startNewSubPath (0.0f, 0.0f);
        petal.quadraticTo (-w, -radius * 0.45f, -radius * 0.16f, -radius);
        petal.lineTo (0.0f, -radius * 0.84f);
        petal.lineTo (radius * 0.16f, -radius);
        petal.quadraticTo (w, -radius * 0.45f, 0.0f, 0.0f);
        petal.closeSubPath();
        all.addPath (petal, juce::AffineTransform::rotation (rotation + (float) k * 2.0f * kPiF / 5.0f).translated (c.x, c.y));
    }
    return all;
}

//==============================================================================
void drawFanLeaf (juce::Graphics& g, const Palette& p, juce::Point<float> c, float inner, float outer, float half)
{
    const auto leaf = sector (c, inner, outer, half);
    // paper: one even colour that gets deeper towards the rim, with the folds as fine lines
    juce::ColourGradient paper (p.leafIn, c.x, c.y, p.leafOut, c.x, c.y - outer, true);
    paper.addColour (juce::jlimit (0.01, 0.99, (double) (inner / outer)), p.leafIn);
    g.setGradientFill (paper);
    g.fillPath (leaf);
    {
        const juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (leaf);
        // blossoms (or, in the dark theme, flecks of gold) on the paper: they fold away with it
        struct At { float across, out, size, turn; };
        for (const auto& b : { At { -0.78f, 0.80f, 0.115f, 0.3f }, At { -0.62f, 0.62f, 0.070f, 1.1f }, At { -0.47f, 0.90f, 0.085f, 0.8f },
                               At { -0.24f, 0.70f, 0.100f, 0.0f }, At { 0.16f, 0.89f, 0.080f, 0.5f }, At { 0.37f, 0.66f, 0.110f, 0.9f },
                               At { 0.56f, 0.86f, 0.095f, 0.2f }, At { 0.84f, 0.72f, 0.085f, 0.7f } })
        {
            const auto at = polar (c, outer * b.out, half * b.across);
            const float squeeze = juce::jlimit (0.08f, 1.0f, half / rad (30.0f)), size = outer * b.size;
            const auto shape = blossomPath ({ 0.0f, 0.0f }, size, b.turn);
            const auto fold = juce::AffineTransform::scale (squeeze, 1.0f).rotated (half * b.across).translated (at.x, at.y);
            g.setColour (p.leafMark);
            g.fillPath (shape, fold);
            g.setColour (p.leafMarkEye);
            juce::Path eye;
            eye.addEllipse (circle ({ 0.0f, 0.0f }, 0.16f * size));
            g.fillPath (eye, fold);
        }
        g.setColour (p.leafFold);
        for (int k = 1; k < kFolds; ++k)
        {
            const float a = half * (2.0f * (float) k / (float) kFolds - 1.0f);
            const auto a0 = polar (c, inner, a), a1 = polar (c, outer, a);
            g.drawLine (a0.x, a0.y, a1.x, a1.y, 0.9f);
        }
    }
    g.setColour (p.leafRim);
    g.strokePath (leaf, juce::PathStrokeType (1.4f));
}

void drawFanSticks (juce::Graphics& g, const Palette& p, juce::Point<float> c, float inner, float outer, float half)
{
    auto stick = [&] (float angle, float from, float to, float w0, float w1, juce::Colour colour)
    {
        juce::Path s;
        s.startNewSubPath (-0.5f * w0, -from);
        s.lineTo (-0.5f * w1, -to);
        s.lineTo (0.5f * w1, -to);
        s.lineTo (0.5f * w0, -from);
        s.closeSubPath();
        g.setColour (colour);
        g.fillPath (s, juce::AffineTransform::rotation (angle).translated (c.x, c.y));
    };
    for (int k = 1; k < kFolds; ++k)
        stick (half * (2.0f * (float) k / (float) kFolds - 1.0f), 4.0f, inner + 1.0f, 1.0f, 2.2f, p.stick);
    for (float side : { -1.0f, 1.0f })                 // the two outer sticks go all the way
        stick (side * half, -9.0f, outer, 2.6f, 4.2f, p.guard);
    drawScrew (g, p, c, 6.0f, 0.0f);
}

//==============================================================================
void drawFaceplate (juce::Graphics& g, const Palette& p, const PanelLayout& at)
{
    ++drawCount;
    engraveLog().clear();
    solidsLog().clear();
    const float W = (float) geo::kWidth, H = geo::kHintTop;
    const auto shade = juce::Colours::black.withAlpha (p.light ? 0.18f : 0.60f);
    const auto shine = juce::Colours::white.withAlpha (p.light ? 0.70f : 0.08f);

    // ---- plate: paper with its fibres (light), lacquer sprinkled with gold (dark)
    g.setGradientFill (juce::ColourGradient (p.plateTop, 0.0f, 0.0f, p.plateBottom, 0.0f, H, false));
    g.fillRect (0.0f, 0.0f, W, H);
    {
        juce::Random rng (0x7365);      // the same every time
        for (int k = 0; k < (p.light ? 520 : 1500); ++k)
        {
            const float x = geo::kEar + rng.nextFloat() * (W - 2.0f * geo::kEar), y = rng.nextFloat() * H;
            if (p.light)
            {
                const float a = rng.nextFloat() * kPiF, len = 6.0f + 18.0f * rng.nextFloat(), bend = 4.0f * (rng.nextFloat() - 0.5f);
                juce::Path fibre;
                fibre.startNewSubPath (x, y);
                fibre.quadraticTo (x + 0.5f * len * std::cos (a) - bend * std::sin (a), y + 0.5f * len * std::sin (a) + bend * std::cos (a),
                                   x + len * std::cos (a), y + len * std::sin (a));
                g.setColour ((rng.nextFloat() < 0.6f ? juce::Colours::white : p.leafOut).withAlpha (0.20f + 0.25f * rng.nextFloat()));
                g.strokePath (fibre, juce::PathStrokeType (0.7f));
            }
            else
            {
                const float r = 0.3f + 0.6f * rng.nextFloat();
                g.setColour (p.rimHi.withAlpha (0.05f + 0.20f * rng.nextFloat() * rng.nextFloat()));
                g.fillEllipse (circle ({ x, y }, r));
            }
        }
    }
    g.setColour (shine);
    g.fillRect (0.0f, 0.0f, W, 1.0f);
    g.setColour (shade);
    g.fillRect (0.0f, H - 1.0f, W, 1.0f);

    // ---- rack ears with their slots
    for (float x : { 0.0f, W - geo::kEar })
    {
        g.setColour (p.ear);
        g.fillRect (x, 0.0f, geo::kEar, H);
        const float edge = x == 0.0f ? geo::kEar : x;
        g.setColour (shade);
        g.fillRect (edge - 0.5f, 0.0f, 1.0f, H);
        g.setColour (shine);
        g.fillRect (edge + (x == 0.0f ? 0.5f : -1.5f), 0.0f, 1.0f, H);
        for (float cy : { 64.0f, 498.0f })
        {
            const Rect hole (x + geo::kEar * 0.5f - 7.0f, cy - 12.0f, 14.0f, 24.0f);
            g.setColour (shine);
            g.fillEllipse (hole.translated (0.0f, 1.0f));
            g.setColour (juce::Colour (p.light ? 0xff3a2a30 : 0xff000000));
            g.fillEllipse (hole);
        }
    }

    // ---- grooves: beside the window, and between the large knobs and the small ones
    auto groove = [&] (float x, float y, float w, float h)
    {
        g.setColour (shade);
        g.fillRect (x, y, w, h);
        g.setColour (shine);
        g.fillRect (w > h ? x : x + 1.0f, w > h ? y + 1.0f : y, w, h);
    };
    if (at.simple())
    {
        groove (68.0f, 411.5f, 1064.0f, 1.0f);
    }
    else
    {
        for (float x : { geo::kGrooveL, geo::kGrooveR })
            groove (x - 0.5f, geo::kGrooveTop, 1.0f, geo::kGrooveBottom - geo::kGrooveTop);
        for (float x : { geo::kSidesX, geo::kCentreX })
            groove (x - 150.0f, geo::kGrooveY - 0.5f, 300.0f, 1.0f);
    }

    // ---- screws
    const Pt screws[4] = { { 54.0f, 20.0f }, { W - 54.0f, 20.0f }, { 54.0f, H - 14.0f }, { W - 54.0f, H - 14.0f } };
    const float slots[4] = { 20.0f, -35.0f, 70.0f, 10.0f };
    for (int k = 0; k < 4; ++k)
    {
        drawScrew (g, p, screws[k], 7.0f, slots[k]);
        solid (circle (screws[k], 7.0f), true, "screw");
    }

    // ---- name plate: a small fan, the name
    {
        const Pt c { 98.0f, 58.0f };
        drawFanLeaf (g, p, c, 15.0f, 32.0f, rad (52.0f));
        drawFanSticks (g, p, c, 15.0f, 32.0f, rad (52.0f));
        engrave (g, p, kTitle, { kTitleX, 14.0f, textWidth (titleFont(), kTitle) + 8.0f, 52.0f }, titleFont(), J::centredLeft, p.ink, "title");
        engrave (g, p, kSubtitle, subtitleBox(), subtitleFont(), J::centredLeft, p.inkDim, "title");
    }

    // ---- section titles
    if (! at.simple())
    {
        const auto f = uiFont (22.0f, true).withExtraKerningFactor (0.12f);
        engrave (g, p, "SIDES", { geo::kLeft, geo::kTitleY, textWidth (f, "SIDES") + 6.0f, geo::kTitleH }, f, J::centredLeft, p.ink, "section");
        const float w = textWidth (f, "CENTER") + 6.0f;
        engrave (g, p, "CENTER", { geo::kRight - w, geo::kTitleY, w, geo::kTitleH }, f, J::centredRight, p.ink, "section");
    }

    auto words = [&] (const juce::String& text, const Rect& box, float height = kWordsText)
    {
        if (! box.isEmpty())
            engrave (g, p, text, box, uiFont (height), J::centred, p.inkDim, "words");
    };

    // ---- knobs: scale, name (the caps and the value wells are moving parts)
    for (int k = 0; k < kNumKnobs; ++k)
    {
        const auto& s = knobSpec (k);
        const auto& q = at.knobs[k];
        if (! q.shown)
            continue;
        const float r0 = s.scaleRadius() * q.size;
        for (float v : s.ticks)
            tick (g, p, q.centre, r0, r0 + (s.big ? 5.0f : 4.0f) * q.size, knobAngle (k, v), 1.2f * q.size, p.inkDim);
        for (int i = 0; i < (int) s.labels.size(); ++i)
        {
            tick (g, p, q.centre, r0, r0 + (s.big ? 9.0f : 7.0f) * q.size, knobAngle (k, s.labels[(size_t) i].first), 1.8f * q.size, p.ink);
            engrave (g, p, s.labels[(size_t) i].second, knobLabelBox (q, k, i), scaleFont (q.scaleText), J::centred, p.ink, "scale");
        }
        engrave (g, p, s.caption, q.name, nameFont (q.nameText, q.nameSpacing), J::centred, p.ink, "caption");
        words (knobWords (k), q.words, s.big ? kBigWordsText : kWordsText);
        solid (circle (q.centre, s.radius() * q.size), true, "cap");
        solid (q.well, false, "well");
    }
    {   // the ring around ATTACK at rest
        const auto& q = at.knobs[kAttackKnob];
        const float r = geo::kRingR * q.size;
        juce::Path ring;
        ring.addCentredArc (q.centre.x, q.centre.y, r, r, 0.0f, rad (-geo::kRotaryHalf), rad (geo::kRotaryHalf), true);
        g.setColour (p.ringOff);
        g.strokePath (ring, juce::PathStrokeType (geo::kRingW * q.size));
    }
    if (const auto& q = at.knobs[kNumKnobs]; q.shown)
    {
        for (int i = 0; i < 3; ++i)
            engrave (g, p, lowMonoLabel (i), lowMonoLabelBox (i), scaleFont(), J::centred, p.ink, "scale");
        engrave (g, p, "LOW MONO", q.name, nameFont (q.nameText), J::centred, p.ink, "caption");
        solid (circle (q.centre, geo::kSmallR), true, "cap");
        solid (q.well, false, "well");
    }

    // ---- the fan's window: glass, the directions
    {
        const auto window = at.fan.window, face = at.fan.face;
        const auto c = at.fan.pivot;
        const float R = at.fan.radius;
        g.setColour (shine);
        g.fillRoundedRectangle (window.translated (0.0f, 1.0f), 8.0f);
        g.setColour (p.bezel);
        g.fillRoundedRectangle (window, 8.0f);
        g.setGradientFill (juce::ColourGradient (p.glassHi, c.x, c.y - 0.6f * R, p.glassLo, face.getX(), face.getBottom(), true));
        g.fillRoundedRectangle (face, 5.0f);
        solid (window, false, "window");
        g.setColour (p.glassLine);
        for (float r : { 0.5f, 1.0f })
        {
            juce::Path arc;
            arc.addCentredArc (c.x, c.y, r * R, r * R, 0.0f, rad (-90.0f), rad (90.0f), true);
            g.strokePath (arc, juce::PathStrokeType (r == 1.0f ? 1.2f : 0.8f));
        }
        const auto f = uiFont (at.fan.text, true);
        const float size = at.fan.text / kGlassText;
        struct D { float deg; const char* name; };
        for (const auto& d : { D { -45.0f, "L" }, D { 0.0f, "C" }, D { 45.0f, "R" } })
        {
            const float a = rad (d.deg);
            const auto a0 = polar (c, 0.12f * R, a), a1 = polar (c, R + 4.0f, a);
            g.setColour (p.glassLine);
            g.drawLine (a0.x, a0.y, a1.x, a1.y, 1.0f);
            const Rect box = Rect (18.0f * size, 20.0f * size).withCentre (polar (c, R + 16.0f * size, a));
            recordText (d.name, box, f, J::centred, "fan");
            g.setFont (f);
            g.setColour (p.glassText);
            g.drawText (d.name, box, J::centred, false);
        }
        g.setColour (p.glassLine);
        g.drawLine (c.x - R, c.y, c.x + R, c.y, 1.0f);
    }

    // ---- correlation: the part under 0 is where the sides would cancel in mono
    {
        const auto r = at.correlation;
        g.setColour (shine);
        g.fillRoundedRectangle (r.translated (0.0f, 1.0f), 4.0f);
        g.setColour (p.bar0);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (p.barRed);
        g.fillRoundedRectangle (r.reduced (1.5f).withRight (r.getCentreX()), 2.5f);
        solid (r, false, "correlation");
        const auto f = at.simple() ? uiFont (kWordsText) : scaleFont();
        engrave (g, p, at.simple() ? ko (u8"모노 주의") : "-1", at.barEnds[0], f, J::centredRight, at.simple() ? p.inkDim : p.ink, "scale");
        engrave (g, p, at.simple() ? ko (u8"모노 안전") : "+1", at.barEnds[1], f, J::centredLeft, at.simple() ? p.inkDim : p.ink, "scale");
    }

    // ---- LISTEN, LOUDNESS, OVER, IN
    {
        const auto f = nameFont (at.nameText);
        if (! at.listenName.isEmpty())
            engrave (g, p, "LISTEN", at.listenName, f, J::centred, p.ink, "caption");
        engrave (g, p, "LOUDNESS", at.loudnessName, f, J::centred, p.ink, "caption");
        solid (at.loudness, false, "well");
        engrave (g, p, "OVER", at.overName, f, at.simple() ? J::centred : J::centredLeft, p.ink, "lamp");
        solid (circle (at.over, at.overLampR + 2.0f), true, "lamp");
        engrave (g, p, "IN", at.inName, f, J::centred, p.ink, "caption");
        const float s = at.leverSize;
        solid (Rect (2.0f * geo::kLeverHalfW * s, 2.0f * geo::kLeverHalfH * s).withCentre (at.lever), false, "lever");
        solid (circle (at.inLamp, geo::kLampR * s + 2.0f), true, "lamp");
        words (ko (u8"원음보다 커진 양"), at.loudnessWords);
        words (ko (u8"원음과 크기 맞추기"), at.matchWords);
        words (ko (u8"넘치면 켜짐"), at.overWords);
        words (ko (u8"끄면 원음 그대로"), at.inWords);
    }

    // ---- hint bar
    g.setColour (p.bar);
    g.fillRect (0.0f, geo::kHintTop, W, (float) geo::kHeight - geo::kHintTop);
    g.setColour (shade);
    g.fillRect (0.0f, geo::kHintTop, W, 1.0f);
}

} // namespace sensu
