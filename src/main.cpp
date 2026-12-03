#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/LevelBrowserLayer.hpp>
#include <Geode/loader/GameEvent.hpp>
#include <Geode/ui/OverlayManager.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/web.hpp>
#include "years.hpp"
#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <sstream>
#include <vector>
#ifdef LA_GDR2
#include <gdr/gdr.hpp>
#endif
using namespace geode::prelude;

static double speedValue() {
    return Mod::get()->getSettingValue<double>("speed");
}

static std::mt19937& rng() {
    static std::mt19937 r(std::random_device{}());
    return r;
}

// ---------- Bot ----------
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
static std::string g_macroName;

static std::filesystem::path macroDir() {
    auto p = Mod::get()->getSaveDir() / "macros";
    std::error_code ec;
    std::filesystem::create_directories(p, ec);
    return p;
}

static std::vector<std::string> macroList() {
    std::vector<std::string> out;
    std::error_code ec;
    for (auto const& e : std::filesystem::directory_iterator(macroDir(), ec)) {
        auto ext = e.path().extension().string();
        if (ext == ".lamacro" || ext == ".gdr2") out.push_back(e.path().filename().string());
    }
    std::sort(out.begin(), out.end());
    return out;
}

static bool saveMacroFile(std::string const& name) {
    std::string out = "LAMACRO1\n";
    for (auto const& i : g_macro) out += fmt::format("{} {} {} {}\n", i.tick, i.down, i.button, i.p1);
    std::ofstream f(macroDir() / name, std::ios::binary);
    if (!f) return false;
    f << out;
    return true;
}

#ifdef LA_GDR2
struct LAReplay : gdr::Replay<LAReplay, gdr::Input<>> {
    LAReplay() : Replay("LevelAge", 1) {}
};

template <class R>
static bool resultOk(R const& r) {
    if constexpr (requires { r.isOk(); }) return r.isOk();
    else if constexpr (requires { r.has_value(); }) return r.has_value();
    else return static_cast<bool>(r);
}

template <class R>
static auto resultTake(R&& r) {
    if constexpr (requires { r.unwrap(); }) return r.unwrap();
    else if constexpr (requires { r.value(); }) return r.value();
    else return *r;
}

static bool loadGdr2(std::vector<uint8_t> const& data) {
    auto r = LAReplay::importData(data);
    if (!resultOk(r)) return false;
    auto replay = resultTake(std::move(r));
    g_macro.clear();
    double scale = replay.framerate > 0 ? 240.0 / replay.framerate : 1.0;
    for (auto const& in : replay.inputs) {
        g_macro.push_back({
            static_cast<unsigned int>(static_cast<double>(in.frame) * scale),
            in.down ? 1 : 0,
            static_cast<int>(in.button),
            in.player2 ? 0 : 1
        });
    }
    std::stable_sort(g_macro.begin(), g_macro.end(),
        [](BotInput const& a, BotInput const& b) { return a.tick < b.tick; });
    return true;
}

