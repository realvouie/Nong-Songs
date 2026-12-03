#include "Download.hpp"

#include <Geode/utils/web.hpp>
#include <arc/future/Future.hpp>
#include <asp/fs/fs.hpp>
#include <asp/time/Duration.hpp>

#include <algorithm>
#include <cctype>

#include "Async.hpp"
#include "NongManager.hpp"

using namespace geode::prelude;

namespace nong {

std::string extensionFromUrl(std::string const& url) {
    std::string path = url.substr(0, url.find_first_of("?#"));
    auto slash = path.find_last_of('/');
    if (slash != std::string::npos) path = path.substr(slash + 1);
    auto dot = path.find_last_of('.');
    if (dot != std::string::npos) {
        std::string ext = path.substr(dot + 1);
        std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return std::tolower(c); });
        if (NongManager::isSupportedExtension(ext)) return ext;
    }
    return "mp3";
}

namespace {

arc::Future<Result<asp::fs::Path>> runDownload(
    std::string url, asp::fs::Path dest, int timeout, std::shared_ptr<DownloadProgress> progress
) {
    auto response = co_await web::WebRequest()
        .timeout(asp::time::Duration::fromSecs(timeout))
        .onProgress([progress](web::WebProgress const& p) {
            progress->value = p.downloadProgress().value_or(0.f);
        })
        .get(url);

    if (!response.ok()) {
        co_return Err(fmt::format("Download failed (HTTP {})", response.code()));
    }
    if (auto res = response.into(dest); !res) {
        co_return Err(fmt::format("Could not save the song: {}", res.unwrapErr()));
    }
    co_return Ok(dest);
}

}  // namespace

void downloadSong(
    std::string url, std::shared_ptr<DownloadProgress> progress,
    std::function<void(Result<asp::fs::Path>)> done
) {
    auto dir = NongManager::get().pendingDir();
    (void)asp::fs::createDirAll(dir);
    auto dest = dir / fmt::format("{}.{}", makeId(), extensionFromUrl(url));

    int timeout = static_cast<int>(Mod::get()->getSettingValue<int64_t>("download-timeout"));
    runAsync<Result<asp::fs::Path>>(
        runDownload(std::move(url), dest, std::max(timeout, 30), std::move(progress)), std::move(done)
    );
}

}  // namespace nong
