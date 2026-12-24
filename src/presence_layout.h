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

#ifndef AIMPDISCORDPRESENCE_SRC_PRESENCE_LAYOUT_H_
#define AIMPDISCORDPRESENCE_SRC_PRESENCE_LAYOUT_H_

#include <cstddef>
#include <string>
#include <string_view>

namespace PresenceLayout {

constexpr const char* kFallbackDetails = "AIMP";

inline constexpr char kTransparentLargeImageUrl[] =
    "https://raw.githubusercontent.com/nathwn12/aimp-discord-presence/"
    "main/.github/aimp_icons/transparent.png";

struct TrackFields {
  std::string title;
  std::string artist;
  std::string album;
  std::string year;
  std::string genre;
};

namespace detail {

inline const std::string* FieldForToken(const TrackFields& fields,
                                        std::string_view token) {
  if (token == "title") {
    return &fields.title;
  }
  if (token == "artist") {
    return &fields.artist;
  }
  if (token == "album") {
    return &fields.album;
  }
  if (token == "year") {
    return &fields.year;
  }
  if (token == "genre") {
    return &fields.genre;
  }
  return nullptr;
}

inline bool IsUnreserved(unsigned char value) {
  return (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z') ||
         (value >= '0' && value <= '9') || value == '-' || value == '.' ||
         value == '_' || value == '~';
}

inline std::string PercentEncode(const std::string& value) {
  static const char kHex[] = "0123456789ABCDEF";

  std::string encoded;
  encoded.reserve(value.size());
  for (const char current : value) {
    const unsigned char byte = static_cast<unsigned char>(current);
    if (IsUnreserved(byte)) {
      encoded.push_back(current);
    } else {
      encoded.push_back('%');
      encoded.push_back(kHex[(byte >> 4) & 0x0F]);
      encoded.push_back(kHex[byte & 0x0F]);
    }
  }
  return encoded;
}

inline size_t Utf8CodepointCount(const std::string& text) {
  size_t count = 0;
  size_t index = 0;
  while (index < text.size()) {
    const unsigned char lead = static_cast<unsigned char>(text[index]);
    size_t length = 1;
    if ((lead & 0xE0) == 0xC0) {
      length = 2;
    } else if ((lead & 0xF0) == 0xE0) {
      length = 3;
    } else if ((lead & 0xF8) == 0xF0) {
      length = 4;
    }
    if (length > text.size() - index) {
      length = text.size() - index;
    }
    index += length;
    ++count;
  }
  return count;
}

inline std::string AtLeastTwoCodepoints(const std::string& text) {
  return Utf8CodepointCount(text) >= 2 ? text : std::string();
}

}

inline std::string FormatTemplate(std::string_view tmpl,
                                  const TrackFields& fields, bool url_encode) {
  std::string expanded;
  expanded.reserve(tmpl.size());

  size_t index = 0;
  while (index < tmpl.size()) {
    if (tmpl[index] != '{') {
      expanded.push_back(tmpl[index]);
      ++index;
      continue;
    }

    const size_t end = tmpl.find('}', index + 1);
    if (end == std::string_view::npos) {
      expanded.push_back('{');
      ++index;
      continue;
    }

    const std::string_view token = tmpl.substr(index + 1, end - index - 1);
    const std::string* value = detail::FieldForToken(fields, token);
    if (value == nullptr) {
      expanded.append(tmpl.data() + index, end - index + 1);
    } else if (url_encode) {
      expanded += detail::PercentEncode(*value);
    } else {
      expanded += *value;
    }
    index = end + 1;
  }

  return expanded;
}

inline std::string NormalizeArtistSeparators(const std::string& artist) {
  std::string normalized;
  normalized.reserve(artist.size() + 8);

  for (size_t index = 0; index < artist.size(); ++index) {
    if (artist[index] != ',') {
      normalized.push_back(artist[index]);
      continue;
    }

    if (index + 1 == artist.size()) {
      normalized.push_back(',');
      continue;
    }

    normalized += ", ";
    while (index + 1 < artist.size() &&
           (artist[index + 1] == ' ' || artist[index + 1] == '\t')) {
      ++index;
    }
  }

  return normalized;
}

struct TextFields {
  std::string details;
  std::string state;
  std::string large_text;
};

struct SmallBadgeSettings {
  bool use_play = false;
  std::string play_image;
  std::string play_text;
  bool use_pause = false;
  std::string pause_image;
  std::string pause_text;
  bool use_radio = false;
  std::string radio_image;
  std::string radio_text;
};

struct SmallBadge {
  std::string image;
  std::string text;
};

inline SmallBadge SelectSmallBadge(bool is_url, int state,
                                   const SmallBadgeSettings& settings) {
  SmallBadge badge;

  if (state == 1) {
    if (settings.use_pause && !settings.pause_image.empty()) {
      badge.image = settings.pause_image;
      badge.text = detail::AtLeastTwoCodepoints(settings.pause_text);
    }
  } else if (state == 2) {
    if (is_url && settings.use_radio && !settings.radio_image.empty()) {
      badge.image = settings.radio_image;
      badge.text = detail::AtLeastTwoCodepoints(settings.radio_text);
    } else if (settings.use_play && !settings.play_image.empty()) {
      badge.image = settings.play_image;
      badge.text = detail::AtLeastTwoCodepoints(settings.play_text);
    }
  }

  return badge;
}

inline TextFields BuildTextFields(const TrackFields& track,
                                  const std::string& details_template,
                                  const std::string& state_template,
                                  const std::string& large_text_template) {
  TextFields fields;

  fields.details = FormatTemplate(details_template, track, false);
  if (fields.details.empty()) {
    fields.details = track.artist;
  }
  if (fields.details.empty()) {
    fields.details = kFallbackDetails;
  }

  fields.state = FormatTemplate(state_template, track, false);
  if (fields.state.empty() || fields.state == fields.details) {
    fields.state = track.album;
  }
  if (fields.state.empty() || fields.state == fields.details) {
    fields.state.clear();
  }

  fields.large_text = FormatTemplate(large_text_template, track, false);
  if (detail::Utf8CodepointCount(fields.large_text) < 2) {
    fields.large_text.clear();
  }

  return fields;
}

inline bool ShouldRequestOnlineArtwork(bool use_albumart, bool use_online,
                                       const std::string& artist,
                                       const std::string& album) {
  (void)album;
  return use_albumart && use_online && !artist.empty();
}

inline std::string ResolveLargeImage(const std::string& album_key,
                                     const std::string& local_cover_key,
                                     const std::string& local_cover_url,
                                     const std::string& online_key,
                                     const std::string& online_url,
                                     std::string* source = nullptr) {
  if (!local_cover_url.empty() && local_cover_key == album_key) {
    if (source != nullptr) {
      *source = "local";
    }
    return local_cover_url;
  }
  if (!online_url.empty() && online_key == album_key) {
    if (source != nullptr) {
      *source = "online";
    }
    return online_url;
  }
  if (source != nullptr) {
    *source = "none";
  }
  return std::string();
}

inline std::string ResolveCardLargeImage(const std::string& album_key,
                                         const std::string& local_cover_key,
                                         const std::string& local_cover_url,
                                         const std::string& online_key,
                                         const std::string& online_url,
                                         std::string* source = nullptr) {
  std::string resolved = ResolveLargeImage(album_key, local_cover_key, local_cover_url,
                                           online_key, online_url, source);
  if (resolved.empty()) {
    resolved = kTransparentLargeImageUrl;
  }
  return resolved;
}

enum class CoverLayer {
  kLocalEmbedded = 1,
  kLocalSidecar = 2,
  kOnlineKeyless = 3,
  kNoImage = 4,
};

inline const char* CoverLayerName(CoverLayer layer) {
  switch (layer) {
    case CoverLayer::kLocalEmbedded:
      return "local-embedded";
    case CoverLayer::kLocalSidecar:
      return "local-sidecar";
    case CoverLayer::kOnlineKeyless:
      return "online-keyless";
    case CoverLayer::kNoImage:
      return "no-image";
  }
  return "no-image";
}

inline CoverLayer ResolveCoverLayer(const std::string& embedded_url,
                                    const std::string& sidecar_url,
                                    const std::string& online_url) {
  if (!embedded_url.empty()) {
    return CoverLayer::kLocalEmbedded;
  }
  if (!sidecar_url.empty()) {
    return CoverLayer::kLocalSidecar;
  }
  if (!online_url.empty()) {
    return CoverLayer::kOnlineKeyless;
  }
  return CoverLayer::kNoImage;
}

inline bool ShouldRequestOnlineForTrack(bool use_albumart, bool use_online,
                                        const std::string& artist,
                                        bool local_art_found,
                                        bool local_published) {
  (void)local_art_found;
  (void)local_published;
  return ShouldRequestOnlineArtwork(use_albumart, use_online, artist, std::string());
}

}

#endif
