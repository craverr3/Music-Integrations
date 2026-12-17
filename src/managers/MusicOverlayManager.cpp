#include "Geode/loader/Event.hpp"
#include "Geode/loader/Log.hpp"
#include "PlaybackManager.hpp"
#include "AdvancedLabelManager.hpp"
#include <Geode/Geode.hpp>
#include <Geode/loader/Dispatch.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/Utils.hpp>
#include <arc/time/Sleep.hpp>

using namespace geode::prelude;

class MusicControlOverlay : public CCLayer {
protected:
    static constexpr float WIDTH = 450.f;
    static constexpr float PERCENT_HEIGHT = 95.f;
    static constexpr float MEDIA_HEIGHT = 125.f;
    static constexpr float SLIDER_LEFT = 70.f;
    static constexpr float SLIDER_WIDTH = 310.f;
    static constexpr float SLIDER_Y = 28.f;
    static constexpr float SLIDER_THICKNESS = 14.f;
    // Scale9 corners are too big for a bar this thin, so it's made bigger and scaled down
    static constexpr float SLIDER_SPRITE_SCALE = 0.2f;
    static constexpr int MIN_PERCENT = 1;
    static constexpr int MAX_PERCENT = 99;

    CCNode* m_percentNode;
    CCLabelBMFont* m_percentTitle;
    CCLabelBMFont* m_percentLabel;
    CCScale9Sprite* m_sliderTrack;
    CCScale9Sprite* m_sliderFill;
    CCSprite* m_sliderThumb;
    CCMenu* m_percentMenu;
    CCMenuItemToggler* m_percentToggle;
    bool m_draggingSlider = false;

    CCNode* m_mediaNode;
	CCScale9Sprite* m_bg;
	Label* m_musicTitle;
    Label* m_musicArtist;
    LazySprite* m_musicImage;
    CCLabelBMFont* m_unavailableLabel;
    CCLabelBMFont* m_autoLabel;
    CCMenu* m_menu;
    //CCMenuItemSpriteExtra* m_settingsBtn;
    CCMenuItemSpriteExtra* m_rewindBtn;
    CCMenuItemSpriteExtra* m_playbackBtn;
    CCMenuItemSpriteExtra* m_skipBtn;
    CCMenuItemToggler* m_autoBtn;
    PlaybackManager& pbm = PlaybackManager::get();
    ListenerHandle m_titleListener;
    ListenerHandle m_artistListener;
    ListenerHandle m_imageListener;
    ListenerHandle m_playbackListener;

    arc::TaskHandle<void> m_pollingTask;
    int m_pollingCooldown = 0;
    bool m_pollingToggle = false;


