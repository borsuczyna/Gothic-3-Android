// Magic: the spells of the items (gCMagic_PS of the spell templates, Game.dll) and the hero's cast, as Script_Game.dll
// does it:
//   GetCastAction (0x10052a10): CastType 0 -> QuickCast (47), 2 -> Summon (48), 1 -> Cast (44) - PowerCast (45) when
//     the mana reaches MaxManaCost and the key is held at least 0.7 s (OnMagicHandleInput 0x1007d360, 0x101076d8)
//   _AI_StartCastPhase (0x10039760): phase 2 Load - ManaUsed = MinManaCost, the mana paid (not for a potion,
//     gEItemCategory 4), the Load effects of the caster, the item and the target; phase 4 Power - ManaUsed =
//     MaxManaCost, the rest paid; phase 5 Cast - the Cast effects, a stack of one not permanent used up, FuncOnCast of
//     the spell or by its SpellType: 0 MagicProjectile, 1 MagicInstant, 2 MagicSummon
//   MagicInstant (0x10052c40): FuncOnTargetHit of the spell on its target (SpellTarget 0 the caster, 1 the target)
//   MagicProjectile (0x10052db0): the Spawn template from the hand, its owner the caster, collision group 7, the
//     target set, PathStyle 3 (it homes in) for a PowerCast else 0 (straight), along the caster's facing (+0.01 up),
//     the damager's ManaUsed = the caster's
// The effect scripts (FuncOnTargetHit: MagicHeal, MagicSleep, MagicStun, MagicFreeze ...) run in the interpreter of
// Script_Game.dll (World::spellScript, set by the viewer).

#include "world.h"
#include "g3/items.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdlib>

namespace {
std::vector<std::string> nameWords(std::string n) {
  if(auto sl = n.find_last_of("/\\"); sl!=std::string::npos) n = n.substr(sl+1);
  std::vector<std::string> w;
  for(size_t a=0, b; ; a=b+1) {
    b = n.find('_',a);
    w.push_back(n.substr(a,b==std::string::npos ? std::string::npos : b-a));
    if(b==std::string::npos) break;
    }
  return w;
  }
}

// The motions of casting of the hero: Hero_Stand_<..>_<..>_P0_<action>_<phase>_N_Fwd..., the actions of the casts
// (Cast, PowerCast, QuickCast, Summon) and the AnimActionCast words of the spells (Heal, Manipulate, Transform,
// FlameSword); by action and phase
void World::loadHeroCastMotions(const std::function<int(const std::string&)>& add) {
  static const char* acts[] = {"cast","powercast","quickcast","summon","heal","manipulate","transform","flamesword"};
  std::string list;
  for(auto& f:vfs.findPrefix("hero_stand_")) {
    if(!f.ends_with(".xmot")) continue;
    const auto w = nameWords(f);
    if(w.size()<8 || w[4]!="p0") continue;
    bool isCast = false;
    for(const char* a:acts) if(w[5]==a) isCast = true;
    if(!isCast || heroCastClips[w[5]].count(w[6])) continue;
    const int c = add(f);
    if(c<0) continue;
    heroCastClips[w[5]][w[6]] = c;
    list += " " + w[5] + "/" + w[6];
    }
  heroLog += "hero cast motions:" + (list.empty() ? std::string(" none") : list) + "\n";
  }

const World::SpellInfo* World::spellInfo(const std::string& guid) {
  if(guid.empty()) return nullptr;
  auto it = spells_.find(guid);
  if(it!=spells_.end()) return it->second.ok ? &it->second : nullptr;
  SpellInfo& s = spells_[guid];
  const std::string base = templateNameByGuid(guid,"spl_");
  if(base.empty()) { if(onLog) onLog("magic: no template of the spell " + guid); return nullptr; }
  if(!g3::loadSpellTemplate(vfs.read(g3::lowerName(base)+".tple"),base,s.t)) {
    if(onLog) onLog("magic: " + base + " has no gCMagic_PS");
    return nullptr;
    }
  s.ok = true;
  if(!s.t.spawn.empty()) {
    s.spawnName = templateNameByGuid(s.t.spawn,"");
    const auto d = s.spawnName.empty() ? std::vector<uint8_t>{} : vfs.read(g3::lowerName(s.spawnName)+".tple");
    if(!d.empty()) {
      s.damage     = std::max(0,g3::templateLong(d,"DamageAmount"));
      s.damageType = std::max(0,g3::npcTemplateEnum(d,"DamageType"));
      s.hitMult    = g3::templateFloatOr(d,"DamageHitMultiplier",1.f);
      s.velocity   = g3::templateFloatOr(d,"ShootVelocity",0.f);
      for(auto& [k,v]:g3::templateStrings(d)) {
        if(s.projectileFx.empty() && v.rfind("eff_",0)==0) s.projectileFx = v;
        // its routine state (gCScriptRoutine_PS of the spawned entity: ZS_Meteor, ZS_Firerain ...)
        if(s.spawnState.empty() && v.rfind("ZS_",0)==0) s.spawnState = v;
        }
      }
    }
  if(onLog)
    onLog("magic: " + s.t.name + ": mana " + std::to_string(s.t.minMana) + ".." + std::to_string(s.t.maxMana) + ", CastType " +
          std::to_string(s.t.castType) + ", SpellType " + std::to_string(s.t.spellType) + ", SpellTarget " + std::to_string(s.t.spellTarget) +
          ", deity " + std::to_string(s.t.deity) + ", FuncOnCast '" + s.t.funcOnCast + "', FuncOnTargetHit '" + s.t.funcOnTargetHit +
          "', anim '" + s.t.animActionCast + "', spawn " + (s.spawnName.empty() ? std::string("-") : s.spawnName + " (damage " +
          std::to_string(s.damage) + " type " + std::to_string(s.damageType) + " x" + std::to_string(s.hitMult).substr(0,4) +
          ", ShootVelocity " + std::to_string(s.velocity).substr(0,6) + ", look " + (s.projectileFx.empty() ? std::string("-") : s.projectileFx) +
          ", state " + (s.spawnState.empty() ? std::string("-") : s.spawnState) + ")"));
  return &s;
  }

