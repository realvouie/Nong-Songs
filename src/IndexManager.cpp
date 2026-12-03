#include "IndexManager.hpp"

#include <Geode/utils/web.hpp>
#include <arc/future/Future.hpp>
#include <asp/fs/fs.hpp>
#include <asp/time/Duration.hpp>

#include <algorithm>
#include <sstream>

#include "Async.hpp"

using namespace geode::prelude;

namespace nong {

namespace {

std::string trim(std::string const& s) {
    auto start = s.find_first_not_of(" \t\r\n");
    auto end = s.find_last_not_of(" \t\r\n");
    return start == std::string::npos ? "" : s.substr(start, end - start + 1);
}

// Older versions pointed at a "Nong-Songs-Library" repo that never existed; the songs live
// in the Nong-Songs repo. Rewriting old links keeps saved settings and old index files working.
std::string fixLibraryUrl(std::string url) {
    static constexpr std::string_view OLD = "realvouie/Nong-Songs-Library/";
    if (auto pos = url.find(OLD); pos != std::string::npos) url.replace(pos, OLD.size(), "realvouie/Nong-Songs/");
    return url;
}

// Library first, then the extra indexes from the settings (duplicates removed).
std::vector<std::string> searchUrls() {
    std::vector<std::string> out = {LIBRARY_INDEX_URL};
    std::stringstream ss(Mod::get()->getSettingValue<std::string>("index-urls"));
    std::string item;
    while (std::getline(ss, item, ',')) {
        auto url = fixLibraryUrl(trim(item));
        if (!url.empty() && std::ranges::find(out, url) == out.end()) out.push_back(url);
    }
    return out;
}

std::string cacheNameFor(std::string const& url) {
    return fmt::format("index-{:x}.json", std::hash<std::string>{}(url));
}

asp::fs::Path cacheDir() { return Mod::get()->getSaveDir() / "index-cache"; }

int timeoutSecs() {
    return std::max(10, static_cast<int>(Mod::get()->getSettingValue<int64_t>("request-timeout")));
}

// Parses one index file. Fills `out` (song ID -> songs) and, if given, `catalog`.
bool parseIndex(std::string const& body, IndexMap* out, std::vector<CatalogEntry>* catalog) {
    auto parsed = matjson::parse(body);
    if (!parsed) {
        log::warn("Failed to parse song index: {}", parsed.unwrapErr());
        return false;
    }
    auto json = std::move(parsed).unwrap();
    std::string indexName = json["name"].asString().unwrapOr("Index");
    if (!json.contains("nongs") || !json["nongs"]["hosted"].isObject()) return true;  // valid, just empty

    for (auto const& entry : json["nongs"]["hosted"]) {
        IndexSong song;
        song.name = entry["name"].asString().unwrapOr("Unknown");
        song.artist = entry["artist"].asString().unwrapOr("Unknown");
        song.url = fixLibraryUrl(entry["url"].asString().unwrapOr(""));
        song.startOffset = static_cast<int>(entry["startOffset"].asInt().unwrapOr(0));
        song.indexName = indexName;
        if (song.url.empty() || !entry["songs"].isArray()) continue;

        CatalogEntry item;
        item.song = song;
        for (auto const& id : entry["songs"]) {
            auto res = id.asInt();
            if (!res) continue;
            int songID = static_cast<int>(res.unwrap());
            if (out) (*out)[songID].push_back(song);
            item.songIDs.push_back(songID);
        }
        if (catalog && !item.songIDs.empty()) catalog->push_back(std::move(item));
    }
    return true;
}

struct FetchedIndex {
    std::string body;
    bool fromCache = false;
    std::string error;
};

// Downloads one index; falls back to the last saved copy when offline.
arc::Future<FetchedIndex> fetchIndex(std::string url, asp::fs::Path dir, int timeout) {
    FetchedIndex result;
    (void)asp::fs::createDirAll(dir);
    auto cachePath = dir / cacheNameFor(url);

    auto response = co_await web::WebRequest()
        .timeout(asp::time::Duration::fromSecs(timeout))
        .header("Cache-Control", "no-cache")
        .get(url);

    if (response.ok()) {
        if (auto str = response.string()) {
            result.body = std::move(str).unwrap();
            (void)asp::fs::write(cachePath, std::string_view(result.body));
            co_return result;
        }
    }
    if (auto cached = asp::fs::readToString(cachePath)) {
        result.body = std::move(cached).unwrap();
        result.fromCache = true;
        log::info("Using cached song index for {}", url);
    } else {
        result.error = response.code() == 404
            ? "The song library wasn't found online."
            : fmt::format("Couldn't reach the song library (error {}).", response.code());
    }
    co_return result;
}

struct SearchResult {
    IndexMap songs;
    std::string error;
};

arc::Future<SearchResult> fetchAll(std::vector<std::string> urls, asp::fs::Path dir, int timeout) {
    SearchResult result;
    for (auto const& url : urls) {
        auto fetched = co_await fetchIndex(url, dir, timeout);
        if (fetched.body.empty()) {
            result.error = fetched.error;
            continue;
        }
        parseIndex(fetched.body, &result.songs, nullptr);
    }
    co_return result;
}

struct CatalogResult {
    std::vector<CatalogEntry> catalog;
    bool ok = false;
    bool fromCache = false;
    std::string error;
};

arc::Future<CatalogResult> fetchCatalog(asp::fs::Path dir, int timeout) {
    CatalogResult result;
    auto fetched = co_await fetchIndex(LIBRARY_INDEX_URL, dir, timeout);
    if (fetched.body.empty()) {
        result.error = fetched.error;
        co_return result;
    }
    result.ok = parseIndex(fetched.body, nullptr, &result.catalog);
    result.fromCache = fetched.fromCache;
    if (!result.ok) result.error = "The song library file is broken. Re-run Rebuild Index.bat and upload index.json.";
    co_return result;
}

}  // namespace

IndexManager& IndexManager::get() {
    static IndexManager instance;
    return instance;
}

std::vector<IndexSong> const* IndexManager::songsFor(int key) const {
    auto it = m_songs.find(key);
    return it == m_songs.end() ? nullptr : &it->second;
}

void IndexManager::load(std::function<void()> done) {
    if (m_loaded) {
        if (done) done();
        return;
    }
    if (done) m_waiting.push_back(std::move(done));
    if (m_loading) return;
    m_loading = true;

    runAsync<SearchResult>(fetchAll(searchUrls(), cacheDir(), timeoutSecs()), [](SearchResult result) {
        auto& self = IndexManager::get();
        self.m_songs = std::move(result.songs);
        self.m_lastError = std::move(result.error);
        self.m_loaded = !self.m_songs.empty();
        self.m_loading = false;
        log::info("Song indexes loaded: {} song IDs", self.m_songs.size());

        auto waiting = std::move(self.m_waiting);
        self.m_waiting.clear();
        for (auto& cb : waiting) cb();
    });
}

void IndexManager::reload(std::function<void()> done) {
    if (m_loading) {
        if (done) m_waiting.push_back(std::move(done));
        return;
    }
    m_loaded = false;
    this->load(std::move(done));
}

void IndexManager::loadCatalog(bool force, std::function<void()> done) {
    if (m_catalogLoaded && !force && !m_catalogFromCache) {
        if (done) done();
        return;
    }
    if (done) m_catalogWaiting.push_back(std::move(done));
    if (m_catalogLoading) return;
    m_catalogLoading = true;

    runAsync<CatalogResult>(fetchCatalog(cacheDir(), std::min(timeoutSecs(), 20)), [](CatalogResult result) {
        auto& self = IndexManager::get();
        if (result.ok) {
            self.m_catalog = std::move(result.catalog);
            self.m_catalogLoaded = true;
            self.m_catalogFromCache = result.fromCache;
        }
        self.m_catalogError = std::move(result.error);
        self.m_catalogLoading = false;
        log::info("Catalog loaded: {} songs (ok: {})", self.m_catalog.size(), result.ok);

        auto waiting = std::move(self.m_catalogWaiting);
        self.m_catalogWaiting.clear();
        for (auto& cb : waiting) cb();
    });
}

}  // namespace nong
