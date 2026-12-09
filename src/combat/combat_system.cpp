#include "combat/combat_system.h"
#include "combat/damage.h"
#include "combat/hit_detection.h"
#include "combat/targeting.h"
#include "g3/rules.h"

#include <algorithm>

using namespace combat;

const char* combat::stateName(State s) {
  switch(s) {
    case State::Idle:      return "idle";
    case State::Windup:    return "windup";
    case State::Strike:    return "strike";
    case State::Recover:   return "recover";
    case State::Block:     return "block";
    case State::Dodge:     return "dodge";
    case State::Stagger:   return "stagger";
    case State::KnockDown: return "knockdown";
    case State::Dead:      return "dead";
    }
  return "?";
  }

const char* combat::outcomeName(Outcome o) {
  switch(o) {
    case Outcome::Dodged:      return "dodged";
    case Outcome::Parried:     return "parried";
    case Outcome::Blocked:     return "blocked";
    case Outcome::GuardBroken: return "guard broken";
    case Outcome::Hit:         return "hit";
    case Outcome::Killed:      return "killed";
    }
  return "?";
  }

namespace {
bool protectedConflict(const FighterData& a, const FighterData& b) {
  return (a.hero && protectedFromHero(b)) || (b.hero && protectedFromHero(a)) ||
         (!a.hero && !b.hero && ((a.protectedFromPlayer && b.team==kBystanders) ||
                                 (a.team==kBystanders && b.protectedFromPlayer)));
  }

// how long a state lasts when its motion is missing (s) - ours, so that a kind without one still fights
float defaultTime(State s) {
  switch(s) {
    case State::Windup:    return 0.30f;
    case State::Strike:    return 0.45f;
    case State::Recover:   return 0.30f;
    case State::Dodge:     return 0.50f;
    case State::Stagger:   return 0.50f;
    case State::KnockDown: return 1.00f;
    case State::Dead:      return 0.80f;
    default:               return 0.f;
    }
  }
}

CombatSystem::CombatSystem(ICombatWorldQuery& world, ICombatEvents& events, Tuning tuning)
  : world_(world), events_(events), tuning_(tuning) {
  }

CombatSystem::Fighter* CombatSystem::find(FighterId id) {
  for(auto& f:fighters_) if(f->id==id) return f.get();
  return nullptr;
  }

const CombatSystem::Fighter* CombatSystem::find(FighterId id) const {
  for(auto& f:fighters_) if(f->id==id) return f.get();
  return nullptr;
  }

FighterId CombatSystem::add(const FighterData& data, const WeaponData& weapon, const MoveSet& moves,
                            IPhysicsBody* body, IAnimationDriver* anim, ICombatBrain* brain) {
  auto f = std::make_unique<Fighter>();
  f->id = nextId_++;
  f->data = data; f->weapon = weapon; f->moves = moves;
  f->body = body; f->anim = anim; f->brain = brain;
  f->res.reset(float(data.hpMax),float(data.spMax));
  Fighter& r = *f;
  fighters_.push_back(std::move(f));
  enter(r,State::Idle,nullptr);
  log("fight: " + data.name + " joins (hp " + std::to_string(data.hpMax) + ", sp " + std::to_string(data.spMax) +
      ", level " + std::to_string(data.level) + ", fighting level " + std::to_string(data.fightLevel) + ", weapon " +
      (weapon.fist ? std::string("fists") : std::to_string(weapon.damage) + (weapon.damageType==1 ? " impact" : " blade")) +
      (weapon.bladeKnown ? ", blade known" : "") + ")");
  return r.id;
  }

void CombatSystem::remove(FighterId id) {
  fighters_.erase(std::remove_if(fighters_.begin(),fighters_.end(),[&](auto& f) { return f->id==id; }),fighters_.end());
  for(auto& f:fighters_) {
    if(f->target==id) f->target = kNone;
    f->struck.erase(id);
    }
  if(player_==id) player_ = kNone;
  }

void CombatSystem::setWeapon(FighterId id, const WeaponData& w) { if(auto* f = find(id)) f->weapon = w; }
void CombatSystem::setMoves(FighterId id, const MoveSet& m)     { if(auto* f = find(id)) f->moves = m; }
void CombatSystem::setTarget(FighterId id, FighterId target) {
  if(auto* f = find(id)) {
    const auto* t = find(target);
    f->target = t && protectedConflict(f->data,t->data) ? kNone : target;
    }
  }
void CombatSystem::setData(FighterId id, const FighterData& d) {
  if(auto* f = find(id)) {
    f->data = d;
    if(const Fighter* t=find(f->target); t && protectedConflict(f->data,t->data))
      setTargetOf(*f,kNone);
    for(auto& other:fighters_)
      if(other->target==id && protectedConflict(other->data,d)) setTargetOf(*other,kNone);
    }
  }
void CombatSystem::setResources(FighterId id, float hp, float hpMax, float sp, float spMax) {
  if(auto* f = find(id)) f->res.set(hp,hpMax,sp,spMax);
  }
bool CombatSystem::knockDown(FighterId id) {
  auto* f = find(id);
  if(!f || f->state==State::Dead) return false;
  if(f->state==State::KnockDown) return true;
  if(f->data.noKnockdown) return false;
  if(!f->moves.sitDown.valid || !f->moves.sitUp.valid) return false;
  stagger(*f,Reel::SitDown,{},0);
  return f->state==State::KnockDown;
  }
FighterId CombatSystem::target(FighterId id) const { const auto* f = find(id); return f ? f->target : kNone; }

void CombatSystem::input(FighterId id, Action a) {
  auto* f = find(id);
  if(!f || f->state==State::Dead) return;
  if(id==player_ && a==Action::Dodge &&
     (f->state==State::Windup || f->state==State::Strike || f->state==State::Recover))
    f->comboInput.clear();
  if(id==player_ && isAttack(a) &&
     (f->state==State::Windup || f->state==State::Strike || f->state==State::Recover)) {
    bufferCombo(*f);
    if(f->comboInput.size()<size_t(2-f->combo)) f->comboInput.push_back(a);
    return;
    }
  f->in.push(a,clock_);
  }

void CombatSystem::setAttackHeld(FighterId id, bool held) {
  if(auto* f=find(id); f && id==player_)
    f->attackHeld = held;
  }

void CombatSystem::clearInput(FighterId id) {
  if(auto* f = find(id)) {
    f->in.clear();
    f->in.releaseBlock();
    f->comboInput.clear();
    }
  }

void CombatSystem::kill(FighterId id) {
  auto* f = find(id);
  if(!f || f->state==State::Dead) return;
  f->res.setHp(0);
  die(*f,kNone);
  }

void CombatSystem::revive(FighterId id) {
  auto* f = find(id);
  if(!f) return;
  f->res.reset(float(f->data.hpMax),float(f->data.spMax));
  f->in.clear();
  f->comboInput.clear();
  enter(*f,State::Idle,nullptr);
  }

float CombatSystem::costOf(Action a) const {
  switch(a) {
    case Action::Attack:      return tuning_.costAttack + (tuning_.altBalance ? 2.f : 0.f);
    case Action::PowerAttack: return tuning_.costPower;
    case Action::QuickAttack: return tuning_.costQuick + (tuning_.altBalance ? 2.f : 0.f);
    case Action::Dodge:       return tuning_.costDodge;
    default:                  return 0.f;
    }
  }

float CombatSystem::reach(const Fighter& f) const {
  // GetAttackRange of the scripts remains the broad phase, even when the blade's length is estimated.
  return float(g3::rules::combatBodyRange(f.data.kind,f.weapon.fist));
  }

