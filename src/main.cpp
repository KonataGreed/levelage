#include <Geode/Geode.hpp>
#include <Geode/modify/LevelBrowserLayer.hpp>
using namespace geode::prelude;

class $modify(AgeBrowser, LevelBrowserLayer) {
    void loadLevelsFinished(CCArray* levels, char const* key, int type) {
        if (levels) {
            for (auto level : CCArrayExt<GJGameLevel*>(levels)) {
                log::info("{} -> '{}'", std::string(level->m_levelName), std::string(level->m_uploadDate));
            }
        }
        LevelBrowserLayer::loadLevelsFinished(levels, key, type);
    }
};
