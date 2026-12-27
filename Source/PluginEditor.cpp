#include "PluginEditor.h"

#include <optional>

using namespace sensu;

namespace
{
    constexpr int kMenuThemeSakura = 1, kMenuThemeDark = 2, kMenuScaleBase = 10, kMenuVersion = 99;
    constexpr double kOverHoldMs = 1500.0;        // OVER stays lit this long after the output reached 0 dBFS
    constexpr double kStaleMs = 250.0;            // no new audio for this long: the displays go to rest ...
    constexpr double kLongestHoldMs = 2000.0;     // ... or up to this long, if it arrives in large parts
    constexpr double kSayMs = 4000.0;             // how long the answer to a click stays in the hint bar

    /** 2 -> "2", 0.05 -> "0.05", 1.5 -> "1.5" */
    juce::String num (double v)
    {
        const double r = std::round (v);
        if (std::abs (v - r) < 1.0e-9)
            return juce::String ((int) r);
        auto s = juce::String (v, 2);
        while (s.endsWithChar ('0'))
            s = s.dropLastCharacters (1);
        return s;
    }

    juce::String signedNum (double v) { return (v > 0.0 ? "+" : "") + num (v); }

    juce::Rectangle<int> box (juce::Rectangle<float> r) { return r.toNearestInt(); }

    constexpr float kHostBar = 80.0f;             // of the screen's free height: the title bar of the host's window, and its own bar
    constexpr float kSmallestScale = 0.5f;
    std::optional<juce::Rectangle<int>> testWorkArea;

    /** The largest scale at which the window fits on the screen it is on (before it is on one: the one with the mouse). */
    float largestScale (const juce::Component& window)
    {
        auto area = testWorkArea;
        if (! area.has_value())
        {
            const auto& displays = juce::Desktop::getInstance().getDisplays();
            const auto* d = window.isShowing() ? displays.getDisplayForRect (window.getScreenBounds())
                                               : displays.getDisplayForPoint (juce::Desktop::getMousePosition().toFloat());
            if (d == nullptr)
                d = displays.getPrimaryDisplay();
            if (d == nullptr)
                return kScales[std::size (kScales) - 1];
            area = d->userBounds.toNearestInt();
        }
        return juce::jmax (kSmallestScale, juce::jmin ((float) area->getWidth() / (float) geo::kWidth,
                                                       ((float) area->getHeight() - kHostBar) / (float) geo::kHeight));
    }
}

