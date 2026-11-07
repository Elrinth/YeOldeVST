// Steinberg's VST 1.x/2.x preset (.fxp) and bank (.fxb) files.
//
// A preset is one program: its name and parameter values ('FxCk'), or an opaque chunk the plugin
// handed out ('FPCh'). A bank is every program: a list of 'FxCk' presets ('FxBk'), or one opaque
// bank chunk ('FBCh'). Numbers are big-endian (files written little-endian by some hosts are
// read too).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace yov {

struct FxProgram {
  std::string name;  // UTF-8
  std::vector<float> params;
};

struct FxFile {
  bool bank = false;
  bool opaque = false;  // chunk instead of programs / parameters
  int32_t fxId = 0;     // the plugin's uniqueID
  int32_t fxVersion = 0;
  // Preset: one program (FxCk: its parameters; FPCh: its name, the chunk holds the rest).
  // Bank: FxBk: every program.
  std::vector<FxProgram> programs;
  std::vector<uint8_t> chunk;   // FPCh / FBCh
  int32_t currentProgram = -1;  // banks of format version 2; -1: not stored
};

// False with a reason if the data is not a preset or bank file.
bool parseFx(const uint8_t* data, size_t size, FxFile& out, std::string& error);
std::vector<uint8_t> writeFx(const FxFile& f);

// Four characters as a plugin ID is usually written ('YOVt'), or the number if they aren't printable.
std::string fxIdText(int32_t id);

}  // namespace yov
