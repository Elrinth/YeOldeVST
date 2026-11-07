// The Windows open / save file dialog, for the plugin windows (native and Dear ImGui).
#pragma once

#include <string>

namespace yov {

// The VST preset / bank file dialogs. owner: the window to be modal to (HWND). folder: where to
// start (UTF-8, may be empty); name: the suggested file name when saving. True with the chosen
// path (UTF-8).
bool pickPresetFileToLoad(void* owner, const std::string& folder, std::string& path);
bool pickPresetFileToSave(void* owner, bool bank, const std::string& folder, const std::string& name,
                          std::string& path);

}  // namespace yov
