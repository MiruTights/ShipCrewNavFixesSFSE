#include "runtime/runtime-provider.h"
#include "runtime/inspection.h"
#include "runtime/compatibility-report.h"
#include <chrono>
// Standalone shadow test. Map the customer's own game as non-executable data.
// Neither SFSE nor any entry point from the mapped file is invoked.
#include "runtime/addresses.h"
#include <Windows.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>
#include <filesystem>

namespace
{
struct Descriptor
{
    const char *name;
    AL::Location site;
    const char *group;
};
constexpr Descriptor catalog[] = {
#define SITE(name, parent, target, before, window, edges, group) {#name, AL::Sites::name, #group},
#include "runtime/site-catalog.inc"
#undef SITE
};

/** @brief Exercise relocation and ambiguity without modifying the mapped executable.
 * @param original Read-only image.
 * @param size Number of mapped bytes.
 */
void negativeTests(const uint8_t *original, size_t size)
{
    using namespace AL;
    Registry found{};
    assert(!resolve(original, 32, found));
    auto image = std::vector<uint8_t>(size);
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(
        original + reinterpret_cast<const IMAGE_DOS_HEADER *>(original)->e_lfanew);
    std::memcpy(image.data(), original, nt->OptionalHeader.SizeOfHeaders);
    auto section = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i)
    {
        auto &s = section[i];
        if (s.Characteristics & IMAGE_SCN_MEM_EXECUTE || !std::memcmp(s.Name, ".pdata", 6))
            std::memcpy(image.data() + s.VirtualAddress, original + s.VirtualAddress, s.Misc.VirtualSize);
    }
    const auto index = static_cast<size_t>(Key::SmoothRun);
    const auto call = registry[index].rva;
    assert(call && image[call] == 0xe8 && verified(call, image.data() + call, 5));
    image[call + 1] ^= 1;
    assert(!verified(call, image.data() + call, 5));
    assert(resolve(image.data(), size, found) && !found[index].rva);
    image[call + 1] ^= 1;
    auto ref = registry[static_cast<unsigned>(Key::TriangleAllocator)].rva;
    image[ref + 3] ^= 1;
    assert(resolve(image.data(), size, found) && !found[static_cast<unsigned>(Key::TriangleAllocator)].rva);
    image[ref + 3] ^= 1;
    auto reg = registry[static_cast<unsigned>(Key::RadiusCorner)].rva;
    image[reg + 3] ^= 8;
    assert(resolve(image.data(), size, found) && !found[static_cast<unsigned>(Key::RadiusCorner)].rva);
    image[reg + 3] ^= 8;
    auto edge = registry[static_cast<unsigned>(Key::RequestWidth)].rva;
    std::fill_n(image.data() + edge + 12, 4, 0x7f);
    assert(resolve(image.data(), size, found) && !found[static_cast<unsigned>(Key::RequestWidth)].rva);
    std::memcpy(image.data() + edge + 12, original + edge + 12, 4);

    // Two copies at a new parent, each with a relocated E8. The old position must have no priority.
    auto dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    auto entries = reinterpret_cast<RUNTIME_FUNCTION *>(image.data() + dir.VirtualAddress);
    auto first = std::find_if(entries, entries + dir.Size / sizeof(*entries),
                              [](auto &e) { return e.BeginAddress == at<133728>; });
    assert(first != entries + dir.Size / sizeof(*entries));
    auto parent = first->BeginAddress;
    auto end = first->EndAddress;
    first->EndAddress = parent;
    assert(resolve(image.data(), size, found) && !found[index].rva);
    first->EndAddress = end;
    std::fill(image.begin() + parent, image.begin() + end, 0x90);
    assert(resolve(image.data(), size, found) && !found[index].rva);
    // Select an instruction-aligned window from the baseline fixture.
    auto copy = [&](size_t atSite) {
        constexpr size_t prefix = 11, suffix = 10;
        std::memcpy(image.data() + atSite - prefix, original + call - prefix, prefix + 5 + suffix);
        auto rel = static_cast<int32_t>(static_cast<int64_t>(AL::at<134290>) - atSite - 5);
        std::memcpy(image.data() + atSite + 1, &rel, 4);
    };
    // Shift the parent entry independently from the call. Only the updated table can find it.
    first->BeginAddress = parent + 32;
    offsets[at<133728>.slot] = parent + 32;
    copy(parent + 128);
    assert(resolve(image.data(), size, found) && found[index].rva == parent + 128);
    offsets[at<133728>.slot] = parent;
    assert(resolve(image.data(), size, found) && !found[index].rva);
    first->BeginAddress = parent;
    copy(parent + 512);
    assert(resolve(image.data(), size, found) && !found[index].rva && found[index].candidates == 2);
    puts("PASS bounds, wrong call, changed bytes, data ID, register, branch, missing, moved parent and call, "
         "duplicate");
}
} // namespace

