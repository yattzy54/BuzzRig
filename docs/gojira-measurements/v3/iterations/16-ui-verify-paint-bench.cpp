// 16-ui-verify: paint time of each tab, of the 30 Hz tick and of the large screen of a tab. Same source for base and candidate.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "buzzrig/BuzzRigEditor.h"
#include "buzzrig/BuzzRigProcessor.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <typeinfo>
using buzzrig::BuzzRigEditor;
using buzzrig::BuzzRigProcessor;
using Nav = buzzrig::SignalChainNavBar;
template <class T> T* firstOf(juce::Component& c) {
    for (auto* ch : c.getChildren()) { if (auto* t = dynamic_cast<T*>(ch)) return t; if (auto* d = firstOf<T>(*ch)) return d; }
    return nullptr;
}
juce::Component* byId(juce::Component& c, const juce::String& id) {
    for (auto* ch : c.getChildren()) { if (ch->getComponentID() == id) return ch; if (auto* d = byId(*ch, id)) return d; }
    return nullptr;
}
void biggestScreen(juce::Component& c, juce::Component*& best) {
    for (auto* ch : c.getChildren()) {
        if (!ch->isVisible()) continue;
        if (juce::String(typeid(*ch).name()).contains("Screen") && (best == nullptr || ch->getWidth() * ch->getHeight() > best->getWidth() * best->getHeight())) best = ch;
        biggestScreen(*ch, best);
    }
}
template <class F> std::pair<double, double> timeIt(int n, F&& f) {
    std::vector<double> t;
    for (int i = 0; i < n; ++i) { const auto a = juce::Time::getMillisecondCounterHiRes(); f(); t.push_back(juce::Time::getMillisecondCounterHiRes() - a); }
    std::sort(t.begin(), t.end());
    return {t[t.size() / 2], t[t.size() * 95 / 100]};
}
struct View { const char* name; int tab; const char* button; };
int main() {
    const juce::ScopedJuceInitialiser_GUI init;
    BuzzRigProcessor proc;
    proc.setPlayConfigDetails(2, 2, 48000.0, 512);
    proc.prepareToPlay(48000.0, 512);
    for (auto* prm : proc.getParameters())
        if (auto* p = dynamic_cast<juce::AudioProcessorParameterWithID*>(prm)) {
            const auto& id = p->paramID;
            if (id.endsWith("Bypass") || id.endsWith("_bypass")) prm->setValueNotifyingHost(0.0f);
            else if ((id.endsWith("On") || id.endsWith("_on")) && id != "tunerMute") prm->setValueNotifyingHost(1.0f);
        }
    const std::vector<View> views = {
#ifdef BENCH_BASE
        {"PRE-FX", Nav::PreFx, nullptr}, {"PITCH", Nav::Pitch, nullptr}, {"SYNTH", Nav::Synth, nullptr}, {"DRIVE", Nav::Drive, "drivePageMain"},
        {"MOD", Nav::Mod, nullptr}, {"AMP", Nav::Amp, "ampPageMain"}, {"EQ", Nav::Eq, "eqPageMain"}, {"CAB", Nav::Cab, "cabPageMain"}, {"IR ball", Nav::Cab, "cabPageBall"},
        {"POST delay", Nav::PostFx, "postFxPageTime"}, {"POST mod", Nav::PostFx, "postFxPageMod"}, {"POST hold", Nav::PostFx, "postFxPageHold"},
        {"CREATIVE a", Nav::Creative, "creativePageMain"}, {"CREATIVE b", Nav::Creative, "creativePageMore"}
#else
        {"PRE-FX", Nav::PreFx, nullptr}, {"PITCH", Nav::Pitch, "pitchViewPedals"}, {"PITCH multi", Nav::Pitch, "pitchViewMulti"}, {"SYNTH", Nav::Synth, nullptr},
        {"NAM", Nav::Nam, nullptr}, {"DRIVE", Nav::Drive, nullptr}, {"MOD", Nav::Mod, nullptr}, {"AMP", Nav::Amp, nullptr}, {"EQ", Nav::Eq, nullptr},
        {"CAB", Nav::Cab, "cabPickA"}, {"IR ball", Nav::Ir, "irRowA"},
        {"POST hold", Nav::PostFx, "postFx.chordHold"}, {"POST trem", Nav::PostFx, "postFx.tremolo"}, {"POST delay", Nav::PostFx, "postFx.delay"},
        {"POST reverse", Nav::PostFx, "postFx.reverseDelay"}, {"POST reverb", Nav::PostFx, "postFx.reverb"}, {"POST shimmer", Nav::PostFx, "postFx.shimmer"},
        {"CR gate", Nav::Creative, "creative.tranceGate"}, {"CR glitch", Nav::Creative, "creative.glitch"}, {"CR crusher", Nav::Creative, "creative.bitcrusher"},
        {"CR radio", Nav::Creative, "creative.radio"}, {"CR cloud", Nav::Creative, "creative.cloud"}
#endif
    };
    auto editor = std::make_unique<BuzzRigEditor>(proc);
    editor->setVisible(true);
    auto* timer = (juce::Timer*) editor.get();
    double phase = 0.0;
    const auto audio = [&] {
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 45, 0.8f), 0);
        for (int i = 0; i < 512; ++i) { const float s = 0.3f * (float) std::sin(phase); phase += 6.283185307 * 110.0 / 48000.0; buf.setSample(0, i, s); buf.setSample(1, i, s); }
        proc.processBlock(buf, midi);
    };
    printf("%-14s | page ms med p95 | tick ms med p95 | screen ms med p95 (w x h)\n", "view");
    for (const auto& v : views) {
        firstOf<Nav>(*editor)->onSelectTab(v.tab);
        if (v.button != nullptr) {
            auto* b = dynamic_cast<juce::Button*>(byId(*editor, v.button));
            if (b == nullptr) { printf("%-14s | NO BUTTON %s\n", v.name, v.button); continue; }
            b->onClick();
        }
        for (int i = 0; i < 20; ++i) { audio(); timer->timerCallback(); }
        auto page = timeIt(40, [&] { editor->createComponentSnapshot(editor->getLocalBounds()); });
        std::vector<double> ticks;
        for (int i = 0; i < 100; ++i) { audio(); const auto a = juce::Time::getMillisecondCounterHiRes(); timer->timerCallback(); ticks.push_back(juce::Time::getMillisecondCounterHiRes() - a); }
        std::sort(ticks.begin(), ticks.end());
        juce::Component* screen = nullptr;
        biggestScreen(*editor, screen);
        printf("%-14s | %6.2f %6.2f | %6.3f %6.3f", v.name, page.first, page.second, ticks[50], ticks[95]);
        if (screen != nullptr) {
            // what a repaint of the screen's area costs: the screen and everything under it in the window
            const auto area = editor->getLocalArea(screen, screen->getLocalBounds());
            auto s = timeIt(60, [&] { editor->createComponentSnapshot(area); });
            printf(" | %6.2f %6.2f (%d x %d)", s.first, s.second, area.getWidth(), area.getHeight());
        }
        printf("\n");
    }
    return 0;
}
