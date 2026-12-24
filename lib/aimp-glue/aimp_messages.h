#ifndef AIMP_GLUE_AIMP_MESSAGES_H_
#define AIMP_GLUE_AIMP_MESSAGES_H_

#include <windows.h>
#include <unknwn.h>

#include <functional>
#include <utility>

#include "aimp_core.h"
#include "apiMessages.h"

namespace Aimp {

namespace Detail {

void HookRegister(IAIMPServiceMessageDispatcher* service, int event,
                  const std::function<void(DWORD, int, void*, HRESULT*)>& callback);

}

namespace Messages {

namespace Events {

const int kPlayerState = AIMP_MSG_EVENT_PLAYER_STATE;
const int kPropertyValue = AIMP_MSG_EVENT_PROPERTY_VALUE;
const int kPlayerUpdatePosition = AIMP_MSG_EVENT_PLAYER_UPDATE_POSITION;

namespace Stream {
namespace Start {
const int kSubtrack = AIMP_MSG_EVENT_STREAM_START_SUBTRACK;
}
}

}

namespace Properties {
namespace Player {
const int kPosition = AIMP_MSG_PROPERTY_PLAYER_POSITION;
}
}

namespace Service {

class MessageDispatcher {
 public:
  MessageDispatcher();
  MessageDispatcher(const MessageDispatcher&) = delete;
  MessageDispatcher& operator=(const MessageDispatcher&) = delete;
  ~MessageDispatcher();

  explicit operator bool() const { return service_ != nullptr; }

  template <typename TCallback>
  void Hook(int event, TCallback callback) {
    if (service_ != nullptr) {
      Detail::HookRegister(service_, event,
                           std::function<void(DWORD, int, void*, HRESULT*)>(std::move(callback)));
    }
  }

  void UnhookAll();

 private:
  IAIMPServiceMessageDispatcher* service_ = nullptr;
};

}

}

}

#endif
