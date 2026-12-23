// buzzrig_relink_test - v3 card 24-relink: NAM models and IRs that are not where the project says.
//
// Acceptance, fixed before the first run:
//   * a file that is gone keeps its place: open, save, open again, on the playing side and on the stored one (L);
//   * after a relink and a restart the render is the one of the project before the files were moved, bit for bit (R);
//   * a file with another content is never taken: refused when the project knows the content, offered for confirmation when it is
//     an older project and only the name fits (S);
//   * searching, refusing and cancelling do not change a bit of the saved state or of the playing rig (C).
// BUZZRIG_RELINK_BASE builds the part that also compiles without the card (the regression on the old code).

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "buzzrig/BuzzRigProcessor.h"

#include <CoreFoundation/CoreFoundation.h>

#include <functional>
#include <iostream>
#include <memory>
#include <vector>

using buzzrig::BuzzRigProcessor;
namespace P = buzzrig::param;

namespace {
int g_fail = 0, g_pass = 0;
void check(bool ok, const juce::String& name, const juce::String& detail = {}) {
    std::cout << (ok ? "PASS  " : "FAIL  ") << name << (detail.isEmpty() ? "" : "  [" + detail + "]") << std::endl;
    ok ? ++g_pass : ++g_fail;
}
juce::MemoryBlock stateOf(BuzzRigProcessor& p) {
    juce::MemoryBlock m;
    p.getStateInformation(m);
    return m;
}
std::unique_ptr<juce::XmlElement> xmlOf(const juce::MemoryBlock& m) {
    return juce::AudioProcessor::getXmlFromBinary(m.getData(), static_cast<int>(m.getSize()));
}
juce::MemoryBlock blockOf(const juce::XmlElement& xml) {
    juce::MemoryBlock m;
    juce::AudioProcessor::copyXmlToBinary(xml, m);
    return m;
}
bool pump(BuzzRigProcessor& p, const std::function<bool()>& done, int timeoutMs = 20000) {
    const auto t0 = juce::Time::getMillisecondCounter();
    while (!done()) {
        if (juce::Time::getMillisecondCounter() - t0 > static_cast<juce::uint32>(timeoutMs)) return false;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.002, true);
        p.performHousekeeping();
    }
    return true;
}
void settle(BuzzRigProcessor& p) {
    pump(p, [&] {
        bool busy = p.getAbStatus().busy || p.isPedalNamLoadPending();
        for (int i = 0; i < 4; ++i) busy = busy || p.isNamLoadPending(i);
        for (int i = 0; i < 2; ++i) busy = busy || p.isCabIrLoadPending(i);
        return !busy;
    });
    const auto t0 = juce::Time::getMillisecondCounter();
    pump(p, [&] { return juce::Time::getMillisecondCounter() - t0 >= 30; });
}
void load(BuzzRigProcessor& p, const juce::MemoryBlock& m) {
    p.setStateInformation(m.getData(), static_cast<int>(m.getSize()));
    settle(p);
}
void set(BuzzRigProcessor& p, const char* id, float v) {
    auto* prm = p.getAPVTS().getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}

std::vector<float> play(BuzzRigProcessor& p, int blocks, long long from = 0) {
    std::vector<float> out;
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    for (int b = 0; b < blocks; ++b) {
        for (int i = 0; i < 256; ++i) {
            const double t = static_cast<double>((from + b * 256 + i) % 9000) / 48000.0;
            const auto x = static_cast<float>(0.4 * std::exp(-t * 6.0) * (std::sin(690.0 * t) + 0.4 * std::sin(2070.0 * t)));
            buf.setSample(0, i, x);
            buf.setSample(1, i, x);
        }
        p.processBlock(buf, midi);
        out.insert(out.end(), buf.getReadPointer(0), buf.getReadPointer(0) + 256);
        out.insert(out.end(), buf.getReadPointer(1), buf.getReadPointer(1) + 256);
    }
    return out;
}
std::vector<float> render(const juce::MemoryBlock& state, int side = 0) { // a new start of the plugin
    BuzzRigProcessor p;
    load(p, state);
    if (side != p.getAbStatus().active) {
        p.selectAbSide(side);
        settle(p);
    }
    p.setRateAndBufferSizeDetails(48000.0, 256);
    p.prepareToPlay(48000.0, 256);
    return play(p, 120);
}

