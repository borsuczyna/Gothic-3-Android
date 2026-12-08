#pragma once
// The scripts of the game run as the game has them: Script_Game.dll of the player's game folder, in the x86
// interpreter (src/x86). This binds the engine functions it imports (Entity, PSNpc, PSEnclave, PSNavigation,
// bCString, bCVector ...) to our world, finds its script functions by name and calls them.
//
// What runs from the DLL now: OnEnclaveSectorRefresh (the towns after their liberation: the friends sent to their
// places after Ardea, the people of a town changed); IsGateGuard for the guards of the gates (Viewer::guardsUpdate);
// a test of IsGateGuard / GetPlayerCrime; and a report of all
// script functions run "dry" (nothing in the world changes): which engine functions they still need.

#include "x86/x86.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

class ScriptDll {
  public:
    // the entities of our world as the scripts see them: handles (an Entity object of the scripts is 0xa8 bytes,
    // made of wrappers of its property sets; each of its dwords holds the handle, so every wrapper finds it)
    static constexpr uint32_t kNone = 0, kHero = 0xE0FFFFFFu, kWorld = 0xE0FFFFFEu;
    static uint32_t npcHandle(size_t npc)         { return 0xE0000000u | uint32_t(npc+1); }
    static uint32_t guardPointHandle(size_t npc)  { return 0xD0000000u | uint32_t(npc+1); }
    static uint32_t workPointHandle(size_t npc)   { return 0xD1000000u | uint32_t(npc+1); }
    static uint32_t enclaveHandle(size_t i)       { return 0xC0000000u | uint32_t(i+1); }
    static bool     isNpc(uint32_t h, size_t& npc) {
      if((h&0xFF000000u)!=0xE0000000u) return false;
      const uint32_t v = h&0x00FFFFFFu;
      if(v==0 || v>=0x00FFFFFEu) return false;
      npc = v-1;
      return true;
      }

    struct V3 { float x = 0, y = 0, z = 0; };

    // what of our world the bound functions read and change
    struct Host {
      std::function<void(const std::string&)> log;
      std::function<V3()>                     heroPos;
      std::function<long(const std::string&)> npcByName;       // -1: none
      std::function<std::string(size_t)>      name;
      std::function<V3(size_t)>               npcPos;
      std::function<float(size_t)>            npcYaw;
      std::function<V3(size_t)>               npcHome;         // the point of its routine (its working point)
      std::function<int(size_t)>              guardStatus;     // gEGuardStatus
      std::function<bool(size_t)>             hasGuardPoint;
      std::function<int(size_t)>              lastCrime;       // gEPlayerCrime
      std::function<bool(size_t)>             followsHero;     // in the party of the hero
      std::function<int(size_t)>              npcType;         // gENPCType
      std::function<int(size_t)>              npcAlignment;    // gEPoliticalAlignment (-1 not known)
      std::function<int(size_t)>              npcSpecies;      // gESpecies (-1 not known)
      std::function<bool(const std::string&)> gameEvent;       // SetGameEvent of the infos (the known events)
      // towns (PSEnclave): where, gEEnclaveStatus (0 Routine, 1 Attack, 2 Flee), gEPoliticalAlignment, Switched
      std::function<bool(const std::string&, V3&)> enclavePos;
      std::function<int(const std::string&)>  enclaveStatus;
      std::function<int(const std::string&)>  enclaveAlignment;
      std::function<bool(const std::string&)> enclaveSwitched;
      std::function<int(const std::string&)>  questState;      // 0 not started, 1 running, 2 success, 3 closed
      std::function<float()>                  playingTime;     // seconds
      std::function<std::string(size_t)>      npcTown;         // the town of a person (its enclave), "" none
      std::function<std::vector<size_t>()>    npcsNear;        // GetNPCs: the people the engine runs (near the hero)
      std::function<std::vector<size_t>()>    partyMembers;    // the followers of the hero
      std::function<bool(size_t)>             fightsHero;      // fighting the hero (its target and attacker)
      std::function<int(size_t)>              npcLevel;
      std::function<std::string(size_t)>      npcTask;         // the task of its routine (GetCurrentTask)
      // hit points and stamina (PSPlayerMemory: the hero's own; on a person, its life): which 0 hp, 1 hp max,
      // 2 stamina, 3 stamina max, 4 mana, 5 mana max, 6 level
      std::function<int(uint32_t, int)>       stat;
      std::function<std::string(const std::string&)> locText; // the text of a key of the game's tables ("" none)
      // changes (not called in a dry run)
      std::function<void(const std::string&, int)>  setEnclaveAlignment;
      std::function<void(const std::string&, bool)> setEnclaveSwitched;
      std::function<bool(size_t, const std::string&)> setRoutine;
      std::function<void(size_t, V3, float)>  moveTo;          // out of sight of the hero (the script makes sure)
      std::function<void(const std::string&)> closeQuest;
      std::function<void(size_t)>             joinParty;
      std::function<void(size_t)>             leaveParty;
      std::function<void(const std::string&, bool)> setSector;
      std::function<void(size_t, const std::string&, int)> giveItem;
      std::function<void(const std::string&, bool)> setGameEvent;
      std::function<void(uint32_t, int, int)> setStat;         // (handle, which as for stat, value)
      std::function<void(const std::string&, int)> gameMessage; // PrintGameMessage of GUI2 (text, gEGameMessageType)
      std::function<void(size_t, V3)>         lookAt;          // SetLookAtTarget: the person turns to it
      };

