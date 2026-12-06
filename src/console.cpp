// The console of the test mode (as the "marvin" console of OpenGothic): commands typed on a keyboard drawn by the
// game (the system keyboard does not come to a NativeActivity), names suggested above it as you type.
#include "viewer.h"
#include "hudart.h"

#include <Tempest/Application>
#include <Tempest/Utf8Iterator>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>

using namespace Tempest;

namespace {

std::vector<std::string> words(const std::string& s) {
  std::vector<std::string> v;
  std::istringstream in(s);
  for(std::string w; in>>w; ) v.push_back(w);
  return v;
  }

std::string lower(std::string s) {
  for(auto& c:s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
  }

// the commands: name, its arguments, what it does (the help)
struct ConCommand { const char* name; const char* args; const char* help; };
const ConCommand kCommands[] = {
  {"help",   "",                      "lista poleceń"},
  {"goto",   "<postać|miasto|x z|x y z>", "przeniesienie bohatera (z ekranem wczytywania)"},
  {"pos",    "",                      "gdzie stoi bohater"},
  {"time",   "<godzina>",             "ustawia porę dnia (0-24)"},
  {"give",   "<przedmiot> [ile]",     "daje przedmiot (It_...), ujemne zabiera"},
  {"xp",     "<ile>",                 "doświadczenie"},
  {"heal",   "",                      "pełne życie, mana i wytrzymałość"},
  {"god",    "",                      "nieśmiertelność wł./wył."},
  {"kill",   "[postać]",              "zabija wroga w celu albo najbliższego (do 15 m)"},
  {"npc",    "<postać>",              "gdzie jest postać i czy żyje"},
  {"quest",  "<zadanie> [run|success|fail]", "stan zadania albo jego zmiana"},
  {"knows",  "<info|zdarzenie>",      "bohater to wie (PlayerKnows, SetGameEvent)"},
  {"forget", "<info|zdarzenie>",      "bohater tego nie wie"},
  {"sector", "<sektor> [on|off]",     "włącza albo wyłącza sektor (SetSectorStatus)"},
  {"run",    "<Polecenie> [ID1] [ID2] [Entity1] [Entity2]", "polecenie skryptu dialogu (Give, GiveXP, RunQuest...)"},
  {"find",   "<tekst>",               "szuka postaci, przedmiotów, zadań, miast"},
  {"script", "<Funkcja> [argumenty]", "funkcja skryptu gry po nazwie (Kill, AddStrength, _AI_Goto_Ext, Attack...)"},
  {"scripts","[początek] [all]",      "funkcje skryptu: zrobione (all: także te z DLL, jeszcze nie zrobione)"},
  {"later",  "<ms> <Funkcja> [arg]",  "funkcja skryptu gry po czasie (jak opóźnione wywołania NB)"},
  {"clear",  "",                      "czyści konsolę"},
};

// the keys of the keyboard, rows; the special ones by name
const char* kRows[4] = {"1234567890", "qwertyuiop", "asdfghjkl_", "zxcvbnm.-"};
constexpr int kKey = 7000, kBackspace = 7300, kEnter = 7301, kClose = 7302, kHistory = 7303, kSpace = 7304,
              kShift = 7305, kSugg = 7400;

}

void Viewer::conPrint(const std::string& s, int kind) {
  conLines.emplace_back(s,kind);
  if(conLines.size()>200)
    conLines.erase(conLines.begin(),conLines.begin()+std::ptrdiff_t(conLines.size()-200));
  if(world!=nullptr && world->onLog && kind!=0)
    world->onLog("console: " + s);
  }

void Viewer::openConsole() {
  conBack = screen;
  screen  = Screen::Console;
  if(conLines.empty())
    conPrint("Konsola trybu testowego. Wpisz help albo wybierz polecenie z podpowiedzi.",2);
  }

// What fits the word being typed: commands first, then the names its command takes (prefix before contains)
std::vector<std::string> Viewer::conSuggestions() const {
  std::vector<std::string> out;
  if(world==nullptr)
    return out;
  const bool newWord = conInput.empty() || conInput.back()==' ';
  auto w = words(conInput);
  const std::string cur = newWord ? std::string() : lower(w.back());
  if(!newWord) w.pop_back();
  std::vector<std::string> pool;
  if(w.empty()) {
    for(auto& c:kCommands) pool.push_back(c.name);
    }
  else {
    const std::string cmd = lower(w[0]);
    const size_t arg = w.size();       // 1: the first argument
    if((cmd=="goto" || cmd=="npc" || cmd=="kill") && arg==1) {
      for(auto& c:world->cityNames()) pool.push_back(c);
      if(cur.size()>=2)
        for(size_t i=0; i<world->npcCount(); ++i) pool.push_back(world->npcEntity(i));
      }
    else if(cmd=="give" && arg==1 && cur.size()>=2)
      pool = world->itemNames();
    else if(cmd=="quest" && arg==1)
      pool = world->dialogs().questNames();
    else if(cmd=="quest" && arg==2)
      pool = {"run","success","fail"};
    else if((cmd=="knows" || cmd=="forget") && arg==1 && cur.size()>=2)
      pool = world->dialogs().infoNames();
    else if(cmd=="sector" && arg==2)
      pool = {"on","off"};
    else if(cmd=="sector" && arg==1)
      for(auto& [k,v]:world->sectorChanges()) pool.push_back(k);
    else if((cmd=="script" && arg==1) || (cmd=="later" && arg==2))
      pool = script.names(cur,false,24);
    else if(cmd=="script" && arg>=2) {
      for(auto& c:world->cityNames()) pool.push_back(c);
      if(cur.size()>=2) {
        for(size_t i=0; i<world->npcCount(); ++i) pool.push_back(world->npcEntity(i));
        for(auto& n:world->itemNames()) pool.push_back(n);
        }
      pool.push_back("player");
      }
    else if(cmd=="run" && arg==1)
      pool = {"Give","GiveXP","SetGameEvent","ClearGameEvent","SetSectorStatus","RunQuest","SucceedQuest","FailQuest"};
    }
  std::vector<std::string> starts, contains;
  for(auto& p:pool) {
    if(p.empty()) continue;
    const std::string l = lower(p);
    if(l==cur && !cur.empty()) continue;
    if(l.rfind(cur,0)==0) starts.push_back(p);
    else if(!cur.empty() && l.find(cur)!=std::string::npos) contains.push_back(p);
    if(starts.size()>=24) break;
    }
  for(auto* v:{&starts,&contains})
    for(auto& p:*v) {
      if(std::find(out.begin(),out.end(),p)!=out.end()) continue;
      out.push_back(p);
      if(out.size()>=8) return out;
      }
  return out;
  }

void Viewer::conExec(const std::string& line) {
  if(world==nullptr)
    return;
  conPrint("> " + line,1);
  if(conHistory.empty() || conHistory.back()!=line)
    conHistory.push_back(line);
  conHistPos = -1;
  const auto w = words(line);
  if(w.empty())
    return;
  const std::string cmd = lower(w[0]);
  auto arg = [&](size_t i) { return i<w.size() ? w[i] : std::string(); };
  auto num = [&](const std::string& s, float& out) {
    char* e = nullptr;
    out = std::strtof(s.c_str(),&e);
    return e!=s.c_str() && *e==0;
    };
  auto fmt = [](const Float3& p) {
    return std::to_string(int(std::lround(p.x))) + " " + std::to_string(int(std::lround(p.y))) + " " + std::to_string(int(std::lround(p.z)));
    };
  // a person by its entity (Hamlar) or its name in the game (case ignored)
  auto findNpc = [&](const std::string& name) -> int {
    if(name.empty()) return -1;
    if(int i = world->npcByEntity(name); i>=0) return i;
    const std::string l = lower(name);
    for(size_t i=0; i<world->npcCount(); ++i)
      if(lower(world->npcEntity(i))==l || lower(world->npcTitle(i))==l) return int(i);
    return -1;
    };
  auto teleport = [&](const Float3& p, const std::string& what) {
    // the hero stands there (on the highest ground under the point) once the world there is loaded
    heroPos   = p;
    placed    = false;
    fallSpeed = 0;
    conPrint("goto " + what + ": " + fmt(p),2);
    startLoading(Vec3(p.x,p.y,p.z),Screen::Game);
    };

  if(cmd=="help") {
    for(auto& c:kCommands)
      conPrint(std::string(c.name) + (c.args[0] ? std::string(" ") + c.args : std::string()) + " - " + c.help,0);
    }
  else if(cmd=="clear")
    conLines.clear();
  else if(cmd=="pos")
    conPrint("bohater: " + fmt(heroPos) + ", kierunek " + std::to_string(heroYaw) + ", godzina " + std::to_string(hour),2);
  else if(cmd=="goto") {
    float a = 0, b = 0, c = 0;
    if(w.size()==4 && num(w[1],a) && num(w[2],b) && num(w[3],c))
      teleport(Float3{a,b,c},"punkt");
    else if(w.size()==3 && num(w[1],a) && num(w[2],c))
      teleport(Float3{a,100000.f,c},"punkt");     // the highest ground there
    else if(int i = findNpc(arg(1)); i>=0) {
      const Float3 p = world->npcPos(size_t(i));
      teleport(Float3{p.x+120.f,p.y+50.f,p.z},world->npcEntity(size_t(i)));
      }
    else if(Float3 p; !arg(1).empty() && world->cityCentre(lower(arg(1)),p))
      teleport(Float3{p.x,p.y+200.f,p.z},lower(arg(1)));
    else
      conPrint("goto: nie znaleziono '" + arg(1) + "'",3);
    }
  else if(cmd=="time") {
    float h = 0;
    if(num(arg(1),h) && h>=0 && h<=24) { hour = std::fmod(h,24.f); conPrint("godzina " + std::to_string(hour),2); }
    else conPrint("time: podaj godzinę 0-24",3);
    }
  else if(cmd=="give") {
    const auto* t = world->itemByName(arg(1));
    float n = 1;
    if(!arg(2).empty() && !num(arg(2),n)) n = 1;
    if(t==nullptr && lower(arg(1))!="it_gold")
      conPrint("give: nie ma przedmiotu '" + arg(1) + "'",3);
    else {
      giveItem(t!=nullptr ? t->name : std::string("It_Gold"),int(n));
      conPrint("give " + (t!=nullptr ? t->name : std::string("It_Gold")) + " x " + std::to_string(int(n)) + ", ma teraz " +
               std::to_string(itemCount(t!=nullptr ? t->name : std::string("It_Gold"))),2);
      }
    }
  else if(cmd=="xp") {
    float n = 0;
    if(num(arg(1),n)) { giveXp(int(n)); conPrint("xp " + std::to_string(int(n)) + ", poziom " + std::to_string(attr.level),2); }
    else conPrint("xp: podaj liczbę",3);
    }
  else if(cmd=="heal") {
    stats.hp = stats.hpMax; stats.mana = stats.manaMax; stats.sta = stats.staMax;
    conPrint("pełne życie, mana i wytrzymałość",2);
    }
  else if(cmd=="god") {
    conGod = !conGod;
    conPrint(std::string("nieśmiertelność ") + (conGod ? "włączona" : "wyłączona"),2);
    }
  else if(cmd=="kill") {
    int i = arg(1).empty() ? world->focusNpc : findNpc(arg(1));
    if(i<0 && arg(1).empty()) {
      // the nearest one alive that fights him or is an enemy, up to 15 m
      float best = 1500.f;
      for(size_t k=0; k<world->npcCount(); ++k) {
        if(!world->npcAlive(k)) continue;
        const Float3 p = world->npcPos(k);
        const float d = std::hypot(p.x-heroPos.x,p.z-heroPos.z);
        if(d<best && std::fabs(p.y-heroPos.y)<500.f) { best = d; i = int(k); }
        }
      }
    if(i>=0 && world->npcAlive(size_t(i))) {
      world->killNpc(size_t(i));
      conPrint("kill " + world->npcEntity(size_t(i)),2);
      }
    else conPrint("kill: nikogo nie znaleziono",3);
    }
  else if(cmd=="npc") {
    if(int i = findNpc(arg(1)); i>=0)
      conPrint(world->npcEntity(size_t(i)) + " (" + world->npcTitle(size_t(i)) + "): " + fmt(world->npcPos(size_t(i))) +
               (world->npcAlive(size_t(i)) ? ", żyje" : ", nie żyje / wyłączona"),2);
    else conPrint("npc: nie znaleziono '" + arg(1) + "'",3);
    }
  else if(cmd=="quest") {
    const auto* q = world->dialogs().quest(arg(1));
    if(q==nullptr) { conPrint("quest: nie ma zadania '" + arg(1) + "'",3); return; }
    static const char* st[] = {"nie rozpoczęte","trwa","wykonane","zamknięte"};
    const std::string s = lower(arg(2));
    g3::InfoLine l;
    l.id1 = q->name;
    if(s=="run")          l.command = "RunQuest";
    else if(s=="success") l.command = "SucceedQuest";
    else if(s=="fail")    l.command = "FailQuest";
    if(!l.command.empty() && !scriptCommand(l))
      conPrint("quest: bez zmiany (zadanie jest już w tym stanie albo nie trwa)",3);
    conPrint(q->name + ": " + st[std::clamp(talkState.quest(q->name),0,3)],2);
    }
  else if(cmd=="knows" || cmd=="forget") {
    if(arg(1).empty()) { conPrint(cmd + ": podaj nazwę",3); return; }
    if(cmd=="knows") talkState.known.insert(arg(1)); else talkState.known.erase(arg(1));
    conPrint(arg(1) + (cmd=="knows" ? ": wie" : ": nie wie"),2);
    }
  else if(cmd=="sector") {
    if(arg(1).empty()) { conPrint("sector: podaj nazwę sektora",3); return; }
    const bool on = lower(arg(2))!="off" && arg(2)!="0" && lower(arg(2))!="false";
    world->setSector(arg(1),on);
    conPrint("sektor " + arg(1) + (on ? " włączony" : " wyłączony"),2);
    }
  else if(cmd=="run") {
    g3::InfoLine l;
    l.command = arg(1); l.id1 = arg(2); l.id2 = arg(3); l.entity1 = arg(4); l.entity2 = arg(5);
    // Give to the hero by default: from npc to player
    if(lower(l.command)=="give" || lower(l.command)=="giveall") {
      if(l.entity1.empty()) l.entity1 = "npc";
      if(l.entity2.empty()) l.entity2 = "player";
      }
    if(scriptCommand(l)) conPrint("run " + l.command + ": wykonane",2);
    else conPrint("run " + l.command + ": nieznane albo bez zmiany",3);
    }
  else if(cmd=="script") {
    if(arg(1).empty()) { conPrint("script: podaj funkcję (scripts pokaże listę)",3); return; }
    GameScript::Call sc;
    sc.name = arg(1);
    sc.from = "console";
    for(size_t i=2; i<w.size(); ++i) sc.args.push_back(w[i]);
    const auto r = script.call(sc);
    conPrint(sc.name + ": " + r.text + (r.done ? " [" + std::to_string(r.value) + "]" : std::string()),r.done ? 2 : 3);
    if(!r.done && script.implemented(sc.name) && !script.help(sc.name).empty())
      conPrint("  " + sc.name + " " + script.help(sc.name),0);
    }
  else if(cmd=="later") {
    const int ms = std::atoi(arg(1).c_str());
    if(ms<=0 || arg(2).empty()) { conPrint("later: podaj czas w ms i funkcję",3); return; }
    GameScript::Call sc;
    sc.name = arg(2);
    sc.from = "console later";
    for(size_t i=3; i<w.size(); ++i) sc.args.push_back(w[i]);
    script.callLater(sc,uint64_t(ms));
    conPrint(sc.name + " za " + std::to_string(ms) + " ms (" + std::to_string(script.pending()) + " w kolejce)",2);
    }
  else if(cmd=="scripts") {
    const bool all = lower(arg(1))=="all" || lower(arg(2))=="all";
    const std::string p = lower(arg(1))=="all" ? std::string() : arg(1);
    const auto n = script.names(p,!all,40);
    for(auto& s:n)
      conPrint((script.implemented(s) ? "+ " : "  ") + script.describe(s),0);
    conPrint(std::to_string(script.boundCount()) + " zrobionych (" + std::to_string(script.boundOfIndex()) + " z " +
             std::to_string(gs::dllIndex().size()) + " w indeksie DLL)",2);
    }
  else if(cmd=="find") {
    const std::string t = lower(arg(1));
    if(t.size()<2) { conPrint("find: co najmniej 2 litery",3); return; }
    size_t n = 0;
    auto show = [&](const std::string& kind, const std::string& s) {
      if(n<30 && lower(s).find(t)!=std::string::npos) { conPrint(kind + " " + s,0); ++n; }
      };
    for(auto& c:world->cityNames()) show("miasto",c);
    for(auto& q:world->dialogs().questNames()) show("zadanie",q);
    for(auto& i:world->itemNames()) show("przedmiot",i);
    for(size_t i=0; i<world->npcCount() && n<30; ++i) show("postać",world->npcEntity(i));
    if(n==0) conPrint("find: nic",3);
    }
  else
    conPrint("nieznane polecenie '" + w[0] + "' (help)",3);
  }

void Viewer::conKey(int a) {
  if(a>=kSugg && a<kSugg+8) {
    // the suggestion replaces the word being typed
    const auto sug = conSuggestions();
    const size_t k = size_t(a-kSugg);
    if(k>=sug.size()) return;
    if(!conInput.empty() && conInput.back()!=' ') {
      const auto sp = conInput.find_last_of(' ');
      conInput = sp==std::string::npos ? std::string() : conInput.substr(0,sp+1);
      }
    conInput += sug[k] + " ";
    return;
    }
  if(a>=kKey && a<kKey+128) {
    char ch = char(a-kKey);
    if(conShift && ch>='a' && ch<='z') ch = char(ch-'a'+'A');
    conInput += ch;
    conShift = false;
    return;
    }
  switch(a) {
    case kBackspace: if(!conInput.empty()) conInput.pop_back(); break;
    case kSpace:     if(!conInput.empty() && conInput.back()!=' ') conInput += ' '; break;
    case kShift:     conShift = !conShift; break;
    case kEnter: {
      std::string l = conInput;
      while(!l.empty() && l.back()==' ') l.pop_back();
      conInput.clear();
      if(!l.empty()) conExec(l);
      break;
      }
    case kHistory:
      if(conHistory.empty()) break;
      conHistPos = conHistPos<0 ? int(conHistory.size())-1 : std::max(0,conHistPos-1);
      conInput = conHistory[size_t(conHistPos)];
      break;
    case kClose:
      if(screen==Screen::Console) screen = conBack==Screen::Console ? Screen::Game : conBack;
      break;
    }
  }

void Viewer::paintConsole(Painter& p) {
  menuItems.clear();
  if(!fontOk)
    return;
  const float W = float(w()), H = float(h());
  auto textW = [&](const Font& f, const std::string& s) {
    float x = 0;
    Utf8Iterator i(s);
    while(i.hasData()) x += float(f.letterGeometry(char16_t(i.next())).advance.x);
    return x;
    };
  auto put = [&](Font& f, const std::string& s, float x, float base, Color c) {
    p.setFont(f);
    p.setBrush(Brush(Color(0.f,0.f,0.f,0.8f)));
    p.drawText(int(x+1),int(base+1),s);
    p.setBrush(Brush(c));
    p.drawText(int(x),int(base),s);
    };
  const Color colors[4] = {Color(0.85f,0.83f,0.78f,1.f),Color(0.93f,0.80f,0.45f,1.f),Color(0.65f,0.9f,0.6f,1.f),Color(0.95f,0.5f,0.42f,1.f)};
  // the upper part: what was said, the line being typed; the lower part: the keyboard
  const float topH = H*0.42f;
  p.setBrush(Brush(Color(0.03f,0.03f,0.03f,0.86f)));
  p.drawRect(0,0,int(W),int(topH));
  const float lh = H*0.034f;
  fontSmall.setPixelSize(lh*0.82f);
  const float inputY = topH-lh*0.5f;
  {
    const size_t rows = size_t(std::max(1.f,(topH-lh*2.f)/lh));
    const size_t from = conLines.size()>rows ? conLines.size()-rows : 0;
    float y = inputY-lh*1.4f-float(conLines.size()-from-1)*lh;
    for(size_t i=from; i<conLines.size(); ++i, y+=lh) {
      std::string s = conLines[i].first;
      while(s.size()>4 && textW(fontSmall,s)>W-24.f) s.pop_back();
      put(fontSmall,s,12.f,y,colors[std::clamp(conLines[i].second,0,3)]);
      }
  }
  const bool blink = (Application::tickCount()/450)%2==0;
  put(fontSmall,"> " + conInput + (blink ? "_" : ""),12.f,inputY,colors[1]);
  // the suggestions: a row of chips over the keyboard
  const float kbTop = topH+H*0.015f;
  fontSmall.setPixelSize(H*0.032f);
  {
    const auto sug = conSuggestions();
    float x = 8.f;
    const float ch = H*0.07f;
    for(size_t k=0; k<sug.size(); ++k) {
      const float tw = textW(fontSmall,sug[k])+H*0.04f;
      if(x+tw>W-8.f) break;
      const bool pr = menuPressed==kSugg+int(k);
      p.setBrush(Brush(pr ? Color(0.45f,0.36f,0.18f,0.95f) : Color(0.18f,0.14f,0.10f,0.92f)));
      p.drawRect(int(x),int(kbTop),int(tw),int(ch));
      put(fontSmall,sug[k],x+H*0.02f,kbTop+ch*0.68f,colors[0]);
      menuItems.push_back({x,kbTop,tw,ch,kSugg+int(k)});
      x += tw+6.f;
      }
  }
  // the keyboard: 4 rows of letters, then shift, space, backspace, history, enter, close
  const float ky0 = kbTop+H*0.085f;
  const float kh  = (H-ky0-H*0.02f)/5.f;
  const float kw  = std::min(W/11.f,kh*1.6f);
  fontItem.setPixelSize(kh*0.5f);
  auto key = [&](float x, float y, float w, const std::string& label, int action, bool on = false) {
    const bool pr = menuPressed==action;
    p.setBrush(Brush(pr || on ? Color(0.45f,0.36f,0.18f,0.95f) : Color(0.12f,0.10f,0.08f,0.92f)));
    p.drawRect(int(x+2),int(y+2),int(w-4),int(kh-4));
    put(fontItem,label,x+w*0.5f-textW(fontItem,label)*0.5f,y+kh*0.66f,colors[0]);
    menuItems.push_back({x,y,w,kh,action});
    };
  for(int r=0; r<4; ++r) {
    const std::string row = kRows[r];
    const float rw = float(row.size())*kw, x0 = (W-rw)*0.5f;
    for(size_t k=0; k<row.size(); ++k) {
      char c = row[k];
      if(conShift && c>='a' && c<='z') c = char(c-'a'+'A');
      key(x0+float(k)*kw,ky0+float(r)*kh,kw,std::string(1,c),kKey+row[k]);
      }
    }
  {
    const float y = ky0+4.f*kh;
    const float total = kw*10.f, x0 = (W-total)*0.5f;
    key(x0,           y,kw*1.4f,"Shift",kShift,conShift);
    key(x0+kw*1.4f,   y,kw*3.0f,"spacja",kSpace);
    key(x0+kw*4.4f,   y,kw*1.4f,"<-",kBackspace);
    key(x0+kw*5.8f,   y,kw*1.2f,"^",kHistory);
    key(x0+kw*7.0f,   y,kw*1.8f,"Wykonaj",kEnter);
    key(x0+kw*8.8f,   y,kw*1.2f,"X",kClose);
  }
  }
