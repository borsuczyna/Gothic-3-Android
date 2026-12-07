#pragma once
// Short-lived taps outside an ongoing player combo. The parade is held, not queued.

#include "combat/types.h"

#include <deque>

namespace combat {

class InputBuffer {
  public:
    void push(Action a, float now) {
      if(a==Action::BlockPress)   { blockHeld_ = true;  return; }
      if(a==Action::BlockRelease) { blockHeld_ = false; return; }
      if(a==Action::None) return;
      q_.push_back({a,now});
      while(q_.size()>4) q_.pop_front();      // a burst of taps: the last ones count
      }
    // the oldest one still fresh that the state allows (accept), taken out; Action::None if none
    template<class F>
    Action take(float now, float keep, F&& accept) {
      while(!q_.empty() && now-q_.front().t>keep) q_.pop_front();
      for(auto it=q_.begin(); it!=q_.end(); ++it)
        if(accept(it->a)) { const Action a = it->a; q_.erase(it); return a; }
      return Action::None;
      }
    bool peekAttack(float now, float keep) const {
      for(auto& e:q_) if(now-e.t<=keep && isAttack(e.a)) return true;
      return false;
      }
    void clear()          { q_.clear(); }
    bool blockHeld() const { return blockHeld_; }
    void releaseBlock()   { blockHeld_ = false; }

  private:
    struct Entry { Action a; float t; };
    std::deque<Entry> q_;
    bool blockHeld_ = false;
  };

}