void CombatSystem::enter(Fighter& f, State s, const MoveData* m, bool loop) {
  f.state = s;
  f.t     = 0;
  f.move  = m && m->valid ? m : nullptr;
  // a blow at its speed (the stamina of the alternative balancing: all its parts); anything else at its own
  const bool blow = s==State::Windup || s==State::Strike || s==State::Recover;
  if(!blow) f.rate = 1.f;
  const float rate = blow ? f.rate : 1.f;
  f.dur   = (f.move ? f.move->time() : defaultTime(s))/std::max(0.1f,rate);
  f.carryTotal = f.carryDone = 0;
  f.carryEase  = false;
  if(f.anim) f.anim->play(f.move ? f.move->clip : -1,(f.move ? f.move->rate : 1.f)*rate,loop);
  }

bool CombatSystem::startAction(Fighter& f, Action a) {
  if(isAttack(a)) {
    const bool counter = f.counterT>0;
    const float cost = counter ? 0.f : costOf(a);
    // no stamina at all: no blow. Too little: the blow goes as any other - _AI_Attack (0x100381a0) checks nothing,
    // it takes the cost (AddStaminaPoints) and strikes
    if(cost>0.f && f.res.sp()<tuning_.minStaminaToAct) {
      log("fight: " + f.data.name + " too tired for a blow (sp " + std::to_string(int(f.res.sp())) + ")");
      return false;
      }
    f.res.spendUpTo(cost);
    f.rate = 1.f;
    // the speed of the move by the stamina left (Script_Game 0x100042a0, the speed handed to sAICombatMoveInstr
    // after the cost is paid): only for the player with the alternative balancing; the vanilla game has none
    if(f.data.hero && tuning_.altBalance) {
      const auto sr = g3::rules::combatStaminaSpeed(gameAction(a),f.weapon.fist ? 0 : f.weapon.useType,f.res.sp());
      if(sr.penalty<0.f) {
        f.rate = (sr.base+sr.penalty)/sr.base;
        log("fight: " + f.data.name + " blow speed by stamina (0x100042a0, sp " + std::to_string(int(f.res.sp())) + "): " +
            std::to_string(sr.base).substr(0,4) + std::to_string(sr.penalty).substr(0,5) + " -> rate " + std::to_string(f.rate).substr(0,4));
        }
      }
    f.action = a;
    f.struck.clear();
    f.bladePrev = false;
    ++f.attackInstance;            // a new swing: its blade is not swept from the last one
    f.poseWaitLogged = false;
    // the soft lock: the player's target chosen anew in the cone of his aim; the turning goes on while raising
    if(f.id==player_ && autoTarget_) softLock(f);
    if(counter)
      if(auto* t = find(f.target); t && t->body && f.body && inCone(f,*t))
        f.body->setYaw(yawTo(f.body->position(),t->body->position()));   // a counter: at once, no raising
    const float rateNow = f.rate;
    const auto& b = f.moves.blow(a,f.combo);
    if(counter) enter(f,State::Strike,&b.hit);
    else        enter(f,State::Windup,&b.raise);
    f.rate = rateNow;
    if(f.state==State::Strike && f.body) {
      // the step of the blow forward: as far as its motion carries (the name of the motion; GetCombatMoveLength)
      const float len = b.hit.moveLength>0 ? b.hit.moveLength : float(std::max(0,g3::rules::combatMoveLength(gameAction(a))));
      f.carryDir = forwardOf(f.body->yaw()); f.carryTotal = len;
      }
    f.counterT = 0;
    f.sinceFought = 0;
    if(f.id==player_)
      log("fight: " + f.data.name + " combo blow " + std::to_string(f.combo+1) +
          " hit clip " + std::to_string(b.hit.valid ? b.hit.clip : -1));
    events_.onActionStarted(f.id,a,f.combo);
    return true;
    }
  if(a==Action::Dodge) {
    if(f.res.sp()<tuning_.minStaminaToAct || !f.res.trySpend(costOf(a))) return false;
    enter(f,State::Dodge,&f.moves.dodge);
    if(f.body) {
      f.carryDir   = forwardOf(f.body->yaw())*-1.f;
      f.carryTotal = f.moves.dodge.valid && f.moves.dodge.moveLength>0 ? f.moves.dodge.moveLength : tuning_.dodgeDistance;
      f.carryEase  = true;
      // not into a wall behind: the jump ends at it (a body's radius off it); moveAndSlide would slide along it
      float hit = 0.f;
      const Vec3 from = f.body->position()+Vec3{0,f.data.height*0.5f,0};
      if(world_.raycast(from,f.carryDir,f.carryTotal+f.data.radius,hit))
        f.carryTotal = std::max(0.f,hit-f.data.radius);
      }
    f.action = Action::None;
    events_.onActionStarted(f.id,a,0);
    return true;
    }
  return false;
  }

void CombatSystem::think(Fighter& f, float dt) {
  if(!f.brain || f.state==State::Dead || f.state==State::Stagger || f.state==State::KnockDown) return;
  const FighterView self = view(f.id);
  FighterView foe;
  const bool hasFoe = find(f.target)!=nullptr;
  if(hasFoe) foe = view(f.target);
  Action a = f.brain->think(self,hasFoe ? &foe : nullptr,dt);
  // no token of attacking: it waits its turn (parade, jump back yes; a blow no)
  if(isAttack(a) && !self.token) a = Action::None;
  if(a!=Action::None) f.in.push(a,clock_);
  }

void CombatSystem::bufferCombo(Fighter& f) {
  while(true) {
    const Action queued = f.in.take(now(),tuning_.inputBuffer,[](Action a) { return isAttack(a); });
    if(queued==Action::None) break;
    if(f.comboInput.size()<size_t(2-f.combo)) f.comboInput.push_back(queued);
    }
  }

