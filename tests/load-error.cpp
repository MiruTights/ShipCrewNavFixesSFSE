#include "runtime/load-error.h"
#include "runtime/startup-config.h"
#include <vector>
#include <ranges>
#include <cassert>
#include <fstream>

/** @brief Exercise preflight and reporting in a fresh private test directory. */
int main()
{
    namespace fs = std::filesystem;
    auto dir = fs::temp_directory_path() / ("ShipCrewNav-test-" + std::to_string(GetCurrentProcessId()) + "-" +
                                            std::to_string(GetTickCount64()));
    assert(fs::create_directory(dir));
    auto file = dir / "test.bin";
    auto log = dir / "Mosher_ShipCrewNavFixes-load-error.log";
    using namespace CrewRuntime;
    auto ini = dir / "test.ini";
    assert(ReadMode(ini) == Mode::Static);
    auto mode = [&](const char *text) {
        std::ofstream(ini) << "[Compatibility]\nCrossVersionMode=" << text << "\n";
        return ReadMode(ini);
    };
    assert(mode("0") == Mode::Static && mode("1") == Mode::Dynamic);
    assert(!mode("2") && !mode("1suffix") && !mode("-1") && !mode(""));
    fs::remove(ini);
    AL::Offsets entries{};
    unsigned failed{};
    auto check = [&]() { return ReadLibrary(file, CrewVersion::game, entries, failed); };
    assert(check());
    std::vector<std::uint32_t> data(25 + std::ranges::max(AL::ids));
    data[0] = 5;
    data[1] = 1;
    data[2] = 16;
    data[3] = 244;
    data[21] = 8;
    data[23] = unsigned(data.size() - 24);
    for (auto id : AL::ids)
        data[24 + id] = 0x100;
    auto save = [&]() {
        std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char *>(data.data()), data.size() * 4);
    };
    save();
    assert(!check() && entries.front() == 0x100);
    assert(!fs::exists(log));
    data[24 + AL::ids.front()] = 0;
    save();
    assert(check() && failed == AL::ids.front());
    ++data[23];
    save();
    assert(check());
    --data[23];
    data[0] = 2;
    save();
    assert(check());
    data[0] = 5;
    data[3] = 240;
    save();
    auto why = check();
    assert(why && LoadError::write(dir, why));
    std::ifstream in(log);
    std::string text((std::istreambuf_iterator<char>(in)), {});
    assert(text.contains("wrong game version") && text.contains(CrewVersion::release));
    in.close();
    auto warning = dir / "Mosher_ShipCrewNavFixes-load-warning.log";
    assert(!fs::exists(warning));
    assert(LoadError::write(dir, "Wander unavailable", true));
    std::ifstream partial(warning);
    std::string body((std::istreambuf_iterator<char>(partial)), {});
    assert(body.contains("loaded with warnings") && body.contains("Wander unavailable"));
    partial.close();
    assert(fs::exists(log));
    fs::remove(warning);
    fs::remove(file);
    fs::remove(log);
    fs::remove(dir);
    puts("PASS library header, silent preflight and failure report");
}
