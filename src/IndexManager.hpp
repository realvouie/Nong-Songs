#pragma once

#include <Geode/Geode.hpp>

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace nong {

// Vouie's own song library (the Catalog). Built in, so an old saved setting can't break it.
inline constexpr char const* LIBRARY_INDEX_URL = "https://raw.githubusercontent.com/realvouie/Nong-Songs/main/index.json";

// A downloadable song listed in a song index (Vouie's library, Song File Hub...).
struct IndexSong {
    std::string name;
    std::string artist;
    std::string url;
    int startOffset = 0;
    std::string indexName;
};

using IndexMap = std::unordered_map<int, std::vector<IndexSong>>;

// One song in the catalog, with every song ID it is meant for.
struct CatalogEntry {
    IndexSong song;
    std::vector<int> songIDs;
};

class IndexManager {
public:
    static IndexManager& get();

    // ---- Search: every index (library + Song File Hub), loaded once per session
    bool isLoaded() const { return m_loaded; }
    bool isLoading() const { return m_loading; }
    std::vector<IndexSong> const* songsFor(int key) const;
    std::string const& lastError() const { return m_lastError; }
    void load(std::function<void()> done);
    void reload(std::function<void()> done);

    // ---- Catalog: only the library index, small and quick
    std::vector<CatalogEntry> const& catalog() const { return m_catalog; }
    bool catalogLoaded() const { return m_catalogLoaded; }
    bool catalogFromCache() const { return m_catalogFromCache; }
    std::string const& catalogError() const { return m_catalogError; }
    void loadCatalog(bool force, std::function<void()> done);

private:
    IndexManager() = default;

    bool m_loaded = false;
    bool m_loading = false;
    std::string m_lastError;
    IndexMap m_songs;
    std::vector<std::function<void()>> m_waiting;

    bool m_catalogLoaded = false;
    bool m_catalogLoading = false;
    bool m_catalogFromCache = false;
    std::string m_catalogError;
    std::vector<CatalogEntry> m_catalog;
    std::vector<std::function<void()>> m_catalogWaiting;
};

}  // namespace nong
