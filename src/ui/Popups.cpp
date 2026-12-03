#include "Popups.hpp"

#include <cctype>

#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/binding/CustomSongWidget.hpp>
#include <Geode/binding/SongInfoObject.hpp>
#include <Geode/ui/LoadingSpinner.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>
#include <asp/fs/fs.hpp>

#include "../Async.hpp"
#include "../IndexManager.hpp"
#include "../NongManager.hpp"
#include "../Startup.hpp"

using namespace geode::prelude;

namespace nong {

namespace {

constexpr float LIST_W = 320.f;
constexpr float LIST_H = 150.f;
constexpr float ROW_H = 36.f;

CCMenuItemSpriteExtra* textButton(
    char const* text, char const* bg, float scale, geode::Function<void(CCMenuItemSpriteExtra*)> cb
) {
    auto* spr = ButtonSprite::create(text, "bigFont.fnt", bg, .8f);
    spr->setScale(scale);
    return CCMenuItemExt::createSpriteExtra(spr, std::move(cb));
}

CCLabelBMFont* makeLabel(std::string const& text, char const* font, float maxWidth, float maxScale) {
    auto* label = CCLabelBMFont::create(text.c_str(), font);
    label->setAnchorPoint({0.f, .5f});
    label->limitLabelWidth(maxWidth, maxScale, .1f);
    return label;
}

// Rounded dark panel (GD's standard rounded square).
CCScale9Sprite* panel(CCSize size, GLubyte opacity, ccColor3B color = {0, 0, 0}) {
    auto* bg = CCScale9Sprite::create("square02b_001.png", {0, 0, 80, 80});
    bg->setContentSize(size);
    bg->setColor(color);
    bg->setOpacity(opacity);
    return bg;
}

// A list row: rounded background, two lines of text on the left, a menu on the right.
// `active` rows get a green tint and a check mark so the playing song stands out.
CCNode* makeRow(int index, std::string const& title, std::string const& subtitle, CCMenu* rightMenu, bool active = false) {
    auto* row = CCNode::create();
    row->setContentSize({LIST_W, ROW_H});

    auto* bg = active ? panel({LIST_W - 6.f, ROW_H - 4.f}, 110, {60, 190, 110})
                      : panel({LIST_W - 6.f, ROW_H - 4.f}, index % 2 == 0 ? 75 : 45);
    bg->setPosition({LIST_W / 2.f, ROW_H / 2.f});
    row->addChild(bg);

    float textX = 10.f;
    if (active) {
        auto* check = CCSprite::createWithSpriteFrameName("GJ_completesIcon_001.png");
        check->setScale(.45f);
        check->setPosition({14.f, ROW_H / 2.f});
        row->addChild(check);
        textX = 26.f;
    }

    auto* titleLabel = makeLabel(title, "bigFont.fnt", 172.f - textX, .48f);
    titleLabel->setPosition({textX, ROW_H * .63f});
    row->addChild(titleLabel);

    auto* subLabel = makeLabel(subtitle, "goldFont.fnt", 180.f - textX, .42f);
    subLabel->setPosition({textX, ROW_H * .27f});
    row->addChild(subLabel);

    rightMenu->setAnchorPoint({1.f, .5f});
    rightMenu->ignoreAnchorPointForPosition(false);
    rightMenu->setContentSize({130.f, ROW_H});
    rightMenu->setLayout(
        RowLayout::create()->setGap(4.f)->setAxisAlignment(AxisAlignment::End)->setAutoScale(false)
    );
    rightMenu->setPosition({LIST_W - 10.f, ROW_H / 2.f});
    row->addChild(rightMenu);
    return row;
}

// Fills a list; with no rows, shows `emptyText` in the middle instead.
void fillList(ScrollLayer* list, std::vector<CCNode*> const& rows, std::string const& emptyText = "") {
    list->m_contentLayer->removeAllChildren();
    if (rows.empty() && !emptyText.empty()) {
        list->m_contentLayer->setContentSize({LIST_W, LIST_H});
        auto* label = CCLabelBMFont::create(emptyText.c_str(), "bigFont.fnt");
        label->limitLabelWidth(LIST_W - 30.f, .45f, .1f);
        label->setOpacity(150);
        label->setPosition({LIST_W / 2.f, LIST_H / 2.f});
        list->m_contentLayer->addChild(label);
        list->scrollToTop();
        return;
    }
    float height = std::max(LIST_H, rows.size() * ROW_H);
    list->m_contentLayer->setContentSize({LIST_W, height});
    for (size_t i = 0; i < rows.size(); i++) {
        rows[i]->setPosition({0.f, height - (i + 1) * ROW_H});
        list->m_contentLayer->addChild(rows[i]);
    }
    list->scrollToTop();
}

ScrollLayer* makeList(CCNode* parent, float yOffset) {
    parent->addChildAtPosition(panel({LIST_W + 8.f, LIST_H + 8.f}, 90), Anchor::Center, {0.f, yOffset});

    auto* list = ScrollLayer::create({LIST_W, LIST_H});
    list->ignoreAnchorPointForPosition(false);
    parent->addChildAtPosition(list, Anchor::Center, {0.f, yOffset});
    return list;
}

// 1234567 -> "1234567", -1 -> "R1" (RobTop's song for main level 1)
std::string describeIDs(std::vector<int> const& ids) {
    std::string out;
    for (size_t i = 0; i < ids.size() && i < 4; i++) {
        if (i) out += ", ";
        out += ids[i] < 0 ? fmt::format("R{}", -ids[i]) : fmt::to_string(ids[i]);
    }
    if (ids.size() > 4) out += fmt::format(" +{}", ids.size() - 4);
    return out;
}

// How a NONG got onto the device, for the row subtitle.
char const* sourceLabel(std::string const& source) {
    if (source == "local") return "Your file";
    if (source == "url") return "Link";
    if (source == "index") return "Search";
    if (source == "catalog") return "Catalog";
    return "Added";
}

std::string lowercase(std::string s) {
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

}  // namespace

// ---------------------------------------------------------------- NongPopup

NongPopup* NongPopup::create(int key, CustomSongWidget* widget) {
    auto* ret = new NongPopup();
    if (ret->init(key, widget)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool NongPopup::init(int key, CustomSongWidget* widget) {
    if (!Popup::init(370.f, 260.f)) return false;
    m_key = key;
    m_widget = widget;

    this->setTitle("Nong Songs");

    std::string idText = key < 0 ? fmt::format("RobTop song #{}", -key) : fmt::format("Song ID: {}", key);
    m_idLabel = CCLabelBMFont::create(idText.c_str(), "goldFont.fnt");
    m_idLabel->setScale(.5f);
    m_mainLayer->addChildAtPosition(m_idLabel, Anchor::Top, {0.f, -42.f});

    m_list = makeList(m_mainLayer, 5.f);

    // Small "i" button in the top-right corner: shows the changelog.
    auto* infoMenu = CCMenu::create();
    infoMenu->setContentSize({24.f, 24.f});
    auto* infoSpr = CCSprite::createWithSpriteFrameName("GJ_infoIcon_001.png");
    infoSpr->setScale(.7f);
    infoMenu->addChildAtPosition(CCMenuItemExt::createSpriteExtra(infoSpr, [](auto) { showChangelog(); }), Anchor::Center);
    m_mainLayer->addChildAtPosition(infoMenu, Anchor::TopRight, {-18.f, -18.f});

    auto* bottom = CCMenu::create();
    bottom->setContentSize({340.f, 34.f});
    bottom->setLayout(RowLayout::create()->setGap(8.f)->setAutoScale(true));
    bottom->addChild(textButton("Add File", "GJ_button_01.png", .6f, [this](auto) { this->onPickFile(); }));
    bottom->addChild(textButton("Add Link", "GJ_button_02.png", .6f, [this](auto) { this->onAddUrl(); }));
    bottom->addChild(textButton("Search", "GJ_button_03.png", .6f, [this](auto) { this->onSearch(); }));
    bottom->addChild(textButton("Catalog", "GJ_button_04.png", .6f, [this](auto) { this->onCatalog(); }));
    bottom->updateLayout();
    m_mainLayer->addChildAtPosition(bottom, Anchor::Bottom, {0.f, 24.f});

    this->rebuildList();
    return true;
}

void NongPopup::setLevelName(std::string const& name) {
    if (!m_idLabel || name.empty()) return;
    m_idLabel->setString(fmt::format("{}  -  RobTop song", name).c_str());
    m_idLabel->limitLabelWidth(300.f, .5f, .1f);
}

void NongPopup::refresh() {
    this->rebuildList();
    this->updateWidget();
}

void NongPopup::rebuildList() {
    auto& mgr = NongManager::get();
    auto* data = mgr.find(m_key);
    auto const* active = mgr.activeNong(m_key);
    std::vector<CCNode*> rows;

    // Original song row
    {
        auto* menu = CCMenu::create();
        if (active) {
            menu->addChild(textButton("Use", "GJ_button_01.png", .5f, [this](auto) {
                NongManager::get().setActive(m_key, "");
                this->refresh();
            }));
        }
        std::string name = data && !data->defaultName.empty() ? data->defaultName : "Original song";
        std::string artist = data && !data->defaultArtist.empty() ? data->defaultArtist + "  -  Original" : "The level's own song";
        rows.push_back(makeRow(0, name, artist, menu, !active));
    }

    if (data) {
        int index = 1;
        for (auto const& n : data->nongs) {
            bool exists = asp::fs::exists(mgr.pathFor(m_key, n));
            bool isActive = active && active->id == n.id;
            auto* menu = CCMenu::create();

            if (!isActive && exists) {
                menu->addChild(textButton("Use", "GJ_button_01.png", .5f, [this, id = n.id](auto) {
                    NongManager::get().setActive(m_key, id);
                    this->refresh();
                }));
            }

            auto* trash = CCSprite::createWithSpriteFrameName("GJ_trashBtn_001.png");
            trash->setScale(.55f);
            menu->addChild(CCMenuItemExt::createSpriteExtra(trash, [this, id = n.id, name = n.name](auto) {
                this->confirmDelete(id, name);
            }));

            std::string sub = fmt::format("{}  -  {}", n.artist, sourceLabel(n.source));
            if (!exists) sub = "File missing  -  " + n.artist;
            else if (n.startOffset != 0) sub += fmt::format("  -  starts at {:.1f}s", n.startOffset / 1000.f);
            rows.push_back(makeRow(index++, n.name, sub, menu, isActive));
        }
    }

    fillList(m_list, rows);
    handleTouchPriority(this, true);
}

void NongPopup::updateWidget() {
    auto widget = m_widget.lock();
    if (!widget || !widget->m_songInfoObject) return;

    auto& mgr = NongManager::get();
    auto* obj = widget->m_songInfoObject;
    if (auto const* active = mgr.activeNong(m_key)) {
        obj->m_songName = active->name;
        obj->m_artistName = active->artist;
    } else if (auto* data = mgr.find(m_key); data && !data->defaultName.empty()) {
        obj->m_songName = data->defaultName;
        obj->m_artistName = data->defaultArtist;
    }
    widget->updateSongInfo();
}

void NongPopup::confirmDelete(std::string id, std::string name) {
    createQuickPopup(
        "Delete NONG", fmt::format("Delete <cy>{}</c>? The song file will be removed.", name), "Cancel", "Delete",
        [self = WeakRef(this), key = m_key, id](FLAlertLayer*, bool yes) {
            if (!yes) return;
            NongManager::get().remove(key, id);
            if (auto popup = self.lock()) popup->refresh();
        }
    );
}

void NongPopup::onPickFile() {
    if (m_picking) return;
    m_picking = true;

    file::FilePickOptions options;
#ifndef GEODE_IS_IOS
    // On iPhone the system picker gets no filter: GD's "*.ext" style filters don't map to
    // iOS file types and would grey out every file. The extension is checked below instead.
    file::FilePickOptions::Filter filter;
    filter.description = "Songs";
    for (auto const& ext : NongManager::supportedExtensions()) filter.files.insert("*." + ext);
    options.filters.push_back(std::move(filter));
#endif

    runAsync<file::PickResult>(
        file::pick(file::PickMode::OpenFile, std::move(options)),
        [self = WeakRef(this), key = m_key](file::PickResult result) {
            auto popup = self.lock();
            if (popup) popup->m_picking = false;

            if (result.isErr()) {
                FLAlertLayer::create("Error", fmt::format("Could not open the file: {}", result.unwrapErr()), "OK")->show();
                return;
            }
            auto picked = std::move(result).unwrap();
            if (!picked) return;  // cancelled

            asp::fs::Path path = *picked;
            std::string ext = std::string(path.extension().value_or(""));
            if (!NongManager::isSupportedExtension(ext)) {
                FLAlertLayer::create(
                    "Unsupported file",
                    "Pick an audio file: <cy>mp3, ogg, wav, m4a, aac, flac or aiff</c>.", "OK"
                )->show();
                return;
            }

            // Copy it into our own folder right away. On iPhone the picker hands us a temporary
            // copy that iOS may clean up, so we must not keep a reference to it.
            auto pendingDir = NongManager::get().pendingDir();
            (void)asp::fs::createDirAll(pendingDir);
            auto pending = pendingDir / fmt::format("{}.{}", makeId(), lowercase(ext.front() == '.' ? ext.substr(1) : ext));
            if (auto r = asp::fs::copy(path, pending); !r) {
                FLAlertLayer::create("Error", fmt::format("Could not copy the file: {}", r.unwrapErr().message()), "OK")->show();
                return;
            }
#ifdef GEODE_IS_IOS
            (void)asp::fs::removeFile(path);
#endif
            std::string stem = std::string(path.stem().value_or("New song"));
            auto onAdded = [self]() {
                if (auto p = self.lock()) p->refresh();
            };
            if (auto* add = AddNongPopup::create(key, pending, stem, onAdded)) add->show();
        }
    );
}

void NongPopup::onAddUrl() {
    if (auto* add = AddNongPopup::create(m_key, std::nullopt, "", [self = WeakRef(this)]() {
            if (auto p = self.lock()) p->refresh();
        })) {
        add->show();
    }
}

void NongPopup::onSearch() {
    if (auto* popup = IndexPopup::create(m_key, [self = WeakRef(this)]() {
            if (auto p = self.lock()) p->refresh();
        })) {
        popup->show();
    }
}

void NongPopup::onCatalog() {
    if (auto* popup = CatalogPopup::create(m_key, [self = WeakRef(this)]() {
            if (auto p = self.lock()) p->refresh();
        })) {
        popup->show();
    }
}

// ---------------------------------------------------------------- AddNongPopup

AddNongPopup* AddNongPopup::create(
    int key, std::optional<asp::fs::Path> pendingFile, std::string suggestedName, std::function<void()> onAdded
) {
    auto* ret = new AddNongPopup();
    if (ret->init(key, std::move(pendingFile), std::move(suggestedName), std::move(onAdded))) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool AddNongPopup::init(
    int key, std::optional<asp::fs::Path> pendingFile, std::string suggestedName, std::function<void()> onAdded
) {
    if (!Popup::init(320.f, 240.f)) return false;
    m_key = key;
    m_pending = std::move(pendingFile);
    m_onAdded = std::move(onAdded);
    bool fileMode = m_pending.has_value();

    this->setTitle(fileMode ? "Add Song File" : "Add From Link");

    // Inputs sit in the upper half so the iPhone keyboard doesn't cover them.
    float y = 52.f;
    auto addInput = [&](std::string placeholder, CommonFilter filter) {
        auto* input = TextInput::create(250.f, std::move(placeholder));
        input->setCommonFilter(filter);
        input->setMaxCharCount(filter == CommonFilter::Uint ? 8 : 100);
        input->setScale(.85f);
        m_mainLayer->addChildAtPosition(input, Anchor::Center, {0.f, y});
        y -= 32.f;
        return input;
    };

    if (!fileMode) {
        m_urlInput = addInput("Direct link to an audio file", CommonFilter::Any);
        m_urlInput->setMaxCharCount(0);  // links can be long

        auto* pasteMenu = CCMenu::create();
        pasteMenu->setContentSize({40.f, 30.f});
        auto* paste = textButton("Paste", "GJ_button_04.png", .45f, [this](auto) {
            m_urlInput->setString(clipboard::read());
        });
        pasteMenu->addChildAtPosition(paste, Anchor::Center);
        m_mainLayer->addChildAtPosition(pasteMenu, Anchor::Center, {132.f, y + 32.f});
    }
    m_nameInput = addInput(fileMode ? "Song name" : "Song name (optional)", CommonFilter::Any);
    m_artistInput = addInput("Artist", CommonFilter::Any);
    m_offsetInput = addInput("Start offset in ms (optional)", CommonFilter::Uint);

    if (!suggestedName.empty()) m_nameInput->setString(suggestedName);

    m_status = CCLabelBMFont::create("", "chatFont.fnt");
    m_status->setScale(.7f);
    m_mainLayer->addChildAtPosition(m_status, Anchor::Bottom, {0.f, 52.f});

    m_addMenu = CCMenu::create();
    m_addMenu->setContentSize({100.f, 34.f});
    m_addMenu->addChildAtPosition(textButton("Add", "GJ_button_01.png", .8f, [this](auto) { this->onAdd(); }), Anchor::Center);
    m_mainLayer->addChildAtPosition(m_addMenu, Anchor::Bottom, {0.f, 26.f});

    this->schedule(schedule_selector(AddNongPopup::tickProgress), .1f);
    return true;
}

int AddNongPopup::readOffset() {
    return parseInt(m_offsetInput->getString()).value_or(0);
}

void AddNongPopup::onAdd() {
    if (m_busy) return;
    std::string name = m_nameInput->getString();
    std::string artist = m_artistInput->getString();
    if (name.empty() && !m_pending && m_urlInput) {
        // No name typed: use the file name from the link ("my%20song.mp3" -> "my song")
        std::string url = m_urlInput->getString();
        std::string file = url.substr(0, url.find_first_of("?#"));
        file = file.substr(file.find_last_of('/') + 1);
        if (auto dot = file.find_last_of('.'); dot != std::string::npos) file = file.substr(0, dot);
        std::string decoded;
        for (size_t i = 0; i < file.size(); i++) {
            if (file[i] == '%' && i + 2 < file.size() && std::isxdigit(static_cast<unsigned char>(file[i + 1])) &&
                std::isxdigit(static_cast<unsigned char>(file[i + 2]))) {
                decoded += static_cast<char>(std::stoi(file.substr(i + 1, 2), nullptr, 16));
                i += 2;
            } else {
                decoded += file[i] == '_' ? ' ' : file[i];
            }
        }
        name = decoded;
    }
    if (name.empty()) {
        Notification::create("Enter a song name", NotificationIcon::Warning)->show();
        return;
    }

    if (m_pending) {
        auto res = NongManager::get().addFile(m_key, *m_pending, true, name, artist, this->readOffset(), "local", "", true);
        if (!res) {
            FLAlertLayer::create("Error", res.unwrapErr(), "OK")->show();
            return;
        }
        m_added = true;
        this->finish("Song added", true);
        return;
    }

    std::string url = m_urlInput->getString();
    if (!url.starts_with("http://") && !url.starts_with("https://")) {
        Notification::create("Enter a link starting with https://", NotificationIcon::Warning)->show();
        return;
    }

    m_busy = true;
    m_addMenu->setVisible(false);
    m_status->setString("Downloading... 0%");
    m_progress = std::make_shared<DownloadProgress>();

    downloadSong(
        url, m_progress,
        [self = WeakRef(this), key = m_key, name, artist, url, offset = this->readOffset(), onAdded = m_onAdded](
            Result<asp::fs::Path> result
        ) {
            auto popup = self.lock();
            if (popup) popup->m_busy = false;

            if (!result) {
                if (popup) {
                    popup->m_addMenu->setVisible(true);
                    popup->m_status->setString("");
                }
                FLAlertLayer::create("Download failed", result.unwrapErr(), "OK")->show();
                return;
            }
            auto added = NongManager::get().addFile(key, result.unwrap(), true, name, artist, offset, "url", url, true);
            if (!added) {
                FLAlertLayer::create("Error", added.unwrapErr(), "OK")->show();
                if (popup) popup->m_addMenu->setVisible(true);
                return;
            }
            if (popup) {
                popup->m_added = true;
                popup->finish("Song downloaded", true);
            } else {
                // The form was closed while downloading: still update the song list.
                Notification::create(fmt::format("Downloaded {}", name), NotificationIcon::Success)->show();
                if (onAdded) onAdded();
            }
        }
    );
}

void AddNongPopup::tickProgress(float) {
    if (m_busy && m_progress) {
        m_status->setString(fmt::format("Downloading... {}%", static_cast<int>(m_progress->value * 100.f)).c_str());
    }
}

void AddNongPopup::finish(std::string const& message, bool ok) {
    Notification::create(message, ok ? NotificationIcon::Success : NotificationIcon::Error)->show();
    if (m_onAdded) m_onAdded();
    Popup::onClose(nullptr);
}

void AddNongPopup::onClose(CCObject* sender) {
    if (m_busy) {
        Notification::create("Download continues in the background", NotificationIcon::Info)->show();
    }
    if (m_pending && !m_added) (void)asp::fs::removeFile(*m_pending);
    Popup::onClose(sender);
}

// ---------------------------------------------------------------- CatalogPopup

CatalogPopup* CatalogPopup::create(int key, std::function<void()> onAdded) {
    auto* ret = new CatalogPopup();
    if (ret->init(key, std::move(onAdded))) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool CatalogPopup::init(int key, std::function<void()> onAdded) {
    if (!Popup::init(370.f, 280.f)) return false;
    m_key = key;
    m_onAdded = std::move(onAdded);

    this->setTitle("Song Catalog");

    m_search = TextInput::create(230.f, "Search name or artist");
    m_search->setCommonFilter(CommonFilter::Any);
    m_search->setScale(.75f);
    m_search->setCallback([this](std::string const&) { this->showResults(); });
    m_mainLayer->addChildAtPosition(m_search, Anchor::Top, {-22.f, -50.f});

    auto* refreshMenu = CCMenu::create();
    refreshMenu->setContentSize({30.f, 30.f});
    auto* refreshSpr = CCSprite::createWithSpriteFrameName("GJ_updateBtn_001.png");
    refreshSpr->setScale(.55f);
    refreshMenu->addChildAtPosition(
        CCMenuItemExt::createSpriteExtra(refreshSpr, [this](auto) { this->load(true); }), Anchor::Center
    );
    m_mainLayer->addChildAtPosition(refreshMenu, Anchor::Top, {118.f, -50.f});

    m_list = makeList(m_mainLayer, -14.f);

    m_status = CCLabelBMFont::create("", "chatFont.fnt");
    m_status->setScale(.65f);
    m_mainLayer->addChildAtPosition(m_status, Anchor::Bottom, {0.f, 22.f});

    this->schedule(schedule_selector(CatalogPopup::tickProgress), .1f);
    this->load(false);
    return true;
}

void CatalogPopup::load(bool force) {
    if (m_busy) return;
    if (!m_spinner) {
        m_spinner = LoadingSpinner::create(36.f);
        m_mainLayer->addChildAtPosition(m_spinner, Anchor::Center, {0.f, -14.f});
    }
    fillList(m_list, {});
    m_status->setColor({255, 255, 255});
    m_status->setString("Loading the song library...");

    IndexManager::get().loadCatalog(force, [self = WeakRef(this)]() {
        if (auto popup = self.lock()) popup->showResults();
    });
}

void CatalogPopup::showResults() {
    if (m_spinner) {
        m_spinner->removeFromParent();
        m_spinner = nullptr;
    }

    auto& index = IndexManager::get();
    if (!index.catalogLoaded()) {
        m_status->setColor({255, 120, 120});
        m_status->setString(index.catalogError().empty() ? "Couldn't load the song library." : index.catalogError().c_str());
        fillList(m_list, {}, "Tap the refresh button to try again");
        return;
    }
    m_status->setColor(index.catalogFromCache() ? ccColor3B{255, 210, 120} : ccColor3B{255, 255, 255});

    auto const& catalog = index.catalog();
    std::string query = lowercase(m_search->getString());
    auto& mgr = NongManager::get();

    std::vector<CCNode*> rows;
    size_t matches = 0;
    constexpr size_t MAX_ROWS = 100;

    // Newest songs are at the end of the library, so list it backwards.
    for (auto it = catalog.rbegin(); it != catalog.rend(); ++it) {
        auto const& entry = *it;
        if (!query.empty() && lowercase(entry.song.name).find(query) == std::string::npos &&
            lowercase(entry.song.artist).find(query) == std::string::npos) {
            continue;
        }
        matches++;
        if (rows.size() >= MAX_ROWS) continue;

        auto* menu = CCMenu::create();
        bool forThisSong = std::ranges::find(entry.songIDs, m_key) != entry.songIDs.end();
        bool haveAll = std::ranges::all_of(entry.songIDs, [&](int id) { return mgr.hasNongFromUrl(id, entry.song.url); });

        if (haveAll) {
            menu->addChild(textButton("Got it", "GJ_button_05.png", .45f, [](auto) {}));
        } else {
            menu->addChild(textButton("Get", "GJ_button_01.png", .45f, [this, entry](auto) {
                this->get(entry, entry.songIDs);
            }));
        }
        if (m_key != 0 && !forThisSong) {
            if (mgr.hasNongFromUrl(m_key, entry.song.url)) {
                menu->addChild(textButton("Added", "GJ_button_05.png", .45f, [](auto) {}));
            } else {
                menu->addChild(textButton("Use here", "GJ_button_02.png", .45f, [this, entry](auto) {
                    this->get(entry, {m_key});
                }));
            }
        }

        std::string sub = fmt::format("{}  -  for {}", entry.song.artist, describeIDs(entry.songIDs));
        rows.push_back(makeRow(static_cast<int>(rows.size()), entry.song.name, sub, menu));
    }

    std::string empty = catalog.empty() ? "No songs in the library yet" : "No songs match your search";
    fillList(m_list, rows, empty);
    handleTouchPriority(this, true);

    std::string status;
    if (catalog.empty()) status = "The library is empty for now.";
    else if (matches == 0) status = "Try a different search.";
    else if (matches > MAX_ROWS) status = fmt::format("Showing {} of {} songs - search to narrow it down", MAX_ROWS, matches);
    else status = fmt::format("{} song{} in the library", matches, matches == 1 ? "" : "s");
    if (index.catalogFromCache()) status += " (offline - saved list)";
    m_status->setString(status.c_str());
}

void CatalogPopup::get(CatalogEntry entry, std::vector<int> targets) {
    if (m_busy) return;
    m_busy = true;
    m_progress = std::make_shared<DownloadProgress>();
    m_status->setString(fmt::format("Downloading {}... 0%", entry.song.name).c_str());

    downloadSong(entry.song.url, m_progress, [self = WeakRef(this), entry, targets, onAdded = m_onAdded](
        Result<asp::fs::Path> result
    ) {
        auto popup = self.lock();
        if (popup) popup->m_busy = false;
        if (!result) {
            if (popup) popup->m_status->setString("Download failed");
            FLAlertLayer::create("Download failed", result.unwrapErr(), "OK")->show();
            return;
        }

        // One download, registered for every song ID it's meant for (copied for the extras).
        auto& mgr = NongManager::get();
        auto downloaded = result.unwrap();
        std::optional<asp::fs::Path> firstCopy;
        for (int target : targets) {
            if (mgr.hasNongFromUrl(target, entry.song.url)) continue;
            auto added = firstCopy
                ? mgr.addFile(target, *firstCopy, false, entry.song.name, entry.song.artist, entry.song.startOffset, "catalog", entry.song.url, true)
                : mgr.addFile(target, downloaded, true, entry.song.name, entry.song.artist, entry.song.startOffset, "catalog", entry.song.url, true);
            if (!added) {
                FLAlertLayer::create("Error", added.unwrapErr(), "OK")->show();
                break;
            }
            if (!firstCopy) firstCopy = mgr.pathFor(target, added.unwrap());
        }
        if (!firstCopy) (void)asp::fs::removeFile(downloaded);

        Notification::create(fmt::format("{} is ready", entry.song.name), NotificationIcon::Success)->show();
        if (onAdded) onAdded();
        if (popup) popup->showResults();
    });
}

void CatalogPopup::tickProgress(float) {
    if (m_busy && m_progress) {
        m_status->setString(fmt::format("Downloading... {}%", static_cast<int>(m_progress->value * 100.f)).c_str());
    }
}

// ---------------------------------------------------------------- IndexPopup

IndexPopup* IndexPopup::create(int key, std::function<void()> onAdded) {
    auto* ret = new IndexPopup();
    if (ret->init(key, std::move(onAdded))) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool IndexPopup::init(int key, std::function<void()> onAdded) {
    if (!Popup::init(370.f, 240.f)) return false;
    m_key = key;
    m_onAdded = std::move(onAdded);

    this->setTitle("Song Search");

    m_list = makeList(m_mainLayer, -8.f);

    m_status = CCLabelBMFont::create("Loading song index...", "chatFont.fnt");
    m_status->setScale(.7f);
    m_mainLayer->addChildAtPosition(m_status, Anchor::Top, {0.f, -42.f});

    m_spinner = LoadingSpinner::create(40.f);
    m_mainLayer->addChildAtPosition(m_spinner, Anchor::Center, {0.f, -8.f});

    this->schedule(schedule_selector(IndexPopup::tickProgress), .1f);

    IndexManager::get().load([self = WeakRef(this)]() {
        if (auto popup = self.lock()) popup->showResults();
    });
    return true;
}

void IndexPopup::showResults() {
    if (m_spinner) {
        m_spinner->removeFromParent();
        m_spinner = nullptr;
    }

    auto& index = IndexManager::get();
    auto const* songs = index.songsFor(m_key);
    if (!index.isLoaded()) {
        m_status->setString(index.lastError().empty() ? "Could not load the song index" : index.lastError().c_str());
        return;
    }
    if (!songs || songs->empty()) {
        m_status->setString("No songs found for this song ID yet");
        fillList(m_list, {}, "Nothing here - try the Catalog");
        return;
    }
    m_status->setString(fmt::format("{} songs found", songs->size()).c_str());

    std::vector<CCNode*> rows;
    int i = 0;
    for (auto const& song : *songs) {
        auto* menu = CCMenu::create();
        if (NongManager::get().hasNongFromUrl(m_key, song.url)) {
            menu->addChild(textButton("Got it", "GJ_button_05.png", .5f, [](auto) {}));
            rows.push_back(makeRow(i++, song.name, fmt::format("{}  -  {}", song.artist, song.indexName), menu));
            continue;
        }
        menu->addChild(textButton("Get", "GJ_button_01.png", .5f, [this, song](auto) {
            if (m_busy) return;
            m_busy = true;
            m_progress = std::make_shared<DownloadProgress>();
            m_status->setString(fmt::format("Downloading {}... 0%", song.name).c_str());

            downloadSong(song.url, m_progress, [self = WeakRef(this), key = m_key, song](Result<asp::fs::Path> result) {
                auto popup = self.lock();
                if (popup) popup->m_busy = false;
                if (!result) {
                    if (popup) popup->m_status->setString("Download failed");
                    FLAlertLayer::create("Download failed", result.unwrapErr(), "OK")->show();
                    return;
                }
                auto downloaded = result.unwrap();
                auto added = NongManager::get().addFile(
                    key, downloaded, true, song.name, song.artist, song.startOffset, "index", song.url, true
                );
                if (!added) {
                    (void)asp::fs::removeFile(downloaded);
                    FLAlertLayer::create("Error", added.unwrapErr(), "OK")->show();
                    return;
                }
                Notification::create(fmt::format("{} is now active", song.name), NotificationIcon::Success)->show();
                if (popup) {
                    if (popup->m_onAdded) popup->m_onAdded();
                    popup->showResults();
                    popup->m_status->setString(fmt::format("Added {}", song.name).c_str());
                }
            });
        }));
        rows.push_back(makeRow(i++, song.name, fmt::format("{}  -  {}", song.artist, song.indexName), menu));
    }
    fillList(m_list, rows);
    handleTouchPriority(this, true);
}

void IndexPopup::tickProgress(float) {
    if (m_busy && m_progress) {
        m_status->setString(fmt::format("Downloading... {}%", static_cast<int>(m_progress->value * 100.f)).c_str());
    }
}

}  // namespace nong