//==============================================================================
MainView::MainView (SensuAudioProcessor& p) : proc (p)
{
    addAndMakeVisible (attackRing);
    for (int k = 0; k < kNumKnobs; ++k)
        addAndMakeVisible (knobs.add (new Knob (p.apvts, k)));
    lowMono = std::make_unique<SteppedKnob> (p.apvts);
    for (int k = 0; k < kNumKnobs; ++k)
        addAndMakeVisible (wells.add (new ValueWell (p.apvts, knobSpec (k).paramID)));
    addAndMakeVisible (wells.add (new ValueWell (p.apvts, pid::lowMono)));
    inLever = std::make_unique<Lever> (p.apvts);
    for (auto* c : std::initializer_list<juce::Component*> { lowMono.get(), inLever.get(), &overLamp, &overWord, &fan, &correlation, &loudness,
                                                              &monoButton, &sideButton, &matchButton, &aButton, &bButton, &copyButton, &undoButton,
                                                              &redoButton, &simpleButton, &fullButton, &gearButton, &hintLabel, &versionLabel })
        addAndMakeVisible (c);
    addChildComponent (listenMark);

    // every edit that ends updates Undo / Redo at once (no waiting for the timer)
    auto edited = [this] { refreshButtons(); };
    for (auto* c : knobs)  c->onEdited = edited;
    for (auto* c : wells)  c->onEdited = edited;
    lowMono->onEdited = edited;
    inLever->onEdited = edited;

    monoButton.onClick = [this] { setListen (1); };
    sideButton.onClick = [this] { setListen (2); };
    matchButton.onClick = [this] { match(); };
    aButton.onClick = [this] { proc.setActiveSlot (0); refreshButtons(); };
    bButton.onClick = [this] { proc.setActiveSlot (1); refreshButtons(); };
    copyButton.onClick = [this] { proc.copyActiveSlotToOther(); refreshButtons(); };
    undoButton.onClick = [this] { proc.undo(); refreshButtons(); };
    redoButton.onClick = [this] { proc.redo(); refreshButtons(); };
    simpleButton.onClick = [this] { if (currentView() != ViewId::Simple) theme->setView (ViewId::Simple); };
    fullButton.onClick = [this] { if (currentView() != ViewId::Full) theme->setView (ViewId::Full); };
    simpleButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    fullButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    listenMark.onClick = [this] { setListen (0); };
    gearButton.onClick = [this]
    {
        juce::Component::SafePointer<MainView> safe (this);
        createSettingsMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&gearButton),
                                            [safe] (int r) { if (safe != nullptr) safe->settingsMenuChosen (r); });
    };

    // no button keeps the keyboard after a click: Enter would press it again instead of reaching the host
    for (auto* b : std::initializer_list<juce::Button*> { &monoButton, &sideButton, &matchButton, &aButton, &bButton, &copyButton, &undoButton,
                                                          &redoButton, &simpleButton, &fullButton, &listenMark, &gearButton })
        b->setWantsKeyboardFocus (false);

    for (auto* l : { &hintLabel, &versionLabel })
    {
        l->setFont (uiFont (l == &hintLabel ? kHintText : kNameText));
        l->setMinimumHorizontalScale (1.0f);
        l->setInterceptsMouseClicks (false, false);
        l->setBorderSize ({ 0, 0, 0, 0 });
    }
    hintLabel.setJustificationType (juce::Justification::centredLeft);
    versionLabel.setJustificationType (juce::Justification::centredRight);
    versionLabel.setText (juce::String (JucePlugin_Name) + " " + JucePlugin_VersionString, juce::dontSendNotification);

    // ---- hint bar texts (the Windows key names; a Mac shows Cmd / Option). The numbers come from the DSP constants.
    setHint (*knobs[kWidthKnob], ko (u8"WIDTH — 좌우 폭 (") + num (kWidthMinDb) + " ~ " + signedNum (kWidthMaxDb)
                                     + ko (u8" dB). 올리면 넓어지고 내리면 모입니다. 모노로 합친 소리는 그대로입니다 (더블클릭 = 0)"));
    setHint (*knobs[kSpaceKnob], ko (u8"SPACE — 좌우의 중저음만 넓히거나 모읍니다 (") + num (kSpaceMinDb) + " ~ " + signedNum (kSpaceMaxDb)
                                     + ko (u8" dB). 공간이 깊고 크게 들립니다. 범위는 SHUFFLE (더블클릭 = 0)"));
    setHint (*knobs[kShuffleKnob], ko (u8"SHUFFLE — SPACE가 걸리는 위쪽 끝 (") + num (kShuffleMinHz) + " ~ " + num (kShuffleMaxHz)
                                       + ko (u8" Hz). SPACE가 0이면 소리가 바뀌지 않습니다 (더블클릭 = ") + num (kShuffleDefaultHz) + ")");
    setHint (*lowMono, ko (u8"LOW MONO — 이 주파수 아래의 좌우를 가운데로 모아 저음을 단단하게 합니다 (") + num (kLowMonoHz[1]) + " ~ "
                           + num (kLowMonoHz[kNumLowMono - 1]) + ko (u8" Hz, 더블클릭 = OFF)"));
    setHint (*knobs[kAttackKnob], ko (u8"ATTACK — 가운데에서 때리는 순간만 키웁니다 (") + num (kAttackMinDb) + " ~ " + signedNum (kAttackMaxDb)
                                      + ko (u8" dB). 나머지 소리는 그대로, 내리면 부드러워집니다 (더블클릭 = 0)"));
    setHint (*knobs[kLengthKnob], ko (u8"LENGTH — 때린 뒤 키운 소리가 남는 길이 (") + num (kLengthMinMs) + " ~ " + num (kLengthMaxMs)
                                      + ko (u8" ms). 짧으면 딱딱 끊기고 길면 몸통까지 커집니다 (더블클릭 = ") + num (kLengthDefaultMs) + ")");
    setHint (*knobs[kFocusKnob], ko (u8"FOCUS — ATTACK이 노리는 높이. LO = 킥처럼 낮은 소리, HI = 스네어·자음처럼 밝은 소리 (더블클릭 = 가운데)"));
    setHint (*knobs[kDriveKnob], ko (u8"DRIVE — 가운데에만 배음을 더하고 튀는 꼭대기를 둥글게 누릅니다 (0 ~ ") + num (kDriveMax)
                                     + ko (u8" %). 크기는 거의 그대로입니다 (더블클릭 = 0)"));
    setHint (*knobs[kOutputKnob], ko (u8"OUTPUT — 최종 출력 레벨 (") + num (kOutputMinDb) + " ~ " + signedNum (kOutputMaxDb)
                                      + ko (u8" dB). 더블클릭 = 0 dB, Ctrl+드래그 (또는 Shift) = 미세 조절"));
    const auto typeHint = ko (u8" — 더블클릭해서 값을 직접 입력합니다 (Enter = 적용, Esc = 취소)");
    for (int k = 0; k < kNumKnobs; ++k)
        setHint (*wells[k], knobSpec (k).caption + typeHint);
    setHint (lowMonoWell(), "LOW MONO" + typeHint);

    setHint (fan, ko (u8"부채가 펼쳐진 만큼이 지금 좌우 폭 (LISTEN과 상관없이). 점선 = 들어온 소리의 폭, 점 = 소리의 위치 (위 = 가운데)"));
    setHint (correlation, ko (u8"좌우가 얼마나 닮았는지 (LISTEN과 상관없이) — 오른쪽 끝 = 모노, 가운데 = 다름. 빨간 쪽에 머물면 모노에서 얇아집니다"));
    setHint (loudness, ko (u8"LOUDNESS — 들어온 소리보다 얼마나 커졌는지 (OUTPUT 앞에서, 최근 10초). MATCH를 누르면 이만큼 되돌립니다"));
    setHint (matchButton, ko (u8"MATCH — OUTPUT을 맞춰 켜기 전과 같은 크기로 만듭니다. 커져서 좋게 들리는 착각 없이 비교할 수 있습니다"));
    setHint (monoButton, ko (u8"MONO — 모노로 합친 소리를 들어 봅니다. 다시 누르면 스테레오. 실시간으로 내보낼 때는 꺼 두세요"));
    setHint (sideButton, ko (u8"SIDE — 좌우 성분만 들어 봅니다. 다시 누르면 스테레오. 실시간으로 내보낼 때는 꺼 두세요"));
    setHint (*inLever, ko (u8"IN — 내리면 바이패스 (원음 그대로, 지연 보정됨)"));
    for (auto* c : std::initializer_list<juce::Component*> { &overLamp, &overWord })
        setHint (*c, ko (u8"OVER — 출력이 0 dBFS에 닿으면 ") + num (kOverHoldMs / 1000.0) + ko (u8"초 동안 켜집니다 (바이패스 중에도)"));
    setHint (aButton, ko (u8"A / B — 두 설정을 오가며 비교합니다. B는 처음 누를 때 A를 복사해 시작합니다"));
    setHint (bButton, ko (u8"A / B — 두 설정을 오가며 비교합니다. B는 처음 누를 때 A를 복사해 시작합니다"));
    setHint (undoButton, ko (u8"Undo — 방금 바꾼 것을 되돌립니다"));
    setHint (redoButton, ko (u8"Redo — 되돌린 것을 다시 적용합니다"));
    setHint (simpleButton, ko (u8"Simple — 자주 쓰는 조절만 크게 보여줍니다. 소리와 설정은 그대로입니다"));
    setHint (gearButton, ko (u8"설정(톱니) — 테마 Sakura / Dark, 화면 배율 ") + num (kScales[0] * 100.0) + " ~ "
                              + num (kScales[std::size (kScales) - 1] * 100.0) + " %");

    setSize (geo::kWidth, geo::kHeight);
    shownView = currentView();
    layout();

    theme->addChangeListener (this);
    lastScale = theme->getScale();
    applyTheme();
    refreshButtons();
    hintLabel.setText (defaultHint(), juce::dontSendNotification);
    // what happened while no window was open is not shown as happening now
    lastBlocks = proc.blockCount.load();
    proc.outPeak.store (0.0f);
    proc.attackDb.store (0.0f);
    startTimerHz (60);
}

