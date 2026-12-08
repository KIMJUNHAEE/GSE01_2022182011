#include "stdafx.h"
#include "GameWorld.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

// 네메아 save file: story, stat purchases and wave records as plain "key value" lines.
// Saved only at safe points, never during the boss fight or a relay wave, so quitting mid-attempt
// resumes from the state before it and nothing earned in the attempt is committed.
namespace
{
    const char* const SaveFolder = "Saves";
    const char* const SavePath = "Saves/nemea_progress.txt";
    const char* const SaveHeader = "STAR_DRIFTER_NEMEA";
    constexpr int SaveVersion = 1;

    std::string Hex(const std::wstring& text)
    {
        static const char digits[] = "0123456789abcdef";
        std::string result;
        for (wchar_t c : text)
        {
            const unsigned value = unsigned(c) & 0xffff;
            for (int shift = 12; shift >= 0; shift -= 4)
            {
                result.push_back(digits[(value >> shift) & 15]);
            }
        }
        return result;
    }

    std::wstring FromHex(const std::string& hex)
    {
        std::wstring text;
        for (size_t i = 0; i + 4 <= hex.size(); i += 4)
        {
            text.push_back(wchar_t(std::stoul(hex.substr(i, 4), nullptr, 16)));
        }
        return text;
    }
} // namespace

bool GameWorld::SaveProgress() const
{
    const auto& n = nemea;
    if (planetIndex != 1 || n.stage == NemeaStage::BossFight || n.wave.active)
    {
        return false;
    }
    std::error_code error;
    std::filesystem::create_directories(SaveFolder, error);
    const std::string temporary = std::string(SavePath) + ".tmp";
    {
        std::ofstream out(temporary, std::ios::trunc);
        if (!out)
        {
            return false;
        }
        out << SaveHeader << ' ' << SaveVersion << '\n';
        out << "seed " << mapSeed << '\n';
        out << "level " << stats.level << '\n';
        out << "experience " << stats.experience << '\n';
        out << "weaponTier " << stats.weaponTier << '\n';
        out << "health " << int(std::round(stats.health)) << '\n';
        out << "scrap " << stats.scrap << '\n';
        out << "supplies " << stats.supplies << '\n';
        for (int i = 0; i < 3; ++i)
        {
            out << "perk" << i << ' ' << int(stats.perks[i]) << '\n';
            out << "upgrade" << i << ' ' << stats.upgrades[i] << '\n';
        }
        out << "stage " << int(n.stage) << '\n';
        out << "pico " << int(n.pico) << '\n';
        out << "metArin " << int(n.metArin) << '\n';
        out << "picoPowered " << int(n.picoPowered) << '\n';
        out << "executionDelivered " << int(n.executionDelivered) << '\n';
        out << "executionByPlayer " << int(n.executionByPlayer) << '\n';
        out << "originalHeld " << int(n.originalHeld) << '\n';
        out << "originalDelivered " << int(n.originalDelivered) << '\n';
        out << "shopOpen " << int(n.shopOpen) << '\n';
        out << "comparisonSeen " << int(n.comparisonSeen) << '\n';
        out << "bossDefeated " << int(n.bossDefeated) << '\n';
        out << "storyCompleted " << int(n.storyCompleted) << '\n';
        out << "bossRewarded " << int(n.bossRewarded) << '\n';
        out << "returnTalked " << int(n.returnTalked) << '\n';
        out << "endingSeen " << int(n.endingSeen) << '\n';
        out << "waveBriefed " << int(n.waveBriefed) << '\n';
        out << "waveRound " << n.wave.round << '\n';
        out << "waveCleared " << n.wave.cleared << '\n';
        int visited = 0;
        for (int zone = 0; zone < NemeaRules::ZoneCount; ++zone)
        {
            visited |= visitedVillages[zone] ? 1 << zone : 0;
        }
        out << "visited " << visited << '\n';
        for (const auto& line : n.history)
        {
            out << "history " << Hex(line) << '\n';
        }
        if (!out)
        {
            return false;
        }
    }
    std::filesystem::rename(temporary, SavePath, error);
    return !error;
}

bool GameWorld::HasSaveFile()
{
    std::error_code error;
    return std::filesystem::exists(SavePath, error);
}

