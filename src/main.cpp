#include <Geode/Geode.hpp>
#include <Geode/modify/LevelBrowserLayer.hpp>
#include <regex>
using namespace geode::prelude;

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
