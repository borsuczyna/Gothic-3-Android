#pragma once
// The tokens of attacking: of those going for one target only a few strike at a time (Tuning::attackTokens); the
// others keep their distance and circle until a token is free. Those already in a blow keep theirs till it ends,
// the rest go to those who have waited longest, with distance as a tie-breaker. This scheduling is a port
// approximation, not the original game's A.I.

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
    std::unordered_set<FighterId>     busy_;
    std::unordered_map<FighterId,uint64_t> lastTurn_;
    uint64_t                         nextTurn_ = 0;
  };

}
