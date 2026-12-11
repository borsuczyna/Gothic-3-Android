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

#include <cmath>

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
      for(auto& [k,v]:g3::templateStrings(d))
        if(s.projectileFx.empty() && v.rfind("eff_",0)==0) s.projectileFx = v;
      }
    }
  if(onLog)
    onLog("magic: " + s.t.name + ": mana " + std::to_string(s.t.minMana) + ".." + std::to_string(s.t.maxMana) + ", CastType " +
          std::to_string(s.t.castType) + ", SpellType " + std::to_string(s.t.spellType) + ", SpellTarget " + std::to_string(s.t.spellTarget) +
          ", deity " + std::to_string(s.t.deity) + ", FuncOnCast '" + s.t.funcOnCast + "', FuncOnTargetHit '" + s.t.funcOnTargetHit +
          "', anim '" + s.t.animActionCast + "', spawn " + (s.spawnName.empty() ? std::string("-") : s.spawnName + " (damage " +
          std::to_string(s.damage) + " type " + std::to_string(s.damageType) + " x" + std::to_string(s.hitMult).substr(0,4) +
          ", ShootVelocity " + std::to_string(s.velocity).substr(0,6) + ", look " + (s.projectileFx.empty() ? std::string("-") : s.projectileFx) + ")"));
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
  if(action==48 || s->t.spellType==2) { why = "summoning is not in the port yet (MagicSummon)"; return false; }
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
  heroCast.target = s->t.spellTarget==0 ? -1 : (focusNpc>=0 ? focusNpc : -2);
  // phase 2 Load: ManaUsed = MinManaCost, paid; the Load effects
  heroCast.manaUsed = s->t.minMana;
  if(usesMana && heroManaAdd) heroManaAdd(-s->t.minMana);
  const Float3 at = heroCastAt;
  if(!s->t.casterLoad.empty()) startEffect(s->t.casterLoad,at,"cast load",false,&heroCast.fx);
  if(!s->t.itemLoad.empty())   startEffect(s->t.itemLoad,at+Float3{0,130,0},"cast load (item)",false,&heroCast.fx);
  if(!s->t.targetLoad.empty() && heroCast.target>=0 && size_t(heroCast.target)<npcs.size())
    startEffect(s->t.targetLoad,npcs[size_t(heroCast.target)].pos,"cast load (target)",false,&heroCast.fx);
  // the motion: the AnimActionCast of the spell (Heal, Manipulate ...), else that of the action
  std::string act = action==47 ? "quickcast" : action==45 ? "powercast" : "cast";
  if(!s->t.animActionCast.empty()) act = g3::lowerName(s->t.animActionCast);
  heroCastMotion(act,{"begin","raise","hit","full","cast","end","recover"});
  if(onLog)
    onLog("magic: the hero casts " + s->t.name + " (" + item + "): GetCastAction " + std::to_string(action) + ", Load ManaUsed " +
          std::to_string(heroCast.manaUsed) + (usesMana ? " (mana " + std::to_string(mana) + " -> " + std::to_string(mana-s->t.minMana) + ")" :
          std::string(" (a potion: no mana)")) + ", target " + (heroCast.target==-1 ? std::string("himself") : heroCast.target>=0 ?
          npcs[size_t(heroCast.target)].e.name : std::string("none")) + ", motion " + (heroCast.motions.empty() ? std::string("none") :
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
  if(func=="MagicProjectile") {
    Projectile p;
    p.name = s->spawnName.empty() ? s->t.name : s->spawnName;
    p.spell = true;
    p.manaUsed = heroCast.manaUsed;
    p.damage = s->damage;
    p.damageType = s->damageType;
    p.mult = s->hitMult;
    p.onHit = s->t.funcOnTargetHit;
    {
      const char* perk = s->t.deity==2 ? "Perk_Firemage" : s->t.deity==0 ? "Perk_Watermage" : s->t.deity==1 ? "Perk_Darkmage" : nullptr;
      p.deityPerk = perk && heroHasPerk && heroHasPerk(perk);
    }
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
