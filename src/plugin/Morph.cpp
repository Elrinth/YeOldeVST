// Morph and mutate: snapshots A and B of every parameter of the hosted plugin, a blend between
// them, children of the two (each parameter from one or the other) and random nudges.
#include "plugin/Gui.h"
#include "plugin/Plugin.h"

#include <algorithm>
#include <random>

namespace yov {

namespace {

constexpr size_t kMaxUndo = 32;

std::mt19937& rng() {
  static std::mt19937 r{std::random_device{}()};
  return r;
}

}  // namespace

bool Plugin::morphAvailable() const {
  auto h = hosted();
  return h && !h->dead() && h->info().numParams > 0;
}

bool Plugin::morphHas(int slot) const {
  auto h = hosted();
  const auto& v = slot ? morph_.b : morph_.a;
  return h && !v.empty() && v.size() == (size_t)h->info().numParams;
}

bool Plugin::morphReady() const { return morphAvailable() && morphHas(0) && morphHas(1); }

std::vector<float> Plugin::currentParams() {
  auto h = hosted();
  std::vector<float> v(h ? (size_t)std::max(0, h->info().numParams) : 0);
  for (size_t i = 0; i < v.size(); ++i) v[i] = h->getParameter((int32_t)i);
  return v;
}

void Plugin::applyParams(const std::vector<float>& values) {
  auto h = hosted();
  if (!h || h->dead()) return;
  h->setParameters(values);
  if (h->dead()) {
    if (gui_) gui_->onCrash();
    return;
  }
  notifyParamsChanged(false);
  if (hostState_ && !initializing_) hostState_->mark_dirty(host_);
  if (gui_) gui_->onParamsChanged();
}

void Plugin::morphPushUndo() {
  morph_.undo.push_back(currentParams());
  if (morph_.undo.size() > kMaxUndo) morph_.undo.erase(morph_.undo.begin());
}

void Plugin::morphSet(int slot) {
  if (!morphAvailable()) return;
  (slot ? morph_.b : morph_.a) = currentParams();
  // The slider shows where the sound now is: at the end just set.
  morph_.pos = slot ? 1.f : 0.f;
  if (hostState_ && !initializing_) hostState_->mark_dirty(host_);
}

void Plugin::morphBeginDrag() {
  if (morphReady()) morphPushUndo();
}

void Plugin::morphTo(float pos) {
  if (!morphReady()) return;
  morph_.pos = std::clamp(pos, 0.f, 1.f);
  std::vector<float> v(morph_.a.size());
  for (size_t i = 0; i < v.size(); ++i) v[i] = morph_.a[i] + (morph_.b[i] - morph_.a[i]) * morph_.pos;
  applyParams(v);
}

void Plugin::morphBreed() {
  if (!morphReady()) return;
  morphPushUndo();
  std::bernoulli_distribution fromB(0.5);
  std::vector<float> v(morph_.a.size());
  for (size_t i = 0; i < v.size(); ++i) v[i] = fromB(rng()) ? morph_.b[i] : morph_.a[i];
  applyParams(v);
}

void Plugin::morphMutate(float amount) {
  if (!morphAvailable()) return;
  morphPushUndo();
  std::uniform_real_distribution<float> nudge(-amount, amount);
  std::vector<float> v = morph_.undo.back();
  for (float& x : v) x = std::clamp(x + nudge(rng()), 0.f, 1.f);
  applyParams(v);
}

void Plugin::morphUndo() {
  if (morph_.undo.empty() || !morphAvailable()) return;
  std::vector<float> v = std::move(morph_.undo.back());
  morph_.undo.pop_back();
  applyParams(v);
}

}  // namespace yov
