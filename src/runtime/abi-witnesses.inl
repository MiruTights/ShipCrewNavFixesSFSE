// Included inside the resolver's private namespace so both builds use one checked PE decoder.

/** @brief Match complete instructions, including register identities. Only the selected operand may vary. */
struct Witness
{
    Location source;
    CrewABI::Key field;
    std::string_view pattern;
    enum Operand
    {
        Displacement,
        Immediate,
        CopyWidth
    } operand = Displacement;
    std::string_view previous{}; // Short suffix immediately preceding the instruction. "^" requires entry.
};
constexpr Witness witnesses[] = {
    {at<135701>, CrewABI::Key::OffsetArcDescriptorRadius, "c4417a104e??", Witness::Displacement, "898538010000"},
    {at<135701>, CrewABI::Key::OffsetArcInputsCornerRadius, "c4c17a1045??", Witness::Displacement, "c4417a104e??"},
    {at<135671>, CrewABI::Key::OffsetSearchControlExclusions, "4d89ae????????", Witness::Displacement,
     "c4c17a118e30020000"},
    {at<135671>, CrewABI::Key::OffsetSearchControllerLastObservedFloat, "c4c17a118e????????",
     Witness::Displacement, "c5fa5c8d38010000"},
    {at<133875>, CrewABI::Key::OffsetSmoothingLastObservedWord, "89af????????", Witness::Displacement,
     "c787a0000000000080bf"},
    {at<119881>, CrewABI::Key::OffsetReferenceParentCell, "488b81????????", Witness::Displacement, "4883ec40"},
    {at<119881>, CrewABI::Key::OffsetCellDescriptor, "488b50??", Witness::Displacement, "80e1017422"},
    {at<119881>, CrewABI::Key::OffsetInteriorKind, "807a??01", Witness::Displacement, "4885d27419"},
    {at<63412>, CrewABI::Key::OffsetReferenceParentCell, "488b81????????", Witness::Displacement,
     "c7457700000000"},
    {at<63412>, CrewABI::Key::OffsetFormId, "8b40??", Witness::Displacement, "4885c07403"},
    {at<63417>, CrewABI::Key::OffsetReferenceParentCell, "488b91????????", Witness::Displacement, "4883ec28"},
    {at<63236>, CrewABI::Key::OffsetReferenceBase, "488b89????????", Witness::Displacement, "^"},
    {at<35690>, CrewABI::Key::OffsetFormType, "0fb641??", Witness::Displacement, "^"},
    {at<70783>, CrewABI::Key::OffsetActorProcess, "488bb2????????", Witness::Displacement, "488bfa488be9"},
    {at<70873>, CrewABI::Key::OffsetTravelState, "488b4b??", Witness::Displacement, "e8????????"},
    {at<103712>, CrewABI::Key::OffsetWarpAgentActor, "4c8b4b??", Witness::Displacement, "e8????????90"},
    {at<71608>, CrewABI::Key::OffsetGraphArrayData, "4c8b51??", Witness::Displacement, "8b0185c0743a"},
    {at<71608>, CrewABI::Key::OffsetGraphKeyFace, "663941??", Witness::Displacement, "0fb74208"},
    {at<71608>, CrewABI::Key::OffsetGraphKeySide, "3941??", Witness::Displacement, "8b4210"},
    {at<71608>, CrewABI::Key::StrideGraphKey, "4883c1??", Witness::Immediate, "740f"},
    {at<36511>, CrewABI::Key::StrideGraphKey, "41b9????????", Witness::Immediate, "48894c2428"},
    {at<133604>, CrewABI::Key::SizeDestinationPrefix, "c5f81101", Witness::CopyWidth, "c5f81002"},
    {at<133604>, CrewABI::Key::OffsetDestinationInfo, "488b52??", Witness::Displacement, "488bfa488bd9"},
    {at<134499>, CrewABI::Key::OffsetViewFaces, "488b42??", Witness::Displacement, "488d0c76"},
    {at<133990>, CrewABI::Key::OffsetViewFaceCount, "663b51??", Witness::Displacement, "4c8bd1"},
    {at<133990>, CrewABI::Key::OffsetViewGrid, "448b99????????", Witness::Displacement, "0f83????????"},
    {at<133990>, CrewABI::Key::OffsetViewVertices, "4d8b42??", Witness::Displacement, "0f84????????"},
    {at<133990>, CrewABI::Key::OffsetViewFaces, "488b49??", Witness::Displacement, "4d8b42??"}};