void CombatSystem::advance(Fighter& f, float dt) {
  f.t += dt;
  const float keep = tuning_.inputBuffer;
  auto anyAction = [](Action a) { return isAttack(a) || a==Action::Dodge; };
  const bool inBlow = f.state==State::Windup || f.state==State::Strike || f.state==State::Recover;
  if(f.id==player_ && inBlow)
    bufferCombo(f);
  if(f.id==player_ && inBlow && f.attackHeld && f.combo<2 && f.comboInput.empty() &&
     f.dur>0.f && f.t/f.dur>=0.5f)
    f.comboInput.push_back(Action::Attack);
  switch(f.state) {
    case State::Idle: {
      if(f.in.blockHeld()) {
        enter(f,State::Block,&f.moves.paradeBegin);
        f.action = Action::None;
        events_.onActionStarted(f.id,Action::BlockPress,0);
        break;
        }
      const Action a = f.in.take(now(),keep,anyAction);
      if(a!=Action::None) { f.combo = 0; startAction(f,a); }
      break;
      }
    case State::Windup: {
      if(f.t>=f.dur) {
        const auto& b = f.moves.blow(f.action,f.combo);
        enter(f,State::Strike,&b.hit);
        if(f.body) {
          const float len = b.hit.moveLength>0 ? b.hit.moveLength : float(std::max(0,g3::rules::combatMoveLength(gameAction(f.action))));
          f.carryDir = forwardOf(f.body->yaw()); f.carryTotal = len;
          }
        }
      break;
      }
    case State::Strike: {
      break;
      }
    case State::Recover: {
      if(f.t>=f.dur*tuning_.recoverCancel) {
        if(f.id==player_ && f.in.blockHeld()) {
          f.combo = 0; f.comboInput.clear(); enter(f,State::Block,&f.moves.paradeBegin); break;
          }
        if(f.id==player_) {
          const Action cancel = f.in.take(now(),keep,[](Action x) { return x==Action::Dodge; });
          if(cancel==Action::Dodge) {
            if(startAction(f,cancel)) {
              f.combo = 0; f.comboInput.clear(); break;
              }
            }
          }
        Action a = Action::None;
        if(f.id==player_ && !f.comboInput.empty()) { a = f.comboInput.front(); f.comboInput.pop_front(); }
        else if(f.id!=player_) a = f.in.take(now(),keep,[](Action x) { return isAttack(x); });
        if(a!=Action::None && (f.combo<2 || f.id!=player_)) {
          const int prev = f.combo;
          f.combo = f.combo<2 ? f.combo+1 : 0;
          if(startAction(f,a)) break;
          f.combo = prev;
          f.comboInput.clear();
          }
        if(f.in.blockHeld()) { f.combo = 0; enter(f,State::Block,&f.moves.paradeBegin); break; }
        }
      if(f.t>=f.dur) { f.combo = 0; f.comboInput.clear(); f.action = Action::None; enter(f,State::Idle,nullptr); }
      break;
      }
    case State::Block: {
      if(!f.in.blockHeld()) { enter(f,State::Idle,nullptr); break; }
      // raised: held (the pose of holding the parade, looped)
      if((f.move==&f.moves.paradeBegin || f.move==&f.moves.paradeStumble) && f.t>=f.dur && f.anim &&
         f.moves.paradeHold.valid) {
        f.move = &f.moves.paradeHold;
        f.anim->play(f.moves.paradeHold.clip,f.moves.paradeHold.rate,true);
        }
      // a blow out of the parade (the game: Parade -> Attack)
      const Action a = f.in.take(now(),keep,[](Action x) { return isAttack(x); });
      if(a!=Action::None) { f.combo = 0; startAction(f,a); }
      break;
      }
    case State::Dodge:
    case State::Stagger:
      if(f.t>=f.dur) { f.action = Action::None; enter(f,State::Idle,nullptr); }
      break;
    case State::KnockDown:
      if(f.knockDownPhase==0 && f.t>=f.dur) {
        f.knockDownTimer = std::max(0.f,f.unconscious ? f.data.unconsciousTime : tuning_.knockDownHold);
        if(f.moves.sitHold.valid) {
          f.knockDownPhase = 1;
          enter(f,State::KnockDown,&f.moves.sitHold,true);
          }
        else {
          f.knockDownPhase = 1;
          f.t = 0;
          f.dur = f.knockDownTimer;
          }
        break;
        }
      if(f.knockDownPhase==1) {
        f.knockDownTimer = std::max(0.f,f.knockDownTimer-dt);
        if(f.unconscious) {
          // ZS_Unconscious_Loop: each whole second of lying +10 life, +10 stamina
          const int before = int(f.unconsciousT);
          f.unconsciousT += dt;
          for(int k=before; k<int(f.unconsciousT); ++k) {
            f.res.heal(tuning_.unconsciousHpPerSec);
            f.res.setSp(f.res.sp()+tuning_.unconsciousSpPerSec);
            }
          if(f.knockDownTimer<=0.f) {
            f.unconscious = false;
            log("fight: " + f.data.name + " gets up after ZS_Unconscious (" + std::to_string(int(f.unconsciousT)) + " s, life " +
                std::to_string(int(f.res.hp())) + "/" + std::to_string(int(f.res.hpMax())) + ")");
            }
          }
        if(f.knockDownTimer<=0.f && f.moves.sitUp.valid) {
          f.knockDownPhase = 2;
          enter(f,State::KnockDown,&f.moves.sitUp);
          }
        else if(f.knockDownTimer<=0.f) {
          f.knockDownPhase = 0;
          enter(f,State::Idle,nullptr);
          }
        }
      else if(f.knockDownPhase==2 && f.t>=f.dur) {
        f.knockDownPhase = 0;
        enter(f,State::Idle,nullptr);
        }
      break;
    case State::Dead:
      // the fall, then lying (looped)
      if(f.move==&f.moves.fall && f.t>=f.dur && f.anim && f.moves.dead.valid) {
        f.move = &f.moves.dead;
        f.anim->play(f.moves.dead.clip,f.moves.dead.rate,true);
        }
      break;
    }
  }

void CombatSystem::finishStrike(Fighter& f) {
  Action a = Action::None;
  if(f.combo<2 && (f.id!=player_ || !f.in.blockHeld())) {
    if(f.id==player_ && !f.comboInput.empty()) { a = f.comboInput.front(); f.comboInput.pop_front(); }
    else if(f.id!=player_) a = f.in.take(now(),tuning_.inputBuffer,[](Action x) { return isAttack(x); });
    }
  if(a!=Action::None) { ++f.combo; if(startAction(f,a)) return; --f.combo; f.comboInput.clear(); }
  const auto& b = f.moves.blow(f.action,f.combo);
  if(b.recover.valid) enter(f,State::Recover,&b.recover);
  else { f.combo = 0; f.comboInput.clear(); f.action = Action::None; enter(f,State::Idle,nullptr); }
  }

void CombatSystem::carry(Fighter& f, float dt) {
  if(!f.body || f.carryTotal<=0.f || f.dur<=0.f) return;
  auto shape = [&](float u) { u = std::clamp(u,0.f,1.f); return f.carryEase ? 1.f-(1.f-u)*(1.f-u)*(1.f-u) : u; };
  const float u0 = (f.t-dt)/f.dur, u1 = f.t/f.dur;
  float step = f.carryTotal*(shape(u1)-shape(u0));
  if(step<=0.f) return;
  // the step of a blow ends at the body it goes for (it does not walk into it)
  if(f.state==State::Strike)
    if(auto* t = find(f.target); t && t->body && t->state!=State::Dead) {
      const Vec3 d = flat(t->body->position()-f.body->position());
      if(dot(d,f.carryDir)>0.f) {
        const float room = length(d)-t->data.radius-f.data.radius-tuning_.lungeStopGap;
        step = std::min(step,std::max(0.f,room));
        }
      }
  f.moveAcc = f.moveAcc+f.carryDir*step;          // moved with the push in one step (commitMove)
  f.carryDone += step;
  }

void CombatSystem::push(Fighter& f, const Vec3& vel, const char* why) {
  if(!f.body || dot(vel,vel)<1.f || f.state==State::Dead) return;
  f.kb.vel = vel;
  f.kb.travelled = 0;
  f.wallLogged = false;
  events_.onImpulse(f.id,vel);
  log("fight: " + f.data.name + " pushed " + std::to_string(int(length(vel))) + " cm/s (" + why + ", mass " +
      std::to_string(int(f.data.phys.mass)) + " kg)");
  }

void CombatSystem::physicsStep(float dt) {
  for(auto& fp:fighters_) {
    Fighter& f = *fp;
    if(!f.body || f.state==State::Dead) { f.kb.vel = {}; continue; }
    if(f.freeze>0.f || !f.kb.active()) continue;      // hitstop: the push waits for the moment to pass
    // the push of this step goes into the step of the frame (moved with the motion, commitMove); then it dies out
    // (exp(-dt/tau): friction of the feet on the ground, the body taking its balance back)
    const Vec3 d = flat(f.kb.vel)*dt;
    f.moveAcc = f.moveAcc+d;
    f.kbAcc   = f.kbAcc+d;
    f.kb.vel  = f.kb.vel*std::exp(-dt/std::max(0.01f,tuning_.impulseTau));
    if(dot(f.kb.vel,f.kb.vel)<25.f) f.kb.vel = {};   // under 5 cm/s: at rest
    }
  }

