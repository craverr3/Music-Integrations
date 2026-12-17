#include "Geode/loader/GameEvent.hpp"
#include <Geode/Geode.hpp>
#include <Geode/modify/FMODAudioEngine.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/CCKeyboardDispatcher.hpp>
#include <Geode/modify/CCScene.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/CustomSongWidget.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/CCDirector.hpp>

#include "managers/MusicOverlayManager.cpp"
#include "managers/PlaybackManager.hpp"
#include "ui/linkSpotify.hpp"
#include "managers/httpManager.hpp"

#ifdef GEODE_IS_WINDOWS

#include <Windows.h>

#endif

#define WINRT_CPPWINRT

bool m_rebindWindowOpen = false;
int m_rateLimitCounter = 0;
async::TaskHolder<web::WebResponse> m_listener;

$on_mod(Loaded) {
    #ifdef GEODE_IS_WINDOWS
    if(PlaybackManager::get().isWindows()) PlaybackManager::get().getMediaManager();

    GameEvent(geode::GameEventType::Exiting).listen([] {
        log::debug("Goodbye!");
        PlaybackManager::get().removeMediaManager();
    }).leak();
    #endif

    auto dummy = Label::create("", "font_default.fnt"_spr);
    dummy->addAllFonts();

    if (Mod::get()->getSavedValue<bool>("hasAuthorized") && !PlaybackManager::get().isWindows()) {
        SpotifyAuth::get()->refresh([](std::string newToken) {
            log::debug("Token refreshed on load");
        });
    }

    listenForKeybindSettingPresses("key_overlay", [](Keybind key, bool down, bool repeat, double time) {
        if (!key.key) return;
        if (!CCScene::get()) return;

        auto overlay = MusicControlOverlay::get();
        if (!overlay) return;
        if (down && !repeat) {
            overlay->updateValues(true);
        } else if (!down) {
            overlay->updateValues(false);
        }
    });

    GameEvent(geode::GameEventType::Loaded).listen([] {
        if (Mod::get()->getSavedValue<bool>("hasAuthorized") == false && PlaybackManager::get().isWindows() == false) {
            createQuickPopup("Link Spotify", "Please link your Spotify account to use Music Integrations <cc>(You will have 2 minutes to authenticate)</c>", "Link Now", "Close",
                [](auto, bool btn2) {
                    if (btn2) return;
                    SpotifyAuth::get()->start([](std::string code) {
                        auto req = web::WebRequest();

                        m_listener.spawn(
                            req.post("https://craftify.thatgravyboat.tech/api/v1/public/auth?type=auth&code=" + code, geode::getMod()),
                            [](web::WebResponse value) {
                                auto jsonResult = value.json();
                                if (!jsonResult.isOk()) {
                                    log::error("Failed to parse JSON response");
                                    return;
                                }
                                
                                auto jsonUnwrap = jsonResult.unwrap();
                                if (!jsonUnwrap.contains("access_token")) {
                                    log::error("No access_token in response!");
                                    return;
                                }
                                
                                auto tokenResult = jsonUnwrap["access_token"].asString();
                                if (!tokenResult.isOk()) {
                                    log::error("Failed to get access_token as string");
                                    return;
                                }

                                auto refreshResult = jsonUnwrap["refresh_token"].asString();
                                if (!refreshResult.isOk()) {
                                    log::error("Failed to get refresh_token as string");
                                    return;
                                }
                                
                                std::string token = tokenResult.unwrap();
                                std::string refresh = refreshResult.unwrap();
                                Mod::get()->setSavedValue("spotify-token", token);
                                Mod::get()->setSavedValue("spotify-refresh", refresh);
                                log::info("Successfully saved Spotify token");
                                Mod::get()->setSavedValue("hasAuthorized", true);
                            }
                        );
                    });
                    web::openLinkInBrowser("https://accounts.spotify.com/authorize?client_id=7314a0ab3c734b2caa4b483032cdd91f&response_type=code&redirect_uri=http://127.0.0.1:21851/&scope=user-read-playback-state user-modify-playback-state");
                }
            );
        }

        arc::Notify notify;

        PlaybackManager::RateLimitUpdate("rate-limit-update"_spr).listen([] {
            if(Mod::get()->getSavedValue<bool>("isRateLimited")) {
                log::debug("rate limited!");
                return;
            }
            m_rateLimitCounter += 1;
            if (m_rateLimitCounter >= 10) {
                log::debug("Rate limit hit! {}", m_rateLimitCounter);
                Mod::get()->setSavedValue<bool>("isRateLimited", true);
                CCSprite* warning = CCSprite::create("/foxy_1.png"_spr);
                CCSize winSize = CCDirector::get()->getWinSize();
                float scaleRatio = (winSize.height / warning->getContentSize().height);
                warning->setScaleX(scaleRatio);
                warning->setScaleY(scaleRatio);
                CCScene::get()->addChildAtPosition(warning, Anchor::Center, {0, 0}, false);
                CCArray* frames = CCArray::create();
                for (int i = 1; i <= 14; i++) {
                    auto filename = fmt::format("/foxy_{}.png"_spr, i);
                    auto texture = CCTextureCache::sharedTextureCache()->addImage(filename.c_str(), false);
                    if (texture) {
                        auto frame = CCSpriteFrame::createWithTexture(texture, CCRectMake(0, 0, texture->getContentSize().width, texture->getContentSize().height));
                        frames->addObject(frame);
                    }
                }

                CCAnimation* anim = CCAnimation::createWithSpriteFrames(frames, 0.1f);
                CCAnimate* animate = CCAnimate::create(anim);

                warning->runAction(
                    CCSequence::create(
                        CallFuncExt::create([]() {
                            FMODAudioEngine::sharedEngine()->playEffect("/fnafjumpscare.ogg"_spr);
                        }),
                        animate,
                        CallFuncExt::create([warning]() {
                            warning->removeFromParent();
                        }),
                        nullptr
                    )
                );
            }
        }).leak();

        async::spawn([notify] -> arc::Future<> {
            while (true) {
                notify.notifyOne();
                co_await arc::sleep(asp::Duration::fromMillis(1000));
            }
        });

        async::spawn([notify] -> arc::Future<> {
            while (true) {
                co_await notify.notified();
                if (m_rateLimitCounter > 0) {
                    m_rateLimitCounter -= 1;
                }
                if (Mod::get()->getSavedValue<bool>("isRateLimited") && m_rateLimitCounter == 0) {
                    log::debug("No longer rate limited!");
                    Mod::get()->setSavedValue("isRateLimited", false);
                }
            }
        });

    }).leak(); 
}