void World::heroCastMotion(const std::string& action, const std::vector<std::string>& phases) {
  heroCast.motions.clear();
  auto it = heroCastClips.find(action);
  if(it==heroCastClips.end()) it = heroCastClips.find("cast");
  if(it==heroCastClips.end()) return;
  for(auto& p:phases) if(it->second.count(p)) heroCast.motions.push_back(it->first + "/" + p);
  }

bool World::heroCastStart(const std::string& item, const std::string& spellGuid, int itemCategory, bool permanent,
                          int focusNpc, std::string& why) {
  if(heroCasting()) { why = "casting already"; return false; }
  const SpellInfo* s = spellInfo(spellGuid);
  if(!s) { why = "no spell template"; return false; }
  // GetCastAction: by the CastType; a tap is a Cast (the release before 0.7 s turns PowerCast into Cast)
  const int action = s->t.castType==0 ? 47 : s->t.castType==2 ? 48 : 44;
  const bool usesMana = itemCategory!=4;
  const int mana = heroManaNow ? heroManaNow() : 0;
  // (the scripts read take the mana without asking; the port does not cast with less than MinManaCost - ours)
  if(usesMana && mana<s->t.minMana) { why = "mana " + std::to_string(mana) + " under MinManaCost " + std::to_string(s->t.minMana); return false; }
  heroCast = HeroCast{};
  heroCast.phase = 2;
  heroCast.s = s;
  heroCast.item = item;
  heroCast.usesMana = usesMana;
  heroCast.consume = !permanent && usesMana;
  heroCast.action = action;
  // (the target of SpellTarget 1: the person in focus; else the lock of a chest in focus, -3 - MagicOpenLocks aims at it)
  heroCast.target = s->t.spellTarget==0 ? -1 : (focusNpc>=0 ? focusNpc : castLockValid ? -3 : (castItemValid && s->t.funcOnTargetHit=="MagicTelekinesis") ? -4 : -2);
  // phase 2 Load: ManaUsed = MinManaCost, paid; the Load effects
  heroCast.manaUsed = s->t.minMana;
  if(usesMana && heroManaAdd) heroManaAdd(-s->t.minMana);
  const Float3 at = heroCastAt;
  if(!s->t.casterLoad.empty()) startEffect(s->t.casterLoad,at,"cast load",false,&heroCast.fx);
  if(!s->t.itemLoad.empty())   startEffect(s->t.itemLoad,at+Float3{0,130,0},"cast load (item)",false,&heroCast.fx);
  if(!s->t.targetLoad.empty() && heroCast.target>=0 && size_t(heroCast.target)<npcs.size())
    startEffect(s->t.targetLoad,npcs[size_t(heroCast.target)].pos,"cast load (target)",false,&heroCast.fx);
  // the motion: the AnimActionCast of the spell (Heal, Manipulate ...), else that of the action
  std::string act = action==47 ? "quickcast" : action==45 ? "powercast" : action==48 ? "summon" : "cast";
  if(!s->t.animActionCast.empty()) act = g3::lowerName(s->t.animActionCast);
  heroCastMotion(act,{"begin","raise","hit","full","cast","end","recover"});
  if(onLog)
    onLog("magic: the hero casts " + s->t.name + " (" + item + "): GetCastAction " + std::to_string(action) + ", Load ManaUsed " +
          std::to_string(heroCast.manaUsed) + (usesMana ? " (mana " + std::to_string(mana) + " -> " + std::to_string(mana-s->t.minMana) + ")" :
          std::string(" (a potion: no mana)")) + ", target " + (heroCast.target==-1 ? std::string("himself") : heroCast.target>=0 ?
          npcs[size_t(heroCast.target)].e.name : heroCast.target==-3 ? std::string("the lock in focus") : heroCast.target==-4 ? std::string("the item in focus") : std::string("none")) + ", motion " + (heroCast.motions.empty() ? std::string("none") :
          heroCast.motions.front() + (heroCast.motions.size()>1 ? " +" + std::to_string(heroCast.motions.size()-1) : std::string())));
  return true;
  }

