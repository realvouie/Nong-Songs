// Adds the Nong Songs button to the main level select screen (Stereo Madness, Back On Track...),
// so RobTop's songs can be swapped too. They have no song box like online levels do.

#include <Geode/Geode.hpp>
#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/binding/BoomScrollLayer.hpp>
#include <Geode/binding/GJGameLevel.hpp>
#include <Geode/binding/LevelTools.hpp>
#include <Geode/binding/SongInfoObject.hpp>
#include <Geode/modify/LevelSelectLayer.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>

#include "../NongManager.hpp"
#include "../Startup.hpp"
#include "../ui/Popups.hpp"

using namespace geode::prelude;
using nong::NongManager;

class $modify(NSLevelSelect, LevelSelectLayer) {
    bool init(int page) {
        if (!LevelSelectLayer::init(page)) return false;
        if (nong::isDormant()) return true;

        auto winSize = CCDirector::get()->getWinSize();
        CCNode* spr = CircleButtonSprite::createWithSpriteFrameName("GJ_playMusicBtn_001.png", .55f, CircleBaseColor::Pink);
        if (!spr) spr = ButtonSprite::create("NONG", "bigFont.fnt", "GJ_button_02.png", .6f);  // never crash on a missing texture
        spr->setScale(.75f);
        auto* btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(NSLevelSelect::onNongSongs));
        btn->setID("nong-button"_spr);

        auto* menu = CCMenu::create();
        menu->setID("nong-menu"_spr);
        menu->setContentSize(btn->getScaledContentSize());
        menu->ignoreAnchorPointForPosition(false);
        menu->addChildAtPosition(btn, Anchor::Center);
        // Right edge, just above the "next page" arrow.
        menu->setPosition({winSize.width - 28.f, winSize.height / 2.f + 58.f});
        menu->setZOrder(10);
        this->addChild(menu);
        return true;
    }

    // The main level on the page that's currently showing, or nullptr (The Tower / coming soon).
    GJGameLevel* currentLevel() {
        if (!m_scrollLayer || !m_scrollLayer->m_dynamicObjects) return nullptr;
        auto* objects = m_scrollLayer->m_dynamicObjects;
        int count = static_cast<int>(objects->count());
        if (count == 0) return nullptr;
        int index = ((m_scrollLayer->m_page % count) + count) % count;
        auto* level = typeinfo_cast<GJGameLevel*>(objects->objectAtIndex(index));
        if (!level) return nullptr;
        int id = level->m_levelID.value();
        if (id <= 0 || level->m_audioTrack < 0) return nullptr;
        return level;
    }

    void onNongSongs(CCObject*) {
        auto* level = this->currentLevel();
        if (!level) {
            FLAlertLayer::create("Nong Songs", "This page doesn't have a song to swap.", "OK")->show();
            return;
        }
        int track = level->m_audioTrack;
        int key = NongManager::keyFor(track, true);

        // Remember RobTop's title and artist before any NONG renames them.
        auto& mgr = NongManager::get();
        if (!mgr.activeNong(key)) {
            if (auto* song = LevelTools::getSongObject(track)) {
                mgr.captureDefaults(key, song->m_songName, song->m_artistName);
            } else {
                mgr.captureDefaults(key, LevelTools::getAudioTitle(track), "RobTop");
            }
        }

        if (auto* popup = nong::NongPopup::create(key, nullptr)) {
            popup->setLevelName(level->m_levelName);
            popup->show();
        }
    }
};
