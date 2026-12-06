// x86check <Script_Game.dll>: loads the scripts of the game in the x86 interpreter (src/x86, src/gamedll.cpp), lists
// how many script functions it finds and runs IsGateGuard / GetPlayerCrime for made-up guards (every guard status,
// with and without a guard point), then all script functions dry (the report of what they need). Nothing of the DLL
// is written anywhere.
#include "gamedll.h"

#include <cstdio>

int main(int argc, char** argv) {
  if(argc<2) {
    std::printf("usage: x86check <Script_Game.dll>\n");
    return 1;
    }
  ScriptDll d;
  ScriptDll::Host h;
  h.log           = [](const std::string& s) { std::printf("%s\n",s.c_str()); };
  h.guardStatus   = [](size_t n) { return int(n%5); };
  h.hasGuardPoint = [](size_t n) { return (n/5)%2==0; };
  h.lastCrime     = [](size_t n) { return int(n%5); };
  if(!d.load(argv[1],h))
    return 1;
  int bad = 0;
  for(size_t n=0; n<10; ++n) {
    int gate = -1, crime = -1;
    d.callFunction("IsGateGuard",ScriptDll::npcHandle(n),ScriptDll::kHero,0,gate);
    d.callFunction("GetPlayerCrime",ScriptDll::npcHandle(n),ScriptDll::kHero,0,crime);
    const int wantGate = (h.hasGuardPoint(n) && h.guardStatus(n)!=3) ? 1 : 0;
    const bool ok = gate==wantGate && crime==h.lastCrime(n);
    if(!ok) ++bad;
    std::printf("status %d, guard point %d: IsGateGuard %d, GetPlayerCrime %d%s\n",h.guardStatus(n),int(h.hasGuardPoint(n)),
                gate,crime,ok ? "" : "  (expected otherwise)");
    }
  std::printf("%llu x86 instructions, %d unexpected\n",(unsigned long long)d.m.steps,bad);
  // all the script functions once, dry: what of the engine they still need
  d.coverageReport({0,1,2,3});
  return bad ? 2 : 0;
  }