juce::File g_temp;
void writeIr(const juce::File& file, float second) {
    juce::AudioBuffer<float> ir(1, 256);
    ir.clear();
    ir.setSample(0, 0, 0.8f);
    ir.setSample(0, 60, second);
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(new juce::FileOutputStream(file), 48000.0, 1, 24, {}, 0));
    writer->writeFromAudioSampleBuffer(ir, 0, 256);
}

// Side A: amp HOT (2), pedal, Cab A and B. Side B: the same with another IR in Cab A.
struct Project {
    juce::File dir, amp, pedal, irA, irB, irC;
    juce::MemoryBlock state;
    explicit Project(const juce::String& name) : dir(g_temp.getChildFile(name)) {
        dir.deleteRecursively();
        dir.createDirectory();
        const juce::File models(BUZZRIG_NAM_MODELS);
        amp = dir.getChildFile("amp one.nam");
        pedal = dir.getChildFile("pedal.nam");
        irA = dir.getChildFile("cab a.wav");
        irB = dir.getChildFile("cab b.wav");
        irC = dir.getChildFile("cab c.wav");
        models.getChildFile("wavenet.nam").copyFileTo(amp);
        models.getChildFile("lstm.nam").copyFileTo(pedal);
        writeIr(irA, 0.5f);
        writeIr(irB, -0.4f);
        writeIr(irC, 0.2f);
        BuzzRigProcessor p;
        p.loadNamFileAsync(2, amp, "Amp One", 11, 12, "amp", {});
        p.loadPedalNamFileAsync(pedal, "Pedal", 13, 14, {});
        p.loadCabIrFileAsync(0, irA, "Cab A", 15, 16, {});
        p.loadCabIrFileAsync(1, irB, "Cab B", 17, 18, {});
        settle(p);
        set(p, P::kAmpChannel, 2.0f);
        p.copyAbSide(0);
        p.selectAbSide(1);
        settle(p);
        p.loadCabIrFileAsync(0, irC, "Cab C", 19, 20, {});
        settle(p);
        p.selectAbSide(0);
        settle(p);
        state = stateOf(p);
    }
};

juce::String refs(const juce::XmlElement& rig) { // which files the rig asks for
    juce::StringArray out;
    if (auto* nam = rig.getChildByName("NAM_SLOTS"))
        for (auto* e : nam->getChildIterator())
            if (e->getBoolAttribute("hasModel"))
                out.add("amp" + e->getStringAttribute("channel") + "=" + e->getStringAttribute("filePath") + "|" + e->getStringAttribute("displayName")
                        + "|" + e->getStringAttribute("toneId") + "|" + e->getStringAttribute("modelId") + "|" + e->getStringAttribute("gear"));
    if (auto* e = rig.getChildByName("PEDAL_NAM"))
        out.add("pedal=" + e->getStringAttribute("filePath") + "|" + e->getStringAttribute("displayName"));
    if (auto* cab = rig.getChildByName("CAB_SLOTS"))
        for (auto* e : cab->getChildIterator())
            if (e->getBoolAttribute("isCustomIr"))
                out.add("cab" + e->getStringAttribute("index") + "=" + e->getStringAttribute("filePath") + "|" + e->getStringAttribute("displayName"));
    return out.joinIntoString("\n");
}
juce::String refs(const juce::MemoryBlock& state) {
    const auto xml = xmlOf(state);
    juce::String out = refs(*xml);
    if (auto* ab = xml->getChildByName("AB_SIDES")) out << "\n-- other\n" << refs(*ab->getFirstChildElement());
    return out;
}

// ---------------- L: a file that is gone keeps its place
void keepsLinks() {
    Project project("l");
    const auto before = render(project.state);
    const auto want = refs(project.state);
    const auto away = g_temp.getChildFile("away");
    away.deleteRecursively();
    project.dir.moveFileTo(away);
    juce::MemoryBlock saved;
    {
        BuzzRigProcessor p;
        load(p, project.state);
        saved = stateOf(p);
    }
    check(refs(saved) == want, "L1 opened and saved without its files: every reference is still there", refs(saved).replace("\n", " ; "));
    {
        BuzzRigProcessor p; // a rig of another project was in the plugin before
        p.loadNamFileAsync(2, away.getChildFile("pedal.nam"), "Other", 1, 2, "amp", {});
        p.loadCabIrFileAsync(0, away.getChildFile("cab c.wav"), "Other", 1, 2, {});
        settle(p);
        load(p, project.state);
        check(refs(stateOf(p)) == want, "L2 the same over another rig");
        check(!p.getNamSlotInfo(2).hasModel && !p.getCabSlotInfo(0).isCustomIr, "L3 and nothing of the other rig is heard in their place");
    }
    away.moveFileTo(project.dir);
    check(render(saved) == before, "L4 the files are back: the project saved without them sounds as before, bit for bit");
}