MainView::~MainView()
{
    juce::PopupMenu::dismissAllActiveMenus();     // (an open settings menu is drawn with this window's look)
    stopTimer();
    theme->removeChangeListener (this);
}

void MainView::layout()
{
    const auto& at = panelLayout (shownView);
    const bool full = ! at.simple();
    for (int k = 0; k <= kNumKnobs; ++k)
    {
        const auto& q = at.knobs[k];
        auto* knob = k < kNumKnobs ? static_cast<juce::Component*> (knobs[k]) : lowMono.get();
        knob->setVisible (q.shown);
        wells[k]->setVisible (q.shown);
        if (! q.shown)
            continue;
        if (k < kNumKnobs)
            knobs[k]->setPlace (q);
        else
            lowMono->setBounds (SteppedKnob::panelBounds());
        wells[k]->setTextSize (q.valueText);
        wells[k]->setBounds (box (q.well));
    }
    attackRing.setPlace (at.knobs[kAttackKnob]);
    inLever->setPlace (at.lever, at.inLamp, at.leverSize);
    fan.setPlace (at);
    correlation.setPlace (at.correlation, at.correlationSize);
    loudness.setTextSize (at.valueText);
    loudness.setBounds (box (at.loudness));
    overLamp.setPlace (at.over, at.overLampR);
    overWord.setPlace (at.overName, at.simple(), at.nameText);
    matchButton.getProperties().set ("textSize", full ? kButtonText : at.nameText);
    matchButton.setBounds (box (at.match));
    for (auto* b : { &monoButton, &sideButton, &aButton, &bButton, &copyButton })
        b->setVisible (full);
    monoButton.setBounds (box (at.mono));
    sideButton.setBounds (box (at.side));

    // buttons, right to left: gear | Simple, Full | Redo | Undo | Copy to B / A | B | A, each as wide as its text needs
    // (the first ones at the same place in both views)
    const auto f = uiFont (kButtonText, true);
    auto widthFor = [&] (const juce::String& t) { return std::ceil (textWidth (f, t)) + 24.0f; };
    float x = geo::kButtonsRight - geo::kButtonH;
    const float y = geo::kButtonsY, h = geo::kButtonH;
    gearButton.setBounds (box ({ x, y, h, h }));
    auto place = [&] (juce::Button& b, float w, float gap)
    {
        x -= gap + w;
        b.setBounds (box ({ x, y, w, h }));
    };
    place (fullButton, widthFor ("Full (7)"), 12.0f);
    place (simpleButton, widthFor ("Simple"), 0.0f);
    place (redoButton, widthFor ("Redo"), 18.0f);
    place (undoButton, widthFor ("Undo"), 6.0f);
    place (copyButton, juce::jmax (widthFor ("Copy to B"), widthFor ("Copy to A")), 18.0f);
    place (bButton, widthFor ("B") + 8.0f, 6.0f);
    place (aButton, widthFor ("A") + 8.0f, 6.0f);
    const auto line = subtitleBox();                  // (Simple has no A / B: there is room for the mark's own words in any font)
    listenMark.setBounds (box ({ line.getX() - 4.0f, line.getCentreY() - 0.5f * h,
                                 juce::jmax (line.getWidth() + 8.0f, widthFor (ko (u8"LISTEN: MONO — 누르면 끕니다")) + 24.0f), h }));

    hintLabel.setBounds (box ({ 16.0f, geo::kHintTop, (float) geo::kWidth - 16.0f - geo::kVersionW - 12.0f, (float) geo::kHeight - geo::kHintTop }));
    versionLabel.setBounds (box ({ (float) geo::kWidth - geo::kVersionW - 12.0f, geo::kHintTop, geo::kVersionW, (float) geo::kHeight - geo::kHintTop }));
}

