// Decode only at startup. Gameplay code reads the resulting registry without scanning memory.
#include "runtime/addresses.h"
#include <Windows.h>
#include <capstone/capstone.h>
#include <algorithm>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>
#include <map>

namespace AL
{
namespace
{
/** @brief Each context encodes complete, length-prefixed instructions. Only relative fields are masked. */
struct Rule
{
    Location site;
    unsigned target, before;
    std::string_view window, edges;
};
constexpr Rule rules[] = {
#define SITE(name, parent, target, before, window, edges, group) {Sites::name, target, before, window, edges},
#include "site-catalog.inc"
#undef SITE
};
static_assert(std::size(rules) == count);

/** @brief Read an unaligned 32-bit RVA from a switch table.
 * @param at Address inside the validated function span.
 */
unsigned word(const std::uint8_t *at)
{
    unsigned value;
    std::memcpy(&value, at, sizeof(value));
    return value;
}

/** @brief Bound reads to mapped PE sections with the requested execution permission. */
struct Image
{
    const std::uint8_t *base;
    size_t size;
    std::span<const IMAGE_SECTION_HEADER> sections;
    std::span<const RUNTIME_FUNCTION> functions;

    /** @brief Validate a contiguous range.
     * @param rva Image offset.
     * @param length Bytes needed.
     * @param executable True for code, false for data.
     */
    bool inside(size_t rva, size_t length, bool executable) const
    {
        if (!length || rva >= size || length > size - rva)
            return false;
        for (const auto &s : sections)
            if (rva >= s.VirtualAddress && rva + length - s.VirtualAddress <= s.Misc.VirtualSize)
                return (s.Characteristics & IMAGE_SCN_MEM_READ) &&
                       bool(s.Characteristics & IMAGE_SCN_MEM_EXECUTE) == executable;
        return false;
    }

    /** @brief Validate the mapped x64 headers and exception directory before looking up functions. */
    bool initialize()
    {
        if (size < sizeof(IMAGE_DOS_HEADER))
            return false;
        auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
        size_t offset = dos->e_lfanew;
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || offset >= size || sizeof(IMAGE_NT_HEADERS64) > size - offset)
            return false;
        auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(base + offset);
        auto &opt = nt->OptionalHeader;
        if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
            nt->FileHeader.SizeOfOptionalHeader != sizeof(opt) || opt.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
            opt.SizeOfImage != size || opt.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_EXCEPTION)
            return false;
        if (nt->FileHeader.NumberOfSections > (size - offset - sizeof(*nt)) / sizeof(IMAGE_SECTION_HEADER))
            return false;
        sections = {reinterpret_cast<const IMAGE_SECTION_HEADER *>(nt + 1), nt->FileHeader.NumberOfSections};
        const auto &dir = opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
        if (!inside(dir.VirtualAddress, dir.Size, false) || dir.Size % sizeof(RUNTIME_FUNCTION))
            return false;
        functions = {reinterpret_cast<const RUNTIME_FUNCTION *>(base + dir.VirtualAddress),
                     dir.Size / sizeof(RUNTIME_FUNCTION)};
        return true;
    }
};

/** @brief Normalized opcode with an optional direct control-flow or data reference. */
struct Instruction
{
    size_t rva{}, target{};
    bool branch{}, data{};
    std::array<uint8_t, 16> pattern{};
};

/** @brief Own a single Capstone handle and reuse its detail buffer across every parent. */
struct Decoder
{
    csh handle{};
    cs_insn *current{};
    /** @brief Request operand metadata, including exact relative field boundaries. */
    Decoder()
    {
        if (cs_open(CS_ARCH_X86, CS_MODE_64, &handle) == CS_ERR_OK &&
            cs_option(handle, CS_OPT_DETAIL, CS_OPT_ON) == CS_ERR_OK)
            current = cs_malloc(handle);
    }
    Decoder(const Decoder &) = delete;
    Decoder &operator=(const Decoder &) = delete;
    /** @brief Release the temporary decoder before returning to SFSE. */
    ~Decoder()
    {
        if (current)
            cs_free(current, 1);
        if (handle)
            cs_close(&handle);
    }
};

/** @brief One verified parent function, excluding its trailing switch table. */
struct Function
{
    std::vector<Instruction> code;
    size_t end{};

    /** @brief Return an exact instruction boundary.
     * @param address RVA of an expected branch target.
     */
    const Instruction *find(size_t address) const
    {
        auto it = std::ranges::lower_bound(code, address, {}, &Instruction::rva);
        return it != code.end() && it->rva == address ? &*it : nullptr;
    }

