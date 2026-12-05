#include <Geode/DefaultInclude.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/binding/GJBaseGameLayer.hpp>
#include "../core/ghost_manager.hpp"
#include "../core/globals.hpp"
#include <chrono>

using namespace geode::prelude;

class $modify(GJBaseGameLayerHook, GJBaseGameLayer) {
    static void onModify(auto& self) {
        if (!self.setHookPriorityPre("GJBaseGameLayer::update", Priority::First)) {
            log::warn("Failed to set hook priority for GJBaseGameLayer::update");
        }
    }
    void update(float p0) {
        // log::info("[GJBaseGameLayer] update {}", p0);
        Ghosts::I().sampleRecordingSpeed(this);
        GJBaseGameLayer::update(p0);
        Ghosts::I().setdisablePlayerMove(false);
        // log::info("[postUpdate]");
        //const auto t0 = std::chrono::steady_clock::now();
        auto& G = Ghosts::I();
        if (auto* pl = typeinfo_cast<PlayLayer*>(this)) {
            if (G.shouldHandlePlayLayer(pl)) {
                G.postUpdate();
            }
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