// phase 5 Cast
void World::heroCastFire() {
  const SpellInfo* s = heroCast.s;
  if(!s) return;
  heroCast.phase = 5;
  for(uint32_t id:heroCast.fx) particles.stop(id);
  heroCast.fx.clear();
  const Float3 at = heroCastAt;
  const bool tgtNpc = heroCast.target>=0 && size_t(heroCast.target)<npcs.size();
  if(!s->t.casterCast.empty()) startEffect(s->t.casterCast,at,"cast",false);
  if(!s->t.itemCast.empty())   startEffect(s->t.itemCast,at+Float3{0,130,0},"cast (item)",false);
  if(s->t.spellType!=2 && !s->t.targetCast.empty())
    startEffect(s->t.targetCast,tgtNpc ? npcs[size_t(heroCast.target)].pos : at,"cast (target)",false);
  if(heroCast.consume && spellItemUsedUp) spellItemUsedUp(heroCast.item);
  std::string func = s->t.funcOnCast;
  if(func.empty()) func = s->t.spellType==0 ? "MagicProjectile" : s->t.spellType==1 ? "MagicInstant" : "MagicSummon";
  std::string res;
  // the perk of the spell's deity (GetPlayerSkillDamageBonus 0x1002e410, GetPlayerSpellDurationBonus 0x100580c0)
  const char* perkName = s->t.deity==2 ? "Perk_Firemage" : s->t.deity==0 ? "Perk_Watermage" : s->t.deity==1 ? "Perk_Darkmage" : nullptr;
  const bool perk = perkName && heroHasPerk && heroHasPerk(perkName);
  if(func=="MagicSummon") {
    magicSummon(*s,heroCast.target,heroCast.manaUsed,perk,res);
    }
  else if(func!="MagicInstant" && magicSummonFunc(func,*s,res)) {
    }
  else if(func=="MagicProjectile") {
    Projectile p;
    p.name = s->spawnName.empty() ? s->t.name : s->spawnName;
    p.spell = true;
    p.manaUsed = heroCast.manaUsed;
    p.damage = s->damage;
    p.damageType = s->damageType;
    p.mult = s->hitMult;
    p.onHit = s->t.funcOnTargetHit;
    p.deityPerk = perk;
    p.homing = heroCast.action==45 && tgtNpc ? heroCast.target : -1;
    const float yaw = heroCastYaw;
    Float3 dir = normalize(Float3{std::sin(yaw),0.01f,std::cos(yaw)});
    // (the caster faces its focus in PS_Magic_Loop: the projectile goes at it)
    if(tgtNpc) dir = normalize(npcs[size_t(heroCast.target)].pos+Float3{0,120,0}-(at+Float3{0,140,0}));
    p.pos = at+Float3{0,140,0}+dir*60.f;
    p.dir = dir;
    // ShootVelocity of the spawned template (x100 cm/s as the arrows - GUESSED); none: 2000 cm/s (ours)
    const float speed = s->velocity>0.f ? s->velocity*100.f : 2000.f;
    p.vel = dir*speed;
    const std::string look = !s->projectileFx.empty() ? s->projectileFx : !s->t.itemCast.empty() ? s->t.itemCast : s->t.itemHold;
    if(!look.empty()) startEffect(look,p.pos,"spell projectile",false,&p.fx);
    projectiles.push_back(p);
    res = "projectile " + p.name + " at " + std::to_string(int(speed)) + " cm/s, damage " + std::to_string(p.damage) + " type " +
          std::to_string(p.damageType) + ", ManaUsed " + std::to_string(p.manaUsed) + (p.homing>=0 ? ", homing (PathStyle 3)" : ", straight (PathStyle 0)");
    }
  else if(func=="MagicInstant" && magicSummonFunc(s->t.funcOnTargetHit,*s,res)) {
    res = "MagicInstant: " + res;
    }
  else if(func=="MagicInstant") {
    const int tgt = s->t.spellTarget==0 ? -1 : heroCast.target;
    const bool ran = !s->t.funcOnTargetHit.empty() && spellScript && spellScript(s->t.funcOnTargetHit,tgt);
    res = "MagicInstant: " + (s->t.funcOnTargetHit.empty() ? std::string("no FuncOnTargetHit") : s->t.funcOnTargetHit + (ran ? " run" : " not run"));
    }
  else {
    const bool ran = spellScript && spellScript(func,heroCast.target);
    res = func + (ran ? " run" : " not run");
    }
  if(onLog) onLog("magic: Cast " + s->t.name + ": " + res);
  }

void World::spellProjectileStep(Projectile& p, float dt) {
  p.life += dt;
  if(p.life>10.f) { p.life = 99.f; return; }
  if(p.homing>=0 && size_t(p.homing)<npcs.size() && !npcs[size_t(p.homing)].down()) {
    const Float3 want = normalize(npcs[size_t(p.homing)].pos+Float3{0,120,0}-p.pos);
    p.vel = want*p.vel.length();
    }
  const Float3 step = p.vel*dt;
  const float len = step.length();
  if(len<1e-3f) return;
  const Float3 d = step*(1.f/len);
  float tw = len;
  Float3 nrm;
  const bool wall = raycast(p.pos,d,len,tw,&nrm);
  float tp = 0; int who = -1; bool head = false;
  if(rayPerson(p.pos,d,wall ? tw : len,tp,who,head)) {
    const Float3 at = p.pos+d*tp;
    p.dir = d;
    missileStrike(size_t(who),p,at,head);
    if(!p.onHit.empty() && spellScript) {
      const bool ran = spellScript(p.onHit,who);
      if(onLog) onLog("magic: " + p.name + " FuncOnTargetHit " + p.onHit + " on " + npcs[size_t(who)].e.name + (ran ? "" : " (not run)"));
      }
    p.life = 99.f;
    return;
    }
  if(wall) {
    if(onLog) onLog("magic: " + p.name + " met the world after " + std::to_string(p.life).substr(0,4) + " s");
    p.life = 99.f;
    return;
    }
  p.pos = p.pos+step;
  p.dir = d;
  for(uint32_t id:p.fx) particles.moveTo(id,{p.pos.x,p.pos.y,p.pos.z});
  }

