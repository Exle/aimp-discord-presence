> Fork of [Exle/aimp-discord-presence](https://github.com/Exle/aimp-discord-presence).
> This fork publishes the fixed `aimp-discord-presence` release described below and keeps it maintained (album-art, IPC and throttle hardening — see [CHANGELOG.md](CHANGELOG.md)).

# AIMP Discord Presence

[![CI](https://github.com/nathwn12/aimp-discord-presence/actions/workflows/cmake-single-platform.yml/badge.svg)](https://github.com/nathwn12/aimp-discord-presence/actions/workflows/cmake-single-platform.yml)

Shows what AIMP is playing — artist, track and matched album art — as a Discord Rich Presence.

![Presence preview](docs/preview/presence-preview.png)

## Install

1. Download `aimp_discordPresence.dll` from the [Releases page](https://github.com/nathwn12/aimp-discord-presence/releases) (always the fixed `aimp-discord-presence` release), or build it yourself — see [docs/BUILDING.md](docs/BUILDING.md).
2. Put the DLL in AIMP's plugin folder (`<AIMP install dir>\Plugins\aimp_discordPresence\`) or use **Settings ▸ Plugins ▸ Install**.
3. Enable the plugin in **Settings ▸ Plugins**, restart AIMP, and play a track.

Requirements: Windows x64, the 64-bit AIMP desktop build, and the Discord desktop app running with activity sharing on (**Settings ▸ Activity Privacy ▸ "Share your detected activities with others"**).

## Use

Play a track in AIMP. The Discord card updates on play, pause and track change. If no artwork matches, the card still shows the track without art.

Settings live in `Profile/AIMP.ini` under `[DiscordPresence]` (edit with AIMP closed; there is no settings window):

| Key | Default | Effect |
| --- | --- | --- |
| `UseAlbumArt` | `1` | Use album art as the large image. |
| `LocalCover` | `1` | Publish your local cover so Discord can fetch it. |
| `UseAlbumArtOnline` | `1` | Online artwork lookup (keyless except Discogs, which takes an optional `DiscogsToken`). |
| `CoverHost` | `auto` | `auto`, `drive` (your Google Drive) or `keyless` (anonymous hosts only). |
| `ThrottleMs` | `4000` | Floor between updates, under Discord's five-per-20-seconds cap. |
| `DebugLog` | unset | Write a log naming the art layers tried. |

Full setup, Drive instructions, privacy notes and troubleshooting: [docs/GUIDE.md](docs/GUIDE.md).

## Build

```powershell
git submodule update --init --recursive
cmake -B build -A x64 -DAUTOVERSIONING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## License

MIT — see [LICENSE](LICENSE). Fork of [Exle/aimp-discord-presence](https://github.com/Exle/aimp-discord-presence).

Status: experimental; interfaces may change.
