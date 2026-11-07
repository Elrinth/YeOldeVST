#include "plugin/win/FileDialog.h"

#include "common/Util.h"

#include <windows.h>
#include <shobjidl.h>

namespace yov {

namespace {

bool pick(void* owner, bool save, bool bank, const std::string& folder, const std::string& name, std::string& out) {
  bool got = false;
  HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  IFileDialog* dlg = nullptr;
  if (SUCCEEDED(CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_PPV_ARGS(&dlg)))) {
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | (save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST));
    if (save) {
      COMDLG_FILTERSPEC spec[] = {{bank ? L"VST bank (*.fxb)" : L"VST preset (*.fxp)", bank ? L"*.fxb" : L"*.fxp"}};
      dlg->SetFileTypes(1, spec);
      dlg->SetDefaultExtension(bank ? L"fxb" : L"fxp");
      dlg->SetTitle(bank ? L"Save bank" : L"Save preset");
      if (!name.empty()) dlg->SetFileName(widen(name).c_str());
    } else {
      COMDLG_FILTERSPEC spec[] = {{L"VST presets and banks (*.fxp, *.fxb)", L"*.fxp;*.fxb"},
                                  {L"All files (*.*)", L"*.*"}};
      dlg->SetFileTypes(2, spec);
      dlg->SetTitle(L"Load preset or bank");
    }
    IShellItem* start = nullptr;
    if (!folder.empty() &&
        SUCCEEDED(SHCreateItemFromParsingName(widen(folder).c_str(), nullptr, IID_PPV_ARGS(&start)))) {
      dlg->SetFolder(start);
      start->Release();
    }
    if (SUCCEEDED(dlg->Show(static_cast<HWND>(owner)))) {
      IShellItem* item = nullptr;
      if (SUCCEEDED(dlg->GetResult(&item))) {
        PWSTR p = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
          out = narrow(p);
          got = !out.empty();
          CoTaskMemFree(p);
        }
        item->Release();
      }
    }
    dlg->Release();
  }
  if (SUCCEEDED(hrInit)) CoUninitialize();
  return got;
}

}  // namespace

bool pickPresetFileToLoad(void* owner, const std::string& folder, std::string& path) {
  return pick(owner, false, false, folder, {}, path);
}

bool pickPresetFileToSave(void* owner, bool bank, const std::string& folder, const std::string& name,
                          std::string& path) {
  return pick(owner, true, bank, folder, name, path);
}

}  // namespace yov
