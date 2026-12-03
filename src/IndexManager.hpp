#pragma once

#include <Geode/Geode.hpp>
#include <Geode/utils/async.hpp>

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace nong {

// A downloadable song listed in a song index (Song File Hub / auto-nong indexes).
struct IndexSong {
    std::string name;
    std::string artist;
    std::string url;
    int startOffset = 0;
    std::string indexName;
};

using IndexMap = std::unordered_map<int, std::vector<IndexSong>>;

// One song in the catalog (your own library index), with every song ID it is meant for.
struct CatalogEntry {
    IndexSong song;
    std::vector<int> songIDs;
};

class IndexManager {
public:
    static IndexManager& get();

    bool isLoaded() const { return m_loaded; }
    bool isLoading() const { return m_loading; }
    std::vector<IndexSong> const* songsFor(int key) const;
    std::string const& lastError() const { return m_lastError; }
    std::vector<CatalogEntry> const& catalog() const { return m_catalog; }
    bool catalogLoaded() const { return m_catalogLoaded; }

    // Loads every enabled index (once per session) and calls `done` on the main thread.
    void load(std::function<void()> done);
    void reload(std::function<void()> done);

private:
    IndexManager() = default;
    bool m_loaded = false;
    bool m_loading = false;
    std::string m_lastError;
    IndexMap m_songs;
    std::vector<CatalogEntry> m_catalog;
    bool m_catalogLoaded = false;
    std::vector<std::function<void()>> m_waiting;
};

}  // namespace nong
