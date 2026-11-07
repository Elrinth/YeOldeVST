// Preset (.fxp) and bank (.fxb) files: what VST 1.x/2.x hosts loaded and saved for a plugin.
#include "common/FxFile.h"
#include "common/Util.h"
#include "plugin/Gui.h"
#include "plugin/Plugin.h"

#include <algorithm>

namespace yov {

bool Plugin::loadPresetFile(const std::string& path, std::string& error) {
  auto h = hosted();
  if (!h || h->dead()) {
    error = "No plugin is loaded.";
    return false;
  }
  std::string data;
  if (!readFile(path, data)) {
    error = "Cannot read " + path + ".";
    return false;
  }
  FxFile f;
  if (!parseFx((const uint8_t*)data.data(), data.size(), f, error)) {
    error = fileNameOf(path) + ": " + error + ".";
    return false;
  }
  const HostedInfo& info = h->info();
  const char* kind = f.bank ? "bank" : "preset";
  if (f.fxId != info.uniqueId) {
    error = fileNameOf(path) + " is a " + kind + " for another plugin (its ID is " + fxIdText(f.fxId) + ", " +
            info.name + "'s is " + fxIdText(info.uniqueId) + ").";
    return false;
  }
  if (f.opaque && !info.usesChunks) {
    error = fileNameOf(path) + " holds data in the plugin's own format, and " + info.name +
            " does not take data that way. It may be from another version of the plugin.";
    return false;
  }

  const int32_t numPrograms = info.numPrograms;
  if (!f.bank) {
    // A preset goes into the current program.
    if (f.opaque) h->setChunk(f.chunk, true);
    else h->setParameters(f.programs[0].params);
    if (!f.programs[0].name.empty()) h->setProgramName(f.programs[0].name);
  } else if (f.opaque) {
    h->setChunk(f.chunk, false);
    // Loading a bank often selects the first program; the one saved as current goes after it.
    if (f.currentProgram >= 0 && f.currentProgram < numPrograms) h->setProgram(f.currentProgram);
  } else {
    // Each program in turn: select it, name it, set its parameters.
    const int32_t was = h->currentProgram();
    const int32_t n = std::min<int32_t>((int32_t)f.programs.size(), std::max(numPrograms, 1));
    for (int32_t i = 0; i < n && !h->dead(); ++i) {
      if (numPrograms > 1) h->setProgram(i);
      h->setProgramName(f.programs[(size_t)i].name);
      h->setParameters(f.programs[(size_t)i].params);
    }
    if (numPrograms > 1 && !h->dead())
      h->setProgram(f.currentProgram >= 0 && f.currentProgram < numPrograms ? f.currentProgram : was);
  }
  if (h->dead()) {
    error = "The plugin crashed while loading " + fileNameOf(path) + ": " + h->deathReason();
    if (gui_) gui_->onCrash();
    return false;
  }
  refreshPrograms(!initializing_);
  knownProgram_ = h->currentProgram();
  notifyParamsChanged(false);
  if (hostState_ && !initializing_) hostState_->mark_dirty(host_);
  if (gui_) gui_->onParamsChanged();
  return true;
}

bool Plugin::savePresetFile(const std::string& path, bool bank, std::string& error) {
  auto h = hosted();
  if (!h || h->dead()) {
    error = "No plugin is loaded.";
    return false;
  }
  const HostedInfo& info = h->info();
  FxFile f;
  f.bank = bank;
  f.fxId = info.uniqueId;
  f.fxVersion = info.version;
  const int32_t current = info.numPrograms > 0 ? h->currentProgram() : -1;
  std::vector<std::string> names = info.numPrograms > 0 ? h->programNames() : std::vector<std::string>();
  auto nameOf = [&](int32_t i) { return i >= 0 && i < (int32_t)names.size() ? names[(size_t)i] : std::string(); };
  auto params = [&] {
    std::vector<float> v((size_t)std::max(0, info.numParams));
    for (size_t i = 0; i < v.size(); ++i) v[i] = h->getParameter((int32_t)i);
    return v;
  };
  f.currentProgram = std::max(0, current);

  if (info.usesChunks) {
    // The plugin's own data, as hosts of the time saved it.
    f.opaque = true;
    if (!h->getChunkOf(!bank, f.chunk)) {
      error = info.name + " handed out no " + (bank ? "bank" : "preset") + " data to save.";
      return false;
    }
    if (bank) {
      f.programs.resize((size_t)std::max(1, info.numPrograms));
      for (size_t i = 0; i < f.programs.size(); ++i) f.programs[i].name = nameOf((int32_t)i);
    } else {
      f.programs.push_back({nameOf(current), {}});
    }
  } else if (!bank || info.numPrograms <= 1) {
    f.programs.push_back({nameOf(current), params()});
  } else {
    // Each program in turn, then the current one again.
    for (int32_t i = 0; i < info.numPrograms && !h->dead(); ++i) {
      h->setProgram(i);
      f.programs.push_back({nameOf(i), params()});
    }
    if (!h->dead()) h->setProgram(current);
  }
  if (h->dead()) {
    error = "The plugin crashed while saving: " + h->deathReason();
    if (gui_) gui_->onCrash();
    return false;
  }
  std::vector<uint8_t> out = writeFx(f);
  if (!writeFileAtomic(path, std::string_view((const char*)out.data(), out.size()))) {
    error = "Cannot write " + path + ".";
    return false;
  }
  return true;
}

std::string Plugin::presetFileName(bool bank) {
  auto h = hosted();
  if (!h) return bank ? "Bank.fxb" : "Preset.fxp";
  std::string name;
  if (!bank && h->info().numPrograms > 0 && !h->dead()) {
    auto names = h->programNames();
    int32_t cur = h->currentProgram();
    if (cur >= 0 && cur < (int32_t)names.size()) name = trim(names[(size_t)cur]);
  }
  if (name.empty()) name = h->info().name.empty() ? loaded_.name : h->info().name;
  for (char& c : name)
    if (std::string_view("\\/:*?\"<>|").find(c) != std::string_view::npos || (unsigned char)c < 32) c = '_';
  if (name.empty()) name = bank ? "Bank" : "Preset";
  return name + (bank ? ".fxb" : ".fxp");
}

}  // namespace yov