static bool exportGdr2(std::string const& fileName) {
    LAReplay rep;
    rep.author = "LevelAge";
    rep.framerate = 240.0;
    for (auto const& i : g_macro) {
        rep.inputs.push_back(gdr::Input<>(i.tick, static_cast<uint8_t>(i.button), i.p1 == 0, i.down != 0));
    }
    auto r = rep.exportData();
    if (!resultOk(r)) return false;
    auto bytes = resultTake(std::move(r));
    std::ofstream f(macroDir() / fileName, std::ios::binary);
    if (!f) return false;
    f.write(reinterpret_cast<char const*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return true;
}
#endif

static bool loadMacroFile(std::string const& name) {
    auto path = macroDir() / name;
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (path.extension() == ".gdr2") {
#ifdef LA_GDR2
        return loadGdr2(std::vector<uint8_t>(content.begin(), content.end()));
#else
        return false;
#endif
    }
    std::stringstream ss(content);
    std::string header;
    std::getline(ss, header);
    if (header != "LAMACRO1") return false;
    g_macro.clear();
    BotInput i;
    while (ss >> i.tick >> i.down >> i.button >> i.p1) g_macro.push_back(i);
    return true;
}

static void finishRecording() {
    if (g_botMode != BotMode::Record) return;
    g_botMode = BotMode::Off;
    if (g_macro.empty()) return;
    g_macroName = fmt::format("macro_{}.lamacro", static_cast<long long>(std::time(nullptr)));
    saveMacroFile(g_macroName);
    Mod::get()->setSavedValue<std::string>("macro-name", g_macroName);
}

static bool safeOn() {
    auto m = Mod::get();
    bool cheats = m->getSettingValue<bool>("noclip") || speedValue() != 1.0 || g_botMode == BotMode::Play;
    return m->getSettingValue<bool>("safe-mode") || (m->getSettingValue<bool>("auto-safe") && cheats);
}

// ---------- Actualizador ----------
static std::vector<int> parseVer(std::string s) {
    if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.erase(0, 1);
    std::vector<int> v;
    std::stringstream ss(s);
    std::string p;
    while (std::getline(ss, p, '.')) v.push_back(std::atoi(p.c_str()));
    v.resize(3);
    return v;
}

static void doUpdate(std::string url) {
    async::spawn(web::WebRequest().userAgent("levelage").get(url), [](web::WebResponse res) {
        if (!res.ok()) {
            FLAlertLayer::create("LevelAge", "Could not download the update.", "OK")->show();
            return;
        }
        auto path = dirs::getModsDir() / "konata_greed.levelage.geode";
        if (file::writeBinary(path, res.data()).isErr()) {
            FLAlertLayer::create("LevelAge", "Could not save the file.", "OK")->show();
            return;
        }
        FLAlertLayer::create("LevelAge", "Updated. Restart the game to apply.", "OK")->show();
    });
}

static void checkUpdate(bool manual) {
    auto req = web::WebRequest().userAgent("levelage").get("https://api.github.com/repos/KonataGreed/levelage/releases/latest");
    async::spawn(std::move(req), [manual](web::WebResponse res) {
        auto cur = Mod::get()->getVersion().toVString();
        if (!res.ok()) {
            if (manual) FLAlertLayer::create("LevelAge", "Could not reach GitHub.", "OK")->show();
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
            if (manual) FLAlertLayer::create("LevelAge", "You already have the latest version.", "OK")->show();
            return;
        }
        createQuickPopup(
            "LevelAge",
            fmt::format("New version available: {} (you have {}).", tag, cur),
            "Later", "Update",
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

static int exploreCount() {
    return std::clamp(static_cast<int>(Mod::get()->getSettingValue<int64_t>("explore-count")), 50, 500);
}

// Lista de IDs al azar dentro del rango del año (sin repetir, mezclados)
static void exploreYear(int year) {
    int from = 0, to = 0, pf = 0, pt = 0;
    if (!yearRange(year, from, to)) {
        FLAlertLayer::create("LevelAge", "No data for that year.", "OK")->show();
        return;
    }
    if (PlayLayer::get()) {
        FLAlertLayer::create("LevelAge", "Leave the level first.", "OK")->show();
        return;
    }
    if (to >= 2000000000) {
        to = yearRange(year - 1, pf, pt) ? from + std::max(1000000, from - pf) : from + 10000000;
    }
    int count = exploreCount();
    std::uniform_int_distribution<int> dist(from, to - 1);
    std::set<int> picked;
    while (static_cast<int>(picked.size()) < count) picked.insert(dist(rng()));
    std::vector<int> v(picked.begin(), picked.end());
    std::shuffle(v.begin(), v.end(), rng());
    std::string ids;
    for (size_t i = 0; i < v.size(); i++) {
        if (i) ids += ",";
        ids += std::to_string(v[i]);
    }
    auto search = GJSearchObject::create(SearchType::MapPackOnClick, ids);
    CCDirector::get()->pushScene(CCTransitionFade::create(0.5f, LevelBrowserLayer::scene(search)));
}

// ---------- Menu ----------
class LAPopup : public Popup {
protected:
    static constexpr int kTabs = 4;
    std::vector<CCNode*> m_pages[kTabs];
    CCLabelBMFont* m_tabLabels[kTabs] = {};
    CCLabelBMFont* m_speedLabel = nullptr;
    CCLabelBMFont* m_countLabel = nullptr;
    CCLabelBMFont* m_botLabel = nullptr;
    CCLabelBMFont* m_nameLabel = nullptr;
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
        m_speedLabel->setString(fmt::format("Speed: {:.1f}x", speedValue()).c_str());
    }

    void changeCount(int delta) {
        int v = std::clamp(exploreCount() + delta, 50, 500);
        Mod::get()->setSettingValue<int64_t>("explore-count", v);
        m_countLabel->setString(fmt::format("Levels per search: {}", v).c_str());
    }

    void updateBotLabel() {
        char const* state = g_botMode == BotMode::Record ? "Recording"
            : g_botMode == BotMode::Play ? "Playing" : "Idle";
        m_botLabel->setString(fmt::format("{} - {} clicks", state, g_macro.size()).c_str());
        std::string n = g_macroName.empty() ? "(no macro)" : g_macroName;
        if (n.size() > 26) n = n.substr(0, 23) + "...";
        m_nameLabel->setString(n.c_str());
    }

    void setBot(BotMode mode) {
        if (mode == BotMode::Off) {
            finishRecording();
            g_botMode = BotMode::Off;
        } else if (mode == BotMode::Record) {
            g_macro.clear();
            g_botMode = BotMode::Record;
        } else {
            if (g_macroName.empty() || !loadMacroFile(g_macroName)) {
                FLAlertLayer::create("Bot", "Select a valid macro first (use < >).", "OK")->show();
                return;
            }
            g_botMode = BotMode::Play;
        }
        g_botIndex = 0;
        updateBotLabel();
        if (mode != BotMode::Off) {
            FLAlertLayer::create("Bot", "Restart the level from the beginning to start.", "OK")->show();
        }
    }

    void cycleMacro(int dir) {
        auto list = macroList();
        if (list.empty()) {
            g_macroName.clear();
            updateBotLabel();
            return;
        }
        int n = static_cast<int>(list.size());
        auto it = std::find(list.begin(), list.end(), g_macroName);
        int idx = it == list.end() ? 0 : static_cast<int>(it - list.begin()) + dir;
        idx = ((idx % n) + n) % n;
        g_macroName = list[idx];
        Mod::get()->setSavedValue<std::string>("macro-name", g_macroName);
        updateBotLabel();
    }

    void deleteMacro() {
        if (g_macroName.empty()) return;
        std::string name = g_macroName;
        createQuickPopup("Delete macro", fmt::format("Delete {}?", name), "No", "Delete",
            [this, name](FLAlertLayer*, bool yes) {
                if (!yes) return;
                std::error_code ec;
                std::filesystem::remove(macroDir() / name, ec);
                g_macroName.clear();
                cycleMacro(0);
            });
    }

    void exportMacro() {
#ifdef LA_GDR2
        if (g_macroName.empty() || !loadMacroFile(g_macroName)) {
            FLAlertLayer::create("Bot", "Select a valid macro first.", "OK")->show();
            return;
        }
        std::string out = std::filesystem::path(g_macroName).stem().string() + ".gdr2";
        if (exportGdr2(out)) {
            FLAlertLayer::create("Bot", fmt::format("Exported: {}", out).c_str(), "OK")->show();
        } else {
            FLAlertLayer::create("Bot", "Export failed.", "OK")->show();
        }
#else
        FLAlertLayer::create("Bot", "This build has no GDR2 support.", "OK")->show();
#endif
    }

    bool init() {
        if (!Popup::init(380.f, 250.f, "GJ_square02.png")) return false;
        this->setTitle("LevelAge");

        auto side = CCScale9Sprite::create("square02_001.png");
        side->setContentSize({100.f, 200.f});
        side->setAnchorPoint({0.f, 0.f});
        side->setPosition({10.f, 12.f});
        side->setOpacity(110);
        m_mainLayer->addChild(side);

        auto ver = CCLabelBMFont::create(Mod::get()->getVersion().toVString().c_str(), "chatFont.fnt");
        ver->setScale(0.5f);
        ver->setOpacity(140);
        ver->setPosition({60.f, 22.f});
        m_mainLayer->addChild(ver);

        addTab(0, "GJ_starsIcon_001.png", "Player");
        addTab(1, "GJ_downloadsIcon_001.png", "Levels");
        addTab(2, "GJ_timeIcon_001.png", "Bot");
        addTab(3, "GJ_likesIcon_001.png", "Settings");

        float const cx = 245.f;

        if (g_macroName.empty()) g_macroName = Mod::get()->getSavedValue<std::string>("macro-name", "");

        // --- Player ---
        m_page = 0;
        addToggle("noclip", "Noclip", 200.f);
        addToggle("no-death-effect", "No death effect", 172.f);
        addToggle("hide-player", "Hide player", 144.f);
        addToggle("hide-attempts", "Hide attempts", 116.f);
        m_speedLabel = addText("", cx, 84.f, 0.45f, true);
        changeSpeed(0.0);
        addButton("-", cx - 60.f, 50.f, [this](auto) { changeSpeed(-0.1); });
        addButton("1x", cx, 50.f, [this](auto) { changeSpeed(1.0 - speedValue()); });
        addButton("+", cx + 60.f, 50.f, [this](auto) { changeSpeed(0.1); });

        // --- Levels ---
        m_page = 1;
        addText("Year:", cx - 70.f, 200.f, 0.45f, true);
        auto input = TextInput::create(80.f, "2020");
        input->setCommonFilter(CommonFilter::Uint);
        input->setMaxCharCount(4);
        input->setString(std::to_string(Mod::get()->getSettingValue<int64_t>("year")));
        input->setCallback([](std::string const& s) {
            if (s.size() != 4) return;
            int y = std::atoi(s.c_str());
            if (y >= 2013 && y <= 2026) Mod::get()->setSettingValue<int64_t>("year", y);
        });
        input->setPosition({cx + 10.f, 200.f});
        m_mainLayer->addChild(input);
        m_pages[m_page].push_back(input);
        addButton("Explore this year", cx, 160.f, [](auto) {
            exploreYear(static_cast<int>(Mod::get()->getSettingValue<int64_t>("year")));
        });
        addButton("Random year", cx, 125.f, [](auto) {
            exploreYear(2013 + static_cast<int>(rng()() % 14));
        });
        m_countLabel = addText("", cx, 90.f, 0.4f, true);
        changeCount(0);
        addButton("-", cx - 50.f, 60.f, [this](auto) { changeCount(-50); });
        addButton("+", cx + 50.f, 60.f, [this](auto) { changeCount(50); });
        addText("More levels = slower to load", cx, 30.f, 0.3f, true);

        // --- Bot ---
        m_page = 2;
        m_botLabel = addText("", cx, 205.f, 0.38f, true);
        m_nameLabel = addText("", cx, 178.f, 0.4f, true);
        addButton("<", cx - 105.f, 178.f, [this](auto) { cycleMacro(-1); });
        addButton(">", cx + 105.f, 178.f, [this](auto) { cycleMacro(1); });
        updateBotLabel();
        addButton("Record", cx - 85.f, 140.f, [this](auto) { setBot(BotMode::Record); });
        addButton("Play", cx, 140.f, [this](auto) { setBot(BotMode::Play); });
        addButton("Stop", cx + 85.f, 140.f, [this](auto) { setBot(BotMode::Off); });
        addButton("Delete", cx - 85.f, 100.f, [this](auto) { deleteMacro(); });
        addButton("To GDR2", cx, 100.f, [this](auto) { exportMacro(); });
        addButton("Refresh", cx + 85.f, 100.f, [this](auto) { cycleMacro(0); });
        addText("Import .gdr2 / .lamacro files into:", cx, 65.f, 0.28f, true);
        std::string dir = macroDir().string();
        if (dir.size() > 58) dir = "..." + dir.substr(dir.size() - 55);
        addText(dir, cx, 50.f, 0.22f, true);
        addText("Note: Click Between Frames may not work with bots", cx, 30.f, 0.26f, true);

        // --- Settings ---
        m_page = 3;
        addToggle("safe-mode", "Safe mode", 195.f);
        addToggle("auto-safe", "Auto safe", 167.f);
        addToggle("auto-update", "Check updates on launch", 139.f);
        addButton("Check for updates", cx, 100.f, [](auto) { checkUpdate(true); });
        addText("Tip: install Click Between Frames", cx, 60.f, 0.3f, true);
        addText("from the Geode mod list for CBF.", cx, 45.f, 0.3f, true);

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
            if (Mod::get()->getSettingValue<bool>("auto-update")) checkUpdate(false);
        }
        return true;
    }
};

class $modify(LAPlayer, PlayerObject) {
    void playDeathEffect() {
        if (Mod::get()->getSettingValue<bool>("no-death-effect")) return;
        PlayerObject::playDeathEffect();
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
        bool wasTest = m_isTestMode;
        if (safeOn()) m_isTestMode = true;
        PlayLayer::levelComplete();
        m_isTestMode = wasTest;
    }
    void resetLevel() {
        PlayLayer::resetLevel();
        auto tick = m_gameState.m_currentProgress;
        if (g_botMode == BotMode::Record) {
            std::erase_if(g_macro, [tick](BotInput const& i) { return i.tick >= tick; });
        }
        g_botIndex = 0;
        while (g_botIndex < g_macro.size() && g_macro[g_botIndex].tick < tick) g_botIndex++;
    }
    void onQuit() {
        finishRecording();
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