// The step of the frame of one body: (motion + push) at once through moveAndSlide (the ground, walls, other people).
// What the world did not let through is taken off the push first: pushed into a wall the body stops there and its
// push is lost on it (the event of the wall), along a wall it slides with what is left
void CombatSystem::commitMove(Fighter& f, float dt) {
  const Vec3 want = f.moveAcc, push = f.kbAcc;
  f.moveAcc = {}; f.kbAcc = {};
  if(!f.body || f.state==State::Dead || dot(want,want)<1e-6f) return;
  const Vec3 moved = f.body->moveAndSlide(want);
  const float pl = length(flat(push));
  if(pl<1e-3f) return;
  const float wl = length(flat(want)), ml = length(flat(moved));
  // the push's share of what went through (the motion and the push go the same way or not: by their lengths)
  const float through = wl>1e-3f ? std::clamp(ml/wl,0.f,1.f) : 0.f;
  f.kb.travelled += pl*through;
  if(through<0.6f && f.kb.active()) {
    const float speed = length(f.kb.vel);
    const Vec3 wallN = normalize(flat(moved-want));
    if(speed>=tuning_.wallImpactSpeed && !f.wallLogged) {
      f.wallLogged = true;
      const Vec3 p = f.body->position()+Vec3{0,f.data.height*0.5f,0}-wallN*f.data.radius;
      events_.onWallImpact(f.id,p,wallN,speed);
      log("fight: " + f.data.name + " thrown against the world at " + std::to_string(int(speed)) + " cm/s");
      }
    // what goes on: along the wall (the part of the push into it is lost)
    const Vec3 n = wallN;
    f.kb.vel = dot(n,n)>0.25f ? f.kb.vel-n*std::min(0.f,dot(f.kb.vel,n)) : f.kb.vel*through;
    if(dot(f.kb.vel,f.kb.vel)<25.f) f.kb.vel = {};
    }
  if(!f.kb.active() && pl>0.f)
    log("fight: push of " + f.data.name + " over after " + std::to_string(int(f.kb.travelled)) + " cm");
  }

bool CombatSystem::inCone(const Fighter& f, const Fighter& t) const {
  if(!f.body || !t.body) return false;
  if(!sameCombatArea(f.body->position(),t.body->position())) return false;
  const Vec3 d = flat(t.body->position()-f.body->position());
  const float dist = length(d);
  if(dist<1.f) return true;
  if(dist-t.data.radius>tuning_.softLockRange*1.3f) return false;
  const float ang = std::acos(std::clamp(dot(d*(1.f/dist),forwardOf(f.body->yaw())),-1.f,1.f));
  return ang<=tuning_.softLockArc*1.3f+std::atan2(t.data.radius,dist);
  }

void CombatSystem::turn(Fighter& f, float dt) {
  // while raising and in the first part of the hit it turns to its target - if that one is in its cone (a body
  // behind is not swung round to)
  if(!f.body || !(f.state==State::Windup || (f.state==State::Strike && f.dur>0 && f.t/f.dur<tuning_.turnUntil))) return;
  const Fighter* t = find(f.target);
  if(!t || t->state==State::Dead || !t->body || !inCone(f,*t)) return;
  const Vec3 p = f.body->position();
  f.body->setYaw(turnTowards(f.body->yaw(),yawTo(p,t->body->position()),tuning_.turnRate*dt));
  if(f.state==State::Strike && f.carryTotal>0.f) f.carryDir = forwardOf(f.body->yaw());
  }

void CombatSystem::setTargetOf(Fighter& f, FighterId t) {
  if(const Fighter* target=find(t); target && protectedConflict(f.data,target->data))
    t = kNone;
  if(f.target==t) return;
  f.target = t;
  if(f.id==player_) {
    events_.onTargetChanged(f.id,t);
    if(const Fighter* n = find(t)) log("fight: target of the hero -> " + n->data.name);
    }
  }

void CombatSystem::softLock(Fighter& f) {
  if(!f.body) return;
  std::vector<TargetCandidate> cands;
  for(auto& vp:fighters_) {
    const Fighter& v = *vp;
    if(&v==&f || !v.body || v.state==State::Dead) continue;
    if(f.data.hero && (!v.data.targetable || protectedFromHero(v.data))) continue;
    if(protectedConflict(f.data,v.data)) continue;
    if(!f.data.hero && v.data.team==f.data.team && v.target!=f.id) continue;
    TargetCandidate c;
    c.id = v.id; c.pos = v.body->position(); c.radius = v.data.radius;
    c.hostile = v.target==f.id || (v.data.team!=f.data.team && v.data.team!=kBystanders);
    cands.push_back(c);
    }
  SoftLockParams p;
  p.arc = tuning_.softLockArc; p.range = tuning_.softLockRange; p.stick = 0.f;
  FighterId t = pickTarget(f.body->position(),f.body->yaw(),cands,f.target,p);
  setTargetOf(f,t);
  }

void CombatSystem::assignTokens() {
  std::vector<AttackTokens::Request> req;
  for(auto& fp:fighters_) {
    const Fighter& f = *fp;
    if(!f.brain || f.state==State::Dead || f.target==kNone || !f.body) continue;
    const Fighter* t = find(f.target);
    if(!t || !t->body || t->state==State::Dead) continue;
    AttackTokens::Request r;
    r.attacker = f.id; r.target = f.target;
    r.distance = length(flat(t->body->position()-f.body->position()));
    r.busy = f.state==State::Windup || f.state==State::Strike || f.state==State::Recover;
    req.push_back(r);
    }
  tokens_.assign(req,std::max(1,tuning_.attackTokens));
  }

bool CombatSystem::hasToken(FighterId id) const {
  const Fighter* f = find(id);
  return f && (!f->brain || tokens_.has(id));
  }

void CombatSystem::hitstop(Fighter& a, Fighter& b, float seconds) {
  if(seconds<=0.f) return;
  for(Fighter* f:{&a,&b}) {
    if(f->state==State::Dead) continue;
    f->freeze = std::max(f->freeze,seconds);
    if(f->anim) f->anim->hold(seconds);
    events_.onHitstop(f->id,seconds);
    }
  }

void CombatSystem::separate() {
  // bodies do not go into each other: an overlap pushed out by their masses (the lighter gives way more; the dead
  // lie where they fell and are walked over); through moveAndSlide, so not into walls. A pushed body running into
  // another shares its push with it (shareMomentum): a man thrown against an orc moves it a little and stops
  for(size_t i=0; i<fighters_.size(); ++i)
    for(size_t j=i+1; j<fighters_.size(); ++j) {
      Fighter& a = *fighters_[i];
      Fighter& b = *fighters_[j];
      if(!a.body || !b.body || a.state==State::Dead || b.state==State::Dead) continue;
      const Vec3 pa = a.body->position(), pb = b.body->position();
      if(std::fabs(pa.y-pb.y)>std::max(a.data.height,b.data.height)) continue;
      Vec3 d = flat(pb-pa);
      float dist = length(d);
      const float over = a.data.radius+b.data.radius+tuning_.separationMargin-dist;
      if(over<=0.f) continue;
      d = dist>1e-3f ? d*(1.f/dist) : forwardOf(a.body->yaw());
      const float ma = std::max(1.f,a.data.phys.mass), mb = std::max(1.f,b.data.phys.mass);
      const Vec3 movedA = a.body->moveAndSlide(d*(-over*mb/(ma+mb)));
      const Vec3 movedB = b.body->moveAndSlide(d*(over*ma/(ma+mb)));
      // one of them against a wall: the other takes what is left (no one goes into the other)
      const float left = over-length(flat(movedA))-length(flat(movedB));
      if(left>0.5f) { a.body->moveAndSlide(d*(-left*0.5f)); b.body->moveAndSlide(d*(left*0.5f)); }
      if(a.kb.active() || b.kb.active()) shareMomentum(a.kb,ma,b.kb,mb,d);
      }
  }