// Whether the game's own music was playing the last time the FMOD hook checked
static bool s_lastMusicState = false;

//End goal is to stop relying on this
class $modify(FMODAudioEngine) {
    void update(float p0) {
        FMODAudioEngine::update(p0);
        if (!Mod::get()->getSavedValue<bool>("autoEnabled") || PlayLayer::get()) return;
        auto lel = LevelEditorLayer::get();
        if (lel && lel->m_playbackActive) return;

        bool currentMusicState = FMODAudioEngine::isMusicPlaying(0);
        if (currentMusicState != s_lastMusicState) {
            PlaybackManager& pbm = PlaybackManager::get();
            if (currentMusicState) {
                pbm.control(false);
            } else {
                pbm.control(true);
            }
            s_lastMusicState = currentMusicState;
        }

    }
};

class $modify(CCScene) {
    int getHighestChildZ() {
        if(auto mco = CCScene::get()->getChildByType<MusicControlOverlay>(0)) {
            mco->setZOrder(0);
            int result = CCScene::getHighestChildZ();
            result > 130 ? mco->setZOrder(result) : mco->setZOrder(130);
            return result;
        } else {
            return CCScene::getHighestChildZ();
        }
    }
};

class $modify(LevelEditorLayer) {
    void onPlaytest() {        
        LevelEditorLayer::onPlaytest();
        if (!Mod::get()->getSavedValue<bool>("autoEnabled")) return;
        auto& pbm = PlaybackManager::get();
        pbm.control(false);
        pbm.m_immune = true;
    }
    void onStopPlaytest() {
        auto playtest = GJBaseGameLayer::get()->m_playbackMode;
        LevelEditorLayer::onStopPlaytest();
        if (!Mod::get()->getSavedValue<bool>("autoEnabled") || static_cast<int>(playtest) == 0) return;
        auto& pbm = PlaybackManager::get();
        pbm.m_immune = false;
        if(!FMODAudioEngine::sharedEngine()->isMusicPlaying(0)) pbm.control(true);
    }
    bool init(GJGameLevel* p0, bool p1) {
        if (!LevelEditorLayer::init(p0, p1)) return false;
        // Not gated behind auto, as pause at percentage may have paused media before entering the editor
        auto& pbm = PlaybackManager::get();
        pbm.m_immune = false;
        pbm.control(true);
        return true;
    }
};

