#pragma once

#include <cmath>
#include <utility>

namespace movement {

// Only reject a drop when the current floor is known; distant collision cells may not be loaded yet.
inline bool canStepFromFloor(bool onFloor, bool nextFloor, float feetY, float nextY) {
  return !onFloor || (nextFloor && nextY>=feetY-80.f);
  }

inline bool canFollowGround(float feetY, float groundY) {
  return groundY>=feetY-250.f && groundY<=feetY+120.f;
  }

// Guessed safeguard: only align an unrendered raid participant with a nearby surface at the hero's level.
inline bool canAlignRaidSpawn(float feet, float heroFeet, bool nearBelow, bool foundAbove, float above) {
  return !nearBelow && foundAbove && above>feet+40.f && above<=feet+300.f && above>=heroFeet-120.f &&
         above<=heroFeet+120.f;
  }

inline bool shouldRecoverEmbeddedOrc(bool orc, bool heroVisible, bool alive, bool hasFloor, float heroDistance,
                                     bool hasNearbySurface, float feetY, float surfaceY) {
  const float gap = surfaceY-feetY;
  return orc && heroVisible && alive && !hasFloor && heroDistance<1500.f && hasNearbySurface &&
         gap>40.f && gap<=300.f;
  }

inline std::pair<float,float> embeddedOrcRecoveryOffset(float angle) {
  return {std::sin(angle)*700.f,std::cos(angle)*700.f};
  }

// Approximation: keep the last known support when a ray suddenly finds another level.
inline bool canUpdateRagdollFloor(float previous, float next, float scale) {
  const float difference = next-previous;
  return difference>=-80.f/scale && difference<=80.f/scale;
  }

}
