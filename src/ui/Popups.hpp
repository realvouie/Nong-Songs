#pragma once

#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/TextInput.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../Download.hpp"
#include "../IndexManager.hpp"

namespace nong {

// The Nong Songs menu: one big popup with four tabs.
//   This Song - the original + every NONG for this song, Add File / Add Link
//   Catalog   - every song in Vouie's library, searchable
//   Search    - songs for this song ID from the library and Song File Hub
//   My Songs  - every NONG on this device, for any level
class NongPopup : public geode::Popup {
public:
    enum class Tab { ThisSong, Catalog, Search, MySongs };

    static NongPopup* create(int key, CustomSongWidget* widget);
    void refresh();
    // Shown under the title for main levels ("Stereo Madness - RobTop song").
    void setLevelName(std::string const& name);

protected:
    bool init(int key, CustomSongWidget* widget);
    void onClose(cocos2d::CCObject*) override;

    void switchTab(Tab tab);
    void buildTabs();
    void buildToolbar();
    void rebuildList();
    void setStatus(std::string const& text, cocos2d::ccColor3B color = {255, 255, 255});
    void showSpinner(bool show);

    std::vector<cocos2d::CCNode*> thisSongRows();
    std::vector<cocos2d::CCNode*> catalogRows(std::string& emptyText);
    std::vector<cocos2d::CCNode*> searchRows(std::string& emptyText);
    std::vector<cocos2d::CCNode*> mySongsRows(std::string& emptyText);

    void updateWidget();
    void onPickFile();
    void onAddUrl();
    void confirmDelete(int key, std::string id, std::string name);
    void download(IndexSong song, std::vector<int> targets, std::string source);
    void tickProgress(float);

    int m_key = 0;
    Tab m_tab = Tab::ThisSong;
    geode::WeakRef<CustomSongWidget> m_widget;
    cocos2d::CCLabelBMFont* m_subtitle = nullptr;
    cocos2d::CCMenu* m_tabMenu = nullptr;
    cocos2d::CCMenu* m_toolbar = nullptr;
    geode::TextInput* m_filter = nullptr;
    std::string m_filterText;
    geode::ScrollLayer* m_list = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    cocos2d::CCNode* m_spinner = nullptr;
    std::shared_ptr<DownloadProgress> m_progress;
    std::string m_downloadName;
    bool m_busy = false;
    bool m_picking = false;
};

// Name / artist / offset form, used for picked files and for direct links.
class AddNongPopup : public geode::Popup {
public:
    // pendingFile set = local file mode, otherwise link mode.
    static AddNongPopup* create(
        int key, std::optional<asp::fs::Path> pendingFile, std::string suggestedName, std::function<void()> onAdded
    );

protected:
    bool init(int key, std::optional<asp::fs::Path> pendingFile, std::string suggestedName, std::function<void()> onAdded);
    void onAdd();
    void onClose(cocos2d::CCObject*) override;
    void tickProgress(float);
    void finish(std::string const& message, bool ok);
    int readOffset();

    int m_key = 0;
    std::optional<asp::fs::Path> m_pending;
    std::function<void()> m_onAdded;
    geode::TextInput* m_nameInput = nullptr;
    geode::TextInput* m_artistInput = nullptr;
    geode::TextInput* m_urlInput = nullptr;
    geode::TextInput* m_offsetInput = nullptr;
    cocos2d::CCMenu* m_addMenu = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    std::shared_ptr<DownloadProgress> m_progress;
    bool m_busy = false;
    bool m_added = false;
};

}  // namespace nong
