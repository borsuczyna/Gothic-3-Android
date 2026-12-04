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
  for(size_t i=0; i<infos.size(); ++i) {
    byOwner[lower(infos[i].owner)].push_back(i);
    // the generic end of a talk: an info of the hero whose only line is the description "Koniec" (ConditionType 51)
    if(end==nullptr && lower(infos[i].owner)=="pc_hero" && infos[i].cond==51 && infos[i].lines.size()==1 &&
       infos[i].lines[0].command=="Description")
      end = &infos[i];
    }
  for(auto& [o,v]:byOwner)
    std::stable_sort(v.begin(),v.end(),[&](size_t a, size_t b){ return infos[a].sort<infos[b].sort; });
  }

bool Dialogs::has(const std::string& owner) const {
  return byOwner.find(lower(owner))!=byOwner.end();
  }

bool Dialogs::open(const g3::Info& in, const State& st, const ItemCount& items) const {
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
    case 8: case 9:             // finishes the quest: only deliveries of items can be checked so far
      return !in.items.empty() && itemsOk && (q<0 || q==Running);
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

void Dialogs::told(const g3::Info& in, State& st) {
  st.known.insert(in.name);
  if(in.quest.empty())
    return;
  if(in.cond==6 && st.quest(in.quest)==NotStarted)
    st.quests[in.quest] = Running;
  if((in.cond==8 || in.cond==9) && st.quest(in.quest)==Running)
    st.quests[in.quest] = Success;
  }

std::string Dialogs::label(const g3::Info& in) {
  for(auto& l:in.lines)
    if((l.command=="Say" || l.command=="Description") && lower(l.entity1)=="player" && !l.text.empty())
      return l.text;
  return {};
  }
