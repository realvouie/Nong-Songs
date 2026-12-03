#include "Popups.hpp"

#include <cctype>

#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/binding/CustomSongWidget.hpp>
#include <Geode/binding/SongInfoObject.hpp>
#include <Geode/ui/LoadingSpinner.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/file.hpp>
#include <asp/fs/fs.hpp>

#include <algorithm>

#include "../Async.hpp"
#include "../IndexManager.hpp"
#include "../NongManager.hpp"
#include "../Startup.hpp"

using namespace geode::prelude;

namespace nong {

namespace {

// ---- Layout (popup is 460 x 290, sized for iPhone screens)
constexpr float POPUP_W = 460.f;
constexpr float POPUP_H = 290.f;
constexpr float LIST_W = 420.f;
constexpr float LIST_H = 146.f;
constexpr float LIST_Y = -12.f;
constexpr float ROW_H = 40.f;
constexpr size_t MAX_ROWS = 100;

CCMenuItemSpriteExtra* textButton(
    char const* text, char const* bg, float scale, geode::Function<void(CCMenuItemSpriteExtra*)> cb
) {
    auto* spr = ButtonSprite::create(text, "bigFont.fnt", bg, .8f);
    spr->setScale(scale);
    return CCMenuItemExt::createSpriteExtra(spr, std::move(cb));
}

// A grey, disabled button used as a label ("Playing", "Got it"). It is a real menu item
// (just disabled) so the menu only ever contains menu items.
CCNode* tagButton(char const* text, float scale) {
    auto* item = textButton(text, "GJ_button_05.png", scale, [](auto) {});
    item->setEnabled(false);
    return item;
}

CCMenuItemSpriteExtra* iconButton(char const* frame, float scale, geode::Function<void(CCMenuItemSpriteExtra*)> cb) {
    auto* spr = CCSprite::createWithSpriteFrameName(frame);
    if (!spr) spr = CCSprite::create();  // never crash on a missing texture
    spr->setScale(scale);
    return CCMenuItemExt::createSpriteExtra(spr, std::move(cb));
}

CCScale9Sprite* panel(CCSize size, GLubyte opacity, ccColor3B color = {0, 0, 0}) {
    auto* bg = CCScale9Sprite::create("square02b_001.png", {0, 0, 80, 80});
    bg->setContentSize(size);
    bg->setColor(color);
    bg->setOpacity(opacity);
    return bg;
}

CCLabelBMFont* makeLabel(std::string const& text, char const* font, float maxWidth, float maxScale) {
    auto* label = CCLabelBMFont::create(text.empty() ? " " : text.c_str(), font);
    label->setAnchorPoint({0.f, .5f});
    label->limitLabelWidth(maxWidth, maxScale, .1f);
    return label;
}

// One list row: rounded background, title + subtitle on the left, buttons on the right.
// `active` rows (the song that plays) are green with a check mark.
CCNode* makeRow(int index, std::string const& title, std::string const& subtitle, std::vector<CCNode*> buttons, bool active = false) {
    auto* row = CCNode::create();
    row->setContentSize({LIST_W, ROW_H});

    auto* bg = active ? panel({LIST_W - 8.f, ROW_H - 4.f}, 120, {60, 190, 110})
                      : panel({LIST_W - 8.f, ROW_H - 4.f}, index % 2 == 0 ? 80 : 50);
    bg->setPosition({LIST_W / 2.f, ROW_H / 2.f});
    row->addChild(bg);

    float textX = 12.f;
    if (active) {
        if (auto* check = CCSprite::createWithSpriteFrameName("GJ_completesIcon_001.png")) {
            check->setScale(.5f);
            check->setPosition({17.f, ROW_H / 2.f});
            row->addChild(check);
            textX = 32.f;
        }
    }

    float textW = LIST_W - 190.f - textX;
    auto* titleLabel = makeLabel(title, "bigFont.fnt", textW, .5f);
    titleLabel->setPosition({textX, ROW_H * .64f});
    row->addChild(titleLabel);

    auto* subLabel = makeLabel(subtitle, "goldFont.fnt", textW + 20.f, .45f);
    subLabel->setPosition({textX, ROW_H * .28f});
    row->addChild(subLabel);

    auto* menu = CCMenu::create();
    menu->setAnchorPoint({1.f, .5f});
    menu->ignoreAnchorPointForPosition(false);
    menu->setContentSize({180.f, ROW_H});
    for (auto* b : buttons) menu->addChild(b);
    menu->setLayout(RowLayout::create()->setGap(6.f)->setAxisAlignment(AxisAlignment::End)->setAutoScale(false));
    menu->setPosition({LIST_W - 12.f, ROW_H / 2.f});
    row->addChild(menu);
    return row;
}

void fillList(ScrollLayer* list, std::vector<CCNode*> const& rows, std::string const& emptyText) {
    list->m_contentLayer->removeAllChildren();
    if (rows.empty()) {
        list->m_contentLayer->setContentSize({LIST_W, LIST_H});
        if (!emptyText.empty()) {
            auto* label = CCLabelBMFont::create(emptyText.c_str(), "bigFont.fnt");
            label->limitLabelWidth(LIST_W - 40.f, .5f, .1f);
            label->setOpacity(140);
            label->setPosition({LIST_W / 2.f, LIST_H / 2.f});
            list->m_contentLayer->addChild(label);
        }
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

// 1234567 -> "1234567", -1 -> "R1" (RobTop's song for main level 1)
std::string describeID(int id) { return id < 0 ? fmt::format("R{}", -id) : fmt::to_string(id); }

std::string describeIDs(std::vector<int> const& ids) {
    std::string out;
    for (size_t i = 0; i < ids.size() && i < 3; i++) {
        if (i) out += ", ";
        out += describeID(ids[i]);
    }
    if (ids.size() > 3) out += fmt::format(" +{}", ids.size() - 3);
    return out;
}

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

bool matchesFilter(std::string const& filter, std::string const& a, std::string const& b) {
    if (filter.empty()) return true;
    return lowercase(a).find(filter) != std::string::npos || lowercase(b).find(filter) != std::string::npos;
}

}  // namespace

// ================================================================ NongPopup (the menu)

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
    if (!Popup::init(POPUP_W, POPUP_H)) return false;
    m_key = key;
    m_widget = widget;

    this->setTitle("Nong Songs");

    std::string sub = key < 0 ? fmt::format("RobTop song #{}", -key) : fmt::format("Song ID {}", key);
    if (auto* data = NongManager::get().find(key); data && !data->defaultName.empty()) {
        sub = fmt::format("{}  -  {}", data->defaultName, sub);
    }
    m_subtitle = CCLabelBMFont::create(sub.c_str(), "goldFont.fnt");
    m_subtitle->limitLabelWidth(POPUP_W - 120.f, .5f, .1f);
    m_mainLayer->addChildAtPosition(m_subtitle, Anchor::Top, {0.f, -40.f});

    // "i" button: changelog
    auto* infoMenu = CCMenu::create();
    infoMenu->setContentSize({28.f, 28.f});
    infoMenu->addChildAtPosition(iconButton("GJ_infoIcon_001.png", .75f, [](auto) { showChangelog(); }), Anchor::Center);
    m_mainLayer->addChildAtPosition(infoMenu, Anchor::TopRight, {-20.f, -20.f});

    m_tabMenu = CCMenu::create();
    m_tabMenu->setContentSize({POPUP_W - 30.f, 30.f});
    m_mainLayer->addChildAtPosition(m_tabMenu, Anchor::Top, {0.f, -66.f});

    m_mainLayer->addChildAtPosition(panel({LIST_W + 10.f, LIST_H + 10.f}, 100), Anchor::Center, {0.f, LIST_Y});
    m_list = ScrollLayer::create({LIST_W, LIST_H});
    m_list->ignoreAnchorPointForPosition(false);
    m_mainLayer->addChildAtPosition(m_list, Anchor::Center, {0.f, LIST_Y});

    m_toolbar = CCMenu::create();
    m_toolbar->setContentSize({LIST_W, 32.f});
    m_mainLayer->addChildAtPosition(m_toolbar, Anchor::Bottom, {0.f, 42.f});

    m_status = CCLabelBMFont::create(" ", "chatFont.fnt");
    m_status->setScale(.7f);
    m_mainLayer->addChildAtPosition(m_status, Anchor::Bottom, {0.f, 16.f});

    this->schedule(schedule_selector(NongPopup::tickProgress), .1f);
    this->switchTab(Tab::ThisSong);
    return true;
}

void NongPopup::onClose(CCObject* sender) {
    // Song lists can trigger async callbacks; they all hold weak refs, so closing is always safe.
    this->unscheduleAllSelectors();
    Popup::onClose(sender);
}

void NongPopup::setLevelName(std::string const& name) {
    if (!m_subtitle || name.empty()) return;
    m_subtitle->setString(fmt::format("{}  -  RobTop song", name).c_str());
    m_subtitle->limitLabelWidth(POPUP_W - 120.f, .5f, .1f);
}

void NongPopup::setStatus(std::string const& text, ccColor3B color) {
    if (!m_status) return;
    m_status->setString(text.empty() ? " " : text.c_str());
    m_status->setColor(color);
    m_status->limitLabelWidth(POPUP_W - 40.f, .7f, .2f);
}

void NongPopup::showSpinner(bool show) {
    if (show && !m_spinner) {
        m_spinner = LoadingSpinner::create(40.f);
        m_mainLayer->addChildAtPosition(m_spinner, Anchor::Center, {0.f, LIST_Y});
    } else if (!show && m_spinner) {
        m_spinner->removeFromParent();
        m_spinner = nullptr;
    }
}

void NongPopup::refresh() {
    this->rebuildList();
    this->updateWidget();
}

void NongPopup::switchTab(Tab tab) {
    m_tab = tab;
    m_filterText.clear();
    this->buildTabs();
    this->buildToolbar();
    this->showSpinner(false);

    auto self = WeakRef(this);
    if (tab == Tab::Catalog && !IndexManager::get().catalogLoaded()) {
        this->showSpinner(true);
        fillList(m_list, {}, "");
        this->setStatus("Loading the song library...");
        IndexManager::get().loadCatalog(false, [self]() {
            if (auto p = self.lock(); p && p->m_tab == Tab::Catalog) {
                p->showSpinner(false);
                p->rebuildList();
            }
        });
        return;
    }
    if (tab == Tab::Search && !IndexManager::get().isLoaded()) {
        this->showSpinner(true);
        fillList(m_list, {}, "");
        this->setStatus("Searching song indexes (first time can take a bit)...");
        IndexManager::get().load([self]() {
            if (auto p = self.lock(); p && p->m_tab == Tab::Search) {
                p->showSpinner(false);
                p->rebuildList();
            }
        });
        return;
    }
    this->rebuildList();
}

void NongPopup::buildTabs() {
    m_tabMenu->removeAllChildren();
    struct Def { Tab tab; char const* label; };
    for (auto const& def : {Def{Tab::ThisSong, "This Song"}, Def{Tab::Catalog, "Catalog"},
                            Def{Tab::Search, "Search"}, Def{Tab::MySongs, "My Songs"}}) {
        bool selected = def.tab == m_tab;
        auto* spr = ButtonSprite::create(def.label, 90, true, "bigFont.fnt", selected ? "GJ_button_01.png" : "GJ_button_04.png", 26.f, .5f);
        spr->setScale(.85f);
        auto tab = def.tab;
        auto* btn = CCMenuItemExt::createSpriteExtra(spr, [this, tab](auto) {
            if (m_tab != tab && !m_busy) this->switchTab(tab);
        });
        m_tabMenu->addChild(btn);
    }
    m_tabMenu->setLayout(RowLayout::create()->setGap(6.f)->setAutoScale(true));
    handleTouchPriority(this, true);
}

void NongPopup::buildToolbar() {
    m_toolbar->removeAllChildren();
    if (m_filter) {
        m_filter->removeFromParent();
        m_filter = nullptr;
    }
    auto self = WeakRef(this);

    switch (m_tab) {
        case Tab::ThisSong:
            m_toolbar->addChild(textButton("Add File", "GJ_button_01.png", .7f, [this](auto) { this->onPickFile(); }));
            m_toolbar->addChild(textButton("Add Link", "GJ_button_02.png", .7f, [this](auto) { this->onAddUrl(); }));
            break;
        case Tab::Catalog: {
            m_filter = TextInput::create(260.f, "Search by name or artist");
            m_filter->setCommonFilter(CommonFilter::Any);
            m_filter->setScale(.8f);
            m_filter->setCallback([self](std::string const& text) {
                if (auto p = self.lock()) {
                    p->m_filterText = lowercase(text);
                    p->rebuildList();
                }
            });
            m_mainLayer->addChildAtPosition(m_filter, Anchor::Bottom, {-40.f, 42.f});
            auto* reload = textButton("Reload", "GJ_button_04.png", .6f, [this](auto) {
                if (m_busy) return;
                this->showSpinner(true);
                this->setStatus("Reloading the song library...");
                IndexManager::get().loadCatalog(true, [self = WeakRef(this)]() {
                    if (auto p = self.lock(); p && p->m_tab == Tab::Catalog) {
                        p->showSpinner(false);
                        p->rebuildList();
                    }
                });
            });
            m_toolbar->addChild(reload);
            m_toolbar->setLayout(RowLayout::create()->setAxisAlignment(AxisAlignment::End)->setAutoScale(false));
            handleTouchPriority(this, true);
            return;
        }
        case Tab::Search:
            m_toolbar->addChild(textButton("Reload", "GJ_button_04.png", .6f, [this](auto) {
                if (m_busy) return;
                this->showSpinner(true);
                this->setStatus("Reloading song indexes...");
                IndexManager::get().reload([self = WeakRef(this)]() {
                    if (auto p = self.lock(); p && p->m_tab == Tab::Search) {
                        p->showSpinner(false);
                        p->rebuildList();
                    }
                });
            }));
            break;
        case Tab::MySongs:
            break;
    }
    m_toolbar->setLayout(RowLayout::create()->setGap(10.f)->setAutoScale(false));
    handleTouchPriority(this, true);
}

void NongPopup::rebuildList() {
    std::string emptyText;
    std::vector<CCNode*> rows;
    switch (m_tab) {
        case Tab::ThisSong: rows = this->thisSongRows(); break;
        case Tab::Catalog: rows = this->catalogRows(emptyText); break;
        case Tab::Search: rows = this->searchRows(emptyText); break;
        case Tab::MySongs: rows = this->mySongsRows(emptyText); break;
    }
    fillList(m_list, rows, emptyText);
    handleTouchPriority(this, true);
}

// ---------------------------------------------------------------- This Song

std::vector<CCNode*> NongPopup::thisSongRows() {
    auto& mgr = NongManager::get();
    auto* data = mgr.find(m_key);
    auto const* active = mgr.activeNong(m_key);
    std::vector<CCNode*> rows;

    // The level's own song
    {
        std::vector<CCNode*> buttons;
        if (active) {
            buttons.push_back(textButton("Use", "GJ_button_01.png", .6f, [this](auto) {
                NongManager::get().setActive(m_key, "");
                this->refresh();
            }));
        } else {
            buttons.push_back(tagButton("Playing", .6f));
        }
        std::string name = data && !data->defaultName.empty() ? data->defaultName : "Original song";
        std::string sub = data && !data->defaultArtist.empty() ? data->defaultArtist + "  -  Original" : "The level's own song";
        rows.push_back(makeRow(0, name, sub, buttons, !active));
    }

    int index = 1;
    if (data) {
        for (auto const& n : data->nongs) {
            bool exists = asp::fs::exists(mgr.pathFor(m_key, n));
            bool isActive = active && active->id == n.id;
            std::vector<CCNode*> buttons;
            if (isActive) buttons.push_back(tagButton("Playing", .6f));
            else if (exists) {
                buttons.push_back(textButton("Use", "GJ_button_01.png", .6f, [this, id = n.id](auto) {
                    NongManager::get().setActive(m_key, id);
                    this->refresh();
                }));
            }
            buttons.push_back(iconButton("GJ_trashBtn_001.png", .6f, [this, id = n.id, name = n.name](auto) {
                this->confirmDelete(m_key, id, name);
            }));

            std::string sub = fmt::format("{}  -  {}", n.artist, sourceLabel(n.source));
            if (!exists) sub = "File missing  -  delete and add it again";
            else if (n.startOffset > 0) sub += fmt::format("  -  starts at {:.1f}s", n.startOffset / 1000.f);
            rows.push_back(makeRow(index++, n.name, sub, buttons, isActive));
        }
    }

    size_t count = data ? data->nongs.size() : 0;
    this->setStatus(count == 0 ? "No NONGs yet. Add a file or link, or check the Catalog and Search tabs."
                               : fmt::format("{} NONG{} for this song", count, count == 1 ? "" : "s"));
    return rows;
}

// ---------------------------------------------------------------- Catalog

std::vector<CCNode*> NongPopup::catalogRows(std::string& emptyText) {
    auto& index = IndexManager::get();
    std::vector<CCNode*> rows;
    if (!index.catalogLoaded()) {
        emptyText = "Couldn't load the library - tap Reload";
        this->setStatus(index.catalogError().empty() ? "Couldn't reach the song library." : index.catalogError(), {255, 120, 120});
        return rows;
    }

    auto& mgr = NongManager::get();
    auto const& catalog = index.catalog();
    size_t matches = 0;
    for (auto it = catalog.rbegin(); it != catalog.rend(); ++it) {  // newest first
        auto const& entry = *it;
        if (!matchesFilter(m_filterText, entry.song.name, entry.song.artist)) continue;
        matches++;
        if (rows.size() >= MAX_ROWS) continue;

        bool forThisSong = std::ranges::find(entry.songIDs, m_key) != entry.songIDs.end();
        bool haveAll = std::ranges::all_of(entry.songIDs, [&](int id) { return mgr.hasNongFromUrl(id, entry.song.url); });
        std::vector<CCNode*> buttons;

        if (m_key != 0 && !forThisSong) {
            if (mgr.hasNongFromUrl(m_key, entry.song.url)) buttons.push_back(tagButton("Added", .55f));
            else buttons.push_back(textButton("Use here", "GJ_button_02.png", .55f, [this, entry](auto) {
                this->download(entry.song, {m_key}, "catalog");
            }));
        }
        if (haveAll) buttons.push_back(tagButton("Got it", .55f));
        else buttons.push_back(textButton("Get", "GJ_button_01.png", .55f, [this, entry](auto) {
            this->download(entry.song, entry.songIDs, "catalog");
        }));

        std::string sub = fmt::format("{}  -  for {}", entry.song.artist, describeIDs(entry.songIDs));
        rows.push_back(makeRow(static_cast<int>(rows.size()), entry.song.name, sub, buttons, forThisSong && haveAll));
    }

    emptyText = catalog.empty() ? "The library is empty for now" : "No songs match your search";
    std::string status = catalog.empty() ? "" :
        matches > MAX_ROWS ? fmt::format("Showing {} of {} songs - search to narrow it down", MAX_ROWS, matches)
                           : fmt::format("{} song{}", matches, matches == 1 ? "" : "s");
    if (index.catalogFromCache()) status += "  (offline - saved list)";
    this->setStatus(status, index.catalogFromCache() ? ccColor3B{255, 210, 120} : ccColor3B{255, 255, 255});
    return rows;
}

// ---------------------------------------------------------------- Search

std::vector<CCNode*> NongPopup::searchRows(std::string& emptyText) {
    auto& index = IndexManager::get();
    std::vector<CCNode*> rows;
    if (!index.isLoaded()) {
        emptyText = "Couldn't load song indexes - tap Reload";
        this->setStatus(index.lastError().empty() ? "Check your connection." : index.lastError(), {255, 120, 120});
        return rows;
    }
    auto const* songs = index.songsFor(m_key);
    if (!songs || songs->empty()) {
        emptyText = "No songs found for this song ID";
        this->setStatus("Try the Catalog tab, or add your own file or link.");
        return rows;
    }

    auto& mgr = NongManager::get();
    for (auto const& song : *songs) {
        if (rows.size() >= MAX_ROWS) break;
        std::vector<CCNode*> buttons;
        bool have = mgr.hasNongFromUrl(m_key, song.url);
        if (have) buttons.push_back(tagButton("Got it", .55f));
        else buttons.push_back(textButton("Get", "GJ_button_01.png", .55f, [this, song](auto) {
            this->download(song, {m_key}, "index");
        }));
        rows.push_back(makeRow(static_cast<int>(rows.size()), song.name, fmt::format("{}  -  {}", song.artist, song.indexName), buttons));
    }
    this->setStatus(fmt::format("{} song{} found", songs->size(), songs->size() == 1 ? "" : "s"));
    return rows;
}

// ---------------------------------------------------------------- My Songs

std::vector<CCNode*> NongPopup::mySongsRows(std::string& emptyText) {
    auto& mgr = NongManager::get();
    std::vector<std::pair<int, Nong const*>> items;
    for (auto const& [key, data] : mgr.all()) {
        for (auto const& n : data.nongs) items.emplace_back(key, &n);
    }
    std::ranges::sort(items, [](auto const& a, auto const& b) {
        return a.first != b.first ? a.first > b.first : a.second->name < b.second->name;
    });

    std::vector<CCNode*> rows;
    for (auto const& [key, n] : items) {
        if (rows.size() >= MAX_ROWS * 2) break;
        auto const* active = mgr.activeNong(key);
        bool isActive = active && active->id == n->id;
        std::vector<CCNode*> buttons;
        if (isActive) buttons.push_back(tagButton("Playing", .55f));
        else buttons.push_back(textButton("Use", "GJ_button_01.png", .55f, [this, key, id = n->id](auto) {
            NongManager::get().setActive(key, id);
            this->refresh();
        }));
        buttons.push_back(iconButton("GJ_trashBtn_001.png", .55f, [this, key, id = n->id, name = n->name](auto) {
            this->confirmDelete(key, id, name);
        }));
        std::string sub = fmt::format("for {}  -  {}", key < 0 ? fmt::format("RobTop song R{}", -key) : fmt::format("song {}", key), n->artist);
        rows.push_back(makeRow(static_cast<int>(rows.size()), n->name, sub, buttons, isActive));
    }
    emptyText = "You haven't added any NONGs yet";
    this->setStatus(items.empty() ? "" : fmt::format("{} NONG{} on this device", items.size(), items.size() == 1 ? "" : "s"));
    return rows;
}

// ---------------------------------------------------------------- actions

void NongPopup::updateWidget() {
    auto widget = m_widget.lock();
    if (!widget || !widget->m_songInfoObject) return;
    auto& mgr = NongManager::get();
    int key = NongManager::keyFor(widget->m_songInfoObject->m_songID, widget->m_isRobtopSong);
    if (key != m_key) return;  // the widget moved on to another song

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

void NongPopup::confirmDelete(int key, std::string id, std::string name) {
    createQuickPopup(
        "Delete NONG", fmt::format("Delete <cy>{}</c>? The song file is removed from this device.", name), "Cancel", "Delete",
        [self = WeakRef(this), key, id](FLAlertLayer*, bool yes) {
            if (!yes) return;
            NongManager::get().remove(key, id);
            if (auto popup = self.lock()) popup->refresh();
        }
    );
}

void NongPopup::download(IndexSong song, std::vector<int> targets, std::string source) {
    if (m_busy) {
        Notification::create("Wait for the current download to finish", NotificationIcon::Warning)->show();
        return;
    }
    m_busy = true;
    m_downloadName = song.name;
    m_progress = std::make_shared<DownloadProgress>();
    this->setStatus(fmt::format("Downloading {}... 0%", song.name));

    downloadSong(song.url, m_progress, [self = WeakRef(this), song, targets, source](Result<asp::fs::Path> result) {
        auto popup = self.lock();
        if (popup) popup->m_busy = false;
        if (!result) {
            if (popup) popup->setStatus("Download failed", {255, 120, 120});
            FLAlertLayer::create("Download failed", result.unwrapErr(), "OK")->show();
            return;
        }

        // One download, registered for every song ID it's for (copied for the extras).
        auto& mgr = NongManager::get();
        auto downloaded = result.unwrap();
        std::optional<asp::fs::Path> firstCopy;
        for (int target : targets) {
            if (mgr.hasNongFromUrl(target, song.url)) continue;
            auto added = firstCopy
                ? mgr.addFile(target, *firstCopy, false, song.name, song.artist, song.startOffset, source, song.url, true)
                : mgr.addFile(target, downloaded, true, song.name, song.artist, song.startOffset, source, song.url, true);
            if (!added) {
                FLAlertLayer::create("Error", added.unwrapErr(), "OK")->show();
                break;
            }
            if (!firstCopy) firstCopy = mgr.pathFor(target, added.unwrap());
        }
        if (!firstCopy) (void)asp::fs::removeFile(downloaded);

        Notification::create(fmt::format("{} is ready", song.name), NotificationIcon::Success)->show();
        if (popup) popup->refresh();
    });
}

void NongPopup::tickProgress(float) {
    if (m_busy && m_progress) {
        this->setStatus(fmt::format("Downloading {}... {}%", m_downloadName, static_cast<int>(m_progress->value * 100.f)));
    }
}

void NongPopup::onAddUrl() {
    auto self = WeakRef(this);
    if (auto* add = AddNongPopup::create(m_key, std::nullopt, "", [self]() {
            if (auto p = self.lock()) p->refresh();
        })) {
        add->show();
    }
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

// ================================================================ AddNongPopup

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
    auto addInput = [&](std::string placeholder, CommonFilter filter, float x = 0.f, float width = 250.f) {
        auto* input = TextInput::create(width, std::move(placeholder));
        input->setCommonFilter(filter);
        input->setMaxCharCount(filter == CommonFilter::Uint ? 8 : 100);
        input->setScale(.85f);
        m_mainLayer->addChildAtPosition(input, Anchor::Center, {x, y});
        y -= 32.f;
        return input;
    };

    if (!fileMode) {
        m_urlInput = addInput("Direct link to an audio file", CommonFilter::Any, -24.f, 200.f);
        m_urlInput->setMaxCharCount(1000);  // links can be long

        auto* pasteMenu = CCMenu::create();
        pasteMenu->setContentSize({40.f, 30.f});
        auto* paste = textButton("Paste", "GJ_button_04.png", .45f, [this](auto) {
            m_urlInput->setString(clipboard::read());
        });
        pasteMenu->addChildAtPosition(paste, Anchor::Center);
        m_mainLayer->addChildAtPosition(pasteMenu, Anchor::Center, {118.f, y + 32.f});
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


}  // namespace nong