void MainView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (shownView != currentView())
        applyView();
    applyTheme();
    if (onScaleChanged && theme->getScale() != lastScale)
        onScaleChanged (theme->getScale());
    lastScale = theme->getScale();
}

void MainView::applyView()
{
    for (auto* w : wells)           // a value that is being typed counts, as when one clicks anywhere else
        if (w->isBeingEdited())
            w->hideEditor (false);
    shownView = currentView();
    layout();
    refreshButtons();
    updateHint();
}

void MainView::applyTheme()
{
    const auto& p = pal();
    if (auto* lf = dynamic_cast<SensuLookAndFeel*> (&getLookAndFeel()))
        lf->applyPalette (p);
    sendLookAndFeelChange();
    for (auto* w : wells)
        w->applyThemeColours();
    hintLabel.setColour (juce::Label::textColourId, p.barText);
    versionLabel.setColour (juce::Label::textColourId, p.barText.withAlpha (0.85f));
    plate = {};         // drawn again in the new colours
    repaint();
}

void MainView::refreshButtons()
{
    undoButton.setEnabled (proc.canUndo());
    redoButton.setEnabled (proc.canRedo());
    const int slot = proc.getActiveSlot();
    aButton.setToggleState (slot == 0, juce::dontSendNotification);
    bButton.setToggleState (slot == 1, juce::dontSendNotification);
    const juce::String copyText = slot == 0 ? "Copy to B" : "Copy to A";
    if (copyButton.getButtonText() != copyText)
        copyButton.setButtonText (copyText);
    setHint (copyButton, copyText + ko (u8" — 지금 설정을 ") + (slot == 0 ? "B" : "A") + ko (u8"에 그대로 복사합니다 (Undo로 되돌릴 수 있습니다)"));

    const int listen = juce::roundToInt (proc.apvts.getRawParameterValue (pid::listen)->load());
    monoButton.setToggleState (listen == 1, juce::dontSendNotification);
    sideButton.setToggleState (listen == 2, juce::dontSendNotification);

    // Simple: nothing that is on in Full stays unseen
    const bool simple = shownView == ViewId::Simple;
    simpleButton.setToggleState (simple, juce::dontSendNotification);
    fullButton.setToggleState (! simple, juce::dontSendNotification);
    const auto hidden = simple ? hiddenSettings() : juce::StringArray();
    if (hidden != listed)           // (asked sixty times a second: the text is laid out only when the list is another one)
    {
        listed = hidden;
        fullButton.setButtonText (hidden.isEmpty() ? juce::String ("Full") : "Full (" + juce::String (hidden.size()) + ")");
        auto text = ko (u8"Full — 모든 조절을 보여줍니다 (LOW MONO, SPACE, SHUFFLE, LENGTH, FOCUS, DRIVE, LISTEN, A/B)");
        if (! hidden.isEmpty())
        {
            const auto start = ko (u8"Full에서 바꾼 설정 ") + juce::String (hidden.size()) + ko (u8"개: ");
            text = start + hidden.joinIntoString (", ");
            if (textWidth (uiFont (kHintText), text) > (float) hintLabel.getWidth())
                text = start + hiddenSettings (false).joinIntoString (", ");
        }
        setHint (fullButton, text);
    }
    if (listen != 0)
    {
        listenMark.setButtonText (juce::String ("LISTEN: ") + (listen == 1 ? "MONO" : "SIDE") + ko (u8" — 누르면 끕니다"));
        setHint (listenMark, listen == 1 ? ko (u8"지금 모노로 합친 소리를 듣고 있습니다. 누르면 스테레오로 돌아갑니다")
                                         : ko (u8"지금 좌우 성분만 듣고 있습니다. 누르면 스테레오로 돌아갑니다"));
    }
    listenMark.setVisible (simple && listen != 0 && ! proc.isMonoLayout());
}

