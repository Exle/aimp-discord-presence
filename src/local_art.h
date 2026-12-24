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
//  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
//  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
//  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
//  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
//  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
//  FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
//  DEALINGS IN THE SOFTWARE.

#ifndef AIMPDISCORDPRESENCE_SRC_LOCAL_ART_H_
#define AIMPDISCORDPRESENCE_SRC_LOCAL_ART_H_

#include <windows.h>
#include <unknwn.h>

#include <string>
#include <vector>

#include "apiAlbumArt.h"
#include "apiFileManager.h"

namespace LocalArt {

struct Result {
  bool found = false;
  DWORD size = 0;
  long width = 0;
  long height = 0;
  int aimp_format = AIMP_IMAGE_FORMAT_UNKNOWN;
  std::string format;
  std::string sha256_hex;
  // Raw container bytes exactly as AIMP delivered them, at most one image.
  // Filled only when Extract() is asked for them; never logged, printed or
  // persisted by this module.
  std::vector<unsigned char> bytes;
};

Result Extract(IAIMPServiceAlbumArt* service, IAIMPFileInfo* file_info,
               bool want_bytes = false);

Result LoadSidecarBytes(const std::wstring& path);

constexpr int kMaxSidecarLevels = 4;

struct SidecarDir {
  std::wstring path;
  std::vector<std::wstring> names;
};

std::wstring PickBestSidecarName(const std::vector<std::wstring>& names);

std::wstring FindSidecarName(const std::wstring& directory);

std::wstring FindSidecarArt(const std::wstring& track_path);

}

#endif
