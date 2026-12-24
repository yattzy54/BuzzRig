#include "BuzzRigEditor.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace buzzrig {

namespace {
constexpr int kBaseW = BuzzRigEditor::kBaseWidth;
constexpr int kBaseH = BuzzRigEditor::kBaseHeight;
constexpr int kDriveCardX = 42, kDriveCardW = 252, kDriveCardGap = 16, kDriveCardY = 52, kDriveCardH = 396;
constexpr int kDlyShift = -136, kRevShift = -252; // POST-FX: room for the Shimmer & Freeze card
constexpr int kWowShift = -161;                   // PITCH: BEND stands at x 24
constexpr int kOctX = 440, kOctY = 52, kOctW = 340; // OCT
constexpr int kSubAirX = 796, kSubAirW = 320;      // SUB + AIR
constexpr int kTopNavH = 56;
constexpr int kGlobalBarH = 98; // y = 56..154
constexpr int kStageY = kTopNavH + kGlobalBarH; // 154
constexpr int kSwitcherZoneH = 64;
constexpr int kFooterH = 38;

const char* kNoteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

juce::String midiToNoteName(int midi) {
    if (midi <= 0) return "--";
    const int pc = ((midi % 12) + 12) % 12;
    const int oct = (midi / 12) - 1;
    return juce::String(kNoteNames[pc]) + juce::String(oct);
}

// The four sections with a switch of their own and one shared by the pair (24-sections); nullopt for the other tabs.
std::optional<BuzzRigProcessor::Area> pairedAreaOfTab(int tab) {
    using Nav = SignalChainNavBar;
    using Area = BuzzRigProcessor::Area;
    switch (tab) {
        case Nav::PreFx: return Area::PreFx;
        case Nav::Pitch: return Area::Pitch;
        case Nav::Drive: return Area::Drive;
        case Nav::Mod:   return Area::Mod;
        default:         return std::nullopt;
    }
}

// The section switch behind the remaining tabs (nullptr: none).
const char* sectionParamOfTab(int tab) {
    using Nav = SignalChainNavBar;
    switch (tab) {
        case Nav::Amp:    return param::kAmpSecOn;
        case Nav::Eq:     return param::kEqSecOn;
        case Nav::Cab:
        case Nav::Ir:     return param::kCabSecOn; // one switch for both
        case Nav::PostFx: return param::kPostFxSecOn;
        default:          return nullptr;
    }
}

} // namespace

// ============================================================================
// Construction / Destruction
// ============================================================================

// 16-ui-tokens: every list shows the common focus ring, not only those made by bindCombo.
static void ringCombos(juce::Component& parent) {
    for (auto* child : parent.getChildren()) {
        if (dynamic_cast<juce::ComboBox*>(child) != nullptr) child->setHasFocusOutline(true);
        else ringCombos(*child);
    }
}

BuzzRigEditor::BuzzRigEditor(BuzzRigProcessor& p)
    : AudioProcessorEditor(&p),
      processor_(p) {
    setOpaque(true);
    setLookAndFeel(&lnf_);
    addAndMakeVisible(canvas_);
    canvas_.setFocusContainerType(juce::Component::FocusContainerType::keyboardFocusContainer);

    processor_.addChangeListener(this);

    auto& apvts = processor_.getAPVTS();

    // ---- Zone 1: Top Icon Signal-Chain Bar ----
    canvas_.addAndMakeVisible(navBar_);
    navBar_.onSelectTab = [this](int idx) {
        switchTab(static_cast<ActiveTab>(std::clamp(idx, 0, SignalChainNavBar::kTabs - 1)));
    };
    navBar_.onToggleSectionBypass = [this](int tabIdx) {
        if (const auto area = pairedAreaOfTab(tabIdx)) {
            processor_.setSectionOn(*area, !processor_.isSectionOn(*area));
        } else if (const char* id = sectionParamOfTab(tabIdx)) {
            flipParam(id);
        }
    };

    // ---- Zone 2: Global Control Bar ----
    kInput_         = &addKnob(canvas_, param::kInputGain,   "INPUT",     palette::kTextPrimary, true,  " dB", 1);
    kGate_          = &addKnob(canvas_, param::kGateThresh,  "GATE",      palette::kTextPrimary, false, " dB", 1);
    kTranspose_     = &addKnob(canvas_, param::kTranspose,   "TRANSPOSE", palette::kTextPrimary, true,  " st", 0);
    setupToggle(canvas_, pitchHqBtn_, param::kPitchHq, palette::kCyan);
    pitchHqBtn_.setTooltip("HQ: a cleaner engine for TRANSPOSE that adds about 21 ms of latency. Off = Live, about 1.2 ms");
    kDoublerSpread_ = &addKnob(canvas_, param::kDoublerSprd, "DOUBLER",   palette::kTextPrimary, false, " ms", 1);
    kDoublerSpread_->slider->setTooltip("DOUBLER: the right channel plays a copy 3 to 20 ms late, the left stays as it is. Works with INPUT MODE Mono or on a mono track");
    kOutput_        = &addKnob(canvas_, param::kOutputGain,  "OUTPUT",    palette::kTextPrimary, true,  " dB", 1);

    // 24-limiter: switch, ceiling and gain reduction, left of OUTPUT
    setupToggle(canvas_, limOnBtn_, param::kLimOn, palette::kAmber, "mini");
    limOnBtn_.setTooltip("LIMIT on / off: keeps the sample peak after OUTPUT below CEILING. Adds no latency. Peaks between samples can be a little higher");
    kLimCeiling_ = &addKnob(canvas_, param::kLimCeiling, "CEILING", palette::kTextPrimary, false, " dBFS", 1);
    kLimCeiling_->slider->setTooltip("CEILING: the highest level the limiter lets through, dBFS. Above -1 dBFS the peaks also get slightly clipped");
    limMeter_.setTooltip("GR: how far the limiter turns the level down, dB. Shows the largest value of the last half second");
    canvas_.addAndMakeVisible(limMeter_);

    // 23-autogain: LEARN next to the INPUT knob. Only this button starts a measurement.
    for (auto* b : {&learnBtn_, &learnTargetBtn_}) {
        b->getProperties().set("btnStyle", "mini");
        b->setColour(juce::TextButton::textColourOffId, palette::kTextSecondary);
        b->setColour(juce::TextButton::textColourOnId, palette::kCyan);
        b->setHasFocusOutline(true);
        canvas_.addAndMakeVisible(*b);
    }
    learnBtn_.setComponentID("inputLearn");
    learnBtn_.setTitle("Learn input level");
    learnBtn_.setTitle("Calibrate the input level");
    learnBtn_.setTooltip("CALIBRATE (not MIDI Learn): play palm mutes and chords for 4 seconds, and INPUT is set so that your peaks reach the target. "
                         "Click again to cancel");
    learnBtn_.onClick = [this] {
        if (processor_.isInputLearning()) processor_.cancelInputLearn();
        else processor_.startInputLearn();
        learnStallTicks_ = 0;
        learnLastProgress_ = -1.0f;
        refreshInputLearnUI();
    };
    learnTargetBtn_.setComponentID("inputLearnTarget");
    learnTargetBtn_.setTitle("Learn target level");
    learnTargetBtn_.onClick = [this] {
        const int cur = processor_.getInputLearnTarget();
        processor_.setInputLearnTarget(cur == -18 ? -12 : cur == -12 ? -6 : -18);
        processor_.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
        refreshInputLearnUI();
    };
    kInput_->slider->onDragStart = [this] { processor_.setInputLearnHold(true); };
    kInput_->slider->onDragEnd = [this] { processor_.setInputLearnHold(false); };
    learnPanel_.setComponentID("inputLearnPanel");
    learnPanel_.onDismiss = [this] {
        if (!processor_.isInputLearning()) { learnMessageTicks_ = 0; learnPanel_.setVisible(false); }
    };
    canvas_.addChildComponent(learnPanel_);
    learnSerial_ = processor_.getInputLearnOutcome().serial; // nothing from before this window

    kGate_->customFormat = [](float v) { return v <= -95.5f ? juce::String("OFF") : juce::String(v, 1) + " dB"; };
    gateNote_.setComponentID("gateNote");
    gateNote_.setFont(tokens::typography::monoFont(tokens::typography::size::status));
    gateNote_.setColour(juce::Label::textColourId, tokens::text::secondary);
    gateNote_.setMinimumHorizontalScale(1.0f);
    gateNote_.setBorderSize({0, 0, 0, 0});
    gateNote_.setInterceptsMouseClicks(false, false);
    canvas_.addAndMakeVisible(gateNote_);

    // Input Mode (Stereo / Mono)
    canvas_.addAndMakeVisible(inputModeSwitch_);
    inputModeSwitch_.onToggle = [this](bool isStereo) { writeParam(param::kStereoIn, isStereo ? 1.0f : 0.0f); };

    // Center Preset Cluster
    auto styleGhost = [&](juce::TextButton& b, juce::Colour textCol = palette::kTextSecondary) {
        b.getProperties().set("btnStyle", "ghost");
        b.setColour(juce::TextButton::textColourOffId, textCol);
        b.setColour(juce::TextButton::textColourOnId, palette::kTextPrimary);
        canvas_.addAndMakeVisible(b);
    };
    styleGhost(presetPrevBtn_);
    styleGhost(presetNextBtn_);

    // Sorted into sections; the item id stays the program number of the host + 1.
    const auto presetNames = BuzzRigProcessor::getFactoryPresetNames();
    for (const auto& [group, title] : {std::pair{ProgramGroup::Rhythm, "RHYTHM"}, std::pair{ProgramGroup::Breakdown, "BREAKDOWN"},
                                       std::pair{ProgramGroup::Lead, "LEAD"}, std::pair{ProgramGroup::Clean, "CLEAN"},
                                       std::pair{ProgramGroup::Ambient, "AMBIENT"}, std::pair{ProgramGroup::UserModel, "YOUR NAM / IR"}}) {
        presetBox_.addSectionHeading(title);
        for (int i = 0; i < presetNames.size(); ++i)
            if (BuzzRigProcessor::getProgramGroup(i) == group)
                presetBox_.addItem(presetNames[i], i + 1);
    }
    presetBox_.setTextWhenNothingSelected("NO PROGRAM");
    refreshProgramUI();
    presetBox_.onChange = [this] {
        const int idx = presetBox_.getSelectedId() - 1;
        if (idx >= 0) processor_.setCurrentProgram(idx);
        refreshProgramUI();
    };
    presetBox_.getProperties().set("menuRowHeight", 24);
    canvas_.addAndMakeVisible(presetBox_);

    // In the order of the list, which is not that of the program numbers.
    auto stepPreset = [this](int by) {
        const int count = presetBox_.getNumItems();
        if (count <= 0) return;
        const int now = processor_.getProgramStatus().index; // none: "next" starts with the first line, "previous" with the last
        const int at = now >= 0 ? presetBox_.indexOfItemId(now + 1) : by > 0 ? -1 : 0;
        processor_.setCurrentProgram(presetBox_.getItemId((at + by + count) % count) - 1);
        refreshProgramUI();
    };
    presetPrevBtn_.onClick = [stepPreset] { stepPreset(-1); };
    presetNextBtn_.onClick = [stepPreset] { stepPreset(1); };

    setupToggle(canvas_, doublerBtn_, param::kDoublerOn, palette::kTextPrimary, "pill");

    setupBoostPedal();

    // ---- Zone 3: Stage Pages ----
    canvas_.addChildComponent(synthPage_);
    canvas_.addChildComponent(drivePage_);
    canvas_.addChildComponent(namPage_);
    canvas_.addChildComponent(preFxPage_);
    canvas_.addChildComponent(pitchPage_);
    canvas_.addChildComponent(modPage_);
    canvas_.addChildComponent(creativePage_);
    canvas_.addChildComponent(ampPage_);
    canvas_.addChildComponent(cabPage_);
    canvas_.addChildComponent(eqPage_);
    canvas_.addChildComponent(postFxPage_);

    // 16-ui-tract: module cards; PITCH and MOD have room on their only page
    for (auto* card : {&namAmpCard_, &piezoCard_, &secondAmpCard_}) ampPages_.page(1).addAndMakeVisible(*card);
    for (auto* card : {&irSlotsCard_, &alignCard_, &secondCabCard_}) cabPages_.page(1).addAndMakeVisible(*card);
    cabPages_.page(2).addAndMakeVisible(irBallCard_);
    eqMain_.addAndMakeVisible(eqPositionRow_);
    connectSegments(eqPositionRow_.choice(), param::kEqPosition);
    eqPositionRow_.showPlace(apvts.getRawParameterValue(param::kDoublerLayout)->load() >= 0.5f);

    for (auto* card : {&glitchCard_, &radioCard_})
        creativePages_.page(0).addAndMakeVisible(*card);
    creativePages_.page(1).addAndMakeVisible(cloudCard_);
    creativePages_.page(1).addAndMakeVisible(crushCard_);

    // 1. PITCH PAGE (WOW + OCT)
    pitchPedals_.addAndMakeVisible(wowTreadle_);
    {
        auto* pedal = apvts.getParameter(param::kWowPedal);
        wowTreadle_.onDragStart = [this, pedal] { wowDrag_.begin({pedal}); };
        wowTreadle_.onValueChanged = [this, pedal](float v01) { wowDrag_.set({{pedal, v01}}); };
        wowTreadle_.onDragEnd = [this] { wowDrag_.end(); };
    }
    pitchPedals_.addAndMakeVisible(wowModeSel_);
    wowModeSel_.onModeSelected = [this](int modeIdx) { writeParam(param::kWowMode, static_cast<float>(modeIdx)); };
    kWowMix_ = &addKnob(pitchPedals_, param::kWowMix, "MIX", palette::kGold, false, "%", 0, false, true, "hexBezel");
    setupToggle(pitchPedals_, wowOnBtn_, param::kWowOn, palette::kGold, "footswitch");
    wowOnBtn_.getProperties().set("ledPos", "top");

    kOct1_   = &addKnob(pitchPedals_, param::kOct1,   "OCT 1",        palette::kAmber,       false, "%", 0, false, true, "apiStepped");
    kOct2_   = &addKnob(pitchPedals_, param::kOct2,   "OCT 2",        palette::kAmber,       false, "%", 0, false, true, "apiStepped");
    kOctDry_ = &addKnob(pitchPedals_, param::kOctDry, "DIRECT LEVEL", palette::kTextPrimary, false, "%", 0, false, true, "apiStepped");
    setupToggle(pitchPedals_, octOnBtn_, param::kOctOn, palette::kAmber, "footswitch");
    octOnBtn_.getProperties().set("ledPos", "right");

    // 2. PRE-FX PAGE (OD, DRT, PHSR, CHR)

    // Pedal NAM strip (05-pedal-nam parameters, 05-pedal-ui controls)
    setupNamTab();

    // 3. AMP PAGE (NAM strip, 8 knobs on the picture of GlassAmpPage)
    ampSlotNameLabel_.setFont(tokens::typography::monoFont(11.0f, true));
    ampSlotNameLabel_.setColour(juce::Label::textColourId, palette::kTextSecondary);
    ampMain_.addAndMakeVisible(ampSlotNameLabel_);

    setupToggle(ampMain_, ampUseNamBtn_,  param::kAmpUseNam,  palette::kCyan);
    setupToggle(ampMain_, ampNormNamBtn_, param::kAmpNormNam, palette::kTeal);
    setupToggle(ampMain_, ampBrightBtn_,  param::kAmpBright,  palette::kCyan);
    ampBrightBtn_.setHasFocusOutline(false); // its own ring shows the focus

    auto styleAmpAction = [&](juce::TextButton& b, juce::Colour col) {
        b.setColour(juce::TextButton::textColourOffId, col);
        b.setColour(juce::TextButton::textColourOnId, palette::kTextPrimary);
        b.getProperties().set("btnStyle", "ghost");
        ampMain_.addAndMakeVisible(b);
    };
    styleAmpAction(ampClearNamBtn_,  palette::kTextMuted);
    styleAmpAction(ampLoadBtn_,      palette::kCyan);
    ampLoadBtn_.setComponentID("ampLoadFile");
    ampLoadBtn_.onClick = [this] { showLocalLoadMenu(); };
    styleAmpAction(ampCabChoiceBtn_, palette::kTeal);
    ampCabChoiceBtn_.setComponentID("ampCabChoice");
    ampCabChoiceBtn_.setTooltip("When a loaded capture already contains a cabinet: ask, always switch the CAB section off, or always keep it on");
    ampCabChoiceBtn_.onClick = [this] { showAmpCabChoiceMenu(); };
    refreshAmpCabChoiceUI();

    ampClearNamBtn_.onClick = [this] {
        const int ch = std::clamp(static_cast<int>(std::lround(*processor_.getAPVTS().getRawParameterValue(param::kAmpChannel))), 0, 3);
        processor_.clearNamSlot(ch);
        refreshRigLabels();
    };

    {
        static constexpr const char* kIds[glass::kKnobs] = {param::kAmpGain, param::kAmpBass, param::kAmpMid, param::kAmpTreble,
                                                            param::kAmpMaster, param::kAmpPresence, param::kAmpDepth, param::kAmpOutput};
        for (int i = 0; i < glass::kKnobs; ++i) {
            auto slider = std::make_unique<GlassKnob>(i);
            auto* knob = ampKnobs_[static_cast<size_t>(i)] = slider.get();
            auto& unit = addKnob(ampMain_, kIds[i], glass::kKnobName[static_cast<size_t>(i)], palette::kTextPrimary, false,
                                 i == glass::kKnobs - 1 ? " dB" : "", 1, false, true, {}, std::move(slider));
            unit.title->setVisible(false); // the knob draws its title and its value
            unit.value->setVisible(false); // shown while a value is typed, over the value that the knob draws
            unit.value->setFont(glass::Text{0, 0, glass::kValueSize, 0, true}.font());
            unit.value->setColour(juce::Label::backgroundWhenEditingColourId, juce::Colour(0xff07090c));
            unit.value->setColour(juce::Label::textWhenEditingColourId, juce::Colours::white);
            unit.value->onEditorShow = [&unit] {
                if (auto* box = unit.value->getCurrentTextEditor()) box->setJustification(juce::Justification::centred);
            };
            knob->formatValue = [this, &unit](double v) { return formatKnob(unit, static_cast<float>(v)); };
        }
    }
    canvas_.addChildComponent(glassAmp_, 0); // below the pages of the tab
    glassAmp_.onLook = [this](int amp, float on) {
        for (auto* k : ampKnobs_) k->setLook(amp, on);
        ampBrightBtn_.setLook(amp, on);
    };

    // 4. CAB PAGE (DualSpeakerStack + Flanking Side Columns)
    cabMain_.addAndMakeVisible(speakerStack_);
    {
        using Mic = std::array<juce::RangedAudioParameter*, 2>; // position, distance
        const std::array<Mic, 2> mics{Mic{apvts.getParameter(param::kCabAMicPos), apvts.getParameter(param::kCabAMicDist)},
                                      Mic{apvts.getParameter(param::kCabBMicPos), apvts.getParameter(param::kCabBMicDist)}};
        speakerStack_.onMicGrabbed = [this, mics](int mic) { const auto& m = mics[static_cast<size_t>(mic)]; micDrag_.begin({m[0], m[1]}); };
        speakerStack_.onMicAChanged = [this, m = mics[0]](float pos, float dist) { micDrag_.set({{m[0], pos}, {m[1], dist}}); };
        speakerStack_.onMicBChanged = [this, m = mics[1]](float pos, float dist) { micDrag_.set({{m[0], pos}, {m[1], dist}}); };
        speakerStack_.onMicReleased = [this] { micDrag_.end(); };
    }
    speakerStack_.onAmpHeadClicked = [this] {
        ampPages_.show(0); // the head is on page 1
        switchTab(ActiveTab::Amp);
    };

    auto setupCabSide = [&](int idx,
                            juce::TextButton& prevB, juce::TextButton& nextB,
                            juce::ComboBox& builtinBox, juce::TextButton& onB, const char* onParam,
                            juce::Label& statusLbl, juce::TextButton& clearIrB,
                            juce::TextButton& phB, const char* phParam) {
        prevB.getProperties().set("btnStyle", "ghost");
        nextB.getProperties().set("btnStyle", "ghost");
        prevB.setColour(juce::TextButton::textColourOffId, palette::kTextSecondary);
        nextB.setColour(juce::TextButton::textColourOffId, palette::kTextSecondary);
        cabMain_.addAndMakeVisible(prevB);
        cabMain_.addAndMakeVisible(nextB);

        builtinBox.addItem("Clean 2x12 Open", 1);
        builtinBox.addItem("4x12 Modern", 2);
        builtinBox.addItem("4x12 Oversized", 3);
        builtinBox.addItem("Custom IR", 4);
        builtinBox.addSeparator();
        for (int i = DualCabIR::kNumComputedPresets; i < DualCabIR::kNumBuiltinPresets; ++i) // 11-cab-mics
            builtinBox.addItem(DualCabIR::getBuiltinName(i).fromFirstOccurrenceOf("Built-in: ", false, false), i + 1);
        builtinBox.setSelectedId(idx == 0 ? 3 : 2, juce::dontSendNotification);
        builtinBox.onChange = [this, idx, &builtinBox] {
            const int sel = builtinBox.getSelectedId() - 1;
            if (sel >= 0) {
                processor_.selectCabPreset(idx, sel);
                refreshRigLabels();
            }
        };
        cabMain_.addAndMakeVisible(builtinBox);

        prevB.onClick = [&builtinBox] {
            const int n = builtinBox.getNumItems();
            const int cur = std::max(0, builtinBox.getSelectedId() - 1);
            builtinBox.setSelectedId(((cur - 1 + n) % n) + 1, juce::sendNotification);
        };
        nextB.onClick = [&builtinBox] {
            const int n = builtinBox.getNumItems();
            const int cur = std::max(0, builtinBox.getSelectedId() - 1);
            builtinBox.setSelectedId(((cur + 1) % n) + 1, juce::sendNotification);
        };

        setupToggle(cabMain_, onB, onParam, palette::kTextPrimary, "iconPower");
        setupToggle(cabMain_, phB, phParam, palette::kTextPrimary, "phase");

        statusLbl.setFont(tokens::typography::monoFont(9.5f, true));
        statusLbl.setColour(juce::Label::textColourId, palette::kTextMuted);
        cabMain_.addAndMakeVisible(statusLbl);

        clearIrB.getProperties().set("btnStyle", "ghost");
        clearIrB.setColour(juce::TextButton::textColourOffId, palette::kCrimson);
        clearIrB.onClick = [this, idx] {
            processor_.clearCustomCabIr(idx);
            refreshRigLabels();
        };
        cabMain_.addChildComponent(clearIrB);
    };

    setupCabSide(0, cabAPrevBtn_, cabANextBtn_, cabABuiltinBox_, cabAOnBtn_, param::kCabAOn,
                 cabAIrStatusLabel_, cabAClearIrBtn_, cabAPhaseBtn_, param::kCabAPhase);
    kCabDynamics_ = &addKnob(cabMain_, param::kCabDynamics, "DYNAMICS", palette::kGold, false, "%", 1, false, false, "miniTrim");
    kCabAPos_  = &addKnob(cabMain_, param::kCabAMicPos,  "POSITION",  palette::kTextPrimary, false, "",    2, false, false, "miniTrim");
    kCabADist_ = &addKnob(cabMain_, param::kCabAMicDist, "DISTANCE",  palette::kTextPrimary, false, "",    2, false, false, "miniTrim");
    kCabALvl_  = &addKnob(cabMain_, param::kCabALevel,   "MIC LEVEL", palette::kTextPrimary, true,  " dB", 1, false, false, "miniTrim");
    kCabAPan_  = &addKnob(cabMain_, param::kCabAPan,     "PAN",       palette::kTextPrimary, true,  "",    2, false, false, "miniTrim");
    kCabADly_  = &addKnob(cabMain_, param::kCabADelay,   "DELAY",     palette::kTeal,        false, " ms", 2, false, false, "miniTrim");
    kCabAHpf_  = &addKnob(cabMain_, param::kCabAHpf,     "HPF",       palette::kTeal,        false, " Hz", 0, false, false, "miniTrim");
    kCabALpf_  = &addKnob(cabMain_, param::kCabALpf,     "LPF",       palette::kTeal,        false, " Hz", 0, false, false, "miniTrim");

    setupCabSide(1, cabBPrevBtn_, cabBNextBtn_, cabBBuiltinBox_, cabBOnBtn_, param::kCabBOn,
                 cabBIrStatusLabel_, cabBClearIrBtn_, cabBPhaseBtn_, param::kCabBPhase);
    kCabBPos_  = &addKnob(cabMain_, param::kCabBMicPos,  "POSITION",  palette::kTextPrimary, false, "",    2, false, false, "miniTrim");
    kCabBDist_ = &addKnob(cabMain_, param::kCabBMicDist, "DISTANCE",  palette::kTextPrimary, false, "",    2, false, false, "miniTrim");
    kCabBLvl_  = &addKnob(cabMain_, param::kCabBLevel,   "MIC LEVEL", palette::kTextPrimary, true,  " dB", 1, false, false, "miniTrim");
    kCabBPan_  = &addKnob(cabMain_, param::kCabBPan,     "PAN",       palette::kTextPrimary, true,  "",    2, false, false, "miniTrim");
    kCabBDly_  = &addKnob(cabMain_, param::kCabBDelay,   "DELAY",     palette::kAmber,       false, " ms", 2, false, false, "miniTrim");
    kCabBHpf_  = &addKnob(cabMain_, param::kCabBHpf,     "HPF",       palette::kAmber,       false, " Hz", 0, false, false, "miniTrim");
    kCabBLpf_  = &addKnob(cabMain_, param::kCabBLpf,     "LPF",       palette::kAmber,       false, " Hz", 0, false, false, "miniTrim");

    // 5. EQ PAGE (Classic 9-Band / API 550B / SSL 4000 E/G / Neve 1073)
    eqClassicPane_.setInterceptsMouseClicks(false, true);
    eqApiPane_.setInterceptsMouseClicks(false, true);
    eqSslPane_.setInterceptsMouseClicks(false, true);
    eqNevePane_.setInterceptsMouseClicks(false, true);
    eqMain_.addAndMakeVisible(eqClassicPane_);
    eqMain_.addAndMakeVisible(eqApiPane_);
    eqMain_.addAndMakeVisible(eqSslPane_);
    eqMain_.addAndMakeVisible(eqNevePane_);

    auto wireInstantEqKnob = [this](KnobUnit* k) {
        if (!k || !k->slider) return;
        k->slider->onValueChange = [this, k] {
            if (k->value && !k->value->isBeingEdited())
                k->value->setText(formatKnob(*k, static_cast<float>(k->slider->getValue())), juce::dontSendNotification);
            invalidateEqCurve();
        };
    };

    // 5a. Classic 9-Band Graphic EQ
    const char* bandNames[9] = {"65 Hz", "125 Hz", "250 Hz", "500 Hz", "1 kHz", "2 kHz", "4 kHz", "8 kHz", "16 kHz"};
    for (int i = 0; i < 9; ++i) {
        kEqBands_[static_cast<size_t>(i)] = &addKnob(eqClassicPane_, param::kEqBand[i], bandNames[i], palette::kTextPrimary, true, " dB", 1, true);
        wireInstantEqKnob(kEqBands_[static_cast<size_t>(i)]);
    }

    kEqHpf_ = &addKnob(eqClassicPane_, param::kEqHpf, "HPF", palette::kTextPrimary, false, " Hz", 0, false, true);
    kEqLpf_ = &addKnob(eqClassicPane_, param::kEqLpf, "LPF", palette::kTextPrimary, false, " Hz", 0, false, true);
    wireInstantEqKnob(kEqHpf_);
    wireInstantEqKnob(kEqLpf_);

    eqHpfLabel_.setJustificationType(juce::Justification::centred);
    eqHpfLabel_.setFont(tokens::typography::monoFont(11.0f, true));
    eqHpfLabel_.setColour(juce::Label::textColourId, palette::kTextPrimary);
    eqClassicPane_.addAndMakeVisible(eqHpfLabel_);

    eqLpfLabel_.setJustificationType(juce::Justification::centred);
    eqLpfLabel_.setFont(tokens::typography::monoFont(11.0f, true));
    eqLpfLabel_.setColour(juce::Label::textColourId, palette::kTextPrimary);
    eqClassicPane_.addAndMakeVisible(eqLpfLabel_);

    setupToggle(eqClassicPane_, eqPowerBtn_, param::kEqSecOn, palette::kTextPrimary, "footswitch");
    eqPowerBtn_.getProperties().set("ledPos", "right");
    eqPowerBtn_.onClick = [this] { invalidateEqCurve(); };

    // 5b. API 550B 4-Band Stepped Parametric EQ
    auto fmtChoiceFreq = [](const char* const* labels, float v) -> juce::String {
        return labels[std::clamp(static_cast<int>(std::lround(v)), 0, 6)];
    };
    static constexpr const char* kApiLfLabels[7]  = {"30 Hz", "40 Hz", "50 Hz", "100 Hz", "200 Hz", "300 Hz", "400 Hz"};
    static constexpr const char* kApiLmfLabels[7] = {"75 Hz", "150 Hz", "180 Hz", "240 Hz", "500 Hz", "700 Hz", "1 kHz"};
    static constexpr const char* kApiHmfLabels[7] = {"800 Hz", "1.5 kHz", "3 kHz", "5 kHz", "8 kHz", "10 kHz", "12.5 kHz"};
    static constexpr const char* kApiHfLabels[7]  = {"2.5 kHz", "5 kHz", "7 kHz", "10 kHz", "12.5 kHz", "15 kHz", "20 kHz"};
    const juce::Colour apiBlue{0xff5ba4f5};

    kApiLfFreq_  = &addKnob(eqApiPane_, param::kApiLfFreq,  "LF FREQ",  apiBlue, false, "", 0, false, false, "apiFreq");
    kApiLfGain_  = &addKnob(eqApiPane_, param::kApiLfGain,  "LF GAIN",  apiBlue, true,  " dB", 1, false, false, "apiFluted");
    kApiLmfFreq_ = &addKnob(eqApiPane_, param::kApiLmfFreq, "LMF FREQ", apiBlue, false, "", 0, false, false, "apiFreq");
    kApiLmfGain_ = &addKnob(eqApiPane_, param::kApiLmfGain, "LMF GAIN", apiBlue, true,  " dB", 1, false, false, "apiFluted");
    kApiHmfFreq_ = &addKnob(eqApiPane_, param::kApiHmfFreq, "HMF FREQ", apiBlue, false, "", 0, false, false, "apiFreq");
    kApiHmfGain_ = &addKnob(eqApiPane_, param::kApiHmfGain, "HMF GAIN", apiBlue, true,  " dB", 1, false, false, "apiFluted");
    kApiHfFreq_  = &addKnob(eqApiPane_, param::kApiHfFreq,  "HF FREQ",  apiBlue, false, "", 0, false, false, "apiFreq");
    kApiHfGain_  = &addKnob(eqApiPane_, param::kApiHfGain,  "HF GAIN",  apiBlue, true,  " dB", 1, false, false, "apiFluted");
    kApiOut_     = &addKnob(eqApiPane_, param::kApiOut,     "OUTPUT",   tokens::accent::neonCyanBright, true, " dB", 1, false, false, "apiFluted");

    kApiLfFreq_->customFormat  = [fmtChoiceFreq](float v) { return fmtChoiceFreq(kApiLfLabels, v); };
    kApiLmfFreq_->customFormat = [fmtChoiceFreq](float v) { return fmtChoiceFreq(kApiLmfLabels, v); };
    kApiHmfFreq_->customFormat = [fmtChoiceFreq](float v) { return fmtChoiceFreq(kApiHmfLabels, v); };
    kApiHfFreq_->customFormat  = [fmtChoiceFreq](float v) { return fmtChoiceFreq(kApiHfLabels, v); };

    for (auto* k : {kApiLfFreq_, kApiLfGain_, kApiLmfFreq_, kApiLmfGain_, kApiHmfFreq_, kApiHmfGain_, kApiHfFreq_, kApiHfGain_, kApiOut_})
        wireInstantEqKnob(k);

    setupToggle(eqApiPane_, apiInBtn_,     param::kEqSecOn,   juce::Colour{0xffe03a2e}, "apiPush");
    setupToggle(eqApiPane_, apiFilterBtn_, param::kApiFilter, juce::Colour{0xffff9b3d}, "apiPush");
    setupToggle(eqApiPane_, apiLfPeakBtn_, param::kApiLfPeak, apiBlue,                  "apiPush");
    setupToggle(eqApiPane_, apiHfPeakBtn_, param::kApiHfPeak, apiBlue,                  "apiPush");
    for (auto* b : {&apiInBtn_, &apiFilterBtn_, &apiLfPeakBtn_, &apiHfPeakBtn_})
        b->onClick = [this] { invalidateEqCurve(); };

    // 5c. SSL 4000 E/G 4-Band Console EQ
    auto fmtHz = [](float f) -> juce::String {
        return f >= 1000.0f ? (juce::String(f / 1000.0f, f >= 10000.0f ? 1 : 2) + " kHz")
                            : (juce::String(static_cast<int>(std::lround(f))) + " Hz");
    };
    kSslHpf_     = &addKnob(eqSslPane_, param::kSslHpf,     "HPF 18dB", juce::Colour{0xff8a929e}, false, " Hz", 0, false, false, "sslGrey");
    kSslLpf_     = &addKnob(eqSslPane_, param::kSslLpf,     "LPF 12dB", juce::Colour{0xff8a929e}, false, " Hz", 0, false, false, "sslGrey");
    kSslLfFreq_  = &addKnob(eqSslPane_, param::kSslLfFreq,  "LF FREQ",  juce::Colour{0xffd64b8a}, false, " Hz", 0, false, false, "sslBlack");
    kSslLfGain_  = &addKnob(eqSslPane_, param::kSslLfGain,  "LF GAIN",  juce::Colour{0xffd64b8a}, true,  " dB", 1, false, false, "sslBlack");
    kSslLmfFreq_ = &addKnob(eqSslPane_, param::kSslLmfFreq, "LMF FREQ", juce::Colour{0xff2d74c4}, false, " Hz", 0, false, false, "sslBlue");
    kSslLmfGain_ = &addKnob(eqSslPane_, param::kSslLmfGain, "LMF GAIN", juce::Colour{0xff2d74c4}, true,  " dB", 1, false, false, "sslBlue");
    kSslLmfQ_    = &addKnob(eqSslPane_, param::kSslLmfQ,    "LMF Q",    juce::Colour{0xff2d74c4}, false, "",    2, false, false, "sslBlue");
    kSslHmfFreq_ = &addKnob(eqSslPane_, param::kSslHmfFreq, "HMF FREQ", juce::Colour{0xff2f995b}, false, " Hz", 0, false, false, "sslGreen");
    kSslHmfGain_ = &addKnob(eqSslPane_, param::kSslHmfGain, "HMF GAIN", juce::Colour{0xff2f995b}, true,  " dB", 1, false, false, "sslGreen");
    kSslHmfQ_    = &addKnob(eqSslPane_, param::kSslHmfQ,    "HMF Q",    juce::Colour{0xff2f995b}, false, "",    2, false, false, "sslGreen");
    kSslHfFreq_  = &addKnob(eqSslPane_, param::kSslHfFreq,  "HF FREQ",  juce::Colour{0xffc83d3d}, false, " Hz", 0, false, false, "sslRed");
    kSslHfGain_  = &addKnob(eqSslPane_, param::kSslHfGain,  "HF GAIN",  juce::Colour{0xffc83d3d}, true,  " dB", 1, false, false, "sslRed");

    kSslHpf_->customFormat = [](float v) { return v <= Ssl4000EQ::kHpfOffHz ? "OUT" : (juce::String(static_cast<int>(std::lround(v))) + " Hz"); };
    kSslLpf_->customFormat = [](float v) { return v >= Ssl4000EQ::kLpfOffHz ? "OUT" : (juce::String(v / 1000.0f, 1) + " kHz"); };
    kSslLfFreq_->customFormat = [fmtHz](float v) { return fmtHz(v); };
    kSslHfFreq_->customFormat = [fmtHz](float v) { return fmtHz(v); };
    kSslLmfFreq_->customFormat = [this, fmtHz](float v) {
        const bool isG = *processor_.getAPVTS().getRawParameterValue(param::kSslType) >= 0.5f;
        const bool div3 = *processor_.getAPVTS().getRawParameterValue(param::kSslLmfDiv3) >= 0.5f;
        return fmtHz((isG && div3) ? (v / 3.0f) : v);
    };
    kSslHmfFreq_->customFormat = [this, fmtHz](float v) {
        const bool isG = *processor_.getAPVTS().getRawParameterValue(param::kSslType) >= 0.5f;
        const bool mul3 = *processor_.getAPVTS().getRawParameterValue(param::kSslHmfMul3) >= 0.5f;
        return fmtHz((isG && mul3) ? (v * 3.0f) : v);
    };
    kSslLmfQ_->customFormat = [](float v) { return juce::String(v, 2); };
    kSslHmfQ_->customFormat = [](float v) { return juce::String(v, 2); };

    for (auto* k : {kSslHpf_, kSslLpf_, kSslLfFreq_, kSslLfGain_, kSslLmfFreq_, kSslLmfGain_, kSslLmfQ_,
                    kSslHmfFreq_, kSslHmfGain_, kSslHmfQ_, kSslHfFreq_, kSslHfGain_})
        wireInstantEqKnob(k);

    setupToggle(eqSslPane_, sslInBtn_,      param::kEqSecOn,    juce::Colour{0xfff2c94c}, "sslPush");
    setupToggle(eqSslPane_, sslLfBellBtn_,  param::kSslLfBell,  juce::Colour{0xff54dfed}, "sslPush");
    setupToggle(eqSslPane_, sslHfBellBtn_,  param::kSslHfBell,  juce::Colour{0xff54dfed}, "sslPush");
    setupToggle(eqSslPane_, sslLmfDiv3Btn_, param::kSslLmfDiv3, juce::Colour{0xffe85b9e}, "sslPush");
    setupToggle(eqSslPane_, sslHmfMul3Btn_, param::kSslHmfMul3, juce::Colour{0xffe85b9e}, "sslPush");
    for (auto* b : {&sslInBtn_, &sslLfBellBtn_, &sslHfBellBtn_, &sslLmfDiv3Btn_, &sslHmfMul3Btn_})
        b->onClick = [this] { invalidateEqCurve(); };

    sslTypeBtn_.setClickingTogglesState(true);
    sslTypeBtn_.getProperties().set("btnStyle", "sslPush");
    sslTypeBtn_.getProperties().set("accent", "ffe85b9e");
    sslTypeBtn_.onClick = [this] {
        writeParam(param::kSslType, sslTypeBtn_.getToggleState() ? 1.0f : 0.0f);
        syncEqModeUI(2, sslTypeBtn_.getToggleState());
        invalidateEqCurve();
    };
    eqSslPane_.addAndMakeVisible(sslTypeBtn_);

    // 5d. Neve 1073 3-Band Console EQ (stepped, detented)
    {
        static constexpr const char* kHpfL[5] = {"OUT", "50 Hz", "80 Hz", "160 Hz", "300 Hz"};
        static constexpr const char* kLfL[4]  = {"35 Hz", "60 Hz", "110 Hz", "220 Hz"};
        static constexpr const char* kMidL[6] = {"360 Hz", "700 Hz", "1.6 kHz", "3.2 kHz", "4.8 kHz", "7.2 kHz"};
        const juce::Colour neveCream{0xffe9dfc9};
        kNeveHpf_     = &addKnob(eqNevePane_, param::kNeveHpf,     "HPF",     neveCream, false, "",    0, false, false, "neveGrey");
        kNeveLfFreq_  = &addKnob(eqNevePane_, param::kNeveLfFreq,  "LF FREQ", neveCream, false, "",    0, false, false, "neveGrey");
        kNeveLfGain_  = &addKnob(eqNevePane_, param::kNeveLfGain,  "LF GAIN", neveCream, true,  " dB", 0, false, false, "neveBlue");
        kNeveMidFreq_ = &addKnob(eqNevePane_, param::kNeveMidFreq, "MID FREQ", neveCream, false, "",   0, false, false, "neveGrey");
        kNeveMidGain_ = &addKnob(eqNevePane_, param::kNeveMidGain, "MID GAIN", neveCream, true, " dB", 0, false, false, "neveBlue");
        kNeveHfGain_  = &addKnob(eqNevePane_, param::kNeveHfGain,  "HF GAIN", neveCream, true,  " dB", 0, false, false, "neveBlue");
        kNeveInput_   = &addKnob(eqNevePane_, param::kNeveInput,   "INPUT",   neveCream, true,  " dB", 1, false, false, "neveRed");
        kNeveOut_     = &addKnob(eqNevePane_, param::kNeveOut,     "OUTPUT",  neveCream, true,  " dB", 1, false, false, "neveRed");
        kNeveHpf_->customFormat     = [](float v) { return juce::String(kHpfL[std::clamp(static_cast<int>(std::lround(v)), 0, 4)]); };
        kNeveLfFreq_->customFormat  = [](float v) { return juce::String(kLfL[std::clamp(static_cast<int>(std::lround(v)), 0, 3)]); };
        kNeveMidFreq_->customFormat = [](float v) { return juce::String(kMidL[std::clamp(static_cast<int>(std::lround(v)), 0, 5)]); };
        kNeveHpf_->slider->getProperties().set("steps", 5);
        kNeveLfFreq_->slider->getProperties().set("steps", 4);
        kNeveMidFreq_->slider->getProperties().set("steps", 6);
        kNeveLfGain_->slider->getProperties().set("steps", 17);
        kNeveMidGain_->slider->getProperties().set("steps", 13);
        kNeveHfGain_->slider->getProperties().set("steps", 17);
        for (auto* k : {kNeveHpf_, kNeveLfFreq_, kNeveLfGain_, kNeveMidFreq_, kNeveMidGain_, kNeveHfGain_, kNeveInput_, kNeveOut_})
            wireInstantEqKnob(k);
        setupToggle(eqNevePane_, neveInBtn_, param::kEqSecOn, juce::Colour{0xffe8654f}, "sslPush");
        neveInBtn_.onClick = [this] { invalidateEqCurve(); };
    }

    // Shared EQ header bar controls (always on top of the 3 panes)
    eqFlatBtn_.getProperties().set("btnStyle", "ghost");
    eqFlatBtn_.setColour(juce::TextButton::textColourOffId, palette::kTextSecondary);
    eqFlatBtn_.onClick = [this] {
        auto& a = processor_.getAPVTS();
        const int mode = std::clamp(static_cast<int>(std::lround(*a.getRawParameterValue(param::kEqMode))), 0, 3);
        std::vector<ParamValue> values;
        auto zero = [&](const char* id) {
            auto* prm = a.getParameter(id);
            values.push_back({prm, prm->convertTo0to1(0.0f)});
        };
        if (preEqShown_) {
            for (auto* id : param::kPreEqGain) zero(id);
        } else if (mode == 0) {
            for (int i = 0; i < 9; ++i) zero(param::kEqBand[i]);
        } else if (mode == 1) {
            zero(param::kApiLfGain); zero(param::kApiLmfGain); zero(param::kApiHmfGain); zero(param::kApiHfGain); zero(param::kApiOut);
        } else if (mode == 3) {
            zero(param::kNeveLfGain); zero(param::kNeveMidGain); zero(param::kNeveHfGain);
            zero(param::kNeveInput); zero(param::kNeveOut);
        } else {
            zero(param::kSslLfGain); zero(param::kSslLmfGain); zero(param::kSslHmfGain); zero(param::kSslHfGain);
        }
        setAsGesture(std::move(values));
        invalidateEqCurve();
    };
    eqMain_.addAndMakeVisible(eqFlatBtn_);

    // Precompute log-spaced EQ curve frequency grid once (20 Hz .. 20 kHz)
    {
        constexpr double kMinHz = 20.0;
        constexpr double kMaxHz = 20000.0;
        const double logRatio = std::log(kMaxHz / kMinHz);
        for (int i = 0; i < kEqCurvePoints; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(kEqCurvePoints - 1);
            eqCurveFreqs_[static_cast<size_t>(i)] = static_cast<float>(kMinHz * std::exp(t * logRatio));
        }
    }

    eqModeSel_.onModeSelected = [this](int mode) {
        writeParam(param::kEqMode, static_cast<float>(mode));
        const bool isG = *processor_.getAPVTS().getRawParameterValue(param::kSslType) >= 0.5f;
        syncEqModeUI(mode, isG);
        invalidateEqCurve();
        canvas_.repaint();
    };
    eqMain_.addAndMakeVisible(eqModeSel_);
    eqFlatBtn_.toFront(false);
    eqModeSel_.toFront(false);

    syncEqModeUI(std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kEqMode))), 0, 3),
                 *apvts.getRawParameterValue(param::kSslType) >= 0.5f);

    // 6. POST-FX PAGE (DLY + REV)
    setupToggle(postFxTimePage_, dlyPingPongBtn_, param::kDlyPingPong, palette::kTextPrimary, "metalToggle");
    setupToggle(postFxTimePage_, dlySyncBtn_, param::kDlySync, palette::kAmber, "metalToggle");
    dlySyncBtn_.setTooltip("DELAY SYNC: on = the echo follows the host tempo and the note value. Off = the TIME knob or TAP");
    if (auto* noteP = dynamic_cast<juce::AudioParameterChoice*>(processor_.getAPVTS().getParameter(param::kDlyNote)))
        dlyNoteBox_.addItemList(noteP->choices, 1);
    dlyNoteBox_.setTooltip("DELAY NOTE: time between echoes as a note value. Used while SYNC is on");
    dlyNoteBox_.setComponentID(param::kDlyNote);
    postFxTimePage_.addAndMakeVisible(dlyNoteBox_);
    comboAttachments_.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor_.getAPVTS(), param::kDlyNote, dlyNoteBox_));
    kDlyMix_   = &addKnob(postFxTimePage_, param::kDlyMix,   "MIX",      palette::kTextPrimary, false, "%",   0, false, true);
    kDlyDuck_  = &addKnob(postFxTimePage_, param::kDlyDuck,  "DUCK",     palette::kTextPrimary, false, "%",   0, false, true);
    kDlyFb_    = &addKnob(postFxTimePage_, param::kDlyFb,    "FEEDBACK", palette::kTextPrimary, false, "%",   0, false, true);
    kDlyTone_  = &addKnob(postFxTimePage_, param::kDlyTone,  "TONE",     palette::kTextPrimary, false, "",    1, false, true);
    kDlyTime_  = &addKnob(postFxTimePage_, param::kDlyTime,  "TIME",     palette::kTextPrimary, false, " ms", 0, false, true);
    kDlyDrive_ = &addKnob(postFxTimePage_, param::kDlyDrive, "TAPE SAT", palette::kTextPrimary, false, "",    1, false, true);
    setupToggle(postFxTimePage_, dlyOnBtn_, param::kDlyOn, palette::kTeal, "footswitch");
    dlyOnBtn_.getProperties().set("ledPos", "top");

    dlyTapBtn_.getProperties().set("btnStyle", "footswitch");
    dlyTapBtn_.getProperties().set("ledPos", "top");
    dlyTapBtn_.getProperties().set("accent", palette::kAmber.toString());
    dlyTapBtn_.onClick = [this] { handleTapTempo(); };
    postFxTimePage_.addAndMakeVisible(dlyTapBtn_);

    if (auto* mode = dynamic_cast<juce::AudioParameterChoice*>(processor_.getAPVTS().getParameter(param::kRevMode)))
        revModeBox_.addItemList(mode->choices, 1);
    revModeBox_.setTooltip("REVERB TYPE. The SHIMMER knob of this pedal works only with Legacy");
    revModeBox_.setComponentID(param::kRevMode);
    postFxTimePage_.addAndMakeVisible(revModeBox_);
    comboAttachments_.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor_.getAPVTS(), param::kRevMode, revModeBox_));
    kRevDuck_ = &addKnob(postFxTimePage_, param::kRevDuck, "DUCK", palette::kTextPrimary, false, "%", 0, false, false, "miniTrim");
    kRevMix_     = &addKnob(postFxTimePage_, param::kRevMix,     "MIX",     palette::kTextPrimary, false, "%",   0, false, false, "miniTrim");
    kRevDecay_   = &addKnob(postFxTimePage_, param::kRevDecay,   "DECAY",   palette::kTextPrimary, false, "",    1, false, false, "miniTrim");
    kRevLowCut_  = &addKnob(postFxTimePage_, param::kRevLowCut,  "LO CUT",  palette::kTextPrimary, false, " Hz", 0, false, false, "miniTrim");
    kRevHighCut_ = &addKnob(postFxTimePage_, param::kRevHighCut, "HI CUT",  palette::kTextPrimary, false, " Hz", 0, false, false, "miniTrim");
    // The old pedal of REVERB has no room for the common sizes between its two rows; 16-ui-post redraws it.
    for (auto* k : {kRevMix_, kRevDecay_, kRevLowCut_, kRevHighCut_}) {
        k->title->setFont(tokens::typography::displayFont(11.5f, true, 0.065f));
        k->value->setFont(tokens::typography::monoFont(10.0f, true));
    }
    kRevShimmer_ = &addKnob(postFxTimePage_, param::kRevShimmer, "SHIMMER", palette::kViolet,      false, "%",   0, false, true,  "hexBezel");
    setupToggle(postFxTimePage_, revDarkBtn_, param::kRevDark, palette::kViolet, "metalToggle");
    setupToggle(postFxTimePage_, revOnBtn_, param::kRevOn, palette::kViolet, "footswitch");
    revOnBtn_.getProperties().set("ledPos", "right");

    // ---- Zone 4: Floating Bottom Rig Quick-Switcher ----
    canvas_.addAndMakeVisible(rigSwitcher_);
    rigSwitcher_.onSelectAmp = [this](int ampIdx) {
        writeParam(param::kAmpChannel, static_cast<float>(ampIdx));
        const bool linked = *processor_.getAPVTS().getRawParameterValue(param::kAmpCabLink) >= 0.5f;
        // R101: LINK swaps the cabinets of the amps only. A microphone or an IR of the user stays, also while its file is read or missing.
        const auto cabA = processor_.getCabSlotInfo(0);
        const auto lostInCabA = [this] {
            const juce::String side = processor_.getAbStatus().active == 0 ? "RIG A " : "RIG B ";
            const auto missing = processor_.getMissingFiles();
            return std::any_of(missing.begin(), missing.end(), [&side](const auto& m) { return m.places.contains("CAB A") || m.places.contains(side + "CAB A"); });
        };
        const bool chosen = cabA.isCustomIr || cabA.builtinPreset >= DualCabIR::kNumComputedPresets || processor_.isCabIrLoadPending(0);
        if (linked && !chosen && !lostInCabA()) {
            processor_.loadBuiltinCab(0, ampIdx); // not selectCabPreset(): for BUZZ it would bring back the last IR, and that one stays
            cabABuiltinBox_.setSelectedId(ampIdx + 1, juce::dontSendNotification);
        }
        refreshRigLabels();
    };
    rigSwitcher_.onSelectCab = [this](int cabIdx) {
        processor_.selectCabPreset(0, cabIdx);
        cabABuiltinBox_.setSelectedId(cabIdx + 1, juce::dontSendNotification);
        refreshRigLabels();
    };
    rigSwitcher_.onToggleLink = [this] { flipParam(param::kAmpCabLink); };

    // ---- Zone 5: Footer Utility Bar + Floating Tuner Overlay ----
    styleGhost(footerTunerBtn_, palette::kTextSecondary);
    footerTunerBtn_.setClickingTogglesState(true);
    footerTunerBtn_.onClick = [this] {
        showOverlay(footerTunerBtn_.getToggleState() ? Overlay::Tuner : Overlay::None);
    };

    setupToggle(canvas_, tunerMuteBtn_, param::kTunerMute, palette::kCrimson, "ghost");
    tunerMuteBtn_.setColour(juce::TextButton::textColourOffId, palette::kTextSecondary);
    tunerMuteBtn_.setColour(juce::TextButton::textColourOnId, palette::kCrimson);

    styleGhost(footerTapBtn_, palette::kTextSecondary);
    footerTapBtn_.onClick = [this] { handleTapTempo(); };

    footerBpmLabel_.setFont(tokens::typography::monoFont(10.5f, true));
    footerBpmLabel_.setColour(juce::Label::textColourId, palette::kTextSecondary);
    footerBpmLabel_.setJustificationType(juce::Justification::centredLeft);
    canvas_.addAndMakeVisible(footerBpmLabel_);

    rigSummaryLabel_.setColour(juce::Label::textColourId, palette::kTextMuted);
    rigSummaryLabel_.setJustificationType(juce::Justification::centredLeft);
    canvas_.addAndMakeVisible(rigSummaryLabel_);

    canvas_.addChildComponent(tunerOverlay_);
    tunerOverlay_.onClose = [this] { showOverlay(Overlay::None); };

    // ---- 16-tabs: DRIVE (Grind, Fuzz) ----
    setupDriveTab();
    // ---- CAB page 2: Align (11-cab-align) ----
    for (const auto& [control, run, tip] : {
             std::tuple{"align", &BuzzRigProcessor::measureCabAlignment, "cabAlign"},
             std::tuple{"apply", &BuzzRigProcessor::applyCabAlignment, "cabAlignApply"},
             std::tuple{"levels", &BuzzRigProcessor::matchCabLevels, "cabLevels"},
             std::tuple{"undo", &BuzzRigProcessor::undoCabAlignment, "cabAlignUndo"}})
        if (auto* b = dynamic_cast<juce::TextButton*>(alignCard_.control(control))) {
            b->setClickingTogglesState(false);
            b->setTooltip(tips::forControl(tip));
            b->onClick = [this, run = run] { (processor_.*run)(); refreshAlignCard(); showStatus(processor_.getLastStatusMessage()); };
        }
    if (auto* reference = dynamic_cast<EffectCard::Segments*>(alignCard_.control("reference"))) { // no parameter: what ALIGN looks at
        reference->setTooltip(tips::forControl("cabAlignRef"));
        reference->onChange = [this](int i) { processor_.setCabAlignReference(i - 1); refreshAlignCard(); };
    }
    if (auto* text = dynamic_cast<TextReadout*>(alignCard_.control("result"))) text->setColumns();
    refreshAlignCard();
    setupIrSlots();
    setupIrBall();

    setupSectionButton(preFxPage_, preFxSecBtn_, BuzzRigProcessor::Area::PreFx, palette::kGold);
    setupSectionButton(pitchPage_, pitchSecBtn_, BuzzRigProcessor::Area::Pitch, palette::kGold);
    setupSectionButton(modPage_, modSecBtn_, BuzzRigProcessor::Area::Mod, palette::kTeal);

    // ---- PITCH: SUB (21-sub-block) ----
    setupSynthTab();
    kSub_ = &addKnob(pitchPedals_, param::kSubLevel, "SUB", palette::kEmerald, false, " %", 0, false, true, "apiStepped");
    kAir_ = &addKnob(pitchPedals_, param::kAirMix, "AIR", palette::kEmerald, false, " %", 0, false, true, "apiStepped");

    // ---- CREATIVE: Glitch (17-glitch-int), Radio (15-radio-int) ----
    for (const auto& [control, id] : {std::pair{"mode", param::kGlitchMode}, std::pair{"rate", param::kGlitchRate}, std::pair{"grain_len", param::kGlitchGrain},
                                      std::pair{"pitch_drop", param::kGlitchPitch}, std::pair{"chaos", param::kGlitchChaos}, std::pair{"filter", param::kGlitchFilter},
                                      std::pair{"mix", param::kGlitchMix}, std::pair{"sync_daw", param::kGlitchSync}, std::pair{"bypass", param::kGlitchBypass},
                                      std::pair{"free_bpm", param::kGlitchBpm}, std::pair{"smooth", param::kGlitchSmooth}, std::pair{"seed", param::kGlitchSeed}})
        connectControl(glitchCard_, control, id);
    refreshGlitchCard();
    for (const auto& [control, id] : {std::pair{"on", param::kCloudOn}, std::pair{"density", param::kCloudDensity}, std::pair{"size", param::kCloudSize},
                                      std::pair{"spread", param::kCloudSpread}, std::pair{"mix", param::kCloudMix}}) // 25-cloud
        connectControl(cloudCard_, control, id);
    refreshCloudCard();
    for (const auto& [control, id] : {std::pair{"low_cut", param::kRadioLowCut}, std::pair{"high_cut", param::kRadioHighCut},
                                      std::pair{"drive", param::kRadioDrive}, std::pair{"mix", param::kRadioMix}, std::pair{"mode", param::kRadioMode},
                                      std::pair{"noise", param::kRadioNoise}, std::pair{"mono", param::kRadioMono}, std::pair{"bypass", param::kRadioBypass}})
        connectControl(radioCard_, control, id);
    refreshRadioCard();
    setupMultivoicer();

    // ---- POST-FX: CHORD HOLD (25-freeze) ----
    postFxPages_.page(2).addAndMakeVisible(chordHoldCard_);
    for (const auto& [control, id] : {std::pair{"on", param::kSfreezeOn}, std::pair{"hold", param::kSfreezeHold}, std::pair{"level", param::kSfreezeLevel},
                                      std::pair{"attack", param::kSfreezeAttack}, std::pair{"release", param::kSfreezeRelease}})
        connectControl(chordHoldCard_, control, id);
    refreshChordHoldCard();

    // ---- CREATIVE: Bitcrusher (26-crush) ----
    for (const auto& [control, id] : {std::pair{"on", param::kCrushOn}, std::pair{"bits", param::kCrushBits},
                                      std::pair{"rate", param::kCrushRate}, std::pair{"mix", param::kCrushMix}})
        connectControl(crushCard_, control, id);
    refreshCrushCard();

    setupModTab();

    setupPreFx();
    setupTranceGate();

    // ---- POST-FX: Shimmer & Freeze ----
    bindCombo(postFxTimePage_, shimmerPitchBox_, param::kShimmerPitch);
    setupToggle(postFxTimePage_, shimmerOnBtn_, param::kShimmerOn, palette::kViolet, "footswitch");
    setupToggle(postFxTimePage_, shimmerFreezeBtn_, param::kShimmerFreeze, palette::kCyan, "footswitch");
    shimmerOnBtn_.getProperties().set("ledPos", "top");
    shimmerFreezeBtn_.getProperties().set("ledPos", "top");
    kShimDecay_ = &addKnob(postFxTimePage_, param::kShimmerDecay,   "DECAY",   palette::kViolet, false, " s",  1, false, false, "miniTrim");
    kShimDamp_  = &addKnob(postFxTimePage_, param::kShimmerDamping, "DAMPING", palette::kViolet, false, " Hz", 0, false, false, "miniTrim");
    kShimDuck_  = &addKnob(postFxTimePage_, param::kShimmerDuck,    "DUCK",    palette::kViolet, false, "%",   0, false, false, "miniTrim");
    kShimMix_   = &addKnob(postFxTimePage_, param::kShimmerMix,     "MIX",     palette::kViolet, false, "%",   0, false, false, "miniTrim");

    // ---- POST-FX pages (PageSwitch) and Tremolo (23-tremolo) ----
    // 16-ui-tract: the canvas art belongs to page 1 of its tab
    for (auto* pages : {&ampPages_, &cabPages_, &creativePages_})
        pages->onChange = [this](int) {
            refreshGlassAmp();
            refreshLearnLayer();
            canvas_.repaint();
        };

    postFxPages_.onChange = [this](int) {
        tgSteps_.endGestures(); // a page switch ends a step drag, nothing else is closed
        refreshTremoloUI();
        refreshReverseUI();
        refreshLearnLayer();
        canvas_.repaint();
    };

    bindCombo(postFxModPage_, tremModeBox_, param::kTremMode);
    tremModeBox_.setTooltip("TREMOLO MODE: Standard moves the volume, Harmonic moves lows and highs in turns, Stereo moves left and right apart by PHASE");
    bindCombo(postFxModPage_, tremShapeBox_, param::kTremShape);
    tremShapeBox_.setTooltip("TREMOLO SHAPE: how the level moves. Sine is smooth, Square switches, Saw fades out and jumps back");
    bindCombo(postFxModPage_, tremNoteBox_, param::kTremNote);
    tremNoteBox_.setTooltip("TREMOLO NOTE: length of one swing as a note value. Used while SYNC is on");
    setupToggle(postFxModPage_, tremSyncBtn_, param::kTremSync, palette::kAmber, "metalToggle");
    tremSyncBtn_.setComponentID(param::kTremSync);
    tremSyncBtn_.setTooltip("TREMOLO SYNC: on = follows the host tempo and the note value. Off = the RATE knob");
    setupToggle(postFxModPage_, tremOnBtn_, param::kTremOn, palette::kTeal, "footswitch");
    tremOnBtn_.setComponentID(param::kTremOn);
    tremOnBtn_.getProperties().set("ledPos", "top");
    tremOnBtn_.setTooltip("TREMOLO on / off");
    kTremRate_  = &addKnob(postFxModPage_, param::kTremRate,  "RATE",  palette::kTeal, false, " Hz", 2, false, true);
    kTremDepth_ = &addKnob(postFxModPage_, param::kTremDepth, "DEPTH", palette::kTeal, false, "%",   0, false, true);
    kTremPhase_ = &addKnob(postFxModPage_, param::kTremPhase, "PHASE", palette::kTeal, false,
                           juce::String::fromUTF8("\xc2\xb0"), 0, false, true);
    kTremRate_->slider->setTooltip("RATE: swings per second. Used while SYNC is off");
    kTremDepth_->slider->setTooltip("DEPTH: how far the level drops. 100 % = down to silence");
    kTremPhase_->slider->setTooltip("PHASE: how far the right channel runs ahead of the left. Only in Stereo mode");
    for (auto* k : {kTremRate_, kTremDepth_, kTremPhase_})
        k->slider->setComponentID(k->paramId);
    refreshTremoloUI();

    // ---- POST-FX page 2: Reverse Delay (23-reverse-delay) ----
    bindCombo(postFxModPage_, rdlNoteBox_, param::kRdlNote);
    rdlNoteBox_.setTooltip("REVERSE NOTE: length of one reversed piece as a note value, 100 to 2000 ms. Used while SYNC is on");
    setupToggle(postFxModPage_, rdlSyncBtn_, param::kRdlSync, palette::kAmber, "metalToggle");
    rdlSyncBtn_.setComponentID(param::kRdlSync);
    rdlSyncBtn_.setTooltip("REVERSE SYNC: on = follows the host tempo and the note value. Off = the TIME knob");
    setupToggle(postFxModPage_, rdlOnBtn_, param::kRdlOn, palette::kTeal, "footswitch");
    rdlOnBtn_.setComponentID(param::kRdlOn);
    rdlOnBtn_.getProperties().set("ledPos", "top");
    rdlOnBtn_.setTooltip("REVERSE DELAY on / off");
    kRdlTime_    = &addKnob(postFxModPage_, param::kRdlTime,    "TIME",     palette::kTeal, false, " ms", 0, false, true);
    kRdlFb_      = &addKnob(postFxModPage_, param::kRdlFb,      "FEEDBACK", palette::kTeal, false, "%",   0, false, true);
    kRdlMix_     = &addKnob(postFxModPage_, param::kRdlMix,     "MIX",      palette::kTeal, false, "%",   0, false, true);
    kRdlLowCut_  = &addKnob(postFxModPage_, param::kRdlLowCut,  "LO CUT",   palette::kTeal, false, " Hz", 0, false, true);
    kRdlHighCut_ = &addKnob(postFxModPage_, param::kRdlHighCut, "HI CUT",   palette::kTeal, false, " Hz", 0, false, true);
    kRdlTime_->slider->setTooltip("TIME: length of one reversed piece. Used while SYNC is off");
    kRdlFb_->slider->setTooltip("FEEDBACK: how many times it repeats. Each repeat is reversed again");
    kRdlMix_->slider->setTooltip("MIX: the guitar keeps its level up to 75 %. 100 % = only the reversed sound");
    kRdlLowCut_->slider->setTooltip("LO CUT: removes lows from the repeats");
    kRdlHighCut_->slider->setTooltip("HI CUT: removes highs from the repeats");
    for (auto* k : {kRdlTime_, kRdlFb_, kRdlMix_, kRdlLowCut_, kRdlHighCut_})
        k->slider->setComponentID(k->paramId);
    refreshReverseUI();

    // ---- EQ: Doubler position ----
    bindCombo(eqMain_, doublerLayoutBox_, param::kDoublerLayout);
    // Read the selection before renaming: afterwards the shown text matches no item and getSelectedId() returns 0.
    const int doublerChoice = doublerLayoutBox_.getSelectedId();
    doublerLayoutBox_.changeItemText(1, "Doubler: after Cab (Legacy)"); // choice names alone do not say what moves
    doublerLayoutBox_.changeItemText(2, "Doubler: end of chain (Studio)");
    doublerLayoutBox_.setSelectedId(doublerChoice, juce::dontSendNotification); // refresh the shown text
    doublerLayoutBox_.setTooltip("Where the DOUBLER stands: right after the CAB, or at the end of the chain after Delay and Reverb");

    // Custom-drawn controls that stand for one parameter are MIDI Learn targets too.
    registerLearnable(rigSwitcher_, param::kAmpChannel);
    registerLearnable(wowTreadle_, param::kWowPedal);
    registerLearnable(wowModeSel_, param::kWowMode);
    registerLearnable(eqModeSel_, param::kEqMode);
    registerLearnable(inputModeSwitch_, param::kStereoIn);
    registerLearnable(sslTypeBtn_, param::kSslType);

    // ---- User presets ----
    presetSaveBtn_.setComponentID("presetSave");
    presetSaveBtn_.setTooltip("SAVE: write the whole rig to a preset file");
    presetSaveBtn_.onClick = [this] { launchPresetChooser(true); };
    presetLoadBtn_.setComponentID("presetLoad");
    presetLoadBtn_.setTooltip("LOAD: open a preset file. MIDI Learn and the window size stay as they are");
    presetLoadBtn_.onClick = [this] { launchPresetChooser(false); };
    canvas_.addAndMakeVisible(presetSaveBtn_);
    canvas_.addAndMakeVisible(presetLoadBtn_);

    // ---- 24-rig-ab ----
    for (auto [button, id, side] : {std::tuple{&rigABtn_, "rigA", 0}, std::tuple{&rigBBtn_, "rigB", 1}}) {
        button->setComponentID(id);
        button->onClick = [this, side = side] { processor_.selectAbSide(side); refreshAbUI(); };
    }
    for (auto [button, id, side] : {std::tuple{&rigCopyAbBtn_, "rigCopyAB", 0}, std::tuple{&rigCopyBaBtn_, "rigCopyBA", 1}}) {
        button->setComponentID(id);
        button->setTooltip("Copy rig " + juce::String(side == 0 ? "A to B" : "B to A") + ": knobs, NAM and IR. Asks first if rig " + (side == 0 ? "B" : "A") + " is in use");
        button->onClick = [this, side = side] { copyRig(side); };
    }
    rigCopyPanel_.onCancel = [this] { showOverlay(Overlay::None); };
    rigCopyPanel_.onCopy = [this] {
        if (!rigCopyPanel_.isVisible()) return; // the question has been taken back
        const auto plan = rigCopyPlan_;
        showOverlay(Overlay::None);
        if (!processor_.copyAbSide(plan)) showStatus(processor_.getLastStatusMessage());
        refreshAbUI();
    };
    canvas_.addChildComponent(rigCopyPanel_);
    for (auto* b : {&rigABtn_, &rigBBtn_, &rigCopyAbBtn_, &rigCopyBaBtn_}) {
        b->setHasFocusOutline(true);
        canvas_.addAndMakeVisible(b);
    }
    presetKindLabel_.setComponentID("presetKind");
    presetKindLabel_.setFont(tokens::typography::monoFont(tokens::typography::size::status));
    presetKindLabel_.setColour(juce::Label::textColourId, tokens::text::secondary);
    presetKindLabel_.setJustificationType(juce::Justification::centred);
    presetKindLabel_.setMinimumHorizontalScale(0.8f);
    presetKindLabel_.setInterceptsMouseClicks(false, false);
    canvas_.addAndMakeVisible(presetKindLabel_);
    rigAbLabel_.setComponentID("rigAbInfo");
    rigAbLabel_.setFont(tokens::typography::monoFont(10.5f));
    rigAbLabel_.setMinimumHorizontalScale(0.8f);
    canvas_.addAndMakeVisible(rigAbLabel_);

    // ---- MIDI Learn, readouts, scale ----
    canvas_.addAndMakeVisible(statusStrip_);
    midiLearnBtn_.setClickingTogglesState(true);
    midiLearnBtn_.setComponentID("midiLearn");
    midiLearnBtn_.setTooltip("MIDI LEARN: click a framed control, then move a controller. A right-click on a frame removes its controller. CC 1 and CC 11 always move BEND");
    midiLearnBtn_.onClick = [this] { setMidiLearnActive(midiLearnBtn_.getToggleState()); };
    canvas_.addAndMakeVisible(midiLearnBtn_);
    learnLayer_.onPick = [this](const juce::String& id, bool forget) {
        if (forget) processor_.getMidiLearn().forget(id); else processor_.getMidiLearn().arm(id);
        refreshLearnLayer();
    };
    canvas_.addChildComponent(learnLayer_);
    uiScaleBtn_.setComponentID("uiScale");
    uiScaleBtn_.setTooltip("Window size: Fit for this screen, or 100 to 200 %. It changes no sound");
    uiScaleBtn_.onClick = [this] {
        uiScaleMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&uiScaleBtn_),
                                    [safe = juce::Component::SafePointer<BuzzRigEditor>(this)](int choice) {
                                        if (safe != nullptr) safe->chooseUiScale(choice);
                                    });
    };
    canvas_.addAndMakeVisible(uiScaleBtn_);

    missingBtn_.setComponentID("missingOpen");
    missingBtn_.setTooltip("NAM models or IRs of this project are not where it says. Click to see them and to show where they are now");
    missingBtn_.onClick = [this] { showOverlay(Overlay::MissingFiles); };
    noticesBtn_.onOpen = [this] { showOverlay(Overlay::Notices); };
    canvas_.addChildComponent(missingBtn_);
    canvas_.addChildComponent(missingPanel_);
    missingPanel_.onFolder = [this] { launchRelinkChooser(nullptr); };
    missingPanel_.onLocate = [this](const MissingFile& m) { launchRelinkChooser(&m); };
    missingPanel_.onUse = [this](const MissingFile& m) { processor_.confirmRelink(m); };
    missingPanel_.onStop = [this] {
        processor_.cancelRelink();
        missingShown_ = ~processor_.getMissingFilesRevision();
    };
    missingPanel_.onClose = [this] { showOverlay(Overlay::None); };

    for (auto* b : {&presetPrevBtn_, &presetNextBtn_, &presetSaveBtn_, &presetLoadBtn_, &midiLearnBtn_, &uiScaleBtn_})
        b->setHasFocusOutline(true);

    // 16-tooltips-fill: controls without a parameter; those of a parameter get their text in registerLearnable()
    for (const auto& [c, id] : std::initializer_list<std::pair<juce::Component*, const char*>>{
             {&presetPrevBtn_, "presetPrev"}, {&presetNextBtn_, "presetNext"}, {&footerTunerBtn_, "footerTuner"},
             {&footerTapBtn_, "footerTap"}, {&footerBpmLabel_, "footerBpm"}, {&dlyTapBtn_, "dlyTap"}, {&eqFlatBtn_, "eqFlat"},
             {&ampLoadBtn_, "ampLoad"}, {&ampClearNamBtn_, "ampClearNam"},
             {&cabABuiltinBox_, "cabA"}, {&cabAPrevBtn_, "cabAPrevNext"}, {&cabANextBtn_, "cabAPrevNext"},
             {&cabAClearIrBtn_, "cabAClearIr"},
             {&cabBBuiltinBox_, "cabB"}, {&cabBPrevBtn_, "cabBPrevNext"}, {&cabBNextBtn_, "cabBPrevNext"},
             {&cabBClearIrBtn_, "cabBClearIr"}})
        tips::fill(*c, tips::forControl(id));

    switchTab(ActiveTab::Amp);
    refreshDoublerUI();
    refreshBoostUI();
    refreshInputLearnUI();
    refreshRigLabels();
    refreshAbUI();
    setUiScale(processor_.getUiScalePercent());
    refreshStatusStrip();
    embedSliderBoxFonts(*this, tokens::typography::monoFont(tokens::typography::size::value));
    ringCombos(*this);
    for (const auto& [component, id] : learnables_)
        if (auto* prm = apvts.getParameter(id); prm != nullptr && component->getTitle().isEmpty()) component->setTitle(prm->getName(64));
    refreshHeldPedals();
    for (auto* knob : irSlotsCard_.getChildren()) // three knobs side by side in a strip: "20000 Hz" needs a smaller type
        if (dynamic_cast<juce::Slider*>(knob) != nullptr)
            for (auto* part : knob->getChildren())
                if (auto* box = dynamic_cast<juce::Label*>(part)) {
                    box->setFont(tokens::typography::monoFont(11.5f));
                    box->setBorderSize({0, 0, 0, 0});
                    box->setWantsKeyboardFocus(false); // Return on the knob opens it
                }
    startTimerHz(30);
}

