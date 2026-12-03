#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/loader/GameEvent.hpp>
#include <Geode/ui/OverlayManager.hpp>
#include <Geode/ui/TextInput.hpp>
#include "years.hpp"
#include <Geode/modify/LevelBrowserLayer.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/web.hpp>
#include <sstream>
#include <vector>
#include <random>
using namespace geode::prelude;

static double speedValue() {
    return Mod::get()->getSettingValue<double>("speed");
}

// ---------- Bot: graba y repite toques por tick ----------
struct BotInput {
    unsigned int tick;
    int down;
    int button;
    int p1;
};

enum class BotMode { Off, Record, Play };

static BotMode g_botMode = BotMode::Off;
static std::vector<BotInput> g_macro;
static size_t g_botIndex = 0;

static void saveMacro() {
    std::string out;
    for (auto const& i : g_macro) out += fmt::format("{} {} {} {}\n", i.tick, i.down, i.button, i.p1);
    Mod::get()->setSavedValue<std::string>("macro", out);
}

static void loadMacro() {
    std::stringstream ss(Mod::get()->getSavedValue<std::string>("macro", ""));
    g_macro.clear();
    BotInput i;
    while (ss >> i.tick >> i.down >> i.button >> i.p1) g_macro.push_back(i);
}

static bool safeOn() {
    auto m = Mod::get();
    bool cheats = m->getSettingValue<bool>("noclip") || speedValue() != 1.0 || g_botMode == BotMode::Play;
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

// Abre una lista con IDs al azar del ano elegido: salen muchos mas niveles
static void exploreYear() {
    int year = static_cast<int>(Mod::get()->getSettingValue<int64_t>("year"));
    int from = 0, to = 0;
    if (!yearRange(year, from, to)) {
        FLAlertLayer::create("LevelAge", "No hay datos para ese ano.", "OK")->show();
        return;
    }
    if (PlayLayer::get()) {
        FLAlertLayer::create("LevelAge", "Sal del nivel primero.", "OK")->show();
        return;
    }
    // el ultimo rango no tiene fin conocido
    if (to >= 2000000000) to = from + 10000000;
    static std::mt19937 rng(std::random_device{}());
    std::uniform_int_distribution<int> dist(from, to - 1);
    std::string ids;
    for (int i = 0; i < 100; i++) {
        if (i) ids += ",";
        ids += std::to_string(dist(rng));
    }
    auto search = GJSearchObject::create(SearchType::MapPackOnClick, ids);
    CCDirector::get()->pushScene(CCTransitionFade::create(0.5f, LevelBrowserLayer::scene(search)));
}

class LAPopup : public Popup {
protected:
    static constexpr int kTabs = 4;
    std::vector<CCNode*> m_pages[kTabs];
    CCLabelBMFont* m_tabLabels[kTabs] = {};
    CCLabelBMFont* m_speedLabel = nullptr;
    CCLabelBMFont* m_botLabel = nullptr;
    int m_page = 0;

    CCLabelBMFont* addText(std::string const& text, float x, float y, float scale = 0.4f, bool center = false) {
        auto label = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
        label->setAnchorPoint({center ? 0.5f : 0.f, 0.5f});
        label->setScale(scale);
        label->setPosition({x, y});
        m_mainLayer->addChild(label);
        m_pages[m_page].push_back(label);
        return label;
    }

    void addToggle(char const* key, char const* text, float y) {
        auto t = CCMenuItemExt::createTogglerWithStandardSprites(0.65f, [key](CCMenuItemToggler*) {
            toggleSetting(key);
        });
        t->toggle(Mod::get()->getSettingValue<bool>(key));
        t->setPosition({140.f, y});
        m_buttonMenu->addChild(t);
        m_pages[m_page].push_back(t);
        addText(text, 162.f, y);
    }

    void addButton(char const* text, float x, float y, geode::Function<void(CCMenuItemSpriteExtra*)> cb) {
        auto spr = ButtonSprite::create(text);
        spr->setScale(0.6f);
        auto b = CCMenuItemExt::createSpriteExtra(spr, std::move(cb));
        b->setPosition({x, y});
        m_buttonMenu->addChild(b);
        m_pages[m_page].push_back(b);
    }

    void addTab(int index, char const* icon, char const* name) {
        float y = 190.f - index * 45.f;
        auto node = CCNode::create();
        node->setContentSize({90.f, 38.f});
        if (auto spr = CCSprite::createWithSpriteFrameName(icon)) {
            auto size = spr->getContentSize();
            spr->setScale(22.f / std::max(size.width, size.height));
            spr->setPosition({14.f, 19.f});
            node->addChild(spr);
        }
        auto label = CCLabelBMFont::create(name, "bigFont.fnt");
        label->setAnchorPoint({0.f, 0.5f});
        label->setScale(0.35f);
        label->setPosition({29.f, 19.f});
        node->addChild(label);
        m_tabLabels[index] = label;
        auto b = CCMenuItemExt::createSpriteExtra(node, [this, index](auto) { showTab(index); });
        b->setPosition({60.f, y});
        m_buttonMenu->addChild(b);
    }

    void showTab(int index) {
        for (int i = 0; i < kTabs; i++) {
            for (auto n : m_pages[i]) n->setVisible(i == index);
            m_tabLabels[i]->setColor(i == index ? ccc3(80, 255, 120) : ccc3(255, 255, 255));
        }
        Mod::get()->setSavedValue<int>("tab", index);
    }

    void changeSpeed(double delta) {
        double v = std::clamp(speedValue() + delta, 0.1, 3.0);
        Mod::get()->setSettingValue<double>("speed", v);
        m_speedLabel->setString(fmt::format("Velocidad: {:.1f}x", speedValue()).c_str());
    }

    void setBot(BotMode mode) {
        if (g_botMode == BotMode::Record && mode != BotMode::Record) saveMacro();
        if (mode == BotMode::Record) g_macro.clear();
        if (mode == BotMode::Play) loadMacro();
        g_botMode = mode;
        g_botIndex = 0;
        updateBotLabel();
        if (mode != BotMode::Off) {
            FLAlertLayer::create("Bot", "Reinicia el nivel desde el inicio para empezar.", "OK")->show();
        }
    }

    void updateBotLabel() {
        char const* state = g_botMode == BotMode::Record ? "Grabando"
            : g_botMode == BotMode::Play ? "Reproduciendo" : "Apagado";
        m_botLabel->setString(fmt::format("{} - {} toques", state, g_macro.size()).c_str());
    }

    bool init() {
        if (!Popup::init(380.f, 250.f, "GJ_square02.png")) return false;
        this->setTitle("LevelAge");

        auto side = CCLayerColor::create(ccc4(0, 0, 0, 90), 100.f, 200.f);
        side->setPosition({10.f, 12.f});
        m_mainLayer->addChild(side);

        addTab(0, "GJ_starsIcon_001.png", "Jugador");
        addTab(1, "GJ_downloadsIcon_001.png", "Niveles");
        addTab(2, "GJ_timeIcon_001.png", "Bot");
        addTab(3, "GJ_likesIcon_001.png", "Ajustes");

        float const cx = 240.f;

        m_page = 0;
        addToggle("noclip", "Noclip", 195.f);
        addToggle("hide-player", "Ocultar jugador", 165.f);
        addToggle("hide-attempts", "Ocultar intentos", 135.f);
        m_speedLabel = addText("", cx, 95.f, 0.45f, true);
        changeSpeed(0.0);
        addButton("-", cx - 60.f, 60.f, [this](auto) { changeSpeed(-0.1); });
        addButton("1x", cx, 60.f, [this](auto) { changeSpeed(1.0 - speedValue()); });
        addButton("+", cx + 60.f, 60.f, [this](auto) { changeSpeed(0.1); });

        m_page = 1;
        addText("Ano:", cx - 60.f, 190.f, 0.45f, true);
        auto input = TextInput::create(80.f, "2024");
        input->setCommonFilter(CommonFilter::Uint);
        input->setMaxCharCount(4);
        input->setString(std::to_string(Mod::get()->getSettingValue<int64_t>("year")));
        input->setCallback([](std::string const& s) {
            if (s.size() != 4) return;
            int y = std::atoi(s.c_str());
            if (y >= 2013 && y <= 2026) Mod::get()->setSettingValue<int64_t>("year", y);
        });
        input->setPosition({cx + 15.f, 190.f});
        m_mainLayer->addChild(input);
        m_pages[m_page].push_back(input);
        addButton("Explorar ese ano", cx, 145.f, [](auto) { exploreYear(); });
        addText("Niveles al azar de ese ano", cx, 120.f, 0.3f, true);
        addToggle("enabled", "Filtrar busquedas", 80.f);

        m_page = 2;
        m_botLabel = addText("", cx, 190.f, 0.4f, true);
        updateBotLabel();
        addButton("Grabar", cx, 150.f, [this](auto) { setBot(BotMode::Record); });
        addButton("Reproducir", cx, 110.f, [this](auto) { setBot(BotMode::Play); });
        addButton("Detener", cx, 70.f, [this](auto) { setBot(BotMode::Off); });
        addText("Guarda un solo macro", cx, 35.f, 0.3f, true);

        m_page = 3;
        addToggle("safe-mode", "Safe mode", 190.f);
        addToggle("auto-safe", "Auto safe", 160.f);
        addButton("Buscar actualizacion", cx, 100.f, [](auto) { checkUpdate(true); });

        showTab(std::clamp(Mod::get()->getSavedValue<int>("tab", 0), 0, kTabs - 1));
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
    void resetLevel() {
        PlayLayer::resetLevel();
        auto tick = m_gameState.m_currentProgress;
        // en practica, al volver a un checkpoint se borra lo grabado despues
        if (g_botMode == BotMode::Record) {
            std::erase_if(g_macro, [tick](BotInput const& i) { return i.tick >= tick; });
        }
        g_botIndex = 0;
        while (g_botIndex < g_macro.size() && g_macro[g_botIndex].tick < tick) g_botIndex++;
    }
    void onQuit() {
        if (g_botMode == BotMode::Record) saveMacro();
        CCDirector::get()->getScheduler()->setTimeScale(1.f);
        PlayLayer::onQuit();
    }
};

class $modify(LABot, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        if (g_botMode == BotMode::Record && PlayLayer::get()) {
            g_macro.push_back({m_gameState.m_currentProgress, down, button, isPlayer1});
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (g_botMode == BotMode::Play && PlayLayer::get()) {
            while (g_botIndex < g_macro.size() && g_macro[g_botIndex].tick <= m_gameState.m_currentProgress) {
                auto i = g_macro[g_botIndex++];
                this->handleButton(i.down != 0, i.button, i.p1 != 0);
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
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