juce::StringArray MainView::hiddenSettings (bool withValues) const
{
    auto value = [this] (const juce::String& id) { return proc.apvts.getRawParameterValue (id)->load(); };
    auto changed = [this, &value] (const juce::String& id)
    {
        const auto* p = proc.apvts.getParameter (id);
        return std::abs (p->convertTo0to1 (value (id)) - p->getDefaultValue()) > 1.0e-5f;
    };
    juce::StringArray list;
    auto add = [&] (const char* name, const juce::String& id, bool matters)
    {
        if (! matters || ! changed (id))
            return;
        const auto text = id == pid::listen ? listenTexts()[juce::roundToInt (value (id))].toUpperCase() : textForValue (id, value (id));
        list.add (withValues ? juce::String (name) + " " + text : juce::String (name));
    };
    const bool stereo = ! proc.isMonoLayout(), space = stereo && changed (pid::space), attack = changed (pid::attack);
    add ("SPACE", pid::space, stereo);
    add ("SHUFFLE", pid::shuffle, space);               // (the upper end of what SPACE does)
    add ("LOW MONO", pid::lowMono, stereo);
    add ("LENGTH", pid::length, attack);                // (how and where ATTACK works)
    add ("FOCUS", pid::focus, attack);
    add ("DRIVE", pid::drive, true);
    add ("LISTEN", pid::listen, stereo);
    return list;
}

/** MONO or SIDE; the one that is on goes back to stereo. */
void MainView::setListen (int which)
{
    auto* p = proc.apvts.getParameter (pid::listen);
    const int now = juce::roundToInt (p->convertFrom0to1 (p->getValue()));
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->convertTo0to1 ((float) (now == which ? 0 : which)));       // (0: stereo)
    p->endChangeGesture();
    refreshButtons();
}

