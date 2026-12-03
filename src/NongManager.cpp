#include "NongManager.hpp"

#include <asp/fs/fs.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <random>

using namespace geode::prelude;

namespace nong {

std::string makeId() {
    static std::mt19937_64 rng(
        static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count())
    );
    static constexpr char chars[] = "abcdefghijklmnopqrstuvwxyz0123456789";
    std::uniform_int_distribution<size_t> dist(0, sizeof(chars) - 2);
    std::string out;
    out.reserve(12);
    for (int i = 0; i < 12; i++) out += chars[dist(rng)];
    return out;
}

std::optional<int> parseInt(std::string_view str) {
    int value = 0;
    auto const* end = str.data() + str.size();
    auto [ptr, ec] = std::from_chars(str.data(), end, value);
    if (ec != std::errc() || ptr != end || str.empty()) return std::nullopt;
    return value;
}

Nong const* SongData::findNong(std::string const& id) const {
    for (auto const& n : nongs) {
        if (n.id == id) return &n;
    }
    return nullptr;
}

NongManager& NongManager::get() {
    static NongManager instance;
    if (!instance.m_loaded) instance.load();
    return instance;
}

std::vector<std::string> const& NongManager::supportedExtensions() {
    // Formats FMOD can decode on every platform GD runs on, iPhone included.
    static std::vector<std::string> exts = {"mp3", "ogg", "wav", "m4a", "aac", "flac", "aiff", "aif"};
    return exts;
}

bool NongManager::isSupportedExtension(std::string ext) {
    if (!ext.empty() && ext.front() == '.') ext.erase(0, 1);
    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return std::tolower(c); });
    auto const& exts = supportedExtensions();
    return std::ranges::find(exts, ext) != exts.end();
}

asp::fs::Path NongManager::rootDir() const { return Mod::get()->getSaveDir(); }

asp::fs::Path NongManager::dirFor(int key) const {
    return this->rootDir() / "songs" / fmt::to_string(key);
}

asp::fs::Path NongManager::pathFor(int key, Nong const& nong) const {
    return this->dirFor(key) / nong.file;
}

asp::fs::Path NongManager::pendingDir() const { return this->rootDir() / "pending"; }

void NongManager::load() {
    m_loaded = true;
    m_songs.clear();

    auto path = this->rootDir() / "nongs.json";
    if (!asp::fs::exists(path)) return;

    auto text = asp::fs::readToString(path);
    if (!text) {
        log::error("Failed to read nongs.json: {}", text.unwrapErr().message());
        return;
    }
    auto res = matjson::parse(text.unwrap());
    if (!res) {
        log::error("Failed to parse nongs.json: {}", res.unwrapErr());
        return;
    }
    auto json = std::move(res).unwrap();
    if (!json.contains("songs") || !json["songs"].isObject()) return;

    for (auto const& entry : json["songs"]) {
        auto keyStr = entry.getKey();
        if (!keyStr) continue;
        auto keyRes = parseInt(*keyStr);
        if (!keyRes) continue;

        SongData data;
        data.key = *keyRes;
        data.active = entry["active"].asString().unwrapOr("");
        data.defaultName = entry["defaultName"].asString().unwrapOr("");
        data.defaultArtist = entry["defaultArtist"].asString().unwrapOr("");

        if (entry.contains("nongs") && entry["nongs"].isArray()) {
            for (auto const& n : entry["nongs"]) {
                Nong nong;
                nong.id = n["id"].asString().unwrapOr("");
                nong.name = n["name"].asString().unwrapOr("Unknown");
                nong.artist = n["artist"].asString().unwrapOr("Unknown");
                nong.file = n["file"].asString().unwrapOr("");
                nong.startOffset = static_cast<int>(n["startOffset"].asInt().unwrapOr(0));
                nong.source = n["source"].asString().unwrapOr("local");
                nong.url = n["url"].asString().unwrapOr("");
                if (nong.id.empty() || nong.file.empty()) continue;
                data.nongs.push_back(std::move(nong));
            }
        }
        if (!data.active.empty() && !data.findNong(data.active)) data.active.clear();
        m_songs[data.key] = std::move(data);
    }
    log::info("Loaded NONG data for {} song IDs", m_songs.size());
}

