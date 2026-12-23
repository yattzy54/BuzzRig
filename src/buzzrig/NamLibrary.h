// NamLibrary - the local library of .nam models for the NAM amp (v3 card 11-nam-amp, part 11-nam-library).
// Scans a folder with everything in it on its own thread, reads the metadata of each model, keeps a cache on disk and
// answers search and filter queries. No audio, no GUI, no network (R34). Never call it from the audio thread.
//
// "Damaged" here means: not readable as a .nam document (JSON with architecture, config, weights). The library does not
// build the model, so wrong sizes inside a well formed file are found only when NamAmpEngine loads it.
#pragma once

#include "dsp/NamJsonGuard.h" // before json.hpp: the same JSON_ASSERT as every file that sees the NAM core
#include <json.hpp>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace buzzrig {

class NamLibrary {
public:
    // gear_type of the file. The same mapping as modelKindFromGear() in the processor, except that a capture which does
    // not say what it is stays Unknown: it can be loaded into the amp, with a warning.
    enum class Kind { Amp, AmpCab, Pedal, Cab, Unknown };
    static constexpr unsigned bit(Kind k) noexcept { return 1u << static_cast<unsigned>(k); }
    static constexpr unsigned kAnyKind = 0;
    static constexpr unsigned kAmpKinds = (1u << 0) | (1u << 1) | (1u << 4); // Amp, AmpCab, Unknown

    struct Entry {
        juce::File file;
        juce::String folder; // relative to the scanned folder, "/" separated, empty at its top
        juce::String name;   // metadata name, else the file name without extension
        juce::String author, gearType, gearMake, gearModel, toneType, architecture;
        Kind kind = Kind::Unknown;
        double sampleRate = 0.0; // 0: the file does not say
        std::optional<double> loudnessDb;
        juce::int64 size = 0, modified = 0; // modified: ms since 1970
        juce::String error;                 // empty: the file can be offered for loading
        bool missing = false;               // known from the cache, favourites or recent, but not on disk
        bool favorite = false;
        bool ok() const noexcept { return error.isEmpty() && !missing; }
    };

    enum class View { Local, Favorites, Recent };
    enum class Sort { Name, Author, Newest };

    struct Query {
        View view = View::Local;
        juce::String text;             // every word has to be found: name, author, gear, tone, file and folder names
        unsigned kinds = kAnyKind;     // bit(Kind) | ...
        juce::String architecture;     // empty: any
        juce::String toneType;         // empty: any
        Sort sort = Sort::Name;        // Recent is always newest first
        bool includeDamaged = true;    // damaged files never pass a kind, architecture or tone filter
    };

    enum class Status { Idle, Scanning, Done, Cancelled, FolderMissing, Failed };

    struct Progress {
        Status status = Status::Idle;
        int found = 0;     // .nam files seen
        int read = 0;      // of them read from disk
        int fromCache = 0; // of them unchanged since the cache was written
        bool truncated = false; // the folder holds more than Options::maxFiles
    };

    struct Options {
        juce::int64 maxFileBytes = 64 * 1024 * 1024; // captures are well under 10 MB
        int maxFiles = 20000;
        int maxRecent = 20;
        // Tests only: called on the scanner thread before each file.
        std::function<void(const juce::File&)> beforeFile;
    };

    // `dataDirectory` gets two files: the cache (may be deleted at any time) and the user's favourites and recent.
    explicit NamLibrary(const juce::File& dataDirectory) : NamLibrary(dataDirectory, Options{}) {}
    NamLibrary(const juce::File& dataDirectory, Options options)
        : options_(std::move(options)),
          cacheFile_(dataDirectory.getChildFile("nam-library-cache.json")),
          userFile_(dataDirectory.getChildFile("nam-library-user.json")) {
        reloadUserData();
        worker_ = std::thread([this] { run(); });
    }