void MainView::match()
{
    using M = SensuAudioProcessor::Match;
    const auto done = proc.matchOutput();
    const auto text = wells[kOutputKnob]->getText();
    if (done == M::tooShort)
        say (ko (u8"MATCH — 소리를 ") + num (SensuAudioProcessor::kMatchSeconds) + ko (u8"초 넘게 재생한 뒤에 눌러 주세요 (설정을 바꾸면 그때부터 다시 잽니다)"));
    else if (done == M::limited)
        say (ko (u8"MATCH — OUTPUT을 끝까지(") + text + ko (u8") 돌렸지만 크기 차이가 더 큽니다"));
    else
        say (ko (u8"MATCH — OUTPUT을 ") + text + ko (u8"로 맞췄습니다. IN을 내렸을 때와 같은 크기입니다"));
    refreshButtons();
}

void MainView::say (const juce::String& text)
{
    said = text;
    sayFromNextTick = lastTickMs <= 0.0;          // (a window that has just been made has not looked at the clock yet)
    sayUntilMs = lastTickMs + kSayMs;
    updateHint();
}

void MainView::scaleShown (float chosen, float used)
{
    auto percent = [] (float s) { return juce::String (juce::roundToInt (100.0f * s)) + " %"; };
    if (used < chosen - 0.004f)
        say (ko (u8"화면에 다 들어오지 않아 창을 ") + percent (used) + ko (u8"로 줄였습니다. 고른 배율(") + percent (chosen) + ko (u8")은 그대로 저장됩니다"));
    else if (said.startsWith (ko (u8"화면에")))
    {
        sayFromNextTick = false;
        sayUntilMs = -1.0e9;
        updateHint();
    }
}

//==============================================================================
juce::PopupMenu MainView::createSettingsMenu()
{
    const auto cur = currentTheme();
    juce::PopupMenu m;
    m.setLookAndFeel (&getLookAndFeel());
    m.addSectionHeader ("Theme");
    m.addItem (kMenuThemeSakura, "Sakura", true, cur == ThemeId::Sakura);
    m.addItem (kMenuThemeDark, "Dark", true, cur == ThemeId::Dark);
    m.addSeparator();
    m.addSectionHeader ("UI Scale");
    for (int i = 0; i < (int) std::size (kScales); ++i)
        m.addItem (kMenuScaleBase + i, juce::String (juce::roundToInt (kScales[i] * 100.0f)) + " %", true,
                   std::abs (theme->getScale() - kScales[i]) < 0.01f);
    m.addSeparator();
    m.addItem (kMenuVersion, versionLabel.getText(), false);
    return m;
}

void MainView::settingsMenuChosen (int r)
{
    if (r == kMenuThemeSakura)      theme->setTheme (ThemeId::Sakura);
    else if (r == kMenuThemeDark)   theme->setTheme (ThemeId::Dark);
    else if (r >= kMenuScaleBase && r < kMenuScaleBase + (int) std::size (kScales))
        theme->setScale (kScales[r - kMenuScaleBase]);
}

juce::String MainView::defaultHint()
{
    return currentView() == ViewId::Simple ? ko (u8"Sensu — 좌우를 넓히고, 가운데에서 때리는 소리를 또렷하게 살립니다")
                                           : ko (u8"컨트롤 위에 마우스를 올리면 설명이 여기에 나옵니다");
}

bool MainView::isIdle (const juce::Component* c) const
{
    if (! proc.isMonoLayout())
        return false;
    for (int k : { (int) kWidthKnob, (int) kSpaceKnob, (int) kShuffleKnob })
        if (c == knobs[k] || c == wells[k])
            return true;
    return c == lowMono.get() || c == wells[kNumKnobs] || c == &monoButton || c == &sideButton;
}

juce::String MainView::hintFor (juce::Component* c) const
{
   #if JUCE_MAC
    const bool mac = true;
   #else
    const bool mac = false;
   #endif
    for (auto* x = c; x != nullptr && x != this; x = x->getParentComponent())
    {
        if (isIdle (x))
            return ko (u8"모노 트랙에는 좌우가 없어 쓰이지 않습니다. 스테레오 트랙이나 버스에 걸어 주세요");
        const auto& props = x->getProperties();
        if (props.contains ("hint"))
            return keyNames (props["hint"].toString(), mac);
    }
    return defaultHint();
}

juce::String MainView::hintAt (juce::Point<float> pos) const
{
    auto* c = const_cast<MainView*> (this)->getComponentAt (pos);
    if (c != nullptr && c != this)
        if (const auto h = hintFor (c); h != defaultHint())
            return h;
    return c != nullptr ? panelHint (pos) : defaultHint();
}

