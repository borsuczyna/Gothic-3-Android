#pragma once

namespace movement {

// Only reject a drop when the current floor is known; distant collision cells may not be loaded yet.
inline bool canStepFromFloor(bool onFloor, bool nextFloor, float feetY, float nextY) {
  return !onFloor || (nextFloor && nextY>=feetY-80.f);
  }

}
