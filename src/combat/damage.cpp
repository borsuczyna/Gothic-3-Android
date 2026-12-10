#include "combat/damage.h"
#include "g3/rules.h"

using namespace combat;
namespace rules = g3::rules;

namespace {
bool humanOrOrc(const FighterData& f) { return f.species==0 || f.species==5 || f.kind.empty() || f.kind=="orc"; }
}

int combat::blowDamage(const DamageInput& in, bool alt) {
  if(!in.attacker || !in.victim) return 0;
  const FighterData& a = *in.attacker;
  const FighterData& v = *in.victim;
  const int wd = in.weapon && !in.weapon->fist ? in.weapon->damage : 0;
  int dmg = a.hero ? rules::heroBlow(wd,1.f,a.strength,0,in.skillBonus) : a.strength;
  // a creature (neither a man nor an orc) on one that is: a tenth, a summoned one half (OnHit 0x1002bff3)
  if(!a.hero && !v.hero && !humanOrOrc(a) && humanOrOrc(v))
    dmg = rules::creatureBlowOnPerson(dmg,a.summoned);
  // the protection against the kind of damage of the weapon (gEDamageType 1 Impact, 2 Blade; fists: Impact)
  const int dt = in.weapon && !in.weapon->fist ? in.weapon->damageType : 1;
  const int prot = v.protection[dt==1 ? 1 : 0];
  dmg = rules::afterProtection(dmg,prot,alt);
  return rules::blowByMove(dmg,gameAction(in.action),in.phase>=2);
  }

int combat::blowBeforeProtection(const DamageInput& in) {
  if(!in.attacker || !in.victim) return 0;
  const FighterData& a = *in.attacker;
  const FighterData& v = *in.victim;
  const int wd = in.weapon && !in.weapon->fist ? in.weapon->damage : 0;
  int dmg = a.hero ? rules::heroBlow(wd,1.f,a.strength,0,in.skillBonus) : a.strength;
  if(!a.hero && !v.hero && !humanOrOrc(a) && humanOrOrc(v))
    dmg = rules::creatureBlowOnPerson(dmg,a.summoned);
  return std::max(0,dmg);
  }

int combat::blowStrength(const DamageInput& in) {
  if(!in.attacker || !in.victim) return 0;
  return rules::hitStrength(rules::hitForce(gameAction(in.action),in.phase),in.attacker->fightLevel,in.victim->fightLevel,
                            in.victim->shield);
  }

Reel combat::reelOfBlow(const DamageInput& in) {
  if(!in.attacker || !in.victim) return Reel::Stumble;
  const int force = rules::hitForce(gameAction(in.action),in.phase);
  const int s = rules::hitStrength(force,in.attacker->fightLevel,in.victim->fightLevel,in.victim->shield);
  switch(rules::reelOf(s,humanOrOrc(*in.victim),in.victimArmed,true)) {
    case rules::Reel::None:    return Reel::None;
    case rules::Reel::Quick:   return Reel::Quick;
    case rules::Reel::SitDown: return Reel::SitDown;
    default:                   return Reel::Stumble;
    }
  }

int combat::killReward(const FighterData& victim, bool alt) {
  return rules::killXp(victim.level,!humanOrOrc(victim) && victim.kind!="goblin",alt);
  }

bool combat::canParade(const FighterData& victim, float victimYaw, const Vec3& victimPos, const Vec3& attackerPos, float arc) {
  if(!victim.canParade) return false;
  const Vec3 d = normalize(flat(attackerPos-victimPos));
  if(length(d)<0.5f) return true;
  return dot(d,forwardOf(victimYaw))>=std::cos(arc);
  }
