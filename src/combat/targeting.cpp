#include "combat/targeting.h"

#include <algorithm>

using namespace combat;

FighterId combat::pickTarget(const Vec3& from, float yaw, const std::vector<TargetCandidate>& cands, FighterId current,
                             const SoftLockParams& p) {
  FighterId best = kNone;
  float     bestScore = 1e30f;
  int       bestPrio = -1;
  const Vec3 fwd = forwardOf(yaw);
  auto prio = [](const TargetCandidate& c) { return c.priority!=0 ? c.priority : (c.hostile ? 3 : 1); };
  for(auto& c:cands) {
    if(prio(c)<0) continue;
    if(!sameCombatArea(from,c.pos)) continue;
    const Vec3  d    = flat(c.pos-from);
    const float dist = length(d);
    const float surf = std::max(0.f,dist-c.radius);
    // the current one is held a little farther and a little wider (it does not drop out at the edge of the cone)
    const float range = p.range*(c.id==current ? 1.3f : 1.f);
    if(surf>range) continue;
    float ang = 0.f;
    if(dist>1.f) ang = std::acos(std::clamp(dot(d*(1.f/dist),fwd),-1.f,1.f));
    // the cone widened by the size of the body at its distance (a big one is met at its edge)
    const float widen = dist>1.f ? std::atan2(c.radius,dist) : 3.1416f;
    const float arc = p.arc*(c.id==current ? 1.3f : 1.f)+widen;
    if(ang>arc) continue;
    float score = surf/std::max(1.f,p.range) + 0.7f*ang/std::max(0.05f,p.arc);
    if(c.id==current) score -= p.stick;
    if(c.hostile)     score -= p.hostileBonus;
    // a higher priority wins whatever its score (a bystander is not chosen while an enemy is in the cone)
    const int pr = prio(c);
    if(pr>bestPrio || (pr==bestPrio && score<bestScore)) { bestPrio = pr; bestScore = score; best = c.id; }
    }
  return best;
  }

float combat::turnTowards(float yaw, float want, float maxStep) {
  const float diff = std::remainder(want-yaw,6.2831853f);
  return yaw + std::clamp(diff,-maxStep,maxStep);
  }
