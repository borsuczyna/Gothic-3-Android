#pragma once
// The soft lock of the fight: whom a fighter turns to and strikes. Among the bodies before it (a cone round where it
// faces, or where the player aims the camera) the best by distance and angle; the one it fights already and those
// fighting it count more (no jumping from one to the other in a crowd). Pure functions: tested on their own.

#include "combat/types.h"

#include <algorithm>
#include <vector>

namespace combat {

// Approximation until navigation can distinguish floors: permit slopes, but not a distant floor directly above/below.
inline bool sameCombatArea(const Vec3& a, const Vec3& b) {
  const Vec3 d = b-a;
  return std::fabs(d.y)<=std::max(180.f,length(flat(d))*0.4f);
  }

struct TargetCandidate {
  FighterId id = kNone;
  Vec3      pos;
  float     radius = 40.f;
  bool      hostile = false;     // fights the one choosing (goes for it, or is of an enemy team)
  };

struct SoftLockParams {
  float arc       = 1.05f;   // half angle of the cone (rad): ±60 deg
  float range     = 450.f;   // to the surface of the body (cm)
  float stick     = 0.35f;   // the current target is kept unless another is clearly better (score units)
  float hostileBonus = 0.5f; // an enemy before a bystander
  };

// the best target for one at 'from' facing 'yaw' (kNone: nobody in the cone); current: the one it has now
FighterId pickTarget(const Vec3& from, float yaw, const std::vector<TargetCandidate>& cands, FighterId current,
                     const SoftLockParams& p);

// the yaw from 'from' to 'to' (the turning of the soft lock)
inline float yawTo(const Vec3& from, const Vec3& to) { const Vec3 d = flat(to-from); return std::atan2(d.x,d.z); }

// one step of turning from 'yaw' towards 'want' by at most maxStep (rad), the short way
float turnTowards(float yaw, float want, float maxStep);

}
