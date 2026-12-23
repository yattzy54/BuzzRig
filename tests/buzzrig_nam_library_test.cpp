// NamLibrary (v3 11-nam-library). Makes its own small files in a temporary folder.
// With a folder as argv[1] it only reads that folder and prints what it found (manual check on real models).
#include "buzzrig/NamLibrary.h"

#include <cstdio>
#include <cstdlib>

#if !JUCE_WINDOWS
#include <sys/stat.h>
#endif

using buzzrig::NamLibrary;
using Kind = NamLibrary::Kind;
using Status = NamLibrary::Status;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}

double msSince(double start) { return juce::Time::getMillisecondCounterHiRes() - start; }

juce::String utf(const char* s) { return juce::String::fromUTF8(s); }

juce::String model(const juce::String& name, const juce::String& gear = "amp", const juce::String& author = "tester",
                   const juce::String& tone = "metal") {
    return "{\"version\":\"0.5.4\",\"architecture\":\"WaveNet\",\"config\":{\"metadata\":{\"name\":\"inner\"}},"
           "\"metadata\":{\"name\":\"" + name + "\",\"modeled_by\":\"" + author + "\",\"gear_type\":\"" + gear
           + "\",\"tone_type\":\"" + tone + "\",\"loudness\":-12.5},\"weights\":[0.1,-0.2,3e-4],\"sample_rate\":48000}";
}

juce::File put(const juce::File& folder, const juce::String& path, const juce::String& text) {
    const auto f = folder.getChildFile(path);
    f.getParentDirectory().createDirectory();
    f.replaceWithText(text, false, false, "\n");
    return f;
}

std::vector<NamLibrary::Entry> all(const NamLibrary& lib, const juce::String& text = {}) {
    NamLibrary::Query q;
    q.text = text;
    return lib.query(q);
}

const NamLibrary::Entry* byFile(const std::vector<NamLibrary::Entry>& list, const juce::String& fileName) {
    for (const auto& e : list)
        if (e.file.getFileName() == fileName) return &e;
    return nullptr;
}

bool scan(NamLibrary& lib, const juce::File& folder) {
    lib.startScan(folder);
    return lib.waitUntilIdle(60000);
}

