#include "combat/resources.h"
#include "combat/data.h"

using namespace combat;

bool Resources::trySpend(float cost) {
  if(cost<=0.f) return true;
  if(sp_<cost) return false;
  sp_ -= cost; sinceSpent_ = 0; dirty_ = true;
  return true;
  }

float Resources::spendUpTo(float cost) {
  if(cost<=0.f) return 0.f;
  const float had = sp_;
  sp_ = std::max(0.f,sp_-cost); sinceSpent_ = 0; dirty_ = true;
  return std::max(0.f,cost-had);
  }

float Resources::damage(float amount) {
  const float o = hp_;
  hp_ = std::max(0.f,hp_-std::max(0.f,amount));
  dirty_ |= hp_!=o;
  return o-hp_;
  }

void Resources::update(float dt, const Tuning& t, bool blocking) {
  sinceSpent_ += dt;
  if(sinceSpent_<t.regenDelay || sp_>=spMax_) return;
  sp_ = std::min(spMax_,sp_+t.regenPerSec*(blocking ? t.regenBlockFactor : 1.f)*dt);
  dirty_ = true;
  }
