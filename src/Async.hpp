#pragma once

#include <Geode/Geode.hpp>
#include <Geode/utils/async.hpp>
#include <arc/future/Future.hpp>

#include <functional>
#include <utility>

namespace nong {

// Runs `fut` on Geode's async runtime, then hands its result to `cb` on the main thread.
//
// Why not geode::async::spawn(future, callback)? Visual Studio 2026's compiler (MSVC 14.51)
// crashes with "C1001: Internal compiler error" in arc/future/Pollable.hpp(174) whenever a
// mod instantiates an async task that returns void, which that overload does. Here every
// task returns a value (an unused int), which avoids the crash. Clang (Android, Mac, iOS)
// was never affected.
template <class T>
arc::Future<int> thenOnMain(arc::Future<T> fut, std::function<void(T)> cb) {
    T result = co_await std::move(fut);
    geode::queueInMainThread([cb = std::move(cb), result = std::move(result)]() mutable {
        cb(std::move(result));
    });
    co_return 0;
}

template <class T>
void runAsync(arc::Future<T> fut, std::function<void(T)> cb) {
    auto handle = geode::async::runtime().spawn(thenOnMain<T>(std::move(fut), std::move(cb)));
    (void)handle;  // dropping the handle detaches the task; it keeps running
}

}  // namespace nong
