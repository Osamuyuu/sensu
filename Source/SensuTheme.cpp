#include "SensuTheme.h"

#include <atomic>

namespace sensu
{

namespace
{
    std::atomic<int> gTheme { (int) ThemeId::Sakura };
    std::atomic<int> gView { (int) ViewId::Simple };

    juce::File& settingsFileOverride()
    {
        static juce::File f;
        return f;
    }

    juce::PropertiesFile::Options settingsOptions()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "Sensu";
        o.filenameSuffix = ".settings";
        o.folderName = "Sensu";
        o.osxLibrarySubFolder = "Application Support";
        o.storageFormat = juce::PropertiesFile::storeAsXML;
        o.millisecondsBeforeSaving = -1;   // saved explicitly
        return o;
    }

    juce::Colour c (juce::uint32 argb) { return juce::Colour (argb); }

    // White and pink paper with porcelain knobs, a blossom fan (the default).
    Palette makeSakura()
    {
        Palette p;
        p.light = true;
        p.plateTop = c (0xfffdf4f6);
        p.plateBottom = c (0xfff6dfe6);
        p.ear = c (0xffeecfd9);
        p.ink = c (0xff5a2e3f);
        p.inkDim = c (0xff74475a);
        p.engraveHi = juce::Colours::white.withAlpha (0.75f);
        p.engraveDy = 0.8f;
        p.rimHi = c (0xfff3dcae);
        p.rimLo = c (0xffa87b3e);
        p.capHi = c (0xffffffff);
        p.cap = c (0xfffbe9ee);
        p.capLo = c (0xffe2b7c4);
        p.capEdge = c (0xffd9aab9);
        p.pointer = c (0xffb32654);
        p.pointerEdge = c (0xfff7d3de);
        p.gloss = 0.65f;
        p.lampOff = c (0xff4a2430);
        p.lampOn = c (0xffff8fb0);
        p.lampRedOn = c (0xffff4452);
        p.bezel = c (0xff5b3b47);
        p.bar0 = c (0xff3d2430);
        p.barRed = c (0xffe0566c);
        p.barMark = c (0xfffff6f9);
        p.detentOn = c (0xffcf3f6c);
        p.ringOff = c (0xffecd0d9);
        p.ringOn = c (0xffc92a5e);
        p.glassHi = c (0xfffffdfd);
        p.glassLo = c (0xfffbecf1);
        p.glassLine = c (0xffe6c6d0);
        p.glassText = c (0xff74475a);
        p.leafIn = c (0xfffde9ef);
        p.leafOut = c (0xfff6bfd0);
        p.leafFold = c (0x55d98aa5);
        p.leafRim = c (0xffdf8fa9);
        p.leafMark = c (0xb3ffffff);
        p.leafMarkEye = c (0xffec85a6);
        p.stick = c (0xffc9a27a);
        p.guard = c (0xff8a5f38);
        p.dots = c (0xff0f68a6);
        p.wellBg = c (0xfffffdfb);
        p.wellText = c (0xff5a2e3f);
        p.wellLine = c (0xffd9b3bf);
        p.screwHi = c (0xfff2eeea);
        p.screwLo = c (0xffa9a39c);
        p.screwSlot = c (0xff5e5650);
        p.bar = c (0xfffbe4ec);
        p.barText = c (0xff5a3947);
        p.buttonOn = c (0xfff7b4c8);
        p.buttonOnText = c (0xff5a1f38);
        p.buttonOnLine = c (0xffb32654);
        p.alarm = c (0xffc22c4a);
        p.alarmText = juce::Colours::white;
        p.popupBg = c (0xfffff7fa);
        p.popupText = c (0xff5a3947);
        p.popupHeader = c (0xff7f5767);
        p.popupHighlight = c (0xfff9d6e2);
        p.popupHighlightText = c (0xff4a2633);
        p.editorBg = c (0xffffffff);
        p.accent = c (0xffec85a6);
        return p;
    }

