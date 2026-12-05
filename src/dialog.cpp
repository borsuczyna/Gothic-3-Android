#include <cstring>
#include <cctype>
#include "dialog.h"

#include <algorithm>
#include <cstdlib>

namespace {
std::string lower(std::string s) {
  for(auto& c:s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
  }
}

void Dialogs::load(std::vector<g3::Info> all) {
  infos = std::move(all);
  byOwner.clear();
  end = nullptr;
  trade = nullptr;
  for(size_t i=0; i<infos.size(); ++i) {
    // trading (gEInfoCondType_Trade, 17 from the order of Game.dll): the line of the hero before the goods are shown
    if(trade==nullptr && lower(infos[i].owner)=="pc_hero" && infos[i].cond==17 && !infos[i].lines.empty() &&
       infos[i].lines[0].command=="Say")
      trade = &infos[i];
    byOwner[lower(infos[i].owner)].push_back(i);
    // the generic end of a talk: an info of the hero whose only line is the description "Koniec" (ConditionType 51)
    if(end==nullptr && lower(infos[i].owner)=="pc_hero" && infos[i].cond==51 && infos[i].lines.size()==1 &&
       infos[i].lines[0].command=="Description")
      end = &infos[i];
    }
  for(auto& [o,v]:byOwner)
    std::stable_sort(v.begin(),v.end(),[&](size_t a, size_t b){ return infos[a].sort<infos[b].sort; });
  }

bool Dialogs::hasFinisher(const std::string& q) const {
  if(finished.empty())
    for(auto& in:infos)
      if((in.cond==8 || in.cond==9) && !in.quest.empty()) const_cast<std::set<std::string>&>(finished).insert(lower(in.quest));
  return finished.count(lower(q))>0;
  }

bool Dialogs::has(const std::string& owner) const {
  return byOwner.find(lower(owner))!=byOwner.end();
  }

bool Dialogs::open(const g3::Info& in, const State& st, const ItemCount& items) const {
  // the place of the info (Folder: Myrtana/Ardea_City/, Varant/Braga/), when it must be said near something there:
  // only in that city. The same person talks of other
  // things elsewhere (Gorn in Ardea, in the prison of Gotha); PC_Hero/: everywhere
  // Also without ConditionOwnerNearEntity: any part of the Folder that is a town of the world binds it there (Gorn
  // in Ardea offered the talks of his later meetings: Myrtana/Gotha/..., the prison and the rebels)
  if(!in.folder.empty() && in.folder.rfind("PC_Hero",0)!=0) {
    std::string f = lower(in.folder);
    std::string bound;
    size_t a = 0;
    while(a<f.size()) {
      size_t b = f.find('/',a);
      if(b==std::string::npos) b = f.size();
      std::string part = f.substr(a,b-a);
      for(const char* suf:{"_city","_village","_camp"})
        if(part.size()>std::strlen(suf) && part.compare(part.size()-std::strlen(suf),std::strlen(suf),suf)==0)
          part.resize(part.size()-std::strlen(suf));
      if(towns.count(part)) bound = part;
      a = b+1;
      }
    if(!bound.empty() && bound!=st.place && (!st.place.empty() || !in.nearEntity.empty()))
      return false;
    if(bound.empty() && !in.nearEntity.empty() && !st.place.empty()) {
      // the old rule for the infos bound to a place: the second part of the Folder
      std::string g = f;
      if(!g.empty() && g.back()=='/') g.pop_back();
      const auto sl = g.find('/');
      std::string city = sl==std::string::npos ? g : g.substr(sl+1);
      if(city.size()>5 && city.compare(city.size()-5,5,"_city")==0) city.resize(city.size()-5);
      if(city!=st.place)
        return false;
      }
    }
  // told already (unless it can be told again)
  if(!in.permanent && st.known.count(in.name))
    return false;
  if(!in.parent.empty() && !st.known.count(in.parent))
    return false;
  for(auto& k:in.knows)
    if(!st.known.count(k)) return false;
  for(auto& k:in.knowsNot)
    if(st.known.count(k)) return false;
  bool itemsOk = true;
  for(size_t i=0; i<in.items.size(); ++i) {
    const int want = i<in.itemAmounts.size() ? int(in.itemAmounts[i]) : 1;
    if(items && items(in.items[i])<std::max(1,want)) itemsOk = false;
    }
  if(in.gold>0 && items && items("It_Gold")<in.gold)
    return false;
  const int q = in.quest.empty() ? -1 : st.quest(in.quest);
  switch(in.cond) {
    case 3:                     // no condition of a quest
    case 2:                     // the person greets (first meeting)
      return itemsOk;
    case 5: case 19:            // before the quest
      return itemsOk && (q<0 || q==NotStarted);
    case 6:                     // begins the quest
      return itemsOk && (q<0 || q==NotStarted);
    case 7: case 11:            // while the quest runs
      return itemsOk && (q<0 || q==Running);
    case 8: case 9: {           // finishes the quest: when its goal can be checked
      if(q>=0 && q!=Running)
        return false;
      if(!in.items.empty())
        return itemsOk;
      const QuestDef* d = quest(in.quest);
      if(d==nullptr)
        return false;
      if(d->type==1) {          // a report: told to the one it is for
        for(auto& e:d->delivery)
          if(lower(e)==lower(in.owner)) return true;
        return false;
        }
      if(d->type==0 && items) { // bring items: the player has them all
        for(size_t i=0; i<d->delivery.size(); ++i)
          if(items(d->delivery[i])<(i<d->amounts.size() ? std::max(1,d->amounts[i]) : 1)) return false;
        return !d->delivery.empty();
        }
      if(d->type==7)            // lead (him) somewhere: when they are there
        return st.known.count("G3A_Arrived_"+in.quest)>0;
      // kill, defeat, drive away, bring a person, reach a place, free a town: the goal is watched in the game
      // (Viewer::questGoals) and known as G3A_Goal_<quest> when it is reached
      return st.known.count("G3A_Goal_"+lower(in.quest))>0;
      }
    case 10:                    // after the quest succeeded
      return itemsOk && q==Success;
    default:
      return false;             // conditions not known yet (teaching, arena, trading, ...)
    }
  }

const g3::Info* Dialogs::important(const std::string& owner, const State& st, const ItemCount& items) const {
  auto it = byOwner.find(lower(owner));
  if(it==byOwner.end())
    return nullptr;
  for(auto i:it->second) {
    const auto& in = infos[i];
    if((in.type==1 || in.type==2) && open(in,st,items))
      return &in;
    }
  return nullptr;
  }

std::vector<const g3::Info*> Dialogs::choices(const std::string& owner, const State& st, const ItemCount& items) const {
  std::vector<const g3::Info*> out;
  auto it = byOwner.find(lower(owner));
  if(it==byOwner.end())
    return out;
  for(auto i:it->second) {
    const auto& in = infos[i];
    if((in.type==3 || in.type==4) && open(in,st,items) && !label(in).empty())
      out.push_back(&in);
    }
  return out;
  }

int Dialogs::told(const g3::Info& in, State& st) {
  st.known.insert(in.name);
  if(in.quest.empty())
    return -1;
  if(in.cond==6 && st.quest(in.quest)==NotStarted) {
    st.quests[in.quest] = Running;
    return Running;
    }
  if((in.cond==8 || in.cond==9) && st.quest(in.quest)==Running) {
    st.quests[in.quest] = Success;
    return Success;
    }
  return -1;
  }

void Dialogs::loadQuest(const std::string& ini) {
  QuestDef d;
  auto list = [](const std::string& v) {
    std::vector<std::string> out;
    size_t a = 0;
    while(a<=v.size()) {
      size_t b = v.find(';',a);
      if(b==std::string::npos) b = v.size();
      if(b>a) out.push_back(v.substr(a,b-a));
      a = b+1;
      }
    return out;
    };
  size_t a = 0;
  while(a<ini.size()) {
    size_t b = ini.find('\n',a);
    if(b==std::string::npos) b = ini.size();
    std::string line = ini.substr(a,b-a);
    a = b+1;
    while(!line.empty() && (line.back()=='\r' || line.back()==' ')) line.pop_back();
    const auto eq = line.find('=');
    if(eq==std::string::npos) continue;
    const std::string k = line.substr(0,eq), v = line.substr(eq+1);
    if(k=="Name")                   d.name = v;
    else if(k=="Type")              d.type = std::atoi(v.c_str());
    else if(k=="LogTopic")          d.logTopic = v;
    else if(k=="ExperiencePoints")  d.xp = std::atoi(v.c_str());
    else if(k=="Folder")            d.folder = v;
    else if(k=="DestinationEntity") d.destination = v;
    else if(k=="DeliveryEntities")  d.delivery = list(v);
    else if(k=="DeliveryAmounts")   for(auto& x:list(v)) d.amounts.push_back(std::atoi(x.c_str()));
    }
  if(!d.name.empty())
    quests[lower(d.name)] = std::move(d);
  }

const Dialogs::QuestDef* Dialogs::quest(const std::string& name) const {
  auto it = quests.find(lower(name));
  return it==quests.end() ? nullptr : &it->second;
  }

std::string Dialogs::label(const g3::Info& in) {
  for(auto& l:in.lines)
    if((l.command=="Say" || l.command=="Description") && lower(l.entity1)=="player" && !l.text.empty())
      return l.text;
  return {};
  }
