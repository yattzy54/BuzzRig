// RelinkSearch - finds NAM models and IRs that are no longer where the project says (v3 card 24-relink).
// Runs on a background thread and touches nothing but its own data: the processor reads the result after `done`.
//
// A file is taken without a question only when its content is the one the project was saved with (SHA-256). Projects saved before
// this card know no content: there the name decides, and the user has to confirm. Another content is never offered.
#pragma once

#include "dsp/DualCabIR.h"
#include "dsp/NamAmpEngine.h"

#include <juce_core/juce_core.h>
#include <juce_cryptography/juce_cryptography.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <optional>
#include <vector>

namespace buzzrig {

struct FileFingerprint {
    juce::String sha256;
    juce::int64 size = 0;
    bool known() const noexcept { return sha256.isNotEmpty(); }
    bool operator==(const FileFingerprint&) const = default;

    static FileFingerprint of(const juce::File& file) { // reads the whole file
        juce::FileInputStream in(file);
        if (in.failedToOpen()) return {};
        const auto size = in.getTotalLength();
        return {juce::SHA256(in).toHexString(), size};
    }
};

struct MissingFile {
    bool ir = false;             // else a NAM model
    juce::String name, path;     // shown name, saved path
    juce::StringArray places;    // where it is used: "AMP SOLO", "PEDAL", "CAB A", with "RIG B " in front on two sides
    FileFingerprint fingerprint; // unknown in projects saved before 24-relink
    bool sameFile(const MissingFile& o) const { return ir == o.ir && path == o.path && fingerprint == o.fingerprint; }
    juce::String fileName() const { return path.replaceCharacter('\\', '/').fromLastOccurrenceOf("/", false, false); }
};

struct RelinkSearch {
    struct Match {
        MissingFile missing;
        juce::File file;             // none: `note` says why
        FileFingerprint fingerprint; // of `file`
        bool verified = false;       // the content is the saved one
        juce::String note;
    };
    std::atomic<bool> cancel{false}, done{false};
    std::vector<Match> matches; // read after `done`

    static bool canBe(const juce::File& file, bool ir) {
        return file.hasFileExtension(ir ? "wav;aif;aiff;flac" : "nam");
    }

    // `source`: one file or a folder, which is searched with everything in it.
    void run(const juce::File& source, const std::vector<MissingFile>& wanted) {
        struct Found { std::vector<juce::File> sameName; bool otherContent = false; };
        std::vector<Found> found(wanted.size());
        for (const auto& w : wanted) matches.push_back({w, {}, {}, false, {}});
        std::map<juce::String, FileFingerprint> known;
        auto fingerprint = [&known](const juce::File& f) -> const FileFingerprint& {
            auto& entry = known[f.getFullPathName()];
            if (!entry.known()) entry = FileFingerprint::of(f);
            return entry;
        };
        const bool folder = source.isDirectory();
        auto look = [&](const juce::File& file) {
            for (size_t i = 0; i < wanted.size(); ++i) {
                const auto& w = wanted[i];
                auto& m = matches[i];
                if (m.file != juce::File() || !canBe(file, w.ir)) continue;
                const bool sameName = file.getFileName().equalsIgnoreCase(w.fileName());
                if (w.fingerprint.known()) {
                    if (file.getSize() == w.fingerprint.size && fingerprint(file) == w.fingerprint) {
                        m.file = file;
                        m.fingerprint = w.fingerprint;
                        m.verified = true;
                    } else if (sameName || !folder)
                        found[i].otherContent = true;
                } else if (sameName || !folder)
                    found[i].sameName.push_back(file);
            }
        };
        if (folder) {
            for (const auto& entry : juce::RangedDirectoryIterator(source, true, "*", juce::File::findFiles, juce::File::FollowSymlinks::noCycles)) {
                if (cancel) break;
                look(entry.getFile());
            }
        } else
            look(source);

        for (size_t i = 0; i < matches.size() && !cancel; ++i) {
            auto& m = matches[i];
            if (m.file == juce::File()) {
                const auto& same = found[i].sameName;
                if (!same.empty()) {
                    const auto first = fingerprint(same.front());
                    if (std::all_of(same.begin(), same.end(), [&](const juce::File& f) { return fingerprint(f) == first; })) {
                        m.file = same.front();
                        m.fingerprint = first;
                    } else
                        m.note = "Several different files have this name: choose one with LOCATE";
                } else
                    m.note = found[i].otherContent ? (folder ? "A file with this name has another content" : "This file has another content")
                                                   : "Not found";
            }
            if (m.file == juce::File()) continue;
            const auto error = m.fingerprint.known() ? tryLoad(m) : juce::String("cannot be read");
            if (error.isNotEmpty()) {
                m.file = juce::File();
                m.verified = false;
                m.note = "Damaged file: " + error;
            }
        }
        done.store(true, std::memory_order_release);
    }

private:
    static juce::String tryLoad(const Match& m) {
        if (m.missing.ir) {
            DualCabIR cab;
            return cab.loadCustomIR(0, m.file);
        }
        NamAmpEngine nam;
        return nam.loadNamModel(0, m.file);
    }
};

} // namespace buzzrig