// What is on the panel itself (its lettering, the scales, the ring's track, the lamps) is drawn into one picture and has no
// components of its own: it belongs to the control beside it.
juce::String MainView::panelHint (juce::Point<float> pos) const
{
    const auto& at = panelLayout (shownView);
    auto in = [&pos] (const juce::Rectangle<float>& r) { return ! r.isEmpty() && r.expanded (4.0f).contains (pos); };
    auto of = [this] (const juce::Component& c) { return hintFor (const_cast<juce::Component*> (&c)); };

    // a knob: its scale with the numbers around it, its well, its name and its words (where two reach into each other, the nearer one)
    int nearest = -1;
    float least = 1.0e9f;
    for (int k = 0; k <= kNumKnobs; ++k)
    {
        const auto& q = at.knobs[k];
        if (! q.shown)
            continue;
        const float d = q.centre.getDistanceFrom (pos), reach = (k < kNumKnobs && knobSpec (k).big ? 100.0f : 62.0f) * q.size;
        if (d < least && (d <= reach || in (q.well) || in (q.name) || in (q.words)))
        {
            nearest = k;
            least = d;
        }
    }
    if (nearest >= 0)
        return of (nearest < kNumKnobs ? static_cast<const juce::Component&> (*knobs[nearest]) : *lowMono);

    if (in (at.fan.window))                                                                              return of (fan);
    if (in (at.correlation.expanded (0.0f, 6.0f)) || in (at.barEnds[0]) || in (at.barEnds[1]))           return of (correlation);
    if (in (at.loudness) || in (at.loudnessName) || in (at.loudnessWords))                               return of (loudness);
    if (in (at.match) || in (at.matchWords))                                                             return of (matchButton);
    if (in (at.overName) || in (at.overWords) || pos.getDistanceFrom (at.over) <= 2.3f * at.overLampR)   return of (overLamp);
    if (in (at.inName) || in (at.inWords))                                                               return of (*inLever);
    if (in (at.listenName))
        return isIdle (&monoButton) ? of (monoButton)
                                    : ko (u8"LISTEN — 모노로 합친 소리(MONO)나 좌우 성분(SIDE)만 들어 봅니다. 실시간으로 내보낼 때는 꺼 두세요");
    if (! at.simple() && pos.y >= geo::kTitleY - 4.0f && pos.y <= geo::kTitleY + geo::kTitleH + 4.0f)
    {
        if (pos.x >= geo::kLeft && pos.x < geo::kGrooveL)
            return ko (u8"SIDES — 이쪽 조절들은 좌우 성분을 다룹니다 (WIDTH, SPACE, SHUFFLE, LOW MONO). 가운데 소리는 그대로입니다");
        if (pos.x > geo::kGrooveR && pos.x <= geo::kRight)
            return ko (u8"CENTER — 이쪽 조절들은 가운데에서 나는 소리를 다룹니다 (ATTACK, LENGTH, FOCUS, DRIVE)");
    }
    return defaultHint();
}

void MainView::updateHint()
{
    if (sayFromNextTick || lastTickMs < sayUntilMs)
    {
        hintLabel.setText (said, juce::dontSendNotification);
        return;
    }
    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    auto* under = mouse.getComponentUnderMouse();
    juce::String text = defaultHint();
    if (under != nullptr && under != this && isParentOf (under))
        text = hintFor (under);
    if (under != nullptr && text == defaultHint() && (under == this || isParentOf (under)))
        text = hintAt (getLocalPoint (nullptr, mouse.getScreenPosition()));
    hintLabel.setText (text, juce::dontSendNotification);
}

void MainView::timerCallback()
{
    tick (juce::Time::getMillisecondCounterHiRes());
}

