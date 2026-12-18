#include "playback_mod_menu_popup.hpp"
#include "../core/geode6_binding_compat.hpp"

#include <Geode/Geode.hpp>
#include <UIBuilder.hpp>
#include "animated_switch.hpp"
#include "ghost_preview_stuff.hpp"
#include "inset_world_view.hpp"
#include "../core/random_color_ids.hpp"
#include "color_selector_popup.hpp"
#include "ghost_settings_popup.hpp"
#include "tabbed_settings_popup.hpp"
#include "attempt_manager_popup.hpp"
#include "../core/types.hpp"
#include "../utils/ui_utils.hpp"

#include <algorithm>
#include <filesystem>
#include <cmath>
#include <sstream>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <cctype>
#include <iomanip>
#include <type_traits>
#include <utility>
#include <sstream>
#include <iomanip>
#include <numeric>
#include <algorithm>

using namespace geode::prelude;
using namespace cocos2d;
using namespace cocos2d::extension;

namespace replay_ui_detail {
    inline bool getFallbackFlag() {
        return Mod::get()->getSavedValue<bool>("apx-replay-ui-active");
    }

    inline void setFallbackFlag(bool v) {
        Mod::get()->setSavedValue("apx-replay-ui-active", v);
    }

    inline bool isReplayingRuntime() {
        auto& G = Ghosts::I();
        return G.isReplaying();
    }

    inline void stopReplayRuntime() {
        auto& G = Ghosts::I();
        G.stopReplay();
        G.restartLevel();
        G.setRecordingEnabled(true);
        Mod::get()->setSavedValue("recording-runtime", true);
        G.setActiveGhostsInvisible();
    }

    inline PlaybackModMenu* findPlaybackMenu() {
        if (auto* scene = CCDirector::sharedDirector()->getRunningScene()) {
            return typeinfo_cast<PlaybackModMenu*>(
                scene->getChildByIDRecursive("playbackModMenu-popup"_spr)
            );
        }
        return nullptr;
    }
}

namespace {
    constexpr float kPopupW = attemptplayback::ui::popup_layout::Large.width;
    constexpr float kPopupH = attemptplayback::ui::popup_layout::Large.height;
    constexpr float kGhostPreviewW = 244.f;
    constexpr float kGhostPreviewH = 48.f;
    constexpr float kGhostPreviewY = 46.5f;
    constexpr float kReplayDialogW = attemptplayback::ui::popup_layout::ReplayDialog.width;
    constexpr float kReplayDialogH = attemptplayback::ui::popup_layout::ReplayDialog.height;
    constexpr float kPracticeRunGapTolerance = 2.f;
    constexpr float kPracticeToolbarButtonW = 88.f;
    constexpr float kPracticeToolbarButtonH = 20.f;
    constexpr float kPracticeRowW = 320.f;
    constexpr float kPracticeSelectX = -115.f;
    constexpr float kPracticeStartX = -42.f;
    constexpr float kPracticeEndX = 32.f;
    constexpr float kPracticeAttemptsX = 112.f;
    constexpr float kPlaybackSettingsW = attemptplayback::ui::popup_layout::Compact.width;
    constexpr float kPlaybackSettingsH = attemptplayback::ui::popup_layout::Compact.height;

    static constexpr size_t kPlayerObjectBytes = 0.45 * 1024 * 1024; // I think it's around this amount but who knows
}

template <class T>static void showPopupNoElasticity_(T* popup) {
    if (!popup) return;
    popup->m_noElasticity = true;
    popup->show();
}

