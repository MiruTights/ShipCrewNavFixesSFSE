#include "release-probe.h"
#include <Windows.h>
#include <ShlObj.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <list>
#include <filesystem>
#include <mutex>
#include <utility>
#include <vector>
#pragma comment(lib, "Shell32.lib")

namespace ReleaseProbe
{
namespace
{
/** @brief Preserve the engine's thread error code across diagnostic operations. */
struct ErrorScope
{
    DWORD saved = GetLastError();
    /** @brief Restore the incoming Win32 error. */
    ~ErrorScope()
    {
        SetLastError(saved);
    }
};

/** @brief Owned data only. The writer never follows a pointer into a live game object. */
struct Event
{
    char line[512]{};
    unsigned index{};
    std::vector<unsigned char> bytes;
};

std::mutex guard;
// Assembly records are invisible to route flushes until the final mesh is copied.
std::list<Event> pending, staged;
thread_local bool immediate = false;
bool scheduled = false;
std::atomic_uint dropped{}, snapshots{};
constexpr unsigned maxEvents = 2048;
constexpr unsigned maxSnapshots = 32;

/**
 * @brief Bound queue growth and avoid blocking a game thread on a writer.
 * @param event Completed record transferred to the queue.
 */
void enqueue(Event &&event) noexcept
{
    try
    {
        std::unique_lock lock(guard, std::try_to_lock);
        if (lock && pending.size() + staged.size() < maxEvents)
        {
            (immediate ? pending : staged).push_back(std::move(event));
            return;
        }
    }
    catch (...)
    {
    }
    ++dropped;
}

/** @brief Pick a per-process log prefix in the user's SFSE logs directory. */
std::filesystem::path session()
{
    wchar_t docs[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, docs)))
        return {};
    auto dir = std::filesystem::path(docs) / L"My Games/Starfield/SFSE/Logs/ShipCrewNavProbe";
    std::filesystem::create_directories(dir);
    return dir / (L"release-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
}

/**
 * @brief Write a private batch and report short or missing snapshots in the session log.
 * @param batch Events detached from the queue by the only active writer.
 */
void writeBatch(const std::list<Event> &batch)
{
    static const auto prefix = session();
    if (prefix.empty())
        return;
    const auto name = prefix.wstring() + L".log";
    FILE *out{};
    _wfopen_s(&out, name.c_str(), L"ab");
    if (!out)
        return;
    const auto lost = dropped.exchange(0);
    if (lost)
        fprintf(out, "DROPPED count=%u\n", lost);
    for (const auto &event : batch)
    {
        fputs(event.line, out);
        if (!event.bytes.empty())
        {
            wchar_t path[MAX_PATH + 128]{};
            swprintf_s(path, L"%ls-%u-final.bin", prefix.c_str(), event.index);
            FILE *file{};
            _wfopen_s(&file, path, L"wb");
            size_t written = 0;
            if (file)
            {
                written = fwrite(event.bytes.data(), 1, event.bytes.size(), file);
                if (fclose(file))
                    written = 0;
            }
            fprintf(out, " written=%zu expected=%zu", written, event.bytes.size());
        }
        fputc('\n', out);
    }
    fclose(out);
}

/**
 * @brief Drain queued copies on a Windows pool worker and exit when idle.
 * @par Parameters in declaration order
 * 1. Unused thread pool callback instance.
 * 2. Unused callback context.
 */
void CALLBACK drain(PTP_CALLBACK_INSTANCE, void *) noexcept
{
    try
    {
        for (;;)
        {
            std::list<Event> batch;
            {
                std::lock_guard lock(guard);
                if (pending.empty())
                {
                    scheduled = false;
                    return;
                }
                batch.swap(pending);
            }
            writeBatch(batch);
        }
    }
    catch (...)
    {
        std::lock_guard lock(guard);
        scheduled = false;
        ++dropped;
    }
}
} // namespace

/**
 * @brief Format the event on its originating thread to retain time and thread identity.
 * @param format Format string for the payload.
 * @param ... Values for the payload.
 */
void note(const char *format, ...) noexcept
{
    ErrorScope save;
    Event e;
    int off = snprintf(e.line, sizeof e.line, "t=%llu tid=%lu ", GetTickCount64(), GetCurrentThreadId());
    if (off < 0 || size_t(off) >= sizeof e.line)
        return;
    va_list args;
    va_start(args, format);
    vsnprintf(e.line + off, sizeof e.line - off, format, args);
    va_end(args);
    enqueue(std::move(e));
}

/**
 * @brief Copy a bounded mesh into the same binary layout used by the v79 reader.
 * @param generation Assembly pass number.
 * @param mesh Native mesh identifier.
 * @param vertices Native vertex storage.
 * @param faces Native triangle storage.
 * @param nv Vertex count.
 * @param nt Triangle count.
 */
void snapshot(std::uint64_t generation, std::uintptr_t mesh, std::uintptr_t vertices, std::uintptr_t faces,
              unsigned nv, unsigned nt) noexcept
{
    ErrorScope save;
    if (!nv || !nt || nv > 65535 || nt > 65535)
        return;
    const auto index = snapshots.fetch_add(1);
    if (index >= maxSnapshots)
    {
        note("SNAPSHOT_LIMIT mesh=%llX", mesh);
        return;
    }
    try
    {
        Event e;
        e.index = index;
        unsigned header[]{79, nv, nt};
        e.bytes.resize(sizeof header + nv * 16 + nt * 24);
        memcpy(e.bytes.data(), header, sizeof header);
        auto dest = e.bytes.data() + sizeof header;
        if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void *>(vertices), dest, nv * 16, nullptr) &&
            ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void *>(faces), dest + nv * 16, nt * 24,
                              nullptr))
        {
            snprintf(e.line, sizeof e.line, "SNAPSHOT pass=%llu index=%u mesh=%llX nv=%u nt=%u", generation, index,
                     mesh, nv, nt);
            enqueue(std::move(e));
            return;
        }
    }
    catch (...)
    {
    }
    note("COPY_FAILED mesh=%llX", mesh);
}

/**
 * @brief Queue non-assembly events independently of any unfinished panel batch.
 * @param format Payload format.
 * @param ... Values formatted on the caller's thread.
 */
void record(const char *format, ...) noexcept
{
    ErrorScope save;
    char line[480]{};
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof line, format, args);
    va_end(args);
    immediate = true;
    note("%s", line);
    immediate = false;
}

/**
 * @brief Submit at most one writer. A later flush can retry a failed submission.
 * @param completed Publish staged geometry only after mesh finalization.
 */
void flush(bool completed) noexcept
{
    ErrorScope save;
    std::lock_guard lock(guard);
    if (completed)
        pending.splice(pending.end(), staged);
    if (!scheduled && !pending.empty())
        scheduled = TrySubmitThreadpoolCallback(drain, nullptr, nullptr) != FALSE;
}
} // namespace ReleaseProbe