void World::magicUpdate(float dt, const Float3& hero, float yaw) {
  heroCastAt = hero; heroCastYaw = yaw;
  if(!hovers.empty()) hoverUpdate(dt);
  for(size_t k=0; k<areaSpells.size();) {
    auto& a = areaSpells[k];
    areaSpellStep(a,dt,hero);
    if(a.t>=0.f) { ++k; continue; }
    for(uint32_t id:a.fx) particles.stop(id);
    areaSpells.erase(areaSpells.begin()+std::ptrdiff_t(k));
    }
  if(heroCast.phase==0) return;
  heroCast.t += dt;
  // the motion playing: the next phase when it ends; the cast at the end of the casting phase (hit / full / cast),
  // else at the end of the loading one
  if(heroAnim && heroAnim->fightClip>=0 && heroCast.t<heroCast.dur) return;
  if(!heroCast.motions.empty()) {
    const std::string m = heroCast.motions.front();
    heroCast.motions.erase(heroCast.motions.begin());
    const auto slash = m.find('/');
    const std::string phase = m.substr(slash+1);
    if(heroCast.phase==2 && (phase=="end" || phase=="recover")) heroCastFire();
    const int clip = heroCastClips[m.substr(0,slash)][phase];
    if(heroAnim && clip>=0 && size_t(clip)<heroAnim->motions.size()) {
      auto& a = *heroAnim;
      a.fightClip = clip; a.fightRate = 1.f; a.fightLoop = false; ++a.fightSeq; a.fightHold = 0;
      heroCast.dur = std::max(0.05f,a.motions[size_t(clip)]->duration);
      heroCast.t = 0;
      }
    return;
    }
  if(heroCast.phase==2) heroCastFire();
  if(heroAnim) heroAnim->fightClip = -1;
  for(uint32_t id:heroCast.fx) particles.stop(id);
  heroCast = HeroCast{};
  }

// ---- summoning (ZS_Summoned.cpp, MagicBeliar.cpp ... of Script_Game.dll) ----

// MagicSummon (0x100530e0): the spell's Spawn template spawned at the pose of the target (none: FindSpawnPose near the
// caster, failing that "MagicSummon -> Could not find spawn pose"); Smn_Light kills the Smn_Light there is first;
// owner the caster, the spell set; EffectTargetCast on it; FuncOnTargetHit(caster, spawned); its ManaUsed the
// caster's. The spawned entity lives by its routine state (the area spells below)
void World::magicSummon(const SpellInfo& s, int target, int manaUsed, bool perk, std::string& res) {
  const bool tgtNpc = target>=0 && size_t(target)<npcs.size();
  // FindSpawnPose (Entity, Script.dll): its search is not read - 2 m before the caster (GUESSED)
  const Float3 at = tgtNpc ? npcs[size_t(target)].pos : heroCastAt+Float3{std::sin(heroCastYaw)*200.f,0,std::cos(heroCastYaw)*200.f};
  res = "MagicSummon " + (s.spawnName.empty() ? std::string("(no Spawn)") : s.spawnName) + " at " +
        (tgtNpc ? "the target " + npcs[size_t(target)].e.name : std::string("the spawn pose before the caster"));
  if(g3::lowerName(s.spawnName)=="smn_light") {
    for(auto& a:areaSpells) if(g3::lowerName(a.name)=="smn_light") a.t = -1.f;
    }
  AreaSpell a;
  if(!s.spawnName.empty() && areaSpellFromState(s.spawnState,a,perk)) {
    a.name = s.spawnName;
    a.pos = a.followHero ? heroCastAt : at;
    a.manaUsed = manaUsed;
    a.perk = perk;
    a.mult = s.hitMult;
    if(!s.projectileFx.empty()) startEffect(s.projectileFx,a.pos,"area spell " + a.name,true,&a.fx);
    res += ": " + a.state + " (MagicAreaDamageTick 0x1005a0a0: damage type " + std::to_string(a.damageType) + ", " +
           (a.wave ? "wave, radius " + std::to_string(int(a.radius)) + ", " + std::to_string(int(a.dmgCenter)) + " at the centre -> " +
                     std::to_string(int(a.dmgEdge)) + " at the edge" :
                     "rain, radius " + std::to_string(int(a.radius)) + ", " + std::to_string(a.base) + " + random(" + std::to_string(a.rnd) +
                     "), chance " + std::to_string(a.chance) + "% + 5 a target, " + std::to_string(int(a.duration)) + " s" +
                     (perk ? " (deity perk: +50%, 0x100580c0)" : "")) + ", ManaUsed " + std::to_string(manaUsed) + ")";
    if(a.state=="ZS_Hailstorm") res += "; Wth_Hailstorm (its weather) is not in the port";
    areaSpells.push_back(std::move(a));
    }
  else if(!s.spawnState.empty()) res += ": its state " + s.spawnState + " is not in the port";
  if(!s.t.targetCast.empty()) startEffect(s.t.targetCast,at,"summon (target cast)",false);
  const std::string& f = s.t.funcOnTargetHit;
  if(!f.empty()) {
    std::string r2;
    if(magicSummonFunc(f,s,r2)) res += "; " + r2;
    else {
      // (other: the spawned entity - the scripts get none: the port has no entity of it)
      const bool ran = spellScript && spellScript(f,-2);
      res += "; FuncOnTargetHit " + f + (ran ? " run" : " not run");
      }
    }
  }

// 0x10054770: the summoned members of the caster's party (PartyMemberType 5) dismissed: FullStop, ZS_RagDollDead (they
// fall dead); the controlled ones (4) GO_ControlDismiss - one summoning at a time
void World::dismissSummons(std::string& res) {
  std::string who;
  for(size_t i=0; i<npcs.size(); ++i) {
    auto& n = npcs[i];
    if(!n.summoned || n.down()) continue;
    n.follow = 0; n.ally = false;
    killNpc(i);
    who += (who.empty() ? "" : ", ") + n.e.name;
    }
  if(!who.empty()) res += "dismissed (ZS_RagDollDead, 0x10054770): " + who + "; ";
  }

