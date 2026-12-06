#pragma once
// The scripts of the game run as the game has them: Script_Game.dll of the player's game folder, in the x86
// interpreter (src/x86). This binds the engine functions it imports (Entity, PSNpc, gCScriptProcessingUnit ...) to
// our world, finds its script functions by name and calls them.
//
// A first step: the DLL is loaded and a few query scripts (IsGateGuard, GetPlayerCrime) are run as a test next to
// our own versions of them; the log shows what they gave and which imports they needed.

#include "x86/x86.h"

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

class ScriptDll {
  public:
    // the entities of our world as the scripts see them: handles (an Entity object of the scripts is 0xa8 bytes,
    // made of wrappers of its property sets; each of its dwords holds the handle, so every wrapper finds it)
    static constexpr uint32_t kNone = 0, kHero = 0xE0FFFFFFu;
    static uint32_t npcHandle(size_t npc) { return 0xE0000000u | uint32_t(npc+1); }
    static uint32_t guardPointHandle(size_t npc) { return 0xD0000000u | uint32_t(npc+1); }
    static bool     isNpc(uint32_t h, size_t& npc) { if((h&0xFF000000u)!=0xE0000000u || h==kHero || h==0xE0000000u) return false; npc = (h&0x00FFFFFFu)-1; return true; }

    // what of our world the bound functions read
    struct Host {
      std::function<void(const std::string&)> log;
      std::function<int(size_t npc)>          guardStatus;    // gEGuardStatus
      std::function<bool(size_t npc)>         hasGuardPoint;
      std::function<int(size_t npc)>          lastCrime;      // gEPlayerCrime
      std::function<std::string(size_t npc)>  name;
      };

    // Script_Game.dll of the game folder: false when it is not there or cannot be loaded (the log says why)
    bool     load(const std::string& path, Host host);
    bool     loaded() const { return ok; }
    uint32_t function(const std::string& name) const;
    size_t   functionCount() const { return scripts.size(); }

    // a script function of the kind Function (stdcall: the processing unit, self, other, an int); self / other:
    // handles; false when it stopped on a fault (the log says where)
    bool     callFunction(const std::string& name, uint32_t self, uint32_t other, int param, int& result);

    x86::Machine m;

  private:
    void     bindEngine();
    void     scanScripts();
    void     fillEntity(uint32_t addr, uint32_t handle);
    uint32_t entityOf(uint32_t addr) const { return m.mem.r32(addr); }

    bool     ok = false;
    Host     host;
    uint32_t spu = 0;                                      // the gCScriptProcessingUnit the scripts get (zeroed)
    uint32_t selfNow = 0, otherNow = 0;
    std::unordered_map<std::string,uint32_t> scripts;      // name -> address
  };
