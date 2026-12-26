#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "Widgets.h"

namespace sensu
{

/** Everything inside the plug-in window, at its design size of 1200 x 600 (the editor scales this as a whole for
    the UI scale setting), in one of two views (the switch in the header; panelLayout says where things are): Simple has
    what one needs, large, with a few words about each control, Full has everything. The fixed parts of the panel are drawn once into an image; only what moves (caps, dots, the
    fan, the ring, lamps, value wells, buttons, the hint bar) is a component. */
class MainView : public juce::Component,
                 private juce::Timer,
                 private juce::ChangeListener
{
public:
    explicit MainView (SensuAudioProcessor&);
    ~MainView() override;

    void paint (juce::Graphics&) override;

    // settings menu: public so the UI test can build and answer it without opening a window
    juce::PopupMenu createSettingsMenu();
    void settingsMenuChosen (int);
    juce::String hintFor (juce::Component*) const;
    static juce::String defaultHint();
    /** What was changed in Full, cannot be seen in Simple, and has an effect now: "SPACE +3.0 dB", ... */
    juce::StringArray hiddenSettings (bool withValues = true) const;
    ViewId getShownView() const noexcept { return shownView; }
    /** The UI test drives the displays with its own clock instead of the 60 Hz timer. */
    void useManualClockForTesting() { stopTimer(); }
    void tick (double nowMs);
    void refreshButtons();
    void updateHint();

    juce::OwnedArray<Knob> knobs;                 // KnobId order
    std::unique_ptr<SteppedKnob> lowMono;
    juce::OwnedArray<ValueWell> wells;            // the knobs' (KnobId order), then LOW MONO's
    std::unique_ptr<Lever> inLever;
    Lamp overLamp { geo::kLampR };
    LitWord overWord { "OVER" };
    AttackRing attackRing;
    FanDisplay fan;
    CorrelationBar correlation;
    ReadingWell loudness;
    juce::TextButton monoButton { "MONO" }, sideButton { "SIDE" }, matchButton { "MATCH" };
    juce::TextButton aButton { "A" }, bButton { "B" }, copyButton { "Copy to B" }, undoButton { "Undo" }, redoButton { "Redo" };
    juce::TextButton simpleButton { "Simple" }, fullButton { "Full" };
    ListenMark listenMark;
    GearButton gearButton;
    juce::Label hintLabel, versionLabel;
    std::function<void (float)> onScaleChanged;

    ValueWell& lowMonoWell() { return *wells[kNumKnobs]; }
    /** Is a control without effect right now (the sides' on a mono track)? It is greyed, and its hint says why. */
    bool isIdle (const juce::Component*) const;

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void applyTheme();
    void applyView();
    void layout();
    void setListen (int);
    void match();
    void say (const juce::String&);

    SensuAudioProcessor& proc;
    juce::SharedResourcePointer<ThemeManager> theme;

    juce::Image plate;                            // the fixed parts of the panel, at the resolution it is shown in
    float plateScale = 0.0f;
    ThemeId plateTheme = ThemeId::Sakura;
    ViewId plateView = ViewId::Simple, shownView = ViewId::Simple;
    juce::StringArray listed { "-" };             // the settings Full's hint names now (at first: not written yet)

    ScopeReading reading;
    juce::uint32 lastBlocks = 0;
    double lastFreshMs = -1.0e9, lastTickMs = 0.0, overUntilMs = -1.0e9, sayUntilMs = -1.0e9;
    juce::String said;                            // the answer to a click, shown in the hint bar for a moment
    int ticks = 0;
    float lastScale = 0.0f;
};

} // namespace sensu

class SensuAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit SensuAudioProcessorEditor (SensuAudioProcessor&);
    ~SensuAudioProcessorEditor() override;

    void resized() override;
    void paint (juce::Graphics&) override;
    sensu::MainView& getView() { return view; }
    void applyScale (float scale);

private:
    juce::SharedResourcePointer<sensu::ThemeManager> theme;   // before lnf: loads the saved theme first
    sensu::SensuLookAndFeel lnf;
    sensu::MainView view;
    float scale = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SensuAudioProcessorEditor)
};
