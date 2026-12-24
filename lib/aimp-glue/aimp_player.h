#ifndef AIMP_GLUE_AIMP_PLAYER_H_
#define AIMP_GLUE_AIMP_PLAYER_H_

#include <windows.h>
#include <unknwn.h>

#include "aimp_core.h"
#include "aimp_filemanager.h"
#include "apiPlayer.h"

namespace Aimp {
namespace Player {
namespace Service {

class Player {
 public:
  Player() : service_(Detail::QueryService<IAIMPServicePlayer>(IID_IAIMPServicePlayer)) {}
  Player(const Player&) = delete;
  Player& operator=(const Player&) = delete;

  ~Player() {
    if (service_ != nullptr) {
      service_->Release();
    }
  }

  explicit operator bool() const { return service_ != nullptr; }

  int State() const {
    if (service_ == nullptr) {
      return 0;
    }
    return service_->GetState();
  }

  double Position() const {
    double seconds = 0.0;
    if (service_ != nullptr) {
      service_->GetPosition(&seconds);
    }
    return seconds;
  }

  double Duration() const {
    double seconds = 0.0;
    if (service_ != nullptr) {
      service_->GetDuration(&seconds);
    }
    return seconds;
  }

  FileManager::FileInfo GetInfo() const {
    IAIMPFileInfo* info = nullptr;
    if (service_ != nullptr && SUCCEEDED(service_->GetInfo(&info)) && info != nullptr) {
      return FileManager::FileInfo(info);
    }
    return FileManager::FileInfo();
  }

 private:
  IAIMPServicePlayer* service_ = nullptr;
};

}
}
}

#endif