BuzzRigEditor::~BuzzRigEditor() {
    stopTimer();
    // A drag may still be running: its gesture ends here, while the attachments are alive.
    tgSteps_.endGestures();
    wowDrag_.end();
    micDrag_.end();
    const std::function<void(juce::Component&)> release = [&release](juce::Component& c) {
        for (auto* child : c.getChildren()) {
            if (auto* knob = dynamic_cast<RigSlider*>(child)) knob->endDrag();
            release(*child);
        }
    };
    release(canvas_);
    processor_.cancelInputLearn(); // 23-autogain: closing the window cancels the measurement
    processor_.setInputLearnHold(false);
    processor_.getMidiLearn().disarm();
    processor_.getAPVTS().state.removeListener(this);
    editorClosing_ = true; // a still-open offer dialog is dismissed without answering (the offer stays pending)
    if (ampCabOfferDialog_ != nullptr)
        ampCabOfferDialog_->exitModalState(0);
    processor_.removeChangeListener(this);
    cardSliderAttachments_.clear();
    sectionAttachments_.clear();
    btnAttachments_.clear();
    comboAttachments_.clear();
    knobs_.clear();
    setLookAndFeel(nullptr);
}

// ============================================================================
// Helpers
// ============================================================================

BuzzRigEditor::KnobUnit& BuzzRigEditor::addKnob(
    juce::Component& parent, const juce::String& paramId, const juce::String& title,
    juce::Colour accent, bool bipolar, const juce::String& suffix, int decimals,
    bool verticalFader, bool hardwareStyle, const juce::String& knobStyle, std::unique_ptr<RigSlider> slider) {
    auto k = std::make_unique<KnobUnit>();
    k->paramId = paramId;
    k->suffix = suffix;
    k->decimals = decimals;
    k->isLinearVertical = verticalFader;

    k->slider = slider != nullptr ? std::move(slider) : std::make_unique<RigSlider>();
    if (verticalFader) {
        k->slider->setSliderStyle(juce::Slider::LinearVertical);
    } else {
        k->slider->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k->slider->setRotaryParameters(juce::MathConstants<float>::pi * 1.22f,
                                       juce::MathConstants<float>::pi * 2.78f, true);
    }
    k->slider->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    k->slider->getProperties().set("accent", accent.toString());
    k->slider->getProperties().set("bipolar", bipolar);
    const juce::String resolvedStyle = knobStyle.isNotEmpty()
                                           ? knobStyle
                                           : (hardwareStyle ? "hexGain" : "apiStepped");
    k->slider->getProperties().set("knobStyle", resolvedStyle);
    if (auto* prm = processor_.getAPVTS().getParameter(paramId))
        k->slider->setDoubleClickReturnValue(true, prm->convertFrom0to1(prm->getDefaultValue()));
    parent.addAndMakeVisible(*k->slider);

    // The EQ racks keep their look (R59): their knobs stand too close for the common sizes.
    const bool rack = verticalFader || resolvedStyle == "apiFluted" || resolvedStyle == "apiFreq"
                      || resolvedStyle.startsWith("ssl") || resolvedStyle.startsWith("neve");
    k->title = std::make_unique<juce::Label>();
    k->title->setText(title, juce::dontSendNotification);
    k->title->setJustificationType(juce::Justification::centred);
    k->title->setFont(tokens::typography::displayFont(rack ? 11.5f : tokens::typography::size::caption, true, rack ? 0.065f : 0.05f));
    k->title->setColour(juce::Label::textColourId, hardwareStyle ? tokens::text::primary : tokens::text::secondary);
    parent.addAndMakeVisible(*k->title);

    k->value = std::make_unique<juce::Label>();
    k->value->setJustificationType(juce::Justification::centred);
    k->value->setFont(tokens::typography::monoFont(rack ? 10.0f : tokens::typography::size::value, true));
    k->value->setColour(juce::Label::textColourId, tokens::text::primary);
    parent.addAndMakeVisible(*k->value);

    k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor_.getAPVTS(), paramId, *k->slider);

    knobs_.push_back(std::move(k));
    KnobUnit* unit = knobs_.back().get();
    unit->value->setEditable(false, true, false); // double-click the readout to type a value
    unit->value->onTextChange = [this, unit] { typeKnobValue(unit->paramId, unit->value->getText()); };
    unit->value->onEditorHide = [this, unit] {
        if (unit->value->getProperties().getWithDefault("temporary", false)) {
            unit->value->getProperties().remove("temporary");
            unit->value->setVisible(false);
        }
    };
    unit->slider->onTypeValue = [this, unit] { openValueEditor(*unit); };
    unit->slider->onContextMenu = [this, unit] { showKnobMenu(*unit); };
    registerLearnable(*unit->slider, paramId);
    return *unit;
}

void BuzzRigEditor::placeKnob(KnobUnit& k, int x, int y, int w, int h, bool showValue, bool showTitle) {
    k.title->setVisible(showTitle);
    if (showTitle)
        k.title->setBounds(x - 14, y - 16, w + 28, 14);
    k.slider->setBounds(x, y, w, h);
    k.value->setVisible(showValue);
    if (showValue)
        k.value->setBounds(x - 14, y + h + 2, w + 28, 15);
}