static_assert(std::size(witnesses) == CrewABI::ruleCount);

/** @brief Compare bounded bytes, masking only complete wildcard bytes.
 * @param data Beginning of a previously checked window.
 * @param pattern Lowercase hex pairs or wildcard pairs.
 */
bool equalWindow(const uint8_t *data, std::string_view pattern)
{
    constexpr std::string_view digits = "0123456789abcdef";
    for (size_t i = 0; i < pattern.size(); i += 2, ++data)
        if (pattern[i] != '?' && (digits[*data >> 4] != pattern[i] || digits[*data & 15] != pattern[i + 1]))
            return false;
    return true;
}

/** @brief Inspect only short function prefixes. Failure in one parent does not cancel other evidence.
 * @param image Validated PE image.
 * @param decoder Reusable detail decoder.
 * @param entries Library RVAs with unavailable IDs zeroed.
 * @param[out] findings One independent result per rule.
 */
void inspectFields(const Image &image, Decoder &decoder, const Offsets &entries, CrewABI::Findings &findings)
{
    for (size_t i = 0; i < std::size(witnesses); ++i)
    {
        const auto &w = witnesses[i];
        auto &f = findings[i];
        f = {ids[w.source.slot], 0, 0, w.field};
        const auto start = entries[w.source.slot];
        const size_t limit = f.id == 135671 ? 768u : f.id == 133875 ? 256u : 128u;
        if (!start || !image.inside(start, limit, true))
            continue;
        auto fn = std::ranges::lower_bound(image.functions, start, {}, &RUNTIME_FUNCTION::BeginAddress);
        if (fn != image.functions.begin() && (fn - 1)->EndAddress > start)
            continue;
        size_t left = limit;
        if (fn != image.functions.end())
        {
            auto end = fn->BeginAddress == start ? fn->EndAddress : fn->BeginAddress;
            if (end <= start)
                continue;
            left = std::min(left, end - start);
        }
        auto ptr = image.base + start;
        uint64_t addr = start;
        auto op = decoder.current;
        while (left && cs_disasm_iter(decoder.handle, &ptr, &left, &addr, op))
        {
            if (op->id == X86_INS_RET || op->id == X86_INS_INT3)
                break;
            // Constructors may join two internal paths before writing the last member.
            // Skip only direct forward jumps within the same bounded function prefix.
            if (op->id == X86_INS_JMP)
            {
                const auto &jump = op->detail->x86;
                if (jump.op_count != 1 || jump.operands[0].type != X86_OP_IMM)
                    break;
                const uint64_t target = jump.operands[0].imm;
                if (target < addr || target - addr >= left)
                    break;
                left -= target - addr;
                ptr += target - addr;
                addr = target;
                continue;
            }
            const auto prior = w.previous.size() / 2;
            if (op->size * 2 != w.pattern.size() || !equalWindow(op->bytes, w.pattern))
                continue;
            if (w.previous == "^"
                    ? op->address != start
                    : op->address - start < prior || !equalWindow(image.base + op->address - prior, w.previous))
                continue;
            const auto &x = op->detail->x86;
            if (x.op_count != 2)
                continue;
            auto value = x.disp;
            if (w.operand == Witness::Immediate)
            {
                if (x.operands[1].type != X86_OP_IMM)
                    continue;
                value = x.operands[1].imm;
            }
            else if (w.operand == Witness::CopyWidth)
                value = x.operands[0].size;
            if (value < 0 || value > 65535)
                continue;
            f.value = static_cast<unsigned>(value);
            ++f.matches;
        }
    }
}
