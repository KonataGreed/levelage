#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/loader/GameEvent.hpp>
#include <Geode/ui/OverlayManager.hpp>
#include <Geode/ui/TextInput.hpp>
#include "years.hpp"
#include <Geode/modify/LevelBrowserLayer.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/web.hpp>
#include <sstream>
#include <vector>
using namespace geode::prelude;

static double speedValue() {
    return Mod::get()->getSettingValue<double>("speed");
}

static bool safeOn() {
    auto m = Mod::get();
    bool cheats = m->getSettingValue<bool>("noclip") || speedValue() != 1.0;
    return m->getSettingValue<bool>("safe-mode") || (m->getSettingValue<bool>("auto-safe") && cheats);
}

static std::vector<int> parseVer(std::string s) {
    if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.erase(0, 1);
    std::vector<int> v;
    std::stringstream ss(s);
    std::string p;
    while (std::getline(ss, p, '.')) v.push_back(std::atoi(p.c_str()));
    v.resize(3);
    return v;
}

static void checkUpdate(bool manual);

static void doUpdate(std::string url) {
    async::spawn(web::WebRequest().userAgent("levelage").get(url), [](web::WebResponse res) {
        if (!res.ok()) {
            FLAlertLayer::create("LevelAge", "No se pudo descargar la actualización.", "OK")->show();
            return;
        }
        auto path = dirs::getModsDir() / "konata_greed.levelage.geode";
        if (file::writeBinary(path, res.data()).isErr()) {
            FLAlertLayer::create("LevelAge", "No se pudo guardar el archivo.", "OK")->show();
            return;
        }
        FLAlertLayer::create("LevelAge", "Actualizado. Reinicia el juego para aplicar.", "OK")->show();
    });
}

static void checkUpdate(bool manual) {
    auto req = web::WebRequest().userAgent("levelage").get("https://api.github.com/repos/KonataGreed/levelage/releases/latest");
    async::spawn(std::move(req), [manual](web::WebResponse res) {
        auto cur = Mod::get()->getVersion().toVString();
        if (!res.ok()) {
            if (manual) FLAlertLayer::create("LevelAge", "No se pudo consultar GitHub.", "OK")->show();
            return;
        }
        auto json = res.json();
        if (json.isErr()) return;
        auto v = json.unwrap();
        std::string tag = v["tag_name"].asString().unwrapOr("");
        std::string url;
        auto assets = v["assets"].asArray();
        if (assets.isOk()) for (auto& a : assets.unwrap()) {
            std::string name = a["name"].asString().unwrapOr("");
            if (name.size() > 6 && name.substr(name.size() - 6) == ".geode") {
                url = a["browser_download_url"].asString().unwrapOr("");
            }
        }
        if (tag.empty() || url.empty() || !(parseVer(tag) > parseVer(cur))) {
            if (manual) FLAlertLayer::create("LevelAge", "Ya tienes la última versión.", "OK")->show();
            return;
        }
        createQuickPopup(
            "LevelAge",
            fmt::format("Hay una versión nueva: {} (tienes {}).", tag, cur),
            "Luego", "Actualizar",
            [url](FLAlertLayer*, bool update) {
                if (update) doUpdate(url);
            }
        );
    });
}

static void toggleSetting(char const* key) {
    auto m = Mod::get();
    m->setSettingValue<bool>(key, !m->getSettingValue<bool>(key));
}

class LAPopup : public Popup {
protected:
    CCLabelBMFont* m_speedLabel = nullptr;

    void addToggle(char const* key, char const* text, float x, float y) {
        auto t = CCMenuItemExt::createTogglerWithStandardSprites(0.6f, [key](CCMenuItemToggler*) {
            toggleSetting(key);
        });
        t->toggle(Mod::get()->getSettingValue<bool>(key));
        t->setPosition({x, y});
        m_buttonMenu->addChild(t);
        auto label = CCLabelBMFont::create(text, "bigFont.fnt");
        label->setAnchorPoint({0.f, 0.5f});
        label->setScale(0.4f);
        label->setPosition({x + 16.f, y});
        m_mainLayer->addChild(label);
    }

    void addButton(char const* text, float x, float y, geode::Function<void(CCMenuItemSpriteExtra*)> cb) {
        auto spr = ButtonSprite::create(text);
        spr->setScale(0.6f);
        auto b = CCMenuItemExt::createSpriteExtra(spr, std::move(cb));
        b->setPosition({x, y});
        m_buttonMenu->addChild(b);
    }

    void changeSpeed(double delta) {
        double v = std::clamp(speedValue() + delta, 0.1, 3.0);
        Mod::get()->setSettingValue<double>("speed", v);
        m_speedLabel->setString(fmt::format("Velocidad: {:.1f}x", speedValue()).c_str());
    }

