#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "BuzzRigProcessor.h"
#include "ParamGesture.h"
#include "ui/BuzzRigLookAndFeel.h"
#include "ui/BuzzOuterBranding.h"
#include "ui/ChugAdvPanel.h"
#include "ui/EffectCard.h"
#include "ui/GlassAmp.h"
#include "ui/GlassAmpSelector.h"
#include "ui/HardwareWidgets.h"
#include "ui/IrSlots.h"
#include "ui/IntegrationWidgets.h"
#include "ui/NoticesPanel.h"
#include "ui/MissingFilesPanel.h"
#include "ui/BitcrusherCard.h"
#include "ui/CreativeCards.h"
#include "ui/GrainCloudCard.h"
#include "ui/SynthCard.h"
#include "ui/TractCards.h"
#include "ui/FlangerCard.h"
#include "ui/AirCard.h"
#include "ui/PageSwitch.h"
#include "ui/SimpleView.h"
#include "ui/SpectralFreezeCard.h"
#include "ui/TipTexts.h"
#include "ui/TipWindow.h"
#include "ui/RigCopyPanel.h"
#include "ui/Tone3000BrowserPanel.h"
#include "ui/TranceGateSteps.h"

#include <array>
#include <memory>
#include <optional>
#include <vector>

namespace buzzrig {

class BuzzRigEditor : public juce::AudioProcessorEditor,
                           public juce::ChangeListener,
                           private juce::Timer,
                           private juce::ValueTree::Listener {
public:
    explicit BuzzRigEditor(BuzzRigProcessor& processor);
    ~BuzzRigEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;
    bool keyPressed(const juce::KeyPress& key) override; // Escape closes the open panel

    // 05-pedal-ui: load a local file as the given kind (Pedal -> Pedal NAM slot, Amp/AmpCab -> Amp channel `slot`, IR -> Cab `slot`).
    // Called by the file chooser; a rejected file changes nothing and its reason is shown (Pedal: in the strip, others: status line).
    void loadLocalModelFile(ModelKind kind, int slot, const juce::File& file);
    // 11-mir-ui: files dropped on or chosen for an IR slot, 0..5 = A..F (-1: beside the slots). One WAV, AIFF or FLAC goes to the
    // loader; anything else changes nothing and the slot says why.
    void loadIrFiles(int slot, const juce::StringArray& files);

    // 05-amp-cab-choice: set the remembered Amp+Cab behaviour (Ask / Switch Cab off / Keep Cab) from the Amp page.
    // Changes only the policy for later Amp+Cab loads; the Cab section and an open offer dialog are not touched.
    void applyAmpCabChoice(AmpCabChoice choice);
    // Menu of the Amp+Cab control and the handler of its result (public for the headless test).
    juce::PopupMenu buildAmpCabChoiceMenu() const;
    void handleAmpCabChoiceMenu(int result);

    // 16-tabs. File choosers and menus call these; a rejected value or preset file changes nothing.
    void saveUserPresetFile(const juce::File& file);
    void loadUserPresetFile(const juce::File& file);
    bool typeKnobValue(const juce::String& paramId, const juce::String& text);
    void setUiScale(int percent);
    // 23-autogain: brings the LEARN button and panel up to date (30 Hz timer; public for headless tests).
    void refreshInputLearnUI();
    // 23-tremolo: the two pages inside the POST-FX tab (0 = DELAY / REVERB / SHIMMER, 1 = TREMOLO / REVERSE).
    void showPostFxPage(int page);
    // Text under the EQ curve: which EQ is shown (public for the headless test).
    static juce::String eqCurveStatus(int eqMode, bool sslIsG);
    // The two "dB/OCT" texts of the SSL faceplate (0 = HPF, 1 = LPF), in canvas coordinates (public for the headless test).
    static juce::Rectangle<int> sslSlopeCaption(int filter);
    // 24-simple. Not a parameter, not in the project. The buttons also save the choice for all windows of the user.
    void setSimpleView(bool simple);
    bool isSimpleView() const noexcept { return simple_; }
    static constexpr int kBaseWidth = 1140, kBaseHeight = 780;

private:
    // Order of the tabs does not change the signal chain.
    using ActiveTab = SignalChainNavBar::Tab;

    // All controls live on a 1140 x 780 canvas; the editor scales it (100 / 150 / 200 %).
    struct Canvas : juce::Component {
        explicit Canvas(BuzzRigEditor& o) : owner(o) { setOpaque(true); }
        void paint(juce::Graphics& g) override { owner.paintCanvas(g); }
        BuzzRigEditor& owner;
    };

    struct KnobUnit {
        std::unique_ptr<RigSlider> slider;
        std::unique_ptr<juce::Label> title;
        std::unique_ptr<juce::Label> value;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        juce::String paramId;
        juce::String suffix;
        int decimals = 1;
        bool isLinearVertical = false;
        std::function<juce::String(float)> customFormat;
    };

    void paintCanvas(juce::Graphics& g);
    void paintDriveStage(juce::Graphics& g);
    struct PedalState { juce::String text; bool runs; };
    PedalState drivePedalState(int pedal) const; // OD, DIRT, GRIT, FUZZ
    void paintPreFxStage(juce::Graphics& g);
    void updateCompMeter();
    void paintPedalCard(juce::Graphics& g, juce::Rectangle<float> card, int index, const char* name, const char* sub,
                        juce::Colour ink, bool lit, const juce::String& state, float windowY, float windowH);
    void openValueEditor(KnobUnit& k);
    void showKnobMenu(KnobUnit& k);
    // Type value (knobs only) / MIDI Learn / Forget for one parameter; `area` in screen coordinates.
    void showParamMenu(const juce::String& paramId, juce::Component& target, juce::Rectangle<int> area, KnobUnit* knob);
    void setupTranceGate();
    void refreshTranceGateUI(); // levels, playhead, active state and THRESHOLD; PRE-FX only
    juce::String formatKnob(const KnobUnit& k, float v) const;
    void bindCombo(juce::Component& parent, juce::ComboBox& box, const char* paramId);
    void registerLearnable(juce::Component& c, const juce::String& paramId) {
        if (c.getComponentID().isEmpty()) c.setComponentID(paramId);
        learnables_.push_back({&c, paramId});
        tips::fill(c, tips::forParam(paramId)); // 16-tooltips-fill: a setTooltip() after this one replaces it
    }
    // 24-sections: the button of PRE-FX, PITCH, DRIVE or MOD. Shows whether the section runs, switches this section only.
    void setupSectionButton(juce::Component& parent, juce::TextButton& btn, BuzzRigProcessor::Area area, juce::Colour accent);
    // Attaches one control of a module card (Knob, Button or Switch) to a parameter: value, default on double click, menu, MIDI Learn.
    void connectControl(EffectCard& card, const juce::String& controlId, const char* paramId);
    void connectSegments(EffectCard::Segments& control, const char* paramId);
    void refreshPreEqCard();
    void refreshPreEqLaw();
    std::optional<bool> preEqOwnShown_; // the law the texts are written for
    juce::String sectionTip(BuzzRigProcessor::Area area) const;
    void refreshFlangerCard();
    void refreshSubCard();
    void refreshAirCard();
    void refreshGlitchCard(); // state, steps; PITCH DROP is dim where it does nothing
    void refreshMultivoicerCard(); // state, the interval of each voice and the note it sings now
    void refreshSynthCard(); // state, envelope, the notes that sound
    void refreshChordHoldCard(); // state and what is held
    void refreshCloudCard(); // 25-cloud: state and the picture of the knobs
    void refreshRadioCard(); // state, the band the filters really use, red while the High Cut is held above the Low Cut
    void refreshCrushCard(); // state and the picture of Bits and Rate
    void refreshAlignCard(); // 11-cab-align: the suggestion or why there is none, which buttons work
    void setupIrBall();
    void refreshIrBall(); // 11-ir-sphere: the ball follows the parameters and the slots; what is missing for a good mix
    void setupIrSlots();
    void refreshIrSlots(); // 11-mir-ui: which of the slots A..F are heard, what is in them, what went wrong
    void refreshHm2Card(); // state and the two lines that say what HM-2 replaces or why it is silent
    void setMidiLearnActive(bool on);
    void refreshLearnLayer();
    void refreshStatusStrip();
    void refreshMissingFilesUI(); // 24-relink: the button is there while a file of either side is missing
    void launchRelinkChooser(const MissingFile* only); // null: a folder for all
    void refreshProgramUI(); // 24-program-state: name of the program or of the preset file, "* " in front once something was changed
    void launchPresetChooser(bool save);

    mutable EmbeddedFontLook menuLook_; // menus and the dialog: the colours of JUCE, as before
    Canvas canvas_{*this};
    juce::Image backdrop_;
    std::array<float, 24> lastStageValues_ {};
    void timerCallback() override;
    void switchTab(ActiveTab tab);
    // 16-panel-fixes: the panels over the window. At most one is open; every way to open or close one leads here, and another
    // tab leaves it open. True: a panel was closed.
    enum class Overlay { None, ChugAdv, StudioGate, Boost, RigCopy, Tuner, MissingFiles, Notices };
    bool showOverlay(Overlay which);
    void refreshBoostUI(); // 24-lead: what the three amounts come to now
    void refreshDoublerUI(); // free where it is heard
    void refreshRigLabels();
    void showStatus(const juce::String& text); // footer; the tooltip carries the whole text
    void handleTapTempo();
    // 16-gestures: a control without an attachment writes only like this, or with a ParamDrag while it is dragged.
    void writeParam(const char* id, float value); // in units of the parameter
    void flipParam(const char* id);

    KnobUnit& addKnob(juce::Component& parent,
                      const juce::String& paramId,
                      const juce::String& title,
                      juce::Colour accent,
                      bool bipolar = false,
                      const juce::String& suffix = {},
                      int decimals = 1,
                      bool verticalFader = false,
                      bool hardwareStyle = false,
                      const juce::String& knobStyle = {},
                      std::unique_ptr<RigSlider> slider = nullptr); // another kind of slider, made by the caller

    void placeKnob(KnobUnit& k, int x, int y, int w, int h, bool showValue = true, bool showTitle = true);
    void setupToggle(juce::Component& parent, juce::TextButton& btn, const char* paramId,
                     juce::Colour accent, const juce::String& btnStyle = {});

    void drawVerticalMeter(juce::Graphics& g, juce::Rectangle<float> bounds, float db);
    void drawEqCurve(juce::Graphics& g, juce::Rectangle<float> bounds);
    void paintPitchStage(juce::Graphics& g);
    void paintModStage(juce::Graphics& g);
    void paintCabStage(juce::Graphics& g);
    void paintEqStage(juce::Graphics& g);
    void paintEqClassicFaceplate(juce::Graphics& g, juce::Rectangle<float> eqBox);
    void paintEqApiFaceplate(juce::Graphics& g, juce::Rectangle<float> eqBox);
    void paintEqSslFaceplate(juce::Graphics& g, juce::Rectangle<float> eqBox);
    void paintEqNeveFaceplate(juce::Graphics& g, juce::Rectangle<float> eqBox);
    void syncEqModeUI(int eqMode, bool sslIsG);
    void invalidateEqCurve();
    void paintPostFxStage(juce::Graphics& g);
    void paintTremoloCard(juce::Graphics& g);
    void refreshTremoloUI();
    void paintReverseCard(juce::Graphics& g);
    void refreshReverseUI();
    float reverseShownMs() const; // what the line really uses (Host: after the 100..2000 ms clamp)

    // 24-simple
    void setupSimpleView();
    void layoutSimple();        // after the full layout: moves what stays, hides the rest
    void refreshSimpleView();   // what is changed behind the hidden controls; a note list in place of a time knob
    std::array<bool, 3> simpleSync() const; // DELAY, TREMOLO, REVERSE follow the host tempo
    void paintSimpleStage(juce::Graphics& g);
    void paintSimpleCard(juce::Graphics& g, juce::Rectangle<int> box, const juce::String& title, const PedalState& state, juce::Colour ink,
                         const juce::StringArray& plates);
    void paintSimpleEq(juce::Graphics& g, juce::Rectangle<float> eqBox, int eqMode);
    SimpleGroup& addSimpleGroup(juce::Component& parent, std::function<bool()> runs, std::initializer_list<KnobUnit*> knobs,
                                std::initializer_list<juce::Component*> others = {});
    bool simple_ = false, simpleLaidOut_ = false;
    std::array<bool, 3> simpleSyncShown_{};
    EffectCard::Segments viewSwitch_{"viewMode", {"SIMPLE", "ADVANCED"}};
    std::vector<std::unique_ptr<SimpleGroup>> simpleGroups_;
    SimpleGroup *sgComp_ = nullptr, *sgTrance_ = nullptr, *sgWow_ = nullptr, *sgOct_ = nullptr, *sgPhaser_ = nullptr, *sgChorus_ = nullptr;
    std::array<SimpleGroup*, 4> sgDrive_{}, sgEq_{};
    SimpleGroup *sgPedalNam_ = nullptr, *sgAmp_ = nullptr, *sgEqPlace_ = nullptr, *sgCabA_ = nullptr, *sgCabB_ = nullptr, *sgCabSum_ = nullptr;
    SimpleGroup *sgDelay_ = nullptr, *sgReverb_ = nullptr, *sgShimmer_ = nullptr, *sgTremolo_ = nullptr, *sgReverse_ = nullptr;
    std::vector<std::pair<EffectCard*, SimpleGroup*>> sgCards_;

    BuzzRigProcessor& processor_;
    BuzzRigLookAndFeel lnf_;

    ActiveTab activeTab_ = ActiveTab::Amp;

    // Storage for knobs & attachments
    std::vector<std::unique_ptr<KnobUnit>> knobs_;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> btnAttachments_;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> comboAttachments_;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> cardSliderAttachments_;
    std::vector<std::unique_ptr<juce::ParameterAttachment>> sectionAttachments_;
    std::vector<std::unique_ptr<juce::ParameterAttachment>> segmentAttachments_; // switches of module cards, EQ position

    // ---- Zone 1: Top Icon Signal-Chain Bar ----
    SignalChainNavBar navBar_;

    // ---- Zone 2: Global Control Bar ----
    KnobUnit* kInput_ = nullptr;
    // 23-autogain: LEARN (also cancels), its target and the progress / outcome panel
    juce::TextButton learnBtn_{"LEARN"}, learnTargetBtn_;
    InputLearnPanel learnPanel_;
    std::uint32_t learnSerial_ = 0;       // last outcome already taken from the processor
    int learnMessageTicks_ = 0;           // > 0: a finished message is on screen
    int learnStallTicks_ = 0;
    float learnLastProgress_ = -1.0f;
    KnobUnit* kGate_ = nullptr;
    juce::TextButton gateToggleBtn_;
    float lastActiveGateDb_ = -58.0f;
    KnobUnit* kTranspose_ = nullptr;
    juce::TextButton pitchHqBtn_{"HQ"};
    KnobUnit* kChug_ = nullptr;

    // Chug Advanced overlay (04-sub-c): chugAdv_* knobs, Tight/Wide, Bypass, engine select, PDC readout.
    juce::TextButton chugAdvOpenBtn_{"ADV"};
    ChugAdvPanel chugAdvPanel_;
    juce::TextButton chugAdvEngineBtn_{"ADVANCED"};
    juce::TextButton chugAdvModeBtn_;
    juce::TextButton chugAdvBypassBtn_{"BYPASS"};
    juce::TextButton chugAdvCloseBtn_{"X"};
    KnobUnit *kAdvChug_ = nullptr, *kAdvLowCut_ = nullptr, *kAdvFocus_ = nullptr;
    KnobUnit *kAdvTrim_ = nullptr, *kAdvSubMix_ = nullptr;
    void syncChugAdvUI();
    // R10 (04-sub-remove): the Sub Mix knob exists only for projects that use Sub Mix. Once shown it stays until the
    // window closes or another state / factory preset is loaded, so it does not vanish while being turned to 0.
    void layoutChugAdvKnobs();
    void valueTreeRedirected(juce::ValueTree&) override { chugStateReplaced_.store(true); } // setStateInformation
    bool chugSubShown_ = false;
    int chugSubProgram_ = 0;
    std::atomic<bool> chugStateReplaced_{false};
    InputModeSwitch inputModeSwitch_;

    juce::TextButton presetPrevBtn_{"<"};
    juce::TextButton presetNextBtn_{">"};
    juce::ComboBox presetBox_;

    // 24-rig-ab: the two sides of the whole rig, below the preset
    juce::TextButton rigABtn_{"RIG A"}, rigBBtn_{"RIG B"}, rigCopyAbBtn_{"A > B"}, rigCopyBaBtn_{"B > A"};
    juce::Label rigAbLabel_;
    void refreshAbUI();
    // 16-ui-rig-safe: a copy over a rig in use is asked for first
    RigCopyPanel rigCopyPanel_;
    BuzzRigProcessor::AbCopy rigCopyPlan_;
    void copyRig(int fromSide);

    // Studio Gate strip (08-gate-ui): kgOn pill, kgMode selector, Key / detector status (click toggles kgDetector)
    juce::TextButton kgOnBtn_{"STUDIO GATE"};
    juce::ComboBox kgModeBox_;
    KeyStatusIndicator keyStatus_;
    float keyPeakHold_ = 0.0f;
    int keyQuietTicks_ = 0;

    juce::TextButton doublerBtn_;
    KnobUnit* kDoublerSpread_ = nullptr;
    KnobUnit* kOutput_ = nullptr;
    // 24-limiter
    juce::TextButton limOnBtn_{"LIMIT"};
    KnobUnit* kLimCeiling_ = nullptr;
    LimiterMeter limMeter_;

    // 24-lead: the keys at the right end of the tab bar, seen on every tab, and the panel with the three amounts
    juce::TextButton boostBtn_{"BOOST"}, boostSetBtn_{"SET"}, boostCloseBtn_{"X"};
    BoostPanel boostPanel_;
    KnobUnit *kBoostLevel_ = nullptr, *kBoostGain_ = nullptr, *kBoostDelay_ = nullptr;

    // ---- Zone 3: Stage Containers ----
    juce::Component synthPage_;
    juce::Component drivePage_;
    juce::Component preFxPage_; // Compressor and Trance Gate
    juce::Component pitchPage_;
    juce::Component modPage_;
    juce::Component creativePage_;
    juce::Component ampPage_;
    IrDropArea cabPage_; // takes files for the IR slots of both pages
    juce::Component eqPage_;
    juce::Component postFxPage_;
    Tone3000BrowserPanel t3kPage_;

    // PITCH Page controls (WOW + OCT)
    WowTreadleControl wowTreadle_;
    ParamDrag wowDrag_, micDrag_; // micDrag_: position and distance of the microphone that is held
    WowModeSelector wowModeSel_;
    juce::TextButton wowOnBtn_;
    KnobUnit* kWowMix_ = nullptr;

    juce::TextButton octOnBtn_;
    KnobUnit* kOctDry_ = nullptr;
    KnobUnit* kOct1_ = nullptr;
    KnobUnit* kOct2_ = nullptr;

    // DRIVE Page controls (OD, DRT, GRIND, FUZZ) and MOD (PHSR, CHR)
    juce::ComboBox driveLayoutBox_, driveSelBox_, grindModeBox_, fuzzModeBox_;
    juce::TextButton preFxSecBtn_, pitchSecBtn_, driveSecBtn_, modSecBtn_; // 24-sections

    // PRE-FX: compressor card (10-comp-connect)
    static constexpr float kCompMeterDb = 20.0f;
    juce::ComboBox compModeBox_;
    juce::TextButton compOnBtn_;
    KnobUnit *kCompThresh_ = nullptr, *kCompRatio_ = nullptr, *kCompMix_ = nullptr;
    KnobUnit *kCompAttack_ = nullptr, *kCompRelease_ = nullptr, *kCompMakeup_ = nullptr;
    float compGrShown_ = 0.0f;
    int compOverTicks_ = 0;
    // PRE-FX: Trance Gate card (23-trance-gate)
    TranceGateSteps tgSteps_;
    juce::ComboBox tgStepsBox_, tgRateBox_, tgTriggerBox_;
    juce::TextButton tgOnBtn_;
    KnobUnit *kTgAttack_ = nullptr, *kTgRelease_ = nullptr, *kTgSwing_ = nullptr, *kTgMix_ = nullptr, *kTgThresh_ = nullptr;

    juce::TextButton grindOnBtn_, grindSatBtn_{"SATURATION"}, fuzzOnBtn_;
    KnobUnit *kGrindBoost_ = nullptr, *kGrindTrim_ = nullptr;
    KnobUnit *kFuzzAmount_ = nullptr, *kFuzzBass_ = nullptr, *kFuzzTreble_ = nullptr, *kFuzzLevel_ = nullptr;
    juce::TextButton odOnBtn_;
    KnobUnit *kOdDrive_ = nullptr, *kOdTone_ = nullptr, *kOdLevel_ = nullptr;
    juce::TextButton drtOnBtn_;
    KnobUnit *kDrtDist_ = nullptr, *kDrtFilter_ = nullptr, *kDrtLevel_ = nullptr;
    juce::TextButton phsrOnBtn_;
    KnobUnit *kPhsrRate_ = nullptr, *kPhsrDepth_ = nullptr, *kPhsrFb_ = nullptr, *kPhsrMix_ = nullptr;
    juce::TextButton chrOnBtn_;
    KnobUnit *kChrRate_ = nullptr, *kChrDepth_ = nullptr, *kChrFb_ = nullptr, *kChrMix_ = nullptr;

    // Amp page: picture, NAM/TONE3000 bar, 8 knobs, BRIGHT
    juce::Label ampSlotNameLabel_;
    juce::TextButton ampUseNamBtn_{"NAM ENGINE"};
    juce::TextButton ampNormNamBtn_{"NORM -18dB"};
    juce::TextButton ampWebPickBtn_{"WEB PICK"};
    juce::TextButton ampClearNamBtn_{"CLEAR"};
    juce::TextButton buzzT3kBtn_{"BROWSE T3K"};
    juce::TextButton buzzWebPickBtn_{"WEB PICK"};
    GlassBrightSwitch ampBrightBtn_;
    juce::TextButton ampCabChoiceBtn_{"CAB: ASK"}; // 05-amp-cab-choice: remembered Amp+Cab behaviour (menu)
    juce::TextButton ampLoadBtn_{"LOAD FILE"};   // 05-pedal-ui: menu of local file types (Amp / Amp+Cab / Pedal / IR A / IR B)
    GlassAmpPage glassAmp_;
    std::array<GlassKnob*, glass::kKnobs> ampKnobs_ {}; // owned by knobs_
    void refreshGlassAmp();

    // DRIVE Page: Pedal NAM strip (05-pedal-ui) below the four pedal cards
    juce::TextButton pedalNamOnBtn_{"PEDAL NAM"};
    juce::Label pedalNamLabel_;
    juce::TextButton pedalNamLoadBtn_{"LOAD .NAM"}, pedalNamT3kBtn_{"BROWSE T3K"}, pedalNamClearBtn_{"CLEAR"};
    KnobUnit *kPedalIn_ = nullptr, *kPedalOut_ = nullptr;
    bool lastPedalHasModel_ = false, lastPedalOn_ = false;
    juce::String pedalLoadError_;                // shown in the strip until the next load, clear or successful load
    std::unique_ptr<juce::FileChooser> localChooser_;
    void refreshPedalNamUI();
    void showLocalLoadMenu();
    void showAmpCabChoiceMenu();
    void refreshAmpCabChoiceUI();
    AmpCabChoice lastShownAmpCabChoice_ = AmpCabChoice::Ask;
    void launchLocalModelChooser(ModelKind kind, int slot);

    // Cab Page controls (DualSpeakerStack + Left/Right Side Columns)
    DualSpeakerStack speakerStack_;

    juce::TextButton cabAPrevBtn_{"<"}, cabANextBtn_{">"};
    juce::ComboBox cabABuiltinBox_;
    juce::TextButton cabAOnBtn_, cabAPhaseBtn_;
    juce::TextButton cabAT3KBtn_{"TONE3000 IR"};
    juce::Label cabAIrStatusLabel_;
    juce::TextButton cabAClearIrBtn_{"X"};
    KnobUnit* kCabDynamics_ = nullptr;
    KnobUnit *kCabAPos_ = nullptr, *kCabADist_ = nullptr, *kCabALvl_ = nullptr, *kCabAPan_ = nullptr;
    KnobUnit *kCabADly_ = nullptr, *kCabAHpf_ = nullptr, *kCabALpf_ = nullptr;

    juce::TextButton cabBPrevBtn_{"<"}, cabBNextBtn_{">"};
    juce::ComboBox cabBBuiltinBox_;
    juce::TextButton cabBOnBtn_, cabBPhaseBtn_;
    juce::TextButton cabBT3KBtn_{"TONE3000 IR"};
    juce::Label cabBIrStatusLabel_;
    juce::TextButton cabBClearIrBtn_{"X"};
    KnobUnit *kCabBPos_ = nullptr, *kCabBDist_ = nullptr, *kCabBLvl_ = nullptr, *kCabBPan_ = nullptr;
    KnobUnit *kCabBDly_ = nullptr, *kCabBHpf_ = nullptr, *kCabBLpf_ = nullptr;

    // 11-mir-ui: what the racks of A and B got beside their old controls, and why a slot refused a file before the loader saw it.
    // Such a note is shown until anything about the slot changes.
    struct IrRackButtons { juce::TextButton load{"LOAD IR"}, mute{"MUTE"}, solo{"SOLO"}; };
    std::array<IrRackButtons, DualCabIR::kNumCabs> irRack_;
    struct IrNote { juce::String text, stamp; };
    std::array<IrNote, DualCabIR::kNumSlots> irNotes_;
    juce::String irStamp(int slot) const;

    // EQ Page controls (Classic 9-Band / API 550B / SSL 4000 E/G)
    juce::Component eqClassicPane_, eqApiPane_, eqSslPane_, eqNevePane_;

    // Classic 9-Band Graphic EQ
    std::array<KnobUnit*, 9> kEqBands_{};
    KnobUnit *kEqHpf_ = nullptr, *kEqLpf_ = nullptr;
    juce::TextButton eqPowerBtn_;
    juce::TextButton eqFlatBtn_{"FLAT"};
    EqModeSelector eqModeSel_;
    juce::Label eqHpfLabel_, eqLpfLabel_;

    // API 550B 4-Band Stepped Parametric EQ
    juce::TextButton apiInBtn_{"IN"}, apiFilterBtn_{"FILTER"}, apiLfPeakBtn_{"SHELF"}, apiHfPeakBtn_{"SHELF"};
    KnobUnit *kApiLfFreq_ = nullptr, *kApiLfGain_ = nullptr;
    KnobUnit *kApiLmfFreq_ = nullptr, *kApiLmfGain_ = nullptr;
    KnobUnit *kApiHmfFreq_ = nullptr, *kApiHmfGain_ = nullptr;
    KnobUnit *kApiHfFreq_ = nullptr, *kApiHfGain_ = nullptr;
    KnobUnit *kApiOut_ = nullptr;

    // Neve 1073 3-Band Console EQ
    juce::TextButton neveInBtn_{"EQ IN"};
    KnobUnit *kNeveHpf_ = nullptr, *kNeveLfFreq_ = nullptr, *kNeveLfGain_ = nullptr;
    KnobUnit *kNeveMidFreq_ = nullptr, *kNeveMidGain_ = nullptr, *kNeveHfGain_ = nullptr;
    KnobUnit *kNeveInput_ = nullptr, *kNeveOut_ = nullptr;

    // SSL 4000 E/G 4-Band Console EQ
    juce::TextButton sslInBtn_{"EQ IN"}, sslTypeBtn_{juce::String::fromUTF8("E · BLACK")};
    juce::TextButton sslLfBellBtn_{"BELL"}, sslHfBellBtn_{"BELL"}, sslLmfDiv3Btn_{"/ 3"}, sslHmfMul3Btn_{"x 3"};
    KnobUnit *kSslHpf_ = nullptr, *kSslLpf_ = nullptr;
    KnobUnit *kSslLfFreq_ = nullptr, *kSslLfGain_ = nullptr;
    KnobUnit *kSslLmfFreq_ = nullptr, *kSslLmfGain_ = nullptr, *kSslLmfQ_ = nullptr;
    KnobUnit *kSslHmfFreq_ = nullptr, *kSslHmfGain_ = nullptr, *kSslHmfQ_ = nullptr;
    KnobUnit *kSslHfFreq_ = nullptr, *kSslHfGain_ = nullptr;

    static constexpr int kEqCurvePoints = 320;
    std::array<float, kEqCurvePoints> eqCurveFreqs_{};
    std::array<float, kEqCurvePoints> eqCurveRespDb_{};
    std::array<float, 24> eqCurveCacheKey_{};
    bool eqCurveCacheValid_ = false;
    int lastEqModeUI_ = -1;
    bool lastSslIsGUI_ = false;

    // 05-routing-ux: "Amp+Cab capture loaded, switch the Cab off?" offer (raised by the processor, answered here)
    juce::Component::SafePointer<juce::AlertWindow> ampCabOfferDialog_;
    bool editorClosing_ = false;
    void showAmpCabOffer();
    juce::Rectangle<float> eqCurveRect_;

    // Post-FX Page controls (DLY + REV)
    juce::TextButton dlyOnBtn_, dlyPingPongBtn_, dlyTapBtn_;
    juce::TextButton dlySyncBtn_;   // DLY Sync: off = Free (ms/TAP), on = Host tempo
    juce::ComboBox dlyNoteBox_;     // DLY Note value for Host sync
    KnobUnit *kDlyTime_ = nullptr, *kDlyFb_ = nullptr, *kDlyTone_ = nullptr, *kDlyDrive_ = nullptr, *kDlyMix_ = nullptr, *kDlyDuck_ = nullptr;
    juce::ComboBox revModeBox_;
    KnobUnit* kRevDuck_ = nullptr;
    juce::TextButton revOnBtn_, revDarkBtn_;
    KnobUnit *kRevDecay_ = nullptr, *kRevShimmer_ = nullptr, *kRevMix_ = nullptr, *kRevLowCut_ = nullptr, *kRevHighCut_ = nullptr;

    // Shimmer & Freeze card (POST-FX) and Doubler position (EQ)
    juce::ComboBox shimmerPitchBox_, doublerLayoutBox_;
    juce::TextButton shimmerOnBtn_, shimmerFreezeBtn_;
    KnobUnit *kShimDecay_ = nullptr, *kShimDamp_ = nullptr, *kShimDuck_ = nullptr, *kShimMix_ = nullptr;

    // 16-ui-shell: cards of modules that are planned but not connected (SYNTH, CREATIVE); Radio (15-radio-int) and Glitch (17-glitch-int) work
    EffectCard synthCard_{synthCardSpec()}; // 16-ui-synth: ui/SynthCard.h
    EffectCard glitchCard_{glitchCardSpec()}; // 16-ui-creative: ui/CreativeCards.h
    std::array<std::int64_t, 4> glitchShown_{-1, -1, -1, -1}; // mode, seed, chaos, step on show
    EffectCard radioCard_{radioCardSpec()};
    std::array<int, 8> voicesShown_{}; // mode, scale, voices, the four notes, 1 = shown once
    EffectCard chordHoldCard_{spectralFreezeCardSpec()}; // 25-freeze: ui/SpectralFreezeCard.h
    EffectCard crushCard_{bitcrusherCardSpec()}; // 26-crush: ui/BitcrusherCard.h, page 2 of CREATIVE
    EffectCard multivoicerCard_{multivoicerCardSpec()};
    EffectCard cloudCard_{grainCloudCardSpec()}; // 25-cloud: ui/GrainCloudCard.h, page 2 of CREATIVE

    // 16-ui-tract: modules of the sound path (ui/TractCards.h); all but SUB, PRE-EQ, HM-2, ALIGN, the IR slots and the EQ position planned, not connected
    EffectCard subCard_{subCardSpec()}, airCard_{AirCard::spec()}, preEqCard_{preEqCardSpec()}; // 25-air: ui/AirCard.h
    EffectCard flangerCard_{flangerCardSpec()}; // 25-flanger: ui/FlangerCard.h
    EffectCard hm2Card_{hm2CardSpec()}, namCaptureCard_{namCaptureCardSpec()}, pedalChainCard_{pedalChainCardSpec()};
    EffectCard namAmpCard_{namAmpCardSpec()}, piezoCard_{piezoCardSpec()}, secondAmpCard_{secondAmpCardSpec()};
    EffectCard palmEqCard_{palmEqCardSpec()};
    EffectCard irSlotsCard_{irSlotsCardSpec()}, alignCard_{alignCardSpec()}, secondCabCard_{secondCabCardSpec()};
    ParamDrag ballDrag_; // declared before the ball: closing the window under the hand ends the gesture through it
    EffectCard irBallCard_{irBallCardSpec()};
    EqPositionRow eqPositionRow_; // 12-eq-position

    // Pages (window state only). Page 1 of DRIVE, AMP, CAB and EQ holds the working controls.
    PageSwitch drivePages_{drivePage_, canvas_,
        {{"drivePageMain", "OD / DIRT / GRIT / FUZZ", "DRIVE page 1: the four pedals and Pedal NAM"},
         {"drivePageMore", "SAW / NAM / CHAIN", "DRIVE page 2: SAW for the Studio layout. NAM capture and the pedal chain are planned and do nothing yet"}},
        2302};
    PageSwitch ampPages_{ampPage_, canvas_,
        {{"ampPageMain", "AMP HEAD", "AMP page 1: the amp and its NAM captures"},
         {"ampPageMore", "NAM / PIEZO / 2ND AMP", "AMP page 2: NAM Amp, Piezo and a second amp. Planned, they do nothing yet"}},
        2303};
    PageSwitch cabPages_{cabPage_, canvas_,
        {{"cabPageMain", "CAB A / B", "CAB page 1: cabinets A and B. Drop an IR file on the left or the right half to load it"},
         {"cabPageMore", "IR C-F / ALIGN", "CAB page 2: IR slots C to F and Align for all slots that play. A second cab is planned and does nothing yet"},
         {"cabPageBall", "IR BALL", "CAB page 3: the IR ball mixes all slots that play when you turn it"}},
        2304};
    PageSwitch eqPages_{eqPage_, canvas_,
        {{"eqPageMain", "CONSOLE EQ", "EQ page 1: Classic, American EQ, British Console and British Vintage, and the place of the EQ"},
         {"eqPageMore", "PALM EQ", "EQ page 2: Palm EQ. Planned, it does nothing yet"}},
        2305};
    PageSwitch creativePages_{creativePage_, canvas_,
        {{"creativePageMain", "GLITCH / RADIO / MULTIVOICER", "CREATIVE page 1: Glitch, Radio and the Multivoicer", 216},
         {"creativePageMore", "BITCRUSHER / CLOUD", "CREATIVE page 2: Bitcrusher, in front of Radio in the signal path, and Grain Cloud, behind Radio", 144}},
        2306};
    juce::Component& driveMain_ = drivePages_.page(0);
    juce::Component& ampMain_ = ampPages_.page(0);
    juce::Component& cabMain_ = cabPages_.page(0);
    juce::Component& eqMain_ = eqPages_.page(0);

    // POST-FX pages and the Tremolo card (23-tremolo)
    PageSwitch postFxPages_{postFxPage_, canvas_,
        {{"postFxPageTime", "DELAY / REV / SHIMMER", "POST-FX page 1: Delay, Reverb, Shimmer", 144},
         {"postFxPageMod", "TREMOLO / REVERSE", "POST-FX page 2: Tremolo (before the Delay) and Reverse Delay (after it)", 122},
         {"postFxPageHold", "CHORD HOLD", "POST-FX page 3: Chord Hold, in front of the Tremolo and the Delay", 88}},
        2301};
    juce::Component& postFxTimePage_ = postFxPages_.page(0);
    juce::Component& postFxModPage_ = postFxPages_.page(1);
    juce::ComboBox tremModeBox_, tremShapeBox_, tremNoteBox_;
    juce::TextButton tremOnBtn_, tremSyncBtn_;
    KnobUnit *kTremRate_ = nullptr, *kTremDepth_ = nullptr, *kTremPhase_ = nullptr;

    // Reverse Delay card, right half of the same page (23-reverse-delay)
    juce::ComboBox rdlNoteBox_;
    juce::TextButton rdlOnBtn_, rdlSyncBtn_;
    KnobUnit *kRdlTime_ = nullptr, *kRdlFb_ = nullptr, *kRdlMix_ = nullptr, *kRdlLowCut_ = nullptr, *kRdlHighCut_ = nullptr;

    // Studio Gate overlay
    juce::TextButton gateAdvOpenBtn_{"ADV"}, gateAdvBypassBtn_{"BYPASS"}, gateAdvCloseBtn_{"X"};
    StudioGatePanel gatePanel_;
    KnobUnit *kGateThresh_ = nullptr, *kGateRelease_ = nullptr, *kGateHold_ = nullptr, *kGateRange_ = nullptr, *kGateHpf_ = nullptr;

    // Presets, MIDI Learn, readouts, scale
    juce::TextButton presetSaveBtn_{"SAVE"}, presetLoadBtn_{"LOAD"}, midiLearnBtn_{"MIDI"}, uiScaleBtn_{"UI 100%"};
    NoticesButton noticesBtn_{canvas_}; // 24-notices
    // 24-relink
    NoticesTextButton missingBtn_{"MISSING FILES"};
    MissingFilesPanel missingPanel_;
    std::uint32_t missingShown_ = ~0u; // revision of the list on show
    bool missingSearching_ = false;
    std::unique_ptr<juce::FileChooser> relinkChooser_;
    std::unique_ptr<juce::FileChooser> presetChooser_;
    MidiLearnLayer learnLayer_;
    std::vector<std::pair<juce::Component*, juce::String>> learnables_;
    StatusStrip statusStrip_;
    float cpuPeakHold_ = 0.0f;
    int cpuPeakTicks_ = 0;

    // ---- Zone 4: Floating Bottom Rig Quick-Switcher ----
    GlassAmpSelector rigSwitcher_;

    // ---- Zone 5: Slim Footer Utility Bar + Tuner Overlay ----
    juce::TextButton footerTunerBtn_{"TUNER"};
    juce::TextButton tunerMuteBtn_{"MUTE"};
    juce::TextButton footerTapBtn_{"TAP"};
    juce::Label footerBpmLabel_;
    juce::Label rigSummaryLabel_;
    TunerOverlay tunerOverlay_;

    // Tap tempo timestamps
    std::vector<double> tapTimesMs_;

    // Telemetry cached for 30 Hz paint
    float meterInDb_ = -96.0f;
    float meterOutDb_ = -96.0f;
    float gateOpen_ = 1.0f;
    float chugActivity_ = 0.0f;
    float glitchAnimPhase_ = 0.0f;
    int lastSyncedAmpCh_ = -1;
    juce::String lastCabAName_;
    juce::String lastCabBName_;
    ChromaticTuner::Reading tunerReading_;

    TipWindow tips_{canvas_}; // 16-tooltips: after everything it can point to

    // Layout rects
    juce::Rectangle<float> inMeterRect_;
    juce::Rectangle<float> outMeterRect_;
    juce::Rectangle<float> stageRect_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BuzzRigEditor)
};

} // namespace buzzrig
