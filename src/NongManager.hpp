#pragma once

#include <Geode/Geode.hpp>
#include <asp/fs/Path.hpp>

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace nong {

// One replacement song ("NONG") stored on disk inside the mod's save folder.
struct Nong {
    std::string id;        // unique id, also used as the file name stem
    std::string name;
    std::string artist;
    std::string file;      // file name inside songs/<key>/
    int startOffset = 0;   // milliseconds to skip at the start of the song
    std::string source;    // "local", "url" or "index"
    std::string url;       // where it was downloaded from, if anywhere
};

// Everything we know about one song ID.
// Keys: custom (Newgrounds / library) songs use their positive song ID,
// RobTop's official songs use -(trackIndex + 1), same scheme as Jukebox and the song indexes.
struct SongData {
    int key = 0;
    std::string active;          // id of the active Nong, empty = original song
    std::string defaultName;     // original song info, so it can be restored
    std::string defaultArtist;
    std::vector<Nong> nongs;

    Nong const* findNong(std::string const& id) const;
};

class NongManager {
public:
    static NongManager& get();

    static int keyFor(int songID, bool isRobtop) { return isRobtop ? -(songID + 1) : songID; }
    static std::vector<std::string> const& supportedExtensions();
    static bool isSupportedExtension(std::string ext);

    void load();
    void save();

    asp::fs::Path rootDir() const;
    asp::fs::Path dirFor(int key) const;
    asp::fs::Path pathFor(int key, Nong const& nong) const;
    asp::fs::Path pendingDir() const;

    SongData* find(int key);
    // Every song ID that has data (for the My Songs tab).
    std::unordered_map<int, SongData> const& all() const { return m_songs; }
    SongData& getOrCreate(int key);

    // Active NONG for this key whose file actually exists, or nullptr when the original should play.
    Nong const* activeNong(int key);
    std::optional<std::string> activePath(int key);

    // Moves (or copies) an audio file into the mod folder and registers it.
    geode::Result<Nong> addFile(
        int key, asp::fs::PathView source, bool moveFile, std::string name, std::string artist,
        int startOffset, std::string sourceType, std::string url, bool makeActive
    );
    void setActive(int key, std::string const& id);
    // True if this song ID already has a NONG downloaded from `url`.
    bool hasNongFromUrl(int key, std::string const& url);
    void remove(int key, std::string const& id);

    // Remembers the original title/artist of a song the first time we see it.
    void captureDefaults(int key, std::string const& name, std::string const& artist);

    // Set while GD must see the real song path (deleting / downloading the original),
    // so it never touches a NONG file.
    int m_bypass = 0;

    // Offset handling: pathForSong remembers which file it handed out, and
    // FMODAudioEngine applies the offset when that exact file starts playing.
    std::unordered_map<std::string, int> m_offsetByPath;
    int m_playingOffset = 0;

private:
    NongManager() = default;
    std::unordered_map<int, SongData> m_songs;
    bool m_loaded = false;
};

std::string makeId();

// Parses a whole string as an int (no Geode helper, so it links against any Geode build).
std::optional<int> parseInt(std::string_view str);

}  // namespace nong
