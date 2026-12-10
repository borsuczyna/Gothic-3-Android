#pragma once
// What the debug panel of the console shows (as the "Debug" window of OpenGothic's mods menu): every line of the
// log of the application kept in memory (Log tab: a filter of words, info / debug / errors, pause), and every call of
// a script function as it happens - ours (GameScript), of Script_Game.dll in the interpreter (ScriptDll) or one not
// implemented yet - with how often each was called (Scripts tab, the live list on the game screen).
// Thread safe: the cells of the world load in the background and log from there.

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace dbg {

// the kind of a line (by its words when not given): errors in red, debug the lines of the scripts
enum class Level : uint8_t { Info, Debug, Error };

struct Line {
  uint64_t    seq = 0;     // its number since the start (pause: the lines up to one number)
  uint64_t    ms  = 0;     // since the start of the program
  Level       level = Level::Info;
  std::string text;
  };

Level classify(const std::string& text);
void  log(const std::string& text);                 // classified by its words
void  log(const std::string& text, Level level);
// the lines held (the last 4000), under the lock
void  withLog(const std::function<void(const std::deque<Line>&)>& fn);
uint64_t logSeq();                                   // the number of the last line
void  clearLog();

// who carried a call out
enum class Via : uint8_t {
  Port,      // our implementation (GameScript::bind)
  Dll,       // Script_Game.dll in the interpreter (ScriptDll::callFunction, CallScriptFromScript)
  Missing,   // no implementation: the game has it, the port not yet (or no such name)
  Fault,     // Script_Game.dll stopped on a fault in it
  };
const char* viaName(Via v);

struct Call {
  uint64_t    seq = 0;
  uint64_t    ms  = 0;
  std::string name;
  std::string who;       // self -> target, the caller
  std::string result;
  Via         via   = Via::Port;
  uint8_t     depth = 0; // nested: a script called from a script
  };
struct Stat {
  std::string name;      // as first called
  uint64_t    count  = 0;
  uint64_t    lastMs = 0;
  Via         via    = Via::Port;
  std::string lastWho, lastResult;
  std::string firstWho;  // the first call: who, about whom, with what (the report of the missing ones)
  uint64_t    firstMs = 0;
  };
// an engine function Script_Game.dll imports and the port does not bind: how often, by which scripts
struct Engine {
  uint64_t count = 0;
  std::unordered_map<std::string,uint64_t> scripts;
  };
// a script of the DLL stopped on a fault: how often, the last place and why
struct Fault {
  std::string name;
  uint64_t    count = 0;
  std::string where, who;
  };

void  scriptCall(const std::string& name, Via via, const std::string& who, const std::string& result, int depth = 0);
// the last calls (newest last, up to 600) and the counts by name (lower case), under the lock
void  withScripts(const std::function<void(const std::deque<Call>&, const std::unordered_map<std::string,Stat>&)>& fn);
uint64_t scriptSeq();
void  clearScripts();
// imports: the names of the engine functions without a version of ours, separated by spaces (ScriptDll::missingInCall)
void  engineMissing(const std::string& script, const std::string& imports);
void  withMissing(const std::function<void(const std::unordered_map<std::string,Engine>&,
                                           const std::unordered_map<std::string,Fault>&,
                                           const std::unordered_map<std::string,Stat>&)>& fn);

// the lines of the reviews at the start (scriptdll: coverage ..., story: commands we do not carry out ...): kept for
// the script report even when the log has gone past them
std::vector<std::string> kept();

uint64_t nowMs();

}