    /** @brief Reject ambiguous bounds, undecoded bytes and malformed switch entries.
     * @param im Mapped game image.
     * @param decoder Shared x64 decoder.
     * @param slot Index of the parent ID.
     * @param entries Checked library entries for this run.
     */
    bool decode(const Image &im, Decoder &decoder, unsigned slot, const Offsets &entries)
    {
        auto start = entries[slot];
        auto it = std::ranges::lower_bound(im.functions, start, {}, &RUNTIME_FUNCTION::BeginAddress);
        if (it != im.functions.begin() && (it - 1)->EndAddress > start)
            return false;
        // Leaf adapter has no unwind record. Require its exact MOV/JMP form and both targets.
        if (ids[slot] == 36017)
        {
            if (it != im.functions.end() && it->BeginAddress < start + 9)
                return false;
            end = start + 9;
        }
        else
        {
            if (it == im.functions.end() || it->BeginAddress != start)
                return false;
            end = it->EndAddress;
            if (it + 1 != im.functions.end() && (it + 1)->BeginAddress < end)
                return false;
        }
        if (end <= start || end - start > 65536 || !im.inside(start, end - start, true))
            return false;
        auto rawEnd = end;
        while (end - start >= 4)
        {
            auto entry = word(im.base + end - 4);
            if (entry < start || entry >= rawEnd)
                break;
            end -= 4;
        }
        const auto *ptr = im.base + start;
        size_t left = end - start;
        uint64_t addr = start;
        auto *ins = decoder.current;
        while (left)
        {
            if (!cs_disasm_iter(decoder.handle, &ptr, &left, &addr, ins) || !ins->size || ins->size > 15)
                return false;
            auto &op = code.emplace_back();
            op.rva = ins->address;
            op.pattern[0] = static_cast<uint8_t>(ins->size);
            std::memcpy(op.pattern.data() + 1, ins->bytes, ins->size);
            auto &x = ins->detail->x86;
            auto enc = x.encoding;
            if (cs_insn_group(decoder.handle, ins, CS_GRP_BRANCH_RELATIVE))
            {
                if (!enc.imm_size || enc.imm_offset + enc.imm_size > ins->size || x.operands[0].type != X86_OP_IMM)
                    return false;
                op.target = x.operands[0].imm;
                op.branch = cs_insn_group(decoder.handle, ins, CS_GRP_JUMP);
                std::memset(op.pattern.data() + 1 + enc.imm_offset, 0, enc.imm_size);
            }
            for (unsigned k = 0; k < x.op_count; ++k)
            {
                auto &arg = x.operands[k];
                if (arg.type == X86_OP_MEM && arg.mem.base == X86_REG_RIP)
                {
                    if (enc.disp_size != 4 || enc.disp_offset + 4 > ins->size)
                        return false;
                    op.data = true;
                    op.target = addr + x.disp;
                    std::memset(op.pattern.data() + 1 + enc.disp_offset, 0, 4);
                }
            }
        }
        if (code.empty())
            return false;
        if (rawEnd != end)
        {
            auto last = code.rbegin();
            while (last != code.rend() &&
                   (last->pattern[1] == 0x90 || (last->pattern[1] == 0xf && last->pattern[2] == 0x1f)))
                ++last;
            if (last == code.rend() || last->pattern[1] != 0xc3)
                return false;
            for (auto p = end; p < rawEnd; p += 4)
                if (!find(word(im.base + p)))
                    return false;
        }
        return true;
    }
};

/** @brief Compare the next complete instruction in a hex-encoded signature.
 * @param[in,out] pattern Remaining signature bytes.
 * @param op Candidate instruction with relative fields normalized.
 */
bool consume(std::string_view &pattern, const Instruction &op)
{
    constexpr std::string_view hex = "0123456789abcdef";
    const size_t n = op.pattern[0] + 1;
    if (pattern.size() < 2 * n)
        return false;
    for (size_t i = 0; i < n; ++i)
    {
        auto b = op.pattern[i];
        if (pattern[2 * i] != hex[b >> 4] || pattern[2 * i + 1] != hex[b & 15])
            return false;
    }
    pattern.remove_prefix(2 * n);
    return true;
}

/** @brief Verify argument setup, continuation and destinations of local branches.
 * @param fn Decoded parent.
 * @param index Candidate instruction.
 * @param rule Required normalized sequence.
 */
bool matches(const Function &fn, size_t index, const Rule &rule)
{
    auto window = rule.window, edges = rule.edges;
    for (size_t j = index - rule.before; !window.empty(); ++j)
    {
        if (j >= fn.code.size() || !consume(window, fn.code[j]))
            return false;
        auto &op = fn.code[j];
        if (op.branch && op.target >= fn.code.front().rva && op.target < fn.end)
        {
            auto dest = fn.find(op.target);
            if (!dest || !consume(edges, *dest))
                return false;
        }
    }
    return edges.empty();
}
#include "abi-witnesses.inl"
} // namespace

