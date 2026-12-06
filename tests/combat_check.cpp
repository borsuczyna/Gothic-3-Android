// The fight module against stand-in bodies on a flat floor: two fighters a step apart, the outcomes of a blow
// (parry, block, broken parade, jump back, hit with a reel, kill with XP). Prints what happened; exit 1 on failure.
#include "combat/combat_system.h"

#include <cstdio>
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
  void play(int, float, bool) override {}
  bool weaponSegment(Vec3&, Vec3&) const override { return false; }
  };

struct Events : ICombatEvents {
  std::vector<Outcome> outcomes;
  int xp = 0, staggers = 0, deaths = 0;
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
    d.run(1.2f);
    expect(d.saw(Outcome::Hit),"the blow hits");
    expect(d.cs.resources(d.orc)->hp()<200.f,"the orc lost hit points");
    expect(d.ev.staggers>0,"the orc staggers");
    expect(d.cs.resources(d.hero)->sp()<100.f,"the blow cost stamina");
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
  std::printf(failures ? "%d failed\n" : "all passed\n",failures);
  return failures ? 1 : 0;
  }