    // Waits for the scanner thread: at most for the one file or folder entry it is reading.
    ~NamLibrary() {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            quit_ = true;
            cancel_ = true;
        }
        wake_.notify_all();
        worker_.join();
    }

    NamLibrary(const NamLibrary&) = delete;
    NamLibrary& operator=(const NamLibrary&) = delete;

    // Returns at once. A scan that is running is cancelled and this folder is scanned instead.
    void startScan(const juce::File& folder) {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            pending_ = folder;
            cancel_ = true;
            progress_ = {};
            progress_.status = Status::Scanning;
        }
        wake_.notify_all();
    }

    // Returns at once. The list stays as it is: after a change of folder that is what the cache knew of the new one.
    void cancelScan() {
        const std::lock_guard<std::mutex> lock(mutex_);
        cancel_ = true;
        if (pending_) {
            pending_.reset();
            if (!busy_) progress_.status = Status::Cancelled;
        }
        idle_.notify_all();
    }

    bool waitUntilIdle(int timeoutMs) {
        std::unique_lock<std::mutex> lock(mutex_);
        return idle_.wait_for(lock, std::chrono::milliseconds(timeoutMs), [this] { return !busy_ && !pending_; });
    }

    Progress progress() const {
        const std::lock_guard<std::mutex> lock(mutex_);
        return progress_;
    }

    // Changes when query() may give another answer: an editor polls it from its timer.
    std::uint64_t revision() const noexcept { return revision_.load(); }

    // Checks on disk whether favourite and recent files still exist.
    std::vector<Entry> query(const Query& q) const {
        std::shared_ptr<const Items> items;
        std::vector<Saved> favorites, recent;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            items = items_;
            favorites = favorites_;
            recent = recent_;
        }
        std::set<juce::String> starred;
        for (const auto& s : favorites) starred.insert(s.path);

        std::vector<Item> list;
        if (q.view == View::Local) {
            list.reserve(items->size());
            for (const auto& item : *items) list.push_back(item);
        } else {
            std::map<juce::String, const Item*> scanned;
            for (const auto& item : *items) scanned[item.entry.file.getFullPathName()] = &item;
            for (const auto& saved : q.view == View::Favorites ? favorites : recent) {
                const auto found = scanned.find(saved.path);
                Item item = found != scanned.end() ? *found->second : fromSaved(saved);
                item.entry.missing = !item.entry.file.existsAsFile();
                list.push_back(std::move(item));
            }
        }

        juce::StringArray words;
        words.addTokens(fold(q.text), " \t", {});
        words.removeEmptyStrings();
        const auto tone = fold(q.toneType);
        std::vector<Item> matched;
        for (auto& item : list) {
            const auto& e = item.entry;
            if (e.error.isNotEmpty()
                && (!q.includeDamaged || q.kinds != kAnyKind || q.architecture.isNotEmpty() || tone.isNotEmpty()))
                continue;
            if (q.kinds != kAnyKind && (q.kinds & bit(e.kind)) == 0) continue;
            if (q.architecture.isNotEmpty() && e.architecture != q.architecture) continue;
            if (tone.isNotEmpty() && fold(e.toneType) != tone) continue;
            if (!std::all_of(words.begin(), words.end(), [&](const juce::String& w) { return item.searchKey.contains(w); }))
                continue;
            item.entry.favorite = starred.count(e.file.getFullPathName()) != 0;
            matched.push_back(std::move(item));
        }

        if (q.view != View::Recent) {
            std::stable_sort(matched.begin(), matched.end(), [&](const Item& a, const Item& b) {
                if (q.sort == Sort::Newest && a.entry.modified != b.entry.modified)
                    return a.entry.modified > b.entry.modified;
                if (q.sort == Sort::Author) {
                    const int byAuthor = a.authorKey.compareNatural(b.authorKey);
                    if (byAuthor != 0) return byAuthor < 0;
                }
                const int byName = a.nameKey.compareNatural(b.nameKey);
                return byName != 0 ? byName < 0 : a.entry.file.getFullPathName() < b.entry.file.getFullPathName();
            });
        }
        std::vector<Entry> result;
        result.reserve(matched.size());
        for (auto& item : matched) result.push_back(std::move(item.entry));
        return result;
    }

    // What the scanned folder offers for the filter menus.
    struct Facets { juce::StringArray architectures, toneTypes; };
    Facets facets() const {
        std::shared_ptr<const Items> items;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            items = items_;
        }
        Facets f;
        for (const auto& item : *items) {
            if (item.entry.architecture.isNotEmpty()) f.architectures.addIfNotAlreadyThere(item.entry.architecture);
            if (item.entry.toneType.isNotEmpty()) f.toneTypes.addIfNotAlreadyThere(item.entry.toneType, true);
        }
        f.architectures.sortNatural();
        f.toneTypes.sortNatural();
        return f;
    }

    // Favourites and recent. Both are written to disk at once; false: could not be written. Call them from one thread
    // (the message thread). The file is read again first, so another plugin instance in the same host loses nothing.
    bool setFavorite(const juce::File& file, bool favorite) {
        return changeUserData([&](std::vector<Saved>& favorites, std::vector<Saved>&, const Saved& saved) {
            const auto at = findPath(favorites, saved.path);
            if (!favorite && at != favorites.end()) favorites.erase(at);
            if (favorite && at == favorites.end()) favorites.push_back(saved);
        }, file);
    }

    // To be called after a model was loaded successfully, from the list or from anywhere else (drag and drop).
    bool markRecent(const juce::File& file) {
        return changeUserData([&](std::vector<Saved>&, std::vector<Saved>& recent, const Saved& saved) {
            const auto at = findPath(recent, saved.path);
            if (at != recent.end()) recent.erase(at);
            recent.insert(recent.begin(), saved);
            if (static_cast<int>(recent.size()) > options_.maxRecent)
                recent.resize(static_cast<size_t>(std::max(0, options_.maxRecent)));
        }, file);
    }

    bool isFavorite(const juce::File& file) const {
        const std::lock_guard<std::mutex> lock(mutex_);
        return std::any_of(favorites_.begin(), favorites_.end(),
                           [&](const Saved& s) { return s.path == file.getFullPathName(); });
    }

    // One file, read on the calling thread (for a dropped file). Never throws for a bad file: see Entry::error.
    static Entry readMetadata(const juce::File& file) { return readMetadata(file, Options{}.maxFileBytes, nullptr).entry; }

    // Lower case (Latin, Greek, Cyrillic), "ё" as "е", and "й" / "ё" written as two characters (macOS file names) as one.
    static juce::String fold(const juce::String& text) {
        std::u32string out;
        for (auto p = text.getCharPointer(); !p.isEmpty();) {
            auto c = static_cast<char32_t>(p.getAndAdvance());
            if (c >= 0x0410 && c <= 0x042F) c += 0x20;
            else if (c >= 0x0400 && c <= 0x040F) c += 0x50;
            else c = static_cast<char32_t>(juce::CharacterFunctions::toLowerCase(static_cast<juce::juce_wchar>(c)));
            if (c == 0x0306 && !out.empty() && out.back() == 0x0438) { out.back() = 0x0439; continue; }
            if (c == 0x0308 && !out.empty() && out.back() == 0x0435) continue;
            if (c == 0x0451) c = 0x0435;
            out.push_back(c);
        }
        return juce::String(juce::CharPointer_UTF32(reinterpret_cast<const juce::CharPointer_UTF32::CharType*>(out.c_str())));
    }

