# Changelog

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
