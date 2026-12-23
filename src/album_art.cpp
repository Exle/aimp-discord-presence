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

#include "album_art.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <future>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

namespace AlbumArt {
namespace {

constexpr size_t kMaxResponseBytes = 512 * 1024;
constexpr int kTimeoutMilliseconds = 1500;

constexpr const char* kDeezerHost = "api.deezer.com";
constexpr const char* kItunesHost = "itunes.apple.com";
constexpr const char* kMusicBrainzHost = "musicbrainz.org";
constexpr const char* kCoverArtArchiveHost = "coverartarchive.org";
constexpr const char* kDiscogsHost = "api.discogs.com";
constexpr const char* kWikipediaHost = "en.wikipedia.org";

constexpr int kMusicBrainzIntervalMilliseconds = 1100;
constexpr int kDiscogsIntervalMilliseconds = 1100;

constexpr const char* kHexDigits = "0123456789ABCDEF";

bool IsUnreserved(unsigned char value) {
  if ((value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z') ||
      (value >= '0' && value <= '9')) {
    return true;
  }
  return value == '-' || value == '_' || value == '.' || value == '~';
}

std::wstring WidenUtf8(const std::string& utf8) {
  if (utf8.empty()) {
    return std::wstring();
  }
  const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(),
                                         static_cast<int>(utf8.size()), nullptr, 0);
  if (length <= 0) {
    return std::wstring();
  }
  std::wstring wide(static_cast<size_t>(length), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), wide.data(),
                      length);
  return wide;
}

void AppendUtf8Codepoint(std::string& output, unsigned int codepoint) {
  if (codepoint <= 0x7F) {
    output.push_back(static_cast<char>(codepoint));
  } else if (codepoint <= 0x7FF) {
    output.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
    output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
  } else if (codepoint <= 0xFFFF) {
    output.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
    output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
    output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
  } else {
    output.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
    output.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
    output.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
    output.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
  }
}

int HexValue(char value) {
  if (value >= '0' && value <= '9') {
    return value - '0';
  }
  if (value >= 'a' && value <= 'f') {
    return value - 'a' + 10;
  }
  if (value >= 'A' && value <= 'F') {
    return value - 'A' + 10;
  }
  return -1;
}

std::string DecodeJsonStringAt(const std::string& json, size_t position) {
  std::string decoded;

  for (size_t i = position; i < json.size(); ++i) {
    const char current = json[i];
    if (current == '"') {
      break;
    }
    if (current != '\\') {
      decoded.push_back(current);
      continue;
    }

    if (i + 1 >= json.size()) {
      break;
    }
    const char escape = json[++i];
    switch (escape) {
      case '"':
      case '\\':
      case '/':
        decoded.push_back(escape);
        break;
      case 'b':
        decoded.push_back('\b');
        break;
      case 'f':
        decoded.push_back('\f');
        break;
      case 'n':
        decoded.push_back('\n');
        break;
      case 'r':
        decoded.push_back('\r');
        break;
      case 't':
        decoded.push_back('\t');
        break;
      case 'u': {
        if (i + 4 >= json.size()) {
          break;
        }
        unsigned int codepoint = 0;
        bool valid = true;
        for (size_t digit = 0; digit < 4; ++digit) {
          const int value = HexValue(json[i + 1 + digit]);
          if (value < 0) {
            valid = false;
            break;
          }
          codepoint = (codepoint << 4) | static_cast<unsigned int>(value);
        }
        if (valid) {
          AppendUtf8Codepoint(decoded, codepoint);
        }
        i += 4;
        break;
      }
      default:
        decoded.push_back(escape);
        break;
    }
  }

  return decoded;
}

std::string ExtractFirstUsableUrl(const std::string& body, const std::string& key) {
  const std::string needle = "\"" + key + "\"";
  size_t search_from = 0;

  while (search_from < body.size()) {
    const size_t position = body.find(needle, search_from);
    if (position == std::string::npos) {
      return std::string();
    }
    search_from = position + needle.size();

    size_t cursor = search_from;
    while (cursor < body.size() && std::isspace(static_cast<unsigned char>(body[cursor])) != 0) {
      ++cursor;
    }
    if (cursor >= body.size() || body[cursor] != ':') {
      continue;
    }
    ++cursor;
    while (cursor < body.size() && std::isspace(static_cast<unsigned char>(body[cursor])) != 0) {
      ++cursor;
    }
    if (cursor >= body.size() || body[cursor] != '"') {
      continue;
    }

    const std::string value = DecodeJsonStringAt(body, cursor + 1);
    if (value.size() >= 8 && value.compare(0, 8, "https://") == 0 &&
        value.size() <= kMaxUrlLength) {
      return value;
    }
  }

  return std::string();
}

class WinHttpHandle {
 public:
  explicit WinHttpHandle(HINTERNET handle = nullptr) : handle_(handle) {}
  ~WinHttpHandle() {
    if (handle_ != nullptr) {
      WinHttpCloseHandle(handle_);
    }
  }

  WinHttpHandle(const WinHttpHandle&) = delete;
  WinHttpHandle& operator=(const WinHttpHandle&) = delete;
  WinHttpHandle(WinHttpHandle&& other) noexcept : handle_(other.handle_) {
    other.handle_ = nullptr;
  }
  WinHttpHandle& operator=(WinHttpHandle&& other) noexcept {
    if (this != &other) {
      if (handle_ != nullptr) {
        WinHttpCloseHandle(handle_);
      }
      handle_ = other.handle_;
      other.handle_ = nullptr;
    }
    return *this;
  }

  HINTERNET get() const { return handle_; }
  bool valid() const { return handle_ != nullptr; }

 private:
  HINTERNET handle_;
};

struct WinHttpSessionEntry {
  HINTERNET handle = nullptr;
  int references = 0;
  bool retired = false;
};

struct WinHttpSessionPool {
  std::mutex mutex;
  std::unordered_map<std::wstring, std::shared_ptr<WinHttpSessionEntry>> sessions;

  ~WinHttpSessionPool() {
    for (auto& found : sessions) {
      if (found.second != nullptr && found.second->handle != nullptr) {
        WinHttpCloseHandle(found.second->handle);
        found.second->handle = nullptr;
      }
    }
  }
};

WinHttpSessionPool& SessionPool() {
  static WinHttpSessionPool pool;
  return pool;
}

class WinHttpSessionLease {
 public:
  WinHttpSessionLease(std::shared_ptr<WinHttpSessionEntry> entry, std::wstring key,
                      bool reused)
      : entry_(std::move(entry)), key_(std::move(key)), reused_(reused) {}
  ~WinHttpSessionLease() { Release(); }

  WinHttpSessionLease(const WinHttpSessionLease&) = delete;
  WinHttpSessionLease& operator=(const WinHttpSessionLease&) = delete;
  WinHttpSessionLease(WinHttpSessionLease&& other) noexcept
      : entry_(std::move(other.entry_)),
        key_(std::move(other.key_)),
        reused_(other.reused_) {
    other.reused_ = false;
  }
  WinHttpSessionLease& operator=(WinHttpSessionLease&& other) noexcept {
    if (this != &other) {
      Release();
      entry_ = std::move(other.entry_);
      key_ = std::move(other.key_);
      reused_ = other.reused_;
      other.reused_ = false;
    }
    return *this;
  }

