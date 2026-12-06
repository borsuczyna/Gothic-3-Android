#pragma once
// The tokens of attacking: of those going for one target only a few strike at a time (Tuning::attackTokens); the
// others keep their distance and circle until a token is free. Those already in a blow keep theirs till it ends,
// the rest go to the nearest. (Ours: the original lets everyone strike - the crowd round the hero on a phone was a
// tangle; with it the fight reads as on the PC recordings, one or two at him at a time.)

#include "combat/types.h"

#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace combat {

class AttackTokens {
  public:
    struct Request {
      FighterId attacker = kNone;
      FighterId target   = kNone;
      float     distance = 0;      // to its target (cm)
      bool      busy     = false;  // in a blow now (keeps its token)
      };
    // hands the tokens out anew; perTarget: how many strike one target at a time
    void assign(const std::vector<Request>& requests, int perTarget);
    bool has(FighterId attacker) const { return holders_.count(attacker)>0; }
    int  count(FighterId target) const { auto it = perTarget_.find(target); return it==perTarget_.end() ? 0 : it->second; }

  private:
    std::unordered_set<FighterId>     holders_;
    std::unordered_map<FighterId,int> perTarget_;
  };

}
