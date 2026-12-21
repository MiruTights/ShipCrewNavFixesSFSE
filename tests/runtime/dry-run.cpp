// Use the actual release installers on a private, non-executable image.
// This target does not call SFSEPlugin_Load, Plan::commit or any game function.
#include "../../src/plugin.cpp"
#include <fstream>
#include <cstdio>
#include <set>

/** @brief Prepare the stock release configuration in an offline process.
 * @param argc Argument count.
 * @param argv Game EXE and matching address export, followed optionally by "conflict".
 */
int wmain(int argc, wchar_t **argv)
{
    if (argc != 3 && argc != 4)
        return 2;
    std::ifstream input(std::filesystem::path(argv[1]), std::ios::binary);
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    if (!input.read(reinterpret_cast<char *>(&dos), sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE)
        return 2;
    input.seekg(dos.e_lfanew);
    if (!input.read(reinterpret_cast<char *>(&nt), sizeof(nt)) || nt.Signature != IMAGE_NT_SIGNATURE)
        return 2;
    auto &opt = nt.OptionalHeader;
    // Use preferred addresses so the vtable checks see the file's unrelocated pointers.
    const size_t size = opt.SizeOfImage;
    auto data = static_cast<uint8_t *>(VirtualAlloc(reinterpret_cast<void *>(opt.ImageBase), size + 65536,
                                                    MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!data || opt.SizeOfHeaders > size)
        return 3;
    g_base = reinterpret_cast<uintptr_t>(data);
    input.seekg(0);
    if (!input.read(reinterpret_cast<char *>(data), opt.SizeOfHeaders))
        return 3;
    input.seekg(dos.e_lfanew + sizeof(nt));
    std::vector<IMAGE_SECTION_HEADER> sections(nt.FileHeader.NumberOfSections);
    if (!input.read(reinterpret_cast<char *>(sections.data()), sections.size() * sizeof(IMAGE_SECTION_HEADER)))
        return 3;
    for (const auto &s : sections)
    {
        if (size_t(s.VirtualAddress) + s.SizeOfRawData > size)
            return 3;
        input.seekg(s.PointerToRawData);
        if (!input.read(reinterpret_cast<char *>(data + s.VirtualAddress), s.SizeOfRawData))
            return 3;
    }
    std::ifstream table{std::filesystem::path(argv[2])};
    unsigned id;
    uint64_t va;
    while (table >> std::dec >> id >> std::hex >> va)
    {
        auto pos = std::ranges::find(AL::ids, id);
        if (pos != AL::ids.end())
            AL::offsets[pos - AL::ids.begin()] = va - g_base;
    }
    if (!AL::resolve(data, size, AL::registry))
        return 4;
    for (auto &r : AL::registry)
        if (!r.rva)
            return 4;
    auto settings = PluginSettings::load(std::filesystem::absolute("config/release.ini"));
    const bool conflict = argc == 4 && std::wstring_view(argv[3]) == L"conflict";
    const bool optional = argc == 4 && std::wstring_view(argv[3]) == L"optional";
    if (conflict || optional)
    {
        data[conflict ? AL::Sites::SetupA : AL::Sites::RetryMovement] = 0x90;
        if (!AL::resolve(data, size, AL::registry))
            return 4;
    }
    DWORD old{};
    if (!VirtualProtect(data, size, PAGE_READONLY, &old))
        return 4;
    REL::Trampoline pool;
    pool.set_trampoline(data + size, Startup::budget(true, true, true, true, true, true));
    Startup::Plan plan{pool};
    if (!Startup::validateRoutes(settings.width))
    {
        if (conflict && plan.batch.pending().empty())
        {
            puts("PASS rejected required conflict before staging");
            return 0;
        }
        return 5;
    }
    if (conflict)
        return 6;
    if (!ShipMesh::Prepare(g_base, plan, settings.seamOverlap) || !Startup::prepareRoutes(plan, settings.width))
        return 7;
    Startup::prepareWander(plan);
    Startup::prepareRetries(plan);
    Startup::prepareRecovery(plan, settings);
    std::set<uintptr_t> expected;
#define SITE(name, parent, target, before, window, edges, group)                                                  \
    if (std::string_view(#group) == "Release")                                                                    \
        expected.insert(AL::Sites::name);
#include "runtime/site-catalog.inc"
#undef SITE
    for (const auto &patch : plan.batch.pending())
    {
        if (!expected.erase(patch.site - g_base) ||
            !AL::verified(patch.site - g_base, patch.before.data(), patch.size) ||
            std::memcmp(data + (patch.site - g_base), patch.before.data(), patch.size) != 0)
            return 8;
    }
    printf("Release staged %zu, missing %zu, warnings: %s\n", plan.batch.pending().size(), expected.size(),
           plan.warnings.c_str());
    if (optional)
        return expected.size() == 1 && expected.contains(0) && !plan.warnings.empty() &&
                       plan.batch.pending().size() == 62
                   ? 0
                   : 10;
    return expected.empty() && plan.warnings.empty() ? 0 : 9;
}
