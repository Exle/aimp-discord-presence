#ifndef AIMP_GLUE_AIMP_PLUGIN_H_
#define AIMP_GLUE_AIMP_PLUGIN_H_

#include <windows.h>
#include <unknwn.h>

#include "apiCore.h"
#include "apiPlugin.h"

namespace Info {
enum {
  kName = AIMP_PLUGIN_INFO_NAME,
  kAuthor = AIMP_PLUGIN_INFO_AUTHOR,
};
namespace Description {
enum {
  kShort = AIMP_PLUGIN_INFO_SHORT_DESCRIPTION,
};
}
}

namespace Category {
enum {
  kAddons = AIMP_PLUGIN_CATEGORY_ADDONS,
};
}

namespace Aimp {

class Plugin : public IAIMPPlugin {
 public:
  PWCHAR WINAPI InfoGet(int Index) override { return GetInfo(Index); }
  DWORD WINAPI InfoGetCategories() override { return GetCategory(); }
  HRESULT WINAPI Initialize(IAIMPCore* Core) override;
  HRESULT WINAPI Finalize() override;
  void WINAPI SystemNotification(int NotifyID, IUnknown* Data) override { Notification(NotifyID, Data); }

  virtual PWCHAR GetInfo(int index) = 0;
  virtual DWORD GetCategory() = 0;
  virtual bool Load() = 0;
  virtual bool Unload() = 0;
  virtual void Notification(int id, IUnknown* data) = 0;
};

class ExternalSettingsDialog : public IAIMPExternalSettingsDialog {
 public:
  static const IID& iid() {
    static const IID id = IID_IAIMPExternalSettingsDialog;
    return id;
  }

  void WINAPI Show(HWND ParentWindow) override { ShowSettings(ParentWindow); }

  virtual void ShowSettings(HWND parent_wnd) = 0;
};

}

#endif