class $modify(MIPlayLayer, PlayLayer) {
    struct Fields {
        // Platformer levels don't have a percentage
        bool m_hasPercentage = false;
        bool m_pauseAtPercent = false;
        int64_t m_pausePercent = 0;
        // Set once media was paused for this attempt, so it isn't paused again if the player resumes it themselves
        bool m_reachedPercent = false;
        // Set when media may have to start playing again, so on new attempts and when the percentage changes
        bool m_recheck = true;
    };

    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        bool hasPercentage = !level->isPlatformer();
        bool pauseAtPercent = hasPercentage && Mod::get()->getSettingValue<bool>("pause_at_percent");
        m_fields->m_hasPercentage = hasPercentage;
        m_fields->m_pauseAtPercent = pauseAtPercent;

        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) return false;

        if (pauseAtPercent) {
            PlaybackManager::get().m_immune = false;
            // Media can be playing when leaving the level, so make sure the menu music gets noticed
            s_lastMusicState = false;
            return true;
        }

        if (!Mod::get()->getSavedValue<bool>("autoEnabled")) return true;
        auto& pbm = PlaybackManager::get();
        pbm.control(false);
        pbm.m_immune = true;
        return true;
    }
    void resetLevel() {
        PlayLayer::resetLevel();
        m_fields->m_recheck = true;
    }
    // Whether media should be paused in this attempt at all
    bool isAttemptEligible() {
        if (!Mod::get()->getSettingValue<bool>("pause_only_from_start")) return true;
        return !m_isPracticeMode && !m_startPosObject;
    }
    // The overlay can turn this on or off in the middle of a level
    void updatePauseAtPercent() {
        auto fields = m_fields.self();
        bool enabled = Mod::get()->getSettingValue<bool>("pause_at_percent");
        if (enabled == fields->m_pauseAtPercent) return;
        fields->m_pauseAtPercent = enabled;

        auto& pbm = PlaybackManager::get();
        if (enabled) {
            pbm.m_immune = false;
            s_lastMusicState = false;
            fields->m_recheck = true;
            return;
        }
        fields->m_reachedPercent = false;
        if (Mod::get()->getSavedValue<bool>("autoEnabled")) {
            // Back to auto, which keeps media paused for the whole level
            pbm.control(false);
            pbm.m_immune = true;
        } else {
            pbm.control(true);
        }
    }
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto fields = m_fields.self();
        if (!fields->m_hasPercentage) return;
        this->updatePauseAtPercent();
        if (!fields->m_pauseAtPercent || !m_player1 || m_player1->m_isDead) return;

        auto pausePercent = Mod::get()->getSettingValue<int64_t>("pause_percent");
        if (pausePercent != fields->m_pausePercent) {
            fields->m_pausePercent = pausePercent;
            fields->m_recheck = true;
        }

        bool shouldPause = this->getCurrentPercent() >= static_cast<float>(pausePercent) && this->isAttemptEligible();
        if (fields->m_recheck) {
            fields->m_recheck = false;
            // Respawning past the percentage (practice checkpoints) keeps media paused
            if (!shouldPause) {
                fields->m_reachedPercent = false;
                PlaybackManager::get().control(true);
            }
        }
        if (shouldPause && !fields->m_reachedPercent) {
            fields->m_reachedPercent = true;
            PlaybackManager::get().control(false);
        }
    }
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        PlayLayer::destroyPlayer(player, object);
        auto fields = m_fields.self();
        if (!fields->m_reachedPercent) return;
        // This also gets called without the player dying (anticheat spike, noclip)
        if (!m_player1 || !m_player1->m_isDead) return;
        // In practice the next checkpoint may still be past the percentage, so the next attempt decides
        if (m_isPracticeMode) return;
        fields->m_reachedPercent = false;
        PlaybackManager::get().control(true);
    }
    void onQuit() {
        bool pauseAtPercent = m_fields->m_pauseAtPercent;
        PlayLayer::onQuit();
        bool autoEnabled = Mod::get()->getSavedValue<bool>("autoEnabled");
        if (!autoEnabled && !pauseAtPercent) return;
        auto& pbm = PlaybackManager::get();
        pbm.m_immune = false;
        // With auto on, media stays paused while the menu music is playing
        if (!autoEnabled || !FMODAudioEngine::sharedEngine()->isMusicPlaying(0)) pbm.control(true);
    }
};

class $modify (EditorUI) {
    void onPlayback(CCObject* sender) {
        EditorUI::onPlayback(sender);
        if (!Mod::get()->getSavedValue<bool>("autoEnabled")) return;
        PlaybackManager& pbm = PlaybackManager::get();
        if (EditorUI::m_playbackActive) {
            pbm.control(false);
        } else {
            pbm.control(true);
        }
    }
};