void BuzzRigEditor::setupToggle(juce::Component& parent, juce::TextButton& btn,
                                     const char* paramId, juce::Colour accent,
                                     const juce::String& btnStyle) {
    btn.setClickingTogglesState(true);
    btn.setColour(juce::TextButton::textColourOffId, palette::kTextMuted);
    btn.setColour(juce::TextButton::textColourOnId, palette::kTextPrimary);
    btn.getProperties().set("accent", accent.toString());
    if (btnStyle.isNotEmpty())
        btn.getProperties().set("btnStyle", btnStyle);
    btn.setHasFocusOutline(true);
    parent.addAndMakeVisible(btn);
    btnAttachments_.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor_.getAPVTS(), paramId, btn));
    registerLearnable(btn, paramId);
}

juce::String BuzzRigEditor::sectionTip(BuzzRigProcessor::Area area) const {
    using Area = BuzzRigProcessor::Area;
    const juce::String name = area == Area::PreFx ? "PRE-FX" : area == Area::Pitch ? "PITCH" : area == Area::Drive ? "DRIVE" : "MOD";
    const juce::String content = area == Area::PreFx ? "Compressor, Trance Gate" : area == Area::Pitch ? "Bend, OCT, SUB, AIR"
                               : area == Area::Drive ? "Pedal NAM, Grit, OD, Dirt, Fuzz, Saw"
                               : processor_.hasPreEqOwnSwitch() ? "Phaser, Flanger, Chorus" : "Phaser, Flanger, Chorus, Pre-EQ";
    return name + " section on / off: " + content;
}

void BuzzRigEditor::setupSectionButton(juce::Component& parent, juce::TextButton& btn, BuzzRigProcessor::Area area,
                                       juce::Colour accent, const juce::String& id, const juce::String& label) {
    using Area = BuzzRigProcessor::Area;
    const juce::String name = label.isNotEmpty() ? label : area == Area::PreFx ? "PRE-FX" : area == Area::Pitch ? "PITCH" : area == Area::Drive ? "DRIVE" : "MOD";
    const bool first = area == Area::PreFx || area == Area::Pitch;
    const auto ids = BuzzRigProcessor::sectionIds(area);
    btn.setClickingTogglesState(true);
    btn.setColour(juce::TextButton::textColourOffId, palette::kTextMuted);
    btn.setColour(juce::TextButton::textColourOnId, palette::kTextPrimary);
    btn.getProperties().set("accent", accent.toString());
    btn.setHasFocusOutline(true);
    btn.setComponentID(id.isNotEmpty() ? id : first ? (area == Area::PreFx ? "secPreFx" : "secPitch") : (area == Area::Drive ? "secDrive" : "secMod"));
    btn.setTooltip(sectionTip(area));
    parent.addAndMakeVisible(btn);
    registerLearnable(btn, ids.own);

    auto* own = processor_.getAPVTS().getParameter(ids.own);
    auto* shared = processor_.getAPVTS().getParameter(ids.shared);
    auto refresh = [&btn, name, own, shared](float) { // the raw APVTS values may still be the old ones in this callback
        const bool pairOn = shared->getValue() >= 0.5f;
        btn.setToggleState(pairOn && own->getValue() >= 0.5f, juce::dontSendNotification);
        btn.setButtonText(name);
    };
    btn.onClick = [this, &btn, area, refresh] {
        processor_.setSectionOn(area, btn.getToggleState());
        refresh(0.0f);
    };
    for (auto* prm : {own, shared})
        sectionAttachments_.push_back(std::make_unique<juce::ParameterAttachment>(*prm, refresh));
    refresh(0.0f);
}

void BuzzRigEditor::connectControl(EffectCard& card, const juce::String& controlId, const char* paramId) {
    auto& apvts = processor_.getAPVTS();
    auto* prm = apvts.getParameter(paramId);
    auto* control = card.control(controlId);
    jassert(prm != nullptr && control != nullptr);
    if (auto* knob = dynamic_cast<RigSlider*>(control)) {
        cardSliderAttachments_.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, paramId, *knob));
        knob->setDoubleClickReturnValue(true, prm->convertFrom0to1(prm->getDefaultValue()));
        knob->onTypeValue = [knob] { knob->showTextBox(); };
        knob->onContextMenu = [this, knob, id = juce::String(paramId)] { showParamMenu(id, *knob, knob->getScreenBounds(), nullptr); };
    } else if (auto* button = dynamic_cast<juce::Button*>(control)) {
        btnAttachments_.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(apvts, paramId, *button));
    } else if (auto* box = dynamic_cast<juce::ComboBox*>(control)) {
        comboAttachments_.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(apvts, paramId, *box));
    } else if (auto* segments = dynamic_cast<EffectCard::Segments*>(control)) {
        connectSegments(*segments, paramId);
        return;
    }
    control->setComponentID(paramId);
    registerLearnable(*control, paramId);
}

void BuzzRigEditor::connectSegments(EffectCard::Segments& control, const char* paramId) {
    auto* prm = processor_.getAPVTS().getParameter(paramId);
    jassert(prm != nullptr && prm->getNumSteps() == control.items().size());
    auto attachment = std::make_unique<juce::ParameterAttachment>(*prm, [&control](float v) { control.setSelectedIndex(juce::roundToInt(v)); });
    control.onChange = [a = attachment.get()](int index) { a->setValueAsCompleteGesture(static_cast<float>(index)); };
    attachment->sendInitialUpdate();
    segmentAttachments_.push_back(std::move(attachment));
    control.setComponentID(paramId);
    registerLearnable(control, paramId);
}

// 10-eq-bypass: what the texts say about MOD and the Pre-EQ follows the law of the rig that plays.
void BuzzRigEditor::refreshPreEqLaw() {
    const bool own = processor_.hasPreEqOwnSwitch();
    if (std::exchange(preEqOwnShown_, own) == own) return;
    preEqOnBtn_.setTooltip(tips::forControl(own ? "preEqOwn" : "preEqLinked"));
    modSecBtn_.setTooltip(sectionTip(BuzzRigProcessor::Area::Mod));
    navBar_.setPreEqInMod(!own);
}

// A card that a section switch holds says so, whatever its own control says.
void BuzzRigEditor::showCard(EffectCard& card, bool sectionRuns, bool on) {
    const auto state = sectionRuns && on ? EffectCard::State::Working : EffectCard::State::Off;
    const juce::String text = pedal::stateText(sectionRuns, on);
    if (card.getState() != state || card.stateText() != text) card.setState(state, sectionRuns ? juce::String() : text);
}

void BuzzRigEditor::refreshGlitchCard() {
    const auto p = processor_.readGlitchParameters();
    const auto state = p.bypass ? EffectCard::State::Off : EffectCard::State::Working;
    if (glitchCard_.getState() != state) glitchCard_.setState(state);
    glitchCard_.control("pitch_drop")->setAlpha(p.mode == GlitchCore::Laser ? 1.0f : 0.45f);

    auto* view = dynamic_cast<EffectCard::StepView*>(glitchCard_.control("steps"));
    const auto step = p.bypass ? std::int64_t{-1} : processor_.getGlitchStep();
    const std::array<std::int64_t, 4> shown{p.mode, static_cast<std::int64_t>(p.seed), juce::roundToInt(p.chaos), step};
    if (view == nullptr || shown == glitchShown_) return;
    glitchShown_ = shown;
    // The sixteen steps around the one that plays: height and colour say what each of them does, as in the satellite.
    const int active = step < 0 ? -1 : static_cast<int>(step % 16);
    std::vector<EffectCard::StepView::Step> steps;
    for (int i = 0; i < view->size(); ++i) {
        using A = GlitchCore::Action;
        switch (GlitchCore::stepAction(p.mode, p.seed, p.chaos, (step < 0 ? 0 : step - active) + i)) {
            case A::Capture: steps.push_back({1.0f, tokens::accent::neonCyan}); break;
            case A::Repeat:
            case A::Jump:    steps.push_back({0.6f, tokens::accent::cyberPurple}); break;
            case A::Reverse: steps.push_back({0.85f, tokens::accent::electricBlue}); break;
            case A::Zap:     steps.push_back({0.8f, tokens::accent::cyberPurple}); break;
            case A::Live:    steps.push_back({0.25f, tokens::accent::neonCyan}); break;
        }
    }
    view->set(std::move(steps), active);
}

// 16-ui-synth-controls: the SYNTH tab.
void BuzzRigEditor::setupSynthTab() {
    auto& apvts = processor_.getAPVTS();
    synthPage_.addAndMakeVisible(synthTab_);
    synthTab_.setComponentID("synthTab");
    const auto id = [](const char* name) { return juce::String(param::kSynthPrefix) + name; };
    for (const auto& [control, name] : {std::pair{&synthTab_.mode, "mode"}, std::pair{&synthTab_.source, "source"},
                                        std::pair{&synthTab_.wave, "osc_wave"}, std::pair{&synthTab_.slope, "slope"}}) {
        connectMode(*control, id(name).toRawUTF8());
    }
    const struct { const char* name; const char* title; const char* suffix; int decimals; } knobs[] = {
        {"cutoff", "CUTOFF", " Hz", 0},   {"resonance", "RESONANCE", "%", 0}, {"env_mod", "ENV MOD", "%", 0},
        {"attack", "ATTACK", " ms", 0},   {"decay", "DECAY", " ms", 0},       {"sustain", "SUSTAIN", "%", 0},
        {"release", "RELEASE", " ms", 0}, {"mix", "MIX", "%", 0}};
    for (size_t i = 0; i < std::size(knobs); ++i) {
        const auto paramId = id(knobs[i].name);
        auto* k = &addKnob(synthTab_, paramId, knobs[i].title, palette::kCyan, false, knobs[i].suffix, knobs[i].decimals, false, true);
        k->slider->setComponentID(paramId);
        if (i == 0)
            k->customFormat = [](float v) { return v >= 1000.0f ? juce::String(v / 1000.0f, 2) + " kHz" : juce::String(juce::roundToInt(v)) + " Hz"; };
        synthTab_.knobs[i] = {k->slider.get(), k->title.get(), k->value.get()};
    }
    // SYNTH ON is the inverse of synth_bypass.
    auto& power = synthTab_.power;
    power.setClickingTogglesState(true);
    power.setColour(juce::TextButton::textColourOffId, palette::kTextSecondary);
    power.setColour(juce::TextButton::textColourOnId, palette::kTextPrimary);
    power.getProperties().set("accent", palette::kCyan.toString());
    power.setComponentID(param::kSynthBypass);
    synthPowerAttachment_ = std::make_unique<juce::ParameterAttachment>(
        *apvts.getParameter(param::kSynthBypass), [&power](float v) { power.setToggleState(v < 0.5f, juce::dontSendNotification); });
    power.onClick = [this] { synthPowerAttachment_->setValueAsCompleteGesture(synthTab_.power.getToggleState() ? 0.0f : 1.0f); };
    synthPowerAttachment_->sendInitialUpdate();
    registerLearnable(power, param::kSynthBypass);
    synthTab_.resized();
    refreshSynthTab();
}

void BuzzRigEditor::refreshSynthTab() {
    const auto p = processor_.readSynthParameters();
    SynthTab::State s;
    s.notes = processor_.synthNotes();
    s.level = p.bypass ? 0.0f : processor_.synthLevel();
    if (s.level <= SynthTab::kSilent) s.level = 0.0f;
    s.cutoff = p.cutoffHz;
    s.resonance = p.resonance;
    s.envMod = p.envMod;
    s.attack = p.attackMs;
    s.decay = p.decayMs;
    s.sustain = p.sustain;
    s.release = p.releaseMs;
    s.mix = p.mix;
    s.wave = p.wave;
    s.mode = static_cast<int>(p.mode);
    s.source = static_cast<int>(p.source);
    s.slope = p.slope24 ? 1 : 0;
    s.transpose = juce::roundToInt(processor_.getAPVTS().getRawParameterValue(param::kTranspose)->load());
    s.on = !p.bypass;
    synthTab_.show(s);
}

void BuzzRigEditor::refreshChordHoldCard() {
    const auto p = processor_.readChordHoldParameters();
    showCard(chordHoldCard_, processor_.getAPVTS().getRawParameterValue(param::kPostFxSecOn)->load() >= 0.5f, p.on);
    if (auto* status = dynamic_cast<HoldStatus*>(chordHoldCard_.control("status")))
        status->setState(HoldStatus::stateOf(p.on, p.hold, processor_.isChordHeld()));
}

void BuzzRigEditor::refreshCloudCard() {
    const auto p = processor_.readCloudParameters();
    const auto state = p.on ? EffectCard::State::Working : EffectCard::State::Off;
    if (cloudCard_.getState() != state) cloudCard_.setState(state);
    if (auto* view = dynamic_cast<GrainCloudView*>(cloudCard_.control("view")); view != nullptr && !view->shows(p.density, p.sizeMs, p.spread, p.on))
        view->setCloud(p.density, p.sizeMs, p.spread, p.on);
}

void BuzzRigEditor::refreshRadioCard() {
    const auto p = processor_.readRadioParameters();
    const auto state = p.bypass ? EffectCard::State::Off : EffectCard::State::Working;
    if (radioCard_.getState() != state) radioCard_.setState(state);

    RadioLoFi probe; // the 1.1 x Low Cut rule stays in the core, and the one of the audio thread is not read from here
    probe.prepare(processor_.getSampleRate() > 0.0 ? processor_.getSampleRate() : 48000.0);
    probe.setParameters(p);
    const float high = probe.effectiveHighCutHz();
    const bool limited = probe.highCutLimited();
    if (auto* band = dynamic_cast<BandReadout*>(radioCard_.control("band")); band != nullptr && !band->shows(p.lowCutHz, high, p.highCutHz, limited))
        band->setBand(p.lowCutHz, high, p.highCutHz, limited);
    if (auto* title = radioCard_.caption("high_cut"))
        title->setColour(juce::Label::textColourId, limited ? tokens::status::clipRed : tokens::text::secondary);
}

// 16-ui-pitch: the large device of the Multivoicer and the row that leads to it.
void BuzzRigEditor::setupMultivoicer() {
    auto& apvts = processor_.getAPVTS();
    pitchPage_.addAndMakeVisible(pitchPedals_);
    pitchPage_.addChildComponent(multivoicer_);
    pitchPedals_.setInterceptsMouseClicks(false, true);
    const auto id = [](const juce::String& name) { return juce::String(param::kMvPrefix) + name; };
    const auto button = [this, &apvts](juce::Button& b, const juce::String& paramId) {
        b.setComponentID(paramId);
        btnAttachments_.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(apvts, paramId, b));
        registerLearnable(b, paramId);
    };
    static constexpr const char* kFields[MultivoicerPanel::kBars] = {"degree", "semitones", "level", "pan", "detune", "delay"};
    for (int k = 0; k < MultivoicerPanel::kVoices; ++k) {
        const auto i = static_cast<size_t>(k);
        const auto voice = "v" + juce::String(k + 1) + "_";
        button(multivoicer_.head[i], id(voice + "on"));
        for (int f = 0; f < MultivoicerPanel::kBars; ++f) {
            auto& bar = multivoicer_.bars[i][static_cast<size_t>(f)];
            const auto paramId = id(voice + kFields[f]);
            auto* prm = apvts.getParameter(paramId);
            jassert(prm != nullptr);
            bar.setComponentID(paramId);
            cardSliderAttachments_.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, paramId, bar));
            bar.textFromValueFunction = [f](double v) { return MultivoicerPanel::words(static_cast<MultivoicerPanel::Field>(f), v); };
            bar.setDoubleClickReturnValue(true, prm->convertFrom0to1(prm->getDefaultValue()));
            bar.onContextMenu = [this, &bar, paramId] { showParamMenu(paramId, bar, bar.getScreenBounds(), nullptr); };
            registerLearnable(bar, paramId);
        }
    }
    connectMode(multivoicer_.key, param::kMvKey);
    connectMode(multivoicer_.scale, param::kMvScale);
    connectMode(multivoicer_.humanize, param::kMvHumanize);
    connectMode(multivoicer_.place, param::kMvPosition);
    for (const auto& [which, paramId, name, unit] : {std::tuple{0, param::kMvMix, "MIX", " %"}, std::tuple{1, param::kMvDetune, "DETUNE ALL", " ct"}}) {
        auto& knob = addKnob(multivoicer_, paramId, name, palette::kEmerald, false, unit, 0, false, true, "apiStepped");
        multivoicer_.adopt(which, *knob.slider, *knob.title, *knob.value);
    }
    multivoicer_.onUseNote = [this](int keyIndex) { writeParam(param::kMvKey, static_cast<float>(keyIndex)); };

    // one parameter, several faces: the harmony lever and the MIDI footswitch share the mode, two switches show "not bypassed"
    const auto attach = [this, &apvts](const char* paramId, std::function<void(float)> shown) {
        mvAttachments_.push_back(std::make_unique<juce::ParameterAttachment>(*apvts.getParameter(paramId), std::move(shown)));
        mvAttachments_.back()->sendInitialUpdate();
        return mvAttachments_.back().get();
    };
    auto* mode = attach(param::kMvMode, [this](float v) {
        const int m = juce::roundToInt(v);
        if (m < 2) mvHarmony_ = m;
        multivoicer_.harmony.setSelectedIndex(mvHarmony_);
        multivoicer_.midiFoot.setToggleState(m == 2, juce::dontSendNotification);
    });
    multivoicer_.harmony.setComponentID(param::kMvMode); // the lever is the control of the mode; MIDI is its footswitch
    multivoicer_.harmony.onChange = [mode](int i) { mode->setValueAsCompleteGesture(static_cast<float>(i)); };
    multivoicer_.midiFoot.onClick = [this, mode] {
        const bool midi = !multivoicer_.midiFoot.getToggleState();
        mode->setValueAsCompleteGesture(static_cast<float>(midi ? 2 : mvHarmony_));
    };
    registerLearnable(multivoicer_.midiFoot, param::kMvMode);
    for (auto* b : {&multivoicer_.onFoot, &mvPower_}) {
        auto* bypass = attach(param::kMvBypass, [b](float v) { b->setToggleState(v < 0.5f, juce::dontSendNotification); });
        b->onClick = [b, bypass] { bypass->setValueAsCompleteGesture(b->getToggleState() ? 1.0f : 0.0f); };
        b->setHasFocusOutline(true);
    }
    multivoicer_.onFoot.setComponentID(param::kMvBypass);
    registerLearnable(multivoicer_.onFoot, param::kMvBypass);
    mvPower_.setComponentID("mvPower");
    mvPower_.setTooltip("Multivoicer on / off, without opening it. It has its own switch: PITCH does not switch it");
    pitchPage_.addAndMakeVisible(mvPower_);
    for (auto [b, name, view] : {std::tuple{&pitchPedalsView_, "pitchViewPedals", 0}, std::tuple{&pitchMultiView_, "pitchViewMulti", 1}}) {
        b->setComponentID(name);
        b->setHasFocusOutline(true);
        b->onClick = [this, view = view] { showPitchView(view); };
        pitchPage_.addAndMakeVisible(b);
    }
    multivoicer_.harmony.setTooltip("DIATONIC: voices follow the key and scale. CHORDAL: each voice is a fixed number of semitones away");
    multivoicer_.useNote.setTooltip("Sets KEY to the last note you played");
    multivoicer_.viewLevel.setTooltip("The screen shows how loud each voice is and where it sits. It switches nothing");
    multivoicer_.viewTime.setTooltip("The screen shows the detune and delay of each voice. It switches nothing");
    pitchPedalsView_.setTooltip("Shows the pedals of PITCH. It switches nothing");
    pitchMultiView_.setTooltip("Shows the Multivoicer. It switches nothing");
    showPitchView(0);
}

void BuzzRigEditor::showPitchView(int view) {
    pitchView_ = view;
    pitchPedals_.setVisible(view == 0);
    multivoicer_.setVisible(view == 1);
    pitchPedalsView_.setToggleState(view == 0, juce::dontSendNotification);
    pitchMultiView_.setToggleState(view == 1, juce::dontSendNotification);
    refreshLearnLayer();
    canvas_.repaint();
}

void BuzzRigEditor::refreshMultivoicerCard() {
    const auto p = processor_.readMultivoicerParameters();
    const auto notes = processor_.getMultivoicerNotes();
    MultivoicerPanel::Sound s;
    s.on = !p.bypass;
    s.mode = static_cast<int>(p.mode);
    const auto read = [this](const char* id) { return processor_.getAPVTS().getRawParameterValue(id)->load(); };
    s.mono = read(param::kMvPosition) < 0.5f && !(read(param::kStereoIn) >= 0.5f && processor_.getMainBusNumInputChannels() >= 2);
    s.played = s.on ? notes.played : -1;
    if (s.played >= 0) mvLastNote_ = s.played;
    s.last = mvLastNote_;
    for (size_t k = 0; k < s.notes.size(); ++k) s.notes[k] = s.on ? notes.voice[k] : -1;
    for (int note = 0; note < 128; ++note) s.held += processor_.isMultivoicerKeyHeld(note) ? 1 : 0;
    multivoicer_.show(s);
    mvPower_.setButtonText(s.on ? "ON" : "OFF");
}

// One slot of the suggestion, in columns: letter, match, DELAY, PHASE.
static juce::String alignRow(int slot, const BuzzRigProcessor::CabAlign& a) {
    using R = IrMulti::Reason;
    const auto& s = a.slots[static_cast<size_t>(slot)];
    const auto head = DualCabIR::getSlotName(slot) + " " + (slot == a.reference ? juce::String("REF ") : juce::String(juce::roundToInt(s.match * 100.0f)).paddedLeft(' ', 3) + "%");
    if (s.fits())
        return head + juce::String(s.delayMs, 2).paddedLeft(' ', 7) + " ms  " + (s.inverted ? "INVERTED" : "NORMAL");
    if (slot == a.reference && s.reason != R::silent && s.reason != R::empty && s.reason != R::invalidData) return head;
    switch (s.reason) {
        case R::weakCorrelation:  return head + "  KEPT: TOO DIFFERENT";
        case R::ambiguousPeak:    return head + "  KEPT: NO CLEAR MATCH";
        case R::outsideRange:     return head + "  KEPT: MORE THAN 10 ms OFF";
        case R::exceedsSpan:      return head + "  KEPT: DOES NOT FIT DELAY";
        case R::silent:           return head + "  KEPT: THE IR IS SILENT";
        case R::invalidReference: return head + "  KEPT: BAD REFERENCE";
        case R::empty: case R::invalidData: case R::noMatch: case R::matched: break;
    }
    return head + "  KEPT: THE IR IS DAMAGED";
}

void BuzzRigEditor::refreshCrushCard() {
    const auto p = processor_.readCrushParameters();
    const auto state = p.on ? EffectCard::State::Working : EffectCard::State::Off;
    if (crushCard_.getState() != state) crushCard_.setState(state);
    if (auto* curve = dynamic_cast<CrushCurve*>(crushCard_.control("steps")); curve != nullptr && !curve->shows(p.bits, p.rateHz))
        curve->set(p.bits, p.rateHz);
}

void BuzzRigEditor::refreshAlignCard() {
    using S = BuzzRigProcessor::CabAlign::State;
    const auto a = processor_.getCabAlignment();
    juce::StringArray lines, kept;
    for (int i = 0; i < DualCabIR::kNumSlots; ++i) {
        const auto& s = a.slots[static_cast<size_t>(i)];
        if (!s.compared) continue;
        lines.add(alignRow(i, a));
        if (!s.fits()) kept.add(DualCabIR::getSlotName(i));
    }
    juce::String label = "READY";
    switch (a.state) {
        case S::Suggested:
            label = a.alreadySet ? "ALIGNED" : "SUGGESTED";
            lines.add(a.alreadySet ? juce::String("ALREADY SET. NOTHING TO APPLY")
                                   : "APPLY SETS DELAY AND PHASE" + (kept.isEmpty() ? juce::String() : ", NOT " + kept.joinIntoString(" ")));
            break;
        case S::Applied:      label = "APPLIED"; lines.add("UNDO BRINGS THE OLD VALUES BACK"); break;
        case S::Undone:       lines = {"UNDONE", "THE OLD VALUES ARE BACK"}; break;
        case S::Unsure:       label = "NOT SURE"; lines.add("NOTHING WAS CHANGED"); break;
        case S::TooFew:       lines = {"ALIGN NEEDS TWO SLOTS THAT PLAY", "CHECK ON, MUTE AND SOLO"}; break;
        case S::ReferenceOff: lines = {"SLOT " + DualCabIR::getSlotName(processor_.getCabAlignReference()) + " DOES NOT PLAY", "COMPARE WITH ANOTHER ONE"}; break;
        case S::Busy:         lines = {"STILL LOADING", "TRY AGAIN IN A MOMENT"}; break;
        case S::Outdated:     lines = {"AN IR, A SLOT OR A KNOB HAS CHANGED", "PRESS ALIGN AGAIN"}; break;
        case S::Idle:         lines = {"PRESS ALIGN TO COMPARE", "THE SLOTS THAT PLAY"}; break;
    }
    // 11-mir-level: the tool that was used last has the display
    bool set = a.state == S::Applied;
    if (const auto v = processor_.getCabLevels(); v.state != S::Idle) {
        lines.clear();
        label = "READY";
        set = v.state == S::Applied && !v.alreadySet;
        const auto db = [](float x) { const int t = juce::roundToInt(x * 10.0f); return ((t > 0 ? "+" : "") + juce::String(t / 10.0, 1)).paddedLeft(' ', 5); };
        for (int i = 0; i < DualCabIR::kNumSlots; ++i)
            if (const auto& s = v.slots[static_cast<size_t>(i)]; s.set)
                lines.add(DualCabIR::getSlotName(i) + (i == v.reference ? " REF " : "     ") + "LEVEL " + db(s.beforeDb) + " > " + db(s.afterDb) + " dB"
                          + (i == v.reference && std::abs(v.groupDb) >= 0.05f ? "  ALL MOVED" : ""));
        switch (v.state) {
            case S::Applied:
                label = v.alreadySet ? "EQUALLY LOUD" : "LEVELS SET";
                lines.add(v.heard ? "BY WHAT YOU JUST PLAYED" : "BY AN AVERAGE GUITAR. PLAY, PRESS AGAIN");
                break;
            case S::Undone:       lines = {"UNDONE", "THE OLD LEVELS ARE BACK"}; break;
            case S::Unsure:       label = "NOT SURE"; lines = {"A SILENT IR, OR THE SLOTS ARE", "MORE THAN 30 dB APART. NOTHING CHANGED"}; break;
            case S::TooFew:       lines = {"MATCH LEVELS NEEDS TWO SLOTS THAT PLAY", "CHECK ON, MUTE AND SOLO"}; break;
            case S::ReferenceOff: lines = {"SLOT " + DualCabIR::getSlotName(processor_.getCabAlignReference()) + " DOES NOT PLAY", "COMPARE WITH ANOTHER ONE"}; break;
            case S::Busy: case S::Suggested: case S::Outdated: case S::Idle: lines = {"STILL LOADING", "TRY AGAIN IN A MOMENT"}; break;
        }
    }
    const auto state = set ? EffectCard::State::Working : EffectCard::State::Off;
    if (alignCard_.getState() != state || alignCard_.stateText() != label) alignCard_.setState(state, label);
    if (auto* text = dynamic_cast<TextReadout*>(alignCard_.control("result")); text != nullptr && text->lines() != lines)
        text->setLines(lines);
    if (auto* reference = dynamic_cast<EffectCard::Segments*>(alignCard_.control("reference"));
        reference != nullptr && reference->getSelectedIndex() != processor_.getCabAlignReference() + 1)
        reference->setSelectedIndex(processor_.getCabAlignReference() + 1);
    const bool free = !processor_.getAbStatus().busy;
    bool loading = false;
    for (int i = 0; i < DualCabIR::kNumSlots; ++i) loading = loading || processor_.isCabIrLoadPending(i);
    for (const char* id : {"align", "levels"})
        if (auto* b = alignCard_.control(id)) b->setEnabled(free && !loading);
    if (auto* b = alignCard_.control("apply")) b->setEnabled(free && a.state == S::Suggested && !a.alreadySet);
    if (auto* b = alignCard_.control("undo")) b->setEnabled(free && a.canUndo);
}

void BuzzRigEditor::setupIrSlots() {
    cabPage_.shownPage = [this] { return cabPages_.getShownPage(); };
    cabPage_.onDrop = [this](int slot, const juce::StringArray& files) { loadIrFiles(slot, files); };

    const auto lamp = [](juce::Button& b, juce::Colour colour) {
        b.getProperties().set("btnStyle", "lamp");
        b.getProperties().set("accent", colour.toString());
        b.setColour(juce::TextButton::textColourOnId, colour);
    };
    for (size_t i = 0; i < irRack_.size(); ++i) {
        const auto& id = param::kCabSlots[i];
        auto& rack = irRack_[i];
        setupToggle(cabMain_, rack.mute, id.mute, kIrMuteColour);
        setupToggle(cabMain_, rack.solo, id.solo, kIrSoloColour);
        lamp(rack.mute, kIrMuteColour);
        lamp(rack.solo, kIrSoloColour);
        rack.load.setComponentID(i == 0 ? "cabALoadIr" : "cabBLoadIr");
        rack.load.setTooltip(tips::forControl(rack.load.getComponentID()));
        rack.load.setHasFocusOutline(true);
        rack.load.onClick = [this, slot = static_cast<int>(i)] { launchLocalModelChooser(ModelKind::IR, slot); };
        cabMain_.addAndMakeVisible(rack.load);
    }

    irSlotsCard_.setState(EffectCard::State::Off); // enabled from now on: the value boxes are set up once
    int focus = 0;
    for (int slot = DualCabIR::kNumCabs; slot < DualCabIR::kNumSlots; ++slot) {
        const auto letter = DualCabIR::getSlotName(slot), key = letter.toLowerCase();
        for (const auto& c : irSlotsCard_.spec().controls) // read aloud: the card says "IR SLOTS C - F" for all four
            if (c.id.startsWith(key)) {
                irSlotsCard_.control(c.id)->setTitle("Slot " + letter + " " + (c.label.isEmpty() ? "IR" : c.label));
                irSlotsCard_.control(c.id)->setExplicitFocusOrder(++focus); // Tab goes down one strip, then to the next
            }
        const auto& id = param::kCabSlots[static_cast<size_t>(slot)];
        for (const auto& [control, paramId] : {std::pair{"On", id.on}, std::pair{"Mute", id.mute}, std::pair{"Solo", id.solo},
                                               std::pair{"Level", id.level}, std::pair{"Pan", id.pan}, std::pair{"Delay", id.delay},
                                               std::pair{"Hpf", id.hpf}, std::pair{"Lpf", id.lpf}, std::pair{"Phase", id.phase}})
            connectControl(irSlotsCard_, key + control, paramId);
        if (auto* pan = dynamic_cast<juce::Slider*>(irSlotsCard_.control(key + "Pan"))) { // the parameter calls its centre "-0.00"
            pan->textFromValueFunction = [](double v) {
                const int hundredths = juce::roundToInt(v * 100.0);
                return (hundredths > 0 ? "+" : "") + juce::String(hundredths / 100.0, 2);
            };
            pan->updateText();
        }
        const auto choose = [this, slot] { launchLocalModelChooser(ModelKind::IR, slot); };
        if (auto* display = dynamic_cast<IrSlotDisplay*>(irSlotsCard_.control(key + "File"))) display->onChoose = choose;
        const auto action = [this, &key](const char* control, const char* tip, std::function<void()> run) {
            if (auto* b = dynamic_cast<juce::TextButton*>(irSlotsCard_.control(key + control))) {
                b->setClickingTogglesState(false);
                b->setTooltip(tips::forControl(tip));
                b->onClick = std::move(run);
            }
        };
        action("Load", "irLoad", choose);
        action("Clear", "irClear", [this, slot] {
            irNotes_[static_cast<size_t>(slot)] = {};
            processor_.clearCustomCabIr(slot);
            refreshRigLabels();
        });
        if (auto* b = dynamic_cast<juce::Button*>(irSlotsCard_.control(key + "Mute"))) lamp(*b, kIrMuteColour);
        if (auto* b = dynamic_cast<juce::Button*>(irSlotsCard_.control(key + "Solo"))) lamp(*b, kIrSoloColour);
    }
}

void BuzzRigEditor::setupIrBall() {
    for (const auto& [control, id] : {std::pair{"on", param::kIrBallOn}, std::pair{"rotation", param::kIrBallRotation},
                                      std::pair{"tilt", param::kIrBallTilt}, std::pair{"focus", param::kIrBallFocus}})
        connectControl(irBallCard_, control, id);
    if (auto* b = dynamic_cast<juce::TextButton*>(irBallCard_.control("toAlign"))) {
        b->setClickingTogglesState(false);
        b->setTooltip(tips::forControl("irBallToAlign"));
        b->onClick = [this] { cabPages_.show(1); };
    }
    auto* ball = dynamic_cast<IrSphereView*>(irBallCard_.control("ball"));
    if (ball == nullptr) return;
    auto& apvts = processor_.getAPVTS();
    const std::array<juce::RangedAudioParameter*, 3> prm{apvts.getParameter(param::kIrBallRotation), apvts.getParameter(param::kIrBallTilt),
                                                         apvts.getParameter(param::kIrBallFocus)};
    const auto home = [&prm](size_t i) { return static_cast<double>(prm[i]->convertFrom0to1(prm[i]->getDefaultValue())); };
    ball->setHome({home(0), home(1), home(2) * 0.01});
    ball->setTooltip(tips::forControl("irBall"));
    ball->onGesture = [this](bool open) { if (!open) ballDrag_.end(); };
    ball->onChange = [this, prm](const IrSphereView::Position& p) {
        const std::array<double, 3> value{p.rotation, p.tilt, p.focus * 100.0};
        for (size_t i = 0; i < prm.size(); ++i) {
            const auto write = [&](float v) {
                const float n = prm[i]->convertTo0to1(v);
                if (juce::exactlyEqual(n, prm[i]->getValue())) return;
                ballDrag_.join(prm[i]);
                prm[i]->setValueNotifyingHost(n);
            };
            // Over the back of the ball the number jumps from 180 to -180. Both are the same place: written one after the other,
            // recorded automation has a step there and no line through 0, which would turn the ball the wrong way round.
            const float now = prm[i]->convertFrom0to1(prm[i]->getValue()), then = static_cast<float>(value[i]);
            if (i < 2 && std::abs(then - now) > 180.0f) {
                write(now > 0.0f ? 180.0f : -180.0f);
                write(now > 0.0f ? -180.0f : 180.0f);
            }
            write(then);
        }
    };
    refreshIrBall();
}

void BuzzRigEditor::refreshIrBall() {
    auto* ball = dynamic_cast<IrSphereView*>(irBallCard_.control("ball"));
    if (ball == nullptr) return;
    const auto raw = [this](const char* id) { return processor_.getAPVTS().getRawParameterValue(id)->load(); };
    const bool on = raw(param::kIrBallOn) >= 0.5f, cabOn = raw(param::kCabSecOn) >= 0.5f;
    const auto plays = processor_.getPlayingCabSlots();
    const auto count = std::count(plays.begin(), plays.end(), true);
    IrSphereView::Slots slots;
    for (size_t i = 0; i < slots.size(); ++i) {
        const auto info = processor_.getCabSlotInfo(static_cast<int>(i));
        if (!info.isEmpty) slots[i].name = info.displayName;
        slots[i].plays = plays[i];
    }
    ball->setSlots(slots);
    ball->setOn(on && cabOn);
    if (!ball->isBeingChanged()) ball->setPosition({raw(param::kIrBallRotation), raw(param::kIrBallTilt), raw(param::kIrBallFocus) * 0.01});

    const bool aligned = processor_.areCabSlotsAligned();
    juce::StringArray lines{!cabOn ? "NO SOUND: THE CAB SECTION IS OFF" : on ? "ON: THE FRONT SLOT IS THE LOUDEST" : "OFF: SLOTS PLAY BY THEIR LEVEL"};
    if (count == 0) lines.add("NO SLOT PLAYS: LOAD AN IR ON PAGE 2");
    else if (count == 1) lines.add("ONE SLOT PLAYS: NOTHING TO MIX");
    else if (aligned) lines.add("THE SLOTS ARE ALIGNED");
    else lines.addArray({"PRESS ALIGN FIRST: NOT CHECKED YET.", "UNALIGNED IRS CANCEL EACH OTHER"});
    if (auto* text = dynamic_cast<TextReadout*>(irBallCard_.control("hint")); text != nullptr && text->lines() != lines) text->setLines(lines);
    const auto state = on && cabOn && count > 0 ? EffectCard::State::Working : EffectCard::State::Off;
    if (irBallCard_.getState() != state) irBallCard_.setState(state);
}

void BuzzRigEditor::loadIrFiles(int slot, const juce::StringArray& files) {
    if (slot < 0 || slot >= DualCabIR::kNumSlots) {
        showStatus("IR not loaded: drop the file on one of the slots");
        return;
    }
    const auto fault = irFileFault(files);
    irNotes_[static_cast<size_t>(slot)] = {fault, fault.isEmpty() ? juce::String() : irStamp(slot)};
    if (fault.isEmpty()) loadLocalModelFile(ModelKind::IR, slot, juce::File(files[0]));
    else showStatus("Cab " + DualCabIR::getSlotName(slot) + ": " + fault);
    refreshIrSlots();
}

juce::String BuzzRigEditor::irStamp(int slot) const {
    const auto info = processor_.getCabSlotInfo(slot);
    return juce::StringArray{info.filePath, info.displayName, juce::String(static_cast<int>(info.isCustomIr)), processor_.getCabSlotError(slot),
                             juce::String(static_cast<int>(processor_.isCabIrLoadPending(slot))),
                             juce::String(static_cast<juce::int64>(processor_.getProgramStatus().rig))}.joinIntoString("|");
}

