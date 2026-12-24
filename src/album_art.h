//  Copyright (c) 2024 Exle
//
//  Permission is hereby granted, free of charge, to any person obtaining a
//  copy of this software and associated documentation files (the "Software"),
//  to deal in the Software without restriction, including without limitation
//  the rights to use, copy, modify, merge, publish, distribute, sublicense,
//  and/or sell copies of the Software, and to permit persons to whom the
//  Software is furnished to do so, subject to the following conditions:
//
//  The above copyright notice and this permission notice shall be included in
//  all copies or substantial portions of the Software.
//
//  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
//  OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
//  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
//  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
//  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
//  FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
//  DEALINGS IN THE SOFTWARE.

#ifndef AIMPDISCORDPRESENCE_SRC_ALBUM_ART_H_
#define AIMPDISCORDPRESENCE_SRC_ALBUM_ART_H_

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace AlbumArt {

constexpr size_t kMaxUrlLength = 300;

constexpr const char* kUserAgent =
    "AIMP-Discord-Presence/2.2.2 (https://github.com/nathwn12/aimp-discord-presence)";

enum class Provider {
  kNone = 0,
  kDeezer,
  kItunes,
  kMusicBrainz,
  kMusicBrainzRelease,
  kWikipedia,
  kDiscogs,
};

std::string BuildAlbumKey(const std::string& artist, const std::string& album,
                          const std::string& file_path);

std::string UriEncodeUtf8(const std::string& utf8);

std::string ExtractJsonStringField(const std::string& json, const std::string& key);

std::string UpscaleItunesArtwork(const std::string& url);

std::string BuildDeezerSearchUrl(const std::string& artist, const std::string& album);
std::string BuildDeezerTrackSearchUrl(const std::string& artist,
                                      const std::string& track);
std::string BuildItunesSearchUrl(const std::string& artist, const std::string& album);
std::string BuildItunesSongSearchUrl(const std::string& artist,
                                     const std::string& track);
std::string BuildMusicBrainzReleaseGroupUrl(const std::string& artist,
                                            const std::string& album);
std::string BuildMusicBrainzReleaseSearchUrl(const std::string& artist,
                                             const std::string& album);
std::string BuildCoverArtArchiveUrl(const std::string& mbid);
std::string BuildCoverArtArchiveReleaseUrl(const std::string& mbid);
std::string BuildDiscogsSearchUrl(const std::string& artist, const std::string& album);
std::string BuildDiscogsAuthorizationHeader(const std::string& token);
std::string BuildDiscogsReleaseUrl(const std::string& release_id);
std::string BuildWikipediaSearchUrl(const std::string& artist, const std::string& album);

std::string ExtractArtworkUrl(const std::string& body, Provider provider);

std::string ExtractMusicBrainzReleaseGroupId(const std::string& body);
std::string ExtractMusicBrainzReleaseId(const std::string& body);
std::string ExtractDiscogsReleaseId(const std::string& body);
std::string ExtractDeezerTrackAlbumTitle(const std::string& body);
std::string ExtractItunesAlbumTitle(const std::string& body);
std::string ExtractWikipediaPageTitle(const std::string& body);
std::string ExtractWikipediaThumbnailUrl(const std::string& body);
std::string ExtractDiscogsImageUrl(const std::string& body);

bool MetadataMatches(const std::string& expected, const std::string& candidate);

bool SearchResultMatches(const std::string& body, Provider provider,
                         const std::string& artist, const std::string& album);

bool DeezerTrackResultMatches(const std::string& body, const std::string& artist,
                              const std::string& track);
bool ItunesSongResultMatches(const std::string& body, const std::string& artist,
                             const std::string& track);

struct ProviderControl {
  std::mutex mutex;
  std::condition_variable cv;
  int active_tasks = 0;
  int active_reapers = 0;
  std::atomic<bool> sealed{false};
};

class Resolver {
 public:
  using Callback = std::function<void(const std::string& artist,
                                      const std::string& album,
                                      const std::string& file_path,
                                      const std::string& url)>;

  Resolver();
  ~Resolver();

  Resolver(const Resolver&) = delete;
  Resolver& operator=(const Resolver&) = delete;

  void SetOnlineEnabled(bool enabled);

  // Optional Discogs personal access token (UTF-8). Empty or invalid keeps
  // the Discogs provider out of the chain; the value is never logged.
  void SetDiscogsToken(std::string token);

  void SetCallback(Callback callback);

  using Logger = std::function<void(const std::string&)>;
  void SetLogger(Logger logger);

  void Request(const std::string& artist, const std::string& album,
               const std::string& file_path, const std::string& track = std::string());

  std::string Lookup(const std::string& artist, const std::string& album,
                     const std::string& file_path,
                     const std::string& track = std::string());

  std::string LookupFromProvider(Provider provider, const std::string& artist,
                                 const std::string& album, bool* answered);

  std::string ResolveAlbumTitle(const std::string& artist, const std::string& track);

  void Shutdown();

 private:
  void WorkerMain();
  std::string LookupUncached(const std::string& artist, const std::string& album,
                             const std::string& track, bool* definitive,
                             uint64_t generation);
  std::string LookupWithGeneration(const std::string& artist, const std::string& album,
                                   const std::string& file_path, const std::string& track,
                                   uint64_t generation);
  std::string LookupFromProviderInternal(Provider provider, const std::string& artist,
                                         const std::string& album, bool* answered,
                                         uint64_t generation);
  std::string ResolveAlbumTitleInternal(const std::string& artist, const std::string& track,
                                        uint64_t generation);
  bool GenerationCurrent(uint64_t generation);
  void Log(const std::string& line);
  void LogOutcome(const std::string& artist, const std::string& album,
                  const std::string& url);
  void WaitForMusicBrainzSlot();
  void WaitForDiscogsSlot();
  bool TakeCached(const std::string& key, std::string* url);
  void StoreCached(const std::string& key, const std::string& url);

  std::thread worker_;

  std::mutex mutex_;
  std::condition_variable wake_;
  std::atomic<bool> stopping_{false};
  bool online_ = true;
  std::string discogs_token_;

  bool has_request_ = false;
  uint64_t generation_ = 0;
  std::string request_artist_;
  std::string request_album_;
  std::string request_file_path_;
  std::string request_track_;

  Callback callback_;
  Logger logger_;

  std::unordered_map<std::string, std::string> cache_;
  std::deque<std::string> cache_order_;

  std::mutex gate_mutex_;
  std::chrono::steady_clock::time_point last_musicbrainz_request_{};
  std::chrono::steady_clock::time_point last_discogs_request_{};

  struct ReapEntry {
    ReapEntry(std::thread value, std::shared_ptr<std::atomic<bool>> flag)
        : thread(std::move(value)), done(std::move(flag)) {}
    std::thread thread;
    std::shared_ptr<std::atomic<bool>> done;
  };

  std::shared_ptr<ProviderControl> control_ = std::make_shared<ProviderControl>();
  std::mutex reap_threads_mutex_;
  std::vector<ReapEntry> reap_threads_;
  std::mutex shutdown_mutex_;

  static constexpr size_t kMaxCacheEntries = 200;
};

}

#endif
