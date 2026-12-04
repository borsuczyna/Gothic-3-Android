#pragma once

#include <functional>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "g3/infos.h"

// The dialogues of the game (Infos): which are open for a person now, and what telling one changes.
// The conditions of an info depend on the state of its quest (gEInfoCondType, worked out from the data, see
// docs/formats.md "Dialogi"); objectives of quests the engine cannot check yet keep the infos that finish them shut.
class Dialogs {
  public:
    enum Quest : int { NotStarted = 0, Running = 1, Success = 2, Closed = 3 };

    // what the player knows and has done: saved with the game
    struct State {
      std::set<std::string>      known;    // told infos (by name) and game events (SetGameEvent)
      std::map<std::string,int>  quests;   // Quest by name
      int quest(const std::string& q) const { auto i = quests.find(q); return i==quests.end() ? NotStarted : i->second; }
      };
    using ItemCount = std::function<int(const std::string&)>;   // how many of an item the player has (It_Gold: gold)

    void   load(std::vector<g3::Info> all);
    size_t size() const { return infos.size(); }
    bool   has(const std::string& owner) const;

    // an info the person begins by itself (type 1 or 2), or nullptr
    const g3::Info*              important(const std::string& owner, const State& st, const ItemCount& items) const;
    // the choices of the player (type 3 and 4) in their order
    std::vector<const g3::Info*> choices(const std::string& owner, const State& st, const ItemCount& items) const;
    // the choice that ends a talk (PC_Hero, "Koniec")
    const g3::Info*              endChoice() const { return end; }
    bool                         open(const g3::Info& in, const State& st, const ItemCount& items) const;
    // after the info was told: known, its quest
    static void                  told(const g3::Info& in, State& st);
    // the label of a choice: the first line of the player (its text key)
    static std::string           label(const g3::Info& in);

  private:
    std::vector<g3::Info>                               infos;
    std::unordered_map<std::string,std::vector<size_t>> byOwner;   // lower case owner -> infos, by SortID
    const g3::Info*                                     end = nullptr;
  };