    // Black lacquer sprinkled with gold, a night-blue fan.
    Palette makeDark()
    {
        Palette p;
        p.light = false;
        p.plateTop = c (0xff201e22);
        p.plateBottom = c (0xff141316);
        p.ear = c (0xff0f0e11);
        p.ink = c (0xffecd9ad);
        p.inkDim = c (0xffb3a27c);
        p.engraveHi = juce::Colours::black.withAlpha (0.6f);
        p.engraveDy = -0.8f;
        p.rimHi = c (0xffffe1a0);
        p.rimLo = c (0xff7d5a20);
        p.capHi = c (0xff57525f);
        p.cap = c (0xff2a272f);
        p.capLo = c (0xff0f0e12);
        p.capEdge = c (0xff0b0a0d);
        p.pointer = c (0xffffdf97);
        p.pointerEdge = c (0xff3a2a0c);
        p.gloss = 0.16f;
        p.lampOff = c (0xff3a2c18);
        p.lampOn = c (0xfff2b84b);
        p.lampRedOn = c (0xffff4f4f);
        p.bezel = c (0xff060608);
        p.bar0 = c (0xff060608);
        p.barRed = c (0xffb3322a);
        p.barMark = c (0xffffd98a);
        p.detentOn = c (0xfff2b84b);
        p.ringOff = c (0xff35313a);
        p.ringOn = c (0xffffc65a);
        p.glassHi = c (0xff1a1c26);
        p.glassLo = c (0xff0d0e14);
        p.glassLine = c (0xff333748);
        p.glassText = c (0xffb9bed0);
        p.leafIn = c (0xff262c49);
        p.leafOut = c (0xff39477c);
        p.leafFold = c (0x558fa0e0);
        p.leafRim = c (0xffc9a45a);
        p.leafMark = c (0x8cd9b469);
        p.leafMarkEye = c (0xfff3d695);
        p.stick = c (0xff6f5a34);
        p.guard = c (0xffc9a45a);
        p.dots = c (0xffffd98a);
        p.wellBg = c (0xff0e1014);
        p.wellText = c (0xffffd98a);
        p.wellLine = c (0xff34343f);
        p.screwHi = c (0xff9a9da4);
        p.screwLo = c (0xff4a4d54);
        p.screwSlot = c (0xff15171b);
        p.bar = c (0xff10131b);
        p.barText = c (0xffc9ced8);
        p.buttonOn = c (0xff2f6f4a);
        p.buttonOnText = juce::Colours::white;
        p.buttonOnLine = c (0xff6cc495);
        p.alarm = c (0xffb3322a);
        p.alarmText = juce::Colours::white;
        p.popupBg = c (0xff151924);
        p.popupText = c (0xffc9ced8);
        p.popupHeader = c (0xff8b93a3);
        p.popupHighlight = c (0xff2a3040);
        p.popupHighlightText = juce::Colours::white;
        p.editorBg = c (0xff151924);
        p.accent = c (0xffffc65a);
        return p;
    }
}

const Palette& paletteFor (ThemeId id) noexcept
{
    static const Palette sakura = makeSakura();
    static const Palette dark = makeDark();
    return id == ThemeId::Dark ? dark : sakura;
}

const char* themeName (ThemeId id) noexcept
{
    return id == ThemeId::Dark ? "Dark" : "Sakura";
}

ThemeId currentTheme() noexcept
{
    return gTheme.load() == (int) ThemeId::Dark ? ThemeId::Dark : ThemeId::Sakura;
}

const Palette& pal() noexcept
{
    return paletteFor (currentTheme());
}

const char* viewName (ViewId id) noexcept
{
    return id == ViewId::Full ? "Full" : "Simple";
}

ViewId currentView() noexcept
{
    return gView.load() == (int) ViewId::Full ? ViewId::Full : ViewId::Simple;
}

//==============================================================================
juce::File ThemeManager::getSettingsFile()
{
    if (settingsFileOverride() != juce::File())
        return settingsFileOverride();
    return settingsOptions().getDefaultFile();
}

void ThemeManager::setSettingsFileForTesting (const juce::File& f)
{
    settingsFileOverride() = f;
}