void CombatSystem::strikes(Fighter& f) {
  Vec3 a, b;
  const bool blade = f.anim && f.weapon.bladeKnown && !f.weapon.fist &&
                     f.anim->weaponSegment(f.weapon.bladeFrom,f.weapon.bladeTo,a,b);
  if(blade && f.move && !f.anim->poseCurrent()) {
    f.bladePrev = false;
    if(!f.poseWaitLogged) {
      log("fight: " + f.data.name + " waits for strike pose before blade contact");
      f.poseWaitLogged = true;
      }
    return;
    }
  const MoveData* m = f.move;
  const float frac = f.dur>0 ? f.t/f.dur : 1.f;
  const bool harmful = blade || (frac>=(m ? m->hitFrom : 0.f) && frac<=(m ? m->hitTo : 1.f));
  // the swept blade of this frame (hilt -> tip): the frame before to now, within one swing
  if(blade) {
    f.blade.radius = f.weapon.bladeRadius;
    if(!f.bladePrev) f.blade.hasPrev = false;
    f.blade.advance(a,b,frameDt_,f.attackInstance);
    }
  HitContactResult contact;
  if(harmful && f.body) {
    const Vec3 pos = f.body->position();
    const float yaw = f.body->yaw(), r = reach(f);
    // Prefer the player's target only when the blade actually meets it; otherwise hit the first eligible body.
    const bool single = f.id==player_ && !tuning_.cleave;
    bool targetInReach = false;
    if(single)
      if(const Fighter* t = find(f.target); t && t->body && t->state!=State::Dead &&
         !protectedFromHero(t->data) && !f.struck.count(t->id)) {
        const Capsule cap{t->body->position(),t->data.radius,t->data.height};
        targetInReach = inReachAndArc(pos,yaw,r+f.data.radius,tuning_.hitArc,cap);
        if(targetInReach && !blade) targetInReach = bodiesOverlapVertically(pos,f.data.height,cap);
        Vec3 met;
        HitContactResult c;
        if(targetInReach && blade)
          targetInReach = boneContact(f,*t,c) ? c.hit
                        : bladeMeets(f.bladePrev ? f.bladeA : a,f.bladePrev ? f.bladeB : b,a,b,f.weapon.bladeRadius,cap,met);
        }
    for(auto& vp:fighters_) {
      Fighter& v = *vp;
      if(&v==&f || !v.body || v.state==State::Dead || f.struck.count(v.id)) continue;
      if(f.data.hero && protectedFromHero(v.data)) continue;
      if(protectedConflict(f.data,v.data)) continue;
      // NPCs avoid allies; the hero can strike the body actually in the way.
      if(!f.data.hero && v.data.team==f.data.team && v.id!=f.target) continue;
      // bystanders (team kBystanders) are struck only by the hero or by the one going for them
      if(v.data.team==kBystanders && !f.data.hero && v.id!=f.target) continue;
      // and a bystander fighting back strikes only the one it goes for
      if(f.data.team==kBystanders && v.id!=f.target) continue;
      if(single && targetInReach && v.id!=f.target) continue;
      if(!tuning_.cleave && !f.struck.empty()) break;
      const Capsule cap{v.body->position(),v.data.radius,v.data.height};
      if(!inReachAndArc(pos,yaw,r+f.data.radius,tuning_.hitArc,cap)) continue;
      if(!blade && !bodiesOverlapVertically(pos,f.data.height,cap)) continue;
      Vec3 point = cap.feet+Vec3{0,cap.height*0.6f,0};
      bool met = true;
      bool byBones = false;
      if(blade) {
        // the bones (and the parade) of the target when its skeleton gives them, else its one capsule
        byBones = boneContact(f,v,contact);
        met = byBones ? contact.hit
                      : bladeMeets(f.bladePrev ? f.bladeA : a,f.bladePrev ? f.bladeB : b,a,b,f.weapon.bladeRadius,cap,point);
        if(byBones && met) point = contact.hitPoint;
        }
      if(!met) continue;
      f.struck.insert(v.id);
      if(single && v.id!=f.target) setTargetOf(f,v.id);
      if(byBones) contact.hitEntity = v.id;
      resolve(f,v,point,blade,byBones ? &contact : nullptr);
      if(f.state!=State::Strike || !tuning_.cleave) break;
      }
    }
  f.bladePrev = blade;
  if(blade) { f.bladeA = a; f.bladeB = b; }
  }

// The blade of f against v: the parade first (v holding it, CanParade: the weapon or shield of v met earlier in the
// sweep than its body), then the capsules of its bones. False: v has no bones to give (the one capsule decides)
bool CombatSystem::boneContact(const Fighter& f, const Fighter& v, HitContactResult& c) const {
  c = {};
  if(!tuning_.boneHits || !v.anim || !f.blade.hasPrev) return false;
  std::vector<BoneHitCapsule> caps;
  if(!v.anim->boneCapsules(caps) || caps.empty()) return false;
  HitContactResult body = sweepBlade(f.blade,caps);
  if(v.state==State::Block && v.body && f.body &&
     canParade(v.data,v.body->yaw(),v.body->position(),f.body->position(),tuning_.paradeArc)) {
    std::vector<GuardShape> guards;
    Vec3 ga, gb;
    if(v.anim && v.weapon.bladeKnown && !v.weapon.fist && v.anim->weaponSegment(v.weapon.bladeFrom,v.weapon.bladeTo,ga,gb))
      guards.push_back({ga,gb,std::max(3.f,v.weapon.bladeRadius),false});
    GuardShape sh;
    if(v.anim->shieldShape(sh)) guards.push_back(sh);
    HitContactResult g = sweepBladeGuard(f.blade,guards);
    if(g.hit && (!body.hit || g.time<=body.time)) { c = g; return true; }
    }
  c = body;
  return true;
  }

// The blade held on the parade (blocked, not parried: the parry staggers it): it bounces, the blow ends in its
// recovering at once (GUESSED: the game lets the blow run on, ParadeStumble moves only the one holding the parade)
void CombatSystem::bounce(Fighter& att) {
  if(att.state!=State::Strike) return;
  att.comboInput.clear();                            // no next blow of the combo from a blade thrown back
  const auto& b = att.moves.blow(att.action,att.combo);
  if(b.recover.valid) enter(att,State::Recover,&b.recover);
  else { att.combo = 0; att.action = Action::None; enter(att,State::Idle,nullptr); }
  log("fight: the blade of " + att.data.name + " bounces off the parade");
  }