bool GameWorld::LoadProgress(GameWorld& target)
{
    std::ifstream in(SavePath);
    std::string header;
    int version = 0;
    if (!in || !(in >> header >> version) || header != SaveHeader || version != SaveVersion)
    {
        return false;
    }
    std::map<std::string, long long> values;
    std::vector<std::wstring> history;
    std::string line;
    std::getline(in, line);
    while (std::getline(in, line))
    {
        std::istringstream row(line);
        std::string key;
        row >> key;
        if (key == "history")
        {
            std::string hex;
            row >> hex;
            history.push_back(FromHex(hex));
            continue;
        }
        long long value = 0;
        if (row >> value)
        {
            values[key] = value;
        }
    }
    if (!values.count("seed"))
    {
        return false;
    }
    auto get = [&](const char* key, long long low, long long high)
    {
        auto found = values.find(key);
        const long long value = found == values.end() ? low : found->second;
        return (int)std::clamp(value, low, high);
    };
    auto flag = [&](const char* key)
    {
        return get(key, 0, 1) != 0;
    };
    const uint32_t seed = (uint32_t)(std::max)(1ll, values["seed"]);
    GameWorld world(seed, 1);
    auto& s = world.stats;
    s.level = get("level", 1, PlayerStats::MaxLevel);
    s.experience = get("experience", 0, 1 << 30);
    s.weaponTier = get("weaponTier", 0, PlayerStats::MaxWeaponTier);
    s.scrap = get("scrap", 0, 1 << 30);
    s.supplies = get("supplies", 0, 3);
    for (int i = 0; i < 3; ++i)
    {
        const std::string perk = "perk" + std::to_string(i);
        const std::string upgrade = "upgrade" + std::to_string(i);
        s.perks[i] = get(perk.c_str(), 0, 1) != 0;
        s.upgrades[i] = get(upgrade.c_str(), 0, NemeaRules::ShopMaxLevel[i]);
    }
    s.health = (float)get("health", 1, 1 << 20);
    s.health = (std::min)(s.health, s.MaxHealth());
    auto& n = world.nemea;
    n.stage = NemeaStage(get("stage", 0, int(NemeaStage::Complete)));
    if (n.stage == NemeaStage::BossFight)
    {
        n.stage = NemeaStage::BossReady;
    }
    n.pico = PicoState(get("pico", 0, int(PicoState::Delivered)));
    n.metArin = flag("metArin");
    n.picoPowered = flag("picoPowered");
    n.executionDelivered = flag("executionDelivered");
    n.executionByPlayer = flag("executionByPlayer");
    n.originalHeld = flag("originalHeld");
    n.originalDelivered = flag("originalDelivered");
    n.shopOpen = flag("shopOpen");
    n.comparisonSeen = flag("comparisonSeen");
    n.bossDefeated = flag("bossDefeated");
    n.storyCompleted = flag("storyCompleted");
    n.bossRewarded = flag("bossRewarded");
    n.returnTalked = flag("returnTalked");
    n.endingSeen = flag("endingSeen");
    n.waveBriefed = flag("waveBriefed");
    n.wave.round = get("waveRound", 0, 1 << 20);
    n.wave.cleared = get("waveCleared", 0, 1 << 20);
    const int visited = get("visited", 1, (1 << NemeaRules::ZoneCount) - 1);
    for (int zone = 0; zone < NemeaRules::ZoneCount; ++zone)
    {
        world.visitedVillages[zone] = (visited >> zone) & 1;
    }
    if (n.storyCompleted)
    {
        n.stage = NemeaStage::Complete;
        n.bossDefeated = true;
    }
    if (!history.empty())
    {
        n.history = history;
    }
    world.PlaceNemeaActors();
    world.BuildFlow();
    world.loadedFromSave = true;
    world.runStarted = true;
    world.view = View::Explore;
    world.trail.clear();
    world.trail.push_back(world.CaptainPosition());
    world.trail.push_back(world.PlayerPosition());
    world.Notify(L"저장된 네메아 진행을 불러왔습니다.");
    world.monitoring.Record(world.time, "nemea_save_loaded", L"네메아 저장 파일 불러오기", 0);
    target = world;
    return true;
}