// The summoning scripts: 0x10054770 first, then 0x10055210(template, pose, noEffect) for each one - spawned at
// FindSpawnPose near the caster, MoveTo there, EffectTargetCast of the spell, PSParty::Add to the caster's party,
// Waiting false, PartyMemberType 5 (Summoned), PartyEnabled; the player's: ZS_FollowPlayer
bool World::magicSummonFunc(const std::string& func, const SpellInfo& s, std::string& res) {
  struct One { const char* func; const char* tpl; };
  static const One ones[] = {{"MagicSummonDemon","Demon"},{"MagicSummonSkeleton","Skeleton_Sword"},
                             {"MagicSummonGolem","Golem"},{"MagicSummonGoblin","Goblin"}};
  std::vector<std::string> list;
  if(func=="MagicSummonLightning" || func=="MagicSummonMist") {
    res = func + ": an empty script (0x10056a80)";
    return true;
    }
  if(func=="MagicSummonMonster") {
    // (0x10055700: only the person Runak, a Shadowbeast)
    res = func + ": only for Runak (Shadowbeast) - nothing for the hero";
    return true;
    }
  for(auto& o:ones) if(func==o.func) list.push_back(o.tpl);
  if(func=="MagicSummonArmyOfDarkness") {
    // (0x100558a0) N skeletons and N zombies: INT < 250: 3, 250..299: 4, >= 300: 5
    const int intel = heroIntelligence ? heroIntelligence() : 0;
    const int n = intel>=300 ? 5 : intel>=250 ? 4 : 3;
    for(int k=0; k<n; ++k) list.push_back("Skeleton");
    for(int k=0; k<n; ++k) list.push_back("SlaveZombie");
    res = "INT " + std::to_string(intel) + " -> " + std::to_string(n) + " + " + std::to_string(n) + "; ";
    }
  if(func=="MagicSummonArmyOfCuteness") {
    // (0x10056950) 0x10054770 first, then N rabbits (Template "Rabbit"; 0x10055210 with the effect off): INT under 250: 6,
    // 250..299: 7, 300 and more: 8
    const int intel = heroIntelligence ? heroIntelligence() : 0;
    const int n = intel>=300 ? 8 : intel>=250 ? 7 : 6;
    for(int k=0; k<n; ++k) list.push_back("Rabbit");
    res = "INT " + std::to_string(intel) + " -> " + std::to_string(n) + " rabbits; ";
    }
  if(func=="MagicSummonCompanion") {
    // (0x10055b90) the Spawn template of the spell
    if(!s.spawnName.empty()) list.push_back(s.spawnName);
    }
  if(list.empty() && func!="MagicSummonCompanion") return false;
  std::string pre = res;
  res.clear();
  dismissSummons(res);
  res = func + ": " + pre + res;
  for(size_t k=0; k<list.size(); ++k) {
    // FindSpawnPose near the caster: around him, 2 m out (the search of Script.dll is not read - GUESSED)
    const float ang = heroCastYaw + float(k)*(6.2831853f/float(std::max<size_t>(list.size(),1)));
    const Float3 at = heroCastAt+Float3{std::sin(ang)*200.f,0,std::cos(ang)*200.f};
    std::string how;
    const int i = spawnCreature(list[k],at,heroCastYaw,how);
    if(i<0) { res += list[k] + ": not spawned (" + how + "; 'SummonPartyMonster -> Could not find spawn pose' in the game); "; continue; }
    auto& n = npcs[size_t(i)];
    n.summoned = true;
    setFollow(size_t(i),1);        // ZS_FollowPlayer, ally of the hero
    if(!s.t.targetCast.empty()) startEffect(s.t.targetCast,at,"summon (target cast)",false);
    res += list[k] + " (" + how + ") PartyMemberType 5, ZS_FollowPlayer; ";
    }
  if(list.empty()) res += "no Spawn template";
  return true;
  }

// A person of a template made in the world now. The port reads the bodies of the people from the world files: it
// takes those of an entity of that template (its name, or <name>_NN), else the body of its kind by the name
// (G3_<Word>_Body_01, as the loading does for the creatures kept in templates)
int World::spawnCreature(const std::string& tpl, const Float3& at, float yaw, std::string& how) {
  const std::string t = g3::lowerName(tpl);
  int src = -1;
  for(size_t i=0; i<npcs.size(); ++i) {
    const auto& e = npcs[i].e;
    if(e.body.empty() && e.kind.empty()) continue;
    const std::string ln = g3::lowerName(e.name);
    if(ln==t) { src = int(i); break; }
    if(src<0 && ln.size()>t.size()+1 && ln.rfind(t+"_",0)==0 && std::isdigit(uint8_t(ln[t.size()+1]))) src = int(i);
    }
  g3::NpcEntry e;
  if(src>=0) { e = npcs[size_t(src)].e; how = "the body of " + e.name; }
  else {
    const std::string w = tpl.substr(0,tpl.find('_'));
    const std::string lw = g3::lowerName(w);
    if(lw.empty() || !vfs.exists("g3_"+lw+"_body_01.xact")) { how = "no entity of it in the world, no G3_" + w + "_Body_01"; return -1; }
    for(int k=0; k<16; ++k) e.m[k] = (k%5==0) ? 1.f : 0.f;
    e.kind = lw;
    e.body = "G3_" + w + "_Body_01.fxa";
    how = "the body of its kind " + e.body;
    }
  // its own: no day, no places, no party of the world file
  e.name = tpl;
  e.task.clear(); e.state.reset(); e.lastTask.reset();
  for(auto& p:e.points) p.clear();
  e.routines.clear(); e.partyLeader.reset(); e.partyMemberType = 5; e.partyWaiting = false;
  e.inventory.clear();
  e.teach = e.trade = false;
  const float sc = Mat4::fromRaw(e.m).maxScale();
  const float c = std::cos(yaw)*sc, sn = std::sin(yaw)*sc;
  // facing as the caster: x axis (cos,0,-sin), z axis (sin,0,cos)
  float m[16] = {c,0,-sn,0, 0,sc,0,0, sn,0,c,0, at.x,at.y,at.z,1};
  std::copy(m,m+16,e.m);
  Npc n;
  n.e = e;
  n.model = Mat4::fromRaw(e.m);
  n.scale = std::max(0.01f,n.model.maxScale());
  n.yaw = n.yawTarget = yaw;
  n.pos = n.home = n.start = at;
  n.homeYaw = yaw;
  n.title = strings.get("FO_"+tpl);
  if(n.title.empty() && src>=0) n.title = npcs[size_t(src)].title;
  n.alignment = src>=0 ? npcs[size_t(src)].alignment : -1;
  n.species = src>=0 ? npcs[size_t(src)].species : -1;
  n.ally = n.startAlly = true;
  n.summoned = true;
  npcs.push_back(std::move(n));
  return int(npcs.size()-1);
  }

