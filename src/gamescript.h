#pragma once

#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

// The script functions of Gothic 3 by their names, as the game's DLLs register them, and our implementations of
// them. The index (src/gamescript_index.inc, made by tools/skrypty.py) holds every function Script_Game.dll registers
// at start-up (its address and source file) and the commands of the scripts of the dialogues of Game.dll. Parts of
// the port bind their implementation to a name; the dialogues, the console and later the AI call them by that name,
// so the logic of the game is written once and reached from everywhere.
namespace gs {

enum class Kind : uint8_t {
  Function,     // Script_Game.dll functions: queries and actions (CanParade, Kill, GiveXP, AddStrength, MagicHeal ...)
  State,        // states: ZS_* of the routines and of the AI, PS_* of the player, IS_* of the talks (_Loop, _End)
  AiCommand,    // the commands the AI queues (_AI_Attack, _AI_Goto_Ext, _AI_TakeItem, _AI_Die ...)
  Callback,     // the callbacks of the states (On*)
  Routine,      // Rtn_Monster, Rtn_Dead, Rtn_Player
  InfoCommand,  // the commands of the scripts of the dialogues (Game.dll: Give, Attack, SetRoutine, RunQuest ...)
  Port,         // ours only (not in the game's DLLs)
  };
const char* kindName(Kind k);

struct Entry {
  const char* name;
  uint32_t    address;   // in its DLL (0: Game.dll's dialogue commands, no own function)
  Kind        kind;
  const char* source;    // its source file in the game (ZS_Attack.cpp), or Game.dll
  };
const std::vector<Entry>& dllIndex();

}

class GameScript {
  public:
    // a call: the one it is done by (self) and to (target), as the game passes them (entity names; "player" for the
    // hero), and the arguments of the function (items, amounts, events, points ...)
    struct Call {
      std::string              name;
      std::string              self, target;
      std::vector<std::string> args;
      std::string arg(size_t i) const { return i<args.size() ? args[i] : std::string(); }
      int         num(size_t i, int def = 0) const;
      };
    struct Result {
      bool        done  = false;   // it was carried out
      int         value = 0;       // what a query returns (GetStrength, CanSleep ...)
      std::string text;            // what happened, for the console and the log
      };
    using Fn = std::function<Result(const Call&)>;

    GameScript();
    // our implementation of a function of the game (or one of the port: Kind::Port)
    void   bind(const std::string& name, Fn fn, std::string help = {});
    void   clear() { fns.clear(); }
    // carried out when bound; otherwise done stays false and the text says whether the game has it (once per name
    // into the log)
    Result call(const Call& c);
    Result call(const std::string& name, std::vector<std::string> args = {}, std::string self = {}, std::string target = {});
    bool   implemented(const std::string& name) const;
    const gs::Entry* find(const std::string& name) const;     // in the index of the game's DLLs
    std::string help(const std::string& name) const;
    // names beginning with prefix (case ignored); onlyBound: just the implemented ones
    std::vector<std::string> names(const std::string& prefix, bool onlyBound, size_t max = 64) const;
    size_t boundCount() const { return fns.size(); }
    size_t boundOfIndex() const;                              // of the index of the DLLs: how many are bound
    std::string describe(const std::string& name) const;      // "ZS_Attack (State, ZS_Attack.cpp, 0x10041230): ours"

    std::function<void(const std::string&)> onLog;

  private:
    struct Bound { Fn fn; std::string help; std::string name; };
    std::unordered_map<std::string,Bound>            fns;     // lower case name
    std::unordered_map<std::string,const gs::Entry*> index;   // lower case name
    std::set<std::string>                            missLogged;
  };