  HINTERNET get() const { return entry_ != nullptr ? entry_->handle : nullptr; }
  bool valid() const { return get() != nullptr; }
  bool reused() const { return reused_; }

  void Retire() {
    if (entry_ == nullptr) {
      return;
    }
    WinHttpSessionPool& pool = SessionPool();
    std::lock_guard<std::mutex> lock(pool.mutex);
    entry_->retired = true;
    const auto found = pool.sessions.find(key_);
    if (found != pool.sessions.end() && found->second == entry_) {
      pool.sessions.erase(found);
    }
  }

  void Release() {
    if (entry_ == nullptr) {
      return;
    }
    std::shared_ptr<WinHttpSessionEntry> entry = std::move(entry_);
    entry_.reset();
    key_.clear();
    WinHttpSessionPool& pool = SessionPool();
    std::lock_guard<std::mutex> lock(pool.mutex);
    entry->references -= 1;
    if (entry->retired && entry->references <= 0 && entry->handle != nullptr) {
      WinHttpCloseHandle(entry->handle);
      entry->handle = nullptr;
    }
  }

 private:
  std::shared_ptr<WinHttpSessionEntry> entry_;
  std::wstring key_;
  bool reused_;
};

WinHttpSessionLease AcquireSession(const std::wstring& host) {
  WinHttpSessionPool& pool = SessionPool();
  std::lock_guard<std::mutex> lock(pool.mutex);
  const auto found = pool.sessions.find(host);
  if (found != pool.sessions.end() && found->second->handle != nullptr) {
    found->second->references += 1;
    return WinHttpSessionLease(found->second, host, true);
  }
  std::shared_ptr<WinHttpSessionEntry> entry =
      std::make_shared<WinHttpSessionEntry>();
  entry->handle = WinHttpOpen(L"AIMP-Discord-Presence/2.0",
                              WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                              WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (entry->handle == nullptr) {
    return WinHttpSessionLease(nullptr, host, false);
  }
  WinHttpSetTimeouts(entry->handle, kTimeoutMilliseconds, kTimeoutMilliseconds,
                     kTimeoutMilliseconds, kTimeoutMilliseconds);
  entry->references = 1;
  pool.sessions[host] = entry;
  return WinHttpSessionLease(entry, host, false);
}

bool HttpRequest(const std::string& url, const wchar_t* method,
                 const std::string& user_agent, bool read_body, std::string* body,
                 int* status_code,
                 const std::string& extra_headers = std::string()) {
  if (body != nullptr) {
    body->clear();
  }
  if (status_code != nullptr) {
    *status_code = 0;
  }

  const std::wstring wide_url = WidenUtf8(url);
  if (wide_url.empty()) {
    return false;
  }

  URL_COMPONENTS components = {};
  components.dwStructSize = sizeof(components);
  wchar_t host[256] = {};
  wchar_t path[2048] = {};
  components.lpszHostName = host;
  components.dwHostNameLength = static_cast<DWORD>(std::size(host));
  components.lpszUrlPath = path;
  components.dwUrlPathLength = static_cast<DWORD>(std::size(path));

  if (!WinHttpCrackUrl(wide_url.c_str(), 0, 0, &components)) {
    return false;
  }

  const std::wstring host_key(host, components.dwHostNameLength);
  const DWORD flags = components.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;

  for (int attempt = 0; attempt < 2; ++attempt) {
    WinHttpSessionLease session = AcquireSession(host_key);
    if (!session.valid()) {
      return false;
    }
    const bool reused = session.reused();
    {
      WinHttpHandle connection(WinHttpConnect(session.get(), host, components.nPort, 0));
      if (connection.valid()) {
        WinHttpHandle request(
            WinHttpOpenRequest(connection.get(), method, path, nullptr,
                               WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
        if (request.valid()) {
          std::wstring header_block;
          if (!user_agent.empty()) {
            header_block = L"User-Agent: ";
            header_block += WidenUtf8(user_agent);
            header_block += L"\r\n";
          }
          if (!extra_headers.empty()) {
            header_block += WidenUtf8(extra_headers);
            header_block += L"\r\n";
          }
          if (WinHttpSendRequest(request.get(),
                                 header_block.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS
                                                      : header_block.c_str(),
                                 header_block.empty()
                                     ? 0
                                     : static_cast<DWORD>(header_block.size()),
                                 WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
              WinHttpReceiveResponse(request.get(), nullptr)) {
            DWORD status = 0;
            DWORD status_size = sizeof(status);
            if (WinHttpQueryHeaders(request.get(),
                                    WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size,
                                    WINHTTP_NO_HEADER_INDEX)) {
              if (status_code != nullptr) {
                *status_code = static_cast<int>(status);
              }
              if (status != 200) {
                return false;
              }
              if (!read_body) {
                return true;
              }
              std::string result;
              bool complete = false;
              for (;;) {
                DWORD available = 0;
                if (!WinHttpQueryDataAvailable(request.get(), &available)) {
                  break;
                }
                if (available == 0) {
                  complete = true;
                  break;
                }
                const DWORD chunk =
                    (std::min)(available,
                                 static_cast<DWORD>(kMaxResponseBytes - result.size()));
                std::string buffer(static_cast<size_t>(chunk), '\0');
                DWORD read = 0;
                if (!WinHttpReadData(request.get(), buffer.data(), chunk, &read) ||
                    read == 0) {
                  break;
                }
                result.append(buffer, 0, static_cast<size_t>(read));
                if (result.size() >= kMaxResponseBytes) {
                  complete = true;
                  break;
                }
              }
              if (complete && body != nullptr) {
                *body = std::move(result);
                return true;
              }
              if (complete && body == nullptr) {
                return true;
              }
            }
          }
        }
      }
    }
    if (reused && attempt == 0) {
      session.Retire();
      continue;
    }
    return false;
  }
  return false;
}

bool HttpGet(const std::string& url, std::string* body,
             const std::string& user_agent = std::string(),
             int* status_code = nullptr,
             const std::string& extra_headers = std::string()) {
  return HttpRequest(url, L"GET", user_agent, true, body, status_code, extra_headers);
}

bool HttpProbeExists(const std::string& url, const std::string& user_agent,
                     int* status_code) {
  int head_status = 0;
  (void)HttpRequest(url, L"HEAD", user_agent, false, nullptr, &head_status);
  if (head_status == 200) {
    if (status_code != nullptr) {
      *status_code = 200;
    }
    return true;
  }
  if (head_status == 404) {
    if (status_code != nullptr) {
      *status_code = 404;
    }
    return false;
  }
  int get_status = 0;
  const bool get_ok = HttpRequest(url, L"GET", user_agent, false, nullptr, &get_status);
  if (status_code != nullptr) {
    *status_code = get_status != 0 ? get_status : head_status;
  }
  return get_ok && get_status == 200;
}

}  // namespace

std::string BuildAlbumKey(const std::string& artist, const std::string& album,
                          const std::string& file_path) {
  if (!album.empty()) {
    return artist + "\n" + album;
  }
  return artist + "\n\n" + file_path;
}

std::string UriEncodeUtf8(const std::string& utf8) {
  std::string encoded;
  encoded.reserve(utf8.size() * 3);

  for (const char raw : utf8) {
    const unsigned char value = static_cast<unsigned char>(raw);
    if (IsUnreserved(value)) {
      encoded.push_back(static_cast<char>(value));
    } else {
      encoded.push_back('%');
      encoded.push_back(kHexDigits[(value >> 4) & 0x0F]);
      encoded.push_back(kHexDigits[value & 0x0F]);
    }
  }

  return encoded;
}

std::string ExtractJsonStringField(const std::string& json, const std::string& key) {
  const size_t position = json.find("\"" + key + "\"");
  if (position == std::string::npos) {
    return std::string();
  }

  size_t cursor = position + key.size() + 2;
  while (cursor < json.size() && std::isspace(static_cast<unsigned char>(json[cursor])) != 0) {
    ++cursor;
  }
  if (cursor >= json.size() || json[cursor] != ':') {
    return std::string();
  }
  ++cursor;
  while (cursor < json.size() && std::isspace(static_cast<unsigned char>(json[cursor])) != 0) {
    ++cursor;
  }
  if (cursor >= json.size() || json[cursor] != '"') {
    return std::string();
  }

  return DecodeJsonStringAt(json, cursor + 1);
}

std::string UpscaleItunesArtwork(const std::string& url) {
  const size_t marker = url.rfind("bb.");
  if (marker == std::string::npos) {
    return url;
  }

  size_t start = marker;
  while (start > 0) {
    const char previous = url[start - 1];
    if (std::isdigit(static_cast<unsigned char>(previous)) != 0 || previous == 'x') {
      --start;
    } else {
      break;
    }
  }

  if (start == marker || url[start] == 'x') {
    return url;
  }

  return url.substr(0, start) + "600x600bb." + url.substr(marker + 3);
}

namespace {

std::string NormalizeForMatch(const std::string& text) {
  const std::wstring wide = WidenUtf8(text);
  std::string normalized;
  normalized.reserve(text.size());
  bool separator_pending = false;
  size_t index = 0;
  while (index < wide.size()) {
    const wchar_t first = wide[index];
    size_t unit = 1;
    unsigned int codepoint = static_cast<unsigned int>(first);
    if (first >= 0xD800 && first <= 0xDBFF && index + 1 < wide.size()) {
      const wchar_t second = wide[index + 1];
      if (second >= 0xDC00 && second <= 0xDFFF) {
        unit = 2;
        codepoint = 0x10000u + ((static_cast<unsigned int>(first) - 0xD800u) << 10) +
                    (static_cast<unsigned int>(second) - 0xDC00u);
      }
    }
    bool keep = false;
    if (codepoint < 0x80) {
      keep = (codepoint >= '0' && codepoint <= '9') ||
             (codepoint >= 'a' && codepoint <= 'z') ||
             (codepoint >= 'A' && codepoint <= 'Z');
    } else {
      WORD flags = 0;
      if (GetStringTypeW(CT_CTYPE1, &wide[index], static_cast<int>(unit), &flags) != 0) {
        keep = (flags & (C1_ALPHA | C1_DIGIT)) != 0;
      }
    }
    if (!keep) {
      separator_pending = !normalized.empty();
      index += unit;
      continue;
    }
    if (separator_pending) {
      normalized.push_back(' ');
      separator_pending = false;
    }
    unsigned int lowered = codepoint;
    if (unit == 1) {
      wchar_t lowered_char = first;
      CharLowerBuffW(&lowered_char, 1);
      lowered = static_cast<unsigned int>(lowered_char);
    }
    AppendUtf8Codepoint(normalized, lowered);
    index += unit;
  }
  return normalized;
}

std::vector<std::string> SplitWords(const std::string& normalized) {
  std::vector<std::string> words;
  size_t start = 0;
  while (start < normalized.size()) {
    const size_t end = normalized.find(' ', start);
    if (end == std::string::npos) {
      words.push_back(normalized.substr(start));
      break;
    }
    words.push_back(normalized.substr(start, end - start));
    start = end + 1;
  }
  return words;
}

bool ExtractSearchHitIdentity(const std::string& body, Provider provider,
                              std::string* hit_artist, std::string* hit_album) {
  if (body.empty()) {
    return false;
  }

  if (provider == Provider::kDeezer) {
    *hit_album = ExtractJsonStringField(body, "title");
    const size_t artist_key = body.find("\"artist\"");
    *hit_artist = artist_key == std::string::npos
                      ? std::string()
                      : ExtractJsonStringField(body.substr(artist_key), "name");
    return !hit_artist->empty() && !hit_album->empty();
  }

  if (provider == Provider::kItunes) {
    *hit_artist = ExtractJsonStringField(body, "artistName");
    *hit_album = ExtractJsonStringField(body, "collectionName");
    return !hit_artist->empty() && !hit_album->empty();
  }

  if (provider == Provider::kMusicBrainz) {
    const size_t anchor = body.find("\"release-groups\"");
    if (anchor == std::string::npos) {
      return false;
    }
    const std::string release_group = body.substr(anchor);
    *hit_album = ExtractJsonStringField(release_group, "title");
    const size_t credit = release_group.find("\"artist-credit\"");
    *hit_artist = credit == std::string::npos
                      ? std::string()
                      : ExtractJsonStringField(release_group.substr(credit), "name");
    return !hit_artist->empty() && !hit_album->empty();
  }

  if (provider == Provider::kMusicBrainzRelease) {
    const size_t anchor = body.find("\"releases\"");
    if (anchor == std::string::npos) {
      return false;
    }
    const std::string release = body.substr(anchor);
    *hit_album = ExtractJsonStringField(release, "title");
    const size_t credit = release.find("\"artist-credit\"");
    *hit_artist = credit == std::string::npos
                      ? std::string()
                      : ExtractJsonStringField(release.substr(credit), "name");
    return !hit_artist->empty() && !hit_album->empty();
  }

  return false;
}

bool IsUuid(const std::string& value) {
  if (value.size() != 36) {
    return false;
  }
  for (size_t index = 0; index < value.size(); ++index) {
    const bool is_separator = index == 8 || index == 13 || index == 18 || index == 23;
    if (is_separator) {
      if (value[index] != '-') {
        return false;
      }
      continue;
    }
    if (HexValue(value[index]) < 0) {
      return false;
    }
  }
  return true;
}

bool IsAllDigits(const std::string& value) {
  if (value.empty()) {
    return false;
  }
  for (const char raw : value) {
    if (std::isdigit(static_cast<unsigned char>(raw)) == 0) {
      return false;
    }
  }
  return true;
}

}  // namespace

std::string BuildDeezerSearchUrl(const std::string& artist, const std::string& album) {
  const std::string terms = album.empty() ? artist : artist + " " + album;
  std::string url = "https://";
  url += kDeezerHost;
  url += "/search/album?q=";
  url += UriEncodeUtf8(terms);
  url += "&limit=1";
  return url;
}

std::string BuildDeezerTrackSearchUrl(const std::string& artist,
                                      const std::string& track) {
  if (artist.empty() || track.empty()) {
    return std::string();
  }
  const std::string query = "artist:\"" + artist + "\" track:\"" + track + "\"";
  std::string url = "https://";
  url += kDeezerHost;
  url += "/search/track?q=";
  url += UriEncodeUtf8(query);
  url += "&limit=1";
  return url;
}

std::string BuildItunesSearchUrl(const std::string& artist, const std::string& album) {
  const std::string terms = album.empty() ? artist : artist + " " + album;
  std::string url = "https://";
  url += kItunesHost;
  url += "/search?term=";
  url += UriEncodeUtf8(terms);
  url += "&media=music&limit=1";
  return url;
}

std::string BuildItunesSongSearchUrl(const std::string& artist,
                                     const std::string& track) {
  if (artist.empty() || track.empty()) {
    return std::string();
  }
  const std::string terms = artist + " " + track;
  std::string url = "https://";
  url += kItunesHost;
  url += "/search?term=";
  url += UriEncodeUtf8(terms);
  url += "&entity=song&limit=1";
  return url;
}

std::string BuildMusicBrainzReleaseGroupUrl(const std::string& artist,
                                            const std::string& album) {
  const auto escape_term = [](const std::string& term) {
    std::string escaped;
    escaped.reserve(term.size());
    for (const char current : term) {
      if (current == '\\' || current == '"') {
        escaped.push_back('\\');
      }
      escaped.push_back(current);
    }
    return escaped;
  };

  const std::string query =
      album.empty() ? "artist:\"" + escape_term(artist) + "\""
                    : "artist:\"" + escape_term(artist) + "\" AND releasegroup:\"" +
                          escape_term(album) + "\"";
  std::string url = "https://";
  url += kMusicBrainzHost;
  url += "/ws/2/release-group/?query=";
  url += UriEncodeUtf8(query);
  url += "&fmt=json&limit=1";
  return url;
}

std::string BuildMusicBrainzReleaseSearchUrl(const std::string& artist,
                                             const std::string& album) {
  const auto escape_term = [](const std::string& term) {
    std::string escaped;
    escaped.reserve(term.size());
    for (const char current : term) {
      if (current == '\\' || current == '"') {
        escaped.push_back('\\');
      }
      escaped.push_back(current);
    }
    return escaped;
  };

  const std::string query =
      album.empty() ? "artist:\"" + escape_term(artist) + "\""
                    : "release:\"" + escape_term(album) + "\" AND artist:\"" +
                          escape_term(artist) + "\"";
  std::string url = "https://";
  url += kMusicBrainzHost;
  url += "/ws/2/release/?query=";
  url += UriEncodeUtf8(query);
  url += "&fmt=json&limit=1";
  return url;
}

std::string BuildCoverArtArchiveUrl(const std::string& mbid) {
  if (!IsUuid(mbid)) {
    return std::string();
  }
  std::string url = "https://";
  url += kCoverArtArchiveHost;
  url += "/release-group/";
  url += mbid;
  url += "/front-500";
  return url;
}

std::string BuildCoverArtArchiveReleaseUrl(const std::string& mbid) {
  if (!IsUuid(mbid)) {
    return std::string();
  }
  std::string url = "https://";
  url += kCoverArtArchiveHost;
  url += "/release/";
  url += mbid;
  url += "/front-500";
  return url;
}

std::string BuildDiscogsSearchUrl(const std::string& artist, const std::string& album) {
  if (artist.empty() && album.empty()) {
    return std::string();
  }
  const std::string terms = album.empty() ? artist : artist + " " + album;
  std::string url = "https://";
  url += kDiscogsHost;
  url += "/database/search?q=";
  url += UriEncodeUtf8(terms);
  url += "&type=release&per_page=1";
  return url;
}

std::string BuildDiscogsAuthorizationHeader(const std::string& token) {
  size_t begin = 0;
  size_t end = token.size();
  while (begin < end &&
         std::isspace(static_cast<unsigned char>(token[begin])) != 0) {
    ++begin;
  }
  while (end > begin &&
         std::isspace(static_cast<unsigned char>(token[end - 1])) != 0) {
    --end;
  }
  if (begin == end) {
    return std::string();
  }
  for (size_t index = begin; index < end; ++index) {
    const unsigned char value = static_cast<unsigned char>(token[index]);
    const bool alnum = (value >= 'A' && value <= 'Z') ||
                       (value >= 'a' && value <= 'z') ||
                       (value >= '0' && value <= '9');
    if (!alnum) {
      return std::string();
    }
  }
  std::string header = "Authorization: Discogs token=";
  header.append(token, begin, end - begin);
  return header;
}

std::string BuildDiscogsReleaseUrl(const std::string& release_id) {
  if (!IsAllDigits(release_id)) {
    return std::string();
  }
  std::string url = "https://";
  url += kDiscogsHost;
  url += "/releases/";
  url += release_id;
  return url;
}

std::string BuildWikipediaSearchUrl(const std::string& artist, const std::string& album) {
  if (artist.empty() && album.empty()) {
    return std::string();
  }
  const std::string terms = album.empty() ? artist : artist + " " + album;
  std::string url = "https://";
  url += kWikipediaHost;
  url += "/w/api.php?action=query&format=json&generator=search&gsrsearch=";
  url += UriEncodeUtf8(terms);
  url += "&gsrlimit=1&prop=pageimages&pithumbsize=600&pilicense=any";
  return url;
}

std::string ExtractMusicBrainzReleaseGroupId(const std::string& body) {
  const size_t anchor = body.find("\"release-groups\"");
  if (anchor == std::string::npos) {
    return std::string();
  }
  return ExtractJsonStringField(body.substr(anchor), "id");
}

std::string ExtractMusicBrainzReleaseId(const std::string& body) {
  const size_t anchor = body.find("\"releases\"");
  if (anchor == std::string::npos) {
    return std::string();
  }
  return ExtractJsonStringField(body.substr(anchor), "id");
}

std::string ExtractDiscogsReleaseId(const std::string& body) {
  const size_t anchor = body.find("\"results\"");
  if (anchor == std::string::npos) {
    return std::string();
  }
  const std::string scoped = body.substr(anchor);
  const size_t key = scoped.find("\"id\"");
  if (key == std::string::npos) {
    return std::string();
  }
  size_t cursor = key + 4;
  while (cursor < scoped.size() &&
         std::isspace(static_cast<unsigned char>(scoped[cursor])) != 0) {
    ++cursor;
  }
  if (cursor >= scoped.size() || scoped[cursor] != ':') {
    return std::string();
  }
  ++cursor;
  while (cursor < scoped.size() &&
         std::isspace(static_cast<unsigned char>(scoped[cursor])) != 0) {
    ++cursor;
  }
  size_t end = cursor;
  while (end < scoped.size() && std::isdigit(static_cast<unsigned char>(scoped[end])) != 0) {
    ++end;
  }
  if (end == cursor) {
    return std::string();
  }
  return scoped.substr(cursor, end - cursor);
}

std::string ExtractDeezerTrackAlbumTitle(const std::string& body) {
  const size_t anchor = body.find("\"album\"");
  if (anchor == std::string::npos) {
    return std::string();
  }
  return ExtractJsonStringField(body.substr(anchor), "title");
}

std::string ExtractItunesAlbumTitle(const std::string& body) {
  return ExtractJsonStringField(body, "collectionName");
}

std::string ExtractWikipediaPageTitle(const std::string& body) {
  const size_t anchor = body.find("\"pages\"");
  if (anchor == std::string::npos) {
    return std::string();
  }
  return ExtractJsonStringField(body.substr(anchor), "title");
}

std::string ExtractWikipediaThumbnailUrl(const std::string& body) {
  const size_t anchor = body.find("\"thumbnail\"");
  if (anchor == std::string::npos) {
    return std::string();
  }
  const std::string url = ExtractJsonStringField(body.substr(anchor), "source");
  if (url.size() >= 8 && url.compare(0, 8, "https://") == 0 && url.size() <= kMaxUrlLength) {
    return url;
  }
  return std::string();
}

std::string ExtractDiscogsImageUrl(const std::string& body) {
  const size_t anchor = body.find("\"images\"");
  const std::string scoped = anchor == std::string::npos ? body : body.substr(anchor);
  return ExtractFirstUsableUrl(scoped, "uri");
}

bool MetadataMatches(const std::string& expected, const std::string& candidate) {
  const std::string normalized_expected = NormalizeForMatch(expected);
  const std::string normalized_candidate = NormalizeForMatch(candidate);
  if (normalized_candidate.empty()) {
    return false;
  }
  if (normalized_expected.empty()) {
    return true;
  }
  if (normalized_expected == normalized_candidate) {
    return true;
  }

  const std::vector<std::string> expected_words = SplitWords(normalized_expected);
  const std::vector<std::string> candidate_words = SplitWords(normalized_candidate);
  const std::vector<std::string>& short_words =
      expected_words.size() <= candidate_words.size() ? expected_words : candidate_words;
  const std::vector<std::string>& long_words =
      expected_words.size() <= candidate_words.size() ? candidate_words : expected_words;

  for (size_t index = 0; index < short_words.size(); ++index) {
    if (short_words[index] != long_words[index]) {
      return false;
    }
  }
  return true;
}

bool SearchResultMatches(const std::string& body, Provider provider,
                         const std::string& artist, const std::string& album) {
  if (provider == Provider::kWikipedia) {
    const std::string hit_title = ExtractWikipediaPageTitle(body);
    if (hit_title.empty()) {
      return false;
    }
    const std::string expected = album.empty() ? artist : album;
    return MetadataMatches(expected, hit_title);
  }

  if (provider == Provider::kDiscogs) {
    const size_t anchor = body.find("\"results\"");
    if (anchor == std::string::npos) {
      return false;
    }
    const std::string hit_title =
        ExtractJsonStringField(body.substr(anchor), "title");
    if (hit_title.empty()) {
      return false;
    }
    const std::string expected = album.empty() ? artist : artist + " " + album;
    return MetadataMatches(expected, hit_title);
  }

  std::string hit_artist;
  std::string hit_album;
  if (!ExtractSearchHitIdentity(body, provider, &hit_artist, &hit_album)) {
    return false;
  }
  return MetadataMatches(artist, hit_artist) && MetadataMatches(album, hit_album);
}

bool DeezerTrackResultMatches(const std::string& body, const std::string& artist,
                              const std::string& track) {
  if (artist.empty() || track.empty() || body.empty()) {
    return false;
  }
  const std::string hit_track = ExtractJsonStringField(body, "title");
  const size_t artist_key = body.find("\"artist\"");
  const std::string hit_artist = artist_key == std::string::npos
                                     ? std::string()
                                     : ExtractJsonStringField(body.substr(artist_key), "name");
  const std::string hit_album = ExtractDeezerTrackAlbumTitle(body);
  if (hit_artist.empty() || hit_track.empty() || hit_album.empty()) {
    return false;
  }
  return MetadataMatches(artist, hit_artist) && MetadataMatches(track, hit_track);
}

bool ItunesSongResultMatches(const std::string& body, const std::string& artist,
                             const std::string& track) {
  if (artist.empty() || track.empty() || body.empty()) {
    return false;
  }
  const std::string hit_artist = ExtractJsonStringField(body, "artistName");
  const std::string hit_track = ExtractJsonStringField(body, "trackName");
  const std::string hit_album = ExtractJsonStringField(body, "collectionName");
  if (hit_artist.empty() || hit_track.empty() || hit_album.empty()) {
    return false;
  }
  return MetadataMatches(artist, hit_artist) && MetadataMatches(track, hit_track);
}

std::string ExtractArtworkUrl(const std::string& body, Provider provider) {
  if (body.empty()) {
    return std::string();
  }

  if (provider == Provider::kDeezer) {
    for (const char* key : {"cover_xl", "cover_big", "cover"}) {
      const std::string url = ExtractFirstUsableUrl(body, key);
      if (!url.empty()) {
        return url;
      }
    }
    return std::string();
  }

  if (provider == Provider::kItunes) {
    for (const char* key : {"artworkUrl100", "artworkUrl60", "artworkUrl30"}) {
      const std::string url = ExtractFirstUsableUrl(body, key);
      if (!url.empty()) {
        return UpscaleItunesArtwork(url);
      }
    }
    return std::string();
  }

  if (provider == Provider::kWikipedia) {
    return ExtractWikipediaThumbnailUrl(body);
  }

  if (provider == Provider::kDiscogs) {
    return ExtractDiscogsImageUrl(body);
  }

  return std::string();
}

Resolver::Resolver() { worker_ = std::thread(&Resolver::WorkerMain, this); }

Resolver::~Resolver() { Shutdown(); }

void Resolver::SetOnlineEnabled(bool enabled) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    online_ = enabled;
  }
  wake_.notify_all();
}

void Resolver::SetDiscogsToken(std::string token) {
  std::lock_guard<std::mutex> lock(mutex_);
  discogs_token_ = std::move(token);
}

void Resolver::SetCallback(Callback callback) {
  std::lock_guard<std::mutex> lock(mutex_);
  callback_ = std::move(callback);
}

void Resolver::SetLogger(Logger logger) {
  std::lock_guard<std::mutex> lock(mutex_);
  logger_ = std::move(logger);
}

void Resolver::Request(const std::string& artist, const std::string& album,
                       const std::string& file_path, const std::string& track) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopping_) {
      return;
    }
    request_artist_ = artist;
    request_album_ = album;
    request_file_path_ = file_path;
    request_track_ = track;
    has_request_ = true;
    ++generation_;
  }
  wake_.notify_all();
}

