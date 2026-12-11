#pragma once
// The sword fight: basic types. The module (src/combat) knows nothing of Tempest, Vulkan or the World of the port:
// it is driven through the interfaces of interfaces.h and fed with the data of data.h (read from the files of the
// game by the readers of src/g3).

#include <cmath>
#include <cstdint>

namespace combat {

struct Vec3 {
  float x = 0, y = 0, z = 0;
  Vec3 operator+(const Vec3& o) const { return {x+o.x, y+o.y, z+o.z}; }
  Vec3 operator-(const Vec3& o) const { return {x-o.x, y-o.y, z-o.z}; }
  Vec3 operator*(float s)       const { return {x*s, y*s, z*s}; }
  };
inline float dot(const Vec3& a, const Vec3& b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline float length(const Vec3& a)              { return std::sqrt(dot(a,a)); }
inline Vec3  normalize(const Vec3& a)           { const float l = length(a); return l>1e-6f ? a*(1.f/l) : Vec3{}; }
inline Vec3  flat(const Vec3& a)                { return {a.x,0,a.z}; }
// the way a body faces: yaw about y, +z at yaw 0 (as the port: sin, 0, cos)
inline Vec3  forwardOf(float yaw)               { return {std::sin(yaw),0,std::cos(yaw)}; }

using FighterId = uint32_t;
constexpr FighterId kNone = 0xffffffffu;

// What the player (touch buttons) or the brain of an NPC asks for. The attacks are gEActions of the game
// (gameAction); block and parry are both the parade of the game (held), the parry its first moment.
enum class Action : uint8_t {
  None,
  Attack,         // gEAction 1
  PowerAttack,    // gEAction 2
  QuickAttack,    // gEAction 3 (QuickAttackR/L)
  BlockPress,     // the parade raised (held)
  BlockRelease,   // let go
  Dodge,          // a jump back (the game: the move back, gEAction of the parade side steps)
  // special melee blows chosen by the NPC fight AI (gEAction 11, 14, 6, 10, 15). The engine part (motions, costs,
  // damage, parade rules) comes from prompt-05; until it is merged CombatSystem::input treats them as Action::Attack.
  PierceAttack, HackAttack, SimpleWhirl, WhirlAttack, FinishingAttack,
  };
inline bool isSpecialBlow(Action a) { return a>=Action::PierceAttack; }
inline const char* specialName(Action a) {
  switch(a) {
    case Action::PierceAttack: return "PierceAttack";
    case Action::HackAttack: return "HackAttack";
    case Action::SimpleWhirl: return "SimpleWhirl";
    case Action::WhirlAttack: return "WhirlAttack";
    case Action::FinishingAttack: return "FinishingAttack";
    default: return "";
    }
  }
inline int gameAction(Action a) {
  switch(a) {
    case Action::Attack:      return 1;
    case Action::PowerAttack: return 2;
    case Action::QuickAttack: return 3;
    default:                  return 0;
    }
  }
inline bool isAttack(Action a) { return a==Action::Attack || a==Action::PowerAttack || a==Action::QuickAttack; }

// The state of a fighter. Windup/Strike/Recover are the three motions of a blow in the game (_Raise_, _Hit_,
// _Recover_); Block is the held parade; Stagger the reeling of OnHit (QuickStumble / Stumble); KnockDown the
// sitting down of ZS_SitKnockDown (and up again).
enum class State : uint8_t { Idle, Windup, Strike, Recover, Block, Dodge, Stagger, KnockDown, Dead };
const char* stateName(State s);

// What became of a blow that reached its target
enum class Outcome : uint8_t { Dodged, Parried, Blocked, GuardBroken, Hit, Killed };
const char* outcomeName(Outcome o);

// How the one struck reels (rules::Reel of Script_Game.dll OnHit)
enum class Reel : uint8_t { None, Quick, Stumble, SitDown };

}
