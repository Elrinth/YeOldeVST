#include "common/FxFile.h"

#include "common/Util.h"

#include <algorithm>
#include <cstring>

namespace yov {

namespace {

constexpr uint32_t fourcc(const char (&s)[5]) {
  return (uint32_t(uint8_t(s[0])) << 24) | (uint32_t(uint8_t(s[1])) << 16) | (uint32_t(uint8_t(s[2])) << 8) |
         uint32_t(uint8_t(s[3]));
}
constexpr uint32_t kCcnK = fourcc("CcnK");
constexpr uint32_t kFxCk = fourcc("FxCk");  // preset: parameters
constexpr uint32_t kFPCh = fourcc("FPCh");  // preset: chunk
constexpr uint32_t kFxBk = fourcc("FxBk");  // bank: presets
constexpr uint32_t kFBCh = fourcc("FBCh");  // bank: chunk
constexpr size_t kNameSize = 28;
constexpr size_t kFutureSize = 128;
constexpr uint32_t kMaxCount = 1u << 20;  // parameters or programs: more is a broken file

uint32_t swap32(uint32_t v) { return (v >> 24) | ((v >> 8) & 0xFF00) | ((v << 8) & 0xFF0000) | (v << 24); }

struct Reader {
  const uint8_t* p;
  size_t size;
  size_t pos = 0;
  bool littleEndian = false;

