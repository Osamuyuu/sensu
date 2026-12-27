#pragma once

#include <optional>

#include <juce_gui_basics/juce_gui_basics.h>

namespace sensu
{

enum class ThemeId { Sakura = 0, Dark = 1 };
/** What the window shows: only what is needed, large, with a few words about each control, or everything. */
enum class ViewId { Simple = 0, Full = 1 };

/** Every colour the editor draws with; one instance per theme. */
struct Palette
{
    bool light = true;

    juce::Colour plateTop, plateBottom, ear;                 // the front panel and its rack ears
    juce::Colour ink, inkDim;                                // engraved lettering
    juce::Colour engraveHi;                                  // the lettering's second edge (engraveDy below / above)
    float engraveDy = 0.8f;
    juce::Colour rimHi, rimLo;                               // the metal rim of the caps
    juce::Colour capHi, cap, capLo, capEdge, pointer, pointerEdge;   // lacquered knob caps
    float gloss = 0.3f;
    juce::Colour lampOff, lampOn, lampRedOn, bezel;
    juce::Colour bar0, barRed, barMark;                      // the correlation: the bar, its part under 0, the marker
    juce::Colour detentOn;                                   // the lit dot of LOW MONO
    juce::Colour ringOff, ringOn;                            // the ring around ATTACK
    juce::Colour glassHi, glassLo, glassLine, glassText;     // the window
    juce::Colour leafIn, leafOut, leafFold, leafRim, leafMark, leafMarkEye, stick, guard;   // the fan
    juce::Colour dots;                                       // the sound in it
    juce::Colour wellBg, wellText, wellLine;                 // value wells, buttons
    juce::Colour screwHi, screwLo, screwSlot;
    juce::Colour bar, barText;                               // hint bar
    juce::Colour buttonOn, buttonOnText, buttonOnLine;
    juce::Colour alarm, alarmText;                           // LISTEN is on (Simple), OVER is lit
    juce::Colour popupBg, popupText, popupHeader, popupHighlight, popupHighlightText, editorBg, accent;
};

const Palette& paletteFor (ThemeId) noexcept;
const char* themeName (ThemeId) noexcept;

/** The theme in effect for every Sensu editor in this process (message thread). */
ThemeId currentTheme() noexcept;
const Palette& pal() noexcept;

const char* viewName (ViewId) noexcept;
/** The view of every Sensu window in this process (message thread). */
ViewId currentView() noexcept;

/** The UI scales offered in the settings menu. */
constexpr float kScales[] = { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };

/** The saved theme, UI scale and view, shared by all open editors through juce::SharedResourcePointer.
    Sakura at 100 %, the Simple view, unless something else was picked. Saved in %APPDATA%\Sensu\Sensu.settings
    (macOS: ~/Library/Application Support/Sensu/Sensu.settings). */
class ThemeManager : public juce::ChangeBroadcaster
{
public:
    ThemeManager();

    void setTheme (ThemeId);
    void setScale (float);                 // 0.75 .. 2
    float getScale() const noexcept { return scale; }
    void setView (ViewId);
    /** Picks up a theme, scale or view saved by another copy of the plug-in (cheap: looks at the file's time and size). */
    void syncWithFile();

    static ThemeId loadSaved();
    static float loadSavedScale();
    static ViewId loadSavedView();
    static juce::File getSettingsFile();
    static void setSettingsFileForTesting (const juce::File&);   // keeps the user's real settings untouched

private:
    /** What the settings file says; what it does not say, or what is no choice (a scale of "nan"), is left open. */
    struct Saved
    {
        std::optional<ThemeId> theme;
        std::optional<float> scale;
        std::optional<ViewId> view;
    };
    /** Read in one go; nothing at all: the file is there but cannot be read just now (locked, half written, damaged). */
    static std::optional<Saved> read();
    void save (const juce::String& key, const juce::var& value);
    void noteFile();
    float scale = 1.0f;
    juce::int64 fileTime = 0, fileSize = -1;
    JUCE_DECLARE_NON_COPYABLE (ThemeManager)
};

} // namespace sensu
