#include "dialog.h"
#include "g3/rules.h"

#include <cstdio>
#include <limits>

int main() {
  int errors = 0;
  auto check = [&](bool ok, const char* message) {
    if(!ok) { std::fprintf(stderr,"%s\n",message); ++errors; }
    };

  Dialogs dialogs;
  dialogs.loadQuest("[Quest]\nName=TestQuest\nType=2\nExperiencePoints=2000\n"
                    "DeliveryEntities=first;second\nDeliveryAmounts=1;1\n"
                    "RunningTimeYears=0\nRunningTimeDays=1\nRunningTimeHours=2\n");
  const auto* quest = dialogs.quest("testquest");
  check(quest && quest->xp==2000 && quest->delivery.size()==2, "quest fields not loaded");
  if(quest) {
    check(!Dialogs::allSingleDeliveries(*quest,[](const std::string& n) { return n=="first"; }),
          "missing target completed quest");
    check(Dialogs::allSingleDeliveries(*quest,[](const std::string&) { return true; }),
          "all targets did not complete quest");
    auto multiple = *quest;
    multiple.amounts[0] = 2;
    check(!Dialogs::allSingleDeliveries(multiple,[](const std::string&) { return true; }),
          "untracked multiple target count completed quest");
    multiple.delivery.clear();
    check(!Dialogs::allSingleDeliveries(multiple,[](const std::string&) { return true; }),
          "empty targets completed quest");
    }

  Dialogs::State state;
  g3::Info info;
  info.name = "start";
  info.quest = "TestQuest";
  info.cond = 6;
  check(Dialogs::told(info,state)==Dialogs::Running, "activator did not start quest");
  state.began["TestQuest"] = {1,23.5f};
  info.name = "overtime";
  info.cond = 4;
  state.day = 3; state.hour = 1.99f;
  check(!dialogs.open(info,state,{}), "overtime opened at the time limit");
  state.hour = 2;
  check(dialogs.open(info,state,{}), "overtime did not open after the time limit");
  Dialogs::State restored = state;
  check(dialogs.open(info,restored,{}), "restored quest timing changed");
  dialogs.loadQuest("[Quest]\nName=NoLimit\nType=1\n");
  restored.quests["NoLimit"] = Dialogs::Running;
  restored.began["NoLimit"] = {1,0};
  check(!dialogs.overtime("NoLimit",restored), "unlimited quest became overtime");
  info.name = "delivery";
  info.cond = 8;
  check(Dialogs::told(info,state)==Dialogs::Success, "delivery did not complete quest");
  check(Dialogs::told(info,state)==-1, "delivery completed quest twice");
  state.quests["TestQuest"] = Dialogs::Success;
  info.name = "overtime";
  info.cond = 4;
  check(!dialogs.open(info,state,{}), "overtime opened for completed quest");

  int level = 1, xp = 0, lp = 0;
  check(g3::rules::awardXp(level,xp,lp,1499,false)==0 && level==1 && lp==0, "early level up");
  check(g3::rules::awardXp(level,xp,lp,1,false)==1 && level==2 && lp==10, "level reward incorrect");
  check(g3::rules::awardXp(level,xp,lp,3500,true)==2 && level==4 && lp==32, "perk or multiple level rewards incorrect");
  check(g3::rules::awardXp(level,xp,lp,-5,true)==0 && xp==5000, "negative XP changed progress");
  xp = std::numeric_limits<int>::max()-1;
  level = 100000;
  check(g3::rules::awardXp(level,xp,lp,100,false)==0 && xp==std::numeric_limits<int>::max(), "XP overflow");

  if(errors==0) std::puts("quest checks passed");
  return errors ? 1 : 0;
  }
