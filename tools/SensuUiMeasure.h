// Measures the window as it is seen: every text that is really drawn (its size, its place, its contrast against what is
// behind it in the picture), and the contrast between two places of the picture. Used by SensuUiShot.
// Contrast is that of the web's accessibility rules (WCAG 2): 1 = the same, 21 = black on white.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <vector>

namespace measure
{

inline float luminance (juce::Colour c)
{
    auto linear = [] (float v) { return v <= 0.04045f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * linear (c.getFloatRed()) + 0.7152f * linear (c.getFloatGreen()) + 0.0722f * linear (c.getFloatBlue());
}

inline float contrast (juce::Colour a, juce::Colour b)
{
    const float x = luminance (a), y = luminance (b);
    return (juce::jmax (x, y) + 0.05f) / (juce::jmin (x, y) + 0.05f);
}

struct Text
{
    juce::String text;
    juce::Rectangle<float> ink;           // where its glyphs are, in the window's pixels at 100 %
    float height = 0.0f, em = 0.0f;       // of the font at 100 %: as juce::Font counts (ascent + descent), and as a web page does
    bool bold = false;
    float contrast = 0.0f;                // the lowest over the text (all but the lowest twentieth of its pixels)
    juce::Component* owner = nullptr;     // nullptr: engraved on the panel
};

struct Run
{
    juce::Font font { juce::FontOptions() };
    std::vector<juce::uint16> glyphs;
    std::vector<juce::Point<float>> positions;
    juce::AffineTransform transform, context;      // the text's own and the context's (after it, to the picture's pixels)
    juce::AffineTransform whole() const { return transform.followedBy (context); }
    juce::Component* owner = nullptr;
};

/** Draws into a picture, notes every run of glyphs and leaves the glyphs out if asked to. */
class Recorder : public juce::LowLevelGraphicsSoftwareRenderer
{
public:
    Recorder (const juce::Image& image, std::vector<Run>* runs, bool withText)
        : juce::LowLevelGraphicsSoftwareRenderer (image), log (runs), draws (withText) {}

    void setOrigin (juce::Point<int> o) override
    {
        now = juce::AffineTransform::translation (o.toFloat()).followedBy (now);
        juce::LowLevelGraphicsSoftwareRenderer::setOrigin (o);
    }
    void addTransform (const juce::AffineTransform& t) override
    {
        now = t.followedBy (now);
        juce::LowLevelGraphicsSoftwareRenderer::addTransform (t);
    }
    void saveState() override             { stack.push_back (now); juce::LowLevelGraphicsSoftwareRenderer::saveState(); }
    void restoreState() override          { pop(); juce::LowLevelGraphicsSoftwareRenderer::restoreState(); }
    void beginTransparencyLayer (float o) override { stack.push_back (now); juce::LowLevelGraphicsSoftwareRenderer::beginTransparencyLayer (o); }
    void endTransparencyLayer() override  { pop(); juce::LowLevelGraphicsSoftwareRenderer::endTransparencyLayer(); }

    void drawGlyphs (juce::Span<const juce::uint16> glyphs, juce::Span<const juce::Point<float>> positions, const juce::AffineTransform& t) override
    {
        if (log != nullptr && glyphs.size() > 0)
            log->push_back ({ getFont(), { glyphs.begin(), glyphs.end() }, { positions.begin(), positions.end() }, t, now, owner });
        if (draws)
            juce::LowLevelGraphicsSoftwareRenderer::drawGlyphs (glyphs, positions, t);
    }

    juce::Component* owner = nullptr;

private:
    void pop() { now = stack.back(); stack.pop_back(); }
    std::vector<Run>* log = nullptr;
    bool draws = true;
    juce::AffineTransform now;
    std::vector<juce::AffineTransform> stack;
};

/** The characters of a run (Latin, Hangul and the signs the window uses; anything else becomes a question mark). */
inline juce::String textOf (const Run& run)
{
    static std::map<juce::String, std::map<juce::uint16, juce::juce_wchar>> maps;
    const auto face = run.font.getTypefacePtr();
    auto& map = maps[face->getName() + face->getStyle()];
    if (map.empty())
    {
        auto add = [&] (juce::juce_wchar from, juce::juce_wchar to)
        {
            for (auto c = from; c <= to; ++c)
                if (const auto g = face->getNominalGlyphForCodepoint (c))
                    map.emplace ((juce::uint16) *g, c);
        };
        add (0x20, 0x7e);
        add (0xa0, 0xff);
        add (0x2010, 0x2026);
        add (0xac00, 0xd7a3);
    }
    juce::String s;
    for (auto g : run.glyphs)
    {
        const auto at = map.find (g);
        s << juce::String::charToString (at != map.end() ? at->second : (juce::juce_wchar) '?');
    }
    return s.trim();
}

struct Picture
{
    juce::Image image, background;        // as it is seen; and without any text
    float scale = 1.0f;
    std::vector<Text> texts;

    /** The colour at a place (window pixels at 100 %): the mean of 3 x 3 pixels of the picture. */
    juce::Colour at (juce::Point<float> p) const
    {
        const auto c = (p * scale).roundToInt();
        float r = 0.0f, g = 0.0f, b = 0.0f;
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
            {
                const auto q = image.getPixelAt (c.x + x, c.y + y);
                r += q.getFloatRed() / 9.0f;
                g += q.getFloatGreen() / 9.0f;
                b += q.getFloatBlue() / 9.0f;
            }
        return juce::Colour::fromFloatRGBA (r, g, b, 1.0f);
    }
    float between (juce::Point<float> a, juce::Point<float> b) const { return contrast (at (a), at (b)); }
};

/** Draws a window: its panel, then the parts that lie on it. contrasts = false: only the places of the texts (fast). */
inline Picture look (const std::function<void (juce::Graphics&)>& panel, juce::Component& window, float scale, bool contrasts = true)
{
    Picture p;
    p.scale = scale;
    std::vector<Run> runs;
    auto draw = [&] (std::vector<Run>* log, bool withText)
    {
        juce::Image image (juce::SoftwareImageType().create (juce::Image::RGB, juce::roundToInt ((float) window.getWidth() * scale),
                                                             juce::roundToInt ((float) window.getHeight() * scale), true));
        {
            Recorder context (image, log, withText);
            juce::Graphics g (context);
            g.addTransform (juce::AffineTransform::scale (scale));
            panel (g);
            for (auto* c : window.getChildren())
            {
                if (! c->isVisible())
                    continue;
                const juce::Graphics::ScopedSaveState state (g);
                context.owner = c;
                g.setOrigin (c->getPosition());
                if (g.reduceClipRegion (c->getLocalBounds()))
                    c->paintEntireComponent (g, false);
            }
        }
        return image;
    };
    p.image = draw (&runs, true);
    if (contrasts)
        p.background = draw (nullptr, false);

    for (size_t i = 0; i < runs.size(); ++i)
    {
        const auto& run = runs[i];
        const auto start = run.positions.front().transformedBy (run.whole()), end = run.positions.back().transformedBy (run.whole());
        const float h = run.font.getHeight() * std::sqrt (std::abs (run.whole().getDeterminant()));
        // an engraved text is drawn twice: first its lit edge, a fraction of a pixel away
        if (i + 1 < runs.size() && runs[i + 1].glyphs == run.glyphs && runs[i + 1].owner == run.owner
            && runs[i + 1].positions.front().transformedBy (runs[i + 1].whole()).getDistanceFrom (start) < 2.0f * scale)
            continue;
        Text t;
        t.text = textOf (run);
        if (t.text.isEmpty())
            continue;
        t.height = h / scale;
        t.em = t.height * run.font.getHeightInPoints() / run.font.getHeight();
        t.bold = run.font.isBold();
        t.owner = run.owner;

        // which pixels are the glyphs': drawn alone in the same way, white on black. The renderer puts a line of text on whole
        // pixels, and one that lies on exactly half a pixel on the even one of the two: the corner must be even as well, or the
        // glyphs here lie one pixel beside those in the picture, and what is measured is the background
        auto area = juce::Rectangle<float>::leftTopRightBottom (start.x - h, start.y - 1.3f * h, end.x + 2.0f * h, start.y + 0.6f * h).getSmallestIntegerContainer();
        area = area.withLeft (area.getX() & ~1).withTop (area.getY() & ~1);
        juce::Image mask (juce::SoftwareImageType().create (juce::Image::RGB, area.getWidth(), area.getHeight(), true));
        {
            juce::LowLevelGraphicsSoftwareRenderer m (mask);
            m.addTransform (run.context.translated (-area.getPosition().toFloat()));
            m.setFont (run.font);
            m.setFill (juce::FillType (juce::Colours::white));
            m.drawGlyphs (juce::Span<const juce::uint16> (run.glyphs.data(), run.glyphs.size()),
                          juce::Span<const juce::Point<float>> (run.positions.data(), run.positions.size()),
                          run.transform);
        }
        const juce::Image::BitmapData cover (mask, juce::Image::BitmapData::readOnly);
        juce::Rectangle<int> ink;
        for (int y = 0; y < area.getHeight(); ++y)
            for (int x = 0; x < area.getWidth(); ++x)
                if (cover.getPixelColour (x, y).getRed() > 60)
                    ink = ink.isEmpty() ? juce::Rectangle<int> (x, y, 1, 1) : ink.getUnion ({ x, y, 1, 1 });
        t.ink = (ink + area.getPosition()).toFloat() / scale;

        if (contrasts)
        {
            // the colour of the letters: thin strokes cover their pixels only in part, and it is known by how much
            auto whole = [] (float seenThere, float behind, float share) { return juce::jlimit (0.0f, 1.0f, behind + (seenThere - behind) / share); };
            std::vector<float> seen;
            for (int least : { 200, 120 })
            {
                for (int y = 0; y < area.getHeight(); ++y)
                    for (int x = 0; x < area.getWidth(); ++x)
                        if (const int c = cover.getPixelColour (x, y).getRed(); c >= least)
                        {
                            const auto a = p.image.getPixelAt (area.getX() + x, area.getY() + y), b = p.background.getPixelAt (area.getX() + x, area.getY() + y);
                            const float share = (float) c / 255.0f;
                            seen.push_back (contrast (juce::Colour::fromFloatRGBA (whole (a.getFloatRed(), b.getFloatRed(), share), whole (a.getFloatGreen(), b.getFloatGreen(), share),
                                                                                   whole (a.getFloatBlue(), b.getFloatBlue(), share), 1.0f), b));
                        }
                if (seen.size() >= 12)
                    break;
            }
            std::sort (seen.begin(), seen.end());
            t.contrast = seen.empty() ? 1.0f : seen[seen.size() / 20];
        }
        p.texts.push_back (t);
    }
    return p;
}

} // namespace measure
