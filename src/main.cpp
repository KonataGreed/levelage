#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/LevelBrowserLayer.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/web.hpp>
#include <regex>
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

static bool ageInYears(std::string const& s, double& years) {
    static std::regex re(R"((\d+)\s*(second|minute|hour|day|week|month|year))", std::regex::icase);
    std::smatch m;
    if (!std::regex_search(s, m, re)) return false;
    double n = std::stod(m[1].str());
    std::string u = m[2].str();
    for (auto& c : u) c = std::tolower(c);
    if (u == "second") years = n / 31536000.0;
    else if (u == "minute") years = n / 525600.0;
    else if (u == "hour") years = n / 8760.0;
    else if (u == "day") years = n / 365.0;
    else if (u == "week") years = n / 52.0;
    else if (u == "month") years = n / 12.0;
    else years = n;
    return true;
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

class $modify(LAMenu, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        CCDirector::get()->getScheduler()->setTimeScale(1.f);
        auto btn = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("LevelAge"), this, menu_selector(LAMenu::onLA)
        );
        if (auto menu = this->getChildByID("bottom-menu")) {
            menu->addChild(btn);
            menu->updateLayout();
        }
        static bool checked = false;
        if (!checked) {
            checked = true;
            checkUpdate(false);
        }
        return true;
    }
    void onLA(CCObject*) {
        checkUpdate(true);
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
    }
    void levelComplete() {
        if (safeOn()) {
            FLAlertLayer::create("Safe mode", "Nivel completado. No se guardó nada.", "OK")->show();
            this->onQuit();
            return;
        }
        PlayLayer::levelComplete();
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
        if (levels && Mod::get()->getSettingValue<bool>("enabled")) {
            auto minY = Mod::get()->getSettingValue<int64_t>("min-years");
            auto maxY = Mod::get()->getSettingValue<int64_t>("max-years");
            auto kept = CCArray::create();
            for (auto level : CCArrayExt<GJGameLevel*>(levels)) {
                std::string date = level->m_uploadDate;
                double y = 0;
                if (!ageInYears(date, y)) {
                    log::warn("fecha no reconocida: '{}'", date);
                    kept->addObject(level);
                    continue;
                }
                if (y < minY) continue;
                if (maxY > 0 && y > maxY) continue;
                kept->addObject(level);
            }
            levels = kept;
        }
        LevelBrowserLayer::loadLevelsFinished(levels, key, type);
    }
};