#ifndef BUZZRIG_RELINK_BASE
using buzzrig::MissingFile;

bool waitSearch(BuzzRigProcessor& p) {
    const bool ok = pump(p, [&] { return !p.getRelinkStatus().searching; });
    settle(p);
    return ok;
}
juce::String listed(BuzzRigProcessor& p) {
    juce::StringArray out;
    for (const auto& m : p.getMissingFiles()) out.add(m.name + " @ " + m.places.joinIntoString("+"));
    return out.joinIntoString(", ");
}
juce::MemoryBlock withoutContent(const juce::MemoryBlock& state) { // as saved before the card
    const auto xml = xmlOf(state);
    std::function<void(juce::XmlElement&)> strip = [&](juce::XmlElement& e) {
        e.removeAttribute("sha256");
        e.removeAttribute("fileSize");
        for (auto* c : e.getChildIterator()) strip(*c);
    };
    strip(*xml);
    return blockOf(*xml);
}

// ---------------- R: moved files
void moved() {
    Project project("r");
    const auto a = render(project.state), b = render(project.state, 1);
    check(a != b, "R0 (control) the sides sound different");
    {
        BuzzRigProcessor p;
        load(p, project.state);
        check(p.getMissingFiles().empty() && stateOf(p) == project.state, "R1 nothing is missing: an empty list, and the state is saved as it was");
    }
    // moved into a tree, and one of them renamed: the content decides
    const auto to = g_temp.getChildFile("r-new/deep/er");
    to.createDirectory();
    project.amp.moveFileTo(to.getChildFile("renamed.nam"));
    project.pedal.moveFileTo(to.getParentDirectory().getChildFile("pedal.nam"));
    for (const auto& f : {project.irA, project.irB, project.irC}) f.moveFileTo(to.getChildFile(f.getFileName()));
    to.getChildFile("notes.txt").replaceWithText("x");
    juce::MemoryBlock saved;
    {
        BuzzRigProcessor p;
        load(p, project.state);
        check(listed(p) == "Amp One @ RIG A AMP LEAD+RIG B AMP LEAD, Pedal @ RIG A PEDAL+RIG B PEDAL, Cab A @ RIG A CAB A, "
                           "Cab B @ RIG A CAB B+RIG B CAB B, Cab C @ RIG B CAB A",
              "R2 the list: one line per file, with every place of both sides", listed(p));
        p.startRelink(g_temp.getChildFile("r-new"), p.getMissingFiles());
        check(waitSearch(p) && p.getMissingFiles().empty() && p.getRelinkStatus().unsure.empty() && p.getRelinkStatus().refused.empty(),
              "R3 a folder: all five are found by content, without a question", p.getRelinkStatus().message);
        check(p.getNamSlotInfo(2).hasModel && p.getNamSlotInfo(2).displayName == "Amp One" && p.getCabSlotInfo(0).isCustomIr
                  && p.getPedalNamInfo().hasModel, "R4 and they are in their slots");
        saved = stateOf(p);
    }
    check(render(saved) == a && render(saved, 1) == b, "R5 after a restart both sides sound as before the move, bit for bit");
    {
        BuzzRigProcessor p;
        load(p, saved);
        check(p.getMissingFiles().empty() && stateOf(p) == saved, "R6 and the project is saved again as it is");
    }
    {   // one file at a time
        BuzzRigProcessor p;
        load(p, project.state);
        const auto all = p.getMissingFiles();
        p.startRelink(to.getChildFile("renamed.nam"), {all[0]});
        waitSearch(p);
        check(p.getMissingFiles().size() == 4 && p.getNamSlotInfo(2).filePath == to.getChildFile("renamed.nam").getFullPathName(), "R7 LOCATE of one file");
    }
}