    bool init() {
        if (!Popup::init(360.f, 250.f)) return false;
        this->setTitle("LevelAge");

        addToggle("noclip", "Noclip", 30.f, 195.f);
        addToggle("safe-mode", "Safe mode", 30.f, 165.f);
        addToggle("auto-safe", "Auto safe", 30.f, 135.f);
        addToggle("hide-player", "Ocultar jugador", 190.f, 195.f);
        addToggle("hide-attempts", "Ocultar intentos", 190.f, 165.f);
        addToggle("enabled", "Filtrar por ano", 190.f, 135.f);

        m_speedLabel = CCLabelBMFont::create("", "bigFont.fnt");
        m_speedLabel->setScale(0.45f);
        m_speedLabel->setPosition({180.f, 100.f});
        m_mainLayer->addChild(m_speedLabel);
        changeSpeed(0.0);
        addButton("-", 80.f, 100.f, [this](auto) { changeSpeed(-0.1); });
        addButton("+", 280.f, 100.f, [this](auto) { changeSpeed(0.1); });

        auto yearText = CCLabelBMFont::create("Ano:", "bigFont.fnt");
        yearText->setScale(0.45f);
        yearText->setPosition({125.f, 65.f});
        m_mainLayer->addChild(yearText);

        auto input = TextInput::create(80.f, "2024");
        input->setCommonFilter(CommonFilter::Uint);
        input->setMaxCharCount(4);
        input->setString(std::to_string(Mod::get()->getSettingValue<int64_t>("year")));
        input->setCallback([](std::string const& s) {
            if (s.size() != 4) return;
            int y = std::atoi(s.c_str());
            if (y >= 2013 && y <= 2026) Mod::get()->setSettingValue<int64_t>("year", y);
        });
        input->setPosition({200.f, 65.f});
        m_mainLayer->addChild(input);

        addButton("Buscar actualizacion", 180.f, 28.f, [](auto) { checkUpdate(true); });
        return true;
    }

public:
    static LAPopup* create() {
        auto p = new LAPopup;
        if (p->init()) {
            p->autorelease();
            return p;
        }
        delete p;
        return nullptr;
    }
};

// Boton flotante: se arrastra para moverlo, se toca para abrir el menu
class LAFloat : public CCLayer {
    CCSprite* m_icon = nullptr;
    CCPoint m_start;
    bool m_dragged = false;

    bool init() override {
        if (!CCLayer::init()) return false;
        m_icon = CCSprite::createWithSpriteFrameName("GJ_optionsBtn_001.png");
        m_icon->setScale(0.5f);
        m_icon->setOpacity(180);
        m_icon->setPosition({
            Mod::get()->getSavedValue<float>("float-x", 30.f),
            Mod::get()->getSavedValue<float>("float-y", 160.f)
        });
        this->addChild(m_icon);
        this->setTouchEnabled(true);
        return true;
    }

    void registerWithTouchDispatcher() override {
        CCDirector::get()->getTouchDispatcher()->addTargetedDelegate(this, -500, true);
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        auto p = touch->getLocation();
        if (ccpDistance(p, m_icon->getPosition()) > 20.f) return false;
        m_start = p;
        m_dragged = false;
        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        auto p = touch->getLocation();
        if (ccpDistance(p, m_start) > 8.f) m_dragged = true;
        if (m_dragged) m_icon->setPosition(p);
    }

    void ccTouchEnded(CCTouch*, CCEvent*) override {
        if (m_dragged) {
            Mod::get()->setSavedValue<float>("float-x", m_icon->getPositionX());
            Mod::get()->setSavedValue<float>("float-y", m_icon->getPositionY());
            return;
        }
        auto scene = CCDirector::get()->getRunningScene();
        if (scene && !scene->getChildByID("la-popup"_spr)) {
            auto popup = LAPopup::create();
            popup->setID("la-popup"_spr);
            popup->show();
        }
    }

public:
    static LAFloat* create() {
        auto n = new LAFloat;
        if (n->init()) {
            n->autorelease();
            return n;
        }
        delete n;
        return nullptr;
    }
};

$on_game(TexturesLoaded) {
    OverlayManager::get()->addChild(LAFloat::create());
}

class $modify(LAMenu, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        CCDirector::get()->getScheduler()->setTimeScale(1.f);
        static bool checked = false;
        if (!checked) {
            checked = true;
            checkUpdate(false);
        }
        return true;
    }
};

class $modify(LAPlay, PlayLayer) {
    void destroyPlayer(PlayerObject* player, GameObject* obj) {
        if (Mod::get()->getSettingValue<bool>("noclip") && obj != m_anticheatSpike) return;
        PlayLayer::destroyPlayer(player, obj);
    }
    void update(float dt) {
        CCDirector::get()->getScheduler()->setTimeScale(static_cast<float>(speedValue()));
        PlayLayer::update(dt);
        bool hide = Mod::get()->getSettingValue<bool>("hide-player");
        if (hide) {
            if (m_player1) m_player1->setVisible(false);
            if (m_player2) m_player2->setVisible(false);
        }
        else if (m_player1 && !m_player1->isVisible() && !m_player1->m_isDead) {
            m_player1->setVisible(true);
        }
        if (m_attemptLabel) m_attemptLabel->setVisible(!Mod::get()->getSettingValue<bool>("hide-attempts"));
    }
    void levelComplete() {
        // en safe mode se completa como modo prueba, sin llamar a onQuit()
        bool wasTest = m_isTestMode;
        if (safeOn()) m_isTestMode = true;
        PlayLayer::levelComplete();
        m_isTestMode = wasTest;
    }
    void onQuit() {
        CCDirector::get()->getScheduler()->setTimeScale(1.f);
        PlayLayer::onQuit();
    }
};

class $modify(LASave, GJGameLevel) {
    void savePercentage(int percent, bool practice, int clicks, int attempts, bool challenge) {
        if (safeOn()) return;
        GJGameLevel::savePercentage(percent, practice, clicks, attempts, challenge);
    }
};

class $modify(AgeBrowser, LevelBrowserLayer) {
    void loadLevelsFinished(CCArray* levels, char const* key, int type) {
        int year = static_cast<int>(Mod::get()->getSettingValue<int64_t>("year"));
        int from = 0, to = 0;
        if (levels && Mod::get()->getSettingValue<bool>("enabled") && yearRange(year, from, to)) {
            auto kept = CCArray::create();
            for (auto level : CCArrayExt<GJGameLevel*>(levels)) {
                int id = level->m_levelID.value();
                // los niveles locales (id 0) no se filtran
                if (id == 0 || (id >= from && id < to)) kept->addObject(level);
            }
            levels = kept;
        }
        LevelBrowserLayer::loadLevelsFinished(levels, key, type);
    }
};
