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

#ifndef AIMPDISCORDPRESENCE_SRC_COVER_PUBLISHER_H_
#define AIMPDISCORDPRESENCE_SRC_COVER_PUBLISHER_H_

#include <cstdint>
#include <string>
#include <vector>

namespace CoverPublisher {

struct PreparedArt {
  std::vector<uint8_t> bytes;
  uint64_t width = 0;
  uint64_t height = 0;
  std::string sha256Hex;
};

struct Result {
  bool ok = false;
  std::string url;
  std::string reason;
  std::string host;
  int attempts = 0;
  std::string detail;
};

void SetLogger(void (*logger)(const std::string& line));

void Configure(const std::string& cache_path);

void ConfigureAuth(const std::string& token, const std::string& repo);

void ConfigureHost(const std::string& value);

// Emits one diagnostic line naming the policy and every host, saying which are
// in the chain for this load and why any that are not. Host names, the policy
// and fixed tokens only: no token or secret value, nor a prefix or length of
// one, can reach the line. Call once per load, after the logger is installed.
void LogHostConfiguration();

void ConfigureDrive(const std::string& client_id, const std::string& client_secret,
                    const std::string& state_path);

void CancelDriveConsent();

Result Publish(const std::vector<unsigned char>& image_bytes, const char* mime);

Result Publish(const std::vector<unsigned char>& image_bytes, const char* mime,
               PreparedArt prepared_art);

void ClearCache();

}

#endif
