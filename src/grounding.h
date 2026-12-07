#pragma once

namespace movement {

// Only reject a drop when the current floor is known; distant collision cells may not be loaded yet.
inline bool canStepFromFloor(bool onFloor, bool nextFloor, float feetY, float nextY) {
  return !onFloor || (nextFloor && nextY>=feetY-80.f);
  }

// Guessed safeguard: only align an unrendered raid participant with a nearby surface at the hero's level.
inline bool canAlignRaidSpawn(float feet, float heroFeet, bool nearBelow, bool foundAbove, float above) {
  return !nearBelow && foundAbove && above>feet+40.f && above<=feet+300.f && above>=heroFeet-120.f &&
         above<=heroFeet+120.f;
  }

// Approximation: keep the last known support when a ray suddenly finds another level.
inline bool canUpdateRagdollFloor(float previous, float next, float scale) {
  const float difference = next-previous;
  return difference>=-80.f/scale && difference<=80.f/scale;
  }

}