std::string Resolver::Lookup(const std::string& artist, const std::string& album,
                             const std::string& file_path, const std::string& track) {
  uint64_t generation = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    generation = generation_;
  }
  return LookupWithGeneration(artist, album, file_path, track, generation);
}

std::string Resolver::LookupWithGeneration(const std::string& artist, const std::string& album,
                                           const std::string& file_path,
                                           const std::string& track, uint64_t generation) {
  const std::string key = BuildAlbumKey(artist, album, file_path);

  Log("online-art requested artist=\"" + artist + "\" album=\"" + album + "\"");

  std::string cached;
  if (TakeCached(key, &cached)) {
    if (!GenerationCurrent(generation)) {
      return std::string();
    }
    LogOutcome(artist, album, cached);
    return cached;
  }

  bool definitive = false;
  const std::string url = LookupUncached(artist, album, track, &definitive, generation);
  if (definitive && GenerationCurrent(generation)) {
    StoreCached(key, url);
    LogOutcome(artist, album, url);
  }
  return url;
}

std::string Resolver::ResolveAlbumTitle(const std::string& artist,
                                      const std::string& track) {
  return ResolveAlbumTitleInternal(artist, track, 0);
}

std::string Resolver::ResolveAlbumTitleInternal(const std::string& artist,
                                        const std::string& track, uint64_t generation) {
  const auto inactive = [this, generation]() {
    return stopping_.load() || !GenerationCurrent(generation);
  };

  if (artist.empty() || track.empty() || inactive()) {
    return std::string();
  }

  {
    const std::string url = BuildDeezerTrackSearchUrl(artist, track);
    if (!url.empty() && !inactive()) {
      std::string body;
      if (HttpGet(url, &body) && DeezerTrackResultMatches(body, artist, track)) {
        const std::string album = ExtractDeezerTrackAlbumTitle(body);
        if (!album.empty()) {
          return album;
        }
      }
    }
  }

  if (inactive()) {
    return std::string();
  }

  {
    const std::string url = BuildItunesSongSearchUrl(artist, track);
    if (!url.empty() && !inactive()) {
      std::string body;
      if (HttpGet(url, &body) && ItunesSongResultMatches(body, artist, track)) {
        const std::string album = ExtractItunesAlbumTitle(body);
        if (!album.empty()) {
          return album;
        }
      }
    }
  }

  return std::string();
}

