#include <Geode/DefaultInclude.hpp>
#include <Geode/cocos/CCScheduler.h>
#include <Geode/modify/CCScheduler.hpp>
#include "../core/globals.hpp"
#include "../core/ghost_manager.hpp"
#include <Geode/cocos/CCDirector.h>
#include <Geode/loader/Log.hpp>

using namespace geode::prelude;

// dankmeme01 is goated for this (allows WAY faster player object creation)
class $modify(CCScheduler) {
    void update(float dt) {
        if (this == CCDirector::sharedDirector()->getScheduler()) {
            Ghosts::I().pumpStorageRecoveryPopup();
        }
        CCScheduler::update(dt);
    }

    void scheduleUpdateForTarget(CCObject* pTarget, int nPriority, bool bPaused) {
        if (g_disableUpdate && pTarget && typeinfo_cast<CCParticleSystem*>(pTarget))
            return;

        CCScheduler::scheduleUpdateForTarget(pTarget, nPriority, bPaused);
    }
};
