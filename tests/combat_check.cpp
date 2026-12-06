// The fight module against stand-in bodies on a flat floor: two fighters a step apart, the outcomes of a blow
// (parry, block, broken parade, jump back, hit with a reel, kill with XP). Prints what happened; exit 1 on failure.
#include "combat/combat_system.h"

#include <cstdio>
#include <string>
#include <cmath>
#include <vector>

using namespace combat;

namespace {
struct Floor : ICombatWorldQuery {
  bool raycast(const Vec3&, const Vec3&, float, float&, Vec3*) const override { return false; }
  bool groundHeight(float, float, float, float& y) const override { y = 0; return true; }
  };

struct Body : IPhysicsBody {
  Vec3  p; float a = 0;
  Vec3  position() const override { return p; }
  float yaw() const override { return a; }
  void  setYaw(float y) override { a = y; }
  Vec3  moveAndSlide(const Vec3& d) override { p = p+Vec3{d.x,0,d.z}; return Vec3{d.x,0,d.z}; }
  };

struct Anim : IAnimationDriver {
  float lastRate = 1.f; int holds = 0;
  void play(int, float r, bool) override { lastRate = r; }
  void hold(float) override { ++holds; }
  bool weaponSegment(Vec3&, Vec3&) const override { return false; }
  };

struct Events : ICombatEvents {
  std::vector<Outcome> outcomes;
  int xp = 0, staggers = 0, deaths = 0, kills = 0, hitstops = 0;
  FighterId lastTarget = kNone;
  void onKill(const HitEvent&) override        { ++kills; }
  void onHitstop(FighterId, float) override    { ++hitstops; }
  void onTargetChanged(FighterId, FighterId t) override { lastTarget = t; }
  void onHit(const HitEvent& e) override       { outcomes.push_back(e.outcome); }
  void onBlocked(const HitEvent& e) override   { outcomes.push_back(e.outcome); }
  void onParried(const HitEvent& e) override   { outcomes.push_back(e.outcome); }
  void onDodged(const HitEvent& e) override    { outcomes.push_back(e.outcome); }
  void onStagger(FighterId, Reel, const Vec3&) override { ++staggers; }
  void onDeath(FighterId, FighterId) override  { ++deaths; }
  void onEnemyKilled(FighterId, int x) override { xp += x; }
  void onLog(const std::string& s) override    { std::printf("  %s\n",s.c_str()); }
  };

int failures = 0;
void expect(bool ok, const char* what) {
  std::printf("%s %s\n",ok ? "[ok]  " : "[FAIL]",what);
  if(!ok) ++failures;
  }

struct Duel {
  Floor  floor;
  Events ev;
  CombatSystem cs{floor,ev};
  Body   hb, ob;
  Anim   ha, oa;
  FighterId hero = kNone, orc = kNone;

  explicit Duel(int orcHp = 200) {
    FighterData h; h.name = "PC_Hero"; h.hero = true; h.level = 5; h.strength = 40; h.hpMax = 200; h.spMax = 100;
    FighterData o; o.name = "Orc"; o.kind = "orc"; o.species = 5; o.level = 10; o.strength = 60;
    o.hpMax = orcHp; o.spMax = 100; o.team = 1;
    WeaponData sword; sword.fist = false; sword.damage = 30; sword.damageType = 2;
    hb.p = {0,0,0};   hb.a = 0;                    // looking along +z
    ob.p = {0,0,120}; ob.a = float(M_PI);          // facing him
    hero = cs.add(h,sword,MoveSet{},&hb,&ha);
    orc  = cs.add(o,sword,MoveSet{},&ob,&oa);
    cs.setPlayer(hero);
    cs.setTarget(hero,orc);
    cs.setTarget(orc,hero);
    }
  void run(float s) { for(float t=0; t<s; t+=1.f/60.f) cs.update(1.f/60.f); }
  bool saw(Outcome o) const { for(auto x:ev.outcomes) if(x==o) return true; return false; }
  };
}