// ---------------- S: a wrong file
void substitutes() {
    Project project("s");
    const auto keep = g_temp.getChildFile("s-keep");
    project.dir.copyDirectoryTo(keep);
    const auto old = withoutContent(project.state);
    const auto good = render(old);
    const auto fake = g_temp.getChildFile("s-fake");
    fake.createDirectory();
    const juce::File models(BUZZRIG_NAM_MODELS);
    models.getChildFile("wavenet_a1_standard.nam").copyFileTo(fake.getChildFile("amp one.nam"));
    writeIr(fake.getChildFile("cab a.wav"), 0.9f);
    project.dir.deleteRecursively();
    {
        BuzzRigProcessor p;
        load(p, project.state);
        const auto before = stateOf(p);
        const auto all = p.getMissingFiles();
        p.startRelink(fake, all);
        waitSearch(p);
        const auto& s = p.getRelinkStatus();
        check(s.unsure.empty() && s.refused.size() == 5 && s.refused[0].note.contains("another content") && s.refused[1].note == "Not found",
              "S1 the same name with another content: refused, not even offered", s.refused.empty() ? "" : s.refused[0].note);
        p.startRelink(fake.getChildFile("cab a.wav"), {all[2]});
        waitSearch(p);
        check(p.getRelinkStatus().refused.size() == 1 && p.getRelinkStatus().unsure.empty() && stateOf(p) == before,
              "S2 the same when it is chosen by hand; the state has not changed");
    }
    {   // an older project: the content is not known
        BuzzRigProcessor p;
        load(p, old);
        const auto before = stateOf(p);
        p.startRelink(keep, p.getMissingFiles());
        waitSearch(p);
        check(p.getRelinkStatus().unsure.size() == 5 && p.getMissingFiles().size() == 5 && stateOf(p) == before,
              "S3 older project, the names fit: all are offered, none is put in");
        const auto offered = p.getRelinkStatus().unsure;
        for (const auto& m : offered) p.confirmRelink(m.missing);
        settle(p);
        check(p.getMissingFiles().empty() && render(stateOf(p)) == good, "S4 confirmed, saved, restarted: the same render, bit for bit");
        check(refs(stateOf(p)).contains("s-keep") && !refs(stateOf(p)).contains("/s/"), "S5 the new paths are saved");
    }
    {
        BuzzRigProcessor p;
        load(p, old);
        fake.getChildFile("x").createDirectory();
        keep.getChildFile("amp one.nam").copyFileTo(fake.getChildFile("x/amp one.nam"));
        p.startRelink(fake, {p.getMissingFiles()[0]});
        waitSearch(p);
        check(p.getRelinkStatus().unsure.empty() && p.getRelinkStatus().refused.size() == 1 && p.getRelinkStatus().refused[0].note.contains("Several"),
              "S6 two different files with the name: no guess");
        // the file changes between the offer and the answer
        const auto one = g_temp.getChildFile("s-one/amp one.nam");
        one.getParentDirectory().createDirectory();
        keep.getChildFile("amp one.nam").copyFileTo(one);
        p.startRelink(one, {p.getMissingFiles()[0]});
        waitSearch(p);
        const auto offered = p.getRelinkStatus().unsure;
        fake.getChildFile("amp one.nam").copyFileTo(one);
        if (offered.size() == 1) p.confirmRelink(offered[0].missing);
        settle(p);
        check(offered.size() == 1 && !p.getNamSlotInfo(2).hasModel, "S7 replaced between the offer and USE: not taken", p.getRelinkStatus().message);
    }
    {   // damaged
        const auto bad = g_temp.getChildFile("s-bad");
        bad.createDirectory();
        bad.getChildFile("amp one.nam").replaceWithText("{ \"not\": \"a model\"");
        bad.getChildFile("cab a.wav").replaceWithText("RIFF");
        BuzzRigProcessor p;
        load(p, old);
        const auto before = stateOf(p);
        p.startRelink(bad, p.getMissingFiles());
        waitSearch(p);
        const auto& s = p.getRelinkStatus();
        check(s.unsure.empty() && s.refused.size() == 5 && s.refused[0].note.startsWith("Damaged") && s.refused[2].note.startsWith("Damaged")
                  && stateOf(p) == before, "S8 damaged files: refused with the reason, nothing changes", s.refused.empty() ? "" : s.refused[0].note);
    }
}

