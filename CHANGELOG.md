# Changelog

## [Unreleased]

- Optional `DiscogsToken` for the Discogs artwork lookup; sent only as an HTTPS `Authorization` header to `api.discogs.com`, never logged.

## [2.2.2] - 2026-12-13

- Recon-swarm hardening of the presence pipeline (PR #23): Discord IPC, album art, local art and cover publishing hardened for security and correctness; CI builds both architectures with the docs gate on every PR.

## [2.2.1] - 2026-11-17

- Published AIMP x64 plugin: artist, track, playback state and matched artwork on a Discord profile, configured through AIMP's ini file; shipped under the fixed `aimp-discord-presence` release tag.