void BuzzRigEditor::refreshIrSlots() {
    const auto on = [this](const char* id) { return processor_.getAPVTS().getRawParameterValue(id)->load() >= 0.5f; };
    std::array<CabSlotInfo, DualCabIR::kNumSlots> info;
    std::array<IrSlotSwitches, DualCabIR::kNumSlots> switches;
    juce::StringArray soloed, heard;
    bool anyOn = false;
    for (size_t i = 0; i < info.size(); ++i) {
        const auto& id = param::kCabSlots[i];
        info[i] = processor_.getCabSlotInfo(static_cast<int>(i));
        auto& s = switches[i] = {on(id.on), on(id.mute), on(id.solo), !info[i].isEmpty};
        anyOn = anyOn || (s.on && s.hasIr);
        if (s.on && s.hasIr && s.solo) soloed.add(DualCabIR::getSlotName(static_cast<int>(i)));
    }
    const bool cabOn = on(param::kCabSecOn);
    const auto sounds = irSlotSounds(switches, cabOn);
    for (size_t i = 0; i < sounds.size(); ++i)
        if (sounds[i] == IrSlotSound::Plays) heard.add(DualCabIR::getSlotName(static_cast<int>(i)));

    // The speakers: dark while their cabinet is not heard. The switch of the whole section does not dim them, as before.
    const auto bright = [&](size_t i) { return sounds[i] == IrSlotSound::Plays || sounds[i] == IrSlotSound::CabOff; };
    const auto raw = [this](const char* id) { return processor_.getAPVTS().getRawParameterValue(id)->load(); };
    speakerStack_.setCabA(bright(0), raw(param::kCabAMicPos), raw(param::kCabAMicDist), info[0].displayName, info[0].builtinPreset, info[0].isCustomIr);
    speakerStack_.setCabB(bright(1), raw(param::kCabBMicPos), raw(param::kCabBMicDist), info[1].displayName, info[1].builtinPreset, info[1].isCustomIr);
    if (activeTab_ != ActiveTab::Cab && activeTab_ != ActiveTab::Ir) return; // A and B stand on CAB, C to F on IR

    const juce::String soloText = "SOLO ON " + soloed.joinIntoString(" ");
    const auto shortFault = [](const juce::String& error) -> juce::String {
        return error.startsWith("One file") ? "ONE FILE AT A TIME" : error.startsWith("Not a WAV") ? "NOT WAV, AIFF OR FLAC"
             : error.startsWith("IR file does not exist") ? "FILE NOT FOUND" : "BROKEN OR UNSUPPORTED FILE";
    };
    for (size_t i = 0; i < info.size(); ++i) {
        const int slot = static_cast<int>(i);
        const auto& s = info[i];
        const auto letter = DualCabIR::getSlotName(slot);
        const bool loading = processor_.isCabIrLoadPending(slot);
        auto& note = irNotes_[i];
        if (note.text.isNotEmpty() && note.stamp != irStamp(slot)) note = {};
        const auto error = note.text.isNotEmpty() ? note.text : processor_.getCabSlotError(slot);

        if (slot < DualCabIR::kNumCabs) { // the racks of page 1
            auto& label = i == 0 ? cabAIrStatusLabel_ : cabBIrStatusLabel_;
            juce::String text = s.isCustomIr ? "IR: " + s.displayName
                              : juce::String(s.builtinPreset == 3 ? "BUZZ 4x12 / Load custom .wav IR" : "Built-in studio cabinet IR");
            juce::String tip = s.isCustomIr ? "CAB " + letter + ": " + s.filePath : juce::String();
            auto colour = s.isCustomIr ? palette::kBuzzYellow : s.builtinPreset == 3 ? palette::kTextSecondary : palette::kTextMuted;
            if (error.isNotEmpty()) {
                text = shortFault(error) + ". THE CAB ABOVE PLAYS";
                tip = error;
                colour = IrSlotDisplay::alarm();
            } else if (loading) {
                text = "READING THE FILE...";
            } else if (sounds[i] == IrSlotSound::Muted || sounds[i] == IrSlotSound::OtherSolo) {
                text = sounds[i] == IrSlotSound::Muted ? juce::String("NOT HEARD: MUTED") : "NOT HEARD: " + soloText;
                colour = sounds[i] == IrSlotSound::Muted ? kIrMuteColour : kIrSoloColour;
            }
            label.setText(text, juce::dontSendNotification);
            label.setTooltip(tip);
            label.setColour(juce::Label::textColourId, colour);
            (i == 0 ? cabAClearIrBtn_ : cabBClearIrBtn_).setVisible(s.isCustomIr);
            continue;
        }

        const auto key = letter.toLowerCase();
        const bool lost = s.isEmpty && s.error.isNotEmpty(); // the project names a file that did not load
        IrSlotDisplay::Content c;
        c.tone = sounds[i] == IrSlotSound::Plays ? IrSlotDisplay::Tone::Lit : lost && !loading ? IrSlotDisplay::Tone::Alarm : IrSlotDisplay::Tone::Dark;
        switch (sounds[i]) {
            case IrSlotSound::Plays:     c.state = "PLAYS"; break;
            case IrSlotSound::CabOff:    c.state = "CAB IS OFF"; break;
            case IrSlotSound::Empty:     c.state = loading ? "LOADING" : lost ? "NO SOUND" : "EMPTY"; break;
            case IrSlotSound::Off:       c.state = "OFF"; break;
            case IrSlotSound::Muted:     c.state = "MUTED"; break;
            case IrSlotSound::OtherSolo: c.state = "SILENT: " + soloText; break;
        }
        if (!s.isEmpty || lost) c.name = s.displayName.isNotEmpty() ? s.displayName : juce::File::createFileWithoutCheckingPath(s.filePath).getFileName();
        if (error.isNotEmpty() && !loading) c.problem = shortFault(error);
        c.invites = s.isEmpty && !loading;
        if (loading) c.hint = {"READING THE FILE..."};
        else if (lost) c.hint = {"CLICK TO CHOOSE ANOTHER"};
        else if (s.isEmpty) c.hint = {"DROP WAV, AIFF OR FLAC", "OR CLICK TO CHOOSE"};
        else if (error.isNotEmpty()) c.hint = {"THE IR ABOVE STAYS"};
        if (auto* display = dynamic_cast<IrSlotDisplay*>(irSlotsCard_.control(key + "File"))) {
            display->show(c);
            display->setTooltip("SLOT " + letter + ": " + (error.isNotEmpty() ? error
                                : s.isEmpty ? juce::String("empty and silent. Drop a WAV, AIFF or FLAC file here, or click to choose one") : s.filePath));
        }
        irSlotsCard_.control(key + "Clear")->setEnabled(!s.isEmpty || error.isNotEmpty());
    }

    refreshIrBall();

    const bool lit = std::any_of(sounds.begin() + DualCabIR::kNumCabs, sounds.end(), [](auto x) { return x == IrSlotSound::Plays; });
    const auto state = lit ? EffectCard::State::Working : EffectCard::State::Off;
    const juce::String label = !cabOn ? "CAB SECTION IS OFF" : !anyOn ? "ALL SLOTS OFF: THE AMP WITHOUT A CABINET"
                             : heard.isEmpty() ? "SILENT: EVERY SLOT IS MUTED" : "NOW PLAYING: " + heard.joinIntoString(" ");
    if (irSlotsCard_.getState() != state || irSlotsCard_.stateText() != label) irSlotsCard_.setState(state, label);
    for (const auto& c : irSlotsCard_.spec().controls) { // an empty slot steps back behind its invitation
        if (c.id.endsWith("File") || c.id.endsWith("Load") || c.id.endsWith("Clear")) continue;
        const float alpha = info[static_cast<size_t>(2 + c.id[0] - 'c')].isEmpty ? 0.45f : 1.0f;
        irSlotsCard_.control(c.id)->setAlpha(alpha);
        if (auto* title = irSlotsCard_.caption(c.id)) title->setAlpha(alpha);
    }
}

// 16-ui-drive: every pedal of DRIVE on its own body, in the order they play.
void BuzzRigEditor::setupDriveTab() {
    const auto knob = [this](int pedal, const char* id, const char* name, juce::Point<int> at, int size, bool bipolar = false,
                             const char* unit = "", int decimals = 1) -> KnobUnit& {
        auto& body = drivePage_.body(pedal);
        auto& k = addKnob(body, id, name, palette::kEmerald, bipolar, unit, decimals, false, true, "apiStepped");
        body.adopt(*k.slider, *k.title, *k.value, at, size);
        return k;
    };
    const auto foot = [this](int pedal, juce::TextButton& button, const char* id) {
        setupToggle(drivePage_.body(pedal), button, id, palette::kEmerald, "footswitch");
        drivePage_.body(pedal).adopt(button);
    };

    kGrindBoost_ = &knob(DriveTab::Grit, param::kGrindBoost, "BOOST", {53, 39}, 56, false, "%", 0);
    kGrindTrim_  = &knob(DriveTab::Grit, param::kGrindTrim, "TRIM", {133, 39}, 56, true, " dB");
    connectMode(grindModeSwitch_, param::kGrindMode);
    drivePage_.body(DriveTab::Grit).addAndMakeVisible(grindModeSwitch_);
    drivePage_.body(DriveTab::Grit).adopt(grindModeSwitch_, 134, grindModeSwitch_.idealSize());
    grindSatBtn_.setComponentID(param::kGrindSat);
    drivePage_.body(DriveTab::Grit).addAndMakeVisible(grindSatBtn_);
    drivePage_.body(DriveTab::Grit).adopt(grindSatBtn_, 204, {112, 26});
    btnAttachments_.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(processor_.getAPVTS(), param::kGrindSat, grindSatBtn_));
    registerLearnable(grindSatBtn_, param::kGrindSat);
    foot(DriveTab::Grit, grindOnBtn_, param::kGrindOn);

    kOdDrive_ = &knob(DriveTab::Od, param::kOdDrive, "DRIVE", {43, 39}, 56);
    kOdLevel_ = &knob(DriveTab::Od, param::kOdLevel, "LEVEL", {119, 39}, 56);
    kOdTone_  = &knob(DriveTab::Od, param::kOdTone, "TONE", {81, 143}, 72);
    foot(DriveTab::Od, odOnBtn_, param::kOdOn);

    kDrtDist_   = &knob(DriveTab::Dirt, param::kDrtDist, "DIST", {43, 39}, 56);
    kDrtLevel_  = &knob(DriveTab::Dirt, param::kDrtLevel, "VOL", {119, 39}, 56);
    kDrtFilter_ = &knob(DriveTab::Dirt, param::kDrtFilter, "FILTER", {81, 143}, 72);
    foot(DriveTab::Dirt, drtOnBtn_, param::kDrtOn);

    kFuzzAmount_ = &knob(DriveTab::Fuzz, param::kFuzzAmount, "FUZZ", {50, 39}, 52, false, "%", 0);
    kFuzzLevel_  = &knob(DriveTab::Fuzz, param::kFuzzLevel, "LEVEL", {132, 39}, 52, true, " dB");
    kFuzzBass_   = &knob(DriveTab::Fuzz, param::kFuzzBass, "BASS", {50, 130}, 52, true, " dB");
    kFuzzTreble_ = &knob(DriveTab::Fuzz, param::kFuzzTreble, "TREBLE", {132, 130}, 52, true, " dB");
    connectMode(fuzzModeSwitch_, param::kFuzzMode);
    drivePage_.body(DriveTab::Fuzz).addAndMakeVisible(fuzzModeSwitch_);
    drivePage_.body(DriveTab::Fuzz).adopt(fuzzModeSwitch_, 210, fuzzModeSwitch_.idealSize());
    foot(DriveTab::Fuzz, fuzzOnBtn_, param::kFuzzOn);

    knob(DriveTab::Saw, param::kHm2Drive, "DRIVE", {50, 39}, 60, false, "%", 0);
    knob(DriveTab::Saw, param::kHm2Level, "LEVEL", {132, 39}, 60, false, "%", 0);
    knob(DriveTab::Saw, param::kHm2Bass, "BASS", {50, 149}, 60, false, "%", 0);
    knob(DriveTab::Saw, param::kHm2Treble, "TREBLE", {132, 149}, 60, false, "%", 0);
    foot(DriveTab::Saw, hm2OnBtn_, param::kHm2On);
    for (int p = 0; p < DriveTab::kPedals; ++p) drivePage_.body(p).resized(); // the bodies have had their size before their controls
    setupSectionButton(driveMain_, driveSecBtn_, BuzzRigProcessor::Area::Drive, palette::kEmerald);
}

// A mode switch of a pedal and its parameter.
void BuzzRigEditor::connectMode(ModeSwitch& control, const char* paramId) {
    auto* prm = processor_.getAPVTS().getParameter(paramId);
    jassert(prm != nullptr && prm->getNumSteps() == control.items().size());
    auto attachment = std::make_unique<juce::ParameterAttachment>(*prm, [&control](float v) { control.setSelectedIndex(juce::roundToInt(v)); });
    control.onChange = [a = attachment.get()](int index) { a->setValueAsCompleteGesture(static_cast<float>(index)); };
    attachment->sendInitialUpdate();
    modeAttachments_.push_back(std::move(attachment));
    control.setComponentID(paramId);
    registerLearnable(control, paramId);
}

void BuzzRigEditor::refreshDriveTab() {
    const bool section = processor_.isSectionOn(BuzzRigProcessor::Area::Drive);
    constexpr const char* kOns[DriveTab::kPedals] = {param::kGrindOn, param::kOdOn, param::kDrtOn, param::kFuzzOn, param::kHm2On};
    for (int p = 0; p < DriveTab::kPedals; ++p)
        drivePage_.body(p).show(processor_.getAPVTS().getRawParameterValue(kOns[p])->load() >= 0.5f, section);
}

void BuzzRigEditor::writeParam(const char* id, float value) {
    auto* prm = processor_.getAPVTS().getParameter(id);
    setAsGesture({{prm, prm->convertTo0to1(value)}});
}

void BuzzRigEditor::flipParam(const char* id) {
    writeParam(id, processor_.getAPVTS().getParameter(id)->getValue() >= 0.5f ? 0.0f : 1.0f);
}

void BuzzRigEditor::handleTapTempo() {
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    if (!tapTimesMs_.empty() && (nowMs - tapTimesMs_.back()) > 2200.0)
        tapTimesMs_.clear();
    tapTimesMs_.push_back(nowMs);
    if (tapTimesMs_.size() > 5)
        tapTimesMs_.erase(tapTimesMs_.begin());

    if (tapTimesMs_.size() >= 2) {
        double sum = 0.0;
        for (size_t i = 1; i < tapTimesMs_.size(); ++i)
            sum += (tapTimesMs_[i] - tapTimesMs_[i - 1]);
        const float avgMs = static_cast<float>(std::clamp(sum / static_cast<double>(tapTimesMs_.size() - 1), 60.0, 1500.0));
        auto* time = processor_.getAPVTS().getParameter(param::kDlyTime);
        setAsGesture({{time, time->convertTo0to1(avgMs)}, {processor_.getAPVTS().getParameter(param::kDlySync), 0.0f}}); // tap = Free time
    }
}

void BuzzRigEditor::switchTab(ActiveTab tab) {
    activeTab_ = tab;
    synthPage_.setVisible(tab == ActiveTab::Synth);
    drivePage_.setVisible(tab == ActiveTab::Drive);
    namPage_.setVisible(tab == ActiveTab::Nam);
    preFxPage_.setVisible(tab == ActiveTab::PreFx);
    if (tab != ActiveTab::PreFx)
        tgSteps_.endGestures(); // hiding the page does not tell the component
    else
        refreshTranceGateUI();
    pitchPage_.setVisible(tab == ActiveTab::Pitch);
    modPage_.setVisible(tab == ActiveTab::Mod);
    creativePage_.setVisible(tab == ActiveTab::Creative);
    ampPage_.setVisible(tab == ActiveTab::Amp);
    // CAB is the first page of the cabinet's set, IR the other two: one set, two tabs (R67)
    cabPage_.setVisible(tab == ActiveTab::Cab || tab == ActiveTab::Ir);
    if (tab == ActiveTab::Cab) cabPages_.show(0);
    if (tab == ActiveTab::Ir && cabPages_.getShownPage() == 0) cabPages_.show(1);
    eqPage_.setVisible(tab == ActiveTab::Eq);
    postFxPage_.setVisible(tab == ActiveTab::PostFx);
    ampPages_.setButtonsVisible(tab == ActiveTab::Amp);
    cabPages_.setButtonsVisible(tab == ActiveTab::Ir, 1);
    creativePages_.setButtonsVisible(tab == ActiveTab::Creative);
    postFxPages_.setButtonsVisible(tab == ActiveTab::PostFx);

    if (tab == ActiveTab::Mod) refreshModTab();
    if (tab == ActiveTab::Synth) refreshSynthTab();
    if (tab == ActiveTab::Eq) refreshPreEqPane();

    palmStrip_.setVisible(tab == ActiveTab::Eq);
    navBar_.setActiveTab(static_cast<int>(tab));
    refreshGlassAmp();
    refreshIrSlots();
    refreshStatusStrip();
    refreshLearnLayer();
    canvas_.repaint();
}

bool BuzzRigEditor::showOverlay(Overlay which) {
    bool closed = which != Overlay::Notices && noticesBtn_.closePanel(); // it has no lit button and opens itself
    if (which != Overlay::MissingFiles && missingPanel_.isVisible()) missingPanel_.onStop(); // a search ends with its list
    const struct { Overlay id; juce::Component& panel; juce::Button* key; } panels[] = {
        {Overlay::RigCopy, rigCopyPanel_, nullptr},
        {Overlay::Tuner, tunerOverlay_, &footerTunerBtn_}, {Overlay::MissingFiles, missingPanel_, nullptr}};
    for (const auto& p : panels) {
        const bool open = p.id == which;
        closed = closed || (!open && p.panel.isVisible());
        if (p.key != nullptr) p.key->setToggleState(open, juce::dontSendNotification);
        if (!open && p.panel.hasKeyboardFocus(true)) p.panel.giveAwayKeyboardFocus(); // the space bar drives the host again
        p.panel.setVisible(open);
        if (open) p.panel.toFront(false);
    }
    return closed;
}

bool BuzzRigEditor::keyPressed(const juce::KeyPress& key) {
    if (!key.isKeyCode(juce::KeyPress::escapeKey)) return false;
    juce::Button* opener = nullptr;
    for (auto* b : {&footerTunerBtn_})
        if (b->getToggleState()) opener = b;
    if (rigCopyPanel_.isVisible()) opener = rigCopyPlan_.from == 0 ? &rigCopyAbBtn_ : &rigCopyBaBtn_;
    if (!showOverlay(Overlay::None)) return false; // nothing open: the host gets the key
    if (opener != nullptr && opener->isShowing()) opener->grabKeyboardFocus();
    return true;
}

// The sums as processBlock makes them.
// 24-lead, R69: the BOOST pedal is the one control of BOOST in the window.
void BuzzRigEditor::setupBoostPedal() {
    auto& body = drivePage_.boost();
    const auto knob = [this, &body](const char* id, const char* name, juce::Point<int> at, int size, const char* unit, int decimals) -> KnobUnit& {
        auto& k = addKnob(body, id, name, palette::kEmerald, false, unit, decimals, false, true, "apiStepped");
        body.adopt(*k.slider, *k.title, *k.value, at, size);
        return k;
    };
    kBoostLevel_ = &knob(param::kBoostLevel, "VOLUME", {84, 39}, 60, " dB", 1);
    kBoostGain_  = &knob(param::kBoostGain, "GAIN", {47, 139}, 46, "", 1);
    kBoostDelay_ = &knob(param::kBoostDelay, "ECHO", {121, 139}, 46, " %", 0);
    setupToggle(body, boostBtn_, param::kBoostOn, palette::kEmerald, "footswitch");
    body.adopt(boostBtn_);
    body.resized();
}

// The sums as processBlock makes them.
void BuzzRigEditor::refreshBoostUI() {
    const auto raw = [this](const char* id) { return processor_.getAPVTS().getRawParameterValue(id)->load(); };
    const float gain = raw(param::kAmpGain), more = std::min(10.0f, gain + raw(param::kBoostGain));
    const bool delayOn = raw(param::kPostFxSecOn) >= 0.5f && raw(param::kDlyOn) >= 0.5f;
    const float mix = delayOn ? raw(param::kDlyMix) : 0.0f, wetter = std::min(100.0f, mix + raw(param::kBoostDelay));
    const bool on = raw(param::kBoostOn) >= 0.5f;
    const auto arrow = juce::String::fromUTF8(" \xe2\x86\x92 ");
    drivePage_.boost().show(on, true);
    drivePage_.boost().say(juce::String(on ? "ON" : "OFF") + juce::String::fromUTF8(" \xc2\xb7 GLOBAL"),
                           raw(param::kAmpSecOn) < 0.5f ? juce::String("AMP IS OFF") : gain >= 10.0f ? juce::String("AMP GAIN IS AT 10")
                               : "AMP GAIN " + juce::String(gain, 1) + arrow + juce::String(more, 1),
                           !delayOn ? juce::String("OWN ECHO, DLY OFF") : mix >= 75.0f ? juce::String("DLY MIX IS FULL")
                               : "DLY MIX " + juce::String(juce::roundToInt(mix)) + arrow + juce::String(juce::roundToInt(wetter)) + " %");
}

// 16-ui-states: a footswitch whose section is off keeps its saved position but its lamp is dark, and it says why.
void BuzzRigEditor::refreshHeldPedals() {
    using Area = BuzzRigProcessor::Area;
    const auto runs = [this](Area a) { return processor_.isSectionOn(a); };
    const bool pre = runs(Area::PreFx), pitch = runs(Area::Pitch), drive = runs(Area::Drive), mod = runs(Area::Mod);
    const bool post = processor_.getAPVTS().getRawParameterValue(param::kPostFxSecOn)->load() >= 0.5f;
    const struct { juce::Button& button; bool running; const char* section; } pedals[] = {
        {wowOnBtn_, pitch, "PITCH"},    {octOnBtn_, pitch, "PITCH"},   {odOnBtn_, drive, "DRIVE"},     {drtOnBtn_, drive, "DRIVE"},
        {grindOnBtn_, drive, "DRIVE"},  {fuzzOnBtn_, drive, "DRIVE"},  {hm2OnBtn_, drive, "DRIVE"},
        {pedalNamOnBtn_[0], drive, "DRIVE"}, {pedalNamOnBtn_[1], drive, "DRIVE"}, {pedalNamOnBtn_[2], drive, "DRIVE"},
        {pedalNamOnBtn_[3], drive, "DRIVE"},  {phsrOnBtn_, mod, "MOD"},       {chrOnBtn_, mod, "MOD"},       {flangerFoot_, mod, "MOD"},
        {compOnBtn_, pre, "PRE-FX"},    {tgOnBtn_, pre, "PRE-FX"},     {dlyOnBtn_, post, "POST-FX"},   {revOnBtn_, post, "POST-FX"},
        {shimmerOnBtn_, post, "POST-FX"}, {shimmerFreezeBtn_, post, "POST-FX"}, {tremOnBtn_, post, "POST-FX"}, {rdlOnBtn_, post, "POST-FX"}};
    for (const auto& p : pedals) {
        if (static_cast<bool>(p.button.getProperties()["dark"]) != p.running) continue;
        p.button.getProperties().set("dark", !p.running);
        p.button.setDescription(p.running ? juce::String()
                                          : juce::String("SECTION OFF: ") + p.section + " is switched off. Its section button turns it on");
        p.button.repaint();
    }
}

// The rule of processBlock: a mono track runs in mono whatever INPUT MODE says, and one output has no right channel.
void BuzzRigEditor::refreshDoublerUI() {
    const auto& apvts = processor_.getAPVTS();
    const bool stereoIn = apvts.getRawParameterValue(param::kStereoIn)->load() >= 0.5f && processor_.getMainBusNumInputChannels() >= 2;
    const bool works = !stereoIn && processor_.getMainBusNumOutputChannels() >= 2;
    const bool on = apvts.getRawParameterValue(param::kDoublerOn)->load() >= 0.5f;
    kDoublerSpread_->slider->getProperties().set("dimmed", !on || !works);
    kDoublerSpread_->slider->setEnabled(works);
    kDoublerSpread_->slider->repaint();
    doublerBtn_.setEnabled(works);
    doublerBtn_.setAlpha(works ? 1.0f : 0.35f);
    const juce::String why = works ? juce::String()
                                   : juce::String(stereoIn ? "BYPASSED: the Doubler does not work with a stereo input"
                                                           : "BYPASSED: the Doubler needs a stereo output");
    if (why != doublerBtn_.getDescription()) {
        doublerBtn_.setDescription(why);
        kDoublerSpread_->slider->setDescription(why);
    }
}

void BuzzRigEditor::showPostFxPage(int page) { postFxPages_.show(page); }

// RATE works only in Free, NOTE only in Host, PHASE only in Stereo mode.
void BuzzRigEditor::refreshTremoloUI() {
    const auto& apvts = processor_.getAPVTS();
    const bool host = apvts.getRawParameterValue(param::kTremSync)->load() >= 0.5f;
    const bool stereo = std::lround(apvts.getRawParameterValue(param::kTremMode)->load()) == Tremolo::Stereo;
    auto enable = [](KnobUnit& k, bool on) {
        k.slider->setEnabled(on);
        k.slider->getProperties().set("dimmed", !on);
        k.slider->repaint();
        k.title->setAlpha(on ? 1.0f : 0.4f);
        k.value->setAlpha(on ? 1.0f : 0.4f);
    };
    enable(*kTremRate_, !host);
    enable(*kTremPhase_, stereo);
    tremNoteBox_.setEnabled(host);
}

float BuzzRigEditor::reverseShownMs() const {
    const auto& apvts = processor_.getAPVTS();
    if (apvts.getRawParameterValue(param::kRdlSync)->load() < 0.5f)
        return apvts.getRawParameterValue(param::kRdlTime)->load();
    return std::clamp(processor_.getReverseNoteMs(), ReverseDelay::kMinTimeMs, ReverseDelay::kMaxTimeMs);
}

// TIME works only in Free, NOTE only in Host.
void BuzzRigEditor::refreshReverseUI() {
    const bool host = processor_.getAPVTS().getRawParameterValue(param::kRdlSync)->load() >= 0.5f;
    kRdlTime_->slider->setEnabled(!host);
    kRdlTime_->slider->getProperties().set("dimmed", host);
    kRdlTime_->slider->repaint();
    kRdlTime_->title->setAlpha(host ? 0.4f : 1.0f);
    kRdlTime_->value->setAlpha(host ? 0.4f : 1.0f);
    rdlNoteBox_.setEnabled(host);
}

void BuzzRigEditor::changeListenerCallback(juce::ChangeBroadcaster*) {
    refreshRigLabels();
}

void BuzzRigEditor::showStatus(const juce::String& text) {
    // Barlow Condensed has no Cyrillic, and a small text of two fonts is hard to read: such a text is set in JetBrains Mono.
    const bool latin = !text.containsAnyOf(juce::String::fromUTF8("абвгдеёжзийклмнопрстуфхцчшщъыьэюяАБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ"));
    rigSummaryLabel_.setFont(latin ? tokens::typography::displayFont(10.5f, false) : tokens::typography::monoFont(10.5f));
    rigSummaryLabel_.setText(text, juce::dontSendNotification);
    rigSummaryLabel_.setTooltip(text); // the label is short
}

// The amp pictures follow the channel and the switch of the section; the page is there on page 1 of AMP only.
void BuzzRigEditor::refreshGlassAmp() {
    const auto& apvts = processor_.getAPVTS();
    const int amp = static_cast<int>(std::lround(apvts.getRawParameterValue(param::kAmpChannel)->load()));
    const bool on = apvts.getRawParameterValue(param::kAmpSecOn)->load() >= 0.5f;
    glassAmp_.setAmp(amp);
    glassAmp_.setVisible(activeTab_ == ActiveTab::Amp && ampPages_.getShownPage() == 0);
    glassAmp_.setOn(on);
    speakerStack_.setAmp(amp, on); // the small head on CAB
}

void BuzzRigEditor::refreshRigLabels() {
    const auto& apvts = processor_.getAPVTS();
    const int ampCh = std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kAmpChannel))), 0, 3);
    const bool isBuzz = (ampCh == 3);
    ampBrightBtn_.setVisible(ampCh == 0);

    refreshGlassAmp();

    const auto namInfo = processor_.getNamSlotInfo(ampCh);
    const bool useNam = *apvts.getRawParameterValue(param::kAmpUseNam) >= 0.5f;

    if (namInfo.hasModel && useNam) {
        ampSlotNameLabel_.setText("NAM: " + namInfo.displayName + "  [" + juce::String(namInfo.expectedSampleRate / 1000.0, 1)
                                      + " kHz" + (namInfo.isAmpCab ? " / AMP+CAB]" : " / HEAD]"),
                                  juce::dontSendNotification);
        ampSlotNameLabel_.setColour(juce::Label::textColourId, isBuzz ? palette::kBuzzYellow : palette::kCyan);
    } else if (namInfo.hasModel && !useNam) {
        ampSlotNameLabel_.setText("AMP " + juce::String(glass::kAmp[static_cast<size_t>(ampCh)].name) + " TUBE  (NAM bypassed: " + namInfo.displayName + ")",
                                  juce::dontSendNotification);
        ampSlotNameLabel_.setColour(juce::Label::textColourId, palette::kAmber);
    } else {
        ampSlotNameLabel_.setText("BUILT-IN AMP " + juce::String(glass::kAmp[static_cast<size_t>(ampCh)].name) + " ENGINE  /  Load a .nam file",
                                  juce::dontSendNotification);
        ampSlotNameLabel_.setColour(juce::Label::textColourId, isBuzz ? palette::kBuzzYellow.withAlpha(0.88f) : palette::kTextSecondary);
    }

    refreshPedalNamUI();

    const auto cabAInfo = processor_.getCabSlotInfo(0);
    const auto cabBInfo = processor_.getCabSlotInfo(1);

    cabABuiltinBox_.setSelectedId((cabAInfo.isCustomIr ? 3 : cabAInfo.builtinPreset) + 1, juce::dontSendNotification);
    cabBBuiltinBox_.setSelectedId((cabBInfo.isCustomIr ? 3 : cabBInfo.builtinPreset) + 1, juce::dontSendNotification);

    refreshIrSlots();

    rigSwitcher_.setState(ampCh, cabAInfo.isCustomIr ? 3 : cabAInfo.builtinPreset,
                          *apvts.getRawParameterValue(param::kAmpCabLink) >= 0.5f);
    showStatus(processor_.getLastStatusMessage());

    lastSyncedAmpCh_ = ampCh;
    lastCabAName_ = cabAInfo.displayName;
    lastCabBName_ = cabBInfo.displayName;
    canvas_.repaint();
}

// Message thread only: what the PRE-FX tab and the words beside GATE show.
void BuzzRigEditor::refreshPreFx() {
    const auto& apvts = processor_.getAPVTS();
    const auto read = [&](const char* id) { return apvts.getRawParameterValue(id)->load(); };
    const bool sec = processor_.isSectionOn(BuzzRigProcessor::Area::PreFx);
    const bool gateOpen = processor_.getGateOpen() > 0.5f;

    // STUDIO GATE and the gate of the header
    const bool studio = read(param::kKgOn) >= 0.5f, studioOut = read(param::kKgBypass) >= 0.5f;
    const bool studioRuns = studio && !studioOut;
    preFxTab_.studio.showState(!studio ? "OFF" : studioOut ? "BYPASSED" : "ON", studioRuns);
    preFxTab_.studio.showGate(studioRuns ? juce::String(gateOpen ? "OPEN" : "CLOSED") : juce::String());

    const bool gateOn = read(param::kGateThresh) > -95.5f;
    const bool dim = !gateOn || studio;
    if (kGate_->slider->getProperties()["dimmed"] != juce::var(dim)) {
        kGate_->slider->getProperties().set("dimmed", dim);
        kGate_->slider->repaint();
    }
    const bool dot = !studio && gateOn;
    const juce::String note = studio ? juce::String("STUDIO\nGATE\n") + (studioOut ? "BYPASSED" : "PLAYS")
                                     : gateOn ? juce::String(gateOpen ? "OPEN" : "CLOSED") : juce::String();
    if (note != gateNote_.getText() || dot != gateDot_ || gateOpen != gateDotOpen_) {
        gateNote_.setText(note, juce::dontSendNotification);
        gateNote_.setBounds(dot ? 250 : 238, 78, dot ? 56 : 66, 48);
        gateDot_ = dot;
        gateDotOpen_ = gateOpen;
        canvas_.repaint(236, 96, 16, 16);
        kGate_->slider->setDescription(studio ? juce::String("The STUDIO GATE plays in its place: this knob does nothing now")
                                              : juce::String());
    }

    // TIGHT
    const bool adv = read(param::kChugAdvEngine) >= 0.5f;
    const float amount = read(param::kChug);
    const bool otherState = chugStateReplaced_.exchange(false) || processor_.getCurrentProgram() != chugSubProgram_;
    chugSubProgram_ = processor_.getCurrentProgram();
    const bool subShown = read(param::kChugAdvSubMix) > 0.0f || (chugSubShown_ && !otherState);
    const bool subChanged = std::exchange(chugSubShown_, subShown) != subShown;
    const bool bypassed = read(param::kChugAdvBypass) >= 0.5f;
    const bool tightRuns = adv ? !bypassed : amount > 0.0f;
    preFxTab_.tight.showState(adv && bypassed ? "BYPASSED" : tightRuns ? "ON" : "OFF", tightRuns);
    preFxTab_.tight.show(adv, subShown, amount <= 0.0f, processor_.getLatencySamples());
    preFxTab_.tight.showActivity(chugActivity_);
    if (subChanged) refreshLearnLayer();

    // Compressor
    const bool comp = read(param::kCompOn) >= 0.5f;
    preFxTab_.comp.showState(juce::String(pedal::stateText(sec, comp)) + "  |  " + (read(param::kCompMode) >= 0.5f ? "OPT" : "VCA"),
                             sec && comp);
    preFxTab_.comp.showSaved(sec, comp);
    preFxTab_.comp.showMeter(compGrShown_, compOverTicks_ > 0);

    preFxTab_.show(sec, read(param::kTgOn) >= 0.5f, tranceShown_);
}

// 16-ui-gate: the three pedals of PRE-FX.
void BuzzRigEditor::setupPreFx() {
    auto& apvts = processor_.getAPVTS();
    preFxPage_.addAndMakeVisible(preFxTab_);
    preFxTab_.onTrance = [this] { showTranceGate(!tranceShown_); };
    preFxTab_.trance.setTooltip("The Trance Gate card of PRE-FX. It plays whether it is shown or not");
    const auto unit = [](KnobUnit* k) { return PreFxTab::Knob{k->slider.get(), k->title.get(), k->value.get()}; };
    const auto foot = [this](juce::Component& on, juce::TextButton& b, const char* id, const juce::String& tip) {
        setupToggle(on, b, id, palette::kCyan, "footswitch");
        b.setComponentID(id);
        b.getProperties().set("ledPos", "right");
        b.setTooltip(tip);
    };

    // STUDIO GATE (08-gate-ui)
    auto& studio = preFxTab_.studio;
    connectMode(studio.mode, param::kKgMode);
    studio.mode.setTooltip("MODE: Gate shuts down to RANGE when you stop. Expander turns quiet playing down gradually, 2 : 1");
    connectMode(studio.listen, param::kKgDetector);
    studio.listen.setTooltip("LISTEN: what opens the gate, your guitar (DI) or the Key input of the plug-in");
    studio.key.setTooltip("What opens the gate: your guitar (DI) or the Key input of the plug-in. Click to switch. KEY SILENT: nothing plays "
                          "on the Key input, the gate stays shut. NO KEY: the host sends no Key input, the guitar is used");
    studio.key.onClick = [this] { flipParam(param::kKgDetector); };
    const struct { const char* id; const char* title; const char* suffix; int decimals; KnobUnit** to; } gate[] = {
        {param::kKgThresh, "THRESHOLD", " dB", 1, &kGateThresh_}, {param::kKgRelease, "RELEASE", " ms", 0, &kGateRelease_},
        {param::kKgHold, "HOLD", " ms", 0, &kGateHold_},          {param::kKgRange, "RANGE", " dB", 0, &kGateRange_},
        {param::kKgHpf, "KEY HPF", " Hz", 0, &kGateHpf_}};
    for (size_t i = 0; i < std::size(gate); ++i) {
        *gate[i].to = &addKnob(studio, gate[i].id, gate[i].title, palette::kCyan, false, gate[i].suffix, gate[i].decimals, false, true);
        (*gate[i].to)->slider->setComponentID(gate[i].id);
        studio.knobs[i] = unit(*gate[i].to);
    }
    btnAttachments_.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(apvts, param::kKgBypass, studio.bypass));
    studio.bypass.setComponentID(param::kKgBypass);
    registerLearnable(studio.bypass, param::kKgBypass);
    foot(studio, kgOnBtn_, param::kKgOn, "STUDIO GATE on / off: listens to the clean guitar and mutes the sound after the Amp. "
                                        "While it is on, the GATE knob does nothing");
    studio.foot = &kgOnBtn_;

    // TIGHT (the CHUG of the parameters)
    auto& tight = preFxTab_.tight;
    connectMode(tight.engine, param::kChugAdvEngine);
    tight.engine.setTooltip("ENGINE: Legacy has the one knob AMOUNT. Advanced shapes the palm mutes with its own knobs and adds about 1.2 ms of latency");
    connectMode(tight.band, param::kChugAdvMode);
    tight.band.setTooltip("BAND: how wide the band around FOCUS is, Tight or Wide");
    kChug_ = &addKnob(tight, param::kChug, "AMOUNT", palette::kCyan, false, "%", 0, false, true);
    kChug_->slider->setTooltip("AMOUNT: tightens palm mutes. Each hit ducks the lows below about 230 Hz, and rumble below 20 Hz is cut");
    kAdvChug_   = &addKnob(tight, param::kChugAdvChug,   "AMOUNT",   palette::kCyan, false, "%",   0, false, true);
    kAdvTrim_   = &addKnob(tight, param::kChugAdvTrim,   "OUT TRIM", palette::kCyan, true,  " dB", 1, false, true);
    kAdvLowCut_ = &addKnob(tight, param::kChugAdvLowCut, "LOW CUT",  palette::kCyan, false, " Hz", 0, false, true);
    kAdvFocus_  = &addKnob(tight, param::kChugAdvFocus,  "FOCUS",    palette::kCyan, false, " Hz", 0, false, true);
    kAdvSubMix_ = &addKnob(tight, param::kChugAdvSubMix, "SUB MIX",  palette::kCyan, false, "%",   0, false, true);
    for (auto* k : {kChug_, kAdvChug_, kAdvTrim_, kAdvLowCut_, kAdvFocus_, kAdvSubMix_}) {
        k->slider->getProperties().set("glowArc", true);
        k->slider->setComponentID(k->paramId);
    }
    kAdvSubMix_->slider->setTooltip("SUB MIX: a lower octave that this project uses. 0 % = off. Works only with the Advanced engine");
    // R8: the knob covers 0..50 % while the parameter keeps 0..100. The attachment is already in place, and narrowing
    // the slider afterwards does not notify, so a stored value above 50 % stays untouched until the user moves the knob.
    kAdvSubMix_->slider->setNormalisableRange({0.0, kChugSubMixMaxPct, 1.0});
    kAdvSubMix_->customFormat = [](float v) { return juce::String(juce::jmin(v, kChugSubMixMaxPct), 0) + "%"; };
    tight.amount = unit(kChug_);
    tight.advAmount = unit(kAdvChug_);
    tight.trim = unit(kAdvTrim_);
    tight.lowCut = unit(kAdvLowCut_);
    tight.focus = unit(kAdvFocus_);
    tight.subMix = unit(kAdvSubMix_);
    {
        auto* bypass = apvts.getParameter(param::kChugAdvBypass);
        tightFoot_.setClickingTogglesState(true);
        tightFoot_.getProperties().set("btnStyle", "footswitch");
        tightFoot_.getProperties().set("accent", palette::kCyan.toString());
        tightFoot_.getProperties().set("ledPos", "right");
        tightFoot_.setHasFocusOutline(true);
        tightFoot_.setComponentID(param::kChugAdvBypass);
        tightFoot_.setTitle("Tight on");
        tight.addChildComponent(tightFoot_);
        tightFootAttachment_ = std::make_unique<juce::ParameterAttachment>(
            *bypass, [this](float v) { tightFoot_.setToggleState(v < 0.5f, juce::dontSendNotification); });
        tightFoot_.onClick = [this] { tightFootAttachment_->setValueAsCompleteGesture(tightFoot_.getToggleState() ? 0.0f : 1.0f); };
        tightFootAttachment_->sendInitialUpdate();
        registerLearnable(tightFoot_, param::kChugAdvBypass);
        tight.foot = &tightFoot_;
    }
    chugSubProgram_ = processor_.getCurrentProgram();
    apvts.state.addListener(this);

    // Compressor (10-comp-connect)
    auto& comp = preFxTab_.comp;
    connectMode(comp.mode, param::kCompMode);
    comp.mode.setTooltip("MODE: VCA lets go at the set RELEASE. Opt lets go more slowly after long compression");
    foot(comp, compOnBtn_, param::kCompOn, "COMPRESSOR on / off");
    comp.foot = &compOnBtn_;
    kCompThresh_  = &addKnob(comp, param::kCompThresh,  "THRESHOLD", palette::kCyan, false, " dB", 1, false, true);
    kCompRatio_   = &addKnob(comp, param::kCompRatio,   "RATIO",     palette::kCyan, false, " : 1", 1, false, true);
    kCompMix_     = &addKnob(comp, param::kCompMix,     "MIX",       palette::kCyan, false, "%",   0, false, true);
    kCompAttack_  = &addKnob(comp, param::kCompAttack,  "ATTACK",    palette::kCyan, false, " ms", 1, false, true);
    kCompRelease_ = &addKnob(comp, param::kCompRelease, "RELEASE",   palette::kCyan, false, " ms", 0, false, true);
    kCompMakeup_  = &addKnob(comp, param::kCompMakeup,  "MAKEUP",    palette::kCyan, true,  " dB", 1, false, true);
    kCompThresh_->slider->setTooltip("THRESHOLD: the level above which the compressor works");
    kCompRatio_->slider->setTooltip("RATIO: how strongly everything above THRESHOLD is turned down");
    kCompMix_->slider->setTooltip("MIX: 0 % = only the clean guitar, 100 % = only the compressed one");
    kCompAttack_->slider->setTooltip("ATTACK: how fast the compressor turns the level down");
    kCompRelease_->slider->setTooltip("RELEASE: how fast the level comes back");
    kCompMakeup_->slider->setTooltip("MAKEUP: level of the compressed sound. The clean part of MIX stays as it is");
    size_t at = 0;
    for (auto* k : {kCompThresh_, kCompRatio_, kCompMix_, kCompAttack_, kCompRelease_, kCompMakeup_}) {
        k->slider->setComponentID(k->paramId);
        comp.knobs[at++] = unit(k);
    }
    studio.resized();
    tight.resized();
    comp.resized();
    refreshPreFx();
}

