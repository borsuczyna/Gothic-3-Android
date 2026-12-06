#include "combat/attack_tokens.h"

#include <algorithm>

using namespace combat;

void AttackTokens::assign(const std::vector<Request>& requests, int perTarget) {
  const auto before = holders_;
  holders_.clear();
  perTarget_.clear();
  std::vector<const Request*> order;
  for(auto& r:requests) if(r.target!=kNone) order.push_back(&r);
  // first those in a blow, then those that had one (no flicker), then the nearest
  std::stable_sort(order.begin(),order.end(),[&](const Request* a, const Request* b) {
    if(a->busy!=b->busy) return a->busy;
    const bool ha = before.count(a->attacker)>0, hb = before.count(b->attacker)>0;
    if(ha!=hb) return ha;
    return a->distance<b->distance;
    });
  for(auto* r:order) {
    int& n = perTarget_[r->target];
    if(n<perTarget || r->busy) { ++n; holders_.insert(r->attacker); }
    }
  }