int main() {
  std::printf("-- an unguarded blow\n");
  {
    Duel d;
    d.cs.input(d.hero,Action::Attack);
    d.run(0.6f);
    expect(d.cs.resources(d.hero)->sp()<100.f,"the blow cost stamina");
    d.run(0.6f);
    expect(d.saw(Outcome::Hit),"the blow hits");
    expect(d.cs.resources(d.orc)->hp()<200.f,"the orc lost hit points");
    expect(d.ev.staggers>0,"the orc staggers");
  }
  std::printf("-- a parry in its window\n");
  {
    Duel d;
    d.cs.input(d.hero,Action::Attack);
    d.run(0.25f);                                  // the windup (0.3 s without a motion)
    d.cs.input(d.orc,Action::BlockPress);
    d.run(0.4f);
    expect(d.saw(Outcome::Parried),"parried");
    expect(d.cs.view(d.hero).state==State::Stagger,"the attacker staggers");
    expect(d.cs.resources(d.orc)->hp()==200.f,"no damage");
  }
  std::printf("-- a held parade\n");
  {
    Duel d;
    d.cs.input(d.orc,Action::BlockPress);
    d.run(0.5f);
    d.cs.input(d.hero,Action::Attack);
    d.run(1.0f);
    expect(d.saw(Outcome::Blocked),"blocked");
    expect(d.cs.resources(d.orc)->hp()==200.f,"the parade stops the blow");
    expect(d.cs.resources(d.orc)->sp()<100.f,"holding it cost stamina");
  }
  std::printf("-- a parade without stamina\n");
  {
    Duel d;
    d.cs.input(d.orc,Action::BlockPress);
    d.run(0.5f);
    const_cast<Resources*>(d.cs.resources(d.orc))->setSp(2.f);
    d.cs.input(d.hero,Action::Attack);
    d.run(1.0f);
    expect(d.saw(Outcome::GuardBroken),"the parade breaks");
    expect(d.cs.resources(d.orc)->hp()<200.f,"the blow goes through");
  }
  std::printf("-- a jump back\n");
  {
    Duel d;
    d.cs.input(d.hero,Action::Attack);
    d.run(0.25f);
    d.cs.input(d.orc,Action::Dodge);
    d.run(1.0f);
    expect(d.saw(Outcome::Dodged) || !d.saw(Outcome::Hit),"the blow misses");
    expect(d.cs.resources(d.orc)->hp()==200.f,"no damage");
  }
  std::printf("-- a kill\n");
  {
    Duel d(10);
    d.cs.input(d.hero,Action::Attack);
    d.run(1.2f);
    expect(d.saw(Outcome::Killed),"killed");
    expect(d.ev.deaths==1,"one death");
    expect(d.ev.xp>0,"XP for the hero");
    expect(d.cs.view(d.orc).state==State::Dead,"the orc lies dead");
    expect(d.ev.kills==1,"OnKill");
  }
  std::printf("-- a combination\n");
  {
    Duel d(1000);
    for(int i=0; i<3; ++i) { d.cs.input(d.hero,Action::Attack); d.run(0.35f); }
    d.run(1.5f);
    int hits = 0; for(auto o:d.ev.outcomes) if(o==Outcome::Hit) ++hits;
    std::printf("  hits: %d\n",hits);
    expect(hits>=2,"several blows of a combination hit");
  }

  std::printf("-- hitstop\n");
  {
    Duel d;
    d.cs.input(d.hero,Action::Attack);
    d.run(1.2f);
    expect(d.ev.hitstops>=2 && d.ha.holds>0 && d.oa.holds>0,"both stand still a moment on the hit");
  }
  std::printf("-- a tired blow\n");
  {
    Duel d;
    const_cast<Resources*>(d.cs.resources(d.hero))->setSp(4.f);   // under the cost of a blow (8), over the minimum
    d.cs.input(d.hero,Action::Attack);
    d.run(0.05f);
    expect(d.cs.view(d.hero).tired,"the blow goes, tired");
    expect(d.ha.lastRate<1.f,"slower");
    d.run(1.2f);
    expect(d.saw(Outcome::Hit) && d.cs.resources(d.orc)->hp()>=170.f,"weaker (not the whole 50)");
  }
  std::printf("-- soft lock: the target before him, the bar shows the one he hurts\n");
  {
    Duel d;
    Body b2; b2.p = {300,0,0}; b2.a = -float(M_PI)/2; Anim a2;   // a second orc to his right, out of the cone
    FighterData o2; o2.name = "Orc2"; o2.kind = "orc"; o2.species = 5; o2.level = 10; o2.hpMax = 200; o2.team = 1;
    WeaponData sw; sw.fist = false; sw.damage = 30;
    const FighterId orc2 = d.cs.add(o2,sw,MoveSet{},&b2,&a2);
    d.cs.setTarget(d.hero,orc2);                 // he had the other one
    d.cs.input(d.hero,Action::Attack);           // he faces the first orc: the blow turns the lock to it
    d.run(1.2f);
    expect(d.cs.target(d.hero)==d.orc,"the target moved to the one before him");
    expect(d.ev.lastTarget==d.orc,"OnTargetChanged");
    expect(d.cs.hud().target.id==d.orc,"the bar shows the one struck");
    expect(d.cs.resources(orc2)->hp()==200.f,"the other one untouched");
  }
  std::printf("-- soft lock turns the blow\n");
  {
    Duel d;
    d.hb.a = 0.6f;                               // looking 34 deg past the orc
    d.cs.input(d.hero,Action::Attack);
    d.run(0.3f);
    expect(std::fabs(d.hb.a)<0.1f,"turned to the orc while raising");
  }
  std::printf("-- poise: a light hit does not stop a blow in its harmful part\n");
  {
    Duel d(1000);
    d.cs.input(d.orc,Action::QuickAttack);
    d.cs.input(d.hero,Action::Attack);
    d.run(1.5f);
    expect(d.saw(Outcome::Hit),"blows land");
  }
  std::printf("-- tokens: two of three attack, the third waits\n");
  {
    Floor fl; Events ev; Tuning tu; tu.attackTokens = 2;
    CombatSystem cs{fl,ev,tu};
    struct Brain : ICombatBrain { Action think(const FighterView&, const FighterView*, float) override { return Action::None; } } br;
    Body hb; Anim ha;
    FighterData h; h.name = "PC_Hero"; h.hero = true; h.hpMax = 500;
    WeaponData sw; sw.fist = false; sw.damage = 30;
    const FighterId hero = cs.add(h,sw,MoveSet{},&hb,&ha);
    cs.setPlayer(hero);
    Body ob[3]; Anim oa[3]; FighterId o[3];
    for(int i=0; i<3; ++i) {
      FighterData od; od.name = "Orc" + std::to_string(i); od.team = 1; od.hpMax = 200;
      ob[i].p = {0,0,150.f+100.f*float(i)};
      o[i] = cs.add(od,sw,MoveSet{},&ob[i],&oa[i],&br);
      cs.setTarget(o[i],hero);
      }
    cs.update(1.f/60.f);
    int with = 0; for(auto id:o) if(cs.view(id).token) ++with;
    expect(with==2,"two tokens");
    expect(cs.view(o[0]).token && !cs.view(o[2]).token,"the nearest have them");
  }
  std::printf(failures ? "%d failed\n" : "all passed\n",failures);
  return failures ? 1 : 0;
  }