private:
    static constexpr int kFormat = 1;    // of both files; a cache of another format is read again from the models
    static constexpr int kMaxDepth = 64; // NamAmpEngine walks the document recursively
    static constexpr int kMaxText = 512; // characters kept of one metadata field
    static constexpr juce::int64 kMaxDataBytes = 64 * 1024 * 1024;

    struct Item {
        Entry entry;
        juce::String searchKey, nameKey, authorKey;
    };
    using Items = std::vector<Item>;
    struct Saved { juce::String path, name, author, gearType, architecture; };
    struct Read { Entry entry; bool cacheable = true; bool vanished = false; };

    static Item makeItem(Entry e) {
        Item item;
        item.nameKey = fold(e.name);
        item.authorKey = fold(e.author);
        item.searchKey = fold(juce::StringArray{e.name, e.author, e.gearMake, e.gearModel, e.toneType,
                                                e.file.getFileName(), e.folder}.joinIntoString("\n"));
        item.entry = std::move(e);
        return item;
    }

    static Kind kindFromGear(const juce::String& gear) {
        const auto g = gear.trim().toLowerCase();
        if (g.isEmpty()) return Kind::Unknown;
        if (g == "pedal") return Kind::Pedal;
        if (g == "amp-cab" || g == "amp_cab") return Kind::AmpCab;
        if (g == "cab" || g == "ir") return Kind::Cab;
        return Kind::Amp;
    }

    static std::filesystem::path nativePath(const juce::File& f) {
#if JUCE_WINDOWS
        return std::filesystem::path(f.getFullPathName().toWideCharPointer());
#else
        return std::filesystem::path(f.getFullPathName().toStdString());
#endif
    }

    // Reads the document as a stream of events: the weights are checked for syntax and not kept.
    struct Sax : nlohmann::json_sax<nlohmann::json> {
        std::map<std::string, std::string> text;
        std::map<std::string, double> number;
        bool rootIsObject = false, hasConfig = false, hasWeights = false, tooDeep = false, cancelled = false;
        const std::atomic<bool>* cancel = nullptr;
        int depth = 0;
        unsigned events = 0;
        std::string rootKey, metaKey;

        bool alive() {
            if (cancel != nullptr && (++events & 1023u) == 0 && cancel->load()) cancelled = true;
            return !cancelled;
        }
        std::string field() const { // only the fields the library shows: a file cannot make the maps grow
            if (depth == 1 && (rootKey == "architecture" || rootKey == "sample_rate")) return rootKey;
            if (depth == 2 && rootKey == "metadata")
                for (const char* wanted : {"name", "modeled_by", "gear_type", "gear_make", "gear_model", "tone_type", "loudness"})
                    if (metaKey == wanted) return "metadata." + metaKey;
            return {};
        }
        bool value(double v) {
            const auto f = field();
            if (!f.empty() && std::isfinite(v)) number[f] = v;
            return alive();
        }
        bool null() override { return alive(); }
        bool boolean(bool) override { return alive(); }
        bool number_integer(number_integer_t v) override { return value(static_cast<double>(v)); }
        bool number_unsigned(number_unsigned_t v) override { return value(static_cast<double>(v)); }
        bool number_float(number_float_t v, const string_t&) override { return value(v); }
        bool string(string_t& v) override {
            const auto f = field();
            if (!f.empty()) text[f] = v.substr(0, static_cast<size_t>(kMaxText) * 4);
            return alive();
        }
        bool binary(binary_t&) override { return false; }
        bool open(bool isObject) {
            if (depth == 0) rootIsObject = isObject;
            if (depth == 1 && rootKey == "config") hasConfig = isObject;
            if (depth == 1 && rootKey == "weights") hasWeights = !isObject;
            if (++depth > kMaxDepth) tooDeep = true;
            return !tooDeep && alive();
        }
        bool start_object(std::size_t) override { return open(true); }
        bool start_array(std::size_t) override { return open(false); }
        bool end_object() override { --depth; return true; }
        bool end_array() override { --depth; return true; }
        bool key(string_t& k) override {
            if (depth == 1) rootKey = k.substr(0, 64);
            if (depth == 2) metaKey = k.substr(0, 64);
            return alive();
        }
        bool parse_error(std::size_t, const std::string&, const nlohmann::detail::exception&) override { return false; }
    };

    static juce::String utf8(const std::string& s) {
        // nlohmann has checked the encoding; a cut in the middle of a character (long field) is dropped here.
        auto n = s.size();
        while (n > 0 && !juce::CharPointer_UTF8::isValidString(s.data(), static_cast<int>(n))) --n;
        return juce::String::fromUTF8(s.data(), static_cast<int>(n)).substring(0, kMaxText).trim();
    }

    static bool readWhole(const juce::File& file, juce::int64 limit, const std::atomic<bool>* cancel,
                          std::string& out, bool& tooBig) {
        juce::FileInputStream in(file);
        if (in.failedToOpen()) return false;
        std::vector<char> chunk(1 << 18);
        for (;;) {
            if (cancel != nullptr && cancel->load()) return false;
            const auto n = in.read(chunk.data(), static_cast<int>(chunk.size()));
            if (n <= 0) return in.getStatus().wasOk();
            out.append(chunk.data(), static_cast<size_t>(n));
            if (static_cast<juce::int64>(out.size()) > limit) { tooBig = true; return false; }
        }
    }

    static Read readMetadata(const juce::File& file, juce::int64 maxBytes, const std::atomic<bool>* cancel) {
        Read r;
        auto& e = r.entry;
        e.file = file;
        e.name = file.getFileNameWithoutExtension();
        std::error_code ec;
        const bool regular = std::filesystem::is_regular_file(nativePath(file), ec);
        if (!regular) { // gone, or a pipe or device, which could block the read for ever
            r.vanished = true;
            e.missing = true;
            e.error = "The file is not there";
            return r;
        }
        e.size = file.getSize();
        e.modified = file.getLastModificationTime().toMilliseconds();
        const auto tooLarge = [&] { e.error = "The file is too large for a .nam model"; return r; };
        if (e.size > maxBytes) return tooLarge();
        try {
            std::string bytes;
            bool tooBig = false;
            if (!readWhole(file, maxBytes, cancel, bytes, tooBig)) {
                if (tooBig) return tooLarge();
                r.cacheable = false; // may be readable next time without a new date
                r.vanished = !file.existsAsFile();
                e.error = "The file cannot be read";
                return r;
            }
            Sax sax;
            sax.cancel = cancel;
            const bool parsed = nlohmann::json::sax_parse(bytes, &sax);
            if (sax.cancelled) { r.cacheable = false; return r; }
            if (sax.tooDeep) { e.error = "The model file is damaged: nested too deeply"; return r; }
            if (!parsed) { e.error = "The model file is damaged: not valid JSON"; return r; }
            const auto get = [&sax](const char* key) {
                const auto found = sax.text.find(key);
                return found == sax.text.end() ? juce::String() : utf8(found->second);
            };
            e.architecture = get("architecture");
            if (!sax.rootIsObject || e.architecture.isEmpty() || !sax.hasConfig || !sax.hasWeights) {
                e.error = "Not a NAM model: architecture, config or weights are missing";
                return r;
            }
            if (const auto name = get("metadata.name"); name.isNotEmpty()) e.name = name;
            e.author = get("metadata.modeled_by");
            e.gearType = get("metadata.gear_type");
            e.gearMake = get("metadata.gear_make");
            e.gearModel = get("metadata.gear_model");
            e.toneType = get("metadata.tone_type");
            e.kind = kindFromGear(e.gearType);
            if (const auto rate = sax.number.find("sample_rate"); rate != sax.number.end() && rate->second > 0.0)
                e.sampleRate = rate->second;
            if (const auto loud = sax.number.find("metadata.loudness"); loud != sax.number.end())
                e.loudnessDb = loud->second;
        } catch (const std::exception&) {
            r.cacheable = false;
            e.error = "The file cannot be read";
        }
        return r;
    }

    // --- files of the library --------------------------------------------------------------------------------

    // nullopt: no file. A discarded value: a file that cannot be understood.
    static std::optional<nlohmann::json> readData(const juce::File& file) {
        if (!file.existsAsFile()) return std::nullopt;
        std::string bytes;
        bool tooBig = false;
        nlohmann::json result(nlohmann::json::value_t::discarded);
        try {
            if (readWhole(file, kMaxDataBytes, nullptr, bytes, tooBig)) {
                bool deep = false; // both files are three levels deep
                auto parsed = nlohmann::json::parse(bytes, [&deep](int depth, nlohmann::json::parse_event_t, nlohmann::json&) {
                    deep = deep || depth > 4;
                    return depth <= 4;
                }, false);
                if (!deep && parsed.is_object() && parsed.contains("format") && parsed["format"] == kFormat)
                    result = std::move(parsed);
            }
        } catch (const std::exception&) {}
        return result;
    }

    static bool writeData(const juce::File& file, const nlohmann::json& data) {
        if (file.getParentDirectory().createDirectory().failed()) return false;
        const auto text = data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        const juce::TemporaryFile temp(file); // never a half-written file
        return temp.getFile().replaceWithData(text.data(), text.size()) && temp.overwriteTargetFileWithTemporary();
    }

    static juce::String str(const nlohmann::json& o, const char* key) {
        const auto found = o.find(key);
        return found != o.end() && found->is_string() ? utf8(found->get_ref<const std::string&>()) : juce::String();
    }
    static juce::String pathOf(const nlohmann::json& o, const char* key) { // not cut and not trimmed
        const auto found = o.find(key);
        if (found == o.end() || !found->is_string()) return {};
        const auto& s = found->get_ref<const std::string&>();
        return juce::String::fromUTF8(s.data(), static_cast<int>(s.size()));
    }
    static double num(const nlohmann::json& o, const char* key) {
        const auto found = o.find(key);
        return found != o.end() && found->is_number() ? found->get<double>() : 0.0;
    }

    // --- favourites and recent -------------------------------------------------------------------------------

    static std::vector<Saved>::iterator findPath(std::vector<Saved>& list, const juce::String& path) {
        return std::find_if(list.begin(), list.end(), [&](const Saved& s) { return s.path == path; });
    }

    static Item fromSaved(const Saved& s) {
        Entry e;
        e.file = juce::File(s.path);
        e.name = s.name.isNotEmpty() ? s.name : e.file.getFileNameWithoutExtension();
        e.author = s.author;
        e.gearType = s.gearType;
        e.kind = kindFromGear(s.gearType);
        e.architecture = s.architecture;
        return makeItem(std::move(e));
    }

    static std::vector<Saved> savedList(const nlohmann::json& data, const char* key) {
        std::vector<Saved> list;
        const auto found = data.find(key);
        if (found == data.end() || !found->is_array()) return list;
        for (const auto& o : *found) {
            if (!o.is_object()) continue;
            Saved s{pathOf(o, "path"), str(o, "name"), str(o, "author"), str(o, "gear"), str(o, "arch")};
            if (juce::File::isAbsolutePath(s.path) && findPath(list, s.path) == list.end()) list.push_back(std::move(s));
        }
        return list;
    }

    static nlohmann::json toJson(const std::vector<Saved>& list) {
        auto array = nlohmann::json::array();
        for (const auto& s : list)
            array.push_back({{"path", s.path.toStdString()}, {"name", s.name.toStdString()},
                             {"author", s.author.toStdString()}, {"gear", s.gearType.toStdString()},
                             {"arch", s.architecture.toStdString()}});
        return array;
    }

    static std::mutex& userFileMutex() {
        static std::mutex m;
        return m;
    }

    // Returns false for a file that is there but cannot be understood.
    bool reloadUserData() {
        const auto data = readData(userFile_);
        if (data && data->is_discarded()) return false;
        const std::lock_guard<std::mutex> lock(mutex_);
        favorites_ = data ? savedList(*data, "favorites") : std::vector<Saved>{};
        recent_ = data ? savedList(*data, "recent") : std::vector<Saved>{};
        return true;
    }

    template <typename Change>
    bool changeUserData(Change change, const juce::File& file) {
        const auto e = readMetadata(file);
        const Saved saved{file.getFullPathName(), e.name, e.author, e.gearType, e.architecture};
        const std::lock_guard<std::mutex> fileLock(userFileMutex());
        // A damaged file is put aside, never written over: the user may repair it.
        if (!reloadUserData() && !userFile_.moveFileTo(userFile_.getSiblingFile(userFile_.getFileName() + ".damaged")
                                                           .getNonexistentSibling()))
            return false;
        nlohmann::json data;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            change(favorites_, recent_, saved);
            data = {{"format", kFormat}, {"favorites", toJson(favorites_)}, {"recent", toJson(recent_)}};
        }
        ++revision_;
        return writeData(userFile_, data);
    }

    // --- scanner thread --------------------------------------------------------------------------------------

    using Cache = std::map<juce::String, Entry>; // by full path, of one folder

    void loadCache() {
        const auto data = readData(cacheFile_);
        if (!data || data->is_discarded()) return;
        const auto files = data->find("files");
        if (files == data->end() || !files->is_array()) return;
        cacheRoot_ = pathOf(*data, "root");
        for (const auto& o : *files) {
            if (!o.is_object()) continue;
            const auto path = pathOf(o, "path");
            if (!juce::File::isAbsolutePath(path)) continue;
            Entry e;
            e.file = juce::File(path);
            e.folder = pathOf(o, "folder");
            e.name = str(o, "name");
            e.author = str(o, "author");
            e.gearType = str(o, "gear");
            e.gearMake = str(o, "make");
            e.gearModel = str(o, "model");
            e.toneType = str(o, "tone");
            e.architecture = str(o, "arch");
            e.error = str(o, "error");
            e.kind = e.error.isEmpty() ? kindFromGear(e.gearType) : Kind::Unknown;
            const auto whole = [&o](const char* key) { // a number out of range would be undefined behaviour in the cast
                const double v = num(o, key);
                return std::abs(v) < 9.0e15 ? static_cast<juce::int64>(v) : juce::int64(0);
            };
            e.size = whole("size");
            e.modified = whole("modified");
            e.sampleRate = num(o, "rate");
            if (o.contains("loudness") && o["loudness"].is_number()) e.loudnessDb = num(o, "loudness");
            cache_[path] = std::move(e);
        }
    }

    void saveCache() {
        auto files = nlohmann::json::array();
        for (const auto& [path, e] : cache_) {
            nlohmann::json o{{"path", path.toStdString()}, {"folder", e.folder.toStdString()}, {"size", e.size},
                             {"modified", e.modified}, {"name", e.name.toStdString()},
                             {"author", e.author.toStdString()}, {"gear", e.gearType.toStdString()},
                             {"make", e.gearMake.toStdString()}, {"model", e.gearModel.toStdString()},
                             {"tone", e.toneType.toStdString()}, {"arch", e.architecture.toStdString()},
                             {"error", e.error.toStdString()}, {"rate", e.sampleRate}};
            if (e.loudnessDb) o["loudness"] = *e.loudnessDb;
            files.push_back(std::move(o));
        }
        writeData(cacheFile_, {{"format", kFormat}, {"root", cacheRoot_.toStdString()}, {"files", std::move(files)}});
    }

    void publish(Items items, const juce::String& root) {
        auto shared = std::make_shared<const Items>(std::move(items));
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            items_ = std::move(shared);
            shownRoot_ = root;
        }
        ++revision_;
    }

    Items cachedItems(bool missing) const {
        Items items;
        for (const auto& [path, e] : cache_) {
            auto copy = e;
            copy.missing = missing;
            items.push_back(makeItem(std::move(copy)));
        }
        return items;
    }

    // A newer request owns the progress: what an overtaken scan has to say is dropped.
    template <typename Change>
    void report(Change change) {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (!pending_) change(progress_);
    }

    Status scan(const juce::File& root) {
        const auto rootPath = root.getFullPathName();
        const bool sameRoot = cacheRoot_ == rootPath;
        const bool there = root.isDirectory();
        juce::String shown;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            shown = shownRoot_;
        }
        if (!there) { // an external disk that is not plugged in: the cache stays for its return
            publish(sameRoot ? cachedItems(true) : Items{}, rootPath);
            return Status::FolderMissing;
        }
        if (shown != rootPath) publish(sameRoot ? cachedItems(false) : Items{}, rootPath); // at once, before the walk

        Cache fresh;
        Items items;
        bool changed = !sameRoot;
        int found = 0;
        for (const auto& file : juce::RangedDirectoryIterator(root, true, "*",
                                                              juce::File::findFiles | juce::File::ignoreHiddenFiles,
                                                              juce::File::FollowSymlinks::noCycles)) {
            if (cancel_) break;
            const auto f = file.getFile();
            if (!f.hasFileExtension("nam")) continue;
            if (found >= options_.maxFiles) {
                report([](Progress& p) { p.truncated = true; });
                break;
            }
            if (options_.beforeFile) options_.beforeFile(f);
            if (cancel_) break;
            const auto path = f.getFullPathName();
            const auto old = sameRoot ? cache_.find(path) : cache_.end();
            Entry e;
            std::error_code ec;
            if (old != cache_.end() && std::filesystem::is_regular_file(nativePath(f), ec) && old->second.size == f.getSize()
                && old->second.modified == f.getLastModificationTime().toMilliseconds()) {
                e = old->second;
                ++found;
                report([](Progress& p) { ++p.found; ++p.fromCache; });
                fresh[path] = e;
            } else {
                auto r = readMetadata(f, options_.maxFileBytes, &cancel_);
                if (cancel_) break;
                if (r.vanished) continue; // deleted since the walk saw it
                e = std::move(r.entry);
                e.folder = f.getParentDirectory() == root
                               ? juce::String()
                               : f.getParentDirectory().getRelativePathFrom(root).replaceCharacter('\\', '/');
                ++found;
                report([](Progress& p) { ++p.found; ++p.read; });
                changed = true;
                if (r.cacheable) fresh[path] = e;
            }
            items.push_back(makeItem(std::move(e)));
        }

        const bool cancelled = cancel_;
        if (!cancelled && root.isDirectory()) {
            changed = changed || fresh.size() != cache_.size();
            cache_ = std::move(fresh);
            cacheRoot_ = rootPath;
            if (changed) saveCache();
            publish(std::move(items), rootPath);
            return Status::Done;
        }
        // Keep what was read, so the next scan does not read it again. The list on screen stays.
        if (!sameRoot) cache_.clear();
        for (auto& [path, e] : fresh) cache_[path] = std::move(e);
        cacheRoot_ = rootPath;
        if (root.isDirectory()) {
            if (changed && !quit_) saveCache();
            return Status::Cancelled;
        }
        publish(cachedItems(true), rootPath);
        return Status::FolderMissing;
    }

    void run() {
        try { loadCache(); } catch (...) { cache_.clear(); cacheRoot_.clear(); }
        std::unique_lock<std::mutex> lock(mutex_);
        for (;;) {
            wake_.wait(lock, [this] { return quit_ || pending_; });
            if (quit_) return;
            const auto root = *pending_;
            pending_.reset();
            cancel_ = false;
            busy_ = true;
            lock.unlock();
            auto status = Status::Failed;
            try {
                {
                    const std::lock_guard<std::mutex> fileLock(userFileMutex());
                    reloadUserData();
                }
                status = scan(root);
            } catch (...) {}
            lock.lock();
            busy_ = false;
            if (!pending_) progress_.status = status;
            ++revision_;
            idle_.notify_all();
        }
    }

    const Options options_;
    const juce::File cacheFile_, userFile_;

    mutable std::mutex mutex_; // guards everything down to the scanner's own data
    std::condition_variable wake_, idle_;
    std::optional<juce::File> pending_;
    bool busy_ = false;
    Progress progress_;
    std::shared_ptr<const Items> items_ = std::make_shared<const Items>();
    juce::String shownRoot_;
    std::vector<Saved> favorites_, recent_;

    std::atomic<bool> cancel_{false}, quit_{false};
    std::atomic<std::uint64_t> revision_{0};

    Cache cache_; // scanner thread only
    juce::String cacheRoot_;

    std::thread worker_; // last: starts when everything above exists
};

} // namespace buzzrig