Outcome CombatSystem::resolve(Fighter& att, Fighter& vic, const Vec3& point, bool bladeContact, const HitContactResult* contact) {
  HitEvent e;
  e.attacker = att.id; e.victim = vic.id; e.action = att.action; e.point = point;
  e.bladeContact = bladeContact;
  if(contact) {
    e.bone = contact->hitBoneId; e.part = contact->part; e.swing = contact->swingDirection;
    e.guardContact = contact->guard; e.shield = contact->shield;
    }
  const Vec3 pa = att.body->position(), pv = vic.body->position();
  e.dir = normalize(flat(pv-pa));
  if(length(e.dir)<0.5f) e.dir = forwardOf(att.body->yaw());
  // the contact: the blade's point when it was traced, else the surface of the capsule facing the attacker at the
  // height of the chest; the normal out of the body there
  e.normal = e.dir*-1.f;
  if(!bladeContact) {
    const float y = std::clamp(point.y-pv.y,0.f,vic.data.height);
    e.point = pv+Vec3{0,y,0}+e.normal*vic.data.radius;
    }
  else if(const Vec3 rad = flat(point-pv); length(rad)>1.f) e.normal = normalize(rad);
  // the push of this blow (impulse.h): the swing of the blade from the side of its motion (_L: from the left of the
  // attacker to its right... the blade goes the other way: an _L blow throws to the attacker's right) - GUESSED
  ImpulseInput ii;
  ii.fromAttacker = e.dir;
  const char side = att.move ? att.move->side : 0;
  const Vec3 right = Vec3{e.dir.z,0,-e.dir.x};            // right of the attacker looking at the victim
  ii.swing = side=='L' ? right*-1.f : side=='R' ? right : Vec3{};
  // the blade's own way at the contact when it is known (the bones): the push along it and away from the attacker
  if(length(flat(e.swing))>50.f) ii.swing = normalize(flat(e.swing));
  // the bend of the bone struck (and its parent), by the speed of the blade there
  auto bend = [&]() {
    if(!contact || contact->guard || contact->hitBoneId<0 || !vic.anim) return;
    const float speed = length(e.swing);
    vic.anim->boneHit(contact->hitBoneId,contact->parentBone,contact->part,
                      speed>50.f ? e.swing : e.dir*300.f,std::clamp(speed/std::max(1.f,tuning_.boneHitFullSpeed),0.f,1.f));
    };
  ii.action = att.action;
  ii.attackerStrength = att.data.strength;
  ii.attackerMass = att.data.phys.mass;
  ii.victim = &vic.data.phys;
  ii.victimImpactProtection = vic.data.protection[1];
  auto pushVictim = [&](Outcome o) {
    if(!tuning_.livingHitImpulse) return;
    ii.outcome = o;
    e.impulse = hitImpulse(ii,tuning_);
    push(vic,e.impulse,outcomeName(o));
    };
  att.sinceFought = vic.sinceFought = 0;
  vic.lastAttacker = att.id;
  if(vic.target==kNone) vic.target = att.id;
  if(att.target==kNone) att.target = vic.id;

  // the jump back: nothing hits in its window
  if(vic.state==State::Dodge) {
    const float u = vic.dur>0 ? vic.t/vic.dur : 1.f;
    if(u>=tuning_.dodgeFrom && u<=tuning_.dodgeTo) {
      e.outcome = Outcome::Dodged;
      events_.onDodged(e);
      log("fight: " + vic.data.name + " jumps away from the blow of " + att.data.name);
      return e.outcome;
      }
    }

  DamageInput di;
  di.attacker = &att.data; di.weapon = &att.weapon; di.victim = &vic.data; di.action = att.action;
  di.phase = att.dur>0 && att.t/att.dur>0.5f ? 2 : 1;
  // AssessHit: the blow of the hero gets the bonus of his skills (0x1002e410, given the weapon's damage x its
  // multiplier and the quality bonus - the port keeps no quality: 0); without the script none (as before)
  if(att.data.hero && skillBonusScript) {
    const int b = skillBonusScript(att.weapon,vic.data,att.weapon.fist ? 0 : att.weapon.damage);
    if(b>0) di.skillBonus = b;
    }
  e.strength = blowStrength(di);
  e.fist     = att.weapon.fist;
  int dmg = blowDamage(di,tuning_.altBalance);
  if(att.id==player_ && att.combo==2)
    dmg = std::max(1,int(float(dmg)*tuning_.comboFinisherDamage+0.5f));
  // AssessHit (Script_Game.dll 0x1002b580): a blow that takes the last life kills only when IsDeadlyDamage
  // (0x1002db80) says so; else the one struck goes down unconscious and gets up again (ZS_Unconscious).
  // CanBeKilled false (0x1002cb89): at most 30 a blow, and a blow greater than the life left does nothing.
  std::string deadlyWhy;
  bool deadly = deadlyDamage(att,vic,deadlyWhy);
  // the answer of the game's script (Script_Game.dll in the interpreter) when it gives one: used, ours kept in the
  // log next to it
  if(deadlyScript) {
    const int r = deadlyScript(att.data,att.weapon,vic.data,vic.res.hp()<=float(dmg),deadly,deadlyWhy);
    if(r>=0) {
      deadlyWhy = std::string("Script_Game.dll IsDeadlyDamage ") + (r ? "true" : "false") + (((r==1)!=deadly) ? ", ours " : ", ours the same ") +
                  (deadly ? "true" : "false") + " (" + deadlyWhy + ")";
      deadly = r==1;
      }
    }
  bool unconsciousHit = false;
  auto takeDamage = [&](float amount) {
    if(vic.data.invulnerable) amount = 0.f;
    if(!vic.data.canBeKilled && att.id!=vic.id) {
      amount = std::min(amount,float(tuning_.cannotBeKilledDamageCap));
      if(vic.res.hp()<amount) amount = 0.f;
      }
    // the last life (life <= the blow) not taken by a deadly blow: unconscious. The port keeps 1 life while it lies
    // (its fighters with none count as dead; the game leaves it at the rest of the blow)
    if(amount>0.f && vic.res.hp()<=amount && !deadly) {
      amount = std::max(0.f,vic.res.hp()-1.f);
      unconsciousHit = true;
      }
    return vic.res.damage(amount);
    };
  bool broken = false;

  // the parade (CanParade: the one striking in its field of view): in its first moment a parry, else the blow is
  // held on the weapon for stamina; too little of it and the parade breaks
  if(vic.state==State::Block && canParade(vic.data,vic.body->yaw(),pv,pa,tuning_.paradeArc)) {
    // (the parry: the first moment of raising the parade; not out of being pushed back holding it)
    if(vic.t<=tuning_.parryWindow && vic.move!=&vic.moves.paradeStumble) {
      vic.res.spendUpTo(tuning_.costParry);
      e.outcome = Outcome::Parried;
      events_.onParried(e);
      log("fight: " + vic.data.name + " parries " + att.data.name + " (" + std::to_string(int(vic.t*1000.f)) + " ms into its parade)" +
          (e.guardContact ? (e.shield ? ", blade on its shield" : ", blade on its weapon") : ""));
      vic.counterT = tuning_.counterWindow;
      hitstop(att,vic,tuning_.hitstopParry);
      // the blade bounces off: the attacker thrown back a little (its mass against a man's)
      if(tuning_.hitImpulse && tuning_.livingHitImpulse)
        push(att,e.dir*(-tuning_.parryRecoilSpeed*tuning_.impulseRefMass/std::max(10.f,att.data.phys.mass)),"parry recoil");
      // thrown out of rhythm: reeling back (a stumble), the one parrying may counter at once (counterT)
      stagger(att,tuning_.parryReel,e.dir*-1.f,0);
      return e.outcome;
      }
    const float missing = vic.res.spendUpTo(tuning_.costBlockHit);
    if(missing<=0.f) {
      e.outcome = Outcome::Blocked;
      e.damage  = int(takeDamage(float(dmg)*tuning_.blockDamageFactor)+0.5f);
      pushVictim(Outcome::Blocked);
      events_.onBlocked(e);
      hitstop(att,vic,tuning_.hitstopBlock);
      // pushed back holding the parade (ParadeStumble: its motion played, the steps back with it, as far as it
      // carries). Before, only the carry: the one parrying slid back standing in its held pose.
      const auto& ps = vic.moves.paradeStumble;
      if(ps.valid) {
        enter(vic,State::Block,&ps);
        log("fight: " + vic.data.name + " steps back with ParadeStumble (" + std::to_string(int(ps.time()*1000.f)) + " ms)");
        }
      vic.carryDir = e.dir; vic.carryEase = true;
      const float carryScale = tuning_.reelCarryScale*(vic.data.species==5 ? tuning_.orcReelCarryScale : 1.f);
      vic.carryTotal = (ps.valid && ps.moveLength>0 ? ps.moveLength : 30.f)*carryScale;
      vic.carryDone = 0;
      if(!ps.valid) vic.t = std::max(vic.t,tuning_.parryWindow+1e-3f);
      if(vic.dur<=0.f) vic.dur = ps.valid ? ps.time() : 0.4f;
      if(unconsciousHit) {
        knockOut(vic,att,e.dir,deadlyWhy);
        e.knockedOut = true;
        events_.onKnockedOut(e);
        }
      log("fight: " + vic.data.name + " holds the blow of " + att.data.name + " on its parade (sp " + std::to_string(int(vic.res.sp())) + ")" +
          (e.guardContact ? (e.shield ? ", blade on its shield" : ", blade on its weapon") : ""));
      if(e.guardContact) bounce(att);
      if(!vic.res.alive()) die(vic,att.id);
      return e.outcome;
      }
    broken = true;
    vic.in.releaseBlock();
    dmg = int(float(dmg)*tuning_.guardBrokenDamageFactor+0.5f);
    events_.onGuardBroken(e);
    log("fight: the parade of " + vic.data.name + " broken (no stamina left)");
    }

  e.damage = int(takeDamage(float(dmg))+0.5f);
  if(!vic.res.alive()) {
    e.outcome = Outcome::Killed;
    ii.outcome = Outcome::Killed;
    e.impulse = hitImpulse(ii,tuning_);       // for the ragdoll of the caller (the dead are not moved here)
    bend();
    events_.onHit(e);
    events_.onKill(e);
    hitstop(att,vic,tuning_.hitstopKill);
    log("fight: " + att.data.name + " kills " + vic.data.name + " (" + std::to_string(e.damage) + "): IsDeadlyDamage true (" +
        deadlyWhy + ") -> ZS_RagDollDead");
    die(vic,att.id);
    if(att.data.hero || (att.data.partyMember && !vic.data.partyMember)) {
      const int xp = killReward(vic.data,tuning_.altBalance);
      events_.onEnemyKilled(vic.id,xp);
      log("fight: XP +" + std::to_string(xp) + " for " + vic.data.name + " (GiveXP: level " + std::to_string(vic.data.level) + ")");
      }
    return e.outcome;
    }
  Reel r = reelOfBlow(di);
  if(vic.data.noKnockdown && r==Reel::SitDown) r = Reel::Stumble;
  if(att.id==player_ && att.combo==2 && (r==Reel::None || r==Reel::Quick))
    r = Reel::Stumble;
  if(broken && (r==Reel::None || r==Reel::Quick)) r = Reel::Stumble;
  // a blow interrupts a raising always (at least a quick stumble); one in its harmful part goes on through a light
  // hit (poise), a power attack breaks it anyway
  if(vic.state==State::Windup && r==Reel::None) r = Reel::Quick;
  bool kept = false;
  if(tuning_.poiseInStrike && vic.state==State::Strike && r==Reel::Quick && att.action!=Action::PowerAttack && !broken) {
    r = Reel::None; kept = true;
    }
  hitstop(att,vic,tuning_.hitstopHit);
  e.reel    = r;
  e.outcome = broken ? Outcome::GuardBroken : Outcome::Hit;
  e.knockedOut = unconsciousHit;
  pushVictim(e.outcome);
  bend();
  if(vic.data.hero && (vic.state==State::Stagger || vic.state==State::KnockDown))
    log("fight: hero hit again by " + att.data.name + " during " + stateName(vic.state) +
        (vic.data.invulnerable ? " (god mode)" : ""));
  events_.onHit(e);
  log("fight: " + att.data.name + " hits " + vic.data.name + " for " + std::to_string(e.damage) + " (hp " +
      std::to_string(int(vic.res.hp())) + "/" + std::to_string(int(vic.res.hpMax())) + ", " +
      (unconsciousHit ? "last life, knocked out" : r==Reel::Quick ? "quick stumble" : r==Reel::SitDown ? "knocked to sitting" : kept ? "keeps its blow" :
       r==Reel::None ? "no reel" : "stumble") + ")");
  if(unconsciousHit) { knockOut(vic,att,e.dir,deadlyWhy); events_.onKnockedOut(e); }
  else stagger(vic,r,e.dir,att.move ? att.move->side : 0);
  return e.outcome;
  }

