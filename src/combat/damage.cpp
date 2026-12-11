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
  int dmg = in.spell ? (a.hero ? rules::spellBlow(wd,in.hitMultiplier,in.head,in.projectile,in.manaUsed,a.intelligence,in.deityPerk) : a.strength) :
            in.missile ? rules::missileBlow(wd,in.hitMultiplier,in.head,a.hero,in.skillBonus,a.dexterity) :
            a.hero ? rules::heroBlow(wd,1.f,a.strength,0,in.skillBonus) : a.strength;
  // a creature (neither a man nor an orc) on one that is: a tenth, a summoned one half (OnHit 0x1002bff3)
  if(!a.hero && !v.hero && !humanOrOrc(a) && humanOrOrc(v))
    dmg = rules::creatureBlowOnPerson(dmg,a.summoned);
  // the protection against the kind of damage of the weapon (GetProtection: gEDamageType 1 Impact, 2 Blade, 3 Missile;
  // fists and none: Impact)
  const int dt = in.weapon && !in.weapon->fist ? in.weapon->damageType : 1;
  const int kind = rules::protectionKind(dt);
  const int prot = kind<3 ? v.protection[kind] : 0;
  // the alternative balance takes the protection off as a number only for the hero struck not from afar (a bow is
  // gEUseType 5, a crossbow 6 in the templates of the game; their damage Missile 3)
  const bool ranged = in.weapon && !in.weapon->fist && (in.weapon->useType==5 || in.weapon->useType==6);
  static uint32_t roll = 12345u;
  roll = roll*1664525u+1013904223u;
  dmg = rules::afterProtection(dmg,prot,alt && v.hero && !ranged,gameAction(in.action),int((roll>>16)&1u));
  return rules::blowByMove(dmg,gameAction(in.action),in.phase>=2);
  }

std::string combat::protectionNote(const DamageInput& in, bool alt) {
  if(!in.attacker || !in.victim) return std::string();
  static const char* nm[6] = {"blade","impact","missile","fire","ice","lightning"};
  const int dt = in.weapon && !in.weapon->fist ? in.weapon->damageType : 1;
  const int kind = rules::protectionKind(dt);
  const bool ranged = in.weapon && !in.weapon->fist && (in.weapon->useType==5 || in.weapon->useType==6);
  const bool asNumber = alt && in.victim->hero && !ranged;
  return std::string(", protection ") + nm[kind] + " " + std::to_string(kind<3 ? in.victim->protection[kind] : 0) +
         (asNumber ? " taken off as a number (alternative balance)" : "%") + " (damage type " + std::to_string(dt) + ")";
  }

int combat::blowBeforeProtection(const DamageInput& in) {
  if(!in.attacker || !in.victim) return 0;
  const FighterData& a = *in.attacker;
  const FighterData& v = *in.victim;
  const int wd = in.weapon && !in.weapon->fist ? in.weapon->damage : 0;
  int dmg = in.missile ? rules::missileBlow(wd,in.hitMultiplier,in.head,a.hero,in.skillBonus,a.dexterity) :
            a.hero ? rules::heroBlow(wd,1.f,a.strength,0,in.skillBonus) : a.strength;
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
