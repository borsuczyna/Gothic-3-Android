#include "g3/assets.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
template<class T>
void append(std::vector<uint8_t>& out, T value) {
  const auto* p = reinterpret_cast<const uint8_t*>(&value);
  out.insert(out.end(),p,p+sizeof(value));
  }

void property(std::vector<uint8_t>& out, uint16_t name, uint16_t type, const std::vector<uint8_t>& value) {
  append(out,name);
  append(out,type);
  append(out,uint16_t(0x1e));
  append(out,uint32_t(value.size()));
  out.insert(out.end(),value.begin(),value.end());
  }

std::vector<uint8_t> creature(int aiProperties) {
  const std::vector<std::string> strings = {
    "", "", "", "OrcGuard", "WorkingPoints", "points", "RoutineNames", "names",
    "Start", "Town", "CurrentTask", "bCString", "ZS_Guard",
    "GuardStatus", "gEGuardStatus", "Type", "gENPCType", "gCNPC_PS",
    "eCVisualAnimation_PS", "G3_Orc_Body_Warrior.fxa",
    "PoliticalAlignment", "bTPropertyContainer<enum gEPoliticalAlignment>",
    "Species", "bTPropertyContainer<enum gESpecies>",
    "AIMode", "bTPropertyContainer<enum gEAIMode>",
    "PartyLeaderEntity", "eCEntityProxy", "Waiting", "bool",
    "CurrentState", "ZS_SwitchTask", "Enclave", "bCPropertyID"
    };
  std::vector<uint8_t> data(14);
  std::memcpy(data.data(),"GENOMFLE",8);
  append(data,uint16_t(3));
  float matrix[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 1000,0,1000,1};
  for(int i=0;i<2;++i)
    for(float f:matrix) append(data,f);

  std::vector<uint8_t> points;
  append(points,uint8_t(1));
  append(points,uint32_t(2));
  for(int i=0;i<2;++i) {
    for(int j=0;j<16;++j) append(points,uint8_t(1+i));
    append(points,uint32_t(0));
    }
  property(data,4,5,points);
  std::vector<uint8_t> names;
  append(names,uint8_t(1)); append(names,uint32_t(2));
  append(names,uint16_t(8)); append(names,uint16_t(9));
  property(data,6,7,names);
  std::vector<uint8_t> task;
  append(task,uint16_t(12));
  property(data,10,11,task);
  std::vector<uint8_t> status;
  append(status,uint16_t(1)); append(status,uint32_t(2));
  property(data,13,14,status);
  std::vector<uint8_t> type;
  append(type,uint16_t(1)); append(type,uint32_t(1));
  property(data,15,16,type);
  append(data,uint16_t(17));
  append(data,uint16_t(18));
  append(data,uint16_t(19));
  if(aiProperties) {
    append(data,uint16_t(0x1e)); append(data,uint32_t(7));
    std::vector<uint8_t> value;
    append(value,uint16_t(1)); append(value,uint32_t(0));
    property(data,20,21,value);
    value.clear(); append(value,uint16_t(1)); append(value,uint32_t(5));
    property(data,22,23,value);
    value.clear(); append(value,uint16_t(1)); append(value,uint32_t(0));
    property(data,24,25,value);
    if(aiProperties==1) property(data,26,27,{1,0,0});
    else {
      value.assign(23,0);
      value[0] = 1; value[2] = 1; value[3] = 2;
      property(data,26,27,value);
      }
    property(data,28,29,{0});
    value.clear(); append(value,uint16_t(31));
    property(data,30,11,value);
    value.assign(20,0); value[0] = 1;
    property(data,32,33,value);
    }

  const uint32_t offset = uint32_t(data.size());
  std::memcpy(data.data()+10,&offset,sizeof(offset));
  append(data,uint32_t(0xdeadbeef));
  append(data,uint8_t(1));
  append(data,uint32_t(strings.size()));
  for(const auto& s:strings) {
    append(data,uint16_t(s.size()));
    data.insert(data.end(),s.begin(),s.end());
    }
  return data;
  }

