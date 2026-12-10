#include "dialog.h"
#include "g3/rules.h"
#include "g3/bookstand.h"

#include <cstdio>
#include <limits>

int main() {
  int errors = 0;
  auto check = [&](bool ok, const char* message) {
    if(!ok) { std::fprintf(stderr,"%s\n",message); ++errors; }
    };

  {
    auto b = g3::bookReading("bs_ancientwisdom",{0,0,0});
    check(b.series==0 && b.firstLine==0 && !b.exhausted,"ancient wisdom did not start with the Flood");
    b = g3::bookReading("bs_ancientwisdom",{18,0,0});
    check(b.series==1 && b.firstLine==0,"ancient wisdom did not continue with Rhobar");
    b = g3::bookReading("bs_ancientwisdom",{18,8,6});
    check(b.series==2 && b.firstLine==6,"ancient wisdom did not continue with Zuben");
    check(g3::bookReading("bs_ancientwisdom",{18,8,8}).exhausted,"ancient wisdom exceeded its limits");
    check(g3::bookReading("bs_bookofflood",{18,0,0}).exhausted,"direct book state ignored its limit");
    check(g3::bookReading("bs_bookofrhobar",{0,2,0}).firstLine==2,"direct book state lost its counter");
    const auto lines = g3::bookLines(g3::bookReading("bs_bookofflood",{8,0,0}));
    check(lines==std::vector<std::string>{"bookofflood_08","bookofflood_09"},
          "book lines did not use the script's two-digit sequential keys");
    check(g3::bookLines(g3::bookReading("bs_ancientwisdom",{18,8,8})).empty(),
          "exhausted book produced lines");
    check(g3::bookVoiceFile("svm_player_bookofflood_08_polish.ogg","bookofflood_08","polish"),
          "exact player SVM was not matched");
    check(g3::bookVoiceFile("svm_player_bookofflood_08_01_polish.ogg","bookofflood_08","polish"),
          "numbered player SVM variant was not matched");
    check(!g3::bookVoiceFile("svm_player_bookofflood_080_polish.ogg","bookofflood_08","polish") &&
          !g3::bookVoiceFile("svm_player_bookofflood_09_polish.ogg","bookofflood_08","polish") &&
          !g3::bookVoiceFile("svm_player_bookofflood_08_english.ogg","bookofflood_08","polish"),
          "unrelated SVM was matched");
    }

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
  {
    Dialogs::State shrine;
    shrine.teachOwner = "Shrine";
    shrine.known.insert("G3A_Teach_shrine");
    g3::Info lesson;
    lesson.owner = "Shrine"; lesson.cond = 16; lesson.teachSkill = "skill-guid";
    check(!dialogs.open(lesson,shrine,{}),"shrine taught a skill absent from its list");
    shrine.teachSkills.insert("skill-guid");
    check(dialogs.open(lesson,shrine,{}),"shrine did not offer its listed skill");
    shrine.known.insert("G3A_Learned_skill-guid");
    check(!dialogs.open(lesson,shrine,{}),"shrine offered an already learned skill");
    shrine.known.erase("G3A_Learned_skill-guid");
    lesson.knows.push_back("quest-event");
    check(!dialogs.open(lesson,shrine,{}),"shrine ignored a lesson's story condition");
    shrine.known.insert("quest-event");
    check(dialogs.open(lesson,shrine,{}),"shrine rejected an unlocked lesson");
    }
  {
    Dialogs merchant;
    g3::Info end;
    end.name = "end"; end.owner = "Trader"; end.cond = 3; end.type = 3;
    end.lines.push_back({"Description","player","","","","end"});
    merchant.load({end});
    state.known.insert("G3A_Trade_trader");
    auto choices = merchant.choices("Trader",state,{});
    check(choices.size()==2 && choices[0]->cond==3 && choices[1]->cond==17,
          "enabled merchant without a generic trade info lost the trade choice");
    state.known.erase("G3A_Trade_trader");
    choices = merchant.choices("Trader",state,{});
    check(choices.size()==1 && choices[0]->cond==3,"disabled trader gained a trade choice");
    choices = merchant.choices("Trader",state,{},true);
    check(choices.size()==2 && choices[1]->cond==17,"test-mode trader lost the trade choice");
    g3::Info trade;
    trade.owner = "PC_Hero"; trade.cond = 17; trade.type = 3;
    trade.lines.push_back({"Description","player","","","","trade_label"});
    merchant.load({end,trade});
    state.known.insert("G3A_Trade_trader");
    choices = merchant.choices("Trader",state,{});
    check(choices.size()==2 && Dialogs::label(*choices[1])=="trade_label",
          "generic trade description was not selected");
    auto alone = merchant.choices("Other",state,{},true);
    check(alone.size()==1 && alone[0]->cond==17,"merchant with no dialogue lost trade");
    g3::Info ownTrade;
    ownTrade.owner = "Trader"; ownTrade.name = "own trade"; ownTrade.cond = 17; ownTrade.type = 3;
    ownTrade.lines.push_back({"Description","player","","","","own_trade"});
    merchant.load({end,trade,ownTrade});
    choices = merchant.choices("Trader",state,{});
    check(choices.size()==2 && Dialogs::label(*choices[1])=="own_trade",
          "merchant's own trade choice was duplicated or replaced");
    state.known.erase("G3A_Trade_trader");
  }
  {
    // the lessons every teacher shares: infos of the hero (PC_Hero), under a menu, with Back
    Dialogs teach;
    g3::Info menu, pick, str, back;
    menu.owner = "PC_Hero"; menu.name = "teach_menu"; menu.cond = 3; menu.type = 3;
    menu.lines.push_back({"Description","player","","","","teach_menu"});
    pick.owner = "PC_Hero"; pick.name = "teach_lockpick"; pick.cond = 16; pick.type = 3; pick.parent = "teach_menu";
    pick.teachSkill = "lockpick-guid"; pick.lines.push_back({"Description","player","","","","lockpick"});
    str.owner = "PC_Hero"; str.name = "teach_str"; str.cond = 16; str.type = 3; str.parent = "teach_menu";
    str.teachAttrib = "STR"; str.teachAttribValue = 1; str.lines.push_back({"Description","player","","","","str"});
    back.owner = "PC_Hero"; back.name = "teach_back"; back.cond = 52; back.type = 3; back.parent = "teach_menu";
    back.lines.push_back({"Description","player","","","","back"});
    teach.load({menu,pick,str,back});
    Dialogs::State st;
    st.teachOwner = "Thief";
    auto c = teach.choices("Thief",st,{});
    check(c.empty(),"a person who does not teach offered lessons");
    st.known.insert("G3A_Teach_thief");
    st.teachSkills.insert("lockpick-guid");
    c = teach.choices("Thief",st,{});
    check(c.size()==1 && c[0]->name=="teach_menu","the teacher did not offer the menu of lessons");
    Dialogs::told(*c[0],st);
    c = teach.choices("Thief",st,{});
    check(c.size()==2 && c[0]->name=="teach_lockpick" && c[1]->name=="teach_back","the menu did not open its lessons");
    Dialogs::told(*c[1],st);
    c = teach.choices("Thief",st,{});
    check(c.size()==1 && c[0]->name=="teach_menu","Back did not return to the menu");
    st.teachAttribs.insert("str");
    Dialogs::told(*c[0],st);
    Dialogs::told(*teach.byName("teach_str"),st);
    c = teach.choices("Thief",st,{});
    check(c.size()==3,"an attribute lesson could not be taken again");
    teach.resetTeachMenu(st);
    c = teach.choices("Thief",st,{});
    check(c.size()==1 && c[0]->name=="teach_menu","a new talk did not start at the top");
    st.teachOwner = "Other";
    check(teach.choices("Thief",st,{}).empty(),"lessons offered for another teacher");
  }
  {
    // the hero's "come with me" (Join 14) and "wait here" (Dismiss 15): with whoever has PartyEnabled
    Dialogs party;
    g3::Info join, dismiss;
    join.owner = "PC_Hero"; join.name = "join"; join.cond = 14; join.type = 3; join.permanent = true;
    join.lines.push_back({"Description","player","","","","come"});
    dismiss.owner = "PC_Hero"; dismiss.name = "dismiss"; dismiss.cond = 15; dismiss.type = 3; dismiss.permanent = true;
    dismiss.lines.push_back({"Description","player","","","","wait"});
    party.load({join,dismiss});
    Dialogs::State st;
    st.teachOwner = "Kliff";
    check(party.choices("Kliff",st,{}).empty(),"Join offered without PartyEnabled");
    st.known.insert("G3A_PartyOn_kliff");
    auto c = party.choices("Kliff",st,{});
    check(c.size()==1 && c[0]->name=="join","Join not offered with PartyEnabled");
    st.known.insert("G3A_Party_kliff");
    c = party.choices("Kliff",st,{});
    check(c.size()==1 && c[0]->name=="dismiss","Dismiss not offered to a companion");
  }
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
