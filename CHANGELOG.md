# Changelog

## [Unreleased]

### Added

- Optional `DiscogsToken` personal access token for the Discogs artwork
  lookup. Discogs now rejects unauthenticated API calls, so the Discogs tier
  is skipped when the token is empty or invalid. The token is sent only as an
  `Authorization` header over HTTPS to `api.discogs.com` and is never logged.
  All other online providers remain keyless.

## [2.2.2] - 2026-12-13

The recon-swarm hardening pass over the presence pipeline (PR #23): Discord
IPC, album art, local art and cover publishing hardened for security and
correctness, with efficiency improvements on the presence hot paths. The
version identity is 2.2.2, stamped from src/product.version (the sole source).

### Changed

- Album-art and cover-publisher coverage added, and the test builds link
  user32.
- The fleet checkup workflow is removed. CI builds both architectures and
  runs the CTest suite, with the docs gate on every pull request.
- CI actions updated: checkout 7.0.1, setup-node 7.2.0 and
  lychee-action 2.9.0.

### Fixed

- Stale cover and local-art state is reset on load, so a previous session
  cannot leak into the next one.

## [2.2.1] - 2026-11-17

The published AIMP x64 plugin: the artist, track, playback state and matched
artwork on a Discord profile, configured through AIMP's ini file. The version
identity is 2.2.1, stamped from src/product.version (the sole source) and
marked by the v2.2.1 Git tag. The downloadable release is the existing GitHub
Release published under the legacy tag aimp-discord-presence, which resolves
to the same commit; published tags and release assets are immutable and are
not renamed or republished.

### Changed

- A newly selected track waits for its artwork or a short deadline before its
  card is published, so an empty placeholder never reaches Discord.
- Cover lookup learns how long a match takes in that session, caps repeated
  skips and releases a miss early instead of holding a stale card.
- Presence updates budget their ticks against whether a card was actually
  applied, so a ready-but-unapplied update is no longer counted as delivered.

### Licence

- This is a fork of Exle/aimp-discord-presence. Its MIT notice is in LICENSE.
