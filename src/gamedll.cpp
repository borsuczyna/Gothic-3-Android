#include "gamedll.h"

#include <cstdio>
#include <fstream>
#include <iterator>

namespace {
std::string hex(uint32_t v) { char b[16]; std::snprintf(b,sizeof(b),"0x%08x",v); return b; }
}

bool ScriptDll::load(const std::string& path, Host h) {
  host = std::move(h);
  auto log = [this](const std::string& s) { if(host.log) host.log(s); };
  std::ifstream f(path,std::ios::binary);
  if(!f) {
    log("scriptdll: no "+path+" (the scripts of the game stay ours)");
    return false;
    }
  std::vector<uint8_t> file((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>());
  std::string err;
  if(!m.load(file,err)) {
    log("scriptdll: "+path+" not loaded: "+err);
    return false;
    }
  m.log = [this](const std::string& s) { if(host.log) host.log("scriptdll: "+s); };
  spu = m.alloc(0x400,16);
  bindEngine();
  scanScripts();
  size_t bound = 0, data = 0;
  for(auto& i:m.importList()) { if(i.fn) ++bound; if(i.data) ++data; }
  log("scriptdll: "+path+": "+std::to_string(file.size())+" bytes, "+std::to_string(m.sectionList().size())+" sections, "+
      std::to_string(m.importList().size())+" imports ("+std::to_string(bound)+" bound to our world, "+std::to_string(data)+
      " variables), "+std::to_string(scripts.size())+" script functions found");
  ok = !scripts.empty();
  return ok;
  }

uint32_t ScriptDll::function(const std::string& name) const {
  auto it = scripts.find(name);
  return it==scripts.end() ? 0 : it->second;
  }

// The scripts register themselves (static constructors of Script_Game.dll): each pushes the name of its source
// file (".\Script\....cpp"), its own name and its function, then calls the registrar of its kind (Function, State,
// AiCommand, Callback ...). The same pattern read from the code finds them all without running the registration
void ScriptDll::scanScripts() {
  scripts.clear();
  const x86::Machine::Section* text = nullptr;
  for(auto& s:m.sectionList()) if(s.name==".text") text = &s;
  if(text==nullptr) return;
  auto inText = [&](uint32_t a) { return a>=text->addr && a<text->addr+text->size; };
  auto str = [&](uint32_t a, std::string& out) -> bool {
    if(!m.inImage(a) || inText(a)) return false;
    out.clear();
    for(int k=0; k<200; ++k) {
      if(!m.inImage(a+uint32_t(k))) return false;
      char c = char(m.mem.r8(a+uint32_t(k)));
      if(c==0) return !out.empty();
      if(c<32 || c>126) return false;
      out.push_back(c);
      }
    return false;
    };
  const uint32_t end = text->addr+text->size-5;
  std::string s, name, t;
  for(uint32_t i=text->addr; i<end; ++i) {
    if(m.mem.r8(i)!=0x68) continue;
    if(!str(m.mem.r32(i+1),s) || s.rfind(".\\Script\\",0)!=0) continue;
    name.clear();
    uint32_t fn = 0;
    for(uint32_t j=i+5; j<i+120 && j<end;) {
      uint8_t b = m.mem.r8(j);
      if(b==0x68) {
        uint32_t w = m.mem.r32(j+1);
        if(name.empty()) { if(str(w,t) && t.rfind(".\\",0)!=0) name = t; }
        else if(fn==0 && inText(w)) fn = w;
        j += 5;
        continue;
        }
      if(b==0xE8 && !name.empty() && fn!=0) {
        scripts.emplace(name,fn);
        break;
        }
      ++j;
      }
    i += 4;
    }
  }

void ScriptDll::fillEntity(uint32_t addr, uint32_t handle) {
  for(uint32_t k=0; k<0xa8; k+=4)
    m.mem.w32(addr+k,handle);
  }

// The engine functions the scripts call, done on our world. An Entity (Script.dll) is a value object of 0xa8 bytes
// on the stack of the script: here its dwords all hold the handle of the entity (see npcHandle)
void ScriptDll::bindEngine() {
  using x86::Machine;
  // Entity: construction, copies, comparison
  m.bind("??0Entity@@QAE@XZ",          [this](Machine& c) { fillEntity(c.self(),kNone); c.ret(c.self()); });
  m.bind("??0Entity@@QAE@ABV0@@Z",     [this](Machine& c) { fillEntity(c.self(),entityOf(c.arg(0))); c.ret(c.self()); });
  m.bind("??1Entity@@QAE@XZ",          [](Machine&) {});
  m.bind("??4Entity@@QAEAAV0@ABV0@@Z", [this](Machine& c) { fillEntity(c.self(),entityOf(c.arg(0))); c.ret(c.self()); });
  m.bind("?AttachTo@Entity@@QAE_NPAVeCEntity@@@Z", [this](Machine& c) { fillEntity(c.self(),c.arg(0)); c.ret(c.arg(0)!=0); });
  m.bind("??8Entity@@QBE_NABV0@@Z",    [this](Machine& c) { c.ret(entityOf(c.self())==entityOf(c.arg(0))); });
  m.bind("??9Entity@@QBE_NABV0@@Z",    [this](Machine& c) { c.ret(entityOf(c.self())!=entityOf(c.arg(0))); });
  m.bind("?IsValid@Entity@@QBE_NXZ",   [this](Machine& c) { c.ret(entityOf(c.self())!=kNone); });
  m.bind("?GetInstance@Entity@@QBEPAVeCEntity@@XZ", [this](Machine& c) { c.ret(entityOf(c.self())); });
  m.bind("?IsPlayer@Entity@@QBE_NXZ",  [this](Machine& c) { c.ret(entityOf(c.self())==kHero); });
  m.bind("?GetPlayer@Entity@@SG?AV1@XZ", [this](Machine& c) { fillEntity(c.arg(0),kHero); c.ret(c.arg(0)); });

  // the processing unit: who the script runs for (self) and on (other)
  m.bind("?GetSelfEntity@gCScriptProcessingUnit@@QAEPAVeCEntity@@XZ",  [this](Machine& c) { c.ret(selfNow); });
  m.bind("?GetOtherEntity@gCScriptProcessingUnit@@QAEPAVeCEntity@@XZ", [this](Machine& c) { c.ret(otherNow); });

  // PSNpc (gCNPC_PS): guards and crimes
  m.bind("??BPropertyGuardStatus@PSNpc@@QBE?AW4gEGuardStatus@@XZ", [this](Machine& c) {
    size_t n; c.ret(isNpc(entityOf(c.self()),n) && host.guardStatus ? uint32_t(host.guardStatus(n)) : 3u);
    });
  m.bind("?GetGuardPoint@PSNpc@@QBE?AVEntity@@XZ", [this](Machine& c) {
    size_t n;
    bool has = isNpc(entityOf(c.self()),n) && host.hasGuardPoint && host.hasGuardPoint(n);
    fillEntity(c.arg(0),has ? guardPointHandle(n) : kNone);
    c.ret(c.arg(0));
    });
  m.bind("??BPropertyLastPlayerCrime@PSNpc@@QBE?AW4gEPlayerCrime@@XZ", [this](Machine& c) {
    size_t n; c.ret(isNpc(entityOf(c.self()),n) && host.lastCrime ? uint32_t(host.lastCrime(n)) : 0u);
    });
  }

bool ScriptDll::callFunction(const std::string& name, uint32_t self, uint32_t other, int param, int& result) {
  result = 0;
  const uint32_t addr = function(name);
  if(!ok || addr==0) return false;
  selfNow  = self;
  otherNow = other;
  const uint64_t s0 = m.steps;
  try {
    // self / other as 0: the script asks the processing unit for them (GetSelfEntity / GetOtherEntity)
    result = int(m.call(addr,{spu,0,0,uint32_t(param)},0,2'000'000));
    }
  catch(const x86::Fault& f) {
    if(host.log) host.log("scriptdll: "+name+" stopped at "+hex(f.addr)+": "+f.what+" (after "+std::to_string(m.steps-s0)+" instructions)");
    return false;
    }
  return true;
  }
