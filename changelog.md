# Changelog

## v1.2.0
**Brand new Nong Songs menu**
- Everything is now in one big menu with four tabs:
  - **This Song**: the original song and all your NONGs for it, plus **Add File** and **Add Link**.
  - **Catalog**: every song in the library, with a search box.
  - **Search**: songs made for this song ID from the library and Song File Hub.
  - **My Songs**: every NONG on your device, for any level, with Use and Delete.
- Bigger, easier-to-tap buttons sized for iPhone screens.
- The song that's playing is highlighted green with a check mark and labeled **Playing**.

**Fixes**
- The Nong Songs button on a level's song box now sits next to the song title instead of on top of it, and stays in place when the song changes.
- Add Link: the link box and the Paste button no longer overlap, and long links can be typed.
- Fixed possible crashes from missing button textures and from buttons inside lists.
- The song box only updates when it's still showing the same song.
- Catalog and Search show clear loading, empty and error states, with a Reload button.

## v1.1.6
- **Main levels**: swap the songs of RobTop's main levels (Stereo Madness, Back On Track...). Tap the new pink music button on the right side of the level select screen to pick a NONG for the level that's showing.

## v1.1.5
- **Catalog fixed for real**: it now loads only your song library (a tiny file) instead of waiting for every song index, so it opens in a second or two. Old saved settings and old library links can't break it anymore.
- The Catalog remembers the last list, so it still works offline (marked "offline - saved list").
- Clear error message and a refresh button when the library can't be reached.
- New look for the song lists: rounded rows, and the song that's playing is highlighted green with a check mark.
- Each NONG shows where it came from (Your file, Link, Search or Catalog) and its start time.
- Friendlier messages when a list is empty.

## v1.1.4
- New mod icon.
- Fixed start offsets sometimes being ignored when a song started playing.
- **Search** now shows "Got it" for songs you already downloaded and updates the list right after a download.
- **Add Link**: the song name is now optional; it's taken from the link's file name if you leave it blank.
- Failed downloads no longer leave stray files behind.
- iPhone: updates installed from the update popup are signed automatically by the Geode launcher, so you no longer need **Force Resign**.

## v1.1.3
- Fixed the **Catalog** and the song library not loading.

## v1.1.2
- Same features as v1.1.1 (update release).

## v1.1.1
- Same features as v1.1.0, published on GitHub so the auto-updater can deliver it to iPhone.

## v1.1.0
- **Catalog**: browse every song in Vouie's song library, search by name or artist, and download with one tap. **Get** sets a song up for the levels it was made for; **Use here** puts it on the song you're looking at.
- **Song library**: Search now checks Vouie's own song library first, then Song File Hub.
- **Auto-updater**: Nong Songs checks GitHub for new versions when the game starts and offers to install them (can be turned off in the mod settings).
- **Jukebox handoff**: when Jukebox supports your device, Nong Songs offers to switch. While Jukebox is installed and enabled, Nong Songs turns itself off; it turns back on by itself if Jukebox is removed or disabled.
- **What's new** popup after updating, showing this changelog.
- Fixed the Windows build failing in newer Visual Studio versions.

## v1.0.0
- First release.
- Swap any level's song for your own NONG: add a file from your device (the Files app on iPhone), paste a direct download link, or search Song File Hub by song ID.
- Works for Newgrounds / library songs and RobTop's official songs.
- Switch between NONGs and the original song at any time, with an optional start offset per song.
- Works on iPhone (including JIT-less Geode), Windows, Mac and Android.
