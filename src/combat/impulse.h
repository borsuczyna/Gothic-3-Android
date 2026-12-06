#pragma once
// The push of a blow: a velocity given to the body struck, along the blow, damped by its mass, stability and armour,
// dying out over the fixed steps of the fight, moved through the same IPhysicsBody::moveAndSlide as any step (walls,
// slopes, the ground) and passed on to the bodies it runs into (CombatSystem::separate).
//
// NOT in the game: on a living target Script_Game.dll gives only the reeling motion (_AI_Stumble 0x1004ab00, the
// body carried by CalcAniVelocity - CombatSystem::stagger does that); a force (AddForceAtPos 7000/10000/15000 by
// gEUseType) only on the dead (ZS_RagDollDead 0x1001c4a0). This push is ours, asked for the feel of a blow on the
// touch screen: every number of it is GUESSED and Tuning::hitImpulse switches it off.

#include "combat/data.h"
#include "combat/interfaces.h"

namespace combat {

// what makes up the push of one blow
struct ImpulseInput {
  Vec3   fromAttacker;            // level, unit: attacker -> victim
  Vec3   swing;                   // level, unit: the way the blade went (0: not known)
  Action action = Action::Attack;
  Outcome outcome = Outcome::Hit;
  int    attackerStrength = 10;
  float  attackerMass = 80.f;
  const BodyPhysics* victim = nullptr;
  int    victimImpactProtection = 0;   // percent (FighterData::protection[1])
  };

// the velocity (cm/s, level) the victim gets; zero under Tuning::impulseMinSpeed
Vec3 hitImpulse(const ImpulseInput& in, const Tuning& t);

// the push going on of one body
struct Knockback {
  Vec3  vel;                      // cm/s, level
  float travelled = 0;            // cm since the last blow (the log)
  bool  active() const { return dot(vel,vel)>1.f; }
  };

// what one step of it met
struct KnockbackStep {
  Vec3  moved;                    // cm
  bool  wall = false;             // cut short by the world
  Vec3  wallNormal;               // level, unit: away from what stopped it
  float speedAtWall = 0;          // cm/s when it met it
  };

// one fixed step: moved by vel*dt through the body (slides along walls), the velocity cut to what the world let
// through and damped (exp(-dt/tau))
KnockbackStep stepKnockback(Knockback& k, IPhysicsBody& body, float dt, float tau);

// two bodies in contact: the closing speed along n (a -> b) shared by their masses (inelastic: they go on together)
void shareMomentum(Knockback& a, float massA, Knockback& b, float massB, const Vec3& n);

}