// The Trance Gate card stands in the place of the pedals while it is asked for.
void BuzzRigEditor::showTranceGate(bool shown) {
    tranceShown_ = shown;
    if (!shown) tgSteps_.endGestures();
    for (juce::Component* c : std::initializer_list<juce::Component*>{&tgSteps_, &tgStepsBox_, &tgRateBox_, &tgTriggerBox_, &tgOnBtn_})
        c->setVisible(shown);
    for (auto* k : {kTgAttack_, kTgRelease_, kTgSwing_, kTgMix_, kTgThresh_})
        PreFxTab::setShown({k->slider.get(), k->title.get(), k->value.get()}, shown);
    refreshTranceGateUI();
    refreshPreFx();
    refreshLearnLayer();
    canvas_.repaint();
}

// 16-ui-mod-eq: the three pedals of MOD, and the Pre-EQ with its button among the models of the EQ tab.
void BuzzRigEditor::setupModTab() {
    modPage_.addAndMakeVisible(modTab_);
    modTab_.onPreEq = [this] {
        showPreEq(true);
        switchTab(ActiveTab::Eq);
    };
    modTab_.preEq.setTooltip("PRE-EQ: opens the EQ tab on the Pre-EQ, which plays behind the pedals of MOD. It changes no setting");

    const auto knob = [this](juce::Component& on, const char* id, const char* title, const char* suffix, int decimals) {
        auto* k = &addKnob(on, id, title, palette::kCyan, false, suffix, decimals, false, true);
        k->slider->setComponentID(id);
        return k;
    };
    const auto place = [](ModTab::Body& body, size_t at, KnobUnit* k) { body.knobs[at] = {k->slider.get(), k->title.get(), k->value.get()}; };
    const auto foot = [this](ModTab::Body& body, juce::TextButton& b, const char* id) {
        setupToggle(body, b, id, palette::kCyan, "footswitch");
        b.setComponentID(id);
        b.getProperties().set("ledPos", "right");
        body.foot = &b;
        body.resized();
    };
    kPhsrRate_  = knob(modTab_.phaser, param::kPhsrRate,  "RATE",     " Hz", 2);
    kPhsrDepth_ = knob(modTab_.phaser, param::kPhsrDepth, "DEPTH",    "",    1);
    kPhsrFb_    = knob(modTab_.phaser, param::kPhsrFb,    "FEEDBACK", "",    1);
    kPhsrMix_   = knob(modTab_.phaser, param::kPhsrMix,   "MIX",      "",    1);
    kFlangerRate_  = knob(modTab_.flanger, param::kFlangerRate,     "RATE",     " Hz", 2);
    kFlangerDepth_ = knob(modTab_.flanger, param::kFlangerDepth,    "DEPTH",    "%",   0);
    kFlangerFb_    = knob(modTab_.flanger, param::kFlangerFeedback, "FEEDBACK", "%",   0);
    kFlangerMix_   = knob(modTab_.flanger, param::kFlangerMix,      "MIX",      "%",   0);
    kChrRate_  = knob(modTab_.chorus, param::kChrRate,  "RATE",     " Hz", 2);
    kChrDepth_ = knob(modTab_.chorus, param::kChrDepth, "DEPTH",    "",    1);
    kChrFb_    = knob(modTab_.chorus, param::kChrFb,    "FEEDBACK", "",    1);
    kChrMix_   = knob(modTab_.chorus, param::kChrMix,   "MIX",      "",    1);
    const std::pair<ModTab::Body*, std::array<KnobUnit*, 4>> pedals[] = {
        {&modTab_.phaser, {kPhsrRate_, kPhsrDepth_, kPhsrFb_, kPhsrMix_}},
        {&modTab_.flanger, {kFlangerRate_, kFlangerDepth_, kFlangerFb_, kFlangerMix_}},
        {&modTab_.chorus, {kChrRate_, kChrDepth_, kChrFb_, kChrMix_}}};
    for (const auto& [body, knobs] : pedals)
        for (size_t i = 0; i < knobs.size(); ++i) place(*body, i, knobs[i]);
    foot(modTab_.phaser, phsrOnBtn_, param::kPhsrOn);
    foot(modTab_.flanger, flangerFoot_, param::kFlangerOn);
    foot(modTab_.chorus, chrOnBtn_, param::kChrOn);

    // the Pre-EQ
    eqMain_.addChildComponent(preEqPane_);
    canvas_.addChildComponent(palmStrip_); // below the rack, beside the amps: the tab has no room for it
    for (int i = 0; i < PreEqPane::kBands; ++i) {
        KnobUnit* gain = &addKnob(preEqPane_, param::kPreEqGain[i], "GAIN", palette::kTextPrimary, true, " dB", 1, true);
        KnobUnit* freq = knob(preEqPane_, param::kPreEqFreq[i], "FREQ", " Hz", 0);
        KnobUnit* q = knob(preEqPane_, param::kPreEqQ[i], "Q", "", 1);
        gain->slider->setComponentID(param::kPreEqGain[i]);
        freq->customFormat = [](float v) { return v >= 1000.0f ? juce::String(v / 1000.0f, 2) + " kHz" : juce::String(juce::roundToInt(v)) + " Hz"; };
        auto& band = preEqPane_.bands[static_cast<size_t>(i)];
        band.gain = {gain->slider.get(), gain->title.get(), gain->value.get()};
        band.freq = {freq->slider.get(), freq->title.get(), freq->value.get()};
        band.q = {q->slider.get(), q->title.get(), q->value.get()};
        for (KnobUnit* k : {gain, freq, q})
            k->slider->onValueChange = [this, k] {
                if (!k->value->isBeingEdited())
                    k->value->setText(formatKnob(*k, static_cast<float>(k->slider->getValue())), juce::dontSendNotification);
                invalidateEqCurve();
            };
    }
    setupToggle(preEqPane_, preEqOnBtn_, param::kPreEqOn, palette::kCyan, "footswitch");
    preEqOnBtn_.setComponentID(param::kPreEqOn);
    preEqOnBtn_.getProperties().set("ledPos", "right");
    preEqOnBtn_.setTooltip(tips::forControl("preEqOwn"));
    preEqPane_.foot = &preEqOnBtn_;
    preEqPane_.resized();

    preEqViewBtn_.setComponentID("preEqView");
    preEqViewBtn_.getProperties().set("btnStyle", "ghost");
    preEqViewBtn_.setTooltip("PRE-EQ: shows the Pre-EQ, before the Amp. It plays together with the console EQ. Changes no setting");
    preEqViewBtn_.setHasFocusOutline(true);
    preEqViewBtn_.onClick = [this] { showPreEq(true); };
    eqMain_.addAndMakeVisible(preEqViewBtn_);
    eqModeSel_.onPicked = [this] { showPreEq(false); };

    refreshPreEqLaw();
    refreshPreEqPane();
    refreshModTab();
}

// Message thread only: what the screens of MOD show. The phase moves them only while there is something to show.
void BuzzRigEditor::refreshModTab() {
    const auto& apvts = processor_.getAPVTS();
    const auto read = [&](const char* id) { return apvts.getRawParameterValue(id)->load(); };
    const bool runs = processor_.isSectionOn(BuzzRigProcessor::Area::Mod);
    const bool signal = processor_.getInputLevelDb() > -60.0f;
    const bool stereo = read(param::kStereoIn) >= 0.5f && processor_.getMainBusNumInputChannels() >= 2;
    const double sr = processor_.getSampleRate() > 1000.0 ? processor_.getSampleRate() : 48000.0;
    struct Ids { ModTab::Body& body; const char* v[4]; const char* on; };
    const Ids pedals[] = {
        {modTab_.phaser, {param::kPhsrRate, param::kPhsrDepth, param::kPhsrFb, param::kPhsrMix}, param::kPhsrOn},
        {modTab_.flanger, {param::kFlangerRate, param::kFlangerDepth, param::kFlangerFeedback, param::kFlangerMix}, param::kFlangerOn},
        {modTab_.chorus, {param::kChrRate, param::kChrDepth, param::kChrFb, param::kChrMix}, param::kChrOn}};
    for (size_t i = 0; i < std::size(pedals); ++i) {
        ModTab::State s;
        for (size_t k = 0; k < 4; ++k) s.v[k] = read(pedals[i].v[k]);
        s.on = read(pedals[i].on) >= 0.5f;
        s.runs = runs;
        s.signal = signal;
        s.stereo = stereo;
        s.sampleRate = sr;
        s.phase = runs && s.on && signal ? processor_.getModPhase(static_cast<int>(i)) : 0.0f;
        pedals[i].body.show(s);
    }
    modTab_.showSection(runs);
}

void BuzzRigEditor::showPreEq(bool shown) {
    if (shown == preEqShown_) return;
    preEqShown_ = shown;
    const int mode = std::clamp(static_cast<int>(std::lround(processor_.getAPVTS().getRawParameterValue(param::kEqMode)->load())), 0, 3);
    preEqPane_.setVisible(shown);
    eqClassicPane_.setVisible(!shown && mode == 0);
    eqApiPane_.setVisible(!shown && mode == 1);
    eqSslPane_.setVisible(!shown && mode == 2);
    eqNevePane_.setVisible(!shown && mode == 3);
    doublerLayoutBox_.setVisible(!shown);
    eqPositionRow_.setVisible(!shown);
    eqModeSel_.setAside(shown);
    eqFlatBtn_.toFront(false);
    preEqViewBtn_.toFront(false);
    eqModeSel_.toFront(false);
    eqCurveCacheValid_ = false;
    refreshPreEqPane();
    refreshLearnLayer();
    canvas_.repaint(stageRect_.getSmallestIntegerContainer().expanded(20));
}

void BuzzRigEditor::refreshPreEqPane() {
    const auto& apvts = processor_.getAPVTS();
    const bool plays = processor_.isPreEqOn();
    const bool asked = apvts.getRawParameterValue(param::kPreEqOn)->load() >= 0.5f;
    const int mode = std::clamp(static_cast<int>(std::lround(apvts.getRawParameterValue(param::kEqMode)->load())), 0, 3);
    static constexpr const char* kNames[] = {"CLASSIC", "AMERICAN EQ", "BRITISH CONSOLE", "BRITISH VINTAGE"};
    const bool console = apvts.getRawParameterValue(param::kEqSecOn)->load() >= 0.5f;
    preEqPane_.show(plays ? "ON" : asked ? "BYPASSED" : "OFF",
                    juce::String("PLAYS TOGETHER WITH THE CONSOLE EQ (") + kNames[mode] + (console ? ", ON)" : ", OFF)")
                        + ". THE SWITCH OF THE EQ TAB IS FOR THE CONSOLE EQ ONLY");
    const auto text = juce::String::fromUTF8(plays ? "\xe2\x97\x8f PRE-EQ" : "\xe2\x97\x8b PRE-EQ");
    if (preEqViewBtn_.getButtonText() != text) preEqViewBtn_.setButtonText(text);
    preEqViewBtn_.setToggleState(preEqShown_, juce::dontSendNotification);
    if (preEqShown_ && plays != preEqPlayed_) invalidateEqCurve();
    preEqPlayed_ = plays;
}

// 16-ui-nam: the controls of the four slots; their ids are those of their parameters.
void BuzzRigEditor::setupNamTab() {
    for (int p = 0; p < NamTab::kSlots; ++p) {
        const auto i = static_cast<size_t>(p);
        const auto& ids = param::kPedalNam[i];
        auto& slot = namPage_.slot(p);
        setupToggle(slot, pedalNamOnBtn_[i], ids.on, palette::kAmber, "footswitch");
        pedalNamOnBtn_[i].setComponentID(ids.on);
        slot.adopt(pedalNamOnBtn_[i]);
        for (int k = 0; k < 2; ++k) {
            const char* id = k == 0 ? ids.in : ids.out;
            auto& knob = addKnob(slot, id, k == 0 ? "INPUT" : "OUTPUT", palette::kAmber, true, " dB", 1, false, true, "apiStepped");
            knob.slider->setComponentID(id);
            slot.adopt(k, *knob.slider, *knob.title, *knob.value);
        }
        tips::fill(slot.load, tips::forControl("pedalNamLoad"));
        tips::fill(slot.clear, tips::forControl("pedalNamClear"));
    }
    namPage_.onLoad = [this](int p) { launchLocalModelChooser(ModelKind::Pedal, p); };
    namPage_.onClear = [this](int p) {
        processor_.clearPedalNam(p);
        pedalLoadError_[static_cast<size_t>(p)].clear();
        refreshPedalNamUI();
    };
    namPage_.onFile = [this](int p, const juce::File& file) { loadPedalFile(p, file); };
    namPage_.onMove = [this](int from, int to) {
        processor_.movePedalNam(from, to);
        refreshPedalNamUI();
    };
    namPage_.onLocate = [this](int p) {
        if (const auto* missing = missingPedal(p)) launchRelinkChooser(missing);
    };
    setupSectionButton(namPage_, namSecBtn_, BuzzRigProcessor::Area::Drive, palette::kEmerald, "secDriveNam", "DRIVE + NAM");
}

void BuzzRigEditor::loadPedalFile(int pedal, const juce::File& file) {
    pedalLoadError_[static_cast<size_t>(pedal)].clear();
    refreshPedalNamUI();
    juce::Component::SafePointer<BuzzRigEditor> self(this);
    processor_.loadPedalNamFileAsync(pedal, file, {}, 0, 0, [self, pedal](const juce::String& error) {
        if (self == nullptr) return;
        self->pedalLoadError_[static_cast<size_t>(pedal)] = error;
        self->refreshRigLabels();
    });
}

// The file of this slot of the rig that plays, if it is not where the project says.
const MissingFile* BuzzRigEditor::missingPedal(int pedal) {
    if (const auto revision = processor_.getMissingFilesRevision(); revision != namMissingRevision_ || !namMissingRead_) {
        namMissingRevision_ = revision;
        namMissingRead_ = true;
        namMissing_ = processor_.getMissingFiles();
    }
    const auto place = pedal > 0 ? "PEDAL " + juce::String(pedal + 1) : juce::String("PEDAL");
    const auto side = juce::String(processor_.getAbStatus().active == 0 ? "RIG A " : "RIG B ");
    for (const auto& m : namMissing_)
        if (!m.ir && (m.places.contains(place) || m.places.contains(side + place))) return &m;
    return nullptr;
}

void BuzzRigEditor::refreshPedalNamUI() {
    const auto& apvts = processor_.getAPVTS();
    const bool runs = processor_.isSectionOn(BuzzRigProcessor::Area::Drive);
    std::array<NamTab::State, NamTab::kSlots> states;
    bool playing = false;
    for (int p = 0; p < NamTab::kSlots; ++p) {
        const auto i = static_cast<size_t>(p);
        const auto info = processor_.getPedalNamInfo(p);
        auto& s = states[i];
        s.on = apvts.getRawParameterValue(param::kPedalNam[i].on)->load() >= 0.5f;
        s.loading = processor_.isPedalNamLoadPending(p);
        if (info.hasModel) {
            s.name = info.displayName;
            s.path = info.filePath + "  [" + juce::String(info.expectedSampleRate / 1000.0, 1) + " kHz]";
            s.note = processor_.getPedalNamHint(p);
            s.warning = s.note.isNotEmpty();
        } else if (const auto* missing = missingPedal(p)) {
            s.missing = true;
            s.name = missing->name;
            s.path = missing->path;
            s.note = "The file is not where it was saved. This pedal is silent";
            s.warning = true;
        }
        if (pedalLoadError_[i].isNotEmpty()) {
            s.note = "LOAD FAILED: " + pedalLoadError_[i];
            s.warning = true;
        }
        playing = playing || (runs && s.on && info.hasModel);
    }
    const auto order = processor_.getPedalNamOrder();
    std::array<int, NamTab::kSlots> places{};
    for (size_t i = 0; i < places.size(); ++i) places[i] = static_cast<int>(order[i]);
    namPage_.show(places, states, runs);
    namPage_.showOverload(namOverload_.tick(processor_.getCpuLoad(), playing));
}

void BuzzRigEditor::loadLocalModelFile(ModelKind kind, int slot, const juce::File& file) {
    const char* gearType = kind == ModelKind::Pedal ? gear::kPedal
                     : kind == ModelKind::AmpCab ? gear::kAmpCab
                     : kind == ModelKind::IR ? gear::kCab : gear::kAmp;
    if (kind == ModelKind::Pedal) {
        loadPedalFile(std::clamp(slot, 0, NamTab::kSlots - 1), file);
        return;
    }
    juce::Component::SafePointer<BuzzRigEditor> self(this);
    processor_.loadModelRoutedAsync(kind, slot, file, {}, 0, 0, gearType, /*selectOnSuccess*/ true,
        [self](const juce::String&) {
            if (self != nullptr) self->refreshRigLabels();
        });
}

void BuzzRigEditor::launchLocalModelChooser(ModelKind kind, int slot) {
    const bool ir = kind == ModelKind::IR;
    const juce::String title = ir ? "IR for cab slot " + DualCabIR::getSlotName(slot) + " (WAV, AIFF or FLAC)"
                             : kind == ModelKind::Pedal ? juce::String("Select Pedal Capture (.nam)")
                             : kind == ModelKind::AmpCab ? "Select Amp + Cab Capture (.nam)"
                                                         : "Select Amp Capture (.nam)";
    localChooser_ = std::make_unique<juce::FileChooser>(title, juce::File(), ir ? kIrFilePattern : "*.nam");
    juce::Component::SafePointer<BuzzRigEditor> self(this);
    localChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [self, kind, slot](const juce::FileChooser& fc) {
            if (self == nullptr) return;
            const auto file = fc.getResult();
            if (file.existsAsFile() && kind == ModelKind::IR)
                self->loadIrFiles(slot, {file.getFullPathName()});
            else if (file.existsAsFile())
                self->loadLocalModelFile(kind, slot, file);
        });
}

void BuzzRigEditor::showLocalLoadMenu() {
    const int ch = std::clamp(static_cast<int>(std::lround(*processor_.getAPVTS().getRawParameterValue(param::kAmpChannel))), 0, 3);
    const char* const amp = glass::kAmp[static_cast<size_t>(ch)].name;
    juce::PopupMenu m;
    m.setLookAndFeel(&menuLook_);
    m.addItem(1, juce::String("Amp head (.nam)  >  Amp ") + amp);
    m.addItem(2, juce::String("Amp + Cab capture (.nam)  >  Amp ") + amp);
    m.addItem(3, "Pedal (.nam)  >  Pedal NAM");
    m.addSeparator();
    m.addItem(4, "Cab IR (.wav)  >  Cab A");
    m.addItem(5, "Cab IR (.wav)  >  Cab B");
    juce::Component::SafePointer<BuzzRigEditor> self(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&ampLoadBtn_),
        [self, ch](int r) {
            if (self == nullptr) return;
            switch (r) {
                case 1: self->launchLocalModelChooser(ModelKind::Amp, ch); break;
                case 2: self->launchLocalModelChooser(ModelKind::AmpCab, ch); break;
                case 3: self->launchLocalModelChooser(ModelKind::Pedal, 0); break;
                case 4: self->launchLocalModelChooser(ModelKind::IR, 0); break;
                case 5: self->launchLocalModelChooser(ModelKind::IR, 1); break;
                default: break;
            }
        });
}

void BuzzRigEditor::applyAmpCabChoice(AmpCabChoice choice) {
    if (processor_.getAmpCabChoice() != choice) {
        processor_.setAmpCabChoice(choice);
        // The choice lives in the saved state (ROUTING), not in a parameter: tell the host the session changed.
        processor_.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    }
    refreshAmpCabChoiceUI();
}

void BuzzRigEditor::refreshAmpCabChoiceUI() {
    const auto c = processor_.getAmpCabChoice();
    ampCabChoiceBtn_.setButtonText(c == AmpCabChoice::DisableCab ? "CAB: OFF" : c == AmpCabChoice::KeepCab ? "CAB: KEEP" : "CAB: ASK");
    lastShownAmpCabChoice_ = c;
}

juce::PopupMenu BuzzRigEditor::buildAmpCabChoiceMenu() const {
    const auto cur = processor_.getAmpCabChoice();
    juce::PopupMenu m;
    m.setLookAndFeel(&menuLook_);
    m.addSectionHeader("Amp + Cab capture loaded");
    m.addItem(1, "Ask every time",        true, cur == AmpCabChoice::Ask);
    m.addItem(2, "Always switch Cab off", true, cur == AmpCabChoice::DisableCab);
    m.addItem(3, "Always keep Cab on",    true, cur == AmpCabChoice::KeepCab);
    // The stored value is read again here: another instance may have changed it since this one was created.
    const bool canStore = processor_.hasUserSettings();
    const auto stored = processor_.getAmpCabChoiceForNewProjects();
    const juce::String now = stored == AmpCabChoice::DisableCab ? "Cab off" : stored == AmpCabChoice::KeepCab ? "Keep Cab" : "Ask";
    m.addSeparator();
    m.addItem(4, "Use this choice for new projects" + (canStore ? " (now: " + now + ")" : juce::String()), canStore);
    return m;
}

void BuzzRigEditor::handleAmpCabChoiceMenu(int result) {
    if (result == 1) applyAmpCabChoice(AmpCabChoice::Ask);
    else if (result == 2) applyAmpCabChoice(AmpCabChoice::DisableCab);
    else if (result == 3) applyAmpCabChoice(AmpCabChoice::KeepCab);
    else if (result == 4) processor_.saveAmpCabChoiceForNewProjects();
}

void BuzzRigEditor::showAmpCabChoiceMenu() {
    juce::Component::SafePointer<BuzzRigEditor> self(this);
    buildAmpCabChoiceMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&ampCabChoiceBtn_),
        [self](int r) {
            if (self == nullptr || self->editorClosing_) return;
            self->handleAmpCabChoiceMenu(r);
        });
}

void BuzzRigEditor::showAmpCabOffer() {
    juce::Component::SafePointer<BuzzRigEditor> self(this);
    auto* w = new juce::AlertWindow("Amp + Cab capture",
                                    "This capture already contains a cabinet. Switch the Cab section off to avoid a double cabinet?",
                                    juce::MessageBoxIconType::QuestionIcon, this);
    w->addButton("Switch Cab off", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Keep Cab", 2);
    w->addButton("Always switch off", 3);
    w->addButton("Always keep", 4);
    w->setLookAndFeel(&menuLook_);
    ampCabOfferDialog_ = w;
    w->enterModalState(true, juce::ModalCallbackFunction::create([self](int r) {
        if (self == nullptr || self->editorClosing_)
            return; // editor gone: the offer stays pending for the next editor
        switch (r) {
            case 1: self->processor_.resolveAmpCabOffer(true, false);  break;
            case 3: self->processor_.resolveAmpCabOffer(true, true);   break;
            case 4: self->processor_.resolveAmpCabOffer(false, true);  break;
            default: self->processor_.resolveAmpCabOffer(false, false); break; // Keep, or Esc: nothing changes
        }
    }), true);
}

void BuzzRigEditor::timerCallback() {
    processor_.performHousekeeping();
    refreshInputLearnUI();
    refreshAbUI();
    refreshProgramUI();
    refreshMissingFilesUI();
    tips_.hideIfStale();

    if (getWidth() != kBaseW * processor_.getUiScalePercent() / 100)
        setUiScale(processor_.getUiScalePercent()); // restored state while the window is open

    if (processor_.isAmpCabOfferPending() && ampCabOfferDialog_ == nullptr)
        showAmpCabOffer();
    refreshDriveTab();
    refreshPedalNamUI(); // pedalNamOn may be automated by the host
    if (processor_.getAmpCabChoice() != lastShownAmpCabChoice_)
        refreshAmpCabChoiceUI(); // "Always ..." in the offer dialog, or a restored state

    meterInDb_    = processor_.getInputLevelDb();
    meterOutDb_   = processor_.getOutputLevelDb();
    gateOpen_     = processor_.getGateOpen();
    chugActivity_ = processor_.getChugActivity();
    updateCompMeter();
    {
        const bool limOn = processor_.getAPVTS().getRawParameterValue(param::kLimOn)->load() >= 0.5f;
        limMeter_.show(processor_.getLimiterReductionDb(), limOn);
        if (kLimCeiling_->slider->getProperties()["dimmed"] != juce::var(!limOn)) {
            kLimCeiling_->slider->getProperties().set("dimmed", !limOn);
            kLimCeiling_->slider->repaint();
        }
    }
    if (activeTab_ == ActiveTab::PreFx)
        refreshTranceGateUI();
    tunerReading_ = processor_.getTunerReading();

    const auto& apvts = processor_.getAPVTS();

    refreshPreEqLaw();
    refreshHeldPedals();
    if (activeTab_ == ActiveTab::Eq)
        refreshPreEqPane();

    // Update section bypass icons
    for (int i = 0; i < SignalChainNavBar::kTabs; ++i)
        if (const auto area = pairedAreaOfTab(i))
            navBar_.setSectionEnabled(i, processor_.isSectionOn(*area));
        else if (const char* id = sectionParamOfTab(i))
            navBar_.setSectionEnabled(i, *apvts.getRawParameterValue(id) >= 0.5f);

    // Studio Gate strip: Key telemetry is polled here (atomics written by processBlock)
    {
        const bool studioOn = *apvts.getRawParameterValue(param::kKgOn) >= 0.5f;
        const bool keyDetector = *apvts.getRawParameterValue(param::kKgDetector) >= 0.5f;
        const float peak = processor_.takeKeyPeak();
        if (peak >= kKeySilencePeak) { keyPeakHold_ = peak; keyQuietTicks_ = 0; }
        else if (++keyQuietTicks_ > 9) keyPeakHold_ = 0.0f;   // ~300 ms of quiet before "silent" (no flicker on pauses)
        preFxTab_.studio.key.setStatus(classifyKeyStatus(studioOn, keyDetector, processor_.isKeyBusConnected(), keyPeakHold_));
    }

    refreshDoublerUI();
    refreshBoostUI();
    inputModeSwitch_.setStereo(*apvts.getRawParameterValue(param::kStereoIn) >= 0.5f);

    refreshPreFx();
    refreshStatusStrip();
    refreshLearnLayer();

    // Update numeric readouts for knobs
    for (auto& k : knobs_) {
        if (auto* raw = apvts.getRawParameterValue(k->paramId)) {
            if (!k->value->isBeingEdited())
                k->value->setText(formatKnob(*k, raw->load(std::memory_order_relaxed)), juce::dontSendNotification);
        }
    }

    // Sync EQ HPF / LPF readouts, mode selector & pane UI
    const float eqHpf = *apvts.getRawParameterValue(param::kEqHpf);
    const float eqLpf = *apvts.getRawParameterValue(param::kEqLpf);
    const int eqMode = std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kEqMode))), 0, 3);
    const bool sslIsG = *apvts.getRawParameterValue(param::kSslType) >= 0.5f;
    eqHpfLabel_.setText(eqHpf <= 22.0f ? "HPF : OFF" : ("HPF : " + juce::String(static_cast<int>(eqHpf)) + " Hz"),
                        juce::dontSendNotification);
    eqLpfLabel_.setText(eqLpf >= 19800.0f ? "LPF : OFF" : ("LPF : " + juce::String(eqLpf / 1000.0f, 1) + " kHz"),
                        juce::dontSendNotification);
    syncEqModeUI(eqMode, sslIsG);

    // Sync WOW treadle & mode selector
    wowTreadle_.setValue(*apvts.getRawParameterValue(param::kWowPedal) * 0.01f);
    wowModeSel_.setMode(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kWowMode))));

    glitchAnimPhase_ += 0.08f;

    refreshGlassAmp(); // AMP on / off by automation

    // Sync Cab stack & Rig switcher (and refresh labels whenever channel/IR changes via automation or preset)
    const int ampCh = std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kAmpChannel))), 0, 3);
    const auto cabAInfo = processor_.getCabSlotInfo(0);
    const auto cabBInfo = processor_.getCabSlotInfo(1);
    if (ampCh != lastSyncedAmpCh_ || cabAInfo.displayName != lastCabAName_ || cabBInfo.displayName != lastCabBName_) {
        refreshRigLabels();
    }
    refreshIrSlots();
    rigSwitcher_.setState(ampCh, cabAInfo.isCustomIr ? 3 : cabAInfo.builtinPreset,
                          *apvts.getRawParameterValue(param::kAmpCabLink) >= 0.5f);

    // Sync live BPM in footer from DLY Time
    const bool dlyHost = apvts.getRawParameterValue(param::kDlySync)->load() >= 0.5f;
    dlyNoteBox_.setEnabled(dlyHost);
    refreshTremoloUI();
    refreshReverseUI();
    kRevShimmer_->slider->setEnabled(apvts.getRawParameterValue(param::kRevMode)->load() < 0.5f);
    const float dlyMs = std::max(60.0f, processor_.getDelayEffectiveMs());
    const float bpm = dlyHost ? processor_.getDelayHostBpm() : 60000.0f / dlyMs;
    footerBpmLabel_.setText(juce::String(bpm, 1) + " BPM", juce::dontSendNotification);

    // Live note hint in footer TUNER button
    footerTunerBtn_.setButtonText(tunerReading_.valid ? ("TUNER " + midiToNoteName(tunerReading_.midiNote)) : "TUNER");
    tunerOverlay_.setReading(tunerReading_);

    // Child controls invalidate themselves. Only redraw the hardware behind them
    // when the indicators, displays or channel rendered by the parent change.
    canvas_.repaint(inMeterRect_.getSmallestIntegerContainer());
    canvas_.repaint(outMeterRect_.getSmallestIntegerContainer());
    auto read = [&](const char* id) { return apvts.getRawParameterValue(id)->load(); };
    std::array<float, 24> values {};
    switch (activeTab_) {
        case ActiveTab::Drive: {
            const char* ids[] = {param::kOdOn, param::kDrtOn, param::kGrindOn, param::kFuzzOn, param::kPedalNamOn, param::kHm2On};
            for (size_t i = 0; i < std::size(ids); ++i) values[i] = read(ids[i]);
            values[std::size(ids)] = processor_.isSectionOn(BuzzRigProcessor::Area::Drive) ? 1.0f : 0.0f;
            break;
        }
        case ActiveTab::Pitch: {
            refreshMultivoicerCard();
            const char* ids[] = {param::kWowOn, param::kOctOn, param::kOct1, param::kOct2, param::kOctDry, param::kSubLevel, param::kAirMix, param::kMvPosition};
            for (size_t i = 0; i < std::size(ids); ++i) values[i] = read(ids[i]);
            values[std::size(ids)] = processor_.isSectionOn(BuzzRigProcessor::Area::Pitch) ? 1.0f : 0.0f;
            break;
        }
        case ActiveTab::PreFx:
            values[0] = read(param::kCompOn);
            values[1] = read(param::kCompMode);
            values[2] = processor_.isSectionOn(BuzzRigProcessor::Area::PreFx) ? 1.0f : 0.0f;
            values[3] = read(param::kTgOn);
            values[4] = read(param::kTgTrigger);
            break;
        case ActiveTab::Mod:
            refreshModTab();
            values[0] = read(param::kPhsrOn);
            values[1] = read(param::kChrOn);
            values[2] = processor_.isSectionOn(BuzzRigProcessor::Area::Mod) ? 1.0f : 0.0f;
            break;
        case ActiveTab::Amp:
            values[0] = static_cast<float>(ampCh);
            break;
        case ActiveTab::Eq:
            values[0] = static_cast<float>(eqMode);
            eqPositionRow_.showPlace(read(param::kDoublerLayout) >= 0.5f);
            values[1] = read(param::kEqSecOn);
            if (eqMode == 0) {
                for (size_t i = 0; i < 9; ++i) values[2 + i] = read(param::kEqBand[i]);
                values[11] = read(param::kEqHpf);
                values[12] = read(param::kEqLpf);
            } else if (eqMode == 1) {
                values[2]  = read(param::kApiLfFreq);
                values[3]  = read(param::kApiLfGain);
                values[4]  = read(param::kApiLfPeak);
                values[5]  = read(param::kApiLmfFreq);
                values[6]  = read(param::kApiLmfGain);
                values[7]  = read(param::kApiHmfFreq);
                values[8]  = read(param::kApiHmfGain);
                values[9]  = read(param::kApiHfFreq);
                values[10] = read(param::kApiHfGain);
                values[11] = read(param::kApiHfPeak);
                values[12] = read(param::kApiFilter);
                values[13] = read(param::kApiOut);
            } else if (eqMode == 3) {
                values[2]  = read(param::kNeveHpf);
                values[3]  = read(param::kNeveLfFreq);
                values[4]  = read(param::kNeveLfGain);
                values[5]  = read(param::kNeveMidFreq);
                values[6]  = read(param::kNeveMidGain);
                values[7]  = read(param::kNeveHfGain);
                values[8]  = read(param::kNeveInput);
                values[9]  = read(param::kNeveOut);
            } else {
                values[2]  = read(param::kSslType);
                values[3]  = read(param::kSslHpf);
                values[4]  = read(param::kSslLpf);
                values[5]  = read(param::kSslLfFreq);
                values[6]  = read(param::kSslLfGain);
                values[7]  = read(param::kSslLfBell);
                values[8]  = read(param::kSslLmfFreq);
                values[9]  = read(param::kSslLmfGain);
                values[10] = read(param::kSslLmfQ);
                values[11] = read(param::kSslLmfDiv3);
                values[12] = read(param::kSslHmfFreq);
                values[13] = read(param::kSslHmfGain);
                values[14] = read(param::kSslHmfQ);
                values[15] = read(param::kSslHmfMul3);
                values[16] = read(param::kSslHfFreq);
                values[17] = read(param::kSslHfGain);
                values[18] = read(param::kSslHfBell);
            }
            break;
        case ActiveTab::PostFx:
            refreshChordHoldCard();
            values[0] = read(param::kDlyOn);
            values[1] = read(param::kRevOn);
            values[2] = read(param::kDlyPingPong);
            values[3] = read(param::kDlySync);
            values[4] = processor_.getDelayEffectiveMs();
            values[5] = bpm;
            values[6] = read(param::kShimmerOn);
            values[7] = read(param::kShimmerFreeze);
            values[8] = read(param::kTremOn);
            values[9] = read(param::kTremSync);
            values[10] = read(param::kTremMode);
            values[11] = static_cast<float>(postFxPages_.getShownPage());
            values[12] = read(param::kRdlOn);
            values[13] = read(param::kRdlSync);
            values[14] = reverseShownMs();
            values[15] = read(param::kPostFxSecOn);
            break;
        case ActiveTab::Creative:
            refreshGlitchCard();
            refreshCloudCard();
            refreshRadioCard();
            refreshCrushCard();
            return;
        case ActiveTab::Nam:
            return; // refreshPedalNamUI() runs on every tick
        case ActiveTab::Ir:
        case ActiveTab::Cab:
            refreshAlignCard();
            return;
        case ActiveTab::Synth:
            refreshSynthTab();
            return;
    }
    if (values != lastStageValues_) {
        lastStageValues_ = values;
        canvas_.repaint(stageRect_.getSmallestIntegerContainer().expanded(20));
    }
}

// ============================================================================
// Drawing Helpers
// ============================================================================

void BuzzRigEditor::drawVerticalMeter(juce::Graphics& g, juce::Rectangle<float> bounds, float db) {
    finish::face(g, bounds, 2.0f, tokens::surface::bgBase, true);
    g.setColour(tokens::border::subtle);
    g.drawRoundedRectangle(bounds, 2.0f, 0.7f);

    constexpr int kSegs = 18;
    const float gap = 1.5f;
    const float segH = (bounds.getHeight() - 4.0f - gap * static_cast<float>(kSegs - 1)) / static_cast<float>(kSegs);
    const float norm = std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
    const int litSegs = static_cast<int>(std::round(norm * static_cast<float>(kSegs)));

    for (int i = 0; i < kSegs; ++i) {
        const float sy = bounds.getBottom() - 2.0f - static_cast<float>(i + 1) * segH - static_cast<float>(i) * gap;
        const auto seg = juce::Rectangle<float>(bounds.getX() + 1.5f, sy, bounds.getWidth() - 3.0f, segH);
        if (i < litSegs) {
            const juce::Colour col = (i >= 16) ? tokens::status::clipRed
                                   : (i >= 13) ? tokens::accent::neonCyanBright
                                               : tokens::accent::neonCyan;
            g.setColour(col);
            g.fillRoundedRectangle(seg, 0.8f);
        } else {
            g.setColour(tokens::status::ledOff.withAlpha(0.75f));
            g.fillRoundedRectangle(seg, 0.8f);
        }
    }
}

