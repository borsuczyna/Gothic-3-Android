#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace g3 {

// The dialogues of the game (Infos: compiledinfos_<world>.bin, GENOMFLE with a gCInfo_PS property block for each),
// see docs/formats.md, "Dialogi"
struct InfoLine {
  std::string command;      // Say, Description, Give, GiveXP, SetGameEvent, RunQuest, End, ...
  std::string entity1;      // player, npc, or the name of an entity (who speaks / gives)
  std::string entity2;      // to whom
  std::string id1, id2;     // Give: item, amount; SetGameEvent: the event; GiveXP: the amount
  std::string text;         // key into stringtable.ini (INFO_...)
  };

struct Info {
  std::string name;         // BPANKRATZ31089
  std::string owner;        // the entity that talks (Hamlar); PC_Hero: with everyone
  std::string parent;       // only after this one was told
  std::string quest;
  int         sort = 0;
  uint32_t    type = 0;     // gEInfoType: 1, 2 the person begins; 3 a choice of the player; 0, 5 comments
  uint32_t    cond = 0;     // gEInfoCondType (see docs)
  int         gold = 0;
  bool        permanent = false;
  bool        clearChildren = false;
  bool        suppressLog = false;    // its lines stay out of the log of the quest
  std::vector<std::string> knows, knowsNot;          // game events / dialogues the player must (not) know
  std::string nearEntity;   // ConditionOwnerNearEntity: the owner must be near it (a place of the story)
  std::string secondNpc;    // CondSecondaryNPC: another person who must be there
  std::string folder;       // Folder: where it belongs (Myrtana/Ardea_City/)
  // Teach (condition 16): the perk or spell it teaches (TeachSkill: GUID of the template) or the attribute
  // (TeachAttrib STR, HP ...) and by how much (TeachAttribValue: also its price in learning points)
  std::string teachSkill, teachAttrib;
  int         teachAttribValue = 0;
  std::vector<std::string> items;                    // items the player must have
  std::vector<uint32_t>    itemAmounts;
  std::vector<InfoLine>    lines;
  };

std::vector<Info> loadInfos(const std::vector<uint8_t>& data);

}