PlaybackModMenu* PlaybackModMenu::create() {
    auto ret = new PlaybackModMenu();
    if (ret && ret->init(kPopupW, kPopupH)) {
        ret->autorelease();
        return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
}


bool PlaybackModMenu::init(float width, float height) {
    if (!LayoutPopup::init(width, height))
        return false;
    this->setID("playbackModMenu-popup"_spr);

    setTitle("");

    useFullscreenGradient({40, 84, 220});

    buildTemplateUI_();

    refreshToggles_();

    int v = 255;
    auto* mod = Mod::get();
    if (mod->hasSavedValue("ghost-opacity"))
        v = (int)mod->getSavedValue<int64_t>("ghost-opacity");
    v = std::clamp(v, 0, 255);

    if (m_opacitySlider) {
        m_opacitySlider->setValue(v / 255.f);
    }
    if (m_opacityLabel) {
        m_opacityLabel->setString(("Ghost Opacity (" + std::to_string((int)(v/2.55)) + "%)").c_str());
    }
    Ghosts::I().setOpacityVar((GLubyte)v);

    cacheReplayButtons_();
    m_lastReplayingState = queryIsReplaying_();
    refreshReplayButtons_();

    this->scheduleUpdate();

    return true;
}

void PlaybackModMenu::syncUIFromRuntime() {
    refreshToggles_();

    int v = 255;
    auto* mod = Mod::get();
    if (mod->hasSavedValue("ghost-opacity"))
        v = (int)mod->getSavedValue<int64_t>("ghost-opacity");

    v = std::clamp(v, 0, 255);

    if (m_opacitySlider) m_opacitySlider->setValue(v / 255.f);
    if (m_opacityLabel)  m_opacityLabel->setString(("Ghost Opacity (" + std::to_string((int)(v/2.55)) + "%)").c_str());

    if (m_distanceSlider) {
        m_distanceSlider->setValue(std::clamp(Ghosts::I().getGhostDistance() / 174.f, 0.f, 1.f));
    }
    refreshPreview_();
    cacheReplayButtons_();
    refreshReplayButtons_();
}

CCMenuItemToggler* mkToggler(CCObject* target, SEL_MenuHandler sel) {
    auto* toggler = attemptplayback::ui::AnimatedSwitch::create(target, sel);
    attemptplayback::bindingcompat::setToggleSizeMult(toggler, kPopupButtonSizeMult);
    return toggler;
}

void PlaybackModMenu::buildTemplateUI_() {
    m_mainLayer->setLayout(AnchorLayout::create());

    auto* root = CCNode::create();
    root->setPosition(m_mainLayer->getContentSize() * 0.5f);
    m_mainLayer->addChild(root);

    auto addLabel = [root](const char* text, float x, float y, float scale,
                           ccColor3B color = {255, 255, 255}) {
        auto* label = CCLabelBMFont::create(text, "bigFont.fnt");
        label->setPosition({x, y});
        label->setScale(scale);
        label->setColor(color);
        root->addChild(label);
        return label;
    };

    auto addPanel = [root](float x, float y, float w, float h) {
        auto* bg = CCScale9Sprite::create("square02b_001.png");
        if (!bg) return;
        bg->setContentSize({w, h});
        bg->setColor({136, 70, 39});
        bg->setOpacity(255);
        bg->setPosition({x, y});
        root->addChild(bg, -1);
    };

    addLabel("Attempt Playback Mod", 0.f, 140.f, 1.f);
    auto* version = addLabel(
        fmt::format("Beta v{}", Mod::get()->getVersion().toNonVString()).c_str(),
        195.f, 136.f, 0.475f
    );
    version->setAnchorPoint({0.f, 0.5f});

    auto* menu = CCMenu::create();
    menu->setPosition({0.f, 0.f});
    root->addChild(menu, 5);

    auto addButton = [this, menu](const char* text, SEL_MenuHandler callback,
                                  const char* id, float x, float y, float w,
                                  float h, const char* texture, float labelScale, float textOffsetX=0.f) {
        auto* button = createTextButton_(
            this, texture, text, callback, id, {x, y}, w, h,
            1.f, labelScale, kPopupBigButtonSizeMult, textOffsetX
        ).collect();
        menu->addChild(button);
        return button;
    };

    auto* replayMenu = CCMenu::create();
    replayMenu->setID("playbackButtonsRow"_spr);
    replayMenu->setPosition({0.f, 0.f});
    root->addChild(replayMenu, 6);

    // Replay Best
    auto* replayBestButton = createTextButton_(
        this,
        "GJ_button_01.png",
        "Replay Best",
        menu_selector(PlaybackModMenu::onReplayBest),
        "replay-best-button"_spr,
        {-141.f, 86.f},
        252.f,
        45.f,
        1.f,
        0.69f,
        kPopupBigButtonSizeMult
    ).collect();

    replayMenu->addChild(replayBestButton);

    if (auto* frame = CCSpriteFrameCache::sharedSpriteFrameCache()->spriteFrameByName("GJ_featuredIcon_001.png")) {
        auto* icon = CCSprite::createWithSpriteFrame(frame);
        icon->setPosition({29.f, 22.5f});
        icon->setScale(std::min(1.30f, 34.f / std::max(1.f, icon->getContentSize().height)));

        if (auto* visual = replayBestButton->getNormalImage()) {
            visual->addChild(icon, 2);
            if (auto* label = findLabelRecursive(visual)) {
                label->setPositionX(label->getPositionX() + 15.f);
            }
        }
    }

    // Replay Practice
    auto* replayPracticeButton = createTextButton_(
        this,
        "GJ_button_02.png",
        "Replay Practice",
        menu_selector(PlaybackModMenu::onReplayPractice),
        "replay-practice-button"_spr,
        {-141.f, 35.f},
        252.f,
        45.f,
        1.f,
        0.65f,
        kPopupBigButtonSizeMult
    ).collect();

    replayMenu->addChild(replayPracticeButton);

    if (auto* frame = CCSpriteFrameCache::sharedSpriteFrameCache()->spriteFrameByName("checkpoint_01_001.png")) {
        auto* icon = CCSprite::createWithSpriteFrame(frame);
        icon->setPosition({17.f, 22.5f});
        icon->setScale(std::min(1.30f, 34.f / std::max(1.f, icon->getContentSize().height)));

        if (auto* visual = replayPracticeButton->getNormalImage()) {
            visual->addChild(icon, 2);
            if (auto* label = findLabelRecursive(visual)) {
                label->setPositionX(label->getPositionX() + 15.f);
            }
        }
    }

    auto* stop = addButton(
        "Stop Replay", menu_selector(PlaybackModMenu::onStopReplay),
        "stop-replay-button"_spr, -141.f, 52.f, 252.f, 116.f,
        "GJ_button_06.png", 0.69f
    );
    stop->setVisible(false);

    addPanel(-141.f, -69.f, 255.f, 104.f);
    addPanel(138.f, -2.5f, 268.f, 237.f);

    auto addControlRow = [root](float x, float y, float w, float h) {
        auto* band = CCScale9Sprite::create("square02b_001.png");
        if (!band) return;
        band->setContentSize({w, h});
        band->setScaleY(0.5f);
        band->setColor({87, 43, 29});
        band->setOpacity(115);
        band->setPosition({x, y});
        root->addChild(band, 0);
    };
    addControlRow(-141.f, -60.f, 240.f, 55.f);
    addControlRow(-141.f, -92.f, 240.f, 55.f);
    addControlRow(138.f, -48.f, 252.f, 280.f);
    addLabel("Recording", -141.f, -30.f, 0.52f, {255, 255, 255});
    addLabel("Ghost Preview", 138.f, 106.f, 0.50f, {255, 255, 255});

    auto addToggle = [this, menu, root](CCMenuItemToggler*& field,
                                        SEL_MenuHandler callback,
                                        const char* id, const char* text,
                                        float x, float y, float labelScale) {
        field = attemptplayback::ui::AnimatedSwitch::create(this, callback);
        field->setID(id);
        field->setPosition({x, y});
        menu->addChild(field);

        auto* label = CCLabelBMFont::create(text, "bigFont.fnt");
        label->setAnchorPoint({0.f, 0.5f});
        // if on left side of screen: -253, if right: 18
        label->setPosition({x < 0.f ? -253.f : 18.f, y});
        label->setScale(labelScale);
        root->addChild(label);
        return label;
    };

    m_includeNoclipLabel = addToggle(m_tgIncludeNoclip,
        menu_selector(PlaybackModMenu::onToggleIncludeNoclip),
        "IncludeNoclipToggle"_spr, "Include Noclip", -44.f, -5.f, 0.40f);

    addToggle(m_tgBlockRecording,
        menu_selector(PlaybackModMenu::onToggleBlockRecording),
        "BlockRecordingToggle"_spr, "Recording", -44.f, -60.f, 0.45f);
    addToggle(m_tgBlockRecordingOnNoclip,
        menu_selector(PlaybackModMenu::onToggleBlockRecordingOnNoclip),
        "BlockRecordingOnNoclipToggle"_spr, "Record Noclip Attempts", -44.f, -92.f, 0.45f);

    auto* previewBorder = CCScale9Sprite::create("square02b_001.png");
    if (previewBorder) {
        previewBorder->setContentSize({257.f, kGhostPreviewH + 8.f});
        previewBorder->setPosition({138.f, kGhostPreviewY});
        previewBorder->setColor({63, 43, 32});
        previewBorder->setOpacity(245);
        root->addChild(previewBorder, 0);
    }
    auto* preview = CCScale9Sprite::create("square02b_001.png");
    if (preview) {
        preview->setContentSize({kGhostPreviewW, kGhostPreviewH});
        preview->setPosition({138.f, kGhostPreviewY});
        preview->setColor({20, 63, 155});
        preview->setOpacity(255);
        root->addChild(preview);

        // Ghost preview shenanigans
        auto inset = attemptplayback::ui::createInsetWorldView({kGhostPreviewW, kGhostPreviewH});
        preview->addChild(inset.root, 1);
        m_previewWorld = inset.world;
        m_previewActors = inset.actors;
        m_previewWorld->setContentSize({900.f, 68.f});
        m_previewActors->setContentSize({900.f, 68.f});

        attemptplayback::ui::addGDPreviewBackground(inset.backupGround, kGhostPreviewW, kGhostPreviewH);
        attemptplayback::ui::addGDPreviewGround(m_previewWorld, 900.f);
        auto* belowGround = CCLayerColor::create(ccc4(0, 0, 0, 255), kGhostPreviewW, 15.f);
        if (belowGround) inset.backupGround->addChild(belowGround, -1);

        auto* gm = GameManager::sharedState();
        const int icon = gm ? gm->getPlayerFrame() : 1;
        m_previewBehind = SimplePlayer::create(icon);
        m_previewAhead = SimplePlayer::create(icon);
        m_previewPlayer = SimplePlayer::create(icon);

        for (auto* player : {m_previewBehind, m_previewAhead, m_previewPlayer}) {
            if (!player) continue;
            player->setScale(1.f);
            m_previewActors->addChild(player, 3);
        }
    }

    // Color mode for ghost preview
    m_colorModeSelector.build(menu, this,
        menu_selector(PlaybackModMenu::onSelectGhostColor),
        {138.f, 86.f}, 59.f, 17.f, 4.f);

    // Opacity and Distance
    m_opacityLabel = addLabel("Ghost Opacity (100%)", 18.f, 10.f, 0.45f);
    m_opacityLabel->setAnchorPoint({0.0f, 0.5f});
    m_opacitySlider = Slider::create(this, menu_selector(PlaybackModMenu::onSliderInt), 0.82f);
    m_opacitySlider->setID("ghost-opacity"_spr);
    attemptplayback::ui::placeSlider(m_opacitySlider, root, 100.f, -8, .95f);

    m_distanceLabel = addLabel("Ghost Distance (45px)", 18.f, -25, 0.45f);
    m_distanceLabel->setAnchorPoint({0.0f, 0.5f});
    m_distanceSlider = Slider::create(this, menu_selector(PlaybackModMenu::onDistanceSlider), 0.82f);
    m_distanceSlider->setID("ghost-distance-main"_spr);
    attemptplayback::ui::placeSlider(m_distanceSlider, root, 100.f, -43, .95f);
    m_distanceSlider->setValue(std::clamp(Ghosts::I().getGhostDistance() / 174.f, 0.f, 1.f));

    addToggle(m_tgRandomIcons,
        menu_selector(PlaybackModMenu::onToggleRandomIcons),
        "RandomIconsToggle"_spr, "Random Icons", 237.f, -67, 0.45f);
    addToggle(m_tgGhostsExplodeSFX,
        menu_selector(PlaybackModMenu::onToggleGhostsExplodeSFX),
        "GhostsExplodeSFXToggle"_spr, "Ghost Death Sound", 237.f, -87, 0.45f);
    addToggle(m_tgGhostsExplode,
        menu_selector(PlaybackModMenu::onToggleGhostsExplode),
        "GhostsExplodeToggle"_spr, "Ghosts Explode", 237.f, -107, 0.45f);

    auto* ghostButton = addButton("Ghost Appearance",
        menu_selector(PlaybackModMenu::onOpenGhostSettings),
        "GhostSettingsButton"_spr, -186.f, -147.f, 165.f, 29.f,
        "GJ_button_02.png", 0.4f, 7.f);
    auto* playbackButton = addButton("Playback Settings",
        menu_selector(PlaybackModMenu::onOpenPlaybackSettings),
        "PlaybackSettingsButton"_spr, 0.f, -147.f, 165.f, 29.f,
        "GJ_button_02.png", 0.4f, 7.f);
    if (auto* gm = GameManager::sharedState()) {
        if (auto* icon = SimplePlayer::create(gm->getPlayerFrame())) {
            icon->setScale(0.5f);
            icon->setPosition({14.f, 15.f});
            if (auto* visual = ghostButton->getNormalImage()) {
                visual->addChild(icon, 3);
            }
        }
    }
    if (auto* icon = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png")) {
        icon->setScale(0.35f);
        icon->setPosition({14, 15});
        if (auto* visual = playbackButton->getNormalImage()) {
            visual->addChild(icon, 3);
        }
    }
    auto* manageButton = addButton("Manage Attempts",
        menu_selector(PlaybackModMenu::onOpenAttemptManager),
        "DeleteSaveFileButton"_spr, 186.f, -147.f, 165.f, 29.f,
        "GJ_button_01.png", 0.4f);
    CCSprite* manageIcon = nullptr;
    auto const resourceDir = attemptplayback::pathcompat::toStd(Mod::get()->getResourcesDir());
    auto const manageIconPath = resourceDir / "resources" / "ui" / "menu.png";
    {
        std::error_code ec;
        if (!resourceDir.empty() && std::filesystem::is_regular_file(manageIconPath, ec)) {
            manageIcon = CCSprite::create(attemptplayback::pathcompat::toUtf8(manageIconPath).c_str());
        }
    }
    if (manageIcon) {
        manageIcon->setRotation(-90.f);
        manageIcon->setScale(std::min(0.28f, 16.f / std::max(1.f, manageIcon->getContentSize().height)));
        manageIcon->setPosition({17.f, 14.5f});
        if (auto* visual = manageButton->getNormalImage()) visual->addChild(manageIcon, 3);
    }

    // I will save you free robux button

    refreshPreview_();
    cacheReplayButtons_();
    refreshReplayButtons_();
}

void PlaybackModMenu::refreshPreview_() {
    m_colorModeSelector.refresh();
    const int opacity = std::clamp(
        Mod::get()->hasSavedValue("ghost-opacity")
            ? static_cast<int>(Mod::get()->getSavedValue<int64_t>("ghost-opacity"))
            : 255,
        0, 255
    );
    const int distancePx = Ghosts::I().getGhostDistance();
    if (m_distanceSlider) {
        const float target = std::clamp(distancePx / 174.f, 0.f, 1.f);
        if (std::fabs(m_distanceSlider->getValue() - target) > 0.009f) {
            m_distanceSlider->setValue(target);
        }
    }
    if (m_distanceLabel && m_lastPreviewDistance != distancePx) {
        m_distanceLabel->setString(fmt::format("Ghost Distance ({}px)", distancePx).c_str());
        m_lastPreviewDistance = distancePx;
    }
    if (m_opacityLabel && m_lastPreviewOpacity != opacity) {
        const int alpha = static_cast<int>(std::lround(opacity * 100.f / 255.f));
        m_opacityLabel->setString(fmt::format("Ghost Opacity ({}%)", alpha).c_str());
        m_lastPreviewOpacity = opacity;
    }

    auto* gm = GameManager::sharedState();
    if (!gm || !m_previewPlayer) return;

    attemptplayback::ui::updateGhostPreviewAppearance(
        m_previewPlayer, m_previewBehind, m_previewAhead, m_previewAppearance, opacity
    );

    // The gameplay offset window: -100 behind, +174 ahead
    attemptplayback::ui::positionGhostsInInset(
        m_previewWorld, m_previewPlayer, m_previewBehind, m_previewAhead,
        {kGhostPreviewW, kGhostPreviewH}, 94.f, static_cast<float>(distancePx));
    if (m_previewWorld && m_previewActors) {
        // Copy camera transform
        // Position fitting keeps bounds inside viewport
        m_previewActors->setScale(m_previewWorld->getScale());
        m_previewActors->setPosition(m_previewWorld->getPosition());
    }
}

void PlaybackModMenu::onDistanceSlider(CCObject*) {
    if (!m_distanceSlider) return;
    const int px = static_cast<int>(std::lround(
        std::clamp(m_distanceSlider->getValue(), 0.f, 1.f) * 174.f
    ));
    Ghosts::I().setGhostDistance(px);
    Mod::get()->setSavedValue("ghost-distance", static_cast<int64_t>(px));
    refreshPreview_();
}

void PlaybackModMenu::onOpenGhostSettings(CCObject*) {
    if (auto* p = GhostSettingsPopup::create()) {
        p->m_noElasticity = true;
        p->show();
    }
}

void PlaybackModMenu::onReplayBest(CCObject*) {
    replay_ui_detail::setFallbackFlag(true);

    if (auto* p = PreloadAttemptsPopup::create(ReplayKind::BestSingle)) {
        p->m_noElasticity = true;
        p->show();
    } else {
        replay_ui_detail::setFallbackFlag(false);
        this->syncUIFromRuntime();
    }
}

void PlaybackModMenu::onReplayPractice(CCObject*) {
    replay_ui_detail::setFallbackFlag(true);
    Ghosts::I().clearPracticeReplaySessionSelection();

    if (auto* p = PracticeRunSelectPopup::create()) {
        p->m_noElasticity = true;
        p->show();
    } else {
        replay_ui_detail::setFallbackFlag(false);
        this->syncUIFromRuntime();
    }
}

void PlaybackModMenu::cacheReplayButtons_() {
    if (!m_mainLayer) return;
    m_playbackButtonsRow = typeinfo_cast<CCMenu*>(m_mainLayer->getChildByIDRecursive("playbackButtonsRow"_spr));
    m_stopReplayBtn = typeinfo_cast<CCMenuItem*>(m_mainLayer->getChildByIDRecursive("stop-replay-button"_spr));
}

bool PlaybackModMenu::queryIsReplaying_() const {
    return replay_ui_detail::isReplayingRuntime();
}

void PlaybackModMenu::refreshReplayButtons_() {
    cacheReplayButtons_();

    bool replaying = queryIsReplaying_();

    if (m_suppressReplayPollFrames > 0) {
        replaying = false;
    }

    if (!replaying && Mod::get()->getSavedValue<bool>("apx-replay-ui-active")) {
        replay_ui_detail::setFallbackFlag(false);
    }

    if (m_playbackButtonsRow) {
        m_playbackButtonsRow->setVisible(!replaying);

        for (CCNode* node : m_playbackButtonsRow->getChildrenExt()) {
            if (auto* mi = typeinfo_cast<CCMenuItem*>(node)) {
                mi->setEnabled(!replaying);
            }
        }
    }

    if (m_stopReplayBtn) {
        m_stopReplayBtn->setVisible(replaying);
        m_stopReplayBtn->setEnabled(replaying);
    }

    if (m_tgIncludeNoclip) {
        m_tgIncludeNoclip->setVisible(!replaying);
        m_tgIncludeNoclip->setEnabled(!replaying && !Ghosts::I().isPreloadingAttempts());
    }
    if (m_includeNoclipLabel) m_includeNoclipLabel->setVisible(!replaying);

    m_lastReplayingState = replaying;
}

void PlaybackModMenu::onStopReplay(CCObject*) {
    replay_ui_detail::stopReplayRuntime();
    replay_ui_detail::setFallbackFlag(false);

    m_suppressReplayPollFrames = 12;
    m_lastReplayingState = false;

    refreshReplayButtons_();

    refreshToggles_();
}

void PlaybackModMenu::update(float dt) {
    refreshPreview_();
    if (m_suppressReplayPollFrames > 0) {
        --m_suppressReplayPollFrames;
        if (m_suppressReplayPollFrames == 0) {
            refreshReplayButtons_();
        }
        return;
    }

    const bool now = queryIsReplaying_();
    if (now != m_lastReplayingState) {
        refreshReplayButtons_();
    }
}

void PlaybackModMenu::onOpenAttemptManager(CCObject*) {
    if (auto* p = AttemptManagerPopup::create()) {
        p->m_noElasticity = true;
        p->show();
    }
}

void PlaybackModMenu::onToggleRecording(CCObject*) {
    auto& G = Ghosts::I();
    bool want = !G.isRecording();
    G.setRecordingEnabled(want);
    Mod::get()->setSavedValue("recording-runtime", want);
}

void PlaybackModMenu::onToggleInterpolation(CCObject*) {
    auto& G = Ghosts::I();
    bool on = !G.isInterpolationEnabled();
    G.setInterpolationEnabled(on);
    Mod::get()->setSavedValue("interp-enabled", on);
    Mod::get()->setSettingValue("interp-enabled", on);
}

void PlaybackModMenu::onToggleRandomIcons(CCObject*) {
    auto& G = Ghosts::I();
    bool on = !G.isRandomIconsEnabled();
    Mod::get()->setSavedValue("randomIcons-enabled", on);
    Mod::get()->setSettingValue("randomIcons-enabled", on);
    G.setRandomIconsEnabled(on);
}

void PlaybackModMenu::onToggleBlockRecording(CCObject*) {
    auto& G = Ghosts::I();
    bool on = !G.isRecordingBlocked();
    Mod::get()->setSavedValue("recording-blocked", on);
    Mod::get()->setSettingValue("recording-blocked", on);
    G.setRecordingBlocked(on);
}

void PlaybackModMenu::onToggleIncludeNoclip(CCObject*) {
    auto& G = Ghosts::I();
    G.setIncludeNoclip(!G.includeNoclip());
}

void PlaybackModMenu::onToggleBlockRecordingOnNoclip(CCObject*) {
    auto& G = Ghosts::I();
    bool on = !G.isRecordingBlockedOnNoclip();
    if (on) {
        FLAlertLayer::create(
            "Attention",
            std::string("This only blocks recording for normal attempts. \nPractice mode attempts that use noclip will still be recorded."),
            "OK"
        )->show();
    }
    Mod::get()->setSavedValue("recording-blocked-on-noclip", on);
    Mod::get()->setSettingValue("recording-blocked-on-noclip", on);
    G.setRecordingBlockedOnNoclip(on);
}

void PlaybackModMenu::onToggleGhostsExplodeSFX(CCObject*) {
    auto& G = Ghosts::I();
    bool on = !G.isGhostsExplodeSFXEnabled();
    G.setGhostsExplodeSFXEnabled(on);
    Mod::get()->setSavedValue("ghosts-explode-sfx", on);
    Mod::get()->setSettingValue("ghosts-explode-sfx", on);
}

void PlaybackModMenu::onToggleGhostsExplode(CCObject*) {
    auto& G = Ghosts::I();
    bool on = !G.isGhostsExplodeEnabled();

    // Test if the player has death effects disabled (doesn't currently work so always show popup)
    if (on) {
        FLAlertLayer::create(
                    "Warning",
                    std::string("Please enable player death effects in your mod menu!\n"
                            "This feature doesn't work otherwise.\n"
                        "Also, you may lag with this option enabled."),
                    "OK"
                )->show();
        // PlayLayer* m_pl = G.getPlayLayer();
        // log::info("Enable death effect");
        /*
        if (m_pl) {
            PlayerObject* po = Build<PlayerObject>::create(0, 0, m_pl, m_pl->m_objectLayer, false);
            log::info("po opacity: {}, isdead: {}, ishidden: {}", po->getOpacity(), po->m_isDead, po->m_isHidden);
            po->setOpacity(255);
            log::info("po opacity: {}, isdead: {}, ishidden: {}", po->getOpacity(), po->m_isDead, po->m_isHidden);
            po->playDeathEffect();
            // po->playerDestroyed(false);
            log::info("po opacity: {}, isdead: {}, ishidden: {}", po->getOpacity(), po->m_isDead, po->m_isHidden);
            if (po->getOpacity() == 255) {
                FLAlertLayer::create(
                    "Warning",
                    std::string("Please enable player death effects in your mod menu!\n"
                            "This feature doesn't work otherwise."),
                    "OK"
                )->show();
            }
            po = nullptr;
        }
            */
    }

    G.setGhostsExplodeEnabled(on);
    Mod::get()->setSavedValue("ghosts-explode", on);
    Mod::get()->setSettingValue("ghosts-explode", on);
}

void PlaybackModMenu::onToggleReplayPreventCompletion(CCObject*) {
    auto& G = Ghosts::I();
    bool on = !G.isReplayPreventCompletionEnabled();
    G.setReplayPreventCompletionEnabled(on);
    Mod::get()->setSavedValue("ReplayPreventCompletion-enabled", on);
    Mod::get()->setSettingValue("ReplayPreventCompletion-enabled", on);
}

void PlaybackModMenu::onSelectGhostColor(CCObject* sender) {
    m_colorModeSelector.select(sender);
    refreshPreview_();
}

void PlaybackModMenu::onOpenColorSelector(CCObject*) {
    if (auto* p = ColorSelectorPopup::create()) {
        p->m_noElasticity = true;
        p->show();
    }
}

void PlaybackModMenu::onOpenPlaybackSettings(CCObject*) {
    if (auto* p = TabbedPlaybackSettingsPopup::create()) {
        p->m_noElasticity = true;
        p->show();
    }
}

void PlaybackModMenu::onFreeRobux(CCObject*) {
    // This might turn into a fun settings menu for goofy stuff
    FLAlertLayer::create("Attention", "Free Robux will be added in a later update", "I WANT THEM NOW")->show();
}

void PlaybackModMenu::onClose(CCObject* sender) {
    Ghosts::I().updateOpacityAll();
    Popup::onClose(sender);
}

void PlaybackModMenu::onSliderInt(CCObject*) {
    if (!m_opacitySlider) return;

    float t = std::clamp(m_opacitySlider->getValue(), 0.f, 1.f);

    int v = (int)std::lround(t * 255.f);
    v = std::clamp(v, 0, 255);

    Mod::get()->setSavedValue("ghost-opacity", v);
    Ghosts::I().setOpacityVar((GLubyte)v);

    if (m_opacityLabel) {
        m_opacityLabel->setString(("Ghost Opacity (" + std::to_string((int)(v/2.55)) + "%)").c_str());
    }
}

std::pair<std::string, float> PlaybackModMenu::sliderKeyAndValue_(CCObject* obj) {
    auto* n = typeinfo_cast<cocos2d::CCNode*>(obj);
    while (n && !typeinfo_cast<Slider*>(n)) n = n->getParent();
    if (!n) return {"", 0.f};

    auto* s = static_cast<Slider*>(n);
    const float t = std::clamp(s->getThumb()->getValue(), 0.f, 1.f);
    return { s->getID(), t };
}

void PlaybackModMenu::refreshToggles_() {
    auto& G = Ghosts::I();
    if (m_tgRecording) m_tgRecording->toggle(G.isRecording());
    if (m_tgInterp) m_tgInterp->toggle(G.isInterpolationEnabled());
    if (m_tgRandomIcons) m_tgRandomIcons->toggle(G.isRandomIconsEnabled());
    if (m_tgGhostsExplode) m_tgGhostsExplode->toggle(G.isGhostsExplodeEnabled());
    if (m_tgGhostsExplodeSFX) m_tgGhostsExplodeSFX->toggle(G.isGhostsExplodeSFXEnabled());
    if (m_tgBlockRecording) m_tgBlockRecording->toggle(!G.isRecordingBlocked());
    if (m_tgBlockRecordingOnNoclip) m_tgBlockRecordingOnNoclip->toggle(!G.isRecordingBlockedOnNoclip());
    if (m_tgIncludeNoclip) m_tgIncludeNoclip->toggle(G.includeNoclip());
    if (m_tgReplayPreventCompletion) m_tgReplayPreventCompletion->toggle(G.isReplayPreventCompletionEnabled());
}

PracticeRunSelectPopup* PracticeRunSelectPopup::create() {
    auto ret = new PracticeRunSelectPopup();
    if (ret && ret->init(kReplayDialogW, kReplayDialogH)) {
        ret->autorelease();
        return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
}

bool PracticeRunSelectPopup::init(float width, float height) {
    if (!LayoutPopup::init(width, height)) return false;

    this->setID("practice-run-select-popup"_spr);
    setTitle("");

    auto& G = Ghosts::I();
    if (!G.hasModAttachedToLevel()) {
        replay_ui_detail::setFallbackFlag(false);
        FLAlertLayer::create(
            "No Level",
            std::string("Open a level before selecting practice runs."),
            "OK"
        )->show();
        return false;
    }

    m_haveCurrentStart = G.getCurrentPracticeStartLocation(m_currentStartX, m_currentStartPercent);

    if (!loadRuns_()) {
        replay_ui_detail::setFallbackFlag(false);
        const bool pending = G.hasUnsavedRecording();
        FLAlertLayer::create(
            pending ? "Recording Not Saved" : "Unable to Read Recording",
            std::string(pending ? "The recording is still pending. Free storage or check the save folder, then try again before closing the game." :
                "The recording catalog could not be read. The original recording has not been deleted."),
            "OK"
        )->show();
        return false;
    }
    if (m_allRuns.empty()) {
        replay_ui_detail::setFallbackFlag(false);
        const auto& catalog = G.getAttemptCatalog();
        const bool havePracticeFrames = std::any_of(catalog.begin(), catalog.end(), [](auto const& a) {
            return a.practiceAttempt && (a.p1Count > 0 || a.p2Count > 0);
        });
        FLAlertLayer::create(
            havePracticeFrames ? "Practice Route Missing" : "No Practice Runs",
            std::string(havePracticeFrames ? "Recorded practice attempts exist, but no usable session could be registered. Your saved attempts have been preserved. Please send the APX file and Geode log to me (manshoety) using the discord linked on the mod page." :
                "There are no saved practice runs with recorded attempts for this level."),
            "OK"
        )->show();
        return false;
    }

    m_mainLayer->setLayout(AnchorLayout::create());

    auto* root = CCNode::create();
    root->setContentSize({0.f, 0.f});
    root->setAnchorPoint({0.5f, 0.5f});
    root->setPosition({width * 0.5f, height * 0.5f});
    m_mainLayer->addChild(root);

    auto* bg = CCScale9Sprite::create("GJ_square01.png");
    bg->setContentSize({width, height});
    bg->setPosition({0.f, 0.f});
    root->addChild(bg, -1);

    auto makeLabel = [root](char const* text, float x, float y, float scale,
                            ccColor3B color = {255, 255, 255}) {
        auto* label = CCLabelBMFont::create(text, "bigFont.fnt");
        label->setPosition({x, y});
        label->setScale(scale);
        label->setColor(color);
        root->addChild(label);
        return label;
    };

    makeLabel("Select Practice Runs", 0.f, 116.f, 0.68f);

    makeLabel("Include Noclip Attempts", -77.f, 94.f, 0.29f);

    makeLabel("Sort:", -143.f, 76.f, 0.30f);

    auto* controls = CCMenu::create();
    controls->setPosition({0.f, 0.f});
    root->addChild(controls, 10);

    m_includeNoclipToggle = CCMenuItemToggler::createWithStandardSprites(
        this, menu_selector(PracticeRunSelectPopup::onToggleIncludeNoclip), 0.45f);
    m_includeNoclipToggle->setPosition({-150.f, 94.f});
    attemptplayback::bindingcompat::setToggleSizeMult(m_includeNoclipToggle, 0.30f);
    m_includeNoclipToggle->toggle(G.includeNoclip());
    controls->addChild(m_includeNoclipToggle);

    auto makeButton = [this, controls](
        char const* text,
        SEL_MenuHandler selector,
        float x,
        float y,
        float w,
        float h,
        char const* texture,
        CCLabelBMFont** outLabel = nullptr
    ) {
        auto* buttonBg = CCScale9Sprite::create(texture);
        buttonBg->setContentSize({w, h});

        auto* label = CCLabelBMFont::create(text, "bigFont.fnt");
        label->setPosition({w * 0.5f, h * 0.52f});
        label->setScale(0.34f);
        buttonBg->addChild(label);
        if (outLabel) *outLabel = label;

        auto* item = CCMenuItemSpriteExtra::create(buttonBg, this, selector);
        item->setPosition({x, y});
        item->setSizeMult(0.72f);
        controls->addChild(item);
        return item;
    };

    makeButton(
        "Recent",
        menu_selector(PracticeRunSelectPopup::onCycleSort),
        -75.f,
        76.f,
        kPracticeToolbarButtonW,
        kPracticeToolbarButtonH,
        "GJ_button_02.png",
        &m_sortValueLabel
    );

    m_currentStartToggle = CCMenuItemToggler::createWithStandardSprites(
        this,
        menu_selector(PracticeRunSelectPopup::onToggleCurrentStart),
        0.5f
    );
    m_currentStartToggle->setPosition({-14.f, 76.f});
    attemptplayback::bindingcompat::setToggleSizeMult(m_currentStartToggle, 0.30f);
    m_currentStartToggle->toggle(false);
    controls->addChild(m_currentStartToggle);

    const std::string currentStartText = m_haveCurrentStart
        ? fmt::format("Current Start Only ({:.1f}%)", m_currentStartPercent)
        : "Current Start Unavailable";
    m_currentStartLabel = CCLabelBMFont::create(currentStartText.c_str(), "bigFont.fnt");
    m_currentStartLabel->setAnchorPoint({0.f, 0.5f});
    m_currentStartLabel->setPosition({-2.f, 76.f});
    m_currentStartLabel->setScale(m_haveCurrentStart ? 0.27f : 0.18f);
    m_currentStartLabel->setColor(
        m_haveCurrentStart ? ccColor3B{238, 240, 255} : ccColor3B{150, 150, 150}
    );
    root->addChild(m_currentStartLabel);

    if (!m_haveCurrentStart) {
        m_currentStartToggle->setEnabled(false);
        m_currentStartToggle->setOpacity(110);
    }

    makeButton(
        "Select All",
        menu_selector(PracticeRunSelectPopup::onToggleAllRuns),
        kPracticeSelectX,
        51.f,
        kPracticeToolbarButtonW,
        kPracticeToolbarButtonH,
        "GJ_button_02.png",
        &m_selectAllLabel
    );

    float toolbarLabelScale = 0.34f;
    auto fitCaption = [&toolbarLabelScale](CCLabelBMFont* label, char const* text) {
        label->setString(text);
        const auto size = label->getContentSize();
        toolbarLabelScale = std::min({toolbarLabelScale,
            (kPracticeToolbarButtonW - 12.f) / std::max(1.f, size.width),
            (kPracticeToolbarButtonH - 4.f) / std::max(1.f, size.height)});
    };
    if (m_sortValueLabel && m_selectAllLabel) {
        for (auto text : {"Recent", "Furthest", "Attempts"})
            fitCaption(m_sortValueLabel, text);
        for (auto text : {"Select All", "Deselect All"})
            fitCaption(m_selectAllLabel, text);
        m_sortValueLabel->setString("Recent");
        m_selectAllLabel->setString("Select All");
        m_sortValueLabel->setScale(toolbarLabelScale);
        m_selectAllLabel->setScale(toolbarLabelScale);
    }

    makeLabel("START", kPracticeStartX, 51.f, 0.235f, {205, 214, 255});
    makeLabel("END", kPracticeEndX, 51.f, 0.235f, {205, 214, 255});
    makeLabel("ATTEMPTS", kPracticeAttemptsX, 51.f, 0.235f, {205, 214, 255});

    m_rowsRoot = CCNode::create();
    m_rowsRoot->setPosition({0.f, 0.f});
    root->addChild(m_rowsRoot, 5);

    m_prevBtn = makeButton(
        "Prev",
        menu_selector(PracticeRunSelectPopup::onPrevPage),
        -111.f,
        -93.f,
        48.f,
        18.f,
        "GJ_button_01.png"
    );
    m_prevEndBtn = makeButton(
        "Prev",
        menu_selector(PracticeRunSelectPopup::onPrevPage),
        -111.f,
        -93.f,
        48.f,
        18.f,
        "GJ_button_04.png"
    );
    m_nextBtn = makeButton(
        "Next",
        menu_selector(PracticeRunSelectPopup::onNextPage),
        111.f,
        -93.f,
        48.f,
        18.f,
        "GJ_button_01.png"
    );
    m_nextEndBtn = makeButton(
        "Next",
        menu_selector(PracticeRunSelectPopup::onNextPage),
        111.f,
        -93.f,
        48.f,
        18.f,
        "GJ_button_04.png"
    );

    m_selectionLabel = makeLabel("0 selected", 0.f, -93.f, 0.27f, {255, 225, 90});

    m_continueBtn = makeButton(
        "Continue",
        menu_selector(PracticeRunSelectPopup::onContinue),
        0.f,
        -116.f,
        96.f,
        24.f,
        "GJ_button_01.png"
    );

    sortRuns_();
    rebuildRows_();
    refreshFooter_();
    return true;
}

bool PracticeRunSelectPopup::loadRuns_() {
    m_allRuns.clear();

    auto& G = Ghosts::I();
    if (!G.refreshPracticeRuns()) return false;

    auto const& catalog = G.getAttemptCatalog();
    auto const& path = G.getPracticePathCatalog();

    std::unordered_map<int, APXAttemptDiskInfo const*> bySerial;
    bySerial.reserve(catalog.size());
    for (auto const& attempt : catalog) {
        if (attempt.practiceAttempt && attempt.serial > 0 && attempt.p1Count > 0) {
            bySerial[attempt.serial] = &attempt;
        }
    }

    for (auto const& session : path.sessions) {
        if (!G.practiceSessionAllowsPlayback(session, true)) continue;
        std::unordered_set<int> serials;
        serials.reserve(session.allAttemptSerials.size() + session.segments.size());

        for (int serial : session.allAttemptSerials) {
            if (serial > 0) serials.insert(serial);
        }
        for (auto const& segment : session.segments) {
            if (segment.ownerSerial > 0) serials.insert(segment.ownerSerial);
        }

        RunInfo info{};
        info.sessionId = session.sessionId;
        info.coreUsesNoclip = !G.practiceSessionAllowsPlayback(session, false);
        info.completed = session.completed;
        info.replayEndTime = CheckpointManager::sessionAbsEnd_(session);
        info.startX = CheckpointManager::sessionStartX_(session);
        info.endX = session.endX;

        for (auto const& seg : session.segments) {
            if (bySerial.contains(seg.ownerSerial) && std::isfinite(seg.absStart()) &&
                std::isfinite(seg.absEnd()) && seg.absEnd() > seg.absStart() + 1e-6) {
                info.playable = true;
                break;
            }
        }

        float fallbackStartPercent = 0.f;
        float fallbackEndPercent = 0.f;
        bool haveFallbackStart = false;

        for (int serial : serials) {
            auto found = bySerial.find(serial);
            if (found == bySerial.end()) continue;

            auto const& attempt = *found->second;
            ++info.attempts;
            if (attempt.noclipStatus == NoclipStatus::Detected) ++info.noclipAttempts;

            info.endX = std::max(info.endX, attempt.endX);
            fallbackEndPercent = std::max(fallbackEndPercent, attempt.endPercent);

            if (!haveFallbackStart || attempt.startPercent < fallbackStartPercent) {
                fallbackStartPercent = attempt.startPercent;
                if (!info.playable) info.startX = attempt.startX;
                haveFallbackStart = true;
             }
        }

        info.startPercent = G.getAccuratePercentForX(info.startX, fallbackStartPercent);
        info.endPercent = info.completed
            ? 100.f
            : G.getAccuratePercentForX(info.endX, fallbackEndPercent);

        if (info.attempts > 0 && info.sessionId > 0) {
            m_allRuns.push_back(info);
        }
    }
    applyCurrentStartFilter_();
    return true;
}

void PracticeRunSelectPopup::applyCurrentStartFilter_() {
    m_runs.clear();
    m_runs.reserve(m_allRuns.size());

    const auto& G = Ghosts::I();
    const float tolerance = G.getStartPosTolerance();
    for (auto const& run : m_allRuns) {
        if (!G.includeNoclip() && run.coreUsesNoclip) continue;
        if (m_onlyCurrentStart && m_haveCurrentStart && 
            std::fabs(run.startX - m_currentStartX) > tolerance) {
            continue;
        }

        m_runs.push_back(run);
        if (!G.includeNoclip()) m_runs.back().attempts -= run.noclipAttempts;
    }

    {
        std::unordered_set<int> visible;
        visible.reserve(m_runs.size());
        for (auto const& run : m_runs) visible.insert(run.sessionId);

        for (auto it = m_selectedSessionIds.begin(); it != m_selectedSessionIds.end();) {
            if (!visible.contains(*it)) it = m_selectedSessionIds.erase(it);
            else ++it;
         }
     }

    m_page = 0;
 }

void PracticeRunSelectPopup::sortRuns_() {
    std::sort(m_runs.begin(), m_runs.end(), [this](RunInfo const& a, RunInfo const& b) {
        switch (m_sortMode) {
            case SortMode::Furthest:
                if (a.completed != b.completed) return a.completed > b.completed;
                if (a.endPercent != b.endPercent) return a.endPercent > b.endPercent;
                if (a.replayEndTime != b.replayEndTime) return a.replayEndTime > b.replayEndTime;
                return a.sessionId > b.sessionId;

            case SortMode::Attempts:
                if (a.attempts != b.attempts) return a.attempts > b.attempts;
                if (a.endPercent != b.endPercent) return a.endPercent > b.endPercent;
                return a.sessionId > b.sessionId;

            case SortMode::Recent:
            default:
                return a.sessionId > b.sessionId;
        }
    });

    m_page = std::clamp(m_page, 0, maxPage_());
}

int PracticeRunSelectPopup::maxPage_() const {
    constexpr int kRowsPerPage = 5;
    if (m_runs.empty()) return 0;
    return static_cast<int>((m_runs.size() - 1) / kRowsPerPage);
}

void PracticeRunSelectPopup::rebuildRows_() {
    if (!m_rowsRoot) return;
    m_rowsRoot->removeAllChildrenWithCleanup(true);

    constexpr int kRowsPerPage = 5;
    constexpr float kRowY[kRowsPerPage] = {29.f, 5.f, -19.f, -43.f, -67.f};

    auto formatPercent = [](float value) {
        std::ostringstream ss;
        const float rounded = std::round(value);
        if (std::fabs(value - rounded) < 0.005f) {
            ss << static_cast<int>(rounded) << "%";
        } else {
            ss << std::fixed << std::setprecision(2) << value << "%";
        }
        return ss.str();
    };

    if (m_runs.empty()) {
        auto* empty = CCLabelBMFont::create("No runs match the current filters", "bigFont.fnt");
        empty->setPosition({0.f, -1.f});
        empty->setScale(0.30f);
        empty->setColor({238, 240, 255});
        m_rowsRoot->addChild(empty);

        auto* hint = CCLabelBMFont::create("Change Current Start Only or Include Noclip", "bigFont.fnt");
        hint->setPosition({0.f, -20.f});
        hint->setScale(0.18f);
        hint->setColor({255, 225, 90});
        m_rowsRoot->addChild(hint);
        return;
    }

    auto* rowMenu = CCMenu::create();
    rowMenu->setPosition({0.f, 0.f});
    m_rowsRoot->addChild(rowMenu, 5);

    const int first = m_page * kRowsPerPage;
    for (int row = 0; row < kRowsPerPage; ++row) {
        const int index = first + row;
        if (index < 0 || index >= static_cast<int>(m_runs.size())) break;

        auto const& run = m_runs[static_cast<size_t>(index)];
        const float y = kRowY[row];
        const bool selected = m_selectedSessionIds.contains(run.sessionId);

        auto* rowBg = CCScale9Sprite::create("square02b_001.png");
        rowBg->setContentSize({kPracticeRowW, 60.f});
        rowBg->setScaleY(0.325f);
        rowBg->setPosition({0.f, y});
        rowBg->setColor(selected ? ccColor3B{8, 8, 8} : ccColor3B{0, 0, 0});
        rowBg->setOpacity(selected ? 120 : 66);
        m_rowsRoot->addChild(rowBg);

        auto* checkbox = CCMenuItemToggler::createWithStandardSprites(
            this,
            menu_selector(PracticeRunSelectPopup::onToggleRun),
            0.40f
        );
        checkbox->setPosition({kPracticeSelectX, y});
        checkbox->setTag(run.sessionId);
        attemptplayback::bindingcompat::setToggleSizeMult(checkbox, 0.32f);
        checkbox->toggle(selected);
        rowMenu->addChild(checkbox, 10);

        auto addRowLabel = [this, y](std::string const& text, float x, ccColor3B color) {
            auto* label = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
            label->setPosition({x, y});
            label->setScale(0.285f);
            label->setColor(color);
            m_rowsRoot->addChild(label, 2);
        };


        addRowLabel(formatPercent(run.startPercent), kPracticeStartX, {238, 240, 255});
        addRowLabel(
            formatPercent(run.endPercent),
            kPracticeEndX,
            run.completed || run.endPercent >= 99.999f
                ? ccColor3B{120, 255, 80}
                : ccColor3B{255, 235, 120}
        );
        addRowLabel(std::to_string(run.attempts), kPracticeAttemptsX, {238, 240, 255});
    }
}

void PracticeRunSelectPopup::refreshFooter_() {
    const int pages = maxPage_() + 1;
    if (m_selectAllLabel) {
        const bool allSelected = !m_runs.empty() && std::all_of(
            m_runs.begin(), m_runs.end(), [this](RunInfo const& run) {
                return m_selectedSessionIds.contains(run.sessionId);
            }
        );
        m_selectAllLabel->setString(allSelected ? "Deselect All" : "Select All");
    }
    if (m_selectionLabel) {
        if (m_runs.empty()) m_selectionLabel->setString("0 selected  |  0 runs");
        else {
            m_selectionLabel->setString(fmt::format(
                "{} selected  |  {}/{}",
                m_selectedSessionIds.size(),
                m_page + 1,
                pages
            ).c_str());
        }
    }

    const bool atStart = m_page <= 0;
    const bool atEnd = m_page >= maxPage_();

    if (m_prevBtn) {
        m_prevBtn->setVisible(!atStart);
        m_prevBtn->setEnabled(!atStart);
    }
    if (m_prevEndBtn) {
        m_prevEndBtn->setVisible(atStart);
        m_prevEndBtn->setEnabled(false);
    }
    if (m_nextBtn) {
        m_nextBtn->setVisible(!atEnd);
        m_nextBtn->setEnabled(!atEnd);
    }
    if (m_nextEndBtn) {
        m_nextEndBtn->setVisible(atEnd);
        m_nextEndBtn->setEnabled(false);
    }
    if (m_continueBtn) m_continueBtn->setEnabled(!m_selectedSessionIds.empty());
}

bool PracticeRunSelectPopup::selectedRunsHaveGap_(float& gapEndPercent, float& nextStartPercent) const {
    struct Span {
        float startX;
        float endX;
        float startPercent;
        float endPercent;
    };

    std::vector<Span> spans;
    spans.reserve(m_selectedSessionIds.size());

    for (auto const& run : m_runs) {
        if (!m_selectedSessionIds.contains(run.sessionId)) continue;
        if (!std::isfinite(run.startX) || !std::isfinite(run.endX)) continue;

        spans.push_back({
            std::min(run.startX, run.endX),
            std::max(run.startX, run.endX),
            run.startPercent,
            run.endPercent
        });
    }

    if (spans.size() < 2) return false;

    std::sort(spans.begin(), spans.end(), [](Span const& a, Span const& b) {
        if (a.startX != b.startX) return a.startX < b.startX;
        return a.endX > b.endX;
    });

    float coveredEndX = spans.front().endX;
    float coveredEndPercent = spans.front().endPercent;

    for (size_t i = 1; i < spans.size(); ++i) {
        auto const& span = spans[i];

        if (span.startX > coveredEndX + kPracticeRunGapTolerance) {
            gapEndPercent = coveredEndPercent;
            nextStartPercent = span.startPercent;
            return true;
        }

        if (span.endX > coveredEndX) {
            coveredEndX = span.endX;
            coveredEndPercent = span.endPercent;
         }
     }
 
   return false;
}

void PracticeRunSelectPopup::onToggleRun(CCObject* sender) {
    auto* node = typeinfo_cast<CCNode*>(sender);
    if (!node) return;

    const int sessionId = node->getTag();
    if (sessionId <= 0) return;

    if (m_selectedSessionIds.contains(sessionId)) m_selectedSessionIds.erase(sessionId);
    else m_selectedSessionIds.insert(sessionId);

    rebuildRows_();
    refreshFooter_();
}



void PracticeRunSelectPopup::onToggleAllRuns(CCObject*) {
    if (m_runs.empty()) return;

    const bool allSelected = std::all_of(
        m_runs.begin(), m_runs.end(), [this](RunInfo const& run) {
            return m_selectedSessionIds.contains(run.sessionId);
        }
    );

    for (auto const& run : m_runs) {
        if (allSelected) m_selectedSessionIds.erase(run.sessionId);
        else m_selectedSessionIds.insert(run.sessionId);
    }

    rebuildRows_();
    refreshFooter_();
}

void PracticeRunSelectPopup::onToggleCurrentStart(CCObject*) {
    if (!m_haveCurrentStart) return;

    m_onlyCurrentStart = !m_onlyCurrentStart;
    applyCurrentStartFilter_();
    sortRuns_();
    rebuildRows_();
    refreshFooter_();
}

void PracticeRunSelectPopup::onToggleIncludeNoclip(CCObject*) {
    auto& G = Ghosts::I();
    G.setIncludeNoclip(!G.includeNoclip());
    if (m_includeNoclipToggle && m_includeNoclipToggle->isToggled() == G.includeNoclip()) m_includeNoclipToggle->toggle(!G.includeNoclip());
    applyCurrentStartFilter_();
    sortRuns_();
    rebuildRows_();
    refreshFooter_();
}

void PracticeRunSelectPopup::onCycleSort(CCObject*) {
    switch (m_sortMode) {
        case SortMode::Recent:
            m_sortMode = SortMode::Furthest;
            break;
        case SortMode::Furthest:
            m_sortMode = SortMode::Attempts;
            break;
        case SortMode::Attempts:
        default:
            m_sortMode = SortMode::Recent;
            break;
    }

    if (m_sortValueLabel) {
        char const* text = "Recent";
        if (m_sortMode == SortMode::Furthest) text = "Furthest";
        else if (m_sortMode == SortMode::Attempts) text = "Attempts";
        m_sortValueLabel->setString(text);
    }

    m_page = 0;
    sortRuns_();
    rebuildRows_();
    refreshFooter_();
}

void PracticeRunSelectPopup::onPrevPage(CCObject*) {
    if (m_page <= 0) return;
    --m_page;
    rebuildRows_();
    refreshFooter_();
}

void PracticeRunSelectPopup::onNextPage(CCObject*) {
    if (m_page >= maxPage_()) return;
    ++m_page;
    rebuildRows_();
    refreshFooter_();
}

void PracticeRunSelectPopup::onContinue(CCObject*) {
    if (m_selectedSessionIds.empty()) return;

    if (std::any_of(m_runs.begin(), m_runs.end(), [this](RunInfo const& run) {
        return m_selectedSessionIds.contains(run.sessionId) && !run.playable;
    })) {
        FLAlertLayer::create("Practice Run Not Replayable", std::string(
            "This run has saved attempts but no valid timed route. Deselect it to replay other runs."), "OK")->show();
        return;
    }

    float gapEndPercent = 0.f;
    float nextStartPercent = 0.f;
    if (selectedRunsHaveGap_(gapEndPercent, nextStartPercent)) {
        FLAlertLayer::create(
            "Practice Run Gap",
            std::string(fmt::format(
                "These runs have a gap around <cy>{:.1f}%</c> to <cy>{:.1f}%</c>. Select overlapping or touching runs so the real-player replay can connect them.",
                gapEndPercent,
                nextStartPercent
            )),
            "OK"
        )->show();
        return;
    }

    std::vector<int> selected;
    selected.reserve(m_selectedSessionIds.size());
    for (auto const& run : m_runs) {
        if (m_selectedSessionIds.contains(run.sessionId)) {
            selected.push_back(run.sessionId);
        }
    }

    if (selected.empty()) return;

    Ghosts::I().setPracticeReplaySessionSelection(selected);

    if (auto* preload = PreloadAttemptsPopup::create(ReplayKind::PracticeComposite)) {
        m_continuing = true;
        preload->m_noElasticity = true;
        Popup::onClose(nullptr);
        preload->show();
        return;
    }

    Ghosts::I().clearPracticeReplaySessionSelection();
    replay_ui_detail::setFallbackFlag(false);
}

void PracticeRunSelectPopup::onClose(CCObject* sender) {
    if (!m_continuing) {
        Ghosts::I().clearPracticeReplaySessionSelection();
        replay_ui_detail::setFallbackFlag(false);

        if (auto* scene = CCDirector::sharedDirector()->getRunningScene()) {
            if (auto* menu = typeinfo_cast<PlaybackModMenu*>(
                scene->getChildByIDRecursive("playbackModMenu-popup"_spr)
            )) {
                menu->syncUIFromRuntime();
            }
        }
    }

    Popup::onClose(sender);
}

PreloadAttemptsPopup* PreloadAttemptsPopup::create(ReplayKind kind) {
    auto ret = new PreloadAttemptsPopup();
    ret->m_kind = kind;

    if (ret && ret->init(kReplayDialogW, kReplayDialogH)) {
        ret->autorelease();
        return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
}

bool PreloadAttemptsPopup::init(float width, float height) {
    if (!LayoutPopup::init(width, height))
        return false;

    this->setID("preload-attempts-popup"_spr);
    setTitle("");

    auto& G = Ghosts::I();

    m_isReplayBest = (m_kind == ReplayKind::BestSingle);

    if (!G.hasAnyReplayDataForCurrentLevel(m_kind, m_isReplayBest)) {
        replay_ui_detail::setFallbackFlag(false);

        if (m_isReplayBest) {
            FLAlertLayer::create(
                "No Attempts",
                std::string("No recorded normal attempts for this level."),
                "OK"
            )->show();
        } else {
            FLAlertLayer::create(
                "No Attempts",
                std::string("No eligible practice replay route. Check your selection and Include Noclip."),
                "OK"
            )->show();
        }

        return false;
    }

    if (m_isReplayBest ) {
        G.setUseCheckpointsRoute(false);
        m_replayOn = G.startReplayBest();
    }
    else {
        G.setUseCheckpointsRoute(true);
        m_replayOn = G.startReplayPractice();
    }

    m_mainLayer->setLayout(AnchorLayout::create());

    m_totalAttempts = Ghosts::I().getTotalAttemptsCount();

    if (!m_replayOn || (m_totalAttempts <= 0 && (!m_isReplayBest || G.includeNoclip()))) {
        Ghosts::I().cancelPreloadAttempts(false);
        Ghosts::I().stopReplay();
        Ghosts::I().setActiveGhostsInvisible();

        replay_ui_detail::setFallbackFlag(false);

        if (m_isReplayBest ) {
            FLAlertLayer::create(
                "No Attempts",
                std::string("There are no recorded normal mode attempts either for this level or for this start position"),
                "OK"
            )->show();
            
        } else {
            FLAlertLayer::create(
                m_replayOn ? "No Attempts" : "Practice Replay Unavailable",
                m_replayOn
                    ? std::string("There are no recorded practice attempts for this level or for this start position")
                    : std::string("The selected practice route could not be started. Its attempts may be missing or unreadable."),
                "OK"
            )->show();
        }

        return false;
    }

    int64_t saved = Mod::get()->getSavedValue<int64_t>("preload-attempts");
    int startVal = (saved > 0) ? (int)saved : 500;
    if (m_totalAttempts > 0) startVal = std::clamp(startVal, 0, m_totalAttempts);
    else startVal = 0;

    auto* bestToggler = m_sortRadio.createToggler(0, 0.8f);
    auto* recentToggler = m_sortRadio.createToggler(1, 0.8f);
    auto* spreadToggler = m_sortRadio.createToggler(2, 0.8f);

    auto addSortLabel = [](CCMenuItemToggler* toggler, char const* text) {
        auto* label = CCLabelBMFont::create(text, "bigFont.fnt");
        label->setAnchorPoint({ 0.f, 0.5f });
        label->setPosition({ 30.f, 14.f });
        label->setScale(0.45f);
        toggler->addChild(label);
    };

    addSortLabel(bestToggler, "Best");
    addSortLabel(recentToggler, "Recent");
    addSortLabel(spreadToggler, "Spread");

    Build<CCNode>::create()
        .contentSize(0.f, 0.f)
        .anchorPoint(0.5f, 0.5f)
        .layoutOpts(Build<AnchorLayoutOptions>::create()
            .anchor(Anchor::Center))
        .children(
            // BG
            Build<CCScale9Sprite>::create("GJ_square01.png")
                .contentSize(width, height)
                .anchorPoint(0.5f, 0.5f)
                .zOrder(-1),

            Build<CCLabelBMFont>::create("Preload Attempts", "bigFont.fnt")
                .id("TitleLabel"_spr)
                .pos(0.f, 116.f)
                .anchorPoint(0.5f, 0.5f)
                .scale(0.68f),

            /*
            Build<CCLabelBMFont>::create("Percentage enabled stuff", "bigFont.fnt")
                .id("percentageLimitEnabledLabel"_spr)
                .pos(0.f, 26.f)
                .anchorPoint(0.5f, 0.5f)
                .scale(0.275f)
                .store(m_percentageLimitEnabledLabel),
            */

            Build<CCLabelBMFont>::create("Sort attempts by", "bigFont.fnt")
                .id("preload-sort-title"_spr)
                .pos(0.f, 79.f)
                .anchorPoint(0.5f, 0.5f)
                .scale(0.40f)
                .store(m_sortByLabel),

            Build<CCLabelBMFont>::create("Load 0 of 0", "bigFont.fnt")
                .id("NumAttemptsLoadingLabel"_spr)
                .pos(0.f, -54.f)
                .anchorPoint(0.5f, 0.5f)
                .scale(0.525f)
                .store(m_numAttemptsLoadingLabel),

            
            Build<CCLabelBMFont>::create("(Estimated RAM: 0MB)", "bigFont.fnt")
                .id("EstimatedRAMLabel"_spr)
                .pos(0.f, -74.f)
                .anchorPoint(0.5f, 0.5f)
                .scale(0.425f)
                .store(m_estimatedRamLabel),

            Build<TextInput>::create(200.f, "Type number", "bigFont.fnt")
                .$build_wrap(setString(std::to_string(startVal)))
                .id("numberTextInput"_spr)
                .store(m_numAttemptsToLoad)
                .pos(0.f, 8.f)
                .contentSize(200.f, 30.f)
                .anchorPoint(0.5f, 0.5f)
        )
        .parentAtPos(m_mainLayer, Anchor::Center)
        .collect();

    Build<CCMenu>::create()
        .contentSize(0.f, 0.f)
        .anchorPoint(0.5f, 0.5f)
        .ignoreAnchorPointForPos(false)
        .layoutOpts(Build<AnchorLayoutOptions>::create()
            .anchor(Anchor::Center))
        .children(
            Build<CCMenu>::create()
                .store(m_sortMenu)
                .pos(0.f, 53.f)
                .scale(0.775f)
                .contentSize(220.f, 24.f)
                .anchorPoint(0.5f, 0.5f)
                .ignoreAnchorPointForPos(false)
                
                .children(
                    Build<CCMenuItemToggler>(bestToggler).pos(-18.f, 0.f).ignoreAnchorPointForPos(true),
                    Build<CCMenuItemToggler>(recentToggler).pos(59.f, 0.f).ignoreAnchorPointForPos(true),
                    Build<CCMenuItemToggler>(spreadToggler).pos(151.f, 0.f).ignoreAnchorPointForPos(true)
                ),

            createTextButton_(
                    this,
                    /*spriteFrame*/"GJ_button_01.png",
                    /*text*/"Load",
                    /*callback*/menu_selector(PreloadAttemptsPopup::onPressLoad),
                    /*node_id*/"load-button"_spr,
                    /*pos*/{0.f, -108.f},
                    /*width*/150.f,
                    /*height*/38.f,
                    /*spriteScale*/0.90f,
                    /*labelScale*/0.76f,
                    /*sizeMult*/kPopupBigButtonSizeMult
                    ).store(m_loadBtn),

            Build<CCSprite>::createSpriteName("GJ_plus2Btn_001.png")
                .anchorPoint(0.5f, 0.5f)
                .scale(1.325f)
                .intoMenuItem(this, menu_selector(PreloadAttemptsPopup::onPressMax))
                .scaleMult(kPopupButtonSizeMult)
                .store(m_maxBtn)
                .pos(124.f, 8.f),

            Build<CCLabelBMFont>::create("Max", "bigFont.fnt")
                .id("maxLabel"_spr)
                .pos(124.f, 32.f)
                .anchorPoint(0.5f, 0.5f)
                .scale(0.425f)
        )
        .parentAtPos(m_mainLayer, Anchor::Center)
        .collect();

    if (m_isReplayBest) {
        auto* noclipMenu = CCMenu::create();
        noclipMenu->setPosition({width * 0.5f, height * 0.5f - 23.f});
        m_mainLayer->addChild(noclipMenu);
        m_includeNoclipToggle = CCMenuItemToggler::createWithStandardSprites(
            this, menu_selector(PreloadAttemptsPopup::onToggleIncludeNoclip), 0.5f);
        m_includeNoclipToggle->setPosition({-80.f, 0.f});
        attemptplayback::bindingcompat::setToggleSizeMult(m_includeNoclipToggle, 0.30f);
        m_includeNoclipToggle->toggle(G.includeNoclip());
        noclipMenu->addChild(m_includeNoclipToggle);
        auto* label = CCLabelBMFont::create("Include Noclip Attempts", "bigFont.fnt");
        label->setScale(0.36f);
        label->setPosition({10.f, 0.f});
        noclipMenu->addChild(label);
    } else {
        auto* label = CCLabelBMFont::create(G.includeNoclip() ?
            "Noclip attempts included" : "Noclip attempts excluded", "bigFont.fnt");
        label->setScale(0.36f);
        label->setPosition({width * 0.5f, height * 0.5f - 23.f});
        m_mainLayer->addChild(label);
    }

    m_sortRadio.setCallback([this](size_t index) {
        m_sortMode = preloadSortModeFromIndex(index);
        Ghosts::I().setPreloadSortMode(m_sortMode);
    });

    m_sortMode = Ghosts::I().getPreloadSortMode();

    m_sortRadio.select(preloadSortModeToIndex(m_sortMode));
    Ghosts::I().setPreloadSortMode(m_sortMode);

    setInputValue_(startVal);
    refreshInfoLabels_(startVal);
    // setPreloadValue_(); I don't use this now and reset preload on each click of the load buttons

    this->scheduleUpdate();
    return true;
}

void PreloadAttemptsPopup::onClose(CCObject* sender) {
    if (Ghosts::I().isPreloadingAttempts() || (!m_startedLoading && m_replayOn)) { 
        Ghosts::I().cancelPreloadAttempts(false);
        m_replayOn = false;
    } else if (m_startedLoading && m_replayOn && !m_isReplayBest && !Ghosts::I().isBotActive()) {
        m_replayOn = false;
        log::warn("[Practice replay] bot inactive at preload completion");
        FLAlertLayer::create("Practice Replay Unavailable",
            "Playback was cancelled while loading. Please select the practice route again.", "OK")->show();
    }

    if (auto* scene = CCDirector::sharedDirector()->getRunningScene()) {
        if (auto* xs = typeinfo_cast<PlaybackModMenu*>(scene->getChildByIDRecursive("playbackModMenu-popup"_spr))) {
            xs->syncUIFromRuntime();
        }
    }

    Popup::onClose(sender);
}

void PreloadAttemptsPopup::update(float) {
    if (Ghosts::I().isPreloadingAttempts()) {
        tickLoading_();
        return;
    }

    int n = sanitizeParseClamp_();
    if (n != m_lastClampedValue) {
        m_lastClampedValue = n;
        refreshInfoLabels_(n);
    }
}

int PreloadAttemptsPopup::sanitizeParseClamp_() {
    if (!m_numAttemptsToLoad) return 0;

    std::string raw = m_numAttemptsToLoad->getString();

    std::string digits;
    digits.reserve(raw.size());
    for (unsigned char c : raw) {
        if (std::isdigit(c)) digits.push_back(static_cast<char>(c));
    }

    if (digits.empty()) digits = "0";

    long long v = 0;

    auto parsed = geode::utils::numFromString<long long>(digits);
    if (auto value = parsed.ok()) {
        v = *value;
    }

    if (v < 0) v = 0;
    v = std::min<long long>(v, std::max(m_totalAttempts, 0));

    int clamped = static_cast<int>(v);

    if (digits != raw || raw != std::to_string(clamped)) {
        setInputValue_(clamped);
    }

    return clamped;
}

void PreloadAttemptsPopup::setInputValue_(int v) {
    if (!m_numAttemptsToLoad) return;
    m_numAttemptsToLoad->setString(std::to_string(std::max(v, 0)));
}

void PreloadAttemptsPopup::setPreloadValue_() {
    if (!m_alreadyPreloadedLabel) return;
    int preloaded = Ghosts::I().getNumAttemptsPreloadedTotal();
    if (preloaded == 0) {
        m_alreadyPreloadedLabel->setVisible(false);
        return;
    }
    std::ostringstream ss;
    ss << preloaded << " attempts are already preloaded\n(exit the level to unload them)";
    m_alreadyPreloadedLabel->setString(ss.str().c_str());
    m_alreadyPreloadedLabel->setVisible(true);
}

static int getSettingIntOrDefault_(geode::Mod* mod, const char* key, int def) {
        if (!mod || !key || !mod->hasSetting(key)) {
            geode::log::warn("[Ghosts] setting '{}' missing; using {}", key ? key : "<null>", def);
            return def;
        }
        return static_cast<int>(mod->getSettingValue<int64_t>(key));
    }

void PreloadAttemptsPopup::refreshInfoLabels_(int clampedN) {
    if (!m_startedLoading) {
        if (m_loadBtn) m_loadBtn->setEnabled(m_totalAttempts > 0);
        if (m_maxBtn) m_maxBtn->setEnabled(m_totalAttempts > 0);
    }
    if (m_isReplayBest) {
        if (m_percentageLimitEnabledLabel) { // Not using for now since I auto disable this setting on level load so people don't forget
            std::ostringstream ss;
            if (Ghosts::I().getPlaybackOnlyPastPercentEnabled()) {
                float percentageLimit = Ghosts::I().getPlaybackOnlyPastPercentThreshold();
                ss << "Attention: Only loading attempts past " << percentageLimit
                   << "%\nDisable this in Playback Settings";
                m_percentageLimitEnabledLabel->setString(ss.str().c_str());
                m_percentageLimitEnabledLabel->setVisible(true);
            }
            else {
                m_percentageLimitEnabledLabel->setVisible(false);
            }
        }

        if (m_sortByLabel) m_sortByLabel->setVisible(true);
        if (m_sortMenu) m_sortMenu->setVisible(true);
    }
    else {
        if (m_percentageLimitEnabledLabel) m_percentageLimitEnabledLabel->setVisible(false);
        if (m_sortByLabel) m_sortByLabel->setVisible(false);
        if (m_sortMenu) m_sortMenu->setVisible(false);
    }

    if (m_numAttemptsLoadingLabel) {
        std::ostringstream ss;
        ss << "Load " << clampedN << " of " << m_totalAttempts;
        m_numAttemptsLoadingLabel->setString(ss.str().c_str());
    }

    if (m_estimatedRamLabel) { // Robert Tobert player objects are not RAM efficient
        const int numRealPO = std::min(getSettingIntOrDefault_(Mod::get(), "real-player-objects", 1000), clampedN);

        auto estimate = Ghosts::I().estimatePreloadMemoryUsage(clampedN, numRealPO, kPlayerObjectBytes);

        double mb = estimate.totalMiB();
        mb *= 1.10; // Better estimate larger than too low

        std::ostringstream ss; // I know MB and MiB are different but RAAAAAAAAAAAA
        ss << "(Estimated RAM: " << std::fixed << std::setprecision(1) << mb << "MB)";
        m_estimatedRamLabel->setString(ss.str().c_str());
    }
}

void PreloadAttemptsPopup::onToggleIncludeNoclip(CCObject*) {
    if (m_startedLoading || !m_isReplayBest) return;
    auto& G = Ghosts::I();
    G.setIncludeNoclip(!G.includeNoclip(), true);
    if (m_includeNoclipToggle && m_includeNoclipToggle->isToggled() == G.includeNoclip()) m_includeNoclipToggle->toggle(!G.includeNoclip());
    const bool wasEmpty = m_totalAttempts <= 0;
    m_totalAttempts = G.getTotalAttemptsCount();
    int n = sanitizeParseClamp_();
    if (wasEmpty && m_totalAttempts > 0) {
        const int64_t saved = Mod::get()->getSavedValue<int64_t>("preload-attempts");
        n = static_cast<int>(std::min<int64_t>(m_totalAttempts, saved > 0 ? saved : 500));
        setInputValue_(n);
    }
    m_lastClampedValue = n;
    refreshInfoLabels_(n);
}

void PreloadAttemptsPopup::onPressMax(CCObject*) {
    int v = std::max(m_totalAttempts, 0);
    setInputValue_(v);
    m_lastClampedValue = v;
    refreshInfoLabels_(v);
}

void PreloadAttemptsPopup::onPressLoad(CCObject*) {
    int n = sanitizeParseClamp_();
    Mod::get()->setSavedValue("preload-attempts", (int64_t)n);

    if (n <= 0) {
        m_startedLoading = false;
        this->onClose(nullptr);
        return;
    }

    beginLoading_(n);
}

void PreloadAttemptsPopup::beginLoading_(int clampedN) {
    m_startedLoading = true;

    if (m_loadBtn) m_loadBtn->setEnabled(false);
    if (m_maxBtn)  m_maxBtn->setEnabled(false);
    if (m_includeNoclipToggle) m_includeNoclipToggle->setEnabled(false);

    Ghosts::I().beginPreloadAttempts(clampedN);

    const int loaded = Ghosts::I().getPreloadLoadedCount();
    const int target = Ghosts::I().getPreloadTargetCount();

    if (m_numAttemptsLoadingLabel) {
        std::ostringstream ss;
        ss << "Loaded: " << loaded << " / " << target;
        m_numAttemptsLoadingLabel->setString(ss.str().c_str());
    }

    if (target <= 0 || loaded >= target || !Ghosts::I().isPreloadingAttempts()) {
        this->onClose(nullptr);
        return;
    }
}

void PreloadAttemptsPopup::tickLoading_() {
    int loaded = Ghosts::I().getPreloadLoadedCount();
    int realPO = getSettingIntOrDefault_(Mod::get(), "real-player-objects", 1000);
    if (Ghosts::I().isPreloadingAttempts()) {
        // Load 64 per frame for the first ones with real player objects (slow), then speed up a ton for the rest since they're fast
        if (loaded < realPO) Ghosts::I().preloadStep(64);
        else Ghosts::I().preloadStep(1000);
        loaded = Ghosts::I().getPreloadLoadedCount();
    }
    const int target = Ghosts::I().getPreloadTargetCount();

    if (m_numAttemptsLoadingLabel) {
        std::ostringstream ss;
        ss << "Loaded: " << loaded << " / " << target;
        m_numAttemptsLoadingLabel->setString(ss.str().c_str());
    }

    if (target <= 0 || loaded >= target || !Ghosts::I().isPreloadingAttempts()) {
        this->onClose(nullptr);
    }
}

PlaybackSettingsPopup* PlaybackSettingsPopup::create() {
    auto ret = new PlaybackSettingsPopup();
    if (ret && ret->init(kPlaybackSettingsW, kPlaybackSettingsH)) {
        ret->autorelease();
        return ret;
    }
    CC_SAFE_DELETE(ret);
    return nullptr;
}

bool PlaybackSettingsPopup::init(float width, float height) {
    if (!LayoutPopup::init(width, height))
        return false;

    this->setID("playback-settings-popup"_spr);
    setTitle("");

    // Pull initial state (defaults should be OFF if Ghosts has no saved state)
    pullFromRuntime_();

    m_initialOnlyPastOn = m_onlyPastOn;
    m_initialPercent = std::clamp(m_lastPercent, 0.f, 100.f);

    m_mainLayer->setLayout(AnchorLayout::create());

    Build<CCNode>::create()
        .contentSize(0.f, 0.f)
        .anchorPoint(0.5f, 0.5f)
        .layoutOpts(Build<AnchorLayoutOptions>::create().anchor(Anchor::Center))
        .children(

            Build<CCLabelBMFont>::create("Playback Settings", "bigFont.fnt")
                .id("TitleLabel"_spr)
                .pos(0.f, 83.f)
                .anchorPoint(0.5f, 0.5f)
                .scale(0.65f),

            Build<CCMenu>::create()
                .id("CustomDeathSoundMenu"_spr)
                .store(m_customDeathSoundMenu)
                .pos(57.f, 18.f)
                .contentSize(100.f, 30.f)
                .anchorPoint(0.5f, 0.5f)
                .ignoreAnchorPointForPos(false)
                .children(
                    createTextButton_(
                    this,
                    /*spriteFrame*/"GJ_button_01.png",
                    /*text*/"Open Folder",
                    /*callback*/menu_selector(PlaybackSettingsPopup::onOpenCustomDeathSoundFolder),
                    /*node_id*/"open-custom-death-sound-folder-button"_spr,
                    /*pos*/{-70.f, 15.f},
                    /*width*/100.f,
                    /*height*/30.f,
                    /*spriteScale*/1.f,
                    /*labelScale*/0.35f,
                    /*sizeMult*/kPopupButtonSizeMult
                    ).store(m_openCustomDeathSoundFolderBtn),

                    createTextButton_(
                    this,
                    /*spriteFrame*/"GJ_button_01.png",
                    /*text*/"Install Meme SFX",
                    /*callback*/menu_selector(PlaybackSettingsPopup::onDownloadMemeSounds),
                    /*node_id*/"install-meme-sfx-button"_spr,
                    /*pos*/{70.f, 15.f},
                    /*width*/120.f,
                    /*height*/30.f,
                    /*spriteScale*/1.f,
                    /*labelScale*/0.35f,
                    /*sizeMult*/kPopupButtonSizeMult
                    ).store(m_downloadMemeSoundsBtn)
                ),

            Build<CCLabelBMFont>::create("Only showing ghosts of attempts\nthat passed 50%", "bigFont.fnt")
                .alignment(kCCTextAlignmentCenter)
                .id("OnlyPastPercentDynamicLabel"_spr)
                .pos(0.f, -80.f)
                .anchorPoint(0.5f, 0.5f)
                .scale(0.325f)
                .store(m_percentDynamicLabel)
        )
        .parentAtPos(m_mainLayer, Anchor::Center)
        .collect();

    Build<CCMenu>::create()
        .contentSize(0.f, 0.f)
        .anchorPoint(0.5f, 0.5f)
        .ignoreAnchorPointForPos(false)
        .layoutOpts(Build<AnchorLayoutOptions>::create().anchor(Anchor::Center))
        .children(

            // Custom Death Sound toggle
            Build<CCMenuItemToggler>(mkToggler(this, menu_selector(PlaybackSettingsPopup::onToggleCustomDeathSound)))
                .id("CustomDeathSoundToggle"_spr)
                .pos(-110.f, 50.f)
                .anchorPoint(0.5f, 0.5f)
                .scale(0.8f)
                .store(m_tgCustomDeathSound)
                .children(
                    Build<CCLabelBMFont>::create("Custom Death Sound", "bigFont.fnt")
                        .id("CustomDeathSoundToggleLabel"_spr)
                        .pos(142.f, 18.f)
                        .anchorPoint(0.5f, 0.5f)
                        .scale(0.575f)
                ),

            // Only attempts past N% toggle
            Build<CCMenuItemToggler>(mkToggler(this, menu_selector(PlaybackSettingsPopup::onToggleOnlyPast)))
                .id("OnlyPastPercentageGhostsToggle"_spr)
                .pos(-110.f, -24.f)
                .anchorPoint(0.5f, 0.5f)
                .scale(0.8f)
                .store(m_tgOnlyPastPercent)
                .children(
                    Build<CCLabelBMFont>::create("Only Attempts that\npassed n%", "bigFont.fnt")
                        .alignment(kCCTextAlignmentCenter)
                        .id("OnlyPastPercentageGhostsLabel"_spr)
                        .pos(142.f, 18.f)
                        .anchorPoint(0.5f, 0.5f)
                        .scale(0.575f)
                ),

            Build<TextInput>::create(100.f, "50", "bigFont.fnt")
                .$build_wrap(setString("50"))
                .$build_wrap(setFilter("0123456789."))
                .$build_wrap(setMaxCharCount(6))
                .id("OnlyPastPercentInput"_spr)
                .store(m_percentInput)
                .pos(57.f, -55.f)
                .contentSize(100.f, 30.f)
                .anchorPoint(0.5f, 0.5f)
                .children(
                    Build<CCLabelBMFont>::create("Passed\nPercent", "bigFont.fnt")
                        .alignment(kCCTextAlignmentCenter)
                        .id("OnlyPastPercentInputLabel"_spr)
                        .pos(-59.f, 15.f)
                        .anchorPoint(0.5f, 0.5f)
                        .scale(0.475f)
                )
        )
        .parentAtPos(m_mainLayer, Anchor::Center)
        .collect();

    // Apply initial values to widgets
    //if (m_tgLimitVisible) m_tgLimitVisible->toggle(m_limitVisibleOn);
    if (m_tgCustomDeathSound) m_tgCustomDeathSound->toggle(m_customDeathSoundOn);
    if (m_tgOnlyPastPercent) m_tgOnlyPastPercent->toggle(m_onlyPastOn);

    //if (m_maxVisibleInput) {
    //    const int v = std::max(0, m_lastMaxVisible >= 0 ? m_lastMaxVisible : 100);
    //    setMaxVisibleInput_(v);
    //}

    if (m_percentInput) {
        float p = (m_lastPercent >= 0.f ? m_lastPercent : 50.f);
        p = std::clamp(p, 0.f, 100.f);
        setPercentInput_(p);
        refreshPercentLabel_(p);
    } else {
        float p = (m_lastPercent >= 0.f ? m_lastPercent : 50.f);
        p = std::clamp(p, 0.f, 100.f);
        refreshPercentLabel_(p);
    }

    // Enforce dependent visibility/enable state
    refreshDependentVisibility_();

    this->scheduleUpdate();
    return true;
}

void PlaybackSettingsPopup::onClose(CCObject* sender) {
    // const int maxVisible = sanitizeParseClampMaxVisible_();
    const float percent = sanitizeParseClampPercent_();

    const bool onlyPastChanged = (m_initialOnlyPastOn != m_onlyPastOn);
    const bool percentChanged =
        std::fabs(percent - m_initialPercent) > 0.0001f;

    const bool shouldStopReplay =
        replay_ui_detail::isReplayingRuntime() &&
        (
            onlyPastChanged ||
            (m_onlyPastOn && percentChanged)
        );

    if (shouldStopReplay) {
        replay_ui_detail::stopReplayRuntime();
        replay_ui_detail::setFallbackFlag(false);
    }

    // pushLimitVisibleToRuntime_();
    pushCustomDeathSoundToRuntime_();
    pushOnlyPastToRuntime_();

    //if (m_limitVisibleOn) {
    //    pushMaxVisibleToRuntime_(maxVisible);
    //}

    if (m_onlyPastOn) {
        pushPercentToRuntime_(percent);
    }

    if (auto* scene = CCDirector::sharedDirector()->getRunningScene()) {
        if (auto* xs = typeinfo_cast<PlaybackModMenu*>(scene->getChildByIDRecursive("playbackModMenu-popup"_spr))) {
            xs->syncUIFromRuntime();
        }
    }

    Popup::onClose(sender);
}

void PlaybackSettingsPopup::update(float) {
    //if (m_maxVisibleInput) {
    //    (void)sanitizeParseClampMaxVisible_();
    //}

    if (m_percentInput) {
        const float p = sanitizeParseClampPercent_();
        // keep the label in sync (especially while typing)
        if (m_onlyPastOn) {
            refreshPercentLabel_(p);
        }
        m_lastPercent = p;
    }
}

void PlaybackSettingsPopup::onToggleLimitVisible(CCObject*) {
    m_limitVisibleOn = !m_limitVisibleOn;
    refreshDependentVisibility_();
}

void PlaybackSettingsPopup::onToggleCustomDeathSound(CCObject*) {
    m_customDeathSoundOn = !m_customDeathSoundOn;
    refreshDependentVisibility_();
    const bool resetGhostObjects = Ghosts::I().isReplaying();
    Ghosts::I().refreshCustomDeathSfxNow(resetGhostObjects);
}

void PlaybackSettingsPopup::onOpenCustomDeathSoundFolder(CCObject*) {
    // Ensure folder exists
    auto dir = explodeSfxDir_();

    // Count files so the popup is more helpful
    std::vector<std::string> files;
    std::filesystem::file_time_type dummy{};
    refreshCustomExplodeSfx_(files, dummy);

    std::ostringstream ss;
    ss << "Put <cy>.ogg</c>, <cy>.mp3</c>, or <cy>.wav</c> files in this folder:\n\n"
       //<< "<cy>" << attemptplayback::pathcompat::toUtf8(dir) << "</c>\n\n"
       << "One will randomly be chosen each time a ghost dies.\n\n"
       << "Currently found: <cy>" << files.size() << "</c> file(s).";

    FLAlertLayer::create("Custom Death Sounds", ss.str().c_str(), "OK")->show();

    if (!geode::utils::file::openFolder(attemptplayback::pathcompat::toGeode(dir))) {
        log::warn("[GhostSFX] openFolder failed: {}", attemptplayback::pathcompat::toUtf8(dir));
    }
}

void PlaybackSettingsPopup::onDownloadMemeSounds(CCObject*) {
    syncBundledExplodeSfxIntoCustomDir_();
    const bool resetGhostObjects = Ghosts::I().isReplaying();
    Ghosts::I().refreshCustomDeathSfxNow(resetGhostObjects);
} 

void PlaybackSettingsPopup::onToggleOnlyPast(CCObject*) {
    m_onlyPastOn = !m_onlyPastOn;
    refreshDependentVisibility_();

    if (m_onlyPastOn && m_percentInput) {
        const float p = sanitizeParseClampPercent_();
        m_lastPercent = p;
        refreshPercentLabel_(p);
    }

    // Stop replay because preload goop will load different stuff based on that setting
    if (replay_ui_detail::isReplayingRuntime()) {
        replay_ui_detail::stopReplayRuntime();
        replay_ui_detail::setFallbackFlag(false);

        if (auto* menu = replay_ui_detail::findPlaybackMenu()) {
            menu->syncUIFromRuntime();
        }
    }
}

static std::string formatPercentValue_(double v) {
    v = std::clamp(v, 0.0, 100.0);

    std::ostringstream ss;
    ss << std::fixed << std::setprecision(2) << v;
    std::string s = ss.str();

    // trim trailing zeros + optional dot
    if (auto dot = s.find('.'); dot != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s.empty()) s = "0";
    return s;
}

void PlaybackSettingsPopup::setPercentInput_(float v) {
    if (!m_percentInput) return;
    m_percentInput->setString(formatPercentValue_((double)v));
}

float PlaybackSettingsPopup::sanitizeParseClampPercent_() {
    if (!m_percentInput) return 0.f;

    const std::string raw = m_percentInput->getString();

    // keep digits and a single '.'
    std::string s;
    s.reserve(raw.size());
    bool dotUsed = false;
    for (unsigned char c : raw) {
        if (std::isdigit(c)) {
            s.push_back(static_cast<char>(c));
        }
        else if (c == '.' && !dotUsed) {
            s.push_back('.');
            dotUsed = true;
        }
    }

    if (s.empty()) s = "0";

    // leading '.' -> "0."
    if (!s.empty() && s.front() == '.') {
        s.insert(s.begin(), '0');
    }

    // truncate to 2 decimals (but allow trailing '.' while typing)
    bool trailingDot = (!s.empty() && s.back() == '.');
    auto dotPos = s.find('.');
    if (dotPos != std::string::npos) {
        const size_t after = s.size() - (dotPos + 1);
        if (after > 2) {
            s.erase(dotPos + 1 + 2);
            trailingDot = false;
        }
        trailingDot = (dotPos == s.size() - 1);
    }

    double v = 0.0;
    auto parsed = geode::utils::numFromString<double>(s);
    if (auto value = parsed.ok()) {
        v = *value;
    }

    const double clamped = std::clamp(v, 0.0, 100.0);

    // Keep "5." while typing if it’s in-range and parse didn’t clamp
    std::string normalized;
    if (trailingDot && std::fabs(clamped - v) < 1e-9) {
        normalized = s;
    } 
    else {
        normalized = formatPercentValue_(clamped);
    }

    if (normalized != raw) {
        m_percentInput->setString(normalized);
    }

    return static_cast<float>(clamped);
}

void PlaybackSettingsPopup::refreshPercentLabel_(float percent) {
    if (!m_percentDynamicLabel) return;

    percent = std::clamp(percent, 0.f, 100.f);
    const std::string pstr = formatPercentValue_((double)percent);

    std::ostringstream ss;
    ss << "Only showing ghosts of attempts\nthat passed " << pstr << "%";
    m_percentDynamicLabel->setString(ss.str().c_str());
}

int PlaybackSettingsPopup::sanitizeParseClampMaxVisible_() {
    if (!m_maxVisibleInput) return 0;

    std::string raw = m_maxVisibleInput->getString();

    std::string digits;
    digits.reserve(raw.size());
    for (unsigned char c : raw) {
        if (std::isdigit(c)) {
            digits.push_back(static_cast<char>(c));
        }
    }

    if (digits.empty()) digits = "0";

    long long v = 0;
    auto parsed = geode::utils::numFromString<long long>(digits);
    if (auto value = parsed.ok()) {
        v = *value;
    }

    if (v < 0) v = 0;
    if (v > 9999) v = 9999;

    const int clamped = static_cast<int>(v);

    if (digits != raw || raw != std::to_string(clamped)) {
        setMaxVisibleInput_(clamped);
    }

    return clamped;
}

void PlaybackSettingsPopup::setMaxVisibleInput_(int v) {
    if (!m_maxVisibleInput) return;
    m_maxVisibleInput->setString(std::to_string(std::max(v, 0)));
}

void PlaybackSettingsPopup::refreshDependentVisibility_() {
    //if (m_maxVisibleInput) {
    //    m_maxVisibleInput->setVisible(m_limitVisibleOn);
    //    m_maxVisibleInput->setEnabled(m_limitVisibleOn);
    //}
    //if (m_maxVisibleLabel) {
    //    m_maxVisibleLabel->setVisible(m_limitVisibleOn);
    //}

    // Custom Death Sound -> show folder button + label
    if (m_customDeathSoundMenu) {
        m_customDeathSoundMenu->setVisible(m_customDeathSoundOn);
    }
    if (m_openCustomDeathSoundFolderBtn) {
        m_openCustomDeathSoundFolderBtn->setVisible(m_customDeathSoundOn);
        m_openCustomDeathSoundFolderBtn->setEnabled(m_customDeathSoundOn);
    }
    if (m_downloadMemeSoundsBtn) {
        m_downloadMemeSoundsBtn->setVisible(m_customDeathSoundOn);
        m_downloadMemeSoundsBtn->setEnabled(m_customDeathSoundOn);
    }
    // Only past percent -> controls percent input + dynamic label
    if (m_percentInput) {
        m_percentInput->setVisible(m_onlyPastOn);
        m_percentInput->setEnabled(m_onlyPastOn);
    }
    if (m_percentDynamicLabel) {
        m_percentDynamicLabel->setVisible(m_onlyPastOn);
    }
}

void PlaybackSettingsPopup::pullFromRuntime_() {
    auto& G = Ghosts::I();

    // m_limitVisibleOn = G.getPlaybackLimitVisibleGhostsEnabled();
    m_customDeathSoundOn = G.getPlaybackCustomDeathSoundEnabled();
    m_onlyPastOn = G.getPlaybackOnlyPastPercentEnabled();

    //m_lastMaxVisible = G.getPlaybackMaxVisibleGhosts();
    //if (m_lastMaxVisible <= 0) m_lastMaxVisible = 100;

    m_lastPercent = G.getPlaybackOnlyPastPercentThreshold(); // now float
    m_lastPercent = std::clamp(m_lastPercent, 0.f, 100.f);
}

void PlaybackSettingsPopup::pushLimitVisibleToRuntime_() {
    auto& G = Ghosts::I();
    G.setPlaybackLimitVisibleGhostsEnabled(m_limitVisibleOn);
}

void PlaybackSettingsPopup::pushCustomDeathSoundToRuntime_() {
    auto& G = Ghosts::I();
    G.setPlaybackCustomDeathSoundEnabled(m_customDeathSoundOn);
}

void PlaybackSettingsPopup::pushOnlyPastToRuntime_() {
    auto& G = Ghosts::I();
    G.setPlaybackOnlyPastPercentEnabled(m_onlyPastOn);
}

void PlaybackSettingsPopup::pushMaxVisibleToRuntime_(int v) {
    auto& G = Ghosts::I();
    v = std::max(0, v);
    G.setPlaybackMaxVisibleGhosts(v);
}

void PlaybackSettingsPopup::pushPercentToRuntime_(float percent) {
    auto& G = Ghosts::I();
    percent = std::clamp(percent, 0.f, 100.f);
    G.setPlaybackOnlyPastPercentThreshold(percent);
}

static size_t countCustomExplodeSfxFiles_() {
    std::vector<std::string> files;
    std::filesystem::file_time_type dummy{};
    refreshCustomExplodeSfx_(files, dummy);
    return files.size();
}