// ---------------- C: cancel, and what else happens meanwhile
void cancelled() {
    Project project("c");
    const auto away = g_temp.getChildFile("c-away");
    project.dir.moveFileTo(away);
    const auto old = withoutContent(project.state);
    std::vector<float> got[2];
    bool same = false;
    for (int k = 0; k < 2; ++k) {
        BuzzRigProcessor p;
        load(p, old);
        p.setRateAndBufferSizeDetails(48000.0, 256);
        p.prepareToPlay(48000.0, 256);
        const auto before = stateOf(p);
        got[k] = play(p, 40);
        if (k == 1) {
            p.startRelink(away, p.getMissingFiles());
            p.cancelRelink(); // while it is searching
            p.startRelink(away, p.getMissingFiles());
            waitSearch(p);
            same = p.getRelinkStatus().unsure.size() == 5;
        } else
            settle(p);
        auto more = play(p, 40, 40 * 256);
        if (k == 1) p.cancelRelink(); // instead of the answer
        settle(p);
        const auto last = play(p, 40, 80 * 256);
        more.insert(more.end(), last.begin(), last.end());
        got[k].insert(got[k].end(), more.begin(), more.end());
        same = k == 1 && same && stateOf(p) == before && p.getMissingFiles().size() == 5 && p.getRelinkStatus().unsure.empty();
    }
    check(got[0] == got[1], "C1 search, cancel, search, no answer: the playing rig goes on bit for bit");
    check(same, "C2 and the state is the same, the list too");
    {
        BuzzRigProcessor p; // another project is opened during the search
        load(p, project.state);
        const auto wanted = p.getMissingFiles();
        BuzzRigProcessor empty;
        p.startRelink(away, wanted);
        const auto fresh = stateOf(empty);
        p.setStateInformation(fresh.getData(), static_cast<int>(fresh.getSize()));
        waitSearch(p);
        check(!p.getNamSlotInfo(2).hasModel && !p.getCabSlotInfo(0).isCustomIr && stateOf(p) == fresh, "C3 another project came in between: nothing is put into it");
    }
    {   // sides while files are missing
        BuzzRigProcessor p;
        load(p, project.state);
        const auto want = refs(stateOf(p));
        p.selectAbSide(1);
        settle(p);
        check(p.getAbStatus().active == 0 && p.getAbStatus().error.isNotEmpty() && refs(stateOf(p)) == want, "C4 a side that lacks files is still refused");
        p.copyAbSide(0);
        p.selectAbSide(1);
        settle(p);
        set(p, P::kAmpGain, 9.0f);
        p.selectAbSide(0);
        settle(p);
        check(p.getAbStatus().active == 0 && p.getAbStatus().error.isEmpty() && p.getMissingFiles().size() == 4,
              "C5 a side left without its files can be opened again and still knows them", p.getAbStatus().error + listed(p));
        const auto preset = g_temp.getChildFile("lost.buzzpreset");
        check(p.saveUserPreset(preset).isEmpty() && p.loadUserPreset(preset).isEmpty() && p.getMissingFiles().size() == 4, "C6 so can a preset saved then");
        p.loadBuiltinCab(0, 0);
        p.clearNamSlot(2);
        p.clearPedalNam();
        p.selectAbSide(1);
        settle(p);
        p.copyAbSide(1); // both sides now have what is on B
        p.clearNamSlot(2);
        p.clearPedalNam();
        p.loadBuiltinCab(0, 0);
        p.loadBuiltinCab(1, 0);
        p.copyAbSide(1);
        check(p.getMissingFiles().empty() && !refs(stateOf(p)).contains("cab"), "C7 cleared by the user: forgotten", listed(p));
    }
}
#endif
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    g_temp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("buzzrig-relink-" + juce::String(juce::Time::currentTimeMillis()));
    g_temp.createDirectory();
    keepsLinks();
#ifndef BUZZRIG_RELINK_BASE
    moved();
    substitutes();
    cancelled();
#endif
    g_temp.deleteRecursively();
    std::cout << g_pass << " passed, " << g_fail << " failed" << std::endl;
    return g_fail == 0 ? 0 : 1;
}
