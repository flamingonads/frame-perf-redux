// Flat game detection against a made-up /proc and Steam folder. "--live" prints what the real system shows.
#include "flat_game.h"

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("FAIL line %d: %s\n", __LINE__, #x); \
            ++failures; \
        } \
    } while (0)

static void put(const fs::path& path, const std::string& content) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << content;
}

static std::string args(std::initializer_list<const char*> list) {
    std::string out;
    for (const char* a : list) out += std::string(a) + '\0';
    return out;
}

/** A process that started `age` seconds before an uptime of 1000 s */
static void process(const fs::path& proc, int pid, const std::string& cmdline, double age) {
    const long ticks = static_cast<long>((1000.0 - age) * static_cast<double>(sysconf(_SC_CLK_TCK)));
    put(proc / std::to_string(pid) / "cmdline", cmdline);
    put(proc / std::to_string(pid) / "stat",
        std::to_string(pid) + " (a b) S 1 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 0 1 0 " + std::to_string(ticks) + " 0 0\n");
}

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--live") == 0) {
        FlatGameFinder live;
        FlatGame game;
        if (live.find(0.0, game)) std::printf("%s, %.0f s\n", game.name.c_str(), game.seconds);
        else std::printf("no flat game\n");
        return 0;
    }
    char pattern[] = "/tmp/flat-game-XXXXXX";
    const fs::path root = mkdtemp(pattern);
    const fs::path proc = root / "proc", steam = root / "steam", card = root / "card";
    put(proc / "uptime", "1000.00 900.00\n");
    put(steam / "steamapps/libraryfolders.vdf", "\"libraryfolders\" { \"1\" { \"path\"\t\t\"" + card.string() + "\" } }");
    put(steam / "steamapps/appmanifest_683320.acf", "\"AppState\"\n{\n\t\"appid\"\t\t\"683320\"\n\t\"name\"\t\t\"GRIS\"\n}\n");
    put(card / "steamapps/appmanifest_42.acf", "\"AppState\" { \"name\" \"Card Game\" }");
    put(steam / "steamapps/appmanifest_250820.acf", "\"AppState\" { \"name\" \"SteamVR\" }");

    FlatGameFinder finder(proc.string(), steam.string());
    FlatGame game;
    process(proc, 10, args({"/x/steam-launch-wrapper", "--", "/x/reaper", "SteamLaunch", "AppId=683320"}), 500);
    process(proc, 11, args({"/x/reaper", "SteamLaunch", "AppId=250820", "--", "vr"}), 900);
    process(proc, 12, args({"/x/reaper", "SteamLaunch", "AppId=999", "--", "shortcut"}), 5);
    CHECK(!finder.find(0.0, game));  // the wrapper, SteamVR and a game with no manifest are not games

    process(proc, 20, args({"/x/reaper", "SteamLaunch", "AppId=683320", "--", "GRIS.exe"}), 120);
    CHECK(!finder.find(1.0, game));  // not rescanned yet
    CHECK(finder.find(4.0, game));
    CHECK(game.name == "GRIS");
    CHECK(game.seconds > 119.5 && game.seconds < 120.5);

    fs::remove_all(proc / "20");  // quit: dropped at once, the next one is picked up
    process(proc, 30, args({"/x/reaper", "SteamLaunch", "AppId=42", "--", "card"}), 30);
    CHECK(finder.find(5.0, game));
    CHECK(game.name == "Card Game");

    fs::remove_all(root);
    std::printf(failures == 0 ? "ok\n" : "%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