int report(const juce::File& folder, const juce::File& data) {
    NamLibrary lib(data);
    double start = juce::Time::getMillisecondCounterHiRes();
    scan(lib, folder);
    const double first = msSince(start);
    const auto one = lib.progress();
    start = juce::Time::getMillisecondCounterHiRes();
    scan(lib, folder);
    const double second = msSince(start);
    const auto two = lib.progress();
    int damaged = 0, kinds[5] = {};
    for (const auto& e : all(lib)) {
        if (e.error.isNotEmpty()) {
            ++damaged;
            std::printf("damaged: %s: %s\n", e.file.getFileName().toRawUTF8(), e.error.toRawUTF8());
        } else
            ++kinds[static_cast<int>(e.kind)];
    }
    std::printf("status %d, found %d, read %d, first scan %.0f ms\n", static_cast<int>(one.status), one.found, one.read, first);
    std::printf("again: read %d, from cache %d, %.0f ms\n", two.read, two.fromCache, second);
    std::printf("amp %d, amp-cab %d, pedal %d, cab %d, unknown %d, damaged %d\n", kinds[0], kinds[1], kinds[2], kinds[3],
                kinds[4], damaged);
    const auto facets = lib.facets();
    std::printf("architectures: %s\ntones: %d\n", facets.architectures.joinIntoString(", ").toRawUTF8(), facets.toneTypes.size());
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getNonexistentChildFile("buzzrig-nam-library", {});
    root.createDirectory();
    if (argc > 1) {
        const int code = report(juce::File(utf(argv[1])), root);
        root.deleteRecursively();
        return code;
    }
    const auto data = root.getChildFile("data");
    const auto models = root.getChildFile(utf("Модели"));

    const auto plain = put(models, "plain.nam", model("Plate 100"));
    const auto russian = put(models, utf("Усилители/Тяжёлые/Йод.nam"), model(utf("Ёжик Йод"), "amp-cab", utf("Пётр")));
    put(models, "pedals/drive.NAM", model("Screamer", "pedal", "other", "overdrive"));
    put(models, "pedals/box.nam", model("Box", "cab"));
    put(models, "noname.nam", "{\"architecture\":\"LSTM\",\"config\":{},\"weights\":[1]}");
    put(models, "notes.txt", "not a model");
    put(models, "._plain.nam", "AppleDouble");
    put(models, "broken/garbage.nam", "RIFF....WAVE");
    put(models, "broken/cut.nam", model("Cut").substring(0, 90));
    put(models, "broken/empty.nam", "");
    put(models, "broken/array.nam", "[1,2,3]");
    put(models, "broken/fields.nam", "{\"metadata\":{\"name\":\"x\"}}");
    put(models, "broken/deep.nam", "{\"architecture\":\"WaveNet\",\"weights\":[],\"config\":{\"a\":"
                                       + juce::String::repeatedString("[", 200000));
    put(models, "broken/utf.nam", "{}")
        .replaceWithData("{\"architecture\":\"\xff\xfe\",\"config\":{},\"weights\":[]}", 45);
    put(models, "broken/number.nam", "{\"architecture\":\"A\",\"config\":{},\"weights\":[1e999999]}");
    put(models, "long.nam", model(juce::String::repeatedString(utf("Я"), 100000)));
    {
        juce::FileOutputStream huge(models.getChildFile("broken/huge.nam")); // sparse: 200 MB without the disk space
        huge.setPosition(200 * 1024 * 1024);
        huge.writeByte('}');
    }
#if !JUCE_WINDOWS
    ::mkfifo(models.getChildFile("broken/pipe.nam").getFullPathName().toRawUTF8(), 0600);
#endif

    {
        NamLibrary lib(data);
        const auto before = lib.revision();
        check(scan(lib, models), "K2 the scan of a folder with bad files ends");
        const auto p = lib.progress();
        check(p.status == Status::Done && lib.revision() != before, "status Done, revision changed");
        const auto list = all(lib);
        check(list.size() == 15 && p.found == 15, "K1 15 files: no text file, no AppleDouble, no pipe");
        int damaged = 0;
        for (const auto& e : list)
            if (e.error.isNotEmpty()) ++damaged;
        check(damaged == 9, "K2 nine damaged files are marked");
        check(byFile(list, "huge.nam") != nullptr && byFile(list, "huge.nam")->error.contains("too large"), "K2 huge file");
        check(byFile(list, "deep.nam") != nullptr && byFile(list, "deep.nam")->error.contains("deeply"), "K2 deep file");
        check(byFile(list, "long.nam") != nullptr && byFile(list, "long.nam")->name.length() == 512, "a long name is cut");

        const auto* a = byFile(list, "plain.nam");
        check(a != nullptr && a->name == "Plate 100" && a->author == "tester" && a->kind == Kind::Amp
                  && a->architecture == "WaveNet" && a->sampleRate == 48000.0 && a->loudnessDb == -12.5 && a->folder.isEmpty(),
              "metadata is read, nested metadata is not taken for it");
        const auto* n = byFile(list, "noname.nam");
        check(n != nullptr && n->ok() && n->name == "noname" && n->kind == Kind::Unknown, "no metadata: file name, Unknown");

        const auto* r = byFile(list, utf("Йод.nam"));
        check(r != nullptr && r->name == utf("Ёжик Йод") && r->author == utf("Пётр") && r->kind == Kind::AmpCab
                  && r->folder.contains(utf("Усилители")), "K1 Russian names and nesting");
        check(all(lib, utf("ежик")).size() == 1 && all(lib, utf("ЁЖИК йод")).size() == 1, "K1 case and yo");
        check(all(lib, utf("\xd0\xb8\xcc\x86\xd0\xbe\xd0\xb4")).size() == 1, "K1 decomposed short i in the query");
        check(all(lib, utf("тяжелые пётр")).size() == 1 && all(lib, utf("ежик screamer")).empty(), "every word has to match");

        NamLibrary::Query q;
        q.kinds = NamLibrary::bit(Kind::Pedal);
        check(lib.query(q).size() == 1, "filter: pedal");
        q.kinds = NamLibrary::kAmpKinds;
        check(lib.query(q).size() == 4, "filter: what the amp takes");
        q = {};
        q.architecture = "LSTM";
        check(lib.query(q).size() == 1, "filter: architecture");
        q = {};
        q.toneType = "Overdrive";
        check(lib.query(q).size() == 1, "filter: tone");
        q = {};
        q.includeDamaged = false;
        check(lib.query(q).size() == 6, "filter: without damaged");
        q.sort = NamLibrary::Sort::Author;
        check(lib.query(q).front().author.isEmpty(), "sort by author");
        check(lib.facets().architectures.size() == 2 && lib.facets().toneTypes.size() == 2, "facets");

        check(lib.setFavorite(russian, true) && lib.markRecent(plain) && lib.markRecent(russian) && lib.markRecent(plain),
              "favourites and recent are written");
        q = {};
        q.view = NamLibrary::View::Recent;
        const auto recent = lib.query(q);
        check(recent.size() == 2 && recent[0].file == plain && recent[1].favorite, "recent: newest first, no doubles");
    }

    // Start again: the cache answers.
    {
        NamLibrary lib(data);
        NamLibrary::Query q;
        q.view = NamLibrary::View::Favorites;
        check(lib.query(q).size() == 1 && lib.query(q)[0].name == utf("Ёжик Йод"), "K8 favourites before any scan");
        scan(lib, models);
        auto p = lib.progress();
        check(p.read == 0 && p.fromCache == 15 && all(lib).size() == 15, "K6 nothing is read again");

        const auto stamp = plain.getLastModificationTime();
        plain.replaceWithText(model("Plate 200"), false, false, "\n");
        plain.setLastModificationTime(stamp);
        scan(lib, models);
        check(lib.progress().read == 0 && byFile(all(lib), "plain.nam")->name == "Plate 100",
              "K6 same size and date: the answer really comes from the cache");
        plain.setLastModificationTime(stamp + juce::RelativeTime::seconds(5));
        scan(lib, models);
        check(lib.progress().read == 1 && byFile(all(lib), "plain.nam")->name == "Plate 200", "K6 a changed file is read again");

        russian.deleteFile();
        const auto gone = lib.query(q);
        check(gone.size() == 1 && gone[0].missing && !gone[0].ok(), "a deleted favourite is shown as missing");
        check(lib.setFavorite(russian, false) && lib.query(q).empty(), "and can be removed");

        const auto moved = root.getChildFile("unplugged");
        models.moveFileTo(moved);
        scan(lib, models);
        const auto away = all(lib);
        check(lib.progress().status == Status::FolderMissing && !away.empty() && away[0].missing, "a missing folder");
        moved.moveFileTo(models);
        scan(lib, models);
        check(lib.progress().status == Status::Done && lib.progress().read == 0, "K3 the cache survived it");
    }

    // Damaged files of the library itself.
    {
        data.getChildFile("nam-library-cache.json").replaceWithText(juce::String::repeatedString("[", 100000));
        const auto user = data.getChildFile("nam-library-user.json");
        const auto text = user.loadFileAsString();
        NamLibrary lib(data);
        scan(lib, models);
        NamLibrary::Query q;
        q.view = NamLibrary::View::Recent;
        check(lib.progress().fromCache == 0 && lib.progress().read > 0 && lib.query(q).size() == 2,
              "K8 damaged cache: read again, recent stays");
        user.replaceWithText("{ broken");
        NamLibrary other(data);
        check(other.query(q).empty() && user.loadFileAsString() == "{ broken", "K8 a damaged user file is not touched");
        check(other.markRecent(plain) && data.getChildFile("nam-library-user.json.damaged").loadFileAsString() == "{ broken",
              "K8 and is put aside before writing");
        user.replaceWithText(text);
    }

    // Deletion while scanning.
    {
        const auto folder = root.getChildFile("deleting");
        for (int i = 0; i < 40; ++i) put(folder, "m" + juce::String(i) + ".nam", model("m" + juce::String(i)));
        int calls = 0;
        NamLibrary::Options o;
        o.beforeFile = [&](const juce::File& f) {
            if (++calls % 2 == 0) f.deleteFile();
        };
        NamLibrary lib(root.getChildFile("data-deleting"), o);
        scan(lib, folder);
        check(lib.progress().status == Status::Done && all(lib).size() == 20, "K3 files deleted during the scan are not listed");
    }
    {
        const auto folder = root.getChildFile("vanishing");
        for (int i = 0; i < 40; ++i) put(folder, "sub/m" + juce::String(i) + ".nam", model("m" + juce::String(i)));
        int calls = 0;
        bool armed = false;
        NamLibrary::Options o;
        o.beforeFile = [&](const juce::File&) {
            if (armed && ++calls == 10) folder.deleteRecursively();
        };
        const auto dir = root.getChildFile("data-vanishing");
        NamLibrary lib(dir, o);
        scan(lib, folder);
        const auto cache = dir.getChildFile("nam-library-cache.json").loadFileAsString();
        armed = true;
        for (const auto& f : folder.getChildFile("sub").findChildFiles(juce::File::findFiles, false))
            f.setLastModificationTime(juce::Time::getCurrentTime() + juce::RelativeTime::seconds(10));
        scan(lib, folder);
        check(lib.progress().status == Status::FolderMissing && all(lib).size() == 40, "K3 the folder disappears during the scan");
        check(dir.getChildFile("nam-library-cache.json").loadFileAsString() == cache, "K3 the cache file is left as it was");
    }

    // 2000 files, cancel, limit.
    {
        const auto folder = root.getChildFile("many");
        for (int i = 0; i < 2000; ++i)
            put(folder, "g" + juce::String(i % 20) + "/m" + juce::String(i) + ".nam", model("Model " + juce::String(i)));

        juce::WaitableEvent reached, release;
        std::atomic<bool> hold{false};
        std::atomic<int> calls{0};
        NamLibrary::Options o;
        o.beforeFile = [&](const juce::File&) {
            if (++calls == 100 && hold) {
                reached.signal();
                release.wait(10000);
            }
        };
        const auto dir = root.getChildFile("data-many");
        {
            NamLibrary lib(dir, o);
            scan(lib, models);
            const auto shown = all(lib).size();

            hold = true;
            calls = 0;
            double start = juce::Time::getMillisecondCounterHiRes();
            lib.startScan(folder);
            const double startMs = msSince(start);
            const bool got = reached.wait(30000);
            start = juce::Time::getMillisecondCounterHiRes();
            lib.cancelScan();
            const double cancelMs = msSince(start);
            release.signal();
            const bool idle = lib.waitUntilIdle(10000);
            const double idleMs = msSince(start);
            std::printf("      startScan %.2f ms, cancelScan %.2f ms, idle after %.1f ms\n", startMs, cancelMs, idleMs);
            check(startMs <= 50 && cancelMs <= 50, "K4 startScan and cancelScan return at once");
            check(got && idle && idleMs <= 500 && lib.progress().status == Status::Cancelled, "K5 cancel");
            // The folder changed, so the list of the old one was replaced by the empty one of the new before the walk.
            check(all(lib).empty() && shown > 0, "K5 nothing half-scanned is shown");

            hold = false;
            start = juce::Time::getMillisecondCounterHiRes();
            scan(lib, folder);
            const double firstMs = msSince(start);
            const auto p = lib.progress();
            std::printf("      2000 files: first scan %.0f ms, read %d, from cache %d\n", firstMs, p.read, p.fromCache);
            check(all(lib).size() == 2000 && firstMs <= 30000, "K7 first scan of 2000 files");
            check(p.fromCache == 99 && p.read == 1901, "what was read before the cancel is not read again");

            start = juce::Time::getMillisecondCounterHiRes();
            const auto hits = all(lib, "model 1999");
            const double queryMs = msSince(start);
            std::printf("      query %.1f ms\n", queryMs);
            check(hits.size() == 1 && queryMs <= 100, "K7 search");

            hold = true;
            calls = 0;
            lib.startScan(folder);
            reached.wait(30000);
            lib.cancelScan();
            release.signal();
            lib.waitUntilIdle(10000);
            check(all(lib).size() == 2000, "K5 a cancelled rescan keeps the list");

            hold = false;
            lib.startScan(folder);
            lib.startScan(models); // overtakes
            check(lib.waitUntilIdle(60000) && lib.progress().status == Status::Done && all(lib).size() == shown,
                  "a newer scan replaces the running one");
            scan(lib, folder);
        }
        {
            NamLibrary lib(dir);
            const double start = juce::Time::getMillisecondCounterHiRes();
            scan(lib, folder);
            const double againMs = msSince(start);
            std::printf("      2000 files again: %.0f ms\n", againMs);
            check(lib.progress().read == 0 && lib.progress().fromCache == 2000 && againMs <= 10000, "K6 K7 restart from cache");
            lib.startScan(root.getChildFile("data-many"));
        } // destroyed while working
        NamLibrary::Options few;
        few.maxFiles = 100;
        NamLibrary lib(root.getChildFile("data-few"), few);
        scan(lib, folder);
        check(lib.progress().truncated && all(lib).size() == 100, "file limit");
    }

    root.deleteRecursively();
    std::printf(failures == 0 ? "ALL PASSED\n" : "%d FAILED\n", failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
