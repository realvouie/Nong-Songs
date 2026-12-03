#include <Geode/Geode.hpp>
#include <asp/fs/fs.hpp>

#include "NongManager.hpp"

using namespace geode::prelude;

$on_mod(Loaded) {
    // Load saved NONGs and clear leftovers from downloads/picks that were never finished.
    auto& mgr = nong::NongManager::get();
    (void)asp::fs::removeDirAll(mgr.pendingDir(), false);
}
