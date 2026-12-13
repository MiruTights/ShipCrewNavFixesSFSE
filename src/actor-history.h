#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <utility>

// Access under the owning subsystem's lock. Other actors cannot consume slots
// in an actor's history. When all actor slots are occupied, retire the oldest
// bank by time of last insertion, never by global request serial.
template <class T, std::size_t Depth, std::size_t Owners = 128> class ActorHistory
{
    static_assert(Depth && Owners);
    struct Bank
    {
        unsigned actor = 0;
        std::uint64_t last = 0;
        std::size_t cursor = 0;
        std::array<T, Depth> records{};
    };
    std::array<Bank, Owners> banks{};
    std::uint64_t clock = 0;

  public:
    std::span<T> For(unsigned actor)
    {
        if (actor)
            for (auto &bank : banks)
                if (bank.actor == actor)
                    return bank.records;
        return {};
    }
    T *Find(std::uintptr_t request)
    {
        if (!request)
            return nullptr;
        for (auto &bank : banks)
        {
            if (!bank.actor)
                break;
            for (auto &entry : bank.records)
                if (entry.request == request)
                    return &entry;
        }
        return nullptr;
    }
    void Forget(std::uintptr_t request)
    {
        if (auto *entry = Find(request))
            *entry = {};
    }
    void Push(unsigned actor, T item)
    {
        if (!actor)
            return;
        auto *slot = &banks.front();
        for (auto &bank : banks)
        {
            if (bank.actor == actor || !bank.actor)
            {
                slot = &bank;
                break;
            }
            if (bank.last < slot->last)
                slot = &bank;
        }
        if (slot->actor != actor)
        {
            if (slot->actor)
                for (auto &entry : slot->records)
                    entry = {};
            slot->actor = actor;
            slot->cursor = 0;
        }
        slot->last = ++clock;
        slot->records[slot->cursor++ % Depth] = std::move(item);
    }
    // An engine address may be recycled for a different actor. Invalidate
    // the previous generation across banks before publishing its successor.
    void Register(const T &item)
    {
        Forget(item.request);
        Push(item.actorID, item);
    }
};