std::vector<uint8_t> interaction(bool hasUseFunc, uint16_t useFunc, bool used) {
  const std::vector<std::string> strings = {
    "", "", "", "UseType", "bTPropertyContainer<enum gEUseType>",
    "UseFunc", "bCString", "BS_Smith", "UsedByPlayer", "bool"
    };
  std::vector<uint8_t> data(14);
  std::memcpy(data.data(),"GENOMFLE",8);
  float matrix[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 1000,0,1000,1};
  for(int i=0;i<2;++i)
    for(float f:matrix) append(data,f);
  append(data,uint16_t(0x1e)); append(data,uint32_t(hasUseFunc ? 3 : 2));
  std::vector<uint8_t> value;
  append(value,uint16_t(1)); append(value,uint32_t(64));
  property(data,3,4,value);
  if(hasUseFunc) {
    value.clear(); append(value,useFunc);
    property(data,5,6,value);
    }
  property(data,8,9,{uint8_t(used)});
  const uint32_t offset = uint32_t(data.size());
  std::memcpy(data.data()+10,&offset,sizeof(offset));
  append(data,uint32_t(0xdeadbeef)); append(data,uint8_t(1)); append(data,uint32_t(strings.size()));
  for(const auto& s:strings) {
    append(data,uint16_t(s.size()));
    data.insert(data.end(),s.begin(),s.end());
    }
  return data;
  }

std::vector<uint8_t> hero() {
  const std::vector<std::string> strings = {"", "", "", "PC_Hero", "Amount", "long"};
  std::vector<uint8_t> data(14);
  std::memcpy(data.data(),"GENOMFLE",8);
  append(data,uint16_t(3));
  float matrix[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 1000,0,1000,1};
  for(int i=0;i<2;++i)
    for(float f:matrix) append(data,f);
  std::vector<uint8_t> amount;
  append(amount,int32_t(4));
  property(data,4,5,amount);
  for(uint8_t v:{0x17,0,0,0,1,0,1}) append(data,v);
  for(int i=0;i<16;++i) append(data,uint8_t(i+1));
  const uint32_t offset = uint32_t(data.size());
  std::memcpy(data.data()+10,&offset,sizeof(offset));
  append(data,uint32_t(0xdeadbeef)); append(data,uint8_t(1)); append(data,uint32_t(strings.size()));
  for(const auto& s:strings) {
    append(data,uint16_t(s.size()));
    data.insert(data.end(),s.begin(),s.end());
    }
  return data;
  }
}

int main() {
  const auto player = g3::loadNpcEntities(hero(),false);
  if(player.size()!=1 || player[0].name!="PC_Hero" ||
     player[0].inventory!=std::vector<std::pair<std::string,int>>{{"0102030405060708090a0b0c0d0e0f10",4}}) {
    std::fprintf(stderr,"hero starting inventory was not preserved\n");
    return 1;
    }
  const auto npcs = g3::loadNpcEntities(creature(1));
  if(npcs.size()!=1 || npcs[0].kind!="orc" || npcs[0].task!="ZS_Guard" ||
     npcs[0].routines!=std::vector<std::string>{"Start","Town"} ||
     npcs[0].points[0]!=std::vector<std::string>{"01010101010101010101010101010101",
                                                "02020202020202020202020202020202"} ||
     npcs[0].guardStatus!=2 || npcs[0].npcType!=1) {
    std::fprintf(stderr,"creature lost NPC routine or guard properties\n");
    return 1;
    }
  const auto& npc = npcs[0];
  if(npc.alignment!=0 || npc.species!=5 || npc.aiMode!=0 || !npc.partyLeader ||
     !npc.partyLeader->empty() || npc.partyWaiting!=false || npc.state!="ZS_SwitchTask" ||
     npc.enclave!="01000000000000000000000000000000") {
    std::fprintf(stderr,"creature lost NPC, routine, or party properties\n");
    return 1;
    }
  const auto leader = g3::loadNpcEntities(creature(2));
  if(leader.size()!=1 || leader[0].partyLeader!="02000000000000000000000000000000") {
    std::fprintf(stderr,"party leader GUID was not preserved\n");
    return 1;
    }
  const auto absent = g3::loadNpcEntities(creature(0));
  if(absent.size()!=1 || absent[0].alignment || absent[0].partyLeader ||
     absent[0].partyWaiting || absent[0].state) {
    std::fprintf(stderr,"missing properties must remain distinct from zero or empty values\n");
    return 1;
    }
  const auto stand = g3::loadSectorObjects(interaction(true,7,true));
  const auto empty = g3::loadSectorObjects(interaction(true,0,false));
  const auto missing = g3::loadSectorObjects(interaction(false,0,false));
  if(stand.size()!=1 || stand[0].useType!=64 || stand[0].useFunc!="BS_Smith" || !stand[0].usedByPlayer ||
     empty.size()!=1 || empty[0].useFunc!=std::string() || empty[0].usedByPlayer ||
     missing.size()!=1 || missing[0].useFunc) {
    std::fprintf(stderr,"interaction properties or absent/empty distinction were lost\n");
    return 1;
    }
  return 0;
  }
