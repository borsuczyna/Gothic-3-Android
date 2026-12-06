#pragma once
// Life (HP) and stamina (SP) of a fighter: what actions cost, the stamina coming back after a pause, the parade
// broken when there is too little of it. Changes are reported once a frame (CombatSystem: onResourcesChanged).

#include <algorithm>

namespace combat {

struct Tuning;

class Resources {
  public:
    void  reset(float hpMax, float spMax) { hpMax_ = hp_ = std::max(1.f,hpMax); spMax_ = sp_ = std::max(0.f,spMax); sinceSpent_ = 99.f; dirty_ = true; }
    float hp() const    { return hp_; }
    float hpMax() const { return hpMax_; }
    float sp() const    { return sp_; }
    float spMax() const { return spMax_; }
    bool  alive() const { return hp_>0.f; }

    // the whole cost or nothing (a blow, the jump back): false when there is not enough
    bool  trySpend(float cost);
    // as much as there is (a blow on the parade); returns what was missing (0: all of it was there)
    float spendUpTo(float cost);
    // life taken; returns what was really taken
    float damage(float amount);
    void  heal(float amount)  { const float o = hp_; hp_ = std::min(hpMax_,hp_+std::max(0.f,amount)); dirty_ |= hp_!=o; }
    void  setHp(float v)      { hp_ = std::clamp(v,0.f,hpMax_); dirty_ = true; }
    void  setSp(float v)      { sp_ = std::clamp(v,0.f,spMax_); dirty_ = true; }
    // from outside (the viewer's stats: potions, sprinting): the most and the current; stamina taken away counts as
    // spent (no coming back meanwhile: the sprint drains it)
    void  set(float hp, float hpMax, float sp, float spMax) {
      hpMax_ = std::max(1.f,hpMax); spMax_ = std::max(0.f,spMax);
      if(sp<sp_-1e-3f) sinceSpent_ = 0;
      hp_ = std::clamp(hp,0.f,hpMax_); sp_ = std::clamp(sp,0.f,spMax_); dirty_ = true;
      }
    // the stamina comes back after regenDelay without spending (slower holding the parade)
    void  update(float dt, const Tuning& t, bool blocking, bool idle = false);
    bool  takeDirty() { const bool d = dirty_; dirty_ = false; return d; }

  private:
    float hp_ = 100, hpMax_ = 100, sp_ = 100, spMax_ = 100;
    float sinceSpent_ = 99.f;
    bool  dirty_ = true;
  };

}