std::string Resolver::LookupFromProvider(Provider provider, const std::string& artist,
                                         const std::string& album, bool* answered) {
  return LookupFromProviderInternal(provider, artist, album, answered, 0);
}

std::string Resolver::LookupFromProviderInternal(Provider provider, const std::string& artist,
                                         const std::string& album, bool* answered, uint64_t generation) {
  const auto inactive = [this, generation]() {
    return stopping_.load() || !GenerationCurrent(generation);
  };

  if (answered != nullptr) {
    *answered = false;
  }
  if (inactive()) {
    return std::string();
  }

  if (provider == Provider::kDeezer) {
    const std::string url = BuildDeezerSearchUrl(artist, album);
    if (url.empty()) {
      if (answered != nullptr) {
        *answered = true;
      }
      return std::string();
    }
    std::string body;
    if (!HttpGet(url, &body)) {
      return std::string();
    }
    if (answered != nullptr) {
      *answered = true;
    }
    if (!SearchResultMatches(body, Provider::kDeezer, artist, album)) {
      return std::string();
    }
    return ExtractArtworkUrl(body, Provider::kDeezer);
  }

  if (provider == Provider::kItunes) {
    const std::string url = BuildItunesSearchUrl(artist, album);
    if (url.empty()) {
      if (answered != nullptr) {
        *answered = true;
      }
      return std::string();
    }
    std::string body;
    if (!HttpGet(url, &body)) {
      return std::string();
    }
    if (answered != nullptr) {
      *answered = true;
    }
    if (!SearchResultMatches(body, Provider::kItunes, artist, album)) {
      return std::string();
    }
    return ExtractArtworkUrl(body, Provider::kItunes);
  }

  if (provider == Provider::kWikipedia) {
    const std::string url = BuildWikipediaSearchUrl(artist, album);
    if (url.empty()) {
      if (answered != nullptr) {
        *answered = true;
      }
      return std::string();
    }
    std::string body;
    if (!HttpGet(url, &body)) {
      return std::string();
    }
    if (answered != nullptr) {
      *answered = true;
    }
    if (!SearchResultMatches(body, Provider::kWikipedia, artist, album)) {
      return std::string();
    }
    return ExtractArtworkUrl(body, Provider::kWikipedia);
  }

  if (provider == Provider::kDiscogs) {
    const std::string url = BuildDiscogsSearchUrl(artist, album);
    if (url.empty()) {
      if (answered != nullptr) {
        *answered = true;
      }
      return std::string();
    }
    std::string discogs_token;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      discogs_token = discogs_token_;
    }
    const std::string auth_header =
        BuildDiscogsAuthorizationHeader(discogs_token);
    if (auth_header.empty()) {
      Log("online-art discogs skipped (no valid DiscogsToken)");
      if (answered != nullptr) {
        *answered = true;
      }
      return std::string();
    }
    if (inactive()) { return std::string(); }
    WaitForDiscogsSlot();
    if (inactive()) {
      return std::string();
    }
    std::string body;
    int search_status = 0;
    if (!HttpGet(url, &body, kUserAgent, &search_status, auth_header)) {
      if (search_status == 401) {
        Log("online-art discogs unauthorized (check DiscogsToken)");
        if (answered != nullptr) {
          *answered = true;
        }
      }
      return std::string();
    }
    if (!SearchResultMatches(body, Provider::kDiscogs, artist, album)) {
      if (answered != nullptr) {
        *answered = true;
      }
      return std::string();
    }
    const std::string release_id = ExtractDiscogsReleaseId(body);
    if (release_id.empty()) {
      if (answered != nullptr) {
        *answered = true;
      }
      return std::string();
    }
    const std::string detail_url = BuildDiscogsReleaseUrl(release_id);
    if (detail_url.empty()) {
      if (answered != nullptr) {
        *answered = true;
      }
      return std::string();
    }
    if (inactive()) {
      return std::string();
    }
    if (inactive()) { return std::string(); }
    WaitForDiscogsSlot();
    if (inactive()) {
      return std::string();
    }
    std::string detail;
    int status = 0;
    if (!HttpGet(detail_url, &detail, kUserAgent, &status, auth_header)) {
      if (status == 404 && answered != nullptr) {
        *answered = true;
      }
      return std::string();
    }
    if (answered != nullptr) {
      *answered = true;
    }
    return ExtractArtworkUrl(detail, Provider::kDiscogs);
  }

  if (provider == Provider::kMusicBrainzRelease) {
    const std::string url = BuildMusicBrainzReleaseSearchUrl(artist, album);
    if (url.empty()) {
      if (answered != nullptr) {
        *answered = true;
      }
      return std::string();
    }
    if (inactive()) { return std::string(); }
    WaitForMusicBrainzSlot();
    if (inactive()) {
      return std::string();
    }
    std::string body;
    if (!HttpGet(url, &body, kUserAgent)) {
      return std::string();
    }
    if (!SearchResultMatches(body, Provider::kMusicBrainzRelease, artist, album)) {
      if (answered != nullptr) {
        *answered = true;
      }
      return std::string();
    }
    const std::string mbid = ExtractMusicBrainzReleaseId(body);
    const std::string cover_url = BuildCoverArtArchiveReleaseUrl(mbid);
    if (cover_url.empty()) {
      if (answered != nullptr) {
        *answered = true;
      }
      return std::string();
    }
    if (inactive()) {
      return std::string();
    }
    int cover_status = 0;
    if (HttpProbeExists(cover_url, kUserAgent, &cover_status)) {
      if (answered != nullptr) {
        *answered = true;
      }
      return cover_url;
    }
    if (cover_status == 404 && answered != nullptr) {
      *answered = true;
    }
    return std::string();
  }

  if (provider == Provider::kMusicBrainz) {
    bool group_answered = false;
    bool release_answered = false;

    {
      const std::string url = BuildMusicBrainzReleaseGroupUrl(artist, album);
      if (url.empty()) {
        group_answered = true;
      } else if (!inactive()) {
        if (inactive()) { return std::string(); }
    WaitForMusicBrainzSlot();
        if (!inactive()) {
          std::string body;
          if (HttpGet(url, &body, kUserAgent)) {
            group_answered = true;
            if (SearchResultMatches(body, Provider::kMusicBrainz, artist, album)) {
              const std::string mbid = ExtractMusicBrainzReleaseGroupId(body);
              const std::string cover_url = BuildCoverArtArchiveUrl(mbid);
              if (!cover_url.empty() && !inactive()) {
                int cover_status = 0;
                if (HttpProbeExists(cover_url, kUserAgent, &cover_status)) {
                  if (answered != nullptr) {
                    *answered = true;
                  }
                  return cover_url;
                }
                if (cover_status != 404) {
                  group_answered = false;
                }
              }
            }
          }
        }
      }
      if (inactive()) {
        return std::string();
      }
    }

    {
      const std::string url = BuildMusicBrainzReleaseSearchUrl(artist, album);
      if (url.empty()) {
        release_answered = true;
      } else if (!inactive()) {
        if (inactive()) { return std::string(); }
    WaitForMusicBrainzSlot();
        if (!inactive()) {
          std::string body;
          if (HttpGet(url, &body, kUserAgent)) {
            release_answered = true;
            if (SearchResultMatches(body, Provider::kMusicBrainzRelease, artist, album)) {
              const std::string mbid = ExtractMusicBrainzReleaseId(body);
              const std::string cover_url = BuildCoverArtArchiveReleaseUrl(mbid);
              if (!cover_url.empty() && !inactive()) {
                int cover_status = 0;
                if (HttpProbeExists(cover_url, kUserAgent, &cover_status)) {
                  if (answered != nullptr) {
                    *answered = true;
                  }
                  return cover_url;
                }
                if (cover_status != 404) {
                  release_answered = false;
                }
              }
            }
          }
        }
      }
      if (inactive()) {
        return std::string();
      }
    }

    if (answered != nullptr) {
      *answered = group_answered && release_answered;
    }
    return std::string();
  }

  if (answered != nullptr) {
    *answered = true;
  }
  return std::string();
}