	bool init() override {
		if (!CCLayer::init())
			return false;
		
        this->setTouchEnabled(true);
        auto touchDispatcher = CCDirector::sharedDirector()->getTouchDispatcher();
        touchDispatcher->addTargetedDelegate(this, -999, true);
		this->setAnchorPoint({ 1, 0 });
		this->setContentSize({ WIDTH, PERCENT_HEIGHT + MEDIA_HEIGHT });
		this->setScale(.5f);
        this->setZOrder(130);

		m_bg = CCScale9Sprite::create(
			"square02b_001.png", { 0.0f, 0.0f, 80.0f, 80.0f }
		);
		m_bg->setContentSize(this->getContentSize());
		m_bg->setColor({ 0, 0, 0 });
		m_bg->setOpacity(205);
		this->addChildAtPosition(m_bg, Anchor::Center);

        m_percentNode = CCNode::create();
        m_percentNode->setContentSize({ WIDTH, PERCENT_HEIGHT });
        m_percentNode->setPosition({ 0.f, MEDIA_HEIGHT });
        m_percentNode->setID("pause-percent"_spr);
        this->addChild(m_percentNode, 1);
        this->createPercentControls();

        auto divider = CCLayerColor::create({ 255, 255, 255, 50 }, WIDTH - 30.f, 2.f);
        divider->setPosition({ 15.f, MEDIA_HEIGHT - 1.f });
        this->addChild(divider, 1);

        m_mediaNode = CCNode::create();
        m_mediaNode->setContentSize({ WIDTH, MEDIA_HEIGHT });
        m_mediaNode->setID("media"_spr);
        this->addChild(m_mediaNode, 1);

        #ifdef GEODE_IS_WINDOWS
        if(pbm.m_mediaManager || Mod::get()->getSavedValue<bool>("hasAuthorized")) {
        #else
        if(Mod::get()->getSavedValue<bool>("hasAuthorized")) {
        #endif
            m_musicTitle = Label::create("No Song", "font_default.fnt"_spr);
            m_musicTitle->addAllFonts();
            m_musicTitle->limitLabelWidth(200.f, 1.5, 0.1f);
            m_musicTitle->setAnchorPoint({0.f, 0.5f});
            m_mediaNode->addChildAtPosition(m_musicTitle, Anchor::Top, ccp(-100, -25));

            m_musicArtist = Label::create("No Artist", "font_default.fnt"_spr);
            m_musicArtist->addAllFonts();
            m_musicArtist->setColor({253, 205, 52});
            m_musicArtist->limitLabelWidth(200.f, 1.2, 0.1f); 
            m_musicArtist->setAnchorPoint({0.f, 0.5f});
            m_mediaNode->addChildAtPosition(m_musicArtist, Anchor::Top, ccp(-100, -55));

            m_musicImage = LazySprite::create({MEDIA_HEIGHT*0.85f, MEDIA_HEIGHT*0.85f});
            m_musicImage->setAutoResize(true);
            m_mediaNode->addChildAtPosition(m_musicImage, Anchor::Left, ccp(10 + m_musicImage->getContentSize().width/2, 0));
            m_musicImage->initWithFile(fmt::format("{}/default.png", Mod::get()->getID()).c_str());

            m_menu = CCMenu::create();
            m_menu->setContentSize({WIDTH*0.75f, MEDIA_HEIGHT/2});
            m_menu->setID("button-menu"_spr);
            m_menu->setLayout(RowLayout::create()
                ->setGap(20.f)
                ->setAxisAlignment(AxisAlignment::Center)
            );

            /*m_settingsBtn = CCMenuItemSpriteExtra::create(
                CCSprite::createWithSpriteFrameName("GJ_optionsBtn02_001.png"),
                this,
                menu_selector(MusicControlOverlay::onSettings)
            );*/

            m_rewindBtn = CCMenuItemSpriteExtra::create(
                CCSprite::create("previous.png"_spr),
                this,
                menu_selector(MusicControlOverlay::onPrevious)
            );

            m_playbackBtn = CCMenuItemSpriteExtra::create(
                CCSprite::createWithSpriteFrameName("GJ_playMusicBtn_001.png"),
                this,
                menu_selector(MusicControlOverlay::onPlayback)
            );

            m_skipBtn = CCMenuItemSpriteExtra::create(
                CCSprite::create("skip.png"_spr),
                this,
                menu_selector(MusicControlOverlay::onSkip)
            );

            m_autoBtn = CCMenuItemToggler::create(
                CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png"),
                CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png"),
                this,
                menu_selector(MusicControlOverlay::onToggleAuto)
            );

            m_autoLabel = CCLabelBMFont::create("Auto", "bigFont.fnt");
            m_autoLabel->setScale(0.7f);

            //m_menu->addChild(m_settingsBtn);
            m_menu->addChild(m_rewindBtn);
            m_menu->addChild(m_playbackBtn);
            m_menu->addChild(m_skipBtn);
            m_menu->addChild(m_autoBtn);
            m_menu->setTouchPriority(-999);
            m_menu->updateLayout();
            m_mediaNode->addChildAtPosition(m_menu, Anchor::Bottom, ccp(10, MEDIA_HEIGHT/4));
            m_mediaNode->addChildAtPosition(m_autoLabel, Anchor::Bottom, ccp(150, MEDIA_HEIGHT/4));
        } else {
            m_unavailableLabel = CCLabelBMFont::create("Media Controls Unavailable", "goldFont.fnt");
            m_mediaNode->addChildAtPosition(m_unavailableLabel, Anchor::Center);
        }

		

		return true;
	}

    static int getPausePercent() {
        return static_cast<int>(Mod::get()->getSettingValue<int64_t>("pause_percent"));
    }

    void createPercentControls() {
        m_percentTitle = CCLabelBMFont::create("Pause at", "bigFont.fnt");
        m_percentTitle->setScale(0.7f);
        m_percentTitle->setAnchorPoint({ 0.f, 0.5f });
        m_percentTitle->setPosition({ 18.f, 68.f });
        m_percentNode->addChild(m_percentTitle);

        m_percentLabel = CCLabelBMFont::create("50%", "goldFont.fnt");
        m_percentLabel->setScale(1.1f);
        m_percentLabel->setAnchorPoint({ 0.f, 0.5f });
        m_percentLabel->setPosition({ 18.f + m_percentTitle->getScaledContentSize().width + 12.f, 70.f });
        m_percentNode->addChild(m_percentLabel);

        auto createBar = [this](float width, ccColor3B color, GLubyte opacity) {
            auto bar = CCScale9Sprite::create("square02b_001.png", { 0.0f, 0.0f, 80.0f, 80.0f });
            bar->setScale(SLIDER_SPRITE_SCALE);
            bar->setContentSize(CCSize(width, SLIDER_THICKNESS) / SLIDER_SPRITE_SCALE);
            bar->setColor(color);
            bar->setOpacity(opacity);
            bar->setAnchorPoint({ 0.f, 0.5f });
            bar->setPosition({ SLIDER_LEFT, SLIDER_Y });
            m_percentNode->addChild(bar);
            return bar;
        };
        m_sliderTrack = createBar(SLIDER_WIDTH, { 255, 255, 255 }, 70);
        m_sliderFill = createBar(SLIDER_WIDTH, { 253, 205, 52 }, 255);

        m_sliderThumb = CCSprite::create("sliderthumb.png");
        m_percentNode->addChild(m_sliderThumb, 1);

        m_percentMenu = CCMenu::create();
        m_percentMenu->setContentSize(m_percentNode->getContentSize());
        m_percentMenu->ignoreAnchorPointForPosition(false);
        m_percentMenu->setAnchorPoint({ 0.f, 0.f });
        m_percentMenu->setPosition({ 0.f, 0.f });
        m_percentMenu->setID("percent-menu"_spr);
        m_percentNode->addChild(m_percentMenu, 2);

        auto createArrow = [this](bool right, float x) {
            auto spr = CCSprite::createWithSpriteFrameName("GJ_arrow_03_001.png");
            spr->setFlipX(right);
            limitNodeSize(spr, { 34.f, 34.f }, 2.f, 0.1f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(MusicControlOverlay::onPercentArrow));
            btn->setTag(right ? 1 : -1);
            btn->setPosition({ x, SLIDER_Y });
            m_percentMenu->addChild(btn);
        };
        createArrow(false, 32.f);
        createArrow(true, WIDTH - 32.f);

        m_percentToggle = CCMenuItemToggler::create(
            CCSprite::createWithSpriteFrameName("GJ_checkOff_001.png"),
            CCSprite::createWithSpriteFrameName("GJ_checkOn_001.png"),
            this,
            menu_selector(MusicControlOverlay::onTogglePercent)
        );
        m_percentToggle->setPosition({ WIDTH - 32.f, 69.f });
        m_percentMenu->addChild(m_percentToggle);
        m_percentMenu->setTouchPriority(-999);

        this->refreshPercentControls();
    }

    // Shows the current values of the settings, as those can also be changed from the mod's settings
    void refreshPercentControls() {
        bool enabled = Mod::get()->getSettingValue<bool>("pause_at_percent");
        m_percentToggle->toggle(enabled);
        this->updatePercentDisplay(enabled);
    }

    void updatePercentDisplay(bool enabled) {
        int percent = getPausePercent();
        m_percentLabel->setString(fmt::format("{}%", percent).c_str());

        float progress = static_cast<float>(percent - MIN_PERCENT) / (MAX_PERCENT - MIN_PERCENT);
        float x = SLIDER_WIDTH * std::clamp(progress, 0.f, 1.f);
        m_sliderThumb->setPosition({ SLIDER_LEFT + x, SLIDER_Y });
        m_sliderFill->setContentSize(CCSize(std::max(x, SLIDER_THICKNESS), SLIDER_THICKNESS) / SLIDER_SPRITE_SCALE);

        GLubyte opacity = enabled ? 255 : 100;
        m_percentTitle->setOpacity(opacity);
        m_percentLabel->setOpacity(opacity);
        m_sliderFill->setOpacity(opacity);
        m_sliderThumb->setOpacity(opacity);
    }

    void setPausePercent(int percent) {
        percent = std::clamp(percent, MIN_PERCENT, MAX_PERCENT);
        if (percent == getPausePercent()) return;
        Mod::get()->setSettingValue<int64_t>("pause_percent", percent);
        this->updatePercentDisplay(Mod::get()->getSettingValue<bool>("pause_at_percent"));
    }

    void setPausePercentFromTouch(CCTouch* touch) {
        float x = m_percentNode->convertToNodeSpace(touch->getLocation()).x;
        float progress = std::clamp((x - SLIDER_LEFT) / SLIDER_WIDTH, 0.f, 1.f);
        this->setPausePercent(MIN_PERCENT + static_cast<int>(std::round(progress * (MAX_PERCENT - MIN_PERCENT))));
    }

    void onPercentArrow(CCObject* sender) {
        this->setPausePercent(getPausePercent() + sender->getTag());
    }

    void onTogglePercent(CCObject*) {
        // The toggler switches its own sprite after this
        bool enabled = !Mod::get()->getSettingValue<bool>("pause_at_percent");
        Mod::get()->setSettingValue<bool>("pause_at_percent", enabled);
        this->updatePercentDisplay(enabled);
    }

    static bool isTouchingMenuItem(CCMenu* menu, CCPoint const& worldPos) {
        if (!menu) return false;
        for (auto item : CCArrayExt<CCMenuItem*>(menu->getChildren())) {
            if (!item->isVisible() || !item->isEnabled()) continue;

            auto local = item->convertToNodeSpace(worldPos);
            CCRect itemBounds = { 0.f, 0.f, item->getContentSize().width, item->getContentSize().height };
            if (itemBounds.containsPoint(local)) return true;
        }
        return false;
    }

    /*void onSettings(CCObject*) {
        openSettingsPopup(Mod::get(), false);
    }*/

    void onPlayback(CCObject*) {
        pbm.toggleControl();
    }

    void onSkip(CCObject*) {
        pbm.skip(true);
    }

    void onPrevious(CCObject*) {
        pbm.skip(false);
    }

    void onToggleAuto(CCObject* btn) {
        auto enabled = Mod::get()->getSavedValue<bool>("autoEnabled");
        Mod::get()->setSavedValue<bool>("autoEnabled", !enabled);
    }

	static MusicControlOverlay* create() {
		auto ret = new MusicControlOverlay();
		if (ret && ret->init()) {
			ret->autorelease();
			return ret;
		}
		CC_SAFE_DELETE(ret);
		return nullptr;
	}

	void show(bool show) {
		this->stopAllActions();
        auto anchorStr = Mod::get()->getSettingValue<std::string>("overlay_anchor");

        Anchor anchor = Anchor::BottomRight;
        int offsetX = 5;
        int offsetY = 10;
        int slideLenth = 235;

        if (anchorStr == "Top Left") {
            anchor = Anchor::TopLeft;
            offsetX = 5;
            offsetY = -10;
            this->setAnchorPoint({ 0, 1 });
            slideLenth = -235;
        }
        else if (anchorStr == "Top Right") {
            anchor = Anchor::TopRight;
            offsetX = -5;
            offsetY = -10;
            this->setAnchorPoint({ 1, 1 });
            slideLenth = 235;
        }
        else if (anchorStr == "Bottom Left") {
            anchor = Anchor::BottomLeft;
            offsetX = 5;
            offsetY = 10;
            this->setAnchorPoint({ 0, 0 });
            slideLenth = -235;
        }
        else if (anchorStr == "Bottom Right") {
            anchor = Anchor::BottomRight;
            offsetX = -5;
            offsetY = 10;
            this->setAnchorPoint({ 1, 0 });
            slideLenth = 235;
        }
        else if (anchorStr == "Middle Left") {
            anchor = Anchor::Left;
            offsetX = 5;
            offsetY = 0;
            this->setAnchorPoint({ 0, 0.5 });
            slideLenth = -235;
        }
        else if (anchorStr == "Middle Right") {
            anchor = Anchor::Right;
            offsetX = -5;
            offsetY = 0;
            this->setAnchorPoint({ 1, 0.5 });
            slideLenth = 235;
        }

        if (show) {
            int highest = CCScene::get()->getHighestChildZ();
            this->setZOrder(highest + 1);
            
            this->setPosition(AnchorLayout::getAnchoredPosition(CCScene::get(), anchor, ccp(offsetX + slideLenth, offsetY)));
             auto pos = AnchorLayout::getAnchoredPosition(CCScene::get(), anchor, ccp(offsetX, offsetY));
		    this->runAction(CCEaseExponentialOut::create(CCMoveTo::create(0.75f, pos)));
        } else {
            auto pos = AnchorLayout::getAnchoredPosition(CCScene::get(), anchor, ccp(offsetX + slideLenth, offsetY));
		    this->runAction(CCEaseExponentialOut::create(CCMoveTo::create(0.75f, pos)));
        }
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent* event) override {
        auto touchPosWorld = touch->getLocation();
        auto touchPos = this->convertToNodeSpace(touchPosWorld);

        CCRect bounds = { 0.f, 0.f, this->getContentSize().width, this->getContentSize().height };
        if (!bounds.containsPoint(touchPos))
            return false;

        if (isTouchingMenuItem(m_menu, touchPosWorld) || isTouchingMenuItem(m_percentMenu, touchPosWorld)) {
            return false;
        }

        auto sliderPos = m_percentNode->convertToNodeSpace(touchPosWorld);
        CCRect sliderBounds = { SLIDER_LEFT - 15.f, SLIDER_Y - 20.f, SLIDER_WIDTH + 30.f, 40.f };
        if (sliderBounds.containsPoint(sliderPos)) {
            m_draggingSlider = true;
            this->setPausePercentFromTouch(touch);
        }

        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent* event) override {
        if (m_draggingSlider) this->setPausePercentFromTouch(touch);
    }

    void ccTouchEnded(CCTouch* touch, CCEvent* event) override {
        m_draggingSlider = false;
    }

    void ccTouchCancelled(CCTouch* touch, CCEvent* event) override {
        m_draggingSlider = false;
    }

    void onEnter() override {
        CCLayer::onEnter();
        CCDirector::sharedDirector()->getTouchDispatcher()->addTargetedDelegate(this, -999, true);
        m_titleListener = PlaybackManager::SongUpdateEvent("title-update"_spr).listen([this](auto title) {
            if (!this->getParent()) return ListenerResult::Propagate;
            if (!title.empty()) this->updateTitle(title);
            return ListenerResult::Propagate;
        });
        m_artistListener = PlaybackManager::SongUpdateEvent("artist-update"_spr).listen([this](auto artist) {
            if (!this->getParent()) return ListenerResult::Propagate;
            if (!artist.empty()) this->updateArtist(artist);
            return ListenerResult::Propagate;
        });

        if (!pbm.isWindows()) {
            m_imageListener = PlaybackManager::SongUpdateEvent("image-update"_spr).listen([this](auto image) {
                if (!this->getParent()) return ListenerResult::Propagate;
                if (!image.empty()) this->updateImageFromUrl(image);
                return ListenerResult::Propagate;
            });
        } else {
            m_imageListener = PlaybackManager::ThumbnailUpdateEvent("image-update"_spr).listen([this](auto image) {
                if (!this->getParent()) return ListenerResult::Propagate;
                if (!image.empty()) this->updateImageFromData(image);
                return ListenerResult::Propagate;
            });
            #ifdef GEODE_IS_WINDOWS
            if (pbm.m_mediaManager) {
                pbm.getCurrentSongThumbnail([this](std::vector<uint8_t> data) {
                    if (!this->getParent()) return;
                    this->updateImageFromData(data);
                });
            }
            #endif
        }
        m_playbackListener = PlaybackManager::PlaybackUpdateEvent("playback-update"_spr).listen([this](bool status) {
            togglePlaybackBtn(status);
        });
        if(Mod::get()->getSavedValue<bool>("hasAuthorized") && !pbm.isWindows()) {
            std::string token = Mod::get()->getSavedValue<std::string>("spotify-token", "");
            if (token.empty()) {
                log::error("No Spotify token available");
                return;
            }

            PlaybackManager::get().spotifyGetPlaybackInfo(token, 0);

            arc::Notify notify;

            async::spawn([notify] -> arc::Future<> {
                while (true) {
                    notify.notifyOne();
                    co_await arc::sleep(asp::Duration::fromSecs(1));
                }
            });

            m_pollingTask = async::spawn([notify, token, this] -> arc::Future<> {
                while (true) {
                    co_await notify.notified();
                    if (m_pollingCooldown > 0) m_pollingCooldown -= 1;
                    
                    if (m_pollingCooldown <= 0 && m_pollingToggle &&Mod::get()->getSavedValue<bool>("hasAuthorized")) {
                        PlaybackManager::get().spotifyGetPlaybackInfo(token, 0);
                        m_pollingCooldown = 4;
                    }
                }
            });
        }
    }

    void onExit() override {
        this->show(false);
        m_titleListener.destroy();
        m_artistListener.destroy();
        m_playbackListener.destroy();
        m_imageListener.destroy();
        if (m_pollingTask.isValid()) m_pollingTask.abort();
        CCLayer::onExit();
    }

public:
	static MusicControlOverlay* get() {
        auto om = OverlayManager::get();
        if (!om) return nullptr;
		if (auto existing = OverlayManager::get()->getChildByType<MusicControlOverlay>(0)) {
			return existing;
		}
		auto create = MusicControlOverlay::create();
		create->setID("overlay"_spr);
        create->setPosition(AnchorLayout::getAnchoredPosition(CCScene::get(), Anchor::BottomRight, ccp(230, 10)));
		//CCScene::get()->addChildAtPosition(create, Anchor::BottomRight, ccp(205, 10), false);
        OverlayManager::get()->addChild(create);
		return create;
	}

	void updateValues(bool show) {
        m_draggingSlider = false;
        this->refreshPercentControls();
        // The percentage can still be changed if there are no media controls
        if (!m_musicTitle || !m_musicArtist) return this->show(show);
        #ifdef GEODE_IS_WINDOWS
        if (pbm.m_mediaManager) {
            auto title = pbm.getCurrentSongTitle();
            auto artist = pbm.getCurrentSongArtist();

            m_musicTitle->setString(title.has_value() ? title->c_str() : "No Song");
            m_musicTitle->limitLabelWidth(200.f, 1.5, 0.1f);

            m_musicArtist->setString(artist.has_value() ? artist->c_str() : "No Artist");
            m_musicArtist->limitLabelWidth(200.f, 1.2, 0.1f);
            
            pbm.isPlaybackActive([this](bool isPlaying) {
                auto status = isPlaying;
                m_playbackBtn->setNormalImage(CCSprite::createWithSpriteFrameName(
                status ? 
                    "GJ_pauseBtn_001.png" :
                    "GJ_playMusicBtn_001.png"
                ));
                m_playbackBtn->updateSprite();
            });


        }
        #endif
        if (Mod::get()->getSavedValue<bool>("hasAuthorized") && !pbm.isWindows()) {
            m_pollingToggle = show;
            if (m_pollingCooldown == 0) {
                std::string token = Mod::get()->getSavedValue<std::string>("spotify-token", "");
                if (token.empty()) {
                    log::error("No Spotify token available");
                    return;
                }

                PlaybackManager::get().spotifyGetPlaybackInfo(token, 0);
                m_pollingCooldown = 4;
            }
        }
        if (Mod::get()->getSavedValue<bool>("autoEnabled")) {
            m_autoBtn->toggle(true);
        }
		this->show(show);
	}

    void updateTitle(std::string title) {
        if (!m_musicTitle) return;

        m_musicTitle->setString(title.length() != 0 ? title.c_str() : "No Song");
        m_musicTitle->limitLabelWidth(200.f, 1.5, 0.1f);
    }

    void updateArtist(std::string artist) {
        if (!m_musicArtist) return;

        m_musicArtist->setString(artist.length() != 0 ? artist.c_str() : "No Artist");
        m_musicArtist->limitLabelWidth(200.f, 1.2, 0.1f);
    }

    void updateImageFromUrl(std::string url) {
        if (!m_musicImage || url.empty()) return;

        m_mediaNode->removeChild(m_musicImage);
        m_musicImage = LazySprite::create({MEDIA_HEIGHT*0.85f, MEDIA_HEIGHT*0.85f}, true);
        m_musicImage->setZOrder(1);
        m_mediaNode->addChildAtPosition(m_musicImage, Anchor::Left, ccp(10 + m_musicImage->getContentSize().width/2, 0));
        m_musicImage->setAutoResize(true);
        m_musicImage->loadFromUrl(url);
    }

    void updateImageFromData(std::vector<uint8_t> data) {
        if (!m_musicImage) return;

        m_mediaNode->removeChild(m_musicImage);
        m_musicImage = LazySprite::create({MEDIA_HEIGHT*0.85f, MEDIA_HEIGHT*0.85f}, true);
        m_musicImage->setZOrder(1);
        m_mediaNode->addChildAtPosition(m_musicImage, Anchor::Left, ccp(10 + m_musicImage->getContentSize().width/2, 0));
        m_musicImage->setAutoResize(true);
        if (data.empty()) {
            m_musicImage->loadFromFile(fmt::format("{}/default.png", Mod::get()->getID()).c_str());
        } else {
            m_musicImage->loadFromData(data);
        }
    }

    void togglePlaybackBtn(bool status) {
        if (!m_playbackBtn) return;

        m_playbackBtn->setNormalImage(CCSprite::createWithSpriteFrameName(
            status ? 
                "GJ_pauseBtn_001.png" :
                "GJ_playMusicBtn_001.png"
        ));
        m_playbackBtn->updateSprite();
    }
};