/** @brief Compare each production result with the separate 0.5.3 fixture.
 * @param argc Argument count including program name.
 * @param argv Path to Starfield.exe and its text offsets file. Optional --inspect skips fixture comparison.
 */
int wmain(int argc, wchar_t **argv)
{
    _set_error_mode(_OUT_TO_STDERR);
    const bool inspect = argc == 4 && std::wstring_view(argv[3]) == L"--inspect";
    if (argc != 3 && !inspect)
        return 2;
    auto f = CreateFileW(argv[1], GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    assert(f != INVALID_HANDLE_VALUE);
    auto map = CreateFileMappingW(f, nullptr, PAGE_READONLY | SEC_IMAGE_NO_EXECUTE, 0, 0, nullptr);
    assert(map);
    auto image = static_cast<const uint8_t *>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0));
    assert(image);
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(
        image + reinterpret_cast<const IMAGE_DOS_HEADER *>(image)->e_lfanew);
    auto size = nt->OptionalHeader.SizeOfImage;
    std::ifstream table{std::filesystem::path(argv[2])};
    // The text export uses the preferred base even when Windows rebases the mapped image.
    unsigned id;
    uint64_t va;
    while (table >> std::dec >> id >> std::hex >> va)
    {
        auto pos = std::ranges::find(AL::ids, id);
        if (pos != AL::ids.end())
            AL::offsets[pos - AL::ids.begin()] = va - 0x140000000ULL;
    }
    for (size_t i = 0; i < AL::ids.size(); ++i)
        if (!AL::offsets[i] || AL::offsets[i] >= size)
        {
            fprintf(stderr, "FAIL id=%u rva=%llX size=%X\n", AL::ids[i], AL::offsets[i], size);
            return 1;
        }
    assert(AL::resolve(image, size, AL::registry));
    // Older runtimes have no baseline fixture. Never report them as verified by address equality.
    if (inspect)
    {
        size_t missing = 0;
        for (const auto &desc : catalog)
        {
            const auto &m = AL::registry[static_cast<unsigned>(desc.site.key)];
            const auto parent = AL::offsets[desc.site.slot];
            printf("%s %s parent=%u start=%llX site=%llX candidates=%u %s\n", desc.group, desc.name,
                   AL::ids[desc.site.slot], parent, m.rva, m.candidates,
                   m.rva              ? "matched"
                   : m.candidates > 1 ? "ambiguous"
                                      : "unresolved");
            missing += !m.rva;
        }
        printf("Read-only scan: %zu of %zu matched. This does not authorize installation.\n", AL::count - missing,
               AL::count);
        UnmapViewOfFile(image);
        CloseHandle(map);
        CloseHandle(f);
        return missing ? 1 : 0;
    }
    using namespace CrewRuntime;
    Environment env{CrewVersion::game, image, size, AL::offsets};
    if (auto error = ValidateEntries(env))
    {
        fprintf(stderr, "FAIL section %s\n", error);
        return 1;
    }
    // An unknown version must be inspectable without admission or patch publication.
    {
        auto input = env;
        input.game = {9, 8, 7, 6};
        AL::RuntimeAddresses report{};
        const bool success = Inspect(input, report);
        for (auto &f : report.findings)
            if (f.matches != 1)
                fprintf(stderr, "FAIL witness %u matches %u\n", f.id, f.matches);
        assert(success);
        const auto audit = CrewABI::summarize(report.findings);
        assert(audit[unsigned(CrewABI::Key::OffsetReferenceParentCell)].matched == 3);
        assert(audit[unsigned(CrewABI::Key::StrideGraphKey)].matched == 2);
        assert(!audit[unsigned(CrewABI::Key::SizeSearchController)].rules);
        auto broken = report.findings;
        for (auto &f : broken)
            if (f.id == 63412 && f.key == CrewABI::Key::OffsetReferenceParentCell)
                f.value += 8;
        assert(CrewABI::summarize(broken)[unsigned(CrewABI::Key::OffsetReferenceParentCell)].conflict);
        auto saved = AL::fixture;
        AL::fixture = report;
        const std::string warnings;
        CompatibilityReport writer{true, true, true, input.game, 0, "simulation", warnings};
        assert(writer.write("build/tests/compatibility"));
        AL::fixture = saved;
        auto sparse = env.entries;
        sparse[AL::at<133990>.slot] = 0;
        sparse[AL::at<63417>.slot] = size;
        assert(!Inspect({input.game, image, size, sparse}, report));
        assert(!report.layout.triangles && !report.entries[AL::at<63417>.slot]);
        assert(CrewABI::summarize(report.findings)[unsigned(CrewABI::Key::OffsetReferenceParentCell)].matched ==
               2);
        assert(report.sites[unsigned(AL::Key::Components)].rva);
        // Route the incomplete scan to a separate fixture. Avoid overwriting a real SFSE report.
        AL::fixture = report;
        CompatibilityReport failed{true, true, false, input.game, 0, "simulation", warnings};
        assert(failed.write("build/tests/compatibility/incomplete"));
        AL::fixture = saved;
        printf("PASS read-only unknown runtime, partial library, independent evidence and report\n");
    }
    for (auto mode : {Mode::Static, Mode::Dynamic})
    {
        auto start = std::chrono::steady_clock::now();
        auto provider = Create(mode, env);
        assert(provider && provider->Initialize());
        AL::RuntimeAddresses snapshot{};
        if (auto error = Populate(*provider, env, snapshot))
        {
            fprintf(stderr, "FAIL contract %s\n", error);
            return 1;
        }
        provider.reset();
        assert(snapshot.table(0, env.entries[AL::at<451618>.slot]));
        assert(!snapshot.table(0, env.entries[AL::at<133990>.slot]));
        assert(!snapshot.table(0, size));
        for (size_t j = 0; j < AL::count; ++j)
            if (!snapshot.sites[j].rva || snapshot.sites[j].rva != AL::registry[j].rva)
            {
                fprintf(stderr, "FAIL %s snapshot %llX vs scan %llX\n", AL::labels[j], snapshot.sites[j].rva,
                        AL::registry[j].rva);
                return 1;
            }
        printf("PASS %s %zu entries %zu sites, layout %X %X %X %X, %.3f ms\n",
               mode == Mode::Static ? "static" : "dynamic", AL::ids.size(), AL::count, snapshot.layout.vertices,
               snapshot.layout.triangleCount, snapshot.layout.triangles, snapshot.layout.spatialGrid,
               std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
    auto unknown = env;
    unknown.game[2] = 236;
    assert(!Create(Mode::Static, unknown) && Create(Mode::Dynamic, unknown));
    std::ifstream fixture("tests/runtime/baseline.tsv");
    std::string name, role;
    unsigned delta;
    std::array<bool, AL::count> covered{};
    std::map<std::string, unsigned> totals;
    unsigned bad = 0, seen = 0;
    while (fixture >> name >> std::dec >> id >> std::hex >> delta >> role)
    {
        auto desc = std::ranges::find(catalog, name, &Descriptor::name);
        assert(desc != std::end(catalog) && AL::ids[desc->site.slot] == id && role == desc->group);
        auto key = static_cast<unsigned>(desc->site.key);
        assert(!covered[key]);
        covered[key] = true;
        auto expected = AL::offsets[desc->site.slot] + delta;
        auto &m = AL::registry[static_cast<unsigned>(desc->site.key)];
        printf("%s %s expected=%llX found=%llX candidates=%u\n", m.rva == expected ? "OK" : "FAIL", name.c_str(),
               expected, m.rva, m.candidates);
        bad += m.rva != expected;
        ++totals[role];
        ++seen;
    }
    assert(seen == AL::count && totals["Release"] == 63 && totals["Dev"] == 3 && totals["Probe"] == 4 &&
           totals["Check"] == 30);
    printf("Compared %u sites, %u differences\n", seen, bad);
    if (!bad)
        negativeTests(image, size);
    UnmapViewOfFile(image);
    CloseHandle(map);
    CloseHandle(f);
    return bad ? 1 : 0;
}