void MainView::tick (double now)
{
    // audio arrives in bursts: the displays take new readings only on new blocks, keep them between bursts,
    // and go to rest once nothing has arrived for a while
    const auto blocks = proc.blockCount.load();
    const bool fresh = blocks != lastBlocks;
    lastBlocks = blocks;
    if (fresh)
    {
        // it may arrive in large parts (a large buffer, a render that runs ahead): the displays hold one and a half times as
        // long as the pauses between the last parts were
        const double pause = now - lastFreshMs;
        holdMs = pause < kLongestHoldMs ? juce::jlimit (kStaleMs, kLongestHoldMs, juce::jmax (1.5 * pause, 0.9 * holdMs)) : kStaleMs;
        lastFreshMs = now;
    }
    const bool stale = now - lastFreshMs >= holdMs;
    const float dt = lastTickMs > 0.0 ? (float) juce::jlimit (0.0, 0.5, (now - lastTickMs) / 1000.0) : 0.0f;
    lastTickMs = now;
    if (sayFromNextTick)
    {
        sayUntilMs = now + kSayMs;
        sayFromNextTick = false;
    }

    const bool bypassed = ! inLever->isUp();
    fan.setBypassed (bypassed);
    if (fresh)
    {
        reading.read (proc.getEngine(), bypassed);
        fan.setReading (reading);
        correlation.setReading (reading);
        attackRing.setReading (proc.attackDb.exchange (0.0f));
        if (proc.outPeak.exchange (0.0f) >= 1.0f)
            overUntilMs = now + kOverHoldMs;
    }
    else if (stale)
    {
        fan.setSilent();
        correlation.setSilent();
    }
    {
        // (looked at every time: a control moved while the host is stopped makes the number another sound's)
        double db = 0.0, seconds = 0.0;
        const bool known = proc.loudnessChange (db, seconds) && seconds > 0.25;
        loudness.setText (known ? signedDbText ((float) db) : juce::String ("-"));
    }
    overLamp.setTarget (now < overUntilMs ? 1.0f : 0.0f);         // (bypassed as well: it is about what goes out)
    overLamp.tick (dt);
    overWord.setBrightness (overLamp.getBrightness());
    attackRing.tick (dt);
    fan.tick (dt);
    correlation.tick (dt);
    lowMono->tick (dt);

    for (auto* c : getChildren())
        if (const float a = isIdle (c) ? kOffAlpha : 1.0f; c->getAlpha() != a)
            c->setAlpha (a);
    for (auto* w : wells)
        w->refreshIfStale();
    refreshButtons();
    updateHint();

    // about once a second: a theme picked in another copy of the plug-in that does not share this one's memory
    // (a VST3 and an Audio Unit in one host) reaches this window through the settings file
    if (++ticks % 60 == 0)
        theme->syncWithFile();
}

void MainView::paint (juce::Graphics& g)
{
    // the panel is drawn once, at the pixel size it is shown in, and again only when the theme, the scale or the view changes
    const float scale = juce::jmax (0.25f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (plate.isNull() || std::abs (scale - plateScale) > 1.0e-4f || plateTheme != currentTheme() || plateView != shownView)
    {
        plateScale = scale;
        plateTheme = currentTheme();
        plateView = shownView;
        plate = juce::Image (juce::Image::RGB, juce::roundToInt ((float) geo::kWidth * scale), juce::roundToInt ((float) geo::kHeight * scale), false);
        juce::Graphics pg (plate);
        pg.addTransform (juce::AffineTransform::scale (scale));
        drawFaceplate (pg, pal(), panelLayout (shownView));
    }
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImage (plate, getLocalBounds().toFloat());
}

//==============================================================================
SensuAudioProcessorEditor::SensuAudioProcessorEditor (SensuAudioProcessor& p)
    : AudioProcessorEditor (p), view (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (view);
    view.onScaleChanged = [this] (float s) { applyScale (s); };
    setResizable (false, false);        // the size is the UI scale setting (gear button)
    applyScale (theme->getScale());
}

SensuAudioProcessorEditor::~SensuAudioProcessorEditor()
{
    view.onScaleChanged = nullptr;
    setLookAndFeel (nullptr);
}

void SensuAudioProcessorEditor::setWorkAreaForTesting (juce::Rectangle<int> area) { testWorkArea = area; }

void SensuAudioProcessorEditor::applyScale (float chosen)
{
    chosen = juce::jlimit (kScales[0], kScales[std::size (kScales) - 1], chosen);
    scale = juce::jmin (chosen, largestScale (*this));
    view.setTransform (juce::AffineTransform::scale (scale));
    setSize (juce::roundToInt ((float) geo::kWidth * scale), juce::roundToInt ((float) geo::kHeight * scale));
    view.setBounds (0, 0, geo::kWidth, geo::kHeight);
    view.scaleShown (chosen, scale);
}

void SensuAudioProcessorEditor::paint (juce::Graphics& g) { g.fillAll (pal().plateBottom); }

void SensuAudioProcessorEditor::resized()
{
    view.setBounds (0, 0, geo::kWidth, geo::kHeight);
}