// GetAttitude (Script_Game.dll 0x1000e3b0) as far as the port knows it: the player as "self" 0 (None); a member of
// his party has the attitude of its leader (the player: 0), towards the player himself 1 (Friendly); an NPC towards
// the player its attitudeToHero; two NPCs of sides at war 4 (Hostile), else 2 (Neutral) - OURS: the port has no
// political or species attitudes yet.
int CombatSystem::attitude(const Fighter& self, const Fighter& other) const {
  if(self.data.hero) return 0;
  if(self.data.partyMember) return other.data.hero ? 1 : 0;
  if(other.data.hero) return self.data.attitudeToHero;
  if(self.data.team!=other.data.team && self.data.team!=kBystanders && other.data.team!=kBystanders) return 4;
  return 2;
  }

// IsDeadlyDamage (Script_Game.dll 0x1002db80) for a blow of a weapon in the hand (the damager is the weapon, its
// owner the one striking): not deadly when CanBeKilled is false; deadly against a boss or Xardas; between two
// humanoids (IsHumanoid: human, orc) deadly only when the one struck is Hostile (4) or in Panic (6) towards the
// striker or the striker is Hostile towards it; anything else (a creature on either side) deadly. Spells and
// non-magic missiles (0x1002aeb0, 0x1002af70: deadly; a missile of Impact on a humanoid not) do not come here: the
// port's fight has only blows in the hand.
bool CombatSystem::deadlyDamage(const Fighter& att, const Fighter& vic, std::string& why) const {
  if(!vic.data.canBeKilled) { why = "CanBeKilled false"; return false; }
  if(vic.data.boss) { why = "boss"; return true; }
  if(!vic.data.humanoid || !att.data.humanoid) { why = vic.data.humanoid ? "struck by a creature" : "not humanoid"; return true; }
  // OURS (Fix 450): the companions and the peaceful people are only knocked out by orcs
  if((att.data.kind=="orc" || att.data.species==5) && vic.data.nonlethalFromOrcs) { why = "protected from orcs (ours)"; return false; }
  const int toAtt = attitude(vic,att), toVic = attitude(att,vic);
  why = "attitude " + std::to_string(toAtt) + "/" + std::to_string(toVic);
  return toAtt==4 || toAtt==6 || toVic==4;
  }

// ZS_Unconscious / ZS_LieKnockDown (0x10026cd0, 0x10026a30): Defeat, down on the ground, then ZS_Unconscious_Loop
// lies unconsciousTime healing each second and gets up (the player through ContinueRoutine).
void CombatSystem::knockOut(Fighter& vic, const Fighter& att, const Vec3& dir, const std::string& why) {
  vic.unconscious = true;
  vic.unconsciousT = 0;
  if(vic.state==State::KnockDown) {
    if(vic.knockDownPhase==1) vic.knockDownTimer = std::max(vic.knockDownTimer,vic.data.unconsciousTime);
    }
  else
    stagger(vic,Reel::SitDown,dir,att.move ? att.move->side : 0,true);
  vic.in.clear(); vic.comboInput.clear(); vic.in.releaseBlock();
  log("fight: AssessHit: last life of " + vic.data.name + " taken by " + att.data.name + ", IsDeadlyDamage false (" + why +
      ") -> ZS_Unconscious, lies " + std::to_string(int(vic.data.unconsciousTime)) + " s, +" +
      std::to_string(int(tuning_.unconsciousHpPerSec)) + " life a second");
  }

