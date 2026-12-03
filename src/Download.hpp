#pragma once

#include <Geode/Geode.hpp>
#include <Geode/utils/async.hpp>
#include <asp/fs/Path.hpp>

#include <atomic>
#include <functional>
#include <memory>
#include <string>

namespace nong {

struct DownloadProgress {
    std::atomic<float> value = 0.f;
};

// Downloads `url` into the pending folder off the main thread, then calls `done` on the
// main thread with the path of the downloaded file (or an error message).
void downloadSong(
    std::string url, std::shared_ptr<DownloadProgress> progress,
    std::function<void(geode::Result<asp::fs::Path>)> done
);

// Guesses a file extension from a URL, defaulting to mp3.
std::string extensionFromUrl(std::string const& url);

}  // namespace nong
