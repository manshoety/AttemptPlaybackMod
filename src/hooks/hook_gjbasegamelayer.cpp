#include <Geode/DefaultInclude.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/binding/GJBaseGameLayer.hpp>
#include <Geode/modify/GJEffectManager.hpp>
#include "../core/ghost_manager.hpp"
#include "../core/globals.hpp"
#include <chrono>

using namespace geode::prelude;

class $modify(GJBaseGameLayerHook, GJBaseGameLayer) {
    struct Fields {
        Ref<CCNode> m_hiddenRunInfoWidget = nullptr;
    };

    void updateRunInfoReplayVisibility_(PlayLayer* pl, bool hide) {
        auto& hidden = m_fields->m_hiddenRunInfoWidget;
        if (!hide && !hidden) return;

        auto* widget = pl->getChildByID("mat.run-info/RunInfoWidget");
        if (hidden && (!hide || hidden.data() != widget)) {
            if (hidden.data() == widget) {
                auto* runInfo = Loader::get()->getLoadedMod("mat.run-info");
                widget->setVisible(runInfo && runInfo->getSettingValue<bool>("enabled") &&
                    (pl->m_isPracticeMode || pl->m_isTestMode));
            }
            hidden = nullptr;
        }

        if (hide && widget) {
            hidden = widget;
            widget->setVisible(false);
        }
    }

    static void onModify(auto& self) {
        if (!self.setHookPriorityPre("GJBaseGameLayer::update", Priority::First)) {
            log::warn("Failed to set hook priority for GJBaseGameLayer::update");
        }
    }
    void update(float p0) {
        // log::info("[GJBaseGameLayer] update {}", p0);
        Ghosts::I().sampleRecordingSpeed(this);
        const bool trackReplayDisplacement = Ghosts::I().isBotActive() && Ghosts::I().beginReplayDisplacementUpdate(this);
        GJBaseGameLayer::update(p0);
        if (trackReplayDisplacement) Ghosts::I().endReplayDisplacementUpdate();
        Ghosts::I().setdisablePlayerMove(false);
        // log::info("[postUpdate]");
        //const auto t0 = std::chrono::steady_clock::now();
        auto& G = Ghosts::I();
        if (auto* pl = typeinfo_cast<PlayLayer*>(this)) {
            if (G.shouldHandlePlayLayer(pl)) {
                G.postUpdate();
            }
            updateRunInfoReplayVisibility_(pl, G.shouldHandlePlayLayer(pl) && G.isBotActive());
        }
        //log::info("took {:.3f} ms", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    }

    //void cameraMoveY(float value, float duration, float rate, bool force) {
    //    log::info("cameraMoveY: value: {}, duration: {}, rate: {}, force: {}", value, duration, rate, force);
    //    GJBaseGameLayer::cameraMoveY(value, duration, rate, force);
    //}

    //void handleButton(bool down, int button, bool isPlayer1) {
        //log::info("[GJBaseGameLayer] handleButton: down {}, button {}", down, button);
        //if (button==1) {
        //    if (isPlayer1) Ghosts::I().setP1Hold(down);
        //    else Ghosts::I().setP2Hold(down);
        //}
    //    GJBaseGameLayer::handleButton(down, button, isPlayer1);
    //}
};

class $modify(APForceReplayDisplacement, GJEffectManager) {
    void prepareMoveActions(float dt, bool intermediate) {
        auto& G = Ghosts::I();
        if (auto* pl = G.isBotActive() ? G.getPlayLayer() : nullptr; pl && pl->m_effectManager == this) {
            G.forceReplayDisplacement(m_unk780, m_unk784); // x and y offsets
        }
        GJEffectManager::prepareMoveActions(dt, intermediate);
    }
};