bool resolve(const uint8_t *base, size_t size, Registry &result, const Offsets &entries, Layout *layout,
             CrewABI::Findings *findings, bool partial)
{
    result = {};
    Image image{base, size, {}, {}};
    Decoder decoder;
    if (!base || !decoder.current || !image.initialize())
        return false;
    if (findings)
        inspectFields(image, decoder, entries, *findings);
    for (auto rva : entries)
        if (!partial && (!rva || rva >= size))
            return false;
    if (layout)
        *layout = {};
    if (layout && entries[at<133990>.slot] && image.inside(entries[at<133990>.slot], 64, true))
    {
        *layout = {};
        // Read the bounds helper at instruction boundaries. Unknown register or operand forms
        // leave the witnesses unresolved. Never infer a new ABI from a lone displacement.
        const auto start = entries[at<133990>.slot];
        if (!image.inside(start, 64, true))
            return false;
        auto ptr = base + start;
        size_t left = 64;
        uint64_t address = start;
        auto *op = decoder.current;
        unsigned seen = 0;
        while (left && cs_disasm_iter(decoder.handle, &ptr, &left, &address, op))
        {
            const auto &x = op->detail->x86;
            if (x.op_count != 2 || x.operands[0].type != X86_OP_REG || x.operands[1].type != X86_OP_MEM)
                continue;
            const auto &m = x.operands[1].mem;
            if (m.index != X86_REG_INVALID || m.disp <= 0 || m.disp > 4096)
                continue;
            const auto dst = x.operands[0].reg;
            const auto value = static_cast<unsigned>(m.disp);
            if (!seen && op->id == X86_INS_CMP && dst == X86_REG_DX && m.base == X86_REG_RCX)
                layout->triangleCount = value, ++seen;
            else if (seen == 1 && op->id == X86_INS_MOV && dst == X86_REG_R11D && m.base == X86_REG_RCX)
                layout->spatialGrid = value, ++seen;
            else if (seen == 2 && op->id == X86_INS_MOV && dst == X86_REG_R8 && m.base == X86_REG_R10)
                layout->vertices = value, ++seen;
            else if (seen == 3 && op->id == X86_INS_MOV && dst == X86_REG_RCX && m.base == X86_REG_RCX)
            {
                layout->triangles = value;
                break;
            }
        }
    }
    std::map<unsigned, Function> parents;
    for (size_t k = 0; k < count; ++k)
    {
        const auto &rule = rules[k];
        auto [it, created] = parents.try_emplace(rule.site.slot);
        auto &fn = it->second;
        if (!entries[rule.site.slot])
            continue;
        if (created && !fn.decode(image, decoder, rule.site.slot, entries))
            fn.code.clear();
        if (fn.code.empty())
            continue;
        size_t target = 0;
        if (rule.target)
        {
            auto id = std::ranges::find(ids, rule.target);
            if (id == ids.end() || !(target = entries[id - ids.begin()]))
                continue;
        }
        auto &hit = result[k];
        for (size_t i = rule.before; i < fn.code.size(); ++i)
        {
            auto &op = fn.code[i];
            if (target && (op.target != target || !image.inside(target, op.data ? 4 : 1, !op.data)))
                continue;
            if (!matches(fn, i, rule))
                continue;
            ++hit.candidates;
            hit.rva = op.rva;
            hit.actualTarget = op.target;
            hit.size = (std::min)(hit.bytes.size(), fn.end - op.rva);
            std::memcpy(hit.bytes.data(), base + hit.rva, hit.size);
        }
        if (hit.candidates != 1)
            hit.rva = 0;
    }
    // The adapter is a four-byte MOV followed immediately by its tail jump.
    if (result[static_cast<unsigned>(Key::AllocatorJump)].rva != entries[at<36017>.slot] + 4)
        result[static_cast<unsigned>(Key::AllocatorJump)] = {};
    bool distinct = true;
    for (size_t i = 0; i < count; ++i)
        for (size_t j = 0; j < i; ++j)
            if (result[i].rva && result[i].rva == result[j].rva)
                distinct = false;
    return distinct;
}

bool verified(std::uintptr_t rva, const void *bytes, size_t length) noexcept
{
    for (auto &m : registry)
        if (rva && m.rva == rva && m.size >= length)
            return std::memcmp(m.bytes.data(), bytes, length) == 0;
    return false;
}
} // namespace AL