    // Script_Game.dll: false when it cannot be loaded (the log says why)
    bool     load(const std::string& path, Host host);
    bool     loaded() const { return ok; }
    uint32_t function(const std::string& name) const;
    // the kinds of scripts (by the registrar each registers with): how they are called
    //   Function (processing unit, self, other, int), ret 0x10   State, AiCommand (state stack, processing unit), ret 8
    //   Callback, Routine (processing unit), ret 4
    enum class Kind { Function, State, AiCommand, Callback, Routine, Other };
    Kind     kindOf(const std::string& name) const;
    size_t   functionCount() const { return scripts.size(); }

    // a script function of the kind Function (stdcall: the processing unit, self, other, an int); self / other:
    // handles; false when it stopped on a fault (the log says where)
    bool     callFunction(const std::string& name, uint32_t self, uint32_t other, int param, int& result);

    // dry: the engine functions that change the world only write what they would do (into the log of the call)
    bool     dry = false;
    std::vector<std::string> did;          // what the last call changed (or would have, dry)

    // every script function once, dry, on these people: which engine functions they need that we do not have,
    // ranked by how many scripts call them; written to the log
    void     coverageReport(const std::vector<size_t>& people);

    x86::Machine m;

  private:
    void     bindEngine();
    void     scanScripts();
    void     fillEntity(uint32_t addr, uint32_t handle);
    uint32_t entityOf(uint32_t addr) const { return m.mem.r32(addr); }
    std::string str(uint32_t bcstring) const;               // the text of a bCString object
    std::string ustr(uint32_t bcunicodestring) const;       // the text of a bCUnicodeString (UTF-16 -> UTF-8)
    std::string ustrAt(uint32_t text) const;               // a UTF-16 text at an address
    void     newUStr(uint32_t obj, const std::string& utf8);  // a bCUnicodeString made of a text
    std::string who(uint32_t handle) const;                 // a name for the log
    std::string enclaveName(uint32_t h) const;
    bool     posOf(uint32_t h, V3& p) const;
    void     change(const std::string& what) { did.push_back(what); }

    bool     ok = false;
    Host     host;
    uint32_t app = 0;                                      // the application object (eCApplication::GetInstance)
    uint32_t spu = 0;                                      // the gCScriptProcessingUnit the scripts get (zeroed)
    uint32_t selfNow = 0, otherNow = 0;
    std::unordered_map<std::string,uint32_t> scripts;      // name -> address
    std::unordered_map<std::string,uint32_t> registrar;    // name -> its registrar
    uint32_t stateStack = 0;                               // a state stack of one empty entry (dry runs)
    uint32_t callAs(const std::string& name, uint64_t maxSteps);
    std::vector<std::string> enclaves;                     // the towns asked for by name (their handles)
  };
