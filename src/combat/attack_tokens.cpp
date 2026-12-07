#include "combat/attack_tokens.h"

#include <algorithm>

using namespace combat;

void AttackTokens::assign(const std::vector<Request>& requests, int perTarget) {
  const auto before = holders_;
  std::unordered_set<FighterId> busyNow;
  std::unordered_set<FighterId> active;
  for(const auto& r:requests) {
    if(r.target!=kNone) active.insert(r.attacker);
    if(r.target!=kNone && r.busy) {
      busyNow.insert(r.attacker);
      if(!busy_.count(r.attacker)) lastTurn_[r.attacker] = ++nextTurn_;
      }
    }
  for(auto it = lastTurn_.begin(); it!=lastTurn_.end(); )
    if(!active.count(it->first)) it = lastTurn_.erase(it); else ++it;
  busy_ = std::move(busyNow);
  holders_.clear();
  perTarget_.clear();
  std::vector<const Request*> order;
  for(auto& r:requests) if(r.target!=kNone) order.push_back(&r);
  // Keep an ongoing blow, then prefer those who have not attacked for the longest time.
  std::stable_sort(order.begin(),order.end(),[&](const Request* a, const Request* b) {
    if(a->busy!=b->busy) return a->busy;
    const auto turn = [&](FighterId id) {
      const auto it = lastTurn_.find(id);
      return it==lastTurn_.end() ? uint64_t(0) : it->second;
      };
    const uint64_t ta = turn(a->attacker), tb = turn(b->attacker);
    if(ta!=tb) return ta<tb;
    const bool ha = before.count(a->attacker)>0, hb = before.count(b->attacker)>0;
    if(ha!=hb) return ha;
    return a->distance<b->distance;
    });
  for(auto* r:order) {
    int& n = perTarget_[r->target];
    if(n<perTarget || r->busy) { ++n; holders_.insert(r->attacker); }
    }
  }
