#include "runtime/load-error.h"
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
    assert(LoadError::checkLibrary(file, 5));
    std::uint32_t data[30]{5, 1, 16, 244};
    auto save = [&] {
        std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char *>(data), sizeof(data));
    };
    data[23] = 6;
    save();
    assert(!LoadError::checkLibrary(file, 5));
    assert(!fs::exists(log));
    data[23] = 7;
    save();
    assert(LoadError::checkLibrary(file, 5));
    data[3] = 240;
    save();
    auto why = LoadError::checkLibrary(file, 5);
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
