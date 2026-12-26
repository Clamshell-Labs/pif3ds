#include "world/script.h"

#include <cstring>

#include "core/bytes.h"

namespace pif::world {

namespace {
const char* const kNativeNames[] = {
#define PIF_NATIVE(id, name) name,
#include "world/natives.inc"
#undef PIF_NATIVE
};
constexpr int kNativeTotal = static_cast<int>(sizeof kNativeNames / sizeof kNativeNames[0]);
}  // namespace

const char* native_name(Native n) {
  const int i = static_cast<int>(n);
  return i < kNativeTotal ? kNativeNames[i] : "?";
}

const char* Script::str(uint16_t addr) const {
  if (!base || static_cast<size_t>(addr) + 3 > size) return "";
  const uint16_t len = rd16(base + addr);
  if (static_cast<size_t>(addr) + 2 + len + 1 > size) return "";
  return reinterpret_cast<const char*>(base + addr + 2);
}

size_t route_size(const uint8_t* r, size_t avail) {
  if (!r || avail < 2) return 0;
  size_t i = 1;  // flags
  while (i < avail) {
    const uint8_t c = r[i];
    size_t n = 1;
    switch (c) {
      case kRouteEnd: return i + 1;
      case kRouteJump: n = 3; break;
      case kRouteWait: case kRouteSwitchOn: case kRouteSwitchOff: n = 3; break;
      case kRouteSpeed: case kRouteFreq: case kRouteOpacity: case kRouteAnimation: n = 2; break;
      case kRouteGraphic: n = 5; break;
      default: break;
    }
    i += n;
  }
  return 0;  // unterminated
}

bool ScriptData::load(const PackView& data) {
  *this = ScriptData{};
  cevt_ = data.find(fourcc("CEVT"));
  ssws_ = data.find(fourcc("SSWS"));
  itmn_ = data.find(fourcc("ITMN"));
  itmd_ = data.find(fourcc("ITMD"));
  anim_ = data.find(fourcc("ANIM"));
  mnam_ = data.find(fourcc("MNAM"));
  if (mnam_ && (mnam_.size < 4 || 4 + 8u * rd16(mnam_.data) > mnam_.size)) mnam_ = PackRecord{};
  qust_ = data.find(fourcc("QUST"));
  if (qust_ && (qust_.size < 4 || 4 + 16u * rd16(qust_.data) > qust_.size)) qust_ = PackRecord{};
  qstl_ = data.find(fourcc("QSTL"));
  flwr_ = data.find(fourcc("FLWR"));
  if (flwr_ && (flwr_.size < 4 || 4 + 12u * rd16(flwr_.data) > flwr_.size)) flwr_ = PackRecord{};
  if (!qust_ || (qstl_ && (qstl_.size < 4 || rd16(qstl_.data) != rd16(qust_.data) || 4 + 12u * rd16(qstl_.data) > qstl_.size)))
    qstl_ = PackRecord{};
  if (cevt_) {
    if (cevt_.size < 4) return false;
    ce_count_ = rd16(cevt_.data);
    if (4 + 12u * ce_count_ > cevt_.size) return false;
  }
  if (ssws_) {
    if (ssws_.size < 4) return false;
    ss_count_ = rd16(ssws_.data);
    if (4 + 12u * ss_count_ > ssws_.size) return false;
    for (int i = 0; i < ss_count_; ++i) {
      const int id = rd16(ssws_.data + 4 + 12 * i);
      if (id > 0 && id < 4096) sw_bits_[id >> 3] |= static_cast<uint8_t>(1u << (id & 7));
    }
  }
  if (itmn_) {
    if (itmn_.size < 4) return false;
    item_count_ = rd16(itmn_.data);
    if (4 + 16u * item_count_ > itmn_.size) return false;
    if (itmd_ && (itmd_.size < 4 || rd16(itmd_.data) != item_count_ || 4 + 12u * item_count_ > itmd_.size))
      itmd_ = PackRecord{};
  }
  bttr_ = data.find(fourcc("BTTR"));
  e4rm_ = data.find(fourcc("E4RM"));
  if (e4rm_ && (e4rm_.size < 4 || e4rm_.size < 4 + 8u * rd16(e4rm_.data))) e4rm_ = PackRecord{};
  gallery_.load(data.find(fourcc("GALR")));
  cards_.load(data.find(fourcc("CARD")));
  wear_.load(data.find(fourcc("WEAR")));
  town_map_.load(data.find(fourcc("TMAP")));
  if (bttr_ && (bttr_.size < 4 || 4 + 12u * rd16(bttr_.data) + 16u * rd16(bttr_.data + 2) > bttr_.size)) bttr_ = PackRecord{};
  if (const PackRecord natv = data.find(fourcc("NATV")); natv && natv.size >= 2) {
    const int n = rd16(natv.data);
    const char* p = reinterpret_cast<const char*>(natv.data + 2);
    const char* end = reinterpret_cast<const char*>(natv.data + natv.size);
    for (int i = 0; i < n && i < kMaxNatives && p < end; ++i) {
      const size_t len = strnlen(p, static_cast<size_t>(end - p));
      natives_[i] = Native::Unknown;
      for (int k = 0; k < kNativeTotal; ++k) {
        if (std::strlen(kNativeNames[k]) == len && std::memcmp(kNativeNames[k], p, len) == 0) {
          natives_[i] = static_cast<Native>(k);
          break;
        }
      }
      p += len + 1;
      native_count_ = i + 1;
    }
  }
  return true;
}

const char* ScriptData::bttr_text(uint32_t offset) const {
  return offset < bttr_.size ? reinterpret_cast<const char*>(bttr_.data + offset) : "";
}

bool ScriptData::trainer_class(uint32_t hash, ClassInfo* out) const {
  const int n = bttr_ ? rd16(bttr_.data) : 0;
  for (int i = 0; i < n; ++i) {
    const uint8_t* c = bttr_.data + 4 + 12 * i;
    if (rd32(c) != hash) continue;
    *out = {bttr_text(rd32(c + 4)), rd16(c + 8), rd16(c + 10)};
    return true;
  }
  return false;
}

int ScriptData::frontier_trainers() const { return bttr_ ? rd16(bttr_.data + 2) : 0; }

bool ScriptData::frontier_trainer(int index, FrontierTrainer* out) const {
  if (index < 0 || index >= frontier_trainers()) return false;
  const uint8_t* classes = bttr_.data + 4;
  const uint8_t* t = classes + 12 * rd16(bttr_.data) + 16 * index;
  if (rd16(t) >= rd16(bttr_.data)) return false;
  *out = {rd32(classes + 12 * rd16(t)), bttr_text(rd32(t + 4)), bttr_text(rd32(t + 8)), bttr_text(rd32(t + 12))};
  return true;
}

Script ScriptData::common_event(int id) const {
  if (id < 0 || id >= ce_count_) return {};
  const uint8_t* e = cevt_.data + 4 + 12 * id;
  const uint32_t off = rd32(e);
  const uint16_t len = rd16(e + 4);
  if (len == 0 || off + len > cevt_.size) return {};
  return Script{cevt_.data + off, len};
}

const char* ScriptData::map_name(int id) const {
  for (int i = 0, n = mnam_ ? rd16(mnam_.data) : 0; i < n; ++i) {
    const uint8_t* e = mnam_.data + 4 + 8 * i;
    if (rd16(e) == id && rd32(e + 4) < mnam_.size) return reinterpret_cast<const char*>(mnam_.data + rd32(e + 4));
  }
  return "";
}

uint8_t ScriptData::common_trigger(int id) const {
  return id >= 0 && id < ce_count_ ? cevt_.data[4 + 12 * id + 6] : 0;
}

uint16_t ScriptData::common_switch(int id) const {
  return id >= 0 && id < ce_count_ ? rd16(cevt_.data + 4 + 12 * id + 8) : 0;
}

Script ScriptData::script_switch(int id) const {
  if (!is_script_switch(id)) return {};
  for (int i = 0; i < ss_count_; ++i) {
    const uint8_t* e = ssws_.data + 4 + 12 * i;
    if (rd16(e) != id) continue;
    const uint32_t off = rd32(e + 4);
    const uint16_t len = rd16(e + 8);
    if (off + len > ssws_.size) return {};
    return Script{ssws_.data + off, len};
  }
  return {};
}

const uint8_t* ScriptData::find_item(uint32_t hash) const {
  int lo = 0, hi = item_count_ - 1;
  while (lo <= hi) {
    const int mid = (lo + hi) / 2;
    const uint8_t* e = itmn_.data + 4 + 16 * mid;
    const uint32_t h = rd32(e);
    if (h == hash) return e;
    if (h < hash) lo = mid + 1;
    else hi = mid - 1;
  }
  return nullptr;
}

const char* ScriptData::item_name(uint32_t hash, bool plural) const {
  const uint8_t* e = find_item(hash);
  if (!e) return nullptr;
  const uint32_t off = rd32(e + (plural ? 8 : 4));
  return off < itmn_.size ? reinterpret_cast<const char*>(itmn_.data + off) : nullptr;
}

uint32_t ScriptData::item_at(int i) const {
  return i >= 0 && i < item_count_ ? rd32(itmn_.data + 4 + 16 * i) : 0;
}

int ScriptData::item_pocket(uint32_t hash) const {
  const uint8_t* e = find_item(hash);
  return e ? e[14] : 0;
}

bool ScriptData::follower_sheet(int map, int event, FollowerSheet* out) const {
  const int n = flwr_ ? rd16(flwr_.data) : 0;
  for (int i = 0; i < n; ++i) {
    const uint8_t* p = flwr_.data + 4 + 12 * i;
    if (rd16(p) != map || rd16(p + 2) != event) continue;
    *out = {rd32(p + 4), p[8], p[9]};
    return true;
  }
  return false;
}

bool ScriptData::quest_info(uint32_t id, QuestInfo* out) const {
  const int n = qust_ ? rd16(qust_.data) : 0;
  for (int i = 0; i < n; ++i) {
    const uint8_t* e = qust_.data + 4 + 16 * i;
    if (rd32(e) != id) continue;
    const uint32_t name = rd32(e + 4), desc = rd32(e + 8);
    if (name >= qust_.size || desc >= qust_.size) return false;
    out->name = reinterpret_cast<const char*>(qust_.data + name);
    out->description = reinterpret_cast<const char*>(qust_.data + desc);
    out->kind = e[12];
    if (!qstl_) return true;  // packs from before converter version 36
    const uint8_t* l = qstl_.data + 4 + 12 * i;
    if (rd32(l) < qstl_.size) out->place = reinterpret_cast<const char*>(qstl_.data + rd32(l));
    out->picture = rd32(l + 4);
    out->frame_w = l[8];
    out->frame_h = l[9];
    return true;
  }
  return false;
}

bool ScriptData::item_info(uint32_t hash, ItemInfo* out) const {
  const uint8_t* e = find_item(hash);
  if (!e) return false;
  *out = ItemInfo{};
  out->pocket = e[14];
  if (!itmd_) return true;
  const uint8_t* d = itmd_.data + 4 + 12 * ((e - itmn_.data - 4) / 16);
  const uint32_t off = rd32(d);
  if (off < itmd_.size) out->description = reinterpret_cast<const char*>(itmd_.data + off);
  out->price = rd32(d + 4);
  out->field_use = d[8];
  out->battle_use = d[9];
  out->type = d[10];
  return true;
}

size_t op_size(const uint8_t* p, size_t avail) {
  switch (static_cast<Op>(p[0])) {
    case Op::End: case Op::Pop: case Op::Dup: case Op::GetEventId: case Op::Eq: case Op::Ne: case Op::Lt: case Op::Le:
    case Op::Gt: case Op::Ge: case Op::Add: case Op::Sub: case Op::Mul: case Op::Div: case Op::Mod: case Op::Not:
    case Op::Neg: case Op::WaitMove: case Op::Erase:
      return 1;
    case Op::PushBool: case Op::GetSelf: case Op::Transparent: return 2;
    case Op::Jmp: case Op::Jf: case Op::JfKeep: case Op::JtKeep: case Op::PushStr: case Op::GetSw: case Op::GetVar:
    case Op::SetSw: case Op::SetVar: case Op::Wait: case Op::SelfSw: case Op::Transfer: case Op::CallCommon:
    case Op::Unsupported: case Op::ScriptUnsupported:
      return 3;
    case Op::GetChar: case Op::Call: case Op::Text: return 4;
    case Op::PushI32: case Op::SetEventPos: case Op::MoveRoute: return 5;
    case Op::Switches: case Op::VarOp: return 6;
    case Op::Tone: return 11;
    case Op::PicShow: case Op::PicMove: return 14;
    case Op::PicRotate: return 4;
    case Op::PicErase: return 2;
    case Op::Panorama: return 5;
    case Op::Fog: return 11;
    case Op::FogFade: return 4;
    case Op::FogTone: return 9;
    case Op::Animation: return 4;
    case Op::Scroll: case Op::Shake: return 5;
    case Op::Flash: return 7;
    case Op::Choices: return avail > 1 ? 3 + 2u * p[1] : 0;
  }
  return 0;
}

}  // namespace pif::world
