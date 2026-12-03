// Hooks that make Geometry Dash load the active NONG instead of the original song.
// Every function hooked here has an iOS address in the 2.2091 bindings, so the
// mod works under JIT-less Geode on iPhone. No byte patches are used.

#include <Geode/Geode.hpp>
#include <Geode/modify/FMODAudioEngine.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/LevelSelectLayer.hpp>
#include <Geode/modify/LevelTools.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/MusicDownloadManager.hpp>

#include "../NongManager.hpp"
#include "../Startup.hpp"

using namespace geode::prelude;
using nong::NongManager;

namespace {

// Returns the active NONG path for a key and remembers its offset for FMOD.
std::optional<std::string> nongPathFor(int key) {
    auto& mgr = NongManager::get();
    if (mgr.m_bypass > 0 || nong::isDormant()) return std::nullopt;
    auto const* active = mgr.activeNong(key);
    if (!active) return std::nullopt;
    auto path = mgr.pathFor(key, *active).string();
    mgr.m_lastNongPath = path;
    mgr.m_lastNongOffset = active->startOffset;
    return path;
}

bool g_disableTitleOverride = false;

}  // namespace

class $modify(NSMusicDownloadManager, MusicDownloadManager) {
    struct Fields {
        bool rawInfo = false;
    };

    std::string pathForSong(int id) {
        if (auto path = nongPathFor(NongManager::keyFor(id, false))) return *path;
        return MusicDownloadManager::pathForSong(id);
    }

    void onGetSongInfoCompleted(std::string response, std::string tag) {
        // Let GD store the real info from the servers untouched.
        m_fields->rawInfo = true;
        MusicDownloadManager::onGetSongInfoCompleted(response, tag);
        m_fields->rawInfo = false;
    }

    SongInfoObject* getSongInfoObject(int id) {
        auto* obj = MusicDownloadManager::getSongInfoObject(id);
        if (!obj || m_fields->rawInfo || nong::isDormant()) return obj;

        auto& mgr = NongManager::get();
        auto* data = mgr.find(id);
        if (!data) return obj;

        if (data->defaultName.empty()) mgr.captureDefaults(id, obj->m_songName, obj->m_artistName);

        if (auto const* active = mgr.activeNong(id)) {
            obj->m_songName = active->name;
            obj->m_artistName = active->artist;
        } else if (!data->defaultName.empty()) {
            obj->m_songName = data->defaultName;
            obj->m_artistName = data->defaultArtist;
        }
        return obj;
    }

    void downloadSong(int id) {
        // Never let a re-download of the original overwrite a NONG file.
        NongManager::get().m_bypass++;
        MusicDownloadManager::downloadSong(id);
        NongManager::get().m_bypass--;
    }

    void downloadCustomSong(int id) {
        NongManager::get().m_bypass++;
        MusicDownloadManager::downloadCustomSong(id);
        NongManager::get().m_bypass--;
    }

    void onDownloadSongCompleted(CCHttpClient* client, CCHttpResponse* response) {
        // GD saves the finished download to pathForSong(): make sure that's the original's path.
        NongManager::get().m_bypass++;
        MusicDownloadManager::onDownloadSongCompleted(client, response);
        NongManager::get().m_bypass--;
    }
};

class $modify(GJGameLevel) {
    std::string getAudioFileName() {
        // Custom songs go through MusicDownloadManager::pathForSong (hooked above).
        if (m_songID != 0) return GJGameLevel::getAudioFileName();
        if (auto path = nongPathFor(NongManager::keyFor(m_audioTrack, true))) return *path;
        return GJGameLevel::getAudioFileName();
    }
};

class $modify(LevelTools) {
    static std::string getAudioTitle(int id) {
        if (!g_disableTitleOverride && !nong::isDormant()) {
            if (auto const* active = NongManager::get().activeNong(NongManager::keyFor(id, true))) {
                return active->name;
            }
        }
        return LevelTools::getAudioTitle(id);
    }
};

// Keep the original titles on the main menu and level select pages.
class $modify(MenuLayer) {
    bool init() override {
        g_disableTitleOverride = true;
        bool ret = MenuLayer::init();
        g_disableTitleOverride = false;
        return ret;
    }
};

class $modify(LevelSelectLayer) {
    bool init(int page) {
        g_disableTitleOverride = true;
        bool ret = LevelSelectLayer::init(page);
        g_disableTitleOverride = false;
        return ret;
    }
};

class $modify(FMODAudioEngine) {
    void queueStartMusic(
        std::string audioFilename, float pitch, float unknown, float volume, bool loop, int start, int end,
        int fadeIn, int fadeOut, int musicID, bool p10, int channelID, bool noPrepare, bool dontReset
    ) {
        auto& mgr = NongManager::get();
        int offset = 0;
        if (!mgr.m_lastNongPath.empty() && audioFilename == mgr.m_lastNongPath) {
            offset = std::max(0, mgr.m_lastNongOffset);
        }
        mgr.m_playingOffset = offset;

        FMODAudioEngine::queueStartMusic(
            audioFilename, pitch, unknown, volume, loop, start + offset, end, fadeIn, fadeOut, musicID, p10,
            channelID, noPrepare, dontReset
        );
    }

    void setMusicTimeMS(unsigned int time, bool dontWait, int musicID) {
        int offset = NongManager::get().m_playingOffset;
        if (offset > 0) time += static_cast<unsigned int>(offset);
        FMODAudioEngine::setMusicTimeMS(time, dontWait, musicID);
    }
};