void Resolver::Log(const std::string& line) {
  Logger logger;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    logger = logger_;
  }
  if (logger) {
    logger(line);
  }
}

void Resolver::LogOutcome(const std::string& artist, const std::string& album,
                          const std::string& url) {
  if (url.empty()) {
    Log("online-art not-found artist=\"" + artist + "\" album=\"" + album + "\"");
    return;
  }
  Log("online-art resolved artist=\"" + artist + "\" album=\"" + album + "\" url=\"" +
      url + "\"");
}

bool Resolver::TakeCached(const std::string& key, std::string* url) {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto found = cache_.find(key);
  if (found == cache_.end()) {
    return false;
  }
  *url = found->second;
  return true;
}

void Resolver::StoreCached(const std::string& key, const std::string& url) {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto inserted = cache_.insert({key, url});
  if (!inserted.second) {
    return;
  }
  cache_order_.push_back(key);

  while (cache_order_.size() > kMaxCacheEntries) {
    const std::string oldest = cache_order_.front();
    cache_order_.pop_front();
    cache_.erase(oldest);
  }
}

std::string Resolver::LookupUncached(const std::string& artist, const std::string& album,
                                     const std::string& track, bool* definitive,
                                     uint64_t generation) {
  *definitive = false;

  if (artist.empty()) {
    *definitive = true;
    return std::string();
  }

  const auto current = [this, generation]() {
    return !stopping_.load() && GenerationCurrent(generation);
  };
  if (!current()) {
    return std::string();
  }

  std::string effective_album = album;
  if (effective_album.empty() && !track.empty()) {
    std::string resolved;
    try {
      resolved = ResolveAlbumTitleInternal(artist, track, generation);
    } catch (...) {
      return std::string();
    }
    if (!resolved.empty()) {
      effective_album = resolved;
    }
    if (!current()) {
      return std::string();
    }
  }

  using ProviderAnswer = std::pair<std::string, bool>;
  struct PendingProvider {
    std::future<ProviderAnswer> future;
    std::thread thread;
  };

  const auto join_or_detach = [](std::thread& thread) {
    if (!thread.joinable()) {
      return;
    }
    try {
      thread.join();
    } catch (...) {
      try {
        thread.detach();
      } catch (...) {
      }
    }
  };

  const auto launch_provider = [this, control = control_, generation](
                                   Provider provider, const std::string& lookup_artist,
                                   const std::string& lookup_album) {
    {
      std::lock_guard<std::mutex> lock(control->mutex);
      ++control->active_tasks;
    }
    try {
      std::packaged_task<ProviderAnswer()> task(
          [this, control, provider, lookup_artist, lookup_album, generation]() {
            struct Guard {
              std::shared_ptr<ProviderControl> control;
              ~Guard() {
                {
                  std::lock_guard<std::mutex> lock(control->mutex);
                  --control->active_tasks;
                }
                control->cv.notify_all();
              }
            };
            Guard guard{control};
            bool answered = false;
            std::string url;
            try {
              if (!control->sealed.load() && !stopping_.load() &&
                  GenerationCurrent(generation)) {
                url = LookupFromProviderInternal(provider, lookup_artist, lookup_album,
                                                 &answered, generation);
              }
            } catch (...) {
              url.clear();
              answered = false;
            }
            return ProviderAnswer(url, answered);
          });
      PendingProvider pending;
      pending.future = task.get_future();
      pending.thread = std::thread(std::move(task));
      return pending;
    } catch (...) {
      {
        std::lock_guard<std::mutex> lock(control->mutex);
        --control->active_tasks;
      }
      control->cv.notify_all();
      throw;
    }
  };

  const auto reap_pending = [this, control = control_, join_or_detach](
                              std::vector<PendingProvider> pending) {
    if (pending.empty()) {
      return;
    }
    try {
      std::lock_guard<std::mutex> lock(reap_threads_mutex_);
      for (size_t index = 0; index < reap_threads_.size();) {
        if (reap_threads_[index].done != nullptr &&
            reap_threads_[index].done->load()) {
          join_or_detach(reap_threads_[index].thread);
          reap_threads_.erase(reap_threads_.begin() + static_cast<long>(index));
        } else {
          ++index;
        }
      }
      reap_threads_.reserve(reap_threads_.size() + 1);
    } catch (...) {
    }
    std::shared_ptr<std::vector<PendingProvider>> pending_box;
    std::shared_ptr<std::atomic<bool>> done;
    try {
      pending_box = std::make_shared<std::vector<PendingProvider>>(std::move(pending));
      done = std::make_shared<std::atomic<bool>>(false);
    } catch (...) {
      std::vector<PendingProvider>& entries =
          pending_box != nullptr ? *pending_box : pending;
      for (auto& entry : entries) {
        try {
          (void)entry.future.get();
        } catch (...) {
        }
        join_or_detach(entry.thread);
      }
      return;
    }
    struct FrameGuard {
      std::shared_ptr<ProviderControl> control;
      std::shared_ptr<std::vector<PendingProvider>> pending;
      std::shared_ptr<std::atomic<bool>> done;
      bool counted = false;
      bool handed_off = false;
      ~FrameGuard() {
        if (!counted || handed_off) {
          return;
        }
        done->store(true);
        for (auto& entry : *pending) {
          try {
            (void)entry.future.get();
          } catch (...) {
          }
          if (!entry.thread.joinable()) {
            continue;
          }
          try {
            entry.thread.join();
          } catch (...) {
            try {
              entry.thread.detach();
            } catch (...) {
            }
          }
        }
        {
          std::lock_guard<std::mutex> lock(control->mutex);
          --control->active_reapers;
        }
        control->cv.notify_all();
      }
    };
    FrameGuard frame{control, pending_box, done, false, false};
    {
      std::lock_guard<std::mutex> lock(control->mutex);
      ++control->active_reapers;
    }
    frame.counted = true;
    std::thread reaper;
    bool launched = false;
    try {
      reaper = std::thread([control, done, pending_box, join_or_detach]() {
        struct Guard {
          std::shared_ptr<ProviderControl> control;
          std::shared_ptr<std::atomic<bool>> done;
          ~Guard() {
            done->store(true);
            {
              std::lock_guard<std::mutex> lock(control->mutex);
              --control->active_reapers;
            }
            control->cv.notify_all();
          }
        };
        Guard guard{control, done};
        for (auto& entry : *pending_box) {
          try {
            (void)entry.future.get();
          } catch (...) {
          }
          join_or_detach(entry.thread);
        }
      });
      launched = true;
      frame.handed_off = true;
      std::lock_guard<std::mutex> lock(reap_threads_mutex_);
      reap_threads_.emplace_back(std::move(reaper), done);
    } catch (...) {
      if (launched && reaper.joinable()) {
        join_or_detach(reaper);
      }
    }
  };

  const auto await_any = [&current, &join_or_detach](
                               std::vector<PendingProvider>& pending,
                               bool* all_answered) {
    std::string hit;
    while (!pending.empty()) {
      if (!current()) {
        break;
      }
      bool progressed = false;
      for (size_t index = 0; index < pending.size();) {
        bool ready = false;
        try {
          ready = pending[index].future.wait_for(std::chrono::milliseconds(0)) ==
                  std::future_status::ready;
        } catch (...) {
          ready = true;
        }
        if (!ready) {
          ++index;
          continue;
        }
        ProviderAnswer answer;
        try {
          answer = pending[index].future.get();
        } catch (...) {
          answer = ProviderAnswer(std::string(), false);
        }
        join_or_detach(pending[index].thread);
        pending.erase(pending.begin() + static_cast<long>(index));
        progressed = true;
        *all_answered = *all_answered && answer.second;
        if (!answer.first.empty()) {
          hit = std::move(answer.first);
          break;
        }
      }
      if (!hit.empty() || pending.empty()) {
        break;
      }
      if (!progressed) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
    }
    return hit;
  };

  std::vector<PendingProvider> tier1;
  tier1.reserve(2);
  try {
    tier1.push_back(launch_provider(Provider::kDeezer, artist, effective_album));
    tier1.push_back(launch_provider(Provider::kItunes, artist, effective_album));
  } catch (...) {
    reap_pending(std::move(tier1));
    return std::string();
  }
  bool tier1_answered = true;
  const std::string tier1_hit = await_any(tier1, &tier1_answered);
  if (!current()) {
    reap_pending(std::move(tier1));
    return std::string();
  }
  if (!tier1_hit.empty()) {
    reap_pending(std::move(tier1));
    *definitive = true;
    return tier1_hit;
  }
  reap_pending(std::move(tier1));

  if (!current()) {
    return std::string();
  }

  std::vector<PendingProvider> tier2;
  tier2.reserve(3);
  try {
    tier2.push_back(launch_provider(Provider::kMusicBrainz, artist, effective_album));
    tier2.push_back(launch_provider(Provider::kWikipedia, artist, effective_album));
    tier2.push_back(launch_provider(Provider::kDiscogs, artist, effective_album));
  } catch (...) {
    reap_pending(std::move(tier2));
    return std::string();
  }
  bool tier2_answered = true;
  const std::string tier2_hit = await_any(tier2, &tier2_answered);
  if (!tier2_hit.empty() && current()) {
    reap_pending(std::move(tier2));
    *definitive = true;
    return tier2_hit;
  }
  reap_pending(std::move(tier2));
  if (!current()) {
    return std::string();
  }

  *definitive = tier1_answered && tier2_answered;
  return std::string();
}