void NongManager::save() {
    auto songs = matjson::Value::object();
    for (auto const& [key, data] : m_songs) {
        if (data.nongs.empty() && data.defaultName.empty()) continue;
        auto arr = matjson::Value::array();
        for (auto const& n : data.nongs) {
            arr.push(matjson::makeObject({
                {"id", n.id},
                {"name", n.name},
                {"artist", n.artist},
                {"file", n.file},
                {"startOffset", n.startOffset},
                {"source", n.source},
                {"url", n.url},
            }));
        }
        songs.set(fmt::to_string(key), matjson::makeObject({
            {"active", data.active},
            {"defaultName", data.defaultName},
            {"defaultArtist", data.defaultArtist},
            {"nongs", arr},
        }));
    }
    auto root = matjson::makeObject({{"version", 1}, {"songs", songs}});

    (void)asp::fs::createDirAll(this->rootDir());
    // Write to a temp file first so a crash mid-save can't wipe the song list.
    auto path = this->rootDir() / "nongs.json";
    auto tmp = this->rootDir() / "nongs.json.tmp";
    std::string data = root.dump();
    if (asp::fs::write(tmp, std::string_view(data)) && asp::fs::rename(tmp, path)) return;
    (void)asp::fs::removeFile(tmp);
    if (auto res = asp::fs::write(path, std::string_view(data)); !res) {
        log::error("Failed to save nongs.json: {}", res.unwrapErr().message());
    }
}

SongData* NongManager::find(int key) {
    auto it = m_songs.find(key);
    return it == m_songs.end() ? nullptr : &it->second;
}

SongData& NongManager::getOrCreate(int key) {
    auto& data = m_songs[key];
    data.key = key;
    return data;
}

Nong const* NongManager::activeNong(int key) {
    auto* data = this->find(key);
    if (!data || data->active.empty()) return nullptr;
    auto const* nong = data->findNong(data->active);
    if (!nong) return nullptr;
    if (!asp::fs::exists(this->pathFor(key, *nong))) return nullptr;
    return nong;
}

std::optional<std::string> NongManager::activePath(int key) {
    if (auto const* nong = this->activeNong(key)) {
        return this->pathFor(key, *nong).string();
    }
    return std::nullopt;
}

Result<Nong> NongManager::addFile(
    int key, asp::fs::PathView source, bool moveFile, std::string name, std::string artist,
    int startOffset, std::string sourceType, std::string url, bool makeActive
) {
    std::string ext = std::string(asp::fs::Path(source).extension().value_or("mp3"));
    if (!ext.empty() && ext.front() == '.') ext.erase(0, 1);
    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return std::tolower(c); });
    if (ext.empty()) ext = "mp3";

    Nong nong;
    nong.id = makeId();
    nong.name = name.empty() ? "Unknown" : std::move(name);
    nong.artist = artist.empty() ? "Unknown" : std::move(artist);
    nong.file = nong.id + "." + ext;
    nong.startOffset = startOffset;
    nong.source = std::move(sourceType);
    nong.url = std::move(url);

    auto dir = this->dirFor(key);
    if (auto r = asp::fs::createDirAll(dir); !r) {
        return Err(fmt::format("Could not create song folder: {}", r.unwrapErr().message()));
    }
    auto dest = this->pathFor(key, nong);

    if (moveFile) {
        // rename fails across volumes, so fall back to copy + delete
        if (!asp::fs::rename(source, dest)) {
            if (auto r = asp::fs::copy(source, dest); !r) {
                return Err(fmt::format("Could not copy the song: {}", r.unwrapErr().message()));
            }
            (void)asp::fs::removeFile(source);
        }
    } else {
        if (auto r = asp::fs::copy(source, dest); !r) {
            return Err(fmt::format("Could not copy the song: {}", r.unwrapErr().message()));
        }
    }

    auto& data = this->getOrCreate(key);
    data.nongs.push_back(nong);
    if (makeActive) data.active = nong.id;
    this->save();
    return Ok(nong);
}

bool NongManager::hasNongFromUrl(int key, std::string const& url) {
    auto* data = this->find(key);
    if (!data || url.empty()) return false;
    return std::ranges::any_of(data->nongs, [&](Nong const& n) { return n.url == url; });
}

void NongManager::setActive(int key, std::string const& id) {
    auto& data = this->getOrCreate(key);
    data.active = (id.empty() || !data.findNong(id)) ? "" : id;
    this->save();
}

void NongManager::remove(int key, std::string const& id) {
    auto* data = this->find(key);
    if (!data) return;
    auto it = std::ranges::find_if(data->nongs, [&](Nong const& n) { return n.id == id; });
    if (it == data->nongs.end()) return;
    (void)asp::fs::removeFile(this->pathFor(key, *it));
    data->nongs.erase(it);
    if (data->active == id) data->active.clear();
    this->save();
}

void NongManager::captureDefaults(int key, std::string const& name, std::string const& artist) {
    auto& data = this->getOrCreate(key);
    if (data.defaultName.empty() && !name.empty()) {
        data.defaultName = name;
        data.defaultArtist = artist;
        this->save();
    }
}

}  // namespace nong
