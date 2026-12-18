#pragma once
#include <Windows.h>
#include <type_traits>
#include <utility>
namespace NativeAdapter
{
// Adapter exceptions must not skip, repeat or change the native call.
/**
 * @brief Run the native call with guarded observers before and after forwarding.
 *
 * @param fn Native callable to invoke.
 * @param before Observer run before the native call.
 * @param after Observer run after the native call.
 * @param args Original arguments forwarded to the native callable.
 */
template <class Fn, class Before, class After, class... Args>
decltype(auto) Forward(Fn fn, Before &&before, After &&after, Args... args)
{
    const auto entryError = GetLastError();
    try
    {
        before();
    }
    catch (...)
    {
    }
    SetLastError(entryError);
    if constexpr (std::is_void_v<std::invoke_result_t<Fn, Args...>>)
    {
        fn(args...);
        const auto nativeError = GetLastError();
        try
        {
            after();
        }
        catch (...)
        {
        }
        SetLastError(nativeError);
    }
    else
    {
        auto result = fn(args...);
        const auto nativeError = GetLastError();
        try
        {
            after(result);
        }
        catch (...)
        {
        }
        SetLastError(nativeError);
        return result;
    }
}
} // namespace NativeAdapter
