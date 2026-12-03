// Adds the Nong Songs button to the song box on level pages and in the editor.

#include <Geode/Geode.hpp>
#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/binding/CustomSongWidget.hpp>
#include <Geode/binding/SongInfoObject.hpp>
#include <Geode/modify/CustomSongWidget.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>

#include "../NongManager.hpp"
#include "../Startup.hpp"
#include "../ui/Popups.hpp"

using namespace geode::prelude;
using nong::NongManager;

class $modify(NSSongWidget, CustomSongWidget) {
    struct Fields {
        CCMenu* menu = nullptr;
    };

    int nongKey() {
        if (!m_songInfoObject) return 0;
        return NongManager::keyFor(m_songInfoObject->m_songID, m_isRobtopSong);
    }

    bool init(
        SongInfoObject* songInfo, CustomSongDelegate* delegate, bool showSongSelect, bool showPlayMusic,
        bool showDownload, bool isRobtopSong, bool unk, bool isMusicLibrary, int unkInt, bool showFavorite,
        bool showUsage
    ) {
        if (!CustomSongWidget::init(
                songInfo, delegate, showSongSelect, showPlayMusic, showDownload, isRobtopSong, unk, isMusicLibrary,
                unkInt, showFavorite, showUsage
            )) {
            return false;
        }
        // Music library cells are tiny list rows; the button only goes on the full song box.
        // Hidden while Jukebox is running (Nong Songs is dormant then).
        if (!isMusicLibrary && !nong::isDormant()) this->addNongButton();
        return true;
    }

    void addNongButton() {
        if (m_fields->menu || !m_songLabel) return;

        CCNode* spr = CircleButtonSprite::createWithSpriteFrameName("GJ_playMusicBtn_001.png", .55f, CircleBaseColor::Pink);
        if (!spr) spr = ButtonSprite::create("NONG", "bigFont.fnt", "GJ_button_02.png", .6f);  // never crash on a missing texture
        spr->setScale(.55f);
        auto* btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(NSSongWidget::onNongButton));
        btn->setID("nong-button"_spr);

        auto* menu = CCMenu::create();
        menu->setID("nong-menu"_spr);
        menu->ignoreAnchorPointForPosition(false);
        menu->setContentSize(btn->getScaledContentSize());
        menu->addChildAtPosition(btn, Anchor::Center);
        if (m_buttonMenu) menu->setTouchPriority(m_buttonMenu->getTouchPriority());

        menu->setZOrder(10);
        this->addChild(menu);
        m_fields->menu = menu;
        this->placeNongButton();
    }

    // Left of the song title, vertically centred on it, so it never covers the text.
    // (The title's left edge moves with its anchor/length, so measure it each time.)
    void placeNongButton() {
        auto* menu = m_fields->menu;
        if (!menu || !m_songLabel) return;
        CCNode* anchorNode = (m_ncsLogo && m_ncsLogo->isVisible()) ? static_cast<CCNode*>(m_ncsLogo) : m_songLabel;
        auto box = anchorNode->boundingBox();
        float half = menu->getContentSize().width / 2.f;
        menu->setPosition({box.getMinX() - half - 4.f, box.getMidY()});
    }

    void updateSongInfo() {
        CustomSongWidget::updateSongInfo();
        this->placeNongButton();
    }

    void onNongButton(CCObject*) {
        if (!m_songInfoObject) return;
        int key = this->nongKey();
        if (key == 0) {
            FLAlertLayer::create("Nong Songs", "Pick a song first.", "OK")->show();
            return;
        }

        // Remember the real title/artist before any NONG renames it.
        auto& mgr = NongManager::get();
        if (!mgr.activeNong(key)) mgr.captureDefaults(key, m_songInfoObject->m_songName, m_songInfoObject->m_artistName);

        if (auto* popup = nong::NongPopup::create(key, this)) {
            popup->setZOrder(106);
            popup->show();
        }
    }

    void deleteSong() {
        // Deleting the original must never delete the active NONG file.
        NongManager::get().m_bypass++;
        CustomSongWidget::deleteSong();
        NongManager::get().m_bypass--;
    }
};