void BuzzRigEditor::syncEqModeUI(int eqMode, bool sslIsG) {
    eqModeSel_.setMode(eqMode); // the highlight follows the pane from the first frame, not from the first timer tick
    const bool modeChanged = (eqMode != lastEqModeUI_);
    const bool gChanged = (sslIsG != lastSslIsGUI_);
    if (!modeChanged && !gChanged) {
        // Still keep API Peak/Shelf button text in sync with APVTS automation
        const bool lfP = *processor_.getAPVTS().getRawParameterValue(param::kApiLfPeak) >= 0.5f;
        const bool hfP = *processor_.getAPVTS().getRawParameterValue(param::kApiHfPeak) >= 0.5f;
        apiLfPeakBtn_.setButtonText(lfP ? "PEAK" : "SHELF");
        apiHfPeakBtn_.setButtonText(hfP ? "PEAK" : "SHELF");
        return;
    }

    lastEqModeUI_ = eqMode;
    lastSslIsGUI_ = sslIsG;

    eqClassicPane_.setVisible(eqMode == 0 && !preEqShown_);
    eqApiPane_.setVisible(eqMode == 1 && !preEqShown_);
    eqSslPane_.setVisible(eqMode == 2 && !preEqShown_);
    eqNevePane_.setVisible(eqMode == 3 && !preEqShown_);

    const bool lfP = *processor_.getAPVTS().getRawParameterValue(param::kApiLfPeak) >= 0.5f;
    const bool hfP = *processor_.getAPVTS().getRawParameterValue(param::kApiHfPeak) >= 0.5f;
    apiLfPeakBtn_.setButtonText(lfP ? "PEAK" : "SHELF");
    apiHfPeakBtn_.setButtonText(hfP ? "PEAK" : "SHELF");

    sslTypeBtn_.setToggleState(sslIsG, juce::dontSendNotification);
    sslTypeBtn_.setButtonText(juce::String::fromUTF8(sslIsG ? "G · PINK" : "E · BLACK"));

    const juce::String lfStyle = sslIsG ? "sslPink" : "sslBlack";
    if (kSslLfFreq_ && kSslLfFreq_->slider) {
        kSslLfFreq_->slider->getProperties().set("knobStyle", lfStyle);
        kSslLfFreq_->slider->repaint();
    }
    if (kSslLfGain_ && kSslLfGain_->slider) {
        kSslLfGain_->slider->getProperties().set("knobStyle", lfStyle);
        kSslLfGain_->slider->repaint();
    }

    // E-242 has BELL switches; G-292 has /3 and x3 range switches
    sslLfBellBtn_.setEnabled(!sslIsG);
    sslHfBellBtn_.setEnabled(!sslIsG);
    sslLmfDiv3Btn_.setEnabled(sslIsG);
    sslHmfMul3Btn_.setEnabled(sslIsG);

    eqFlatBtn_.toFront(false);
    eqModeSel_.toFront(false);
    eqCurveCacheValid_ = false;
    canvas_.repaint(stageRect_.getSmallestIntegerContainer().expanded(20));
}

juce::String BuzzRigEditor::eqCurveStatus(int eqMode, bool sslIsG) {
    // fromUTF8: a narrow literal with a middle dot would be read byte by byte and show a stray "A" before it
    return juce::String::fromUTF8(eqMode == 0 ? "CLASSIC · CONST-Q"
                                : eqMode == 1 ? "AMERICAN EQ · PROP-Q"
                                : eqMode == 3 ? "BRITISH VINTAGE · 3-BAND"
                                : sslIsG ? "BRITISH CONSOLE · G PINK" : "BRITISH CONSOLE · E BLACK");
}

void BuzzRigEditor::invalidateEqCurve() {
    eqCurveCacheValid_ = false;
    if (!eqCurveRect_.isEmpty())
        canvas_.repaint(eqCurveRect_.getSmallestIntegerContainer().expanded(4));
}

void BuzzRigEditor::drawEqCurve(juce::Graphics& g, juce::Rectangle<float> bounds) {
    eqCurveRect_ = bounds;
    drawInsetPanel(g, bounds, tokens::radii::md, juce::Colour{0xff090b0f}, tokens::border::strong, false);

    const auto inner = bounds.reduced(30.0f, 10.0f).withTrimmedBottom(8.0f);
    const float midY = inner.getCentreY();
    constexpr float kMaxDb = 18.0f;
    const float pxPerDb = (inner.getHeight() * 0.48f) / kMaxDb;

    // Logarithmic frequency axis: 20 Hz .. 20 kHz
    constexpr double kMinHz = 20.0;
    constexpr double kMaxHz = 20000.0;
    const double logRatio = std::log(kMaxHz / kMinHz);
    auto freqToX = [&](double f) -> float {
        const float t = static_cast<float>(std::log(std::clamp(f, kMinHz, kMaxHz) / kMinHz) / logRatio);
        return inner.getX() + inner.getWidth() * t;
    };

    const auto& apvts = processor_.getAPVTS();
    const bool eqOn = preEqShown_ ? processor_.isPreEqOn() : *apvts.getRawParameterValue(param::kEqSecOn) >= 0.5f;
    const int eqModeIdx = std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kEqMode))), 0, 3);
    const bool sslIsG = *apvts.getRawParameterValue(param::kSslType) >= 0.5f;
    const auto modeAccent = preEqShown_ ? tokens::accent::neonCyan : (eqModeIdx == 2 && sslIsG) ? juce::Colour{0xffe85b9e}
                                                       : EqModeSelector::accentForMode(eqModeIdx);
    const double sr = processor_.getSampleRate() > 1000.0 ? processor_.getSampleRate() : 48000.0;

    {
        juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(inner.getSmallestIntegerContainer());

        // Horizontal dB grid lines: +12, +6, 0, -6, -12 dB
        for (float gridDb : {-12.0f, -6.0f, 0.0f, 6.0f, 12.0f}) {
            const float gy = midY - gridDb * pxPerDb;
            g.setColour(gridDb == 0.0f ? tokens::border::strong.withAlpha(0.65f)
                                       : tokens::border::subtle.withAlpha(0.45f));
            g.drawHorizontalLine(static_cast<int>(std::round(gy)), inner.getX(), inner.getRight());
        }

        // Vertical log-frequency grid lines
        static constexpr double kGridFreqs[] = {30.0, 60.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0};
        g.setColour(tokens::border::subtle.withAlpha(0.35f));
        for (double f : kGridFreqs)
            g.drawVerticalLine(static_cast<int>(std::round(freqToX(f))), inner.getY(), inner.getBottom());

        std::array<float, 24> key{};
        key[0] = static_cast<float>(preEqShown_ ? 4 : eqModeIdx);
        key[1] = static_cast<float>(sr);

        if (preEqShown_) {
            std::array<PreEq::Coefs, PreEq::kBands> bands{};
            for (int i = 0; i < PreEq::kBands; ++i) {
                const float f = *apvts.getRawParameterValue(param::kPreEqFreq[i]), q = *apvts.getRawParameterValue(param::kPreEqQ[i]),
                            gain = *apvts.getRawParameterValue(param::kPreEqGain[i]);
                key[2 + 3 * static_cast<size_t>(i)] = f;
                key[3 + 3 * static_cast<size_t>(i)] = q;
                key[4 + 3 * static_cast<size_t>(i)] = gain;
                bands[static_cast<size_t>(i)] = PreEq::rbjPeak(sr, f, q, gain);
            }
            if (!eqCurveCacheValid_ || key != eqCurveCacheKey_) {
                for (size_t i = 0; i < static_cast<size_t>(kEqCurvePoints); ++i) {
                    const auto z = std::polar(1.0, -2.0 * juce::MathConstants<double>::pi * eqCurveFreqs_[i] / sr);
                    double db = 0.0;
                    for (const auto& c : bands)
                        db += 20.0 * std::log10(std::abs((c.b0 + c.b1 * z + c.b2 * z * z) / (1.0 + c.a1 * z + c.a2 * z * z)));
                    eqCurveRespDb_[i] = static_cast<float>(db);
                }
                eqCurveCacheKey_ = key;
                eqCurveCacheValid_ = true;
            }
        } else if (eqModeIdx == 0) {
            std::array<float, GraphicEQ9::kNumBands> gainsDb{};
            for (int i = 0; i < GraphicEQ9::kNumBands; ++i) {
                const float v = *apvts.getRawParameterValue(param::kEqBand[i]);
                gainsDb[static_cast<size_t>(i)] = v;
                key[2 + static_cast<size_t>(i)] = v;
            }
            const float hpfHz = *apvts.getRawParameterValue(param::kEqHpf);
            const float lpfHz = *apvts.getRawParameterValue(param::kEqLpf);
            key[11] = hpfHz;
            key[12] = lpfHz;
            if (!eqCurveCacheValid_ || key != eqCurveCacheKey_) {
                GraphicEQ9::evaluateResponseDb(sr, gainsDb, hpfHz, lpfHz,
                                               eqCurveFreqs_.data(), eqCurveRespDb_.data(),
                                               kEqCurvePoints, EqMode::Classic);
                eqCurveCacheKey_ = key;
                eqCurveCacheValid_ = true;
            }
        } else if (eqModeIdx == 1) {
            Api550bParams ap;
            ap.freqIdx[0] = std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kApiLfFreq))), 0, 6);
            ap.freqIdx[1] = std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kApiLmfFreq))), 0, 6);
            ap.freqIdx[2] = std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kApiHmfFreq))), 0, 6);
            ap.freqIdx[3] = std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kApiHfFreq))), 0, 6);
            ap.gainDb[0]  = *apvts.getRawParameterValue(param::kApiLfGain);
            ap.gainDb[1]  = *apvts.getRawParameterValue(param::kApiLmfGain);
            ap.gainDb[2]  = *apvts.getRawParameterValue(param::kApiHmfGain);
            ap.gainDb[3]  = *apvts.getRawParameterValue(param::kApiHfGain);
            ap.lfPeak     = *apvts.getRawParameterValue(param::kApiLfPeak) >= 0.5f;
            ap.hfPeak     = *apvts.getRawParameterValue(param::kApiHfPeak) >= 0.5f;
            ap.filterOn   = *apvts.getRawParameterValue(param::kApiFilter) >= 0.5f;
            ap.outputDb   = *apvts.getRawParameterValue(param::kApiOut);
            for (int i = 0; i < 4; ++i) {
                key[2 + static_cast<size_t>(i)] = static_cast<float>(ap.freqIdx[static_cast<size_t>(i)]);
                key[6 + static_cast<size_t>(i)] = ap.gainDb[static_cast<size_t>(i)];
            }
            key[10] = ap.lfPeak ? 1.0f : 0.0f;
            key[11] = ap.hfPeak ? 1.0f : 0.0f;
            key[12] = ap.filterOn ? 1.0f : 0.0f;
            key[13] = ap.outputDb;
            if (!eqCurveCacheValid_ || key != eqCurveCacheKey_) {
                Api550bEQ::evaluateResponseDb(sr, ap, eqCurveFreqs_.data(), eqCurveRespDb_.data(), kEqCurvePoints);
                eqCurveCacheKey_ = key;
                eqCurveCacheValid_ = true;
            }
        } else if (eqModeIdx == 3) {
            Neve1073Params np;
            np.hpfIdx    = std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kNeveHpf))), 0, 4);
            np.lfIdx     = std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kNeveLfFreq))), 0, 3);
            np.lfGainDb  = *apvts.getRawParameterValue(param::kNeveLfGain);
            np.midIdx    = std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kNeveMidFreq))), 0, 5);
            np.midGainDb = *apvts.getRawParameterValue(param::kNeveMidGain);
            np.hfGainDb  = *apvts.getRawParameterValue(param::kNeveHfGain);
            np.inputDb   = *apvts.getRawParameterValue(param::kNeveInput);
            np.outputDb  = *apvts.getRawParameterValue(param::kNeveOut);
            key[2] = static_cast<float>(np.hpfIdx); key[3] = static_cast<float>(np.lfIdx); key[4] = np.lfGainDb;
            key[5] = static_cast<float>(np.midIdx); key[6] = np.midGainDb; key[7] = np.hfGainDb;
            key[8] = np.inputDb; key[9] = np.outputDb;
            if (!eqCurveCacheValid_ || key != eqCurveCacheKey_) {
                Neve1073EQ::evaluateResponseDb(sr, np, eqCurveFreqs_.data(), eqCurveRespDb_.data(), kEqCurvePoints);
                eqCurveCacheKey_ = key;
                eqCurveCacheValid_ = true;
            }
        } else {
            Ssl4000Params sp;
            sp.isGSeries = sslIsG;
            sp.hpfHz     = *apvts.getRawParameterValue(param::kSslHpf);
            sp.lpfHz     = *apvts.getRawParameterValue(param::kSslLpf);
            sp.lfFreqHz  = *apvts.getRawParameterValue(param::kSslLfFreq);
            sp.lfGainDb  = *apvts.getRawParameterValue(param::kSslLfGain);
            sp.lfBell    = *apvts.getRawParameterValue(param::kSslLfBell) >= 0.5f;
            sp.lmfFreqHz = *apvts.getRawParameterValue(param::kSslLmfFreq);
            sp.lmfGainDb = *apvts.getRawParameterValue(param::kSslLmfGain);
            sp.lmfQ      = *apvts.getRawParameterValue(param::kSslLmfQ);
            sp.lmfDiv3   = *apvts.getRawParameterValue(param::kSslLmfDiv3) >= 0.5f;
            sp.hmfFreqHz = *apvts.getRawParameterValue(param::kSslHmfFreq);
            sp.hmfGainDb = *apvts.getRawParameterValue(param::kSslHmfGain);
            sp.hmfQ      = *apvts.getRawParameterValue(param::kSslHmfQ);
            sp.hmfMul3   = *apvts.getRawParameterValue(param::kSslHmfMul3) >= 0.5f;
            sp.hfFreqHz  = *apvts.getRawParameterValue(param::kSslHfFreq);
            sp.hfGainDb  = *apvts.getRawParameterValue(param::kSslHfGain);
            sp.hfBell    = *apvts.getRawParameterValue(param::kSslHfBell) >= 0.5f;
            key[2]  = sp.isGSeries ? 1.0f : 0.0f;
            key[3]  = sp.hpfHz; key[4] = sp.lpfHz;
            key[5]  = sp.lfFreqHz; key[6] = sp.lfGainDb; key[7] = sp.lfBell ? 1.0f : 0.0f;
            key[8]  = sp.lmfFreqHz; key[9] = sp.lmfGainDb; key[10] = sp.lmfQ; key[11] = sp.lmfDiv3 ? 1.0f : 0.0f;
            key[12] = sp.hmfFreqHz; key[13] = sp.hmfGainDb; key[14] = sp.hmfQ; key[15] = sp.hmfMul3 ? 1.0f : 0.0f;
            key[16] = sp.hfFreqHz; key[17] = sp.hfGainDb; key[18] = sp.hfBell ? 1.0f : 0.0f;
            if (!eqCurveCacheValid_ || key != eqCurveCacheKey_) {
                Ssl4000EQ::evaluateResponseDb(sr, sp, eqCurveFreqs_.data(), eqCurveRespDb_.data(), kEqCurvePoints);
                eqCurveCacheKey_ = key;
                eqCurveCacheValid_ = true;
            }
        }

        // Filled curve + glow + crisp 2px trace
        juce::Path curve;
        juce::Path fillPath;
        for (int i = 0; i < kEqCurvePoints; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(kEqCurvePoints - 1);
            const float x = inner.getX() + inner.getWidth() * t;
            const float y = midY - std::clamp(eqCurveRespDb_[static_cast<size_t>(i)], -kMaxDb * 1.1f, kMaxDb * 1.1f) * pxPerDb;
            if (i == 0) {
                curve.startNewSubPath(x, y);
                fillPath.startNewSubPath(x, midY);
                fillPath.lineTo(x, y);
            } else {
                curve.lineTo(x, y);
                fillPath.lineTo(x, y);
            }
        }
        fillPath.lineTo(inner.getRight(), midY);
        fillPath.closeSubPath();

        g.setColour(modeAccent.withAlpha(eqOn ? 0.16f : 0.05f));
        g.fillPath(fillPath);
        g.setColour(modeAccent.withAlpha(eqOn ? 0.25f : 0.06f));
        g.strokePath(curve, juce::PathStrokeType(4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(eqOn ? modeAccent : tokens::text::muted);
        g.strokePath(curve, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Helper to sample curve Y at a given frequency
        auto curveYAtFreq = [&](double f) -> float {
            const float t = static_cast<float>(std::log(std::clamp(f, kMinHz, kMaxHz) / kMinHz) / logRatio);
            const int idx = std::clamp(static_cast<int>(std::lround(t * static_cast<float>(kEqCurvePoints - 1))), 0, kEqCurvePoints - 1);
            return midY - std::clamp(eqCurveRespDb_[static_cast<size_t>(idx)], -kMaxDb * 1.1f, kMaxDb * 1.1f) * pxPerDb;
        };
        auto drawNode = [&](double f, juce::Colour col) {
            const float nx = freqToX(f);
            const float ny = curveYAtFreq(f);
            g.setColour(col.withAlpha(eqOn ? 0.35f : 0.12f));
            g.fillEllipse(finish::disc({nx, ny}, 6.5f));
            g.setColour(eqOn ? col : tokens::text::muted);
            g.fillEllipse(finish::disc({nx, ny}, 3.6f));
            g.setColour(juce::Colours::white.withAlpha(eqOn ? 0.90f : 0.40f));
            g.drawEllipse(finish::disc({nx, ny}, 3.6f), 0.9f);
        };

        if (preEqShown_) {
            for (auto* id : param::kPreEqFreq) drawNode(*apvts.getRawParameterValue(id), tokens::accent::neonCyan);
        } else if (eqModeIdx == 1) {
            const int fi[4] = {
                std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kApiLfFreq))), 0, 6),
                std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kApiLmfFreq))), 0, 6),
                std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kApiHmfFreq))), 0, 6),
                std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kApiHfFreq))), 0, 6)
            };
            for (int b = 0; b < 4; ++b)
                drawNode(Api550bEQ::bandFreqHz(b, fi[b]), juce::Colour{0xff5ba4f5});
            if (*apvts.getRawParameterValue(param::kApiFilter) >= 0.5f) {
                drawNode(Api550bEQ::kFilterHpfHz, juce::Colour{0xffff9b3d});
                drawNode(Api550bEQ::kFilterLpfHz, juce::Colour{0xffff9b3d});
            }
        } else if (eqModeIdx == 3) {
            const int hi = std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kNeveHpf))), 0, 4);
            const int li = std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kNeveLfFreq))), 0, 3);
            const int mi = std::clamp(static_cast<int>(std::lround(*apvts.getRawParameterValue(param::kNeveMidFreq))), 0, 5);
            if (hi > 0) drawNode(Neve1073EQ::kHpfHz[static_cast<size_t>(hi)], juce::Colour{0xff9aa3b0});
            drawNode(Neve1073EQ::kLfHz[static_cast<size_t>(li)], juce::Colour{0xff5b8fc7});
            drawNode(Neve1073EQ::kMidHz[static_cast<size_t>(mi)], juce::Colour{0xffe8654f});
            drawNode(Neve1073EQ::kHfHz, juce::Colour{0xff5b8fc7});
        } else if (eqModeIdx == 2) {
            Ssl4000Params sp;
            sp.isGSeries = sslIsG;
            sp.lmfFreqHz = *apvts.getRawParameterValue(param::kSslLmfFreq);
            sp.lmfDiv3   = *apvts.getRawParameterValue(param::kSslLmfDiv3) >= 0.5f;
            sp.hmfFreqHz = *apvts.getRawParameterValue(param::kSslHmfFreq);
            sp.hmfMul3   = *apvts.getRawParameterValue(param::kSslHmfMul3) >= 0.5f;
            drawNode(*apvts.getRawParameterValue(param::kSslLfFreq), sslIsG ? juce::Colour{0xffe85b9e} : juce::Colour{0xffdce2ea});
            drawNode(Ssl4000EQ::effectiveLmfFreq(sp), juce::Colour{0xff2d74c4});
            drawNode(Ssl4000EQ::effectiveHmfFreq(sp), juce::Colour{0xff2f995b});
            drawNode(*apvts.getRawParameterValue(param::kSslHfFreq), juce::Colour{0xffc83d3d});
            const float hpf = *apvts.getRawParameterValue(param::kSslHpf);
            const float lpf = *apvts.getRawParameterValue(param::kSslLpf);
            if (hpf > Ssl4000EQ::kHpfOffHz) drawNode(hpf, juce::Colour{0xff9aa3b0});
            if (lpf < Ssl4000EQ::kLpfOffHz) drawNode(lpf, juce::Colour{0xff9aa3b0});
        }
    }

    // dB scale labels on left edge
    g.setColour(tokens::text::muted.withAlpha(0.85f));
    g.setFont(tokens::typography::monoFont(8.0f, true));
    for (float gridDb : {12.0f, 6.0f, 0.0f, -6.0f, -12.0f}) {
        const float gy = midY - gridDb * pxPerDb;
        const juce::String lbl = (gridDb > 0.0f ? "+" : "") + juce::String(static_cast<int>(gridDb));
        g.drawText(lbl, static_cast<int>(bounds.getX() + 4.0f), static_cast<int>(gy - 5.5f), 24, 11,
                   juce::Justification::centredRight);
    }

    // Log-frequency labels on bottom edge
    static constexpr double kLblFreqs[] = {30.0, 60.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0};
    static constexpr const char* kLblTexts[] = {"30", "60", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"};
    for (int i = 0; i < 10; ++i) {
        const float lx = freqToX(kLblFreqs[i]);
        g.drawText(kLblTexts[i], static_cast<int>(lx - 14.0f), static_cast<int>(bounds.getBottom() - 13.0f), 28, 11,
                   juce::Justification::centred);
    }

    // Mode status badge in top-right of curve glass
    const juce::String status = preEqShown_ ? juce::String::fromUTF8("PRE-EQ \xc2\xb7 3-BAND") : eqCurveStatus(eqModeIdx, sslIsG);
    g.setColour(eqOn ? modeAccent.withAlpha(0.95f) : tokens::text::muted);
    g.setFont(tokens::typography::monoFont(8.5f, true));
    g.drawText(status, static_cast<int>(inner.getRight() - 200.0f), static_cast<int>(bounds.getY() + 3.0f),
               196, 12, juce::Justification::centredRight);
}

void BuzzRigEditor::paintPitchStage(juce::Graphics& g) { // PITCH: WOW + OCT
    const float sy = static_cast<float>(kStageY);
    // the row: the section and its pedals, the Multivoicer with its own switch
    for (const auto& frame : {juce::Rectangle<float>(24.0f, sy + 4.0f, 472.0f, 38.0f), juce::Rectangle<float>(506.0f, sy + 4.0f, 610.0f, 38.0f)})
        drawInsetPanel(g, frame, 6.0f, tokens::surface::bgBase, tokens::border::subtle, false);
    g.setColour(tokens::text::primary);
    g.setFont(tokens::typography::displayFont(tokens::typography::size::caption));
    g.drawText("PITCH SECTION", juce::Rectangle<float>(34.0f, sy + 12.0f, 92.0f, 22.0f), juce::Justification::centredLeft);
    const bool post = processor_.getAPVTS().getRawParameterValue(param::kMvPosition)->load() >= 0.5f;
    g.drawText(juce::String::fromUTF8("OWN SWITCH \xc2\xb7 PLACE: ") + (post ? "AFTER GRAIN CLOUD" : "AFTER OCT, BEFORE NAM"),
               juce::Rectangle<float>(516.0f, sy + 12.0f, 290.0f, 22.0f), juce::Justification::centredLeft);
    if (pitchView_ != 0) return;

    const auto wowBox = juce::Rectangle<float>(185.0f + kWowShift, sy + 52.0f, 400.0f, 420.0f);
    const auto octBox = juce::Rectangle<int>(kOctX, kStageY + kOctY, kOctW, pedal::kHeight).toFloat();
    const auto& apvts = processor_.getAPVTS();
    const bool wowOn = *apvts.getRawParameterValue(param::kWowOn) >= 0.5f
                       && processor_.isSectionOn(BuzzRigProcessor::Area::Pitch);
    const bool octOn = *apvts.getRawParameterValue(param::kOctOn) >= 0.5f;

    // WOW Expression Pedal
    drawStompboxChassis(g, wowBox, juce::Colour{0xff2e3238}, juce::Colour{0xff14161a}, 10.0f, false, true);
    buzz::drawHazardTrim(g, juce::Rectangle<float>(wowBox.getX() + 242.0f, wowBox.getY() + 14.0f, 128.0f, 8.0f),
                         tokens::accent::neonCyan, juce::Colour{0xff121417}, 0.72f);
    g.setColour(tokens::text::muted);
    g.setFont(tokens::typography::monoFont(8.0f, true));
    g.drawText("9VDC  /  EXP", static_cast<int>(wowBox.getX() + 42.0f), static_cast<int>(wowBox.getY() + 12.0f), 128, 12, juce::Justification::centred);
    drawInsetPanel(g, juce::Rectangle<float>(wowBox.getX() + 224.0f, wowBox.getY() + 128.0f, 158.0f, 140.0f),
                   5.0f, tokens::surface::bgBase, tokens::border::strong.withAlpha(0.6f), false);
    drawIndustrialNameplate(g, juce::Rectangle<float>(wowBox.getX() + 228.0f, wowBox.getBottom() - 34.0f, 150.0f, 22.0f),
                            "BEND", wowOn, "PITCH");

    // OCT Sub-Octave Pedal
    const auto& paint = tokens::chassis::sub;
    const bool section = processor_.isSectionOn(BuzzRigProcessor::Area::Pitch), lit = section && octOn;
    pedal::body(g, octBox, paint);
    pedal::settingWindow(g, {octBox.getX() + 17.0f, octBox.getY() + 204.0f, octBox.getWidth() - 34.0f, 64.0f},
                         {*apvts.getRawParameterValue(param::kOct1) * 0.01f, *apvts.getRawParameterValue(param::kOct2) * 0.01f,
                          *apvts.getRawParameterValue(param::kOctDry) * 0.01f}, paint.ink, lit);
    pedal::nameWindow(g, {octBox.getX() + 17.0f, octBox.getY() + 278.0f, octBox.getWidth() - 34.0f, 58.0f}, "OCT",
                      pedal::stateText(section, octOn), paint.ink, lit);
    if (!section) pedal::savedState(g, octBox.toNearestInt(), octOn);
    pedal::plate(g, octBox, "OCT", "SUB", lit);

    // SUB + AIR: two layers on one body, mixed in after the cabinet; each is off at 0 % and it has no footswitch (R17)
    const auto subAir = juce::Rectangle<int>(kSubAirX, kStageY + kOctY, kSubAirW, pedal::kHeight).toFloat();
    const float sub = *apvts.getRawParameterValue(param::kSubLevel) * 0.01f, air = *apvts.getRawParameterValue(param::kAirMix) * 0.01f;
    const bool any = sub > 0.0f || air > 0.0f, layers = section && any;
    pedal::body(g, subAir, tokens::chassis::graphite);
    pedal::nameWindow(g, {subAir.getX() + 17.0f, subAir.getY() + 17.0f, subAir.getWidth() - 34.0f, 58.0f}, "SUB + AIR",
                      pedal::stateText(section, any), tokens::accent::neonCyan, layers);
    for (const auto& [value, x] : {std::pair{sub, subAir.getX() + 40.0f}, std::pair{air, subAir.getRight() - 58.0f}})
        pedal::settingSteps(g, {x, subAir.getY() + 130.0f, 18.0f, 150.0f}, value, tokens::accent::neonCyan, section);
    g.setColour(tokens::text::primary);
    g.setFont(tokens::typography::displayFont(16.0f));
    g.drawText("MIX AFTER CAB", subAir.withY(subAir.getY() + 354.0f).withHeight(18.0f), juce::Justification::centred);
    g.setColour(tokens::text::secondary);
    g.setFont(tokens::typography::monoFont(tokens::typography::size::status));
    g.drawText("0% = LAYER OFF", subAir.withY(subAir.getY() + 376.0f).withHeight(16.0f), juce::Justification::centred);
    pedal::plate(g, subAir, "SUB + AIR", "PITCH", layers);
}

// Meter and overload LED of the compressor. Repaints only its own strip, and only when what it shows changes.
void BuzzRigEditor::updateCompMeter() {
    constexpr int kOverHoldTicks = 30; // ~1 s at 30 Hz
    // Off reads 0 here too: with the host stopped no block comes to clear the last value.
    const auto& apvts = processor_.getAPVTS();
    const bool running = apvts.getRawParameterValue(param::kCompOn)->load() >= 0.5f
                         && processor_.isSectionOn(BuzzRigProcessor::Area::PreFx);
    const float db = running ? std::round(processor_.getCompReductionDb() * 10.0f) * 0.1f : 0.0f;
    const bool wasOver = compOverTicks_ > 0;
    if (processor_.takeCompOverload()) compOverTicks_ = kOverHoldTicks;
    else if (compOverTicks_ > 0) --compOverTicks_;
    if (db == compGrShown_ && wasOver == (compOverTicks_ > 0)) return;
    compGrShown_ = db;
}

void BuzzRigEditor::setupTranceGate() {
    tgSteps_.setComponentID("tgStepEditor");
    preFxPage_.addAndMakeVisible(tgSteps_);
    auto step = [this](int i) { return processor_.getAPVTS().getParameter(param::kTgStep[i]); };
    tgSteps_.onGestureStart = [step](int i) { step(i)->beginChangeGesture(); };
    tgSteps_.onLevel = [step](int i, float v) { step(i)->setValueNotifyingHost(step(i)->convertTo0to1(v)); };
    tgSteps_.onGestureEnd = [step](int i) { step(i)->endChangeGesture(); };
    tgSteps_.onContextMenu = [this](int i) {
        showParamMenu(param::kTgStep[i], tgSteps_,
                      tgSteps_.localAreaToGlobal(tgSteps_.cellBounds(i).getSmallestIntegerContainer()), nullptr);
    };

    bindCombo(preFxPage_, tgStepsBox_, param::kTgSteps);
    tgStepsBox_.setTooltip("STEPS: length of the pattern, 16 or 32 steps");
    bindCombo(preFxPage_, tgRateBox_, param::kTgRate);
    tgRateBox_.setTooltip("RATE: length of one step as a note value, at the host tempo");
    bindCombo(preFxPage_, tgTriggerBox_, param::kTgTrigger);
    tgTriggerBox_.setTooltip("TRIGGER: Host = the pattern follows the song. Input = it starts again with each note you pick");
    setupToggle(preFxPage_, tgOnBtn_, param::kTgOn, palette::kGold, "footswitch");
    tgOnBtn_.setComponentID(param::kTgOn);
    tgOnBtn_.getProperties().set("ledPos", "top");
    tgOnBtn_.setTooltip("TRANCE GATE on / off");
    kTgAttack_  = &addKnob(preFxPage_, param::kTgAttack,  "ATTACK",    palette::kGold, false, " ms", 1, false, true);
    kTgRelease_ = &addKnob(preFxPage_, param::kTgRelease, "RELEASE",   palette::kGold, false, " ms", 1, false, true);
    kTgSwing_   = &addKnob(preFxPage_, param::kTgSwing,   "SWING",     palette::kGold, false, "%",   0, false, true);
    kTgMix_     = &addKnob(preFxPage_, param::kTgMix,     "MIX",       palette::kGold, false, "%",   0, false, true);
    kTgThresh_  = &addKnob(preFxPage_, param::kTgThresh,  "THRESHOLD", palette::kGold, false, " dB", 1, false, true);
    kTgAttack_->slider->setTooltip("ATTACK: how fast a step opens");
    kTgRelease_->slider->setTooltip("RELEASE: how fast a step closes");
    kTgSwing_->slider->setTooltip("SWING: plays every second step later");
    kTgMix_->slider->setTooltip("MIX: 0 % = the pattern is not heard, 100 % = the steps as drawn");
    kTgThresh_->slider->setTooltip("THRESHOLD: how hard you have to pick to start the pattern again. Only with TRIGGER set to Input");
    for (auto* k : {kTgAttack_, kTgRelease_, kTgSwing_, kTgMix_, kTgThresh_})
        k->slider->setComponentID(k->paramId);
}

// The editor component is only a view: everything it shows comes from the parameters and the processor.
void BuzzRigEditor::refreshTranceGateUI() {
    const auto& apvts = processor_.getAPVTS();
    auto read = [&](const char* id) { return apvts.getRawParameterValue(id)->load(); };
    tgSteps_.setSteps(std::lround(read(param::kTgSteps)) == 1 ? 32 : 16);
    for (int i = 0; i < TranceGateSteps::kSteps; ++i)
        tgSteps_.setLevel(i, read(param::kTgStep[i])); // repaints only what changed
    const bool active = read(param::kTgOn) >= 0.5f && processor_.isSectionOn(BuzzRigProcessor::Area::PreFx);
    tgSteps_.setActive(active);
    tgSteps_.setPlayhead(active ? processor_.getTranceGateStep() : -1);

    const bool input = read(param::kTgTrigger) >= 0.5f;
    if (kTgThresh_->slider->isEnabled() != input || kTgThresh_->slider->getProperties()["dimmed"].isVoid()) {
        kTgThresh_->slider->setEnabled(input);
        kTgThresh_->slider->getProperties().set("dimmed", !input);
        kTgThresh_->slider->repaint();
        kTgThresh_->title->setAlpha(input ? 1.0f : 0.4f);
        kTgThresh_->value->setAlpha(input ? 1.0f : 0.4f);
    }
}

// PRE-FX: the pedals paint themselves; here is the Trance Gate card, when it is asked for.
void BuzzRigEditor::paintPreFxStage(juce::Graphics& g) {
    if (!tranceShown_) return;
    const float sy = static_cast<float>(kStageY);
    const auto& apvts = processor_.getAPVTS();
    const bool sec = processor_.isSectionOn(BuzzRigProcessor::Area::PreFx);

    // Trance Gate card: window, selector captions and the footswitch plate; the controls are children of the page.
    const auto gate = juce::Rectangle<float>(440.0f, sy + 52.0f, 680.0f, 420.0f);
    const bool tgOn = *apvts.getRawParameterValue(param::kTgOn) >= 0.5f;
    const bool input = *apvts.getRawParameterValue(param::kTgTrigger) >= 0.5f;
    drawStompboxChassis(g, gate, juce::Colour{0xff2e3238}, juce::Colour{0xff14161a}, 10.0f, false, true);
    const auto gateWin = gate.reduced(22.0f, 0.0f).withHeight(44.0f).translated(0.0f, 20.0f);
    drawInsetPanel(g, gateWin, 4.0f, tokens::surface::bgBase, tokens::accent::neonCyan.withAlpha(tgOn && sec ? .95f : .35f),
                   tgOn && sec);
    g.setColour(tokens::accent::neonCyanBright);
    g.setFont(tokens::typography::displayFont(22.f, true, .05f));
    g.drawText("TRANCE GATE", gateWin.reduced(12.f, 0.f), juce::Justification::centredLeft);
    g.setFont(tokens::typography::monoFont(11.f, true));
    g.drawText(juce::String(!sec ? "SECTION OFF" : tgOn ? "ON" : "OFF") + "  |  " + (input ? "INPUT" : "HOST"),
               gateWin.reduced(12.f, 0.f), juce::Justification::centredRight);
    g.setColour(tokens::text::muted);
    g.setFont(tokens::typography::displayFont(8.5f, true, tokens::typography::labelTracking));
    for (const auto& [caption, box] : {std::pair<const char*, juce::ComboBox*>{"STEPS", &tgStepsBox_},
                                       {"RATE", &tgRateBox_}, {"TRIGGER", &tgTriggerBox_}})
        g.drawText(caption, juce::Rectangle<float>(static_cast<float>(box->getX()), static_cast<float>(kStageY + box->getY() - 14),
                                                   static_cast<float>(box->getWidth()), 12.0f), juce::Justification::centred);
    drawIndustrialNameplate(g, juce::Rectangle<float>(static_cast<float>(tgOnBtn_.getBounds().getCentreX()) - 42.0f,
                                                      gate.getBottom() - 32.0f, 84.0f, 20.0f), "ENGAGE", tgOn && sec);
}

void BuzzRigEditor::paintCabStage(juce::Graphics& g) {
    const float sy = static_cast<float>(kStageY);
    const auto leftRack  = juce::Rectangle<float>(12.0f, sy + 10.0f, 270.0f, 504.0f);
    const auto rightRack = juce::Rectangle<float>(856.0f, sy + 10.0f, 272.0f, 504.0f);

    for (const auto& r : {leftRack, rightRack}) {
        drawIndustrialChassis(g, r, juce::Colour{0xff1e2127}, juce::Colour{0xff111317}, 8.0f, 0.06f, false);
        drawSocketScrew(g, {r.getX() + 10.0f, r.getY() + 10.0f}, 3.2f);
        drawSocketScrew(g, {r.getRight() - 10.0f, r.getY() + 10.0f}, 3.2f);
        drawSocketScrew(g, {r.getX() + 10.0f, r.getBottom() - 10.0f}, 3.2f);
        drawSocketScrew(g, {r.getRight() - 10.0f, r.getBottom() - 10.0f}, 3.2f);

        // Engraved horizontal section dividers
        g.setColour(tokens::border::subtle);
        g.drawHorizontalLine(static_cast<int>(sy + 114.0f), r.getX() + 12.0f, r.getRight() - 12.0f);
        g.drawHorizontalLine(static_cast<int>(sy + 340.0f), r.getX() + 12.0f, r.getRight() - 12.0f);
    }
}

void BuzzRigEditor::paintEqClassicFaceplate(juce::Graphics& g, juce::Rectangle<float> eqBox) {
    drawIndustrialChassis(g, eqBox, tokens::surface::metalBrushed, tokens::surface::bgPanel, 8.0f);

    g.setColour(tokens::text::secondary);
    g.setFont(tokens::typography::displayFont(12.5f, true, tokens::typography::labelTracking));
    g.drawText("CLASSIC 9-BAND GRAPHIC EQ", static_cast<int>(eqBox.getX() + 36.0f), static_cast<int>(eqBox.getY() + 11.0f), 280, 20,
               juce::Justification::centredLeft);

    // Recessed fader bay
    const auto bay = juce::Rectangle<float>(eqBox.getX() + 170.0f, eqBox.getY() + 46.0f, 634.0f, 286.0f);
    drawInsetPanel(g, bay, 5.0f, juce::Colour{0xff101216}, tokens::border::strong.withAlpha(0.75f), false);

    // HPF / LPF slope icons
    g.setColour(juce::Colour{0xff54dfed}.withAlpha(0.85f));
    juce::Path hpfIcon;
    hpfIcon.startNewSubPath(eqBox.getX() + 80.0f, eqBox.getY() + 92.0f);
    hpfIcon.lineTo(eqBox.getX() + 94.0f, eqBox.getY() + 76.0f);
    hpfIcon.lineTo(eqBox.getX() + 114.0f, eqBox.getY() + 76.0f);
    g.strokePath(hpfIcon, juce::PathStrokeType(1.8f));

    juce::Path lpfIcon;
    lpfIcon.startNewSubPath(eqBox.getRight() - 114.0f, eqBox.getY() + 76.0f);
    lpfIcon.lineTo(eqBox.getRight() - 94.0f, eqBox.getY() + 76.0f);
    lpfIcon.lineTo(eqBox.getRight() - 80.0f, eqBox.getY() + 92.0f);
    g.strokePath(lpfIcon, juce::PathStrokeType(1.8f));
}