// ---- the area spells: the routine states of the spawned entities (ZS_Summoned.cpp) ----

// The parameters MagicAreaDamageTick (0x1005a0a0) gets in each state: {damage type, wave, base, random, chance %,
// inner radius, radius, damage at the centre, at the edge} (.data of Script_Game.dll) and the timing of the state
bool World::areaSpellFromState(const std::string& state, AreaSpell& a, bool perk) const {
  a = AreaSpell{};
  a.state = state;
  auto wave = [&](int type, float radius, float centre, float edge) {
    a.damageType = type; a.wave = true; a.radius = radius; a.dmgCenter = centre; a.dmgEdge = edge;
    };
  // ZS_Firerain (0x1005af30) / ZS_Hailstorm_FadeIn_Loop (0x1005a860): TaskPosition = 8 + random(4) seconds, for the
  // player's spell + half of it with the perk of its deity (0x100580c0: x0.5, 0x10107408)
  auto rainTime = [&]() { const int d = 8 + std::rand()%4; return float(d + (perk ? int(float(d)*0.5f) : 0)); };
  auto rain = [&](int type) {
    a.damageType = type; a.wave = false; a.base = 50; a.rnd = 50; a.chance = 33;
    a.radius = 1000.f;                  // the default radius (0x100fcf48) - the rain gives none
    a.interval = 0.4f;                  // sAIWaitInstr 400 ms
    a.duration = rainTime();
    };
  if(state=="ZS_Meteor")         { wave(4,500,1000,1); a.delay = 0.5f; }   // 0x1005b750: waits 500 ms; table 0x10117030
  else if(state=="ZS_Lightning") { wave(6,500,1000,1); a.delay = 0.5f; }   // 0x1005ba70; table 0x10117054
  else if(state=="ZS_IceBomb")   { wave(3,1000,600,1); }                    // 0x1005bd90; table 0x1011700c
  else if(state=="ZS_Heatwave")  { wave(4,1000,400,1); }                    // 0x1005b230; table 0x10116fc4
  else if(state=="ZS_Frostwave") { wave(5,1000,200,1); }                    // 0x1005b4c0; table 0x10116fe8
  else if(state=="ZS_Firerain")  { rain(4); }                               // 0x1005af30; table 0x10117078
  else if(state=="ZS_Hailstorm") { rain(6); a.fadeIn = 3.f; a.fadeOut = 3.f; a.followHero = true; }   // table 0x1011709c
  else return false;
  return true;
  }

// One frame of an area spell. Its end: a.t = -1 (ZS_Decay)
void World::areaSpellStep(AreaSpell& a, float dt, const Float3& hero) {
  a.t += dt;
  if(a.followHero) {
    a.pos = hero;
    for(uint32_t id:a.fx) particles.moveTo(id,{a.pos.x,a.pos.y,a.pos.z});
    }
  const float start = a.delay + a.fadeIn;
  if(a.t<start) return;
  if(a.duration>=0.f && a.t>start+a.duration) {
    // ZS_Hailstorm_FadeOut_Loop: 3 s more, no damage; then ZS_Decay
    if(a.t>start+a.duration+a.fadeOut) {
      if(onLog) onLog("magic: " + a.name + " (" + a.state + ") over after " + std::to_string(int(a.t)) + " s, " + std::to_string(a.hits) + " hits (ZS_Decay)");
      a.t = -1.f;
      }
    return;
    }
  if(a.t<a.next) return;
  a.next = a.t + a.interval;
  // the candidates (GetEntitiesByDistance): people, alive, not of the owner's party (the hero's: his followers and
  // summoned ones), within the radius; a wave: outside its inner ring
  std::vector<std::pair<size_t,float>> c;
  for(size_t i=0; i<npcs.size(); ++i) {
    const auto& n = npcs[i];
    if(n.off || !n.ch || n.down() || npcPartyMember(i) || n.summoned) continue;
    const Float3 d = n.pos-a.pos;
    const float d2 = d.x*d.x+d.y*d.y+d.z*d.z;
    if(d2>a.radius*a.radius) continue;
    if(a.wave && a.inner!=0.f && d2<=a.inner*a.inner) continue;
    c.emplace_back(i,std::sqrt(d2));
    }
  if(c.empty()) {
    if(a.wave) {
      if(onLog) onLog("magic: " + a.name + " (" + a.state + ") no one left in " + std::to_string(int(a.radius)) + " cm after " +
                      std::to_string(a.hits) + " hits (ZS_Decay)");
      a.t = -1.f;
      }
    return;
    }
  size_t who = 0;
  int dmg = 0;
  if(a.wave) {
    // the nearest; its damage from the centre to the edge, the ring grows past it (+5 cm, 0x10107540)
    for(size_t k=1; k<c.size(); ++k) if(c[k].second<c[who].second) who = k;
    const float dist = c[who].second;
    dmg = int(std::lround(a.dmgCenter + dist/a.radius*(a.dmgEdge-a.dmgCenter)));
    a.inner = dist + 5.f;
    }
  else {
    // the rain: chance % + 5 a candidate (at most 70) against random(100), then a random one, random(rand) + base
    const int extra = std::min(int(c.size())*5,70);
    const int r = std::rand()%100;
    if(a.chance+extra<r) return;
    who = size_t(std::rand())%c.size();
    dmg = std::rand()%std::max(1,a.rnd) + a.base;
    }
  const size_t i = c[who].first;
  ++a.hits;
  if(onLog) onLog("magic: " + a.name + " (" + a.state + ") strikes " + npcs[i].e.name + " " + std::to_string(int(c[who].second)) +
                  " cm from its centre: DoDamage " + std::to_string(dmg) + " type " + std::to_string(a.damageType) +
                  (a.wave ? ", the ring now " + std::to_string(int(a.inner)) + " cm" : ", " + std::to_string(c.size()) + " in reach"));
  areaHit(i,a,dmg);
  }

