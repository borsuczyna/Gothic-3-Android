#pragma once
// Whether a blow meets a body. As the game: the touch of the weapon is the blow (gCTouchDamage_PS) - the blade, as it
// sweeps between two frames, against the capsule of the body. Before it, the cheap test of reach and arc: the target
// within the reach of the body of the kind plus the blade, and within the arc before the one striking. Without a
// known blade (no slot, no eCStrip_PS) reach and arc alone decide.

#include "combat/types.h"

#include <algorithm>

namespace combat {

struct Capsule {
  Vec3  feet;               // the bottom of the upright capsule (the feet)
  float radius = 40.f, height = 180.f;
  Vec3  a() const { return feet+Vec3{0.f,radius,0.f}; }                       // the axis of the capsule
  Vec3  b() const { return feet+Vec3{0.f,std::max<float>(radius,height-radius),0.f}; }
  };

// The reach-only fallback has no weapon pose: it cannot hit a body on a different floor.
inline bool bodiesOverlapVertically(const Vec3& from, float height, const Capsule& target) {
  return from.y<=target.feet.y+target.height && target.feet.y<=from.y+height;
  }

// the least distance between two segments and the points on them
float segmentDistance(const Vec3& p1, const Vec3& q1, const Vec3& p2, const Vec3& q2, Vec3* c1 = nullptr, Vec3* c2 = nullptr);

// reach and arc: target within reach (from the middle of the one striking to the surface of the target) and within
// ±arc of where he faces
bool inReachAndArc(const Vec3& from, float yaw, float reach, float arc, const Capsule& target);

// the blade swept from (a0,b0) the frame before to (a1,b1) now, in substeps, against the capsule; point: where it met
bool bladeMeets(const Vec3& a0, const Vec3& b0, const Vec3& a1, const Vec3& b1, float bladeRadius,
                const Capsule& target, Vec3& point, int substeps = 4);

}
