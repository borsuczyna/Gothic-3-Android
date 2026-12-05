#pragma once
#include <string>
#include <utility>

#include <algorithm>

// Rules of the game as its scripts compute them (Script_Game.dll, read with tools/dis.py; docs/formats.md).
// alt: the "alternative balancing" of the game's options.
namespace g3::rules {

enum DamageType { Blade = 0, Impact = 1, Missile = 2 };

// The protection of the hero against a kind of damage, in percent (GetProtection): from the armour he wears
// (ModAttrib PROT_*), x0.4 (alternative: /5), at most 80; a robe with the skill LightArmor x2, another armour with
// HeavyArmor + 1/4; at most 90.
inline int heroProtection(int armour, bool robe, bool lightArmorSkill, bool heavyArmorSkill, bool alt) {
  int p = alt ? armour/5 : int(float(armour)*0.4f);
  p = std::min(p,80);
  if(robe && lightArmorSkill)
    p *= 2;
  else if(!robe && heavyArmorSkill)
    p += p/4;
  return std::clamp(p,0,90);
  }

// A blow of the hero (AssessHit, the hero hitting): the damage of the weapon x its hit multiplier (doubled at the
// head), plus the bonus of the quality and of his skills, plus half his strength (half his dexterity with a bow).
inline int heroBlow(int weaponDamage, float hitMultiplier, int strength, int qualityBonus = 0, int skillBonus = 0) {
  const int base = int(float(weaponDamage)*hitMultiplier);
  return std::max(0,base + qualityBonus + skillBonus + std::max(0,strength/2));
  }

// What the protection of the one hit leaves of a blow (AssessHit): in percent (alternative: the protection is
// taken off as a number; a blow it stops wholly still does 1 or 2 % with a strong or power attack).
inline int afterProtection(int damage, int protection, bool alt) {
  if(!alt)
    return std::max(0,damage - damage*protection/100);
  return std::max(0,damage - protection);
  }

// The characters (GetLevel, GetLevelMax, GetCurrentLevel, GetHitPointsMax, GetStrength, GetProtection* of the
// scripts): the template has Level and LevelMax (difficulty: hard +10, easy -10; normal as given). They grow with
// the hero: the current level is Level + the hero's level, at most LevelMax.
inline int npcCurrentLevel(int level, int levelMax, int heroLevel) {
  return std::max(1,std::min(level+heroLevel,levelMax));
  }
inline int npcHitPointsMax(int levelMax) { return std::max(100,20*levelMax); }
// the strength, which is also the damage of its blow (the weapon in its hand does not count)
inline int npcStrength(int currentLevel)   { return 10 + int(1.5f*float(currentLevel)+0.5f); }
// the protection of a character against every kind of blow, in percent
inline int npcProtection(int levelMax)     { return std::min(80,int(1.5f*float(levelMax))); }

// GiveXP: the experience for a kill - ten a level of the one killed (its template Level), at least 50 (a creature:
// 25); scaled by the experience setting (here 100%) in steps of five. The second set: creatures 10, otherwise as above.
inline int killXp(int level, bool creature, bool alt) {
  int xp = 10*std::max(0,level);
  if(alt && creature) xp = 10;
  else                xp = std::max(xp,creature ? 25 : 50);
  return 5*int(float(xp)*100.f/500.f+0.5f);
  }


// ---- distances of fighting (Script_Game.dll; docs/walka.md). Actions as gEAction: 1 Attack, 2 PowerAttack,
// 3..5 QuickAttack, 6 SimpleWhirl, 9 SprintAttack, 10 WhirlAttack, 11 PierceAttack, 14 HackAttack, 25..28 Stumble
// GetCombatMoveLength: how far the motion of the action carries the one doing it forward (cm), -1: not at all
inline int combatMoveLength(int action, bool zombie = false) {
  if(zombie && action==1) return 150;
  switch(action) {
    case 1: case 6: case 11: case 14: case 30: return 120;
    case 2: case 9: case 10:                   return 180;
    case 3: case 4: case 5:                    return 60;
    case 25: case 26: case 27: case 28: case 34: return 100;
    default:                                   return -1;
    }
  }
// the reach of the body of a kind (GetAttackRange, the extended A.I. of ge3.ini AIMode=true): people and orcs
// 200 with a weapon, 50 with the fists
inline int combatBodyRange(const std::string& kind, bool fist) {
  static const std::pair<const char*,int> t[] = {
    {"golem",110},{"goblin",140},{"troll",300},{"minecrawler",170},{"scavenger",115},{"wolf",170},{"boar",180},
    {"sabertooth",200},{"shadowbeast",200},{"bison",150},{"rhino",150},{"ripper",170},{"swamplurker",200},
    {"lurker",200},{"varan",200},{"snapper",200},{"alligator",200},{"trex",300},{"bloodfly",110},{"gargoyle",200},
    {"ogre",220},{"scorpionking",120},{"dragon",300}};
  for(auto& [k,v]:t) if(kind==k) return v;
  return fist ? 50 : 200;
  }
// GetAttackRange: from how far the action is begun
inline int attackRange(const std::string& kind, bool fist, int action) {
  const int m = combatMoveLength(action,kind=="zombie");
  return combatBodyRange(kind,fist) + (m<0 ? 120 : m);
  }
// GetCloseRange: near enough to fight (closer it does not run but steps, waits, goes round)
inline int closeRange(const std::string& kind) { return kind=="troll" || kind=="trex" || kind=="dragon" ? 600 : 500; }
}