// ---- what the spell scripts ask of the world (Fix 700-703) ----

// PartyMemberType of a person (gEPartyMemberType of Game.dll: 0 None, 1 Party, 2 Mob, 3 Slave, 4 Controlled, 5 Summoned)
int World::npcPartyType(size_t i) const {
  if(i>=npcs.size()) return 0;
  const auto& n = npcs[i];
  if(n.summoned) return 5;
  if(n.controlled) return 4;
  // the type the story scripts set (JoinPlayerParty 1, JoinPlayerMob 2, JoinPlayerSlavery 3: partyScript); a member the
  // port has follow the hero without such a record counts as 1 (Party) - the one value still not read
  if(partyTypeOf) { const int t = partyTypeOf(g3::lowerName(n.e.name)); if(t>0) return t; }
  return npcPartyMember(i) ? 1 : 0;
  }

// Entity::CanGoto (Script.dll 0x10019700 -> gCNavigationAdmin::CanGoto 0x1011ec60 -> gCNavigationMap::CanGoto): is there
// a way from one place to the other on the navigation map. Ours: the port's own way finding (findPath, the same map and
// obstacles); the way counts when it ends within two cells (150 cm) of the goal. Not cached (the scripts ask once per
// animal around the hero; 1500 cells of search at most per question)
bool World::canGoto(const Float3& from, const Float3& to) const {
  if((to-from).length()<150.f) return true;
  const auto path = findPath(from,to,1500,true);
  const bool ok = !path.empty() && (path.back()-to).length()<150.f;
  if(onLog) onLog(std::string("magic: CanGoto (") + std::to_string(int(from.x)) + "," + std::to_string(int(from.z)) + " -> " +
                  std::to_string(int(to.x)) + "," + std::to_string(int(to.z)) + "): " + (ok ? "a way" : "no way"));
  return ok;
  }

// PSParty::PropertyPartyMemberType set by a script: 4 after MagicWordOfControl / MagicTameAnimal (0x10054c00, 0x10054e70
// add the target to the hero's party as Controlled, Waiting false, then ZS_FollowPlayer); 5 for the summoned (the port
// sets it when it spawns them); the others are kept as the port has them
void World::setNpcPartyType(size_t i, int type) {
  if(i>=npcs.size()) return;
  auto& n = npcs[i];
  if(type==4) {
    n.controlled = true;
    if(onLog) onLog("magic: " + n.e.name + " PartyMemberType 4 (Controlled)");
    }
  else if(type==5) n.summoned = true;
  else if(type==0 || type==1) n.controlled = false;
  }

// ZS_Attack towards a person (MagicBloodlust 0x10055cb0: FullStop, then the attack reason 0x11 Bloodlust against the
// nearest one): the fight takes the foe whatever the teams (Fix 702)
void World::npcForceFoe(size_t i, size_t foe) {
  if(i>=npcs.size() || foe>=npcs.size() || i==foe) return;
  npcs[i].spellFoe = int(foe);
  npcs[i].hostile = true;
  if(onLog) onLog("magic: " + npcs[i].e.name + " ZS_Attack towards " + npcs[foe].e.name + " (the spell's foe)");
  }

void World::dismissSummon(size_t i) {
  if(i>=npcs.size() || !npcs[i].summoned || npcs[i].down()) {
    if(onLog && i<npcs.size()) onLog("magic: " + npcs[i].e.name + " ZS_RagDollDead: not a summoned one, left alone");
    return;
    }
  auto& n = npcs[i];
  n.follow = 0; n.ally = false;
  killNpc(i);
  if(onLog) onLog("magic: " + n.e.name + " ZS_RagDollDead (0x10054770): dismissed");
  }

std::vector<std::pair<Float3,int>> World::areaSpellList() const {
  std::vector<std::pair<Float3,int>> out;
  for(auto& a:areaSpells) out.push_back({a.pos,a.damageType});
  return out;
  }

// Entity::Decay of an area spell's entity (MagicDispel 0x10053460): it ends now (ZS_Decay)
void World::decayAreaSpell(size_t i) {
  if(i>=areaSpells.size()) return;
  if(onLog) onLog("magic: MagicDispel: " + areaSpells[i].name + " (" + areaSpells[i].state + ") decays");
  areaSpells[i].t = -1.f;
  }

