#pragma once

// Pictures of the game's own interface (gui.pak), read from the files of the player's game at run time.
// The views of g3.gui.res (g3_hud_view_*_back.tga) are packed into the sheets g3_hud_backgrounds_09..17.dds with a
// gap of one pixel; their places here were found by the sizes of the views (see docs/formats.md, "Interfejs").
// The coordinates of a page are those of g3.gui.res: 1024 x 768.
struct HudSprite {
  const char* file;
  float       x, y, w, h;   // on the sheet, pixels
  };

namespace hud {
// views
constexpr HudSprite character  {"g3_hud_backgrounds_14.dds",  1,  1,312,638};   // IDD_VIEW_CHARACTER (14,16)
constexpr HudSprite inventory  {"g3_hud_backgrounds_10.dds",  1,  1,312,638};   // IDD_VIEW_INVENTORY (634,16)
constexpr HudSprite lootPool   {"g3_hud_backgrounds_11.dds",  1,  1,312,638};   // IDD_VIEW_LOOT_POOL (14,16)
constexpr HudSprite item       {"g3_hud_backgrounds_16.dds",306,507,287,350};   // IDD_VIEW_ITEM (336,16)
// trading (IDD_PAGE_TRADE): the window of the trader (title, its things, gold), that of the hero (tabs, things,
// gold), the panel below with the two offers, the buttons and the values in gold
constexpr HudSprite tradeTrader{"g3_hud_backgrounds_16.dds",  1,507,303,493};   // at 15,18
constexpr HudSprite tradeHero  {"g3_hud_backgrounds_16.dds",668,  1,304,493};   // at 692,18
constexpr HudSprite tradeOffers{"g3_hud_backgrounds_17.dds",  1,216,980,213};   // at 15,528
constexpr HudSprite sidebar    {"g3_hud_backgrounds_16.dds",604,  1, 62,499};   // IDD_VIEW_BAR_PAGES (946,76)
constexpr HudSprite quickslots {"g3_hud_backgrounds_17.dds",  1,689,540, 56};   // IDD_VIEW_BAR_QUICKSLOTS
constexpr HudSprite statusbar  {"g3_hud_backgrounds_17.dds",290,576,201, 19};   // IDD_VIEW_BAR_HEALTH, ...
constexpr HudSprite button     {"g3_hud_backgrounds_17.dds",573,642,158, 34};
constexpr HudSprite buttonDown {"g3_hud_backgrounds_17.dds",733,642,158, 34};
// whole screens (the upper 1024 x 768 of the sheet)
constexpr HudSprite loading    {"g3_hud_backgrounds_07.dds",  0,  0,1024,768};  // IDD_MENU_LOADING
constexpr HudSprite files      {"g3_hud_backgrounds_03.dds",  0,  0,1024,768};  // IDD_MENU_FILES
// g3_hud_icons_00.dds: the pages of the side bar, the categories of the inventory, the bar of the loading
constexpr HudSprite pageExit      {"g3_hud_icons_00.dds",136,249,32,30};
constexpr HudSprite pageInventory {"g3_hud_icons_00.dds",410, 55,34,32};
constexpr HudSprite pageSkills    {"g3_hud_icons_00.dds",458, 94,37,38};
constexpr HudSprite pageSpells    {"g3_hud_icons_00.dds",409, 98,38,35};
constexpr HudSprite pageDocuments {"g3_hud_icons_00.dds",454, 49,42,38};
constexpr HudSprite pageQuests    {"g3_hud_icons_00.dds",457,  7,36,32};
constexpr HudSprite tabWeapons    {"g3_hud_icons_00.dds",137,290,30,19};
constexpr HudSprite tabArmor      {"g3_hud_icons_00.dds",361,249,31,20};
constexpr HudSprite tabMagic      {"g3_hud_icons_00.dds",184,288,25,21};
constexpr HudSprite tabAlchemy    {"g3_hud_icons_00.dds",232,250,17,20};
constexpr HudSprite tabMisc       {"g3_hud_icons_00.dds",452,250,26,19};
constexpr HudSprite progress      {"g3_hud_icons_00.dds",131,315,128,13};
// theme_g3_00.dds (the stone of the theme is tinted by the controls)
constexpr HudSprite frameGold  {"theme_g3_00.dds",1336,484,200,200};   // square golden frame
constexpr HudSprite stoneDark  {"theme_g3_00.dds",1134,484,200,200};
constexpr HudSprite frameThin  {"theme_g3_00.dds",1432,375,184, 47};   // thin frame of a tab
constexpr HudSprite arrowUp    {"theme_g3_00.dds",1939,182, 70, 70};
constexpr HudSprite arrowDown  {"theme_g3_00.dds", 447,709, 70, 70};
constexpr HudSprite scrollTrack{"theme_g3_00.dds",   1,  1, 70,1710};
constexpr HudSprite scrollThumb{"theme_g3_00.dds",1895,182, 42,100};
}
