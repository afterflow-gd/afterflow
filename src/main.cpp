#include <Geode/Geode.hpp>
#include <Geode/utils/general.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/cocos.hpp>
#include <Geode/utils/VersionInfo.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/utils/Keyboard.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/SceneEvent.hpp>
#include <Geode/cocos/touch_dispatcher/CCTouchDispatcher.h>
#include <Geode/cocos/misc_nodes/CCRenderTexture.h>
#include <Geode/cocos/platform/CCGL.h>
#include <Geode/cocos/shaders/CCGLProgram.h>
#include <Geode/cocos/kazmath/include/kazmath/kazmath.h>
#include <Geode/cocos/draw_nodes/CCDrawingPrimitives.h>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/EffectGameObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/HardStreak.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/RingObject.hpp>
#include <Geode/cocos/layers_scenes_transitions_nodes/CCTransition.h>
#include <algorithm>
#include "afterflow-wide-font.hpp"
#include <charconv>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cwctype>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

#ifdef GEODE_IS_MACOS
#include <signal.h>
#include <sys/types.h>
#include <unistd.h>
#endif

using namespace geode::prelude;

namespace {

    constexpr int MOD_HOOK_PRIORITY = -1000000;
    constexpr float TICK_DURATION = 0.25f;
    constexpr char const* KEYBIND_STAGE = "keybind-stage";
    constexpr char const* KEYBIND_TERMINAL = "keybind-terminal";
    constexpr char const* KEYBIND_INTRO_DONE = "keybind-intro-done";

    constexpr size_t RECENT_LOG_CAPACITY = 64;
    // a touch shorter than this on a float that covers a game button is the game's
    constexpr float LAUNCHER_TAP_GUARD_SECONDS = 0.35f;
    std::mutex g_recentLogMutex;
    std::deque<std::string> g_recentLog;
    uint64_t g_recentLogVersion = 0;

#ifdef _WIN32
    HANDLE g_terminalLogHandle = INVALID_HANDLE_VALUE;
    std::string g_windowsTerminalLogFileName = "afterflow-terminal.log";
#endif

    constexpr uint64_t typeBit(GameObjectType objectType) {
        return 1ull << static_cast<int>(objectType);
    }

    constexpr uint64_t COLLIDING_OBJECT_TYPES = typeBit(GameObjectType::Solid) | typeBit(GameObjectType::Hazard) | typeBit(GameObjectType::Slope) |
                                         typeBit(GameObjectType::CollisionObject) | typeBit(GameObjectType::AnimatedHazard);

    // interactables whose activation has no hook to snapshot them in (plain pads).
    // rings and portals are EffectGameObjects and are snapshotted by their own
    // activation gate instead; see the snapshot gate in collisionCheckObjects.
    constexpr uint64_t SNAPSHOT_OBJECT_TYPES =
        typeBit(GameObjectType::YellowJumpPad) | typeBit(GameObjectType::PinkJumpPad) | typeBit(GameObjectType::RedJumpPad) |
        typeBit(GameObjectType::GravityPad) | typeBit(GameObjectType::SpiderPad);

    constexpr uint64_t HAZARD_OBJECT_TYPES = typeBit(GameObjectType::Hazard) | typeBit(GameObjectType::AnimatedHazard);

    constexpr uint64_t INTERACTABLE_OBJECT_TYPES =
        typeBit(GameObjectType::YellowJumpPad) | typeBit(GameObjectType::PinkJumpPad) | typeBit(GameObjectType::RedJumpPad) |
        typeBit(GameObjectType::GravityPad) | typeBit(GameObjectType::SpiderPad) | typeBit(GameObjectType::YellowJumpRing) |
        typeBit(GameObjectType::PinkJumpRing) | typeBit(GameObjectType::RedJumpRing) | typeBit(GameObjectType::GravityRing) |
        typeBit(GameObjectType::GreenRing) | typeBit(GameObjectType::DropRing) | typeBit(GameObjectType::CustomRing) |
        typeBit(GameObjectType::DashRing) | typeBit(GameObjectType::GravityDashRing) | typeBit(GameObjectType::SpiderOrb) |
        typeBit(GameObjectType::InverseGravityPortal) | typeBit(GameObjectType::NormalGravityPortal) |
        typeBit(GameObjectType::GravityTogglePortal);

    constexpr uint64_t MODE_PORTAL_OBJECT_TYPES =
        typeBit(GameObjectType::ShipPortal) | typeBit(GameObjectType::CubePortal) | typeBit(GameObjectType::BallPortal) |
        typeBit(GameObjectType::UfoPortal) | typeBit(GameObjectType::WavePortal) | typeBit(GameObjectType::RobotPortal) |
        typeBit(GameObjectType::SpiderPortal) | typeBit(GameObjectType::SwingPortal) | typeBit(GameObjectType::DualPortal) |
        typeBit(GameObjectType::SoloPortal) | typeBit(GameObjectType::TeleportPortal) | typeBit(GameObjectType::TeleportOrb);

    constexpr uint64_t SIZE_PORTAL_OBJECT_TYPES = typeBit(GameObjectType::RegularSizePortal) | typeBit(GameObjectType::MiniSizePortal);

    constexpr int HOLD_SAMPLE_COUNT = 8;
    constexpr int SPIDER_LAND_TICKS = 12;
    constexpr int SPAM_STREAK_COUNT = 3;
    constexpr int WAVE_MIN_TURN_TICKS = 6;
    constexpr int WAVE_ESCAPE_TICKS = 16;
    constexpr int WAVE_TURN_MARGIN_TICKS[] = { 4, 8, 12 };
    constexpr int ROBOT_HOLD_TICKS[] = { 6, 14, 26, 45 };
    constexpr int SPIDER_RETAP_TICKS[] = { 4, 8, 12 };
    constexpr int SPIDER_MIN_RETAP_TICKS = 4;
    // a single simulation is only cut off past this, so dense levels on slow devices
    // still get an answer instead of silently playing every click raw
    constexpr double MID_SIM_ABORT_MS = 50.0;
    // a wave candidate costs up to four sims (the run plus three turn margins), so the
    // cap has to cover the longest 40 tick wave search and its base run
    constexpr int MAX_SIMS_PER_CLICK = 200;
    // how much longer an orb press has to live to be delayed for it: 24 ticks are 0.1 seconds
    constexpr int ORB_SAVE_MIN_GAIN_TICKS = 24;
    // an orb click that lives this long after its orb (0.2 seconds) is good as it is
    constexpr int ORB_PLAYABLE_TICKS = 48;
    constexpr int SHIP_RECOVERY_TICKS[] = { 8, 16, 24 };
    constexpr int UFO_REFLAP_TICKS[] = { 6, 12, 18 };

    bool hasType(uint64_t typeMask, GameObject* gameObject) {
        auto objectType = static_cast<unsigned>(gameObject->m_objectType);
        return objectType < 64 && ((typeMask >> objectType) & 1);
    }

    using GameIntList = std::vector<int>;
    using GameObjectList = std::vector<GameObject*>;

    // Finds the first child of the wanted type. This is geode's CCNode::getChildByType(0),
    // but written out so that both SDK lines behave the same: the count and the access have
    // to come from the same array, because cocos2d's CCArray::objectAtIndex does not bounds
    // check at all and would happily read past the end of the array.
    template <class T>
    T* childByType(CCNode* node) {
        if (!node) {
            return nullptr;
        }
        auto* children = node->getChildren();
        if (!children) {
            return nullptr;
        }
        for (unsigned int index = 0; index < children->count(); ++index) {
            auto* child = static_cast<CCNode*>(children->objectAtIndex(index));
            if (!child) {
                continue;
            }
            if (auto* typed = typeinfo_cast<T*>(child)) {
                return typed;
            }
        }
        return nullptr;
    }

    float speedPortalValue(int objectId) {
        switch (objectId) {
            case 200: return 0.7f;
            case 201: return 0.9f;
            case 202: return 1.1f;
            case 203: return 1.3f;
            case 1334: return 1.6f;
            default: return 0.f;
        }
    }

    struct Stage {
        bool isEnabled;
        int ticksAllModes;
        int ticksWaveMode;
        bool isCustom;
    };

    constexpr Stage STAGE_TABLE[] = {
        { true, 2, 2, false },
        { true, 4, 4, false },
        { true, 8, 8, false },
        { true, 16, 8, false },
        { true, 24, 12, false },
        { true, 32, 16, false },
        { true, 40, 20, false },
        { false, 0, 0, false },
    };
    constexpr int STAGE_TABLE_SIZE = sizeof(STAGE_TABLE) / sizeof(STAGE_TABLE[0]);

    constexpr int STAGE_MAX_STAGES = 24;
    constexpr int CUSTOM_STAGE_LIMIT = 4;
    constexpr int CUSTOM_TICKS_MIN = 1;
    constexpr int CUSTOM_TICKS_MAX = 240;
    constexpr int MODE_TICK_COUNT = 8;
    char const* const MODE_TICK_NAMES[MODE_TICK_COUNT] = {
        "cube", "ship", "ball", "ufo", "wave", "robot", "spider", "swing"
    };
    struct CustomStage {
        int ticksAll;
        int ticksWave;
        std::string name = {}; // empty means the numbered default
    };

    // what a stage name may contain: the save separators, quotes and backslashes stay out, so a
    // name can travel through the save string and the exported config as it is
    constexpr char const* STAGE_NAME_CHARS =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_.";
    constexpr size_t STAGE_NAME_MAX = 12;

    std::string cleanStageName(std::string_view text) {
        std::string name;
        for (char character : text) {
            if (character != '\0' && std::string_view(STAGE_NAME_CHARS).find(character) != std::string_view::npos) {
                name += character;
            }
        }
        name.erase(0, std::min(name.find_first_not_of(' '), name.size()));
        name.resize(std::min(name.size(), STAGE_NAME_MAX));
        while (!name.empty() && name.back() == ' ') {
            name.pop_back();
        }
        return name;
    }

    std::vector<CustomStage> g_customStages;
    bool g_customStagesLoaded = false;

    int clampCustomTicks(int value) {
        return std::clamp(value, CUSTOM_TICKS_MIN, CUSTOM_TICKS_MAX);
    }

    void loadCustomStages() {
        if (g_customStagesLoaded) {
            return;
        }
        g_customStagesLoaded = true;
        g_customStages.clear();
        std::string raw = Mod::get()->getSavedValue<std::string>("custom-stages", "");
        size_t start = 0;
        while (start <= raw.size()) {
            size_t end = raw.find(';', start);
            if (end == std::string::npos) {
                end = raw.size();
            }
            std::string piece = raw.substr(start, end - start);
            if (!piece.empty() && static_cast<int>(g_customStages.size()) < CUSTOM_STAGE_LIMIT) {
                int ticksAll = 0;
                int ticksWave = 0;
                // from_chars instead of sscanf: no overflow UB on a hand-edited save,
                // and the whole piece must parse or the slot falls back to 8/8
                auto parseTicks = [](std::string_view text, int& out) {
                    if (text.empty()) {
                        return false;
                    }
                    auto result = std::from_chars(text.data(), text.data() + text.size(), out);
                    return result.ec == std::errc() && result.ptr == text.data() + text.size();
                };
                // all:wave, or all:wave:name once the stage was renamed
                size_t colon = piece.find(':');
                size_t nameColon = colon == std::string::npos ? colon : piece.find(':', colon + 1);
                std::string name;
                if (nameColon != std::string::npos) {
                    name = cleanStageName(std::string_view(piece).substr(nameColon + 1));
                    piece.resize(nameColon);
                }
                bool parsed = colon != std::string::npos
                    && parseTicks(std::string_view(piece).substr(0, colon), ticksAll)
                    && parseTicks(std::string_view(piece).substr(colon + 1), ticksWave);
                if (parsed) {
                    g_customStages.push_back({ clampCustomTicks(ticksAll), clampCustomTicks(ticksWave), name });
                }
                else {
                    g_customStages.push_back({ 8, 8, name });
                }
            }
            start = end + 1;
        }
    }

    // the saved form, which the exported config carries as well
    std::string customStagesText() {
        std::string raw;
        for (auto const& stage : g_customStages) {
            if (!raw.empty()) { raw += ';'; }
            raw += fmt::format("{}:{}", stage.ticksAll, stage.ticksWave);
            if (!stage.name.empty()) { raw += ":" + stage.name; }
        }
        return raw;
    }

    void saveCustomStages() {
        Mod::get()->setSavedValue<std::string>("custom-stages", customStagesText());
        (void)Mod::get()->saveData();
    }

    CustomStage* customStageFor(int stageIndex) {
        loadCustomStages();
        int custom = stageIndex - STAGE_TABLE_SIZE;
        if (custom >= 0 && custom < static_cast<int>(g_customStages.size())) {
            return &g_customStages[custom];
        }
        return nullptr;
    }

    int stageTotalCount() {
        loadCustomStages();
        return STAGE_TABLE_SIZE + static_cast<int>(g_customStages.size());
    }

    bool stageEnabledAt(int index) {
        if (index >= 0 && index < STAGE_TABLE_SIZE) {
            return STAGE_TABLE[index].isEnabled;
        }
        loadCustomStages();
        return index >= STAGE_TABLE_SIZE && index < stageTotalCount();
    }

    int g_modeTicks[MODE_TICK_COUNT] = {};
    bool g_modeTicksLoaded = false;

    int clampModeTicks(int value) {
        return std::clamp(value, 0, CUSTOM_TICKS_MAX);
    }

    void loadModeTicks() {
        if (g_modeTicksLoaded) {
            return;
        }
        g_modeTicksLoaded = true;
        for (int index = 0; index < MODE_TICK_COUNT; ++index) {
            g_modeTicks[index] = 0;
        }
        std::string raw = Mod::get()->getSavedValue<std::string>("mode-ticks", "");
        size_t start = 0;
        int slot = 0;
        while (start <= raw.size() && slot < MODE_TICK_COUNT) {
            size_t end = raw.find(',', start);
            if (end == std::string::npos) {
                end = raw.size();
            }
            if (end > start) {
                int value = 0;
                bool found = false;
                for (size_t index = start; index < end; ++index) {
                    char character = raw[index];
                    if (character >= '0' && character <= '9') {
                        // cap the accumulation: a hand-edited save with a long digit
                        // run would otherwise overflow int before the clamp sees it
                        if (value <= 100000) {
                            value = value * 10 + (character - '0');
                        }
                        found = true;
                    }
                }
                if (found) {
                    g_modeTicks[slot] = clampModeTicks(value);
                }
                ++slot;
            }
            start = end + 1;
        }
    }

    void saveModeTicks() {
        std::string raw;
        for (int index = 0; index < MODE_TICK_COUNT; ++index) {
            if (index > 0) {
                raw += ',';
            }
            raw += std::to_string(g_modeTicks[index]);
        }
        Mod::get()->setSavedValue<std::string>("mode-ticks", raw);
        (void)Mod::get()->saveData();
    }

    int modeTicksAt(int mode) {
        loadModeTicks();
        if (mode < 0 || mode >= MODE_TICK_COUNT) {
            return 0;
        }
        return g_modeTicks[mode];
    }

    void setModeTicksAt(int mode, int value) {
        loadModeTicks();
        if (mode < 0 || mode >= MODE_TICK_COUNT) {
            return;
        }
        g_modeTicks[mode] = clampModeTicks(value);
        saveModeTicks();
    }

    int clearModeTicks() {
        loadModeTicks();
        int cleared = 0;
        for (int index = 0; index < MODE_TICK_COUNT; ++index) {
            if (g_modeTicks[index] > 0) {
                ++cleared;
            }
            g_modeTicks[index] = 0;
        }
        saveModeTicks();
        return cleared;
    }

    // per-orb-type config for the Orbs page: a window offset added to the global orb
    // window, plus an enable toggle per orb kind. sprite frames are the game's own
    // GJ_GameSheet ring frames, the same art RingObject spawns in a level.
    constexpr int ORB_CONFIG_COUNT = 10;
    char const* const ORB_CONFIG_NAMES[ORB_CONFIG_COUNT] = {
        "yellow orb", "pink orb", "red orb", "blue orb", "green orb",
        "dash orb", "gravity dash orb", "spider orb", "teleport orb", "drop orb"
    };
    char const* const ORB_CONFIG_FRAMES[ORB_CONFIG_COUNT] = {
        "ring_01_001.png", "ring_03_001.png", "ring_02_001.png", "gravring_01_001.png",
        "gravJumpRing_01_001.png", "dashRing_01_001.png", "dashRing_02_001.png",
        "spiderRing_001.png", "teleportRing_001.png", "dropRing_01_001.png"
    };

    int g_orbWindowOffsets[ORB_CONFIG_COUNT] = {};
    bool g_orbTypeEnabled[ORB_CONFIG_COUNT] = {};
    bool g_orbConfigLoaded = false;

    int clampOrbOffset(int value) {
        return std::clamp(value, -9, 40);
    }

    void loadOrbConfig() {
        if (g_orbConfigLoaded) {
            return;
        }
        g_orbConfigLoaded = true;
        for (int index = 0; index < ORB_CONFIG_COUNT; ++index) {
            g_orbWindowOffsets[index] = 0;
            g_orbTypeEnabled[index] = true;
        }
        std::string raw = Mod::get()->getSavedValue<std::string>("orb-offsets", "");
        size_t start = 0;
        int slot = 0;
        while (start <= raw.size() && slot < ORB_CONFIG_COUNT) {
            size_t end = raw.find(',', start);
            if (end == std::string::npos) {
                end = raw.size();
            }
            if (end > start) {
                std::string_view piece(raw.data() + start, end - start);
                int value = 0;
                auto result = std::from_chars(piece.data(), piece.data() + piece.size(), value);
                if (result.ec == std::errc() && result.ptr == piece.data() + piece.size()) {
                    g_orbWindowOffsets[slot] = clampOrbOffset(value);
                }
                ++slot;
            }
            start = end + 1;
        }
        int const mask = Mod::get()->getSavedValue<int>("orb-enabled", (1 << ORB_CONFIG_COUNT) - 1);
        for (int index = 0; index < ORB_CONFIG_COUNT; ++index) {
            g_orbTypeEnabled[index] = (mask & (1 << index)) != 0;
        }
    }

    void saveOrbConfig() {
        std::string raw;
        int mask = 0;
        for (int index = 0; index < ORB_CONFIG_COUNT; ++index) {
            if (index > 0) {
                raw += ',';
            }
            raw += std::to_string(g_orbWindowOffsets[index]);
            if (g_orbTypeEnabled[index]) {
                mask |= (1 << index);
            }
        }
        Mod::get()->setSavedValue<std::string>("orb-offsets", raw);
        Mod::get()->setSavedValue<int>("orb-enabled", mask);
        (void)Mod::get()->saveData();
    }

    int orbConfigIndexForType(GameObjectType type) {
        switch (type) {
            case GameObjectType::YellowJumpRing: return 0;
            case GameObjectType::PinkJumpRing: return 1;
            case GameObjectType::RedJumpRing: return 2;
            case GameObjectType::GravityRing: return 3;
            case GameObjectType::GreenRing: return 4;
            case GameObjectType::DashRing: return 5;
            case GameObjectType::GravityDashRing: return 6;
            case GameObjectType::SpiderOrb: return 7;
            case GameObjectType::TeleportOrb: return 8;
            case GameObjectType::DropRing: return 9;
            default: return -1;
        }
    }

    int orbConfigIndexForRing(RingObject* ringObject) {
        if (!ringObject) {
            return -1;
        }
        return orbConfigIndexForType(ringObject->m_objectType);
    }

    bool orbRingEnabled(RingObject* ringObject) {
        loadOrbConfig();
        int const index = orbConfigIndexForRing(ringObject);
        return index < 0 || g_orbTypeEnabled[index];
    }

    int orbWindowOffsetForRing(RingObject* ringObject) {
        loadOrbConfig();
        int const index = orbConfigIndexForRing(ringObject);
        return index < 0 ? 0 : g_orbWindowOffsets[index];
    }

    int orbWindowOffsetAt(int index) {
        loadOrbConfig();
        if (index < 0 || index >= ORB_CONFIG_COUNT) {
            return 0;
        }
        return g_orbWindowOffsets[index];
    }

    bool orbEnabledAt(int index) {
        loadOrbConfig();
        if (index < 0 || index >= ORB_CONFIG_COUNT) {
            return true;
        }
        return g_orbTypeEnabled[index];
    }

    void setOrbWindowOffsetAt(int index, int value) {
        loadOrbConfig();
        if (index < 0 || index >= ORB_CONFIG_COUNT) {
            return;
        }
        g_orbWindowOffsets[index] = clampOrbOffset(value);
        saveOrbConfig();
    }

    void setOrbEnabledAt(int index, bool enabled) {
        loadOrbConfig();
        if (index < 0 || index >= ORB_CONFIG_COUNT) {
            return;
        }
        g_orbTypeEnabled[index] = enabled;
        saveOrbConfig();
    }

    int clearOrbOffsets() {
        loadOrbConfig();
        int cleared = 0;
        for (int index = 0; index < ORB_CONFIG_COUNT; ++index) {
            if (g_orbWindowOffsets[index] != 0) {
                ++cleared;
            }
            g_orbWindowOffsets[index] = 0;
        }
        saveOrbConfig();
        return cleared;
    }

    struct QueuedInput {
        int ticksRemaining;
        bool isDown;
    };

    struct ObjSnapshot {
        GameObject* gameObject;
        bool isObjectActivated;
        EffectGameObject* effectObject;
        bool isActivatedByEffect;
        bool byPlayer1;
        bool byPlayer2;
        bool animationTriggered = false;
    };

    struct ProbeOrb {
        RingObject* ringObject = nullptr;
        PlayerObject* playerObject = nullptr;
        float touchDistanceSquared = 0.f;
        float closeDistanceSquared = 0.f;
        int touchSampleTick = -1;
        int closeSampleTick = -1;
    };

    struct HoldStats {
        int holdSamples[HOLD_SAMPLE_COUNT] = {};
        int sampleCount = 0;
        int nextSampleIndex = 0;

        void add(int tickCount) {
            holdSamples[nextSampleIndex] = std::clamp(tickCount, 1, 240);
            nextSampleIndex = (nextSampleIndex + 1) % HOLD_SAMPLE_COUNT;
            sampleCount = std::min(sampleCount + 1, HOLD_SAMPLE_COUNT);
        }

        int pick(int fallbackValue, int percentile) const {
            if (sampleCount == 0) {
                return fallbackValue;
            }
            int scratchSamples[HOLD_SAMPLE_COUNT];
            std::copy(holdSamples, holdSamples + sampleCount, scratchSamples);
            int sampleIndex = std::min(sampleCount - 1, sampleCount * percentile / 100);
            std::nth_element(scratchSamples, scratchSamples + sampleIndex, scratchSamples + sampleCount);
            return scratchSamples[sampleIndex];
        }
    };

    enum class InputKind { Tap, Wave, Robot, Other };

    struct Buffer {

        PlayerObject* ghostPlayer1 = nullptr;
        PlayerObject* ghostPlayer2 = nullptr;
        CCLayer* ghostRenderLayer = nullptr;
        // the PlayLayer that owns the current ghosts: PlayLayer::onExit fires
        // twice per quit and the second fire can land after a fast re-enter
        // built the next level's ghosts, so drops are keyed to their owner
        PlayLayer* ghostOwner = nullptr;
        // ghost creation is deferred from PlayLayer::init to the first update:
        // creating PlayerObjects inside the init hook chain runs other mods'
        // init-time PlayerObject hooks on half-initialized state (Mega Hack's
        // setupStreak handler crashed level entry this way)
        bool ghostsPendingCreate = false;
        // the level whose ghosts went away in its onExit. pausing runs onExit too, so when that
        // level updates again it needs new ones
        PlayLayer* ghostsLostOnExit = nullptr;
        // update ticks since creation was deferred: ghosts are only built after
        // the level/respawn has settled for a couple of frames (creating on the
        // very first update still landed inside other mods' entry/respawn
        // hook chains on Android and crashed there)
        int ghostsPendingAge = 0;
        unsigned ghostLayerBaseIndex = 0;
        bool performanceMode = false;
        double userBudgetMilliseconds = 6.0;
        bool automaticBudget = true;
        int keyStates[6] = { 0, 0, 0, 0, 0, 0 };
        std::unordered_set<GameObject*> simulationDisabledObjects;

        bool isSimulating = false;
        bool isInjecting = false;
        bool hasGhostDied = false;
        bool hasGhostHitPortal = false;
        bool hasRealInput = false;
        bool hasAppliedInput = false;
        // the mobile launcher forwarding a tap to the game owns the press it sent;
        // a real touch through intercept() supersedes it (see intercept)
        bool forwardedPressOwned = false;
        bool forwardedPressSuperseded = false;
        bool isFirstPlayer = true;

        bool isEnabled = true;
        int stageIndex = 0;
        int ticksAllModes = 2;
        int ticksWaveMode = 2;

        std::deque<QueuedInput> queuedInputs;
        int inputShiftTicks = 0;
        int waveNextShiftTicks = 0;

        float tickLengthSeconds = TICK_DURATION;
        int tickOutlierStreak = 0;
        int ticksSinceInput = 999;
        int rapidInputTicks = 0;

        bool smartEnabled = true;
        double budgetMilliseconds = 6.0;
        bool practiceModeOnly = true;
        int groundHorizonTicks = 130;
        int releaseShiftTicks = 0;
        int orbHoldFloorTicks = -1;
        int orbPressDeliveredTick = -1;
        int orbAlignedHoldTicks = -1;
        int waveHorizonTicks = 65;
        bool assumeOrbHits = true;
        bool isHeld1 = false, isHeld2 = false;
        bool isAuto1 = false, isAuto2 = false;
        bool orbTimingEnabled = true;
        int orbClickDelayTicks = 0;
        int autoReleaseTick1 = -1, autoReleaseTick2 = -1;
        bool wasOrbTiming = false;
        bool tryBothOrbCandidates = true;
        bool orbClickEnabled = true;
        bool hasTouchedOrb = false;
        bool skipPressHandling = false;
        bool avoidMovingObjects = true;
        bool hasSeenMover = false;
        bool trackMovingObjects = false;
        bool autoReleaseEnabled = false;
        int autoReleaseWindowTicks = 6;
        bool wasAutoReleased = false;
        int spamGapTicks = 16;
        bool waveMarginEnabled = true;
        bool waveVersion46Mode = false;
        bool orbAlignEnabled = true;
        bool orbAlignToGround = false;
        bool ignoreTouchingObjects = true;
        bool hasRealRectangle = false;
        CCRect realRectanglePlayer1, realRectanglePlayer2;
        std::unordered_set<GameObject*> harmlessObjects;
        int baseEscapeTicks = -1;
        int baseCrashTicks = -1;

        bool lowLatencyMode = false;
        bool explainEnabled = false;
        bool deathLogEnabled = false;
        bool captureKillerObject = false;
        bool hasBaseTouchedDown = false;
        bool hasSeenKiller = false;
        int killerCollisionTick = -1;
        int killerObjectId = 0, killerObjectType = -1;
        bool killerWithoutTouch = false, isKillerDisabled = false;
        CCRect killerRectangle, ghostDeathRectangle;
        bool robustSaveMode = true;
        float ghostHorizontalShift = 0.f;
        int lateCrashTicks = 90;
        bool predictMovingObjects = false;
        bool shipBufferEnabled = false;
        int shipSpamGapTicks = 6;
        int shipMaxDelayTicks = 2;

        bool performanceLogEnabled = false;
        int simulationRunCount = 0;
        long simulatedTickCount = 0;
        int clickSimCount = 0;
        bool clickBudgetActive = false;
        bool clickBetweenFramesSync = true;
        float firstStepScale = 1.f;
        bool isInRealUpdate = false;
        float tickStartPositionX = 0.f;
        float tickDeltaX = 0.f;
        bool dashAutoReleaseEnabled = false;
        bool autoDashEnabled = false;
        std::unordered_set<GameObject*> usedOrbs;
        bool moreTimeEnabled = true;
        bool ballSmartEnabled = true;
        bool swingSmartEnabled = true;
        bool trainingMode = false;
        bool perLevelStats = true;
        bool heatmapEnabled = true;

        CCLabelBMFont* hintTextLabel = nullptr;
        CCDrawNode* heatmapNode = nullptr;
        bool ufoSmartEnabled = true;
        bool spiderSmartEnabled = true;
        int retapTick = -1;
        bool robotSmartEnabled = true;
        bool robotAutoReleaseEnabled = false;
        bool autoNormalRunsEnabled = false;
        CCLabelBMFont* autoTagLabel = nullptr;
        CCLabelBMFont* watermarkLabel = nullptr;
        bool wasUsedThisAttempt = false;
        bool learningEnabled = true;
        bool fullSimulationState = true;

        int orbWindowTicks = 10;
        int simulationTick = 0;
        int firstOrbTouchTick = -1;
        int orbUseTick = -1;
        bool simPressGrounded = false;
        RingObject* firstOrbRingObject = nullptr;
        PlayerObject* firstOrbPlayerObject = nullptr;
        int orbCloseSampleTick = -1;
        float orbTouchDistanceSquared = 0.f;
        float orbCloseDistanceSquared = 0.f;
        RingObject* intendedOrbObject = nullptr;
        RingObject* pressOrbRingObject = nullptr;
        int pressOrbTick = -1;
        // when the simulated press really fired an orb while still in the air, -1 if it did not
        int pressOrbFiredTick = -1;
        bool hasLandedSincePress = false;
        // the orb a press played right away would fire if the button stayed down, and when
        RingObject* heldOrbObject = nullptr;
        int heldOrbTick = -1;
        // that press also lives long enough after the orb for the next click
        bool isHeldOrbPlayable = false;
        // the button is being kept down for an orb after a press that was played right away
        bool isHoldingForOrb = false;
        int inputTickIndex = 0;
        std::vector<ProbeOrb> probeOrbCandidates;
        bool isProbing = false;
        int lastOrbDelayTicks = 0;
        bool driftCheckEnabled = false;
        std::vector<CCPoint>* recordedPath = nullptr;
        CCDrawNode* pathDrawNode = nullptr;
        int pathHoldUntilTick = 0;

        std::unordered_set<GameObject*> simulationUsedObjects;
        std::vector<ObjSnapshot> objectSnapshots;
        // The game fires a second jump for every orb the player is touching when the
        // button is pressed. Only the press that the mod actually sends to the real game
        // may do that: the mod's own retap exists only inside the simulation, so letting
        // it fire an orb again would make the ghost jump where the real player does not.
        std::unordered_set<GameObject*> boostedOrbs;
        bool inOrbBoost = false;
        bool orbBoostAllowed = false;
    } state;

    HoldStats tapHoldHistory, robotHoldHistory, waveHoldHistory, waveGapHistory;
    int currentTick = 0;
    int lastPressTick = -1;
    int lastReleaseTick = -1;
    InputKind lastPressKind = InputKind::Other;
    std::chrono::steady_clock::time_point clickStartTime;
    int debugBestDelay = 0;
    int debugBestResult = -1;
    int robotUsedHoldTicks = -1;
    bool isQuickScore = false;
    bool isMarginUsed = false;
    bool g_inEditor = false;
    bool g_stageKeyCapture = false;
    // true while a text field of the panel is being typed into
    bool g_textInputFocused = false;

    // a hotkey bound to a letter or digit must not fire while that key is typing text
    bool keyIsTypingText(enumKeyCodes key) {
        return g_textInputFocused && (key == KEY_Space || (key >= KEY_Zero && key <= KEY_Z)
            || (key >= KEY_NumPad0 && key <= KEY_NumPad9) || key == KEY_OEMMinus || key == KEY_OEMPeriod
            || key == KEY_Subtract || key == KEY_Decimal);
    }
    // true only while PlayerObject::create is building one of our simulation ghosts,
    // so the constructor can drop effect-node pointers inherited from the live player
    bool g_ghostUnderConstruction = false;
    // one-shot bypass so ensureGhostTrails can run vanilla setupStreak on a
    // ghost (our own suppression hook would otherwise swallow it)
    bool g_forceVanillaEffects = false;
    // >0 while ghost teardown runs: the slots are already null by then, so
    // effect hooks cannot match the outgoing ghosts by slot any more and must
    // stay suppressed for the whole synchronous teardown window instead
    int g_ghostTeardownDepth = 0;
    // >0 while PlayLayer::init/resetLevel bodies run: deferred ghost creation
    // must never fire inside those chains (the PlayerObject::update fallback
    // otherwise creates ghosts mid-reset, before the real players settle)
    int g_ghostCreateGuardDepth = 0;
    struct GhostCreateGuard {
        GhostCreateGuard() { ++g_ghostCreateGuardDepth; }
        ~GhostCreateGuard() { --g_ghostCreateGuardDepth; }
    };
    struct GhostTeardownGuard {
        GhostTeardownGuard() { ++g_ghostTeardownDepth; }
        ~GhostTeardownGuard() { --g_ghostTeardownDepth; }
    };
    // The scene of the last scene event. Walking a scene's child array is only safe while
    // the scene is alive, and a scene event is the one moment where we know that it is.
    CCScene* g_currentScene = nullptr;
    bool g_currentSceneIsEditor = false;

    void cycleStage(int direction);
    void setStageIndex(int stageIndex);
    void jumpToStage(int stageIndex);
    void toggleTerminal();
    void toggleAfterflowPanel();
    std::string stageText();
    std::string stageKeySetting(int stageIndex);

    float stepScale() {
        float deltaTime = state.tickLengthSeconds;
        if (!(deltaTime > 0.001f && deltaTime < 2.f)) {
            return 1.f;
        }
        return std::clamp(TICK_DURATION / deltaTime, 0.25f, 8.f);
    }

    int st(int ticksAt240Hz) {
        if (ticksAt240Hz <= 0) {
            return ticksAt240Hz;
        }
        return std::max(1, static_cast<int>(std::lround(ticksAt240Hz * stepScale())));
    }

    int activeModeIndex() {
        auto* manager = GameManager::get();
        if (!manager || !manager->m_playLayer) {
            return -1;
        }
        auto* player = manager->m_playLayer->m_player1;
        if (!player) {
            return -1;
        }
        if (player->m_isShip) { return 1; }
        if (player->m_isBall) { return 2; }
        if (player->m_isBird) { return 3; }
        if (player->m_isDart) { return 4; }
        if (player->m_isRobot) { return 5; }
        if (player->m_isSpider) { return 6; }
        if (player->m_isSwing) { return 7; }
        return 0;
    }

    int stageTicksForMode(int mode) {
        if (mode == 4) {
            return state.ticksWaveMode;
        }
        if (mode == 1) {
            return std::clamp(state.shipMaxDelayTicks, 0, 16);
        }
        return state.ticksAllModes;
    }

    // what a mode tile should show: the per-mode override when one is set, otherwise the
    // stage value the buffer actually falls back to. wave ignores overrides in the input
    // path, so its tile always shows the stage wave ticks.
    int effectiveModeTicks(int mode) {
        if (mode == 4) {
            return stageTicksForMode(4);
        }
        int const override = modeTicksAt(mode);
        return override > 0 ? override : stageTicksForMode(mode);
    }
    std::string wineUser() {
        if (auto* userName = std::getenv("USER"); userName && *userName) {
            return userName;
        }
        if (auto* logName = std::getenv("LOGNAME"); logName && *logName) {
            return logName;
        }
        return "unknown";
    }

    std::filesystem::path wineRuntimeDir() {
        static std::filesystem::path const runtimeDirectory = [] {
            std::string user = wineUser();
            std::error_code errorCode;
            auto sharedMemoryRoot = std::filesystem::path("Z:\\dev\\shm");
            auto sharedMemoryDirectory = sharedMemoryRoot / ("afterflow-" + user);
            if (std::filesystem::is_directory(sharedMemoryRoot, errorCode)) {
                std::filesystem::create_directories(sharedMemoryDirectory, errorCode);
                if (!errorCode) {
                    return sharedMemoryDirectory;
                }
            }
            auto fallbackDirectory = std::filesystem::path("Z:\\tmp") / ("afterflow-" + user);
            std::filesystem::create_directories(fallbackDirectory, errorCode);
            return fallbackDirectory;
        }();
        return runtimeDirectory;
    }

    enum class HostOS {
        Windows,
        Linux,
        Mac,
        Android,
        IOS,
    };

    bool isMobileHost() {
#if defined(GEODE_IS_MOBILE) || defined(GEODE_IS_IOS) || defined(GEODE_IS_ANDROID)
        return true;
#else
        return false;
#endif
    }

    // saved values from older builds defeat new setting defaults (Geode never
    // overwrites them), so once per version force the mobile float on and the
    // shadow toggle off; without this, upgraders who saved floating=false under
    // the old default would stay button-less forever.
    void migrateMobileDefaults231() {
        if (!isMobileHost()) {
            return;
        }
        auto* mod = Mod::get();
        if (!mod || mod->getSavedValue<bool>("migrate-v231", false)) {
            return;
        }
        mod->setSettingValue<bool>("mobile-floating-button-in-game", true);
        mod->setSettingValue<bool>("mobile-floating-button-pause-menu", true);
        mod->setSettingValue<bool>("mobile-shadow-toggle", false);
        mod->setSavedValue("migrate-v231", true);
        log::info("afterflow: migration applied - mobile buttons default on, shadow off");
    }

    // A phone can have a real keyboard plugged in: android tablets and bluetooth
    // keyboards send key events through the same KeyboardInputEvent Geode uses on
    // desktop. Touch itself never feeds keys, so any non-controller key event on a
    // mobile host is a physical keyboard being used and switches on the desktop-style
    // keybind path (panel key, stage hotkeys, stage key capture, mouse support).
    // Once seen, the keyboard stays active for the session: a keyboard user pausing
    // between inputs should not lose the PC controls until the game restarts.
    std::atomic<bool> g_mobileKeyboardActive{ false };

    // returns true the first time a physical keyboard is detected this session
    bool markMobileKeyboardInput() {
        if (!isMobileHost()) {
            return false;
        }
        return !g_mobileKeyboardActive.exchange(true, std::memory_order_relaxed);
    }

    bool physicalKeyboardActive() {
        if (!isMobileHost()) {
            return true;
        }
        return g_mobileKeyboardActive.load(std::memory_order_relaxed);
    }

    bool mobileShadowToggleEnabled() {
        if (!isMobileHost()) {
            return false;
        }
        return Mod::get()->getSettingValue<bool>("mobile-shadow-toggle");
    }

    bool desktopControlsActive() {
        return !isMobileHost() || physicalKeyboardActive();
    }

    void refreshMobileButtons();
    void enableAfterflowDesktopControls();

    bool showGameFloatingButton() {
        if (!isMobileHost() || mobileShadowToggleEnabled()) {
            return false;
        }
        return Mod::get()->getSettingValue<bool>("mobile-floating-button-in-game");
    }
    bool showPauseFloatingButton() {
        if (!isMobileHost()) {
            return false;
        }
        return Mod::get()->getSettingValue<bool>("mobile-floating-button-pause-menu");
    }

    // A floating Afterflow button and a game button can end up in the same place, and the float
    // sits above the game: its touch comes first, so a tap that was aimed at the play button
    // would open a panel instead of jumping. A float therefore ignores a touch that is fast and
    // short and right on top of a game button, and takes everything else.
    // Where the play buttons are, the game holds them itself, so there is no need to guess at
    // node types: a touch is on a game button when it lands on one of the touch controls that
    // the running scene's ui layer owns.
    bool isGameplayButtonUnderPoint(CCScene* scene, CCPoint const& worldPoint) {
        if (!scene) {
            return false;
        }
        // the ui layer is a child of the play layer, not of the scene, so the play layer's own
        // member is the reliable way to reach it; the scene search stays as a fallback
        auto* manager = GameManager::get();
        auto* playerLayer = manager ? manager->m_playLayer : nullptr;
        auto* uiLayer = playerLayer ? playerLayer->m_uiLayer : nullptr;
        if (!uiLayer) {
            uiLayer = typeinfo_cast<UILayer*>(scene->getChildByType<UILayer>(0));
        }
        if (!uiLayer || !uiLayer->m_controllerButtons) {
            return false;
        }
        for (auto* button : CCArrayExt<CCNode*>(uiLayer->m_controllerButtons)) {
            if (!button || !button->isVisible()) {
                continue;
            }
            CCPoint local = button->convertToNodeSpace(worldPoint);
            auto bounds = CCRect(0.f, 0.f, button->getContentWidth(), button->getContentHeight());
            // the touch controls are small and the float is dragged over them, so a little slack
            // keeps a tap that was meant for the edge of a button with the game
            float const slack = 10.f;
            bounds.origin.x -= slack;
            bounds.origin.y -= slack;
            bounds.size.width += slack * 2.f;
            bounds.size.height += slack * 2.f;
            if (bounds.containsPoint(local)) {
                return true;
            }
        }
        return false;
    }

    HostOS hostOS() {
#if defined(GEODE_IS_ANDROID)
        return HostOS::Android;
#elif defined(GEODE_IS_IOS)
        return HostOS::IOS;
#elif defined(GEODE_IS_MACOS)
        return HostOS::Mac;
#else
        static HostOS const hostOperatingSystem = geode::utils::platform::isWine() ? HostOS::Linux : HostOS::Windows;
        return hostOperatingSystem;
#endif
    }

    char const* hostOSName() {
        switch (hostOS()) {
            case HostOS::Linux: return "linux";
            case HostOS::Mac: return "macos";
            case HostOS::Android: return "android";
            case HostOS::IOS: return "ios";
            default: return "windows";
        }
    }

    char const* hostOSDescription() {
        switch (hostOS()) {
            case HostOS::Linux: return "proton/wine";
            case HostOS::Mac: return "native";
            case HostOS::Android: return "mobile";
            case HostOS::IOS: return "mobile";
            default: return "native";
        }
    }

    void ensureWineRuntimeDir() {
        if (hostOS() != HostOS::Linux) {
            return;
        }
        auto runtimeDirectory = wineRuntimeDir();
        std::error_code errorCode;
        std::filesystem::create_directories(runtimeDirectory, errorCode);
        std::filesystem::permissions(
            runtimeDirectory,
            std::filesystem::perms::owner_all,
            std::filesystem::perm_options::replace,
            errorCode
        );
    }

    std::filesystem::path tempDirectory() {
        std::error_code errorCode;
        auto directory = std::filesystem::temp_directory_path(errorCode);
        if (errorCode || directory.empty()) {
            return {};
        }
        return directory;
    }

    std::filesystem::path macRuntimeDir() {
        static std::filesystem::path const runtimeDirectory = [] {
            auto directory = tempDirectory();
            auto name = "afterflow-" + wineUser();
            return directory.empty() ? std::filesystem::path(name) : directory / name;
        }();
        return runtimeDirectory;
    }

    void ensureMacRuntimeDir() {
        if (hostOS() != HostOS::Mac) {
            return;
        }
        auto runtimeDirectory = macRuntimeDir();
        std::error_code errorCode;
        std::filesystem::create_directories(runtimeDirectory, errorCode);
        std::filesystem::permissions(
            runtimeDirectory,
            std::filesystem::perms::owner_all,
            std::filesystem::perm_options::replace,
            errorCode
        );
    }

    std::string shellQuote(std::string const& value) {
        std::string result = "'";
        for (char character : value) {
            if (character == '\'') {
                result += "'\\''";
            }
            else {
                result += character;
            }
        }
        result += '\'';
        return result;
    }

    bool isTerminalEnabled() {
        if (isMobileHost()) {
            return false;
        }
        return Mod::get()->getSettingValue<bool>("terminal-enabled");
    }

    ccColor3B getUIPrimaryColor() {
        return Mod::get()->getSettingValue<ccColor3B>("ui-primary-color");
    }

    ccColor3B getUISecondaryColor() {
        return Mod::get()->getSettingValue<ccColor3B>("ui-secondary-color");
    }

    ccColor3B getUISurfaceColor() {
        return Mod::get()->getSettingValue<ccColor3B>("ui-surface-color");
    }

    ccColor3B getUITextColor() {
        return Mod::get()->getSettingValue<ccColor3B>("ui-text-color");
    }

    // panel style: classic (solid rounded look), glass (clear liquid glass) or
    // frosted (milky frosted glass). the old minimal/matte styles are gone; saved
    // values fall back to classic unless the legacy ui-glass switch is on.
    enum class UiStyle { Classic, Glass, Frosted };

    UiStyle uiStyle() {
        std::string const value = Mod::get()->getSettingValue<std::string>("ui-style");
        if (value == "glass") {
            return UiStyle::Glass;
        }
        if (value == "frosted") {
            return UiStyle::Frosted;
        }
        if (value == "classic") {
            return UiStyle::Classic;
        }
        return Mod::get()->getSettingValue<bool>("ui-glass") ? UiStyle::Glass : UiStyle::Classic;
    }

    char const* uiStyleName(UiStyle style) {
        switch (style) {
            case UiStyle::Glass: return "glass";
            case UiStyle::Frosted: return "frosted";
            case UiStyle::Classic: return "classic";
        }
        return "classic";
    }

    bool getUIGlass() {
        UiStyle const style = uiStyle();
        return style == UiStyle::Glass || style == UiStyle::Frosted;
    }

    // every surface that asks for the translucent glass alphas asks this instead. the shaders are
    // built one tick after the panel first asks for them, and until they exist a translucent fill
    // would let the sharp scene behind the panel show straight through - which is what made glass
    // mode look broken until it was switched to classic and back. the classic alphas are opaque,
    // so the panel is simply solid for that one frame and then becomes glass
    bool glassIsLive();

    // the panel and the font can be scaled between these two bounds
    constexpr float PANEL_SCALE_MIN = 0.4f;
    constexpr float PANEL_SCALE_MAX = 1.2f;
    constexpr float FONT_SCALE_MIN = 0.8f;
    constexpr float FONT_SCALE_MAX = 1.2f;

    float getUIPanelScale() {
        float const value = static_cast<float>(Mod::get()->getSettingValue<double>("ui-panel-scale"));
        return std::clamp(value, PANEL_SCALE_MIN, PANEL_SCALE_MAX);
    }

    // the one multiplier behind every piece of text in the deck: each label is built at its
    // own scale and then multiplied by this and by the font scale setting. desktop and mobile
    // are deliberately separate so fixing the size on one never moves the other
    constexpr float DESKTOP_FONT_BOOST = 1.25f;
    // phones fit the whole deck into a much smaller space, so the type gets a little size back
    constexpr float MOBILE_FONT_BOOST = 0.93f;

    float getUIFontScale() {
        float const boost = isMobileHost() ? MOBILE_FONT_BOOST : DESKTOP_FONT_BOOST;
        float const value = static_cast<float>(Mod::get()->getSettingValue<double>("ui-font-scale"));
        return std::clamp(value, FONT_SCALE_MIN, FONT_SCALE_MAX) * boost;
    }

    // ---------------------------------------------------------------------------
    // panel language
    //
    // The english text is the key: every label in the deck is written as a plain
    // english string and looked up here, so a missing translation falls back to
    // english instead of showing an empty row. Format strings are translated whole
    // and their placeholders are written as {0} {1} so a language can reorder them.
    // ---------------------------------------------------------------------------
    enum UiLanguage { LANG_EN = 0, LANG_ES, LANG_VI, LANG_RU, LANG_COUNT };

    struct Translation {
        char const* en;
        char const* es;
        char const* vi;
        char const* ru;
    };

    inline Translation const* translationFor(std::string const& english) {
        static Translation const TABLE[] = {
            // tabs and page titles
            { "log", "registro", "nhật ký", "журнал" },
            { "stage", "etapa", "giai đoạn", "ступень" },
            { "settings", "ajustes", "cài đặt", "настройки" },
            { "modes", "modos", "chế độ", "режимы" },
            { "orbs", "orbes", "quả cầu", "сферы" },
            // settings page
            { "appearance", "apariencia", "giao diện", "внешний вид" },
            { "theme", "tema", "chủ đề", "тема" },
            { "panel", "panel", "bảng", "панель" },
            { "font", "fuente", "chữ", "шрифт" },
            { "style", "estilo", "kiểu", "стиль" },
            { "lang", "idioma", "ngôn ngữ", "язык" },
            { "on", "activado", "bật", "вкл" },
            { "off", "desactivado", "tắt", "выкл" },
            { "glass", "vidrio", "kính", "стекло" },
            { "frosted", "esmerilado", "kính mờ", "матовый" },
            { "classic", "clásico", "cổ điển", "классика" },
            { "english", "inglés", "tiếng Anh", "английский" },
            { "spanish", "español", "tiếng Tây Ban Nha", "испанский" },
            { "vietnamese", "vietnamita", "tiếng Việt", "вьетнамский" },
            { "russian", "ruso", "tiếng Nga", "русский" },
            // theme names
            { "violet", "violeta", "tím", "фиолет" },
            { "ocean", "océano", "biển", "океан" },
            { "mint", "menta", "bạc hà", "мята" },
            { "amber", "ámbar", "hổ phách", "янтарь" },
            { "rose", "rosa", "hồng", "роза" },
            { "mono", "mono", "đơn sắc", "моно" },
            { "ice", "hielo", "băng", "лёд" },
            { "sunset", "atardecer", "hoàng hôn", "закат" },
            { "grape", "uva", "nho", "виноград" },
            { "lime", "lima", "chanh", "лайм" },
            { "crimson", "carmesí", "đỏ thẫm", "багрянец" },
            { "slate", "pizarra", "xám đá", "сланец" },
            { "dark", "oscuro", "tối", "тьма" },
            { "white", "blanco", "trắng", "белый" },
            { "graphene", "grafeno", "graphene", "графен" },
            // gradient theme names
            { "aurora", "aurora", "cực quang", "аврора" },
            { "nebula", "nebulosa", "tinh vân", "туманность" },
            { "neon", "neón", "neon", "неон" },
            { "solar", "solar", "mặt trời", "солнце" },
            { "lagoon", "laguna", "vịnh phát sáng", "лагуна" },
            { "ember", "brasa", "than hồng", "угли" },
            { "prism", "prisma", "lăng kính", "призма" },
            { "cosmic", "cósmico", "vũ trụ", "космос" },
            { "toxic", "tóxico", "hóa chất", "токсин" },
            { "candy", "caramelo", "kẹo", "конфета" },
            { "jade", "jade", "ngọc lục bảo", "нефрит" },
            { "gold", "oro", "vàng", "золото" },
            { "dusk", "anochecer", "hoàng hôn", "сумерки" },
            { "bubblegum", "chicle", "kẹo cao su", "жвачка" },
            { "arctic", "ártico", "bắc cực", "арктика" },
            { "carbon", "carbono", "carbon", "карбон" },
            { "gradient", "degradado", "chuyển sắc", "градиент" },
            // seasonal theme names
            { "seasonal", "temporada", "theo mùa", "сезонные" },
            { "christmas", "navidad", "giáng sinh", "рождество" },
            { "evergreen", "abeto", "cây thông", "ёлка" },
            { "candy cane", "bastón de caramelo", "kẹo gậy", "леденец" },
            { "snowfall", "nevada", "tuyết rơi", "снегопад" },
            { "blizzard", "ventisca", "bão tuyết", "метель" },
            { "shadow toggle", "interruptor de sombra", "nút ẩn bóng", "переключатель тени" },
            // geode mod list switch
            { "geode mod list", "lista de mods de geode", "danh sách mod geode", "список модов geode" },
            { "shown", "visible", "hiện", "виден" },
            { "hidden", "oculto", "ẩn", "скрыт" },
            { "hidden from the mod list", "oculto de la lista de mods", "đã ẩn khỏi danh sách mod", "скрыт из списка модов" },
            { "afterflow keeps working. to show it again, open this panel with {0} and tap geode mod list in settings.", "afterflow sigue funcionando. para mostrarlo de nuevo, abre este panel con {0} y toca lista de mods de geode en ajustes.", "afterflow vẫn hoạt động. để hiện lại, mở bảng này bằng {0} và chạm danh sách mod geode trong cài đặt.", "afterflow продолжает работать. чтобы вернуть его, откройте эту панель через {0} и нажмите список модов geode в настройках." },
            { "the afterflow button", "el botón de afterflow", "nút afterflow", "кнопку afterflow" },
            { "set a panel key first", "asigna antes una tecla", "hãy đặt phím mở bảng", "сначала задайте клавишу" },
            { "turn on a panel button first", "activa antes un botón", "hãy bật nút mở bảng", "сначала включите кнопку" },
            // buttons and status
            { "credits", "créditos", "giới thiệu", "авторы" },
            { "import", "importar", "nhập", "импорт" },
            { "export", "exportar", "xuất", "экспорт" },
            { "tutorial", "tutorial", "hướng dẫn", "обучение" },
            { "copy", "copiar", "sao chép", "копия" },
            { "copied", "copiado", "đã sao chép", "скопировано" },
            { "failed", "falló", "thất bại", "не удалось" },
            { "exported to clipboard", "exportado al portapapeles", "đã xuất vào bộ nhớ tạm", "экспортировано в буфер обмена" },
            { "export failed", "falló la exportación", "xuất thất bại", "ошибка экспорта" },
            { "clipboard is empty", "el portapapeles está vacío", "bộ nhớ tạm trống", "буфер обмена пуст" },
            { "clipboard is not a config", "el portapapeles no es una configuración", "bộ nhớ tạm không phải cấu hình", "в буфере обмена нет конфига" },
            { "no known keys found", "no se encontraron claves conocidas", "không tìm thấy khóa nào", "известных ключей не найдено" },
            { "imported {0} values", "importados {0} valores", "đã nhập {0} giá trị", "импортировано значений: {0}" },
            { " - back {0}", " - atrás {0}", " - lùi {0}", " - назад {0}" },
            { "expand", "ampliar", "mở rộng", "развернуть" },
            { "terminal", "terminal", "terminal", "терминал" },
            { "done", "listo", "xong", "готово" },
            { "skip", "omitir", "bỏ qua", "пропустить" },
            { "buffer on", "búfer activo", "bộ đệm bật", "буфер вкл" },
            { "buffer off", "búfer inactivo", "bộ đệm tắt", "буфер выкл" },
            { "ok", "ok", "ok", "ок" },
            { "update", "actualizar", "cập nhật", "обновить" },
            { "dismiss", "descartar", "bỏ qua", "закрыть" },
            { "checking for updates...", "buscando actualizaciones...", "đang kiểm tra cập nhật...", "проверка обновлений..." },
            { "up to date (v{0})", "actualizado (v{0})", "đã mới nhất (v{0})", "последняя версия (v{0})" },
            { "update check failed", "no se pudo comprobar", "kiểm tra thất bại", "не удалось проверить" },
            { "v{0} is not ready yet", "v{0} aún no está lista", "v{0} chưa sẵn sàng", "v{0} ещё не готова" },
            { "update available", "actualización disponible", "có bản cập nhật", "доступно обновление" },
            { "v{0} installed, latest is v{1}", "instalada v{0}, la última es v{1}", "đang cài v{0}, mới nhất là v{1}", "установлена v{0}, последняя v{1}" },
            { "update failed", "la actualización falló", "cập nhật thất bại", "ошибка обновления" },
            { "updating afterflow", "actualizando afterflow", "đang cập nhật afterflow", "обновление afterflow" },
            { "do not close the game", "no cierres el juego", "đừng đóng trò chơi", "не закрывайте игру" },
            { "restarting in", "reiniciando en", "khởi động lại sau", "перезапуск через" },
            { "restarting", "reiniciando", "đang khởi động lại", "перезапуск" },
            { "update installed", "actualización instalada", "đã cài bản cập nhật", "обновление установлено" },
            { "close and reopen the game to finish", "cierra y abre el juego para terminar", "đóng và mở lại trò chơi để hoàn tất", "закройте и снова откройте игру" },
            { "the game will reopen", "el juego se reabrirá", "trò chơi sẽ mở lại", "игра перезапустится" },
            // stage page
            { "tight", "ajustado", "chặt", "узкий" },
            { "quick", "rápido", "nhanh", "быстрый" },
            { "steady", "firme", "ổn định", "ровный" },
            { "flow", "flujo", "dòng chảy", "поток" },
            { "deep", "profundo", "sâu", "глубокий" },
            { "wide", "amplio", "rộng", "широкий" },
            { "max", "máximo", "tối đa", "макс" },
            { "raw", "bruto", "thô", "сырой" },
            { "all modes", "todos los modos", "mọi chế độ", "все режимы" },
            { "wave", "onda", "sóng", "волна" },
            { "tap a stage above to apply it", "toca una etapa arriba para aplicarla", "chạm một giai đoạn ở trên để áp dụng", "нажмите ступень выше, чтобы применить" },
            { "raw input, nothing is buffered", "entrada directa, nada se almacena", "input thô, không có gì được đệm", "прямой ввод, ничего не буферизуется" },
            { "+ custom", "+ personalizada", "+ tùy chỉnh", "+ своя" },
            { "remove", "quitar", "xóa", "удалить" },
            { "key unbound", "tecla sin asignar", "chưa gán phím", "клавиша не назначена" },
            { "key {0}", "tecla {0}", "phím {0}", "клавиша {0}" },
            { "unbound", "sin asignar", "chưa gán", "не назначена" },
            { "waiting for key press...  esc cancels, backspace clears", "esperando una tecla...  esc cancela, retroceso borra", "đang chờ phím...  esc hủy, backspace xóa", "ожидание нажатия...  esc отменяет, backspace очищает" },
            { "tap + custom to make an editable copy of this stage", "toca + personalizada para crear una copia editable de esta etapa", "chạm + tùy chỉnh để tạo bản sửa được của giai đoạn này", "нажмите + своя, чтобы создать редактируемую копию ступени" },
            { "custom stage limit reached", "se alcanzó el límite de etapas personalizadas", "đã đạt giới hạn giai đoạn tùy chỉnh", "достигнут предел своих ступеней" },
            { "custom", "personalizada", "tùy chỉnh", "своя" },
            { "stage: {0}", "etapa: {0}", "giai đoạn: {0}", "ступень: {0}" },
            { "{0} {1} all  /  {2} {3} wave", "{0} {1} todos  /  {2} {3} onda", "{0} {1} mọi chế độ  /  {2} {3} sóng", "{0} {1} на всё  /  {2} {3} на волну" },
            // modes page
            { "ticks per mode", "ticks por modo", "tick mỗi chế độ", "тиков на режим" },
            { "warning: over {0} ticks may lag or work worse than {1}", "aviso: mas de {0} ticks puede ir lento o funcionar peor que {1}", "cảnh báo: hơn {0} tick có thể giật hoặc tệ hơn {1}", "внимание: больше {0} тиков может тормозить или работать хуже, чем {1}" },
            { "tune each delay with -5 / -1 / +1 / +5, up to {0} ticks", "ajusta cada retardo con -5 / -1 / +1 / +5, hasta {0} ticks", "chỉnh mỗi độ trễ bằng -5 / -1 / +1 / +5, tối đa {0} tick", "настраивай задержку клавишами -5 / -1 / +1 / +5, до {0} тиков" },
            { "top row -5 / +5, bottom row - / +, tap the tile to reset to the stage value", "fila superior -5 / +5, inferior - / +, toca el bloque para volver al valor de la etapa", "hàng trên -5 / +5, hàng dưới - / +, chạm ô để về giá trị của giai đoạn", "верхний ряд -5 / +5, нижний ряд - / +, нажмите плитку, чтобы вернуться к значению ступени" },
            { "yellow orb", "orbe amarillo", "quả cầu vàng", "жёлтая сфера" },
            { "pink orb", "orbe rosa", "quả cầu hồng", "розовая сфера" },
            { "red orb", "orbe rojo", "quả cầu đỏ", "красная сфера" },
            { "blue orb", "orbe azul", "quả cầu xanh dương", "синяя сфера" },
            { "green orb", "orbe verde", "quả cầu xanh lá", "зелёная сфера" },
            { "dash orb", "orbe dash", "quả cầu dash", "даш-сфера" },
            { "gravity dash orb", "orbe dash de gravedad", "quả cầu dash trọng lực", "гравитационная даш-сфера" },
            { "spider orb", "orbe araña", "quả cầu nhện", "сфера паука" },
            { "teleport orb", "orbe de teletransporte", "quả cầu dịch chuyển", "телепорт-сфера" },
            { "drop orb", "orbe de caída", "quả cầu rơi", "сфера падения" },
            { "top row -5 / +5, bottom row - / +, tap the orb to toggle it", "fila superior -5 / +5, inferior - / +, toca el orbe para activarlo", "hàng trên -5 / +5, hàng dưới - / +, chạm quả cầu để bật/tắt", "верхний ряд -5 / +5, нижний ряд - / +, нажмите сферу, чтобы переключить" },
            { "0t", "0t", "0t", "0t" },
            { "all 0t", "todo 0t", "tất cả 0t", "всё 0t" },
            { "reset", "restablecer", "đặt lại", "сброс" },
            { "cube", "cubo", "khối", "куб" },
            { "ship", "nave", "tàu", "корабль" },
            { "ball", "bola", "bóng", "шар" },
            { "ufo", "ovni", "đĩa bay", "нло" },
            { "robot", "robot", "robot", "робот" },
            { "spider", "araña", "nhện", "паук" },
            { "swing", "balanceo", "đung đưa", "маятник" },
            // log page
            { "activity log", "registro de actividad", "nhật ký hoạt động", "журнал событий" },
            { "0 events", "0 eventos", "0 sự kiện", "0 событий" },
            { "/ 0 events", "/ 0 eventos", "/ 0 sự kiện", "/ 0 событий" },
            { "drag or scroll to move - tap the list to jump back to latest", "arrastra o desplaza para mover - toca la lista para volver a lo último", "kéo hoặc cuộn để di chuyển - chạm danh sách để về mới nhất", "перетаскивайте или прокручивайте - нажмите список, чтобы вернуться к последним" },
            { "no activity yet / inputs will appear here", "aún no hay actividad / los inputs aparecerán aquí", "chưa có hoạt động / input sẽ hiện ở đây", "пока пусто / ввод появится здесь" },
            { "starting mode: {}", "modo inicial: {}", "chế độ bắt đầu: {}", "стартовый режим: {}" },
            { "{} cycles anywhere: 2/2 -> 4/4 -> 8/8 -> 16/8 -> 24/12 -> 32/16 -> 40/20 -> off", "{} cambia en cualquier lugar: 2/2 -> 4/4 -> 8/8 -> 16/8 -> 24/12 -> 32/16 -> 40/20 -> off", "{} đổi ở mọi nơi: 2/2 -> 4/4 -> 8/8 -> 16/8 -> 24/12 -> 32/16 -> 40/20 -> tắt", "{} переключает везде: 2/2 -> 4/4 -> 8/8 -> 16/8 -> 24/12 -> 32/16 -> 40/20 -> выкл" },
            { "tap the afterflow logo to open the control deck", "toca el logo de afterflow para abrir el panel de control", "chạm logo afterflow để mở bảng điều khiển", "нажмите на логотип afterflow, чтобы открыть панель управления" },
            { "{} opens the control deck", "{} abre el panel de control", "{} mở bảng điều khiển", "{} открывает панель управления" },
            { "host os: {} ({})", "sistema: {} ({})", "hệ điều hành: {} ({})", "система: {} ({})" },
            { "version check: up to date (v{})", "comprobación de versión: al día (v{})", "kiểm tra phiên bản: mới nhất (v{})", "проверка обновлений: актуальная версия (v{})" },
            { "version check: version.txt is empty", "comprobación de versión: version.txt está vacío", "kiểm tra phiên bản: version.txt trống", "проверка обновлений: файл version.txt пуст" },
            { "version check: v{} is in version.txt but the tag is not pushed yet, not showing an update", "comprobación de versión: v{} está en version.txt pero la etiqueta aún no se ha subido, no se muestra una actualización", "kiểm tra phiên bản: v{} có trong version.txt nhưng thẻ chưa được đẩy, không hiện cập nhật", "проверка обновлений: в version.txt стоит v{}, но тег ещё не отправлен, обновление не показывается" },
            { "version check failed (http {}), installed v{}", "la comprobación de versión falló (http {}), instalada v{}", "kiểm tra phiên bản thất bại (http {}), đang cài v{}", "проверка обновлений не удалась (http {}), установлена v{}" },
            { "version check failed: empty response", "la comprobación de versión falló: respuesta vacía", "kiểm tra phiên bản thất bại: phản hồi trống", "проверка обновлений не удалась: пустой ответ" },
            { "downloading update from {} (target v{})", "descargando actualización desde {} (objetivo v{})", "đang tải cập nhật từ {} (mục tiêu v{})", "скачивание обновления с {} (цель v{})" },
            { "out of date: v{} installed, latest is {}", "desactualizado: instalada v{}, la última es {}", "đã cũ: đang cài v{}, mới nhất là {}", "устаревшая версия: установлена v{}, последняя {}" },
            { "update at {}", "actualización en {}", "cập nhật tại {}", "обновление: {}" },
            { "terminal failed to open", "no se pudo abrir la terminal", "không mở được terminal", "не удалось открыть терминал" },
            { "terminal failed to open: {}", "no se pudo abrir la terminal: {}", "không mở được terminal: {}", "не удалось открыть терминал: {}" },
            { "waiting for key press...", "esperando una tecla...", "đang chờ phím...", "ожидание нажатия клавиши..." },
            { "key capture cancelled", "captura de tecla cancelada", "đã huỷ ghi phím", "запись клавиши отменена" },
            { "{} key cleared", "tecla de {} borrada", "đã xoá phím {}", "клавиша {} очищена" },
            { "{} is already used by {}", "{} ya lo usa {}", "{} đã được dùng bởi {}", "{} уже занята в {}" },
            { "stage set -> {}", "etapa fijada -> {}", "đã đặt giai đoạn -> {}", "ступень задана -> {}" },
            { "stage off (100% raw input)", "etapa desactivada (100% entrada directa)", "đã tắt giai đoạn (100% đầu vào gốc)", "ступень выключена (100% сырой ввод)" },
            { "stage {0}: {1} ticks all | {2} ticks wave ({3}f all | {4}f wave @ 60fps)", "etapa {0}: {1} ticks todos | {2} ticks onda ({3}f todos | {4}f onda @ 60fps)", "giai đoạn {0}: {1} tick tất cả | {2} tick sóng ({3}f tất cả | {4}f sóng @ 60fps)", "ступень {0}: {1} тиков на всё | {2} тиков на волну ({3}f на всё | {4}f на волну @ 60fps)" },
            { "off (raw input)", "desactivado (entrada directa)", "tắt (đầu vào gốc)", "выкл (сырой ввод)" },
            { "{} cycle -> {}", "ciclo de {} -> {}", "chu kỳ {} -> {}", "{} цикл -> {}" },
            { "buffer ready | {} | {} cycles", "búfer listo | {} | {} ciclos", "bộ đệm sẵn sàng | {} | {} chu kỳ", "буфер готов | {} | {} циклов" },
            // credits
            { "afterflow - who put it together", "afterflow - quién lo hizo", "afterflow - ai đã tạo nên", "afterflow — кто это сделал" },
            { "creator of afterflow + original ui", "creador de afterflow + interfaz original", "người tạo ra afterflow + giao diện gốc", "автор afterflow и оригинального интерфейса" },
            { "the liquid glass style - port of the community fork", "el estilo de vidrio líquido - port de un fork de la comunidad", "kiểu kính lỏng - bản port từ fork cộng đồng", "стиль жидкого стекла — порт форка сообщества" },
            { "baller.w21 - mobile support and a ton of stuff", "baller.w21 - soporte móvil y muchísimas cosas más", "baller.w21 - hỗ trợ di động và rất nhiều thứ", "baller.w21 — поддержка мобильных и очень много всего" },
            { "tick", "tick", "tick", "тик" },
            { "ticks", "ticks", "tick", "тиков" },
            { "ticks-few", "tick", "tick", "тика" },
            { "events-few", "eventos", "sự kiện", "события" },
            { "raw input / stage disabled", "entrada directa / etapa apagada", "input thô / giai đoạn tắt", "прямой ввод / ступень выкл" },
            { "event", "evento", "sự kiện", "событие" },
            { "events", "eventos", "sự kiện", "событий" },
            { "console", "consola", "console", "консоль" },
            { "path", "ruta", "đường dẫn", "путь" },
            { "unknown", "desconocida", "không rõ", "неизвестно" },
            { "go", "ir", "đi", "далее" },
            { "next", "siguiente", "tiếp", "далее" },
            { "cycle stages", "cambiar etapas", "luân phiên giai đoạn", "смена ступеней" },
            { "control panel", "panel de control", "bảng điều khiển", "панель управления" },
            { "nyxx6_1 - a ton of ideas", "nyxx6_1 - muchísimas ideas", "nyxx6_1 - rất nhiều ý tưởng", "nyxx6_1 — очень много идей" },
            // tutorial (full sentences: the card re-wraps them per language)
            { "welcome to afterflow", "bienvenido a afterflow", "chào mừng đến afterflow", "добро пожаловать в afterflow" },
            { "afterflow fixes your early clicks so they land accurately. this quick tour shows what each tab does, and you can skip it right now.", "afterflow corrige tus clics anticipados para que caigan con precisión. este tour rápido muestra qué hace cada pestaña, y puedes omitirlo ahora mismo.", "afterflow sửa những cú nhấn sớm của bạn để chúng rơi đúng lúc. chuyến tham quan nhanh này cho biết mỗi tab làm gì, và bạn có thể bỏ qua ngay bây giờ.", "afterflow исправляет ранние нажатия, чтобы они срабатывали точно. этот короткий тур покажет, что делает каждая вкладка, и его можно пропустить прямо сейчас." },
            { "the panel", "el panel", "bảng điều khiển", "панель" },
            { "the game pauses while this panel is open.", "el juego se pausa mientras este panel está abierto.", "trò chơi sẽ tạm dừng khi bảng này đang mở.", "игра ставится на паузу, пока эта панель открыта." },
            { "close it any time with the x in the top right.", "ciérralo cuando quieras con la x de arriba a la derecha.", "đóng lại bất cứ lúc nào bằng chữ x ở góc trên bên phải.", "закрывайте её в любой момент крестиком в правом верхнем углу." },
            { "close it with the x or {0}.", "ciérralo con la x o con {0}.", "đóng bằng chữ x hoặc {0}.", "закройте крестиком или клавишей {0}." },
            { "the text up top shows whether the buffer is on.", "el texto de arriba muestra si el búfer está activo.", "dòng chữ phía trên cho biết bộ đệm đang bật hay tắt.", "текст сверху показывает, включён ли буфер." },
            { "tap the afterflow logo any time to replay this tour.", "toca el logo de afterflow cuando quieras para repetir este tour.", "chạm logo afterflow bất cứ lúc nào để xem lại tour này.", "нажмите на логотип afterflow в любое время, чтобы повторить тур." },
            { "log tab", "pestaña de registro", "tab nhật ký", "вкладка журнала" },
            { "a live feed of what afterflow is doing: stage changes, predictions and update checks.", "un feed en vivo de lo que hace afterflow: cambios de etapa, predicciones y comprobaciones de actualización.", "luồng trực tiếp về những gì afterflow đang làm: đổi giai đoạn, dự đoán và kiểm tra cập nhật.", "живая лента того, что делает afterflow: смена ступеней, предсказания и проверки обновлений." },
            { "copy puts the whole log on your clipboard.", "copiar pone todo el registro en tu portapapeles.", "sao chép đưa toàn bộ nhật ký vào bộ nhớ tạm.", "копия отправляет весь журнал в буфер обмена." },
            { "terminal opens the log in its own window.", "terminal abre el registro en su propia ventana.", "terminal mở nhật ký trong cửa sổ riêng.", "терминал открывает журнал в отдельном окне." },
            { "stage tab", "pestaña de etapas", "tab giai đoạn", "вкладка ступеней" },
            { "a stage is how far afterflow may delay a click to fix it.", "una etapa es cuánto puede retrasar afterflow un clic para corregirlo.", "giai đoạn là mức afterflow có thể trì hoãn một cú nhấn để sửa nó.", "ступень — это насколько afterflow может задержать нажатие, чтобы исправить его." },
            { "the numbers are ticks: 4 ticks is one frame at 60 fps.", "los números son ticks: 4 ticks es un fotograma a 60 fps.", "các con số là tick: 4 tick là một khung hình ở 60 fps.", "числа — это тики: 4 тика — это один кадр при 60 fps." },
            { "a higher stage can correct earlier clicks.", "una etapa más alta puede corregir clics más tempranos.", "giai đoạn cao hơn có thể sửa những cú nhấn sớm hơn.", "более высокая ступень исправляет более ранние нажатия." },
            { "tap a stage to switch to it.", "toca una etapa para cambiar a ella.", "chạm một giai đoạn để chuyển sang.", "нажмите на ступень, чтобы выбрать её." },
            { "tap a stage to switch, or press {0} to cycle.", "toca una etapa para cambiar, o pulsa {0} para rotar.", "chạm để chuyển giai đoạn, hoặc nhấn {0} để luân phiên.", "нажмите на ступень или используйте {0} для переключения." },
            { "the last stage is off, so your clicks are left untouched.", "la última etapa está apagada, así que tus clics quedan intactos.", "giai đoạn cuối là tắt, nên cú nhấn của bạn được giữ nguyên.", "последняя ступень выключена, ваши нажатия остаются как есть." },
            { "custom stages", "etapas personalizadas", "giai đoạn tùy chỉnh", "свои ступени" },
            { "tap + custom to copy the selected stage (up to 4).", "toca + personalizada para copiar la etapa seleccionada (hasta 4).", "chạm + tùy chỉnh để sao chép giai đoạn đang chọn (tối đa 4).", "нажмите + своя, чтобы скопировать выбранную ступень (до 4)." },
            { "then drag the slider, tap the number and type, or use -5 / -1 / +1 / +5 to set the delay for all and wave.", "luego arrastra el control, toca el número y escribe, o usa -5 / -1 / +1 / +5 para ajustar el retardo de todos y onda.", "sau đó kéo thanh trượt, chạm vào số và gõ, hoặc dùng -5 / -1 / +1 / +5 để đặt độ trễ cho mọi chế độ và sóng.", "затем тяните ползунок, нажмите на число и введите, или используйте -5 / -1 / +1 / +5 для задержки всех режимов и волны." },
            { "remove deletes the selected custom stage.", "quitar borra la etapa personalizada seleccionada.", "xóa sẽ xóa giai đoạn tùy chỉnh đang chọn.", "удалить убирает выбранную свою ступень." },
            { "going over 120 ticks may lag or work worse.", "pasar de 120 ticks puede ir lento o funcionar peor.", "vượt quá 120 tick có thể gây lag hoặc hoạt động kém hơn.", "свыше 120 тиков возможны лаги или худшая работа." },
            { "settings tab", "pestaña de ajustes", "tab cài đặt", "вкладка настроек" },
            { "pick a theme to change the panel colors.", "elige un tema para cambiar los colores del panel.", "chọn chủ đề để đổi màu của bảng.", "выберите тему, чтобы изменить цвета панели." },
            { "pick your style", "elige tu estilo", "chọn phong cách của bạn", "выбери свой стиль" },
            { "classic is solid, glass is clear, frosted is milky. tap one to try it right now.", "clásico es sólido, cristal es transparente, esmerilado es lechoso. toca uno para probarlo ahora.", "cổ điển là đặc, kính là trong, kính mờ là sữa. chạm vào một cái để thử ngay.", "классика — плотная, стекло — прозрачное, матовое — молочное. нажми на вариант, чтобы попробовать сейчас." },
            { "you can change it later in settings.", "puedes cambiarlo luego en ajustes.", "bạn có thể thay đổi sau trong cài đặt.", "можно изменить позже в настройках." },
            { "credits (top right) shows who helped make this.", "créditos (arriba a la derecha) muestra quién ayudó a crear esto.", "giới thiệu (góc trên bên phải) cho biết ai đã tạo nên phần mềm này.", "авторы (в правом верхнем углу) показывают, кто это делал." },
            { "export copies your tuning as json, import loads it back.", "exportar copia tu ajuste como json, importar lo carga.", "xuất sẽ sao chép cấu hình của bạn dưới dạng json, nhập sẽ tải lại.", "экспорт сохраняет вашу настройку в json, импорт загружает её обратно." },
            { "you're all set", "ya está todo", "bạn đã sẵn sàng", "всё готово" },
            { "that's everything.", "eso es todo.", "đó là tất cả.", "это всё." },
            { "tap the afterflow logo any time to see this tour again.", "toca el logo de afterflow cuando quieras para ver este tour otra vez.", "chạm logo afterflow bất cứ lúc nào để xem lại tour này.", "нажмите на логотип afterflow в любое время, чтобы снова увидеть тур." },
        };
        for (auto const& entry : TABLE) {
            if (english == entry.en) {
                return &entry;
            }
        }
        return nullptr;
    }

    int uiLanguage() {
        std::string const value = Mod::get()->getSettingValue<std::string>("ui-language");
        if (value == "spanish") return LANG_ES;
        if (value == "vietnamese") return LANG_VI;
        if (value == "russian") return LANG_RU;
        return LANG_EN;
    }

    char const* uiLanguageName(int language) {
        switch (language) {
            case LANG_ES: return "spanish";
            case LANG_VI: return "vietnamese";
            case LANG_RU: return "russian";
            default: return "english";
        }
    }

    // the panel fonts are generated from the translation table and the binary carries the matching
    // id table, so a package whose fonts are older than its binary would look every translated
    // character up and find nothing - the two are checked once, see panelFontCarriesGeneratedGlyphs
    bool panelFontCarriesGeneratedGlyphs();

    std::string tr(std::string const& english) {
        int const language = uiLanguage();
        if (language == LANG_EN || !panelFontCarriesGeneratedGlyphs()) {
            return english;
        }
        auto const* entry = translationFor(english);
        if (!entry) {
            return english;
        }
        switch (language) {
            case LANG_ES: return entry->es;
            case LANG_VI: return entry->vi;
            case LANG_RU: return entry->ru;
            default: return english;
        }
    }

    // fmt validates a format string at compile time, which a translated (runtime) string
    // cannot satisfy, so translated format strings go through vformat with named arguments
    template <class... Args>
    std::string trFormat(std::string const& format, Args&... args) {
        return fmt::vformat(format, fmt::make_format_args(args...));
    }

    // russian counts need three word forms chosen by the number, everything else only has
    // singular and plural (vietnamese does not inflect at all, so one and many are equal)
    std::string countNoun(int count, char const* one, char const* few, char const* many) {
        if (uiLanguage() == LANG_RU) {
            int const lastDigit = std::abs(count) % 10;
            int const lastTwo = std::abs(count) % 100;
            if (lastDigit == 1 && lastTwo != 11) {
                return tr(one);
            }
            if (lastDigit >= 2 && lastDigit <= 4 && (lastTwo < 12 || lastTwo > 14)) {
                return tr(few);
            }
            return tr(many);
        }
        return count == 1 ? tr(one) : tr(many);
    }

    std::string tickUnit(int count) {
        return countNoun(count, "tick", "ticks-few", "ticks");
    }

    std::string eventUnit(int count) {
        return countNoun(count, "event", "events-few", "events");
    }

    // our panel fonts and cocos' bigFont only carry ascii glyphs, so any text with accents,
    // every language but english draws through the remap above, because only english can be
    // sure its text is inside the range the engine reaches directly
    bool uiFontNeedsFallback() {
        return uiLanguage() != LANG_EN && panelFontCarriesGeneratedGlyphs();
    }

    // cocos only looks a bitmap font glyph up for ids inside its own key range, so the panel
    // fonts declare the glyphs the translations need that are outside it at free ids inside it -
    // and text has to be re-encoded through the same table before it reaches a label. the pairs
    // come from tools/gen-panel-glyphs.py and are sorted, so this is a binary search.
    unsigned int remapForWideFont(unsigned int codepoint) {
        auto const* begin = afterflow::WIDE_FONT_SLOTS;
        auto const* end = begin + sizeof(afterflow::WIDE_FONT_SLOTS) / sizeof(afterflow::WIDE_FONT_SLOTS[0]);
        auto const found = std::lower_bound(
            begin, end, codepoint,
            [](afterflow::WideFontSlot const& slot, unsigned int value) { return slot.codepoint < value; }
        );
        if (found == end || found->codepoint != codepoint) {
            return codepoint;
        }
        return static_cast<unsigned int>(static_cast<long long>(codepoint) + found->offset);
    }

    void appendCodepointAsUtf8(std::string& out, unsigned int codepoint) {
        if (codepoint < 0x80) {
            out += static_cast<char>(codepoint);
            return;
        }
        static unsigned char const LEAD[5] = { 0, 0, 0xC0, 0xE0, 0xF0 };
        int const width = codepoint < 0x800 ? 2 : (codepoint < 0x10000 ? 3 : 4);
        out += static_cast<char>(LEAD[width] | (codepoint >> (6 * (width - 1))));
        for (int extra = width - 2; extra >= 0; --extra) {
            out += static_cast<char>(0x80 | ((codepoint >> (6 * extra)) & 0x3Fu));
        }
    }

    // byte width of the well formed sequence that starts at index, 0 when the byte cannot
    // start one - a lone continuation byte, an over long lead, or a sequence cut short
    size_t wellFormedSequenceWidth(std::string const& text, size_t index) {
        unsigned char const lead = static_cast<unsigned char>(text[index]);
        size_t width = 0;
        if (lead < 0x80) {
            width = 1;
        } else if (lead >= 0xC2 && lead <= 0xDF) {
            width = 2;
        } else if (lead >= 0xE0 && lead <= 0xEF) {
            width = 3;
        } else if (lead >= 0xF0 && lead <= 0xF4) {
            width = 4;
        }
        if (width == 0 || index + width > text.size()) {
            return 0;
        }
        for (size_t extra = 1; extra < width; ++extra) {
            unsigned char const continuation = static_cast<unsigned char>(text[index + extra]);
            if ((continuation & 0xC0u) != 0x80u) {
                return 0;
            }
        }
        return width;
    }

    // the last step before any text reaches a panel label: english hands it back untouched
    std::string uiText(std::string const& text) {
        if (!uiFontNeedsFallback()) {
            return text;
        }
        std::string out;
        out.reserve(text.size());
        size_t index = 0;
        while (index < text.size()) {
            unsigned char const lead = static_cast<unsigned char>(text[index]);
            size_t const width = wellFormedSequenceWidth(text, index);
            // a byte that does not begin an encoded character is copied through as it is:
            // remapping it would put some other letter on screen instead of the one we got
            if (width <= 1) {
                out += text[index];
                ++index;
                continue;
            }
            unsigned int codepoint = width == 2 ? (lead & 0x1Fu) : (width == 3 ? (lead & 0x0Fu) : (lead & 0x07u));
            for (size_t extra = 1; extra < width; ++extra) {
                codepoint = (codepoint << 6) | (static_cast<unsigned char>(text[index + extra]) & 0x3Fu);
            }
            appendCodepointAsUtf8(out, remapForWideFont(codepoint));
            index += width;
        }
        return out;
    }

    std::filesystem::path macTerminalCommandPath() {
        return macRuntimeDir() / "afterflow-terminal.command";
    }

    std::filesystem::path macTerminalPidPath() {
        return macRuntimeDir() / "terminal.pid";
    }

    std::filesystem::path macTerminalClosePath() {
        return macRuntimeDir() / "close";
    }

    std::filesystem::path terminalEnabledFlagPath() {
        return wineRuntimeDir() / "terminal-enabled";
    }

    void writeTerminalFlags() {
        if (hostOS() != HostOS::Linux) {
            return;
        }
        ensureWineRuntimeDir();
        std::ofstream terminalEnabledFile(terminalEnabledFlagPath(), std::ios::trunc);
        if (terminalEnabledFile) {
            terminalEnabledFile << (isTerminalEnabled() ? "1\n" : "0\n");
        }
    }

    std::filesystem::path terminalLogPath() {
        if (hostOS() == HostOS::Linux) {
            return wineRuntimeDir() / "terminal.log";
        }
        if (hostOS() == HostOS::Mac) {
            return macRuntimeDir() / "terminal.log";
        }
        auto directory = tempDirectory();
#ifdef _WIN32
        auto fileName = g_windowsTerminalLogFileName;
#else
        std::string fileName = "afterflow-terminal.log";
#endif
        return directory.empty() ? std::filesystem::path(fileName) : directory / fileName;
    }

    std::filesystem::path windowsTerminalScriptPath() {
        auto directory = tempDirectory();
        return directory.empty() ? std::filesystem::path("afterflow-terminal.vbs") : directory / "afterflow-terminal.vbs";
    }

    std::filesystem::path windowsTerminalLegacyBatchPath() {
        auto directory = tempDirectory();
        return directory.empty() ? std::filesystem::path("afterflow-terminal.bat") : directory / "afterflow-terminal.bat";
    }

    std::filesystem::path windowsTerminalPowerShellPath() {
        auto directory = tempDirectory();
        return directory.empty() ? std::filesystem::path("afterflow-terminal.ps1") : directory / "afterflow-terminal.ps1";
    }

    std::filesystem::path windowsTerminalPidPath() {
        auto directory = tempDirectory();
        return directory.empty() ? std::filesystem::path("afterflow-terminal.pid") : directory / "afterflow-terminal.pid";
    }

    std::filesystem::path windowsTerminalClosePath() {
        auto directory = tempDirectory();
        return directory.empty() ? std::filesystem::path("afterflow-terminal.close") : directory / "afterflow-terminal.close";
    }

#ifdef _WIN32
    std::filesystem::path windowsTerminalErrorPath() {
        auto directory = tempDirectory();
        return directory.empty() ? std::filesystem::path("afterflow-terminal.error") : directory / "afterflow-terminal.error";
    }
#endif

    std::filesystem::path terminalScriptPath() {
        if (hostOS() == HostOS::Linux) {
            return wineRuntimeDir() / "terminal.sh";
        }
        if (hostOS() == HostOS::Mac) {
            return macTerminalCommandPath();
        }
        return windowsTerminalScriptPath();
    }

    std::filesystem::path cycleTriggerPath() {
        if (hostOS() == HostOS::Linux) {
            return wineRuntimeDir() / "cycle-stage";
        }
        if (hostOS() == HostOS::Mac) {
            return macRuntimeDir() / "cycle-stage";
        }
        auto directory = tempDirectory();
        return directory.empty() ? std::filesystem::path("afterflow-cycle-stage") : directory / "afterflow-cycle-stage";
    }

    void writeWineTerminalScript() {
        ensureWineRuntimeDir();
        std::ofstream outputFile(terminalScriptPath(), std::ios::trunc | std::ios::binary);
        if (!outputFile) {
            return;
        }
        outputFile << R"SH(#!/usr/bin/env bash
set -u
export PATH="/usr/local/bin:/usr/bin:/bin:${PATH:-}"
RUNDIR="/dev/shm/afterflow-$(id -un)"
if [ ! -d /dev/shm ] || [ ! -w /dev/shm ]; then
    RUNDIR="/tmp/afterflow-$(id -un)"
fi
mkdir -p "$RUNDIR" 2>/dev/null || true
chmod 700 "$RUNDIR" 2>/dev/null || true
LOG="$RUNDIR/terminal.log"
CLOSE="$RUNDIR/close"
PIDFILE="$RUNDIR/kitty.pid"
CYCLE="$RUNDIR/cycle-stage"
CYCLE_HELPER="$RUNDIR/cycle-helper.sh"
KITTY_CONF="$RUNDIR/kitty.conf"
CLASS="afterflow"

if [ "${1:-}" = "--inside" ]; then
    clear
    rm -f "$CLOSE"
    printf '\n\033[1;38;5;141mAfterflow\033[0m  predictive input buffer\n\n'
    stty -echo -icanon min 1 time 0 2>/dev/null || true
    tail -n 12 -F "$LOG" &
    TAIL_PID=$!
    cleanup() {
        kill "$TAIL_PID" 2>/dev/null || true
        wait "$TAIL_PID" 2>/dev/null || true
        rm -f "$CLOSE"
        stty echo icanon 2>/dev/null || true
    }
    trap 'exit 0' INT TERM HUP
    trap cleanup EXIT
    while true; do
        if [ -e "$CLOSE" ]; then
            rm -f "$CLOSE"
            exit 0
        fi
        if ! IFS= read -rsn1 -t 0.25 ch; then
            continue
        fi
        if [ "$ch" = $'\e' ]; then
            seq="$ch"
            while IFS= read -rsn1 -t 0.15 c; do
                seq+="$c"
                case "$seq" in
                    $'\e[17~'|$'\e[17u'|$'\e[17;'*'~'|$'\e[17;'*'u')
                        printf 'cycle\n' > "$CYCLE"
                        break
                        ;;
                    $'\e[20~'|$'\e[20;'*'~'|$'\e[20u'|$'\e[20;'*'u')
                        exit 0
                        ;;
                esac
                [ "${#seq}" -ge 16 ] && break
            done
        fi
    done
fi

cd "$HOME" 2>/dev/null || cd /tmp

printf '#!/bin/sh\nprintf "cycle\\n" > "%s"\n' "$CYCLE" > "$CYCLE_HELPER" 2>/dev/null || true
chmod 700 "$CYCLE_HELPER" 2>/dev/null || true
: > "$KITTY_CONF" 2>/dev/null || true
KITTY_USER_CONF="${KITTY_CONFIG_DIRECTORY:-$HOME/.config/kitty}/kitty.conf"
if [ -f "$KITTY_USER_CONF" ]; then
    printf 'include %s\n' "$KITTY_USER_CONF" >> "$KITTY_CONF" 2>/dev/null || true
fi
printf 'map f6 launch --type=background /bin/sh %s\n' "$CYCLE_HELPER" >> "$KITTY_CONF" 2>/dev/null || true

raise_window() {
    command -v hyprctl >/dev/null 2>&1 || return 0
    local ws
    if command -v jq >/dev/null 2>&1; then
        ws="$(hyprctl activeworkspace -j 2>/dev/null | jq -r '.id // empty' | head -n 1)"
    fi
    if [ -z "${ws:-}" ]; then
        ws="$(hyprctl activeworkspace -j 2>/dev/null | sed -n 's/.*"id": *\([0-9][0-9]*\).*/\1/p' | head -n 1)"
    fi
    [ -n "${ws:-}" ] || ws=1
    local cls
    for cls in afterflow afterflow-nocapture; do
        hyprctl dispatch "hl.dsp.window.move({ workspace = $ws, window = \"class:$cls\" })" >/dev/null 2>&1 || true
        hyprctl dispatch "hl.dsp.window.center({ window = \"class:$cls\" })" >/dev/null 2>&1 || true
        hyprctl dispatch "hl.dsp.window.bring_to_top({ window = \"class:$cls\" })" >/dev/null 2>&1 || true
        hyprctl dispatch "hl.dsp.window.alter_zorder({ mode = \"top\", window = \"class:$cls\" })" >/dev/null 2>&1 || true
        hyprctl dispatch "hl.dsp.focus({ window = \"class:$cls\" })" >/dev/null 2>&1 || true
    done
}

terminal_running() {
    if command -v hyprctl >/dev/null 2>&1; then
        if hyprctl clients -j 2>/dev/null | grep -q '"class": "afterflow'; then
            return 0
        fi
    fi
    if [ -r "$PIDFILE" ]; then
        local pid
        pid="$(cat "$PIDFILE" 2>/dev/null || true)"
        if [ -n "${pid:-}" ] && kill -0 "$pid" 2>/dev/null; then
            local args
            args="$(ps -p "$pid" -o args= 2>/dev/null || true)"
            case "$args" in
                *--class*afterflow*|*afterflow-terminal.sh*) return 0 ;;
            esac
        fi
        rm -f "$PIDFILE"
    fi
    return 1
}

if terminal_running; then
    if command -v jq >/dev/null 2>&1; then
        active_ws="$(hyprctl activeworkspace -j 2>/dev/null | jq -r '.id // empty' | head -n 1)"
        active_addr="$(hyprctl activewindow -j 2>/dev/null | jq -r '.address // empty' | head -n 1)"
        terminal_info="$(hyprctl clients -j 2>/dev/null | jq -r '.[] | select(.class == "afterflow" or .class == "afterflow-nocapture") | "\(.address) \(.workspace.id)"' | head -n 1)"
        terminal_addr="${terminal_info%% *}"
        terminal_ws="${terminal_info##* }"
        if [ -n "${terminal_addr:-}" ] && { [ "$terminal_addr" != "${active_addr:-}" ] || [ "$terminal_ws" != "${active_ws:-}" ]; }; then
            raise_window
            exit 0
        fi
    fi
    : > "$CLOSE"
    exit 0
fi

KITTY="$(command -v kitty || true)"
if [ -z "$KITTY" ]; then
    echo "kitty not found on path" >"$RUNDIR/kitty.log"
    exit 1
fi
nohup "$KITTY" --config "$KITTY_CONF" --title "Afterflow" --class "$CLASS" --instance-group afterflow \
    -o confirm_os_window_close=0 -o close_on_child_death=yes \
    -o initial_window_width=100c -o initial_window_height=30c -o remember_window_size=no \
    /bin/bash "$0" --inside >"$RUNDIR/kitty.log" 2>&1 &
KITTY_PID=$!
printf '%s\n' "$KITTY_PID" > "$PIDFILE"
sleep 0.4

if command -v hyprctl >/dev/null 2>&1; then
    ( sleep 0.4; raise_window; sleep 0.7; raise_window ) &
fi
)SH";
    }

    void writeMacTerminalScript() {
        ensureMacRuntimeDir();
        std::ofstream outputFile(macTerminalCommandPath(), std::ios::trunc | std::ios::binary);
        if (!outputFile) {
            return;
        }

        std::string script = R"SH(#!/usr/bin/env bash
set -u

export PATH="/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin:${PATH:-}"

RUNDIR="__AFTERFLOW_RUNDIR__"
LOG="$RUNDIR/terminal.log"
CLOSE="$RUNDIR/close"
PIDFILE="$RUNDIR/terminal.pid"
CYCLE="$RUNDIR/cycle-stage"

mkdir -p "$RUNDIR" 2>/dev/null || true
chmod 700 "$RUNDIR" 2>/dev/null || true
printf '%s\n' "$$" > "$PIDFILE"

clear
rm -f "$CLOSE"
printf '\033]0;Afterflow\007'
printf '\n\033[1;38;5;141mAfterflow\033[0m  predictive input buffer\n\n'

stty -echo -icanon min 1 time 0 2>/dev/null || true
tail -n 12 -F "$LOG" &
TAIL_PID=$!

cleanup() {
    kill "$TAIL_PID" 2>/dev/null || true
    wait "$TAIL_PID" 2>/dev/null || true
    rm -f "$CLOSE" "$PIDFILE"
    stty echo icanon 2>/dev/null || true
    osascript -e 'tell application "Terminal" to close (every window whose name is "Afterflow")' >/dev/null 2>&1 || true
}
trap 'exit 0' INT TERM HUP
trap cleanup EXIT

while true; do
    if [ -e "$CLOSE" ]; then
        rm -f "$CLOSE"
        exit 0
    fi
    if ! IFS= read -rsn1 -t 1 ch; then
        continue
    fi
    if [ "$ch" = $'\e' ]; then
        seq="$ch"
        while IFS= read -rsn1 -t 1 c; do
            seq+="$c"
            case "$seq" in
                $'\e[17~'|$'\e[17u'|$'\e[17;'*'~'|$'\e[17;'*'u')
                    printf 'cycle\n' > "$CYCLE"
                    break
                    ;;
                $'\e[20~'|$'\e[20;'*'~'|$'\e[20u'|$'\e[20;'*'u')
                    exit 0
                    ;;
            esac
            [ "${#seq}" -ge 16 ] && break
        done
    fi
done
)SH";

        std::string marker = "RUNDIR=\"__AFTERFLOW_RUNDIR__\"";
        auto replacement = "RUNDIR=" + shellQuote(macRuntimeDir().string());
        auto markerPosition = script.find(marker);
        if (markerPosition != std::string::npos) {
            script.replace(markerPosition, marker.size(), replacement);
        }
        outputFile << script;
        outputFile.close();

        std::error_code errorCode;
        std::filesystem::permissions(
            macTerminalCommandPath(),
            std::filesystem::perms::owner_all,
            std::filesystem::perm_options::replace,
            errorCode
        );
    }

    void writeWindowsTerminalPowerShell() {
        std::ofstream outputFile(windowsTerminalPowerShellPath(), std::ios::trunc | std::ios::binary);
        if (!outputFile) {
            return;
        }
        std::string script = R"PS($ErrorActionPreference = 'Stop'

$log = Join-Path $PSScriptRoot 'afterflow-terminal.log'
$trigger = Join-Path $PSScriptRoot 'afterflow-cycle-stage'
$pidFile = Join-Path $PSScriptRoot 'afterflow-terminal.pid'
$closeFile = Join-Path $PSScriptRoot 'afterflow-terminal.close'
$errorFile = Join-Path $PSScriptRoot 'afterflow-terminal.error'
$script:lastCycleAt = [DateTime]::MinValue
$script:closing = $false
$script:triggerPaths = @($trigger)
if ($env:TEMP) {
    $script:triggerPaths += (Join-Path $env:TEMP 'afterflow-cycle-stage')
}
$script:triggerPaths = @($script:triggerPaths | Select-Object -Unique)

Remove-Item -LiteralPath $closeFile -Force -ErrorAction SilentlyContinue
Remove-Item -LiteralPath $errorFile -Force -ErrorAction SilentlyContinue
Set-Content -LiteralPath $pidFile -Value $PID -Encoding ASCII -NoNewline

$timer = $null
$form = $null
try {
    Add-Type -AssemblyName System.Windows.Forms
    Add-Type -AssemblyName System.Drawing

    [System.Windows.Forms.Application]::EnableVisualStyles()

    $form = New-Object System.Windows.Forms.Form
    $form.Text = 'Afterflow'
    $form.StartPosition = [System.Windows.Forms.FormStartPosition]::CenterScreen
    $form.Size = New-Object System.Drawing.Size(1000, 700)
    $form.MinimumSize = New-Object System.Drawing.Size(480, 280)
    $form.BackColor = [System.Drawing.Color]::FromArgb(16, 17, 22)
    $form.ForeColor = [System.Drawing.Color]::FromArgb(230, 230, 235)
    $form.Font = New-Object System.Drawing.Font('Consolas', 11)
    $form.KeyPreview = $true
    $form.TopMost = $true
    $form.ShowInTaskbar = $true
    $form.WindowState = [System.Windows.Forms.FormWindowState]::Normal

    $text = New-Object System.Windows.Forms.RichTextBox
    $text.Dock = [System.Windows.Forms.DockStyle]::Fill
    $text.ReadOnly = $true
    $text.BorderStyle = [System.Windows.Forms.BorderStyle]::None
    $text.BackColor = [System.Drawing.Color]::FromArgb(16, 17, 22)
    $text.ForeColor = [System.Drawing.Color]::FromArgb(210, 235, 215)
    $text.Font = New-Object System.Drawing.Font('Consolas', 11)
    $text.WordWrap = $false
    $text.DetectUrls = $false
    $text.ScrollBars = [System.Windows.Forms.RichTextBoxScrollBars]::Vertical
    $text.TabStop = $true
    $form.Controls.Add($text)

    $text.Text = "Afterflow  predictive input buffer`r`n`r`n"

    $script:lastLength = 0
    $script:share = [System.IO.FileShare]::ReadWrite -bor [System.IO.FileShare]::Delete

    $keyHandler = {
        param($sender, $eventArgs)
        if ($eventArgs.KeyCode -eq [System.Windows.Forms.Keys]::F6) {
            $eventArgs.SuppressKeyPress = $true
            $eventArgs.Handled = $true
            $now = [DateTime]::UtcNow
            if (($now - $script:lastCycleAt).TotalMilliseconds -ge 120) {
                $script:lastCycleAt = $now
                foreach ($path in $script:triggerPaths) {
                    try {
                        [System.IO.File]::WriteAllText($path, 'cycle', [System.Text.Encoding]::ASCII)
                    }
                    catch {
                    }
                }
            }
        }
        elseif ($eventArgs.KeyCode -eq [System.Windows.Forms.Keys]::F9) {
            $eventArgs.SuppressKeyPress = $true
            $eventArgs.Handled = $true
            if (-not $script:closing) {
                $script:closing = $true
                $form.Close()
            }
        }
    }

    $previewKeyHandler = {
        param($sender, $eventArgs)
        if ($eventArgs.KeyCode -eq [System.Windows.Forms.Keys]::F6 -or $eventArgs.KeyCode -eq [System.Windows.Forms.Keys]::F9) {
            $eventArgs.IsInputKey = $true
        }
    }

    $form.Add_KeyDown($keyHandler)
    $form.Add_PreviewKeyDown($previewKeyHandler)
    $text.Add_KeyDown($keyHandler)
    $text.Add_PreviewKeyDown($previewKeyHandler)

    $timer = New-Object System.Windows.Forms.Timer
    $timer.Interval = 100
    $timer.Add_Tick({
        if (Test-Path -LiteralPath $closeFile) {
            Remove-Item -LiteralPath $closeFile -Force -ErrorAction SilentlyContinue
            $form.Close()
            return
        }

        if (-not (Test-Path -LiteralPath $log)) {
            return
        }

        $item = Get-Item -LiteralPath $log -ErrorAction SilentlyContinue
        if (-not $item) {
            return
        }
        if ($item.Length -lt $script:lastLength) {
            $script:lastLength = 0
        }
        if ($item.Length -eq $script:lastLength) {
            return
        }

        try {
            $stream = [System.IO.File]::Open($log, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, $script:share)
        }
        catch {
            return
        }
        try {
            [void]$stream.Seek($script:lastLength, [System.IO.SeekOrigin]::Begin)
            $count = [int][Math]::Min([int64]($item.Length - $script:lastLength), [int64]65536)
            if ($count -le 0) {
                return
            }
            $buffer = New-Object byte[] $count
            $read = $stream.Read($buffer, 0, $count)
            if ($read -le 0) {
                return
            }
            $script:lastLength += $read
            $chunk = [System.Text.Encoding]::UTF8.GetString($buffer, 0, $read)
            if ($chunk.Length -gt 0) {
                $text.AppendText($chunk)
                $text.SelectionStart = $text.TextLength
                $text.ScrollToCaret()
            }
        }
        catch {
            return
        }
        finally {
            $stream.Dispose()
        }
    })
    $timer.Start()

    $form.Add_Shown({
        [void]$form.Activate()
        $form.BringToFront()
        [void]$text.Focus()
    })

    [System.Windows.Forms.Application]::Run($form)
}
catch {
    $_ | Out-String | Set-Content -LiteralPath $errorFile -Encoding UTF8 -ErrorAction SilentlyContinue
}
finally {
    if ($timer) {
        $timer.Stop()
    }
    Remove-Item -LiteralPath $pidFile -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $closeFile -Force -ErrorAction SilentlyContinue
}
)PS";

#ifdef _WIN32
        auto logName = "'" + g_windowsTerminalLogFileName + "'";
        auto logPosition = script.find("'afterflow-terminal.log'");
        if (logPosition != std::string::npos) {
            script.replace(logPosition, std::string("'afterflow-terminal.log'").size(), logName);
        }
#endif
        outputFile << script;
    }

    void writeWindowsTerminalScript() {
        writeWindowsTerminalPowerShell();

        std::error_code legacyErrorCode;
        std::filesystem::remove(windowsTerminalLegacyBatchPath(), legacyErrorCode);

        std::ofstream outputFile(windowsTerminalScriptPath(), std::ios::trunc | std::ios::binary);
        if (!outputFile) {
            return;
        }

        outputFile << "Set fso = CreateObject(\"Scripting.FileSystemObject\")\r\n"
                      "scriptDir = fso.GetParentFolderName(WScript.ScriptFullName)\r\n"
                      "ps = fso.BuildPath(fso.GetSpecialFolder(1).Path, \"WindowsPowerShell\\v1.0\\powershell.exe\")\r\n"
                      "q = Chr(34)\r\n"
                      "command = q & ps & q & \" -NoLogo -NoProfile -STA -ExecutionPolicy Bypass -File \" & q & scriptDir & \"\\afterflow-terminal.ps1\" & q\r\n"
                      "CreateObject(\"WScript.Shell\").Run command, 0, False\r\n";
    }

    void writeTerminalScript() {
        if (hostOS() == HostOS::Linux) {
            writeWineTerminalScript();
        }
        else if (hostOS() == HostOS::Mac) {
            writeMacTerminalScript();
        }
        else {
            writeWindowsTerminalScript();
        }
    }

#ifdef _WIN32
    void closeTerminalLog() {
        if (g_terminalLogHandle != INVALID_HANDLE_VALUE) {
            CloseHandle(g_terminalLogHandle);
            g_terminalLogHandle = INVALID_HANDLE_VALUE;
        }
    }
#endif

    void removeLegacyTerminalLogs() {
        if (isMobileHost()) {
            return;
        }
        if (hostOS() == HostOS::Mac) {
            return;
        }
        if (hostOS() == HostOS::Windows) {
            auto directory = tempDirectory();
            if (!directory.empty()) {
                std::error_code errorCode;
                std::filesystem::remove(directory / "afterflow-terminal.log", errorCode);
            }
            return;
        }
        auto legacyRuntimeDirectory = std::filesystem::path("Z:\\tmp") / ("afterflow-" + wineUser());
        if (wineRuntimeDir() == legacyRuntimeDirectory) {
            return;
        }
        for (auto const* fileName : { "terminal.log", "watch.log", "kitty.log" }) {
            std::error_code errorCode;
            std::filesystem::remove(legacyRuntimeDirectory / fileName, errorCode);
        }
    }

#ifdef _WIN32
    void resetWindowsTerminalState() {
        std::error_code errorCode;
        std::filesystem::remove(windowsTerminalPidPath(), errorCode);
        std::filesystem::remove(windowsTerminalClosePath(), errorCode);
        std::filesystem::remove(windowsTerminalErrorPath(), errorCode);
    }
#endif

    void resetTerminalLog() {
        if (isMobileHost()) {
            return;
        }
        writeTerminalFlags();
        if (hostOS() == HostOS::Linux) {
            ensureWineRuntimeDir();
            auto logPath = terminalLogPath();
            std::ofstream outputFile(logPath, std::ios::trunc);
            outputFile.close();
            std::error_code errorCode;
            std::filesystem::permissions(
                logPath,
                std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                std::filesystem::perm_options::replace,
                errorCode
            );
        }
        else if (hostOS() == HostOS::Mac) {
            ensureMacRuntimeDir();
            auto logPath = terminalLogPath();
            std::ofstream outputFile(logPath, std::ios::trunc);
            outputFile.close();
            std::error_code errorCode;
            std::filesystem::permissions(
                logPath,
                std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                std::filesystem::perm_options::replace,
                errorCode
            );
        }
        else {
#ifdef _WIN32
            g_windowsTerminalLogFileName = fmt::format("afterflow-terminal-{}.log", GetCurrentProcessId());
            closeTerminalLog();
            resetWindowsTerminalState();
            auto logPath = terminalLogPath().wstring();
            g_terminalLogHandle = CreateFileW(
                logPath.c_str(),
                GENERIC_WRITE | DELETE,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr,
                CREATE_ALWAYS,
                FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,
                nullptr
            );
            if (g_terminalLogHandle == INVALID_HANDLE_VALUE) {
                log::warn("could not create volatile terminal log (error {})", GetLastError());
            }
#endif
        }

        writeTerminalScript();
        if (!isMobileHost()) {
            auto diagDirectory = tempDirectory();
            auto diagPath = diagDirectory.empty() ? std::filesystem::path("afterflow-wave-last.log") : diagDirectory / "afterflow-wave-last.log";
            std::ofstream diagFile(diagPath, std::ios::trunc);
            if (diagFile) {
                diagFile << "afterflow wave decisions\n";
            }
        }
    }

    void pushRecentLog(std::string const& message) {
        std::lock_guard<std::mutex> lock(g_recentLogMutex);
        g_recentLog.push_back(message);
        while (g_recentLog.size() > RECENT_LOG_CAPACITY) {
            g_recentLog.pop_front();
        }
        ++g_recentLogVersion;
    }

    struct RecentLogSnapshot {
        std::vector<std::string> lines;
        uint64_t version = 0;
    };

    RecentLogSnapshot recentLogSnapshot() {
        std::lock_guard<std::mutex> lock(g_recentLogMutex);
        RecentLogSnapshot snapshot;
        snapshot.lines.assign(g_recentLog.begin(), g_recentLog.end());
        snapshot.version = g_recentLogVersion;
        return snapshot;
    }

    uint64_t recentLogVersion() {
        std::lock_guard<std::mutex> lock(g_recentLogMutex);
        return g_recentLogVersion;
    }

    void appendTerminalLog(std::string const& message) {
        pushRecentLog(message);
        if (isMobileHost()) {
            return;
        }
        if (hostOS() == HostOS::Linux || hostOS() == HostOS::Mac) {
            // the file is truncated at load, but a prediction-heavy session appends
            // unboundedly after that; cap it and start the file over when exceeded
            static size_t posixLogBytes = 0;
            posixLogBytes += message.size() + 13;
            if (posixLogBytes > 4 * 1024 * 1024) {
                std::ofstream outputFile(terminalLogPath(), std::ios::trunc);
                if (outputFile) {
                    outputFile << "[afterflow] " << message << '\n' << std::flush;
                }
                posixLogBytes = message.size() + 13;
                return;
            }
            std::ofstream outputFile(terminalLogPath(), std::ios::app);
            if (outputFile) {
                outputFile << "[afterflow] " << message << '\n' << std::flush;
            }
            return;
        }

#ifdef _WIN32
        if (g_terminalLogHandle == INVALID_HANDLE_VALUE) {
            return;
        }
        auto line = "[afterflow] " + message + "\n";
        DWORD bytesWritten = 0;
        WriteFile(g_terminalLogHandle, line.data(), static_cast<DWORD>(line.size()), &bytesWritten, nullptr);
#endif
    }

    void appendWaveDiag(std::string const& message) {
        if (isMobileHost()) {
            return;
        }
        auto diagDirectory = tempDirectory();
        auto diagPath = diagDirectory.empty() ? std::filesystem::path("afterflow-wave-last.log") : diagDirectory / "afterflow-wave-last.log";
        std::error_code sizeError;
        auto size = std::filesystem::file_size(diagPath, sizeError);
        if (!sizeError && size > 512 * 1024) {
            std::ofstream truncateFile(diagPath, std::ios::trunc);
            if (truncateFile) {
                truncateFile << "afterflow wave decisions (continued)\n";
            }
        }
        std::ofstream diagFile(diagPath, std::ios::app);
        if (diagFile) {
            diagFile << message << '\n';
        }
    }


    template <class... Args>
    void say(fmt::format_string<Args...> formatString, Args&&... arguments) {
        // the log page is part of the panel, so its lines follow the panel language too. the
        // translated text is still a format string, so the arguments go in after the lookup.
        // a translation with a typo in it should only cost that line, never the whole panel
        auto const pattern = formatString.get();
        std::string message;
        try {
            message = fmt::vformat(
                tr(std::string(pattern.data(), pattern.size())),
                fmt::make_format_args(arguments...)
            );
        }
        catch (std::exception const&) {
            message = fmt::format(formatString, std::forward<Args>(arguments)...);
        }
        appendTerminalLog(message);
    }

    std::string keybindList(std::string_view settingName) {
        auto keybinds = Mod::get()->getSettingValue<std::vector<Keybind>>(settingName);
        if (keybinds.empty()) {
            return tr("unbound");
        }
        std::string outputText;
        for (auto const& keybind : keybinds) {
            if (!outputText.empty()) {
                outputText += " / ";
            }
            outputText += keybind.toString();
        }
        return outputText;
    }

    std::string lowercaseText(std::string text) {
        for (auto& character : text) {
            character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
        }
        return text;
    }

    // a hidden afterflow can only be brought back from its own panel, so it is never hidden while
    // there is no way to open that panel
    bool canOpenPanel() {
        if (isMobileHost()) {
            return !mobileShadowToggleEnabled() && (showGameFloatingButton() || showPauseFloatingButton());
        }
        return !Mod::get()->getSettingValue<std::vector<Keybind>>(KEYBIND_TERMINAL).empty();
    }

    constexpr char const* HIDE_FROM_MOD_LIST = "hide-from-mod-list";

    bool wantsHiddenFromModList() {
        return Mod::get()->getSavedValue<bool>(HIDE_FROM_MOD_LIST, false);
    }

    bool isHiddenFromModList() {
        return wantsHiddenFromModList() && canOpenPanel();
    }

    // lays geode's list out again after a row left it, with the top of the list staying in place
    void relayoutModList(ScrollLayer* scroll) {
        auto* content = scroll->m_contentLayer;
        float const view = scroll->getContentHeight();
        float const fromTop = content->getPositionY() + content->getContentHeight() - view;
        content->updateLayout();
        // geode keeps the content at least as tall as the view, with the rows at its top
        float const missing = view - content->getContentHeight();
        if (missing > 0.f) {
            content->setContentHeight(view);
            for (auto* child : CCArrayExt<CCNode*>(content->getChildren())) {
                child->setPositionY(child->getPositionY() + missing);
            }
        }
        float const lowest = view - content->getContentHeight();
        content->setPositionY(std::clamp(lowest + fromTop, lowest, 0.f));
    }

    // true when two rows of the list view are further apart than the list ever puts them
    bool modListHasGap(CCNode* content) {
        CCNode* above = nullptr;
        for (auto* row : CCArrayExt<CCNode*>(content->getChildren())) {
            if (above) {
                float const space = above->getPositionY() - row->getPositionY()
                    - (above->getScaledContentHeight() + row->getScaledContentHeight()) * 0.5f;
                if (space > 10.f) {
                    return true;
                }
            }
            above = row;
        }
        return false;
    }

    // sits in geode's mod list and keeps afterflow's entry out of it. geode fills, sorts and lays
    // out the list whenever it likes and resets the visibility of every row when it scrolls, so
    // this looks at the list itself on every frame instead of relying on one moment
    class ModListGuard : public CCNode {
    public:
        static void attach(CCNode* list) {
            if (list->getChildByID("mod-list-guard"_spr)) {
                return;
            }
            auto* guard = new ModListGuard();
            if (!guard->init()) {
                delete guard;
                return;
            }
            guard->autorelease();
            guard->setID("mod-list-guard"_spr);
            guard->scheduleUpdate();
            list->addChild(guard);
            guard->update(0.f);
        }

        void update(float) override {
            auto* list = getParent();
            auto* scroll = list ? typeinfo_cast<ScrollLayer*>(list->getChildByID("ScrollLayer")) : nullptr;
            if (!scroll || !scroll->m_contentLayer || !isHiddenFromModList()) {
                return;
            }
            auto* content = scroll->m_contentLayer;
            Ref<CCNode> entry;
            for (auto* row : CCArrayExt<CCNode*>(content->getChildren())) {
                if (row->getChildByID("mod-list-watcher"_spr)) {
                    entry = row;
                    break;
                }
            }
            if (entry) {
                entry->removeFromParent();
                m_hasRemoved = true;
                m_retries = 3;
                relayoutModList(scroll);
            }
            else if (m_hasRemoved && m_retries > 0 && modListHasGap(content)) {
                --m_retries;
                relayoutModList(scroll);
            }
        }

    private:
        bool m_hasRemoved = false;
        int m_retries = 0;
    };

    // marks afterflow's entry, and brings the guard into the list the entry shows up in. other
    // places that show the entry, like a dependency popup, are left alone
    class ModListEntryWatcher : public CCNode {
    public:
        static void attach(CCNode* item) {
            if (item->getChildByID("mod-list-watcher"_spr)) {
                return;
            }
            auto* watcher = new ModListEntryWatcher();
            if (!watcher->init()) {
                delete watcher;
                return;
            }
            watcher->autorelease();
            watcher->setID("mod-list-watcher"_spr);
            item->addChild(watcher);
        }

        void onEnter() override {
            CCNode::onEnter();
            for (auto* node = getParent(); node; node = node->getParent()) {
                if (node->getID() == "ModList") {
                    // the list is still walking its children here, so it gets the guard afterwards
                    geode::queueInMainThread([list = Ref<CCNode>(node)] {
                        ModListGuard::attach(list);
                    });
                    return;
                }
            }
        }
    };

    void setupModListEntry() {
        ModItemUIEvent().listen([](CCNode* item, std::string_view modID, std::optional<Mod*>) {
            if (item && modID == Mod::get()->getID()) {
                ModListEntryWatcher::attach(item);
            }
            return ListenerResult::Propagate;
        }).leak();
    }

    std::string stageKey() {
        return lowercaseText(keybindList(KEYBIND_STAGE));
    }

    std::string panelKey() {
        return lowercaseText(keybindList(KEYBIND_TERMINAL));
    }

    // the theme helpers live further down with the rest of the panel drawing
    ccColor4F color4(ccColor3B color, int alpha);
    ccColor3B mixColor(ccColor3B from, ccColor3B to, float t);
    ccColor3B accentColor();
    ccColor3B onAccentColor();
    ccColor3B onSurfaceStrong();
    ccColor4F panelTint(int alpha);
    CCLabelBMFont* makeLabel(std::string const& text, bool isDisplay, float scale, ccColor3B color);
    CCDrawNode* makeDrawNode();
    void drawCurvedRectFlat(CCDrawNode* node, CCRect const& rect, float radius, ccColor4F fill, ccColor4F border, float borderWidth);
    void fitLabelToWidth(CCLabelBMFont* label, float maxWidth);

    // cards are laid out in the same units as the control deck and scaled down to the screen. they
    // are always drawn flat: the glass shaders sample a backdrop only the open panel captures
    constexpr float CARD_SCALE = 0.62f;

    void drawCard(CCNode* parent, float width, float height) {
        if (auto* card = makeDrawNode()) {
            drawCurvedRectFlat(card, CCRect(0.f, 0.f, width, height), 20.f, color4(getUISurfaceColor(), 250), color4(accentColor(), 120), 1.5f);
            parent->addChild(card, 0);
        }
    }

    ccColor3B cardTextColor() {
        return mixColor(onSurfaceStrong(), getUISurfaceColor(), 0.28f);
    }

    // afterflow's own alert. it stays an FLAlertLayer underneath, so the panel still hides behind it
    // and touch priority and the back key work as they do for every other popup
    class AfterflowAlert : public geode::Popup {
    public:
        using Choice = std::function<void(bool isAction)>;

        // actionText may be empty for a single button
        static void open(std::string const& title, std::string const& text, std::string const& closeText,
            std::string const& actionText = "", Choice onChoice = {}) {
            auto* alert = new AfterflowAlert();
            if (!alert->setup(title, text, closeText, actionText, std::move(onChoice))) {
                delete alert;
                return;
            }
            alert->autorelease();
            alert->show();
        }

    protected:
        static constexpr float WIDTH = 540.f;
        static constexpr float PADDING = 30.f;
        static constexpr float TEXT_SCALE = 0.66f;
        static constexpr float LINE_HEIGHT = 27.f;
        static constexpr float BUTTON_HEIGHT = 42.f;

        Choice m_onChoice;
        bool m_isChosen = false;

        static std::vector<std::string> wrapText(std::string const& text, float maxWidth) {
            std::vector<std::string> lines;
            auto* ruler = makeLabel(" ", false, TEXT_SCALE, onSurfaceStrong());
            std::istringstream paragraphs(text);
            std::string paragraph;
            while (std::getline(paragraphs, paragraph)) {
                std::istringstream words(paragraph);
                std::string word;
                std::string line;
                while (words >> word) {
                    std::string const longer = line.empty() ? word : line + " " + word;
                    if (ruler) { ruler->setString(uiText(longer).c_str()); }
                    bool const fits = !ruler || ruler->getContentSize().width * ruler->getScale() <= maxWidth;
                    if (fits || line.empty()) {
                        line = longer;
                        continue;
                    }
                    lines.push_back(line);
                    line = word;
                }
                lines.push_back(line);
            }
            return lines;
        }

        bool setup(std::string const& title, std::string const& text, std::string const& closeText,
            std::string const& actionText, Choice onChoice) {
            auto const lines = wrapText(text, WIDTH - PADDING * 2.f);
            // an empty line only separates paragraphs, so it takes half the room
            float textHeight = 0.f;
            for (auto const& line : lines) { textHeight += line.empty() ? LINE_HEIGHT * 0.5f : LINE_HEIGHT; }
            float const height = 74.f + textHeight + 18.f + BUTTON_HEIGHT + 24.f;
            if (!Popup::init(WIDTH * CARD_SCALE, height * CARD_SCALE)) {
                return false;
            }
            m_onChoice = std::move(onChoice);
            if (m_bgSprite) { m_bgSprite->setVisible(false); }
            if (m_closeBtn) { m_closeBtn->setVisible(false); m_closeBtn->setEnabled(false); }

            auto* root = CCNode::create();
            root->setScale(CARD_SCALE);
            m_mainLayer->addChild(root, 1);
            drawCard(root, WIDTH, height);
            if (auto* titleLabel = makeLabel(title, true, 0.62f, accentColor())) {
                fitLabelToWidth(titleLabel, WIDTH - PADDING * 2.f);
                titleLabel->setPosition(CCPoint(WIDTH * 0.5f, height - 42.f));
                root->addChild(titleLabel, 1);
            }
            float y = height - 74.f;
            for (auto const& line : lines) {
                float const lineHeight = line.empty() ? LINE_HEIGHT * 0.5f : LINE_HEIGHT;
                auto* label = line.empty() ? nullptr : makeLabel(line, false, TEXT_SCALE, cardTextColor());
                if (label) {
                    fitLabelToWidth(label, WIDTH - PADDING * 2.f);
                    label->setPosition(CCPoint(WIDTH * 0.5f, y - lineHeight * 0.5f));
                    root->addChild(label, 1);
                }
                y -= lineHeight;
            }

            float const buttonY = 24.f + BUTTON_HEIGHT * 0.5f;
            if (actionText.empty()) {
                addButton(closeText, true, WIDTH * 0.5f, buttonY, 200.f, menu_selector(AfterflowAlert::onCloseButton));
            }
            else {
                float const buttonWidth = (WIDTH - PADDING * 2.f - 16.f) * 0.5f;
                addButton(closeText, false, PADDING + buttonWidth * 0.5f, buttonY, buttonWidth, menu_selector(AfterflowAlert::onCloseButton));
                addButton(actionText, true, WIDTH - PADDING - buttonWidth * 0.5f, buttonY, buttonWidth, menu_selector(AfterflowAlert::onActionButton));
            }
            return true;
        }

        void addButton(std::string const& text, bool isFilled, float x, float y, float width, cocos2d::SEL_MenuHandler handler) {
            auto* face = CCNode::create();
            face->setContentSize(CCSize(width * CARD_SCALE, BUTTON_HEIGHT * CARD_SCALE));
            auto* art = CCNode::create();
            art->setScale(CARD_SCALE);
            face->addChild(art);
            if (auto* background = makeDrawNode()) {
                drawCurvedRectFlat(background, CCRect(0.f, 0.f, width, BUTTON_HEIGHT), 12.f,
                    isFilled ? color4(accentColor(), 255) : panelTint(14), isFilled ? color4(accentColor(), 255) : panelTint(44), 1.f);
                art->addChild(background);
            }
            if (auto* label = makeLabel(text, false, 0.68f, isFilled ? onAccentColor() : onSurfaceStrong())) {
                fitLabelToWidth(label, width - 20.f);
                label->setPosition(CCPoint(width * 0.5f, BUTTON_HEIGHT * 0.5f));
                art->addChild(label, 1);
            }
            auto* item = CCMenuItemSpriteExtra::create(face, this, handler);
            item->m_scaleMultiplier = 1.06f;
            item->setPosition(CCPoint(x * CARD_SCALE, y * CARD_SCALE));
            m_buttonMenu->addChild(item);
        }

        void choose(bool isAction) {
            if (m_isChosen) {
                return;
            }
            m_isChosen = true;
            // closing can free this alert, so nothing of it is touched afterwards
            auto onChoice = std::move(m_onChoice);
            Popup::onClose(nullptr);
            if (onChoice) {
                onChoice(isAction);
            }
        }

        void onCloseButton(CCObject*) { choose(false); }
        void onActionButton(CCObject*) { choose(true); }
        // the back key lands here
        void onClose(CCObject*) override { choose(false); }
    };

    void finishKeybindIntro() {
        Mod::get()->setSavedValue(KEYBIND_INTRO_DONE, true);
        (void)Mod::get()->saveData();
    }

    bool showKeybindIntro() {
        if (Mod::get()->getSavedValue<bool>(KEYBIND_INTRO_DONE, false)) {
            return false;
        }
        // the retry budget is per-popup, not per-process: reset it whenever no other
        // popup is up, or one long-lived alert would eat the whole session's attempts
        static bool isWaiting = false;
        static int attemptCount = 0;
        auto* menuScene = CCScene::get();
        if (!menuScene || !childByType<MenuLayer>(menuScene)) {
            return false;
        }
        if (!childByType<FLAlertLayer>(menuScene)) {
            attemptCount = 0;
            // the retry action lives on the menu scene; leaving mid-retry destroys
            // it and its callback never clears isWaiting, wedging later attempts
            isWaiting = false;
        }

        if (childByType<FLAlertLayer>(menuScene)) {
            if (!isWaiting && attemptCount < 20) {
                isWaiting = true;
                ++attemptCount;
                menuScene->runAction(CCSequence::create(
                    CCDelayTime::create(0.75f),
                    CallFuncExt::create([] {
                        isWaiting = false;
                        showKeybindIntro();
                    }),
                    nullptr
                ));
            }
            return false;
        }

        std::string contentText;
        if (isMobileHost() && !physicalKeyboardActive()) {
            contentText =
                "Tap the Afterflow button in the pause menu to open the control deck.\n\n"
                "Use the numbered segments to change stages.\n\n"
                "A floating Afterflow button during play can be turned on in mod settings.\n\n"
                "Connect a physical keyboard and its key controls turn on automatically.";
        }
        else {
            contentText = fmt::format(
                "Afterflow uses Geode keybinds, so both controls can be changed.\n\n"
                "{}  open control deck\n{}  cycle stage\n\n"
                "You can set these in Geode's mod settings or keybind popup.",
                panelKey(),
                stageKey()
            );
        }
        AfterflowAlert::open(
            "Afterflow controls",
            contentText,
            "Defaults are fine",
            "Open settings",
            [](bool openSettingsOnStart) {
                finishKeybindIntro();
                if (openSettingsOnStart) {
                    Loader::get()->queueInMainThread([] {
                        openSettingsPopup(Mod::get());
                    });
                }
            }
        );
        return true;
    }

    bool keybindOnSetting(std::string_view settingName, Keybind const& candidate);
    // defined with the prediction core below; the overlay's touch handling needs it too
    void sendButton(PlayLayer* gameLayer, bool isDown);

    void setupKeybinds() {
        // Geode only feeds keybind settings from its KeyboardInputEvent dispatcher; on mobile
        // the loader does not route key presses to those settings the same way, so the panel
        // and stage hotkeys are read straight from the input event when a physical keyboard is
        // active. Any key press marks the keyboard active and turns on the desktop-style keys.
        KeyboardInputEvent().listen([](KeyboardInputData& data) {
            if (!isMobileHost()) {
                return ListenerResult::Propagate;
            }
            if (data.key == KEY_None || data.key == KEY_Unknown) {
                return ListenerResult::Propagate;
            }
            bool const isControllerButton =
                (data.key >= CONTROLLER_A && data.key <= CONTROLLER_RTHUMBSTICK_RIGHT) ||
                data.key == MOUSE_4 || data.key == MOUSE_5;
            if (!isControllerButton && markMobileKeyboardInput()) {
                refreshMobileButtons();
                enableAfterflowDesktopControls();
                say("physical keyboard detected: pc controls on ({} panel, {} stages)", panelKey(), stageKey());
            }
            if (!physicalKeyboardActive()) {
                return ListenerResult::Propagate;
            }
            if (g_stageKeyCapture || keyIsTypingText(data.key)) {
                return ListenerResult::Propagate;
            }
            // repeats scroll text fields on PC; shortcuts should fire once per press
            if (data.action != KeyboardInputData::Action::Press) {
                return ListenerResult::Propagate;
            }
            Keybind pressed(data.key, data.modifiers);
            if (keybindOnSetting(KEYBIND_TERMINAL, pressed)) {
                toggleAfterflowPanel();
                return ListenerResult::Stop;
            }
            if (keybindOnSetting(KEYBIND_STAGE, pressed)) {
                cycleStage(1);
                return ListenerResult::Stop;
            }
            for (int stageIndex = 0; stageIndex < STAGE_TABLE_SIZE + CUSTOM_STAGE_LIMIT; ++stageIndex) {
                auto settingName = stageKeySetting(stageIndex);
                if (settingName.empty() || !keybindOnSetting(settingName, pressed)) {
                    continue;
                }
                jumpToStage(stageIndex);
                return ListenerResult::Stop;
            }
            return ListenerResult::Propagate;
        }).leak();

        listenForKeybindSettingPresses(KEYBIND_STAGE, [](Keybind const& keybind, bool isDown, bool isRepeat, double) {
            // on mobile the direct KeyboardInputEvent listener above owns these keys; the
            // setting listeners stay desktop-only so a key never fires both paths at once
            if (isMobileHost() || keyIsTypingText(keybind.key)) {
                return false;
            }
            if (isDown && !isRepeat) {
                cycleStage(1);
            }
            return true;
        });
        listenForKeybindSettingPresses(KEYBIND_TERMINAL, [](Keybind const& keybind, bool isDown, bool isRepeat, double) {
            if (isMobileHost() || keyIsTypingText(keybind.key)) {
                return false;
            }
            if (isDown && !isRepeat) {
                toggleAfterflowPanel();
            }
            return true;
        });
    }

    constexpr char const* VERSION_URL =
        "https://raw.githubusercontent.com/afterflow-gd/afterflow/refs/heads/main/version.txt";
    constexpr char const* RELEASE_URL_PREFIX =
        "https://github.com/afterflow-gd/afterflow/releases/tag/";
    // the release ships one package, for gd 2.2091 on geode 6
    constexpr char const* UPDATE_ASSET_URL =
        "https://github.com/afterflow-gd/afterflow/releases/latest/download/afterflow.prsevend.geode";

    std::string cleanVersion(std::string versionText) {
        auto isWhitespace = [](char character) {
            return std::isspace(static_cast<unsigned char>(character)) != 0;
        };
        while (!versionText.empty() && isWhitespace(versionText.front())) {
            versionText.erase(versionText.begin());
        }
        while (!versionText.empty() && isWhitespace(versionText.back())) {
            versionText.pop_back();
        }
        versionText = versionText.substr(0, versionText.find_first_of(" \t\r\n"));
        if (!versionText.empty() && (versionText.front() == 'v' || versionText.front() == 'V')) {
            versionText.erase(versionText.begin());
        }
        for (auto& character : versionText) {
            character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
        }
        return versionText;
    }

    bool isNewerVersion(std::string const& latestVersion, std::string const& installedVersion) {
        auto parsedLatestVersion = VersionInfo::parse(latestVersion);
        auto parsedInstalledVersion = VersionInfo::parse(installedVersion);
        if (!parsedLatestVersion.isOk() || !parsedInstalledVersion.isOk()) {
            // unparseable text (truncated fetch, HTML error page) must never read as
            // "newer": offering an update for garbage only ends in a failed download
            return false;
        }
        return parsedInstalledVersion.unwrap() < parsedLatestVersion.unwrap();
    }

    constexpr float UPDATE_PANEL_WIDTH = 540.f;
    constexpr float UPDATE_PANEL_HEIGHT = 250.f;
    constexpr float UPDATE_BAR_WIDTH = 460.f;
    constexpr float UPDATE_BAR_HEIGHT = 14.f;
    constexpr float UPDATE_BAR_Y = 66.f;
    constexpr double UPDATE_RESTART_SECONDS = 3.0;

    class UpdateOverlayLayer : public cocos2d::CCLayerColor {
    public:
        // the scene can take this layer down mid-download; see the definition below
        ~UpdateOverlayLayer() override;

        static UpdateOverlayLayer* create() {
            auto layer = new UpdateOverlayLayer();
            if (layer && layer->init()) {
                layer->autorelease();
                return layer;
            }
            CC_SAFE_DELETE(layer);
            return nullptr;
        }

        bool init() override {
            if (!CCLayerColor::initWithColor(ccc4(6, 8, 12, 210))) {
                return false;
            }
            this->setTouchEnabled(true);
            this->setKeypadEnabled(true);
            return true;
        }

        void registerWithTouchDispatcher() override {
            cocos2d::CCTouchDispatcher::get()->addTargetedDelegate(this, -500, true);
        }
        bool ccTouchBegan(cocos2d::CCTouch*, cocos2d::CCEvent*) override { return true; }
        void ccTouchMoved(cocos2d::CCTouch*, cocos2d::CCEvent*) override {}
        void ccTouchEnded(cocos2d::CCTouch*, cocos2d::CCEvent*) override {}
        void ccTouchCancelled(cocos2d::CCTouch*, cocos2d::CCEvent*) override {}
        void keyBackClicked() override {}
    };

    enum class UpdatePhase { Downloading, Installing, Restarting };

    struct UpdateOverlayState {
        UpdateOverlayLayer* layer = nullptr;
        cocos2d::CCLabelBMFont* titleLabel = nullptr;
        cocos2d::CCLabelBMFont* bigLabel = nullptr;
        cocos2d::CCLabelBMFont* statusLabel = nullptr;
        cocos2d::CCLabelBMFont* hintLabel = nullptr;
        cocos2d::CCDrawNode* barFill = nullptr;
        bool isActive = false;
        UpdatePhase phase = UpdatePhase::Downloading;
        std::chrono::steady_clock::time_point startTime = std::chrono::steady_clock::now();

        void forgetNodes() {
            layer = nullptr;
            titleLabel = nullptr;
            bigLabel = nullptr;
            statusLabel = nullptr;
            hintLabel = nullptr;
            barFill = nullptr;
        }
    } updateOverlay;

    // the download outlives its scene, so the shared pointers must not outlive the nodes. isActive
    // stays set: the download is still running and the overlay is put back on the next scene
    UpdateOverlayLayer::~UpdateOverlayLayer() {
        if (updateOverlay.layer == this) {
            updateOverlay.forgetNodes();
        }
    }

    void setUpdateLabel(cocos2d::CCLabelBMFont* label, float scale, std::string const& text) {
        if (!label) {
            return;
        }
        label->setString(uiText(text).c_str());
        label->setScale(scale * getUIFontScale());
        fitLabelToWidth(label, UPDATE_BAR_WIDTH);
    }

    void setUpdateTitle(std::string const& text) { setUpdateLabel(updateOverlay.titleLabel, 0.58f, text); }
    void setUpdateBigText(std::string const& text) { setUpdateLabel(updateOverlay.bigLabel, 1.25f, text); }
    void setUpdateStatus(std::string const& text) { setUpdateLabel(updateOverlay.statusLabel, 0.62f, text); }
    void setUpdateHint(std::string const& text) { setUpdateLabel(updateOverlay.hintLabel, 0.56f, text); }

    void setUpdateBar(float fraction) {
        if (!updateOverlay.barFill) {
            return;
        }
        updateOverlay.barFill->clear();
        float const filledWidth = UPDATE_BAR_WIDTH * std::clamp(fraction, 0.f, 1.f);
        if (filledWidth > 0.5f) {
            drawCurvedRectFlat(
                updateOverlay.barFill,
                CCRect(0.f, 0.f, filledWidth, UPDATE_BAR_HEIGHT),
                UPDATE_BAR_HEIGHT * 0.5f,
                color4(accentColor(), 255),
                ccc4f(0.f, 0.f, 0.f, 0.f),
                0.f
            );
        }
    }

    void hideUpdateOverlay() {
        updateOverlay.isActive = false;
        auto* layer = updateOverlay.layer;
        updateOverlay.forgetNodes();
        if (layer) {
            layer->removeFromParentAndCleanup(true);
        }
    }

    void failUpdateDownload(std::string const& message) {
        hideUpdateOverlay();
        log::warn("afterflow update failed: {}", message);
        AfterflowAlert::open(tr("update failed"), message, tr("ok"));
    }

    bool showUpdateOverlay() {
        auto* scene = cocos2d::CCScene::get();
        if (updateOverlay.layer) {
            return true;
        }
        if (!scene || typeinfo_cast<CCTransitionScene*>(scene)) {
            return false;
        }
        auto* layer = UpdateOverlayLayer::create();
        if (!layer) {
            return false;
        }
        updateOverlay.layer = layer;

        auto winSize = cocos2d::CCDirector::get()->getWinSize();
        layer->setContentSize(winSize);
        layer->ignoreAnchorPointForPosition(false);
        layer->setAnchorPoint(CCPoint(0.f, 0.f));
        layer->setPosition(CCPoint(0.f, 0.f));
        scene->addChild(layer, 9999);

        auto* root = cocos2d::CCNode::create();
        root->setScale(CARD_SCALE);
        root->setPosition(CCPoint(
            (winSize.width - UPDATE_PANEL_WIDTH * CARD_SCALE) * 0.5f,
            (winSize.height - UPDATE_PANEL_HEIGHT * CARD_SCALE) * 0.5f
        ));
        layer->addChild(root, 1);
        drawCard(root, UPDATE_PANEL_WIDTH, UPDATE_PANEL_HEIGHT);

        auto addLabel = [root](bool isDisplay, ccColor3B color, float y) {
            auto* label = makeLabel(" ", isDisplay, 1.f, color);
            if (label) {
                label->setPosition(CCPoint(UPDATE_PANEL_WIDTH * 0.5f, y));
                root->addChild(label, 2);
            }
            return label;
        };
        updateOverlay.titleLabel = addLabel(true, onSurfaceStrong(), 212.f);
        updateOverlay.bigLabel = addLabel(true, accentColor(), 156.f);
        updateOverlay.statusLabel = addLabel(false, cardTextColor(), 104.f);
        updateOverlay.hintLabel = addLabel(false, cardTextColor(), 34.f);

        CCPoint const barOrigin((UPDATE_PANEL_WIDTH - UPDATE_BAR_WIDTH) * 0.5f, UPDATE_BAR_Y);
        if (auto* track = makeDrawNode()) {
            drawCurvedRectFlat(track, CCRect(0.f, 0.f, UPDATE_BAR_WIDTH, UPDATE_BAR_HEIGHT), UPDATE_BAR_HEIGHT * 0.5f, panelTint(30), panelTint(0), 0.f);
            track->setPosition(barOrigin);
            root->addChild(track, 2);
        }
        updateOverlay.barFill = makeDrawNode();
        if (updateOverlay.barFill) {
            updateOverlay.barFill->setPosition(barOrigin);
            root->addChild(updateOverlay.barFill, 3);
        }

        setUpdateTitle(tr("updating afterflow"));
        setUpdateBigText("0%");
        setUpdateHint(tr("do not close the game"));
        setUpdateBar(0.f);
        return true;
    }

    void updateUpdateOverlay(size_t downloaded, size_t total) {
        // a late progress report must not write over the countdown
        if (!updateOverlay.isActive || updateOverlay.phase != UpdatePhase::Downloading) {
            return;
        }
        showUpdateOverlay();
        double elapsed = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - updateOverlay.startTime
        ).count();
        double downloadedMb = static_cast<double>(downloaded) / (1024.0 * 1024.0);
        double totalMb = static_cast<double>(total) / (1024.0 * 1024.0);
        double speed = elapsed > 0.25 ? downloadedMb / elapsed : 0.0;
        // the server does not always say how large the file is
        if (total == 0) {
            setUpdateBigText(fmt::format("{:.1f} MB", downloadedMb));
            setUpdateStatus(fmt::format("{:.1f} MB/s", speed));
            return;
        }
        float const fraction = static_cast<float>(downloaded) / static_cast<float>(total);
        setUpdateBigText(fmt::format("{:.0f}%", fraction * 100.f));
        setUpdateStatus(fmt::format("{:.1f} / {:.1f} MB  -  {:.1f} MB/s", downloadedMb, totalMb, speed));
        setUpdateBar(fraction);
    }

    // counts 3, 2, 1 on the real clock and then restarts. it runs on the scheduler rather than on the
    // overlay, so a scene change can neither stop the restart nor skip the count
    class UpdateCountdown : public cocos2d::CCObject {
    public:
        static void begin() {
            static auto* countdown = new UpdateCountdown();
            updateOverlay.phase = UpdatePhase::Restarting;
            countdown->m_startTime = std::chrono::steady_clock::now();
            countdown->m_shownSecond = -1;
            countdown->m_isRestarting = false;
            countdown->tick(0.f);
            auto* scheduler = cocos2d::CCDirector::get()->getScheduler();
            auto const selector = schedule_selector(UpdateCountdown::tick);
            scheduler->unscheduleSelector(selector, countdown);
            scheduler->scheduleSelector(selector, countdown, 0.f, false);
        }

    private:
        std::chrono::steady_clock::time_point m_startTime;
        int m_shownSecond = -1;
        bool m_isRestarting = false;

        void tick(float) {
            double const remaining = UPDATE_RESTART_SECONDS - std::chrono::duration<double>(
                std::chrono::steady_clock::now() - m_startTime
            ).count();
            if (m_isRestarting) {
                // still here long after asking for the restart: this platform cannot do it itself
                if (remaining < -5.0) {
                    cocos2d::CCDirector::get()->getScheduler()->unscheduleSelector(schedule_selector(UpdateCountdown::tick), this);
                    hideUpdateOverlay();
                    AfterflowAlert::open(tr("update installed"), tr("close and reopen the game to finish"), tr("ok"));
                }
                return;
            }

            if (!updateOverlay.layer && showUpdateOverlay()) {
                m_shownSecond = -1;
            }
            int const second = std::max(0, static_cast<int>(std::ceil(remaining)));
            if (second != m_shownSecond) {
                m_shownSecond = second;
                setUpdateTitle(second > 0 ? tr("restarting in") : tr("restarting"));
                setUpdateBigText(std::to_string(second));
                setUpdateStatus(tr("update installed"));
                setUpdateHint(tr("the game will reopen"));
                if (auto* label = updateOverlay.bigLabel) {
                    float const scale = label->getScale();
                    label->stopAllActions();
                    label->setScale(scale * 1.35f);
                    label->runAction(cocos2d::CCEaseOut::create(cocos2d::CCScaleTo::create(0.25f, scale), 2.f));
                }
            }
            setUpdateBar(static_cast<float>(remaining / UPDATE_RESTART_SECONDS));
            if (remaining <= 0.0) {
                m_isRestarting = true;
                geode::utils::game::restart(true);
            }
        }
    };

    void startUpdateDownload(std::string const& latestVersion) {
        if (updateOverlay.isActive) {
            return;
        }
        updateOverlay.isActive = true;
        updateOverlay.phase = UpdatePhase::Downloading;
        updateOverlay.startTime = std::chrono::steady_clock::now();
        // never latch the download state without a visible overlay: a declined
        // showcase (scene transition in flight) used to wedge every later update
        // attempt for the rest of the session
        if (!showUpdateOverlay()) {
            updateOverlay.isActive = false;
            log::warn("afterflow: update overlay could not be shown, download not started");
            return;
        }

        std::string assetUrl = UPDATE_ASSET_URL;
        say("downloading update from {} (target v{})", assetUrl, latestVersion);

        auto request = web::WebRequest();
        request.timeout(asp::Duration::fromSecs(120));
        request.onProgress([](web::WebProgress const& progress) {
            size_t downloaded = progress.downloaded();
            size_t total = progress.downloadTotal();
            geode::queueInMainThread([downloaded, total] {
                updateUpdateOverlay(downloaded, total);
            });
        });

        async::spawn(
            request.get(assetUrl),
            [](web::WebResponse response) {
                if (!response.ok()) {
                    int code = response.code();
                    geode::queueInMainThread([code] {
                        failUpdateDownload(fmt::format("download failed (http {})", code));
                    });
                    return;
                }

                ByteVector bytes = response.data();
                if (bytes.empty()) {
                    geode::queueInMainThread([] {
                        failUpdateDownload("download failed: empty response");
                    });
                    return;
                }
                // a 200 is not proof of a package: a captive portal, a proxy page or a
                // GitHub HTML error (release tag without the asset) would otherwise be
                // written straight over the installed .geode and brick the mod. Real
                // packages are multi-megabyte zips; demand the signature and real size.
                bool const looksLikePackage = bytes.size() >= 100000
                    && bytes[0] == 'P' && bytes[1] == 'K' && bytes[2] == 3 && bytes[3] == 4;
                if (!looksLikePackage) {
                    geode::queueInMainThread([] {
                        failUpdateDownload("download failed: response is not an afterflow package");
                    });
                    return;
                }

                geode::queueInMainThread([bytes] {
                    updateOverlay.phase = UpdatePhase::Installing;

                    auto packagePath = Mod::get()->getPackagePath();
                    auto writeResult = geode::utils::file::writeBinarySafe(packagePath, bytes);
                    if (!writeResult.isOk()) {
                        failUpdateDownload(fmt::format("could not write update file: {}", writeResult.unwrapErr()));
                        return;
                    }

                    UpdateCountdown::begin();
                });
            }
        );
    }

    struct UpdateNotice {
        bool isShown = false;
        std::string urlText;
        std::string installedVersion;
        std::string latestVersion;
    } pendingUpdateNotice;

    // the status line on the settings page; does nothing while the panel is not there
    void showPanelStatus(std::string const& text, bool ok, float seconds);

    // true from a press of the update button until its answer is on screen. main thread only
    bool g_isManualUpdateCheck = false;

    void finishManualUpdateCheck(std::string const& text, bool ok) {
        if (g_isManualUpdateCheck) {
            g_isManualUpdateCheck = false;
            showPanelStatus(text, ok, 3.f);
        }
    }

    bool showUpdatePopup(bool wasAsked = false) {
        // on its own it shows once and only in the main menu; the update button always gets it
        if (pendingUpdateNotice.urlText.empty() || (pendingUpdateNotice.isShown && !wasAsked)) {
            return false;
        }
        auto* menuScene = CCScene::get();
        if (!menuScene || (!wasAsked && !childByType<MenuLayer>(menuScene))) {
            return false;
        }
        // the panel may have been closed since the button was pressed: never cover a running level
        if (auto* gameLayer = GameManager::get()->m_playLayer; gameLayer && !gameLayer->m_isPaused) {
            return false;
        }
        pendingUpdateNotice.isShown = true;
        auto latestVersion = pendingUpdateNotice.latestVersion;
        AfterflowAlert::open(
            tr("update available"),
            trFormat(tr("v{0} installed, latest is v{1}"), pendingUpdateNotice.installedVersion, pendingUpdateNotice.latestVersion),
            tr("dismiss"), tr("update"),
            [latestVersion](bool isUpdate) {
                if (isUpdate) {
                    startUpdateDownload(latestVersion);
                    return;
                }
                if (auto* menuScene = CCScene::get()) {
                    menuScene->runAction(CCSequence::create(
                        CCDelayTime::create(0.3f),
                        CallFuncExt::create([] { showKeybindIntro(); }),
                        nullptr
                    ));
                }
            }
        );
        return true;
    }

    std::string tagUrlFor(std::string const& version, bool withPrefix) {
        return fmt::format("{}{}{}", RELEASE_URL_PREFIX, withPrefix ? "v" : "", version);
    }

    bool tagPageExists(web::WebResponse const& response) {
        return response.code() == 200;
    }

    void announceUpdate(std::string const& installedVersion, std::string const& latestVersion, bool hasPrefixedTag) {
        auto updateUrlText = tagUrlFor(latestVersion, hasPrefixedTag);
        say("out of date: v{} installed, latest is {}", installedVersion, latestVersion);
        say("update at {}", updateUrlText);
        log::warn("afterflow is out of date: v{} installed, latest is {}", installedVersion, latestVersion);
        log::warn("update at {}", updateUrlText);

        pendingUpdateNotice.installedVersion = installedVersion;
        pendingUpdateNotice.latestVersion = latestVersion;
        pendingUpdateNotice.urlText = updateUrlText;
        bool const wasAsked = g_isManualUpdateCheck;
        finishManualUpdateCheck("", true);
        showUpdatePopup(wasAsked);
    }

    void checkUpdateTag(bool isLoud, std::string const& installedVersion, std::string const& latestVersion) {
        async::spawn(
            web::WebRequest().timeout(asp::Duration::fromSecs(15)).get(tagUrlFor(latestVersion, false)),
            // every UI touch and say() below is queued to the main thread: this
            // callback runs on a web worker, and creating popup nodes (or
            // reading/modifying UI state) off the main thread races the render
            // loop - the silent menu death signature
            [isLoud, installedVersion, latestVersion](web::WebResponse plainResponse) {
                if (tagPageExists(plainResponse)) {
                    geode::queueInMainThread([installedVersion, latestVersion] {
                        announceUpdate(installedVersion, latestVersion, false);
                    });
                    return;
                }
                async::spawn(
                    web::WebRequest().timeout(asp::Duration::fromSecs(15)).get(tagUrlFor(latestVersion, true)),
                    [isLoud, installedVersion, latestVersion](web::WebResponse prefixedResponse) {
                        if (tagPageExists(prefixedResponse)) {
                            geode::queueInMainThread([installedVersion, latestVersion] {
                                announceUpdate(installedVersion, latestVersion, true);
                            });
                            return;
                        }
                        geode::queueInMainThread([latestVersion] {
                            finishManualUpdateCheck(trFormat(tr("v{0} is not ready yet"), latestVersion), false);
                        });
                        if (isLoud) {
                            geode::queueInMainThread([latestVersion] {
                                say("version check: v{} is in version.txt but the tag is not pushed yet, not showing an update", latestVersion);
                            });
                        }
                        log::info("afterflow update held back, no tag for v{} yet", latestVersion);
                    }
                );
            }
        );
    }

    void checkForUpdates(bool isLoud) {
        static bool hasChecked = false;
        static auto lastCheckTime = std::chrono::steady_clock::now() - std::chrono::minutes(11);
        auto currentTime = std::chrono::steady_clock::now();
        if (!g_isManualUpdateCheck && hasChecked && currentTime - lastCheckTime < std::chrono::minutes(10)) {
            return;
        }
        hasChecked = true;
        lastCheckTime = currentTime;

        auto installedVersion = cleanVersion(Mod::get()->getVersion().toVString());
        async::spawn(
            web::WebRequest().timeout(asp::Duration::fromSecs(15)).get(VERSION_URL),
            // say() touches UI/settings state: this callback runs on a web
            // worker, so every say() is queued to the main thread (the
            // download callbacks below already do this)
            [isLoud, installedVersion](web::WebResponse webResponse) {
                auto const checkFailed = [] {
                    geode::queueInMainThread([] { finishManualUpdateCheck(tr("update check failed"), false); });
                };
                if (!webResponse.ok()) {
                    checkFailed();
                    if (isLoud) {
                        int code = webResponse.code();
                        geode::queueInMainThread([code, installedVersion] {
                            say("version check failed (http {}), installed v{}", code, installedVersion);
                        });
                    }
                    return;
                }

                auto responseBody = webResponse.string();
                if (!responseBody.isOk()) {
                    checkFailed();
                    if (isLoud) {
                        geode::queueInMainThread([] {
                            say("version check failed: empty response");
                        });
                    }
                    return;
                }

                auto latestVersion = cleanVersion(responseBody.unwrap());
                if (latestVersion.empty()) {
                    checkFailed();
                    if (isLoud) {
                        geode::queueInMainThread([] {
                            say("version check: version.txt is empty");
                        });
                    }
                    return;
                }

                if (!isNewerVersion(latestVersion, installedVersion)) {
                    geode::queueInMainThread([installedVersion] {
                        finishManualUpdateCheck(trFormat(tr("up to date (v{0})"), installedVersion), true);
                    });
                    if (isLoud) {
                        geode::queueInMainThread([installedVersion] {
                            say("version check: up to date (v{})", installedVersion);
                        });
                    }
                    return;
                }

                checkUpdateTag(isLoud, installedVersion, latestVersion);
            }
        );
    }

    void checkForUpdatesNow() {
        if (g_isManualUpdateCheck) {
            return;
        }
        g_isManualUpdateCheck = true;
        // longer than the requests may take, so it stays until the answer replaces it
        showPanelStatus(tr("checking for updates..."), true, 60.f);
        checkForUpdates(true);
    }

#ifdef _WIN32

    std::filesystem::path windowsPowerShellExecutablePath() {
        wchar_t systemDirectory[MAX_PATH] = {};
        UINT systemDirectoryLength = GetSystemDirectoryW(systemDirectory, MAX_PATH);
        if (systemDirectoryLength > 0 && systemDirectoryLength < MAX_PATH) {
            auto powerShellPath = std::filesystem::path(systemDirectory) / "WindowsPowerShell" / "v1.0" / "powershell.exe";
            std::error_code errorCode;
            if (std::filesystem::exists(powerShellPath, errorCode)) {
                return powerShellPath;
            }
        }

        for (auto const* executableName : { L"powershell.exe", L"pwsh.exe" }) {
            wchar_t foundPath[MAX_PATH] = {};
            DWORD foundLength = SearchPathW(nullptr, executableName, nullptr, MAX_PATH, foundPath, nullptr);
            if (foundLength > 0 && foundLength < MAX_PATH) {
                return std::filesystem::path(foundPath);
            }
        }

        return {};
    }

    void bringWindowsTerminalToFront(HWND terminalWindow) {
        if (!terminalWindow) {
            return;
        }
        if (IsIconic(terminalWindow)) {
            ShowWindow(terminalWindow, SW_RESTORE);
        }
        else {
            ShowWindow(terminalWindow, SW_SHOW);
        }
        SetWindowPos(
            terminalWindow,
            HWND_TOPMOST,
            0,
            0,
            0,
            0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW
        );
        SetForegroundWindow(terminalWindow);
    }

    void focusWindowsTerminalWhenReady(DWORD processId) {
        std::thread([processId] {
            for (int attempt = 0; attempt < 50; ++attempt) {
                Sleep(100);
                HWND terminalWindow = FindWindowW(nullptr, L"Afterflow");
                if (!terminalWindow) {
                    continue;
                }
                DWORD windowProcessId = 0;
                GetWindowThreadProcessId(terminalWindow, &windowProcessId);
                if (windowProcessId == processId) {
                    bringWindowsTerminalToFront(terminalWindow);
                    return;
                }
            }
        }).detach();
    }

    void monitorWindowsTerminalProcess(DWORD processId) {
        std::thread([processId] {
            HANDLE processHandle = OpenProcess(
                SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId
            );
            if (!processHandle) {
                return;
            }
            DWORD waitResult = WaitForSingleObject(processHandle, 30000);
            CloseHandle(processHandle);
            if (waitResult != WAIT_OBJECT_0) {
                return;
            }

            std::ifstream errorFile(windowsTerminalErrorPath());
            std::string errorLine;
            if (!std::getline(errorFile, errorLine) || errorLine.empty()) {
                return;
            }
            log::warn("terminal process exited: {}", errorLine);
            geode::queueInMainThread([errorLine] {
                say("terminal failed to open: {}", errorLine);
            });
        }).detach();
    }

    bool launchWindowsTerminal() {
        writeWindowsTerminalPowerShell();

        auto powerShellPath = windowsPowerShellExecutablePath();
        if (powerShellPath.empty()) {
            log::warn("could not find powershell.exe or pwsh.exe");
            return false;
        }

        auto scriptPath = windowsTerminalPowerShellPath();
        std::error_code errorCode;
        if (!std::filesystem::exists(scriptPath, errorCode)) {
            log::warn("terminal script was not created: {}", scriptPath.string());
            return false;
        }

        auto commandLine = L"\"" + powerShellPath.wstring()
            + L"\" -NoLogo -NoProfile -STA -ExecutionPolicy Bypass -File \""
            + scriptPath.wstring() + L"\"";
        auto workingDirectory = scriptPath.parent_path().wstring();

        STARTUPINFOW startupInfo = {};
        startupInfo.cb = sizeof(startupInfo);
        PROCESS_INFORMATION processInfo = {};
        BOOL created = CreateProcessW(
            powerShellPath.c_str(),
            commandLine.data(),
            nullptr,
            nullptr,
            FALSE,
            CREATE_NO_WINDOW,
            nullptr,
            workingDirectory.empty() ? nullptr : workingDirectory.c_str(),
            &startupInfo,
            &processInfo
        );
        if (!created) {
            log::warn("could not start powershell terminal (error {})", GetLastError());
            return false;
        }

        {
            std::ofstream pidFile(windowsTerminalPidPath(), std::ios::trunc);
            if (pidFile) {
                pidFile << processInfo.dwProcessId;
            }
        }

        log::info("started terminal process {}", processInfo.dwProcessId);
        focusWindowsTerminalWhenReady(processInfo.dwProcessId);
        monitorWindowsTerminalProcess(processInfo.dwProcessId);
        CloseHandle(processInfo.hThread);
        CloseHandle(processInfo.hProcess);
        return true;
    }

    bool launchWindowsTerminalWithWScript() {
        writeWindowsTerminalScript();

        auto scriptPath = windowsTerminalScriptPath();
        std::error_code errorCode;
        if (!std::filesystem::exists(scriptPath, errorCode)) {
            log::warn("terminal launcher was not created: {}", scriptPath.string());
            return false;
        }

        auto workingDirectory = scriptPath.parent_path().wstring();
        auto parameters = L"\"" + scriptPath.wstring() + L"\"";
        auto shellResult = ShellExecuteW(
            nullptr,
            L"open",
            L"wscript.exe",
            parameters.c_str(),
            workingDirectory.empty() ? nullptr : workingDirectory.c_str(),
            SW_HIDE
        );
        auto shellResultCode = reinterpret_cast<INT_PTR>(shellResult);
        if (shellResultCode <= 32) {
            log::warn("could not open terminal launcher (shell execute returned {})", shellResultCode);
            return false;
        }
        return true;
    }

    bool windowsTerminalRunning() {
        std::ifstream inputFile(windowsTerminalPidPath());
        unsigned long processId = 0;
        if (!(inputFile >> processId) || processId == 0) {
            return false;
        }

        HANDLE processHandle = OpenProcess(
            PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, static_cast<DWORD>(processId)
        );
        if (!processHandle) {
            std::error_code processErrorCode;
            std::filesystem::remove(windowsTerminalPidPath(), processErrorCode);
            return false;
        }

        DWORD waitResult = WaitForSingleObject(processHandle, 0);
        wchar_t imagePath[MAX_PATH] = {};
        DWORD imagePathLength = MAX_PATH;
        bool hasImagePath = QueryFullProcessImageNameW(processHandle, 0, imagePath, &imagePathLength) != 0;
        CloseHandle(processHandle);

        std::wstring processName(imagePath, hasImagePath ? imagePathLength : 0);
        for (auto& character : processName) {
            character = static_cast<wchar_t>(std::towlower(character));
        }
        bool isPowerShellProcess = processName.find(L"powershell.exe") != std::wstring::npos
            || processName.find(L"pwsh.exe") != std::wstring::npos;
        if (waitResult == WAIT_TIMEOUT && isPowerShellProcess) {
            return true;
        }

        std::error_code cleanupErrorCode;
        std::filesystem::remove(windowsTerminalPidPath(), cleanupErrorCode);
        return false;
    }

    // the "Afterflow" window only counts as ours when it belongs to the PID in our
    // pid file: title-only matching would bring-to-front/close windows from previous
    // sessions (or any unrelated app the user titled Afterflow)
    HWND windowsTerminalWindow() {
        HWND window = FindWindowW(nullptr, L"Afterflow");
        if (!window) {
            return nullptr;
        }
        std::ifstream inputFile(windowsTerminalPidPath());
        unsigned long processId = 0;
        if (!(inputFile >> processId) || processId == 0) {
            return nullptr;
        }
        DWORD windowProcessId = 0;
        GetWindowThreadProcessId(window, &windowProcessId);
        return windowProcessId == static_cast<DWORD>(processId) ? window : nullptr;
    }
#endif

#ifdef GEODE_IS_MACOS
    bool macTerminalRunning() {
        std::ifstream inputFile(macTerminalPidPath());
        long processId = 0;
        if (!(inputFile >> processId) || processId <= 0) {
            return false;
        }
        if (kill(static_cast<pid_t>(processId), 0) != 0) {
            std::error_code errorCode;
            std::filesystem::remove(macTerminalPidPath(), errorCode);
            return false;
        }
        // kill(pid,0) also succeeds for zombies and reused PIDs: confirm the process
        // command line is actually our viewer script before trusting the pid file
        std::string command = "ps -p " + std::to_string(processId) + " -o command= 2>/dev/null";
        FILE* pipe = popen(command.c_str(), "r");
        if (!pipe) {
            return true;
        }
        std::string arguments;
        char buffer[512] = {};
        while (std::fgets(buffer, sizeof(buffer), pipe)) {
            arguments += buffer;
        }
        pclose(pipe);
        if (arguments.find("afterflow") == std::string::npos) {
            std::error_code errorCode;
            std::filesystem::remove(macTerminalPidPath(), errorCode);
            return false;
        }
        return true;
    }
#endif

    void closeTerminal() {
        if (isMobileHost()) {
            return;
        }
        if (hostOS() == HostOS::Linux) {
            ensureWineRuntimeDir();
            auto closePath = wineRuntimeDir() / "close";
            std::ofstream closeFile(closePath, std::ios::trunc);
            if (closeFile) {
                closeFile << "close\n";
            }
            else {
                log::warn("could not write terminal close trigger {}", closePath.string());
            }

            std::error_code errorCode;
            std::filesystem::remove(wineRuntimeDir() / "open-kitty", errorCode);
            return;
        }

        if (hostOS() == HostOS::Mac) {
#ifdef GEODE_IS_MACOS
            if (!macTerminalRunning()) {
                return;
            }
            std::ofstream closeFile(macTerminalClosePath(), std::ios::trunc);
            if (closeFile) {
                closeFile << "close\n";
            }
            else {
                log::warn("could not write terminal close trigger");
            }
#endif
            return;
        }

#ifdef _WIN32
        if (windowsTerminalRunning()) {
            std::ofstream closeFile(windowsTerminalClosePath(), std::ios::trunc);
            if (closeFile) {
                closeFile << "close\n";
            }
            else {
                log::warn("could not write terminal close trigger");
            }
            // only ever close our own window (pid-checked), never a title lookalike
            if (HWND terminalWindow = windowsTerminalWindow()) {
                PostMessageW(terminalWindow, WM_CLOSE, 0, 0);
            }
        }
#endif
    }

    void toggleTerminal() {
        if (!isTerminalEnabled()) {
            log::info("terminal toggle ignored (disabled)");
            return;
        }

        std::error_code errorCode;
        if (!std::filesystem::exists(terminalScriptPath(), errorCode)) {
            writeTerminalScript();
        }

        if (hostOS() == HostOS::Linux) {
            ensureWineRuntimeDir();
            std::error_code cleanupErrorCode;
            std::filesystem::remove(wineRuntimeDir() / "close", cleanupErrorCode);

            auto openTriggerPath = wineRuntimeDir() / "open-kitty";
            std::ofstream triggerFile(openTriggerPath, std::ios::trunc);
            if (triggerFile) {
                triggerFile << "toggle\n";
                log::info("wrote kitty trigger {}", openTriggerPath.string());
            }
            else {
                log::warn("could not write kitty trigger {}", openTriggerPath.string());
            }
            return;
        }

        if (hostOS() == HostOS::Mac) {
#ifdef GEODE_IS_MACOS
            ensureMacRuntimeDir();
            if (macTerminalRunning()) {
                std::ofstream closeFile(macTerminalClosePath(), std::ios::trunc);
                if (closeFile) {
                    closeFile << "close\n";
                }
                else {
                    log::warn("could not write terminal close trigger");
                }
                return;
            }

            // clear any stale close trigger first: the script reads it on startup
            // and exits immediately, which reads as "the button does nothing"
            std::filesystem::remove(macTerminalClosePath(), errorCode);
            auto command = "/usr/bin/open -a Terminal " + shellQuote(terminalScriptPath().string());
            int openResult = std::system(command.c_str());
            if (openResult != 0) {
                log::warn("could not open terminal launcher (open returned {})", openResult);
            }
#else
            log::warn("mac terminal is only available on macos");
#endif
            return;
        }

#ifdef _WIN32
        if (HWND terminalWindow = windowsTerminalWindow()) {
            if (GetForegroundWindow() != terminalWindow) {
                bringWindowsTerminalToFront(terminalWindow);
                return;
            }
            closeTerminal();
            return;
        }

        if (windowsTerminalRunning()) {
            // process is up but its window has not appeared yet: a press this soon
            // means "open it", and killing it here left nothing on screen at all
            return;
        }

        if (!launchWindowsTerminal() && !launchWindowsTerminalWithWScript()) {
            say("terminal failed to open");
        }
#else
        log::warn("terminal is not available on this platform");
#endif
    }

    bool isGhost(PlayerObject* playerObject) {
        return playerObject && (playerObject == state.ghostPlayer1 || playerObject == state.ghostPlayer2);
    }

    void resetPending() {
        state.queuedInputs.clear();
        state.inputShiftTicks = 0;
        state.waveNextShiftTicks = 0;
        state.releaseShiftTicks = 0;
        state.orbHoldFloorTicks = -1;
        state.orbPressDeliveredTick = -1;
        state.isHoldingForOrb = false;
        state.orbAlignedHoldTicks = -1;
        state.rapidInputTicks = 0;
        state.ticksSinceInput = 999;
        state.retapTick = -1;
    }

    // tuning that came in through the config import. readSettings runs on every level entry, so
    // the values are saved and laid over the defaults there instead of living only in state
    void loadImportedTuning() {
        auto* mod = Mod::get();
        auto load = [mod](char const* key, int& value, int low, int high) {
            value = std::clamp(mod->getSavedValue<int>(key, value), low, high);
        };
        load("tuning-ground-horizon", state.groundHorizonTicks, 48, 240);
        load("tuning-wave-horizon", state.waveHorizonTicks, 20, 160);
        load("tuning-spam-gap", state.spamGapTicks, 4, 40);
        load("tuning-auto-release-window", state.autoReleaseWindowTicks, 1, 32);
        load("tuning-orb-window", state.orbWindowTicks, 1, 64);
        load("tuning-ship-max-delay", state.shipMaxDelayTicks, 0, 16);
        load("tuning-ship-spam-gap", state.shipSpamGapTicks, 2, 40);
    }

    void saveImportedTuning() {
        auto* mod = Mod::get();
        mod->setSavedValue<int>("tuning-ground-horizon", state.groundHorizonTicks);
        mod->setSavedValue<int>("tuning-wave-horizon", state.waveHorizonTicks);
        mod->setSavedValue<int>("tuning-spam-gap", state.spamGapTicks);
        mod->setSavedValue<int>("tuning-auto-release-window", state.autoReleaseWindowTicks);
        mod->setSavedValue<int>("tuning-orb-window", state.orbWindowTicks);
        mod->setSavedValue<int>("tuning-ship-max-delay", state.shipMaxDelayTicks);
        mod->setSavedValue<int>("tuning-ship-spam-gap", state.shipSpamGapTicks);
        (void)mod->saveData();
    }

    void readSettings() {
        state.smartEnabled = true;
        state.budgetMilliseconds = 8.0;
        state.automaticBudget = false;
        state.practiceModeOnly = false;
        state.groundHorizonTicks = 130;
        state.waveHorizonTicks = 65;
        state.assumeOrbHits = true;
        state.orbClickEnabled = true;
        state.tryBothOrbCandidates = true;
        state.avoidMovingObjects = false;
        state.autoReleaseEnabled = false;
        state.autoReleaseWindowTicks = 6;
        state.driftCheckEnabled = false;
        state.spamGapTicks = 16;
        state.orbAlignEnabled = true;
        state.orbTimingEnabled = true;
        state.orbAlignToGround = false;
        state.fullSimulationState = true;
        state.learningEnabled = false;
        state.robotSmartEnabled = true;
        state.spiderSmartEnabled = true;
        state.ufoSmartEnabled = true;
        state.ballSmartEnabled = true;
        state.swingSmartEnabled = true;
        state.trainingMode = false;
        state.perLevelStats = false;
        state.heatmapEnabled = false;
        state.moreTimeEnabled = false;
        state.dashAutoReleaseEnabled = false;
        state.performanceLogEnabled = false;
        state.shipBufferEnabled = true;
        state.lateCrashTicks = 90;
        state.robustSaveMode = false;
        state.ignoreTouchingObjects = true;
        state.deathLogEnabled = false;
        state.explainEnabled = false;
        state.lowLatencyMode = false;
        state.predictMovingObjects = false;
        state.shipMaxDelayTicks = 4;
        state.shipSpamGapTicks = 6;
        state.clickBetweenFramesSync = true;
        state.robotAutoReleaseEnabled = false;
        state.autoNormalRunsEnabled = false;
        state.waveVersion46Mode = false;
        state.waveMarginEnabled = true;
        state.orbWindowTicks = 10;
        state.performanceMode = false;
        state.userBudgetMilliseconds = 8.0;
        state.wasAutoReleased = false;
        loadImportedTuning();
    }

    void clickBudget() {
        double budgetScale = std::clamp(static_cast<double>(stepScale()), 1.0, 3.0);
        double budgetMilliseconds = state.userBudgetMilliseconds * budgetScale;
        if (state.automaticBudget) {
            auto* cocosDirector = CCDirector::get();
            double frameInterval = cocosDirector->getAnimationInterval() * 1000.0;
            double frameDuration = cocosDirector->getDeltaTime() * 1000.0;
            if (frameInterval > 0.0 && frameDuration > std::max(frameInterval * 2.0, 20.0)) {
                budgetMilliseconds = std::min(budgetMilliseconds, 4.0 * budgetScale);
            }
        }
        state.budgetMilliseconds = budgetMilliseconds;
    }

    void applyStage() {
        if (state.stageIndex >= 0 && state.stageIndex < STAGE_TABLE_SIZE) {
            auto const& stageDefinition = STAGE_TABLE[state.stageIndex];
            state.isEnabled = stageDefinition.isEnabled;
            state.ticksAllModes = stageDefinition.ticksAllModes;
            state.ticksWaveMode = stageDefinition.ticksWaveMode;
        } else if (auto* custom = customStageFor(state.stageIndex)) {
            state.isEnabled = true;
            state.ticksAllModes = custom->ticksAll;
            state.ticksWaveMode = custom->ticksWave;
        } else {
            state.isEnabled = true;
            state.ticksAllModes = 2;
            state.ticksWaveMode = 2;
        }
    }

    std::string stageText() {
        if (!state.isEnabled) {
            return "off (raw input)";
        }
        return fmt::format("{}t all / {}t wave", state.ticksAllModes, state.ticksWaveMode);
    }

    std::string stageBanner() {
        if (!state.isEnabled) {
            return tr("stage off (100% raw input)");
        }
        // the numbers stay in the sentence, so the whole line is one translated format string
        // and every language can put the stage number and the tick counts where it wants them
        auto const* custom = customStageFor(state.stageIndex);
        auto const stageNumber = custom && !custom->name.empty() ? custom->name : std::to_string(state.stageIndex + 1);
        auto const ticksAll = std::to_string(state.ticksAllModes);
        auto const ticksWave = std::to_string(state.ticksWaveMode);
        auto const framesAll = fmt::format("{:g}", state.ticksAllModes / 4.f);
        auto const framesWave = fmt::format("{:g}", state.ticksWaveMode / 4.f);
        auto const format = tr("stage {0}: {1} ticks all | {2} ticks wave ({3}f all | {4}f wave @ 60fps)");
        return trFormat(format, stageNumber, ticksAll, ticksWave, framesAll, framesWave);
    }

    constexpr float DECK_WIDTH = 700.f;
    constexpr float DECK_HEIGHT = 460.f;
    constexpr float DECK_RADIUS = 12.f;
    constexpr float MARGIN = 24.f;
    // the rail owns the left 96pt of the deck, so the content column starts at 112
    constexpr float CONTENT_X = 112.f;
    constexpr float CONTENT_WIDTH = 564.f;
    constexpr float CONTENT_RIGHT = CONTENT_X + CONTENT_WIDTH;

    constexpr float HEADER_Y = 428.f;
    constexpr float STATUS_HEIGHT = 28.f;

    constexpr int TAB_COUNT = 5;
    constexpr float TAB_LABEL_Y = 352.f;
    // the tab names are the loudest text in the deck, so they set its size: the layout pass
    // used to pin them at scale 1, which both blew them up and made them ignore the font
    // scale setting entirely
    constexpr float TAB_LABEL_SCALE = 0.44f;
    constexpr float TAB_UNDERLINE_Y = 366.f;
    constexpr float TAB_HIT_HEIGHT = 64.f;
    constexpr float TAB_SLOT_WIDTH = 72.f;
    constexpr float TAB_DRAG_SLOP = 9.f;
    // rail slot 0 centre y; slots descend 72pt apart (352, 280, 208, 136)
    constexpr float TAB_SLOT_TOP_Y = 352.f;
    constexpr float TAB_SLOT_STEP = 72.f;
    constexpr float TAB_HOME_Y = 426.f;

    constexpr float CARD_TOP = 350.f;
    constexpr float CARD_BOTTOM = 76.f;
    constexpr float CARD_HEIGHT = CARD_TOP - CARD_BOTTOM;
    constexpr float CARD_RADIUS = 8.f;

    constexpr float LOG_X = CONTENT_X;
    constexpr float LOG_Y = CARD_BOTTOM;
    constexpr float LOG_WIDTH = CONTENT_WIDTH;
    constexpr float LOG_HEIGHT = CARD_HEIGHT;
    constexpr float LOG_HEADER_Y = 384.f;
    constexpr float SETTINGS_HEADER_Y = 384.f;
    // the title of a page is a caption, not a heading: the tab bar already shows the word
    constexpr float PAGE_TITLE_SCALE = 0.42f;
    // entries are wrapped instead of being cut off with ellipses; the pane scrolls by
    // wrapped row so long events stay complete and every entry remains reachable
    constexpr int LOG_PANE_ROW_COUNT = 10;
    constexpr float LOG_PANE_LINE_STEP = 22.f;
    constexpr float LOG_PANE_TEXT_SCALE = 0.78f;
    constexpr float LOG_PANE_BOTTOM_Y = 150.f;
    constexpr float LOG_PANE_TEXT_WIDTH = LOG_WIDTH - 52.f;

    constexpr float STAGE_NAME_Y = 340.f;
    constexpr float STAGE_META_Y = 302.f;

    constexpr float STAGE_TRACK_X = CONTENT_X;
    constexpr float STAGE_TRACK_Y = 238.f;
    constexpr float STAGE_TRACK_WIDTH = CONTENT_WIDTH;
    constexpr float STAGE_TRACK_HEIGHT = 44.f;
    constexpr float STAGE_TRACK_PADDING = 0.f;
    constexpr float STAGE_TRACK_GAP = 3.f;
    float stageSlotWidth() {
        int count = stageTotalCount();
        if (count < 1) { count = 1; }
        return (STAGE_TRACK_WIDTH - STAGE_TRACK_PADDING * 2.f
            - STAGE_TRACK_GAP * static_cast<float>(count - 1)) / static_cast<float>(count);
    }
    constexpr float STAGE_CELL_HEIGHT = 44.f;
    constexpr float STAGE_LABEL_Y = STAGE_TRACK_Y + STAGE_TRACK_HEIGHT * 0.5f;

    constexpr float STAGE_TIMING_ALL_Y = 184.f;
    constexpr float STAGE_TIMING_WAVE_Y = 116.f;
    constexpr float STAGE_HINT_Y = 48.f;
    constexpr float STAGE_BAR_X = CONTENT_X;
    constexpr float STAGE_BAR_WIDTH = CONTENT_WIDTH;
    constexpr float STAGE_BAR_ALL_Y = 156.f;
    constexpr float STAGE_BAR_WAVE_Y = 88.f;

    constexpr float TICK_BTN_W = 44.f;
    constexpr float TICK_BTN_H = 32.f;
    constexpr float TICK_BTN_X[4] = { 226.f, 276.f, 406.f, 456.f };
    constexpr float TICK_VALUE_X = 330.f;
    constexpr float TICK_VALUE_W = 72.f;
    constexpr float TICK_LABEL_MAX_WIDTH = 110.f;

    constexpr float COPY_X = CONTENT_RIGHT - 84.f;
    constexpr float COPY_Y = SETTINGS_HEADER_Y - 16.f;
    constexpr float COPY_WIDTH = 74.f;
    constexpr float COPY_HEIGHT = 32.f;

    constexpr float LOG_EXPAND_WIDTH = 86.f;
    constexpr float LOG_EXPAND_X = COPY_X - 10.f - LOG_EXPAND_WIDTH;
    constexpr float LOG_EXPAND_HEIGHT = COPY_HEIGHT;
    constexpr float LOG_PANE_TOP = 360.f;
    constexpr float LOG_PANE_BOTTOM = 122.f;
    constexpr float LOG_BOTTOM_MARGIN = 46.f;

    constexpr int LOG_VIEW_ROW_COUNT = 16;
    constexpr float LOG_VIEW_ROW_STEP = 21.f;
    constexpr float LOG_VIEW_LINE_SCALE = 0.62f;
    constexpr float LOG_VIEW_CARD_X = 14.f;
    constexpr float LOG_VIEW_CARD_Y = 14.f;
    constexpr float LOG_VIEW_CARD_WIDTH = DECK_WIDTH - 28.f;
    constexpr float LOG_VIEW_CARD_HEIGHT = DECK_HEIGHT - 28.f;

    constexpr float DISMISS_X = CONTENT_RIGHT - 34.f;
    constexpr float DISMISS_Y = HEADER_Y - 17.f;
    constexpr float DISMISS_WIDTH = 34.f;
    constexpr float DISMISS_HEIGHT = 34.f;

    constexpr int CLASSIC_THEME_COUNT = 15;
    constexpr int GRADIENT_THEME_COUNT = 10;
    constexpr int SEASONAL_THEME_COUNT = 5;
    constexpr int THEME_COUNT = CLASSIC_THEME_COUNT + GRADIENT_THEME_COUNT + SEASONAL_THEME_COUNT;
    // no longer offered, but still known, so a panel that uses one keeps its gradient and name
    constexpr int RETIRED_THEME_COUNT = 6;
    constexpr int THEMES_PER_ROW = 8;
    constexpr int THEME_ROW_COUNT = (THEME_COUNT + THEMES_PER_ROW - 1) / THEMES_PER_ROW;
    // one strip of colour dots for the classic themes, a glowing gradient strip below it and the
    // seasonal strip under that. the hit boxes are exactly one row tall, so they never overlap
    constexpr float SWATCH_PITCH = 37.f;
    constexpr float SWATCH_RADIUS = 7.f;
    constexpr float SWATCH_HIT = 28.f;
    constexpr float SWATCH_ROW_STEP = 26.f;
    constexpr float SWATCH_X = 132.f;
    constexpr float SWATCH_Y = 136.f;
    constexpr float GRADIENT_SWATCH_RADIUS = 8.5f;
    constexpr float GRADIENT_SWATCH_Y = SWATCH_Y - SWATCH_ROW_STEP;
    constexpr float SEASONAL_SWATCH_Y = GRADIENT_SWATCH_Y - SWATCH_ROW_STEP;
    // the gradient caption sits to the left of its strip, which runs from there to the end of
    // the classic strip above it. the seasonal strip shares its columns
    constexpr float GRADIENT_SWATCH_START_X = CONTENT_X + 84.f;
    constexpr float GRADIENT_CAPTION_WIDTH = 80.f;
    constexpr float GRADIENT_SWATCH_PITCH =
        (SWATCH_X + SWATCH_PITCH * static_cast<float>(CLASSIC_THEME_COUNT - 1) - GRADIENT_SWATCH_START_X)
        / static_cast<float>(GRADIENT_THEME_COUNT - 1);
    constexpr float THEME_LABEL_Y = 161.f;

    constexpr float CREDITS_CARD_WIDTH = 452.f;
    constexpr float CREDITS_CARD_HEIGHT = 380.f;
    constexpr float SETTINGS_ROW_Y[4] = { 344.f, 296.f, 248.f, 200.f };
    // mobile adds the shadow toggle row, so the same four settings rows plus the toggle
    // pack into slightly shorter rows to keep clear of the theme strip and config buttons
    constexpr float SETTINGS_MOBILE_ROW_Y[5] = { 344.f, 306.f, 268.f, 230.f, 192.f };
    constexpr float SETTINGS_ROW_HEIGHT = 42.f;
    constexpr float SETTINGS_MOBILE_ROW_HEIGHT = 34.f;
    // the settings page is a list of small rows and the page title above it is a display
    // font, which is about 1.6x the body font per scale unit, so the rows have to sit well
    // under the title or the page reads as one block of equally loud text
    // the settings page is sized to sit with the rest of the deck: the stage names are 0.58, the
    // buttons elsewhere are 0.62, so the rows and their values match those
    constexpr float SETTINGS_NAME_SCALE = 0.58f;
    constexpr float SETTINGS_VALUE_SCALE = 0.58f;
    constexpr float SETTINGS_STEP_SCALE = 0.56f;
    constexpr float SETTINGS_CAPTION_SCALE = 0.42f;
    constexpr float SETTINGS_BUTTON_SCALE = 0.62f;
    constexpr int SETTINGS_CELL_COUNT = 4;
    constexpr float SETTINGS_CELL_GAP = 10.f;
    constexpr float SETTINGS_CELL_WIDTH = (CONTENT_WIDTH - 32.f - SETTINGS_CELL_GAP) * 0.5f;
    // cells 0 and 1 (panel, font) carry the -/+ steppers, cells 2 (style) and 3 (lang) are plain toggles
    constexpr int SETTINGS_STEP_CELL_COUNT = 2;

    constexpr int MODE_ICON_COUNT = 8;
    constexpr float MODE_ICON_STEP = 32.f;
    constexpr float MODE_ICON_SIZE = 28.f;
    constexpr float MODE_ICON_X =
        CONTENT_X + (CONTENT_WIDTH - MODE_ICON_STEP * static_cast<float>(MODE_ICON_COUNT)) * 0.5f;
    constexpr float MODE_ICON_Y = 240.f;
    constexpr float MODE_TICK_TILE_W = 132.f;
    constexpr float MODE_TICK_TILE_H = 132.f;
    constexpr float MODE_TICK_TILE_GAP = 12.f;
    constexpr float MODE_TICK_ROW_TOP = 348.f;
    constexpr float MODE_TICKS_HINT_Y = 54.f;
    // orb tiles: five across, centered in the content column with a margin on both sides
    // instead of filling it edge to edge, same chrome as the mode tiles
    constexpr float ORB_TILE_W = 106.f;
    constexpr float ORB_TILE_H = 130.f;
    constexpr float ORB_TILE_GAP = 8.5f;
    constexpr float ORB_TILE_ROW_TOP = 348.f;
    constexpr float ORB_TILE_HINT_Y = 54.f;

    constexpr float CONFIG_BUTTON_Y = 53.f;
    constexpr float CONFIG_BUTTON_HEIGHT = 28.f;
    constexpr float CONFIG_BUTTON_X = CONTENT_X;
    constexpr float CONFIG_BUTTON_GAP = 8.f;
    // import, export, tutorial and update share the full content width
    constexpr float CONFIG_BUTTON_WIDTH = (CONTENT_WIDTH - CONFIG_BUTTON_GAP * 3.f) / 4.f;
    constexpr float CONFIG_EXPORT_X = CONFIG_BUTTON_X + CONFIG_BUTTON_WIDTH + CONFIG_BUTTON_GAP;

    constexpr float TERMINAL_Y = 7.f;
    constexpr float TERMINAL_WIDTH = CONFIG_BUTTON_WIDTH;
    constexpr float TERMINAL_HEIGHT = 26.f;
    // bottom-left: the bottom-right corner is taken by the stage tools row and the config row
    constexpr float TERMINAL_X = CONTENT_X;

    ccColor4F color4(int red, int green, int blue, int alpha = 255) {
        return ccc4f(red / 255.f, green / 255.f, blue / 255.f, alpha / 255.f);
    }

    ccColor3B color3(int red, int green, int blue) {
        return ccc3(static_cast<GLubyte>(red), static_cast<GLubyte>(green), static_cast<GLubyte>(blue));
    }

    ccColor4F color4(ccColor3B color, int alpha = 255) {
        return ccc4f(color.r / 255.f, color.g / 255.f, color.b / 255.f, alpha / 255.f);
    }

    ccColor3B hexColor(int rgb) {
        return color3((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
    }

    bool jsonInt(std::string const& json, char const* key, int& out) {
        std::string needle = std::string("\"") + key + "\"";
        size_t pos = json.find(needle);
        if (pos == std::string::npos) {
            return false;
        }
        pos = json.find(':', pos + needle.size());
        if (pos == std::string::npos) {
            return false;
        }
        ++pos;
        while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\n' || json[pos] == '\r')) {
            ++pos;
        }
        bool negative = false;
        if (pos < json.size() && (json[pos] == '-' || json[pos] == '+')) {
            negative = json[pos] == '-';
            ++pos;
        }
        if (pos >= json.size() || !std::isdigit(static_cast<unsigned char>(json[pos]))) {
            return false;
        }
        long long value = 0;
        while (pos < json.size() && std::isdigit(static_cast<unsigned char>(json[pos]))) {
            value = value * 10 + static_cast<long long>(json[pos] - '0');
            ++pos;
            if (value > 10000000) {
                break;
            }
        }
        out = static_cast<int>(negative ? -value : value);
        return true;
    }

    // reads a plain string value made only of the allowed characters; anything else (escapes,
    // a wrong type, an empty string) is treated as if the key was not there
    bool jsonString(std::string const& json, char const* key, char const* allowed, std::string& out) {
        std::string needle = std::string("\"") + key + "\"";
        size_t pos = json.find(needle);
        if (pos == std::string::npos) {
            return false;
        }
        pos = json.find_first_not_of(" \t\r\n", pos + needle.size());
        if (pos == std::string::npos || json[pos] != ':') {
            return false;
        }
        pos = json.find_first_not_of(" \t\r\n", pos + 1);
        if (pos == std::string::npos || json[pos] != '"') {
            return false;
        }
        size_t const end = json.find('"', pos + 1);
        if (end == std::string::npos) {
            return false;
        }
        std::string value = json.substr(pos + 1, end - pos - 1);
        if (value.empty() || value.find_first_not_of(allowed) != std::string::npos) {
            return false;
        }
        out = std::move(value);
        return true;
    }

    struct UITheme {
        char const* name;
        int primary;
        int secondary;
        int surface;
        int text;
        int swatch = 0;
        bool gradient = false;
        bool snow = false;
    };

    UITheme const THEMES[THEME_COUNT + RETIRED_THEME_COUNT] = {
        { "violet",  0x7C4DFF, 0xB79CFF, 0x16161A, 0xE8E9EE },
        { "ocean",   0x3BA3FF, 0x8FD0FF, 0x121820, 0xE6EDF5 },
        { "mint",    0x34D399, 0x8EE8C4, 0x101A17, 0xE4F2EC },
        { "amber",   0xFFB454, 0xFFD79B, 0x1B1712, 0xF4EDE3 },
        { "rose",    0xFF6B8A, 0xFFB3C3, 0x1B1418, 0xF5E8EC },
        { "mono",    0xC9CDD6, 0xF5F6FA, 0x15161A, 0xEDEEF2 },
        { "ice",     0x67D5FF, 0xBFEAFF, 0x101820, 0xE6F1F7 },
        { "sunset",  0xFF8A5B, 0xFFC29E, 0x1C1512, 0xF7EAE2 },
        { "grape",   0xA855F7, 0xD5B4FF, 0x17131F, 0xEFE7F7 },
        { "lime",    0xA3E635, 0xD9F99D, 0x141A10, 0xEAF3DF },
        { "crimson", 0xF43F5E, 0xFF9EB0, 0x1B1115, 0xF5E4E8 },
        { "slate",   0x94A3B8, 0xE2E8F0, 0x151A21, 0xE8EDF3 },
        // the black and white classics are real contrast pairs: black card with a white
        // accent, and white card with a black accent, so their swatches match their names
        { "dark",    0xF4F5F8, 0x9DA6B5, 0x08090C, 0xF4F5F8, 0x0B0C10 },
        { "white",   0x17181D, 0x6E7685, 0xF7F6F2, 0x17181D, 0xFFFFFF },
        { "graphene", 0x8B94A3, 0xC9D1DC, 0x111318, 0xE6EAF0 },
        // glowing gradient row: primary -> secondary sweeps across accents, glass tints,
        // borders, wordmark and swatches
        { "aurora",  0x2AF5A8, 0x7C5CFF, 0x08131A, 0xECFFF8, 0, true },
        { "nebula",  0xFF4FD8, 0x8B5CF6, 0x120A1F, 0xF8E9FF, 0, true },
        { "neon",    0xFF5C8A, 0x38BDF8, 0x130C1A, 0xFFF0F6, 0, true },
        { "solar",   0xFFB21E, 0xFF4D3D, 0x1A1008, 0xFFF4DE, 0, true },
        { "lagoon",  0x22D3EE, 0x3B82F6, 0x07131F, 0xE6F7FF, 0, true },
        { "toxic",   0xA3E635, 0x2DD4BF, 0x0C170D, 0xF1FBDD, 0, true },
        { "candy",   0xF472B6, 0xFBBF24, 0x1A0F17, 0xFFF0F7, 0, true },
        { "gold",    0xFBBF24, 0xFDE68A, 0x191104, 0xFFF7E0, 0, true },
        { "dusk",    0x818CF8, 0xFB923C, 0x141126, 0xF2F0FF, 0, true },
        { "carbon",  0xF4F5F8, 0x8B94A3, 0x101114, 0xF4F5F8, 0, true },
        // seasonal row: gradients too, and snow falls behind the panel's text
        { "christmas",  0xEF4444, 0x22C55E, 0x170C0D, 0xFFF1EE, 0, true, true },
        { "evergreen",  0x2FBF71, 0xFACC15, 0x0A1710, 0xEEFBF1, 0, true, true },
        { "candy cane", 0xFF4D5E, 0xFFF1F2, 0x1C0D11, 0xFFF3F4, 0, true, true },
        { "snowfall",   0x93C5FD, 0xF0F9FF, 0x0C1626, 0xF3F9FF, 0, true, true },
        { "blizzard",   0x60A5FA, 0xA5F3FC, 0x0A1020, 0xEAF4FF, 0, true, true },
        // retired: each was close to another gradient or seasonal theme
        { "ember",   0xFB923C, 0xF43F5E, 0x1A0B09, 0xFFEEE4, 0, true },
        { "prism",   0x34D399, 0x38BDF8, 0x0A1613, 0xECFFF5, 0, true },
        { "cosmic",  0x818CF8, 0xF472B6, 0x0C0E24, 0xEEF0FF, 0, true },
        { "jade",    0x10B981, 0xA3E635, 0x0B1712, 0xECFFF5, 0, true },
        { "bubblegum", 0xF472B6, 0x7DD3FC, 0x190B18, 0xFFF0F9, 0, true },
        { "arctic",  0xBAE6FD, 0x38BDF8, 0x0A1626, 0xF0F9FF, 0, true },
    };

    ccColor3B accentColor() {
        return getUIPrimaryColor();
    }

    // The logo ships as a lavender mark. The purple themes sit right on that color, so
    // tinting the mark with their accent would flatten it: they keep the stock logo art.
    bool themeKeepsStockLogo() {
        ccColor3B const primary = getUIPrimaryColor();
        for (auto const& theme : THEMES) {
            ccColor3B const candidate = hexColor(theme.primary);
            if (candidate.r != primary.r || candidate.g != primary.g || candidate.b != primary.b) {
                continue;
            }
            std::string const name(theme.name);
            return name == "violet" || name == "purple" || name == "grape" || name == "classic";
        }
        return false;
    }

    ccColor3B secondaryColor() {
        return getUISecondaryColor();
    }

    ccColor3B warningColor() {
        return color3(255, 176, 102);
    }

    ccColor3B blendTextColor(float factor) {
        ccColor3B base = getUITextColor();
        return color3(static_cast<int>(base.r * factor), static_cast<int>(base.g * factor), static_cast<int>(base.b * factor));
    }

    ccColor3B mixColor(ccColor3B from, ccColor3B to, float t) {
        t = std::clamp(t, 0.f, 1.f);
        auto blend = [t](unsigned char a, unsigned char b) {
            return static_cast<unsigned char>(static_cast<float>(a) + (static_cast<float>(b) - static_cast<float>(a)) * t);
        };
        return color3(blend(from.r, to.r), blend(from.g, to.g), blend(from.b, to.b));
    }

    bool themeMatchesColors(UITheme const& theme) {
        ccColor3B const primary = getUIPrimaryColor();
        ccColor3B const secondary = getUISecondaryColor();
        ccColor3B const surface = getUISurfaceColor();
        ccColor3B const text = getUITextColor();
        ccColor3B const p = hexColor(theme.primary);
        ccColor3B const s = hexColor(theme.secondary);
        ccColor3B const a = hexColor(theme.surface);
        ccColor3B const t = hexColor(theme.text);
        return p.r == primary.r && p.g == primary.g && p.b == primary.b
            && s.r == secondary.r && s.g == secondary.g && s.b == secondary.b
            && a.r == surface.r && a.g == surface.g && a.b == surface.b
            && t.r == text.r && t.g == text.g && t.b == text.b;
    }

    int activeThemeIndex() {
        for (int index = 0; index < THEME_COUNT + RETIRED_THEME_COUNT; ++index) {
            if (themeMatchesColors(THEMES[index])) {
                return index;
            }
        }
        return -1;
    }

    bool gradientThemeActive() {
        int const index = activeThemeIndex();
        return index >= 0 && THEMES[index].gradient;
    }

    bool snowThemeActive() {
        int const index = activeThemeIndex();
        return index >= 0 && THEMES[index].snow;
    }

    ccColor3B gradientAccentColor(float t) {
        if (!gradientThemeActive()) {
            return accentColor();
        }
        return mixColor(accentColor(), secondaryColor(), t);
    }

    bool lightSurface();
    bool frostedLightSurface();

    ccColor3B softTextColor() {
        // only the light-milk frosted surface needs dark text (scaled-down white would land
        // mid-grey on it); dark frosted keeps the normal light text colours
        if (uiStyle() == UiStyle::Frosted && frostedLightSurface()) {
            return color3(42, 46, 58);
        }
        return blendTextColor(0.68f);
    }

    ccColor3B logTextColor() {
        if (uiStyle() == UiStyle::Frosted && frostedLightSurface()) {
            return color3(30, 34, 44);
        }
        return getUITextColor();
    }

    ccColor3B faintTextColor() {
        if (uiStyle() == UiStyle::Frosted && frostedLightSurface()) {
            return color3(64, 72, 88);
        }
        return blendTextColor(0.46f);
    }

    bool lightSurface() {
        ccColor3B surface = getUISurfaceColor();
        float const luminance = 0.299f * surface.r + 0.587f * surface.g + 0.114f * surface.b;
        return luminance > 145.f;
    }

    // frosted glass is light milk on light surfaces, dark smoke on dark ones. themes whose
    // accent itself is near-white (arctic) count as light too, so they keep the white frosted
    // look their light-blue gradient is built around instead of turning to dark smoke
    bool frostedLightSurface() {
        if (lightSurface()) {
            return true;
        }
        ccColor3B const accent = accentColor();
        float const luminance = 0.299f * accent.r + 0.587f * accent.g + 0.114f * accent.b;
        return luminance > 200.f;
    }

    ccColor4F panelTint(int alpha) {
        return lightSurface() ? color4(0, 0, 0, alpha) : color4(255, 255, 255, alpha);
    }


    ccColor3B onSurfaceStrong() {
        return lightSurface() ? color3(24, 25, 30) : color3(244, 245, 250);
    }

    char const* panelDisplayFont() {
        static char const* font = geode::cocos::fileExistsInSearchPaths("afterflow-display.fnt"_spr) ? "afterflow-display.fnt"_spr : "bigFont.fnt";
        return font;
    }

    char const* panelBodyFont() {
        static char const* font = geode::cocos::fileExistsInSearchPaths("afterflow-body.fnt"_spr) ? "afterflow-body.fnt"_spr : "bigFont.fnt";
        return font;
    }

    // the fonts are generated next to the id table this binary carries (tools/gen-panel-glyphs.py).
    // a package whose fonts predate that table - an install that was never re-extracted, or a build
    // that shipped without the generator - declares none of the moved glyphs, and every translated
    // character would then be looked up and found missing; the two are compared once so that a
    // mismatch reads as english instead of nothing at all
    bool panelFontCarriesGeneratedGlyphs() {
        static bool const carried = [] {
            auto const fonts = { panelBodyFont(), panelDisplayFont() };
            for (auto const* font : fonts) {
                auto* probe = CCLabelBMFont::create("afterflow", font);
                auto* configuration = probe ? probe->getConfiguration() : nullptr;
                auto* characters = configuration ? configuration->getCharacterSet() : nullptr;
                if (!characters) {
                    log::warn("afterflow: could not read the glyph table of {}, staying on english", font);
                    return false;
                }
                for (auto const& slot : afterflow::WIDE_FONT_SLOTS) {
                    auto const id = static_cast<unsigned int>(static_cast<long long>(slot.codepoint) + slot.offset);
                    if (characters->find(id) == characters->end()) {
                        log::warn(
                            "afterflow: {} has no glyph id {} - the bundled fonts are older than this build, staying on english",
                            font, id
                        );
                        return false;
                    }
                }
                auto const glyphs = sizeof(afterflow::WIDE_FONT_SLOTS) / sizeof(afterflow::WIDE_FONT_SLOTS[0]);
                log::info("afterflow: {} carries all {} moved glyphs", font, glyphs);
            }
            return true;
        }();
        return carried;
    }

    // the panel fonts carry every glyph the translations need (tools/gen-panel-glyphs.py), so
    // both scripts draw with the same typeface and metrics - only the encoding differs
    CCLabelBMFont* makeLabel(std::string const& text, bool isDisplay, float scale, ccColor3B color) {
        char const* font = isDisplay ? panelDisplayFont() : panelBodyFont();
        auto* label = CCLabelBMFont::create(uiText(text).c_str(), font);
        if (!label) {
            return nullptr;
        }
        label->setScale(scale * getUIFontScale());
        label->setColor(color);
        if (auto* texture = label->getTexture()) {
            texture->setAntiAliasTexParameters();
        }
        return label;
    }

    CCDrawNode* makeDrawNode() {
        auto* node = CCDrawNode::create();
        if (node) {
            node->setBlendFunc({ GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA });
        }
        return node;
    }

    // The logo ships as a single lavender app icon. Tinting it in a shader keeps
    // one PNG but lets it follow the active theme (including a live theme switch or
    // a custom accent color) instead of baking a recolored copy per theme.
    // cocos declares the CC_ matrices itself in front of every shader it compiles
    char const* const LOGO_VERTEX =
        "attribute vec4 a_position;\n"
        "attribute vec2 a_texCoord;\n"
        "attribute vec4 a_color;\n"
        "#ifdef GL_ES\n"
        "varying mediump vec2 v_texCoord;\n"
        "varying mediump vec4 v_color;\n"
        "#else\n"
        "varying vec2 v_texCoord;\n"
        "varying vec4 v_color;\n"
        "#endif\n"
        "void main() {\n"
        "  gl_Position = CC_MVPMatrix * a_position;\n"
        "  v_texCoord = a_texCoord;\n"
        "  v_color = a_color;\n"
        "}\n";

    // the art is a light mark on a dark tile, so brightness separates the two
    char const* const LOGO_FRAGMENT =
        "#ifdef GL_ES\nprecision mediump float;\n#endif\n"
        "varying vec2 v_texCoord;\n"
        "varying vec4 v_color;\n"
        "uniform sampler2D CC_Texture0;\n"
        "uniform vec3 u_tint;\n"
        "uniform float u_premultiplied;\n"
        "void main() {\n"
        "  vec4 texel = texture2D(CC_Texture0, v_texCoord);\n"
        "  float lum = max(texel.r, max(texel.g, texel.b)) / max(texel.a, 0.01);\n"
        "  float shade = mix(0.10, 1.0, smoothstep(0.12, 0.68, lum));\n"
        "  float alpha = texel.a * v_color.a;\n"
        "  gl_FragColor = vec4(u_tint * shade * mix(1.0, alpha, u_premultiplied), alpha);\n"
        "}\n";

    // building the program is queued onto a main thread tick and never done from a constructor:
    // the logo is built while the deck is, which on a launch lands at the end of the loading bar
    bool g_logoShaderBuilt = false;
    bool g_logoShaderRequested = false;

    bool logoShaderReady();
    void requestLogoShader();

    CCGLProgram* logoShader() {
        static CCGLProgram* program = nullptr;
        static bool tried = false;
        if (tried) {
            return program;
        }
        tried = true;

        auto* candidate = new CCGLProgram();
        bool const initialised = candidate->initWithVertexShaderByteArray(LOGO_VERTEX, LOGO_FRAGMENT);
        bool linked = false;
        if (initialised) {
            candidate->addAttribute(kCCAttributeNamePosition, kCCVertexAttrib_Position);
            candidate->addAttribute(kCCAttributeNameTexCoord, kCCVertexAttrib_TexCoords);
            candidate->addAttribute(kCCAttributeNameColor, kCCVertexAttrib_Color);
            linked = candidate->link();
        }
        if (linked) {
            candidate->use();
            candidate->updateUniforms();
            // a linked program keeps every uniform it declares, active or not, so the tint one is
            // always there to set; a link failure keeps the stock colours
            program = candidate;
            program->retain();
            candidate->release();
            return program;
        }
        log::warn("afterflow: logo tint shader unavailable, keeping the stock logo colors");
        candidate->release();
        return nullptr;
    }

    bool logoShaderReady() {
        return g_logoShaderBuilt;
    }

    void requestLogoShader() {
        if (g_logoShaderRequested || g_logoShaderBuilt) {
            return;
        }
        g_logoShaderRequested = true;
        Loader::get()->queueInMainThread([] {
            logoShader();
            g_logoShaderBuilt = true;
        });
    }

    // CCSprite that recolors the logo art to the theme accent every frame it draws.
    class ThemedLogo : public CCSprite {
    public:
        static ThemedLogo* create() {
            auto* node = new ThemedLogo();
            if (node && node->init()) {
                node->autorelease();
                return node;
            }
            CC_SAFE_DELETE(node);
            return nullptr;
        }

        bool init() override {
            if (!CCSprite::initWithFile("afterflow-logo.png"_spr)) {
                return false;
            }
            // the tint program is not built here. this node is constructed while the deck is being
            // built, which on a launch is right as the menu comes up, and compiling a shader in
            // that window is what has taken ios down before; a main thread tick builds it and the
            // logo keeps the stock colours for the frame or two until then (see ensureLogoShader)
            requestLogoShader();
            return true;
        }

        void onEnter() override {
            CCSprite::onEnter();
            if (!m_hasShader && logoShaderReady()) {
                adoptLogoShader();
            }
        }

        bool adoptsReadyShader() const {
            return !m_hasShader && logoShaderReady();
        }

        void draw() override {
            // a tick may have finished the program since onEnter
            if (adoptsReadyShader()) {
                adoptLogoShader();
            }
            bool const keepsStock = themeKeepsStockLogo();
            // the tint shader ignores the vertex colour and always recolors, so the themes that
            // keep the stock art draw with the ordinary sprite shader
            auto* wanted = m_hasShader && !keepsStock ? logoShader() : m_stockProgram;
            if (wanted && getShaderProgram() != wanted) {
                setShaderProgram(wanted);
            }
            if (m_hasShader && !keepsStock) {
                setColor(ccColor3B(255, 255, 255));
                ccColor3B const accent = accentColor();
                GLfloat tint[3] = { accent.r / 255.f, accent.g / 255.f, accent.b / 255.f };
                auto* program = getShaderProgram();
                program->use();
                program->setUniformLocationWith3fv(m_tintLocation, tint, 1);
                // the blend mode decides whether the colour has to carry the alpha already
                program->setUniformLocationWith1f(m_premultipliedLocation, getBlendFunc().src == GL_ONE ? 1.f : 0.f);
            }
            else {
                // no shader on this driver (or not built yet): tint through the vertex colour
                setColor(keepsStock ? ccColor3B(255, 255, 255) : accentColor());
            }
            CCSprite::draw();
        }

    private:
        void adoptLogoShader() {
            auto* program = logoShader();
            if (!program) {
                return;
            }
            m_stockProgram = getShaderProgram();
            m_tintLocation = program->getUniformLocationForName("u_tint");
            m_premultipliedLocation = program->getUniformLocationForName("u_premultiplied");
            m_hasShader = true;
        }

        bool m_hasShader = false;
        CCGLProgram* m_stockProgram = nullptr; // owned by the shader cache
        GLint m_tintLocation = -1;
        GLint m_premultipliedLocation = -1;
    };

    CCSprite* makeLogoMark(float size) {
        CCSprite* sprite = ThemedLogo::create();
        if (!sprite) {
            sprite = CCSprite::create("afterflow-logo.png"_spr);
        }
        if (!sprite) {
            return nullptr;
        }
        auto content = sprite->getContentSize();
        float longestSide = std::max(content.width, content.height);
        if (longestSide > 0.f) {
            sprite->setScale(size / longestSide);
        }
        return sprite;
    }

    CCNode* makeGlowingLogo(float size) {
        auto* node = CCNode::create();
        node->setContentSize(CCSize(size, size));
        node->setAnchorPoint(CCPoint(0.5f, 0.5f));
        if (auto* glow = makeDrawNode(); glow) {
            bool const gradient = gradientThemeActive();
            for (int ring = 4; ring >= 1; --ring) {
                float const spread = size * 0.06f * static_cast<float>(ring);
                int const alpha = (8 + (4 - ring) * 5) * (gradient ? 2 : 1);
                ccColor3B const glowColor = gradient
                    ? gradientAccentColor(static_cast<float>(4 - ring) / 3.f)
                    : accentColor();
                glow->drawCircle(
                    CCPoint(size * 0.5f, size * 0.5f),
                    size * 0.5f + spread,
                    color4(glowColor, alpha),
                    0.f,
                    color4(0, 0, 0, 0),
                    40
                );
            }
            node->addChild(glow, 0);
        }
        if (auto* sprite = makeLogoMark(size)) {
            sprite->setPosition(CCPoint(size * 0.5f, size * 0.5f));
            node->addChild(sprite, 1);
        }
        return node;
    }

    CCNode* makeBrandWordmark(std::string const& text, float scale) {
        auto* root = CCNode::create();
        ccColor3B const from = getUIPrimaryColor();
        ccColor3B const to = getUISecondaryColor();
        ccColor3B const surface = getUISurfaceColor();
        float const surfaceLuma = 0.299f * surface.r + 0.587f * surface.g + 0.114f * surface.b;
        bool const gradient = gradientThemeActive();
        float cursor = 0.f;
        int const count = static_cast<int>(text.size());
        for (int index = 0; index < count; ++index) {
            float const t = count > 1 ? static_cast<float>(index) / static_cast<float>(count - 1) : 0.f;
            ccColor3B letter = mixColor(from, to, t);
            float const letterLuma = 0.299f * letter.r + 0.587f * letter.g + 0.114f * letter.b;
            if (std::abs(letterLuma - surfaceLuma) < 60.f) {
                letter = mixColor(letter, onSurfaceStrong(), 0.6f);
            }
            std::string const glyph(1, text[static_cast<size_t>(index)]);
            auto* main = makeLabel(glyph, true, scale, letter);
            if (!main) {
                continue;
            }
            float const width = main->getContentSize().width * main->getScale();
            float const centerX = cursor + width * 0.5f;
            main->setAnchorPoint(CCPoint(0.5f, 0.5f));
            main->setPosition(CCPoint(centerX, 0.f));
            if (auto* wideGlow = makeLabel(glyph, true, scale * 1.18f, gradient ? letter : accentColor())) {
                wideGlow->setAnchorPoint(CCPoint(0.5f, 0.5f));
                wideGlow->setPosition(CCPoint(centerX, 0.f));
                wideGlow->setOpacity(gradient ? 46 : 26);
                root->addChild(wideGlow, 0);
            }
            if (auto* nearGlow = makeLabel(glyph, true, scale * 1.08f, gradient ? letter : accentColor())) {
                nearGlow->setAnchorPoint(CCPoint(0.5f, 0.5f));
                nearGlow->setPosition(CCPoint(centerX, 0.f));
                nearGlow->setOpacity(gradient ? 96 : 64);
                root->addChild(nearGlow, 1);
            }
            root->addChild(main, 2);
            cursor += width;
        }
        return root;
    }

    void drawCurvedRectFlat(CCDrawNode* node, CCRect const& rect, float radius, ccColor4F fill, ccColor4F border, float borderWidth) {
        if (!node || rect.size.width <= 0.f || rect.size.height <= 0.f) {
            return;
        }
        float left = rect.getMinX();
        float right = rect.getMaxX();
        float bottom = rect.getMinY();
        float top = rect.getMaxY();
        radius = std::clamp(radius, 0.f, std::min(rect.size.width, rect.size.height) * 0.5f);
        if (radius <= 0.01f) {
            CCPoint points[4] = {
                CCPoint(left, bottom),
                CCPoint(right, bottom),
                CCPoint(right, top),
                CCPoint(left, top),
            };
            node->drawPolygon(points, 4, fill, borderWidth, border);
            return;
        }

        constexpr int SEGMENTS = 20;
        constexpr float PI = 3.14159265358979323846f;
        CCPoint points[4 * (SEGMENTS + 1)];
        int count = 0;
        auto addArc = [&](float centerX, float centerY, float startAngle, float endAngle) {
            for (int index = 0; index <= SEGMENTS; ++index) {
                float angle = startAngle + (endAngle - startAngle) * static_cast<float>(index) / static_cast<float>(SEGMENTS);
                points[count++] = CCPoint(centerX + std::cos(angle) * radius, centerY + std::sin(angle) * radius);
            }
        };
        addArc(right - radius, bottom + radius, -PI * 0.5f, 0.f);
        addArc(right - radius, top - radius, 0.f, PI * 0.5f);
        addArc(left + radius, top - radius, PI * 0.5f, PI);
        addArc(left + radius, bottom + radius, PI, PI * 1.5f);
        CCPoint filtered[4 * (SEGMENTS + 1)];
        int filteredCount = 0;
        auto isNear = [](CCPoint const& first, CCPoint const& second) {
            return std::abs(first.x - second.x) < 0.05f && std::abs(first.y - second.y) < 0.05f;
        };
        for (int index = 0; index < count; ++index) {
            if (filteredCount == 0 || !isNear(points[index], filtered[filteredCount - 1])) {
                filtered[filteredCount++] = points[index];
            }
        }
        if (filteredCount > 1 && isNear(filtered[0], filtered[filteredCount - 1])) {
            --filteredCount;
        }
        if (filteredCount < 3) {
            return;
        }
        node->drawPolygon(filtered, static_cast<unsigned int>(filteredCount), fill, borderWidth, border);
    }

    bool colorMatchesAccent(ccColor4F const& color) {
        ccColor3B const accent = accentColor();
        return std::abs(color.r - accent.r / 255.f) < 0.015f
            && std::abs(color.g - accent.g / 255.f) < 0.015f
            && std::abs(color.b - accent.b / 255.f) < 0.015f;
    }

    void drawGradientRoundedFill(CCDrawNode* node, CCRect const& rect, float radius, ccColor3B from, ccColor3B to, int alpha) {
        if (!node || rect.size.width <= 0.f || rect.size.height <= 0.f || alpha <= 0) {
            return;
        }
        float const left = rect.getMinX();
        float const right = rect.getMaxX();
        float const bottom = rect.getMinY();
        float const top = rect.getMaxY();
        float const r = std::clamp(radius, 0.f, std::min(rect.size.width, rect.size.height) * 0.5f);
        int const segments = std::clamp(static_cast<int>(std::ceil(rect.size.width / 14.f)), 4, 48);
        ccColor4F const none = { 0.f, 0.f, 0.f, 0.f };
        auto edgeY = [&](float x, bool topEdge) {
            if (r <= 0.01f) {
                return topEdge ? top : bottom;
            }
            float dx = 0.f;
            if (x < left + r) {
                dx = (left + r) - x;
            }
            else if (x > right - r) {
                dx = x - (right - r);
            }
            if (dx <= 0.f) {
                return topEdge ? top : bottom;
            }
            float const curve = r - std::sqrt(std::max(0.f, r * r - dx * dx));
            return topEdge ? top - curve : bottom + curve;
        };
        for (int index = 0; index < segments; ++index) {
            float const x0 = left + rect.size.width * static_cast<float>(index) / static_cast<float>(segments);
            float const x1 = left + rect.size.width * static_cast<float>(index + 1) / static_cast<float>(segments);
            if (x1 - x0 <= 0.01f) {
                continue;
            }
            // overlap the next slice by a fraction of a pixel: slices that only share an
            // edge rasterize with hairline gaps at fractional boundaries, which showed up
            // as vertical pinstripes across every classic gradient fill (worst on the deck
            // shell, over a hundred slices wide). the overlap is covered by the next slice,
            // so colours stay exact and only the gap disappears
            float const x1Draw = index + 1 < segments ? x1 + 1.25f : x1;
            CCPoint points[4] = {
                CCPoint(x0, edgeY(x0, false)),
                CCPoint(x1Draw, edgeY(x1, false)),
                CCPoint(x1Draw, edgeY(x1, true)),
                CCPoint(x0, edgeY(x0, true)),
            };
            float const t = (static_cast<float>(index) + 0.5f) / static_cast<float>(segments);
            node->drawPolygon(points, 4, color4(mixColor(from, to, t), alpha), 0.f, none);
        }
    }

    void drawGradientRoundedBorder(CCDrawNode* node, CCRect const& rect, float radius, ccColor3B from, ccColor3B to, int alpha, float width) {
        if (!node || rect.size.width <= 0.f || rect.size.height <= 0.f || alpha <= 0 || width <= 0.01f) {
            return;
        }
        float const left = rect.getMinX();
        float const right = rect.getMaxX();
        float const bottom = rect.getMinY();
        float const top = rect.getMaxY();
        float const r = std::clamp(radius, 0.f, std::min(rect.size.width, rect.size.height) * 0.5f);
        constexpr int ARC_STEPS = 18;
        constexpr float PI = 3.14159265358979323846f;
        std::vector<CCPoint> points;
        points.reserve(4 * (ARC_STEPS + 1));
        auto addArc = [&](float centerX, float centerY, float startAngle, float endAngle) {
            for (int index = 0; index <= ARC_STEPS; ++index) {
                float const angle = startAngle + (endAngle - startAngle) * static_cast<float>(index) / static_cast<float>(ARC_STEPS);
                points.emplace_back(centerX + std::cos(angle) * r, centerY + std::sin(angle) * r);
            }
        };
        addArc(right - r, bottom + r, -PI * 0.5f, 0.f);
        addArc(right - r, top - r, 0.f, PI * 0.5f);
        addArc(left + r, top - r, PI * 0.5f, PI);
        addArc(left + r, bottom + r, PI, PI * 1.5f);
        if (points.size() < 2) {
            return;
        }
        auto drawPass = [&](float lineWidth, int passAlpha) {
            for (size_t index = 0; index < points.size(); ++index) {
                CCPoint const& first = points[index];
                CCPoint const& second = points[(index + 1) % points.size()];
                float const dx = second.x - first.x;
                float const dy = second.y - first.y;
                if (dx * dx + dy * dy < 0.0025f) {
                    continue;
                }
                float const t = std::clamp(((first.x + second.x) * 0.5f - left) / rect.size.width, 0.f, 1.f);
                ccColor4F const segmentColor = color4(mixColor(from, to, t), passAlpha);
                node->drawSegment(first, second, lineWidth, segmentColor);
                // cocos segments have square caps and no joints, so every vertex used to
                // notch the stroke; a dot at each vertex fills the join and the corners
                // read as one continuous curve
                node->drawCircle(first, lineWidth * 0.5f, segmentColor, 0.f, segmentColor, 10);
            }
        };
        drawPass(width + 2.f, std::max(1, alpha * 15 / 100));
        drawPass(width, alpha);
    }

    void drawGradientCurvedRectFlat(
        CCDrawNode* node,
        CCRect const& rect,
        float radius,
        ccColor4F fill,
        ccColor4F border,
        float borderWidth,
        bool fillAccent,
        bool borderAccent
    ) {
        if (!node || rect.size.width <= 0.f || rect.size.height <= 0.f) {
            return;
        }
        if (!fillAccent && !borderAccent) {
            drawCurvedRectFlat(node, rect, radius, fill, border, borderWidth);
            return;
        }
        ccColor3B const from = accentColor();
        ccColor3B const to = secondaryColor();
        int const fillAlpha = static_cast<int>(std::lround(fill.a * 255.f));
        int const borderAlpha = static_cast<int>(std::lround(border.a * 255.f));
        ccColor4F const none = { 0.f, 0.f, 0.f, 0.f };
        if (fillAlpha > 0) {
            if (fillAccent) {
                drawGradientRoundedFill(node, rect, radius, from, to, fillAlpha);
            }
            else {
                drawCurvedRectFlat(node, rect, radius, fill, none, 0.f);
            }
        }
        if (borderAlpha > 0 && borderWidth > 0.01f) {
            if (borderAccent) {
                drawGradientRoundedBorder(node, rect, radius, from, to, borderAlpha, borderWidth);
            }
            else {
                drawCurvedRectFlat(node, rect, radius, none, border, borderWidth);
            }
        }
    }

    // liquid glass from the community fork 38z8/afterflow (PR #35), kept behind the "ui-glass" style setting:
    // superellipse lens + exponential refraction + 13-tap separable blur + edge glow over a snapshot of the menu behind
    // the deck. everything it draws lives in a CPU buffer or a GPU render texture, nothing is written to disk.
    namespace glass {
        constexpr float POWER = 3.f;
        constexpr float BLUR_RADIUS = 2.f;
        constexpr float DOWNSCALE = 0.5f;
        constexpr int BLUR_ITERATIONS = 2; // two passes: smooth iOS-style frost, no grain
        constexpr int BATCH_TAG = 0x61A55;

        GLuint g_lensProgram = 0;
        GLuint g_blurProgram = 0;
        bool g_programsFailed = false;
        std::chrono::steady_clock::time_point g_lastProgramFailure{};
        bool g_programsRequested = false; // a main thread tick was already asked to compile them
        bool g_wantsBackdrop = false; // a backdrop was asked for and is still missing
        CCNode* g_backdropHidden = nullptr; // the node the waiting request has to hide while it grabs
        CCRenderTexture* g_backdrop = nullptr; // retained, blurred backdrop
        // what the deck on screen was built with. the glass surfaces only smooth into the
        // frosted look once a backdrop exists, so the deck is rebuilt on the tick one arrives
        bool g_paintedGlass = false;
        bool g_paintedBackdrop = false;

        char const* const BLUR_VERTEX =
            "attribute vec4 a_position;\n"
            "attribute vec2 a_texCoord;\n"
            "varying vec2 v_uv;\n"
            "void main() { gl_Position = vec4(a_position.xy, 0.0, 1.0); v_uv = a_texCoord; }\n";
        char const* const BLUR_FRAGMENT =
            "#ifdef GL_ES\nprecision highp float;\n#endif\n"
            "varying vec2 v_uv;\n"
            "uniform sampler2D u_texture;\n"
            "uniform vec2 u_direction;\nuniform vec2 u_resolution;\n"
            "void main() {\n"
            "  vec2 off1 = vec2(1.411764705882353) * u_direction / u_resolution;\n"
            "  vec2 off2 = vec2(3.2941176470588234) * u_direction / u_resolution;\n"
            "  vec2 off3 = vec2(5.176470588235294) * u_direction / u_resolution;\n"
            "  vec4 c = texture2D(u_texture, v_uv) * 0.1964825501511404;\n"
            "  c += texture2D(u_texture, v_uv + off1) * 0.2969069646728344;\n"
            "  c += texture2D(u_texture, v_uv - off1) * 0.2969069646728344;\n"
            "  c += texture2D(u_texture, v_uv + off2) * 0.09447039785044732;\n"
            "  c += texture2D(u_texture, v_uv - off2) * 0.09447039785044732;\n"
            "  c += texture2D(u_texture, v_uv + off3) * 0.010381362401148057;\n"
            "  c += texture2D(u_texture, v_uv - off3) * 0.010381362401148057;\n"
            "  gl_FragColor = vec4(c.rgb, 1.0);\n"
            "}\n";

        char const* const LENS_VERTEX =
            "attribute vec4 a_position;\n"
            "uniform mat4 u_mvp;\n"
            "uniform vec2 u_origin;\nuniform vec2 u_size;\n"
            "varying vec2 v_local;\nvarying vec2 v_screen;\nvarying vec2 v_center;\n"
            "void main() {\n"
            "  vec4 pos = u_mvp * vec4(a_position.xy, 0.0, 1.0);\n"
            "  gl_Position = pos;\n"
            "  v_local = a_position.xy - u_origin;\n"
            "  v_screen = pos.xy / pos.w * 0.5 + 0.5;\n"
            "  vec4 c = u_mvp * vec4(u_origin + u_size * 0.5, 0.0, 1.0);\n"
            "  v_center = c.xy / c.w * 0.5 + 0.5;\n"
            "}\n";
        char const* const LENS_FRAGMENT =
            "#ifdef GL_ES\nprecision highp float;\n#endif\n"
            "varying vec2 v_local;\nvarying vec2 v_screen;\nvarying vec2 v_center;\n"
            "uniform sampler2D u_texture;\n"
            "uniform vec2 u_size;\nuniform float u_radius;\nuniform float u_pixel;\n"
            "uniform vec4 u_tint;\nuniform vec4 u_tint2;\nuniform vec2 u_look;\nuniform vec2 u_uvPerLocal;\nuniform float u_adapt;\nuniform float u_light;\n"
            "uniform vec3 u_floorColor;\nuniform float u_floor;\nuniform float u_frost;\n"
            "const float POWER = 3.0;\n"
            "const float A = 0.7; const float B = 2.3; const float C = 5.2; const float D = 6.9; const float FPOW = 1.0;\n"
            "const float NOISE = 0.0;\n" // grain removed: clean iOS glass
            "const float GLOW_WEIGHT = 0.3; const float GLOW_BIAS = 0.0; const float GLOW_EDGE0 = 0.06; const float GLOW_EDGE1 = 0.0;\n"
            "float sdSuperellipse(vec2 p, float n, float r) {\n"
            "  vec2 a = abs(p);\n"
            "  float num = pow(a.x, n) + pow(a.y, n) - pow(r, n);\n"
            "  float den = n * sqrt(pow(a.x, 2.0 * n - 2.0) + pow(a.y, 2.0 * n - 2.0)) + 0.00001;\n"
            "  return num / den;\n"
            "}\n"
            "float sdShape(vec2 p) {\n"
            "  vec2 q = abs(p) - (u_size * 0.5 - vec2(u_radius));\n"
            "  if (q.x > 0.0 && q.y > 0.0) return sdSuperellipse(q, POWER, u_radius);\n"
            "  return max(q.x, q.y) - u_radius;\n"
            "}\n"
            "float f(float x) { return 1.0 - B * pow(C * 2.718281828459045, -D * x - A); }\n"
            "float rand(vec2 co) { return fract(sin(dot(co, vec2(12.9898, 78.233))) * 43758.5453); }\n"
            "void main() {\n"
            "  vec2 p = v_local - u_size * 0.5;\n"
            "  float sd = sdShape(p);\n"
            "  float alpha = clamp(0.5 - sd * u_pixel, 0.0, 1.0);\n"
            "  if (alpha <= 0.0) discard;\n"
            "  float frost = clamp(u_frost, 0.0, 1.0);\n"
            "  float halfMin = 0.5 * min(u_size.x, u_size.y);\n"
            "  float dist = max(-sd, 0.0) / halfMin;\n"
            "  float bend = pow(clamp(f(dist), 0.0, 1.0), FPOW);\n"
            "  vec2 g = vec2(sdShape(p + vec2(0.5, 0.0)) - sdShape(p - vec2(0.5, 0.0)), sdShape(p + vec2(0.0, 0.5)) - sdShape(p - vec2(0.0, 0.5)));\n"
            "  vec2 n = g / (length(g) + 0.0001);\n"
            "  float push = min((1.0 - bend) * halfMin * 0.9, 16.0) * (1.0 - 0.82 * frost);\n"
            "  float zoom = mix(0.88, 1.0, clamp((0.5 * max(u_size.x, u_size.y) - 20.0) / 80.0, 0.0, 1.0));\n"
            "  zoom = mix(zoom, 1.0, frost);\n"
            "  vec2 uv = v_screen + (v_screen - v_center) * (zoom - 1.0) - n * push * u_uvPerLocal;\n"
            "  uv = clamp(uv, vec2(0.001), vec2(0.999));\n"
            "  float grain = (rand(gl_FragCoord.xy * 0.013) - 0.5) * 0.045 * frost;\n"
            "  vec3 col = texture2D(u_texture, uv).rgb + vec3(grain) + vec3(rand(gl_FragCoord.xy * 1e-3) - 0.5) * NOISE;\n"
            "  float lum = dot(col, vec3(0.299, 0.587, 0.114));\n"
            "  col = u_adapt > 0.0 ? col * (1.0 - 0.62 * smoothstep(0.28, 0.95, lum))\n"
            "                      : mix(col, vec3(1.0), 0.55 * (1.0 - smoothstep(0.05, 0.6, lum)));\n"
            "  col = mix(col, u_floorColor, u_floor);\n"
            "  float angle = atan(p.y / u_size.y, p.x / u_size.x);\n"
            "  col *= sin(angle - u_light) * GLOW_WEIGHT * smoothstep(GLOW_EDGE0, GLOW_EDGE1, dist) + 1.0 + GLOW_BIAS;\n"
            "  float gradT = clamp((v_local.x + v_local.y * 0.35) / max(u_size.x + u_size.y * 0.35, 1.0), 0.0, 1.0);\n"
            "  vec3 accent = mix(u_tint.rgb, u_tint2.rgb, gradT);\n"
            "  col = mix(col, accent, u_tint.a) + u_look.y * (1.0 - 0.45 * frost) + (1.0 - bend) * 0.22 * (1.0 - 0.65 * frost);\n"
            "  col = mix(col, mix(vec3(1.0), accent, 0.78), 0.14 * frost);\n"
            "  float rim = clamp(1.0 - (-sd * u_pixel) / 1.6, 0.0, 1.0);\n"
            "  col += rim * u_look.x * (0.2 + 0.8 * abs(sin(angle - u_light))) * (1.0 - 0.35 * frost);\n"
            "  gl_FragColor = vec4(col, alpha);\n"
            "}\n";

        // raw GL so a compile or link failure ends up in the Geode log with the driver's message
        GLuint compileShader(GLenum type, char const* source, char const* label) {
            GLuint shader = glCreateShader(type);
            glShaderSource(shader, 1, &source, nullptr);
            glCompileShader(shader);
            GLint ok = 0;
            glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
            if (!ok) {
                char message[2048] = {};
                glGetShaderInfoLog(shader, sizeof(message) - 1, nullptr, message);
                log::error("liquid glass: {} shader failed: {}", label, message);
                glDeleteShader(shader);
                return 0;
            }
            return shader;
        }

        GLuint buildProgram(char const* vertex, char const* fragment, char const* label) {
            GLuint vs = compileShader(GL_VERTEX_SHADER, vertex, label);
            GLuint fs = compileShader(GL_FRAGMENT_SHADER, fragment, label);
            if (!vs || !fs) {
                if (vs) glDeleteShader(vs);
                if (fs) glDeleteShader(fs);
                return 0;
            }
            GLuint program = glCreateProgram();
            glAttachShader(program, vs);
            glAttachShader(program, fs);
            glBindAttribLocation(program, kCCVertexAttrib_Position, "a_position");
            glBindAttribLocation(program, kCCVertexAttrib_TexCoords, "a_texCoord");
            glLinkProgram(program);
            glDeleteShader(vs);
            glDeleteShader(fs);
            GLint ok = 0;
            glGetProgramiv(program, GL_LINK_STATUS, &ok);
            if (!ok) {
                char message[2048] = {};
                glGetProgramInfoLog(program, sizeof(message) - 1, nullptr, message);
                log::error("liquid glass: {} program failed to link: {}", label, message);
                glDeleteProgram(program);
                return 0;
            }
            return program;
        }

        bool ensurePrograms();

        // compiling a program is only ever done from a main thread tick (see requestPrograms):
        // drawing asks this, so a build that happens mid-layout can never compile anything
        bool programsReady() {
            return g_lensProgram != 0 && g_blurProgram != 0;
        }

        // the cost is paid one tick after whatever wanted the glass, never inside a draw or a layout.
        // retryNow is for the panel opening: a throttled retry would otherwise leave the
        // first open of the session flat for up to 15s, so the open itself is the retry
        void requestPrograms(bool retryNow = false) {
            if (programsReady() || g_programsRequested) {
                return;
            }
            if (g_programsFailed) {
                // a transient failure (driver reset, OOM during a level load) must not
                // pin glass off for the whole session: retry, throttled to 15s
                if (!retryNow && std::chrono::steady_clock::now() - g_lastProgramFailure < std::chrono::seconds(15)) {
                    return;
                }
                g_programsFailed = false;
            }
            g_programsRequested = true;
            Loader::get()->queueInMainThread([] {
                g_programsRequested = false;
                ensurePrograms();
            });
        }

        bool ensurePrograms() {
            if (g_lensProgram && g_blurProgram) {
                return true;
            }
            if (g_programsFailed) {
                return false;
            }
            // a retry rebuilds both programs; delete any half-built survivor first
            // instead of leaking its handle by overwriting it
            if (g_blurProgram) {
                glDeleteProgram(g_blurProgram);
                g_blurProgram = 0;
            }
            if (g_lensProgram) {
                glDeleteProgram(g_lensProgram);
                g_lensProgram = 0;
            }
            g_blurProgram = buildProgram(BLUR_VERTEX, BLUR_FRAGMENT, "blur");
            g_lensProgram = buildProgram(LENS_VERTEX, LENS_FRAGMENT, "lens");
            if (!g_blurProgram || !g_lensProgram) {
                g_programsFailed = true;
                g_lastProgramFailure = std::chrono::steady_clock::now();
                log::warn("afterflow: liquid glass shaders failed to build, using the flat fallback");
                return false;
            }
            return true;
        }

        // one separable blur pass from `source` into a new render texture of the given point size
        CCRenderTexture* blurPass(CCTexture2D* source, float width, float height, float dirX, float dirY) {
            auto* target = CCRenderTexture::create(static_cast<int>(width), static_cast<int>(height));
            if (!target) {
                return nullptr;
            }
            auto* texture = target->getSprite()->getTexture();
            source->setAntiAliasTexParameters();
            target->begin();
            ccGLUseProgram(g_blurProgram);
            glUniform1i(glGetUniformLocation(g_blurProgram, "u_texture"), 0);
            glUniform2f(glGetUniformLocation(g_blurProgram, "u_direction"), dirX * BLUR_RADIUS, dirY * BLUR_RADIUS);
            glUniform2f(
                glGetUniformLocation(g_blurProgram, "u_resolution"),
                static_cast<float>(texture->getPixelsWide()),
                static_cast<float>(texture->getPixelsHigh())
            );
            ccGLBindTexture2D(source->getName());
            ccGLBlendFunc(GL_ONE, GL_ZERO);
            ccGLEnableVertexAttribs(kCCVertexAttribFlag_Position | kCCVertexAttribFlag_TexCoords);
            GLfloat const quad[8] = { -1.f, -1.f, 1.f, -1.f, -1.f, 1.f, 1.f, 1.f };
            GLfloat const uvs[8] = { 0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 1.f, 1.f };
            glVertexAttribPointer(kCCVertexAttrib_Position, 2, GL_FLOAT, GL_FALSE, 0, quad);
            glVertexAttribPointer(kCCVertexAttrib_TexCoords, 2, GL_FLOAT, GL_FALSE, 0, uvs);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            target->end();
            texture->setAntiAliasTexParameters();
            return target;
        }

        void keepBackdrop(CCRenderTexture* texture) {
            if (texture) {
                texture->retain();
            }
            if (g_backdrop) {
                g_backdrop->release();
            }
            g_backdrop = texture;
        }

        // snapshot everything except `hidden`, then blur it (DOWNSCALE, BLUR_ITERATIONS x horizontal + vertical)
        void captureBackdrop(CCNode* hidden) {
            auto* scene = CCDirector::get()->getRunningScene();
            // this only ever runs from a main thread tick or an explicit user action, never from
            // a draw: ensurePrograms here is what turns a failed build into a served request
            // instead of one that waits forever on a program that will never arrive
            if (!scene || !ensurePrograms()) {
                return;
            }
            auto win = CCDirector::get()->getWinSize();
            bool wasVisible = hidden && hidden->isVisible();
            if (hidden) {
                hidden->setVisible(false);
            }
            auto* snapshot = CCRenderTexture::create(static_cast<int>(win.width), static_cast<int>(win.height));
            if (snapshot) {
                snapshot->beginWithClear(0.08f, 0.08f, 0.10f, 1.f);
                scene->visit();
                snapshot->end();
            }
            if (hidden) {
                hidden->setVisible(wasVisible);
            }
            if (!snapshot) {
                return;
            }
            float const width = std::max(8.f, win.width * DOWNSCALE);
            float const height = std::max(8.f, win.height * DOWNSCALE);
            CCRenderTexture* current = snapshot;
            for (int pass = 0; pass < BLUR_ITERATIONS && current; ++pass) {
                auto* horizontal = blurPass(current->getSprite()->getTexture(), width, height, 1.f, 0.f);
                current = horizontal ? blurPass(horizontal->getSprite()->getTexture(), width, height, 0.f, 1.f) : nullptr;
            }
            if (current) {
                keepBackdrop(current);
            }
            // whoever asked is served. when this runs from a main thread tick the programs
            // already exist, so this is one nested capture (it returns before waking itself);
            // when ensurePrograms built them just now it waits for the next tick instead
            if (g_wantsBackdrop && programsReady()) {
                g_wantsBackdrop = false;
                captureBackdrop(g_backdropHidden);
            }
        }

        bool ready() {
            return g_backdrop && programsReady();
        }

        bool hasBackdrop() {
            return g_backdrop != nullptr;
        }

        // the deck remembers what its surfaces were built with (see buildDeck)
        void notePainted(bool glassPainted, bool backdropPainted) {
            g_paintedGlass = glassPainted;
            g_paintedBackdrop = backdropPainted;
        }

        // true when the deck on screen asked for the frosted surfaces and a backdrop has
        // arrived since. before this, the deck was only rebuilt when the shaders arrived:
        // a render texture that failed to allocate on the open frame left it flat for good
        bool surfaceNeedsRebuild() {
            return getUIGlass() && programsReady() && g_paintedGlass && !g_paintedBackdrop && g_backdrop;
        }

        // ask for a backdrop on the next main thread tick: grabbing one mid-callback visits the
        // whole scene, so it is done from a tick of its own and never from inside a layout.
        // The programs are asked for with retryNow: they are what the backdrop was short of.
        void requestBackdrop(CCNode* hidden) {
            g_wantsBackdrop = true;
            g_backdropHidden = hidden;
            requestPrograms(true);
        }

        // once the programs exist a backdrop can be grabbed straight away (the panel has to be
        // solid on the frame it opens); before that it waits for the tick that builds them.
        // An ask that is already waiting is not lost to a capture that cannot get a texture
        // foreground return after the app was suspended (iOS/Android may have dropped
        // the GL context): every program handle and the backdrop texture are suspect.
        // Drop them all so the next request rebuilds and recaptures cleanly instead of
        // binding dead handles every frame (visible as stutter with the panel open).
        void invalidateGlass() {
            if (g_lensProgram) {
                glDeleteProgram(g_lensProgram);
                g_lensProgram = 0;
            }
            if (g_blurProgram) {
                glDeleteProgram(g_blurProgram);
                g_blurProgram = 0;
            }
            g_programsFailed = false;
            g_programsRequested = false;
            g_wantsBackdrop = false;
            g_backdropHidden = nullptr;
            g_paintedGlass = false;
            g_paintedBackdrop = false;
            keepBackdrop(nullptr);
        }

        void captureBackdropWhenReady(CCNode* hidden) {
            if (!getUIGlass()) {
                return;
            }
            if (g_wantsBackdrop) {
                g_backdropHidden = hidden;
                // the programs can land after the request was parked: capture then, or
                // the request stays "waiting for programs that already exist" for good
                if (programsReady()) {
                    g_wantsBackdrop = false;
                    captureBackdrop(hidden);
                }
                else {
                    requestPrograms(true);
                }
                return;
            }
            if (programsReady()) {
                captureBackdrop(hidden);
                return;
            }
            requestBackdrop(hidden);
        }

        // liquid press: the control under the finger squashes wide and springs back with a little wobble
        CCPoint g_pressPoint;
        float g_press = 0.f;
        float g_pressVelocity = 0.f;
        float g_pressTarget = 0.f;
        float g_pressedArea = 1e30f; // area of the smallest control under the finger, last frame
        float g_pressedAreaNext = 1e30f;

        // a control is a small piece of glass; long thin strips (stage track, slider rails) are containers
        bool isControl(float w, float h) {
            return std::min(w, h) <= 64.f && w <= h * 6.f && h <= w * 6.f;
        }

        // cursor-driven light and hover (desktop); the live timer refreshes the backdrop outside levels
        CCPoint g_mouse = CCPoint(-1e6f, -1e6f);
        float g_lightX = 0.f;
        float g_lightY = 1.f;
        float g_light = 0.5f; // phase used by the shader; 0.5 is the reference project's fixed light
        float g_liveTimer = 0.f;

        void steerLight(CCPoint mouse, CCPoint center, float dt) {
            g_mouse = mouse;
            float dx = mouse.x - center.x;
            float dy = mouse.y - center.y;
            float length = std::sqrt(dx * dx + dy * dy);
            if (length < 1.f) {
                return;
            }
            float ease = 1.f - std::exp(-6.f * dt);
            g_lightX += (dx / length - g_lightX) * ease;
            g_lightY += (dy / length - g_lightY) * ease;
            g_light = std::atan2(g_lightY, g_lightX) - 1.5707963f;
        }

        void pressAt(CCPoint worldPoint) {
            g_pressPoint = worldPoint;
            g_pressTarget = 1.f;
        }

        void release() {
            g_pressTarget = 0.f;
        }

        void step(float dt) {
            g_pressedArea = g_pressedAreaNext;
            g_pressedAreaNext = 1e30f;
            constexpr float STIFFNESS = 420.f;
            constexpr float DAMPING = 18.f; // under critical (41) so it overshoots once, like a droplet settling
            g_pressVelocity += ((g_pressTarget - g_press) * STIFFNESS - g_pressVelocity * DAMPING) * dt;
            g_press += g_pressVelocity * dt;
            if (g_pressTarget == 0.f && std::abs(g_press) < 0.001f && std::abs(g_pressVelocity) < 0.01f) {
                g_press = 0.f;
                g_pressVelocity = 0.f;
            }
        }

        struct Shape {
            CCRect rect;
            float radius;
            ccColor4F tint; // rgb + mix amount
            ccColor4F tint2; // right-hand gradient colour, same alpha mix
            float rim;
            float lift;
            float floor; // 0 = raw backdrop, 1 = the panel surface (controls sit on the panel)
            float frost; // 0 = clear liquid glass, 1 = milky frosted glass
        };

        // Holds the glass shapes of one CCDrawNode. It is the node's child at z -1, so the glass renders under the
        // node's own polygons and labels, and it shares the node's transform.
        class Batch : public CCNode {
        public:
            std::vector<Shape> shapes;

            static Batch* create() {
                auto* batch = new Batch();
                if (batch->init()) {
                    batch->autorelease();
                    return batch;
                }
                delete batch;
                return nullptr;
            }

            void draw() override {
                if (shapes.empty()) {
                    return;
                }
                if (!ready()) {
                    // no backdrop yet (programs built but capture pending or failing):
                    // draw the surfaces flat instead of dropping them entirely. with the
                    // early return the panel degraded to bare labels floating over the
                    // raw game behind it, which reads as a broken, transparent panel.
                    ccGLBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                    for (auto const& shape : shapes) {
                        CCPoint corners[4] = {
                            shape.rect.origin,
                            CCPoint(shape.rect.getMaxX(), shape.rect.getMinY()),
                            CCPoint(shape.rect.getMaxX(), shape.rect.getMaxY()),
                            CCPoint(shape.rect.getMinX(), shape.rect.getMaxY()),
                        };
                        ccDrawSolidPoly(corners, 4, shape.tint);
                    }
                    return;
                }
                GLuint const program = g_lensProgram;
                ccGLUseProgram(program);
                kmMat4 projection;
                kmMat4 modelView;
                kmMat4 mvp;
                kmGLGetMatrix(KM_GL_PROJECTION, &projection);
                kmGLGetMatrix(KM_GL_MODELVIEW, &modelView);
                kmMat4Multiply(&mvp, &projection, &modelView);
                glUniformMatrix4fv(glGetUniformLocation(program, "u_mvp"), 1, GL_FALSE, mvp.mat);
                glUniform1i(glGetUniformLocation(program, "u_texture"), 0);
                auto transform = nodeToWorldTransform();
                float worldScale = std::sqrt(transform.a * transform.a + transform.b * transform.b);
                float pixel = worldScale * CCDirector::get()->getOpenGLView()->getScaleX();
                GLint const origin = glGetUniformLocation(program, "u_origin");
                GLint const size = glGetUniformLocation(program, "u_size");
                GLint const radius = glGetUniformLocation(program, "u_radius");
                GLint const tint = glGetUniformLocation(program, "u_tint");
                GLint const tint2 = glGetUniformLocation(program, "u_tint2");
                GLint const look = glGetUniformLocation(program, "u_look");
                GLint const floorColor = glGetUniformLocation(program, "u_floorColor");
                GLint const floorAmount = glGetUniformLocation(program, "u_floor");
                GLint const frostAmount = glGetUniformLocation(program, "u_frost");
                ccColor3B const surfaceColor = getUISurfaceColor();
                glUniform3f(floorColor, surfaceColor.r / 255.f, surfaceColor.g / 255.f, surfaceColor.b / 255.f);
                glUniform1f(glGetUniformLocation(program, "u_pixel"), std::max(pixel, 0.1f));
                auto win = CCDirector::get()->getWinSize();
                glUniform2f(glGetUniformLocation(program, "u_uvPerLocal"), worldScale / win.width, worldScale / win.height);
                // dark UI dims bright backdrops under white text, light UI lifts dark ones under dark text
                glUniform1f(glGetUniformLocation(program, "u_adapt"), lightSurface() ? -1.f : 1.f);
                glUniform1f(glGetUniformLocation(program, "u_light"), g_light);
                ccGLBindTexture2D(g_backdrop->getSprite()->getTexture()->getName());
                ccGLBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                ccGLEnableVertexAttribs(kCCVertexAttribFlag_Position);
                bool const pressing = std::abs(g_press) > 0.002f;
                // a press on a container (not on a control) nudges the controls inside it toward the finger
                CCRect container;
                bool inContainer = false;
                CCPoint localPress = CCPointZero;
                if (pressing) {
                    localPress = CCPointApplyAffineTransform(g_pressPoint, worldToNodeTransform());
                    for (auto const& shape : shapes) {
                        if (!isControl(shape.rect.size.width, shape.rect.size.height) && std::min(shape.rect.size.width, shape.rect.size.height) <= 64.f
                            && shape.rect.containsPoint(localPress)) {
                            container = shape.rect;
                            inContainer = true;
                        }
                    }
                }
                for (auto const& shape : shapes) {
                    float x = shape.rect.origin.x;
                    float y = shape.rect.origin.y;
                    float w = shape.rect.size.width;
                    float h = shape.rect.size.height;
                    float lift = shape.lift;
                    float rim = shape.rim;
                    if (isControl(w, h) && CCRectApplyAffineTransform(shape.rect, transform).containsPoint(g_mouse)) {
                        lift += 0.045f;
                        rim = std::min(rim + 0.12f, 0.5f);
                    }
                    if (pressing && isControl(w, h)) {
                        auto world = CCRectApplyAffineTransform(shape.rect, transform);
                        float area = world.size.width * world.size.height;
                        if (world.containsPoint(g_pressPoint)) {
                            g_pressedAreaNext = std::min(g_pressedAreaNext, area);
                            if (area <= g_pressedArea * 1.01f) {
                                // pressed directly: squash wide and short, brighten
                                float grow = w * 0.10f * g_press;
                                float squash = h * 0.08f * g_press;
                                x -= grow * 0.5f;
                                w += grow;
                                y += squash * 0.5f;
                                h -= squash;
                                lift += 0.07f * g_press;
                            }
                        }
                        else if (inContainer && g_pressedArea > 1e29f && container.containsPoint(CCPoint(shape.rect.getMidX(), shape.rect.getMidY()))) {
                            // leaning: slide a little toward the finger and stretch along the way, like a droplet
                            float pull = std::clamp((localPress.x - shape.rect.getMidX()) * 0.08f, -12.f, 12.f) * g_press;
                            float stretch = std::abs(pull) * 0.8f;
                            x += pull - stretch * (pull > 0.f ? 0.f : 1.f);
                            w += stretch;
                            float squash = h * 0.05f * std::abs(g_press);
                            y += squash * 0.5f;
                            h -= squash;
                            lift += 0.04f * g_press;
                        }
                    }
                    glUniform2f(origin, x, y);
                    glUniform2f(size, w, h);
                    glUniform1f(radius, std::clamp(shape.radius, 1.f, std::min(w, h) * 0.5f));
                    glUniform4f(tint, shape.tint.r, shape.tint.g, shape.tint.b, shape.tint.a);
                    glUniform4f(tint2, shape.tint2.r, shape.tint2.g, shape.tint2.b, shape.tint2.a);
                    glUniform1f(floorAmount, std::clamp(shape.floor, 0.f, 1.f));
                    glUniform1f(frostAmount, shape.frost);
                    glUniform2f(look, rim, lift);
                    GLfloat const quad[8] = { x, y, x + w, y, x, y + h, x + w, y + h };
                    glVertexAttribPointer(kCCVertexAttrib_Position, 2, GL_FLOAT, GL_FALSE, 0, quad);
                    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                }
#if !defined(GEODE_IS_MACOS) && !defined(GEODE_IS_IOS)
                // the draw counter lives in the loader, and the apple loaders do not export it, so the
                // link would fail there over a statistics counter nobody sees
                CC_INCREMENT_GL_DRAWS(1);
#endif
            }
        };

        Batch* batchFor(CCDrawNode* node) {
            if (auto* existing = typeinfo_cast<Batch*>(node->getChildByTag(BATCH_TAG))) {
                return existing;
            }
            auto* batch = Batch::create();
            node->addChild(batch, -1, BATCH_TAG);
            return batch;
        }

        // clear a draw node together with its glass shapes
        void clear(CCDrawNode* node) {
            if (!node) {
                return;
            }
            node->clear();
            if (auto* batch = typeinfo_cast<Batch*>(node->getChildByTag(BATCH_TAG))) {
                batch->shapes.clear();
            }
        }
    }

    // polygon approximation of the glass, used only when the shaders cannot be built
    void drawGlassFallback(CCDrawNode* node, CCRect const& rect, float radius, ccColor4F fill, ccColor4F border, float borderWidth) {
        float const x = rect.origin.x;
        float const y = rect.origin.y;
        float const w = rect.size.width;
        float const h = rect.size.height;
        float const minSide = std::min(w, h);
        float const r = std::clamp(std::max(radius, minSide * 0.34f), 0.f, minSide * 0.5f);
        ccColor4F const none = { 0.f, 0.f, 0.f, 0.f };
        float const weight = std::clamp(fill.a * 6.f, 0.55f, 1.f);

        drawCurvedRectFlat(node, rect, r, fill, none, 0.f);
        if (minSide >= 16.f) {
            drawCurvedRectFlat(node, CCRect(x + 1.5f, y + 1.5f, w - 3.f, h * 0.46f), std::max(r - 1.5f, 0.f), { 0.f, 0.f, 0.f, 0.10f * weight }, none, 0.f);
            // crisp highlight along the top edge: the tell-tale of a glass surface
            node->drawSegment(
                CCPoint(x + r * 0.9f, y + h - 0.9f),
                CCPoint(x + w - r * 0.9f, y + h - 0.9f),
                1.4f,
                { 1.f, 1.f, 1.f, 0.34f * weight }
            );
            float const bands[3] = { 0.52f, 0.30f, 0.13f };
            for (float band : bands) {
                float bandHeight = h * band;
                drawCurvedRectFlat(
                    node,
                    CCRect(x + 1.5f, y + h - 1.5f - bandHeight, w - 3.f, bandHeight),
                    std::min(std::max(r - 1.5f, 0.f), bandHeight * 0.5f),
                    { 1.f, 1.f, 1.f, 0.055f * weight },
                    none,
                    0.f
                );
            }
        }
        float const rimAlpha = std::clamp(border.a * 1.15f + 0.10f, 0.20f, 0.85f);
        ccColor4F rim = { border.r * 0.45f + 0.55f, border.g * 0.45f + 0.55f, border.b * 0.45f + 0.55f, rimAlpha };
        drawCurvedRectFlat(node, rect, r, none, rim, std::max(borderWidth, 1.f));
        if (minSide >= 24.f) {
            drawCurvedRectFlat(node, CCRect(x + 2.4f, y + 2.4f, w - 4.8f, h - 4.8f), std::max(r - 2.4f, 0.f), none, { 1.f, 1.f, 1.f, 0.06f }, 1.f);
        }
        if (w >= 40.f && h >= 20.f) {
            node->drawSegment(CCPoint(x + r * 0.9f, y + h - 1.4f), CCPoint(x + w * 0.55f, y + h - 1.4f), 0.7f, { 1.f, 1.f, 1.f, 0.30f * weight });
            auto edge = secondaryColor();
            node->drawSegment(
                CCPoint(x + w * 0.52f, y + 1.4f),
                CCPoint(x + w - r * 0.9f, y + 1.4f),
                0.7f,
                { edge.r / 255.f, edge.g / 255.f, edge.b / 255.f, 0.28f * weight }
            );
        }
    }

    bool glassIsLive() {
        return getUIGlass() && glass::programsReady();
    }

    // every translucent surface goes through here: glass when the style is on and its shaders are live,
    // per-shape polygon glass when they are not, and the classic flat fill otherwise
    void drawCurvedRect(CCDrawNode* node, CCRect const& rect, float radius, ccColor4F fill, ccColor4F border, float borderWidth, float floorAmount = -1.f) {
        bool const gradient = gradientThemeActive();
        bool const fillAccent = gradient && colorMatchesAccent(fill);
        bool const borderAccent = gradient && colorMatchesAccent(border);
        auto drawFlat = [&] {
            if (fillAccent || borderAccent) {
                drawGradientCurvedRectFlat(node, rect, radius, fill, border, borderWidth, fillAccent, borderAccent);
            }
            else {
                drawCurvedRectFlat(node, rect, radius, fill, border, borderWidth);
            }
        };
        if (fill.a <= 0.001f || fill.a > 0.97f || (border.a <= 0.001f && fill.a <= 0.08f)) {
            drawFlat();
            return;
        }
        // the programs are never compiled here: a shader that builds while a node is being laid out
        // (the deck is built on the first scene of a launch) used to be able to take the whole game
        // down on ios, and the flat style is drawn until a main thread tick has built them instead,
        // see glass::requestPrograms
        if (!getUIGlass() || !glass::programsReady()) {
            drawFlat();
            return;
        }
        float const minSide = std::min(rect.size.width, rect.size.height);
        bool const control = minSide <= 64.f;
        bool const frosted = uiStyle() == UiStyle::Frosted;
        glass::Shape shape;
        shape.rect = rect;
        // controls become pills, larger surfaces keep a soft superellipse corner
        shape.radius = control ? minSide * 0.5f : std::max(radius, 22.f);
        // the shader samples the level, so a control would show the level through it. Push its
        // backdrop onto the panel surface instead: it stays glass, it just frosts the panel.
        shape.floor = floorAmount >= 0.f
            ? std::clamp(floorAmount, 0.f, 1.f)
            : (control ? (frosted ? 0.76f : 0.88f) : (frosted ? 0.16f : 0.f));
        // the glass carries the theme accent, so every theme reads differently in glass mode.
        // gradient themes sweep from primary to secondary across each shape.
        ccColor3B const accent = accentColor();
        ccColor3B const accentEnd = gradient ? secondaryColor() : accent;
        float const accentMix = gradient
            ? (frosted ? 0.48f : 0.42f)
            : (lightSurface() ? (frosted ? 0.22f : 0.18f) : (frosted ? 0.34f : 0.28f));
        float const alphaGain = control ? (frosted ? 1.7f : 1.35f) : (frosted ? 1.45f : 1.1f);
        float const alphaLift = frosted ? (control ? 0.07f : 0.05f) : 0.f;
        float const tintAlpha = frosted
            ? std::clamp(fill.a * alphaGain + alphaLift, 0.80f, 0.95f)
            : std::clamp(fill.a * alphaGain + alphaLift, 0.03f, 0.94f);
        shape.tint = {
            fill.r + (accent.r / 255.f - fill.r) * accentMix,
            fill.g + (accent.g / 255.f - fill.g) * accentMix,
            fill.b + (accent.b / 255.f - fill.b) * accentMix,
            tintAlpha
        };
        shape.tint2 = {
            fill.r + (accentEnd.r / 255.f - fill.r) * accentMix,
            fill.g + (accentEnd.g / 255.f - fill.g) * accentMix,
            fill.b + (accentEnd.b / 255.f - fill.b) * accentMix,
            tintAlpha
        };
        if (frosted) {
            // frosted glass keeps a milky body over the blurred backdrop instead of going clear
            // dark themes get dark smoky frosted glass (dark mode), light themes and
            // near-white-accent themes like arctic keep the light milk
            ccColor3B const milk = frostedLightSurface() ? color3(255, 255, 255) : color3(26, 30, 40);
            // milky on purpose: the backdrop behind frosted glass varies from near-black
            // to near-white between levels (dark level geometry blurred into blocks behind the
            // panel), and the text colours are dark slate, so the surface has to stay light
            // enough for them no matter what is behind the panel
            float const milkMix = frostedLightSurface() ? 0.55f : 0.62f;
            shape.tint.r += (milk.r / 255.f - shape.tint.r) * milkMix;
            shape.tint.g += (milk.g / 255.f - shape.tint.g) * milkMix;
            shape.tint.b += (milk.b / 255.f - shape.tint.b) * milkMix;
            shape.tint2.r += (milk.r / 255.f - shape.tint2.r) * milkMix;
            shape.tint2.g += (milk.g / 255.f - shape.tint2.g) * milkMix;
            shape.tint2.b += (milk.b / 255.f - shape.tint2.b) * milkMix;
        }
        shape.rim = frosted
            ? std::clamp(border.a * 0.75f + (control ? 0.06f : 0.f), 0.04f, 0.34f)
            : std::clamp(border.a * 0.9f + (control ? 0.08f : 0.f), 0.05f, 0.4f);
        shape.lift = control ? (frosted ? 0.018f : 0.03f) : 0.f;
        shape.frost = frosted ? 1.f : 0.f;
        glass::batchFor(node)->shapes.push_back(shape);
    }

    // glossy card in the selected theme's colours: the fill is the theme accent itself
    // (gradient themes sweep it toward the secondary across the card) and the rim goes
    // full accent while the card is active. One layer only, no sheen strips on top.
    void drawGlossyThemeCard(CCDrawNode* node, CCRect const& rect, bool active, bool dimmed) {
        ccColor4F const fill = dimmed ? panelTint(3) : color4(accentColor(), active ? 62 : 40);
        ccColor4F const border = active ? color4(accentColor(), 255) : panelTint(34);
        drawCurvedRect(node, rect, 10.f, fill, border, active ? 1.5f : 1.f, 0.82f);
    }

    CCRect customAddRect() {
        return CCRect(CONTENT_X + 448.f, 33.f, 104.f, 30.f);
    }

    CCRect customRemoveRect() {
        return CCRect(CONTENT_X + 352.f, 33.f, 88.f, 30.f);
    }

    CCRect stageRenameRect() {
        return CCRect(CONTENT_RIGHT - 170.f, STAGE_NAME_Y - 16.f, 170.f, 32.f);
    }

    CCRect stageKeyRect() {
        return CCRect(CONTENT_RIGHT - 168.f, 170.f, 152.f, 28.f);
    }

    float tickRowY(int row) {
        return row == 0 ? STAGE_TIMING_ALL_Y : STAGE_TIMING_WAVE_Y;
    }

    CCRect tickButtonRect(int row, int which) {
        return CCRect(TICK_BTN_X[which], tickRowY(row) - TICK_BTN_H * 0.5f, TICK_BTN_W, TICK_BTN_H);
    }

    CCRect tickValueRect(int row) {
        return CCRect(TICK_VALUE_X, tickRowY(row) - 16.f, TICK_VALUE_W, 32.f);
    }

    float stageBarY(int row) {
        return row == 0 ? STAGE_BAR_ALL_Y : STAGE_BAR_WAVE_Y;
    }

    CCRect tickSliderRect(int row) {
        return CCRect(STAGE_BAR_X, stageBarY(row) - 18.f, STAGE_BAR_WIDTH, 36.f);
    }

    CCRect stageSlotRect(int index) {
        return CCRect(
            STAGE_TRACK_X + STAGE_TRACK_PADDING + static_cast<float>(index) * (stageSlotWidth() + STAGE_TRACK_GAP),
            STAGE_TRACK_Y,
            stageSlotWidth(),
            STAGE_TRACK_HEIGHT
        );
    }

    CCRect stageCellRect(int index) {
        auto slot = stageSlotRect(index);
        return CCRect(
            slot.getMinX(),
            STAGE_TRACK_Y + (STAGE_TRACK_HEIGHT - STAGE_CELL_HEIGHT) * 0.5f,
            slot.size.width,
            STAGE_CELL_HEIGHT
        );
    }

    float tabSlotCenterY(int slot) {
        return TAB_SLOT_TOP_Y - static_cast<float>(slot) * TAB_SLOT_STEP;
    }

    CCRect tabSlotRect(int index) {
        // the hit rect has to sit on the same centre as the slot node (352, 280, 208,
        // 136); the old +32 offset lifted every rect into the slot above it, so the
        // bottom of Stage overlapped Modes
        return CCRect(
            8.f,
            tabSlotCenterY(index) - TAB_SLOT_STEP * 0.5f,
            TAB_SLOT_WIDTH,
            TAB_SLOT_STEP
        );
    }

    std::string tabName(int index) {
        static char const* names[TAB_COUNT] = { "log", "stage", "settings", "modes", "orbs" };
        if (index < 0 || index >= TAB_COUNT) {
            return {};
        }
        return tr(names[index]);
    }

    CCRect modeTickCellRect(int index) {
        int const column = index % 4;
        int const row = index / 4;
        float const rowWidth = 4.f * MODE_TICK_TILE_W + 3.f * MODE_TICK_TILE_GAP;
        float const startX = CONTENT_X + (CONTENT_WIDTH - rowWidth) * 0.5f;
        return CCRect(
            startX + static_cast<float>(column) * (MODE_TICK_TILE_W + MODE_TICK_TILE_GAP),
            MODE_TICK_ROW_TOP - static_cast<float>(row) * (MODE_TICK_TILE_H + MODE_TICK_TILE_GAP) - MODE_TICK_TILE_H,
            MODE_TICK_TILE_W,
            MODE_TICK_TILE_H
        );
    }

    CCRect modeTickStepRect(int index, int which) {
        auto cell = modeTickCellRect(index);
        float const boxW = 55.f;
        float const boxH = 24.f;
        float const x = cell.getMinX() + ((which % 2) == 0 ? 8.f : 69.f);
        float const y = cell.getMinY() + (which < 2 ? 34.f : 6.f);
        return CCRect(x, y, boxW, boxH);
    }

    CCRect modeTickIconRect(int index) {
        auto cell = modeTickCellRect(index);
        return CCRect(cell.getMidX() - 13.5f, cell.getMaxY() - 48.f, 27.f, 27.f);
    }

    CCRect modeTicksAutoRect() {
        return CCRect(CONTENT_RIGHT - 96.f, SETTINGS_HEADER_Y - 16.f, 96.f, 32.f);
    }

    CCRect orbTileCellRect(int index) {
        int const column = index % 5;
        int const row = index / 5;
        float const rowWidth = 5.f * ORB_TILE_W + 4.f * ORB_TILE_GAP;
        float const startX = CONTENT_X + (CONTENT_WIDTH - rowWidth) * 0.5f;
        return CCRect(
            startX + static_cast<float>(column) * (ORB_TILE_W + ORB_TILE_GAP),
            ORB_TILE_ROW_TOP - static_cast<float>(row) * (ORB_TILE_H + ORB_TILE_GAP) - ORB_TILE_H,
            ORB_TILE_W,
            ORB_TILE_H
        );
    }

    CCRect orbTileStepRect(int index, int which) {
        auto cell = orbTileCellRect(index);
        float const boxW = 44.f;
        float const boxH = 24.f;
        float const x = cell.getMinX() + ((which % 2) == 0 ? 6.f : 56.f);
        float const y = cell.getMinY() + (which < 2 ? 34.f : 6.f);
        return CCRect(x, y, boxW, boxH);
    }

    CCRect orbTileIconRect(int index) {
        auto cell = orbTileCellRect(index);
        return CCRect(cell.getMidX() - 13.f, cell.getMaxY() - 46.f, 26.f, 26.f);
    }

    CCRect orbTilesAutoRect() {
        return CCRect(CONTENT_RIGHT - 96.f, SETTINGS_HEADER_Y - 16.f, 96.f, 32.f);
    }

    CCRect logExpandRect() {
        return CCRect(LOG_EXPAND_X, COPY_Y, LOG_EXPAND_WIDTH, LOG_EXPAND_HEIGHT);
    }

    CCRect logPaneRect() {
        return CCRect(LOG_X, LOG_PANE_BOTTOM, LOG_WIDTH, LOG_PANE_TOP - LOG_PANE_BOTTOM);
    }

    CCRect logViewCardRect() {
        return CCRect(LOG_VIEW_CARD_X, LOG_VIEW_CARD_Y, LOG_VIEW_CARD_WIDTH, LOG_VIEW_CARD_HEIGHT);
    }

    CCRect logViewCloseRect() {
        auto card = logViewCardRect();
        return CCRect(card.getMaxX() - 42.f, card.getMaxY() - 42.f, 28.f, 28.f);
    }

    CCRect logViewListRect() {
        auto card = logViewCardRect();
        return CCRect(card.getMinX() + 8.f, card.getMinY() + 10.f, card.size.width - 16.f, card.size.height - 78.f);
    }

    CCRect creditsRect() {
        return CCRect(CONTENT_RIGHT - 88.f, SETTINGS_HEADER_Y - 12.f, 88.f, 24.f);
    }

    CCRect creditsCardRect() {
        return CCRect(
            (DECK_WIDTH - CREDITS_CARD_WIDTH) * 0.5f,
            (DECK_HEIGHT - CREDITS_CARD_HEIGHT) * 0.5f,
            CREDITS_CARD_WIDTH,
            CREDITS_CARD_HEIGHT
        );
    }

    CCRect creditsCloseRect() {
        auto card = creditsCardRect();
        return CCRect(card.getMaxX() - 46.f, card.getMaxY() - 46.f, 30.f, 30.f);
    }

    CCRect configButtonRect(int index) {
        float const x = CONTENT_X + static_cast<float>(index) * (CONFIG_BUTTON_WIDTH + CONFIG_BUTTON_GAP);
        return CCRect(x, CONFIG_BUTTON_Y - CONFIG_BUTTON_HEIGHT * 0.5f, CONFIG_BUTTON_WIDTH, CONFIG_BUTTON_HEIGHT);
    }

    CCPoint swatchCenter(int index) {
        if (index < CLASSIC_THEME_COUNT) {
            return CCPoint(SWATCH_X + static_cast<float>(index) * SWATCH_PITCH, SWATCH_Y);
        }
        int const seasonalIndex = index - CLASSIC_THEME_COUNT - GRADIENT_THEME_COUNT;
        if (seasonalIndex >= 0) {
            return CCPoint(
                GRADIENT_SWATCH_START_X + static_cast<float>(seasonalIndex) * GRADIENT_SWATCH_PITCH,
                SEASONAL_SWATCH_Y
            );
        }
        int const gradientIndex = std::clamp(index - CLASSIC_THEME_COUNT, 0, GRADIENT_THEME_COUNT - 1);
        return CCPoint(
            GRADIENT_SWATCH_START_X + static_cast<float>(gradientIndex) * GRADIENT_SWATCH_PITCH,
            GRADIENT_SWATCH_Y
        );
    }

    CCRect swatchRect(int index) {
        CCPoint const center = swatchCenter(index);
        return CCRect(
            center.x - SWATCH_HIT * 0.5f,
            center.y - SWATCH_ROW_STEP * 0.5f,
            SWATCH_HIT,
            SWATCH_ROW_STEP
        );
    }

    CCRect settingsCellRect(int index) {
        // sequential full-width rows, top to bottom in cell-id order: desktop has 48pt pitch,
        // mobile packs five rows (including shadow toggle) with a slightly tighter pitch
        if (isMobileHost()) {
            int const slot = std::clamp(index, 0, 4);
            float const height = SETTINGS_MOBILE_ROW_HEIGHT;
            return CCRect(CONTENT_X, SETTINGS_MOBILE_ROW_Y[slot] - height * 0.5f, CONTENT_WIDTH, height);
        }
        int const slot = std::clamp(index, 0, 3);
        return CCRect(CONTENT_X, SETTINGS_ROW_Y[slot] - SETTINGS_ROW_HEIGHT * 0.5f, CONTENT_WIDTH, SETTINGS_ROW_HEIGHT);
    }

    CCRect settingsStepRect(int cell, bool plus) {
        auto rect = settingsCellRect(cell);
        float const size = isMobileHost() ? 30.f : 34.f;
        float const x = plus ? rect.getMaxX() - 46.f : rect.getMaxX() - 88.f;
        return CCRect(x, rect.getMidY() - size * 0.5f, size, size);
    }

    CCRect shadowToggleRect() {
        return settingsCellRect(4);
    }

    bool isTerminalButtonShown() {
        return isTerminalEnabled() && (!isMobileHost() || desktopControlsActive());
    }

    CCRect modListRect() {
        // under the config buttons: next to the terminal button, or the whole line without it
        float const left = isTerminalButtonShown() ? TERMINAL_X + TERMINAL_WIDTH + CONFIG_BUTTON_GAP : CONTENT_X;
        return CCRect(left, TERMINAL_Y, CONTENT_RIGHT - left, TERMINAL_HEIGHT);
    }

    CCRect terminalRect() {
        return CCRect(TERMINAL_X, TERMINAL_Y, TERMINAL_WIDTH, TERMINAL_HEIGHT);
    }

    char const* stageName(int index) {
        static char const* names[STAGE_TABLE_SIZE] = {
            "tight", "quick", "steady", "flow", "deep", "wide", "max", "raw",
        };
        if (index < 0 || index >= STAGE_TABLE_SIZE) {
            return "unknown";
        }
        return names[index];
    }

    char const* stageLabelAt(int index) {
        if (index >= 0 && index < STAGE_TABLE_SIZE) {
            return stageName(index);
        }
        static char const* customNames[CUSTOM_STAGE_LIMIT] = { "c1", "c2", "c3", "c4" };
        loadCustomStages();
        int custom = index - STAGE_TABLE_SIZE;
        if (custom >= 0 && custom < static_cast<int>(g_customStages.size()) && custom < CUSTOM_STAGE_LIMIT) {
            return customNames[custom];
        }
        return "?";
    }

    // the short label on the stage strip. a name the player typed is never translated
    std::string stageChipText(int index) {
        auto const* custom = customStageFor(index);
        return custom && !custom->name.empty() ? custom->name : tr(stageLabelAt(index));
    }

    std::string stageTitleAt(int index) {
        if (auto const* custom = customStageFor(index); custom && !custom->name.empty()) {
            return custom->name;
        }
        if (index >= STAGE_TABLE_SIZE) {
            return fmt::format("{} {}", tr("custom"), index - STAGE_TABLE_SIZE + 1);
        }
        return tr(stageLabelAt(index));
    }

    std::string stageKeySetting(int stageIndex) {
        if (stageIndex >= 0 && stageIndex < STAGE_TABLE_SIZE) {
            return fmt::format("keybind-stage-{}", stageName(stageIndex));
        }
        int customIndex = stageIndex - STAGE_TABLE_SIZE;
        if (customIndex >= 0 && customIndex < CUSTOM_STAGE_LIMIT) {
            return fmt::format("keybind-stage-c{}", customIndex + 1);
        }
        return {};
    }

    std::string stageKeyText(int stageIndex) {
        auto settingName = stageKeySetting(stageIndex);
        if (settingName.empty()) {
            return tr("unbound");
        }
        return lowercaseText(keybindList(settingName));
    }

    bool keybindOnSetting(std::string_view settingName, Keybind const& candidate) {
        auto keybinds = Mod::get()->getSettingValue<std::vector<Keybind>>(settingName);
        for (auto const& keybind : keybinds) {
            if (keybind == candidate) {
                return true;
            }
        }
        return false;
    }

    std::string keybindOwnerName(Keybind const& candidate, std::string const& ignoredSetting) {
        if (ignoredSetting != KEYBIND_STAGE && keybindOnSetting(KEYBIND_STAGE, candidate)) {
            return "cycle stages";
        }
        if (ignoredSetting != KEYBIND_TERMINAL && keybindOnSetting(KEYBIND_TERMINAL, candidate)) {
            return "control panel";
        }
        for (int stageIndex = 0; stageIndex < STAGE_TABLE_SIZE + CUSTOM_STAGE_LIMIT; ++stageIndex) {
            auto settingName = stageKeySetting(stageIndex);
            if (settingName.empty() || settingName == ignoredSetting) {
                continue;
            }
            if (keybindOnSetting(settingName, candidate)) {
                auto ownerTitle = stageTitleAt(stageIndex);
                return trFormat(tr("stage: {0}"), ownerTitle);
            }
        }
        return {};
    }

    void fitLabelToWidth(CCLabelBMFont* label, float maxWidth) {
        if (!label || maxWidth <= 0.f) {
            return;
        }
        float width = label->getContentSize().width * label->getScale();
        if (width > maxWidth && width > 0.f) {
            label->setScale(label->getScale() * maxWidth / width);
        }
    }
    // lucide icon sprite (white strokes on transparency, rasterized at 96px):
    // tinting multiplies the white, so theme colours apply per-icon for free.
    // paths are passed as _spr literals at the call site; missing files degrade
    // to label-only controls instead of holes
    CCSprite* makePanelIcon(std::string const& path, float size, ccColor3B tint) {
        if (path.empty()) {
            return nullptr;
        }
        auto* sprite = CCSprite::create(path.c_str());
        if (!sprite) {
            return nullptr;
        }
        // contentSize is in points, not pixels, so scale by it directly or icons render at
        // a fraction of the requested size on hidpi displays
        float const contentWidth = sprite->getContentSize().width;
        if (contentWidth > 0.f) {
            sprite->setScale(size / contentWidth);
        }
        sprite->setColor(tint);
        return sprite;
    }

    ccColor3B onAccentColor();

    CCNode* makeDeckButton(CCNode* parent, CCRect const& rect, std::string const& text, bool isFilled, bool useDisplayFont, float fontScale, bool isTinted = false, std::string const& iconPath = "", float iconSize = 15.f) {
        auto* button = CCNode::create();
        button->setContentSize(CCSize(rect.size.width, rect.size.height));
        button->setAnchorPoint(CCPoint(0.5f, 0.5f));
        button->setPosition(CCPoint(rect.getMidX(), rect.getMidY()));

        ccColor4F transparent = color4(0, 0, 0, 0);
        auto* background = makeDrawNode();
        float radius = std::min(rect.size.height * 0.32f, 10.f);
        if (isFilled) {
            drawCurvedRect(background, CCRect(0.f, 0.f, rect.size.width, rect.size.height), radius, color4(accentColor(), 238), panelTint(44), 1.f);
        }
        else if (isTinted) {
            drawCurvedRect(background, CCRect(0.f, 0.f, rect.size.width, rect.size.height), radius, color4(accentColor(), 18), color4(accentColor(), 112), 1.f);
        }
        else {
            drawCurvedRect(background, CCRect(0.f, 0.f, rect.size.width, rect.size.height), radius, panelTint(6), panelTint(20), 1.f);
        }
        button->addChild(background);

        ccColor3B labelTint = softTextColor();
        if (isFilled) {
            labelTint = onAccentColor();
        }
        else if (isTinted) {
            labelTint = accentColor();
        }
        {
            CCLabelBMFont* label = text.empty() ? nullptr : makeLabel(text, useDisplayFont, fontScale, labelTint);
            float labelWidth = 0.f;
            if (label) {
                // translated strings run wider than the english they were sized for;
                // shrink to fit instead of spilling over neighbouring controls
                fitLabelToWidth(label, rect.size.width - 12.f - (iconPath.empty() ? 0.f : 26.f));
                labelWidth = label->getContentSize().width * label->getScale();
            }
            float const iconAdvance = iconPath.empty() ? 0.f : iconSize + 6.f;
            float const labelCenterX = rect.size.width * 0.5f + iconAdvance * 0.5f;
            if (label) {
                label->setPosition(CCPoint(labelCenterX, rect.size.height * 0.5f));
                button->addChild(label);
            }
            auto* icon = makePanelIcon(iconPath, iconSize, labelTint);
            if (icon) {
                if (!label) {
                    icon->setPosition(CCPoint(rect.size.width * 0.5f, rect.size.height * 0.5f));
                }
                else {
                    // icon+label form one centred group: icon sits left of the text
                    float const iconX = labelCenterX - labelWidth * 0.5f - 6.f - iconSize * 0.5f;
                    icon->setPosition(CCPoint(std::max(iconX, iconSize * 0.5f + 3.f), rect.size.height * 0.5f));
                }
                button->addChild(icon);
            }
            else if (!label && !iconPath.empty()) {
                // icon-only button with a missing sprite: keep a visible affordance
                if (auto* fallback = makeLabel("x", useDisplayFont, fontScale, labelTint)) {
                    fallback->setPosition(CCPoint(rect.size.width * 0.5f, rect.size.height * 0.5f));
                    button->addChild(fallback);
                }
            }
        }
        parent->addChild(button, 4);
        return button;
    }

    // readable text colour on a solid accent fill: dark on light accents, soft on dark ones
    ccColor3B onAccentColor() {
        auto accent = accentColor();
        int const luminance = accent.r * 299 + accent.g * 587 + accent.b * 114;
        return luminance > 150 * 1000 ? color3(20, 21, 26) : color3(246, 247, 252);
    }

    // value labels now swap in place without a scale pop

    CCNode* makeStepButton(CCNode* parent, CCRect const& rect, bool pointsForward) {
        auto* button = CCNode::create();
        button->setContentSize(CCSize(rect.size.width, rect.size.height));
        button->setAnchorPoint(CCPoint(0.5f, 0.5f));
        button->setPosition(CCPoint(rect.getMidX(), rect.getMidY()));

        auto* background = makeDrawNode();

        float midX = rect.size.width * 0.5f;
        float midY = rect.size.height * 0.5f;
        drawCurvedRect(
            background,
            CCRect(0.f, 0.f, rect.size.width, rect.size.height),
            6.f,
            panelTint(6),
            panelTint(18),
            1.f
        );

        CCPoint top = CCPoint(pointsForward ? midX - 3.5f : midX + 3.5f, midY + 8.f);
        CCPoint tip = CCPoint(pointsForward ? midX + 4.5f : midX - 4.5f, midY);
        CCPoint bottom = CCPoint(pointsForward ? midX - 3.5f : midX + 3.5f, midY - 8.f);
        background->drawSegment(top, tip, 2.f, color4(softTextColor(), 245));
        background->drawSegment(tip, bottom, 2.f, color4(softTextColor(), 245));
        button->addChild(background);
        parent->addChild(button, 4);
        return button;
    }

    // bytes of the codepoint that starts with this lead byte. counting characters instead of
    // bytes matters here: a cyrillic letter is two bytes, so a byte cut lands inside one and
    // leaves the label with nothing it can draw
    size_t utf8Width(char lead) {
        auto const value = static_cast<unsigned char>(lead);
        if (value < 0x80) {
            return 1;
        }
        if ((value >> 5) == 0x6) {
            return 2;
        }
        if ((value >> 4) == 0xE) {
            return 3;
        }
        if ((value >> 3) == 0x1E) {
            return 4;
        }
        return 1;
    }

    std::string singleLineLog(std::string text) {
        for (auto& character : text) {
            if (character == '\n' || character == '\r' || character == '\t') {
                character = ' ';
            }
        }
        // no length cap here: the render path below wraps long lines instead of cutting
        // them off with an ellipsis. only trim the ends so wrapping starts cleanly
        size_t start = 0;
        while (start < text.size() && text[start] == ' ') {
            ++start;
        }
        size_t end = text.size();
        while (end > start && text[end - 1] == ' ') {
            --end;
        }
        if (start > 0 || end < text.size()) {
            text = text.substr(start, end - start);
        }
        return text;
    }

    std::string fitLogLine(CCLabelBMFont* label, std::string text, float maxWidth) {
        if (!label) {
            return text;
        }
        label->setString(uiText(text).c_str());
        if (label->getContentSize().width * label->getScale() <= maxWidth) {
            return text;
        }
        while (text.size() > 3) {
            // drop a whole character, not a byte: half of a cyrillic letter draws as nothing,
            // so it would just push the ellipsis around without shortening the line
            size_t cut = text.size() - 1;
            while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) {
                --cut;
            }
            text.resize(cut);
            std::string candidate = text + "...";
            label->setString(uiText(candidate).c_str());
            if (label->getContentSize().width * label->getScale() <= maxWidth) {
                return candidate;
            }
        }
        label->setString(uiText("").c_str());
        return {};
    }

    // true when a log line belongs to one of the dimmed background groups. english is matched
    // as-is, and every other language through the literal part of the translated format string
    // (the text before the first placeholder), so the dimming survives translation
    bool logLineIsLowPriority(std::string const& text, std::string_view english, std::string_view formatKey) {
        if (text.find(english) != std::string::npos) {
            return true;
        }
        if (uiLanguage() == LANG_EN) {
            return false;
        }
        auto const translated = tr(std::string(formatKey));
        auto const brace = translated.find('{');
        auto const prefix = translated.substr(0, brace);
        return !prefix.empty() && text.find(prefix) != std::string::npos;
    }

    // wraps one log entry against the real bitmap font so long lines stay complete and
    // readable instead of ending in '...'. continuation lines start one level in so the
    // block still reads as a single entry
    std::vector<std::string> wrapLogEntry(
        CCLabelBMFont* measure,
        std::string const& raw,
        float maxWidth,
        float scale,
        bool latest
    ) {
        std::string const text = singleLineLog(raw);
        std::string const firstPrefix = latest ? "> " : "  ";
        std::string const contPrefix = "    ";
        std::vector<std::string> lines;
        if (!measure) {
            lines.push_back(firstPrefix + text);
            return lines;
        }
        measure->setScale(scale);
        auto fits = [&](std::string const& candidate) {
            measure->setString(uiText(candidate).c_str());
            return measure->getContentSize().width * scale <= maxWidth;
        };
        std::string current = firstPrefix;
        bool hasContent = false;
        auto flush = [&]() {
            if (hasContent) {
                lines.push_back(current);
                current = contPrefix;
                hasContent = false;
            }
        };
        size_t pos = 0;
        while (pos < text.size()) {
            while (pos < text.size() && text[pos] == ' ') {
                ++pos;
            }
            if (pos >= text.size()) {
                break;
            }
            size_t end = text.find(' ', pos);
            if (end == std::string::npos) {
                end = text.size();
            }
            std::string word = text.substr(pos, end - pos);
            pos = end;
            if (hasContent) {
                std::string candidate = current + " " + word;
                if (fits(candidate)) {
                    current = std::move(candidate);
                    continue;
                }
                flush();
            }
            std::string candidate = current + word;
            if (fits(candidate)) {
                current = std::move(candidate);
                hasContent = true;
                continue;
            }
            // a single token wider than the pane (a url or a long path) breaks by codepoint
            size_t index = 0;
            while (index < word.size()) {
                size_t width = utf8Width(word[index]);
                if (width < 1 || index + width > word.size()) {
                    width = 1;
                }
                std::string piece = word.substr(index, width);
                std::string next = current + piece;
                if (hasContent && !fits(next)) {
                    flush();
                    next = current + piece;
                }
                current = std::move(next);
                hasContent = true;
                index += width;
            }
        }
        flush();
        if (lines.empty()) {
            lines.push_back(firstPrefix);
        }
        return lines;
    }

    struct LogDisplayLine {
        std::string text;
        int entry = -1;
        float scale = 1.f;
        bool latest = false;
        bool lowPriority = false;
    };

    struct LogLayoutResult {
        std::vector<LogDisplayLine> lines; // full log, oldest line first, newest line last
        int totalLines = 0;
        int latestLines = 0;
    };

    LogLayoutResult buildFullLogLayout(
        CCLabelBMFont* measure,
        std::vector<std::string> const& logs,
        float maxWidth,
        float baseScale,
        bool markLatest
    ) {
        LogLayoutResult result;
        for (int entry = 0; entry < static_cast<int>(logs.size()); ++entry) {
            std::string const clean = singleLineLog(logs[static_cast<size_t>(entry)]);
            bool const latest = markLatest && entry == static_cast<int>(logs.size()) - 1;
            // these lines are background noise, so they are drawn dimmer. the log stores the
            // translated line, so the check has to recognise it in the active language too
            bool const lowPriority = logLineIsLowPriority(clean, "host os", "host os: {} ({})")
                || logLineIsLowPriority(clean, "loader", "loader")
                || logLineIsLowPriority(clean, "version check", "version check: up to date (v{})");
            float const roleScale = latest ? 1.f : (lowPriority ? 0.88f : 0.97f);
            float const scale = baseScale * roleScale;
            auto wrapped = wrapLogEntry(measure, clean, maxWidth, scale, latest);
            if (latest) {
                result.latestLines = static_cast<int>(wrapped.size());
            }
            for (auto const& line : wrapped) {
                result.lines.push_back({ line, entry, scale, latest, lowPriority });
            }
        }
        result.totalLines = static_cast<int>(result.lines.size());
        return result;
    }

    void renderLogLabels(
        CCLabelBMFont* const* labels,
        int rowCount,
        LogLayoutResult const& layout,
        int startLine,
        int lineCount,
        float firstY,
        float lineStep,
        ccColor3B latestColor
    ) {
        int const blank = std::max(0, rowCount - lineCount);
        for (int row = 0; row < rowCount; ++row) {
            auto* label = labels[row];
            if (!label) {
                continue;
            }
            int const localLine = row - blank;
            int const lineIndex = startLine + localLine;
            if (localLine < 0 || localLine >= lineCount || lineIndex < 0 || lineIndex >= layout.totalLines) {
                label->setString(uiText("").c_str());
                continue;
            }
            auto const& line = layout.lines[static_cast<size_t>(lineIndex)];
            label->setScale(line.scale);
            label->setString(uiText(line.text).c_str());
            label->setColor(line.latest ? latestColor : logTextColor());
            label->setOpacity(line.latest ? 255 : (line.lowPriority ? 150 : 232));
            label->setPosition(CCPoint(label->getPositionX(), firstY - static_cast<float>(row) * lineStep));
        }
    }

    void renderEmptyLogLabels(
        CCLabelBMFont* const* labels,
        int rowCount,
        CCLabelBMFont* measure,
        std::string const& message,
        float maxWidth,
        float scale,
        float firstY,
        float lineStep
    ) {
        auto wrapped = wrapLogEntry(measure, message, maxWidth, scale, true);
        int const total = static_cast<int>(wrapped.size());
        int start = std::max(0, total - rowCount);
        int const count = std::min(rowCount, total - start);
        int const blank = rowCount - count;
        for (int row = 0; row < rowCount; ++row) {
            auto* label = labels[row];
            if (!label) {
                continue;
            }
            int const localLine = row - blank;
            if (localLine < 0 || localLine >= count) {
                label->setString(uiText("").c_str());
                continue;
            }
            label->setScale(scale);
            label->setString(uiText(wrapped[static_cast<size_t>(start + localLine)]).c_str());
            label->setColor(faintTextColor());
            label->setOpacity(232);
            label->setPosition(CCPoint(label->getPositionX(), firstY - static_cast<float>(row) * lineStep));
        }
    }

    void drawLogScrollbar(CCDrawNode* node, CCRect const& track, int total, int visible, float scroll) {
        if (!node || total <= visible || track.size.height <= 4.f) {
            return;
        }
        float const top = track.getMaxY();
        float const bottom = track.getMinY();
        float const height = top - bottom;
        float const thumbH = std::max(14.f, height * static_cast<float>(visible) / static_cast<float>(total));
        int const maxScroll = std::max(0, total - visible);
        float const progress = maxScroll > 0 ? std::clamp(scroll / static_cast<float>(maxScroll), 0.f, 1.f) : 0.f;
        float const thumbTop = top - (height - thumbH) * (1.f - progress);
        float const x = track.getMidX();
        node->drawSegment(CCPoint(x, bottom), CCPoint(x, top), 3.f, panelTint(20));
        node->drawSegment(CCPoint(x, thumbTop - thumbH), CCPoint(x, thumbTop), 3.f, color4(accentColor(), 150));
    }

    template <class T>
    T* findDescendant(CCNode* node) {
        if (!node) {
            return nullptr;
        }
        if (auto* match = childByType<T>(node)) {
            return match;
        }
        if (auto* children = node->getChildren()) {
            for (unsigned int index = 0; index < children->count(); ++index) {
                auto* child = static_cast<CCNode*>(children->objectAtIndex(index));
                if (auto* match = findDescendant<T>(child)) {
                    return match;
                }
            }
        }
        return nullptr;
    }

    bool editorSceneActive(CCScene* scene) {
        if (!scene) {
            return false;
        }
        if (scene == g_currentScene) {
            // walking a scene is only safe while it is alive, so the scene event caches it
            return g_currentSceneIsEditor;
        }
        return findDescendant<LevelEditorLayer>(scene) != nullptr;
    }

    bool inEditor() {
        if (g_inEditor) {
            return true;
        }
        auto* manager = GameManager::get();
        if (manager && manager->m_playLayer) {
            return false;
        }
        return editorSceneActive(CCScene::get());
    }

    constexpr char const* TUTORIAL_DONE_KEY = "tutorial-done";
    constexpr float TUTORIAL_CARD_W = 410.f;

    constexpr int TF_NONE = -1;
    constexpr int TF_LOGO = 0;
    constexpr int TF_HEADER = 1;
    constexpr int TF_DISMISS = 2;
    constexpr int TF_TAB0 = 3;
    constexpr int TF_TAB1 = 4;
    constexpr int TF_TAB2 = 5;
    constexpr int TF_LOGPANE = 6;
    constexpr int TF_COPY = 7;
    constexpr int TF_STAGETRACK = 8;
    constexpr int TF_CUSTOM = 9;
    constexpr int TF_SLIDER = 10;
    constexpr int TF_SWATCHES = 11;
    constexpr int TF_CONFIG = 12;

    // The tutorial card is a fixed grid of lines, and english was hand-wrapped to it. No
    // other language breaks on the same words, so a translated sentence is re-wrapped here
    // and each line is then fitted to the card width by the code that draws it. The budget is
    // counted in tenths of a latin character: a byte count would wrap a cyrillic sentence at
    // half the length it should, and cyrillic letters are also a little wider than latin ones.
    constexpr size_t TUTORIAL_LINE_UNITS = 44 * 10;

    size_t tutorialCharUnits(std::string_view word) {
        size_t units = 0;
        for (size_t index = 0; index < word.size();) {
            size_t const width = utf8Width(word[index]);
            unsigned int codepoint = static_cast<unsigned char>(word[index]);
            if (width > 1 && index + width <= word.size()) {
                codepoint = static_cast<unsigned char>(word[index]) & (0xFFu >> (width + 1));
                for (size_t offset = 1; offset < width; ++offset) {
                    codepoint = (codepoint << 6) | (static_cast<unsigned char>(word[index + offset]) & 0x3Fu);
                }
            }
            units += (codepoint >= 0x400 && codepoint <= 0x4FF) ? 12 : 10;
            index += width;
        }
        return units;
    }

    std::vector<std::string> wrapTutorialLines(std::string const& sentence) {
        std::vector<std::string> lines;
        std::string current;
        size_t start = 0;
        while (start < sentence.size()) {
            size_t end = sentence.find(' ', start);
            if (end == std::string::npos) {
                end = sentence.size();
            }
            auto word = sentence.substr(start, end - start);
            if (!current.empty()
                && tutorialCharUnits(current) + 10 + tutorialCharUnits(word) > TUTORIAL_LINE_UNITS) {
                lines.push_back(current);
                current.clear();
            }
            if (!current.empty()) {
                current += " ";
            }
            current += word;
            start = end + 1;
        }
        if (!current.empty()) {
            lines.push_back(current);
        }
        if (lines.empty()) {
            lines.push_back(sentence);
        }
        return lines;
    }

    void addTutorialLines(std::vector<std::string>& into, std::string const& sentence) {
        for (auto& line : wrapTutorialLines(tr(sentence))) {
            into.push_back(std::move(line));
        }
    }

    struct TutorialStep {
        std::string title;
        int tab;
        std::vector<std::string> lines;
        int cursor;
        bool tap;
        int focus;
        int cursor2;
        bool stylePicker = false;
    };

    std::vector<TutorialStep> tutorialSteps() {
        bool const mobile = isMobileHost();
        bool const touchControls = mobile && !desktopControlsActive();
        std::vector<TutorialStep> steps;

        auto build = [](std::vector<std::string> const& sentences) {
            std::vector<std::string> lines;
            for (auto const& sentence : sentences) {
                addTutorialLines(lines, sentence);
            }
            return lines;
        };

        // the key names are runtime values, so these two lines are formatted before the
        // sentences are wrapped
        std::string panelCloseLine = "close it any time with the x in the top right.";
        if (!touchControls) {
            auto const panelKeyName = panelKey();
            panelCloseLine = trFormat(tr("close it with the x or {0}."), panelKeyName);
        }
        std::string stageSwitchLine = "tap a stage to switch to it.";
        if (!touchControls) {
            auto const stageKeyName = stageKey();
            stageSwitchLine = trFormat(tr("tap a stage to switch, or press {0} to cycle."), stageKeyName);
        }

        steps.push_back({ tr("welcome to afterflow"), -1, build({
            "afterflow fixes your early clicks so they land accurately. this quick tour shows what each tab does, and you can skip it right now.",
        }), TF_NONE, false, TF_LOGO, TF_NONE });
        steps.push_back({ tr("the panel"), 0, build({
            "the game pauses while this panel is open.",
            panelCloseLine,
            "the text up top shows whether the buffer is on.",
            "tap the afterflow logo any time to replay this tour.",
        }), TF_DISMISS, false, TF_HEADER, TF_NONE });
        auto logSentences = std::vector<std::string>{
            "a live feed of what afterflow is doing: stage changes, predictions and update checks.",
            "copy puts the whole log on your clipboard.",
        };
        if (!mobile) {
            logSentences.push_back("terminal opens the log in its own window.");
        }
        steps.push_back({ tr("log tab"), -1, build(logSentences), TF_TAB0, true, TF_LOGPANE, TF_COPY });
        steps.push_back({ tr("stage tab"), -1, build({
            "a stage is how far afterflow may delay a click to fix it.",
            "the numbers are ticks: 4 ticks is one frame at 60 fps.",
            "a higher stage can correct earlier clicks.",
            stageSwitchLine,
            "the last stage is off, so your clicks are left untouched.",
        }), TF_TAB1, true, TF_STAGETRACK, TF_NONE });
        steps.push_back({ tr("custom stages"), 1, build({
            "tap + custom to copy the selected stage (up to 4).",
            "then drag the slider, tap the number and type, or use -5 / -1 / +1 / +5 to set the delay for all and wave.",
            "remove deletes the selected custom stage.",
        }), TF_CUSTOM, false, TF_CUSTOM, TF_SLIDER });
        steps.push_back({ tr("settings tab"), -1, build({
            "pick a theme to change the panel colors.",
            "credits (top right) shows who helped make this.",
            "export copies your tuning as json, import loads it back.",
        }), TF_TAB2, true, TF_SWATCHES, TF_CONFIG });
        steps.push_back({ tr("pick your style"), 2, build({
            "classic is solid, glass is clear, frosted is milky. tap one to try it right now.",
            "you can change it later in settings.",
        }), TF_NONE, false, TF_NONE, TF_NONE, true });
        steps.push_back({ tr("you're all set"), -1, build({
            "that's everything.",
            "tap the afterflow logo any time to see this tour again.",
        }), TF_NONE, false, TF_LOGO, TF_NONE });
        return steps;
    }
    float tutorialCardHeight(size_t lineCount) {
        return 142.f + 22.f * static_cast<float>(lineCount);
    }

    CCRect tutorialSkipRect(CCPoint const& origin) {
        return CCRect(origin.x + 22.f, origin.y + 16.f, 100.f, 32.f);
    }

    CCRect tutorialNextRect(CCPoint const& origin) {
        return CCRect(origin.x + TUTORIAL_CARD_W - 22.f - 120.f, origin.y + 16.f, 120.f, 32.f);
    }

    CCRect tutorialStyleRect(CCPoint const& origin, int index) {
        float const w = (TUTORIAL_CARD_W - 44.f - 20.f) / 3.f;
        return CCRect(origin.x + 22.f + static_cast<float>(index) * (w + 10.f), origin.y + 60.f, w, 36.f);
    }

    CCRect logoRect() {
        return CCRect(MARGIN, HEADER_Y - 20.f, 150.f, 40.f);
    }

    CCRect tutorialRectFor(int kind, int const* tabOrder) {
        switch (kind) {
            case TF_LOGO: return logoRect();
            case TF_HEADER: return CCRect(CONTENT_RIGHT - 190.f, HEADER_Y - 18.f, 190.f, 36.f);
            case TF_DISMISS: return CCRect(DISMISS_X, DISMISS_Y, DISMISS_WIDTH, DISMISS_HEIGHT);
            case TF_TAB0:
            case TF_TAB1:
            case TF_TAB2: {
                int const id = kind - TF_TAB0;
                int slot = id;
                if (tabOrder) {
                    for (int index = 0; index < TAB_COUNT; ++index) {
                        if (tabOrder[index] == id) {
                            slot = index;
                            break;
                        }
                    }
                }
                return tabSlotRect(slot);
            }
            case TF_LOGPANE: return logPaneRect();
            case TF_COPY: return CCRect(COPY_X, COPY_Y, COPY_WIDTH, COPY_HEIGHT);
            case TF_STAGETRACK: return CCRect(STAGE_TRACK_X, STAGE_TRACK_Y, STAGE_TRACK_WIDTH, STAGE_TRACK_HEIGHT);
            case TF_CUSTOM: return customAddRect();
            case TF_SLIDER: return CCRect(
                STAGE_BAR_X - 2.f, STAGE_BAR_WAVE_Y - 18.f,
                STAGE_BAR_WIDTH + 4.f, STAGE_BAR_ALL_Y - STAGE_BAR_WAVE_Y + 36.f
            );
            case TF_SWATCHES: return CCRect(
                SWATCH_X - SWATCH_HIT * 0.5f,
                SEASONAL_SWATCH_Y - SWATCH_HIT * 0.5f,
                GRADIENT_SWATCH_START_X + static_cast<float>(GRADIENT_THEME_COUNT - 1) * GRADIENT_SWATCH_PITCH
                    + SWATCH_HIT * 0.5f - (SWATCH_X - SWATCH_HIT * 0.5f),
                SWATCH_Y - SEASONAL_SWATCH_Y + SWATCH_HIT
            );
            case TF_CONFIG: {
                auto first = configButtonRect(0);
                auto second = configButtonRect(1);
                float left = std::min(first.getMinX(), second.getMinX());
                float right = std::max(first.getMaxX(), second.getMaxX());
                return CCRect(left, first.getMinY(), right - left, first.size.height);
            }
            default: return CCRect(0.f, 0.f, DECK_WIDTH, DECK_HEIGHT);
        }
    }

    CCRect padRect(CCRect const& rect, float pad) {
        return CCRect(rect.origin.x - pad, rect.origin.y - pad, rect.size.width + pad * 2.f, rect.size.height + pad * 2.f);
    }

    float rectOverlapArea(CCRect const& first, CCRect const& second) {
        float width = std::min(first.getMaxX(), second.getMaxX()) - std::max(first.getMinX(), second.getMinX());
        float height = std::min(first.getMaxY(), second.getMaxY()) - std::max(first.getMinY(), second.getMinY());
        return (width > 0.f && height > 0.f) ? width * height : 0.f;
    }

    CCPoint tutorialPickCardOrigin(float height, std::vector<CCRect> const& avoid, bool centered) {
        float const xs[3] = { (DECK_WIDTH - TUTORIAL_CARD_W) * 0.5f, 12.f, DECK_WIDTH - 12.f - TUTORIAL_CARD_W };
        if (centered) {
            return CCPoint(xs[0], (DECK_HEIGHT - height) * 0.5f);
        }
        float const ys[2] = { 10.f, DECK_HEIGHT - 10.f - height };
        CCPoint best(xs[0], ys[0]);
        float bestScore = 1e9f;
        for (float y : ys) {
            for (float x : xs) {
                CCRect card(x, y, TUTORIAL_CARD_W, height);
                float score = 0.f;
                for (auto const& rect : avoid) {
                    score += rectOverlapArea(card, padRect(rect, 4.f));
                }
                if (score < bestScore - 0.5f) {
                    bestScore = score;
                    best = CCPoint(x, y);
                }
            }
        }
        return best;
    }

    // Declared before the class so onExit can clear them before the scene finishes
    // tearing down: pause layers exiting later must never see a freed overlay.
    class AfterflowOverlay;
    AfterflowOverlay* g_afterflowOverlay = nullptr;
    CCScene* g_afterflowOverlayScene = nullptr;

    class AfterflowOverlay : public CCLayer {
    public:
        static AfterflowOverlay* create();
        bool init() override;
        void onEnter() override;
        void onExit() override;
        ~AfterflowOverlay() override {
            if (g_afterflowOverlay == this) {
                g_afterflowOverlay = nullptr;
                g_afterflowOverlayScene = nullptr;
            }
            if (glass::g_backdropHidden == this) {
                glass::g_wantsBackdrop = false;
                glass::g_backdropHidden = nullptr;
            }
        }
        void refresh();
        void rebuildDeck();
        void openPanel();
        void closePanel();
        void togglePanel();
        void setConfigStatus(std::string const& text, bool ok, float seconds = 2.f);
        void setPauseMenuActive(bool active) {
            m_inPauseMenu = active;
            refreshLauncher();
        }
        void refreshLauncherVisibility() { refreshLauncher(); }
        void enableDesktopControls() {
            refreshLauncher();
            if (m_isOpen && desktopControlsActive()) {
                setMouseEnabled(true);
            }
            queueRebuildDeck();
        }
        void queueRebuildDeck();
        void rebuildDeckTick(float);

    protected:
        bool ccTouchBegan(CCTouch* touch, CCEvent* event) override;
        void ccTouchMoved(CCTouch* touch, CCEvent* event) override;
        void ccTouchEnded(CCTouch* touch, CCEvent* event) override;
        void ccTouchCancelled(CCTouch* touch, CCEvent* event) override;
        void registerWithTouchDispatcher() override;
        bool handleScrollWheel(float y);
        bool scrollWheel(float y, float x) override;

    private:
        enum class HitTarget {
            None,
            Outside,
            Dismiss,
            StageBack,
            StageForward,
            CopyLog,
            LogExpand,
            LogPane,
            Terminal,
            StageSlot,
            Tab,
            Theme,
            SettingsRow,
            SettingsStep,
            ImportConfig,
            ExportConfig,
            ModeTick,
            ModeTickReset,
            ModeTicksAuto,
            OrbWindow,
            OrbToggle,
            OrbAuto,
            ReplayTutorial,
            CheckUpdates,
            Credits,
            ModeIcon,
            ModeIconAdd,
            StageAdd,
            CustomRemove,
            StageKey,
            TickAdjust,
            TickField,
            StageRename,
            TickSlider,
            TutorialSkip,
            TutorialNext,
            TutorialStyleClassic,
            TutorialStyleGlass,
            TutorialStyleFrosted,
            Logo,
        };

        void buildDeck();
        void applyTab();
        void applyTheme(int index);
        void buildCreditsLayer();
        void closeCreditsLayer();
        void buildLogLayer();
        void closeLogLayer();
        void exportConfig();
        void importConfig();
        void updateModeIcons();
        void layout();
        void layoutLauncherButton();
        CCPoint defaultLauncherPosition() const;
        CCPoint clampLauncherPosition(CCPoint const& position) const;
        void saveLauncherPosition();
        HitTarget hitTest(CCPoint const& point, int* stageSlot = nullptr) const;
        CCNode* nodeForTarget(HitTarget target) const;
        void pressTarget(HitTarget target);
        void restorePressed();
        void performTarget(HitTarget target);
        void startTutorial();
        void showTutorialStep();
        void advanceTutorial();
        void finishTutorial();
        void buildTutorialLayer();
        void beginTutorialMotion(TutorialStep const& step);
        void tutorialFrame(float dt);
        void clearTutorialLayer();
        void drawTabIndicator();
        int tabSlotOfId(int id) const;
        int tabSlotAtY(float y) const;
        void layoutTabLabels();
        void updateTabSlotVisuals();
        void drawLogPaneDecor();
        void animTick(float dt);
        HitTarget tutorialHit(CCPoint const& point) const;
        void beginTickEdit(int row);
        void beginStageRename();
        void endTickEdit();
        void onTickInput(int row, std::string const& text);
        void setSliderFromX(float x);
        void copyLog();
        void pauseForPanel();
        void resumeFromPanel();
        void removePauseLayers();
        void updateHints();
        void beginStageKeyCapture();
        void cancelStageKeyCapture();
        void applyStageKey(Keybind const& keybind, bool clear);
        void tickRefresh(float dt);
        void popupTick(float dt);
        void refreshLauncher();
        void releaseForwardedLauncherPress();

        CCLayerColor* m_scrim = nullptr;
        CCNodeRGBA* m_deck = nullptr;
        CCNode* m_launcher = nullptr;
        CCDrawNode* m_shell = nullptr;
        CCDrawNode* m_stageTrack = nullptr;
        CCDrawNode* m_logHighlight = nullptr;
        CCDrawNode* m_statusBeacon = nullptr;
        CCLabelBMFont* m_statusLabel = nullptr;
        CCLabelBMFont* m_statusDetailLabel = nullptr;
        CCLabelBMFont* m_stageIndexLabel = nullptr;
        CCLabelBMFont* m_stageNameLabel = nullptr;
        CCLabelBMFont* m_stageDescriptionLabel = nullptr;
        CCLabelBMFont* m_stagePlaceholderLabel = nullptr;
        CCLabelBMFont* m_activityLabel = nullptr;
        CCLabelBMFont* m_activityCountLabel = nullptr;
        CCLabelBMFont* m_activityLines[LOG_PANE_ROW_COUNT] = {};
        CCLabelBMFont* m_stageNameLabels[STAGE_MAX_STAGES] = {};
        CCLabelBMFont* m_stageHintKeyLabel = nullptr;
        CCLabelBMFont* m_stageHintLabel = nullptr;
        CCLabelBMFont* m_panelHintKeyLabel = nullptr;
        CCLabelBMFont* m_panelHintLabel = nullptr;
        CCLabelBMFont* m_copyLabel = nullptr;
        CCDrawNode* m_tabBar = nullptr;
        CCLabelBMFont* m_tabLabels[TAB_COUNT] = {};
        CCSprite* m_tabIcons[TAB_COUNT] = {};
        CCNode* m_tabSlots[TAB_COUNT] = {};
        CCLabelBMFont* m_stageSlashLabel = nullptr;
        CCNode* m_logPane = nullptr;
        CCNode* m_stagePane = nullptr;
        CCNode* m_modeTicksPane = nullptr;
        CCDrawNode* m_modeTicksBar = nullptr;
        CCLabelBMFont* m_modeTicksHeaderLabel = nullptr;
        CCLabelBMFont* m_modeTicksHintLabel = nullptr;
        CCLabelBMFont* m_modeTickNameLabels[MODE_TICK_COUNT] = {};
        CCLabelBMFont* m_modeTickValueLabels[MODE_TICK_COUNT] = {};
        CCLabelBMFont* m_modeTickBtnLabels[MODE_TICK_COUNT * 4] = {};
        CCLabelBMFont* m_modeTicksAutoLabel = nullptr;
        SimplePlayer* m_modeTickIcons[MODE_TICK_COUNT] = {};
        CCNode* m_orbPane = nullptr;
        CCDrawNode* m_orbBar = nullptr;
        CCLabelBMFont* m_orbHintLabel = nullptr;
        CCLabelBMFont* m_orbNameLabels[ORB_CONFIG_COUNT] = {};
        CCLabelBMFont* m_orbValueLabels[ORB_CONFIG_COUNT] = {};
        CCLabelBMFont* m_orbBtnLabels[ORB_CONFIG_COUNT * 4] = {};
        CCSprite* m_orbIcons[ORB_CONFIG_COUNT] = {};
        CCLabelBMFont* m_orbAutoLabel = nullptr;
        int m_orbUiMask = -1;
        CCNode* m_modesPane = nullptr;
        CCNode* m_toolsPane = nullptr;
        CCLabelBMFont* m_modesWaveLabel = nullptr;
        CCLabelBMFont* m_modesStageLabel = nullptr;
        CCLabelBMFont* m_modesNameLabels[4] = {};
        CCLabelBMFont* m_modesValueLabels[4] = {};
        CCLabelBMFont* m_toolsTitleLabels[3] = {};
        CCLabelBMFont* m_toolsDescLabels[3] = {};
        CCLabelBMFont* m_stageTimingLabels[4] = {};
        CCLabelBMFont* m_stageKeyLabel = nullptr;
        CCSprite* m_stageKeyIcon = nullptr;
        CCLabelBMFont* m_tickBtnLabels[8] = {};
        CCLabelBMFont* m_tickValueLabels[2] = {};
        CCNode* m_tutorialLayer = nullptr;
        int m_tutorialStep = -1;
        CCDrawNode* m_tutShade = nullptr;
        CCDrawNode* m_tutFx = nullptr;
        CCDrawNode* m_tutCursor = nullptr;
        CCDrawNode* m_tutProgress = nullptr;
        CCNode* m_tutCard = nullptr;
        CCRect m_tutSpot = CCRect(0.f, 0.f, 0.f, 0.f);
        CCRect m_tutSpotTarget = CCRect(0.f, 0.f, 0.f, 0.f);
        CCPoint m_tutCardTarget = CCPoint(0.f, 0.f);
        CCPoint m_tutCursorPos = CCPoint(0.f, 0.f);
        float m_tutCardH = 200.f;
        float m_tutTime = 0.f;
        float m_tutAlpha = 0.f;
        float m_tutCursorVis = 0.f;
        float m_tutProgShown = 0.f;
        float m_tutRippleT = -1.f;
        float m_tutPhaseTime = 0.f;
        int m_tutPhase = 2;
        int m_tutKindNow = -1;
        int m_tutFocusNow = -1;
        int m_tutKind2 = -1;
        int m_tutTotal = 1;
        bool m_tutTapNow = false;
        bool m_tutActionDone = false;
        bool m_tutClosing = false;
        float m_tabIndY = -1.f;
        float m_tabIndVel = 0.f;
        float m_tabGrab = 0.f;
        float m_tabSlotMix[TAB_COUNT] = { -1.f, -1.f, -1.f, -1.f, -1.f };
        float m_tabLabelBaseScale[TAB_COUNT] = { 1.f, 1.f, 1.f, 1.f, 1.f };
        float m_tabIconBaseScale[TAB_COUNT] = { 1.f, 1.f, 1.f, 1.f, 1.f };
        int m_modeActiveMask = -1;
        float m_logFlashT = 0.f;
        float m_sliderReleaseFrom = 0.f;
        int m_lastStageShown = -1;
        float m_tabIndCenterTarget = 0.f;
        int m_lastAppliedTab = -1;
        int m_logLatestLines = 0;
        int m_logTotalCached = 0;
        int m_logPaneScrollCached = 0;
        int m_logPaneRowsCached = LOG_PANE_ROW_COUNT;
        float m_logPaneStepCached = LOG_PANE_LINE_STEP;
        float m_barShown[2] = { -1.f, -1.f };
        float m_barTarget[2] = { 0.f, 0.f };
        TextInput* m_tickInputs[2] = {};
        TextInput* m_renameInput = nullptr;
        // m_editingRow: 0 and 1 are the tick fields, this is the name field
        static constexpr int RENAME_ROW = 2;
        int m_editingRow = -1;
        bool m_suppressTickInput = false;
        bool m_draggingSlider = false;
        int m_sliderRow = -1;
        CCLabelBMFont* m_customAddLabel = nullptr;
        CCLabelBMFont* m_customRemoveLabel = nullptr;
        CCSprite* m_customAddIcon = nullptr;
        CCSprite* m_customRemoveIcon = nullptr;
        CCLabelBMFont* m_settingsHeaderLabel = nullptr;
        CCLabelBMFont* m_pageTitleLabel = nullptr;
        CCLabelBMFont* m_themeCaptionLabel = nullptr;
        CCLabelBMFont* m_themeValueLabel = nullptr;
        CCLabelBMFont* m_themeGlowLabel = nullptr;
        CCLabelBMFont* m_shadowToggleLabel = nullptr;
        CCLabelBMFont* m_shadowToggleValueLabel = nullptr;
        CCSprite* m_shadowToggleIcon = nullptr;
        CCLabelBMFont* m_modListLabel = nullptr;
        CCLabelBMFont* m_modListValueLabel = nullptr;
        void toggleModListEntry();
        CCLabelBMFont* m_settingsNameLabels[SETTINGS_CELL_COUNT] = {};
        CCSprite* m_settingsIcons[SETTINGS_CELL_COUNT] = {};
        CCLabelBMFont* m_settingsValueLabels[SETTINGS_CELL_COUNT] = {};
        CCLabelBMFont* m_settingsStepLabels[4] = {};
        CCSprite* m_settingsStepIcons[4] = {};
        CCSprite* m_settingsChevronIcons[2] = {};
        CCLabelBMFont* m_settingsHintLabel = nullptr;
        CCLabelBMFont* m_settingsThemeLabels[THEME_COUNT] = {};
        CCDrawNode* m_settingsBar = nullptr;
        CCDrawNode* m_themeSwatches = nullptr;
        CCLabelBMFont* m_themeSeasonalLabel = nullptr;
        struct Snowflake {
            float x;
            float y;
            float size;
            float speed;
            float phase;
        };
        // the flakes outlive the node, so a deck rebuild does not restart the snowfall
        std::vector<Snowflake> m_snowflakes;
        CCDrawNode* m_snow = nullptr;
        float m_snowTime = 0.f;
        void stepSnow(float dt);
        CCNode* m_modeIconContainer = nullptr;
        std::vector<SimplePlayer*> m_modeIcons;
        std::vector<int>& modeSlots();
        void saveModeSlots();
        std::vector<int> m_modeSlots;
        bool m_modeSlotsLoaded = false;
        CCLabelBMFont* m_configStatusLabel = nullptr;
        CCNode* m_importButton = nullptr;
        CCNode* m_exportButton = nullptr;
        CCNode* m_tutorialButton = nullptr;
        CCNode* m_updateButton = nullptr;
        CCNode* m_creditsButton = nullptr;
        CCNode* m_creditsLayer = nullptr;
        CCNode* m_logLayer = nullptr;
        CCNode* m_logExpandButton = nullptr;
        CCLabelBMFont* m_logViewLines[LOG_VIEW_ROW_COUNT] = {};
        CCLabelBMFont* m_logViewTitleLabel = nullptr;
        CCLabelBMFont* m_logViewCountLabel = nullptr;
        CCDrawNode* m_logViewBar = nullptr;
        float m_logScroll = 0.f;
        float m_logViewScroll = 0.f;
        uint64_t m_logLastVersion = 0;
        LogLayoutResult m_paneLogLayoutCache;
        LogLayoutResult m_viewLogLayoutCache;
        bool m_paneLogCacheValid = false;
        bool m_viewLogCacheValid = false;
        uint64_t m_paneLogCacheVersion = 0;
        uint64_t m_viewLogCacheVersion = 0;
        float m_paneLogCacheFont = 0.f;
        float m_viewLogCacheFont = 0.f;
        bool m_logDragging = false;
        bool m_logDragMoved = false;
        float m_logDragStartY = 0.f;
        float m_logDragBase = 0.f;
        bool m_logViewDragging = false;
        bool m_logViewDragMoved = false;
        float m_logViewDragStartY = 0.f;
        float m_logViewDragBase = 0.f;
        int m_activeTab = 0;
        // slot -> tab id, so the tab bar itself can be reordered by dragging a tab
        // the bar never reorders: slots 0..3 always read log, stage, modes, settings
        int const m_tabOrder[TAB_COUNT] = { 0, 1, 4, 3, 2 };
        int m_tabDragSlot = -1;
        bool m_tabDragActive = false;
        float m_tabDragStartX = 0.f;
        float m_tabDragStartY = 0.f;
        float m_tabDragY = 0.f;
        float m_tabDragAnchorY = 0.f;
        int m_tabDragStartTab = 0;
        CCTouch* m_panelTouch = nullptr;
        float m_stageSelX = 0.f;
        float m_stageSelW = 0.f;
        float m_stageSelTargetX = 0.f;
        float m_stageSelTargetW = 0.f;
        int m_stageSelSlot = -1;
        int m_stageSelCount = -1;
        CCNode* m_stageBackButton = nullptr;
        CCNode* m_stageForwardButton = nullptr;
        CCNode* m_copyButton = nullptr;
        CCNode* m_dismissButton = nullptr;
        CCNode* m_terminalButton = nullptr;
        CCRect m_safeArea;
        CCPoint m_launcherPosition;
        CCPoint m_launcherDragStart;
        CCPoint m_launcherDragOffset;
        float m_deckScale = 1.f;
        float m_launcherScale = 1.f;
        bool m_isOpen = false;
        bool m_glassSurfacePainted = false; // the deck on screen has the glass alphas
        bool m_glassBackdropPainted = false; // a backdrop existed when the deck was built
        float m_backdropRetryTimer = 0.f;
        bool m_popupHidden = false;
        CCSize m_lastLayoutWinSize = CCSize(0.f, 0.f);
        bool m_didPauseForPanel = false;
        bool m_resumeDeferred = false;
        int m_resumeGeneration = 0;
        bool m_closingPanel = false;
        bool m_pauseRemovalScheduled = false;
        bool m_rebuildQueued = false;
        CCTouch* m_launcherTouch = nullptr;
        bool m_inPauseMenu = false;
        bool m_launcherOverGameButton = false;
        bool m_launcherForwardedPress = false;
        std::chrono::steady_clock::time_point m_launcherTapStart = std::chrono::steady_clock::now();
        bool m_isDraggingLauncher = false;
        bool m_launcherMoved = false;
        HitTarget m_pressedTarget = HitTarget::None;
        int m_pressedStageSlot = -1;
        CCNode* m_pressedNode = nullptr;
    };

    AfterflowOverlay* AfterflowOverlay::create() {
        auto* overlay = new AfterflowOverlay();
        if (overlay && overlay->init()) {
            overlay->autorelease();
            return overlay;
        }
        delete overlay;
        return nullptr;
    }

    bool AfterflowOverlay::init() {
        if (!CCLayer::init()) {
            return false;
        }
        auto winSize = CCDirector::get()->getWinSize();
        setContentSize(winSize);
        setAnchorPoint(CCPoint(0.f, 0.f));
        setPosition(CCPoint(0.f, 0.f));
        setTouchMode(kCCTouchesOneByOne);
        setTouchPriority(-1000);
        setTouchEnabled(isMobileHost());

        m_scrim = CCLayerColor::create(ccc4(0, 0, 0, 255), winSize.width, winSize.height);
        m_scrim->setOpacity(0);
        m_scrim->setVisible(false);
        addChild(m_scrim, 0);

        m_deck = CCNodeRGBA::create();
        m_deck->setContentSize(CCSize(DECK_WIDTH, DECK_HEIGHT));
        m_deck->setAnchorPoint(CCPoint(0.5f, 0.5f));
        m_deck->setVisible(false);
        addChild(m_deck, 1);

        buildDeck();

        addEventListener(KeyboardInputEvent(), [this](KeyboardInputData& data) {
            if (!g_stageKeyCapture) {
                return false;
            }
            if (data.action != KeyboardInputData::Action::Press) {
                return true;
            }
            if (data.key == KEY_Escape) {
                cancelStageKeyCapture();
                return true;
            }
            if (data.key == KEY_Delete || data.key == KEY_Backspace) {
                applyStageKey(Keybind(), true);
                return true;
            }
            if (data.key == KEY_None || data.key == KEY_Unknown) {
                return true;
            }
            Keybind candidate(data.key, data.modifiers);
            auto settingName = stageKeySetting(state.stageIndex);
            auto ownerName = keybindOwnerName(candidate, settingName);
            if (!ownerName.empty()) {
                say("{} is already used by {}", lowercaseText(candidate.toString()), ownerName);
                refresh();
                return true;
            }
            applyStageKey(candidate, false);
            return true;
        });

        m_launcher = CCNode::create();
        m_launcher->setContentSize(CCSize(68.f, 68.f));
        m_launcher->setAnchorPoint(CCPoint(0.5f, 0.5f));

        auto* launcherGlow = makeGlowingLogo(56.f);
        if (launcherGlow) {
            launcherGlow->setPosition(CCPoint(34.f, 34.f));
            m_launcher->addChild(launcherGlow);
        }
        m_launcher->setVisible(false);
        addChild(m_launcher, 2);

        layout();
        refresh();
        return true;
    }

    void AfterflowOverlay::buildDeck() {
        ccColor4F none = color4(0, 0, 0, 0);

        m_shell = nullptr;
        m_stageTrack = nullptr;
        m_logHighlight = nullptr;
        m_statusBeacon = nullptr;
        m_statusLabel = nullptr;
        m_statusDetailLabel = nullptr;
        m_stageIndexLabel = nullptr;
        m_stageNameLabel = nullptr;
        m_stageSlashLabel = nullptr;
        m_stageDescriptionLabel = nullptr;
        m_stagePlaceholderLabel = nullptr;
        m_activityLabel = nullptr;
        m_activityCountLabel = nullptr;
        m_stageHintKeyLabel = nullptr;
        m_stageKeyLabel = nullptr;
        m_stageKeyIcon = nullptr;
        m_stageHintLabel = nullptr;
        m_panelHintKeyLabel = nullptr;
        m_panelHintLabel = nullptr;
        m_copyLabel = nullptr;
        m_tabBar = nullptr;
        m_logPane = nullptr;
        m_stagePane = nullptr;
        m_modeTicksPane = nullptr;
        m_modeTicksBar = nullptr;
        m_modeTicksHeaderLabel = nullptr;
        m_modeTicksHintLabel = nullptr;
        m_modeTicksAutoLabel = nullptr;
        for (int index = 0; index < MODE_TICK_COUNT; ++index) {
            m_modeTickNameLabels[index] = nullptr;
            m_modeTickValueLabels[index] = nullptr;
            m_modeTickIcons[index] = nullptr;
        }
        for (int index = 0; index < MODE_TICK_COUNT * 4; ++index) { m_modeTickBtnLabels[index] = nullptr; }
        m_orbPane = nullptr;
        m_orbBar = nullptr;
        m_orbHintLabel = nullptr;
        m_orbAutoLabel = nullptr;
        m_orbUiMask = -1;
        for (int index = 0; index < ORB_CONFIG_COUNT; ++index) {
            m_orbNameLabels[index] = nullptr;
            m_orbValueLabels[index] = nullptr;
            m_orbIcons[index] = nullptr;
        }
        for (int index = 0; index < ORB_CONFIG_COUNT * 4; ++index) { m_orbBtnLabels[index] = nullptr; }
        m_modesPane = nullptr;
        m_toolsPane = nullptr;
        m_modesWaveLabel = nullptr;
        m_modesStageLabel = nullptr;
        m_stageBackButton = nullptr;
        m_stageForwardButton = nullptr;
        m_copyButton = nullptr;
        m_dismissButton = nullptr;
        m_terminalButton = nullptr;
        m_settingsHeaderLabel = nullptr;
        m_pageTitleLabel = nullptr;
        m_shadowToggleLabel = nullptr;
        m_shadowToggleValueLabel = nullptr;
        m_shadowToggleIcon = nullptr;
        m_modListLabel = nullptr;
        m_modListValueLabel = nullptr;
        m_settingsHintLabel = nullptr;
        m_settingsBar = nullptr;
        m_themeSwatches = nullptr;
        m_modeIconContainer = nullptr;
        m_configStatusLabel = nullptr;
        m_importButton = nullptr;
        m_exportButton = nullptr;
        m_tutorialButton = nullptr;
        m_updateButton = nullptr;
        m_creditsButton = nullptr;
        m_creditsLayer = nullptr;
        m_logExpandButton = nullptr;
        m_logLayer = nullptr;
        m_logViewTitleLabel = nullptr;
        m_logViewCountLabel = nullptr;
        m_logViewBar = nullptr;
        for (int index = 0; index < LOG_VIEW_ROW_COUNT; ++index) { m_logViewLines[index] = nullptr; }
        m_modeIcons.clear();
        for (int index = 0; index < LOG_PANE_ROW_COUNT; ++index) { m_activityLines[index] = nullptr; }
        for (int index = 0; index < STAGE_MAX_STAGES; ++index) { m_stageNameLabels[index] = nullptr; }
        for (int index = 0; index < 8; ++index) { m_tickBtnLabels[index] = nullptr; }
        for (int index = 0; index < 2; ++index) { m_tickValueLabels[index] = nullptr; }
        for (int index = 0; index < 2; ++index) { m_tickInputs[index] = nullptr; }
        m_renameInput = nullptr;
        m_tutorialLayer = nullptr;
        m_tutShade = nullptr;
        m_tutFx = nullptr;
        m_tutCursor = nullptr;
        m_tutProgress = nullptr;
        m_tutCard = nullptr;
        m_tutClosing = false;
        m_tabIndY = -1.f;
        m_tabIndVel = 0.f;
        m_tabGrab = 0.f;
        for (int index = 0; index < TAB_COUNT; ++index) { m_tabSlotMix[index] = -1.f; }
        m_tabDragSlot = -1;
        m_tabDragActive = false;
        m_tabDragStartX = 0.f;
        m_tabDragAnchorY = 0.f;
        m_tabDragStartTab = 0;
        m_panelTouch = nullptr;
        m_lastAppliedTab = -1;
        m_paneLogCacheValid = false;
        m_viewLogCacheValid = false;
        m_logLastVersion = recentLogVersion();
        m_stageSelX = 0.f;
        m_stageSelW = 0.f;
        m_stageSelTargetX = 0.f;
        m_stageSelTargetW = 0.f;
        m_stageSelSlot = -1;
        m_stageSelCount = -1;
        m_logLatestLines = 0;
        m_barShown[0] = -1.f;
        m_barShown[1] = -1.f;
        m_editingRow = -1;
        m_draggingSlider = false;
        m_customAddLabel = nullptr;
        m_customRemoveLabel = nullptr;
        m_customAddIcon = nullptr;
        m_customRemoveIcon = nullptr;
        for (int index = 0; index < TAB_COUNT; ++index) {
            m_tabLabels[index] = nullptr;
            m_tabIcons[index] = nullptr;
            m_tabSlots[index] = nullptr;
            m_tabIconBaseScale[index] = 0.f;
            m_tabLabelBaseScale[index] = 0.f;
        }
        for (int index = 0; index < 4; ++index) {
            m_stageTimingLabels[index] = nullptr;
            m_modesNameLabels[index] = nullptr;
            m_modesValueLabels[index] = nullptr;
        }
        for (int index = 0; index < 3; ++index) {
            m_toolsTitleLabels[index] = nullptr;
            m_toolsDescLabels[index] = nullptr;
        }
        m_themeCaptionLabel = nullptr;
        m_themeValueLabel = nullptr;
        m_themeGlowLabel = nullptr;
        m_themeSeasonalLabel = nullptr;
        m_snow = nullptr;
        for (int index = 0; index < THEME_COUNT; ++index) { m_settingsThemeLabels[index] = nullptr; }
        for (int index = 0; index < SETTINGS_CELL_COUNT; ++index) { m_settingsNameLabels[index] = nullptr; }
        for (int index = 0; index < SETTINGS_CELL_COUNT; ++index) { m_settingsIcons[index] = nullptr; }
        for (int index = 0; index < SETTINGS_CELL_COUNT; ++index) { m_settingsValueLabels[index] = nullptr; }
        for (int index = 0; index < 4; ++index) { m_settingsStepLabels[index] = nullptr; }
        ccColor3B surface = getUISurfaceColor();
        bool const lightPanel = lightSurface();
        ccColor3B shellTint = lightPanel
            ? color3(
                static_cast<int>(surface.r + (255.f - surface.r) * 0.35f),
                static_cast<int>(surface.g + (255.f - surface.g) * 0.35f),
                static_cast<int>(surface.b + (255.f - surface.b) * 0.35f)
            )
            : color3(
                static_cast<int>(surface.r * 0.88f),
                static_cast<int>(surface.g * 0.88f),
                static_cast<int>(surface.b * 0.92f)
            );
        bool const gradientTheme = gradientThemeActive();

        m_shell = makeDrawNode();
        m_deck->addChild(m_shell, 1);
        // the shadow stays under the frosted backdrop so it never tints the glass itself; the
        // shell is a rounded slab in every style now (the old chamfered corners read as blocks)
        drawCurvedRectFlat(
            m_shell,
            CCRect(-6.f, -18.f, DECK_WIDTH + 12.f, DECK_HEIGHT + 18.f),
            DECK_RADIUS + 6.f,
            color4(0, 0, 0, 72),
            none,
            0.f
        );
        if (gradientTheme) {
            // filled glow band around the slab: the rim outside the deck edge drawn as a
            // quad strip between rounded-rect perimeters, in thin bands whose alpha ramps
            // up toward the slab. filled (not stroked, not full-rect fills) so the band is
            // solid with no segment gaps, no slice stripes, and nothing under the glass
            // shell tinting the panel interior
            auto perimeterPoints = [](float outset) {
                float const left = -outset;
                float const bottom = -outset;
                float const right = DECK_WIDTH + outset;
                float const top = DECK_HEIGHT + outset;
                float const r = DECK_RADIUS + outset;
                constexpr int STEPS = 24;
                constexpr float PI = 3.14159265358979323846f;
                std::vector<CCPoint> pts;
                pts.reserve(4 * (STEPS + 1));
                auto addArc = [&](float centerX, float centerY, float startAngle, float endAngle) {
                    for (int i = 0; i <= STEPS; ++i) {
                        float const angle = startAngle + (endAngle - startAngle) * static_cast<float>(i) / static_cast<float>(STEPS);
                        pts.emplace_back(centerX + std::cos(angle) * r, centerY + std::sin(angle) * r);
                    }
                };
                addArc(right - r, bottom + r, -PI * 0.5f, 0.f);
                addArc(right - r, top - r, 0.f, PI * 0.5f);
                addArc(left + r, top - r, PI * 0.5f, PI);
                addArc(left + r, bottom + r, PI, PI * 1.5f);
                return pts;
            };
            constexpr float GLOW_OUTER = 20.f;
            // sub-pixel bands: at ten bands the alpha steps showed as concentric lines,
            // so the fade is sliced thin enough (48 bands over 20pt) that the steps
            // fall below a pixel and read as one continuous gradient
            constexpr int GLOW_BANDS = 48;
            std::vector<std::vector<CCPoint>> levels;
            for (int band = 0; band <= GLOW_BANDS; ++band) {
                levels.push_back(perimeterPoints(GLOW_OUTER * (1.f - static_cast<float>(band) / static_cast<float>(GLOW_BANDS))));
            }
            if (!levels.empty() && levels.front().size() > 2) {
                size_t const count = levels.front().size();
                ccColor4F const glowNone = { 0.f, 0.f, 0.f, 0.f };
                for (int band = 0; band < GLOW_BANDS; ++band) {
                    float const t = static_cast<float>(band) / static_cast<float>(GLOW_BANDS - 1);
                    int const alpha = static_cast<int>(6.f + 84.f * std::pow(t, 1.7f));
                    auto const& outer = levels[static_cast<size_t>(band)];
                    auto const& inner = levels[static_cast<size_t>(band) + 1];
                    for (size_t i = 0; i < count; ++i) {
                        size_t const next = (i + 1) % count;
                        CCPoint quad[4] = { outer[i], outer[next], inner[next], inner[i] };
                        float midX = (outer[i].x + outer[next].x + inner[i].x + inner[next].x) * 0.25f;
                        float const gradT = std::clamp((midX + GLOW_OUTER) / (DECK_WIDTH + GLOW_OUTER * 2.f), 0.f, 1.f);
                        m_shell->drawPolygon(quad, 4, color4(mixColor(accentColor(), secondaryColor(), gradT), alpha), 0.f, glowNone);
                    }
                }
            }
        }
        // the translucent glass alphas need a backdrop behind them, or the sharp scene shows
        // straight through the panel. so the shell is frosted as soon as the shaders exist and
        // the backdrop is there or on its way; it only stays with the solid alphas when the
        // backdrop really cannot be had (see glass::surfaceNeedsRebuild for the rebuild)
        bool const frostedShell = getUIGlass() && glass::programsReady();
        if (frostedShell) {
            if (uiStyle() == UiStyle::Frosted) {
                // frosted glass: a thicker milky shell over the blurred backdrop
                drawCurvedRect(
                    m_shell,
                    CCRect(0.f, 0.f, DECK_WIDTH, DECK_HEIGHT),
                    DECK_RADIUS,
                    color4(shellTint, 214),
                    color4(255, 255, 255, 64),
                    1.2f
                );
            }
            else {
                // primary glass: the panel itself, tinted dark enough for text
                drawCurvedRect(
                    m_shell,
                    CCRect(0.f, 0.f, DECK_WIDTH, DECK_HEIGHT),
                    DECK_RADIUS,
                    color4(shellTint, 198),
                    color4(255, 255, 255, 80),
                    1.f
                );
            }
        }
        else {
            // classic: solid rounded slab with a soft top sheen and an accent inner rim
            drawCurvedRect(
                m_shell,
                CCRect(0.f, 0.f, DECK_WIDTH, DECK_HEIGHT),
                DECK_RADIUS,
                color4(shellTint, 252),
                color4(accentColor(), 78),
                1.2f
            );
            if (gradientTheme) {
                // the gradient sweep (arctic's light-blue-to-white wash lives here); slices
                // are wide and overlapped so the seams that showed as pinstripes stay gone
                drawGradientRoundedFill(
                    m_shell,
                    CCRect(2.f, 2.f, DECK_WIDTH - 4.f, DECK_HEIGHT - 4.f),
                    DECK_RADIUS - 2.f,
                    accentColor(),
                    secondaryColor(),
                    24
                );
            }
            drawCurvedRect(
                m_shell,
                CCRect(1.5f, DECK_HEIGHT * 0.46f, DECK_WIDTH - 3.f, DECK_HEIGHT * 0.54f - 1.5f),
                DECK_RADIUS - 1.5f,
                color4(255, 255, 255, 8),
                none,
                0.f
            );
            drawCurvedRect(
                m_shell,
                CCRect(2.f, 2.f, DECK_WIDTH - 4.f, DECK_HEIGHT - 4.f),
                DECK_RADIUS - 2.f,
                none,
                color4(accentColor(), 42),
                1.f
            );
        }
        glass::notePainted(frostedShell, glass::hasBackdrop());

        if (snowThemeActive()) {
            // over the cards and under every label and icon, which start at 3
            m_snow = makeDrawNode();
            m_deck->addChild(m_snow, 2);
            stepSnow(0.f);
        }

        m_tabBar = makeDrawNode();
        m_deck->addChild(m_tabBar, 2);
        for (int tabSlot = 0; tabSlot < TAB_COUNT; ++tabSlot) {
            auto* slotNode = CCNode::create();
            slotNode->setContentSize(CCSize(TAB_SLOT_WIDTH, TAB_HIT_HEIGHT));
            slotNode->setAnchorPoint(CCPoint(0.5f, 0.5f));
            slotNode->setPosition(CCPoint(44.f, tabSlotCenterY(tabSlot)));
            m_deck->addChild(slotNode, 3);
            m_tabSlots[tabSlot] = slotNode;
            if (auto* tabLabel = makeLabel(tabName(m_tabOrder[tabSlot]), true, TAB_LABEL_SCALE, faintTextColor())) {
                tabLabel->setAnchorPoint(CCPoint(0.5f, 0.5f));
                tabLabel->setPosition(CCPoint(36.f, 17.f));
                slotNode->addChild(tabLabel);
                m_tabLabels[tabSlot] = tabLabel;
                // lucide glyph as a child of the label: follows layout, fade and rebuilds
                char const* iconPath = nullptr;
                switch (m_tabOrder[tabSlot]) {
                    case 0: iconPath = "terminal.png"_spr; break;
                    case 1: iconPath = "layers.png"_spr; break;
                    case 2: iconPath = "settings.png"_spr; break;
                    case 4: iconPath = "sparkles.png"_spr; break;
                    default: iconPath = "layout-grid.png"_spr; break;
                }
                if (auto* icon = makePanelIcon(iconPath, 22.f, faintTextColor())) {
                    icon->setPosition(CCPoint(36.f, 43.f));
                    slotNode->addChild(icon);
                    m_tabIcons[tabSlot] = icon;
                    m_tabIconBaseScale[tabSlot] = icon->getScale();
                }
            }
        }

        if (auto* mark = makeGlowingLogo(34.f)) {
            mark->setPosition(CCPoint(44.f, TAB_HOME_Y));
            m_deck->addChild(mark, 3);
        }

        if (auto* brandName = makeBrandWordmark("afterflow", 0.84f)) {
            brandName->setPosition(CCPoint(CONTENT_X, HEADER_Y));
            m_deck->addChild(brandName, 3);
        }

        m_statusBeacon = makeDrawNode();
        m_deck->addChild(m_statusBeacon, 2);

        // a label the font could not build comes back empty, so every one of them is checked here
        m_statusLabel = makeLabel(tr("buffer on"), false, 0.68f, lightSurface() ? softTextColor() : secondaryColor());
        if (m_statusLabel) {
            m_statusLabel->setAnchorPoint(CCPoint(0.f, 0.5f));
            m_statusLabel->setPosition(CCPoint(CONTENT_RIGHT - 170.f, HEADER_Y));
            m_deck->addChild(m_statusLabel, 3);
        }

        m_dismissButton = makeDeckButton(
            m_deck,
            CCRect(DISMISS_X, DISMISS_Y, DISMISS_WIDTH, DISMISS_HEIGHT),
            "",
            false,
            true,
            0.62f,
            false,
            "x.png"_spr,
            18.f
        );

        m_logHighlight = makeDrawNode();
        m_deck->addChild(m_logHighlight, 1);
        // console inset behind the log lines: flat fill, hairline border, accent edge bar
        m_logPane = makeDrawNode();
        m_deck->addChild(m_logPane, 1);
        drawCurvedRect(
            static_cast<CCDrawNode*>(m_logPane),
            logPaneRect(),
            10.f,
            getUIGlass() ? color4(surface, uiStyle() == UiStyle::Frosted ? 176 : 150) : panelTint(8),
            getUIGlass() ? panelTint(54) : panelTint(24),
            1.f
        );
        drawCurvedRect(
            static_cast<CCDrawNode*>(m_logPane),
            CCRect(logPaneRect().getMinX(), logPaneRect().getMinY() + 10.f, 3.f, logPaneRect().size.height - 20.f),
            1.5f,
            color4(accentColor(), 200),
            color4(0, 0, 0, 0),
            0.f
        );

        m_activityLabel = makeLabel(tr("log"), true, 0.68f, logTextColor());
        float activityWidth = 0.f;
        if (m_activityLabel) {
            m_activityLabel->setAnchorPoint(CCPoint(0.f, 0.5f));
            m_activityLabel->setPosition(CCPoint(LOG_X + 16.f, LOG_HEADER_Y));
            m_deck->addChild(m_activityLabel, 3);
            activityWidth = m_activityLabel->getContentSize().width * m_activityLabel->getScale();
        }
        m_activityCountLabel = makeLabel(fmt::format("/ 0 {}", eventUnit(0)), false, 0.62f, softTextColor());
        if (m_activityCountLabel) {
            m_activityCountLabel->setAnchorPoint(CCPoint(0.f, 0.5f));
            m_activityCountLabel->setPosition(CCPoint(LOG_X + 16.f + activityWidth + 10.f, LOG_HEADER_Y));
            m_deck->addChild(m_activityCountLabel, 3);
        }

        m_copyButton = makeDeckButton(
            m_deck,
            CCRect(COPY_X, COPY_Y, COPY_WIDTH, COPY_HEIGHT),
            tr("copy"),
            false,
            false,
            0.60f,
            false,
            "copy.png"_spr,
            14.f
        );
        m_copyLabel = childByType<CCLabelBMFont>(m_copyButton);

        m_logExpandButton = makeDeckButton(m_deck, logExpandRect(), tr("expand"), false, false, 0.44f, false, "maximize-2.png"_spr, 13.f);
        if (m_logExpandButton) {
            if (auto* label = childByType<CCLabelBMFont>(m_logExpandButton)) {
                fitLabelToWidth(label, LOG_EXPAND_WIDTH - 16.f);
            }
        }

        // the strip under the card: the terminal shortcut on the right. the left half of
        // the strip is deliberately empty now that the status chips are gone
        m_terminalButton = makeDeckButton(
            m_deck,
            CCRect(TERMINAL_X, TERMINAL_Y, TERMINAL_WIDTH, TERMINAL_HEIGHT),
            tr("terminal"),
            false,
            false,
            0.60f,
            false,
            "terminal.png"_spr,
            14.f
        );

        for (int index = 0; index < LOG_PANE_ROW_COUNT; ++index) {
            auto* line = makeLabel("", false, LOG_PANE_TEXT_SCALE, logTextColor());
            if (!line) {
                continue;
            }
            line->setAnchorPoint(CCPoint(0.f, 0.5f));
            float const firstY = LOG_PANE_BOTTOM_Y + static_cast<float>(LOG_PANE_ROW_COUNT - 1) * LOG_PANE_LINE_STEP;
            line->setPosition(CCPoint(LOG_X + 16.f, firstY - static_cast<float>(index) * LOG_PANE_LINE_STEP));
            m_deck->addChild(line, 3);
            m_activityLines[index] = line;
        }

        m_stageNameLabel = makeLabel(tr("tight"), true, 1.15f, onSurfaceStrong());
        if (m_stageNameLabel) {
            m_stageNameLabel->setAnchorPoint(CCPoint(0.f, 0.5f));
            m_stageNameLabel->setPosition(CCPoint(CONTENT_X, STAGE_NAME_Y));
            m_deck->addChild(m_stageNameLabel, 3);
        }
        m_stageSlashLabel = makeLabel("/", true, 1.15f, accentColor());
        if (m_stageSlashLabel) {
            m_stageSlashLabel->setAnchorPoint(CCPoint(0.f, 0.5f));
            m_stageSlashLabel->setPosition(CCPoint(CONTENT_X + 60.f, STAGE_NAME_Y));
            m_deck->addChild(m_stageSlashLabel, 3);
        }

        m_stageIndexLabel = makeLabel("01/08", true, 0.58f, accentColor());
        if (m_stageIndexLabel) {
            m_stageIndexLabel->setAnchorPoint(CCPoint(1.f, 0.5f));
            m_stageIndexLabel->setPosition(CCPoint(CONTENT_RIGHT, STAGE_META_Y));
            m_deck->addChild(m_stageIndexLabel, 3);
        }

        m_stageDescriptionLabel = makeLabel("", false, 0.74f, softTextColor());
        if (m_stageDescriptionLabel) {
            m_stageDescriptionLabel->setAnchorPoint(CCPoint(0.f, 0.5f));
            m_stageDescriptionLabel->setPosition(CCPoint(CONTENT_X, STAGE_META_Y));
            m_deck->addChild(m_stageDescriptionLabel, 3);
        }

        m_stageTrack = makeDrawNode();
        m_deck->addChild(m_stageTrack, 1);
        for (int index = 0; index < stageTotalCount() && index < STAGE_MAX_STAGES; ++index) {
            auto cell = stageCellRect(index);
            auto* nameLabel = makeLabel(stageChipText(index), false, 0.58f, softTextColor());
            if (!nameLabel) {
                continue;
            }
            float natural = nameLabel->getContentSize().width * nameLabel->getScale();
            if (natural > cell.size.width - 14.f && natural > 0.f) {
                nameLabel->setScale(nameLabel->getScale() * (cell.size.width - 14.f) / natural);
            }
            nameLabel->setPosition(CCPoint(cell.getMidX(), STAGE_LABEL_Y));
            m_deck->addChild(nameLabel, 3);
            m_stageNameLabels[index] = nameLabel;
        }

        if (auto* allLabel = makeLabel(tr("all modes"), false, 0.66f, softTextColor())) {
            fitLabelToWidth(allLabel, TICK_LABEL_MAX_WIDTH);
            allLabel->setAnchorPoint(CCPoint(0.f, 0.5f));
            allLabel->setPosition(CCPoint(LOG_X + 16.f, STAGE_TIMING_ALL_Y));
            m_deck->addChild(allLabel, 3);
            m_stageTimingLabels[0] = allLabel;
        }
        if (auto* waveLabel = makeLabel(tr("wave"), false, 0.66f, softTextColor())) {
            fitLabelToWidth(waveLabel, TICK_LABEL_MAX_WIDTH);
            waveLabel->setAnchorPoint(CCPoint(0.f, 0.5f));
            waveLabel->setPosition(CCPoint(LOG_X + 16.f, STAGE_TIMING_WAVE_Y));
            m_deck->addChild(waveLabel, 3);
            m_stageTimingLabels[1] = waveLabel;
        }
        if (auto* hint = makeLabel(tr("tap a stage above to apply it"), false, 0.60f, faintTextColor())) {
            fitLabelToWidth(hint, 330.f);
            hint->setAnchorPoint(CCPoint(0.f, 0.5f));
            hint->setPosition(CCPoint(LOG_X + 16.f, STAGE_HINT_Y));
            m_deck->addChild(hint, 3);
            m_stageTimingLabels[2] = hint;
        }
        if (auto* keyLabel = makeLabel(tr("key unbound"), false, 0.58f, accentColor())) {
            auto keyRect = stageKeyRect();
            fitLabelToWidth(keyLabel, keyRect.size.width - 46.f);
            keyLabel->setPosition(CCPoint(keyRect.getMidX() + 14.f, keyRect.getMidY()));
            if (auto* icon = makePanelIcon("keyboard.png"_spr, 18.f, accentColor())) {
                float const labelWidth = keyLabel->getContentSize().width * keyLabel->getScale();
                icon->setPosition(CCPoint(keyLabel->getPositionX() - labelWidth * 0.5f - 23.f, keyRect.getMidY()));
                m_deck->addChild(icon, 3);
                m_stageKeyIcon = icon;
            }
            m_deck->addChild(keyLabel, 3);
            m_stageKeyLabel = keyLabel;
        }

        for (int row = 0; row < 2; ++row) {
            auto valueRect = tickValueRect(row);
            if (auto* valueLabel = makeLabel("0t", true, 0.62f, onSurfaceStrong())) {
                valueLabel->setPosition(CCPoint(valueRect.getMidX(), valueRect.getMidY()));
                m_deck->addChild(valueLabel, 3);
                m_tickValueLabels[row] = valueLabel;
            }
            if (auto* tickInput = TextInput::create(TICK_VALUE_W - 6.f, "ticks")) {
                tickInput->setFilter("0123456789");
                tickInput->setMaxCharCount(3);
                tickInput->setPosition(CCPoint(valueRect.getMidX(), valueRect.getMidY()));
                tickInput->setVisible(false);
                tickInput->setCallback([this, row](std::string const& text) {
                    this->onTickInput(row, text);
                });
                tickInput->setFocusCallback([](TextInput::FocusState focus) {
                    g_textInputFocused = focus == TextInput::FocusState::Focused;
                });
                m_deck->addChild(tickInput, 4);
                m_tickInputs[row] = tickInput;
            }
            static char const* glyphs[4] = { "-5", "-1", "+1", "+5" };
            for (int which = 0; which < 4; ++which) {
                auto buttonRect = tickButtonRect(row, which);
                if (auto* glyph = makeLabel(glyphs[which], false, 0.62f, accentColor())) {
                    fitLabelToWidth(glyph, TICK_BTN_W - 8.f);
                    glyph->setPosition(CCPoint(buttonRect.getMidX(), buttonRect.getMidY()));
                    m_deck->addChild(glyph, 3);
                    m_tickBtnLabels[row * 4 + which] = glyph;
                }
            }
        }
        if (auto* renameInput = TextInput::create(stageRenameRect().size.width, "rename")) {
            renameInput->setFilter(STAGE_NAME_CHARS);
            renameInput->setMaxCharCount(STAGE_NAME_MAX);
            renameInput->setPosition(CCPoint(stageRenameRect().getMidX(), stageRenameRect().getMidY()));
            renameInput->setVisible(false);
            renameInput->setCallback([this](std::string const& text) {
                auto* custom = customStageFor(state.stageIndex);
                if (m_suppressTickInput || !custom) {
                    return;
                }
                custom->name = cleanStageName(text);
                saveCustomStages();
                refresh();
            });
            renameInput->setFocusCallback([](TextInput::FocusState focus) {
                g_textInputFocused = focus == TextInput::FocusState::Focused;
            });
            m_deck->addChild(renameInput, 4);
            m_renameInput = renameInput;
        }
        if (auto* addLabel = makeLabel(tr("+ custom"), false, 0.62f, accentColor())) {
            auto addRect = customAddRect();
            fitLabelToWidth(addLabel, addRect.size.width - 36.f);
            addLabel->setPosition(CCPoint(addRect.getMidX() + 14.f, addRect.getMidY()));
            if (auto* icon = makePanelIcon("plus.png"_spr, 18.f, accentColor())) {
                float const labelWidth = addLabel->getContentSize().width * addLabel->getScale();
                icon->setPosition(CCPoint(addLabel->getPositionX() - labelWidth * 0.5f - 23.f, addRect.getMidY()));
                m_deck->addChild(icon, 3);
                m_customAddIcon = icon;
            }
            m_deck->addChild(addLabel, 3);
            m_customAddLabel = addLabel;
        }
        if (auto* removeLabel = makeLabel(tr("remove"), false, 0.62f, warningColor())) {
            auto removeRect = customRemoveRect();
            fitLabelToWidth(removeLabel, removeRect.size.width - 36.f);
            removeLabel->setPosition(CCPoint(removeRect.getMidX() + 14.f, removeRect.getMidY()));
            if (auto* icon = makePanelIcon("trash-2.png"_spr, 18.f, warningColor())) {
                float const labelWidth = removeLabel->getContentSize().width * removeLabel->getScale();
                icon->setPosition(CCPoint(removeLabel->getPositionX() - labelWidth * 0.5f - 23.f, removeRect.getMidY()));
                m_deck->addChild(icon, 3);
                m_customRemoveIcon = icon;
            }
            m_deck->addChild(removeLabel, 3);
            m_customRemoveLabel = removeLabel;
        }

        m_settingsHeaderLabel = makeLabel(tr("appearance"), true, 0.58f, faintTextColor());
        if (m_settingsHeaderLabel) {
            m_settingsHeaderLabel->setAnchorPoint(CCPoint(0.f, 0.5f));
            m_settingsHeaderLabel->setPosition(CCPoint(LOG_X + 16.f, SETTINGS_HEADER_Y));
            m_deck->addChild(m_settingsHeaderLabel, 3);
        }

        // every page carries the same title in the same spot, and it is a small caption
        // rather than a second heading: the tab bar above already shows the same word, so
        // the title only has to name the page without competing with the highlight pill
        m_pageTitleLabel = makeLabel(tr("log"), true, PAGE_TITLE_SCALE, faintTextColor());
        if (m_pageTitleLabel) {
            m_pageTitleLabel->setAnchorPoint(CCPoint(0.f, 0.5f));
            m_pageTitleLabel->setPosition(CCPoint(LOG_X + 16.f, SETTINGS_HEADER_Y));
            fitLabelToWidth(m_pageTitleLabel, 500.f);
            m_deck->addChild(m_pageTitleLabel, 3);
        }

        m_settingsBar = makeDrawNode();
        m_deck->addChild(m_settingsBar, 1);
        for (int cell = 0; cell < SETTINGS_CELL_COUNT; ++cell) {
            auto rect = settingsCellRect(cell);
            if (getUIGlass()) {
                drawCurvedRect(m_settingsBar, rect, 10.f, panelTint(10), panelTint(32), 1.f);
            }
            else {
                drawCurvedRect(m_settingsBar, rect, 10.f, panelTint(11), panelTint(28), 1.f);
            }
        }
        drawCurvedRect(m_settingsBar, modListRect(), 8.f, panelTint(10), panelTint(32), 1.f);
        if (isMobileHost()) {
            drawCurvedRect(m_settingsBar, shadowToggleRect(), 10.f, panelTint(10), panelTint(32), 1.f);
        }
        for (int cell = 0; cell < SETTINGS_STEP_CELL_COUNT; ++cell) {
            for (int which = 0; which < 2; ++which) {
                drawCurvedRect(m_settingsBar, settingsStepRect(cell, which == 1), 10.f, panelTint(12), panelTint(30), 1.f);
            }
        }

        if (auto* themeLabel = makeLabel(tr("theme"), true, SETTINGS_CAPTION_SCALE, faintTextColor())) {
            themeLabel->setAnchorPoint(CCPoint(0.f, 0.5f));
            themeLabel->setPosition(CCPoint(CONTENT_X, THEME_LABEL_Y));
            m_deck->addChild(themeLabel, 3);
            m_themeCaptionLabel = themeLabel;
        }
        if (auto* themeName = makeLabel("", false, SETTINGS_VALUE_SCALE, accentColor())) {
            themeName->setAnchorPoint(CCPoint(1.f, 0.5f));
            themeName->setPosition(CCPoint(CONTENT_RIGHT, THEME_LABEL_Y));
            m_deck->addChild(themeName, 3);
            m_themeValueLabel = themeName;
        }

        if (auto* glowLabel = makeLabel(tr("gradient"), true, SETTINGS_CAPTION_SCALE, faintTextColor())) {
            fitLabelToWidth(glowLabel, GRADIENT_CAPTION_WIDTH);
            glowLabel->setAnchorPoint(CCPoint(0.f, 0.5f));
            glowLabel->setPosition(CCPoint(CONTENT_X, GRADIENT_SWATCH_Y));
            m_deck->addChild(glowLabel, 3);
            m_themeGlowLabel = glowLabel;
        }
        if (auto* seasonalLabel = makeLabel(tr("seasonal"), true, SETTINGS_CAPTION_SCALE, faintTextColor())) {
            fitLabelToWidth(seasonalLabel, GRADIENT_CAPTION_WIDTH - 12.f);
            seasonalLabel->setAnchorPoint(CCPoint(0.f, 0.5f));
            seasonalLabel->setPosition(CCPoint(CONTENT_X, SEASONAL_SWATCH_Y));
            m_deck->addChild(seasonalLabel, 3);
            m_themeSeasonalLabel = seasonalLabel;
        }
        if (isMobileHost()) {
            if (auto* shadowValue = makeLabel("", false, SETTINGS_VALUE_SCALE, accentColor())) {
                auto rect = shadowToggleRect();
                shadowValue->setAnchorPoint(CCPoint(1.f, 0.5f));
                shadowValue->setPosition(CCPoint(rect.getMaxX() - 16.f, rect.getMidY()));
                m_deck->addChild(shadowValue, 3);
                m_shadowToggleValueLabel = shadowValue;
            }
        }

        if (auto* name = makeLabel(tr("geode mod list"), false, 0.54f, softTextColor())) {
            auto rect = modListRect();
            fitLabelToWidth(name, 190.f);
            name->setAnchorPoint(CCPoint(0.f, 0.5f));
            name->setPosition(CCPoint(rect.getMinX() + 14.f, rect.getMidY()));
            m_deck->addChild(name, 3);
            m_modListLabel = name;
        }
        if (auto* value = makeLabel("", false, 0.54f, accentColor())) {
            auto rect = modListRect();
            value->setAnchorPoint(CCPoint(1.f, 0.5f));
            value->setPosition(CCPoint(rect.getMaxX() - 14.f, rect.getMidY()));
            m_deck->addChild(value, 3);
            m_modListValueLabel = value;
        }

        m_themeSwatches = makeDrawNode();
        m_deck->addChild(m_themeSwatches, 1);
        for (int index = 0; index < THEME_COUNT; ++index) {
            CCPoint const center = swatchCenter(index);
            UITheme const& theme = THEMES[index];
            bool const selected = themeMatchesColors(theme);
            if (theme.gradient) {
                ccColor3B const from = hexColor(theme.primary);
                ccColor3B const to = hexColor(theme.secondary);
                // one soft outer glow instead of stacked halo rings: the rings banded into
                // visible steps, which is the fringe the old swatches carried
                m_themeSwatches->drawCircle(center, GRADIENT_SWATCH_RADIUS + 2.2f, color4(mixColor(from, to, 0.5f), 30), 0.f, none, 36);
                m_themeSwatches->drawCircle(center, GRADIENT_SWATCH_RADIUS, color4(from, 255), 1.1f, panelTint(70), 32);
                // fine diagonal ramp: many small shifted discs blend into a smooth sweep
                // instead of the five hard-edged steps it used to show
                for (int step = 1; step <= 12; ++step) {
                    float const t = static_cast<float>(step) / 13.f;
                    float const radius = GRADIENT_SWATCH_RADIUS * (1.f - 0.055f * static_cast<float>(step));
                    CCPoint const shifted(center.x - 0.17f * static_cast<float>(step), center.y + 0.17f * static_cast<float>(step));
                    m_themeSwatches->drawCircle(shifted, radius, color4(mixColor(from, to, t), 255), 0.f, none, 28);
                }
                if (selected) {
                    m_themeSwatches->drawCircle(
                        center,
                        GRADIENT_SWATCH_RADIUS + 3.8f,
                        color4(0, 0, 0, 0),
                        2.f,
                        color4(mixColor(from, to, 0.5f), 250),
                        36
                    );
                }
            }
            else {
                ccColor3B const swatch = theme.swatch ? hexColor(theme.swatch) : hexColor(theme.primary);
                m_themeSwatches->drawCircle(center, SWATCH_RADIUS, color4(swatch, 255), 1.2f, panelTint(92), 28);
                if (selected) {
                    m_themeSwatches->drawCircle(center, SWATCH_RADIUS + 4.f, color4(0, 0, 0, 0), 2.f, color4(accentColor(), 245), 32);
                }
            }
        }

        char const* settingsNames[SETTINGS_CELL_COUNT] = { "panel", "font", "style", "lang" };
        char const* settingsIcons[SETTINGS_CELL_COUNT] = {
            "scaling.png"_spr, "type.png"_spr,
            "palette.png"_spr, "languages.png"_spr
        };
        for (int cell = 0; cell < SETTINGS_CELL_COUNT; ++cell) {
            auto rect = settingsCellRect(cell);
            if (auto* name = makeLabel(tr(settingsNames[cell]), false, SETTINGS_NAME_SCALE, softTextColor())) {
                fitLabelToWidth(name, 150.f);
                name->setAnchorPoint(CCPoint(0.f, 0.5f));
                // leading lucide icon, positioned separately from the name so both stay put
                name->setPosition(CCPoint(rect.getMinX() + 48.f, rect.getMidY()));
                if (auto* icon = makePanelIcon(settingsIcons[cell], 22.f, softTextColor())) {
                    icon->setPosition(CCPoint(rect.getMinX() + 24.f, rect.getMidY()));
                    m_deck->addChild(icon, 3);
                    m_settingsIcons[cell] = icon;
                }
                m_deck->addChild(name, 3);
                m_settingsNameLabels[cell] = name;
            }
            bool const hasStepper = cell < SETTINGS_STEP_CELL_COUNT;
            float const valueRight = hasStepper
                ? settingsStepRect(cell, false).getMinX() - 12.f
                : rect.getMaxX() - 44.f;
            if (auto* value = makeLabel("", false, SETTINGS_VALUE_SCALE, logTextColor())) {
                float const nameRoom = m_settingsNameLabels[cell]
                    ? m_settingsNameLabels[cell]->getContentSize().width * m_settingsNameLabels[cell]->getScale()
                    : 0.f;
                float const valueRoom = hasStepper
                    ? valueRight - rect.getMinX() - 24.f
                    : rect.size.width - 32.f - nameRoom - 8.f;
                fitLabelToWidth(value, std::max(valueRoom, 30.f));
                value->setAnchorPoint(CCPoint(1.f, 0.5f));
                value->setPosition(CCPoint(valueRight, rect.getMidY()));
                m_deck->addChild(value, 3);
                m_settingsValueLabels[cell] = value;
            }
        }
        if (isMobileHost()) {
            auto rect = shadowToggleRect();
            if (auto* icon = makePanelIcon("x.png"_spr, 22.f, softTextColor())) {
                icon->setPosition(CCPoint(rect.getMinX() + 24.f, rect.getMidY()));
                m_deck->addChild(icon, 3);
                m_shadowToggleIcon = icon;
            }
            if (auto* name = makeLabel(tr("shadow toggle"), false, SETTINGS_NAME_SCALE, softTextColor())) {
                fitLabelToWidth(name, 360.f);
                name->setAnchorPoint(CCPoint(0.f, 0.5f));
                name->setPosition(CCPoint(rect.getMinX() + 48.f, rect.getMidY()));
                m_deck->addChild(name, 3);
                m_shadowToggleLabel = name;
            }
        }
        for (int cell = 0; cell < SETTINGS_STEP_CELL_COUNT; ++cell) {
            for (int which = 0; which < 2; ++which) {
                auto rect = settingsStepRect(cell, which == 1);
                int const slot = cell * 2 + which;
                if (auto* glyph = makeLabel(which == 1 ? "+" : "-", false, SETTINGS_STEP_SCALE, softTextColor())) {
                    glyph->setPosition(CCPoint(rect.getMidX(), rect.getMidY()));
                    m_deck->addChild(glyph, 3);
                    m_settingsStepLabels[slot] = glyph;
                }
                if (auto* icon = makePanelIcon(which == 1 ? "plus.png"_spr : "minus.png"_spr, 18.f, softTextColor())) {
                    icon->setPosition(CCPoint(rect.getMidX(), rect.getMidY()));
                    m_deck->addChild(icon, 3);
                    m_settingsStepIcons[slot] = icon;
                }
            }
        }
        for (int cell = SETTINGS_STEP_CELL_COUNT; cell < SETTINGS_CELL_COUNT; ++cell) {
            auto rect = settingsCellRect(cell);
            if (auto* icon = makePanelIcon("chevron-down.png"_spr, 20.f, faintTextColor())) {
                icon->setPosition(CCPoint(rect.getMaxX() - 20.f, rect.getMidY()));
                icon->setColor(faintTextColor());
                icon->setOpacity(160);
                m_deck->addChild(icon, 3);
                m_settingsChevronIcons[cell - SETTINGS_STEP_CELL_COUNT] = icon;
            }
        }

        m_importButton = makeDeckButton(m_deck, configButtonRect(0), tr("import"), false, false, SETTINGS_BUTTON_SCALE, false, "download.png"_spr, 14.f);
        m_exportButton = makeDeckButton(m_deck, configButtonRect(1), tr("export"), false, false, SETTINGS_BUTTON_SCALE, false, "upload.png"_spr, 14.f);
        m_tutorialButton = makeDeckButton(m_deck, configButtonRect(2), tr("tutorial"), false, false, SETTINGS_BUTTON_SCALE, true, "graduation-cap.png"_spr, 14.f);
        m_updateButton = makeDeckButton(m_deck, configButtonRect(3), tr("update"), false, false, SETTINGS_BUTTON_SCALE, true, "sparkles.png"_spr, 14.f);

        m_configStatusLabel = makeLabel("", false, SETTINGS_NAME_SCALE, faintTextColor());
        if (m_configStatusLabel) {
            m_configStatusLabel->setAnchorPoint(CCPoint(1.f, 0.5f));
            // the free end of the short seasonal row: the buttons take up their own row
            m_configStatusLabel->setPosition(CCPoint(CONTENT_RIGHT, SEASONAL_SWATCH_Y));
            m_deck->addChild(m_configStatusLabel, 3);
        }

        m_modeTicksPane = CCNode::create();
        m_modeTicksPane->setPosition(CCPoint(0.f, 0.f));
        m_deck->addChild(m_modeTicksPane, 3);

        m_modeTicksBar = makeDrawNode();
        m_modeTicksPane->addChild(m_modeTicksBar, 1);
        for (int index = 0; index < MODE_TICK_COUNT; ++index) {
            drawGlossyThemeCard(m_modeTicksBar, modeTickCellRect(index), false, false);
            for (int which = 0; which < 4; ++which) {
                drawCurvedRect(
                    m_modeTicksBar,
                    modeTickStepRect(index, which),
                    10.f,
                    color4(accentColor(), 34),
                    color4(accentColor(), 130),
                    1.f
                );
            }
        }
        drawCurvedRect(m_modeTicksBar, modeTicksAutoRect(), 12.f, panelTint(10), panelTint(28), 1.f);
        if (auto* header = makeLabel(tr("ticks per mode"), true, 0.62f, logTextColor())) {
            header->setAnchorPoint(CCPoint(0.f, 0.5f));
            header->setPosition(CCPoint(LOG_X + 16.f, SETTINGS_HEADER_Y));
            m_modeTicksPane->addChild(header, 2);
            m_modeTicksHeaderLabel = header;
        }
        if (auto* hint = makeLabel(tr("top row -5 / +5, bottom row - / +, tap the tile to reset to the stage value"), false, 0.58f, faintTextColor())) {
            fitLabelToWidth(hint, CONTENT_WIDTH - 44.f);
            hint->setAnchorPoint(CCPoint(0.f, 0.5f));
            hint->setPosition(CCPoint(LOG_X + 16.f, MODE_TICKS_HINT_Y));
            m_modeTicksPane->addChild(hint, 2);
            m_modeTicksHintLabel = hint;
        }

        {
            auto* manager = GameManager::get();
            int modeFrames[MODE_TICK_COUNT] = {};
            IconType modeTypes[MODE_TICK_COUNT] = {
                IconType::Cube, IconType::Ship, IconType::Ball, IconType::Ufo,
                IconType::Wave, IconType::Robot, IconType::Spider, IconType::Swing,
            };
            ccColor3B modePrimary = color3(255, 255, 255);
            ccColor3B modeSecondary = color3(255, 255, 255);
            if (manager) {
                modeFrames[0] = manager->getPlayerFrame();
                modeFrames[1] = manager->getPlayerShip();
                modeFrames[2] = manager->getPlayerBall();
                modeFrames[3] = manager->getPlayerBird();
                modeFrames[4] = manager->getPlayerDart();
                modeFrames[5] = manager->getPlayerRobot();
                modeFrames[6] = manager->getPlayerSpider();
                modeFrames[7] = manager->getPlayerSwing();
                modePrimary = manager->colorForIdx(manager->getPlayerColor());
                modeSecondary = manager->colorForIdx(manager->getPlayerColor2());
            }

            // the saved player colours can be near-black, which turned the mode icons into
            // grey silhouettes: pull both colours toward white so the icons stay readable
            auto brightenPlayerColor = [](ccColor3B color) {
                return ccc3(
                    static_cast<GLubyte>(255.f - (255.f - color.r) * 0.55f),
                    static_cast<GLubyte>(255.f - (255.f - color.g) * 0.55f),
                    static_cast<GLubyte>(255.f - (255.f - color.b) * 0.55f)
                );
            };

            for (int index = 0; index < MODE_TICK_COUNT; ++index) {
                auto cell = modeTickCellRect(index);
                auto iconRect = modeTickIconRect(index);
                if (manager) {
                    auto* icon = SimplePlayer::create(1);
                    if (icon) {
                        icon->updatePlayerFrame(modeFrames[index], modeTypes[index]);
                        icon->setColors(brightenPlayerColor(modePrimary), brightenPlayerColor(modeSecondary));
                        icon->setScale(iconRect.size.width / 30.f);
                        icon->setPosition(CCPoint(iconRect.getMidX(), iconRect.getMidY()));
                        icon->setOpacity(230);
                        m_modeTicksPane->addChild(icon, 2);
                        m_modeTickIcons[index] = icon;
                    }
                }
                if (auto* name = makeLabel(tr(MODE_TICK_NAMES[index]), true, 0.56f, softTextColor())) {
                    fitLabelToWidth(name, MODE_TICK_TILE_W - 20.f);
                    name->setAnchorPoint(CCPoint(0.5f, 0.5f));
                    name->setPosition(CCPoint(cell.getMidX(), cell.getMaxY() - 14.f));
                    m_modeTicksPane->addChild(name, 2);
                    m_modeTickNameLabels[index] = name;
                }
                if (auto* value = makeLabel(tr("0t"), false, 0.54f, softTextColor())) {
                    value->setAnchorPoint(CCPoint(0.5f, 0.5f));
                    value->setPosition(CCPoint(cell.getMidX(), cell.getMaxY() - 52.f));
                    m_modeTicksPane->addChild(value, 2);
                    m_modeTickValueLabels[index] = value;
                }
                static char const* stepText[4] = { "-5", "+5", "-", "+" };
                for (int which = 0; which < 4; ++which) {
                    auto stepRect = modeTickStepRect(index, which);
                    if (auto* glyph = makeLabel(stepText[which], false, 0.56f, accentColor())) {
                        fitLabelToWidth(glyph, stepRect.size.width - 6.f);
                        glyph->setPosition(CCPoint(stepRect.getMidX(), stepRect.getMidY()));
                        m_modeTicksPane->addChild(glyph, 2);
                        m_modeTickBtnLabels[index * 4 + which] = glyph;
                    }
                }
            }
        }
        if (auto* autoLabel = makeLabel(tr("reset"), false, 0.60f, accentColor())) {
            auto rect = modeTicksAutoRect();
            fitLabelToWidth(autoLabel, rect.size.width - 12.f);
            autoLabel->setPosition(CCPoint(rect.getMidX(), rect.getMidY()));
            m_modeTicksPane->addChild(autoLabel, 2);
            m_modeTicksAutoLabel = autoLabel;
        }

        m_orbPane = CCNode::create();
        m_orbPane->setPosition(CCPoint(0.f, 0.f));
        m_deck->addChild(m_orbPane, 3);

        m_orbBar = makeDrawNode();
        m_orbPane->addChild(m_orbBar, 1);
        for (int index = 0; index < ORB_CONFIG_COUNT; ++index) {
            bool const enabled = orbEnabledAt(index);
            drawGlossyThemeCard(m_orbBar, orbTileCellRect(index), false, !enabled);
            for (int which = 0; which < 4; ++which) {
                drawCurvedRect(
                    m_orbBar,
                    orbTileStepRect(index, which),
                    10.f,
                    color4(accentColor(), enabled ? 34 : 12),
                    color4(accentColor(), enabled ? 130 : 48),
                    1.f
                );
            }
        }
        drawCurvedRect(m_orbBar, orbTilesAutoRect(), 12.f, panelTint(10), panelTint(28), 1.f);
        if (auto* hint = makeLabel(tr("top row -5 / +5, bottom row - / +, tap the orb to toggle it"), false, 0.58f, faintTextColor())) {
            fitLabelToWidth(hint, CONTENT_WIDTH - 44.f);
            hint->setAnchorPoint(CCPoint(0.f, 0.5f));
            hint->setPosition(CCPoint(LOG_X + 16.f, ORB_TILE_HINT_Y));
            m_orbPane->addChild(hint, 2);
            m_orbHintLabel = hint;
        }

        for (int index = 0; index < ORB_CONFIG_COUNT; ++index) {
            auto cell = orbTileCellRect(index);
            auto iconRect = orbTileIconRect(index);
            // the real ring art from the game sheet, scaled to the tile instead of a drawn stand-in
            if (auto* icon = CCSprite::createWithSpriteFrameName(ORB_CONFIG_FRAMES[index])) {
                float const widest = std::max(icon->getContentSize().width, icon->getContentSize().height);
                if (widest > 0.f) {
                    icon->setScale(iconRect.size.width / widest);
                }
                icon->setPosition(CCPoint(iconRect.getMidX(), iconRect.getMidY()));
                m_orbPane->addChild(icon, 2);
                m_orbIcons[index] = icon;
            }
            if (auto* name = makeLabel(tr(ORB_CONFIG_NAMES[index]), true, 0.52f, softTextColor())) {
                fitLabelToWidth(name, ORB_TILE_W - 12.f);
                name->setAnchorPoint(CCPoint(0.5f, 0.5f));
                name->setPosition(CCPoint(cell.getMidX(), cell.getMaxY() - 13.f));
                m_orbPane->addChild(name, 2);
                m_orbNameLabels[index] = name;
            }
            if (auto* value = makeLabel(tr("0t"), false, 0.54f, softTextColor())) {
                value->setAnchorPoint(CCPoint(0.5f, 0.5f));
                value->setPosition(CCPoint(cell.getMidX(), cell.getMaxY() - 56.f));
                m_orbPane->addChild(value, 2);
                m_orbValueLabels[index] = value;
            }
            static char const* orbStepText[4] = { "-5", "+5", "-", "+" };
            for (int which = 0; which < 4; ++which) {
                auto stepRect = orbTileStepRect(index, which);
                if (auto* glyph = makeLabel(orbStepText[which], false, 0.56f, accentColor())) {
                    fitLabelToWidth(glyph, stepRect.size.width - 6.f);
                    glyph->setPosition(CCPoint(stepRect.getMidX(), stepRect.getMidY()));
                    m_orbPane->addChild(glyph, 2);
                    m_orbBtnLabels[index * 4 + which] = glyph;
                }
            }
        }
        if (auto* autoLabel = makeLabel(tr("reset"), false, 0.60f, accentColor())) {
            auto rect = orbTilesAutoRect();
            fitLabelToWidth(autoLabel, rect.size.width - 12.f);
            autoLabel->setPosition(CCPoint(rect.getMidX(), rect.getMidY()));
            m_orbPane->addChild(autoLabel, 2);
            m_orbAutoLabel = autoLabel;
        }

        {
            auto rect = creditsRect();
            auto* button = CCNode::create();
            button->setContentSize(CCSize(rect.size.width, rect.size.height));
            button->setAnchorPoint(CCPoint(0.5f, 0.5f));
            button->setPosition(CCPoint(rect.getMidX(), rect.getMidY()));
            auto* back = makeDrawNode();
            drawCurvedRect(back, CCRect(0.f, 0.f, rect.size.width, rect.size.height), 6.f, panelTint(6), panelTint(18), 1.f);
            button->addChild(back);
            float labelWidth = 0.f;
            CCLabelBMFont* creditsLabel = makeLabel(tr("credits"), false, SETTINGS_BUTTON_SCALE, softTextColor());
            if (creditsLabel) {
                fitLabelToWidth(creditsLabel, rect.size.width - 34.f);
                labelWidth = creditsLabel->getContentSize().width * creditsLabel->getScale();
            }
            float const labelCenterX = rect.size.width * 0.5f + 10.f;
            if (creditsLabel) {
                creditsLabel->setPosition(CCPoint(labelCenterX, rect.size.height * 0.5f));
                button->addChild(creditsLabel);
            }
            if (auto* icon = makePanelIcon("users.png"_spr, 14.f, softTextColor())) {
                float const iconX = labelCenterX - labelWidth * 0.5f - 13.f;
                icon->setPosition(CCPoint(std::max(iconX, 10.f), rect.size.height * 0.5f));
                button->addChild(icon);
            }
            m_deck->addChild(button, 4);
            m_creditsButton = button;
        }

        applyTab();
        buildTutorialLayer();
        // recorded here, not by the caller: every surface above chose its alphas from this.
        // the backdrop is part of it, because surfaces that asked for glass still draw flat
        // until one exists, and the tick rebuilds the deck when one arrives
        m_glassSurfacePainted = glassIsLive();
        m_glassBackdropPainted = glass::hasBackdrop();
    }

    void AfterflowOverlay::rebuildDeck() {
        if (!m_deck || !isRunning()) {
            return;
        }
        endTickEdit();
        if (m_draggingSlider) {
            saveCustomStages();
        }
        restorePressed();
        glass::release();
        if (m_tabDragActive) {
            m_activeTab = m_tabDragStartTab;
        }
        m_pressedTarget = HitTarget::None;
        m_pressedNode = nullptr;
        m_pressedStageSlot = -1;
        m_panelTouch = nullptr;
        m_draggingSlider = false;
        m_sliderRow = -1;
        // a rebuilt deck must not inherit a half-finished gesture: a stale drag
        // flag surviving the rebuild is what made tabs unresponsive after a
        // style switch (the release handler fires against the new nodes)
        m_tabDragSlot = -1;
        m_tabDragActive = false;
        m_tabDragStartX = 0.f;
        m_tabDragAnchorY = 0.f;
        m_tabIndVel = 0.f;
        m_tabGrab = 0.f;
        for (int index = 0; index < TAB_COUNT; ++index) { m_tabSlotMix[index] = -1.f; }
        m_stageSelX = 0.f;
        m_stageSelW = 0.f;
        m_stageSelTargetX = 0.f;
        m_stageSelTargetW = 0.f;
        m_stageSelSlot = -1;
        m_stageSelCount = -1;
        m_draggingSlider = false;
        m_sliderRow = -1;
        m_logDragging = false;
        m_logViewDragging = false;
        m_tabIndY = -1.f;
        // remember open modal sheets across the rebuild: removeAllChildren below
        // would otherwise silently dump the user out of the expanded log/credits
        bool const wasCreditsOpen = m_creditsLayer != nullptr;
        bool const wasLogOpen = m_logLayer != nullptr;
        float const savedLogViewScroll = m_logViewScroll;
        m_creditsLayer = nullptr;
        m_logLayer = nullptr;
        m_deck->removeAllChildrenWithCleanup(true);
        buildDeck();
        layout();
        refresh();
        if (wasCreditsOpen) {
            buildCreditsLayer();
        }
        if (wasLogOpen) {
            buildLogLayer();
            m_logViewScroll = savedLogViewScroll;
            refresh();
        }
        if (m_isOpen) {
            m_deck->setVisible(true);
        }
        // a credits sheet built flat is rebuilt frosted once its backdrop lands
        if (glass::surfaceNeedsRebuild() && wasCreditsOpen) {
            glass::notePainted(m_glassSurfacePainted, m_glassBackdropPainted);
            closeCreditsLayer();
            buildCreditsLayer();
        }
    }

    // setting listeners fire once per changed setting, so a theme tap (four color
    // settings) used to rebuild the whole deck four times in one frame. Coalesce
    // listener-driven rebuilds into a single main-thread tick; explicit rebuilds
    // (steppers, stage add/remove) stay immediate.
    void AfterflowOverlay::queueRebuildDeck() {
        if (!m_deck || m_rebuildQueued || !isRunning()) {
            return;
        }
        m_rebuildQueued = true;
        // a scheduler callback dies with the node, unlike a queued lambda holding raw this
        scheduleOnce(schedule_selector(AfterflowOverlay::rebuildDeckTick), 0.0f);
    }

    void AfterflowOverlay::rebuildDeckTick(float) {
        m_rebuildQueued = false;
        // a tick queued on an outgoing overlay during a scene transition must not
        // rebuild it (glass::release and deck teardown against a dying scene)
        if (isRunning() && g_afterflowOverlay == this && g_afterflowOverlayScene == CCScene::get()) {
            rebuildDeck();
        }
    }

    void AfterflowOverlay::layout() {
        auto winSize = CCDirector::get()->getWinSize();
        m_lastLayoutWinSize = winSize;
        setContentSize(winSize);
        // every layout re-derives launcher visibility: an edge-sampled hidden state
        // would otherwise stick for the overlay's whole life
        if (isMobileHost()) {
            refreshLauncher();
        }
        if (m_scrim) {
            m_scrim->changeWidthAndHeight(winSize.width, winSize.height);
        }

        auto safeArea = geode::utils::getSafeAreaRect();
        if (safeArea.size.width <= 1.f || safeArea.size.height <= 1.f) {
            safeArea = CCRect(0.f, 0.f, winSize.width, winSize.height);
        }
        m_safeArea = safeArea;

        // phones have far less usable width, so they get almost the whole safe area and a higher size cap
        bool const mobile = isMobileHost();
        // the fit limit is the ceiling of the panel scale setting: it has to leave room for a
        // panel that is asked to be bigger, otherwise the deck cannot grow and the whole ui
        // (every control is a child of the deck) stops scaling with the setting
        float const fitMargin = mobile ? 1.0f : 0.98f;
        float const comfortCap = mobile ? 1.f : 0.94f;
        float fitScale = std::min(fitMargin * safeArea.size.width / DECK_WIDTH, fitMargin * safeArea.size.height / DECK_HEIGHT);
        float comfortableScale = std::min(fitScale, comfortCap);
        m_deckScale = std::min(std::max(comfortableScale * getUIPanelScale(), 0.2f), fitScale);
        m_deck->setScale(m_deckScale);
        m_deck->setPosition(CCPoint(safeArea.getMidX(), safeArea.getMidY()));

        // the floating launcher is part of the same ui, so it follows the panel scale too
        m_launcherScale = std::clamp(getUIPanelScale(), 0.75f, 1.25f);
        if (m_launcher) {
            m_launcher->setScale(m_isDraggingLauncher ? m_launcherScale * 1.08f : m_launcherScale);
        }

        double savedX = Mod::get()->getSavedValue<double>("ui-button-x", -1.0);
        double savedY = Mod::get()->getSavedValue<double>("ui-button-y", -1.0);
        if (!std::isfinite(savedX)) savedX = -1.0;
        if (!std::isfinite(savedY)) savedY = -1.0;
        // mid-drag the live position wins: recomputing from the saved spot here would
        // snap the float back (saved only on release) and stale the drag offset
        if (!m_isDraggingLauncher) {
            if (savedX >= 0.0 && savedX <= 1.0 && savedY >= 0.0 && savedY <= 1.0) {
                m_launcherPosition = CCPoint(
                    safeArea.getMinX() + static_cast<float>(savedX) * safeArea.size.width,
                    safeArea.getMinY() + static_cast<float>(savedY) * safeArea.size.height
                );
            }
            else {
                m_launcherPosition = defaultLauncherPosition();
            }
        }
        if (!std::isfinite(m_launcherPosition.x) || !std::isfinite(m_launcherPosition.y)) {
            m_launcherPosition = defaultLauncherPosition();
        }
        m_launcherPosition = clampLauncherPosition(m_launcherPosition);
        m_launcher->setPosition(m_launcherPosition);
    }

    void AfterflowOverlay::layoutLauncherButton() {
        if (!m_launcher) {
            return;
        }
        float const margin = 34.f * m_launcherScale + 2.f;
        float minX = m_safeArea.getMinX() + margin;
        float maxX = m_safeArea.getMaxX() - margin;
        float minY = m_safeArea.getMinY() + margin;
        float maxY = m_safeArea.getMaxY() - margin;
        if (minX > maxX || minY > maxY || !std::isfinite(m_launcherPosition.x) || !std::isfinite(m_launcherPosition.y)) {
            m_launcherPosition = defaultLauncherPosition();
            if (minX > maxX) minX = maxX = m_safeArea.getMidX();
            if (minY > maxY) minY = maxY = m_safeArea.getMidY();
        }
        m_launcherPosition = CCPoint(std::clamp(m_launcherPosition.x, minX, maxX), std::clamp(m_launcherPosition.y, minY, maxY));
        m_launcher->setPosition(m_launcherPosition);
    }

    void AfterflowOverlay::refreshLauncher() {
        if (!m_launcher) {
            return;
        }
        if (!isMobileHost()) {
            // desktop has no floating button; skipping the scene walk also keeps pause
            // layer enter/exit callbacks out of a half-torn-down scene
            m_launcher->setVisible(false);
            return;
        }
        // the same button serves both screens, and each screen has its own switch. in the pause
        // menu the pause layer's own button (next to the settings gear, gated by the same pause
        // switch) is the way in, so the float stays out of the way there instead of doubling it.
        // the pause state is derived, not only edge-fed: a pause menu that opened before this
        // overlay was built would otherwise leave the flag stale and double the button
        bool const inPauseMenu = CCScene::get() && findDescendant<PauseLayer>(CCScene::get()) != nullptr;
        m_inPauseMenu = inPauseMenu;
        bool const hideAllMobileButtons = mobileShadowToggleEnabled();
        bool const wanted = !m_isOpen && !inPauseMenu && !hideAllMobileButtons && showGameFloatingButton();
        m_launcher->setVisible(wanted);
        m_launcher->setScale(m_launcherScale);
        if (auto* scene = CCScene::get()) {
            if (auto* pauseLayer = findDescendant<PauseLayer>(scene)) {
                if (auto* button = pauseLayer->getChildByID("afterflow-pause-button"_spr)) {
                    button->setVisible(!hideAllMobileButtons && showPauseFloatingButton());
                }
            }
        }
    }

    CCPoint AfterflowOverlay::defaultLauncherPosition() const {
        return CCPoint(m_safeArea.getMaxX() - 44.f, m_safeArea.getMaxY() - 104.f);
    }

    CCPoint AfterflowOverlay::clampLauncherPosition(CCPoint const& position) const {
        // matches the logo's half-size at the current scale, so a big panel scale
        // cannot push the edge of the mark outside the safe area
        float margin = 34.f * m_launcherScale + 2.f;
        float minX = m_safeArea.getMinX() + margin;
        float maxX = m_safeArea.getMaxX() - margin;
        float minY = m_safeArea.getMinY() + margin;
        float maxY = m_safeArea.getMaxY() - margin;
        if (maxX < minX) {
            minX = maxX = m_safeArea.getMidX();
        }
        if (maxY < minY) {
            minY = maxY = m_safeArea.getMidY();
        }
        return CCPoint(std::clamp(position.x, minX, maxX), std::clamp(position.y, minY, maxY));
    }

    void AfterflowOverlay::saveLauncherPosition() {
        // never persist NaN: it would poison the launcher position on every launch
        if (!std::isfinite(m_launcherPosition.x) || !std::isfinite(m_launcherPosition.y)) {
            return;
        }
        float width = std::max(1.f, m_safeArea.size.width);
        float height = std::max(1.f, m_safeArea.size.height);
        double normalizedX = (m_launcherPosition.x - m_safeArea.getMinX()) / width;
        double normalizedY = (m_launcherPosition.y - m_safeArea.getMinY()) / height;
        Mod::get()->setSavedValue("ui-button-x", normalizedX);
        Mod::get()->setSavedValue("ui-button-y", normalizedY);
    }

    void AfterflowOverlay::applyTheme(int index) {
        if (index < 0 || index >= THEME_COUNT) {
            return;
        }
        auto const& theme = THEMES[index];
        Mod::get()->setSettingValue<ccColor3B>("ui-primary-color", hexColor(theme.primary));
        Mod::get()->setSettingValue<ccColor3B>("ui-secondary-color", hexColor(theme.secondary));
        Mod::get()->setSettingValue<ccColor3B>("ui-surface-color", hexColor(theme.surface));
        Mod::get()->setSettingValue<ccColor3B>("ui-text-color", hexColor(theme.text));
        // no explicit rebuild: the four color listeners queue one coalesced rebuild
    }

    void AfterflowOverlay::buildCreditsLayer() {
        if (!m_deck || m_creditsLayer) {
            return;
        }
        auto const card = creditsCardRect();
        float const width = card.size.width;
        float const height = card.size.height;

        m_creditsLayer = CCNode::create();
        m_creditsLayer->setContentSize(CCSize(DECK_WIDTH, DECK_HEIGHT));
        m_deck->addChild(m_creditsLayer, 40);

        bool const glassSheet = getUIGlass() && glass::programsReady();
        if (auto* shade = makeDrawNode()) {
            // in glass mode the sheet keeps some of the frosted backdrop, so the shade stays light
            shade->drawRect(
                CCRect(0.f, 0.f, DECK_WIDTH, DECK_HEIGHT),
                color4(4, 5, 8, glassSheet ? 120 : 196),
                0.f,
                color4(0, 0, 0, 0)
            );
            m_creditsLayer->addChild(shade, 0);
        }

        auto* sheet = CCNode::create();
        sheet->setPosition(card.origin);
        // opening settle: sheets grow a hair into place instead of popping in
        sheet->setScale(0.94f);
        sheet->runAction(CCEaseBackOut::create(CCScaleTo::create(0.24f, 1.f)));
        m_creditsLayer->addChild(sheet, 1);

        if (auto* glow = makeDrawNode()) {
            drawCurvedRect(
                glow,
                CCRect(-5.f, -5.f, width + 10.f, height + 10.f),
                18.f,
                color4(accentColor(), 18),
                color4(0, 0, 0, 0),
                0.f
            );
            sheet->addChild(glow, 0);
        }

        if (auto* back = makeDrawNode()) {
            if (glassSheet) {
                // the credits sheet is glass as well, so the deck stays visible through it
                drawCurvedRect(
                    back,
                    CCRect(0.f, 0.f, width, height),
                    14.f,
                    color4(getUISurfaceColor(), lightSurface() ? 228 : 210),
                    color4(accentColor(), 96),
                    1.f
                );
            }
            else {
                drawCurvedRect(
                    back,
                    CCRect(0.f, 0.f, width, height),
                    14.f,
                    color4(getUISurfaceColor(), 252),
                    color4(accentColor(), 96),
                    1.f
                );
            }
            back->drawSegment(
                CCPoint(20.f, height - 92.f),
                CCPoint(width - 20.f, height - 92.f),
                1.f,
                panelTint(24)
            );
            sheet->addChild(back, 1);
        }

        if (auto* title = makeLabel(tr("credits"), true, 0.88f, accentColor())) {
            title->setAnchorPoint(CCPoint(0.f, 0.5f));
            title->setPosition(CCPoint(22.f, height - 38.f));
            sheet->addChild(title, 2);
        }
        if (auto* subtitle = makeLabel(tr("afterflow - who put it together"), false, 0.44f, faintTextColor())) {
            subtitle->setAnchorPoint(CCPoint(0.f, 0.5f));
            subtitle->setPosition(CCPoint(22.f, height - 64.f));
            sheet->addChild(subtitle, 2);
        }

        {
            auto close = creditsCloseRect();
            CCPoint local(close.getMinX() - card.getMinX(), close.getMinY() - card.getMinY());
            auto* closeBack = makeDrawNode();
            drawCurvedRect(closeBack, CCRect(0.f, 0.f, close.size.width, close.size.height), 6.f,
                panelTint(10), panelTint(34), 1.f);
            closeBack->setPosition(local);
            sheet->addChild(closeBack, 2);
            if (auto* x = makeLabel("x", false, 0.58f, softTextColor())) {
                x->setPosition(CCPoint(close.size.width * 0.5f, close.size.height * 0.5f));
                closeBack->addChild(x);
            }
        }

        struct CreditRow {
            char const* badge;
            char const* name;
            // std::string, not char const*: the roles are translated at build time, and a
            // pointer into tr()'s temporary dangles the moment the row initializer ends
            std::string role;
        };
        CreditRow const rows[4] = {
            { "fl", "flsyze", tr("creator of afterflow + original ui") },
            { "br", "bare", tr("the liquid glass style - port of the community fork") },
            { "sa", "Sir Abraham Creakstopher the second", tr("baller.w21 - mobile support and a ton of stuff") },
            { "lg", "Legion", tr("nyxx6_1 - a ton of ideas") },
        };
        float const rowX = 20.f;
        float const rowW = width - 40.f;
        float const rowH = 54.f;
        float const rowGap = 8.f;
        float const rowBottom = 24.f;
        for (int index = 0; index < 4; ++index) {
            float const y = rowBottom + static_cast<float>(3 - index) * (rowH + rowGap);
            CCRect const rect(rowX, y, rowW, rowH);
            auto* rowBack = makeDrawNode();
            if (!rowBack) {
                continue;
            }
            drawCurvedRect(rowBack, rect, 9.f, panelTint(8), panelTint(22), 1.f);
            CCPoint const badge(rect.getMinX() + 30.f, rect.getMidY());
            rowBack->drawCircle(badge, 13.f, color4(accentColor(), 46), 1.f, color4(accentColor(), 190), 26);
            rowBack->drawSegment(
                CCPoint(rect.getMinX() + 0.5f, rect.getMinY() + 12.f),
                CCPoint(rect.getMinX() + 0.5f, rect.getMaxY() - 12.f),
                2.f,
                color4(accentColor(), 170)
            );
            sheet->addChild(rowBack, 2);

            if (auto* badgeLabel = makeLabel(rows[index].badge, false, 0.42f, accentColor())) {
                badgeLabel->setPosition(badge);
                sheet->addChild(badgeLabel, 3);
            }
            if (auto* name = makeLabel(rows[index].name, false, 0.6f, logTextColor())) {
                name->setAnchorPoint(CCPoint(0.f, 0.5f));
                name->setPosition(CCPoint(rect.getMinX() + 56.f, rect.getMidY() + 9.f));
                fitLabelToWidth(name, rect.size.width - 76.f);
                sheet->addChild(name, 3);
            }
            if (auto* role = makeLabel(rows[index].role, false, 0.4f, softTextColor())) {
                role->setAnchorPoint(CCPoint(0.f, 0.5f));
                role->setPosition(CCPoint(rect.getMinX() + 56.f, rect.getMidY() - 10.f));
                fitLabelToWidth(role, rect.size.width - 76.f);
                sheet->addChild(role, 3);
            }
        }
    }

    void AfterflowOverlay::closeCreditsLayer() {
        if (m_creditsLayer) {
            m_creditsLayer->removeFromParentAndCleanup(true);
            m_creditsLayer = nullptr;
        }
    }

    void AfterflowOverlay::buildLogLayer() {
        if (!m_deck || m_logLayer) {
            return;
        }
        auto const card = logViewCardRect();
        float const width = card.size.width;
        float const height = card.size.height;

        m_logViewScroll = 0.f;
        m_logLayer = CCNode::create();
        m_logLayer->setContentSize(CCSize(DECK_WIDTH, DECK_HEIGHT));
        m_deck->addChild(m_logLayer, 40);

        if (auto* shade = makeDrawNode()) {
            shade->drawRect(
                CCRect(0.f, 0.f, DECK_WIDTH, DECK_HEIGHT),
                color4(4, 5, 8, 196),
                0.f,
                color4(0, 0, 0, 0)
            );
            m_logLayer->addChild(shade, 0);
        }

        auto* sheet = CCNode::create();
        sheet->setPosition(card.origin);
        // opening settle: sheets grow a hair into place instead of popping in
        sheet->setScale(0.94f);
        sheet->runAction(CCEaseBackOut::create(CCScaleTo::create(0.24f, 1.f)));
        m_logLayer->addChild(sheet, 1);

        if (auto* glow = makeDrawNode()) {
            drawCurvedRect(
                glow,
                CCRect(-5.f, -5.f, width + 10.f, height + 10.f),
                18.f,
                color4(accentColor(), 18),
                color4(0, 0, 0, 0),
                0.f
            );
            sheet->addChild(glow, 0);
        }

        if (auto* back = makeDrawNode()) {
            drawCurvedRect(
                back,
                CCRect(0.f, 0.f, width, height),
                14.f,
                color4(getUISurfaceColor(), 252),
                color4(accentColor(), 96),
                1.f
            );
            back->drawSegment(
                CCPoint(20.f, height - 56.f),
                CCPoint(width - 20.f, height - 56.f),
                1.f,
                panelTint(24)
            );
            sheet->addChild(back, 1);
        }

        m_logViewTitleLabel = makeLabel(tr("activity log"), true, 0.82f, accentColor());
        if (m_logViewTitleLabel) {
            m_logViewTitleLabel->setAnchorPoint(CCPoint(0.f, 0.5f));
            m_logViewTitleLabel->setPosition(CCPoint(24.f, height - 32.f));
            sheet->addChild(m_logViewTitleLabel, 2);
        }

        m_logViewCountLabel = makeLabel(fmt::format("0 {}", eventUnit(0)), false, 0.52f, faintTextColor());
        if (m_logViewCountLabel) {
            m_logViewCountLabel->setAnchorPoint(CCPoint(1.f, 0.5f));
            m_logViewCountLabel->setPosition(CCPoint(width - 60.f, height - 32.f));
            fitLabelToWidth(m_logViewCountLabel, 220.f);
            sheet->addChild(m_logViewCountLabel, 2);
        }

        {
            auto close = logViewCloseRect();
            CCPoint local(close.getMinX() - card.getMinX(), close.getMinY() - card.getMinY());
            auto* closeBack = makeDrawNode();
            drawCurvedRect(closeBack, CCRect(0.f, 0.f, close.size.width, close.size.height), 6.f,
                panelTint(10), panelTint(34), 1.f);
            closeBack->setPosition(local);
            sheet->addChild(closeBack, 2);
            if (auto* x = makeLabel("x", false, 0.58f, softTextColor())) {
                x->setPosition(CCPoint(close.size.width * 0.5f, close.size.height * 0.5f));
                closeBack->addChild(x);
            }
        }

        for (int row = 0; row < LOG_VIEW_ROW_COUNT; ++row) {
            auto* line = makeLabel("", false, LOG_VIEW_LINE_SCALE, logTextColor());
            if (!line) {
                continue;
            }
            line->setAnchorPoint(CCPoint(0.f, 0.5f));
            line->setPosition(CCPoint(26.f, height - 74.f - static_cast<float>(row) * LOG_VIEW_ROW_STEP));
            sheet->addChild(line, 3);
            m_logViewLines[row] = line;
        }

        if (auto* hint = makeLabel(tr("drag or scroll to move - tap the list to jump back to latest"), false, 0.4f, faintTextColor())) {
            hint->setAnchorPoint(CCPoint(0.5f, 0.5f));
            hint->setPosition(CCPoint(width * 0.5f, 12.f));
            fitLabelToWidth(hint, width - 40.f);
            sheet->addChild(hint, 3);
        }

        m_logViewBar = makeDrawNode();
        sheet->addChild(m_logViewBar, 2);

        refresh();
    }

    void AfterflowOverlay::closeLogLayer() {
        m_logViewDragging = false;
        m_logViewDragMoved = false;
        if (m_logLayer) {
            m_logLayer->removeFromParentAndCleanup(true);
            m_logLayer = nullptr;
        }
        for (int row = 0; row < LOG_VIEW_ROW_COUNT; ++row) {
            m_logViewLines[row] = nullptr;
        }
        m_logViewTitleLabel = nullptr;
        m_logViewCountLabel = nullptr;
        m_logViewBar = nullptr;
    }

    void AfterflowOverlay::drawLogPaneDecor() {
        if (!m_logHighlight) {
            return;
        }
        glass::clear(m_logHighlight);
        if (m_logLatestLines > 0 && m_logPaneScrollCached == 0 && m_logTotalCached > 0) {
            int const lines = std::min(m_logLatestLines, m_logPaneRowsCached);
            float const halfLine = m_logPaneStepCached * 0.5f;
            float const lowY = LOG_PANE_BOTTOM_Y - halfLine - 1.f;
            float const highY = std::min(
                LOG_PANE_TOP - 4.f,
                LOG_PANE_BOTTOM_Y + static_cast<float>(lines - 1) * m_logPaneStepCached + halfLine + 1.f
            );
            float const flash = std::clamp(m_logFlashT / 0.45f, 0.f, 1.f);
            int const alpha = static_cast<int>(std::lround(26.f + 40.f * flash * flash));
            drawCurvedRect(
                m_logHighlight,
                CCRect(LOG_X + 8.f, lowY, LOG_WIDTH - 16.f, std::max(20.f, highY - lowY)),
                5.f,
                color4(accentColor(), alpha),
                color4(0, 0, 0, 0),
                0.f
            );
        }
        drawLogScrollbar(
            m_logHighlight,
            CCRect(CONTENT_RIGHT - 8.f, LOG_PANE_BOTTOM + 2.f, 3.f, LOG_PANE_TOP - LOG_PANE_BOTTOM - 4.f),
            m_logTotalCached,
            m_logPaneRowsCached,
            m_logScroll
        );
    }

    void AfterflowOverlay::applyTab() {
        if (m_activeTab < 0) { m_activeTab = 0; }
        if (m_activeTab >= TAB_COUNT) { m_activeTab = TAB_COUNT - 1; }

        int const previousTab = m_lastAppliedTab;
        int const previousSlot = previousTab >= 0 ? tabSlotOfId(previousTab) : -1;
        int const targetSlot = tabSlotOfId(m_activeTab);
        if (m_tabBar) {
            // glide to the target instead of snapping; the spring in animTick moves the
            // rounded pill as one shape (no wedge/stretch)
            m_tabIndCenterTarget = tabSlotCenterY(targetSlot);
            if (m_tabIndY < 0.f || !m_isOpen) {
                m_tabIndY = m_tabIndCenterTarget;
                m_tabIndVel = 0.f;
            }
            drawTabIndicator();
        }

        layoutTabLabels();
        bool const switchedPage = m_isOpen && previousTab >= 0 && previousTab != m_activeTab && !m_tabDragActive;
        m_lastAppliedTab = m_activeTab;
        if (m_pageTitleLabel) {
            // the title of the card always reads the page that is open, and it stays inside
            // the width of the highlight pill above so the two never fight for attention
            m_pageTitleLabel->setString(uiText(tabName(m_activeTab)).c_str());
            // start from the plain size every time, so switching to a shorter page name does
            // not leave the title at the size the previous (longer) name needed
            m_pageTitleLabel->setScale(PAGE_TITLE_SCALE * getUIFontScale());
            fitLabelToWidth(m_pageTitleLabel, 500.f);
            CCPoint const home(LOG_X + 16.f, SETTINGS_HEADER_Y);
            m_pageTitleLabel->stopAllActions();
            if (switchedPage) {
                float const offset = targetSlot > previousSlot ? 5.f : -5.f;
                m_pageTitleLabel->setPosition(CCPoint(home.x, home.y + offset));
                m_pageTitleLabel->setOpacity(120);
                m_pageTitleLabel->runAction(CCSpawn::create(
                    CCEaseOut::create(CCMoveTo::create(0.18f, home), 2.f),
                    CCEaseOut::create(CCFadeTo::create(0.16f, 255), 2.f),
                    nullptr
                ));
            }
            else {
                m_pageTitleLabel->setPosition(home);
                m_pageTitleLabel->setOpacity(255);
            }
        }
        if (m_modeTicksPane) { m_modeTicksPane->setVisible(m_activeTab == 3); }
        if (m_orbPane) { m_orbPane->setVisible(m_activeTab == 4); }

        if (m_modeTicksBar) { m_modeTicksBar->setVisible(true); }
        for (int index = 0; index < MODE_TICK_COUNT; ++index) {
            if (m_modeTickNameLabels[index]) { m_modeTickNameLabels[index]->setVisible(true); }
            if (m_modeTickValueLabels[index]) { m_modeTickValueLabels[index]->setVisible(true); }
            if (m_modeTickIcons[index]) { m_modeTickIcons[index]->setVisible(true); }
        }
        for (int index = 0; index < MODE_TICK_COUNT * 4; ++index) {
            if (m_modeTickBtnLabels[index]) { m_modeTickBtnLabels[index]->setVisible(true); }
        }
        if (m_modeTicksHeaderLabel) {
            m_modeTicksHeaderLabel->setString(uiText(tr("ticks per mode")).c_str());
            m_modeTicksHeaderLabel->setVisible(false);
        }
        if (m_modeTicksHintLabel) {
            m_modeTicksHintLabel->setString(uiText(tr("top row -5 / +5, bottom row - / +, tap the tile to reset to the stage value")).c_str());
        }
        bool const showLog = m_activeTab == 0;
        bool const showStage = m_activeTab == 1;
        bool const showSettings = m_activeTab == 2;

        if (m_activityLabel) { m_activityLabel->setVisible(false); }
        if (m_activityCountLabel) {
            m_activityCountLabel->setVisible(showLog);
            if (showLog && m_pageTitleLabel) {
                // the counter sits right next to the page title
                float const titleWidth = m_pageTitleLabel->getContentSize().width * m_pageTitleLabel->getScale();
                m_activityCountLabel->setPosition(CCPoint(LOG_X + 16.f + titleWidth + 10.f, SETTINGS_HEADER_Y));
            }
        }
        for (int i = 0; i < static_cast<int>(sizeof(m_activityLines) / sizeof(m_activityLines[0])); ++i) {
            if (m_activityLines[i]) { m_activityLines[i]->setVisible(showLog); }
        }
        if (m_logHighlight) { m_logHighlight->setVisible(showLog); }
        if (m_logPane) { m_logPane->setVisible(showLog); }
        if (m_copyButton) { m_copyButton->setVisible(showLog); }
        if (m_logExpandButton) { m_logExpandButton->setVisible(showLog); }

        if (m_stageNameLabel) { m_stageNameLabel->setVisible(showStage); }
        if (m_stageSlashLabel) { m_stageSlashLabel->setVisible(showStage); }
        if (m_stageIndexLabel) { m_stageIndexLabel->setVisible(showStage); }
        if (m_stageDescriptionLabel) { m_stageDescriptionLabel->setVisible(showStage); }
        for (int i = 0; i < static_cast<int>(sizeof(m_stageNameLabels) / sizeof(m_stageNameLabels[0])); ++i) {
            if (m_stageNameLabels[i]) { m_stageNameLabels[i]->setVisible(showStage); }
        }
        for (int i = 0; i < static_cast<int>(sizeof(m_stageTimingLabels) / sizeof(m_stageTimingLabels[0])); ++i) {
            if (m_stageTimingLabels[i]) { m_stageTimingLabels[i]->setVisible(showStage); }
        }
        if (m_stageTrack) { m_stageTrack->setVisible(showStage); }
        for (int i = 0; i < 2; ++i) {
            bool customShown = showStage && customStageFor(state.stageIndex);
            if (m_tickValueLabels[i]) { m_tickValueLabels[i]->setVisible(showStage && !customShown); }
            if (m_tickInputs[i]) { m_tickInputs[i]->setVisible(customShown); }
        }
        if (m_renameInput) { m_renameInput->setVisible(showStage && customStageFor(state.stageIndex)); }
        for (int i = 0; i < 8; ++i) {
            if (m_tickBtnLabels[i]) { m_tickBtnLabels[i]->setVisible(showStage && customStageFor(state.stageIndex)); }
        }
        if (m_customAddLabel) { m_customAddLabel->setVisible(showStage); }
        if (m_customAddIcon) { m_customAddIcon->setVisible(showStage); }
        if (m_customRemoveLabel) { m_customRemoveLabel->setVisible(showStage && customStageFor(state.stageIndex)); }
        if (m_customRemoveIcon) { m_customRemoveIcon->setVisible(showStage && customStageFor(state.stageIndex)); }
        if (m_stageBackButton) { m_stageBackButton->setVisible(false); }
        if (m_stageForwardButton) { m_stageForwardButton->setVisible(false); }

        if (m_settingsHeaderLabel) { m_settingsHeaderLabel->setVisible(false); }
        if (m_settingsBar) { m_settingsBar->setVisible(showSettings); }
        if (m_themeSwatches) { m_themeSwatches->setVisible(showSettings); }
        if (m_settingsHintLabel) { m_settingsHintLabel->setVisible(showSettings); }
        if (m_themeCaptionLabel) { m_themeCaptionLabel->setVisible(showSettings); }
        if (m_themeValueLabel) { m_themeValueLabel->setVisible(showSettings); }
        if (m_themeGlowLabel) { m_themeGlowLabel->setVisible(showSettings); }
        if (m_themeSeasonalLabel) { m_themeSeasonalLabel->setVisible(showSettings); }
        if (m_modeIconContainer) { m_modeIconContainer->setVisible(showSettings); }
        if (m_importButton) { m_importButton->setVisible(showSettings); }
        if (m_exportButton) { m_exportButton->setVisible(showSettings); }
        if (m_tutorialButton) { m_tutorialButton->setVisible(showSettings); }
        if (m_updateButton) { m_updateButton->setVisible(showSettings); }
        if (m_creditsButton) { m_creditsButton->setVisible(showSettings); }
        if (m_configStatusLabel) { m_configStatusLabel->setVisible(showSettings); }
        for (int i = 0; i < SETTINGS_CELL_COUNT; ++i) {
            if (m_settingsNameLabels[i]) { m_settingsNameLabels[i]->setVisible(showSettings); }
            if (m_settingsValueLabels[i]) { m_settingsValueLabels[i]->setVisible(showSettings); }
            if (m_settingsIcons[i]) { m_settingsIcons[i]->setVisible(showSettings); }
        }
        for (int i = 0; i < 4; ++i) {
            if (m_settingsStepLabels[i]) { m_settingsStepLabels[i]->setVisible(showSettings && !m_settingsStepIcons[i]); }
            if (m_settingsStepIcons[i]) { m_settingsStepIcons[i]->setVisible(showSettings); }
        }
        for (int i = 0; i < 2; ++i) {
            if (m_settingsChevronIcons[i]) { m_settingsChevronIcons[i]->setVisible(showSettings); }
        }
        for (int i = 0; i < THEME_COUNT; ++i) {
            if (m_settingsThemeLabels[i]) { m_settingsThemeLabels[i]->setVisible(showSettings); }
        }
        if (m_modListLabel) { m_modListLabel->setVisible(showSettings); }
        if (m_modListValueLabel) { m_modListValueLabel->setVisible(showSettings); }
        if (m_shadowToggleLabel) { m_shadowToggleLabel->setVisible(showSettings && isMobileHost()); }
        if (m_shadowToggleValueLabel) { m_shadowToggleValueLabel->setVisible(showSettings && isMobileHost()); }
        if (m_shadowToggleIcon) { m_shadowToggleIcon->setVisible(showSettings && isMobileHost()); }

        if (m_terminalButton) { m_terminalButton->setVisible(isTerminalButtonShown()); }
    }

    void AfterflowOverlay::refresh() {
        if (!m_deck) {
            return;
        }

        ccColor3B live = state.isEnabled ? accentColor() : warningColor();

        if (m_stageIndexLabel) {
            m_stageIndexLabel->setString(uiText(fmt::format("{:02}/{:02}", state.stageIndex + 1, stageTotalCount())).c_str());
            m_stageIndexLabel->setColor(live);
        }
        if (m_stageNameLabel) {
            m_stageNameLabel->setString(uiText(stageTitleAt(state.stageIndex)).c_str());
            m_stageNameLabel->setColor(state.isEnabled ? onSurfaceStrong() : warningColor());
            m_stageNameLabel->setScale(1.15f * getUIFontScale());
            // a custom stage has its name field on the right of the title
            fitLabelToWidth(m_stageNameLabel, customStageFor(state.stageIndex) ? 350.f : 480.f);
            if (m_stageSlashLabel) {
                float const heroWidth = m_stageNameLabel->getContentSize().width * m_stageNameLabel->getScale();
                m_stageSlashLabel->setPosition(CCPoint(CONTENT_X + heroWidth + 6.f, STAGE_NAME_Y));
            }
            if (state.stageIndex != m_lastStageShown) {
                m_lastStageShown = state.stageIndex;
            }
        }
        if (m_stageDescriptionLabel) {
            int allTicks = state.ticksAllModes;
            int waveTicks = state.ticksWaveMode;
            auto allUnit = tickUnit(allTicks);
            auto waveUnit = tickUnit(waveTicks);
            auto description = state.isEnabled
                ? trFormat(tr("{0} {1} all  /  {2} {3} wave"), allTicks, allUnit, waveTicks, waveUnit)
                : tr("raw input / stage disabled");
            m_stageDescriptionLabel->setString(uiText(description).c_str());
            m_stageDescriptionLabel->setColor(state.isEnabled ? softTextColor() : warningColor());
            // reset to the built scale first (fit only ever shrinks), then fit the sub-line budget
            m_stageDescriptionLabel->setScale(0.74f * getUIFontScale());
            fitLabelToWidth(m_stageDescriptionLabel, 380.f);
        }

        if (m_statusLabel) {
            m_statusLabel->setString(uiText(tr(state.isEnabled ? "buffer on" : "buffer off")).c_str());
            m_statusLabel->setColor(state.isEnabled ? (lightSurface() ? softTextColor() : secondaryColor()) : warningColor());

            float labelWidth = m_statusLabel->getContentSize().width * m_statusLabel->getScale();
            // a plain status dot at the left end, then the label: 8pt inset, 6pt dot, 6pt gap,
            // label, 14pt inset on the right
            float const pillWidth = labelWidth + 34.f;
            float const pillX = DISMISS_X - 16.f - pillWidth;
            float const centerY = HEADER_Y;
            float const pillMidY = centerY - STATUS_HEIGHT * 0.5f;
            m_statusLabel->setPosition(CCPoint(pillX + 22.f, centerY));

            if (m_statusBeacon) {
                glass::clear(m_statusBeacon);
                drawCurvedRect(
                    m_statusBeacon,
                    CCRect(pillX, pillMidY, pillWidth, STATUS_HEIGHT),
                    STATUS_HEIGHT * 0.5f,
                    panelTint(8),
                    panelTint(20),
                    1.f
                );
                float const dotX = pillX + 13.f;
                m_statusBeacon->drawCircle(CCPoint(dotX, centerY), 6.f, color4(live, 34), 0.f, color4(0, 0, 0, 0), 18);
                m_statusBeacon->drawCircle(CCPoint(dotX, centerY), 3.4f, color4(live, 255), 0.f, color4(0, 0, 0, 0), 16);
            }
        }

        if (m_stageTrack) {
            glass::clear(m_stageTrack);
            bool selectedAvailable = stageEnabledAt(state.stageIndex);
            ccColor3B selectedTint = selectedAvailable ? accentColor() : warningColor();
            // rounded stage chips: each stage is its own soft pill so glass and frosted styles
            // get the real shader texture instead of the old flat parallelogram blocks
            bool const glassFamily = getUIGlass();
            int const stageCount = stageTotalCount();
            CCRect const selectedRect = stageSlotRect(state.stageIndex);
            if (m_stageSelSlot < 0 || m_stageSelCount != stageCount || m_stageSelW <= 0.f) {
                m_stageSelCount = stageCount;
                m_stageSelX = selectedRect.origin.x;
                m_stageSelW = selectedRect.size.width;
            }
            m_stageSelSlot = state.stageIndex;
            m_stageSelTargetX = selectedRect.origin.x;
            m_stageSelTargetW = selectedRect.size.width;
            if (!m_isOpen || m_activeTab != 1) {
                m_stageSelX = m_stageSelTargetX;
                m_stageSelW = m_stageSelTargetW;
            }
            for (int index = 0; index < stageCount; ++index) {
                auto slot = stageSlotRect(index);
                CCRect const rect(slot.origin.x + 0.5f, slot.origin.y + 0.5f, slot.size.width - 1.f, slot.size.height - 1.f);
                bool const isAvailable = stageEnabledAt(index);
                ccColor4F fill;
                ccColor4F border;
                if (!isAvailable) {
                    fill = panelTint(glassFamily ? 16 : 10);
                    border = color4(warningColor(), glassFamily ? 130 : 100);
                }
                else if (glassFamily) {
                    fill = color4(accentColor(), 40);
                    border = panelTint(58);
                }
                else {
                    fill = panelTint(14);
                    border = panelTint(38);
                }
                drawCurvedRect(m_stageTrack, rect, 12.f, fill, border, 1.f);
            }
            // the selected chip highlight glides between stage pills instead of teleporting
            CCRect const selPill(
                m_stageSelX + 0.5f,
                selectedRect.origin.y + 0.5f,
                std::max(4.f, m_stageSelW - 1.f),
                selectedRect.size.height - 1.f
            );
            drawCurvedRect(m_stageTrack, selPill, 12.f, color4(selectedTint, 235), color4(selectedTint, 255), 1.f);

            for (int index = 0; index < stageTotalCount(); ++index) {
                auto* nameLabel = m_stageNameLabels[index];
                if (!nameLabel) {
                    continue;
                }
                if (customStageFor(index)) {
                    // a rename shows up while it is being typed
                    nameLabel->setString(uiText(stageChipText(index)).c_str());
                    nameLabel->setScale(0.58f * getUIFontScale());
                    fitLabelToWidth(nameLabel, stageCellRect(index).size.width - 14.f);
                }
                bool isSelected = index == state.stageIndex;
                bool isAvailable = stageEnabledAt(index);
                nameLabel->setColor(isSelected ? (isAvailable ? onAccentColor() : secondaryColor()) : (isAvailable ? softTextColor() : warningColor()));
                nameLabel->setOpacity(isSelected ? 255 : 205);
            }

            auto* customStage = customStageFor(state.stageIndex);
            bool const isCustomSelected = customStage != nullptr;
            bool const showStageTab = m_activeTab == 1;

            int shownAll = state.isEnabled ? state.ticksAllModes : 0;
            int shownWave = state.isEnabled ? state.ticksWaveMode : 0;
            int barMax = isCustomSelected ? CUSTOM_TICKS_MAX : std::max({ 40, shownAll, shownWave });

            float const barHeight = 8.f;
            m_barTarget[0] = static_cast<float>(shownAll);
            m_barTarget[1] = static_cast<float>(shownWave);
            // the bar always shows the exact value: easing it toward the target left the
            // thumb visibly away from the number after stage switches and edits alike
            for (int barIndex = 0; barIndex < 2; ++barIndex) {
                m_barShown[barIndex] = m_barTarget[barIndex];
            }
            auto drawBar = [&](int barIndex, float y, ccColor3B tint) {
                float const ticks = m_barShown[barIndex];
                drawCurvedRect(
                    m_stageTrack,
                    CCRect(STAGE_BAR_X, y - barHeight * 0.5f, STAGE_BAR_WIDTH, barHeight),
                    4.f,
                    color4(0, 0, 0, 70),
                    panelTint(26),
                    1.f
                );
                if (ticks > 0.5f) {
                    float ratio = std::clamp(ticks / static_cast<float>(barMax), 0.03f, 1.f);
                    if (isCustomSelected) {
                        ratio = std::clamp(
                            (ticks - static_cast<float>(CUSTOM_TICKS_MIN)) / static_cast<float>(CUSTOM_TICKS_MAX - CUSTOM_TICKS_MIN),
                            0.f, 1.f
                        );
                    }
                    float fillWidth = std::max(8.f, STAGE_BAR_WIDTH * ratio);
                    // flat, not glass: translucent slider pieces went through the glass batch
                    // and rendered as a displaced block trailing the knob
                    drawCurvedRectFlat(
                        m_stageTrack,
                        CCRect(STAGE_BAR_X - 1.5f, y - barHeight * 0.5f - 2.5f, fillWidth + 3.f, barHeight + 5.f),
                        5.5f,
                        color4(tint, 38),
                        color4(0, 0, 0, 0),
                        0.f
                    );
                    drawCurvedRect(
                        m_stageTrack,
                        CCRect(STAGE_BAR_X, y - barHeight * 0.5f, fillWidth, barHeight),
                        4.f,
                        color4(tint, 255),
                        color4(tint, 255),
                        1.f
                    );
                    if (fillWidth > 10.f) {
                        drawCurvedRectFlat(
                            m_stageTrack,
                            CCRect(STAGE_BAR_X + 3.f, y - 1.25f, fillWidth - 6.f, 2.5f),
                            1.5f,
                            color4(255, 255, 255, 120),
                            color4(0, 0, 0, 0),
                            0.f
                        );
                    }
                    if (isCustomSelected) {
                        float const knobX = std::clamp(
                            STAGE_BAR_X + STAGE_BAR_WIDTH * ratio,
                            STAGE_BAR_X + 7.f,
                            STAGE_BAR_X + STAGE_BAR_WIDTH - 7.f
                        );
                        drawCurvedRect(
                            m_stageTrack,
                            CCRect(knobX - 4.5f, y - 12.f, 9.f, 24.f),
                            4.5f,
                            color4(235, 255, 250, 255),
                            color4(tint, 255),
                            1.2f
                        );
                    }
                    else {
                        // end-cap knob so a short fill reads as a value, not a floating pill
                        float const knobX = STAGE_BAR_X + fillWidth;
                        m_stageTrack->drawCircle(CCPoint(knobX, y), 7.f, color4(tint, 36), 0.f, color4(0, 0, 0, 0), 18);
                        m_stageTrack->drawCircle(CCPoint(knobX, y), 4.f, color4(tint, 255), 1.f, color4(235, 255, 250, 255), 16);
                    }
                }
            };
            drawBar(0, STAGE_BAR_ALL_Y, live);
            drawBar(1, STAGE_BAR_WAVE_Y, live);

            for (int row = 0; row < 2; ++row) {
                drawCurvedRect(
                    m_stageTrack,
                    tickValueRect(row),
                    10.f,
                    panelTint(10),
                    panelTint(28),
                    1.f
                );
                if (m_tickValueLabels[row]) {
                    int ticks = row == 0 ? shownAll : shownWave;
                    m_tickValueLabels[row]->setScale(0.62f * getUIFontScale());
                    m_tickValueLabels[row]->setString(uiText(state.isEnabled ? fmt::format("{}t", ticks).c_str() : "off").c_str());
                    m_tickValueLabels[row]->setColor(state.isEnabled ? onSurfaceStrong() : warningColor());
                    fitLabelToWidth(m_tickValueLabels[row], TICK_VALUE_W - 10.f);
                    m_tickValueLabels[row]->setVisible(showStageTab && !isCustomSelected);
                }
                if (auto* tickInput = m_tickInputs[row]) {
                    bool inputShown = showStageTab && isCustomSelected;
                    tickInput->setVisible(inputShown);
                    if (inputShown && row != m_editingRow) {
                        auto wanted = fmt::format("{}", row == 0 ? customStage->ticksAll : customStage->ticksWave);
                        if (tickInput->getString() != wanted) {
                            m_suppressTickInput = true;
                            tickInput->setString(wanted);
                            m_suppressTickInput = false;
                        }
                    }
                    if (!inputShown && m_editingRow == row) {
                        endTickEdit();
                    }
                }
            }

            if (m_renameInput) {
                bool const renameShown = showStageTab && isCustomSelected;
                m_renameInput->setVisible(renameShown);
                if (m_editingRow == RENAME_ROW && (!renameShown || !g_textInputFocused)) {
                    endTickEdit();
                }
                // while it is being typed the field is left alone, or a trailing space
                // would be taken away before the next word
                if (renameShown && m_editingRow != RENAME_ROW && m_renameInput->getString() != customStage->name) {
                    m_suppressTickInput = true;
                    m_renameInput->setString(customStage->name);
                    m_suppressTickInput = false;
                }
            }

            for (int row = 0; row < 2; ++row) {
                int ticks = isCustomSelected ? (row == 0 ? customStage->ticksAll : customStage->ticksWave) : 0;
                for (int which = 0; which < 4; ++which) {
                    auto* glyph = m_tickBtnLabels[row * 4 + which];
                    if (glyph) {
                        glyph->setVisible(showStageTab && isCustomSelected);
                    }
                    if (!isCustomSelected) {
                        continue;
                    }
                    bool atLimit = (which < 2) ? ticks <= CUSTOM_TICKS_MIN : ticks >= CUSTOM_TICKS_MAX;
                    drawCurvedRect(
                        m_stageTrack,
                        tickButtonRect(row, which),
                        12.f,
                        color4(accentColor(), atLimit ? 8 : 38),
                        color4(accentColor(), atLimit ? 45 : 120),
                        1.f
                    );
                    if (glyph) {
                        glyph->setOpacity(atLimit ? 90 : 255);
                    }
                }
            }

            bool canAddCustom = stageTotalCount() - STAGE_TABLE_SIZE < CUSTOM_STAGE_LIMIT;
            drawCurvedRect(
                m_stageTrack,
                customAddRect(),
                12.f,
                color4(accentColor(), canAddCustom ? 38 : 8),
                color4(accentColor(), canAddCustom ? 120 : 45),
                1.f
            );
            if (m_customAddLabel) {
                m_customAddLabel->setOpacity(canAddCustom ? 255 : 90);
                m_customAddLabel->setVisible(showStageTab);
                if (m_customAddIcon) {
                    m_customAddIcon->setOpacity(canAddCustom ? 255 : 90);
                    float const labelWidth = m_customAddLabel->getContentSize().width * m_customAddLabel->getScale();
                    m_customAddIcon->setPosition(CCPoint(m_customAddLabel->getPositionX() - labelWidth * 0.5f - 23.f, customAddRect().getMidY()));
                    m_customAddIcon->setVisible(showStageTab);
                }
            }
            if (isCustomSelected) {
                drawCurvedRect(
                    m_stageTrack,
                    customRemoveRect(),
                    12.f,
                    color4(warningColor(), 32),
                    color4(warningColor(), 115),
                    1.f
                );
            }
            if (m_customRemoveLabel) {
                m_customRemoveLabel->setVisible(showStageTab && isCustomSelected);
                if (m_customRemoveIcon) {
                    float const labelWidth = m_customRemoveLabel->getContentSize().width * m_customRemoveLabel->getScale();
                    m_customRemoveIcon->setPosition(CCPoint(m_customRemoveLabel->getPositionX() - labelWidth * 0.5f - 23.f, customRemoveRect().getMidY()));
                    m_customRemoveIcon->setVisible(showStageTab && isCustomSelected);
                }
            }
            bool const showKeyHints = showStageTab && (!isMobileHost() || desktopControlsActive());
            if (showKeyHints) {
                drawCurvedRect(
                    m_stageTrack,
                    stageKeyRect(),
                    10.f,
                    color4(accentColor(), g_stageKeyCapture ? 52 : 22),
                    color4(accentColor(), g_stageKeyCapture ? 190 : 100),
                    1.f
                );
            }
            if (m_stageKeyLabel) {
                m_stageKeyLabel->setVisible(showKeyHints);
                m_stageKeyLabel->setScale(0.58f * getUIFontScale());
                auto const keyText = stageKeyText(state.stageIndex);
                m_stageKeyLabel->setString(uiText(trFormat(tr("key {0}"), keyText)).c_str());
                fitLabelToWidth(m_stageKeyLabel, stageKeyRect().size.width - 40.f);
                if (m_stageKeyIcon) {
                    float const labelWidth = m_stageKeyLabel->getContentSize().width * m_stageKeyLabel->getScale();
                    m_stageKeyIcon->setPosition(CCPoint(m_stageKeyLabel->getPositionX() - labelWidth * 0.5f - 23.f, stageKeyRect().getMidY()));
                    m_stageKeyIcon->setVisible(showKeyHints);
                }
            }

            if (m_stageTimingLabels[2]) {
                m_stageTimingLabels[2]->setColor(faintTextColor());
                if (g_stageKeyCapture) {
                    m_stageTimingLabels[2]->setColor(accentColor());
                    auto const waiting = tr("waiting for key press...  esc cancels, backspace clears");
                    m_stageTimingLabels[2]->setString(uiText(waiting).c_str());
                }
                else if (!state.isEnabled) {
                    m_stageTimingLabels[2]->setString(uiText(tr("raw input, nothing is buffered")).c_str());
                }
                else if (isCustomSelected) {
                    int const limit = CUSTOM_TICKS_MAX;
                    m_stageTimingLabels[2]->setString(uiText(trFormat(tr("tune each delay with -5 / -1 / +1 / +5, up to {0} ticks"), limit)).c_str());
                }
                else if (canAddCustom) {
                    auto const editable = tr("tap + custom to make an editable copy of this stage");
                    m_stageTimingLabels[2]->setString(uiText(editable).c_str());
                }
                else {
                    auto const limitReached = tr("custom stage limit reached");
                    m_stageTimingLabels[2]->setString(uiText(limitReached).c_str());
                }
                m_stageTimingLabels[2]->setScale(0.60f * getUIFontScale());
                fitLabelToWidth(m_stageTimingLabels[2], 330.f);
            }
        }

        if (m_stageTimingLabels[0]) {
            m_stageTimingLabels[0]->setColor(state.isEnabled ? softTextColor() : warningColor());
        }
        if (m_stageTimingLabels[1]) {
            m_stageTimingLabels[1]->setColor(state.isEnabled ? softTextColor() : warningColor());
        }

        RecentLogSnapshot const logSnapshot = recentLogSnapshot();
        auto const& logs = logSnapshot.lines;
        uint64_t const logVersion = logSnapshot.version;
        bool const logVersionChanged = logVersion != m_logLastVersion;
        if (logVersionChanged) {
            m_logFlashT = 0.45f;
            m_logLastVersion = logVersion;
        }
        int const logTotal = static_cast<int>(logs.size());
        ccColor3B const latestLogColor = lightSurface() ? accentColor() : secondaryColor();
        float const uiFont = getUIFontScale();

        float const paneStep = LOG_PANE_LINE_STEP * uiFont;
        int const paneRows = std::clamp(
            static_cast<int>(std::floor((348.f - LOG_PANE_BOTTOM_Y) / paneStep)) + 1,
            3,
            LOG_PANE_ROW_COUNT
        );
        float const paneFirstY = LOG_PANE_BOTTOM_Y + static_cast<float>(paneRows - 1) * paneStep;
        bool const paneVisible = m_activeTab == 0;
        if (paneVisible && !logs.empty() && m_activityLines[0]) {
            bool const cacheStale = !m_paneLogCacheValid
                || m_paneLogCacheVersion != logVersion
                || m_paneLogCacheFont != uiFont;
            int const oldTotal = m_paneLogCacheValid ? m_paneLogLayoutCache.totalLines : -1;
            bool const hadOlderLogVersion = m_paneLogCacheValid && m_paneLogCacheVersion != logVersion;
            bool rebuilt = false;
            if (cacheStale) {
                m_paneLogLayoutCache = buildFullLogLayout(
                    m_activityLines[0],
                    logs,
                    LOG_PANE_TEXT_WIDTH,
                    LOG_PANE_TEXT_SCALE * uiFont,
                    true
                );
                m_paneLogCacheValid = true;
                m_paneLogCacheVersion = logVersion;
                m_paneLogCacheFont = uiFont;
                rebuilt = true;
            }
            // while scrolled back, new lines push the view instead of sliding the history
            if (rebuilt && oldTotal >= 0 && hadOlderLogVersion && m_logScroll > 0.f) {
                int const added = std::max(0, m_paneLogLayoutCache.totalLines - oldTotal);
                m_logScroll += static_cast<float>(added);
            }
        }
        int paneScroll = 0;
        int paneTotalLines = 0;
        if (paneVisible && !logs.empty() && m_activityLines[0] && m_paneLogCacheValid) {
            paneTotalLines = m_paneLogLayoutCache.totalLines;
            int const paneMax = std::max(0, paneTotalLines - paneRows);
            m_logScroll = std::clamp(m_logScroll, 0.f, static_cast<float>(paneMax));
            paneScroll = static_cast<int>(std::lround(m_logScroll));
            m_logLatestLines = m_paneLogLayoutCache.latestLines;
        }
        else {
            if (logs.empty()) {
                m_logScroll = 0.f;
            }
            m_logLatestLines = 0;
        }

        if (m_activityCountLabel) {
            m_activityCountLabel->setScale(0.62f * uiFont);
            auto entryWord = eventUnit(logTotal);
            std::string countText = fmt::format("/ {} {}", logs.size(), entryWord);
            if (paneScroll > 0) {
                countText += trFormat(tr(" - back {0}"), paneScroll);
            }
            m_activityCountLabel->setString(uiText(countText).c_str());
            float natural = m_activityCountLabel->getContentSize().width * m_activityCountLabel->getScale();
            float right = m_activityCountLabel->getPositionX() + natural;
            float const limit = LOG_EXPAND_X - 12.f;
            if (right > limit && natural > 0.f) {
                float available = limit - m_activityCountLabel->getPositionX();
                if (available > 8.f) {
                    m_activityCountLabel->setScale(m_activityCountLabel->getScale() * available / natural);
                }
            }
        }

        m_logTotalCached = paneTotalLines;
        m_logPaneScrollCached = paneScroll;
        m_logPaneRowsCached = paneRows;
        m_logPaneStepCached = paneStep;
        if (m_logHighlight) {
            drawLogPaneDecor();
        }

        if (!logs.empty()) {
            if (m_activityLines[0] && m_paneLogCacheValid && paneVisible) {
                int const start = std::max(0, paneTotalLines - paneRows - paneScroll);
                int const count = std::min(paneRows, std::max(0, paneTotalLines - start));
                renderLogLabels(
                    m_activityLines,
                    paneRows,
                    m_paneLogLayoutCache,
                    start,
                    count,
                    paneFirstY,
                    paneStep,
                    latestLogColor
                );
                for (int row = paneRows; row < LOG_PANE_ROW_COUNT; ++row) {
                    if (m_activityLines[row]) {
                        m_activityLines[row]->setString(uiText("").c_str());
                    }
                }
            }
        }
        else {
            renderEmptyLogLabels(
                m_activityLines,
                paneRows,
                m_activityLines[0],
                tr("no activity yet / inputs will appear here"),
                LOG_PANE_TEXT_WIDTH,
                LOG_PANE_TEXT_SCALE * uiFont,
                paneFirstY,
                paneStep
            );
            for (int row = paneRows; row < LOG_PANE_ROW_COUNT; ++row) {
                if (m_activityLines[row]) {
                    m_activityLines[row]->setString(uiText("").c_str());
                }
            }
        }

        if (m_logLayer) {
            float const viewStep = LOG_VIEW_ROW_STEP * uiFont;
            int const viewRows = std::clamp(
                static_cast<int>(std::floor((LOG_VIEW_CARD_HEIGHT - 74.f - 40.f) / viewStep)) + 1,
                6,
                LOG_VIEW_ROW_COUNT
            );
            if (!logs.empty() && m_logViewLines[0]) {
                bool const cacheStale = !m_viewLogCacheValid
                    || m_viewLogCacheVersion != logVersion
                    || m_viewLogCacheFont != uiFont;
                int const oldTotal = m_viewLogCacheValid ? m_viewLogLayoutCache.totalLines : -1;
                bool const hadOlderLogVersion = m_viewLogCacheValid && m_viewLogCacheVersion != logVersion;
                bool rebuilt = false;
                if (cacheStale) {
                    m_viewLogLayoutCache = buildFullLogLayout(
                        m_logViewLines[0],
                        logs,
                        LOG_VIEW_CARD_WIDTH - 70.f,
                        LOG_VIEW_LINE_SCALE * uiFont,
                        true
                    );
                    m_viewLogCacheValid = true;
                    m_viewLogCacheVersion = logVersion;
                    m_viewLogCacheFont = uiFont;
                    rebuilt = true;
                }
                if (rebuilt && oldTotal >= 0 && hadOlderLogVersion && m_logViewScroll > 0.f) {
                    int const added = std::max(0, m_viewLogLayoutCache.totalLines - oldTotal);
                    m_logViewScroll += static_cast<float>(added);
                }
            }
            int viewScroll = 0;
            int viewTotalLines = 0;
            if (!logs.empty() && m_logViewLines[0] && m_viewLogCacheValid) {
                viewTotalLines = m_viewLogLayoutCache.totalLines;
                int const viewMax = std::max(0, viewTotalLines - viewRows);
                m_logViewScroll = std::clamp(m_logViewScroll, 0.f, static_cast<float>(viewMax));
                viewScroll = static_cast<int>(std::lround(m_logViewScroll));
                int const start = std::max(0, viewTotalLines - viewRows - viewScroll);
                int const count = std::min(viewRows, std::max(0, viewTotalLines - start));
                renderLogLabels(
                    m_logViewLines,
                    viewRows,
                    m_viewLogLayoutCache,
                    start,
                    count,
                    LOG_VIEW_CARD_HEIGHT - 74.f,
                    viewStep,
                    latestLogColor
                );
                for (int row = viewRows; row < LOG_VIEW_ROW_COUNT; ++row) {
                    if (m_logViewLines[row]) {
                        m_logViewLines[row]->setString(uiText("").c_str());
                    }
                }
            }
            else {
                m_logViewScroll = 0.f;
                renderEmptyLogLabels(
                    m_logViewLines,
                    viewRows,
                    m_logViewLines[0],
                    tr("no activity yet / inputs will appear here"),
                    LOG_VIEW_CARD_WIDTH - 70.f,
                    LOG_VIEW_LINE_SCALE * uiFont,
                    LOG_VIEW_CARD_HEIGHT - 74.f,
                    viewStep
                );
                for (int row = viewRows; row < LOG_VIEW_ROW_COUNT; ++row) {
                    if (m_logViewLines[row]) {
                        m_logViewLines[row]->setString(uiText("").c_str());
                    }
                }
            }
            if (m_logViewCountLabel) {
                auto entryWord = eventUnit(logTotal);
                std::string countText = fmt::format("{} {}", logs.size(), entryWord);
                if (viewScroll > 0) {
                    countText += trFormat(tr(" - back {0}"), viewScroll);
                }
                m_logViewCountLabel->setScale(0.52f * uiFont);
                m_logViewCountLabel->setString(uiText(countText).c_str());
                float natural = m_logViewCountLabel->getContentSize().width * m_logViewCountLabel->getScale();
                if (natural > 220.f) {
                    m_logViewCountLabel->setScale(m_logViewCountLabel->getScale() * 220.f / natural);
                }
            }
            if (m_logViewBar) {
                glass::clear(m_logViewBar);
                drawLogScrollbar(
                    m_logViewBar,
                    CCRect(LOG_VIEW_CARD_WIDTH - 20.f, 20.f, 3.f, LOG_VIEW_CARD_HEIGHT - 100.f),
                    viewTotalLines,
                    viewRows,
                    m_logViewScroll
                );
            }
        }

        UiStyle const panelStyle = uiStyle();
        if (m_settingsValueLabels[0]) {
            m_settingsValueLabels[0]->setString(uiText(fmt::format("{}%", std::lround(getUIPanelScale() * 100.f))).c_str());
            m_settingsValueLabels[0]->setColor(onSurfaceStrong());
        }
        if (m_settingsValueLabels[1]) {
            m_settingsValueLabels[1]->setString(uiText(fmt::format("{}%", std::lround(std::clamp(
                static_cast<float>(Mod::get()->getSettingValue<double>("ui-font-scale")), FONT_SCALE_MIN, FONT_SCALE_MAX) * 100.f))).c_str());
            m_settingsValueLabels[1]->setColor(onSurfaceStrong());
        }
        if (m_settingsValueLabels[2]) {
            m_settingsValueLabels[2]->setString(uiText(tr(uiStyleName(panelStyle))).c_str());
            m_settingsValueLabels[2]->setColor(panelStyle == UiStyle::Classic ? faintTextColor() : accentColor());
        }
        if (m_settingsValueLabels[3]) {
            m_settingsValueLabels[3]->setString(uiText(tr(uiLanguageName(uiLanguage()))).c_str());
            m_settingsValueLabels[3]->setColor(accentColor());
        }
        if (m_modListValueLabel) {
            bool const isHidden = isHiddenFromModList();
            m_modListValueLabel->setString(uiText(tr(isHidden ? "hidden" : "shown")).c_str());
            m_modListValueLabel->setColor(isHidden ? accentColor() : faintTextColor());
        }
        if (m_shadowToggleLabel) {
            bool const shadowOn = mobileShadowToggleEnabled();
            m_shadowToggleLabel->setVisible(isMobileHost() && m_activeTab == 2);
            m_shadowToggleLabel->setString(uiText(tr("shadow toggle")).c_str());
            m_shadowToggleLabel->setColor(softTextColor());
            if (m_shadowToggleIcon) {
                m_shadowToggleIcon->setVisible(isMobileHost() && m_activeTab == 2);
                m_shadowToggleIcon->setColor(shadowOn ? accentColor() : softTextColor());
            }
            if (m_shadowToggleValueLabel) {
                m_shadowToggleValueLabel->setVisible(isMobileHost() && m_activeTab == 2);
                m_shadowToggleValueLabel->setString(uiText(tr(shadowOn ? "on" : "off")).c_str());
                m_shadowToggleValueLabel->setColor(shadowOn ? accentColor() : faintTextColor());
            }
        }
        for (int cell = 0; cell < SETTINGS_CELL_COUNT; ++cell) {
            if (auto* icon = m_settingsIcons[cell]) {
                ccColor3B tint = softTextColor();
                if (cell == 2) {
                    tint = panelStyle == UiStyle::Classic ? softTextColor() : accentColor();
                }
                else if (cell == 3) {
                    tint = accentColor();
                }
                icon->setColor(tint);
            }
        }
        if (m_themeValueLabel) {
            int const themeIndex = activeThemeIndex();
            char const* themeName = themeIndex >= 0 ? THEMES[themeIndex].name : "";
            m_themeValueLabel->setString(uiText(tr(themeName)).c_str());
            m_themeValueLabel->setColor(themeName[0] ? accentColor() : faintTextColor());
        }

        int activeMask = 0;
        for (int index = 0; index < MODE_TICK_COUNT; ++index) {
            if (modeTicksAt(index) > 0) {
                activeMask |= (1 << index);
            }
        }
        if (activeMask != m_modeActiveMask && m_modeTicksBar) {
            m_modeActiveMask = activeMask;
            glass::clear(m_modeTicksBar);
            for (int index = 0; index < MODE_TICK_COUNT; ++index) {
                auto tile = modeTickCellRect(index);
                bool const active = (activeMask & (1 << index)) != 0;
                drawGlossyThemeCard(m_modeTicksBar, tile, active, false);
                for (int which = 0; which < 4; ++which) {
                    drawCurvedRect(
                        m_modeTicksBar,
                        modeTickStepRect(index, which),
                        10.f,
                        color4(accentColor(), 34),
                        color4(accentColor(), 130),
                        1.f
                    );
                }
            }
            drawCurvedRect(m_modeTicksBar, modeTicksAutoRect(), 12.f, panelTint(10), panelTint(28), 1.f);
        }

        int const modeNow = activeModeIndex();
        for (int index = 0; index < MODE_TICK_COUNT; ++index) {
            int const ticks = effectiveModeTicks(index);
            int const overrideTicks = modeTicksAt(index);
            if (m_modeTickValueLabels[index]) {
                m_modeTickValueLabels[index]->setString(uiText(fmt::format("{}t", ticks).c_str()).c_str());
                m_modeTickValueLabels[index]->setColor(overrideTicks > 0 && index != 4 ? onSurfaceStrong() : softTextColor());
            }
            if (auto* icon = m_modeTickIcons[index]) {
                bool const isActive = index == modeNow;
                float const baseScale = modeTickIconRect(index).size.width / 30.f;
                icon->setOpacity(isActive ? 255 : 208);
                icon->setScale(baseScale * (isActive ? 1.14f : 1.f));
            }
        }

        {
            int enabledMask = 0;
            int offsetMask = 0;
            for (int index = 0; index < ORB_CONFIG_COUNT; ++index) {
                if (orbEnabledAt(index)) {
                    enabledMask |= (1 << index);
                }
                if (orbWindowOffsetAt(index) != 0) {
                    offsetMask |= (1 << index);
                }
            }
            int const orbKey = enabledMask | (offsetMask << ORB_CONFIG_COUNT);
            if (orbKey != m_orbUiMask && m_orbBar) {
                m_orbUiMask = orbKey;
                glass::clear(m_orbBar);
                for (int index = 0; index < ORB_CONFIG_COUNT; ++index) {
                    auto tile = orbTileCellRect(index);
                    bool const enabled = (enabledMask & (1 << index)) != 0;
                    bool const offset = (offsetMask & (1 << index)) != 0;
                    drawGlossyThemeCard(m_orbBar, tile, enabled && offset, !enabled);
                    for (int which = 0; which < 4; ++which) {
                        drawCurvedRect(
                            m_orbBar,
                            orbTileStepRect(index, which),
                            10.f,
                            color4(accentColor(), enabled ? 34 : 12),
                            color4(accentColor(), enabled ? 130 : 48),
                            1.f
                        );
                    }
                }
                drawCurvedRect(m_orbBar, orbTilesAutoRect(), 12.f, panelTint(10), panelTint(28), 1.f);
            }
            for (int index = 0; index < ORB_CONFIG_COUNT; ++index) {
                int const offset = orbWindowOffsetAt(index);
                bool const enabled = orbEnabledAt(index);
                if (m_orbValueLabels[index]) {
                    // show the window actually used for this orb kind: the global orb
                    // window plus this tile's offset, not the offset alone
                    int const effectiveWindow = std::clamp(state.orbWindowTicks + offset, 1, 64);
                    m_orbValueLabels[index]->setString(uiText(fmt::format("{}t", effectiveWindow).c_str()).c_str());
                    m_orbValueLabels[index]->setColor(!enabled ? faintTextColor() : offset != 0 ? onSurfaceStrong() : softTextColor());
                }
                if (auto* icon = m_orbIcons[index]) {
                    icon->setOpacity(enabled ? 255 : 70);
                }
                if (m_orbNameLabels[index]) {
                    m_orbNameLabels[index]->setColor(enabled ? softTextColor() : faintTextColor());
                }
            }
        }

        int activeMode = -1;
        if (auto* manager = GameManager::get()) {
            if (auto* playLayer = manager->m_playLayer) {
                if (auto* player = playLayer->m_player1) {
                    if (player->m_isShip) { activeMode = 1; }
                    else if (player->m_isBall) { activeMode = 2; }
                    else if (player->m_isBird) { activeMode = 3; }
                    else if (player->m_isDart) { activeMode = 4; }
                    else if (player->m_isRobot) { activeMode = 5; }
                    else if (player->m_isSpider) { activeMode = 6; }
                    else if (player->m_isSwing) { activeMode = 7; }
                    else { activeMode = 0; }
                }
            }
        }
        for (int index = 0; index < static_cast<int>(m_modeIcons.size()); ++index) {
            auto* icon = m_modeIcons[index];
            if (!icon) {
                continue;
            }
            bool isActive = index < static_cast<int>(m_modeSlots.size()) && m_modeSlots[index] == activeMode;
            float baseScale = MODE_ICON_SIZE / 40.f;
            float targetScale = (activeMode < 0) ? baseScale : (isActive ? baseScale : baseScale * 0.8f);
            int targetOpacity = (activeMode < 0) ? 150 : (isActive ? 255 : 100);
            icon->setScale(targetScale);
            icon->setOpacity(targetOpacity);
        }

        updateHints();
    }

    void AfterflowOverlay::updateHints() {
        if (m_stageHintKeyLabel) { m_stageHintKeyLabel->setVisible(false); }
        if (m_stageHintLabel) { m_stageHintLabel->setVisible(false); }
        if (m_panelHintKeyLabel) { m_panelHintKeyLabel->setVisible(false); }
        if (m_panelHintLabel) { m_panelHintLabel->setVisible(false); }
    }
    void AfterflowOverlay::tickRefresh(float) {
        if (m_isOpen) {
            refresh();
        }
    }

    void AfterflowOverlay::openPanel() {
        if (m_isOpen || !isRunning()) {
            return;
        }
        m_isOpen = true;
        ++m_resumeGeneration;
        restorePressed();
        m_pressedTarget = HitTarget::None;
        m_pressedStageSlot = -1;
        m_panelTouch = nullptr;
        m_pressedNode = nullptr;
        m_draggingSlider = false;
        m_sliderRow = -1;
        m_logScroll = 0.f;
        m_logViewScroll = 0.f;
        m_logLastVersion = recentLogVersion();
        m_tabDragSlot = -1;
        m_tabDragActive = false;
        m_tabIndCenterTarget = tabSlotCenterY(tabSlotOfId(m_activeTab));
        m_tabIndY = m_tabIndCenterTarget;
        m_tabGrab = 0.f;
        m_tabIndVel = 0.f;
        for (int index = 0; index < TAB_COUNT; ++index) { m_tabSlotMix[index] = -1.f; }
        if (m_tabBar) {
            layoutTabLabels();
            drawTabIndicator();
        }
        if (m_pageTitleLabel) {
            m_pageTitleLabel->stopAllActions();
            m_pageTitleLabel->setPosition(CCPoint(LOG_X + 16.f, SETTINGS_HEADER_Y));
            m_pageTitleLabel->setOpacity(255);
        }
        if (!isMobileHost() || desktopControlsActive()) {
            setTouchEnabled(true);
            setMouseEnabled(true);
        }
        if (m_launcher) {
            m_launcher->setVisible(false);
        }
        pauseForPanel();
        layout();
        // the first open of a launch has no backdrop yet and no shaders either, so it is asked for
        // and built on a tick; every open after that grabs it here and the panel is glass at once
        glass::captureBackdropWhenReady(this);
        refresh();
        schedule(schedule_selector(AfterflowOverlay::tickRefresh), 0.2f);
        schedule(schedule_selector(AfterflowOverlay::animTick));

        m_scrim->stopAllActions();
        m_scrim->setVisible(true);
        m_scrim->setOpacity(0);
        m_scrim->runAction(CCFadeTo::create(0.16f, 150));

        m_deck->stopAllActions();
        m_deck->setVisible(true);
        m_deck->setScale(m_deckScale * 0.85f);
        CCPoint const deckHome = m_deck->getPosition();
        m_deck->setPosition(CCPoint(deckHome.x, deckHome.y - 8.f));
        m_deck->runAction(CCSpawn::create(
            CCEaseBackOut::create(CCScaleTo::create(0.34f, m_deckScale)),
            CCEaseBackOut::create(CCMoveTo::create(0.34f, deckHome)),
            nullptr
        ));

        if (m_tutorialStep < 0 && !Mod::get()->getSavedValue<bool>(TUTORIAL_DONE_KEY, false)) {
            startTutorial();
        }
    }

    void AfterflowOverlay::closePanel() {
        if (m_closingPanel || !isRunning()) {
            return;
        }
        m_closingPanel = true;
        auto finishClose = [this] {
            m_closingPanel = false;
        };
        if (!m_isOpen) {
            finishClose();
            return;
        }
        restorePressed();
        glass::release();
        if (m_draggingSlider) {
            saveCustomStages();
        }
        m_pressedTarget = HitTarget::None;
        m_pressedStageSlot = -1;
        m_panelTouch = nullptr;
        m_draggingSlider = false;
        m_sliderRow = -1;
        m_logDragging = false;
        m_logDragMoved = false;
        m_logViewDragging = false;
        m_logViewDragMoved = false;
        m_tabDragSlot = -1;
        m_tabDragActive = false;
        m_tabIndVel = 0.f;
        closeCreditsLayer();
        closeLogLayer();
        endTickEdit();
        g_stageKeyCapture = false;
        if (!isMobileHost() || desktopControlsActive()) {
            setMouseEnabled(false);
        }
        m_isOpen = false;
        unschedule(schedule_selector(AfterflowOverlay::tickRefresh));
        unschedule(schedule_selector(AfterflowOverlay::animTick));
        // every close/reopen invalidates whichever close ticks were still in flight
        m_pauseRemovalScheduled = false;
        int const generation = ++m_resumeGeneration;

        if (m_deck) {
            m_deck->stopAllActions();
            m_deck->runAction(CCSequence::create(
                CCEaseIn::create(CCScaleTo::create(0.12f, m_deckScale * 0.96f), 1.5f),
                CallFuncExt::create([this, generation] {
                    if (generation != m_resumeGeneration) {
                        return;
                    }
                    if (!m_isOpen && m_deck) {
                        m_deck->setVisible(false);
                    }
                }),
                nullptr
            ));
        }

        if (m_scrim) {
            m_scrim->stopAllActions();
            m_scrim->runAction(CCSequence::create(
                CCFadeTo::create(0.12f, 0),
                CallFuncExt::create([this, generation] {
                    if (generation != m_resumeGeneration) {
                        return;
                    }
                    if (!m_isOpen && m_scrim) {
                        m_scrim->setVisible(false);
                    }
                }),
                nullptr
            ));
        }

        // let the close animation finish before the level goes live again; reopening
        // inside the window keeps the game paused and skips this deferred resume
        // (m_resumeDeferred tells pauseForPanel the pause is still ours, see there)
        m_resumeDeferred = true;
        runAction(CCSequence::create(
            CCDelayTime::create(0.12f),
            CallFuncExt::create([this, generation] {
                if (generation != m_resumeGeneration) {
                    return;
                }
                m_resumeDeferred = false;
                if (!m_isOpen) {
                    resumeFromPanel();
                }
            }),
            nullptr
        ));

        if (isMobileHost()) {
            refreshLauncher();
        }
        else {
            runAction(CCSequence::create(
                CCDelayTime::create(0.16f),
                CallFuncExt::create([this, generation] {
                    if (generation != m_resumeGeneration) {
                        return;
                    }
                    if (!m_isOpen && !isMobileHost()) {
                        setTouchEnabled(false);
                    }
                }),
                nullptr
            ));
        }
        finishClose();
    }

    void AfterflowOverlay::togglePanel() {
        if (g_stageKeyCapture) {
            cancelStageKeyCapture();
            return;
        }
        if (m_isOpen) {
            closePanel();
        }
        else {
            openPanel();
        }
    }

    void AfterflowOverlay::popupTick(float dt) {
        // a multi-second gap between ticks means the app was suspended in the
        // background; GL resources may not have survived it, so drop the glass
        // programs/backdrop and let them rebuild instead of stuttering on dead handles
        if (dt > 1.f) {
            glass::invalidateGlass();
            m_glassSurfacePainted = false;
            m_glassBackdropPainted = false;
            m_backdropRetryTimer = 0.f;
        }
        // a window resize used to leave the deck and launcher at the old geometry
        // until the panel was reopened; relayout as soon as the size actually moves
        auto currentWinSize = CCDirector::get()->getWinSize();
        if (currentWinSize.width != m_lastLayoutWinSize.width || currentWinSize.height != m_lastLayoutWinSize.height) {
            layout();
        }
        // the launcher's wanted-visibility is edge-triggered; re-assert it every
        // tick so a wrong state sampled at a transition moment self-heals
        if (isMobileHost()) {
            refreshLauncher();
        }
        auto* scene = CCScene::get();
        bool popupOpen = false;
        if (scene) {
            auto* children = scene->getChildren();
            for (unsigned int index = 0; children && index < children->count(); ++index) {
                auto* node = typeinfo_cast<CCNode*>(children->objectAtIndex(index));
                if (node && node != this && node->isVisible() && typeinfo_cast<FLAlertLayer*>(node)) {
                    popupOpen = true;
                    break;
                }
            }
        }
        if (popupOpen == m_popupHidden) {
            return;
        }
        m_popupHidden = popupOpen;
        setVisible(!popupOpen);
        // on desktop the open panel takes touches as well, and has to get them back afterwards
        setTouchEnabled(!popupOpen && (isMobileHost() || m_isOpen));
        if (desktopControlsActive()) {
            setMouseEnabled(!popupOpen && m_isOpen);
        }
    }

    void AfterflowOverlay::onEnter() {
        // a reused overlay must not keep stale panel/visibility state from the
        // scene it was born in; re-register as the live overlay or the build
        // guard cannot see us and a second overlay gets built into the scene
        g_afterflowOverlay = this;
        g_afterflowOverlayScene = CCScene::get();
        m_popupHidden = false;
        setVisible(true);
        if (desktopControlsActive()) {
            setMouseEnabled(m_isOpen);
        }
        CCLayer::onEnter();
        layout();
        refresh();
        unschedule(schedule_selector(AfterflowOverlay::popupTick));
        schedule(schedule_selector(AfterflowOverlay::popupTick), 0.15f);
        if (m_deck && !m_isOpen) {
            m_deck->setVisible(false);
        }
        if (m_scrim && !m_isOpen) {
            m_scrim->setVisible(false);
        }
        refreshLauncher();
    }

    void AfterflowOverlay::onExit() {
        if (!isMobileHost() || desktopControlsActive()) {
            setMouseEnabled(false);
        }
        if (m_launcherForwardedPress) {
            releaseForwardedLauncherPress();
        }
        // the pending close timer must not fire on an overlay that is leaving the graph,
        // and a parked backdrop request must not keep pointing at this dying node
        ++m_resumeGeneration;
        m_closingPanel = false;
        m_pauseRemovalScheduled = false;
        m_rebuildQueued = false;
        if (g_afterflowOverlay == this) {
            g_afterflowOverlay = nullptr;
            g_afterflowOverlayScene = nullptr;
        }
        if (glass::g_backdropHidden == this) {
            glass::g_wantsBackdrop = false;
            glass::g_backdropHidden = nullptr;
        }
        g_stageKeyCapture = false;
        g_textInputFocused = false;
        m_isOpen = false;
        m_didPauseForPanel = false;
        m_resumeDeferred = false;
        m_launcherTouch = nullptr;
        m_isDraggingLauncher = false;
        m_pressedTarget = HitTarget::None;
        m_pressedNode = nullptr;
        if (m_deck) {
            m_deck->stopAllActions();
        }
        if (m_scrim) {
            m_scrim->stopAllActions();
        }
        stopAllActions();
        unschedule(schedule_selector(AfterflowOverlay::rebuildDeckTick));
        unschedule(schedule_selector(AfterflowOverlay::tickRefresh));
        unschedule(schedule_selector(AfterflowOverlay::animTick));
        unschedule(schedule_selector(AfterflowOverlay::popupTick));
        CCLayer::onExit();
    }

    void AfterflowOverlay::registerWithTouchDispatcher() {
        CCDirector::get()->getTouchDispatcher()->addTargetedDelegate(this, -1000, true);
    }

    bool AfterflowOverlay::handleScrollWheel(float y) {
        if (!m_isOpen || !m_deck || m_tutorialStep >= 0 || m_creditsLayer) {
            return false;
        }
        float const steps = std::clamp(y, -3.f, 3.f);
        if (steps == 0.f) {
            return false;
        }
        CCPoint const mouse = geode::cocos::getMousePos();
        CCPoint const deckPoint = m_deck->convertToNodeSpace(mouse);
        bool const overDeck = CCRect(0.f, 0.f, DECK_WIDTH, DECK_HEIGHT).containsPoint(deckPoint);
        if (m_logLayer) {
            if (logViewCardRect().containsPoint(deckPoint)) {
                m_logViewScroll += steps * 2.f;
                refresh();
                return true;
            }
            return false;
        }
        if (!overDeck || m_activeTab != 0) {
            return false;
        }
        m_logScroll += steps * 2.f;
        refresh();
        return true;
    }

    bool AfterflowOverlay::scrollWheel(float y, float) {
        return handleScrollWheel(y);
    }

    bool AfterflowOverlay::ccTouchBegan(CCTouch* touch, CCEvent*) {
        if (!touch) {
            return false;
        }
        if (m_isOpen) {
            // one touch owns the panel gesture at a time; extra fingers must not
            // reset a drag or steal a slider/log gesture from the owner
            if (m_panelTouch && m_panelTouch != touch) {
                // swallow the extra finger instead of declining it, or it falls through
                // to whatever sits behind the panel
                return true;
            }
            m_panelTouch = touch;
            CCPoint deckPoint = m_deck->convertToNodeSpace(touch->getLocation());
            if (m_tutorialStep >= 0) {
                m_pressedTarget = tutorialHit(deckPoint);
                m_pressedStageSlot = -1;
                return true;
            }
            if (m_creditsLayer) {
                m_pressedTarget = HitTarget::None;
                m_pressedStageSlot = -1;
                return true;
            }
            if (m_logLayer) {
                m_pressedTarget = HitTarget::None;
                m_pressedStageSlot = -1;
                m_logViewDragging = false;
                m_logViewDragMoved = false;
                if (logViewListRect().containsPoint(deckPoint)) {
                    m_logViewDragging = true;
                    m_logViewDragStartY = deckPoint.y;
                    m_logViewDragBase = m_logViewScroll;
                }
                return true;
            }
            if (!CCRect(0.f, 0.f, DECK_WIDTH, DECK_HEIGHT).containsPoint(deckPoint)) {
                endTickEdit();
                m_pressedTarget = HitTarget::Outside;
                m_pressedStageSlot = -1;
                m_tabDragSlot = -1;
                m_tabDragActive = false;
                return true;
            }
            int stageSlot = -1;
            m_pressedTarget = hitTest(deckPoint, &stageSlot);
            m_pressedStageSlot = stageSlot;
            m_tabDragSlot = -1;
            m_tabDragActive = false;
            if (m_pressedTarget == HitTarget::Tab) {
                m_tabDragSlot = stageSlot;
                m_tabDragStartX = deckPoint.x;
                m_tabDragStartY = deckPoint.y;
                m_tabDragY = deckPoint.y;
                m_tabDragAnchorY = tabSlotCenterY(stageSlot);
                m_tabDragStartTab = m_activeTab;
            }

            // the glass press squash made tile buttons look washed-out while held; the
            // orb and mode tiles keep a steady look under the finger instead
            if (m_pressedTarget != HitTarget::None
                && m_pressedTarget != HitTarget::OrbWindow
                && m_pressedTarget != HitTarget::OrbToggle
                && m_pressedTarget != HitTarget::OrbAuto
                && m_pressedTarget != HitTarget::ModeTick
                && m_pressedTarget != HitTarget::ModeTickReset
                && m_pressedTarget != HitTarget::ModeTicksAuto) {
                glass::pressAt(touch->getLocation());
            }
            if (m_pressedTarget == HitTarget::LogPane) {
                m_logDragging = true;
                m_logDragMoved = false;
                m_logDragStartY = deckPoint.y;
                m_logDragBase = m_logScroll;
            }
            if (m_editingRow >= 0 && !((m_pressedTarget == HitTarget::TickField || m_pressedTarget == HitTarget::StageRename) && stageSlot == m_editingRow)) {
                endTickEdit();
            }
            if (m_pressedTarget == HitTarget::TickSlider) {
                m_draggingSlider = true;
                m_sliderRow = stageSlot;
                m_sliderReleaseFrom = (stageSlot >= 0 && stageSlot <= 1) ? m_barShown[stageSlot] : -1.f;
                setSliderFromX(deckPoint.x);
                return true;
            }
            if (m_pressedTarget != HitTarget::None) {
                pressTarget(m_pressedTarget);
            }
            return true;
        }

        if (isMobileHost() && m_launcher && m_launcher->isVisible()) {
            CCPoint local = convertTouchToNodeSpace(touch);
            float deltaX = local.x - m_launcherPosition.x;
            float deltaY = local.y - m_launcherPosition.y;
            float const launcherReach = 38.f * m_launcherScale;
            if (deltaX * deltaX + deltaY * deltaY <= launcherReach * launcherReach) {
                // a second finger landing on the float while the first is dragging:
                // claim it silently instead of resetting the drag/tap state under it
                if (m_launcherTouch && m_launcherTouch != touch) {
                    return true;
                }
                // this float is only loose where it does not cover a game button. if it does, a
                // quick tap goes to the game and only a hold opens the panel, so the play button
                // underneath is never swallowed (a drag still moves the float whenever it starts).
                // the touch is claimed either way (swallow delegate), so the press is handed to
                // the game explicitly here and released again on end/cancel below
                m_launcherOverGameButton = !m_inPauseMenu && isGameplayButtonUnderPoint(CCScene::get(), touch->getLocation());
                if (m_launcherOverGameButton) {
                    if (auto* gameLayer = GameManager::get()->m_playLayer) {
                        // never forward in two-player levels: the button under the float
                        // could be player 2's, and a forced player-1 press would be wrong
                        // (and could stick once superseded by P2's own tap)
                        bool const twoPlayer = gameLayer->m_level && gameLayer->m_level->m_twoPlayerMode;
                        if (!gameLayer->m_isPaused && !twoPlayer) {
                            // a tap on the float is player 1's tap anywhere; force it so
                            // a stale isFirstPlayer (e.g. last tap was P2's in a 2P level)
                            // cannot route this press to the wrong player
                            bool const wasFirstPlayer = state.isFirstPlayer;
                            state.isFirstPlayer = true;
                            sendButton(gameLayer, true);
                            state.isFirstPlayer = wasFirstPlayer;
                            // keep the tracked real flag in step, or deliverPending
                            // would release this forwarded press on the very next tick
                            state.hasRealInput = true;
                            state.forwardedPressOwned = true;
                            state.forwardedPressSuperseded = false;
                            m_launcherForwardedPress = true;
                        }
                    }
                }
                m_launcherTapStart = std::chrono::steady_clock::now();
                m_launcherTouch = touch;
                m_isDraggingLauncher = true;
                m_launcherMoved = false;
                m_launcherDragStart = local;
                m_launcherDragOffset = CCPoint(m_launcherPosition.x - local.x, m_launcherPosition.y - local.y);
                m_launcher->stopAllActions();
                m_launcher->setScale(m_launcherScale * 1.08f);
                return true;
            }
        }
        return false;
    }

    void AfterflowOverlay::ccTouchMoved(CCTouch* touch, CCEvent*) {
        if (!touch) {
            return;
        }
        if (m_isDraggingLauncher) {
            if (touch != m_launcherTouch) {
                return;
            }
            CCPoint local = convertTouchToNodeSpace(touch);
            float deltaX = local.x - m_launcherDragStart.x;
            float deltaY = local.y - m_launcherDragStart.y;
            if (!m_launcherMoved && deltaX * deltaX + deltaY * deltaY > 64.f) {
                m_launcherMoved = true;
                // becoming a drag, not a tap: hand the forwarded press back now
                // instead of holding the game button down for the whole drag
                releaseForwardedLauncherPress();
            }
            m_launcherPosition = clampLauncherPosition(CCPoint(local.x + m_launcherDragOffset.x, local.y + m_launcherDragOffset.y));
            m_launcher->setPosition(m_launcherPosition);
            return;
        }

        if (m_isOpen && m_panelTouch && touch != m_panelTouch) {
            return;
        }

        if (m_logViewDragging && m_logLayer) {
            CCPoint deckPoint = m_deck->convertToNodeSpace(touch->getLocation());
            float const travel = m_logViewDragStartY - deckPoint.y;
            if (std::abs(travel) > 6.f) {
                m_logViewDragMoved = true;
            }
            if (m_logViewDragMoved) {
                float const rowStep = LOG_VIEW_ROW_STEP * getUIFontScale();
                m_logViewScroll = m_logViewDragBase + travel / rowStep;
                refresh();
            }
            return;
        }

        if (m_tutorialStep >= 0 || m_creditsLayer || m_logLayer) {
            return;
        }

        if (m_tabDragSlot >= 0 && m_isOpen) {
            CCPoint deckPoint = m_deck->convertToNodeSpace(touch->getLocation());
            float const minY = tabSlotCenterY(TAB_COUNT - 1);
            float const maxY = tabSlotCenterY(0);
            if (m_tabDragActive && (deckPoint.x < -8.f || deckPoint.x > 104.f)) {
                // finger left the rail sideways: cancel back to the tab we started on
                int const startTab = m_tabDragStartTab;
                m_tabDragSlot = -1;
                m_tabDragActive = false;
                m_pressedTarget = HitTarget::None;
                restorePressed();
                m_activeTab = startTab;
                m_lastAppliedTab = startTab;
                m_tabIndCenterTarget = tabSlotCenterY(tabSlotOfId(startTab));
                m_tabIndVel = 0.f;
                applyTab();
                refresh();
                return;
            }
            auto pillYForFinger = [&](float fingerY) {
                float const dy = fingerY - m_tabDragStartY;
                // consume the slop in the movement direction so a fast flick still
                // carries all of its remaining travel into the pill on the first event
                float const excess = dy - std::copysign(std::min(std::abs(dy), TAB_DRAG_SLOP), dy);
                return std::clamp(m_tabDragAnchorY + excess, minY, maxY);
            };
            if (!m_tabDragActive) {
                float const dy = deckPoint.y - m_tabDragStartY;
                float const dx = deckPoint.x - m_tabDragStartX;
                if (std::abs(dy) > TAB_DRAG_SLOP && std::abs(dy) >= std::abs(dx)) {
                    m_tabDragActive = true;
                    m_tabIndVel = 0.f;
                    restorePressed();
                    glass::release();
                    // start from the slot that was pressed so the pill and page always agree
                    if (m_activeTab != m_tabOrder[m_tabDragSlot]) {
                        m_activeTab = m_tabOrder[m_tabDragSlot];
                        applyTab();
                        refresh();
                    }
                    m_tabDragAnchorY = tabSlotCenterY(m_tabDragSlot);
                    m_tabDragY = pillYForFinger(deckPoint.y);
                    m_tabIndY = m_tabDragY;
                    drawTabIndicator();
                }
            }
            if (m_tabDragActive) {
                m_tabDragY = pillYForFinger(deckPoint.y);
                // a little hysteresis around the halfway point stops a resting finger
                // from flickering between two tabs
                float const rel = (TAB_SLOT_TOP_Y - m_tabDragY) / TAB_SLOT_STEP;
                int const targetSlot = (std::abs(rel - static_cast<float>(m_tabDragSlot)) > 0.5f + 5.f / TAB_SLOT_STEP)
                    ? tabSlotAtY(m_tabDragY)
                    : m_tabDragSlot;
                if (targetSlot != m_tabDragSlot) {
                    m_tabDragSlot = targetSlot;
                    if (m_activeTab != m_tabOrder[targetSlot]) {
                        m_activeTab = m_tabOrder[targetSlot];
                        applyTab();
                        refresh();
                    }
                }
                m_tabIndY = m_tabDragY;
                drawTabIndicator();
            }
            return;
        }

        if (m_draggingSlider) {
            if (m_isOpen) {
                setSliderFromX(m_deck->convertToNodeSpace(touch->getLocation()).x);
            }
            return;
        }

        if (m_logDragging && m_isOpen) {
            CCPoint deckPoint = m_deck->convertToNodeSpace(touch->getLocation());
            float const travel = m_logDragStartY - deckPoint.y;
            if (std::abs(travel) > 5.f) {
                m_logDragMoved = true;
            }
            if (m_logDragMoved) {
                float const rowStep = LOG_PANE_LINE_STEP * getUIFontScale();
                m_logScroll = m_logDragBase + travel / rowStep;
                refresh();
            }
            return;
        }

        if (m_isOpen && m_pressedTarget != HitTarget::None && m_pressedTarget != HitTarget::Outside) {
            CCPoint deckPoint = m_deck->convertToNodeSpace(touch->getLocation());
            int stageSlot = -1;
            HitTarget target = hitTest(deckPoint, &stageSlot);
            if (target != m_pressedTarget || (target == HitTarget::StageSlot && stageSlot != m_pressedStageSlot)) {
                restorePressed();
                m_pressedTarget = HitTarget::None;
            }
        }
    }

    void AfterflowOverlay::releaseForwardedLauncherPress() {
        if (!m_launcherForwardedPress) {
            return;
        }
        m_launcherForwardedPress = false;
        state.forwardedPressOwned = false;
        // if a real touch took over while this one was down (multi-touch),
        // intercept owns the flags now: releasing here would kill that hold
        if (!state.forwardedPressSuperseded) {
            if (auto* gameLayer = GameManager::get()->m_playLayer) {
                bool const wasFirstPlayer = state.isFirstPlayer;
                state.isFirstPlayer = true;
                sendButton(gameLayer, false);
                state.isFirstPlayer = wasFirstPlayer;
            }
            state.hasRealInput = false;
        }
        state.forwardedPressSuperseded = false;
    }

    void AfterflowOverlay::ccTouchEnded(CCTouch* touch, CCEvent*) {
        if (!touch) {
            return;
        }
        if (m_isOpen && m_panelTouch && touch != m_panelTouch) {
            return;
        }
        if (m_panelTouch == touch) {
            m_panelTouch = nullptr;
        }
        if (m_isDraggingLauncher) {
            if (touch != m_launcherTouch) {
                return;
            }
            m_launcherTouch = nullptr;
            m_isDraggingLauncher = false;
            if (m_launcher) {
                m_launcher->setScale(m_launcherScale);
            }
            releaseForwardedLauncherPress();
            float const heldSeconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - m_launcherTapStart).count();
            bool const overGameButton = m_launcherOverGameButton;
            m_launcherOverGameButton = false;
            if (m_launcherMoved) {
                saveLauncherPosition();
            }
            else if (overGameButton && heldSeconds < LAUNCHER_TAP_GUARD_SECONDS) {
                // the tap was meant for the game button hiding under the float
                return;
            }
            else {
                openPanel();
            }
            return;
        }

        if (m_draggingSlider) {
            int releasedRow = m_sliderRow;
            m_draggingSlider = false;
            m_sliderRow = -1;
            m_pressedTarget = HitTarget::None;
            if (releasedRow >= 0 && releasedRow <= 1) {
                // snap the bar to the released value: an overshoot ease-back left the thumb
                // visibly away from the number it was supposed to represent
                if (auto* sliderStage = customStageFor(state.stageIndex)) {
                    float const target = releasedRow == 0 ? static_cast<float>(sliderStage->ticksAll) : static_cast<float>(sliderStage->ticksWave);
                    m_barShown[releasedRow] = target;
                }
            }
            saveCustomStages();
            return;
        }

        if (m_tabDragSlot >= 0) {
            bool const dragged = m_tabDragActive;
            m_tabDragSlot = -1;
            m_tabDragActive = false;
            if (dragged) {
                m_tabIndY = std::clamp(m_tabDragY, tabSlotCenterY(TAB_COUNT - 1), tabSlotCenterY(0));
                m_tabIndVel = 0.f;
                m_pressedTarget = HitTarget::None;
                restorePressed();
                // make the released page switch animate its title once, from the
                // tab the gesture began on, instead of snapping during the scrub
                if (m_activeTab != m_tabDragStartTab) {
                    m_lastAppliedTab = m_tabDragStartTab;
                }
                else {
                    m_lastAppliedTab = m_tabDragStartTab;
                }
                applyTab();
                refresh();
                return;
            }
        }

        if (!m_isOpen) {
            restorePressed();
            m_pressedTarget = HitTarget::None;
            return;
        }

        if (m_creditsLayer) {
            CCPoint deckPoint = m_deck->convertToNodeSpace(touch->getLocation());
            if (creditsCloseRect().containsPoint(deckPoint) || !creditsCardRect().containsPoint(deckPoint)) {
                closeCreditsLayer();
            }
            return;
        }

        if (m_logLayer) {
            CCPoint deckPoint = m_deck->convertToNodeSpace(touch->getLocation());
            bool const wasDragging = m_logViewDragging;
            bool const moved = m_logViewDragMoved;
            m_logViewDragging = false;
            m_logViewDragMoved = false;
            if (logViewCloseRect().containsPoint(deckPoint) || !logViewCardRect().containsPoint(deckPoint)) {
                closeLogLayer();
            }
            else if (wasDragging && !moved) {
                m_logViewScroll = 0.f;
                refresh();
            }
            return;
        }

        if (m_tutorialStep >= 0) {
            HitTarget pressed = m_pressedTarget;
            m_pressedTarget = HitTarget::None;
            bool const isStylePick = pressed == HitTarget::TutorialStyleClassic
                || pressed == HitTarget::TutorialStyleGlass
                || pressed == HitTarget::TutorialStyleFrosted;
            if (pressed == HitTarget::TutorialSkip || pressed == HitTarget::TutorialNext || isStylePick) {
                CCPoint deckPoint = m_deck->convertToNodeSpace(touch->getLocation());
                if (tutorialHit(deckPoint) == pressed) {
                    if (pressed == HitTarget::TutorialSkip) {
                        finishTutorial();
                    }
                    else if (pressed == HitTarget::TutorialNext) {
                        advanceTutorial();
                    }
                    else {
                        // same write order as the settings style row: ui-glass first, since
                        // its listener rewrites ui-style, then the chosen style itself
                        UiStyle const chosen = pressed == HitTarget::TutorialStyleClassic ? UiStyle::Classic
                            : pressed == HitTarget::TutorialStyleGlass ? UiStyle::Glass : UiStyle::Frosted;
                        Mod::get()->setSettingValue<bool>("ui-glass", chosen != UiStyle::Classic);
                        Mod::get()->setSettingValue<std::string>("ui-style", uiStyleName(chosen));
                    }
                }
            }
            return;
        }

        if (m_pressedTarget == HitTarget::LogPane) {
            m_pressedTarget = HitTarget::None;
            bool const moved = m_logDragMoved;
            m_logDragging = false;
            m_logDragMoved = false;
            if (!moved) {
                m_logScroll = 0.f;
                refresh();
            }
            return;
        }

        HitTarget target = m_pressedTarget;
        m_pressedTarget = HitTarget::None;
        if (target == HitTarget::Outside) {
            restorePressed();
            // only a release that is still outside closes: pressing out there and
            // dragging in over a button must not dismiss the panel under the finger
            CCPoint deckPoint = m_deck->convertToNodeSpace(touch->getLocation());
            if (!CCRect(0.f, 0.f, DECK_WIDTH, DECK_HEIGHT).containsPoint(deckPoint)) {
                closePanel();
            }
            return;
        }
        if (target != HitTarget::None) {
            CCPoint deckPoint = m_deck->convertToNodeSpace(touch->getLocation());
            int stageSlot = -1;
            HitTarget released = hitTest(deckPoint, &stageSlot);
            bool isSameTarget = released == target
                && ((target != HitTarget::StageSlot && target != HitTarget::Tab) || stageSlot == m_pressedStageSlot);
            restorePressed();
            if (isSameTarget) {
                performTarget(target);
            }
            return;
        }
        restorePressed();
    }

    void AfterflowOverlay::ccTouchCancelled(CCTouch* touch, CCEvent*) {
        if (m_isOpen && m_panelTouch && touch != m_panelTouch) {
            return;
        }
        if (m_panelTouch == touch) {
            m_panelTouch = nullptr;
        }
        if (!touch) {
            return;
        }
        m_logDragging = false;
        m_logDragMoved = false;
        m_logViewDragging = false;
        m_logViewDragMoved = false;
        if (m_draggingSlider) {
            m_draggingSlider = false;
            m_sliderRow = -1;
            saveCustomStages();
        }
        if (m_isDraggingLauncher) {
            if (touch != m_launcherTouch) {
                return;
            }
            m_launcherTouch = nullptr;
            m_isDraggingLauncher = false;
            if (m_launcher) {
                m_launcher->setScale(m_launcherScale);
            }
            // a cancelled touch never reaches ccTouchEnded's release, so hand the
            // forwarded press back here or the game button would stick down
            m_launcherOverGameButton = false;
            releaseForwardedLauncherPress();
            if (m_launcherMoved) {
                saveLauncherPosition();
            }
        }
        if (m_tabDragSlot >= 0) {
            bool const dragged = m_tabDragActive;
            m_tabDragSlot = -1;
            m_tabDragActive = false;
            if (dragged) {
                // a cancelled gesture must not leave the panel on a tab the user
                // happened to cross: return to the tab that was active when it began
                m_activeTab = m_tabDragStartTab;
                m_lastAppliedTab = m_tabDragStartTab;
                m_tabIndCenterTarget = tabSlotCenterY(tabSlotOfId(m_activeTab));
                m_tabIndY = std::clamp(m_tabDragY, tabSlotCenterY(TAB_COUNT - 1), tabSlotCenterY(0));
                m_tabIndVel = 0.f;
                applyTab();
                refresh();
                drawTabIndicator();
            }
        }
        restorePressed();
        layoutTabLabels();
        m_pressedTarget = HitTarget::None;
    }

    AfterflowOverlay::HitTarget AfterflowOverlay::tutorialHit(CCPoint const& point) const {
        if (m_tutorialStep < 0 || !m_tutCard) {
            return HitTarget::None;
        }
        CCPoint origin = m_tutCard->getPosition();
        bool const isLast = m_tutorialStep >= m_tutTotal - 1;
        auto const steps = tutorialSteps();
        if (m_tutorialStep >= 0 && m_tutorialStep < static_cast<int>(steps.size()) && steps[m_tutorialStep].stylePicker) {
            static HitTarget const styleTargets[3] = { HitTarget::TutorialStyleClassic, HitTarget::TutorialStyleGlass, HitTarget::TutorialStyleFrosted };
            for (int index = 0; index < 3; ++index) {
                if (tutorialStyleRect(origin, index).containsPoint(point)) {
                    return styleTargets[index];
                }
            }
        }
        if (!isLast && tutorialSkipRect(origin).containsPoint(point)) {
            return HitTarget::TutorialSkip;
        }
        if (tutorialNextRect(origin).containsPoint(point)) {
            return HitTarget::TutorialNext;
        }
        return HitTarget::None;
    }

    void AfterflowOverlay::clearTutorialLayer() {
        if (m_tutorialLayer) {
            m_tutorialLayer->removeFromParentAndCleanup(true);
        }
        m_tutorialLayer = nullptr;
        m_tutShade = nullptr;
        m_tutFx = nullptr;
        m_tutCursor = nullptr;
        m_tutProgress = nullptr;
        m_tutCard = nullptr;
        m_tutClosing = false;
    }

    void AfterflowOverlay::startTutorial() {
        endTickEdit();
        m_draggingSlider = false;
        clearTutorialLayer();
        m_tutorialStep = 0;
        showTutorialStep();
    }

    void AfterflowOverlay::showTutorialStep() {
        auto steps = tutorialSteps();
        if (m_tutorialStep < 0 || m_tutorialStep >= static_cast<int>(steps.size())) {
            return;
        }
        auto const& step = steps[m_tutorialStep];
        int tab = step.tab;
        if (tab >= 0 && tab < TAB_COUNT && tab != m_activeTab) {
            m_activeTab = tab;
            applyTab();
            refresh();
        }
        buildTutorialLayer();
        beginTutorialMotion(step);
    }

    void AfterflowOverlay::advanceTutorial() {
        if (m_tutTapNow && !m_tutActionDone) {
            int pendingTab = m_tutKindNow - TF_TAB0;
            if (pendingTab >= 0 && pendingTab < TAB_COUNT && pendingTab != m_activeTab) {
                m_activeTab = pendingTab;
                applyTab();
                refresh();
            }
        }
        ++m_tutorialStep;
        if (m_tutorialStep >= static_cast<int>(tutorialSteps().size())) {
            finishTutorial();
            return;
        }
        showTutorialStep();
    }

    void AfterflowOverlay::finishTutorial() {
        m_tutorialStep = -1;
        Mod::get()->setSavedValue<bool>(TUTORIAL_DONE_KEY, true);
        (void)Mod::get()->saveData();
        if (m_tutorialLayer) {
            m_tutClosing = true;
            m_tutKindNow = -1;
            m_tutKind2 = -1;
            m_tutCardTarget = CCPoint(m_tutCardTarget.x, -m_tutCardH - 40.f);
            m_tutSpotTarget = CCRect(-40.f, -40.f, DECK_WIDTH + 80.f, DECK_HEIGHT + 80.f);
        }
    }

    void AfterflowOverlay::buildTutorialLayer() {
        auto steps = tutorialSteps();
        if (!m_deck || m_tutorialStep < 0 || m_tutorialStep >= static_cast<int>(steps.size())) {
            return;
        }
        auto const& step = steps[m_tutorialStep];
        bool const isFirst = m_tutorialStep == 0;
        bool const isLast = m_tutorialStep == static_cast<int>(steps.size()) - 1;
        m_tutTotal = static_cast<int>(steps.size());
        float const cardHeight = tutorialCardHeight(step.lines.size()) + (step.stylePicker ? 52.f : 0.f);
        m_tutCardH = cardHeight;
        ccColor4F const clear = color4(0, 0, 0, 0);

        if (!m_tutorialLayer) {
            m_tutorialLayer = CCNode::create();
            m_tutorialLayer->setContentSize(CCSize(DECK_WIDTH, DECK_HEIGHT));
            m_deck->addChild(m_tutorialLayer, 30);

            m_tutShade = makeDrawNode();
            m_tutorialLayer->addChild(m_tutShade, 0);

            m_tutCard = CCNode::create();
            m_tutorialLayer->addChild(m_tutCard, 3);
            m_tutCard->setPosition(CCPoint((DECK_WIDTH - TUTORIAL_CARD_W) * 0.5f, -cardHeight - 30.f));

            m_tutFx = makeDrawNode();
            m_tutorialLayer->addChild(m_tutFx, 4);

            m_tutCursor = makeDrawNode();
            ccColor4F shadow = color4(0, 0, 0, 90);
            CCPoint headShadow[3] = { CCPoint(2.f, -2.f), CCPoint(2.f, -21.f), CCPoint(15.f, -15.f) };
            m_tutCursor->drawPolygon(headShadow, 3, shadow, 0.f, clear);
            CCPoint head[3] = { CCPoint(0.f, 0.f), CCPoint(0.f, -19.f), CCPoint(13.f, -13.f) };
            m_tutCursor->drawPolygon(head, 3, color4(250, 251, 255, 255), 0.f, clear);
            CCPoint tail[4] = { CCPoint(3.5f, -13.5f), CCPoint(7.5f, -21.5f), CCPoint(11.f, -20.f), CCPoint(8.f, -12.5f) };
            m_tutCursor->drawPolygon(tail, 4, color4(250, 251, 255, 255), 0.f, clear);
            ccColor4F edge = color4(14, 15, 22, 255);
            m_tutCursor->drawSegment(CCPoint(0.f, 0.f), CCPoint(0.f, -19.f), 0.7f, edge);
            m_tutCursor->drawSegment(CCPoint(0.f, -19.f), CCPoint(4.f, -14.6f), 0.7f, edge);
            m_tutCursor->drawSegment(CCPoint(4.f, -14.6f), CCPoint(7.5f, -21.5f), 0.7f, edge);
            m_tutCursor->drawSegment(CCPoint(7.5f, -21.5f), CCPoint(11.f, -20.f), 0.7f, edge);
            m_tutCursor->drawSegment(CCPoint(11.f, -20.f), CCPoint(8.f, -12.8f), 0.7f, edge);
            m_tutCursor->drawSegment(CCPoint(8.f, -12.8f), CCPoint(13.f, -13.f), 0.7f, edge);
            m_tutCursor->drawSegment(CCPoint(13.f, -13.f), CCPoint(0.f, 0.f), 0.7f, edge);
            m_tutCursor->setScale(0.f);
            m_tutCursor->setVisible(false);
            m_tutorialLayer->addChild(m_tutCursor, 5);

            m_tutAlpha = 0.f;
            m_tutClosing = false;
            m_tutTime = 0.f;
            m_tutSpot = CCRect(-40.f, -40.f, DECK_WIDTH + 80.f, DECK_HEIGHT + 80.f);
            m_tutSpotTarget = m_tutSpot;
            m_tutCursorPos = CCPoint(DECK_WIDTH * 0.5f, 140.f);
            m_tutCursor->setPosition(m_tutCursorPos);
            m_tutCursorVis = 0.f;
            m_tutProgShown = 0.f;
            m_tutRippleT = -1.f;
            m_tutKindNow = -1;
            m_tutKind2 = -1;
        }

        m_tutProgress = nullptr;
        m_tutCard->removeAllChildrenWithCleanup(true);
        m_tutCard->setContentSize(CCSize(TUTORIAL_CARD_W, cardHeight));

        auto* glow = makeDrawNode();
        drawCurvedRect(glow, CCRect(-4.f, -4.f, TUTORIAL_CARD_W + 8.f, cardHeight + 8.f), 15.f, clear, color4(accentColor(), 34), 2.f);
        m_tutCard->addChild(glow, 0);
        auto* bg = makeDrawNode();
        drawCurvedRect(bg, CCRect(0.f, 0.f, TUTORIAL_CARD_W, cardHeight), 12.f, color4(getUISurfaceColor(), 250), color4(accentColor(), 150), 1.5f);
        m_tutCard->addChild(bg, 1);

        m_tutProgress = makeDrawNode();
        m_tutCard->addChild(m_tutProgress, 2);

        auto popIn = [](CCNode* node, float delay, float dx, float dy) {
            node->runAction(CCSequence::create(
                CCDelayTime::create(delay),
                CCSpawn::create(
                    CCFadeIn::create(0.24f),
                    CCEaseOut::create(CCMoveBy::create(0.24f, CCPoint(dx, dy)), 2.f),
                    nullptr
                ),
                nullptr
            ));
        };

        if (auto* title = makeLabel(step.title, true, 0.82f, onSurfaceStrong())) {
            title->setAnchorPoint(CCPoint(0.f, 0.5f));
            title->setPosition(CCPoint(26.f - 14.f, cardHeight - 50.f));
            fitLabelToWidth(title, TUTORIAL_CARD_W - 130.f);
            title->setOpacity(0);
            m_tutCard->addChild(title, 3);
            popIn(title, 0.05f, 14.f, 0.f);
        }
        if (auto* counter = makeLabel(fmt::format("{}/{}", m_tutorialStep + 1, steps.size()), false, 0.58f, faintTextColor())) {
            counter->setAnchorPoint(CCPoint(1.f, 0.5f));
            counter->setPosition(CCPoint(TUTORIAL_CARD_W - 24.f, cardHeight - 22.f));
            m_tutCard->addChild(counter, 3);
        }
        float lineY = cardHeight - 76.f;
        float delay = 0.12f;
        for (auto const& line : step.lines) {
            if (auto* label = makeLabel(line, false, 0.6f, softTextColor())) {
                label->setAnchorPoint(CCPoint(0.f, 0.5f));
                label->setPosition(CCPoint(26.f, lineY - 8.f));
                fitLabelToWidth(label, TUTORIAL_CARD_W - 52.f);
                label->setOpacity(0);
                m_tutCard->addChild(label, 3);
                popIn(label, delay, 0.f, 8.f);
            }
            lineY -= 22.f;
            delay += 0.06f;
        }

        CCPoint const zero(0.f, 0.f);
        if (step.stylePicker) {
            // live style choices: picking one restyles the panel behind the card right away
            // (the setting listener rebuilds the deck, which rebuilds this step too)
            UiStyle const current = uiStyle();
            UiStyle const choices[3] = { UiStyle::Classic, UiStyle::Glass, UiStyle::Frosted };
            char const* names[3] = { "classic", "glass", "frosted" };
            for (int index = 0; index < 3; ++index) {
                makeDeckButton(m_tutCard, tutorialStyleRect(zero, index), tr(names[index]), current == choices[index], false, 0.62f);
            }
        }
        if (!isLast) {
            makeDeckButton(m_tutCard, tutorialSkipRect(zero), tr("skip"), false, false, 0.62f);
        }
        makeDeckButton(m_tutCard, tutorialNextRect(zero), tr(isLast ? "done" : (isFirst ? "go" : "next")), true, false, 0.62f);
    }

    void AfterflowOverlay::beginTutorialMotion(TutorialStep const& step) {
        if (!m_tutorialLayer) {
            return;
        }
        m_tutKindNow = step.cursor;
        m_tutTapNow = step.tap;
        m_tutFocusNow = step.focus;
        m_tutKind2 = step.cursor2;
        m_tutPhase = 0;
        m_tutPhaseTime = 0.f;
        m_tutActionDone = false;

        std::vector<CCRect> avoid;
        for (int kind : { step.cursor, step.focus, step.cursor2 }) {
            if (kind >= 0) {
                avoid.push_back(tutorialRectFor(kind, m_tabOrder));
            }
        }
        m_tutCardTarget = tutorialPickCardOrigin(m_tutCardH, avoid, step.cursor < 0);

        if (step.cursor >= 0) {
            m_tutSpotTarget = tutorialRectFor(step.cursor, m_tabOrder);
        }
        else {
            m_tutSpotTarget = tutorialRectFor(step.focus, m_tabOrder);
            m_tutPhase = 2;
        }
    }

    void AfterflowOverlay::tutorialFrame(float dt) {
        if (!m_tutorialLayer || !m_tutShade || !m_tutCard || !m_tutCursor || !m_tutFx) {
            return;
        }
        dt = std::min(dt, 0.05f);
        m_tutTime += dt;
        auto ease = [dt](float current, float target, float rate) {
            return current + (target - current) * (1.f - std::exp(-rate * dt));
        };

        if (m_tutClosing) {
            m_tutAlpha -= dt * 3.2f;
            if (m_tutAlpha <= 0.f) {
                clearTutorialLayer();
                return;
            }
        }
        else if (m_tutAlpha < 1.f) {
            m_tutAlpha = std::min(1.f, m_tutAlpha + dt * 4.f);
        }

        float pressScale = 1.f;
        if (m_tutKindNow >= 0) {
            CCRect targetRect = tutorialRectFor(m_tutKindNow, m_tabOrder);
            CCPoint goal(targetRect.getMidX(), targetRect.getMidY());
            if (m_tutPhase == 0) {
                float dx = goal.x - m_tutCursorPos.x;
                float dy = goal.y - m_tutCursorPos.y;
                float dist = std::sqrt(dx * dx + dy * dy);
                if (dist < 2.5f) {
                    m_tutCursorPos = goal;
                    m_tutPhaseTime = 0.f;
                    if (m_tutTapNow) {
                        m_tutPhase = 1;
                        m_tutActionDone = false;
                    }
                    else {
                        m_tutPhase = 2;
                        m_tutSpotTarget = tutorialRectFor(m_tutFocusNow, m_tabOrder);
                    }
                }
                else {
                    float stepLen = std::max(dist * (1.f - std::exp(-6.5f * dt)), 160.f * dt);
                    stepLen = std::min(stepLen, dist);
                    m_tutCursorPos.x += dx / dist * stepLen;
                    m_tutCursorPos.y += dy / dist * stepLen;
                }
            }
            else if (m_tutPhase == 1) {
                m_tutPhaseTime += dt;
                float t = std::clamp(m_tutPhaseTime / 0.3f, 0.f, 1.f);
                pressScale = 1.f - 0.2f * std::sin(3.14159265f * t);
                if (!m_tutActionDone && m_tutPhaseTime >= 0.13f) {
                    m_tutActionDone = true;
                    m_tutRippleT = 0.f;
                    int tab = m_tutKindNow - TF_TAB0;
                    if (tab >= 0 && tab < TAB_COUNT && tab != m_activeTab) {
                        m_activeTab = tab;
                        applyTab();
                        refresh();
                    }
                    m_tutSpotTarget = tutorialRectFor(m_tutFocusNow, m_tabOrder);
                }
                if (m_tutPhaseTime >= 0.34f) {
                    m_tutPhase = 2;
                    m_tutPhaseTime = 0.f;
                }
            }
            else {
                m_tutPhaseTime += dt;
                if (m_tutKind2 >= 0 && m_tutPhaseTime >= 1.6f) {
                    m_tutKindNow = m_tutKind2;
                    m_tutKind2 = -1;
                    m_tutTapNow = false;
                    m_tutFocusNow = m_tutKindNow;
                    m_tutSpotTarget = tutorialRectFor(m_tutKindNow, m_tabOrder);
                    m_tutPhase = 0;
                }
            }
        }
        m_tutCursorVis = ease(m_tutCursorVis, m_tutKindNow >= 0 ? 1.f : 0.f, 10.f);
        float bob = (m_tutPhase == 2 && m_tutKindNow >= 0) ? std::sin(m_tutTime * 3.f) * 1.6f : 0.f;
        m_tutCursor->setPosition(CCPoint(m_tutCursorPos.x, m_tutCursorPos.y + bob));
        m_tutCursor->setScale(1.3f * m_tutCursorVis * pressScale);
        m_tutCursor->setVisible(m_tutCursorVis > 0.03f);

        glass::clear(m_tutFx);
        if (m_tutRippleT >= 0.f) {
            m_tutRippleT += dt;
            float t = m_tutRippleT / 0.55f;
            if (t >= 1.f) {
                m_tutRippleT = -1.f;
            }
            else {
                float fade = 1.f - t;
                for (int ring = 0; ring < 2; ++ring) {
                    float ringT = std::clamp(t - 0.18f * static_cast<float>(ring), 0.f, 1.f);
                    if (ringT <= 0.f) {
                        continue;
                    }
                    float radius = 5.f + 30.f * (1.f - (1.f - ringT) * (1.f - ringT));
                    m_tutFx->drawCircle(
                        m_tutCursorPos, radius, color4(0, 0, 0, 0), 2.f,
                        color4(accentColor(), static_cast<int>(200.f * fade * (ring == 0 ? 1.f : 0.6f))), 32
                    );
                }
            }
        }

        m_tutSpot.origin.x = ease(m_tutSpot.origin.x, m_tutSpotTarget.origin.x, 9.f);
        m_tutSpot.origin.y = ease(m_tutSpot.origin.y, m_tutSpotTarget.origin.y, 9.f);
        m_tutSpot.size.width = ease(m_tutSpot.size.width, m_tutSpotTarget.size.width, 9.f);
        m_tutSpot.size.height = ease(m_tutSpot.size.height, m_tutSpotTarget.size.height, 9.f);

        glass::clear(m_tutShade);
        CCRect lit = padRect(m_tutSpot, 7.f);
        float x0 = std::clamp(lit.getMinX(), 0.f, DECK_WIDTH);
        float x1 = std::clamp(lit.getMaxX(), 0.f, DECK_WIDTH);
        float y0 = std::clamp(lit.getMinY(), 0.f, DECK_HEIGHT);
        float y1 = std::clamp(lit.getMaxY(), 0.f, DECK_HEIGHT);
        ccColor4F shadeColor = color4(0, 0, 0, static_cast<int>(168.f * std::clamp(m_tutAlpha, 0.f, 1.f)));
        ccColor4F clearColor = color4(0, 0, 0, 0);
        auto fillBlock = [&](float ax, float ay, float bx, float by) {
            if (bx - ax < 0.5f || by - ay < 0.5f) {
                return;
            }
            CCPoint points[4] = { CCPoint(ax, ay), CCPoint(bx, ay), CCPoint(bx, by), CCPoint(ax, by) };
            m_tutShade->drawPolygon(points, 4, shadeColor, 0.f, clearColor);
        };
        fillBlock(0.f, 0.f, DECK_WIDTH, y0);
        fillBlock(0.f, y1, DECK_WIDTH, DECK_HEIGHT);
        fillBlock(0.f, y0, x0, y1);
        fillBlock(x1, y0, DECK_WIDTH, y1);

        float pulse = 0.5f + 0.5f * std::sin(m_tutTime * 3.4f);
        float alpha = std::clamp(m_tutAlpha, 0.f, 1.f);
        for (int ring = 3; ring >= 1; --ring) {
            float spread = 2.5f * static_cast<float>(ring) + 1.5f * pulse;
            drawCurvedRect(
                m_tutShade, padRect(lit, spread), 9.f + spread, clearColor,
                color4(accentColor(), static_cast<int>(48.f / static_cast<float>(ring) * alpha)), 1.5f
            );
        }
        drawCurvedRect(m_tutShade, lit, 9.f, clearColor, color4(accentColor(), static_cast<int>((150.f + 90.f * pulse) * alpha)), 2.f);

        CCPoint cardPos = m_tutCard->getPosition();
        m_tutCard->setPosition(CCPoint(
            ease(cardPos.x, m_tutCardTarget.x, 10.f),
            ease(cardPos.y, m_tutCardTarget.y, 10.f)
        ));

        if (m_tutProgress) {
            m_tutProgShown = ease(m_tutProgShown, static_cast<float>(std::max(m_tutorialStep, 0)), 9.f);
            glass::clear(m_tutProgress);
            float x = 26.f;
            float y = m_tutCardH - 22.f;
            for (int index = 0; index < m_tutTotal; ++index) {
                float nearness = std::clamp(1.f - std::abs(static_cast<float>(index) - m_tutProgShown), 0.f, 1.f);
                float width = 10.f + 22.f * nearness;
                bool reached = static_cast<float>(index) <= m_tutProgShown + 0.5f;
                drawCurvedRect(
                    m_tutProgress, CCRect(x, y - 2.5f, width, 5.f), 2.5f,
                    reached ? color4(accentColor(), 235) : panelTint(40),
                    color4(0, 0, 0, 0), 0.f
                );
                x += width + 5.f;
            }
        }
    }

    int AfterflowOverlay::tabSlotOfId(int id) const {
        for (int slot = 0; slot < TAB_COUNT; ++slot) {
            if (m_tabOrder[slot] == id) {
                return slot;
            }
        }
        return 0;
    }

    int AfterflowOverlay::tabSlotAtY(float y) const {
        float const rel = (TAB_SLOT_TOP_Y - y) / TAB_SLOT_STEP;
        return std::clamp(static_cast<int>(std::lround(rel)), 0, TAB_COUNT - 1);
    }

    void AfterflowOverlay::layoutTabLabels() {
        int const activeSlot = tabSlotOfId(m_activeTab);
        for (int slot = 0; slot < TAB_COUNT; ++slot) {
            auto* label = m_tabLabels[slot];
            if (!label) {
                continue;
            }
            std::string const name = uiText(tabName(m_tabOrder[slot]));
            char const* shown = label->getString();
            if (!shown || std::string(shown) != name) {
                label->setString(name.c_str());
            }
            label->stopAllActions();
            // rail slot node: icon centred above a micro-label, both centred in the slot
            if (auto* slotNode = m_tabSlots[slot]) {
                slotNode->stopAllActions();
                slotNode->setScale(1.f);
                slotNode->setPosition(CCPoint(44.f, tabSlotCenterY(slot)));
            }
            label->setPosition(CCPoint(36.f, 17.f));
            label->setScale(TAB_LABEL_SCALE * getUIFontScale());
            fitLabelToWidth(label, 68.f);
            m_tabLabelBaseScale[slot] = label->getScale();
            if (auto* icon = m_tabIcons[slot]) {
                icon->setPosition(CCPoint(36.f, 43.f));
                if (m_tabIconBaseScale[slot] <= 0.f) {
                    m_tabIconBaseScale[slot] = icon->getScale();
                }
            }
            if (m_tabSlotMix[slot] < 0.f) {
                m_tabSlotMix[slot] = slot == activeSlot ? 1.f : 0.f;
            }
        }
        updateTabSlotVisuals();
    }

    void AfterflowOverlay::updateTabSlotVisuals() {
        for (int slot = 0; slot < TAB_COUNT; ++slot) {
            float const mix = std::clamp(m_tabSlotMix[slot], 0.f, 1.f);
            float const eased = mix * mix * (3.f - 2.f * mix);
            // light-milk frosted pills are light, so the active tab goes dark there instead of accent
            ccColor3B const tint = mixColor(faintTextColor(), uiStyle() == UiStyle::Frosted && frostedLightSurface() ? onSurfaceStrong() : accentColor(), eased);
            int const opacity = static_cast<int>(std::lround(185.f + 70.f * eased));
            if (auto* label = m_tabLabels[slot]) {
                label->setColor(tint);
                label->setOpacity(static_cast<GLubyte>(opacity));
                label->setScale(m_tabLabelBaseScale[slot] * (0.985f + 0.03f * eased));
            }
            if (auto* icon = m_tabIcons[slot]) {
                icon->setColor(tint);
                icon->setOpacity(static_cast<GLubyte>(opacity));
                icon->setScale(m_tabIconBaseScale[slot] * (0.97f + 0.06f * eased));
            }
        }
    }

    void AfterflowOverlay::drawTabIndicator() {
        if (!m_tabBar) {
            return;
        }
        glass::clear(m_tabBar);
        float const center = m_tabIndY >= 0.f ? m_tabIndY : m_tabIndCenterTarget;
        float const grab = std::clamp(m_tabGrab, 0.f, 1.f);
        float const grow = 2.2f * grab;
        CCRect const wash(
            8.f - grow,
            center - TAB_HIT_HEIGHT * 0.5f - grow,
            TAB_SLOT_WIDTH + grow * 2.f,
            TAB_HIT_HEIGHT + grow * 2.f
        );
        if (getUIGlass()) {
            bool const frosted = uiStyle() == UiStyle::Frosted;
            drawCurvedRect(
                m_tabBar,
                wash,
                10.f + grab,
                color4(accentColor(), (frosted ? 36 : 24) + static_cast<int>(std::lround(10.f * grab))),
                color4(accentColor(), (frosted ? 112 : 86) + static_cast<int>(std::lround(20.f * grab))),
                1.2f
            );
        }
        else {
            // classic: a clean rounded wash behind the active rail slot, no wedge or sharp bar
            drawCurvedRect(
                m_tabBar,
                wash,
                12.f + grab,
                color4(accentColor(), 76 + static_cast<int>(std::lround(14.f * grab))),
                color4(accentColor(), 150 + static_cast<int>(std::lround(20.f * grab))),
                1.2f
            );
        }
        // accent tick anchoring the page-title row
        drawCurvedRect(m_tabBar, CCRect(CONTENT_X, SETTINGS_HEADER_Y - 9.f, 3.f, 18.f), 1.5f, color4(accentColor(), 255), color4(0, 0, 0, 0), 0.f);
    }

    void AfterflowOverlay::stepSnow(float dt) {
        if (!m_snow) {
            return;
        }
        constexpr int FLAKE_COUNT = 56;
        // flakes fade in and out near the edges instead of being clipped by the panel
        constexpr float EDGE = 26.f;
        constexpr float TURN = 6.2831853f;
        auto fraction = [](float value) { return value - std::floor(value); };
        if (m_snowflakes.empty()) {
            for (int index = 0; index < FLAKE_COUNT; ++index) {
                float const seed = static_cast<float>(index) + 1.f;
                float const depth = fraction(seed * 0.7549f); // near flakes are larger and faster
                m_snowflakes.push_back({
                    fraction(seed * 0.6180f) * DECK_WIDTH,
                    fraction(seed * 0.4142f) * DECK_HEIGHT,
                    1.1f + depth * 2.3f,
                    18.f + depth * 30.f,
                    fraction(seed * 0.3247f) * TURN,
                });
            }
        }
        m_snowTime = std::fmod(m_snowTime + dt, TURN * 100.f);
        m_snow->clear();
        for (auto& flake : m_snowflakes) {
            flake.y -= flake.speed * dt;
            if (flake.y < 0.f) {
                flake.y += DECK_HEIGHT;
                flake.x = fraction(flake.x / DECK_WIDTH + 0.381f) * DECK_WIDTH;
            }
            CCPoint const center(flake.x + std::sin(m_snowTime * 0.8f + flake.phase) * 10.f, flake.y);
            float const edge = std::min({ center.x, DECK_WIDTH - center.x, center.y, DECK_HEIGHT - center.y });
            float const visible = std::clamp((edge - 4.f) / EDGE, 0.f, 1.f);
            int const alpha = static_cast<int>((70.f + flake.size * 26.f) * visible);
            if (alpha <= 2) {
                continue;
            }
            if (flake.size < 2.8f) {
                m_snow->drawCircle(center, flake.size, color4(255, 255, 255, alpha), 0.f, color4(0, 0, 0, 0), 12);
                continue;
            }
            // the nearest flakes are close enough to show their six arms, slowly turning
            float const reach = flake.size * 1.9f;
            for (int arm = 0; arm < 3; ++arm) {
                float const angle = flake.phase + m_snowTime * 0.5f + static_cast<float>(arm) * TURN / 6.f;
                CCPoint const tip(std::cos(angle) * reach, std::sin(angle) * reach);
                m_snow->drawSegment(
                    CCPoint(center.x - tip.x, center.y - tip.y),
                    CCPoint(center.x + tip.x, center.y + tip.y),
                    0.6f,
                    color4(255, 255, 255, alpha)
                );
            }
        }
    }

    void AfterflowOverlay::animTick(float dt) {
        if (!m_isOpen) {
            return;
        }
        dt = std::min(dt, 0.05f);
        stepSnow(dt);

        if (getUIGlass()) {
            // the panel is open all the time in this tick, so a build that failed once (the
            // first tick of a launch can run before there is anything to link against) gets
            // its throttled retry from here as well
            glass::requestPrograms();
            // the deck is drawn with the classic alphas until the shaders exist, so the surface
            // that picked those is rebuilt the moment they arrive and the panel turns to glass
            if (glassIsLive() && !m_glassSurfacePainted) {
                glass::notePainted(m_glassSurfacePainted, m_glassBackdropPainted);
                rebuildDeck();
            }
            // and a deck that was built before its backdrop was grabbed is rebuilt once the
            // backdrop lands, so the first open of a launch ends up frosted without a reopen
            else if (glass::surfaceNeedsRebuild()) {
                glass::notePainted(m_glassSurfacePainted, m_glassBackdropPainted);
                rebuildDeck();
            }
            // in a level the menu recapture below never runs, so a backdrop that was
            // still missing when the programs landed would wait until the next open;
            // grab it from here instead, throttled while captures keep failing
            if (glassIsLive() && !glass::hasBackdrop()) {
                m_backdropRetryTimer += dt;
                if (m_backdropRetryTimer >= 0.5f) {
                    m_backdropRetryTimer = 0.f;
                    glass::captureBackdropWhenReady(this);
                }
            }
            else {
                m_backdropRetryTimer = 0.f;
            }
            glass::step(std::min(dt, 1.f / 60.f));
            if (!isMobileHost() && m_deck) {
                glass::steerLight(
                    geode::cocos::getMousePos(),
                    m_deck->convertToWorldSpace(CCPoint(DECK_WIDTH * 0.5f, DECK_HEIGHT * 0.5f)),
                    dt
                );
            }
            // the game does not change behind the panel in a level, so the frosted backdrop only refreshes in menus
            if (auto* manager = GameManager::get(); manager && !manager->m_playLayer) {
                glass::g_liveTimer += dt;
                float const backdropInterval = isMobileHost() ? (1.f / 8.f) : (1.f / 15.f);
                if (glass::g_liveTimer >= backdropInterval) {
                    glass::g_liveTimer = 0.f;
                    glass::captureBackdrop(this);
                }
            }
        }

        if (m_logFlashT > 0.f) {
            m_logFlashT = std::max(0.f, m_logFlashT - dt);
            // the flash decays every tick, so the highlight has to redraw every tick too
            if (m_activeTab == 0 && m_logHighlight) {
                drawLogPaneDecor();
            }
        }

        int const activeSlot = tabSlotOfId(m_activeTab);
        int const pressedSlot = (m_pressedTarget == HitTarget::Tab && m_pressedStageSlot >= 0)
            ? m_pressedStageSlot
            : -1;
        bool tabVisualsDirty = false;
        for (int slot = 0; slot < TAB_COUNT; ++slot) {
            float const target = slot == activeSlot ? 1.f : (slot == pressedSlot ? 0.35f : 0.f);
            if (m_tabSlotMix[slot] < 0.f) {
                m_tabSlotMix[slot] = target;
            }
            float const diff = target - m_tabSlotMix[slot];
            if (std::abs(diff) > 0.002f) {
                // keep the blend inside its range even after a long stalled frame
                float const blend = 1.f - std::exp(-16.f * dt);
                m_tabSlotMix[slot] += diff * std::clamp(blend, 0.f, 1.f);
                if (std::abs(target - m_tabSlotMix[slot]) < 0.004f) {
                    m_tabSlotMix[slot] = target;
                }
                tabVisualsDirty = true;
            }
            else if (m_tabSlotMix[slot] != target) {
                m_tabSlotMix[slot] = target;
                tabVisualsDirty = true;
            }
        }
        if (tabVisualsDirty) {
            updateTabSlotVisuals();
        }

        bool indicatorDirty = false;
        if (!m_tabDragActive && m_tabIndY >= 0.f) {
            float const target = m_tabIndCenterTarget;
            if (std::abs(target - m_tabIndY) > 0.02f || std::abs(m_tabIndVel) > 0.4f) {
                // slightly underdamped spring: a quick glide with a tiny settle, never a wedge
                constexpr float stiffness = 260.f;
                constexpr float damping = 26.f;
                int const steps = std::max(1, static_cast<int>(std::ceil(dt / (1.f / 120.f))));
                float const h = dt / static_cast<float>(steps);
                for (int step = 0; step < steps; ++step) {
                    float const accel = (target - m_tabIndY) * stiffness - m_tabIndVel * damping;
                    m_tabIndVel += accel * h;
                    m_tabIndY += m_tabIndVel * h;
                }
                if (std::abs(target - m_tabIndY) < 0.05f && std::abs(m_tabIndVel) < 0.8f) {
                    m_tabIndY = target;
                    m_tabIndVel = 0.f;
                }
                indicatorDirty = true;
            }
            else if (m_tabIndY != target) {
                m_tabIndY = target;
                m_tabIndVel = 0.f;
                indicatorDirty = true;
            }
        }
        float const grabTarget = (m_tabDragActive
            || (m_pressedTarget == HitTarget::Tab
                && m_pressedStageSlot >= 0
                && m_pressedStageSlot == activeSlot))
            ? 1.f
            : 0.f;
        if (std::abs(m_tabGrab - grabTarget) > 0.002f) {
            float const blend = 1.f - std::exp(-22.f * dt);
            m_tabGrab += (grabTarget - m_tabGrab) * std::clamp(blend, 0.f, 1.f);
            if (std::abs(grabTarget - m_tabGrab) < 0.004f) {
                m_tabGrab = grabTarget;
            }
            indicatorDirty = true;
        }
        if (indicatorDirty) {
            drawTabIndicator();
        }

        // stage bars snap to their exact value in refresh(); there is no bar tween to step
        bool barsMoving = false;
        bool stageSelMoving = false;
        if (m_activeTab == 1 && m_stageSelW > 0.f && m_stageSelSlot >= 0) {
            float const dx = m_stageSelTargetX - m_stageSelX;
            float const dw = m_stageSelTargetW - m_stageSelW;
            if (std::abs(dx) > 0.05f || std::abs(dw) > 0.05f) {
                // critically damped glide, no overshoot or pop
                float const k = 1.f - std::exp(-18.f * dt);
                m_stageSelX += dx * k;
                m_stageSelW += dw * k;
                if (std::abs(m_stageSelTargetX - m_stageSelX) < 0.08f
                    && std::abs(m_stageSelTargetW - m_stageSelW) < 0.08f) {
                    m_stageSelX = m_stageSelTargetX;
                    m_stageSelW = m_stageSelTargetW;
                }
                stageSelMoving = true;
            }
        }
        if (m_activeTab == 1 && (stageSelMoving || (barsMoving && !m_draggingSlider))) {
            refresh();
        }

        tutorialFrame(dt);
    }

    void AfterflowOverlay::beginTickEdit(int row) {
        // typing into a tick field must not also feed an armed stage-key capture
        cancelStageKeyCapture();
        if (row < 0 || row > 1 || !m_tickInputs[row] || !customStageFor(state.stageIndex)) {
            return;
        }
        m_editingRow = row;
        m_suppressTickInput = true;
        m_tickInputs[row]->setString("");
        m_suppressTickInput = false;
        m_tickInputs[row]->focus();
    }

    void AfterflowOverlay::beginStageRename() {
        cancelStageKeyCapture();
        if (!m_renameInput || !customStageFor(state.stageIndex)) {
            return;
        }
        m_editingRow = RENAME_ROW;
        m_renameInput->focus();
        g_textInputFocused = true;
    }

    void AfterflowOverlay::endTickEdit() {
        if (m_editingRow == RENAME_ROW && m_renameInput) {
            m_renameInput->unfocus();
        }
        if (m_editingRow >= 0 && m_editingRow < 2 && m_tickInputs[m_editingRow]) {
            m_tickInputs[m_editingRow]->unfocus();
        }
        m_editingRow = -1;
        g_textInputFocused = false;
    }

    void AfterflowOverlay::onTickInput(int row, std::string const& text) {
        if (m_suppressTickInput || row < 0 || row > 1) {
            return;
        }
        auto* custom = customStageFor(state.stageIndex);
        if (!custom || text.empty()) {
            return;
        }
        if (m_editingRow < 0) {
            m_editingRow = row;
        }
        int raw = std::atoi(text.c_str());
        int value = clampCustomTicks(raw);
        if (raw > CUSTOM_TICKS_MAX && m_tickInputs[row]) {
            m_suppressTickInput = true;
            m_tickInputs[row]->setString(fmt::format("{}", value));
            m_suppressTickInput = false;
        }
        int& ticks = row == 0 ? custom->ticksAll : custom->ticksWave;
        if (ticks == value) {
            return;
        }
        ticks = value;
        saveCustomStages();
        setStageIndex(state.stageIndex);
        m_barShown[row] = static_cast<float>(value);
    }

    void AfterflowOverlay::setSliderFromX(float x) {
        auto* custom = customStageFor(state.stageIndex);
        if (!custom || m_sliderRow < 0 || m_sliderRow > 1) {
            return;
        }
        float ratio = std::clamp((x - STAGE_BAR_X) / STAGE_BAR_WIDTH, 0.f, 1.f);
        int value = clampCustomTicks(static_cast<int>(std::lround(
            static_cast<float>(CUSTOM_TICKS_MIN) + ratio * static_cast<float>(CUSTOM_TICKS_MAX - CUSTOM_TICKS_MIN)
        )));
        int& ticks = m_sliderRow == 0 ? custom->ticksAll : custom->ticksWave;
        if (ticks == value) {
            return;
        }
        ticks = value;
        setStageIndex(state.stageIndex);
    }

    AfterflowOverlay::HitTarget AfterflowOverlay::hitTest(CCPoint const& point, int* stageSlot) const {
        if (logoRect().containsPoint(point)) {
            return HitTarget::Logo;
        }
        if (point.x >= 8.f && point.x <= 8.f + TAB_SLOT_WIDTH) {
            float const railBottom = tabSlotCenterY(TAB_COUNT - 1) - TAB_SLOT_STEP * 0.5f;
            float const railTop = tabSlotCenterY(0) + TAB_SLOT_STEP * 0.5f;
            if (point.y >= railBottom && point.y <= railTop) {
                // same nearest-centre mapping as the drag scrubber, so tap and drag
                // agree on every slot boundary
                int const slot = tabSlotAtY(point.y);
                if (stageSlot) { *stageSlot = slot; }
                return HitTarget::Tab;
            }
        }
        if (m_activeTab == 4) {
            for (int index = 0; index < ORB_CONFIG_COUNT; ++index) {
                for (int which = 0; which < 4; ++which) {
                    if (orbTileStepRect(index, which).containsPoint(point)) {
                        if (stageSlot) { *stageSlot = index * 4 + which; }
                        return HitTarget::OrbWindow;
                    }
                }
                if (orbTileCellRect(index).containsPoint(point)) {
                    if (stageSlot) { *stageSlot = index; }
                    return HitTarget::OrbToggle;
                }
            }
            if (orbTilesAutoRect().containsPoint(point)) {
                return HitTarget::OrbAuto;
            }
        }
        if (m_activeTab == 3) {
            for (int index = 0; index < MODE_TICK_COUNT; ++index) {
                for (int which = 0; which < 4; ++which) {
                    if (modeTickStepRect(index, which).containsPoint(point)) {
                        if (stageSlot) { *stageSlot = index * 4 + which; }
                        return HitTarget::ModeTick;
                    }
                }
                if (modeTickCellRect(index).containsPoint(point)) {
                    if (stageSlot) { *stageSlot = index; }
                    return HitTarget::ModeTickReset;
                }
            }
            if (modeTicksAutoRect().containsPoint(point)) {
                return HitTarget::ModeTicksAuto;
            }
        }
        if (m_activeTab == 2 && creditsRect().containsPoint(point)) {
            return HitTarget::Credits;
        }
        if (m_activeTab == 2) {
            if (m_terminalButton && isMobileHost() && terminalRect().containsPoint(point) && m_terminalButton->isVisible()) {
                return HitTarget::Terminal;
            }
            if (isMobileHost() && shadowToggleRect().containsPoint(point)) {
                if (stageSlot) { *stageSlot = 4; }
                return HitTarget::SettingsRow;
            }
            for (int index = 0; index < THEME_COUNT; ++index) {
                if (swatchRect(index).containsPoint(point)) {
                    if (stageSlot) { *stageSlot = index; }
                    return HitTarget::Theme;
                }
            }
            for (int cell = 0; cell < SETTINGS_STEP_CELL_COUNT; ++cell) {
                for (int which = 0; which < 2; ++which) {
                    if (settingsStepRect(cell, which == 1).containsPoint(point)) {
                        if (stageSlot) { *stageSlot = cell * 2 + which; }
                        return HitTarget::SettingsStep;
                    }
                }
            }
            for (int cell = 0; cell < SETTINGS_CELL_COUNT; ++cell) {
                if (settingsCellRect(cell).containsPoint(point)) {
                    if (stageSlot) { *stageSlot = cell; }
                    return HitTarget::SettingsRow;
                }
            }
        }
        if (m_activeTab == 2) {
            if (modListRect().containsPoint(point)) {
                if (stageSlot) { *stageSlot = 5; }
                return HitTarget::SettingsRow;
            }
            if (configButtonRect(0).containsPoint(point)) {
                if (stageSlot) { *stageSlot = 0; }
                return HitTarget::ImportConfig;
            }
            if (configButtonRect(1).containsPoint(point)) {
                if (stageSlot) { *stageSlot = 1; }
                return HitTarget::ExportConfig;
            }
            if (configButtonRect(2).containsPoint(point)) {
                if (stageSlot) { *stageSlot = 2; }
                return HitTarget::ReplayTutorial;
            }
            if (configButtonRect(3).containsPoint(point)) {
                if (stageSlot) { *stageSlot = 3; }
                return HitTarget::CheckUpdates;
            }
        }
        if (CCRect(DISMISS_X, DISMISS_Y, DISMISS_WIDTH, DISMISS_HEIGHT).containsPoint(point)) {
            return HitTarget::Dismiss;
        }
        if (m_activeTab == 0 && logExpandRect().containsPoint(point)) {
            return HitTarget::LogExpand;
        }
        if (m_activeTab == 0 && CCRect(COPY_X, COPY_Y, COPY_WIDTH, COPY_HEIGHT).containsPoint(point)) {
            return HitTarget::CopyLog;
        }
        if (m_activeTab == 0 && logPaneRect().containsPoint(point)) {
            return HitTarget::LogPane;
        }
        if (m_activeTab == 1) {
            for (int index = 0; index < stageTotalCount(); ++index) {
                if (stageSlotRect(index).containsPoint(point)) {
                    if (stageSlot) {
                        *stageSlot = index;
                    }
                    return HitTarget::StageSlot;
                }
            }
        }
        if (m_activeTab == 2 && creditsRect().containsPoint(point)) {
            return HitTarget::Credits;
        }
        if (m_activeTab == 1) {
            if (desktopControlsActive() && stageKeyRect().containsPoint(point)) {
                return HitTarget::StageKey;
            }
            if (customAddRect().containsPoint(point)) {
                return HitTarget::StageAdd;
            }
            if (customStageFor(state.stageIndex)) {
                if (stageRenameRect().containsPoint(point)) {
                    if (stageSlot) { *stageSlot = RENAME_ROW; }
                    return HitTarget::StageRename;
                }
                if (customRemoveRect().containsPoint(point)) {
                    return HitTarget::CustomRemove;
                }
                for (int row = 0; row < 2; ++row) {
                    if (tickValueRect(row).containsPoint(point)) {
                        if (stageSlot) { *stageSlot = row; }
                        return HitTarget::TickField;
                    }
                }
                for (int row = 0; row < 2; ++row) {
                    if (tickSliderRect(row).containsPoint(point)) {
                        if (stageSlot) { *stageSlot = row; }
                        return HitTarget::TickSlider;
                    }
                }
                for (int row = 0; row < 2; ++row) {
                    for (int which = 0; which < 4; ++which) {
                        if (tickButtonRect(row, which).containsPoint(point)) {
                            if (stageSlot) { *stageSlot = row * 4 + which; }
                            return HitTarget::TickAdjust;
                        }
                    }
                }
            }
        }
        // the footer strip is tab-independent: the terminal shortcut sits under the
        // card on every page
        if (m_terminalButton && m_terminalButton->isVisible() && CCRect(TERMINAL_X, TERMINAL_Y, TERMINAL_WIDTH, TERMINAL_HEIGHT).containsPoint(point)) {
            return HitTarget::Terminal;
        }
        return HitTarget::None;
    }

    CCNode* AfterflowOverlay::nodeForTarget(HitTarget target) const {
        switch (target) {
            case HitTarget::Dismiss: return m_dismissButton;
            case HitTarget::StageBack: return m_stageBackButton;
            case HitTarget::StageForward: return m_stageForwardButton;
            case HitTarget::CopyLog: return m_copyButton;
            case HitTarget::LogExpand: return m_logExpandButton;
            case HitTarget::Terminal: return m_terminalButton;
            case HitTarget::ImportConfig: return m_importButton;
            case HitTarget::ExportConfig: return m_exportButton;
            case HitTarget::ReplayTutorial: return m_tutorialButton;
            case HitTarget::CheckUpdates: return m_updateButton;
            case HitTarget::Credits: return m_creditsButton;
            case HitTarget::Tab:
                // the pill/grab highlight is the tab press feedback; scaling the whole
                // slot node read as a scale pop, so the rail no longer squashes
                return nullptr;
            default: return nullptr;
        }
    }

    void AfterflowOverlay::pressTarget(HitTarget target) {
        m_pressedNode = nodeForTarget(target);
        if (m_pressedNode) {
            m_pressedNode->stopAllActions();
            m_pressedNode->runAction(CCEaseOut::create(CCScaleTo::create(0.05f, 0.94f), 2.f));
        }
    }

    void AfterflowOverlay::restorePressed() {
        glass::release();
        if (m_pressedNode) {
            m_pressedNode->stopAllActions();
            m_pressedNode->runAction(CCEaseOut::create(CCScaleTo::create(0.09f, 1.f), 2.f));
            m_pressedNode = nullptr;
        }
    }

    void AfterflowOverlay::performTarget(HitTarget target) {
        if (target == HitTarget::Tab) {
            if (m_pressedStageSlot >= 0 && m_pressedStageSlot < TAB_COUNT) {
                m_activeTab = m_tabOrder[m_pressedStageSlot];
                applyTab();
                refresh();
            }
            return;
        }

        if (target == HitTarget::Theme) {
            if (m_pressedStageSlot >= 0 && m_pressedStageSlot < THEME_COUNT) {
                applyTheme(m_pressedStageSlot);
            }
            return;
        }

        if (target == HitTarget::ImportConfig) {
            importConfig();
            return;
        }

        if (target == HitTarget::ExportConfig) {
            exportConfig();
            return;
        }

        if (target == HitTarget::ModeTick) {
            static int const modeDeltas[4] = { -5, 5, -1, 1 };
            int const index = m_pressedStageSlot / 4;
            int const which = m_pressedStageSlot % 4;
            if (index < 0 || index >= MODE_TICK_COUNT || which < 0 || which >= 4) {
                refresh();
                return;
            }
            if (index == 4) {
                // wave ignores per-mode overrides in the input path; its tile shows the
                // stage wave ticks, so the steppers have nothing to write
                refresh();
                return;
            }
            // step from the value actually in effect, not the raw stored override, so a
            // tile showing the stage ticks moves by the delta the user tapped
            int const before = effectiveModeTicks(index);
            int const next = clampModeTicks(before + modeDeltas[which]);
            setModeTicksAt(index, next);
            refresh();
            return;
        }

        if (target == HitTarget::ModeTickReset) {
            setModeTicksAt(m_pressedStageSlot, 0);
            refresh();
            return;
        }

        if (target == HitTarget::ModeTicksAuto) {
            clearModeTicks();
            refresh();
            return;
        }

        if (target == HitTarget::OrbWindow) {
            static int const orbDeltas[4] = { -5, 5, -1, 1 };
            int const index = m_pressedStageSlot / 4;
            int const which = m_pressedStageSlot % 4;
            if (index < 0 || index >= ORB_CONFIG_COUNT || which < 0 || which >= 4) {
                refresh();
                return;
            }
            int const before = orbWindowOffsetAt(index);
            setOrbWindowOffsetAt(index, clampOrbOffset(before + orbDeltas[which]));
            refresh();
            return;
        }

        if (target == HitTarget::OrbToggle) {
            if (m_pressedStageSlot >= 0 && m_pressedStageSlot < ORB_CONFIG_COUNT) {
                setOrbEnabledAt(m_pressedStageSlot, !orbEnabledAt(m_pressedStageSlot));
            }
            refresh();
            return;
        }

        if (target == HitTarget::OrbAuto) {
            clearOrbOffsets();
            refresh();
            return;
        }

        if (target == HitTarget::ReplayTutorial) {
            startTutorial();
            return;
        }

        if (target == HitTarget::Credits) {
            buildCreditsLayer();
            return;
        }

        if (target == HitTarget::LogExpand) {
            buildLogLayer();
            return;
        }

        if (target == HitTarget::SettingsStep) {
            int const slot = m_pressedStageSlot;
            if (slot >= 0 && slot < 4) {
                int const cell = slot / 2;
                bool const plus = (slot % 2) == 1;
                char const* key = cell == 0 ? "ui-panel-scale" : "ui-font-scale";
                double const low = cell == 0 ? PANEL_SCALE_MIN : FONT_SCALE_MIN;
                double const high = cell == 0 ? PANEL_SCALE_MAX : FONT_SCALE_MAX;
                double value = Mod::get()->getSettingValue<double>(key) + (plus ? 0.05 : -0.05);
                value = std::round(std::clamp(value, low, high) * 100.0) / 100.0;
                Mod::get()->setSettingValue<double>(key, value);
                // the scale listeners queue the rebuild; an explicit one here doubled it
            }
            return;
        }

        if (target == HitTarget::SettingsRow) {
            int const cell = m_pressedStageSlot;
            if (cell == 2) {
                // cycle classic -> glass -> frosted. write ui-glass FIRST:
                // its listener derives an implied style and rewrites ui-style, so
                // writing ui-style last is what makes the chosen style stick (the
                // old order let the listener overwrite it back, freezing the cycle)
                UiStyle const current = uiStyle();
                UiStyle const next = current == UiStyle::Classic ? UiStyle::Glass
                    : current == UiStyle::Glass ? UiStyle::Frosted : UiStyle::Classic;
                Mod::get()->setSettingValue<bool>("ui-glass", next != UiStyle::Classic);
                Mod::get()->setSettingValue<std::string>("ui-style", uiStyleName(next));
            }
            else if (cell == 3) {
                int const next = (uiLanguage() + 1) % LANG_COUNT;
                Mod::get()->setSettingValue<std::string>("ui-language", uiLanguageName(next));
            }
            else if (cell == 4) {
                bool const next = !Mod::get()->getSettingValue<bool>("mobile-shadow-toggle");
                Mod::get()->setSettingValue<bool>("mobile-shadow-toggle", next);
            }
            else if (cell == 5) {
                toggleModListEntry();
            }
            return;
        }

        switch (target) {
            case HitTarget::StageAdd: {
                loadCustomStages();
                if (static_cast<int>(g_customStages.size()) < CUSTOM_STAGE_LIMIT) {
                    int copyAll = state.isEnabled ? state.ticksAllModes : 8;
                    int copyWave = state.isEnabled ? state.ticksWaveMode : 8;
                    g_customStages.push_back({ clampCustomTicks(copyAll), clampCustomTicks(copyWave) });
                    saveCustomStages();
                    rebuildDeck();
                    setStageIndex(STAGE_TABLE_SIZE + static_cast<int>(g_customStages.size()) - 1);
                }
                break;
            }
            case HitTarget::CustomRemove: {
                loadCustomStages();
                int custom = state.stageIndex - STAGE_TABLE_SIZE;
                if (custom >= 0 && custom < static_cast<int>(g_customStages.size())) {
                    g_customStages.erase(g_customStages.begin() + custom);
                    saveCustomStages();
                    int nextIndex = custom > 0 ? STAGE_TABLE_SIZE + custom - 1 : STAGE_TABLE_SIZE - 2;
                    rebuildDeck();
                    setStageIndex(nextIndex);
                }
                break;
            }
            case HitTarget::StageKey:
                beginStageKeyCapture();
                break;
            case HitTarget::Logo:
                startTutorial();
                break;
            case HitTarget::CheckUpdates:
                checkForUpdatesNow();
                break;
            case HitTarget::TutorialSkip:
            case HitTarget::TutorialNext:
            case HitTarget::TutorialStyleClassic:
            case HitTarget::TutorialStyleGlass:
            case HitTarget::TutorialStyleFrosted:
                break;
            case HitTarget::StageRename:
                beginStageRename();
                break;
            case HitTarget::TickField: {
                beginTickEdit(m_pressedStageSlot);
                break;
            }
            case HitTarget::TickSlider:
                break;
            case HitTarget::TickAdjust: {
                if (auto* custom = customStageFor(state.stageIndex)) {
                    static int const deltas[4] = { -5, -1, 1, 5 };
                    int row = m_pressedStageSlot / 4;
                    int which = m_pressedStageSlot % 4;
                    if (row >= 0 && row < 2 && which >= 0 && which < 4) {
                        int& ticks = row == 0 ? custom->ticksAll : custom->ticksWave;
                        ticks = clampCustomTicks(ticks + deltas[which]);
                        saveCustomStages();
                        setStageIndex(state.stageIndex);
                        refresh();
                        m_barShown[row] = static_cast<float>(ticks);
                    }
                }
                break;
            }
            case HitTarget::Dismiss:
                closePanel();
                break;
            case HitTarget::CopyLog:
                copyLog();
                break;
            case HitTarget::Terminal:
                toggleTerminal();
                closePanel();
                break;
            case HitTarget::StageSlot:
                setStageIndex(m_pressedStageSlot);
                break;
            default:
                break;
        }
    }

    void AfterflowOverlay::toggleModListEntry() {
        bool const hide = !isHiddenFromModList();
        if (hide && !canOpenPanel()) {
            setConfigStatus(tr(isMobileHost() ? "turn on a panel button first" : "set a panel key first"), false);
            return;
        }
        Mod::get()->setSavedValue(HIDE_FROM_MOD_LIST, hide);
        (void)Mod::get()->saveData();
        refresh();
        if (hide) {
            auto const wayIn = isMobileHost() ? tr("the afterflow button") : panelKey();
            AfterflowAlert::open(
                tr("hidden from the mod list"),
                trFormat(tr("afterflow keeps working. to show it again, open this panel with {0} and tap geode mod list in settings."), wayIn),
                tr("ok")
            );
        }
    }

    void AfterflowOverlay::setConfigStatus(std::string const& text, bool ok, float seconds) {
        if (!m_configStatusLabel) {
            return;
        }
        m_configStatusLabel->stopAllActions();
        m_configStatusLabel->setString(uiText(text).c_str());
        m_configStatusLabel->setScale(SETTINGS_NAME_SCALE * getUIFontScale());
        fitLabelToWidth(m_configStatusLabel, 250.f);
        m_configStatusLabel->setColor(ok ? accentColor() : warningColor());
        m_configStatusLabel->setOpacity(255);
        m_configStatusLabel->runAction(CCSequence::create(
            CCDelayTime::create(seconds),
            CallFuncExt::create([this] {
                if (m_configStatusLabel) {
                    m_configStatusLabel->setString(uiText("").c_str());
                }
            }),
            nullptr
        ));
    }

    void AfterflowOverlay::exportConfig() {
        // the lists travel in the same form they are saved in, so import reuses the loaders
        loadCustomStages();
        loadModeTicks();
        loadOrbConfig();
        std::string const customStages = customStagesText();
        std::string modeTicks;
        for (int const ticks : g_modeTicks) {
            modeTicks += fmt::format("{}{}", modeTicks.empty() ? "" : ",", ticks);
        }
        std::string orbOffsets;
        int orbEnabled = 0;
        for (int index = 0; index < ORB_CONFIG_COUNT; ++index) {
            orbOffsets += fmt::format("{}{}", index > 0 ? "," : "", g_orbWindowOffsets[index]);
            orbEnabled |= g_orbTypeEnabled[index] ? (1 << index) : 0;
        }
        std::string text = fmt::format(
            "{{\"groundHorizonTicks\":{},\"waveHorizonTicks\":{},\"spamGapTicks\":{},"
            "\"autoReleaseWindowTicks\":{},\"orbWindowTicks\":{},\"shipMaxDelayTicks\":{},"
            "\"shipSpamGapTicks\":{},\"robotHoldTicks\":{},\"customStages\":\"{}\","
            "\"modeTicks\":\"{}\",\"orbOffsets\":\"{}\",\"orbEnabled\":{}}}",
            state.groundHorizonTicks,
            state.waveHorizonTicks,
            state.spamGapTicks,
            state.autoReleaseWindowTicks,
            state.orbWindowTicks,
            state.shipMaxDelayTicks,
            state.shipSpamGapTicks,
            robotHoldHistory.pick(20, 50),
            customStages,
            modeTicks,
            orbOffsets,
            orbEnabled
        );
        bool ok = geode::utils::clipboard::write(text.c_str());
        setConfigStatus(ok ? tr("exported to clipboard") : tr("export failed"), ok);
    }

    void AfterflowOverlay::importConfig() {
        std::string text = geode::utils::clipboard::read();
        if (text.empty()) {
            setConfigStatus(tr("clipboard is empty"), false);
            return;
        }
        if (text.find('{') == std::string::npos) {
            setConfigStatus(tr("clipboard is not a config"), false);
            return;
        }

        int value = 0;
        int applied = 0;
        if (jsonInt(text, "groundHorizonTicks", value)) {
            state.groundHorizonTicks = std::clamp(value, 48, 240);
            ++applied;
        }
        if (jsonInt(text, "waveHorizonTicks", value)) {
            state.waveHorizonTicks = std::clamp(value, 20, 160);
            ++applied;
        }
        if (jsonInt(text, "spamGapTicks", value)) {
            state.spamGapTicks = std::clamp(value, 4, 40);
            ++applied;
        }
        if (jsonInt(text, "autoReleaseWindowTicks", value)) {
            state.autoReleaseWindowTicks = std::clamp(value, 1, 32);
            ++applied;
        }
        if (jsonInt(text, "orbWindowTicks", value)) {
            state.orbWindowTicks = std::clamp(value, 1, 64);
            ++applied;
        }
        if (jsonInt(text, "shipMaxDelayTicks", value)) {
            state.shipMaxDelayTicks = std::clamp(value, 0, 16);
            ++applied;
        }
        if (jsonInt(text, "shipSpamGapTicks", value)) {
            state.shipSpamGapTicks = std::clamp(value, 2, 40);
            ++applied;
        }
        if (jsonInt(text, "robotHoldTicks", value)) {
            robotHoldHistory.add(std::clamp(value, 1, 200));
            ++applied;
        }

        // the loaders clamp whatever they read, and saving again stores the cleaned form
        std::string list;
        bool didImportStages = false;
        if (jsonString(text, "customStages", (std::string(STAGE_NAME_CHARS) + ":;").c_str(), list)) {
            Mod::get()->setSavedValue<std::string>("custom-stages", list);
            g_customStagesLoaded = false;
            loadCustomStages();
            saveCustomStages();
            didImportStages = true;
            ++applied;
        }
        if (jsonString(text, "modeTicks", "0123456789,", list)) {
            Mod::get()->setSavedValue<std::string>("mode-ticks", list);
            g_modeTicksLoaded = false;
            loadModeTicks();
            saveModeTicks();
            ++applied;
        }
        bool didImportOrbs = false;
        if (jsonString(text, "orbOffsets", "-0123456789,", list)) {
            Mod::get()->setSavedValue<std::string>("orb-offsets", list);
            didImportOrbs = true;
            ++applied;
        }
        if (jsonInt(text, "orbEnabled", value)) {
            Mod::get()->setSavedValue<int>("orb-enabled", value);
            didImportOrbs = true;
            ++applied;
        }
        if (didImportOrbs) {
            g_orbConfigLoaded = false;
            loadOrbConfig();
            saveOrbConfig();
        }

        if (applied == 0) {
            setConfigStatus(tr("no known keys found"), false);
            return;
        }
        saveImportedTuning();
        if (didImportStages) {
            // the stage strip has one slot per stage, and the active stage may be gone or changed.
            // this replaces the status label, so it has to happen before the status is shown
            rebuildDeck();
            setStageIndex(std::min(state.stageIndex, stageTotalCount() - 1));
        }

        setConfigStatus(trFormat(tr("imported {0} values"), applied), true);
        refresh();
    }

    std::vector<int>& AfterflowOverlay::modeSlots() {
    if (!m_modeSlotsLoaded) {
        m_modeSlotsLoaded = true;
        m_modeSlots.clear();
        std::string raw = Mod::get()->getSavedValue<std::string>("mode-slots", "");
        std::string piece;
        for (size_t index = 0; index <= raw.size(); ++index) {
            if (index == raw.size() || raw[index] == ',') {
                if (!piece.empty()) {
                    int value = 0;
                    for (size_t d = 0; d < piece.size(); ++d) {
                        char c = piece[d];
                        if (c >= '0' && c <= '9') { if (value <= 100000) { value = value * 10 + (c - '0'); } }
                    }
                    // a hand-edited save must not grow the strip without bound: there are
                    // only MODE_ICON_COUNT modes, so anything past that is dropped
                    if (static_cast<int>(m_modeSlots.size()) < MODE_ICON_COUNT) {
                        m_modeSlots.push_back(std::clamp(value, 0, MODE_TICK_COUNT - 1));
                    }
                }
                piece.clear();
            } else {
                piece += raw[index];
            }
        }
        if (m_modeSlots.empty()) {
            m_modeSlots = { 0, 1, 2, 3, 4, 5, 6, 7 };
        }
    }
    return m_modeSlots;
    }

    void AfterflowOverlay::saveModeSlots() {
    std::string raw;
    for (size_t index = 0; index < m_modeSlots.size(); ++index) {
        if (index > 0) { raw += ','; }
        raw += std::to_string(m_modeSlots[index]);
    }
    Mod::get()->setSavedValue<std::string>("mode-slots", raw);
    (void)Mod::get()->saveData();
    }

    void AfterflowOverlay::updateModeIcons() {
        if (!m_modeIconContainer) {
            return;
        }
        m_modeIconContainer->removeAllChildrenWithCleanup(true);
        m_modeIcons.clear();

        if (auto* iconBack = makeDrawNode()) {
            int slotCount = static_cast<int>(modeSlots().size());
            for (int index = 0; index <= slotCount; ++index) {
                bool isAdd = index == slotCount;
                drawCurvedRect(
                    iconBack,
                    CCRect(
                        MODE_ICON_STEP * static_cast<float>(index) + 3.f,
                        -MODE_ICON_SIZE * 0.5f - 4.f,
                        MODE_ICON_STEP - 6.f,
                        MODE_ICON_SIZE + 8.f
                    ),
                    5.f,
                    panelTint(isAdd ? 6 : 12),
                    color4(0, 0, 0, 0),
                    0.f
                );
            }
            m_modeIconContainer->addChild(iconBack, -1);
        }

        auto* manager = GameManager::get();
        if (!manager) {
            return;
        }

        int const frames[8] = {
            manager->getPlayerFrame(),
            manager->getPlayerShip(),
            manager->getPlayerBall(),
            manager->getPlayerBird(),
            manager->getPlayerDart(),
            manager->getPlayerRobot(),
            manager->getPlayerSpider(),
            manager->getPlayerSwing(),
        };
        IconType const types[8] = {
            IconType::Cube, IconType::Ship, IconType::Ball, IconType::Ufo,
            IconType::Wave, IconType::Robot, IconType::Spider, IconType::Swing,
        };
        ccColor3B primary = manager->colorForIdx(manager->getPlayerColor());
        ccColor3B secondary = manager->colorForIdx(manager->getPlayerColor2());

        float baseScale = MODE_ICON_SIZE / 40.f;
        auto& slots = modeSlots();
        m_modeIcons.assign(slots.size(), nullptr);
        for (int index = 0; index < static_cast<int>(slots.size()); ++index) {
            int mode = std::clamp(slots[index], 0, 7);
            auto* icon = SimplePlayer::create(1);
            if (!icon) {
                continue;
            }
            icon->updatePlayerFrame(frames[mode], types[mode]);
            icon->setColors(primary, secondary);
            icon->setAnchorPoint(CCPoint(0.5f, 0.5f));
            icon->setScale(baseScale);
            icon->setOpacity(110);
            icon->setPosition(CCPoint(MODE_ICON_STEP * (static_cast<float>(index) + 0.5f), 0.f));
            m_modeIconContainer->addChild(icon);
            m_modeIcons[index] = icon;
        }

        if (auto* plus = makeLabel("+", false, 0.62f, accentColor())) {
            plus->setAnchorPoint(CCPoint(0.5f, 0.5f));
            plus->setPosition(CCPoint(MODE_ICON_STEP * (static_cast<float>(slots.size()) + 0.5f), 0.f));
            m_modeIconContainer->addChild(plus, 2);
        }
    }

    void AfterflowOverlay::copyLog() {
        auto logs = recentLogSnapshot().lines;
        std::string text;
        for (auto const& line : logs) {
            text += line;
            text += '\n';
        }
        if (text.empty()) {
            text = "no afterflow activity yet\n";
        }
        bool didCopy = geode::utils::clipboard::write(text.c_str());
        if (m_copyLabel) {
            // the feedback word is wider than "copy" in every language: reset to the
            // button's built scale, swap the text, then fit it back inside the button
            auto fitCopyLabel = [this](std::string const& word) {
                m_copyLabel->setScale(0.60f * getUIFontScale());
                m_copyLabel->setString(uiText(word).c_str());
                fitLabelToWidth(m_copyLabel, COPY_WIDTH - 12.f);
            };
            m_copyLabel->stopAllActions();
            fitCopyLabel(tr(didCopy ? "copied" : "failed"));
            m_copyLabel->runAction(CCSequence::create(
                CCDelayTime::create(1.2f),
                CallFuncExt::create([this, fitCopyLabel] {
                    if (m_copyLabel) {
                        fitCopyLabel(tr("copy"));
                    }
                }),
                nullptr
            ));
        }
    }

    void AfterflowOverlay::beginStageKeyCapture() {
        if (stageKeySetting(state.stageIndex).empty()) {
            return;
        }
        endTickEdit();
        restorePressed();
        g_stageKeyCapture = true;
        say("waiting for key press...");
        refresh();
    }

    void AfterflowOverlay::cancelStageKeyCapture() {
        if (!g_stageKeyCapture) {
            return;
        }
        g_stageKeyCapture = false;
        say("key capture cancelled");
        refresh();
    }

    void AfterflowOverlay::applyStageKey(Keybind const& keybind, bool clear) {
        auto settingName = stageKeySetting(state.stageIndex);
        auto stageTitle = stageTitleAt(state.stageIndex);
        g_stageKeyCapture = false;
        if (settingName.empty()) {
            refresh();
            return;
        }
        std::vector<Keybind> bindings;
        if (!clear) {
            bindings.push_back(keybind);
        }
        if (auto setting = geode::cast::typeinfo_pointer_cast<KeybindSettingV3>(Mod::get()->getSetting(settingName))) {
            setting->setValue(bindings);
        }
        (void)Mod::get()->saveData();
        if (clear) {
            say("{} key cleared", stageTitle);
        }
        else {
            say("{} -> {}", lowercaseText(keybind.toString()), stageTitle);
        }
        refresh();
    }

    // the level on screen, or null when there is none or it is on its way out. isRunning() cannot
    // answer this: pauseGame() runs the layer's onExit, so a paused level never counts as running
    PlayLayer* levelOnScreen() {
        auto* manager = GameManager::get();
        auto* gameLayer = manager ? manager->m_playLayer : nullptr;
        auto* scene = CCScene::get();
        for (CCNode* node = gameLayer; node; node = node->getParent()) {
            if (node == scene) {
                return gameLayer;
            }
        }
        return nullptr;
    }

    void AfterflowOverlay::pauseForPanel() {
        auto* gameLayer = levelOnScreen();
        if (!gameLayer) {
            m_didPauseForPanel = false;
            return;
        }
        if (gameLayer->m_isPaused) {
            // already paused. if a deferred resume from the last close is still pending
            // this pause is ours and the flag must survive a reopen inside that window,
            // or the next close would leave the game paused forever. a pause the user
            // opened themselves has no deferred resume pending and keeps the flag clear
            if (!m_resumeDeferred) {
                m_didPauseForPanel = false;
            }
            m_resumeDeferred = false;
            return;
        }
        gameLayer->pauseGame(false);
        // the game can refuse to pause, for example once the level is complete
        m_didPauseForPanel = gameLayer->m_isPaused;
        if (!m_didPauseForPanel) {
            return;
        }
        removePauseLayers();
        if (m_pauseRemovalScheduled) {
            return;
        }
        m_pauseRemovalScheduled = true;
        int const generation = m_resumeGeneration;
        runAction(CCSequence::create(
            CCDelayTime::create(0.12f),
            CallFuncExt::create([this, generation] {
                if (generation != m_resumeGeneration) {
                    return;
                }
                m_pauseRemovalScheduled = false;
                if (m_isOpen) {
                    removePauseLayers();
                }
            }),
            nullptr
        ));
    }

    void AfterflowOverlay::resumeFromPanel() {
        if (!m_didPauseForPanel) {
            return;
        }
        m_didPauseForPanel = false;
        auto* gameLayer = levelOnScreen();
        if (!gameLayer || !gameLayer->m_isPaused) {
            return;
        }
        gameLayer->resume();
        removePauseLayers();
    }

    void AfterflowOverlay::removePauseLayers() {
        auto* scene = CCScene::get();
        if (!scene) {
            return;
        }
        for (int attempt = 0; attempt < 4; ++attempt) {
            auto* pauseLayer = findDescendant<PauseLayer>(scene);
            if (!pauseLayer) {
                break;
            }
            pauseLayer->stopAllActions();
            pauseLayer->removeFromParentAndCleanup(true);
        }
    }

    // The overlay is a child of the scene it was built for. A scene can be torn down
    // without the director updating its running scene in the same frame, so walking a
    // scene's child array from a deferred callback can hit an array that is already
    // gone. We therefore remember the overlay we created and the scene it belongs to
    // instead of searching the scene for it.

    AfterflowOverlay* activeAfterflowOverlay() {
        if (!g_afterflowOverlay) {
            return nullptr;
        }
        // comparing the pointers is safe even when the scene was already destroyed
        if (g_afterflowOverlayScene != CCScene::get()) {
            return nullptr;
        }
        return g_afterflowOverlay;
    }

    void refreshMobileButtons() {
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->refreshLauncherVisibility();
        }
        auto* scene = CCScene::get();
        if (!scene) {
            return;
        }
        if (auto* pauseLayer = findDescendant<PauseLayer>(scene)) {
            if (auto* button = pauseLayer->getChildByID("afterflow-pause-button"_spr)) {
                button->setVisible(!mobileShadowToggleEnabled() && showPauseFloatingButton());
            }
        }
    }

    void enableAfterflowDesktopControls() {
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->enableDesktopControls();
        }
    }

    void detachAfterflowOverlay() {
        // operate on the stored overlay directly: during a scene transition the
        // scene check in activeAfterflowOverlay() would no-op exactly when detach
        // matters most (editor init), leaving the old overlay alive in the old scene
        if (g_afterflowOverlay) {
            g_afterflowOverlay->closePanel();
            g_afterflowOverlay->removeFromParentAndCleanup(true);
        }
        g_afterflowOverlay = nullptr;
        g_afterflowOverlayScene = nullptr;
    }

    void showPanelStatus(std::string const& text, bool ok, float seconds) {
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->setConfigStatus(text, ok, seconds);
        }
    }

    void refreshAfterflowOverlay() {
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->refresh();
        }
    }

    void buildAfterflowOverlay(CCScene* scene) {
        if (!scene) {
            return;
        }
        if (g_afterflowOverlay && g_afterflowOverlayScene == scene && g_afterflowOverlay->getParent() == scene) {
            return;
        }
        if (g_afterflowOverlay && g_afterflowOverlayScene != scene) {
            // previous scene's overlay: detach it instead of orphaning it with live
            // touch delegates and scheduler actions in the outgoing scene
            detachAfterflowOverlay();
        }
        if (editorSceneActive(scene)) {
            g_inEditor = true;
            return;
        }
        if (typeinfo_cast<CCTransitionScene*>(scene)) {
            return;
        }
        static bool announcedBuild = false;
        if (!announcedBuild) {
            announcedBuild = true;
            log::info("afterflow: building overlay on first scene");
        }
        auto* overlay = AfterflowOverlay::create();
        if (!overlay) {
            return;
        }
        overlay->setZOrder(9999);
        scene->addChild(overlay);
        g_afterflowOverlay = overlay;
        g_afterflowOverlayScene = scene;
        static bool announcedAttach = false;
        if (!announcedAttach) {
            announcedAttach = true;
            log::info("afterflow: overlay attached");
        }
    }

    void queueOverlayBuild(CCScene* scene, int attempts) {
        Loader::get()->queueInMainThread([scene, attempts] {
            auto* runningScene = CCScene::get();
            if (!runningScene) {
                return;
            }
            // The scene of the event is the scene that is about to run. It is only ever
            // compared here, never dereferenced while it does not run: a scene that was
            // replaced in the meantime can already be destroyed and its child array would
            // be gone by then. While a transition runs the new scene is not the running
            // one yet, so the build simply waits for the transition to finish.
            if (runningScene != scene) {
                if (attempts < 120) {
                    queueOverlayBuild(scene, attempts + 1);
                }
                else if (!typeinfo_cast<CCTransitionScene*>(runningScene) && !editorSceneActive(runningScene)) {
                    // the captured scene never ran (long transition): build on the
                    // scene that is actually running instead of losing the overlay
                    buildAfterflowOverlay(runningScene);
                }
                return;
            }
            buildAfterflowOverlay(runningScene);
        });
    }

    void attachAfterflowOverlay(CCScene* scene) {
        if (!scene) {
            return;
        }
        if (g_afterflowOverlay && g_afterflowOverlayScene == scene) {
            return;
        }
        queueOverlayBuild(scene, 0);
    }

    void ensureAfterflowOverlay() {
        attachAfterflowOverlay(CCScene::get());
    }

    void scheduleAfterflowOverlay(CCNode* host) {
        if (!host) {
            return;
        }
        host->runAction(CCSequence::create(
            CCDelayTime::create(0.15f),
            CallFuncExt::create([] {
                ensureAfterflowOverlay();
            }),
            nullptr
        ));
    }

    void toggleAfterflowPanel() {
        // g_stageKeyCapture deliberately not blocking here: overlay->togglePanel()
        // already cancels an armed capture, which was unreachable while this returned
        if (inEditor()) {
            return;
        }
        auto* scene = CCScene::get();
        if (!scene || typeinfo_cast<CCTransitionScene*>(scene)) {
            return;
        }
        auto* overlay = activeAfterflowOverlay();
        if (!overlay) {
            buildAfterflowOverlay(scene);
            overlay = activeAfterflowOverlay();
        }
        if (overlay) {
            overlay->togglePanel();
        }
    }

    void detachGhostParticleSiblings(PlayerObject* ghost);
    void nullGhostFieldsPointingAt(PlayerObject* ghostPlayer, CCNode* childNode);
    void nullGhostFieldsInSubtree(PlayerObject* ghostPlayer, CCNode* root);

    void dropGhosts(bool detachFromParent = true, PlayLayer* owner = nullptr) {
        // PlayLayer::onExit fires twice per quit (transition start + cleanup)
        // and the second fire can land after a fast re-enter already built the
        // next level's ghosts: a stale layer must never drop another layer's
        // ghosts. init/resetLevel pass no owner (they own whatever is there).
        if (owner && state.ghostOwner && owner != state.ghostOwner) {
            return;
        }
        state.ghostsPendingCreate = false;
        state.ghostsPendingAge = 0;
        GhostTeardownGuard teardownGuard;
        // null the slots before teardown so a re-entrant reset hook cannot
        // double-release; their spawned siblings are detached first (see
        // detachGhostParticleSiblings) and the render layer below then drops
        // whatever effect nodes remain before the ghosts are released
        PlayerObject* outgoingGhost1 = state.ghostPlayer1;
        PlayerObject* outgoingGhost2 = state.ghostPlayer2;
        state.ghostPlayer1 = nullptr;
        state.ghostPlayer2 = nullptr;
        // capture the render layer into a local now: the ghost destructors in
        // the release loop below run hooks, and re-reading state after them
        // could release a NEW layer built by a re-entrant remake path
        auto* outgoingLayer = state.ghostRenderLayer;
        state.ghostRenderLayer = nullptr;
        for (auto* ghost : { outgoingGhost1, outgoingGhost2 }) {
            if (ghost) {
                ghost->stopAllActions();
                if (detachFromParent) {
                    detachGhostParticleSiblings(ghost);
                    if (ghost->getParent()) {
                        ghost->removeFromParentAndCleanup(true);
                    }
                }
                else {
                    ghost->setVisible(false);
                }
            }
        }
        if (detachFromParent && outgoingLayer) {
            // effect nodes that never entered m_particleSystems (spawned by
            // vanilla toggles during a sim) are still layer children here, and
            // the bulk removal below would free them while ghost fields point
            // at them: null those links first, exactly like sweepGhostLayer
            auto* children = outgoingLayer->getChildren();
            if (children) {
                std::vector<CCNode*> layerChildren;
                for (unsigned index = 0; index < children->count(); ++index) {
                    if (auto* node = typeinfo_cast<CCNode*>(children->objectAtIndex(index))) {
                        layerChildren.push_back(node);
                    }
                }
                for (auto* child : layerChildren) {
                    nullGhostFieldsInSubtree(outgoingGhost1, child);
                    nullGhostFieldsInSubtree(outgoingGhost2, child);
                }
            }
            outgoingLayer->removeAllChildrenWithCleanup(true);
        }
        for (auto* ghost : { outgoingGhost1, outgoingGhost2 }) {
            if (ghost) {
                ghost->release();
            }
        }
        if (outgoingLayer) {
            outgoingLayer->release();
        }
        state.ghostOwner = nullptr;
        state.isSimulating = false;
        state.isInjecting = false;
        state.rapidInputTicks = 0;
        state.wasAutoReleased = false;
        state.ghostLayerBaseIndex = 0;
        state.pathDrawNode = nullptr;
        // snapshots hold raw pointers into the level being torn down; every sim exit
        // restores and clears them today, but a teardown between sims must not leave
        // the next level's first restoreObjects writing into freed objects
        state.objectSnapshots.clear();
        state.simulationUsedObjects.clear();
        state.usedOrbs.clear();
        state.boostedOrbs.clear();
        state.simulationDisabledObjects.clear();
        state.harmlessObjects.clear();
        state.probeOrbCandidates.clear();
        state.intendedOrbObject = nullptr;
        state.pressOrbRingObject = nullptr;
        state.pressOrbTick = -1;
        state.firstOrbRingObject = nullptr;
        state.firstOrbPlayerObject = nullptr;
        state.forwardedPressOwned = false;
        state.forwardedPressSuperseded = false;
        resetPending();
    }

    // PlayerObject::setPosition/setVisible overrides unconditionally dereference
    // the icon/vehicle/bird/robot/spider sprites. A freshly created ghost can
    // have null art fields (Android: sprite creation during PlayLayer::init,
    // before the icon kit/textures are ready, leaves them null - the level-entry
    // null deref inside setPosition). Never call the overrides until the art
    // exists: force updatePlayerArt once, and fall back to the CCNode setters
    // (physics reads the m_position member copyAttributes copies, not the
    // override's sprite propagation) when it still does not.
    bool ghostArtReady(PlayerObject* ghostPlayer) {
        return ghostPlayer && ghostPlayer->m_mainLayer && ghostPlayer->m_iconSprite &&
            ghostPlayer->m_vehicleSprite && ghostPlayer->m_birdVehicle &&
            ghostPlayer->m_robotSprite && ghostPlayer->m_spiderSprite;
    }

    void ensureGhostArt(PlayerObject* ghostPlayer) {
        if (ghostPlayer && !ghostArtReady(ghostPlayer)) {
            ghostPlayer->updatePlayerArt();
        }
    }

    // setupStreak suppression leaves the trail nodes (m_regularTrail at
    // +0x7a8, m_shipStreak, m_waveTrail) null on ghosts, but
    // PlayerObject::setPosition dereferences them unconditionally and
    // copyAttributes virtual-calls setPosition on the ghost during every
    // copyState - first click in the wrong mode crashed reading [0x0] inside
    // setPosition. create them for real once (bypassing our suppression);
    // teardown/sweep already null these fields before the nodes are freed.
    void ensureGhostTrails(PlayerObject* ghostPlayer) {
        if (!ghostPlayer || (ghostPlayer->m_regularTrail && ghostPlayer->m_shipStreak && ghostPlayer->m_waveTrail)) {
            return;
        }
        g_forceVanillaEffects = true;
        ghostPlayer->setupStreak();
        g_forceVanillaEffects = false;
    }

    // the qualified CCNode::setVisible(false) used since the Android fix
    // bypasses PlayerObject::setVisible, which is what hides m_mainLayer and
    // the icon/vehicle sprites - so freshly copied/updated sim ghosts left
    // their art visible at the last simulated position (stray player icons
    // floating in the level). hide the art fields directly instead.
    void hideGhostArt(PlayerObject* ghostPlayer) {
        if (!ghostPlayer) {
            return;
        }
        if (ghostPlayer->m_mainLayer) ghostPlayer->m_mainLayer->setVisible(false);
        if (ghostPlayer->m_iconSprite) ghostPlayer->m_iconSprite->setVisible(false);
        if (ghostPlayer->m_vehicleSprite) ghostPlayer->m_vehicleSprite->setVisible(false);
        if (ghostPlayer->m_birdVehicle) ghostPlayer->m_birdVehicle->setVisible(false);
        if (ghostPlayer->m_robotSprite) ghostPlayer->m_robotSprite->setVisible(false);
        if (ghostPlayer->m_spiderSprite) ghostPlayer->m_spiderSprite->setVisible(false);
    }

    void setGhostPosition(PlayerObject* ghostPlayer, CCPoint const& position) {
        if (!ghostPlayer) {
            return;
        }
        if (ghostArtReady(ghostPlayer)) {
            ghostPlayer->setPosition(position);
            return;
        }
        ghostPlayer->CCNode::setPosition(position);
        if (ghostPlayer->m_mainLayer) {
            ghostPlayer->m_mainLayer->setPosition(position);
        }
    }

    PlayerObject* makeGhost(PlayLayer* gameLayer) {
        // PlayerObject::create dereferences the real players (streak setup);
        // callers defer creation to update ticks, but never create against a
        // layer whose players do not exist yet, and never from inside an
        // init/resetLevel chain (fail disabled, never crash)
        if (!gameLayer || !gameLayer->m_player1 || g_ghostCreateGuardDepth > 0) {
            return nullptr;
        }
        if (!state.ghostRenderLayer) {
            state.ghostRenderLayer = CCLayer::create();
            if (!state.ghostRenderLayer) {
                return nullptr;
            }
            state.ghostRenderLayer->retain();
        }
        g_ghostUnderConstruction = true;
        auto* ghostPlayer = PlayerObject::create(1, 1, gameLayer, state.ghostRenderLayer, true);
        g_ghostUnderConstruction = false;
        if (!ghostPlayer) {
            return nullptr;
        }
        ghostPlayer->retain();
        // qualified CCNode setters only: the PlayerObject overrides dereference
        // art sprites that may not exist yet right after create (Android
        // level-entry crash). copyState positions the ghost for real.
        ghostPlayer->CCNode::setPosition(CCPoint(0.f, 105.f));
        ghostPlayer->CCNode::setVisible(false);
        ghostPlayer->m_playEffects = false;
        ghostPlayer->unscheduleUpdate();
        ghostPlayer->stopAllActions();
        ensureGhostTrails(ghostPlayer);
        hideGhostArt(ghostPlayer);
        state.ghostRenderLayer->addChild(ghostPlayer);
        return ghostPlayer;
    }

    // builds the ghost pair into state; on failure the partial ghosts are
    // parked in the slots and dropped (releasing their manual retain rather
    // than leaking a player per level) and buffering stays disabled
    bool createGhostPair(PlayLayer* gameLayer) {
        auto* ghost1 = makeGhost(gameLayer);
        auto* ghost2 = makeGhost(gameLayer);
        if (!ghost1 || !ghost2 || !state.ghostRenderLayer) {
            state.ghostPlayer1 = ghost1;
            state.ghostPlayer2 = ghost2;
            dropGhosts();
            log::warn("afterflow: could not create buffer players, buffering disabled for this level");
            return false;
        }
        state.ghostPlayer1 = ghost1;
        state.ghostPlayer2 = ghost2;
        state.ghostLayerBaseIndex = state.ghostRenderLayer->getChildrenCount();
        state.ghostOwner = gameLayer;
        return true;
    }

    // attempt resets must rebuild the ghosts the way level init does: copyState
    // overwrites most fields per simulation, but the ghost's own containers
    // (touched force ids, potential slope map, follow floats, effect nodes)
    // survive across attempts and eventually poison every prediction, which
    // reads as buffering dying after a few attempts until the level is
    // re-entered and init drops them. fresh ghosts per attempt matches init.

    // a ghost's trail/particle/effect nodes live in the ghost render layer. the sweep frees
    // every child past the ghost players, so clear the ghost's pointers before the nodes die;
    // otherwise the next simulated tick or ghost teardown touches freed memory and the game
    // can die without a Geode crashlog



    // null one ghost's effect-node fields that point at a node about to be
    // removed/freed, and unregister it from the ghost's particle dict: the
    // ghost destructor (and vanilla resetCollisionLog) walks both, so a field
    // left pointing at a freed node becomes a silent double-release death
    void nullGhostFieldsPointingAt(PlayerObject* ghostPlayer, CCNode* childNode) {
        if (!ghostPlayer || !childNode) {
            return;
        }
        if (static_cast<CCNode*>(ghostPlayer->m_playerGroundParticles) == childNode) ghostPlayer->m_playerGroundParticles = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_trailingParticles) == childNode) ghostPlayer->m_trailingParticles = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_shipClickParticles) == childNode) ghostPlayer->m_shipClickParticles = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_vehicleGroundParticles) == childNode) ghostPlayer->m_vehicleGroundParticles = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_ufoClickParticles) == childNode) ghostPlayer->m_ufoClickParticles = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_robotBurstParticles) == childNode) ghostPlayer->m_robotBurstParticles = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_dashParticles) == childNode) ghostPlayer->m_dashParticles = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_swingBurstParticles1) == childNode) ghostPlayer->m_swingBurstParticles1 = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_swingBurstParticles2) == childNode) ghostPlayer->m_swingBurstParticles2 = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_landParticles0) == childNode) ghostPlayer->m_landParticles0 = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_landParticles1) == childNode) ghostPlayer->m_landParticles1 = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_dashFireSprite) == childNode) ghostPlayer->m_dashFireSprite = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_dashSpritesContainer) == childNode) ghostPlayer->m_dashSpritesContainer = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_regularTrail) == childNode) ghostPlayer->m_regularTrail = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_shipStreak) == childNode) ghostPlayer->m_shipStreak = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_waveTrail) == childNode) ghostPlayer->m_waveTrail = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_ghostTrail) == childNode) ghostPlayer->m_ghostTrail = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_swingFireMiddle) == childNode) ghostPlayer->m_swingFireMiddle = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_swingFireBottom) == childNode) ghostPlayer->m_swingFireBottom = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_swingFireTop) == childNode) ghostPlayer->m_swingFireTop = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_dashRing) == childNode) ghostPlayer->m_dashRing = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_robotFire) == childNode) ghostPlayer->m_robotFire = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_robotBatchNode) == childNode) ghostPlayer->m_robotBatchNode = nullptr;
        if (static_cast<CCNode*>(ghostPlayer->m_spiderBatchNode) == childNode) ghostPlayer->m_spiderBatchNode = nullptr;
        if (ghostPlayer->m_particleSystems) {
            ghostPlayer->m_particleSystems->removeObject(childNode);
        }
    }

    // null a ghost's fields/dict entries pointing at any node in a subtree:
    // direct-children walks miss descendants (batch-node children, toggle
    // containers), and a field left pointing at a freed descendant becomes a
    // silent double-release inside the ghost destructor
    void nullGhostFieldsInSubtree(PlayerObject* ghostPlayer, CCNode* root) {
        if (!ghostPlayer || !root) {
            return;
        }
        std::vector<CCNode*> stack { root };
        while (!stack.empty()) {
            auto* node = stack.back();
            stack.pop_back();
            nullGhostFieldsPointingAt(ghostPlayer, node);
            if (auto* children = node->getChildren()) {
                for (unsigned index = 0; index < children->count(); ++index) {
                    if (auto* child = typeinfo_cast<CCNode*>(children->objectAtIndex(index))) {
                        stack.push_back(child);
                    }
                }
            }
        }
    }

    void sweepGhostLayer() {
        if (!state.ghostRenderLayer) {
            return;
        }
        auto* childArray = state.ghostRenderLayer->getChildren();
        // bounded, and null ghost pointers into swept nodes first: removing a child
        // can free effect nodes the ghosts still point at, and the next simulated
        // update then derefs freed memory (silent death, no crashlog). A hook that
        // re-adds a child during removal must not spin this loop forever either.
        int iterations = 0;
        while (childArray && childArray->count() > state.ghostLayerBaseIndex && iterations < 256) {
            ++iterations;
            unsigned const beforeCount = childArray->count();
            auto* childNode = static_cast<CCNode*>(childArray->lastObject());
            if (!childNode) {
                break;
            }
            for (auto* ghostPlayer : { state.ghostPlayer1, state.ghostPlayer2 }) {
                nullGhostFieldsPointingAt(ghostPlayer, childNode);
            }
            state.ghostRenderLayer->removeChild(childNode, true);
            if (childArray->count() >= beforeCount) {
                break;
            }
        }
    }

    void sendButton(PlayLayer* gameLayer, bool isDown) {
        state.isInjecting = true;
        state.hasAppliedInput = isDown;
        gameLayer->handleButton(isDown, 1, state.isFirstPlayer);
        state.isInjecting = false;
    }

    void pressGhost(PlayerObject* ghostPlayer, bool isDown, bool allowsOrbBoost = false) {
        (ghostPlayer == state.ghostPlayer1 ? state.isHeld1 : state.isHeld2) = isDown;
        if (isDown) {
            // a press makes the game fire every orb the player is touching again (the
            // click orb boost). The flag tells the orb hooks that this firing is a boost.
            state.inOrbBoost = true;
            state.orbBoostAllowed = allowsOrbBoost;
            ghostPlayer->pushButton(PlayerButton::Jump);
            state.inOrbBoost = false;
            state.orbBoostAllowed = false;
        }
        else {
            ghostPlayer->releaseButton(PlayerButton::Jump);
        }
    }

    void copyState(PlayerObject* ghostPlayer, PlayerObject* realPlayer) {
        ensureGhostArt(ghostPlayer);
        ensureGhostTrails(ghostPlayer);
        ghostPlayer->CCNode::setVisible(false);
        ghostPlayer->resetTouchedRings(true);
        // keep the ghost's own retain-owned members across the copy: in
        // 2.2091 copyAttributes copies no pointers at all, but the pending
        // checkpoint is nulled further below regardless, and any pointer it
        // ever did overwrite must never end up owned by the ghost - its
        // destructor would release the real player's objects a second time.
        // the member may be null on a failed
        // create: never retain-null (and never deref it below)
        auto* ownLogTop = ghostPlayer->m_collisionLogTop;
        auto* ownLogBottom = ghostPlayer->m_collisionLogBottom;
        auto* ownLogLeft = ghostPlayer->m_collisionLogLeft;
        auto* ownLogRight = ghostPlayer->m_collisionLogRight;
        auto* ownParticleSystems = ghostPlayer->m_particleSystems;
        auto* ownGroundParticles = ghostPlayer->m_playerGroundParticles;
        auto* ownTrailingParticles = ghostPlayer->m_trailingParticles;
        auto* ownShipClickParticles = ghostPlayer->m_shipClickParticles;
        auto* ownVehicleGroundParticles = ghostPlayer->m_vehicleGroundParticles;
        auto* ownUfoClickParticles = ghostPlayer->m_ufoClickParticles;
        auto* ownRobotBurstParticles = ghostPlayer->m_robotBurstParticles;
        auto* ownDashParticles = ghostPlayer->m_dashParticles;
        auto* ownSwingBurstParticles1 = ghostPlayer->m_swingBurstParticles1;
        auto* ownSwingBurstParticles2 = ghostPlayer->m_swingBurstParticles2;
        auto* ownLandParticles0 = ghostPlayer->m_landParticles0;
        auto* ownLandParticles1 = ghostPlayer->m_landParticles1;
        auto* ownDashFireSprite = ghostPlayer->m_dashFireSprite;
        auto* ownDashSpritesContainer = ghostPlayer->m_dashSpritesContainer;
        auto* ownRegularTrail = ghostPlayer->m_regularTrail;
        auto* ownShipStreak = ghostPlayer->m_shipStreak;
        auto* ownWaveTrail = ghostPlayer->m_waveTrail;
        auto* ownGhostTrail = ghostPlayer->m_ghostTrail;
        auto* ownSwingFireMiddle = ghostPlayer->m_swingFireMiddle;
        auto* ownSwingFireBottom = ghostPlayer->m_swingFireBottom;
        auto* ownSwingFireTop = ghostPlayer->m_swingFireTop;
        auto* ownDashRing = ghostPlayer->m_dashRing;
        auto* ownRobotFire = ghostPlayer->m_robotFire;
        // copyAttributes (2.2091) copies scalars, two points, mode toggles
        // and a double (m_totalTime) - no pointers/containers at all, and it
        // releases nothing it overwrites. The five retains that used to
        // guard this copy therefore leaked five references per simulation
        // (thousands over a long session); the save/restore above stays as
        // a cheap guard for the pointer fields, and the m_touchingRings
        // sync below is the mod's own (copyAttributes does not copy it).
        ghostPlayer->copyAttributes(realPlayer);
        ghostPlayer->m_collisionLogTop = ownLogTop;
        ghostPlayer->m_collisionLogBottom = ownLogBottom;
        ghostPlayer->m_collisionLogLeft = ownLogLeft;
        ghostPlayer->m_collisionLogRight = ownLogRight;
        ghostPlayer->m_particleSystems = ownParticleSystems;
        ghostPlayer->m_playerGroundParticles = ownGroundParticles;
        ghostPlayer->m_trailingParticles = ownTrailingParticles;
        ghostPlayer->m_shipClickParticles = ownShipClickParticles;
        ghostPlayer->m_vehicleGroundParticles = ownVehicleGroundParticles;
        ghostPlayer->m_ufoClickParticles = ownUfoClickParticles;
        ghostPlayer->m_robotBurstParticles = ownRobotBurstParticles;
        ghostPlayer->m_dashParticles = ownDashParticles;
        ghostPlayer->m_swingBurstParticles1 = ownSwingBurstParticles1;
        ghostPlayer->m_swingBurstParticles2 = ownSwingBurstParticles2;
        ghostPlayer->m_landParticles0 = ownLandParticles0;
        ghostPlayer->m_landParticles1 = ownLandParticles1;
        ghostPlayer->m_dashFireSprite = ownDashFireSprite;
        ghostPlayer->m_dashSpritesContainer = ownDashSpritesContainer;
        ghostPlayer->m_regularTrail = ownRegularTrail;
        ghostPlayer->m_shipStreak = ownShipStreak;
        ghostPlayer->m_waveTrail = ownWaveTrail;
        ghostPlayer->m_ghostTrail = ownGhostTrail;
        ghostPlayer->m_swingFireMiddle = ownSwingFireMiddle;
        ghostPlayer->m_swingFireBottom = ownSwingFireBottom;
        ghostPlayer->m_swingFireTop = ownSwingFireTop;
        ghostPlayer->m_dashRing = ownDashRing;
        ghostPlayer->m_robotFire = ownRobotFire;
        // copyAttributes' mode toggles can re-show art via updatePlayerArt;
        // ghosts must stay invisible
        hideGhostArt(ghostPlayer);
        ghostPlayer->m_playEffects = false;
        ghostPlayer->setScale(realPlayer->getScale());
        ghostPlayer->setContentSize(realPlayer->getContentSize());
        ghostPlayer->m_width = realPlayer->m_width;
        ghostPlayer->m_height = realPlayer->m_height;
        ghostPlayer->m_gravityMod = realPlayer->m_gravityMod;
        ghostPlayer->m_isOnGround = realPlayer->m_isOnGround;
        ghostPlayer->m_isUpsideDown = realPlayer->m_isUpsideDown;
        ghostPlayer->m_vehicleSize = realPlayer->m_vehicleSize;
        ghostPlayer->m_playerSpeed = realPlayer->m_playerSpeed;
        ghostPlayer->m_isDashing = realPlayer->m_isDashing;
        ghostPlayer->m_lastActivatedPortal = realPlayer->m_lastActivatedPortal;
        if (state.ghostHorizontalShift != 0.f) {

            CCPoint position = realPlayer->getPosition();
            position.x += state.ghostHorizontalShift;
            setGhostPosition(ghostPlayer, position);
            ghostPlayer->m_position = position;
        }

        ghostPlayer->m_holdingButtons = realPlayer->m_holdingButtons;
        ghostPlayer->m_jumpBuffered = realPlayer->m_jumpBuffered;
        ghostPlayer->m_wasJumpBuffered = realPlayer->m_wasJumpBuffered;
        ghostPlayer->m_stateJumpBuffered = realPlayer->m_stateJumpBuffered;
        ghostPlayer->m_stateRingJump = realPlayer->m_stateRingJump;
        ghostPlayer->m_statePreJump = realPlayer->m_statePreJump;
        ghostPlayer->m_wasRobotJump = realPlayer->m_wasRobotJump;
        ghostPlayer->m_touchedRing = realPlayer->m_touchedRing;
        ghostPlayer->m_touchedPad = realPlayer->m_touchedPad;
        ghostPlayer->m_touchedGravityPortal = realPlayer->m_touchedGravityPortal;

        // Ring bookkeeping decides whether an orb can fire at all, so the ghost has to start from exactly
        // the same ring state as the real player:
        //  - m_usedRings holds the orbs that already fired, and PlayerObject::ringJump refuses to fire an
        //    orb whose id is in that set. Wiping it let the ghost jump orbs the real player already used.
        //  - m_touchingRings holds the orbs the player currently overlaps. PlayerObject::pushButton walks
        //    that list and re-jumps every ring in it, which is the click-orb boost. Without the real list
        //    the ghost never got that boost and had to fake a click instead.
        //  - m_touchedRings, m_hasEverHitRing, m_hasEverJumped and m_touchedCustomRing gate the same
        //    behaviour inside the game, so they are copied as well.
        ghostPlayer->m_usedRings = realPlayer->m_usedRings;
        ghostPlayer->m_touchedRings = realPlayer->m_touchedRings;
        ghostPlayer->m_hasEverHitRing = realPlayer->m_hasEverHitRing;
        ghostPlayer->m_hasEverJumped = realPlayer->m_hasEverJumped;
        ghostPlayer->m_touchedCustomRing = realPlayer->m_touchedCustomRing;
        if (ghostPlayer->m_touchingRings && realPlayer->m_touchingRings) {
            ghostPlayer->m_touchingRings->removeAllObjects();
            for (auto* ring : CCArrayExt<RingObject*>(realPlayer->m_touchingRings)) {
                ghostPlayer->m_touchingRings->addObject(ring);
            }
        }
        // never alias the real player's pending checkpoint into a ghost, on
        // either path: the full-state copy below also nulls it, but the early
        // return must not leave the copyAttributes-aliased pointer in place
        ghostPlayer->m_pendingCheckpoint = nullptr;
        if (!state.fullSimulationState) {
            return;
        }

        ghostPlayer->m_isShip = realPlayer->m_isShip;
        ghostPlayer->m_isBird = realPlayer->m_isBird;
        ghostPlayer->m_isBall = realPlayer->m_isBall;
        ghostPlayer->m_isDart = realPlayer->m_isDart;
        ghostPlayer->m_isRobot = realPlayer->m_isRobot;
        ghostPlayer->m_isSpider = realPlayer->m_isSpider;
        ghostPlayer->m_isSwing = realPlayer->m_isSwing;
        ghostPlayer->m_isGoingLeft = realPlayer->m_isGoingLeft;
        ghostPlayer->m_isSideways = realPlayer->m_isSideways;
        ghostPlayer->m_reverseSync = realPlayer->m_reverseSync;
        ghostPlayer->m_reverseCooldown = realPlayer->m_reverseCooldown;
        ghostPlayer->m_maybeReverseSpeed = realPlayer->m_maybeReverseSpeed;
        ghostPlayer->m_reverseSyncStep = realPlayer->m_reverseSyncStep;
        ghostPlayer->m_speedMultiplier = realPlayer->m_speedMultiplier;
        ghostPlayer->m_gravity = realPlayer->m_gravity;
        ghostPlayer->m_yStart = realPlayer->m_yStart;
        ghostPlayer->m_fixGravityBug = realPlayer->m_fixGravityBug;
        ghostPlayer->m_fixRobotJump = realPlayer->m_fixRobotJump;
        ghostPlayer->m_enable22Changes = realPlayer->m_enable22Changes;
        ghostPlayer->m_enableImpulseFix = realPlayer->m_enableImpulseFix;
        ghostPlayer->m_totalTime = realPlayer->m_totalTime;

        ghostPlayer->m_lastPosition = realPlayer->m_lastPosition;
        ghostPlayer->m_yVelocity = realPlayer->m_yVelocity;
        ghostPlayer->m_fallSpeed = realPlayer->m_fallSpeed;
        ghostPlayer->m_yVelocityBeforeSlope = realPlayer->m_yVelocityBeforeSlope;
        ghostPlayer->m_yVelocityRelated = realPlayer->m_yVelocityRelated;
        ghostPlayer->m_diagonalYStep = realPlayer->m_diagonalYStep;
        ghostPlayer->m_groundYVelocity = realPlayer->m_groundYVelocity;
        ghostPlayer->m_accelerationOrSpeed = realPlayer->m_accelerationOrSpeed;
        ghostPlayer->m_isAccelerating = realPlayer->m_isAccelerating;
        ghostPlayer->m_hasStartedFalling = realPlayer->m_hasStartedFalling;
        ghostPlayer->m_touchingGround = realPlayer->m_touchingGround;
        ghostPlayer->m_landedSinceFlip = realPlayer->m_landedSinceFlip;
        ghostPlayer->m_wasTouchingGround = realPlayer->m_wasTouchingGround;
        ghostPlayer->m_stateOnGround = realPlayer->m_stateOnGround;
        ghostPlayer->m_lastLandTime = realPlayer->m_lastLandTime;
        ghostPlayer->m_lastJumpTime = realPlayer->m_lastJumpTime;
        ghostPlayer->m_lastFlipTime = realPlayer->m_lastFlipTime;
        ghostPlayer->m_lastSpiderFlipTime = realPlayer->m_lastSpiderFlipTime;
        ghostPlayer->m_lastGroundedPos = realPlayer->m_lastGroundedPos;
        ghostPlayer->m_lastSlopeSnapOffset = realPlayer->m_lastSlopeSnapOffset;
        ghostPlayer->m_ringJumpedSincePress = realPlayer->m_ringJumpedSincePress;
        ghostPlayer->m_usedRingThisStep = realPlayer->m_usedRingThisStep;

        ghostPlayer->m_isOnSlope = realPlayer->m_isOnSlope;
        ghostPlayer->m_wasOnSlope = realPlayer->m_wasOnSlope;
        ghostPlayer->m_slopeVelocity = realPlayer->m_slopeVelocity;
        ghostPlayer->m_slopeResnapped = realPlayer->m_slopeResnapped;
        ghostPlayer->m_currentSlope = realPlayer->m_currentSlope;
        ghostPlayer->m_currentSlope2 = realPlayer->m_currentSlope2;
        ghostPlayer->m_currentPotentialSlope = realPlayer->m_currentPotentialSlope;
        ghostPlayer->m_isCollidingWithSlope = realPlayer->m_isCollidingWithSlope;
        ghostPlayer->m_collidingWithSlopeId = realPlayer->m_collidingWithSlopeId;
        ghostPlayer->m_slopeIsDownhill = realPlayer->m_slopeIsDownhill;
        ghostPlayer->m_slopeAngle = realPlayer->m_slopeAngle;
        ghostPlayer->m_slopeAngleRadians = realPlayer->m_slopeAngleRadians;
        ghostPlayer->m_slopeRotation = realPlayer->m_slopeRotation;
        ghostPlayer->m_currentSlopeYVelocity = realPlayer->m_currentSlopeYVelocity;
        ghostPlayer->m_isCurrentSlopeTop = realPlayer->m_isCurrentSlopeTop;
        ghostPlayer->m_slopeStartTime = realPlayer->m_slopeStartTime;
        ghostPlayer->m_slopeEndTime = realPlayer->m_slopeEndTime;
        ghostPlayer->m_slopeSlidingMaybeRotated = realPlayer->m_slopeSlidingMaybeRotated;
        ghostPlayer->m_stateDartSlide = realPlayer->m_stateDartSlide;

        // the rest of the 2.2091 player fields: ghosts persist between sims, so anything
        // not copied here starts every simulation from the previous attempt's leftovers
        // (slope snap state and reverse cooldowns are the ones that skew the first ticks)
        ghostPlayer->m_isSecondPlayer = realPlayer->m_isSecondPlayer;
        ghostPlayer->m_isDead = realPlayer->m_isDead;
        ghostPlayer->m_lastSlopeSnapY = realPlayer->m_lastSlopeSnapY;
        ghostPlayer->m_lastSlopeSnapAtFarEdge = realPlayer->m_lastSlopeSnapAtFarEdge;
        ghostPlayer->m_lastSlopeSnapAtNearEdge = realPlayer->m_lastSlopeSnapAtNearEdge;
        ghostPlayer->m_slopeCenterOffset = realPlayer->m_slopeCenterOffset;
        ghostPlayer->m_noPotentialSlope = realPlayer->m_noPotentialSlope;
        ghostPlayer->m_ballRollSpeed = realPlayer->m_ballRollSpeed;
        ghostPlayer->m_groundObjectMaterial = realPlayer->m_groundObjectMaterial;
        ghostPlayer->m_isRising = realPlayer->m_isRising;
        ghostPlayer->m_decelerationRamp = realPlayer->m_decelerationRamp;
        ghostPlayer->m_brokeBlockSincePress = realPlayer->m_brokeBlockSincePress;
        ghostPlayer->m_prevCollisionTop = realPlayer->m_prevCollisionTop;
        ghostPlayer->m_prevCollisionBottom = realPlayer->m_prevCollisionBottom;
        ghostPlayer->m_collidingWithLeft = realPlayer->m_collidingWithLeft;
        ghostPlayer->m_collidingWithRight = realPlayer->m_collidingWithRight;
        ghostPlayer->m_inputsLocked = realPlayer->m_inputsLocked;
        ghostPlayer->m_controlsDisabled = realPlayer->m_controlsDisabled;
        ghostPlayer->m_isLocked = realPlayer->m_isLocked;
        ghostPlayer->m_ignoreDamage = realPlayer->m_ignoreDamage;
        ghostPlayer->m_isOutOfBounds = realPlayer->m_isOutOfBounds;
        ghostPlayer->m_fallStartY = realPlayer->m_fallStartY;
        ghostPlayer->m_lastPortalPos = realPlayer->m_lastPortalPos;
        ghostPlayer->m_wasTeleported = realPlayer->m_wasTeleported;
        // (container fields like m_touchedForceIds / m_potentialSlopeMap /
        // m_playerFollowFloats are deliberately not copied: allocating them per
        // candidate sim measurably hitched input handling, and their sim impact
        // is speculative) checkpoint scalars: without these the ghost's interval check fires on its
        // first practice ticks (lastCheckpointTime=0 vs copied totalTime) — placement
        // itself is gated in the PlayerObject hook below, the scalars keep the rest
        // of the ghost's checkpoint logic reading the real player's state
        ghostPlayer->m_lastCheckpointTime = realPlayer->m_lastCheckpointTime;
        ghostPlayer->m_shouldTryPlacingCheckpoint = realPlayer->m_shouldTryPlacingCheckpoint;
        ghostPlayer->m_canPlaceCheckpoint = realPlayer->m_canPlaceCheckpoint;
        ghostPlayer->m_quickCheckpointMode = realPlayer->m_quickCheckpointMode;
        ghostPlayer->m_onFlyCheckpointTries = realPlayer->m_onFlyCheckpointTries;
        // never alias the real player's pending checkpoint object into a ghost
        ghostPlayer->m_pendingCheckpoint = nullptr;

        ghostPlayer->m_lastGroundObject = realPlayer->m_lastGroundObject;
        ghostPlayer->m_preLastGroundObject = realPlayer->m_preLastGroundObject;
        // ~PlayerObject releases m_maybeLastGroundObject, so the ghost must
        // own a retain on whatever it points at: transfer the retain instead
        // of borrowing the real player's ground object (an unretained borrow
        // made every ghost destructor extra-release a live level object -
        // heap corruption that surfaced frames later as the removeAllObjects
        // AV / android scudo double-free)
        if (ghostPlayer->m_maybeLastGroundObject != realPlayer->m_maybeLastGroundObject) {
            if (auto* previous = ghostPlayer->m_maybeLastGroundObject) {
                previous->release();
            }
            ghostPlayer->m_maybeLastGroundObject = realPlayer->m_maybeLastGroundObject;
            if (auto* current = ghostPlayer->m_maybeLastGroundObject) {
                current->retain();
            }
        }
        ghostPlayer->m_collidedObject = realPlayer->m_collidedObject;
        ghostPlayer->m_objectSnappedTo = realPlayer->m_objectSnappedTo;
        ghostPlayer->m_snapDistance = realPlayer->m_snapDistance;
        ghostPlayer->m_lastCollisionBottom = realPlayer->m_lastCollisionBottom;
        ghostPlayer->m_lastCollisionTop = realPlayer->m_lastCollisionTop;
        ghostPlayer->m_lastCollisionLeft = realPlayer->m_lastCollisionLeft;
        ghostPlayer->m_lastCollisionRight = realPlayer->m_lastCollisionRight;
        ghostPlayer->m_collidedTopMinY = realPlayer->m_collidedTopMinY;
        ghostPlayer->m_collidedBottomMaxY = realPlayer->m_collidedBottomMaxY;
        ghostPlayer->m_collidedLeftMaxX = realPlayer->m_collidedLeftMaxX;
        ghostPlayer->m_collidedRightMinX = realPlayer->m_collidedRightMinX;

        ghostPlayer->m_dashX = realPlayer->m_dashX;
        ghostPlayer->m_dashY = realPlayer->m_dashY;
        ghostPlayer->m_dashAngle = realPlayer->m_dashAngle;
        ghostPlayer->m_dashStartTime = realPlayer->m_dashStartTime;
        // the dash ring belongs to the live player: aliasing it into the ghost let a
        // simulated destroy/teardown release it a second time
        ghostPlayer->m_dashFireFrame = realPlayer->m_dashFireFrame;

        ghostPlayer->m_stateForce = realPlayer->m_stateForce;
        ghostPlayer->m_stateForceVector = realPlayer->m_stateForceVector;
        ghostPlayer->m_affectedByForces = realPlayer->m_affectedByForces;
        ghostPlayer->m_stateBoostX = realPlayer->m_stateBoostX;
        ghostPlayer->m_stateBoostY = realPlayer->m_stateBoostY;
        ghostPlayer->m_stateHitHead = realPlayer->m_stateHitHead;
        ghostPlayer->m_stateFlipGravity = realPlayer->m_stateFlipGravity;
        ghostPlayer->m_stateNoAutoJump = realPlayer->m_stateNoAutoJump;
        ghostPlayer->m_stateScale = realPlayer->m_stateScale;
        ghostPlayer->m_stateNoWallPush = realPlayer->m_stateNoWallPush;
    }

    InputKind kindOf(PlayerObject* playerObject) {
        if (!playerObject || playerObject->m_isShip) {
            return InputKind::Other;
        }
        if (playerObject->m_isDart) {
            return InputKind::Wave;
        }
        return playerObject->m_isRobot ? InputKind::Robot : InputKind::Tap;
    }

    void recordRealInput(bool isDown, PlayerObject* player1) {
        if (isDown) {
            lastPressTick = currentTick;
            lastPressKind = kindOf(player1);
            return;
        }
        if (lastPressTick < 0) {
            return;
        }
        int heldTicks = currentTick - lastPressTick;
        lastPressTick = -1;
        if (state.wasAutoReleased) {
            return;
        }
        switch (lastPressKind) {
            case InputKind::Tap: tapHoldHistory.add(heldTicks); break;
            case InputKind::Robot: robotHoldHistory.add(heldTicks); break;
            default: break;
        }
    }

    void forgetPress() {
        lastPressTick = -1;
        lastReleaseTick = -1;
    }

    int holdEstimate() {
        return tapHoldHistory.pick(st(12), 50);
    }

    void snapshotObject(GameObject* gameObject) {
        if (!gameObject || state.simulationUsedObjects.contains(gameObject)) {
            return;
        }
        state.simulationUsedObjects.insert(gameObject);
        ObjSnapshot snapshot { gameObject, gameObject->m_isActivated, nullptr, false, false, false, false };
        if (auto* effectObject = typeinfo_cast<EffectGameObject*>(gameObject)) {
            snapshot.effectObject = effectObject;
            snapshot.isActivatedByEffect = effectObject->m_activated;
            snapshot.byPlayer1 = effectObject->m_activatedByPlayer1;
            snapshot.byPlayer2 = effectObject->m_activatedByPlayer2;
            snapshot.animationTriggered = effectObject->m_animationTriggered;
        }
        state.objectSnapshots.push_back(snapshot);
    }

    void restoreObjects() {
        for (auto const& snapshot : state.objectSnapshots) {
            snapshot.gameObject->m_isActivated = snapshot.isObjectActivated;
            if (snapshot.effectObject) {
                snapshot.effectObject->m_activated = snapshot.isActivatedByEffect;
                snapshot.effectObject->m_activatedByPlayer1 = snapshot.byPlayer1;
                snapshot.effectObject->m_activatedByPlayer2 = snapshot.byPlayer2;
                snapshot.effectObject->m_animationTriggered = snapshot.animationTriggered;
            }
        }
        state.objectSnapshots.clear();
        state.simulationUsedObjects.clear();
        state.usedOrbs.clear();
        state.boostedOrbs.clear();
        state.simulationDisabledObjects.clear();
    }

    float orbDistanceSq(PlayerObject* playerObject, RingObject* ringObject) {
        if (!playerObject || !ringObject) {
            return 0.f;
        }
        CCPoint pointA = playerObject->getPosition();
        CCPoint pointB = ringObject->getPosition();
        float deltaX = pointA.x - pointB.x;
        float deltaY = pointA.y - pointB.y;
        return deltaX * deltaX + deltaY * deltaY;
    }

    void advanceGhost(PlayerObject* ghostPlayer, float deltaTime) {
        ghostPlayer->update(deltaTime);
        ghostPlayer->updateRotation(deltaTime);
    }

    void clearCollisionLog(CCDictionary* log) {
        if (log) {
            log->removeAllObjects();
        }
    }

    void checkGhost(PlayLayer* gameLayer, PlayerObject* ghostPlayer, float deltaTime) {
        clearCollisionLog(ghostPlayer->m_collisionLogTop);
        clearCollisionLog(ghostPlayer->m_collisionLogBottom);
        clearCollisionLog(ghostPlayer->m_collisionLogLeft);
        clearCollisionLog(ghostPlayer->m_collisionLogRight);
        gameLayer->checkCollisions(ghostPlayer, deltaTime, false);
    }

    bool isFlying(PlayerObject* playerObject) {
        return playerObject->m_isDart || playerObject->m_isBird || playerObject->m_isSwing || playerObject->m_isShip;
    }

    void releaseAutoClicks() {
        if (state.isAuto1) {
            if (!state.isHeld1 && state.ghostPlayer1) {
                state.ghostPlayer1->releaseButton(PlayerButton::Jump);
            }
            state.isAuto1 = false;
        }
        if (state.isAuto2) {
            if (!state.isHeld2 && state.ghostPlayer2) {
                state.ghostPlayer2->releaseButton(PlayerButton::Jump);
            }
            state.isAuto2 = false;
        }
    }

    enum class SimEnd { Ok, StopSearch };

    double clickMs();

    struct WavePattern {
        int holdTicks = 4;
        int gapTicks = 4;
    };

    int simulate(PlayLayer* gameLayer, PlayerObject* player1, PlayerObject* player2, bool isDual, int delayTicks, bool isDown, int horizonTicks, int releaseAfterTicks,
        int stopAtTick, SimEnd* simulationEnd) {
        if (!simulationEnd) {
            return -1;
        }
        *simulationEnd = SimEnd::Ok;
        // reset the orb-probe outputs even on the early return below, or alignOrb reads
        // last level's ring pointer as if this level's ghost had just touched it
        state.hasGhostDied = false;
        state.hasGhostHitPortal = false;
        state.firstOrbTouchTick = -1;
        state.orbUseTick = -1;
        state.simPressGrounded = false;
        state.firstOrbRingObject = nullptr;
        state.firstOrbPlayerObject = nullptr;
        state.orbCloseSampleTick = -1;
        state.orbTouchDistanceSquared = 0.f;
        state.orbCloseDistanceSquared = 0.f;
        state.pressOrbRingObject = nullptr;
        state.pressOrbTick = -1;
        state.pressOrbFiredTick = -1;
        state.hasLandedSincePress = false;
        state.inputTickIndex = delayTicks;
        if (!gameLayer || !state.ghostPlayer1 || !player1) {
            *simulationEnd = SimEnd::StopSearch;
            return -1;
        }
        if (state.clickBudgetActive && ++state.clickSimCount > MAX_SIMS_PER_CLICK) {
            *simulationEnd = SimEnd::StopSearch;
            return -1;
        }
        ++state.simulationRunCount;
        state.isSimulating = true;
        // restore + flag clear must run on every exit path: an interrupted sim that
        // leaves isSimulating set suppresses real input/death hooks (apparent freeze)
        struct SimGuard {
            ~SimGuard() {
                restoreObjects();
                if (state.ghostPlayer1) {
                    state.ghostPlayer1->stopAllActions();
                }
                if (state.ghostPlayer2) {
                    state.ghostPlayer2->stopAllActions();
                }
                // sim ticks can re-show art (mode toggles during the sim);
                // leave both ghosts' art hidden at their final positions
                hideGhostArt(state.ghostPlayer1);
                hideGhostArt(state.ghostPlayer2);
                // effect nodes spawned into the ghost render layer during
                // this sim (toggles, dash containers, trails) never schedule
                // or self-clean there: sweep them out every sim instead of
                // letting the backlog grow until the periodic sweeps spend
                // quadratic time on it (the long-session freeze)
                sweepGhostLayer();
                state.isSimulating = false;
            }
        } simGuard;

        bool isSecondPlayer = isDual && state.ghostPlayer2 && player2;
        state.hasRealRectangle = state.ignoreTouchingObjects;
        state.harmlessObjects.clear();
        if (state.hasRealRectangle) {
            state.realRectanglePlayer1 = player1->getObjectRect();
            state.realRectanglePlayer2 = isSecondPlayer ? player2->getObjectRect() : state.realRectanglePlayer1;
        }
        copyState(state.ghostPlayer1, player1);
        if (isSecondPlayer) {
            copyState(state.ghostPlayer2, player2);
        }
        state.isHeld1 = state.isHeld2 = state.hasAppliedInput;
        state.isAuto1 = state.isAuto2 = false;
        state.autoReleaseTick1 = state.autoReleaseTick2 = -1;

        bool isWaveRun = player1->m_isDart || (isSecondPlayer && player2->m_isDart);
        if (state.waveVersion46Mode && isWaveRun && delayTicks > 0 && !state.skipPressHandling) {
            pressGhost(state.ghostPlayer1, !isDown);
            if (isSecondPlayer) {
                pressGhost(state.ghostPlayer2, !isDown);
            }
        }

        float deltaTime = state.tickLengthSeconds;
        if (!(deltaTime > 0.001f && deltaTime < 2.0f)) {
            deltaTime = TICK_DURATION;
        }

        bool isFlyingRun = isFlying(player1) || (isDual && player2 && isFlying(player2));
        bool isSpiderRun = state.spiderSmartEnabled && (player1->m_isSpider || (isSecondPlayer && player2->m_isSpider));
        bool isUfoRun = state.ufoSmartEnabled && (player1->m_isBird || (isSecondPlayer && player2->m_isBird));

        bool isBallRun = state.ballSmartEnabled && (player1->m_isBall || (isSecondPlayer && player2->m_isBall));
        int totalTicks = std::min(delayTicks + horizonTicks, 4096);
        state.simulatedTickCount += totalTicks;
        int survivedTicks = 0;
        int airborneTicks = 0;
        int groundedTicks = 0;
        int currentTick = 0;
        bool hasDied = false;
        bool isSafe = false;

        for (; currentTick < totalTicks; ++currentTick) {
            state.simulationTick = currentTick;
            // the click budget used to be checked only between candidates, so one
            // long simulation in a dense level could stall the main thread for
            // seconds (freeze, then death from the late input); abort mid-sim instead
            if ((currentTick & 7) == 0 && state.clickBudgetActive && clickMs() > std::max(state.budgetMilliseconds + 10.0, MID_SIM_ABORT_MS)) {
                *simulationEnd = SimEnd::StopSearch;
                break;
            }

            if (currentTick == delayTicks && !state.skipPressHandling) {
                state.simPressGrounded = state.ghostPlayer1->m_isOnGround && (!isSecondPlayer || state.ghostPlayer2->m_isOnGround);
                pressGhost(state.ghostPlayer1, isDown, true);
                if (isSecondPlayer) {
                    pressGhost(state.ghostPlayer2, isDown, true);
                }
            }
            if (state.retapTick >= 0) {
                int tick = currentTick - delayTicks - state.retapTick;
                if (tick == 0 || tick == 1 || tick == 5) {
                    pressGhost(state.ghostPlayer1, tick == 1);
                    if (isSecondPlayer) {
                        pressGhost(state.ghostPlayer2, tick == 1);
                    }
                }
            }
            if (isDown && releaseAfterTicks >= 0 && currentTick == delayTicks + releaseAfterTicks && state.ghostPlayer1->m_isDashing) {
                ++releaseAfterTicks;
            }
            if (releaseAfterTicks >= 0 && currentTick == delayTicks + releaseAfterTicks) {
                pressGhost(state.ghostPlayer1, !isDown);
                if (isSecondPlayer) {
                    pressGhost(state.ghostPlayer2, !isDown);
                }
            }
            float stepDeltaTime = currentTick == 0 ? deltaTime * state.firstStepScale : deltaTime;
            advanceGhost(state.ghostPlayer1, stepDeltaTime);
            if (isSecondPlayer) {
                advanceGhost(state.ghostPlayer2, stepDeltaTime);
            }
            releaseAutoClicks();
            if (state.hasGhostDied) {
                hasDied = true;
                break;
            }

            checkGhost(gameLayer, state.ghostPlayer1, deltaTime);
            if (!state.hasGhostDied && isSecondPlayer) {
                checkGhost(gameLayer, state.ghostPlayer2, deltaTime);
            }

            if (state.firstOrbRingObject && state.firstOrbPlayerObject && state.orbCloseSampleTick >= 0) {
                float orbDistanceSquared = orbDistanceSq(state.firstOrbPlayerObject, state.firstOrbRingObject);
                if (orbDistanceSquared < state.orbCloseDistanceSquared) {
                    state.orbCloseDistanceSquared = orbDistanceSquared;
                    state.orbCloseSampleTick = state.simulationTick;
                }
            }
            if (state.isProbing) {
                for (auto& probeOrb : state.probeOrbCandidates) {
                    float probeDistanceSquared = orbDistanceSq(probeOrb.playerObject, probeOrb.ringObject);
                    if (probeDistanceSquared < probeOrb.closeDistanceSquared) {
                        probeOrb.closeDistanceSquared = probeDistanceSquared;
                        probeOrb.closeSampleTick = state.simulationTick;
                    }
                }
            }
            if (state.hasGhostDied) {
                hasDied = true;
                break;
            }
            if (state.hasGhostHitPortal) {
                isSafe = currentTick >= delayTicks;
                break;
            }

            if (currentTick < delayTicks) {
                continue;
            }
            if (state.ghostPlayer1->m_isOnGround) {
                state.hasLandedSincePress = true;
            }
            ++survivedTicks;
            if (survivedTicks >= stopAtTick) {
                break;
            }
            if (isFlyingRun && !isUfoRun) {
                continue;
            }

            bool isGrounded = state.ghostPlayer1->m_isOnGround && (!isSecondPlayer || state.ghostPlayer2->m_isOnGround);
            if (isGrounded && airborneTicks > 0) {
                state.hasBaseTouchedDown = true;
            }
            if (!isGrounded) {
                ++airborneTicks;
                groundedTicks = 0;
                continue;
            }

            if (isSpiderRun) {
                if (++groundedTicks >= st(SPIDER_LAND_TICKS)) {
                    isSafe = true;
                    break;
                }
                continue;
            }
            if (airborneTicks < st(isBallRun ? 2 : 6)) {
                continue;
            }
            if (groundedTicks > st(isBallRun ? 8 : 2)) {
                isSafe = true;
                break;
            }
            ++groundedTicks;
        }

        if ((hasDied || state.hasGhostHitPortal) && currentTick < delayTicks) {
            *simulationEnd = SimEnd::StopSearch;
        }
        // restoreObjects + flag clear run in SimGuard on every exit path
        return isSafe ? horizonTicks : survivedTicks;
    }

    int simulateOrbs(PlayLayer* gameLayer, PlayerObject* player1, PlayerObject* player2, bool isDual, int delayTicks, bool isDown, int horizonTicks, int releaseAfterTicks,
        int stopAtTick, SimEnd* simulationEnd) {
        // Orbs run on exactly the same input schedule as every other object: the game decides whether an orb
        // fires (the ring bookkeeping is copied from the real player), and a click only happens where the
        // schedule puts it. There is no separate "click the orb" candidate any more, so one simulation is
        // both the honest one and the only one.
        return simulate(gameLayer, player1, player2, isDual, delayTicks, isDown, horizonTicks, releaseAfterTicks, stopAtTick, simulationEnd);
    }

    // Effect nodes a ghost spawned live as siblings under the game layer, not
    // inside it. They stay in the ghost's m_particleSystems, so the destructor
    // releases them; detaching first means the layer never draws freed children.
    // Null the device pointers the vanilla destructor derefs BEFORE the detach:
    // an emptied particle dict is what PlayerObject::resetCollisionLog (and its
    // Android twin) walks on the next frame, and walked-emptied nodes are safe.
    // (defined here; declared above dropGhosts)
    void detachGhostParticleSiblings(PlayerObject* ghost) {
        if (!ghost) {
            return;
        }
        // collect first: removeFromParentAndCleanup mutates the array we iterate.
        // a null dict must not skip the field nulling below: toggle-created
        // nodes can sit in the fields with no dict entry at all
        std::vector<CCNode*> siblings;
        if (auto* systems = ghost->m_particleSystems) {
            for (int index = static_cast<int>(systems->count()) - 1; index >= 0; --index) {
                if (auto* node = typeinfo_cast<CCNode*>(systems->objectAtIndex(static_cast<unsigned>(index)))) {
                    if (node->getParent() && node->getParent() != ghost) {
                        siblings.push_back(node);
                    }
                }
            }
        }
        // null the device fields first, even when no registered siblings were
        // found: toggle-created nodes can sit in the fields without a dict
        // entry, and the destructor would deref them after the layer frees them
        ghost->m_playerGroundParticles = nullptr;
        ghost->m_trailingParticles = nullptr;
        ghost->m_shipClickParticles = nullptr;
        ghost->m_vehicleGroundParticles = nullptr;
        ghost->m_ufoClickParticles = nullptr;
        ghost->m_robotBurstParticles = nullptr;
        ghost->m_dashParticles = nullptr;
        ghost->m_swingBurstParticles1 = nullptr;
        ghost->m_swingBurstParticles2 = nullptr;
        ghost->m_landParticles0 = nullptr;
        ghost->m_landParticles1 = nullptr;
        ghost->m_dashFireSprite = nullptr;
        ghost->m_dashSpritesContainer = nullptr;
        ghost->m_regularTrail = nullptr;
        ghost->m_shipStreak = nullptr;
        ghost->m_waveTrail = nullptr;
        ghost->m_ghostTrail = nullptr;
        ghost->m_swingFireMiddle = nullptr;
        ghost->m_swingFireBottom = nullptr;
        ghost->m_swingFireTop = nullptr;
        ghost->m_dashRing = nullptr;
        ghost->m_robotFire = nullptr;
        // the destructor releases the batch nodes too: null them here, while
        // they are still alive, never after the layer frees their subtrees
        ghost->m_robotBatchNode = nullptr;
        ghost->m_spiderBatchNode = nullptr;
        if (siblings.empty()) {
            return;
        }
        for (auto* node : siblings) {
            node->removeFromParentAndCleanup(true);
        }
    }

    // touching an orb with the button down is not enough: a press that was already used up by a
    // jump does not fire it. the orb hooks call this once the orb has really done something
    void notePressFiredOrb(GameObject* ringObject, bool isHeld) {
        if (isHeld && !state.hasLandedSincePress && state.pressOrbFiredTick < 0
            && state.simulationTick >= state.inputTickIndex && ringObject == state.pressOrbRingObject) {
            state.pressOrbFiredTick = state.simulationTick;
        }
    }

    // an early press that reaches its orb only while the button is down. the player may let go
    // before that, so the release is held back until the orb has fired
    void holdPressUntilOrb() {
        if (state.heldOrbTick < 0) {
            return;
        }
        state.orbHoldFloorTicks = state.heldOrbTick + st(4);
        state.orbPressDeliveredTick = currentTick;
        state.isHoldingForOrb = true;
        if (state.heldOrbTick > 1) {
            say("orb hold: the click stays down for the orb {}t ahead", state.heldOrbTick);
        }
    }

    double clickMs() {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - clickStartTime).count();
    }

    int fullWaveHorizon(bool isMini) {
        int waveHorizonTicks = std::clamp(state.waveHorizonTicks, 20, 160);
        return st(isMini ? std::max(20, waveHorizonTicks - 15) : waveHorizonTicks);
    }

    float orbSpriteRadius(RingObject* ringObject) {
        if (!ringObject) {
            return 16.f;
        }
        CCSize spriteSize = ringObject->getScaledContentSize();
        float orbRadius = std::max(spriteSize.width, spriteSize.height) * 0.5f;
        return std::max(orbRadius, 12.f);
    }

    // dash orbs and their gravity flipping variant, matched by object id:
    // DashRingObject has no typeinfo symbol on macos arm64, so typeinfo_cast
    // cannot be used there (it fails to link)
    bool isDashRing(RingObject* ringObject) {
        if (!ringObject) {
            return false;
        }
        int const objectId = ringObject->m_objectID;
        return objectId == 1704 || objectId == 1751;
    }

    int alignOrb(PlayLayer* gameLayer, PlayerObject* player1, PlayerObject* player2, bool isDual, int horizonTicks, int releaseAfterTicks, int learnedDelay, int stageDelayTicks, int* landingTick, bool protectGroundedJump) {
        int searchWindowTicks = st(std::clamp(state.orbWindowTicks, 1, 64));
        // how far a press that already takes its ring may be moved, and how long a learned delay
        // is trusted: the Orbs page window for the ring's kind, never more than the active stage.
        // an early press that would miss its ring is not held to this: it waits for the ring as
        // long as the stage allows, or a tap let go before the ring would do nothing at all
        auto orbDelayLimitFor = [&](RingObject* ringObject) {
            int const windowTicks = st(std::clamp(state.orbWindowTicks + orbWindowOffsetForRing(ringObject), 1, 64));
            return std::min(windowTicks, stageDelayTicks);
        };
        int foundTick = 0;
        SimEnd simulationEnd;
        state.orbClickEnabled = false;
        state.wasOrbTiming = false;
        state.intendedOrbObject = nullptr;
        state.orbAlignedHoldTicks = -1;

        // pressing now comes first: a click that already takes its orb and survives must not
        // inherit the delay the previous orb needed
        int currentResult = simulate(gameLayer, player1, player2, isDual, 0, true, horizonTicks, -1, horizonTicks, &simulationEnd);
        RingObject* currentRing = state.pressOrbRingObject;
        bool currentUsesOrb = currentRing != nullptr;
        bool const isCurrentPressGood = currentUsesOrb && currentResult >= horizonTicks;
        if (state.pressOrbFiredTick >= 0 && state.pressOrbFiredTick <= stageDelayTicks && orbRingEnabled(currentRing)) {
            state.heldOrbObject = currentRing;
            state.heldOrbTick = state.pressOrbFiredTick;
            state.isHeldOrbPlayable = currentResult >= std::min(horizonTicks, state.heldOrbTick + st(ORB_PLAYABLE_TICKS));
        }

        if (!isCurrentPressGood && learnedDelay > 0 && learnedDelay <= stageDelayTicks) {
            int learnedResult = simulate(gameLayer, player1, player2, isDual, learnedDelay, true, horizonTicks, -1, horizonTicks, &simulationEnd);
            if (state.pressOrbRingObject && learnedResult >= horizonTicks
                && orbRingEnabled(state.pressOrbRingObject)
                && learnedDelay <= orbDelayLimitFor(state.pressOrbRingObject)) {
                int touchTick = state.orbUseTick;
                int holdTicks = touchTick >= learnedDelay ? (touchTick - learnedDelay) + st(4) : releaseAfterTicks;
                int confirmResult = simulate(gameLayer, player1, player2, isDual, learnedDelay, true, horizonTicks, holdTicks, horizonTicks, &simulationEnd);
                if (state.pressOrbRingObject && confirmResult >= horizonTicks
                    && (!protectGroundedJump || state.simPressGrounded)) {
                    *landingTick = confirmResult;
                    state.intendedOrbObject = state.pressOrbRingObject;
                    state.orbAlignedHoldTicks = holdTicks;
                    state.orbClickEnabled = state.assumeOrbHits;
                    return learnedDelay;
                }
            }
        }

        state.probeOrbCandidates.clear();
        state.isProbing = true;
        state.skipPressHandling = true;
        int probeHorizonTicks = std::min(horizonTicks, std::max(searchWindowTicks + 2, st(44)));
        simulate(gameLayer, player1, player2, isDual, 0, true, probeHorizonTicks, -1, probeHorizonTicks, &simulationEnd);
        state.skipPressHandling = false;
        state.isProbing = false;
        std::string traceText;


        constexpr float CLOSE_DISTANCE_FRACTION = 0.60f;
        ProbeOrb* targetProbe = nullptr;
        float targetDistanceSquared = 0.f;
        int targetCloseTick = -1;
        // an orb the player only passes at its edge is a second choice: it counts when no orb is
        // met more squarely and the press would otherwise end in a crash
        for (bool const allowsEdge : { false, true }) {
            if (currentUsesOrb || targetProbe || (allowsEdge && currentResult >= horizonTicks)) {
                break;
            }
            for (auto& candidateProbe : state.probeOrbCandidates) {
                if (!candidateProbe.ringObject || candidateProbe.touchDistanceSquared <= 1e-6f) {
                    continue;
                }
                if (!orbRingEnabled(candidateProbe.ringObject)) {
                    continue;
                }
                bool isAlreadyTouching = candidateProbe.touchSampleTick == 0;
                if (!isAlreadyTouching && candidateProbe.closeSampleTick > probeHorizonTicks) {
                    continue;
                }
                if (!allowsEdge && candidateProbe.closeDistanceSquared > candidateProbe.touchDistanceSquared * (CLOSE_DISTANCE_FRACTION * CLOSE_DISTANCE_FRACTION)) {
                    continue;
                }

                if (!allowsEdge && isDashRing(candidateProbe.ringObject)) {
                    float orbRadius = orbSpriteRadius(candidateProbe.ringObject);
                    if (candidateProbe.closeDistanceSquared > orbRadius * orbRadius * 2.25f) {
                        continue;
                    }
                }
                if (!targetProbe || candidateProbe.closeDistanceSquared < targetDistanceSquared) {
                    targetProbe = &candidateProbe;
                    targetDistanceSquared = candidateProbe.closeDistanceSquared;
                    targetCloseTick = candidateProbe.closeSampleTick;
                }
            }
        }

        if (currentUsesOrb && currentResult < horizonTicks && state.orbTimingEnabled && orbRingEnabled(currentRing)) {
            int closeTick = 0;
            for (auto const& timingProbe : state.probeOrbCandidates) {
                if (timingProbe.ringObject == currentRing) {
                    closeTick = timingProbe.closeSampleTick;
                    break;
                }
            }
            int timingLow = std::max(1, closeTick - 1);
            int timingHigh = std::min(closeTick + st(4), orbDelayLimitFor(currentRing));
            int timingBestResult = -1;
            // the delays around the closest point come first. when the window ends before that point,
            // or none of them helps, the shorter ones are still worth trying
            std::vector<int> timingDelays;
            for (int timingDelay = timingLow; timingDelay <= timingHigh; ++timingDelay) {
                timingDelays.push_back(timingDelay);
            }
            size_t const closeDelayCount = timingDelays.size();
            for (int timingDelay = 1; timingDelay < timingLow && timingDelay <= orbDelayLimitFor(currentRing); ++timingDelay) {
                timingDelays.push_back(timingDelay);
            }
            for (size_t timingIndex = 0; timingIndex < timingDelays.size(); ++timingIndex) {
                int const timingDelay = timingDelays[timingIndex];
                if (clickMs() > state.budgetMilliseconds || (timingIndex == closeDelayCount && foundTick > 0)) {
                    break;
                }
                int timingResult = simulate(gameLayer, player1, player2, isDual, timingDelay, true, horizonTicks, -1, horizonTicks, &simulationEnd);
                bool isTimingOrbUsed = state.pressOrbRingObject == currentRing;
                if (state.explainEnabled) {
                    traceText += fmt::format(" +{}:{}{}", timingDelay, timingResult, isTimingOrbUsed ? "o" : "-");
                }
                if (simulationEnd == SimEnd::StopSearch) {
                    break;
                }
                // a press that already works is only moved for a delay that is safe all the way
                int const neededResult = state.isHeldOrbPlayable ? horizonTicks : std::min(horizonTicks, currentResult + st(6));
                if (!isTimingOrbUsed || timingResult < neededResult || timingResult <= timingBestResult) {
                    continue;
                }
                timingBestResult = timingResult;
                foundTick = timingDelay;
                *landingTick = timingResult;
                state.wasOrbTiming = true;
                if (timingResult >= horizonTicks) {
                    break;
                }
            }
            if (foundTick > 0) {
                state.intendedOrbObject = currentRing;
            }
        }
        else if (!currentUsesOrb && targetProbe && targetCloseTick >= 0 && targetCloseTick <= probeHorizonTicks) {

            int nearBestResult = -1;
            int nearLow = std::max(1, targetCloseTick - st(20));
            int nearHigh = std::min(targetCloseTick + st(4), stageDelayTicks);
            for (int nearDelay = nearLow; nearDelay <= nearHigh; ++nearDelay) {
                if (clickMs() > state.budgetMilliseconds) {
                    break;
                }
                int nearResult = simulate(gameLayer, player1, player2, isDual, nearDelay, true, horizonTicks, -1, horizonTicks, &simulationEnd);
                bool isNearOrbUsed = state.pressOrbRingObject == targetProbe->ringObject;
                if (state.explainEnabled) {
                    traceText += fmt::format(" +{}:{}{}", nearDelay, nearResult, isNearOrbUsed ? "o" : "-");
                }
                if (simulationEnd == SimEnd::StopSearch) {
                    break;
                }
                if (!isNearOrbUsed || nearResult < std::min(currentResult, horizonTicks)) {
                    continue;
                }
                if (nearResult > nearBestResult) {
                    nearBestResult = nearResult;
                    foundTick = nearDelay;
                    *landingTick = nearResult;
                }
                if (nearResult >= horizonTicks) {
                    break;
                }
            }
            if (foundTick > 0) {
                state.intendedOrbObject = targetProbe->ringObject;
            }
        }

        if (foundTick > 0 && currentUsesOrb && orbRingEnabled(currentRing)) {
            state.intendedOrbObject = currentRing;
        }
        else if (foundTick > 0 && targetProbe) {
            state.intendedOrbObject = targetProbe->ringObject;
        }
        if (foundTick > 0) {
            // candidates were found with an unlimited hold so jump -> orb arcs count:
            // re-verify with a realistic hold that releases shortly after activation
            // and record that hold as the delivery floor. A click made on the ground
            // meant "jump": also never let the delay carry that press past leaving
            // the ground (orb under the click at a gap edge), which would swallow
            // the jump entirely if the orb is then missed
            simulate(gameLayer, player1, player2, isDual, foundTick, true, horizonTicks, -1, horizonTicks, &simulationEnd);
            int touchTick = state.orbUseTick;
            int holdTicks = touchTick >= foundTick ? (touchTick - foundTick) + st(4) : releaseAfterTicks;
            int confirmResult = simulate(gameLayer, player1, player2, isDual, foundTick, true, horizonTicks, holdTicks, horizonTicks, &simulationEnd);
            bool confirmOk = state.pressOrbRingObject && (confirmResult >= horizonTicks || confirmResult >= std::min(horizonTicks, currentResult));
            if (protectGroundedJump && !state.simPressGrounded) {
                confirmOk = false;
            }
            if (confirmOk) {
                state.orbAlignedHoldTicks = holdTicks;
            }
            else {
                foundTick = 0;
                state.intendedOrbObject = nullptr;
            }
        }
        if (state.explainEnabled) {
            say("orb: closest {} ({}), press now {} -> {}t |{} => {}", targetProbe ? targetCloseTick : -1,
                targetProbe && targetProbe->touchDistanceSquared > 1e-6f
                    ? std::sqrt(targetProbe->closeDistanceSquared / targetProbe->touchDistanceSquared) * 100.f
                    : 0.f,
                currentUsesOrb ? "uses it" : "misses it", currentResult, traceText.empty() ? " (nothing to try)" : traceText,
                foundTick > 0 ? fmt::format("+{}t", foundTick) : std::string("no pick"));
        }
        state.orbClickEnabled = state.assumeOrbHits;
        return foundTick;
    }

    int waveScore(PlayLayer* gameLayer, PlayerObject* player1, PlayerObject* player2, bool isDual, int delayTicks, bool isDown, int horizonTicks, int targetTick,
        SimEnd* simulationEnd) {
        int candidateResult = simulateOrbs(gameLayer, player1, player2, isDual, delayTicks, isDown, horizonTicks, -1, targetTick, simulationEnd);
        if (candidateResult >= targetTick || *simulationEnd == SimEnd::StopSearch) {
            return candidateResult;
        }
        for (int marginTicks : WAVE_TURN_MARGIN_TICKS) {
            int turnTick = candidateResult - st(marginTicks);
            if (turnTick < st(WAVE_MIN_TURN_TICKS)) {
                break;
            }
            int runLengthTicks = std::min(horizonTicks, turnTick + st(WAVE_ESCAPE_TICKS));
            SimEnd turnEndReason;
            int turnedTicks = simulateOrbs(gameLayer, player1, player2, isDual, delayTicks, isDown, runLengthTicks, turnTick, runLengthTicks, &turnEndReason);
            if (turnedTicks >= runLengthTicks) {
                if (state.captureKillerObject && state.baseEscapeTicks < 0) {
                    state.baseEscapeTicks = turnTick;
                    state.baseCrashTicks = candidateResult;
                }
                return horizonTicks;
            }
        }
        return candidateResult;
    }

    int robotScore(PlayLayer* gameLayer, PlayerObject* player1, PlayerObject* player2, bool isDual, int delayTicks, int horizonTicks, int targetTick, SimEnd* simulationEnd) {
        int usualHoldTicks = robotHoldHistory.pick(st(20), 50);
        int bestResult = simulateOrbs(gameLayer, player1, player2, isDual, delayTicks, true, horizonTicks, usualHoldTicks, targetTick, simulationEnd);
        robotUsedHoldTicks = usualHoldTicks;
        if (bestResult >= targetTick || *simulationEnd == SimEnd::StopSearch || isQuickScore) {
            return bestResult;
        }
        for (int holdTicks : ROBOT_HOLD_TICKS) {
            if (std::abs(st(holdTicks) - usualHoldTicks) < st(3)) {
                continue;
            }
            SimEnd trialSimulationEnd;
            int trialResult = simulateOrbs(gameLayer, player1, player2, isDual, delayTicks, true, horizonTicks, st(holdTicks), targetTick, &trialSimulationEnd);
            if (trialResult > bestResult) {
                bestResult = trialResult;
                robotUsedHoldTicks = st(holdTicks);
            }
            if (bestResult >= targetTick) {
                break;
            }
        }
        return bestResult;
    }

    int spiderScore(PlayLayer* gameLayer, PlayerObject* player1, PlayerObject* player2, bool isDual, int delayTicks, int horizonTicks, int releaseAfterTicks, int targetTick,
        SimEnd* simulationEnd) {
        int baseResult = simulateOrbs(gameLayer, player1, player2, isDual, delayTicks, true, horizonTicks, releaseAfterTicks, targetTick, simulationEnd);
        if (baseResult >= targetTick || *simulationEnd == SimEnd::StopSearch || isQuickScore) {
            return baseResult;
        }
        for (int marginTicks : SPIDER_RETAP_TICKS) {
            int retapTick = baseResult - st(marginTicks);
            if (retapTick < st(SPIDER_MIN_RETAP_TICKS)) {
                break;
            }
            int runLengthTicks = std::min(horizonTicks, retapTick + st(16));
            state.retapTick = retapTick;
            SimEnd retapSimulationEnd;
            int retappedTicks = simulateOrbs(gameLayer, player1, player2, isDual, delayTicks, true, runLengthTicks, releaseAfterTicks, runLengthTicks, &retapSimulationEnd);
            state.retapTick = -1;
            if (retappedTicks >= runLengthTicks) {
                if (state.captureKillerObject && state.baseEscapeTicks < 0) {
                    state.baseEscapeTicks = retapTick;
                    state.baseCrashTicks = baseResult;
                }
                return horizonTicks;
            }
        }
        return baseResult;
    }

    int searchSmallest(int horizonTicks, int maxDelayTicks, int baseDelay, int* landingTick, std::function<int(int, int, SimEnd*)> const& scoreFunction,
        double budgetMilliseconds = -1.0, bool isQuiet = false, bool needsFullSearch = false) {
        if (budgetMilliseconds < 0.0) {
            budgetMilliseconds = state.budgetMilliseconds;
        }
        using clock = std::chrono::steady_clock;
        auto startTime = clock::now();
        int targetTick = needsFullSearch ? horizonTicks : std::min(horizonTicks, baseDelay + st(12));
        debugBestDelay = 0;
        debugBestResult = -1;
        for (int candidateDelay = 1; candidateDelay <= maxDelayTicks; ++candidateDelay) {
            SimEnd simulationEnd;
            int candidateResult = scoreFunction(candidateDelay, targetTick, &simulationEnd);
            if (candidateResult > debugBestResult) {
                debugBestResult = candidateResult;
                debugBestDelay = candidateDelay;
            }
            if (simulationEnd == SimEnd::StopSearch) {
                return 0;
            }
            if (candidateResult >= targetTick) {
                *landingTick = candidateResult;
                return candidateDelay;
            }
            // candidates that all die at the same moment are no reason to stop: a tap that is
            // released before the landing changes nothing until the delay carries it that far
            if (std::chrono::duration<double, std::milli>(clock::now() - startTime).count() > budgetMilliseconds) {
                if (!isQuiet) {
                    say("prediction budget hit at +{} ticks", candidateDelay);
                }
                return 0;
            }
        }
        return 0;
    }

    int searchTwoPass(int horizonTicks, int maxDelayTicks, int baseDelay, int* landingTick, std::function<int(int, int, SimEnd*)> const& scoreFunction,
        bool needsFullSearch = false) {
        isQuickScore = true;
        int candidateDelay = searchSmallest(horizonTicks, maxDelayTicks, baseDelay, landingTick, scoreFunction, state.budgetMilliseconds * 0.5, true, needsFullSearch);
        isQuickScore = false;
        if (candidateDelay > 0) {
            return candidateDelay;
        }
        double remainingBudget = state.budgetMilliseconds - clickMs();
        if (remainingBudget < 0.5) {
            say("prediction budget hit (quick pass only)");
            return 0;
        }
        return searchSmallest(horizonTicks, maxDelayTicks, baseDelay, landingTick, scoreFunction, remainingBudget, false, needsFullSearch);
    }

    int shipScore(PlayLayer* gameLayer, PlayerObject* player1, PlayerObject* player2, bool isDual, int delayTicks, bool isDown, int horizonTicks, int targetTick,
        SimEnd* simulationEnd) {
        int candidateResult = simulateOrbs(gameLayer, player1, player2, isDual, delayTicks, isDown, horizonTicks, -1, targetTick, simulationEnd);
        if (candidateResult >= targetTick || *simulationEnd == SimEnd::StopSearch) {
            return candidateResult;
        }
        for (int marginTicks : SHIP_RECOVERY_TICKS) {
            int turnTick = candidateResult - st(marginTicks);
            if (turnTick < st(WAVE_MIN_TURN_TICKS)) {
                break;
            }
            int runLengthTicks = std::min(horizonTicks, turnTick + st(WAVE_ESCAPE_TICKS));
            SimEnd turnEndReason;
            int turnedTicks = simulateOrbs(gameLayer, player1, player2, isDual, delayTicks, isDown, runLengthTicks, turnTick, runLengthTicks, &turnEndReason);
            if (turnedTicks >= runLengthTicks) {
                if (state.captureKillerObject && state.baseEscapeTicks < 0) {
                    state.baseEscapeTicks = turnTick;
                    state.baseCrashTicks = candidateResult;
                }
                return horizonTicks;
            }
        }
        return candidateResult;
    }

    int ufoScore(PlayLayer* gameLayer, PlayerObject* player1, PlayerObject* player2, bool isDual, int delayTicks, int horizonTicks, int releaseAfterTicks, int targetTick,
        SimEnd* simulationEnd) {
        int baseResult = simulateOrbs(gameLayer, player1, player2, isDual, delayTicks, true, horizonTicks, releaseAfterTicks, targetTick, simulationEnd);
        if (baseResult >= targetTick || *simulationEnd == SimEnd::StopSearch || isQuickScore) {
            return baseResult;
        }
        for (int marginTicks : UFO_REFLAP_TICKS) {
            int reflapTick = baseResult - st(marginTicks);
            if (reflapTick < st(4)) {
                break;
            }
            int runLengthTicks = std::min(horizonTicks, reflapTick + st(20));
            state.retapTick = reflapTick;
            SimEnd reflapSimulationEnd;
            int reflappedTicks = simulateOrbs(gameLayer, player1, player2, isDual, delayTicks, true, runLengthTicks, releaseAfterTicks, runLengthTicks, &reflapSimulationEnd);
            state.retapTick = -1;
            if (reflappedTicks >= runLengthTicks) {
                if (state.captureKillerObject && state.baseEscapeTicks < 0) {
                    state.baseEscapeTicks = reflapTick;
                    state.baseCrashTicks = baseResult;
                }
                return horizonTicks;
            }
        }
        return baseResult;
    }

    int searchWave(PlayLayer* gameLayer, PlayerObject* player1, PlayerObject* player2, bool isDual, bool isDown, int horizonTicks, int maxDelayTicks, int baseDelay,
        int* landingTick) {
        isMarginUsed = false;
        using clock = std::chrono::steady_clock;
        auto startTime = clock::now();
        int targetTick = std::min(horizonTicks, baseDelay + st(12));
        debugBestDelay = 0;
        debugBestResult = -1;
        for (int candidateDelay = 1; candidateDelay <= maxDelayTicks; ++candidateDelay) {
            SimEnd simulationEnd;
            int candidateResult = waveScore(gameLayer, player1, player2, isDual, candidateDelay, isDown, horizonTicks, targetTick, &simulationEnd);
            if (candidateResult > debugBestResult) {
                debugBestResult = candidateResult;
                debugBestDelay = candidateDelay;
            }
            if (simulationEnd == SimEnd::StopSearch) {
                return 0;
            }
            if (candidateResult >= targetTick) {
                *landingTick = candidateResult;
                if (state.waveMarginEnabled && candidateDelay + 2 <= maxDelayTicks) {
                    SimEnd firstSimulationEnd, secondSimulationEnd;
                    if (waveScore(gameLayer, player1, player2, isDual, candidateDelay + 1, isDown, horizonTicks, targetTick, &firstSimulationEnd) >= targetTick &&
                        waveScore(gameLayer, player1, player2, isDual, candidateDelay + 2, isDown, horizonTicks, targetTick, &secondSimulationEnd) >= targetTick) {
                        isMarginUsed = true;
                        return candidateDelay + 1;
                    }
                }
                return candidateDelay;
            }
            if (std::chrono::duration<double, std::milli>(clock::now() - startTime).count() > state.budgetMilliseconds) {
                say("prediction budget hit at +{} ticks", candidateDelay);
                return 0;
            }
        }
        return 0;
    }

    int searchDelay(PlayLayer* gameLayer, PlayerObject* player1, PlayerObject* player2, bool isDual, bool isDown, bool hasWave, int horizonTicks, int maxDelayTicks,
        int releaseAfterTicks, int baseDelay, int* landingTick, bool needsFullSearch = false) {
        using clock = std::chrono::steady_clock;
        auto startTime = clock::now();
        auto hasExceededBudget = [&] {
            return std::chrono::duration<double, std::milli>(clock::now() - startTime).count() > state.budgetMilliseconds;
        };

        int targetTick = needsFullSearch ? horizonTicks : std::min(horizonTicks, baseDelay + st(12));
        debugBestDelay = 0;
        debugBestResult = -1;
        int waveBestDelay = 0;
        int waveBestResult = baseDelay;
        for (int candidateDelay = 1; candidateDelay <= maxDelayTicks; ++candidateDelay) {
            SimEnd simulationEnd;
            int candidateResult = simulateOrbs(gameLayer, player1, player2, isDual, candidateDelay, isDown, horizonTicks, releaseAfterTicks, hasWave ? horizonTicks : targetTick, &simulationEnd);
            if (!hasWave && isDown && releaseAfterTicks >= 0 && state.orbUseTick < 0 && state.firstOrbTouchTick > candidateDelay + releaseAfterTicks) {
                // the orb is reached only after the simulated tap releases: retry
                // holding through the touch (jump -> orb arcs over a gap)
                int orbHoldTicks = (state.firstOrbTouchTick - candidateDelay) + st(4);
                candidateResult = simulateOrbs(gameLayer, player1, player2, isDual, candidateDelay, isDown, horizonTicks, orbHoldTicks, targetTick, &simulationEnd);
            }
            if (candidateResult > debugBestResult) {
                debugBestResult = candidateResult;
                debugBestDelay = candidateDelay;
            }
            if (simulationEnd == SimEnd::StopSearch) {
                break;
            }
            if (hasWave) {

                if (candidateResult >= horizonTicks && candidateResult - baseDelay >= candidateDelay * 2 + 6) {
                    waveBestDelay = candidateDelay;
                    waveBestResult = candidateResult;
                    break;
                }
                if (candidateResult >= baseDelay + candidateDelay * 2 + 10 && candidateResult > waveBestResult + 2) {
                    waveBestDelay = candidateDelay;
                    waveBestResult = candidateResult;
                    if (candidateResult >= horizonTicks) {
                        break;
                    }
                }
            }
            else if (candidateResult >= targetTick) {

                SimEnd fullSearchEnd;
                if (candidateResult < horizonTicks && simulateOrbs(gameLayer, player1, player2, isDual, candidateDelay, isDown, horizonTicks, releaseAfterTicks, horizonTicks, &fullSearchEnd) < horizonTicks) {
                    for (int innerIndex = candidateDelay + 1; innerIndex <= maxDelayTicks && !hasExceededBudget(); ++innerIndex) {
                        SimEnd innerSimulationEnd;
                        int innerResult = simulateOrbs(gameLayer, player1, player2, isDual, innerIndex, isDown, horizonTicks, releaseAfterTicks, horizonTicks, &innerSimulationEnd);
                        if (innerSimulationEnd == SimEnd::StopSearch) {
                            break;
                        }
                        if (innerResult >= horizonTicks) {
                            *landingTick = innerResult;
                            return innerIndex;
                        }
                    }
                }
                *landingTick = candidateResult;
                return candidateDelay;
            }
            if (hasExceededBudget()) {
                say("prediction budget hit at +{} ticks", candidateDelay);
                break;
            }
        }
        if (hasWave && waveBestDelay > 0) {
            *landingTick = waveBestResult;
            return waveBestDelay;
        }
        return 0;
    }

    void queueInput(int tickCount, bool isDown) {
        state.queuedInputs.push_back({ tickCount, isDown });
    }

    bool intercept(GJBaseGameLayer* baseGameLayer, bool isDown, bool isFirstPlayer) {
        // a real touch arrived while the launcher's forwarded press is still down:
        // the launcher must not release (or clear flags) under this finger later
        if (state.forwardedPressOwned) {
            state.forwardedPressSuperseded = true;
        }
        if (inEditor()) {
            state.hasAppliedInput = isDown;
            return false;
        }
        clickStartTime = std::chrono::steady_clock::now();
        clickBudget();
        state.clickSimCount = 0;
        state.clickBudgetActive = true;
        struct ClickGuard {
            ~ClickGuard() {
                state.clickBudgetActive = false;
            }
        } clickGuard;
        auto* playLayer = GameManager::get()->m_playLayer;
        if (!playLayer) {
            return false;
        }

        if (playLayer->m_isPaused) {
            // track the finger while paused too, or a release that lands here leaves
            // hasRealInput stale and resume synthesizes a press nobody made
            state.hasRealInput = isDown;
            state.hasAppliedInput = isDown;
            return false;
        }

        auto* gameLevel = playLayer->m_level;
        bool isTwoPlayer = gameLevel && gameLevel->m_twoPlayerMode;
        bool isDual = !isTwoPlayer && playLayer->m_gameState.m_isDualMode && playLayer->m_player2;

        state.isFirstPlayer = isFirstPlayer;
        state.hasRealInput = isDown;
        state.intendedOrbObject = nullptr;
        if (isTwoPlayer) {
            // the queue and the input flags are single shared slots with no player id, so
            // buffering either player here would fire the other player's queued press.
            // two-player levels always play raw instead of sharing that state.
            resetPending();
            state.hasAppliedInput = isDown;
            return false;
        }
        if (!state.isEnabled) {
            state.hasAppliedInput = isDown;
            return false;
        }
        if (playLayer->m_isPlatformer) {
            state.hasAppliedInput = isDown;
            return false;
        }

        auto* player1 = baseGameLayer->m_player1;
        auto* player2 = isDual ? playLayer->m_player2 : nullptr;

        float midTickFraction = 0.f;
        if (state.clickBetweenFramesSync && state.isInRealUpdate && player1 && std::abs(state.tickDeltaX) > 0.01f) {
            midTickFraction = std::clamp((player1->getPosition().x - state.tickStartPositionX) / state.tickDeltaX, 0.f, 0.999f);
        }
        state.firstStepScale = 1.f - midTickFraction;
        struct FirstStepReset {
            ~FirstStepReset() {
                state.firstStepScale = 1.f;
            }
        } firstStepResetState;
        int earlyTicks = midTickFraction > 0.f ? 1 : 0;

        bool hasShip = player1 && (player1->m_isShip || (player2 && player2->m_isShip));
        if (!player1 || player1->m_isDead || (hasShip && !state.shipBufferEnabled)) {
            resetPending();
            state.hasAppliedInput = isDown;
            return false;
        }

        bool isPlayer1Wave = player1->m_isDart;
        bool hasWave = isPlayer1Wave || (player2 && player2->m_isDart);

        // spam guard: clicking faster than the limit, in any gamemode, plays raw and
        // drops whatever was buffered. this has to stay above every path that buffers
        int spamGapTicks = st(hasShip && !hasWave ? std::clamp(state.shipSpamGapTicks, 2, 40) : std::clamp(state.spamGapTicks, 4, 40));
        // count presses only: resetting the gap clock on releases too made ordinary
        // fast tap-tap-tap reach the spam streak
        if (isDown) {
            if (state.ticksSinceInput < spamGapTicks) {
                ++state.rapidInputTicks;
            }
            else {
                state.rapidInputTicks = 0;
            }
            state.ticksSinceInput = 0;
        }
        if (state.rapidInputTicks >= SPAM_STREAK_COUNT) {
            // resetPending clears the streak too, which has to outlive this click
            int const streak = state.rapidInputTicks;
            int const sinceInput = state.ticksSinceInput;
            resetPending();
            state.rapidInputTicks = streak;
            state.ticksSinceInput = sinceInput;
            state.hasAppliedInput = isDown;
            return false;
        }

        bool isOrbUnderClick = player1->m_touchingRings && player1->m_touchingRings->count() > 0;
        if (isDual && player2 && player2->m_touchingRings && player2->m_touchingRings->count() > 0) {
            isOrbUnderClick = true;
        }

        bool orbTimingBypass = state.orbAlignEnabled && state.smartEnabled && state.orbTimingEnabled
            && !(player1->m_isDart || (player2 && player2->m_isDart))
            && !(player1->m_isShip || (player2 && player2->m_isShip));
        if (isDown && isOrbUnderClick && state.queuedInputs.empty() && !orbTimingBypass && !(player1->m_isDart || (player2 && player2->m_isDart))) {
            state.hasAppliedInput = isDown;
            return false;
        }

        if (isDown && state.queuedInputs.empty()) {
            state.releaseShiftTicks = 0;
        }

        bool isMini = (isPlayer1Wave && player1->m_vehicleSize < 1.f) || (player2 && player2->m_isDart && player2->m_vehicleSize < 1.f);

        bool hasUfo = player1->m_isBird || (player2 && player2->m_isBird);
        bool hasSwing = player1->m_isSwing || (player2 && player2->m_isSwing);
        if (isDown && state.isHoldingForOrb) {
            // a new click while the last one is still held for its orb: let go now and judge the
            // new click by itself instead of lining it up behind the hold
            state.isHoldingForOrb = false;
            state.orbHoldFloorTicks = -1;
            state.orbPressDeliveredTick = -1;
            if (state.queuedInputs.size() == 1 && !state.queuedInputs.front().isDown) {
                state.queuedInputs.clear();
                state.inputShiftTicks = 0;
                sendButton(playLayer, false);
            }
        }
        if (!state.queuedInputs.empty()) {
            int afterTicks = state.queuedInputs.back().ticksRemaining;
            int delayTicks = state.inputShiftTicks - earlyTicks;
            // an orb-aligned press was simulated with a holdEstimate-length hold, but
            // the delivered hold is the physical tap duration: floor it so a quick tap
            // cannot release before a hold orb (blue/gravity) is even reached
            if (!isDown && state.orbHoldFloorTicks > 0 && state.queuedInputs.back().isDown) {
                delayTicks = std::max(delayTicks, afterTicks + state.orbHoldFloorTicks);
            }
            // never land on the same tick as the queued input before it: back-to-back
            // deliver in one update would collapse a press+release into a zero-length tap
            if (delayTicks <= afterTicks) {
                delayTicks = afterTicks + 1;
            }
            queueInput(delayTicks, isDown);
            return true;
        }

        if (!isPlayer1Wave) {
            bool hasRobot = player1->m_isRobot;
            bool hasSecondWave = false;
            if (player2 && !hasRobot) {
                hasSecondWave = player2->m_isDart;
                if (!hasSecondWave) {
                    hasRobot = player2->m_isRobot;
                }
            }
            bool isDashing = player1->m_isDashing || (player2 && player2->m_isDashing);
            if (!hasSecondWave && !isDown && !hasRobot && !isDashing && !hasShip) {
                if (state.orbHoldFloorTicks > 0 && state.orbPressDeliveredTick >= 0) {
                    int floorDelayTicks = state.orbHoldFloorTicks - (currentTick - state.orbPressDeliveredTick);
                    if (floorDelayTicks > 0) {
                        int shiftDelayTicks = state.releaseShiftTicks > 0 ? state.releaseShiftTicks - earlyTicks : 0;
                        state.inputShiftTicks = state.releaseShiftTicks;
                        state.releaseShiftTicks = 0;
                        queueInput(std::max(shiftDelayTicks, floorDelayTicks), false);
                        return true;
                    }
                    state.orbHoldFloorTicks = -1;
                    state.orbPressDeliveredTick = -1;
                }
                if (state.releaseShiftTicks > 0) {
                    state.inputShiftTicks = state.releaseShiftTicks;
                    state.releaseShiftTicks = 0;
                    queueInput(state.inputShiftTicks - earlyTicks, false);
                    return true;
                }
                state.hasAppliedInput = false;
                return false;
            }
        }

        bool hasFlyer = isFlying(player1) || (player2 && isFlying(player2));
        int groundHorizon = std::clamp(state.groundHorizonTicks, 48, 240);
        if (!hasFlyer && state.ticksAllModes + 48 > groundHorizon) {
            groundHorizon = std::min(state.ticksAllModes + 48, 288);
        }
        int horizonTicks = st(hasFlyer ? 48 : groundHorizon);
        if (hasWave) {
            horizonTicks = fullWaveHorizon(isMini);
        }
        int const stageDelayTicks = hasWave ? state.ticksWaveMode : (hasShip ? std::clamp(state.shipMaxDelayTicks, 0, 16) : state.ticksAllModes);
        int const modeDelayTicks = hasWave ? 0 : modeTicksAt(activeModeIndex());
        int maxDelayTicks = st(modeDelayTicks > 0 ? modeDelayTicks : stageDelayTicks);
        if (maxDelayTicks <= 0) {
            state.hasAppliedInput = isDown;
            return false;
        }

        bool hasAnyRobot = player1->m_isRobot || (player2 && player2->m_isRobot);
        int releaseAfterTicks = -1;
        if (isDown && !hasWave && !hasShip) {
            releaseAfterTicks = hasAnyRobot ? robotHoldHistory.pick(-1, 50) : holdEstimate();
        }

        bool isGrounded = player1->m_isOnGround && (!player2 || player2->m_isOnGround);
        state.heldOrbObject = nullptr;
        state.heldOrbTick = -1;
        state.isHeldOrbPlayable = false;
        if (isDown && !hasWave && !hasShip && state.orbAlignEnabled && state.smartEnabled && (!isGrounded || state.orbAlignToGround || isOrbUnderClick)) {
            int orbLandingTick = 0;
            int candidateDelay = alignOrb(playLayer, player1, player2, isDual, horizonTicks, releaseAfterTicks, state.lastOrbDelayTicks, maxDelayTicks, &orbLandingTick, isGrounded && !state.orbAlignToGround);
            if (candidateDelay > 0) {
                say("orb {} +{}t ({:g}f) -> {}t", state.wasOrbTiming ? "timing" : "press", candidateDelay, candidateDelay * TICK_DURATION, orbLandingTick);
                state.inputShiftTicks = candidateDelay;
                state.lastOrbDelayTicks = candidateDelay;
                queueInput(candidateDelay - earlyTicks, isDown);
                state.orbHoldFloorTicks = state.orbAlignedHoldTicks > 0 ? state.orbAlignedHoldTicks : (releaseAfterTicks > 0 ? releaseAfterTicks : -1);
                state.orbPressDeliveredTick = -1;
                return true;
            }
        }
        // only the cube and the ball: in the other modes a press in the air does something itself
        if (hasFlyer || hasAnyRobot || player1->m_isSpider || (player2 && player2->m_isSpider)) {
            state.heldOrbObject = nullptr;
            state.heldOrbTick = -1;
        }
        // the click takes its orb and leaves time for the next one: it is played right away. a
        // longer search could find a delay that lives longer, but the click would feel lost
        if (state.heldOrbTick >= 0 && state.isHeldOrbPlayable) {
            holdPressUntilOrb();
            state.hasAppliedInput = isDown;
            return false;
        }

        SimEnd simulationEnd;
        bool isCubeStyleWave = hasWave;
        bool isRobotPress = isDown && hasAnyRobot && !hasWave && state.robotSmartEnabled;
        bool hasSpider = player1->m_isSpider || (player2 && player2->m_isSpider);
        bool isSpiderPress = isDown && hasSpider && !hasWave && !isRobotPress && state.spiderSmartEnabled;
        bool isUfoPress = isDown && hasUfo && !hasWave && !hasShip && state.ufoSmartEnabled;
        bool isSwingPress = isDown && hasSwing && !hasWave && !hasShip && !isUfoPress && state.swingSmartEnabled;
        isUfoPress = isUfoPress || isSwingPress;
        bool isShipInput = hasShip && !hasWave;

        state.hasBaseTouchedDown = false;
        int baseDelay = isCubeStyleWave ? waveScore(playLayer, player1, player2, isDual, 0, isDown, horizonTicks, horizonTicks, &simulationEnd)
                 : isRobotPress    ? robotScore(playLayer, player1, player2, isDual, 0, horizonTicks, horizonTicks, &simulationEnd)
                 : isSpiderPress   ? spiderScore(playLayer, player1, player2, isDual, 0, horizonTicks, releaseAfterTicks, horizonTicks, &simulationEnd)
                 : isUfoPress      ? ufoScore(playLayer, player1, player2, isDual, 0, horizonTicks, releaseAfterTicks, horizonTicks, &simulationEnd)
                 : isShipInput     ? shipScore(playLayer, player1, player2, isDual, 0, isDown, horizonTicks, horizonTicks, &simulationEnd)
                                 : simulateOrbs(playLayer, player1, player2, isDual, 0, isDown, horizonTicks, releaseAfterTicks, horizonTicks, &simulationEnd);

        std::string tickTagText = midTickFraction > 0.f ? fmt::format(" @{:.2f}", midTickFraction) : std::string();
        if (baseDelay >= horizonTicks) {
            holdPressUntilOrb();
            state.hasAppliedInput = isDown;
            return false;
        }

        bool isGroundPress = isDown && !hasFlyer && !hasAnyRobot && !hasSpider && !hasWave;
        if (isGroundPress && state.lateCrashTicks > 0 && baseDelay >= st(state.lateCrashTicks) && state.hasBaseTouchedDown) {
            holdPressUntilOrb();
            state.hasAppliedInput = isDown;
            return false;
        }

        int landingTick = 0;
        int savedTick = 0;
        int neededTicks = (isGroundPress || isRobotPress || isUfoPress) ? horizonTicks : std::min(horizonTicks, baseDelay + st(12));

        savedTick = isCubeStyleWave ? searchWave(playLayer, player1, player2, isDual, isDown, horizonTicks, maxDelayTicks, baseDelay, &landingTick)
              : isRobotPress    ? searchTwoPass(horizonTicks, maxDelayTicks, baseDelay, &landingTick, [&](int candidateDelay, int targetTick, SimEnd* simulationEnd) {
                    return robotScore(playLayer, player1, player2, isDual, candidateDelay, horizonTicks, targetTick, simulationEnd);
                }, true)
              : isSpiderPress   ? searchTwoPass(horizonTicks, maxDelayTicks, baseDelay, &landingTick, [&](int candidateDelay, int targetTick, SimEnd* simulationEnd) {
                    return spiderScore(playLayer, player1, player2, isDual, candidateDelay, horizonTicks, releaseAfterTicks, targetTick, simulationEnd);
                })
              : isShipInput     ? searchSmallest(horizonTicks, maxDelayTicks, baseDelay, &landingTick, [&](int candidateDelay, int targetTick, SimEnd* simulationEnd) {
                    return shipScore(playLayer, player1, player2, isDual, candidateDelay, isDown, horizonTicks, targetTick, simulationEnd);
                })
              : isUfoPress      ? searchTwoPass(horizonTicks, maxDelayTicks, baseDelay, &landingTick, [&](int candidateDelay, int targetTick, SimEnd* simulationEnd) {
                    return ufoScore(playLayer, player1, player2, isDual, candidateDelay, horizonTicks, releaseAfterTicks, targetTick, simulationEnd);
                }, true)
                              : searchDelay(playLayer, player1, player2, isDual, isDown, hasWave, horizonTicks, maxDelayTicks, releaseAfterTicks, baseDelay, &landingTick,
                                    isGroundPress);

        // in the air a press is there for an orb, and what follows an orb is often the next click
        // rather than a safe landing. so a delay that takes an orb and lives clearly longer than
        // the press as it is counts as a save, even when it does not last the whole look-ahead
        if (savedTick <= 0 && isGroundPress && (!isGrounded || isOrbUnderClick) && debugBestDelay > 0
            && debugBestResult >= baseDelay + st(ORB_SAVE_MIN_GAIN_TICKS)) {
            int const orbDelay = debugBestDelay;
            SimEnd orbSaveEnd;
            int const orbResult = simulate(playLayer, player1, player2, isDual, orbDelay, true, horizonTicks, releaseAfterTicks, horizonTicks, &orbSaveEnd);
            if (orbSaveEnd == SimEnd::Ok && state.pressOrbRingObject && orbRingEnabled(state.pressOrbRingObject)
                && orbResult >= baseDelay + st(ORB_SAVE_MIN_GAIN_TICKS)) {
                savedTick = orbDelay;
                landingTick = orbResult;
            }
        }

        if (savedTick <= 0) {
            say("no save: {}{} dies in {}t (max {}t, best +{}t -> {}t of {})", isDown ? "press" : "release", tickTagText, baseDelay, maxDelayTicks,
                debugBestDelay, debugBestResult, horizonTicks);
            holdPressUntilOrb();
            state.hasAppliedInput = isDown;
            return false;
        }

        int savedOrbHoldFloorTicks = -1;
        if (isDown && !isCubeStyleWave && !isRobotPress && !isSpiderPress && !isUfoPress && !isShipInput
            && state.pressOrbRingObject && state.orbUseTick >= savedTick) {
            savedOrbHoldFloorTicks = (state.orbUseTick - savedTick) + st(4);
        }
        if (isDown && !state.skipPressHandling) {
            SimEnd verificationEnd;
            int verificationHorizonTicks = st(8);
            state.retapTick = -1;
            state.orbClickEnabled = false;
            simulate(playLayer, player1, player2, isDual, savedTick, isDown, verificationHorizonTicks, -1, verificationHorizonTicks, &verificationEnd);
            // only reject when alignOrb actually picked a ring: with no intended ring a
            // delayed press that arcs into an orb is a legitimate save, not a wrong orb
            if (state.intendedOrbObject && state.pressOrbRingObject != state.intendedOrbObject) {
                if (state.explainEnabled) {
                    say("orb save +{}t rejected: press would use {}, not the clicked orb", savedTick,
                        state.pressOrbRingObject ? "a different ring" : "no ring");
                }
                state.hasAppliedInput = isDown;
                return false;
            }
        }

        // a click that takes an orb when it is played right away was meant for that orb. a delay
        // that survives by going past the orb would make the click look like it never registered.
        // both runs keep the button down, because the player may do that too
        if (state.heldOrbTick >= 0) {
            SimEnd orbCheckEnd;
            int const orbCheckTicks = state.heldOrbTick + st(8);
            simulate(playLayer, player1, player2, isDual, savedTick, true, orbCheckTicks, -1, orbCheckTicks, &orbCheckEnd);
            if (state.pressOrbRingObject != state.heldOrbObject || state.pressOrbFiredTick < 0) {
                say("orb click kept: +{}t would have skipped the orb", savedTick);
                holdPressUntilOrb();
                state.hasAppliedInput = isDown;
                return false;
            }
        }

        if (isRobotPress) {
            releaseAfterTicks = robotUsedHoldTicks;
        }
        say("saved {}{} +{}t ({:g}f)  {}->{}  [max {}]{}", isDown ? "press" : "release", tickTagText, savedTick, savedTick * TICK_DURATION, baseDelay, landingTick, maxDelayTicks,
            isCubeStyleWave && isMarginUsed ? std::string("  +margin")
            : isRobotPress ? fmt::format("  hold {}t", robotUsedHoldTicks) : std::string());
        state.inputShiftTicks = savedTick;
        queueInput(savedTick - earlyTicks, isDown);
        if (savedOrbHoldFloorTicks > 0) {
            state.orbHoldFloorTicks = savedOrbHoldFloorTicks;
            state.orbPressDeliveredTick = -1;
        }
        return true;
    }

    void setStageIndex(int stageIndex) {
        g_stageKeyCapture = false;
        int nextIndex = (stageIndex % stageTotalCount() + stageTotalCount()) % stageTotalCount();
        bool didChange = nextIndex != state.stageIndex;
        state.stageIndex = nextIndex;
        Mod::get()->setSavedValue("stage", state.stageIndex);
        resetPending();
        auto* gameLayer = GameManager::get()->m_playLayer;
        // never synthesize a handleButton into a paused layer: pauseGame/resume already
        // resync applied input, and sending a button while paused runs player code outside
        // the normal update merge
        if (gameLayer && !gameLayer->m_isPaused && !state.wasAutoReleased && state.hasAppliedInput != state.hasRealInput) {
            sendButton(gameLayer, state.hasRealInput);
        }
        applyStage();
        refreshAfterflowOverlay();
        if (didChange) {
            say("stage set -> {}", stageBanner());
        }
    }

    void cycleStage(int stageDirection = 1) {
        if (inEditor() || g_stageKeyCapture) {
            return;
        }
        int previousIndex = state.stageIndex;
        setStageIndex(previousIndex + stageDirection);
        if (state.stageIndex != previousIndex) {
            say("{} cycle -> {}", stageKey(), stageBanner());
        }
    }

    void jumpToStage(int stageIndex) {
        if (inEditor() || g_stageKeyCapture) {
            return;
        }
        if (stageIndex < 0 || stageIndex >= stageTotalCount()) {
            return;
        }
        if (stageIndex == state.stageIndex) {
            return;
        }
        setStageIndex(stageIndex);
        say("{} -> {}", stageKeyText(stageIndex), stageBanner());
    }

    void setupStageKeybinds() {
        if (isMobileHost()) {
            // the direct keyboard listener in setupKeybinds handles stage hotkeys on mobile
            // once a physical keyboard is active, so no duplicate listener is needed here
            return;
        }
        static auto stageKeyInputListener = KeyboardInputEvent().listen([](KeyboardInputData& data) {
            if (data.action != KeyboardInputData::Action::Press) {
                return false;
            }
            if (g_stageKeyCapture || keyIsTypingText(data.key)) {
                return false;
            }
            Keybind pressed(data.key, data.modifiers);
            for (int stageIndex = 0; stageIndex < STAGE_TABLE_SIZE + CUSTOM_STAGE_LIMIT; ++stageIndex) {
                auto settingName = stageKeySetting(stageIndex);
                if (settingName.empty() || !keybindOnSetting(settingName, pressed)) {
                    continue;
                }
                jumpToStage(stageIndex);
                return true;
            }
            return false;
        });
        (void)stageKeyInputListener;
    }

    void startCycleWatcher() {
        // one watcher per process, however often load paths re-run
        static bool watcherStarted = false;
        if (watcherStarted) {
            return;
        }
        watcherStarted = true;
        std::error_code errorCode;
        std::filesystem::remove(cycleTriggerPath(), errorCode);
        try {
            std::thread([] {
                while (true) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    auto triggerPath = cycleTriggerPath();
                    std::error_code errorCode;
                    if (!std::filesystem::exists(triggerPath, errorCode) || errorCode) {
                        continue;
                    }
                    std::filesystem::remove(triggerPath, errorCode);
                    geode::queueInMainThread([] {
                        cycleStage();
                    });
                }
            }).detach();
        }
        catch (...) {
            log::warn("could not start cycle watcher");
        }
    }

    void deliverPending(PlayLayer* gameLayer, PlayerObject* playerObject) {
        if (gameLayer->m_isPaused) {
            return;
        }
        if (state.ticksSinceInput <= 998) {
            ++state.ticksSinceInput;
        }
        bool isTwoPlayer = gameLayer->m_level && gameLayer->m_level->m_twoPlayerMode;
        bool isDual = !isTwoPlayer && gameLayer->m_gameState.m_isDualMode && gameLayer->m_player2;
        if (!state.shipBufferEnabled && (playerObject->m_isShip || (isDual && gameLayer->m_player2->m_isShip))) {
            resetPending();
            if (state.hasAppliedInput != state.hasRealInput) {
                sendButton(gameLayer, state.hasRealInput);
            }
            return;
        }

        if (state.queuedInputs.empty()) {
            if (state.hasAppliedInput != state.hasRealInput) {
                sendButton(gameLayer, state.hasRealInput);
            }
            sweepGhostLayer();
            return;
        }

        while (!state.queuedInputs.empty() && state.queuedInputs.front().ticksRemaining <= 0) {
            bool isDown = state.queuedInputs.front().isDown;
            state.queuedInputs.pop_front();
            state.releaseShiftTicks = isDown ? state.inputShiftTicks : 0;
            if (isDown && state.orbHoldFloorTicks > 0) {
                state.orbPressDeliveredTick = currentTick;
            }
            else if (!isDown && state.orbHoldFloorTicks > 0) {
                state.orbHoldFloorTicks = -1;
                state.orbPressDeliveredTick = -1;
            }
            if (isDown != state.hasAppliedInput) {
                sendButton(gameLayer, isDown);
            }
        }
        for (auto& queuedInput : state.queuedInputs) {
            --queuedInput.ticksRemaining;
        }
        if (state.queuedInputs.empty()) {
            state.inputShiftTicks = 0;
            // a buffered press's release shift must expire with the burst: keeping
            // it would silently delay the next release, however long the hold lasted
            state.releaseShiftTicks = 0;
        }
    }
}

$on_mod(Loaded) {
    log::info("afterflow: load start ({})", hostOSName());
    setupModListEntry();

    constexpr int STAGE_SCHEMA_VERSION = 2;
    int savedStageIndex = std::clamp(Mod::get()->getSavedValue<int>("stage", 0), 0, stageTotalCount() - 1);
    if (Mod::get()->getSavedValue<int>("stage-schema", 1) < STAGE_SCHEMA_VERSION) {
        if (savedStageIndex == 6) {
            savedStageIndex = stageTotalCount() - 1;
        }
        Mod::get()->setSavedValue("stage", savedStageIndex);
        Mod::get()->setSavedValue("stage-schema", STAGE_SCHEMA_VERSION);
    }
    state.stageIndex = savedStageIndex;
    migrateMobileDefaults231();
    readSettings();
    applyStage();
    removeLegacyTerminalLogs();
    resetTerminalLog();
    if (!isMobileHost()) {
        startCycleWatcher();
    }
    setupKeybinds();
    setupStageKeybinds();
    static auto sceneListener = SceneEvent().listen([](CCScene* scene) {
        // A scene event is the one moment where the scene is guaranteed to be alive, so
        // this is where the editor lookup and the overlay are set up.
        g_currentScene = scene;
        g_currentSceneIsEditor = scene && findDescendant<LevelEditorLayer>(scene) != nullptr;
        // keep the sticky editor flag in step with the scene that actually arrived, so a
        // missed editor exit/init can never wedge the keybinds off for the whole session
        g_inEditor = g_currentSceneIsEditor;
        // the overlay of the previous scene goes away with that scene: detach it
        // (stop actions, unschedule) instead of orphaning it in the old scene
        detachAfterflowOverlay();
        attachAfterflowOverlay(scene);
    });
    (void)sceneListener;
    listenForSettingChanges<bool>("terminal-enabled", [](bool enabled) {
        writeTerminalFlags();
        if (!enabled) {
            closeTerminal();
        }
        // the panel button follows the same switch, live
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->queueRebuildDeck();
        }
    });
    // both floating-button switches apply where they are read: the in-game float via
    // the overlay launcher, the pause-menu one via the pause layer's own button
    static auto gameButtonListener = listenForSettingChanges<bool>("mobile-floating-button-in-game", [](bool) {
        refreshMobileButtons();
    });
    static auto pauseButtonListener = listenForSettingChanges<bool>("mobile-floating-button-pause-menu", [](bool) {
        refreshMobileButtons();
    });
    static auto shadowToggleListener = listenForSettingChanges<bool>("mobile-shadow-toggle", [](bool on) {
        refreshMobileButtons();
        if (on) {
            // shadow must never be a one-way trap: the panel row toggles it back,
            // but the panel itself is only reachable through a button - so keep
            // the overlay deck touchable regardless of the shadow state
            if (auto* overlay = activeAfterflowOverlay()) {
                overlay->setTouchEnabled(true);
            }
        }
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->refresh();
        }
    });
    static auto primaryColorListener = listenForSettingChanges<ccColor3B>("ui-primary-color", [](ccColor3B) {
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->queueRebuildDeck();
        }
    });
    static auto secondaryColorListener = listenForSettingChanges<ccColor3B>("ui-secondary-color", [](ccColor3B) {
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->queueRebuildDeck();
        }
    });
    // surface and text colors feed the same deck, so they rebuild live like the accents do;
    // without a listener they only took effect on the next manual rebuild
    static auto surfaceColorListener = listenForSettingChanges<ccColor3B>("ui-surface-color", [](ccColor3B) {
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->queueRebuildDeck();
        }
    });
    static auto textColorListener = listenForSettingChanges<ccColor3B>("ui-text-color", [](ccColor3B) {
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->queueRebuildDeck();
        }
    });
    static auto panelScaleListener = listenForSettingChanges<double>("ui-panel-scale", [](double) {
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->queueRebuildDeck();
        }
    });
    // the whole deck is built with the strings of the active language, and the labels also
    // switch font, so a language change needs a full rebuild
    static auto languageListener = listenForSettingChanges<std::string>("ui-language", [](std::string const&) {
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->queueRebuildDeck();
        }
    });
    static auto fontScaleListener = listenForSettingChanges<double>("ui-font-scale", [](double) {
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->queueRebuildDeck();
        }
    });
    static auto styleListener = listenForSettingChanges<std::string>("ui-style", [](std::string const&) {
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->queueRebuildDeck();
        }
    });
    static auto glassListener = listenForSettingChanges<bool>("ui-glass", [](bool glassOn) {
        // keep the style string in step when the legacy switch moves on its own; both
        // glass-family styles count as "on" so frosted is never rewritten to classic
        bool const glassFamily = getUIGlass();
        if (glassOn && !glassFamily) {
            Mod::get()->setSettingValue<std::string>("ui-style", uiStyleName(UiStyle::Glass));
        }
        else if (!glassOn && glassFamily) {
            Mod::get()->setSettingValue<std::string>("ui-style", uiStyleName(UiStyle::Classic));
        }
        // the panel has to be hidden while the backdrop is grabbed, or the glass would mirror itself
        auto* overlay = activeAfterflowOverlay();
        if (overlay) {
            overlay->queueRebuildDeck();
        }
        if (glassOn && overlay) {
            // defer the capture out of the touch dispatch that wrote this setting:
            // captureBackdropWhenReady hides the overlay and re-visits the scene,
            // which inside ccTouchEnded leaves half-rebuilt deck buttons dead.
            // queued behind the rebuild above either way (main-thread FIFO).
            Loader::get()->queueInMainThread([overlay] {
                if (activeAfterflowOverlay() == overlay) {
                    glass::captureBackdropWhenReady(overlay);
                }
            });
        }
    });
    (void)styleListener;
    (void)primaryColorListener;
    (void)gameButtonListener;
    (void)pauseButtonListener;
    (void)shadowToggleListener;
    (void)secondaryColorListener;
    (void)surfaceColorListener;
    (void)textColorListener;
    (void)panelScaleListener;
    (void)languageListener;
    (void)fontScaleListener;
    (void)glassListener;
    say("starting mode: {}", stageBanner());
    say("{} cycles anywhere: 2/2 -> 4/4 -> 8/8 -> 16/8 -> 24/12 -> 32/16 -> 40/20 -> off", stageKey());
    if (isMobileHost()) {
        say("tap the afterflow logo to open the control deck");
    }
    else {
        say("{} opens the control deck", panelKey());
    }
    say("host os: {} ({})", hostOSName(), hostOSDescription());
    log::info("afterflow: load complete");
}

class $modify(BufPlayLayer, PlayLayer) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("PlayLayer::destroyPlayer", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayLayer::playEndAnimationToPos", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayLayer::pauseGame", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayLayer::resume", MOD_HOOK_PRIORITY);
    }

    void destroyPlayer(PlayerObject* playerObject, GameObject* gameObject) {

        if (state.isSimulating || isGhost(playerObject)) {
            if (state.isSimulating) {
                state.hasGhostDied = true;
            }
            return;
        }
        bool wasAlreadyDead = playerObject && playerObject->m_isDead;
        PlayLayer::destroyPlayer(playerObject, gameObject);
        if (!playerObject || wasAlreadyDead || !playerObject->m_isDead) {
            return;
        }
        // in two-player levels the shared flags track whichever player tapped last;
        // clearing one side here would make deliverPending synthesize a press or
        // release for the wrong player, so leave the (equal) flags alone there
        if (m_level && m_level->m_twoPlayerMode) {
            return;
        }
        resetPending();
        state.hasAppliedInput = false;
        state.hasRealInput = false;
        state.rapidInputTicks = 0;
        forgetPress();
    }

    bool init(GJGameLevel* gameLevel, bool dontCreateObjects) {
        GhostCreateGuard createGuard;
        if (!PlayLayer::init(gameLevel, dontCreateObjects)) {
            return false;
        }
        g_inEditor = false;
        dropGhosts();
        state.ghostsLostOnExit = nullptr;
        readSettings();
        applyStage();
        // defer ghost creation to the first player updates (see
        // ghostsPendingCreate): by then the whole init hook chain has
        // returned and other mods' per-level state exists
        state.ghostOwner = this;
        state.ghostsPendingCreate = true;
        state.ghostsPendingAge = 0;
        checkForUpdates(false);
        state.hasRealInput = false;
        state.hasAppliedInput = false;
        state.isFirstPlayer = true;
        state.ticksSinceInput = 999;
        state.rapidInputTicks = 0;
        state.wasAutoReleased = false;
        forgetPress();
        resetPending();
        scheduleAfterflowOverlay(this);
        return true;
    }

    void onQuit() {
        resetPending();
        dropGhosts(true, this);
        PlayLayer::onQuit();
    }

    void onExit() {
        log::info("afterflow: PlayLayer onExit, dropping ghosts");
        // detach before releasing: release-only leaves ghosts parented to the dying
        // layer, and their destructors then run against a half-torn-down parent
        // (fast escape-exit crashes); detaching destroys them here, layer alive.
        // keyed to this owner: the second (cleanup) onExit must not drop a
        // fast-re-entered next level's ghosts - see dropGhosts
        dropGhosts(true, this);
        state.ghostsLostOnExit = this;
        PlayLayer::onExit();
    }

    void resetLevel() {
        // fresh simulation ghosts per attempt, exactly like init: copyState does not
        // reset the ghosts' own containers/effect nodes, so reusing them across
        // respawns poisons predictions until the level is re-entered. dropGhosts also
        // discards any leaked snapshots/sets without restoring into freed objects.
        // Creation is deferred to the next update tick, like init: on Android
        // resetLevel also runs inside PlayLayer::init (setupHasCompleted),
        // before the real players exist, and creating PlayerObjects inside
        // that hook chain crashed streak initialization on level entry.
        dropGhosts();
        state.ghostOwner = this;
        state.ghostsPendingCreate = true;
        state.ghostsPendingAge = 0;
        forgetPress();
        state.hasRealInput = false;
        state.hasAppliedInput = false;
        state.wasAutoReleased = false;
        state.ticksSinceInput = 999;
        state.rapidInputTicks = 0;
        state.lastOrbDelayTicks = 0;
        state.tickDeltaX = 0.f;
        state.tickLengthSeconds = TICK_DURATION;
        state.tickOutlierStreak = 0;
        {
            // vanilla resetLevel rebuilds the real players and may tick them;
            // the deferred-creation fallback must not fire inside that chain
            GhostCreateGuard createGuard;
            PlayLayer::resetLevel();
        }
    }

    void resetLevelFromStart() {
        // practice-restart path: queued inputs and streak state must not survive it.
        // mirror resetLevel's non-ghost resets: a hold sample or applied-input
        // flag spanning the restart would synthesize inputs for the wrong
        // attempt (pauseGame/resume already forgetPress for the same reason)
        resetPending();
        forgetPress();
        state.hasRealInput = false;
        state.hasAppliedInput = false;
        state.wasAutoReleased = false;
        state.rapidInputTicks = 0;
        state.ticksSinceInput = 999;
        state.lastOrbDelayTicks = 0;
        state.tickDeltaX = 0.f;
        state.tickLengthSeconds = TICK_DURATION;
        state.tickOutlierStreak = 0;
        {
            GhostCreateGuard createGuard;
            PlayLayer::resetLevelFromStart();
        }
    }


    void pauseGame(bool isUnfocused) {
        resetPending();
        state.rapidInputTicks = 0;
        state.ticksSinceInput = 999;
        state.wasAutoReleased = false;
        forgetPress();
        sweepGhostLayer();
        PlayLayer::pauseGame(isUnfocused);
    }

    void resume() {
        resetPending();
        // flags deliberately not resynced here: a finger still held through the pause
        // must re-apply via deliverPending's sync, and releases that were delivered
        // while paused already updated both flags in intercept's paused branch.
        // (Resyncing real=applied here silently ate holds that spanned the pause.)
        state.rapidInputTicks = 0;
        state.ticksSinceInput = 999;
        state.wasAutoReleased = false;
        forgetPress();
        sweepGhostLayer();
        PlayLayer::resume();
    }

    void playEndAnimationToPos(CCPoint targetPosition) {
        if (state.isSimulating) {
            return;
        }
        PlayLayer::playEndAnimationToPos(targetPosition);
    }
};

namespace {
    CCMenuItemSpriteExtra* findPauseSettingsButton(CCNode* root) {
        if (auto* byId = typeinfo_cast<CCMenuItemSpriteExtra*>(root->getChildByIDRecursive("options-button"))) {
            return byId;
        }
        auto* gearFrame = CCSpriteFrameCache::get()->spriteFrameByName("GJ_optionsBtn02_001.png");
        if (!gearFrame) {
            return nullptr;
        }
        std::function<CCMenuItemSpriteExtra*(CCNode*)> search = [&](CCNode* node) -> CCMenuItemSpriteExtra* {
            auto* children = node->getChildren();
            if (!children) {
                return nullptr;
            }
            for (auto* child : CCArrayExt<CCNode*>(children)) {
                if (auto* item = typeinfo_cast<CCMenuItemSpriteExtra*>(child)) {
                    if (auto* sprite = typeinfo_cast<CCSprite*>(item->getNormalImage())) {
                        if (sprite->isFrameDisplayed(gearFrame)) {
                            return item;
                        }
                    }
                }
                if (auto* found = search(child)) {
                    return found;
                }
            }
            return nullptr;
        };
        return search(root);
    }
}

namespace {
    constexpr char const* PAUSE_BUTTON_X_KEY = "pause-button-x";
    constexpr char const* PAUSE_BUTTON_Y_KEY = "pause-button-y";
    constexpr float PAUSE_BUTTON_DRAG_SLOP = 12.f;
    constexpr float PAUSE_BUTTON_TOUCH_PAD = 12.f;

    CCRect pauseSafeArea() {
        auto safeArea = geode::utils::getSafeAreaRect();
        if (safeArea.size.width <= 1.f || safeArea.size.height <= 1.f) {
            auto winSize = CCDirector::get()->getWinSize();
            safeArea = CCRect(0.f, 0.f, winSize.width, winSize.height);
        }
        return safeArea;
    }

    CCNode* makePauseButtonFace(float size) {
        auto* face = CCNode::create();
        if (!face) {
            return nullptr;
        }
        face->setContentSize(CCSize(size, size));
        face->setAnchorPoint(CCPoint(0.5f, 0.5f));

        for (int ring = 5; ring >= 1; --ring) {
            auto* copy = makeLogoMark(size);
            if (!copy) {
                break;
            }
            float const grow = 1.f + 0.048f * static_cast<float>(ring);
            copy->setScale(copy->getScale() * grow);
            copy->setAnchorPoint(CCPoint(0.5f, 0.5f));
            copy->setPosition(CCPoint(size * 0.5f, size * 0.5f));
            // the logo shader already paints the mark with the accent color, so the
            // halo copies only need the add blend and their opacity
            copy->setOpacity(static_cast<GLubyte>(14 + (5 - ring) * 14));
            copy->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
            face->addChild(copy, 0);
        }

        if (auto* logo = makeLogoMark(size)) {
            logo->setAnchorPoint(CCPoint(0.5f, 0.5f));
            logo->setPosition(CCPoint(size * 0.5f, size * 0.5f));
            face->addChild(logo, 1);
        }
        else if (face->getChildrenCount() == 0) {
            // logo sprites failed to load (e.g. resource lookup on iOS): draw a
            // filled disc so the button is visible and findable, not an invisible
            // touch region
            auto* disc = CCDrawNode::create();
            if (disc) {
                disc->drawCircle(CCPoint(size * 0.5f, size * 0.5f), size * 0.38f, ccc4f(0.15f, 0.35f, 0.6f, 0.9f), 1.5f, ccc4f(0.35f, 0.75f, 1.f, 1.f), 32);
                face->addChild(disc, 1);
            }
        }
        return face;
    }
}

class AfterflowPauseButton : public CCLayer {
public:
    static AfterflowPauseButton* create(float size) {
        auto* node = new AfterflowPauseButton();
        if (node && node->init(size)) {
            node->autorelease();
            return node;
        }
        CC_SAFE_DELETE(node);
        return nullptr;
    }

    void settleAt(CCPoint const& fallback) {
        auto safeArea = pauseSafeArea();
        CCPoint target = fallback;
        double savedX = Mod::get()->getSavedValue<double>(PAUSE_BUTTON_X_KEY, -1.0);
        double savedY = Mod::get()->getSavedValue<double>(PAUSE_BUTTON_Y_KEY, -1.0);
        if (savedX >= 0.0 && savedX <= 1.0 && savedY >= 0.0 && savedY <= 1.0) {
            CCPoint world(
                safeArea.getMinX() + static_cast<float>(savedX) * safeArea.size.width,
                safeArea.getMinY() + static_cast<float>(savedY) * safeArea.size.height
            );
            target = windowToLocal(world);
        }
        setHomePosition(target);
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (!touch || !m_face || !isVisible()) {
            return false;
        }
        CCPoint local = convertTouchToNodeSpace(touch);
        float const reach = m_size * 0.5f + PAUSE_BUTTON_TOUCH_PAD;
        float deltaX = local.x - m_home.x;
        float deltaY = local.y - m_home.y;
        if (deltaX * deltaX + deltaY * deltaY > reach * reach) {
            return false;
        }
        m_dragging = true;
        m_moved = false;
        m_dragStart = local;
        m_dragOffset = CCPoint(m_home.x - local.x, m_home.y - local.y);
        m_face->stopAllActions();
        m_face->runAction(CCScaleTo::create(0.08f, 0.9f));
        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        if (!m_dragging || !m_face || !touch) {
            return;
        }
        CCPoint local = convertTouchToNodeSpace(touch);
        float deltaX = local.x - m_dragStart.x;
        float deltaY = local.y - m_dragStart.y;
        if (!m_moved && deltaX * deltaX + deltaY * deltaY > PAUSE_BUTTON_DRAG_SLOP * PAUSE_BUTTON_DRAG_SLOP) {
            m_moved = true;
            m_face->stopAllActions();
            m_face->runAction(CCScaleTo::create(0.08f, 1.08f));
        }
        if (!m_moved) {
            return;
        }
        setHomePosition(CCPoint(local.x + m_dragOffset.x, local.y + m_dragOffset.y));
    }

    void ccTouchEnded(CCTouch* touch, CCEvent*) override {
        if (!m_dragging) {
            return;
        }
        m_dragging = false;
        if (!isVisible()) {
            // hidden mid-press (setting toggled): never toggle the panel on lift
            return;
        }
        if (m_face) {
            m_face->stopAllActions();
            m_face->runAction(CCScaleTo::create(0.1f, 1.f));
        }
        if (m_moved) {
            m_moved = false;
            savePosition();
            return;
        }

        Loader::get()->queueInMainThread([] {
            toggleAfterflowPanel();
        });
    }

    void ccTouchCancelled(CCTouch*, CCEvent*) override {
        m_dragging = false;
        m_moved = false;
        if (m_face) {
            m_face->stopAllActions();
            m_face->setScale(1.f);
        }
    }

protected:
    bool init(float size) {
        if (!CCLayer::init()) {
            return false;
        }
        auto winSize = CCDirector::get()->getWinSize();
        setContentSize(winSize);
        setAnchorPoint(CCPoint(0.f, 0.f));
        setPosition(CCPoint(0.f, 0.f));
        setTouchMode(kCCTouchesOneByOne);
        setTouchPriority(-1001);
        setTouchEnabled(true);

        m_size = size;
        m_home = CCPoint(winSize.width * 0.5f, winSize.height * 0.5f);
        m_face = makePauseButtonFace(size);
        if (m_face) {
            m_face->setPosition(m_home);
            addChild(m_face, 1);
        }
        return true;
    }

private:
    void setHomePosition(CCPoint const& position) {
        m_home = position;
        clampHome();
        if (m_face) {
            m_face->setPosition(m_home);
        }
    }

    void clampHome() {
        auto safeArea = pauseSafeArea();
        CCPoint low = windowToLocal(CCPoint(safeArea.getMinX(), safeArea.getMinY()));
        CCPoint high = windowToLocal(CCPoint(safeArea.getMaxX(), safeArea.getMaxY()));
        float const margin = m_size * 0.5f + 2.f;
        float minX = std::min(low.x, high.x) + margin;
        float maxX = std::max(low.x, high.x) - margin;
        float minY = std::min(low.y, high.y) + margin;
        float maxY = std::max(low.y, high.y) - margin;
        if (maxX <= minX) {
            minX = maxX = (low.x + high.x) * 0.5f;
        }
        if (maxY <= minY) {
            minY = maxY = (low.y + high.y) * 0.5f;
        }
        m_home = CCPoint(std::clamp(m_home.x, minX, maxX), std::clamp(m_home.y, minY, maxY));
    }

    void savePosition() {
        CCPoint world = localToWindow(m_home);
        auto safeArea = pauseSafeArea();
        double normalizedX = (world.x - safeArea.getMinX()) / std::max(1.f, safeArea.size.width);
        double normalizedY = (world.y - safeArea.getMinY()) / std::max(1.f, safeArea.size.height);
        Mod::get()->setSavedValue(PAUSE_BUTTON_X_KEY, std::clamp(normalizedX, 0.0, 1.0));
        Mod::get()->setSavedValue(PAUSE_BUTTON_Y_KEY, std::clamp(normalizedY, 0.0, 1.0));
    }

    CCPoint windowToLocal(CCPoint const& world) {
        auto* parent = getParent();
        return parent ? parent->convertToNodeSpace(world) : world;
    }

    CCPoint localToWindow(CCPoint const& local) {
        auto* parent = getParent();
        return parent ? parent->convertToWorldSpace(local) : local;
    }

    float m_size = 0.f;
    CCPoint m_home;
    CCPoint m_dragStart;
    CCPoint m_dragOffset;
    bool m_dragging = false;
    bool m_moved = false;
    CCNode* m_face = nullptr;
};

class $modify(BufPauseLayer, PauseLayer) {
    void onEnter() {
        PauseLayer::onEnter();
        // the same float serves the run and the pause menu, and the two are allowed to disagree
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->setPauseMenuActive(true);
        }
    }

    void onExit() {
        if (auto* overlay = activeAfterflowOverlay()) {
            overlay->setPauseMenuActive(false);
        }
        PauseLayer::onExit();
    }

    void customSetup() {
        PauseLayer::customSetup();
        if (!isMobileHost()) {
            return;
        }
        if (this->getChildByID("afterflow-pause-button"_spr)) {
            return;
        }

        // anchor next to the settings gear when it can be found; on layouts where it
        // cannot (some mobile pause menus), fall back to a fixed corner spot so the
        // button still exists instead of vanishing until the next pause recreation
        float size = 54.f;
        CCPoint fallback;
        bool haveAnchor = false;
        auto* settingsButton = findPauseSettingsButton(this);
        if (settingsButton && settingsButton->getParent()) {
            float scaleX = 1.f;
            float scaleY = 1.f;
            for (CCNode* node = settingsButton; node && node != this; node = node->getParent()) {
                scaleX *= node->getScaleX();
                scaleY *= node->getScaleY();
            }
            auto settingsContent = settingsButton->getContentSize();
            float width = settingsContent.width * scaleX;
            float height = settingsContent.height * scaleY;
            if (width > 1.f && height > 1.f) {
                // clamp for touch: an accumulated ancestor scale can otherwise
                // shrink the button to an untappable ~15px on scale-to-fit menus
                size = std::clamp(std::min(width, height) * 0.9f, 44.f, 64.f);
                CCPoint worldPosition = settingsButton->getParent()->convertToWorldSpace(settingsButton->getPosition());
                CCPoint localPosition = this->convertToNodeSpace(worldPosition);
                float const gap = 8.f;
                fallback = CCPoint(localPosition.x, localPosition.y - height * 0.5f - gap - size * 0.5f);
                if (fallback.y - size * 0.5f < 4.f) {
                    fallback = CCPoint(localPosition.x - width * 0.5f - gap - size * 0.5f, localPosition.y);
                }
                haveAnchor = true;
            }
        }
        if (!haveAnchor) {
            log::warn("afterflow: settings button not found in pause menu, placing the afterflow button at the fallback corner");
            auto safeArea = pauseSafeArea();
            CCPoint world(safeArea.getMaxX() - 64.f, safeArea.getMaxY() - 84.f);
            fallback = this->convertToNodeSpace(world);
        }

        // always build the button (setVisible follows the switch at the end) so the
        // setting can show and hide it live; gating creation here left the switch
        // inert until the pause menu happened to be recreated
        auto* button = AfterflowPauseButton::create(size);
        if (!button) {
            return;
        }
        button->setID("afterflow-pause-button"_spr);
        this->addChild(button, 100);
        button->settleAt(fallback);
        button->setVisible(showPauseFloatingButton() && !mobileShadowToggleEnabled());
        // matrices may not be settled during customSetup: re-anchor on the next
        // tick so the fallback spot lands where the gear actually is
        this->runAction(CCSequence::create(
            CCDelayTime::create(0.02f),
            CallFuncExt::create([this, button, size] {
                if (button->getParent() != this) {
                    return;
                }
                auto* gear = findPauseSettingsButton(this);
                if (!gear || !gear->getParent()) {
                    return;
                }
                CCPoint world = gear->getParent()->convertToWorldSpace(gear->getPosition());
                CCPoint local = this->convertToNodeSpace(world);
                float scaleX = 1.f;
                float scaleY = 1.f;
                for (CCNode* node = gear; node && node != this; node = node->getParent()) {
                    scaleX *= node->getScaleX();
                    scaleY *= node->getScaleY();
                }
                float const w = gear->getContentSize().width * scaleX;
                float const h = gear->getContentSize().height * scaleY;
                float const gap = 8.f;
                // the button node is a full-screen layer: its content size is
                // the screen, not the icon. use the real icon size or the spot
                // maths lands the button hundreds of pixels off-screen (the
                // split-second flash in the pause menu), and move only the
                // icon via settleAt: setPosition would shift the whole layer.
                // settleAt also keeps any position the player dragged to.
                CCPoint spot(local.x, local.y - h * 0.5f - gap - size * 0.5f);
                if (spot.y - size * 0.5f < 4.f) {
                    spot = CCPoint(local.x - w * 0.5f - gap - size * 0.5f, local.y);
                }
                button->settleAt(spot);
            }),
            nullptr
        ));
    }
};

class $modify(BufMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) {
            return false;
        }

        this->runAction(CCSequence::create(
            CCDelayTime::create(0.2f),
            CallFuncExt::create([] {

                log::info("afterflow: menu ready");
                checkForUpdates(true);
                if (!showUpdatePopup()) {
                    showKeybindIntro();
                }
            }),
            nullptr
        ));
        scheduleAfterflowOverlay(this);
        return true;
    }
};

class $modify(BufEditorLayer, LevelEditorLayer) {
    bool init(GJGameLevel* gameLevel, bool withoutUI) {
        bool isSuccess = LevelEditorLayer::init(gameLevel, withoutUI);
        // a failed init never opened an editor; claiming one here would keep every
        // keybind and the prediction itself disabled in the menus afterwards
        g_inEditor = isSuccess;
        dropGhosts();
        detachAfterflowOverlay();
        return isSuccess;
    }

    void onExit() {
        g_inEditor = false;
        dropGhosts();
        LevelEditorLayer::onExit();
    }

    void onStopPlaytest() {
        log::info("afterflow: editor onStopPlaytest, dropping ghosts");
        // the editor layer survives stop-playtest: release-only would leave zombie
        // ghost PlayerObjects in its child list for updateVisibility to walk
        dropGhosts();
        LevelEditorLayer::onStopPlaytest();
    }
};

class $modify(BufHardStreak, HardStreak) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("HardStreak::addPoint", MOD_HOOK_PRIORITY);
    }

    void addPoint(CCPoint touchPoint) {
        if (state.isSimulating) {
            return;
        }
        HardStreak::addPoint(touchPoint);
    }
};

class $modify(BufEffectGameObject, EffectGameObject) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("EffectGameObject::triggerObject", MOD_HOOK_PRIORITY);
    }

    void triggerObject(GJBaseGameLayer* gameLayer, int uniqueId, GameIntList const* remapKeyVector) {
        if (state.isSimulating) {
            return;
        }
        EffectGameObject::triggerObject(gameLayer, uniqueId, remapKeyVector);
    }
};

class $modify(BufGameObject, GameObject) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("GameObject::playShineEffect", MOD_HOOK_PRIORITY);
    }

    void playShineEffect() {
        if (state.isSimulating) {
            return;
        }
        GameObject::playShineEffect();
    }
};

class $modify(BufRingObject, RingObject) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("RingObject::spawnCircle", MOD_HOOK_PRIORITY);
    }

    void spawnCircle() {
        if (state.isSimulating) {
            return;
        }
        RingObject::spawnCircle();
    }
};

class $modify(BufPlayerObject, PlayerObject) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("PlayerObject::playSpiderDashEffect", MOD_HOOK_PRIORITY);

        (void)self.setHookPriority("PlayerObject::update", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::incrementJumps", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::ringJump", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::playDeathEffect", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::playerDestroyed", MOD_HOOK_PRIORITY);
        // ghost-suppression hooks must run before every other mod's handler:
        // Mega Hack's setupStreak hook dereferences not-yet-initialized state
        // when it runs on a ghost and crashed level entry (hook order at
        // default priority let it run first)
        (void)self.setHookPriority("PlayerObject::setupStreak", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::addAllParticles", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::updateSwingFire", MOD_HOOK_PRIORITY);
        // every other ghost-suppressed effect hook gets the same treatment:
        // a mod whose handler calls the original then touches state vanilla
        // created crashes the same way if our suppression swallowed it first
        (void)self.setHookPriority("PlayerObject::spawnCircle", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::spawnDualCircle", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::spawnPortalCircle", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::spawnScaleCircle", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::playBumpEffect", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::playSpawnEffect", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::createFadeOutDartStreak", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::fadeOutStreak2", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::playDynamicSpiderRun", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::animatePlatformerJump", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::runBallRotation", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::runBallRotation2", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::runNormalRotation", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::toggleGhostEffect", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::activateStreak", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("PlayerObject::playCompleteEffect", MOD_HOOK_PRIORITY);
    }

    // NOTE: no constructor here. $modify classes are never instantiated (vanilla
    // allocates the real PlayerObject), so a BufPlayerObject() body would be dead
    // code that never runs. The effect pointers a ghost is created with are its
    // own (fresh from PlayerObject::create, never aliased from the real player);
    // teardown nulls them via detachGhostParticleSiblings instead.

    void update(float deltaTime) {
        if (state.isSimulating) {
            PlayerObject::update(deltaTime);
            return;
        }
        auto* gameLayer = GameManager::get()->m_playLayer;
        if (gameLayer && state.ghostsLostOnExit == gameLayer && !gameLayer->m_isPaused && this == gameLayer->m_player1) {
            // back from the pause menu or the panel: without this every click plays raw until
            // the next attempt
            state.ghostsLostOnExit = nullptr;
            if (!state.ghostPlayer1 && !state.ghostsPendingCreate) {
                state.ghostOwner = gameLayer;
                state.ghostsPendingCreate = true;
                state.ghostsPendingAge = 0;
            }
        }
        // the ghosts are built here: the game has no PlayLayer::update to hook, and this is
        // still outside every init hook chain
        if (state.ghostsPendingCreate && gameLayer && state.ghostOwner == gameLayer && !gameLayer->m_isPaused
            && g_ghostCreateGuardDepth == 0 && this == gameLayer->m_player1) {
            // give the entry, respawn or resume a few ticks to settle first
            if (++state.ghostsPendingAge >= 4) {
                state.ghostsPendingCreate = false;
                state.ghostsPendingAge = 0;
                if (createGhostPair(gameLayer)) {
                    say("buffer ready | {} | {} cycles", stageText(), stageKey());
                }
            }
        }
        if (gameLayer && this == gameLayer->m_player1 && !gameLayer->m_isPaused) {
            ++currentTick;
            if (state.isEnabled) {
                deliverPending(gameLayer, this);
            }
            else if (state.hasAppliedInput != state.hasRealInput) {
                // pausing drops queued inputs, and switching to raw from the panel cannot resync
                // while paused: without this the game keeps the old button state after resuming
                sendButton(gameLayer, state.hasRealInput);
            }
        }

        bool isFirstPlayer = gameLayer && this == gameLayer->m_player1;
        if (isFirstPlayer) {

            state.tickStartPositionX = getPosition().x;
            state.isInRealUpdate = true;
        }
        PlayerObject::update(deltaTime);
        if (isFirstPlayer) {
            state.isInRealUpdate = false;
            float deltaX = getPosition().x - state.tickStartPositionX;
            if (std::abs(deltaX) > 0.01f) {
                state.tickDeltaX = deltaX;
            }
            if (deltaTime > 0.f && std::isfinite(deltaTime)) {
                // a hitch frame (death, tab-out, freeze) must not replace the tick
                // average outright: scaling all later searches by it corrupts them.
                // but a sustained different dt (update reached once per frame or at
                // a different TPS than the 240Hz default) must be adopted after a
                // streak, or the average sits at the default forever and every
                // queued delay lands scaled by the wrong factor (orb timing badly
                // off at any non-default tick rate)
                float average = state.tickLengthSeconds;
                if (average > 0.f && std::abs(deltaTime - average) < average * 0.3f) {
                    state.tickLengthSeconds = average * 0.9f + deltaTime * 0.1f;
                    state.tickOutlierStreak = 0;
                }
                else if (average <= 0.f || !std::isfinite(average)) {
                    state.tickLengthSeconds = deltaTime;
                    state.tickOutlierStreak = 0;
                }
                else if (++state.tickOutlierStreak >= 30) {
                    state.tickLengthSeconds = deltaTime;
                    state.tickOutlierStreak = 0;
                }
            }
        }
    }

    void incrementJumps() {
        if (state.isSimulating) {
            return;
        }
        PlayerObject::incrementJumps();
    }

    // practice checkpoints: ghost updates run the real PlayLayer's checkpoint logic
    // for hundreds of ticks per search. Placement and pending-checkpoint removal act
    // on the real level (and the pending pointer is copied from the real player), so
    // the ghost must never do either; the scalars are copied in copyState instead.
    void tryPlaceCheckpoint() {
        if (isGhost(this)) {
            return;
        }
        PlayerObject::tryPlaceCheckpoint();
    }

    // removePendingCheckpoint has no exported address in the iOS bindings, so it
    // cannot be hooked there (the static assert fails the iOS build); the copied
    // checkpoint scalars still keep the ghost's logic reading real state on iOS
#ifndef GEODE_IS_IOS
    void removePendingCheckpoint() {
        if (isGhost(this)) {
            return;
        }
        PlayerObject::removePendingCheckpoint();
    }
#endif
    // removePlacedCheckpoint has an inline definition in the bindings and cannot be
    // hooked; it only clears the ghost's own copied pending pointer, which is safe

    bool ghostEffect() {
        if (g_forceVanillaEffects) {
            return false;
        }
        // the teardown/construction windows have no slot to match against (the
        // slots are nulled before teardown, assigned after construction), so
        // suppress there too instead of spawning into a dying layer
        return isGhost(this) || g_ghostTeardownDepth > 0 || g_ghostUnderConstruction;
    }

    // vanilla spawn creators reachable from ghost update/toggles that were
    // not in the suppressed list: each left orphan effect nodes in the ghost
    // layer per simulation
    void addAllParticles() {
        if (!ghostEffect()) PlayerObject::addAllParticles();
    }

    // (playBurstEffect/spawnCircle2/placeStreakPoint/updateStreaks/
    // playingEndEffect are inline in the bindings and cannot be hooked;
    // their nodes are covered by the per-sim sweep and teardown nulling)
    void setupStreak() {
        // construction must run vanilla streak setup: other mods' PlayerObject::init
        // wrappers (QoLMod's LongerStreak) dereference the trail fields right after
        // the original init returns, and suppressing creation-time setup left them
        // null - the Android level-entry/respawn crash in 2.3.14 survived deferral
        // because creation still built trail-less ghosts. Trails on a hidden ghost
        // are harmless; simulation-time calls stay suppressed below.
        if (g_ghostUnderConstruction || !ghostEffect()) PlayerObject::setupStreak();
    }

    void updateSwingFire() {
        if (!ghostEffect()) PlayerObject::updateSwingFire();
    }

    void spawnCircle() {
        if (!ghostEffect()) PlayerObject::spawnCircle();
    }

    void spawnDualCircle() {
        if (!ghostEffect()) PlayerObject::spawnDualCircle();
    }

    void spawnPortalCircle(ccColor3B portalColor, float initialRadius) {
        if (!ghostEffect()) PlayerObject::spawnPortalCircle(portalColor, initialRadius);
    }

    void spawnScaleCircle() {
        if (!ghostEffect()) PlayerObject::spawnScaleCircle();
    }

    void playBumpEffect(int gameObjectType, GameObject* gameObject) {
        if (!ghostEffect()) PlayerObject::playBumpEffect(gameObjectType, gameObject);
    }

#ifndef GEODE_IS_IOS
    void playSpawnEffect() {
        if (!ghostEffect()) PlayerObject::playSpawnEffect();
    }

    void createFadeOutDartStreak() {
        if (!ghostEffect()) PlayerObject::createFadeOutDartStreak();
    }

    void fadeOutStreak2(float fadeDuration) {
        if (!ghostEffect()) PlayerObject::fadeOutStreak2(fadeDuration);
    }

    void playDynamicSpiderRun() {
        if (!ghostEffect()) PlayerObject::playDynamicSpiderRun();
    }

    void animatePlatformerJump(float jumpScale) {
        if (!ghostEffect()) PlayerObject::animatePlatformerJump(jumpScale);
    }

    void runBallRotation(float speedValue) {
        if (!ghostEffect()) PlayerObject::runBallRotation(speedValue);
    }

    void runBallRotation2() {
        if (!ghostEffect()) PlayerObject::runBallRotation2();
    }

    void runNormalRotation(bool isNotNormalMode, float speedValue) {
        if (!ghostEffect()) PlayerObject::runNormalRotation(isNotNormalMode, speedValue);
    }
#endif

    void toggleGhostEffect(GhostType ghostType) {
        if (!ghostEffect()) PlayerObject::toggleGhostEffect(ghostType);
    }

    void activateStreak() {
        if (!ghostEffect()) PlayerObject::activateStreak();
    }

    void playSpiderDashEffect(CCPoint fromPoint, CCPoint toPoint) {
        if (state.isSimulating) {
            return;
        }
        PlayerObject::playSpiderDashEffect(fromPoint, toPoint);
    }

    void playDeathEffect() {
        if (state.isSimulating || isGhost(this)) {
            return;
        }
        PlayerObject::playDeathEffect();
    }

    void playerDestroyed(bool suppressEffects) {
        if (state.isSimulating || isGhost(this)) {
            if (state.isSimulating) {
                state.hasGhostDied = true;
            }
            return;
        }
        PlayerObject::playerDestroyed(suppressEffects);
    }

#ifndef GEODE_IS_IOS
    // the 2.2091 ios bindings have no address for this, so it cannot be hooked there
    void playCompleteEffect(bool suppressEffects, bool isInstant) {
        if (!ghostEffect()) PlayerObject::playCompleteEffect(suppressEffects, isInstant);
    }
#endif

    void ringJump(RingObject* ringObject, bool skipCollisionCheck) {
        if (state.isSimulating) {
            if (!state.smartEnabled || !isGhost(this)) {
                return;
            }
            // The game already refuses to fire an orb twice through the player's own used-ring set, and it
            // deliberately clears that set on a press so the click-orb boost can happen. The mod used to
            // block the second jump itself, which threw that boost away, so the base call is always made and
            // the real bookkeeping decides the outcome.
            if (state.inOrbBoost) {
                if (!state.orbBoostAllowed || state.boostedOrbs.contains(ringObject)) {
                    // The boost may only happen for the press that the mod sends to the real
                    // game, and only once per orb: a retap inside the simulation must not
                    // fire an orb again.
                    return;
                }
                state.boostedOrbs.insert(ringObject);
            }
            snapshotObject(ringObject);

            double verticalVelocity = m_yVelocity;
            bool isUpsideDown = m_isUpsideDown;
            bool isDashing = m_isDashing;
            PlayerObject::ringJump(ringObject, skipCollisionCheck);
            if (m_yVelocity != verticalVelocity || m_isUpsideDown != isUpsideDown || m_isDashing != isDashing) {
                state.usedOrbs.insert(ringObject);
                if (state.orbUseTick < 0) {
                    state.orbUseTick = state.simulationTick;
                }

                bool const isFirstPlayer = this == state.ghostPlayer1;
                bool const isHeld = isFirstPlayer ? state.isHeld1 : state.isHeld2;
                if (isHeld && state.simulationTick >= state.inputTickIndex && !state.pressOrbRingObject) {
                    state.pressOrbRingObject = ringObject;
                    state.pressOrbTick = state.simulationTick;
                }
                notePressFiredOrb(ringObject, isHeld);
            }
            return;
        }
        PlayerObject::ringJump(ringObject, skipCollisionCheck);
    }

    void startDashing(DashRingObject* dashRing) {
        if (state.isSimulating && isGhost(this)) {
            snapshotObject(dashRing);
            if (state.inOrbBoost) {
                if (!state.orbBoostAllowed || state.boostedOrbs.contains(dashRing)) {
                    // the dash orb may only be boosted by the press the real game sees
                    return;
                }
                state.boostedOrbs.insert(dashRing);
            }
            state.usedOrbs.insert(dashRing);
            if (state.orbUseTick < 0) {
                state.orbUseTick = state.simulationTick;
            }
            bool const isFirstPlayer = this == state.ghostPlayer1;
            bool const isHeld = isFirstPlayer ? state.isHeld1 : state.isHeld2;
            if (isHeld && state.simulationTick >= state.inputTickIndex && !state.pressOrbRingObject) {
                state.pressOrbRingObject = dashRing;
                state.pressOrbTick = state.simulationTick;
            }
            notePressFiredOrb(dashRing, isHeld);
        }
        PlayerObject::startDashing(dashRing);
    }
};

class $modify(BufBaseGameLayer, GJBaseGameLayer) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("GJBaseGameLayer::canBeActivatedByPlayer", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("GJBaseGameLayer::handleButton", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("GJBaseGameLayer::collisionCheckObjects", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("GJBaseGameLayer::playerTouchedRing", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("GJBaseGameLayer::flipGravity", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("GJBaseGameLayer::gameEventTriggered", MOD_HOOK_PRIORITY);
        (void)self.setHookPriority("GJBaseGameLayer::playerWillSwitchMode", MOD_HOOK_PRIORITY);
    }

    bool canBeActivatedByPlayer(PlayerObject* playerObject, EffectGameObject* effectObject) {
        if (state.isSimulating) {
            if (!state.smartEnabled || !isGhost(playerObject) || !effectObject) {
                return false;
            }

            if (typeinfo_cast<RingObject*>(effectObject)) {
                if (state.usedOrbs.contains(effectObject)) {
                    return false;
                }
                snapshotObject(effectObject);
                return true;
            }
            if (state.simulationUsedObjects.contains(effectObject)) {
                return false;
            }
            snapshotObject(effectObject);
            return true;
        }
        return GJBaseGameLayer::canBeActivatedByPlayer(playerObject, effectObject);
    }

    void collisionCheckObjects(PlayerObject* playerObject, GameObjectList* gameObjects, int gameObjectCount, float deltaTime) {
        if (!state.isSimulating) {
            GJBaseGameLayer::collisionCheckObjects(playerObject, gameObjects, gameObjectCount, deltaTime);
            return;
        }
        // not static: vanilla activation below can re-enter this hook (dual player,
        // teleport, another mod), and a shared buffer would corrupt the outer pass
        GameObjectList relevantObjects;
        if (gameObjectCount > 0) {
            relevantObjects.reserve(static_cast<size_t>(gameObjectCount));
        }

        uint64_t keptTypesMask = state.smartEnabled ? (COLLIDING_OBJECT_TYPES | INTERACTABLE_OBJECT_TYPES) : COLLIDING_OBJECT_TYPES;
        bool hasRectangle = false;
        CCRect ghostRectangle;
        bool hasGhostSnapshotRect = false;
        CCRect ghostSnapshotRect;
        auto& objectList = *gameObjects;
        for (int index = 0; index < gameObjectCount; ++index) {
            auto* gameObject = objectList[index];
            if (!gameObject) {
                continue;
            }
            auto objectType = static_cast<unsigned>(gameObject->m_objectType);
            uint64_t typeBitMask = objectType < 64 ? (1ull << objectType) : 0;
            if (keptTypesMask & typeBitMask) {

                if (!state.simulationDisabledObjects.empty() && state.simulationDisabledObjects.contains(gameObject)) {
                    continue;
                }
                if (state.hasRealRectangle && (typeBitMask & HAZARD_OBJECT_TYPES) && state.simulationTick <= 1) {
                    auto const& rectangle = gameObject->getObjectRect();
                    if (rectangle.intersectsRect(state.realRectanglePlayer1) || rectangle.intersectsRect(state.realRectanglePlayer2)) {
                        continue;
                    }
                }
                relevantObjects.push_back(gameObject);
                // Snapshot the interactables that have no activation hook to snapshot
                // them in (plain pads, collision triggers), taken before the base call
                // flips their activation. Gated by type mask only: a typeinfo_cast per
                // object per tick per candidate sim measurably hitch every click.
                // EffectGameObjects are excluded on purpose: snapshotObject() feeds
                // the already-used gate in canBeActivatedByPlayer, and pre-inserting
                // a gravity portal there would make it return false before the ghost
                // ever touches it.
                if (((typeBitMask & SNAPSHOT_OBJECT_TYPES) != 0
                    || gameObject->m_objectType == GameObjectType::CollisionObject)
                    && playerObject) {
                    if (!hasGhostSnapshotRect) {
                        ghostSnapshotRect = playerObject->getObjectRect();
                        ghostSnapshotRect.origin.x -= 30.f;
                        ghostSnapshotRect.origin.y -= 30.f;
                        ghostSnapshotRect.size.width += 60.f;
                        ghostSnapshotRect.size.height += 60.f;
                        hasGhostSnapshotRect = true;
                    }
                    if (ghostSnapshotRect.intersectsRect(gameObject->getObjectRect())) {
                        snapshotObject(gameObject);
                    }
                }
                continue;
            }
            if (!state.smartEnabled) {
                continue;
            }
            bool isStopPortal = (MODE_PORTAL_OBJECT_TYPES & typeBitMask) != 0;
            bool isSizePortal = (SIZE_PORTAL_OBJECT_TYPES & typeBitMask) != 0;
            float speedValue = (isStopPortal || isSizePortal) ? 0.f : speedPortalValue(gameObject->m_objectID);
            if (!isStopPortal && !isSizePortal && speedValue <= 0.f) {
                continue;
            }
            if (!hasRectangle) {
                ghostRectangle = playerObject->getObjectRect();
                hasRectangle = true;
            }
            if (ghostRectangle.intersectsRect(gameObject->getObjectRect())) {
                if (isStopPortal) {
                    state.hasGhostHitPortal = true;
                }
                else if (isSizePortal) {
                    bool isMini = gameObject->m_objectType == GameObjectType::MiniSizePortal;
                    if ((playerObject->m_vehicleSize < 1.f) != isMini) {
                        playerObject->togglePlayerScale(isMini, true);
                    }
                }
                else {
                    playerObject->m_playerSpeed = speedValue;
                }
            }
        }
        GJBaseGameLayer::collisionCheckObjects(playerObject, &relevantObjects, static_cast<int>(relevantObjects.size()), deltaTime);
    }

    void handleButton(bool isDown, int buttonId, bool isFirstPlayer) {
        if (!state.isSimulating && buttonId == 1 && !state.isInjecting) {
            auto* player1 = this->m_player1;
            recordRealInput(isDown, player1);
            bool isHeld = intercept(this, isDown, isFirstPlayer);
            sweepGhostLayer();
            if (isHeld) {
                return;
            }
        }
        GJBaseGameLayer::handleButton(isDown, buttonId, isFirstPlayer);
    }

    void playerTouchedRing(PlayerObject* playerObject, RingObject* ringObject) {
        if (state.isSimulating) {
            if (!state.smartEnabled || !isGhost(playerObject)) {
                return;
            }
            snapshotObject(ringObject);
            state.hasTouchedOrb = true;
            if (state.firstOrbTouchTick < 0) {
                state.firstOrbTouchTick = state.simulationTick;
                state.firstOrbRingObject = ringObject;
                state.firstOrbPlayerObject = playerObject;
                state.orbTouchDistanceSquared = orbDistanceSq(playerObject, ringObject);
                state.orbCloseSampleTick = state.simulationTick;
                state.orbCloseDistanceSquared = state.orbTouchDistanceSquared;
            }

            // Record every orb that is reached while the simulated button is genuinely held, including gravity
            // orbs whose effect is not implemented through PlayerObject::ringJump.
            bool const isFirstPlayer = playerObject == state.ghostPlayer1;
            bool const isHeld = isFirstPlayer ? state.isHeld1 : state.isHeld2;
            if (isHeld && state.simulationTick >= state.inputTickIndex && !state.pressOrbRingObject) {
                state.pressOrbRingObject = ringObject;
                state.pressOrbTick = state.simulationTick;
            }

            if (state.isProbing) {
                bool isKnown = false;
                for (auto const& existingProbe : state.probeOrbCandidates) {
                    if (existingProbe.ringObject == ringObject) {
                        isKnown = true;
                        break;
                    }
                }
                if (!isKnown) {
                    float touchDistanceSquared = orbDistanceSq(playerObject, ringObject);
                    ProbeOrb newProbe;
                    newProbe.ringObject = ringObject;
                    newProbe.playerObject = playerObject;
                    newProbe.touchDistanceSquared = touchDistanceSquared;
                    newProbe.closeDistanceSquared = touchDistanceSquared;
                    newProbe.touchSampleTick = state.simulationTick;
                    newProbe.closeSampleTick = state.simulationTick;
                    state.probeOrbCandidates.push_back(newProbe);
                }
            }
        }
        // The base call is what makes an orb fire for the ghost, exactly like it does for the real player.
        // No click is injected here: a press only happens where the simulated input schedule says so, and
        // the click-orb boost comes from the game's own pushButton handling of the touching rings.
        GJBaseGameLayer::playerTouchedRing(playerObject, ringObject);
    }

    void flipGravity(PlayerObject* playerObject, bool shouldFlip, bool suppressEffects) {
        if (state.isSimulating) {
            if (state.smartEnabled && isGhost(playerObject)) {
                playerObject->flipGravity(shouldFlip, true);
            }
            return;
        }
        GJBaseGameLayer::flipGravity(playerObject, shouldFlip, suppressEffects);
    }

    void gameEventTriggered(GJGameEvent gameEvent, int materialId, int playerId) {
        if (state.isSimulating) {
            return;
        }
        GJBaseGameLayer::gameEventTriggered(gameEvent, materialId, playerId);
    }

    void toggleGroupTriggered(int groupId, bool shouldActivate, GameIntList const& remapKeyVector, int triggerId, int controlId) {
        if (state.isSimulating) {

            if (!shouldActivate) {
                if (auto* gameObjects = this->getGroup(groupId)) {
                    for (auto* gameObject : CCArrayExt<GameObject*>(gameObjects)) {
                        state.simulationDisabledObjects.insert(gameObject);
                    }
                }
            }
            return;
        }
        GJBaseGameLayer::toggleGroupTriggered(groupId, shouldActivate, remapKeyVector, triggerId, controlId);
    }

    void spawnGroup(int groupId, bool isOrdered, double delaySeconds, GameIntList const& remapKeyVector, int triggerId, int controlId) {
        if (state.isSimulating) {
            return;
        }
        GJBaseGameLayer::spawnGroup(groupId, isOrdered, delaySeconds, remapKeyVector, triggerId, controlId);
    }

    void toggleGroup(int groupId, bool shouldActivate) {
        if (state.isSimulating) {
            return;
        }
        GJBaseGameLayer::toggleGroup(groupId, shouldActivate);
    }

    void pickupItem(EffectGameObject* effectObject) {
        if (state.isSimulating) {
            return;
        }
        GJBaseGameLayer::pickupItem(effectObject);
    }

    void updateCounters(int counterItemId, int counterValue) {
        if (state.isSimulating) {
            return;
        }
        GJBaseGameLayer::updateCounters(counterItemId, counterValue);
    }

    void activateItemEditTrigger(ItemTriggerGameObject* itemTrigger) {
        if (state.isSimulating) {
            return;
        }
        GJBaseGameLayer::activateItemEditTrigger(itemTrigger);
    }

    void activateItemCompareTrigger(ItemTriggerGameObject* itemTrigger, GameIntList const& remapKeyVector) {
        if (state.isSimulating) {
            return;
        }
        GJBaseGameLayer::activateItemCompareTrigger(itemTrigger, remapKeyVector);
    }

    void playerWillSwitchMode(PlayerObject* playerObject, GameObject* gameObject) {
        if (state.isSimulating) {
            state.hasGhostHitPortal = true;
            return;
        }
        GJBaseGameLayer::playerWillSwitchMode(playerObject, gameObject);
    }
};
