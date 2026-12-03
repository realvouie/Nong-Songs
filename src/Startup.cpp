// Main-menu startup checks:
//  1. Jukebox handoff: if Jukebox supports this device, offer to switch to it; once it is
//     installed Nong Songs goes dormant on its own, and wakes back up if Jukebox goes away.
//  2. Auto-updater: checks the latest GitHub release and installs it on request.

#include "Startup.hpp"

#include <Geode/Geode.hpp>
#include <Geode/loader/Dirs.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/MDPopup.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/web.hpp>
#include <asp/fs/fs.hpp>
#include <asp/time/Duration.hpp>

#include <charconv>
#include <memory>

#include "Async.hpp"
#include "Download.hpp"
#include "NongManager.hpp"

using namespace geode::prelude;

namespace nong {

namespace {

bool g_checkedThisSession = false;

// The binary every update must contain for the platform we are running on.
std::string platformBinaryName() {
    std::string id = Mod::get()->getID();
#if defined(GEODE_IS_WINDOWS)
    return id + ".dll";
#elif defined(GEODE_IS_IOS)
    return id + ".ios.dylib";
#elif defined(GEODE_IS_MACOS)
    return id + ".dylib";
#elif defined(GEODE_IS_ANDROID64)
    return id + ".android64.so";
#elif defined(GEODE_IS_ANDROID32)
    return id + ".android32.so";
#else
    return id;
#endif
}

// What to tell people after something new was installed.
std::string restartHint() {
#ifdef GEODE_IS_IOS
    return "Close Geometry Dash and open it again <cy>from the Geode launcher</c> so it can sign the new files.";
#else
    return "Restart Geometry Dash to finish.";
#endif
}

void offerRestart(std::string const& title, std::string const& message) {
#ifdef GEODE_IS_IOS
    // An in-game restart skips the launcher, which must sign new binaries on iPhone.
    FLAlertLayer::create(title.c_str(), message + "\n\n" + restartHint(), "OK")->show();
#else
    createQuickPopup(title.c_str(), message + "\n\n" + restartHint(), "Later", "Restart", [](auto, bool restart) {
        if (restart) game::restart(true);
    });
#endif
}

struct SemVer {
    int major = 0, minor = 0, patch = 0;
    bool valid = false;
};

SemVer parseSemVer(std::string_view str) {
    SemVer v;
    if (!str.empty() && (str.front() == 'v' || str.front() == 'V')) str.remove_prefix(1);
    int* parts[] = {&v.major, &v.minor, &v.patch};
    for (int i = 0; i < 3; i++) {
        auto [ptr, ec] = std::from_chars(str.data(), str.data() + str.size(), *parts[i]);
        if (ec != std::errc()) return v;
        str.remove_prefix(ptr - str.data());
        if (i < 2) {
            if (str.empty() || str.front() != '.') return v;
            str.remove_prefix(1);
        }
    }
    v.valid = true;
    return v;
}

bool isNewer(SemVer const& a, SemVer const& b) {
    if (a.major != b.major) return a.major > b.major;
    if (a.minor != b.minor) return a.minor > b.minor;
    return a.patch > b.patch;
}

struct HttpResult {
    bool ok = false;
    int code = 0;
    std::string body;
};

arc::Future<HttpResult> httpGet(std::string url) {
    auto response = co_await web::WebRequest()
        .userAgent("Nong-Songs-Updater")
        .header("Accept", "application/json")
        .timeout(asp::time::Duration::fromSecs(20))
        .get(url);
    HttpResult result;
    result.ok = response.ok();
    result.code = response.code();
    if (auto str = response.string()) result.body = std::move(str).unwrap();
    co_return result;
}

// ------------------------------------------------------------------ What's new

void showWhatsNew(std::function<void()> next) {
    std::string current = currentVersionString();
    std::string last = Mod::get()->getSavedValue<std::string>("last-seen-version", "");
    Mod::get()->setSavedValue("last-seen-version", current);

    // v1.0.0 didn't record a version, so an existing song list means this is an update.
    bool upgradedFromOld = last.empty() && asp::fs::exists(NongManager::get().rootDir() / "nongs.json");
    if (last == current || (last.empty() && !upgradedFromOld)) return next();

    std::string notes = changelogFor(current);
    if (notes.empty()) return next();

    MDPopup::create(fmt::format("What's new in {}", current), notes, "Nice!", nullptr, [next](bool) {
        next();
    })->show();
}

// ------------------------------------------------------------------ Jukebox handoff

void checkJukebox(std::function<void()> next) {
    auto* loader = Loader::get();

    if (loader->isModLoaded(JUKEBOX_ID)) {
        if (!Mod::get()->getSavedValue<bool>("told-jukebox-active", false)) {
            Mod::get()->setSavedValue("told-jukebox-active", true);
            FLAlertLayer::create(
                "Nong Songs",
                "<cg>Jukebox</c> is installed, so Nong Songs has switched itself off to avoid conflicts.\n\n"
                "If you remove or disable Jukebox, Nong Songs turns itself back on. Your NONGs stay saved.",
                "OK"
            )->show();
        }
        return next();
    }
    Mod::get()->setSavedValue("told-jukebox-active", false);

    // Installed but switched off on purpose: respect that and stay active.
    if (loader->isModInstalled(JUKEBOX_ID) || !Mod::get()->getSettingValue<bool>("jukebox-check")) {
        return next();
    }

    // Ask the Geode index whether Jukebox has a version for this platform, GD and Geode version.
    std::string url = fmt::format(
        "https://api.geode-sdk.org/v1/mods/updates?ids={}&platform={}&gd={}&geode={}", JUKEBOX_ID,
        GEODE_PLATFORM_SHORT_IDENTIFIER, GEODE_GD_VERSION_STRING,
        fmt::format("{}.{}.{}", loader->getVersion().getMajor(), loader->getVersion().getMinor(),
                    loader->getVersion().getPatch())
    );

    runAsync<HttpResult>(httpGet(url), [next](HttpResult result) {
        if (!result.ok) {
            log::warn("Jukebox availability check failed (HTTP {})", result.code);
            return next();
        }
        auto json = matjson::parse(result.body);
        if (!json) return next();

        // v5+ servers answer {payload: {updates: [...]}}; older ones {payload: [...]}
        auto const& payload = json.unwrap()["payload"];
        auto const& updates = payload.isArray() ? payload : payload["updates"];
        std::string version;
        for (auto const& u : updates) {
            if (u["id"].asString().unwrapOr("") == JUKEBOX_ID) version = u["version"].asString().unwrapOr("");
        }
        if (version.empty()) {
            log::info("Jukebox is not available for {} yet", GEODE_PLATFORM_SHORT_IDENTIFIER);
            return next();
        }
        if (Mod::get()->getSavedValue<std::string>("jukebox-offer-dismissed") == version) return next();

        createQuickPopup(
            "Jukebox is here!",
            fmt::format(
                "<cg>Jukebox {}</c> now supports your device.\n\nSwitch to it? Once it's installed, "
                "Nong Songs turns itself off automatically (and back on if you ever remove Jukebox).",
                version
            ),
            "Not now", "Switch",
            [next, version](auto, bool yes) {
                if (!yes) {
                    Mod::get()->setSavedValue("jukebox-offer-dismissed", version);
                    return next();
                }
                // Geode's own mod page installs it, along with anything it depends on.
                (void)openInfoPopup(std::string(JUKEBOX_ID));
                Notification::create("Tap Install, then " + std::string(
#ifdef GEODE_IS_IOS
                    "reopen GD from the Geode launcher"
#else
                    "restart GD"
#endif
                ), NotificationIcon::Info, 4.f)->show();
                // Don't stack the updater prompt on top of the install page.
            }
        );
    });
}

// ------------------------------------------------------------------ GitHub auto-updater

bool looksLikeValidPackage(std::vector<uint8_t> const& data) {
    // A .geode is a zip; its file names sit uncompressed in the zip directory, so we can
    // check it carries our mod.json id and a binary for this platform without unzipping.
    if (data.size() < 1024 || data[0] != 'P' || data[1] != 'K') return false;
    std::string_view view(reinterpret_cast<char const*>(data.data()), data.size());
    return view.find(platformBinaryName()) != std::string_view::npos &&
           view.find("mod.json") != std::string_view::npos;
}

void installUpdate(std::string const& url, std::string const& version) {
    auto note = Notification::create(fmt::format("Downloading Nong Songs {}...", version), NotificationIcon::Loading, 0.f);
    note->show();
    Ref<Notification> noteRef = note;

    downloadSong(url, std::make_shared<DownloadProgress>(), [noteRef, version](Result<asp::fs::Path> result) {
        noteRef->hide();
        if (!result) {
            FLAlertLayer::create("Update failed", result.unwrapErr(), "OK")->show();
            return;
        }
        auto downloaded = result.unwrap();
        auto bytes = asp::fs::read(downloaded);
        if (!bytes || !looksLikeValidPackage(bytes.unwrap())) {
            (void)asp::fs::removeFile(downloaded);
            FLAlertLayer::create(
                "Update failed",
                "The downloaded update doesn't contain a build for this device. Try again later.", "OK"
            )->show();
            return;
        }

        auto target = Mod::get()->getPackagePath();
        if (target.empty()) target = dirs::getModsDir() / (Mod::get()->getID() + std::string(".geode"));
        if (auto r = asp::fs::rename(downloaded, target); !r) {
            // rename can fail across folders; copy instead
            if (auto c = asp::fs::copy(downloaded, target); !c) {
                (void)asp::fs::removeFile(downloaded);
                FLAlertLayer::create("Update failed", fmt::format("Could not install: {}", c.unwrapErr().message()), "OK")->show();
                return;
            }
            (void)asp::fs::removeFile(downloaded);
        }
#ifdef GEODE_IS_IOS
        // Same as Geode's own installer: put the new binary where the iPhone launcher looks,
        // so it gets signed automatically on the next launch (no Force Resign needed).
        if (auto unzip = file::Unzip::create(target)) {
            auto zip = std::move(unzip).unwrap();
            if (auto bin = zip.extract(platformBinaryName())) {
                auto dir = dirs::getModRuntimeDir() / "binaries";
                (void)asp::fs::createDirAll(dir);
                auto bytes = std::move(bin).unwrap();
                if (auto w = asp::fs::write(dir / platformBinaryName(), std::span<uint8_t const>(bytes.data(), bytes.size())); !w) {
                    log::warn("Could not stage the new binary for signing: {}", w.unwrapErr().message());
                }
            }
        }
#endif
        offerRestart("Updated!", fmt::format("Nong Songs <cg>{}</c> is installed.", version));
    });
}

void checkGitHub() {
    if (!Mod::get()->getSettingValue<bool>("auto-update")) return;

    std::string url = fmt::format("https://api.github.com/repos/{}/releases/latest", GITHUB_REPO);
    runAsync<HttpResult>(httpGet(url), [](HttpResult result) {
        if (!result.ok) {
            log::warn("Update check failed (HTTP {})", result.code);
            return;
        }
        auto parsed = matjson::parse(result.body);
        if (!parsed) return;
        auto json = std::move(parsed).unwrap();

        std::string tag = json["tag_name"].asString().unwrapOr("");
        auto latest = parseSemVer(tag);
        auto ours = Mod::get()->getVersion();
        SemVer current{static_cast<int>(ours.getMajor()), static_cast<int>(ours.getMinor()), static_cast<int>(ours.getPatch()), true};
        if (!latest.valid || !isNewer(latest, current)) return;
        if (Mod::get()->getSavedValue<std::string>("skipped-update") == tag) return;

        // Prefer the asset named after our mod id, else any .geode in the release.
        std::string assetUrl;
        std::string wanted = Mod::get()->getID() + std::string(".geode");
        for (auto const& asset : json["assets"]) {
            std::string name = asset["name"].asString().unwrapOr("");
            std::string link = asset["browser_download_url"].asString().unwrapOr("");
            if (name == wanted) {
                assetUrl = link;
                break;
            }
            if (assetUrl.empty() && name.ends_with(".geode")) assetUrl = link;
        }
        if (assetUrl.empty()) return;

        // The release notes are the changelog section for that version (see the release workflow).
        std::string notes = json["body"].asString().unwrapOr("");
        if (notes.size() > 1500) notes = notes.substr(0, 1500) + "...";
        if (notes.empty()) notes = "No changelog for this version.";
        MDPopup::create(
            fmt::format("Nong Songs {} is out", tag),
            fmt::format("You have **v{}.{}.{}**.\n\n{}", current.major, current.minor, current.patch, notes),
            "Skip", "Update",
            [assetUrl, tag](bool update) {
                if (!update) {
                    Mod::get()->setSavedValue("skipped-update", tag);
                    return;
                }
                installUpdate(assetUrl, tag);
            }
        )->show();
    });
}

}  // namespace

std::string currentVersionString() {
    auto v = Mod::get()->getVersion();
    return fmt::format("v{}.{}.{}", v.getMajor(), v.getMinor(), v.getPatch());
}

std::string changelogFor(std::string const& version) {
    auto const& changelog = Mod::get()->getMetadata().getChangelog();
    if (!changelog) return "";
    if (version.empty()) return *changelog;

    // Collect the lines under "## v1.1.0" up to the next heading of that level or higher.
    std::string out;
    bool inSection = false;
    size_t pos = 0;
    std::string const& text = *changelog;
    while (pos <= text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        pos = end + 1;

        bool heading = line.starts_with("# ") || line.starts_with("## ");
        if (heading) {
            if (inSection) break;
            std::string title = line.substr(line.find(' ') + 1);
            inSection = title == version || "v" + title == version;
            continue;
        }
        if (inSection) out += line + "\n";
    }
    auto first = out.find_first_not_of(" \n");
    return first == std::string::npos ? "" : out.substr(first);
}

void showChangelog() {
    std::string text = changelogFor("");
    if (text.empty()) text = "No changelog found.";
    // Drop the top "# Changelog" title, the popup already has one.
    if (text.starts_with("# Changelog")) text = text.substr(text.find('\n') + 1);
    MDPopup::create("Nong Songs changelog", text, "OK")->show();
}

bool isDormant() {
    return Loader::get()->isModLoaded(JUKEBOX_ID);
}

void runStartupChecks() {
    if (g_checkedThisSession) return;
    g_checkedThisSession = true;
    // One popup at a time: what's new, then Jukebox, then the updater.
    showWhatsNew([] {
        checkJukebox([] {
            // No point updating a mod that is about to switch itself off.
            if (!isDormant()) checkGitHub();
        });
    });
}

}  // namespace nong

class $modify(NSStartupMenu, MenuLayer) {
    bool init() override {
        if (!MenuLayer::init()) return false;
        nong::runStartupChecks();
        return true;
    }
};
