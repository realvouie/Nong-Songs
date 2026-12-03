// Adds the Nong Songs button to the song box on level pages and in the editor.

#include <Geode/Geode.hpp>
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

        auto* spr = CircleButtonSprite::createWithSpriteFrameName("GJ_playMusicBtn_001.png", .55f, CircleBaseColor::Pink);
        spr->setScale(.55f);
        auto* btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(NSSongWidget::onNongButton));
        btn->setID("nong-button"_spr);

        auto* menu = CCMenu::create();
        menu->setID("nong-menu"_spr);
        menu->ignoreAnchorPointForPosition(false);
        menu->setContentSize(btn->getScaledContentSize());
        menu->addChildAtPosition(btn, Anchor::Center);
        if (m_buttonMenu) menu->setTouchPriority(m_buttonMenu->getTouchPriority());

        // Just above the start of the song title (or the NCS logo when it is shown).
        CCPoint pos = (m_ncsLogo && m_ncsLogo->isVisible()) ? m_ncsLogo->getPosition() : m_songLabel->getPosition();
        menu->setPosition(pos + CCPoint{-9.f, 13.f});
        menu->setZOrder(10);
        this->addChild(menu);
        m_fields->menu = menu;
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