void Resolver::WaitForMusicBrainzSlot() {
  const auto interval = std::chrono::milliseconds(kMusicBrainzIntervalMilliseconds);
  for (;;) {
    if (stopping_.load()) {
      return;
    }
    {
      std::lock_guard<std::mutex> lock(gate_mutex_);
      const auto now = std::chrono::steady_clock::now();
      const auto elapsed =
          std::chrono::duration_cast<std::chrono::milliseconds>(now - last_musicbrainz_request_);
      if (elapsed >= interval) {
        last_musicbrainz_request_ = now;
        return;
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
}

void Resolver::WaitForDiscogsSlot() {
  const auto interval = std::chrono::milliseconds(kDiscogsIntervalMilliseconds);
  for (;;) {
    if (stopping_.load()) {
      return;
    }
    {
      std::lock_guard<std::mutex> lock(gate_mutex_);
      const auto now = std::chrono::steady_clock::now();
      const auto elapsed =
          std::chrono::duration_cast<std::chrono::milliseconds>(now - last_discogs_request_);
      if (elapsed >= interval) {
        last_discogs_request_ = now;
        return;
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
}

void Resolver::WorkerMain() {
  for (;;) {
    std::unique_lock<std::mutex> lock(mutex_);
    wake_.wait(lock, [this] { return stopping_ || has_request_; });
    if (stopping_) {
      break;
    }

    has_request_ = false;
    const uint64_t generation = generation_;
    const bool online = online_;
    const std::string artist = request_artist_;
    const std::string album = request_album_;
    const std::string file_path = request_file_path_;
    const std::string track = request_track_;
    const Callback callback = callback_;
    lock.unlock();

    {
      std::lock_guard<std::mutex> stale_lock(mutex_);
      if (stopping_ || generation != generation_) {
        continue;
      }
    }

    std::string url;
    if (online) {
      try {
        url = LookupWithGeneration(artist, album, file_path, track, generation);
      } catch (...) {
        url.clear();
      }
    }

    lock.lock();
    const bool stale = stopping_ || generation != generation_;
    lock.unlock();

    if (!stale && callback) {
      try {
        callback(artist, album, file_path, url);
      } catch (...) {
      }
    }
  }
}

bool Resolver::GenerationCurrent(uint64_t generation) {
  if (generation == 0) {
    return true;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  return generation == generation_;
}

void Resolver::Shutdown() {
  std::lock_guard<std::mutex> shutdown_lock(shutdown_mutex_);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stopping_ = true;
  }
  wake_.notify_all();

  if (worker_.joinable()) {
    worker_.join();
  }

  control_->sealed.store(true);
  for (;;) {
    {
      std::unique_lock<std::mutex> lock(control_->mutex);
      control_->cv.wait(lock, [this] {
        return control_->active_tasks == 0 && control_->active_reapers == 0;
      });
    }
    std::vector<ReapEntry> entries;
    {
      std::lock_guard<std::mutex> lock(reap_threads_mutex_);
      entries.swap(reap_threads_);
    }
    for (auto& entry : entries) {
      if (entry.thread.joinable()) {
        try {
          entry.thread.join();
        } catch (...) {
          try {
            entry.thread.detach();
          } catch (...) {
          }
        }
      }
    }
    bool more = false;
    {
      std::lock_guard<std::mutex> lock(control_->mutex);
      more = control_->active_tasks != 0 || control_->active_reapers != 0;
    }
    if (!more) {
      std::lock_guard<std::mutex> lock(reap_threads_mutex_);
      more = !reap_threads_.empty();
      if (!more) {
        break;
      }
    }
  }
}

}  // namespace AlbumArt