void World::setCastLock(const Focus& f) {
  castLockFocus = f;
  castLockValid = f.valid && f.chest;
  // a plain item (not a person, chest, bookstand ...): what MagicTelekinesis lifts
  castItemValid = f.valid && !f.talk && !f.corpse && !f.chest && !f.bookstand && !f.anvil && !f.shrine && !f.boulder &&
                  !f.use && !f.bed;
  }

bool World::castItemInfo(std::string& name, Float3& pos, int& useType) const {
  if(!castItemValid) return false;
  auto ci = cells.find(castLockFocus.cell);
  if(ci==cells.end() || !ci->second.loaded || castLockFocus.item>=ci->second.items.size()) return false;
  const auto& it = ci->second.items[castLockFocus.item];
  name = it.tmpl->name; pos = it.pos; useType = std::max(it.tmpl->useType,0);
  return true;
  }

// PSRigidBody::HoverTo (0x100128e0): eCPhysicsScene::AddHoverEntity, then eCRigidBody_PS::SetMoverGoal (Engine.dll
// 0x101794a0): goal, speed, the distance to it. The item is moved by ProcessMovement (0x10178c10) - see hoverUpdate
void World::hoverCastItem(const Float3& goal, float speed) {
  if(!castItemValid) return;
  auto ci = cells.find(castLockFocus.cell);
  if(ci==cells.end() || !ci->second.loaded || castLockFocus.item>=ci->second.items.size()) return;
  const auto& it = ci->second.items[castLockFocus.item];
  const Float3 d = goal-it.pos;
  hovers.erase(std::remove_if(hovers.begin(),hovers.end(),[&](const Hover& h) { return h.cell==castLockFocus.cell && h.id==it.id; }),hovers.end());
  hovers.push_back({castLockFocus.cell,it.id,goal,speed,d.length(),0.f});
  if(onLog)
    onLog("magic: MagicTelekinesis: " + it.tmpl->name + " hovers to (" + std::to_string(int(goal.x)) + ", " + std::to_string(int(goal.y)) + ", " +
          std::to_string(int(goal.z)) + ") at " + std::to_string(int(speed)) + " (PSRigidBody::HoverTo, " + std::to_string(int(d.length())) + " cm away)");
  }

// eCRigidBody_PS::ProcessMovement (Engine.dll 0x10178c10), as read: the velocity points at the goal; its size starts at
// 0.2 x speed (0x10488780) and rises to the speed with the distance up to 100 cm (0x10488468, 0x1042677c); beyond 1000
// cm (0x10488658) it grows by (d - 1000) / 200 + 1 up to d = 3000 (0x10488778, 0x10488770, 0x10426158). The goal is
// reached when the path covered is as long as the distance at the start (GetMoverGoalReached 0x10178f20). The velocity
// is taken in cm per second (the physics velocity; a guess for the unit of the speed of the script)
void World::hoverUpdate(float dt) {
  for(size_t k=0; k<hovers.size();) {
    auto& h = hovers[k];
    auto ci = cells.find(h.cell);
    bool alive = false;
    if(ci!=cells.end() && ci->second.loaded) {
      auto& c = ci->second;
      for(auto& it:c.items) {
        if(it.id!=h.id) continue;
        alive = true;
        Float3 d = h.goal-it.pos;
        const float dist = d.length();
        float v = h.speed;
        if(dist<=100.f) v = h.speed*(0.2f+0.8f*dist/100.f);
        if(dist>1000.f) v *= (std::min(dist,3000.f)-1000.f)/200.f+1.f;
        float step = std::min(v*dt,dist);
        if(dist>1e-3f) {
          const Float3 mv = d*(step/dist);
          it.pos = it.pos+mv;
          if(it.instance<c.instances.size()) {
            auto& in = c.instances[it.instance];
            in.model.m[12] += mv.x; in.model.m[13] += mv.y; in.model.m[14] += mv.z;
            in.center = in.center+mv;
            }
          }
        h.travelled += step;
        if(h.travelled>=h.start-0.01f || dist-step<1.f) {
          if(onLog) onLog("magic: MagicTelekinesis: " + it.tmpl->name + " reached its goal (GetMoverGoalReached)");
          alive = false;
          }
        break;
        }
      }
    if(alive) ++k;
    else hovers.erase(hovers.begin()+std::ptrdiff_t(k));
    }
  }

// PSLock of the chest in focus: Status (gELockStatus: 0 Locked), Difficulty, the template of its key
bool World::lockInfo(int& status, int& difficulty, std::string& key) {
  if(!castLockValid) return false;
  auto ci = cells.find(castLockFocus.cell);
  if(ci==cells.end() || !ci->second.loaded || castLockFocus.item>=ci->second.chests.size()) return false;
  const auto& ch = ci->second.chests[castLockFocus.item];
  const auto& o  = ci->second.locations[ch.loc];
  if(o.lockStatus<0) return false;                       // no gCLock_PS
  status     = o.lockStatus==0 && spellUnlocked.count(ch.id) ? 1 : o.lockStatus;
  difficulty = o.lockDifficulty;
  key.clear();
  if(!o.key.empty()) { auto k = itemsByGuid.find(o.key); if(k!=itemsByGuid.end()) key = k->second.name; }
  return true;
  }

void World::setLockStatus(int status) {
  if(!castLockValid) return;
  auto ci = cells.find(castLockFocus.cell);
  if(ci==cells.end() || castLockFocus.item>=ci->second.chests.size()) return;
  const auto& ch = ci->second.chests[castLockFocus.item];
  if(status!=0) spellUnlocked.insert(ch.id);
  if(onLog) onLog("magic: MagicOpenLocks: the lock of " + ci->second.locations[ch.loc].mesh + " Status " + std::to_string(status) +
                  (status!=0 ? " (unlocked, no lockpick used)" : ""));
  }
