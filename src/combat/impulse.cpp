#include "combat/impulse.h"

#include <algorithm>

namespace combat {

Vec3 hitImpulse(const ImpulseInput& in, const Tuning& t) {
  if(!t.hitImpulse || !in.victim) return {};
  // the way: from the attacker, bent by the swing of the blade (a cut from the right throws to the left)
  Vec3 dir = flat(in.fromAttacker);
  if(dot(in.swing,in.swing)>0.25f) dir = dir*(1.f-t.impulseSwingMix)+flat(in.swing)*t.impulseSwingMix;
  dir = normalize(dir);
  if(dot(dir,dir)<0.25f) return {};

  // the momentum of the blow: of a body of the attacker's mass at the base speed, by the kind of attack and the
  // strength behind it
  float mul = in.action==Action::PowerAttack ? t.impulsePowerMul : in.action==Action::QuickAttack ? t.impulseQuickMul : 1.f;
  switch(in.outcome) {
    case Outcome::Blocked:     mul *= t.impulseBlockMul;  break;   // held on the weapon: pushed back less
    case Outcome::GuardBroken: mul *= t.impulseBrokenMul; break;   // the parade broken: thrown harder
    case Outcome::Killed:      mul *= t.impulseKillMul;   break;
    case Outcome::Parried:
    case Outcome::Dodged:      return {};
    default: break;
    }
  const float strength = std::clamp(0.8f+0.004f*float(in.attackerStrength),0.8f,1.4f);
  const float attMass  = std::clamp(in.attackerMass,20.f,400.f);
  const float momentum = t.impulseBaseSpeed*t.impulseRefMass*mul*strength*std::sqrt(attMass/t.impulseRefMass);

  // what holds the victim: its mass, its stance, the padding of its armour against blunt force
  const BodyPhysics& v = *in.victim;
  float speed = momentum/std::max(10.f,v.mass);
  speed *= 1.f-std::clamp(v.stability,0.f,1.f);
  speed *= 1.f-t.impulseArmorDamp*std::clamp(float(in.victimImpactProtection),0.f,100.f)/100.f;
  speed  = std::min(speed,t.impulseMaxSpeed);
  if(speed<t.impulseMinSpeed) return {};
  return dir*speed;
  }

KnockbackStep stepKnockback(Knockback& k, IPhysicsBody& body, float dt, float tau) {
  KnockbackStep r;
  if(!k.active() || dt<=0.f) { k.vel = {}; return r; }
  const Vec3 want = k.vel*dt;
  r.moved = body.moveAndSlide(want);
  const float wl = length(want), ml = length(flat(r.moved));
  k.travelled += ml;
  if(wl>1e-3f && ml<wl*0.6f) {
    // the world took most of it: what went on slides along, the rest is lost on the wall
    r.wall = true;
    r.speedAtWall = length(k.vel);
    r.wallNormal  = normalize(flat(r.moved-want));
    k.vel = ml>1e-3f ? flat(r.moved)*(1.f/dt) : Vec3{};
    }
  k.vel = k.vel*std::exp(-dt/std::max(0.01f,tau));
  if(dot(k.vel,k.vel)<25.f) k.vel = {};             // under 5 cm/s: at rest
  return r;
  }

void shareMomentum(Knockback& a, float massA, Knockback& b, float massB, const Vec3& n) {
  const float closing = dot(a.vel-b.vel,n);
  if(closing<=0.f) return;
  const float ma = std::max(1.f,massA), mb = std::max(1.f,massB);
  const float j = closing*ma*mb/(ma+mb);           // perfectly inelastic along n
  a.vel = a.vel-n*(j/ma);
  b.vel = b.vel+n*(j/mb);
  }

}
