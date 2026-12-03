#pragma once

#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/TextInput.hpp>

#include <functional>
#include <memory>
#include <optional>

#include "../Download.hpp"
#include "../IndexManager.hpp"

namespace nong {

// Main list: original song + every NONG added for one song ID.
class NongPopup : public geode::Popup {
public:
    static NongPopup* create(int key, CustomSongWidget* widget);
    void refresh();
    // Shown under the title for main levels ("Stereo Madness - RobTop song").
    void setLevelName(std::string const& name);

protected:
    bool init(int key, CustomSongWidget* widget);
    void rebuildList();
    void updateWidget();
    void onPickFile();
    void onAddUrl();
    void onSearch();
    void onCatalog();
    void confirmDelete(std::string id, std::string name);

    int m_key = 0;
    geode::WeakRef<CustomSongWidget> m_widget;
    cocos2d::CCLabelBMFont* m_idLabel = nullptr;
    geode::ScrollLayer* m_list = nullptr;
    bool m_picking = false;
};

// Name / artist / offset form, used for picked files and for direct links.
class AddNongPopup : public geode::Popup {
public:
    // pendingFile set = local file mode, otherwise URL mode.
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

// Every song in your own library, searchable by name / artist.
// `key` is the song the popup was opened from (0 = none), for the "Use here" button.
class CatalogPopup : public geode::Popup {
public:
    static CatalogPopup* create(int key, std::function<void()> onAdded);

protected:
    bool init(int key, std::function<void()> onAdded);
    void load(bool force);
    void showResults();
    void get(CatalogEntry entry, std::vector<int> targets);
    void tickProgress(float);

    int m_key = 0;
    std::function<void()> m_onAdded;
    geode::ScrollLayer* m_list = nullptr;
    geode::TextInput* m_search = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    cocos2d::CCNode* m_spinner = nullptr;
    std::shared_ptr<DownloadProgress> m_progress;
    bool m_busy = false;
};

// Results from the online song indexes (Song File Hub) for one song ID.
class IndexPopup : public geode::Popup {
public:
    static IndexPopup* create(int key, std::function<void()> onAdded);

protected:
    bool init(int key, std::function<void()> onAdded);
    void showResults();
    void tickProgress(float);

    int m_key = 0;
    std::function<void()> m_onAdded;
    geode::ScrollLayer* m_list = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    cocos2d::CCNode* m_spinner = nullptr;
    std::shared_ptr<DownloadProgress> m_progress;
    bool m_busy = false;
};

}  // namespace nong
