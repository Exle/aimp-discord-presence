#ifndef AIMP_GLUE_AIMP_FILEMANAGER_H_
#define AIMP_GLUE_AIMP_FILEMANAGER_H_

#include <windows.h>
#include <unknwn.h>

#include <string>

#include "apiFileManager.h"
#include "apiObjects.h"

namespace Aimp {

namespace Detail {

std::wstring FileInfoGetString(IAIMPFileInfo* info, int property_id);

}

namespace FileManager {

class FileInfo {
 public:
  struct Props {
    enum {
      kTitle = AIMP_FILEINFO_PROPID_TITLE,
      kArtist = AIMP_FILEINFO_PROPID_ARTIST,
      kAlbum = AIMP_FILEINFO_PROPID_ALBUM,
      kDate = AIMP_FILEINFO_PROPID_DATE,
      kGenre = AIMP_FILEINFO_PROPID_GENRE,
      kFileName = AIMP_FILEINFO_PROPID_FILENAME,
    };
  };

  FileInfo() = default;
  explicit FileInfo(IAIMPFileInfo* info) : info_(info) {}

  FileInfo(const FileInfo& other) : info_(other.info_) {
    if (info_ != nullptr) {
      info_->AddRef();
    }
  }

  FileInfo& operator=(const FileInfo& other) {
    if (this != &other) {
      if (other.info_ != nullptr) {
        other.info_->AddRef();
      }
      if (info_ != nullptr) {
        info_->Release();
      }
      info_ = other.info_;
    }
    return *this;
  }

  FileInfo(FileInfo&& other) noexcept : info_(other.info_) { other.info_ = nullptr; }

  FileInfo& operator=(FileInfo&& other) noexcept {
    if (this != &other) {
      if (info_ != nullptr) {
        info_->Release();
      }
      info_ = other.info_;
      other.info_ = nullptr;
    }
    return *this;
  }

  ~FileInfo() {
    if (info_ != nullptr) {
      info_->Release();
    }
  }

  template <typename T>
  T Get(int property_id) const;

  IAIMPFileInfo* get() const { return info_; }

 private:
  IAIMPFileInfo* info_ = nullptr;
};

template <>
inline std::wstring FileInfo::Get<std::wstring>(int property_id) const {
  return Detail::FileInfoGetString(info_, property_id);
}

}

}

#endif
