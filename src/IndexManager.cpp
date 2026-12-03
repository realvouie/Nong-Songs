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

std::vector<std::string> indexUrls() {
    std::vector<std::string> out;
    std::string raw = Mod::get()->getSettingValue<std::string>("index-urls");
    std::stringstream ss(raw);
    std::string item;
    while (std::getline(ss, item, ',')) {
        auto start = item.find_first_not_of(" \t\r\n");
        auto end = item.find_last_not_of(" \t\r\n");
        if (start == std::string::npos) continue;
        out.push_back(item.substr(start, end - start + 1));
    }
    return out;
}

std::string catalogUrl() {
    std::string url = Mod::get()->getSettingValue<std::string>("catalog-url");
    auto start = url.find_first_not_of(" \t\r\n");
    auto end = url.find_last_not_of(" \t\r\n");
    return start == std::string::npos ? "" : url.substr(start, end - start + 1);
}

std::string cacheNameFor(std::string const& url) {
    return fmt::format("index-{:x}.json", std::hash<std::string>{}(url));
}

void parseIndex(std::string const& body, IndexMap& out, std::vector<CatalogEntry>* catalog) {
    auto parsed = matjson::parse(body);
    if (!parsed) {
        log::warn("Failed to parse song index: {}", parsed.unwrapErr());
        return;
    }
    auto json = std::move(parsed).unwrap();
    std::string indexName = json["name"].asString().unwrapOr("Index");
    if (!json.contains("nongs") || !json["nongs"]["hosted"].isObject()) return;

    for (auto const& entry : json["nongs"]["hosted"]) {
        IndexSong song;
        song.name = entry["name"].asString().unwrapOr("Unknown");
        song.artist = entry["artist"].asString().unwrapOr("Unknown");
        song.url = entry["url"].asString().unwrapOr("");
        song.startOffset = static_cast<int>(entry["startOffset"].asInt().unwrapOr(0));
        song.indexName = indexName;
        if (song.url.empty() || !entry["songs"].isArray()) continue;

        CatalogEntry item;
        item.song = song;
        for (auto const& id : entry["songs"]) {
            auto res = id.asInt();
            if (!res) continue;
            int songID = static_cast<int>(res.unwrap());
            out[songID].push_back(song);
            item.songIDs.push_back(songID);
        }
        if (catalog && !item.songIDs.empty()) catalog->push_back(std::move(item));
    }
}

struct FetchResult {
    IndexMap songs;
    std::vector<CatalogEntry> catalog;
    bool catalogLoaded = false;
    std::string error;
};

arc::Future<FetchResult> fetchAll(
    std::vector<std::string> urls, std::string catalogSource, asp::fs::Path cacheDir, int timeout
) {
    FetchResult result;
    (void)asp::fs::createDirAll(cacheDir);

    for (auto const& url : urls) {
        auto cachePath = cacheDir / cacheNameFor(url);
        std::string body;

        auto response = co_await web::WebRequest()
            .timeout(asp::time::Duration::fromSecs(timeout))
            .get(url);

        if (response.ok()) {
            if (auto str = response.string()) {
                body = std::move(str).unwrap();
                (void)asp::fs::write(cachePath, std::string_view(body));
            }
        }

        if (body.empty()) {
            // Offline or blocked: fall back to the last copy we downloaded.
            if (auto cached = asp::fs::readToString(cachePath)) {
                body = std::move(cached).unwrap();
                log::info("Using cached song index for {}", url);
            } else {
                result.error = fmt::format("Could not download the song index (HTTP {})", response.code());
                continue;
            }
        }

        bool isCatalog = !catalogSource.empty() && url == catalogSource;
        parseIndex(body, result.songs, isCatalog ? &result.catalog : nullptr);
        if (isCatalog) result.catalogLoaded = true;
    }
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

    int timeout = static_cast<int>(Mod::get()->getSettingValue<int64_t>("request-timeout"));
    // The catalog index is always fetched, even if someone removed it from the search list.
    auto urls = indexUrls();
    auto catalog = catalogUrl();
    if (!catalog.empty() && std::ranges::find(urls, catalog) == urls.end()) urls.push_back(catalog);

    runAsync<FetchResult>(
        fetchAll(std::move(urls), catalog, Mod::get()->getSaveDir() / "index-cache", std::max(timeout, 10)),
        [](FetchResult result) {
            auto& self = IndexManager::get();
            self.m_songs = std::move(result.songs);
            self.m_catalog = std::move(result.catalog);
            self.m_catalogLoaded = result.catalogLoaded;
            self.m_lastError = std::move(result.error);
            self.m_loaded = !self.m_songs.empty();
            self.m_loading = false;
            log::info("Song indexes loaded: {} song IDs", self.m_songs.size());

            auto waiting = std::move(self.m_waiting);
            self.m_waiting.clear();
            for (auto& cb : waiting) cb();
        }
    );
}

void IndexManager::reload(std::function<void()> done) {
    if (m_loading) {
        if (done) m_waiting.push_back(std::move(done));
        return;
    }
    m_loaded = false;
    this->load(std::move(done));
}

}  // namespace nong