void BuzzRigEditor::paintEqApiFaceplate(juce::Graphics& g, juce::Rectangle<float> eqBox) {
    // Classic API 550B blue-grey brushed aluminum chassis
    drawIndustrialChassis(g, eqBox, juce::Colour{0xff36485e}, juce::Colour{0xff223042}, 8.0f);

    // Subtle white silkscreen outer frame
    g.setColour(juce::Colour{0xffd7e2ee}.withAlpha(0.32f));
    g.drawRoundedRectangle(eqBox.reduced(12.0f, 44.0f).withTop(eqBox.getY() + 42.0f), 4.0f, 1.0f);

    // API 550B Header badge
    g.setColour(juce::Colour{0xffeef4fa});
    g.setFont(tokens::typography::displayFont(15.0f, true, 0.14f));
    g.drawText("AMERICAN EQ", static_cast<int>(eqBox.getX() + 30.0f), static_cast<int>(eqBox.getY() + 10.0f), 140, 22,
               juce::Justification::centredLeft);
    g.setColour(juce::Colour{0xff8db8e6});
    g.setFont(tokens::typography::monoFont(9.0f, true));
    g.drawText(juce::String::fromUTF8("4-BAND PROPORTIONAL-Q"), static_cast<int>(eqBox.getX() + 152.0f), static_cast<int>(eqBox.getY() + 14.0f), 340, 16,
               juce::Justification::centredLeft);

    // 5 Column dividers (LF | LMF | HMF | HF | MASTER)
    static constexpr float kColX[4] = {276.0f, 466.0f, 656.0f, 846.0f};
    g.setColour(juce::Colour{0xffd7e2ee}.withAlpha(0.26f));
    for (float cx : kColX)
        g.drawVerticalLine(static_cast<int>(cx), eqBox.getY() + 50.0f, eqBox.getBottom() - 18.0f);

    // Column titles
    static constexpr const char* kApiColTitles[5] = {"LOW BAND", "LOW-MID", "HIGH-MID", "HIGH BAND", "MASTER"};
    const float colCentres[5] = {180.0f, 371.0f, 561.0f, 751.0f, 951.0f};
    for (int i = 0; i < 5; ++i) {
        g.setColour(juce::Colour{0xffd7e2ee}.withAlpha(0.88f));
        g.setFont(tokens::typography::displayFont(11.0f, true, 0.12f));
        g.drawText(kApiColTitles[i], static_cast<int>(colCentres[i] - 72.0f), static_cast<int>(eqBox.getY() + 52.0f), 144, 16,
                   juce::Justification::centred);
        g.setColour(juce::Colour{0xff5ba4f5}.withAlpha(0.75f));
        g.fillRect(colCentres[i] - 32.0f, eqBox.getY() + 70.0f, 64.0f, 1.5f);
    }

    // Silkscreened 7 radial frequency labels around each API stepped frequency dial
    static constexpr const char* kLfR[7]  = {"30", "40", "50", "100", "200", "300", "400"};
    static constexpr const char* kLmfR[7] = {"75", "150", "180", "240", "500", "700", "1k"};
    static constexpr const char* kHmfR[7] = {"800", "1.5k", "3k", "5k", "8k", "10k", "12.5k"};
    static constexpr const char* kHfR[7]  = {"2.5k", "5k", "7k", "10k", "12.5k", "15k", "20k"};
    const char* const* kFreqSets[4] = {kLfR, kLmfR, kHmfR, kHfR};

    const float startA = juce::MathConstants<float>::pi * 1.22f;
    const float endA   = juce::MathConstants<float>::pi * 2.78f;
    g.setFont(tokens::typography::monoFont(8.0f, true));
    g.setColour(juce::Colour{0xffe2ecf6}.withAlpha(0.78f));
    for (int b = 0; b < 4; ++b) {
        const float cx = colCentres[b];
        const float cy = eqBox.getY() + 148.0f;
        for (int s = 0; s < 7; ++s) {
            const float a = startA + (static_cast<float>(s) / 6.0f) * (endA - startA);
            const float lx = cx + std::sin(a) * 52.0f;
            const float ly = cy - std::cos(a) * 52.0f;
            g.drawText(kFreqSets[b][s], static_cast<int>(lx - 18.0f), static_cast<int>(ly - 6.0f), 36, 12,
                       juce::Justification::centred);
        }
    }

    // Silkscreen -12 / 0 / +12 around gain knobs
    for (int i = 0; i < 5; ++i) {
        const float cx = colCentres[i];
        const float cy = (i < 4) ? (eqBox.getY() + 266.0f) : (eqBox.getY() + 148.0f);
        g.setColour(juce::Colour{0xffc6d6e6}.withAlpha(0.70f));
        g.drawText("-12", static_cast<int>(cx - 56.0f), static_cast<int>(cy + 14.0f), 26, 12, juce::Justification::centredRight);
        g.drawText("+12", static_cast<int>(cx + 30.0f), static_cast<int>(cy + 14.0f), 26, 12, juce::Justification::centredLeft);
        g.drawText("0",   static_cast<int>(cx - 10.0f), static_cast<int>(cy - 48.0f), 20, 11, juce::Justification::centred);
    }

    // Bandpass filter caption
    g.setColour(juce::Colour{0xffffc280}.withAlpha(0.85f));
    g.setFont(tokens::typography::monoFont(8.5f, true));
    g.drawText("50 Hz - 15 kHz", static_cast<int>(colCentres[4] - 58.0f), static_cast<int>(eqBox.getY() + 240.0f), 116, 12,
               juce::Justification::centred);
}

// Between the HPF readout and the LPF title, and below the LPF readout.
juce::Rectangle<int> BuzzRigEditor::sslSlopeCaption(int filter) {
    return {132, kStageY + (filter == 0 ? 292 : 399), 120, 12};
}

void BuzzRigEditor::paintEqSslFaceplate(juce::Graphics& g, juce::Rectangle<float> eqBox) {
    const bool sslIsG = *processor_.getAPVTS().getRawParameterValue(param::kSslType) >= 0.5f;

    // Classic SSL 4000 cool brushed slate-grey console faceplate
    drawIndustrialChassis(g, eqBox, juce::Colour{0xff353a42}, juce::Colour{0xff20242a}, 8.0f);

    // Header title
    g.setColour(juce::Colour{0xfff0f4f8});
    g.setFont(tokens::typography::displayFont(15.0f, true, 0.14f));
    g.drawText("BRITISH CONSOLE", static_cast<int>(eqBox.getX() + 30.0f), static_cast<int>(eqBox.getY() + 10.0f), 190, 22,
               juce::Justification::centredLeft);
    g.setColour(sslIsG ? juce::Colour{0xffe85b9e} : juce::Colour{0xfff2c94c});
    g.setFont(tokens::typography::monoFont(9.0f, true));
    g.drawText(juce::String::fromUTF8(sslIsG ? "G-SERIES · PINK KNOB" : "E-SERIES · BLACK KNOB"),
               static_cast<int>(eqBox.getX() + 224.0f), static_cast<int>(eqBox.getY() + 14.0f), 260, 16,
               juce::Justification::centredLeft);

    // 5 Color-coded SSL console section frames (FILTERS | LF | LMF | HMF | HF)
    struct SecInfo { float x, w; const char* title; juce::Colour col; };
    const SecInfo secs[5] = {
        {eqBox.getX() + 20.0f,  176.0f, "FILTERS",  juce::Colour{0xff8a929e}},
        {eqBox.getX() + 208.0f, 174.0f, "LF",       sslIsG ? juce::Colour{0xffd64b8a} : juce::Colour{0xffdce2ea}},
        {eqBox.getX() + 394.0f, 186.0f, "LMF",      juce::Colour{0xff2d74c4}},
        {eqBox.getX() + 592.0f, 186.0f, "HMF",      juce::Colour{0xff2f995b}},
        {eqBox.getX() + 790.0f, 162.0f, "HF",       juce::Colour{0xffc83d3d}}
    };

    for (const auto& s : secs) {
        const auto fr = juce::Rectangle<float>(s.x, eqBox.getY() + 48.0f, s.w, 312.0f);
        g.setColour(juce::Colours::black.withAlpha(0.18f));
        g.fillRoundedRectangle(fr, 4.0f);
        g.setColour(juce::Colour{0xffd8dfe8}.withAlpha(0.24f));
        g.drawRoundedRectangle(fr, 4.0f, 1.0f);
        g.setColour(s.col);
        g.fillRect(fr.getX() + 12.0f, fr.getY() + 22.0f, fr.getWidth() - 24.0f, 2.5f);
        g.setColour(juce::Colour{0xfff0f4f8}.withAlpha(0.92f));
        g.setFont(tokens::typography::displayFont(11.0f, true, 0.14f));
        g.drawText(s.title, static_cast<int>(fr.getX()), static_cast<int>(fr.getY() + 4.0f), static_cast<int>(fr.getWidth()), 16,
                   juce::Justification::centred);
    }

    // Small slope captions in FILTERS section
    g.setColour(juce::Colour{0xffb9c2ce}.withAlpha(0.75f));
    g.setFont(tokens::typography::monoFont(8.0f, true));
    g.drawText("18 dB/OCT", sslSlopeCaption(0), juce::Justification::centred);
    g.drawText("12 dB/OCT", sslSlopeCaption(1), juce::Justification::centred);
}

void BuzzRigEditor::paintEqNeveFaceplate(juce::Graphics& g, juce::Rectangle<float> eqBox) {
    // Neve 1073 style hammered blue-grey faceplate with white silkscreen
    drawIndustrialChassis(g, eqBox, juce::Colour{0xff6f879d}, juce::Colour{0xff4d6277}, 8.0f);

    const juce::Colour silk{0xfff2f4f1};
    const juce::Colour neveRed{0xffe8654f};

    // Header: model plate + transformer badge
    g.setColour(silk);
    g.setFont(tokens::typography::displayFont(17.0f, true, 0.18f));
    g.drawText("BRITISH VINTAGE", static_cast<int>(eqBox.getX() + 30.0f), static_cast<int>(eqBox.getY() + 8.0f), 220, 24,
               juce::Justification::centredLeft);
    g.setColour(silk.withAlpha(0.78f));
    g.setFont(tokens::typography::monoFont(9.0f, true));
    g.drawText(juce::String::fromUTF8("MIC / LINE AMPLIFIER  ·  3-BAND EQUALISER"),
               static_cast<int>(eqBox.getX() + 254.0f), static_cast<int>(eqBox.getY() + 14.0f), 332, 16,
               juce::Justification::centredLeft);

    struct Sec { float cx, w; const char* title; juce::Colour strip; };
    const Sec secs[6] = {
        {180.0f, 132.0f, "INPUT",  neveRed},
        {325.0f, 132.0f, "HIGH PASS", silk},
        {475.0f, 152.0f, "LOW",    silk},
        {640.0f, 152.0f, "MID",    silk},
        {800.0f, 132.0f, "HIGH",   silk},
        {950.0f, 132.0f, "OUTPUT", neveRed}
    };
    for (const auto& s : secs) {
        const auto fr = juce::Rectangle<float>(s.cx - s.w * 0.5f, eqBox.getY() + 48.0f, s.w, 312.0f);
        g.setColour(juce::Colours::black.withAlpha(0.14f));
        g.fillRoundedRectangle(fr, 4.0f);
        g.setColour(silk.withAlpha(0.45f));
        g.drawRoundedRectangle(fr, 4.0f, 1.0f);
        g.setColour(s.strip.withAlpha(0.9f));
        g.fillRect(fr.getX() + 12.0f, fr.getY() + 22.0f, fr.getWidth() - 24.0f, 2.0f);
        g.setColour(silk);
        g.setFont(tokens::typography::displayFont(11.0f, true, 0.16f));
        g.drawText(s.title, static_cast<int>(fr.getX()), static_cast<int>(fr.getY() + 4.0f), static_cast<int>(fr.getWidth()), 16,
                   juce::Justification::centred);
    }

    // Radial silkscreen labels around stepped frequency selectors
    auto radial = [&](float cx, float cy, const char* const* labels, int n, float radius) {
        const float startA = juce::MathConstants<float>::pi * 1.22f;
        const float endA   = juce::MathConstants<float>::pi * 2.78f;
        g.setFont(tokens::typography::monoFont(8.0f, true));
        g.setColour(silk.withAlpha(0.88f));
        for (int s = 0; s < n; ++s) {
            const float a = startA + (static_cast<float>(s) / static_cast<float>(n - 1)) * (endA - startA);
            g.drawText(labels[s], static_cast<int>(cx + std::sin(a) * radius - 20.0f), static_cast<int>(cy - std::cos(a) * radius - 6.0f),
                       40, 12, juce::Justification::centred);
        }
    };
    static constexpr const char* kHpfR[5] = {"OUT", "50", "80", "160", "300"};
    static constexpr const char* kLfR[4]  = {"35", "60", "110", "220"};
    static constexpr const char* kMidR[6] = {"360", "700", "1.6k", "3.2k", "4.8k", "7.2k"};
    const float freqCy = eqBox.getY() + 148.0f;
    radial(325.0f, freqCy, kHpfR, 5, 54.0f);
    radial(475.0f, freqCy, kLfR, 4, 54.0f);
    radial(640.0f, freqCy, kMidR, 6, 54.0f);

    // Gain silkscreen (±16 / ±18 / ±16) and fixed 12 kHz marking
    auto gainSilk = [&](float cx, float cy, const char* lo, const char* hi) {
        g.setFont(tokens::typography::monoFont(8.0f, true));
        g.setColour(silk.withAlpha(0.85f));
        g.drawText(lo, static_cast<int>(cx - 58.0f), static_cast<int>(cy + 14.0f), 28, 12, juce::Justification::centredRight);
        g.drawText(hi, static_cast<int>(cx + 30.0f), static_cast<int>(cy + 14.0f), 28, 12, juce::Justification::centredLeft);
        g.drawText("0", static_cast<int>(cx - 10.0f), static_cast<int>(cy - 49.0f), 20, 11, juce::Justification::centred);
    };
    const float gainCy = eqBox.getY() + 266.0f;
    gainSilk(475.0f, gainCy, "-16", "+16");
    gainSilk(640.0f, gainCy, "-18", "+18");
    gainSilk(800.0f, gainCy, "-16", "+16");

    g.setFont(tokens::typography::monoFont(9.0f, true));
    g.setColour(silk.withAlpha(0.9f));
    g.drawText("12 kHz", static_cast<int>(800.0f - 40.0f), static_cast<int>(freqCy - 10.0f), 80, 14, juce::Justification::centred);
    g.setFont(tokens::typography::monoFont(8.0f, true));
    g.setColour(silk.withAlpha(0.7f));
    g.drawText("SHELF", static_cast<int>(800.0f - 40.0f), static_cast<int>(freqCy + 4.0f), 80, 12, juce::Justification::centred);
    g.drawText("18 dB/OCT", static_cast<int>(325.0f - 50.0f), static_cast<int>(eqBox.getY() + 346.0f), 100, 12, juce::Justification::centred);
    g.drawText("dB  GAIN", static_cast<int>(180.0f - 50.0f), static_cast<int>(eqBox.getY() + 346.0f), 100, 12, juce::Justification::centred);
    g.drawText("dB  TRIM", static_cast<int>(950.0f - 50.0f), static_cast<int>(eqBox.getY() + 346.0f), 100, 12, juce::Justification::centred);
}

void BuzzRigEditor::paintEqStage(juce::Graphics& g) {
    const float sy = static_cast<float>(kStageY);
    // Live response curve glass bar above rack EQ
    drawEqCurve(g, juce::Rectangle<float>(84.0f, sy + 8.0f, 972.0f, 104.0f));

    // Shared 19" rack chassis + rubber feet + rack ears
    const auto eqBox = juce::Rectangle<float>(84.0f, sy + 120.0f, 972.0f, 376.0f);
    for (float x : {eqBox.getX() + 34.0f, eqBox.getRight() - 86.0f}) {
        const juce::Rectangle<float> foot(x, eqBox.getBottom() - 2.0f, 52.0f, 16.0f);
        finish::shadow(g, foot, 3.0f);
        finish::face(g, foot, 3.0f, tokens::surface::bgBase);
    }

    const int eqModeIdx = std::clamp(static_cast<int>(std::lround(*processor_.getAPVTS().getRawParameterValue(param::kEqMode))), 0, 3);
    if (preEqShown_)         drawIndustrialChassis(g, eqBox, tokens::surface::metalBrushed, tokens::surface::bgPanel, 8.0f);
    else if (eqModeIdx == 0) paintEqClassicFaceplate(g, eqBox);
    else if (eqModeIdx == 1) paintEqApiFaceplate(g, eqBox);
    else if (eqModeIdx == 3) paintEqNeveFaceplate(g, eqBox);
    else                     paintEqSslFaceplate(g, eqBox);

    // 19" rack ears
    const auto& earL = getEqRackEarL();
    const auto& earR = getEqRackEarR();
    if (earL.isValid()) {
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(earL, juce::Rectangle<float>(eqBox.getX() - 42.0f, eqBox.getY(), 50.0f, eqBox.getHeight()),
                    juce::RectanglePlacement::stretchToFit);
    }
    if (earR.isValid()) {
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(earR, juce::Rectangle<float>(eqBox.getRight() - 8.0f, eqBox.getY(), 50.0f, eqBox.getHeight()),
                    juce::RectanglePlacement::stretchToFit);
    }
}

// Left half of page 2; the right half (x 582..1116) is the Reverse Delay card.
void BuzzRigEditor::paintTremoloCard(juce::Graphics& g) {
    const float sy = static_cast<float>(kStageY);
    const auto box = juce::Rectangle<float>(24.0f, sy + 62.0f, 534.0f, 404.0f);
    const bool sec = *processor_.getAPVTS().getRawParameterValue(param::kPostFxSecOn) >= 0.5f;
    const bool own = *processor_.getAPVTS().getRawParameterValue(param::kTremOn) >= 0.5f, on = sec && own;
    drawStompboxChassis(g, box, juce::Colour{0xff2b2f35}, juce::Colour{0xff14161a}, 10.0f, false, true);
    const auto win = box.reduced(22.0f, 0.0f).withHeight(52.0f).translated(0.0f, 22.0f);
    drawInsetPanel(g, win, 4.0f, tokens::surface::bgBase, tokens::accent::neonCyan.withAlpha(on ? .95f : .35f), on);
    g.setColour(tokens::accent::neonCyanBright);
    g.setFont(tokens::typography::displayFont(24.f, true, .05f));
    g.drawText("TREMOLO", win.reduced(12.f, 0.f), juce::Justification::centredLeft);
    g.setFont(tokens::typography::monoFont(11.f, true));
    g.drawText(pedal::stateText(sec, own), win.reduced(12.f, 0.f), juce::Justification::centredRight);
    g.setColour(tokens::text::muted);
    g.setFont(tokens::typography::displayFont(8.5f, true, tokens::typography::labelTracking));
    auto label = [&](const char* text, int x, int y, int w) { g.drawText(text, x, kStageY + y, w, 12, juce::Justification::centred); };
    label("MODE", 66, 158, 170);
    label("SHAPE", 256, 158, 170);
    label("SYNC", 450, 152, 60);
    label("NOTE", 81, 332, 100);
    drawIndustrialNameplate(g, juce::Rectangle<float>(box.getCentreX() - 55.0f, box.getBottom() - 32.0f, 110.0f, 20.0f), "ENGAGE", on);
}

void BuzzRigEditor::paintReverseCard(juce::Graphics& g) {
    const float sy = static_cast<float>(kStageY);
    const auto box = juce::Rectangle<float>(582.0f, sy + 62.0f, 534.0f, 404.0f);
    const auto& apvts = processor_.getAPVTS();
    const bool sec = *apvts.getRawParameterValue(param::kPostFxSecOn) >= 0.5f;
    const bool own = *apvts.getRawParameterValue(param::kRdlOn) >= 0.5f, on = sec && own;
    const bool host = *apvts.getRawParameterValue(param::kRdlSync) >= 0.5f;
    drawStompboxChassis(g, box, juce::Colour{0xff2b2f35}, juce::Colour{0xff14161a}, 10.0f, false, true);
    const auto win = box.reduced(22.0f, 0.0f).withHeight(52.0f).translated(0.0f, 22.0f);
    drawInsetPanel(g, win, 4.0f, tokens::surface::bgBase, tokens::accent::neonCyan.withAlpha(on ? .95f : .35f), on);
    g.setColour(tokens::accent::neonCyanBright);
    g.setFont(tokens::typography::displayFont(24.f, true, .05f));
    g.drawText("REVERSE DELAY", win.reduced(12.f, 0.f), juce::Justification::centredLeft);
    // The effective time; in Host mode says when the note does not fit into the line.
    juce::String time = juce::String(juce::roundToInt(reverseShownMs())) + " ms";
    if (host && processor_.getReverseNoteMs() > ReverseDelay::kMaxTimeMs + 0.5f) time << " (MAX)";
    if (host && processor_.getReverseNoteMs() < ReverseDelay::kMinTimeMs - 0.5f) time << " (MIN)";
    g.setFont(tokens::typography::monoFont(11.f, true));
    g.drawText(juce::String(pedal::stateText(sec, own)) + "  |  " + time, win.reduced(12.f, 0.f), juce::Justification::centredRight);
    g.setColour(tokens::text::muted);
    g.setFont(tokens::typography::displayFont(8.5f, true, tokens::typography::labelTracking));
    auto label = [&](const char* text, int x, int y, int w) { g.drawText(text, x, kStageY + y, w, 12, juce::Justification::centred); };
    label("SYNC", 608, 292, 60);
    label("NOTE", 682, 292, 100);
    drawIndustrialNameplate(g, juce::Rectangle<float>(box.getCentreX() - 55.0f, box.getBottom() - 32.0f, 110.0f, 20.0f), "ENGAGE", on);
}

void BuzzRigEditor::paintPostFxStage(juce::Graphics& g) {
    if (postFxPages_.getShownPage() == 2) return; // CHORD HOLD is a card
    if (postFxPages_.getShownPage() == 1) {
        paintTremoloCard(g);
        paintReverseCard(g);
        return;
    }
    const float sy = static_cast<float>(kStageY);
    const auto dlyBox = juce::Rectangle<float>(160.0f + kDlyShift, sy + 96.0f, 424.0f, 342.0f);
    const auto revBox = juce::Rectangle<float>(716.0f + kRevShift, sy + 62.0f, 248.0f, 404.0f);

    // Left wide Industrial Hive DELAY pedal
    const bool sec = *processor_.getAPVTS().getRawParameterValue(param::kPostFxSecOn) >= 0.5f;
    const bool dlyOn = sec && *processor_.getAPVTS().getRawParameterValue(param::kDlyOn) >= 0.5f;
    drawStompboxChassis(g, dlyBox, juce::Colour{0xff2c3037}, juce::Colour{0xff13151a}, 10.0f, false, true);
    g.setColour(tokens::text::muted);
    g.setFont(tokens::typography::monoFont(8.0f, true));
    g.drawText("9VDC", dlyBox.withHeight(18.0f).translated(0.0f, 6.0f), juce::Justification::centred);
    g.setFont(tokens::typography::displayFont(8.5f, true, tokens::typography::labelTracking));
    g.drawText("PING PONG", static_cast<int>(dlyBox.getCentreX() - 45), static_cast<int>(dlyBox.getY() + 18), 90, 12, juce::Justification::centred);
    g.drawText("SYNC", static_cast<int>(dlyBox.getCentreX() + 72 - 25), static_cast<int>(dlyBox.getY() + 18), 50, 12, juce::Justification::centred);

    // Recessed glowing orange monospace LED screen inside DELAY
    const auto lcd = juce::Rectangle<float>(dlyBox.getX() + 112.0f, dlyBox.getY() + 76.0f, 200.0f, 52.0f);
    drawInsetPanel(g, lcd, 4.0f, juce::Colour{0xff08090b}, tokens::border::active.withAlpha(0.60f), dlyOn);

    const float dlyMs = processor_.getDelayEffectiveMs();
    const bool dlyHost = *processor_.getAPVTS().getRawParameterValue(param::kDlySync) >= 0.5f;
    const float bpm = dlyHost ? processor_.getDelayHostBpm() : 60000.0f / std::max(60.0f, dlyMs);
    const bool pp = *processor_.getAPVTS().getRawParameterValue(param::kDlyPingPong) >= 0.5f;
    g.setColour(tokens::accent::neonCyanBright);
    g.setFont(tokens::typography::monoFont(9.5f, true));
    g.drawText(pp ? "P-P: ON" : "P-P: OFF", lcd.reduced(10.0f, 6.0f).withHeight(14.0f), juce::Justification::centredRight);
    g.drawText("DELAY", lcd.reduced(10.0f, 6.0f).withHeight(14.0f), juce::Justification::centredLeft);
    g.setColour(tokens::accent::neonCyanBright);
    g.setFont(tokens::typography::monoFont(14.0f, true));
    g.drawText(juce::String(static_cast<int>(dlyMs)) + " ms", lcd.reduced(10.0f, 6.0f).withTrimmedTop(16.0f), juce::Justification::centredLeft);
    g.setColour(tokens::text::secondary);
    g.setFont(tokens::typography::monoFont(9.5f, true));
    g.drawText((dlyHost ? "HOST " : "FREE ") + juce::String(bpm, 1), lcd.reduced(10.0f, 6.0f).withHeight(14.0f), juce::Justification::centred);

    // Recessed Duck control between ENGAGE and TAP TEMPO footswitches
    const auto dlyBay = juce::Rectangle<float>(dlyBox.getCentreX() - 62.0f, dlyBox.getY() + 236.0f, 124.0f, 66.0f);
    drawInsetPanel(g, dlyBay, 5.0f, tokens::surface::bgBase, tokens::border::strong.withAlpha(0.55f), false);
    drawHexMeshFill(g, dlyBay.reduced(2.0f), 4.0f, 40.0f, 0.85f, dlyOn ? 0.28f : 0.03f, tokens::accent::neonCyan);

    drawIndustrialNameplate(g, juce::Rectangle<float>(dlyBox.getX() + 34.0f, dlyBox.getBottom() - 28.0f, 100.0f, 18.0f), "ENGAGE", dlyOn);
    drawIndustrialNameplate(g, juce::Rectangle<float>(dlyBox.getRight() - 134.0f, dlyBox.getBottom() - 28.0f, 100.0f, 18.0f), "TAP TEMPO", true);

    // Right tall Industrial Hive REV pedal with backlit hex-mesh furnace chamber centered behind SHIMMER
    const bool revOn = sec && *processor_.getAPVTS().getRawParameterValue(param::kRevOn) >= 0.5f;
    drawStompboxChassis(g, revBox, juce::Colour{0xff282b32}, juce::Colour{0xff121418}, 10.0f, false, true);
    const auto revChamber = juce::Rectangle<float>(746.0f + kRevShift, sy + 266.0f, 188.0f, 114.0f);
    drawInsetPanel(g, revChamber, 6.0f, tokens::surface::bgBase, revOn ? tokens::accent::neonCyan.withAlpha(0.75f) : tokens::border::strong.withAlpha(0.55f), revOn);
    drawHexMeshFill(g, revChamber.reduced(2.0f), 5.0f, 44.0f, 0.85f, revOn ? 0.62f : 0.06f, tokens::accent::neonCyan);
    if (revOn)
        drawNeonGlowEllipse(g, revChamber.getCentre(), 68.0f, 0.72f);
    drawSocketScrew(g, {revChamber.getX() + 7.0f, revChamber.getY() + 7.0f}, 2.4f);
    drawSocketScrew(g, {revChamber.getRight() - 7.0f, revChamber.getY() + 7.0f}, 2.4f);
    drawSocketScrew(g, {revChamber.getX() + 7.0f, revChamber.getBottom() - 7.0f}, 2.4f);
    drawSocketScrew(g, {revChamber.getRight() - 7.0f, revChamber.getBottom() - 7.0f}, 2.4f);

    g.setColour(tokens::text::muted);
    g.setFont(tokens::typography::monoFont(8.0f, true));
    g.setFont(tokens::typography::displayFont(8.5f, true, tokens::typography::labelTracking));
    g.drawText("DARK", static_cast<int>(revBox.getCentreX() - 32), static_cast<int>(revBox.getY() + 186), 64, 12, juce::Justification::centred);
    drawIndustrialNameplate(g, juce::Rectangle<float>(revBox.getX() + 26.0f, revBox.getBottom() - 32.0f, revBox.getWidth() - 52.0f, 22.0f),
                            "REV", revOn, "SHIMMER");

    // Shimmer & Freeze (independent FDN, 14-shimmer / 14-freeze)
    const auto box = juce::Rectangle<float>(736.0f, sy + 62.0f, 382.0f, 404.0f);
    const bool own = *processor_.getAPVTS().getRawParameterValue(param::kShimmerOn) >= 0.5f, on = sec && own;
    const bool frozen = *processor_.getAPVTS().getRawParameterValue(param::kShimmerFreeze) >= 0.5f;
    drawStompboxChassis(g, box, juce::Colour{0xff2b2f35}, juce::Colour{0xff14161a}, 10.0f, false, true);
    const auto win = box.reduced(22.0f, 0.0f).withHeight(52.0f).translated(0.0f, 22.0f);
    drawInsetPanel(g, win, 4.0f, tokens::surface::bgBase, juce::Colour{0xffbc9cff}.withAlpha(on ? .95f : .45f), on);
    g.setColour(juce::Colour{0xffbc9cff});
    g.setFont(tokens::typography::displayFont(24.f, true, .05f));
    g.drawText("SHIMMER", win.reduced(12.f, 0.f), juce::Justification::centredLeft);
    g.setFont(tokens::typography::monoFont(11.f, true));
    g.drawText(frozen && on ? "FROZEN" : pedal::stateText(sec, own), win.reduced(12.f, 0.f), juce::Justification::centredRight);
    g.setColour(tokens::text::muted);
    g.setFont(tokens::typography::displayFont(8.5f, true, tokens::typography::labelTracking));
    g.drawText("PITCH INTERVAL", juce::Rectangle<float>(box.getX(), sy + 250.f, box.getWidth(), 14.f), juce::Justification::centred);
    drawIndustrialNameplate(g, juce::Rectangle<float>(box.getX() + 46.0f, box.getBottom() - 32.0f, 110.0f, 20.0f), "ENGAGE", on);
    drawIndustrialNameplate(g, juce::Rectangle<float>(box.getRight() - 156.0f, box.getBottom() - 32.0f, 110.0f, 20.0f), "FREEZE", frozen && on);
}

// ============================================================================
// Main Paint
// ============================================================================

void BuzzRigEditor::paint(juce::Graphics& g) { g.fillAll(juce::Colour(0xff0d0f12)); }

void BuzzRigEditor::paintCanvas(juce::Graphics& g) {
    if (!kInput_ || !kGate_ || !kOutput_)
        return;

    g.drawImage(backdrop_, canvas_.getLocalBounds().toFloat());

    for (int dx : {172, 486, 868, 966}) {
        g.setColour(juce::Colour{0xff08090c});
        g.drawVerticalLine(dx, static_cast<float>(kTopNavH + 14), static_cast<float>(kStageY - 14));
        g.setColour(juce::Colours::white.withAlpha(0.06f));
        g.drawVerticalLine(dx + 1, static_cast<float>(kTopNavH + 14), static_cast<float>(kStageY - 14));
    }

    // Vertical Input & Output Level Meters
    drawVerticalMeter(g, inMeterRect_, meterInDb_);
    drawVerticalMeter(g, outMeterRect_, meterOutDb_);

    if (gateDot_) // the Noise Gate in the header: open or closed, beside its words
        drawLedJewel(g, {243.0f, 102.0f}, 3.0f, true, gateDotOpen_ ? palette::kEmerald : palette::kCrimson);

    // Include the cabinet and pedal shadows beyond the stage bounds.
    if (g.clipRegionIntersects(stageRect_.getSmallestIntegerContainer().expanded(20))) {
        switch (activeTab_) {
            case ActiveTab::Synth:     // the tab paints itself
            case ActiveTab::Amp:       // GlassAmpPage
            case ActiveTab::Creative: break;
            case ActiveTab::PreFx:  paintPreFxStage(g);  break;
            case ActiveTab::Pitch:  paintPitchStage(g);  break;
            case ActiveTab::Drive:  break; // the tab paints itself
            case ActiveTab::Mod:    break; // the tab paints itself
            case ActiveTab::Cab:    paintCabStage(g); break;
            case ActiveTab::Ir:     break; // module cards paint themselves
            case ActiveTab::Nam:    break; // the tab paints itself
            case ActiveTab::Eq:     paintEqStage(g); break;
            case ActiveTab::PostFx: paintPostFxStage(g); break;
        }
    }

    // Zone 5: Slim Footer Bar
    const int fy = canvas_.getHeight() - kFooterH;
    // Footer pipe separators
    g.setColour(juce::Colour{0xff2c303a});
    for (int px : {94, 152, 206, 294})
        g.drawVerticalLine(px, static_cast<float>(fy + 11), static_cast<float>(canvas_.getHeight() - 11));
}

// ============================================================================
// Layout (1140 x 780)
// ============================================================================