std::optional<ThemeManager::Saved> ThemeManager::read()
{
    const auto file = getSettingsFile();
    Saved s;
    if (! file.existsAsFile())
        return s;
    const juce::PropertiesFile props (file, settingsOptions());
    if (! props.isValidFile())
        return std::nullopt;
    for (auto t : { ThemeId::Sakura, ThemeId::Dark })
        if (props.getValue ("theme") == themeName (t))
            s.theme = t;
    for (auto v : { ViewId::Simple, ViewId::Full })
        if (props.getValue ("view") == viewName (v))
            s.view = v;
    const double saved = props.getDoubleValue ("scale", 0.0);
    for (float k : kScales)
        if (std::abs (saved - (double) k) < 0.01)         // (false for a "nan")
            s.scale = k;
    return s;
}

ThemeId ThemeManager::loadSaved()       { return read().value_or (Saved()).theme.value_or (ThemeId::Sakura); }
float ThemeManager::loadSavedScale()    { return read().value_or (Saved()).scale.value_or (1.0f); }
ViewId ThemeManager::loadSavedView()    { return read().value_or (Saved()).view.value_or (ViewId::Simple); }

ThemeManager::ThemeManager()
{
    const auto saved = read();
    const auto s = saved.value_or (Saved());
    gTheme = (int) s.theme.value_or (ThemeId::Sakura);
    gView = (int) s.view.value_or (ViewId::Simple);
    scale = s.scale.value_or (1.0f);
    noteFile();
    if (! saved.has_value())
        fileSize = -2;              // not read yet: the next look tries again (syncWithFile)
}

void ThemeManager::noteFile()
{
    const auto file = getSettingsFile();
    fileTime = file.getLastModificationTime().toMilliseconds();
    fileSize = file.existsAsFile() ? file.getSize() : -1;
}

void ThemeManager::syncWithFile()
{
    const auto file = getSettingsFile();
    const auto t = file.getLastModificationTime().toMilliseconds();
    const auto size = file.existsAsFile() ? file.getSize() : -1;
    if (t == fileTime && size == fileSize)
        return;
    // gone, locked by another program, half written, damaged: it says nothing just now. The windows stay as they are, and
    // the next look tries again. (Read once: a second reading could find it locked, and take the defaults for a choice)
    const auto read = size < 0 ? std::nullopt : ThemeManager::read();
    if (! read.has_value())
        return;
    fileTime = t;
    fileSize = size;
    const auto newTheme = read->theme.value_or (currentTheme());
    const auto newScale = read->scale.value_or (scale);
    const auto newView = read->view.value_or (currentView());
    if (newTheme != currentTheme() || std::abs (newScale - scale) > 1.0e-4f || newView != currentView())
    {
        gTheme = (int) newTheme;
        gView = (int) newView;
        scale = newScale;
        sendSynchronousChangeMessage();
    }
}

void ThemeManager::save (const juce::String& key, const juce::var& value)
{
    const auto file = getSettingsFile();
    if (! file.existsAsFile() || file.hasWriteAccess())       // (JUCE tries for half a second to replace a write-protected file)
    {
        juce::PropertiesFile props (file, settingsOptions());
        if (! file.existsAsFile() || ! props.isValidFile())   // nothing to be read in it: all three choices, as the windows show them
        {
            props.setValue ("theme", themeName (currentTheme()));
            props.setValue ("scale", (double) scale);
            props.setValue ("view", viewName (currentView()));
        }
        props.setValue (key, value);
        props.saveIfNeeded();
    }
    noteFile();
}

void ThemeManager::setScale (float s)
{
    scale = juce::jlimit (0.75f, 2.0f, s);
    save ("scale", (double) scale);
    sendSynchronousChangeMessage();
}

void ThemeManager::setView (ViewId id)
{
    gView = (int) id;
    save ("view", viewName (id));
    sendSynchronousChangeMessage();
}

void ThemeManager::setTheme (ThemeId id)
{
    gTheme = (int) id;
    save ("theme", themeName (id));
    sendSynchronousChangeMessage();
}

} // namespace sensu