  size_t left() const { return size - pos; }
  bool u32(uint32_t& v) {
    if (left() < 4) return false;
    v = (uint32_t(p[pos]) << 24) | (uint32_t(p[pos + 1]) << 16) | (uint32_t(p[pos + 2]) << 8) | uint32_t(p[pos + 3]);
    if (littleEndian) v = swap32(v);
    pos += 4;
    return true;
  }
  bool i32(int32_t& v) {
    uint32_t u;
    if (!u32(u)) return false;
    v = (int32_t)u;
    return true;
  }
  bool f32(float& v) {
    uint32_t u;
    if (!u32(u)) return false;
    std::memcpy(&v, &u, 4);
    return true;
  }
  bool skip(size_t n) {
    if (left() < n) return false;
    pos += n;
    return true;
  }
};

struct Writer {
  std::vector<uint8_t> out;
  void u32(uint32_t v) {
    for (int s = 24; s >= 0; s -= 8) out.push_back(uint8_t(v >> s));
  }
  void f32(float v) {
    uint32_t u;
    std::memcpy(&u, &v, 4);
    u32(u);
  }
  void bytes(const void* d, size_t n) { out.insert(out.end(), (const uint8_t*)d, (const uint8_t*)d + n); }
  void zeros(size_t n) { out.insert(out.end(), n, 0); }
  // A block's byteSize: everything after the size field itself.
  void patchSize(size_t start) {
    uint32_t n = uint32_t(out.size() - start - 8);
    for (int i = 0; i < 4; ++i) out[start + 4 + i] = uint8_t(n >> (24 - 8 * i));
  }
};

std::string readName(Reader& r) {
  char buf[kNameSize + 1] = {};
  std::memcpy(buf, r.p + r.pos, kNameSize);
  r.pos += kNameSize;
  return fromPluginString(buf, kNameSize);
}

void writeName(Writer& w, const std::string& utf8) {
  char buf[kNameSize] = {};
  std::string s = toPluginString(utf8);
  std::memcpy(buf, s.data(), std::min(s.size(), kNameSize - 1));
  w.bytes(buf, kNameSize);
}

// One preset block, from its 'CcnK'. Inside a bank (chunkOut null) only parameter presets belong.
bool readProgram(Reader& r, FxFile& f, FxProgram& prog, std::vector<uint8_t>* chunkOut, std::string& error) {
  uint32_t magic = 0, fxMagic = 0, byteSize = 0;
  int32_t version = 0, fxId = 0, fxVersion = 0, count = 0;
  if (!r.u32(magic) || magic != kCcnK || !r.u32(byteSize) || !r.u32(fxMagic) || !r.i32(version) || !r.i32(fxId) ||
      !r.i32(fxVersion) || !r.i32(count) || r.left() < kNameSize) {
    error = "the file is damaged (a preset in it is cut short)";
    return false;
  }
  if (fxMagic != kFxCk && !(chunkOut && fxMagic == kFPCh)) {
    error = chunkOut ? "not a VST preset file" : "the bank holds something other than presets";
    return false;
  }
  if (chunkOut) {
    f.fxId = fxId;
    f.fxVersion = fxVersion;
  }
  prog.name = readName(r);
  if (fxMagic == kFPCh) {
    int32_t size = 0;
    if (!r.i32(size) || size < 0 || (size_t)size > r.left()) {
      error = "the file is damaged (its data is cut short)";
      return false;
    }
    f.opaque = true;
    chunkOut->assign(r.p + r.pos, r.p + r.pos + size);
    r.pos += (size_t)size;
    return true;
  }
  if (count < 0 || (uint32_t)count > kMaxCount || (size_t)count * 4 > r.left()) {
    error = "the file is damaged (its parameters are cut short)";
    return false;
  }
  prog.params.resize((size_t)count);
  for (auto& v : prog.params) r.f32(v);
  return true;
}

void writeProgram(Writer& w, int32_t fxId, int32_t fxVersion, const FxProgram& prog, const std::vector<uint8_t>* chunk) {
  size_t start = w.out.size();
  w.u32(kCcnK);
  w.u32(0);
  w.u32(chunk ? kFPCh : kFxCk);
  w.u32(1);  // format version
  w.u32((uint32_t)fxId);
  w.u32((uint32_t)fxVersion);
  w.u32(uint32_t(prog.params.size()));
  writeName(w, prog.name);
  if (chunk) {
    w.u32(uint32_t(chunk->size()));
    w.bytes(chunk->data(), chunk->size());
  } else {
    for (float v : prog.params) w.f32(v);
  }
  w.patchSize(start);
}

}  // namespace

bool parseFx(const uint8_t* data, size_t size, FxFile& out, std::string& error) {
  out = FxFile{};
  Reader r{data, size};
  uint32_t magic = 0, fxMagic = 0;
  if (!r.u32(magic)) {
    error = "the file is empty";
    return false;
  }
  if (magic == swap32(kCcnK)) r.littleEndian = true;
  else if (magic != kCcnK) {
    error = "not a VST preset or bank file (.fxp / .fxb)";
    return false;
  }
  r.pos = 8;
  if (!r.u32(fxMagic)) {
    error = "the file is damaged (cut short)";
    return false;
  }
  r.pos = 0;
  if (fxMagic == kFxCk || fxMagic == kFPCh) {
    out.programs.resize(1);
    return readProgram(r, out, out.programs[0], &out.chunk, error);
  }
  if (fxMagic != kFxBk && fxMagic != kFBCh) {
    error = "not a VST preset or bank file (.fxp / .fxb)";
    return false;
  }
  out.bank = true;
  int32_t version = 0, count = 0;
  r.pos = 12;
  if (!r.i32(version) || !r.i32(out.fxId) || !r.i32(out.fxVersion) || !r.i32(count) || r.left() < kFutureSize) {
    error = "the file is damaged (cut short)";
    return false;
  }
  size_t future = r.pos;
  if (version >= 2) r.i32(out.currentProgram);
  r.pos = future + kFutureSize;
  if (fxMagic == kFBCh) {
    int32_t chunkSize = 0;
    if (!r.i32(chunkSize) || chunkSize < 0 || (size_t)chunkSize > r.left()) {
      error = "the file is damaged (its data is cut short)";
      return false;
    }
    out.opaque = true;
    out.chunk.assign(r.p + r.pos, r.p + r.pos + chunkSize);
    return true;
  }
  if (count < 0 || (uint32_t)count > kMaxCount) {
    error = "the file is damaged (it claims " + std::to_string(count) + " programs)";
    return false;
  }
  out.programs.resize((size_t)count);
  for (auto& prog : out.programs)
    if (!readProgram(r, out, prog, nullptr, error)) return false;
  return true;
}

std::vector<uint8_t> writeFx(const FxFile& f) {
  Writer w;
  if (!f.bank) {
    FxProgram empty;
    const FxProgram& prog = f.programs.empty() ? empty : f.programs[0];
    writeProgram(w, f.fxId, f.fxVersion, prog, f.opaque ? &f.chunk : nullptr);
    return w.out;
  }
  w.u32(kCcnK);
  w.u32(0);
  w.u32(f.opaque ? kFBCh : kFxBk);
  w.u32(2);  // format version 2: the current program is stored
  w.u32((uint32_t)f.fxId);
  w.u32((uint32_t)f.fxVersion);
  w.u32(uint32_t(f.programs.size()));
  w.u32((uint32_t)std::max(0, f.currentProgram));
  w.zeros(kFutureSize - 4);
  if (f.opaque) {
    w.u32(uint32_t(f.chunk.size()));
    w.bytes(f.chunk.data(), f.chunk.size());
  } else {
    for (auto& prog : f.programs) writeProgram(w, f.fxId, f.fxVersion, prog, nullptr);
  }
  w.patchSize(0);
  return w.out;
}

std::string fxIdText(int32_t id) {
  char c[4] = {char(uint32_t(id) >> 24), char(uint32_t(id) >> 16), char(uint32_t(id) >> 8), char(id)};
  for (char ch : c)
    if (ch < 32 || ch > 126) return std::to_string(id);
  return "'" + std::string(c, 4) + "'";
}

}  // namespace yov