void BuzzRigEditor::resized() {
    if (!kInput_ || !kGate_ || !kTranspose_ || !kOutput_ || ampKnobs_[0] == nullptr || !kRevHighCut_)
        return;

    const float scale = static_cast<float>(getWidth()) / static_cast<float>(kBaseW);
    canvas_.setTransform(juce::AffineTransform::scale(scale));
    canvas_.setBounds(0, 0, kBaseW, kBaseH);
    const int W = kBaseW;
    const int H = kBaseH;

    const int pixelW = juce::roundToInt(static_cast<float>(W) * scale);
    if (scale > 0.0f && backdrop_.getWidth() != pixelW) {
        backdrop_ = juce::Image(juce::Image::RGB, pixelW, juce::roundToInt(static_cast<float>(H) * scale), false);
        juce::Graphics bg(backdrop_);
        bg.addTransform(juce::AffineTransform::scale(scale));
        const auto field = canvas_.getLocalBounds().withTrimmedTop(kStageY).withTrimmedBottom(kFooterH).toFloat();
        bg.fillAll(juce::Colour(0xff0d0f12));
        finish::tile(bg, field, 0.f, finish::textures().noiseTile);
        bg.setColour(juce::Colour(0xff363b42));
        for (int x = 18; x < W; x += 24)
            for (int y = kStageY + 16; y < H - kFooterH - kSwitcherZoneH; y += 24)
                bg.fillEllipse(static_cast<float>(x), static_cast<float>(y), 2.f, 2.f);

        // Map a circular falloff onto the full width and height of the stage.
        const auto c = field.getCentre();
        const juce::ColourGradient vignette(juce::Colours::transparentBlack, c,
            juce::Colour::fromRGBA(0,0,0,130), field.getTopLeft().withX(c.x), true);
        juce::FillType shade(vignette);
        shade.transform = juce::AffineTransform::scale(field.getWidth()/field.getHeight(),1.f,c.x,c.y);
        bg.setFillType(shade);
        bg.fillRect(field);
        finish::face(bg, canvas_.getLocalBounds().removeFromTop(kStageY).toFloat(), 1.f, juce::Colour(0xff171a21));
        finish::face(bg, canvas_.getLocalBounds().removeFromBottom(kFooterH).toFloat(), 1.f, juce::Colour(0xff101216));
    }

    navBar_.setBounds(0, 0, W, kTopNavH);

    // ---- Zone 2: Global Control Bar (56..154) ----
    inMeterRect_  = juce::Rectangle<float>(18.0f, 68.0f, 8.0f, 74.0f);
    outMeterRect_ = juce::Rectangle<float>(static_cast<float>(W - 26), 68.0f, 8.0f, 74.0f);

    placeKnob(*kInput_, 50, 76, 54, 54);
    learnTargetBtn_.setBounds(112, 78, 56, 24); // right of the INPUT knob
    learnBtn_.setBounds(112, 106, 56, 24);
    learnPanel_.setBounds(18, kStageY + 2, 360, 48);
    placeKnob(*kGate_, 182, 76, 54, 54);
    placeKnob(*kTranspose_, 307, 76, 54, 54);
    pitchHqBtn_.setBounds(368, 91, 30, 24);
    inputModeSwitch_.setBounds(402, 70, 82, 66);
    uiScaleBtn_.setBounds(20, 30, 74, 24);
    uiScaleBtn_.toFront(false);
    noticesBtn_.setBounds(98, 30, 78, 24);
    noticesBtn_.toFront(false);
    missingBtn_.setBounds(W - 160, 15, 142, 24); // right of the last tab, where BOOST stood
    missingBtn_.toFront(false);
    missingPanel_.setBounds(0, kTopNavH, W, H - kTopNavH - kFooterH);

    // Center preset cluster (x = 504..856)
    presetPrevBtn_.setBounds(504, 59, 42, 26);
    presetNextBtn_.setBounds(550, 59, 42, 26);
    presetKindLabel_.setBounds(596, 59, 132, 26);
    rigAbLabel_.setBounds(596, 59, 132, 26); // "Switching..." or what went wrong, in place of the kind
    presetSaveBtn_.setBounds(732, 59, 60, 26);
    presetLoadBtn_.setBounds(796, 59, 60, 26);
    presetBox_.setBounds(504, 89, 352, 26);
    rigABtn_.setBounds(504, 126, 112, 26);
    rigBBtn_.setBounds(616, 126, 112, 26);
    rigCopyAbBtn_.setBounds(732, 126, 124, 26); // one button in one place: from the side that plays
    rigCopyBaBtn_.setBounds(732, 126, 124, 26);
    rigCopyPanel_.setBounds(504, kStageY + 8, RigCopyPanel::kWidth, RigCopyPanel::kHeight); // below its buttons

    // Doubler + Output
    placeKnob(*kDoublerSpread_, 872, 76, 54, 54);
    doublerBtn_.setBounds(930, 91, 34, 24);
    limOnBtn_.setBounds(972, 52, 56, 24);
    placeKnob(*kLimCeiling_, 981, 76, 36, 36, true, false);
    limMeter_.setBounds(973, 131, 52, 17);
    placeKnob(*kOutput_, W - 102, 76, 54, 54);

    // ---- Zone 3: Stage Containers ----
    const auto stageBounds = juce::Rectangle<int>(0, kStageY, W, H - kStageY - kSwitcherZoneH - kFooterH);
    stageRect_ = stageBounds.toFloat();
    synthPage_.setBounds(stageBounds);
    drivePage_.setBounds(stageBounds);
    namPage_.setBounds(stageBounds);
    namSecBtn_.setBounds(908, 14, 208, 26);
    preFxPage_.setBounds(stageBounds);
    pitchPage_.setBounds(stageBounds);
    modPage_.setBounds(stageBounds);
    creativePage_.setBounds(stageBounds);
    ampPage_.setBounds(stageBounds);
    cabPage_.setBounds(stageBounds);
    eqPage_.setBounds(stageBounds);
    postFxPage_.setBounds(stageBounds);

    // SYNTH and CREATIVE: cards of the modules that are not connected yet
    synthTab_.setBounds(synthPage_.getLocalBounds());
    glitchCard_.setBox({24, 24, 352, 480}); // 480: the full control sets (16-ui-creative) keep 44 px knobs
    radioCard_.setBox({394, 24, 352, 480});
    chordHoldCard_.setBox({394, 24, 352, 480}); // page 3 of POST-FX
    crushCard_.setBox({24, 24, 352, 480}); // page 2 of CREATIVE, in the order of the sound
    cloudCard_.setBox({394, 24, 352, 480});

    // 16-ui-tract: page buttons and the cards of the planned modules
    for (auto* pages : {&ampPages_, &cabPages_, &creativePages_}) pages->layout(drivePage_.getLocalBounds());
    namAmpCard_.setBox({24, 24, 420, 480});
    piezoCard_.setBox({460, 24, 300, 480});
    secondAmpCard_.setBox({776, 24, 340, 480});
    irSlotsCard_.setBox({24, 24, 740, 480});
    irBallCard_.setBox({24, 24, 1092, 480});
    alignCard_.setBox({780, 24, 336, 314});
    secondCabCard_.setBox({780, 346, 336, 158});
    eqPositionRow_.setBounds(356, 498, 520, 22); // beside the Doubler list

    // PRE-FX page: section switch and, on request, the Trance Gate card {440, 52, 680, 420}; the pedals are in PreFxTab
    {
        preFxTab_.setBounds(preFxPage_.getLocalBounds());
        preFxSecBtn_.setBounds(20, 14, 220, 26);
        tgStepsBox_.setBounds(460, 138, 180, 24);
        tgRateBox_.setBounds(690, 138, 180, 24);
        tgTriggerBox_.setBounds(920, 138, 180, 24);
        tgSteps_.setBounds(460, 172, 640, 166);
        placeKnob(*kTgAttack_,  478, 372, 64, 64);
        placeKnob(*kTgRelease_, 584, 372, 64, 64);
        placeKnob(*kTgSwing_,   690, 372, 64, 64);
        placeKnob(*kTgMix_,     796, 372, 64, 64);
        placeKnob(*kTgThresh_,  902, 372, 64, 64);
        tgOnBtn_.setBounds(1016, 376, 74, 60);
        for (juce::Component* c : std::initializer_list<juce::Component*>{&tgSteps_, &tgStepsBox_, &tgRateBox_, &tgTriggerBox_, &tgOnBtn_})
            c->setVisible(tranceShown_);
        for (auto* k : {kTgAttack_, kTgRelease_, kTgSwing_, kTgMix_, kTgThresh_})
            PreFxTab::setShown({k->slider.get(), k->title.get(), k->value.get()}, tranceShown_);
    }

    // PITCH page: WOW + OCT
    {
        wowTreadle_.setBounds(212 + kWowShift, 78, 174, 368);
        placeKnob(*kWowMix_, 454 + kWowShift, 96, 70, 70);
        wowModeSel_.setBounds(418 + kWowShift, 188, 146, 126);
        wowOnBtn_.setBounds(458 + kWowShift, 362, 64, 64);

        const juce::Rectangle<int> oct(kOctX, kOctY, kOctW, pedal::kHeight);
        const int middle = oct.getCentreX();
        placeKnob(*kOct1_,   middle - 70, oct.getY() + 37,  54, 54);
        placeKnob(*kOct2_,   middle + 16, oct.getY() + 37,  54, 54);
        placeKnob(*kOctDry_, middle - 27, oct.getY() + 129, 54, 54);
        const int subAir = kSubAirX + kSubAirW / 2 - 41;
        placeKnob(*kSub_, subAir, kOctY + 101, 82, 82);
        placeKnob(*kAir_, subAir, kOctY + 225, 82, 82);
        pitchPedals_.setBounds(pitchPage_.getLocalBounds());
        multivoicer_.setBounds(56, 52, MultivoicerPanel::kWidth, MultivoicerPanel::kHeight);
        pitchSecBtn_.setBounds(128, 9, 96, 28);
        pitchPedalsView_.setBounds(228, 9, 262, 28);
        mvPower_.setBounds(812, 9, 96, 28);
        pitchMultiView_.setBounds(914, 9, 196, 28);
        octOnBtn_.setBounds(pedal::footswitch(oct));
    }

    // MOD page: the section switch; the pedals are in ModTab
    modTab_.setBounds(modPage_.getLocalBounds());
    modSecBtn_.setBounds(24, 14, 190, 26);

    driveSecBtn_.setBounds(908, 14, 208, 26);

    // 3. Amp page (picture, NAM bar, 8 knobs)
    glassAmp_.setBounds(GlassAmpPage::bounds());
    {
        ampSlotNameLabel_.setBounds(82, 12, 516, 30);
        ampUseNamBtn_.setBounds(608, 14, 96, 26);
        ampNormNamBtn_.setBounds(710, 14, 96, 26);
        ampLoadBtn_.setBounds(812, 14, 88, 26);
        ampCabChoiceBtn_.setBounds(906, 14, 84, 26);
        ampClearNamBtn_.setBounds(994, 14, 64, 26);

        for (int i = 0; i < glass::kKnobs; ++i) ampKnobs_[static_cast<size_t>(i)]->setBounds(GlassKnob::boundsInPage(i));
        ampBrightBtn_.setBounds(GlassBrightSwitch::boundsInPage()); // the page of the tab starts where the picture does
    }

    // 4. Cab Page (DualSpeakerStack + Left/Right Side Columns)
    {
        speakerStack_.setBounds(344, 14, 452, 412);
        placeKnob(*kCabDynamics_, 544, 446, 52, 52);

        auto layoutSide = [&](int x,
                              juce::TextButton& prevB, juce::TextButton& nextB,
                              juce::ComboBox& box, juce::TextButton& onB,
                              juce::Label& statusLbl, juce::TextButton& clearIrB,
                              KnobUnit* pos, KnobUnit* dist, KnobUnit* lvl, KnobUnit* pan,
                              KnobUnit* dly, KnobUnit* hpf, KnobUnit* lpf,
                              juce::TextButton& phB) {
            prevB.setBounds(x, 22, 26, 22);
            nextB.setBounds(x + 30, 22, 26, 22);

            box.setBounds(x, 52, 214, 34);
            onB.setBounds(x + 218, 52, 34, 34);

            statusLbl.setBounds(x, 90, 220, 20);
            clearIrB.setBounds(x + 224, 90, 28, 20);

            placeKnob(*pos,  x + 28,  132, 66, 66);
            placeKnob(*dist, x + 158, 132, 66, 66);
            placeKnob(*lvl,  x + 28,  248, 66, 66);
            placeKnob(*pan,  x + 158, 248, 66, 66);

            placeKnob(*dly, x + 10,  362, 52, 52);
            placeKnob(*hpf, x + 100, 362, 52, 52);
            placeKnob(*lpf, x + 190, 362, 52, 52);

            phB.setBounds(x + 56, 452, 140, 30);
        };
        for (size_t i = 0; i < irRack_.size(); ++i) { // 11-mir-ui: in the free places of the racks
            const int x = i == 0 ? 22 : 866;
            irRack_[i].load.setBounds(x + 172, 22, 80, 22);
            irRack_[i].mute.setBounds(x, 452, 52, 30);
            irRack_[i].solo.setBounds(x + 200, 452, 52, 30);
        }
        // A file may be dropped on the whole half of page 1 and on the whole strip of page 2.
        std::array<IrDropArea::Place, DualCabIR::kNumSlots> places{{{0, {12, 10, 558, 506}}, {0, {570, 10, 558, 506}}}};
        for (int i = DualCabIR::kNumCabs; i < DualCabIR::kNumSlots; ++i)
            places[static_cast<size_t>(i)] = {1, {24 + kIrStripWidth * (i - DualCabIR::kNumCabs), 116, kIrStripWidth, 350}};
        cabPage_.setPlaces(places);

        layoutSide(22, cabAPrevBtn_, cabANextBtn_, cabABuiltinBox_, cabAOnBtn_,
                   cabAIrStatusLabel_, cabAClearIrBtn_,
                   kCabAPos_, kCabADist_, kCabALvl_, kCabAPan_, kCabADly_, kCabAHpf_, kCabALpf_, cabAPhaseBtn_);
        layoutSide(866, cabBPrevBtn_, cabBNextBtn_, cabBBuiltinBox_, cabBOnBtn_,
                   cabBIrStatusLabel_, cabBClearIrBtn_,
                   kCabBPos_, kCabBDist_, kCabBLvl_, kCabBPan_, kCabBDly_, kCabBHpf_, kCabBLpf_, cabBPhaseBtn_);
    }

    // 5. EQ Page (Classic 9-Band / API 550B / SSL 4000 E/G)
    {
        const auto eqLocal = eqPage_.getLocalBounds();
        eqClassicPane_.setBounds(eqLocal);
        eqApiPane_.setBounds(eqLocal);
        eqSslPane_.setBounds(eqLocal);
        eqNevePane_.setBounds(eqLocal);

        eqFlatBtn_.setBounds(574, 129, 60, 24);
        preEqViewBtn_.setBounds(640, 129, 66, 24);
        preEqPane_.setBounds(eqLocal);
        palmStrip_.setBounds(870, 690, 246, 34); // the place of 16-ui-amp-types, clear of its wider row of amps
        eqModeSel_.setBounds(708, 129, 330, 24);
        eqFlatBtn_.toFront(false);
        eqModeSel_.toFront(false);

        // 5a. Classic 9-Band Graphic EQ
        eqHpfLabel_.setBounds(106, 178, 124, 18);
        placeKnob(*kEqHpf_, 132, 242, 72, 72, false, false);
        eqPowerBtn_.setBounds(132, 362, 72, 60);

        const int eqStartX = 278;
        const int eqSpacing = 69;
        for (int i = 0; i < 9; ++i) {
            auto& k = *kEqBands_[static_cast<size_t>(i)];
            const int fx = eqStartX + i * eqSpacing;
            k.value->setVisible(true);
            k.value->setBounds(fx - 12, 178, 60, 16);
            k.slider->setBounds(fx, 198, 36, 218);
            k.title->setVisible(true);
            k.title->setBounds(fx - 12, 420, 60, 16);
        }

        eqLpfLabel_.setBounds(908, 178, 124, 18);
        placeKnob(*kEqLpf_, 934, 242, 72, 72, false, false);

        doublerLayoutBox_.setBounds(92, 498, 250, 22); // below the rack, clear of the console faceplates
        doublerLayoutBox_.toFront(false);

        // 5b. API 550B 4-Band Stepped Parametric EQ
        const int apiCols[5] = {180, 371, 561, 751, 951};
        placeKnob(*kApiLfFreq_,  apiCols[0] - 32, 236, 64, 64, true, false);
        placeKnob(*kApiLfGain_,  apiCols[0] - 32, 354, 64, 64, true, false);
        apiLfPeakBtn_.setBounds( apiCols[0] - 38, 444, 76, 26);

        placeKnob(*kApiLmfFreq_, apiCols[1] - 32, 236, 64, 64, true, false);
        placeKnob(*kApiLmfGain_, apiCols[1] - 32, 354, 64, 64, true, false);

        placeKnob(*kApiHmfFreq_, apiCols[2] - 32, 236, 64, 64, true, false);
        placeKnob(*kApiHmfGain_, apiCols[2] - 32, 354, 64, 64, true, false);

        placeKnob(*kApiHfFreq_,  apiCols[3] - 32, 236, 64, 64, true, false);
        placeKnob(*kApiHfGain_,  apiCols[3] - 32, 354, 64, 64, true, false);
        apiHfPeakBtn_.setBounds( apiCols[3] - 38, 444, 76, 26);

        placeKnob(*kApiOut_,     apiCols[4] - 32, 236, 64, 64, true, false);
        apiFilterBtn_.setBounds( apiCols[4] - 42, 378, 84, 30);
        apiInBtn_.setBounds(     apiCols[4] - 42, 422, 84, 34);

        // 5c. SSL 4000 E/G 4-Band Console EQ
        // FILTERS
        placeKnob(*kSslHpf_, 162, 214, 60, 60, true, true);
        placeKnob(*kSslLpf_, 162, 322, 60, 60, true, true); // row of LF GAIN, clear of "18 dB/OCT"
        sslTypeBtn_.setBounds(118, 412, 68, 28);
        sslInBtn_.setBounds(  196, 412, 68, 28);

        // LF
        placeKnob(*kSslLfFreq_, 349, 218, 60, 60, true, true);
        placeKnob(*kSslLfGain_, 349, 322, 60, 60, true, true);
        sslLfBellBtn_.setBounds(345, 424, 68, 26);

        // LMF
        placeKnob(*kSslLmfFreq_, 541, 218, 56, 56, true, true);
        placeKnob(*kSslLmfQ_,    502, 312, 52, 52, true, true);
        placeKnob(*kSslLmfGain_, 584, 312, 52, 52, true, true);
        sslLmfDiv3Btn_.setBounds(537, 424, 64, 26);

        // HMF
        placeKnob(*kSslHmfFreq_, 739, 218, 56, 56, true, true);
        placeKnob(*kSslHmfQ_,    700, 312, 52, 52, true, true);
        placeKnob(*kSslHmfGain_, 782, 312, 52, 52, true, true);
        sslHmfMul3Btn_.setBounds(735, 424, 64, 26);

        // HF
        placeKnob(*kSslHfFreq_, 925, 218, 60, 60, true, true);
        placeKnob(*kSslHfGain_, 925, 322, 60, 60, true, true);
        sslHfBellBtn_.setBounds(921, 424, 68, 26);

        // 5d. Neve 1073 (columns: INPUT | HPF | LF | MID | HF | OUTPUT)
        placeKnob(*kNeveInput_,   180 - 40, 258, 80, 80, true, false);
        neveInBtn_.setBounds(     180 - 36, 420, 72, 34);
        placeKnob(*kNeveHpf_,     325 - 32, 236, 64, 64, true, false);
        placeKnob(*kNeveLfFreq_,  475 - 32, 236, 64, 64, true, false);
        placeKnob(*kNeveLfGain_,  475 - 32, 354, 64, 64, true, false);
        placeKnob(*kNeveMidFreq_, 640 - 32, 236, 64, 64, true, false);
        placeKnob(*kNeveMidGain_, 640 - 32, 354, 64, 64, true, false);
        placeKnob(*kNeveHfGain_,  800 - 32, 354, 64, 64, true, false);
        placeKnob(*kNeveOut_,     950 - 40, 258, 80, 80, true, false);
    }

    // 6. Post-FX Page: page switch, then page 1 (DLY + REV + SHIMMER) and page 2 (TREMOLO + REVERSE DELAY)
    {
        postFxPages_.layout(postFxPage_.getLocalBounds());

        // TREMOLO
        tremModeBox_.setBounds(66, 174, 170, 26);
        tremShapeBox_.setBounds(256, 174, 170, 26);
        tremSyncBtn_.setBounds(462, 169, 36, 36);
        placeKnob(*kTremRate_,   96, 244, 70, 70);
        placeKnob(*kTremDepth_, 256, 244, 70, 70);
        placeKnob(*kTremPhase_, 416, 244, 70, 70);
        tremNoteBox_.setBounds(81, 348, 100, 24);
        tremOnBtn_.setBounds(254, 356, 74, 64);

        // REVERSE DELAY
        placeKnob(*kRdlTime_,    644, 184, 70, 70);
        placeKnob(*kRdlFb_,      814, 184, 70, 70);
        placeKnob(*kRdlMix_,     984, 184, 70, 70);
        rdlSyncBtn_.setBounds(620, 309, 36, 36);
        rdlNoteBox_.setBounds(682, 315, 100, 24);
        placeKnob(*kRdlLowCut_,  906, 292, 70, 70);
        placeKnob(*kRdlHighCut_, 1016, 292, 70, 70);
        rdlOnBtn_.setBounds(812, 356, 74, 64);

        // DLY
        dlyPingPongBtn_.setBounds(354 + kDlyShift, 128, 36, 36);
        dlySyncBtn_.setBounds(426 + kDlyShift, 128, 36, 36);
        dlyNoteBox_.setBounds(398 + kDlyShift, 199, 66, 20); // inside the LCD, bottom-right
        placeKnob(*kDlyMix_,   186 + kDlyShift, 134, 62, 62);
        placeKnob(*kDlyFb_,    496 + kDlyShift, 134, 62, 62);
        placeKnob(*kDlyTone_,  206 + kDlyShift, 240, 58, 58);
        placeKnob(*kDlyTime_,  343 + kDlyShift, 240, 58, 58);
        placeKnob(*kDlyDrive_, 480 + kDlyShift, 240, 58, 58);
        placeKnob(*kDlyDuck_, 343 + kDlyShift, 347, 58, 58);
        dlyOnBtn_.setBounds(206 + kDlyShift, 347, 64, 64);
        dlyTapBtn_.setBounds(474 + kDlyShift, 347, 64, 64);

        // REV
        revModeBox_.setBounds(786 + kRevShift, 66, 108, 20); // top of the pedal (was over the SHIMMER title)
        placeKnob(*kRevDuck_, 900 + kRevShift, 302, 56, 56);
        placeKnob(*kRevMix_,     746 + kRevShift, 108, 60, 60);
        placeKnob(*kRevDecay_,   874 + kRevShift, 108, 60, 60);
        placeKnob(*kRevLowCut_,  746 + kRevShift, 198, 56, 56);
        revDarkBtn_.setBounds(822 + kRevShift, 212, 36, 36);
        placeKnob(*kRevHighCut_, 878 + kRevShift, 198, 56, 56);
        placeKnob(*kRevShimmer_, 804 + kRevShift, 286, 72, 72);
        revOnBtn_.setBounds(804 + kRevShift, 379, 74, 56);

        // SHIMMER & FREEZE
        placeKnob(*kShimDecay_, 762,  164, 56, 56);
        placeKnob(*kShimDamp_,  854,  164, 56, 56);
        placeKnob(*kShimDuck_,  946,  164, 56, 56);
        placeKnob(*kShimMix_,   1036, 164, 56, 56);
        shimmerPitchBox_.setBounds(821, 268, 212, 26);
        shimmerOnBtn_.setBounds(800, 340, 74, 64);
        shimmerFreezeBtn_.setBounds(980, 340, 74, 64);
    }

    // ---- Zone 4: Floating Bottom Rig Quick-Switcher (4 Amp heads + 4 Cab O O switches) ----
    rigSwitcher_.setBounds(GlassAmpSelector::bounds());

    // ---- Zone 5: Slim Footer Bar + Tuner Overlay ----
    const int fy = H - kFooterH;
    footerTunerBtn_.setBounds(10, fy + 6, 82, 26);
    tunerMuteBtn_.setBounds(98, fy + 6, 50, 26);
    footerTapBtn_.setBounds(156, fy + 6, 46, 26);
    footerBpmLabel_.setBounds(212, fy + 6, 76, 26);
    rigSummaryLabel_.setBounds(298, fy + 6, 170, 26);
    statusStrip_.setBounds(474, fy + 3, 522, 32);
    midiLearnBtn_.setBounds(1002, fy + 6, 60, 26);
    uiScaleBtn_.toFront(false);
    learnLayer_.setBounds(0, 0, W, H - kFooterH);
    learnLayer_.setOpenStrip(kTopNavH);

    tunerOverlay_.setBounds(16, fy - 142, 360, 134);
}

// ============================================================================
// 16-tabs: typed values, MIDI Learn, readouts, presets, scale
// ============================================================================

void BuzzRigEditor::bindCombo(juce::Component& parent, juce::ComboBox& box, const char* paramId) {
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*>(processor_.getAPVTS().getParameter(paramId)))
        box.addItemList(p->choices, 1);
    box.setComponentID(paramId);
    box.setHasFocusOutline(true);
    parent.addAndMakeVisible(box);
    comboAttachments_.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor_.getAPVTS(), paramId, box));
    registerLearnable(box, paramId);
}

juce::String BuzzRigEditor::formatKnob(const KnobUnit& k, float v) const {
    if (k.customFormat) return k.customFormat(v);
    juce::String text = juce::String(v, k.decimals) + k.suffix;
    if (static_cast<bool>(k.slider->getProperties().getWithDefault("bipolar", false)) && v > 0.05f)
        text = "+" + text;
    return text;
}

bool BuzzRigEditor::typeKnobValue(const juce::String& paramId, const juce::String& text) {
    auto* prm = processor_.getAPVTS().getParameter(paramId);
    if (prm == nullptr) return false;
    const KnobUnit* unit = nullptr;
    for (const auto& k : knobs_)
        if (k->paramId == paramId) { unit = k.get(); break; }
    if (unit == nullptr) return false;

    std::optional<float> normalised;
    const auto number = parseReadout(text);
    if (unit->customFormat) {
        // Stepped / scaled readouts ("OUT", "3 kHz", SSL x3): pick the setting whose readout is closest.
        constexpr int kSteps = 4000;
        double best = std::numeric_limits<double>::max();
        for (int i = 0; i <= kSteps && best > 0.0; ++i) {
            const float v = prm->convertFrom0to1(static_cast<float>(i) / kSteps);
            const auto shown = unit->customFormat(v);
            const auto shownNumber = parseReadout(shown);
            double error = std::numeric_limits<double>::max();
            if (shown.equalsIgnoreCase(text.trim())) error = 0.0;
            else if (number && shownNumber) error = std::abs(*shownNumber - *number);
            if (error < best) { best = error; normalised = prm->convertTo0to1(v); }
        }
    } else if (number) {
        const auto range = prm->getNormalisableRange();
        normalised = prm->convertTo0to1(juce::jlimit(range.start, range.end, static_cast<float>(*number)));
    }
    if (normalised) setAsGesture({{prm, *normalised}});
    unit->value->setText(formatKnob(*unit, prm->convertFrom0to1(prm->getValue())), juce::dontSendNotification);
    return normalised.has_value();
}

void BuzzRigEditor::openValueEditor(KnobUnit& k) {
    if (!k.value->isVisible()) { // knobs without a permanent readout (Amp, filters)
        auto b = k.slider->getBounds();
        k.value->setBounds(b.getX() - 10, b.getBottom() + 1, b.getWidth() + 20, 16);
        if (dynamic_cast<GlassKnob*>(k.slider.get()) != nullptr) k.value->setBounds(GlassKnob::valueArea() + b.getPosition());
        k.value->getProperties().set("temporary", true);
        k.value->setVisible(true);
        k.value->toFront(false);
    }
    k.value->showEditor();
}

void BuzzRigEditor::showKnobMenu(KnobUnit& k) {
    showParamMenu(k.paramId, *k.slider, k.slider->getScreenBounds(), &k);
}

void BuzzRigEditor::showParamMenu(const juce::String& paramId, juce::Component& target, juce::Rectangle<int> area,
                                  KnobUnit* knob) {
    auto& learn = processor_.getMidiLearn();
    const int cc = learn.ccFor(paramId);
    juce::PopupMenu menu;
    menu.setLookAndFeel(&menuLook_);
    if (knob != nullptr) menu.addItem(1, "Type value...");
    menu.addItem(2, "MIDI Learn");
    if (cc >= 0) menu.addItem(3, "Forget CC " + juce::String(cc));
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target).withTargetScreenArea(area),
                       [safe = juce::Component::SafePointer<BuzzRigEditor>(this), knob, paramId](int result) {
                           if (safe == nullptr) return;
                           if (result == 1 && knob != nullptr) safe->openValueEditor(*knob);
                           if (result == 2) { safe->setMidiLearnActive(true); safe->processor_.getMidiLearn().arm(paramId); safe->refreshLearnLayer(); }
                           if (result == 3) safe->processor_.getMidiLearn().forget(paramId);
                       });
}

void BuzzRigEditor::setMidiLearnActive(bool on) {
    midiLearnBtn_.setToggleState(on, juce::dontSendNotification);
    learnLayer_.setVisible(on);
    if (on) learnLayer_.toFront(false);
    else processor_.getMidiLearn().disarm();
    refreshLearnLayer();
}

void BuzzRigEditor::refreshLearnLayer() {
    if (!learnLayer_.isVisible()) return;
    auto& learn = processor_.getMidiLearn();
    const auto armed = learn.armedParam();
    std::vector<MidiLearnLayer::Target> targets;
    learnLayer_.setInterceptsMouseClicks(false, false); // look through the layer: only unobstructed controls
    for (const auto& [component, id] : learnables_) {
        bool shown = true;
        for (auto* c = component; c != nullptr && c != &canvas_; c = c->getParentComponent())
            shown = shown && c->isVisible();
        if (!shown) continue;
        const auto area = canvas_.getLocalArea(component, component->getLocalBounds());
        auto* top = canvas_.getComponentAt(area.getCentre());
        if (top == nullptr || (top != component && !component->isParentOf(top))) continue;
        targets.push_back({learnLayer_.getLocalArea(&canvas_, area), id, learn.ccFor(id), id == armed});
    }
    if (activeTab_ == ActiveTab::PreFx && canvas_.getComponentAt(canvas_.getLocalPoint(&tgSteps_, tgSteps_.getLocalBounds().getCentre()))
                                              == &tgSteps_) // one target per shown step of the Trance Gate
        for (int i = 0; i < tgSteps_.getSteps(); ++i) {
            const juce::String id = param::kTgStep[i];
            const auto area = canvas_.getLocalArea(&tgSteps_, tgSteps_.cellBounds(i).getSmallestIntegerContainer());
            targets.push_back({learnLayer_.getLocalArea(&canvas_, area), id, learn.ccFor(id), id == armed});
        }
    learnLayer_.setInterceptsMouseClicks(true, true);
    learnLayer_.setTargets(std::move(targets));
}

void BuzzRigEditor::refreshStatusStrip() {
    const float peak = processor_.takeCpuPeak();
    if (peak >= cpuPeakHold_ || ++cpuPeakTicks_ > 30) { cpuPeakHold_ = peak; cpuPeakTicks_ = 0; } // ~1 s hold
    auto percent = [](float v) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; };
    auto db = [](float v) { return v <= -95.0f ? juce::String("--") : juce::String(juce::roundToInt(v)); };

    const int pdc = processor_.getLatencySamples();
    const double sr = processor_.getSampleRate();
    juce::String latency = juce::String(pdc) + " smp";
    if (sr > 1000.0) latency << " / " << juce::String(1000.0 * pdc / sr, 1) << " ms";

    using Area = BuzzRigProcessor::Area;
    static constexpr Area kAreas[SignalChainNavBar::kTabs] = { // order = SignalChainNavBar::Tab
        Area::PreFx, Area::Pitch, Area::None, Area::Drive, Area::Drive, Area::Mod,
        Area::Amp,   Area::Eq,    Area::Cab,  Area::Cab,   Area::PostFx, Area::Creative}; // by SignalChainNavBar::Tab
    juce::String input = "DI " + db(processor_.getInputLevelDb());
    input << "  KEY " << (processor_.isKeyBusConnected() ? db(juce::Decibels::gainToDecibels(keyPeakHold_, -100.0f)) : juce::String("--"));
    statusStrip_.setCells({percent(processor_.getCpuLoad()) + " pk " + percent(cpuPeakHold_), latency,
                           processor_.describeOversampling(kAreas[activeTab_]), input});
}

void BuzzRigEditor::refreshInputLearnUI() {
    constexpr int kMessageTicks = 300; // ~10 s at 30 Hz
    constexpr int kStallTicks = 45;    // ~1.5 s without progress: the host is not sending audio

    const bool learning = processor_.isInputLearning();
    learnBtn_.setButtonText(learning ? "CANCEL" : "LEARN");
    learnBtn_.setToggleState(learning, juce::dontSendNotification);
    const int target = processor_.getInputLearnTarget();
    learnTargetBtn_.setButtonText(juce::String(target) + " dB");
    learnTargetBtn_.setTooltip("Target of LEARN: your peaks reach " + juce::String(target) + " dBFS. Click: -18, -12 or -6");
    learnTargetBtn_.setEnabled(!learning);

    auto show = [this] {
        if (!learnPanel_.isVisible()) {
            learnPanel_.setVisible(true);
            learnPanel_.toFront(false);
        }
    };
    auto signedDb = [](float v) { return (v > 0.05f ? "+" : "") + juce::String(v, 1) + " dB"; };

    if (learning) {
        const float progress = processor_.getInputLearnProgress();
        learnStallTicks_ = juce::exactlyEqual(progress, learnLastProgress_) ? learnStallTicks_ + 1 : 0;
        learnLastProgress_ = progress;
        const bool stalled = progress < 1.0f && learnStallTicks_ > kStallTicks;
        learnPanel_.setContent("Play palm mutes and chords",
                               progress >= 1.0f ? juce::String("Done - release the INPUT knob")
                               : stalled ? juce::String("Waiting for audio - is the track being processed?")
                                         : "Measuring " + juce::String(juce::roundToInt(progress * 100.0f)) + "%",
                               progress, stalled);
        learnMessageTicks_ = 0;
        show();
        return;
    }

    const auto& out = processor_.getInputLearnOutcome();
    if (out.serial != learnSerial_) {
        learnSerial_ = out.serial;
        using Kind = BuzzRigProcessor::InputLearnOutcome::Kind;
        juce::String title, detail;
        bool warning = false;
        if (out.kind == Kind::Applied) {
            title = "INPUT set to " + signedDb(out.gainDb);
            detail = "Peaks " + juce::String(out.measuredDb, 1) + " dBFS, target " + juce::String(out.targetDb) + " dBFS";
            if (out.limited) {
                detail = juce::String("Limit of 24 dB reached: peaks stay ") + (out.gainDb > 0.0f ? "below" : "above") + " the target";
                warning = true;
            }
            if (out.clipped) { detail = "Input clipped: lower the interface gain and LEARN again"; warning = true; }
            else if (out.nonFinite) { detail = "Invalid samples in the input were ignored"; warning = true; }
            if (out.limited && out.clipped) title << " (limit)";
        } else if (out.kind == Kind::TooQuiet) {
            title = "Too quiet: INPUT unchanged";
            detail = "Less than 0.5 s above -50 dBFS. Play louder and LEARN again";
            warning = true;
        } else {
            title = "LEARN cancelled";
            detail = "INPUT unchanged";
        }
        learnPanel_.setContent(title, detail, -1.0f, warning);
        learnMessageTicks_ = kMessageTicks;
        show();
        return;
    }

    if (learnMessageTicks_ > 0 && --learnMessageTicks_ > 0) return;
    learnPanel_.setVisible(false);
}

void BuzzRigEditor::copyRig(int fromSide) {
    const bool open = rigCopyPanel_.isVisible() && rigCopyPlan_.from == fromSide; // a second click takes the question back
    showOverlay(Overlay::None);
    if (open) return;
    rigCopyPlan_ = processor_.planAbCopy(fromSide);
    if (rigCopyPlan_.replaces && !processor_.getAbStatus().busy) {
        const auto side = [this](int i) {
            const auto s = processor_.describeAbSide(i);
            return RigCopyPanel::Side{i == 0 ? "RIG A" : "RIG B", s.amp, s.program};
        };
        rigCopyPanel_.ask(side(fromSide), side(1 - fromSide));
        showOverlay(Overlay::RigCopy);
        rigCopyPanel_.takeFocus();
        return;
    }
    processor_.copyAbSide(fromSide);
    refreshAbUI();
}

void BuzzRigEditor::refreshAbUI() {
    const auto ab = processor_.getAbStatus();
    if (rigCopyPanel_.isVisible() && !processor_.isAbCopyCurrent(rigCopyPlan_)) { // the question is about rigs that are gone
        showOverlay(Overlay::None);
        showStatus("The rigs have changed since: nothing was copied");
    }
    const bool emptyA = ab.otherEmpty && ab.active == 1, emptyB = ab.otherEmpty && ab.active == 0;
    auto show = [](juce::TextButton& b, bool active, bool empty, const juce::String& name) {
        b.setToggleState(active, juce::dontSendNotification);
        b.setAlpha(empty ? 0.55f : 1.0f);
        b.setTooltip(empty ? "Rig " + name + " is empty. Click to start it as a copy of the rig you hear"
                           : "Rig " + name + ": knobs, NAM and IR. INPUT, both gates, OUTPUT, LIMIT and the tuner mute are shared by A and B");
    };
    show(rigABtn_, ab.active == 0, emptyA, "A");
    show(rigBBtn_, ab.active == 1, emptyB, "B");
    rigABtn_.setButtonText(emptyA ? juce::String::fromUTF8("RIG A \xc2\xb7 EMPTY") : juce::String("RIG A"));
    rigBBtn_.setButtonText(emptyB ? juce::String::fromUTF8("RIG B \xc2\xb7 EMPTY") : juce::String("RIG B"));
    rigCopyAbBtn_.setEnabled(!ab.busy && !emptyA);
    rigCopyBaBtn_.setEnabled(!ab.busy && !emptyB);
    rigCopyAbBtn_.setVisible(ab.active == 0);
    rigCopyBaBtn_.setVisible(ab.active == 1);
    const auto text = ab.busy ? juce::String("Switching...") : ab.error;
    presetKindLabel_.setVisible(text.isEmpty());
    if (rigAbLabel_.getText() == text)
        return;
    rigAbLabel_.setText(text, juce::dontSendNotification);
    rigAbLabel_.setTooltip(ab.error);
    rigAbLabel_.setColour(juce::Label::textColourId, ab.error.isNotEmpty() && !ab.busy ? palette::kCrimson.brighter(0.4f) : palette::kTextMuted);
}

// 16-ui-settings: the sizes of the window. Ids: 1 = Fit, otherwise the percent.
juce::PopupMenu BuzzRigEditor::uiScaleMenu() {
    juce::PopupMenu menu;
    menu.setLookAndFeel(&menuLook_);
#ifdef JucePlugin_VersionString
    menu.addSectionHeader(juce::String("BuzzRig ") + JucePlugin_VersionString);
#endif
    menu.addItem(1, "Fit to this screen");
    menu.addSeparator();
    for (const int pct : BuzzRigProcessor::kUiScales)
        menu.addItem(pct, juce::String(pct) + " %", true, pct == processor_.getUiScalePercent());
    return menu;
}

int BuzzRigEditor::fitScale(juce::Rectangle<int> screen) {
    constexpr int kHostBar = 60; // the title of the plug-in window of a host
    int best = BuzzRigProcessor::kUiScales.front();
    for (const int pct : BuzzRigProcessor::kUiScales)
        if (kBaseW * pct / 100 <= screen.getWidth() && kBaseH * pct / 100 <= screen.getHeight() - kHostBar) best = pct;
    return best;
}

void BuzzRigEditor::chooseUiScale(int choice) {
    if (choice == 0) return; // the menu was closed
    if (choice != 1) {
        setUiScale(choice);
        return;
    }
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    if (const auto* display = displays.getDisplayForRect(getScreenBounds())) setUiScale(fitScale(display->userArea));
}

void BuzzRigEditor::setUiScale(int percent) {
    const int before = processor_.getUiScalePercent();
    processor_.setUiScalePercent(percent);
    const int pct = processor_.getUiScalePercent();
    if (pct != before) // saved with the project: let the host know
        processor_.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    uiScaleBtn_.setButtonText("UI " + juce::String(pct) + "%");
    setSize(kBaseW * pct / 100, kBaseH * pct / 100);
}

void BuzzRigEditor::refreshProgramUI() {
    if (processor_.getAbStatus().busy) // the name belongs to a side: when it has arrived
        return;
    {
        const auto user = processor_.getUserPresetStatus();
        const auto program = processor_.getProgramStatus();
        const bool own = user.name.isNotEmpty(), changed = own ? user.modified : program.index >= 0 && program.modified;
        juce::String kind = own ? "USER PRESET" : program.index >= 0 ? "FACTORY" : "";
        if (changed) kind << juce::String::fromUTF8(" \xc2\xb7 CHANGED");
        presetKindLabel_.setText(kind, juce::dontSendNotification);
    }
    if (const auto preset = processor_.getUserPresetStatus(); preset.name.isNotEmpty()) { // 16-ui-preset-mark
        const auto text = (preset.modified ? "* " : "") + (BuzzRigProcessor::kUserPresetPrefix + preset.name);
        if (presetBox_.getText() != text)
            presetBox_.setText(text, juce::dontSendNotification);
        const juce::String tip = preset.modified ? "PRESET FILE: * means changed since it was loaded or saved. LOAD brings it back, SAVE keeps the change"
                                                 : "PRESET FILE: the rig is what the file holds, with INPUT, both gates, OUTPUT and LIMIT";
        if (presetBox_.getTooltip() != tip)
            presetBox_.setTooltip(tip);
        return;
    }
    const auto status = processor_.getProgramStatus();
    if (!status.modified) { // also "none": id 0
        if (presetBox_.getSelectedId() != status.index + 1 || (status.index < 0 && presetBox_.getText().isNotEmpty()))
            presetBox_.setSelectedId(status.index + 1, juce::dontSendNotification);
    } else if (const auto text = "* " + processor_.getProgramName(status.index); presetBox_.getText() != text) {
        presetBox_.setText(text, juce::dontSendNotification); // the mark first: a long name is cut at its end
    }
    const juce::String tip = status.index < 0 ? "PROGRAM: this rig was not made from a factory program. Choose one to replace it"
                           : status.modified  ? "PROGRAM: * means changed since the program was chosen. Choose it again to get the original back"
                                              : "PROGRAM: factory sounds. INPUT, both gates, OUTPUT and LIMIT stay as you set them";
    if (presetBox_.getTooltip() != tip)
        presetBox_.setTooltip(tip);
}

void BuzzRigEditor::refreshMissingFilesUI() {
    const auto revision = processor_.getMissingFilesRevision();
    const auto& status = processor_.getRelinkStatus();
    if (revision == missingShown_ && status.searching == missingSearching_)
        return;
    missingShown_ = revision;
    missingSearching_ = status.searching;
    std::vector<MissingFilesPanel::Row> rows;
    for (auto& m : processor_.getMissingFiles()) {
        MissingFilesPanel::Row row{m, {}, {}};
        for (const auto& u : status.unsure) if (u.missing.sameFile(m)) row.found = u.file.getFullPathName();
        for (const auto& no : status.refused) if (no.missing.sameFile(m)) row.note = no.note;
        rows.push_back(std::move(row));
    }
    missingBtn_.setVisible(!rows.empty());
    missingBtn_.setButtonText("MISSING FILES (" + juce::String(rows.size()) + ")");
    missingPanel_.show(std::move(rows), status.searching, status.message);
}

void BuzzRigEditor::launchRelinkChooser(const MissingFile* only) {
    const auto wanted = only != nullptr ? std::vector<MissingFile>{*only} : processor_.getMissingFiles();
    relinkChooser_ = std::make_unique<juce::FileChooser>(only != nullptr ? "Where is " + only->fileName() + "?" : juce::String("Folder with the missing models and IRs"),
                                                         juce::File(), only == nullptr ? "*" : only->ir ? "*.wav;*.aif;*.aiff;*.flac" : "*.nam");
    const int flags = juce::FileBrowserComponent::openMode
                    | (only != nullptr ? juce::FileBrowserComponent::canSelectFiles : juce::FileBrowserComponent::canSelectDirectories);
    juce::Component::SafePointer<BuzzRigEditor> self(this);
    relinkChooser_->launchAsync(flags, [self, wanted](const juce::FileChooser& fc) {
        if (self != nullptr && fc.getResult() != juce::File()) self->processor_.startRelink(fc.getResult(), wanted); // else cancelled
    });
}

void BuzzRigEditor::saveUserPresetFile(const juce::File& file) {
    const auto error = processor_.saveUserPreset(file);
    if (error.isNotEmpty()) showStatus(error);
    refreshProgramUI();
}

void BuzzRigEditor::loadUserPresetFile(const juce::File& file) {
    const auto error = processor_.loadUserPreset(file);
    if (error.isNotEmpty()) {
        showStatus(error);
        return;
    }
    refreshRigLabels();
    refreshProgramUI();
}

void BuzzRigEditor::launchPresetChooser(bool save) {
    presetChooser_ = std::make_unique<juce::FileChooser>(
        save ? "Save BuzzRig preset" : "Load BuzzRig preset",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.buzzpreset");
    const int flags = juce::FileBrowserComponent::canSelectFiles
                    | (save ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                            : juce::FileBrowserComponent::openMode);
    presetChooser_->launchAsync(flags, [this, save](const juce::FileChooser& fc) {
        const auto file = fc.getResult();
        if (file == juce::File()) return;
        if (save) saveUserPresetFile(file.withFileExtension("buzzpreset"));
        else loadUserPresetFile(file);
    });
}

} // namespace buzzrig