void CombatSystem::stagger(Fighter& f, Reel r, const Vec3& dir, char side, bool requiredKnockdown) {
  if(r==Reel::None || f.state==State::Dead || f.state==State::KnockDown) return;
  const MoveData* m = nullptr;
  State s = State::Stagger;
  switch(r) {
    case Reel::Quick:   m = &f.moves.quickStumble; break;
    // _AI_Stumble: StumbleL when the motion of the blow ends _L, else StumbleR
    case Reel::Stumble: m = side=='L' ? &f.moves.stumbleL : &f.moves.stumbleR; break;
    case Reel::SitDown:
      if((f.moves.sitDown.valid && f.moves.sitUp.valid) || requiredKnockdown) {
        m = f.moves.sitDown.valid ? &f.moves.sitDown : f.moves.fall.valid ? &f.moves.fall : nullptr;
        s = State::KnockDown; f.knockDownPhase = 0; f.knockDownTimer = 0.f;
        if(!f.moves.sitDown.valid || !f.moves.sitUp.valid)
          log("fight: " + f.data.name + " missing paired knockdown motions; keeping knockdown state" +
              (m ? " with available fall motion" : " without a fall motion"));
        }
      else {
        m = side=='L' ? &f.moves.stumbleL : &f.moves.stumbleR;
        r = Reel::Stumble;
        log("fight: " + f.data.name + " missing paired sit-down/get-up motions; using stumble");
        }
      break;
    default: break;
    }
  if(m && !m->valid && r==Reel::Stumble) m = side=='L' ? &f.moves.stumbleR : &f.moves.stumbleL;
  if(m && !m->valid) m = f.moves.stumbleR.valid ? &f.moves.stumbleR : &f.moves.quickStumble;
  f.action = Action::None;
  f.combo  = 0;
  f.comboInput.clear();
  if(f.id==player_) f.in.clear();
  enter(f,s,m);
  // carried back along the blow as far as the motion says (gCCharacterMovement_PS::CalcAniVelocity), hardest at
  // its start
  f.carryDir   = dir;
  const float carryScale = tuning_.reelCarryScale*(f.data.species==5 ? tuning_.orcReelCarryScale : 1.f);
  const bool motionDistance = f.move && f.move->moveLength>0;
  f.carryTotal = (motionDistance ? f.move->moveLength : 40.f)*carryScale;
  f.carryEase  = true;
  log("fight: " + f.data.name + " reaction carries " + std::to_string(int(f.carryTotal)) +
      " cm over " + std::to_string(int(f.dur*1000.f)) + " ms (" + (motionDistance ? "animation" : "fallback") + "; scale " +
      std::to_string(carryScale) + ")");
  if(s==State::KnockDown)
    log("fight: " + f.data.name + " sit-down clip " + std::to_string(f.move ? f.move->clip : -1) +
        (f.moves.sitHold.valid ? ", hold clip " + std::to_string(f.moves.sitHold.clip) : "") +
        ", get-up clip " + std::to_string(f.moves.sitUp.clip));
  events_.onStagger(f.id,r,dir);
  }

void CombatSystem::die(Fighter& f, FighterId killer) {
  f.action = Action::None;
  f.in.clear();
  f.comboInput.clear();
  f.in.releaseBlock();
  enter(f,State::Dead,&f.moves.fall);
  events_.onDeath(f.id,killer);
  }

void CombatSystem::update(float dt) {
  dt = std::clamp(dt,0.f,0.1f);
  clock_ += dt;
  if(dt>0.f) frameDt_ = dt;
  assignTokens();
  for(auto& f:fighters_) {
    if(f->state==State::Dead) { advance(*f,dt); continue; }
    // hitstop: it stands still (its taps wait in the buffer)
    if(f->freeze>0.f) { f->freeze = std::max(0.f,f->freeze-dt); continue; }
    if(f->id==player_ && autoTarget_) softLock(*f);
    think(*f,dt);
    advance(*f,dt);
    turn(*f,dt);
    carry(*f,dt);
    }
  // the bodies at a fixed step (the pushes die out the same at any frame rate); at most 5 steps a frame
  physAcc_ = std::min(physAcc_+dt,tuning_.fixedStep*5.f);
  while(physAcc_>=tuning_.fixedStep) { physicsStep(tuning_.fixedStep); physAcc_ -= tuning_.fixedStep; }
  // one step of each body for the frame: its motion and its push together, through the collision; then the bodies
  // kept apart (a pushed one running into another passes its push on)
  for(auto& f:fighters_) commitMove(*f,dt);
  separate();
  for(auto& f:fighters_)
    if(f->state==State::Strike && f->freeze<=0.f) strikes(*f);
  for(auto& f:fighters_)
    if(f->state==State::Strike && f->freeze<=0.f && f->t>=f->dur) finishStrike(*f);
  for(auto& f:fighters_) {
    // stamina back: slower holding the parade, faster standing in the stance (the action stopped)
    if(f->state!=State::Dead) f->res.update(dt,tuning_,f->state==State::Block,f->state==State::Idle);
    f->sinceFought += dt;
    f->counterT = std::max(0.f,f->counterT-dt);
    if(f->res.takeDirty())
      events_.onResourcesChanged(f->id,f->res.hp(),f->res.hpMax(),f->res.sp(),f->res.spMax());
    }
  }

FighterView CombatSystem::view(FighterId id) const {
  FighterView v;
  const Fighter* f = find(id);
  if(!f) return v;
  v.id = f->id; v.state = f->state; v.stateTime = f->t; v.action = f->action; v.team = f->data.team;
  if(f->body) { v.pos = f->body->position(); v.yaw = f->body->yaw(); }
  v.hp = f->res.hp(); v.hpMax = f->res.hpMax(); v.sp = f->res.sp(); v.spMax = f->res.spMax();
  v.blocking = f->state==State::Block;
  v.hero = f->data.hero;
  v.target = f->target;
  v.token = !f->brain || tokens_.has(f->id);
  v.push = f->kb.vel;
  return v;
  }

const Resources* CombatSystem::resources(FighterId id) const {
  const Fighter* f = find(id);
  return f ? &f->res : nullptr;
  }

bool CombatSystem::fightingPlayer() const {
  for(auto& f:fighters_)
    if(f->id!=player_ && f->state!=State::Dead && f->target==player_ && f->sinceFought<5.f) return true;
  return false;
  }

HudCombatState CombatSystem::hud() const {
  HudCombatState h;
  auto bar = [](const Fighter& f) {
    HudCombatState::Bar b;
    b.valid = true; b.id = f.id; b.title = f.data.title.empty() ? f.data.name : f.data.title;
    b.hp = f.res.hp(); b.hpMax = f.res.hpMax(); b.sp = f.res.sp(); b.spMax = f.res.spMax();
    if(f.body) b.head = f.body->position()+Vec3{0,f.data.height*1.05f,0};
    return b;
    };
  const Fighter* p = find(player_);
  if(!p) return h;
  h.player = bar(*p);
  // the one he fights: the one he aims at or struck last, else the nearest one fighting him (within 9 m)
  // the soft lock's target (the one his blows go to) while alive and within 9 m - the same one the damage goes to
  const Fighter* t = find(p->target);
  // (a bystander only once the fight has touched it: no bar over a peaceful one he merely looks at)
  if(t && (protectedFromHero(t->data) || t->state==State::Dead || !t->body || !p->body ||
           length(flat(t->body->position()-p->body->position()))>900.f ||
           (t->data.team==kBystanders && t->target!=player_ && t->sinceFought>8.f))) t = nullptr;
  if(!t && p->body) {
    float best = 900.f;
    for(auto& f:fighters_) {
      if(f->id==player_ || protectedFromHero(f->data) || f->state==State::Dead || f->target!=player_ || f->sinceFought>8.f || !f->body) continue;
      const float d = length(flat(f->body->position()-p->body->position()));
      if(d<best) { best = d; t = f.get(); }
      }
    }
  if(t) h.target = bar(*t);
  h.inCombat = fightingPlayer();
  return h;
  }
