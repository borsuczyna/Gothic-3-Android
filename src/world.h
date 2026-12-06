#pragma once

#include <Tempest/Device>
#include <Tempest/Encoder>
#include <Tempest/IndexBuffer>
#include <Tempest/RenderPipeline>
#include <Tempest/Texture2d>
#include <Tempest/UniformBuffer>
#include <Tempest/ZBuffer>
#include <Tempest/VertexBuffer>

#include <array>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <map>
#include <set>

#include "g3/actor.h"
#include "g3/animation.h"
#include "g3/assets.h"
#include "dialog.h"
#include "g3/items.h"
#include "g3/mesh.h"
#include "g3/pak.h"
#include "mat.h"

// Per frame data of shader/mesh.frag (binding 2)
struct SceneUbo {
  float shadowVP[16];
  float camera[4];
  float sun[4];
  float params[4];   // time, shadows on, texel size of the shadow map, far plane
  float sunColor[4];
  float ambient[4];
  float horizon[4];  // w: 1 by day, 0 at night
  float zenith[4];
  float lightPos[8][4];  // the nearest fires and lights: xyz position, w radius (cm)
  float lightCol[8][4];  // rgb colour (strength included), w: a seed for the flicker
  float lightInfo[4];    // x: how many
  };

// GPU side of the loaded part of the world: unique meshes, their textures and the placed instances.
// How far a blow carries the one it struck. The number in the name of a motion (Fix 214) is far more than the body
// goes in the game: an orc reeling 2 m, a man 1 m looked as thrown. In the game the body gives way some 30 cm under a
// blow; falling down a little more.
inline float reelCarry(float move) { return std::min(30.f,move*0.3f); }
// the others reeling from a blow: they jump back a little, as on the PC (an orc 80 cm of the 200 of its motion, a
// man 40 of 100); 30 cm left the orc standing at the hero, the next blow struck it at the very start of the swing
inline float npcReelCarry(float move) { return std::min(80.f,move*0.4f); }
inline float fallCarry(float move) { return std::min(60.f,move*0.4f); }

class World {
  public:
    World(Tempest::Device& device, const g3::Vfs& vfs);

    // Finds the cells of the world and the objects of the locations; loads the low detail world for the horizon.
    void init();
    // Streams the cells around the camera: loads at most one missing cell per call, frees far ones.
    // Returns true when something was loaded.
    bool update(const Float3& camPos);
    // Loads all cells around a point at once (start, screenshots).
    void loadAll(const Float3& camPos);
    // cells around the point still to be loaded (the loading screen counts them down)
    size_t pendingCells(const Float3& camPos) const;

    void draw(Tempest::Encoder<Tempest::CommandBuffer>& enc, const Tempest::RenderPipeline& pso,
              const Tempest::RenderPipeline& water, const Mat4& viewProj, const Float3& camPos, float drawDistance,
              const Tempest::UniformBuffer<SceneUbo>& scene, const Tempest::ZBuffer& shadowMap,
              const Tempest::ZBuffer* sceneDepth);   // nullptr: the solid world; else the water, over that depth
    // Depth of everything (but water, grass and the horizon) near 'center' as seen from the sun
    void drawShadow(Tempest::Encoder<Tempest::CommandBuffer>& enc, const Tempest::RenderPipeline& pso,
                    const Mat4& lightViewProj, const Float3& center, float radius,
                    const Tempest::UniformBuffer<SceneUbo>& scene);
    // Centre of the objects of a location whose sector name contains 'name' (e.g. "ardea")
    bool locationCenter(const std::string& name, Float3& out) const;

    struct Stats {
      size_t sectors = 0, objects = 0, meshes = 0, textures = 0, cells = 0;
      size_t missingMeshes = 0, badMeshes = 0;
      size_t missingTextures = 0, badTextures = 0;    // no .ximg / one not read (shown white)
      size_t lostMeshes = 0;                          // meshes of a cell no entity was found for
      size_t drawn = 0;
      };
    const Stats& stats() const { return st; }
    // the loading of the world in the log: textures, meshes, what the cells hold that is not drawn
    void logLoadReport();

    std::function<void(const std::string&)> onLog;  // progress messages (the log file of the application)

    // Collision with the static world (terrain, buildings, rocks; not plants, water and trees) around a point.
    // Rebuilt when the point moves away or cells nearby are loaded; call once per frame before the queries.
    void prepareCollision(const Float3& p);
    // the beginning of the game: where the entity of the hero (PC_Hero) stands in the files of the world
    bool  heroStartFound = false;
    Float3 heroStart;
    float heroStartYaw = 0;
    // the work of the first frames of a game, behind the loading screen: one piece a call, how many are left
    size_t warmUp(const Float3& at);
    // First hit of the segment o + d*t, t in [0,maxT] (d normalized); false: nothing hit
    bool raycast(const Float3& o, const Float3& d, float maxT, float& t, Float3* normal = nullptr,
                 uint8_t* surface = nullptr) const;
    // what the ground is made of (by the name of its texture): for the sound of the steps
    enum Surface : uint8_t { Earth = 0, Grass, Sand, Wood, Stone };
    Surface groundSurface(const Float3& feet) const;
    // Items lying in the world (from the item templates, matched by their model)
    struct Focus {
      bool        valid = false;
      int64_t     cell  = 0;
      size_t      item  = 0;
      std::string title;          // its name in the language of the game
      Float3      pos;
      bool        talk = false;   // a person (talking), not an item: pos is over its head
      size_t      npc  = 0;
      bool        corpse = false; // a fallen enemy to search (npc)
      bool        chest  = false; // a chest (cell, item = its index in the chests of the cell)
      bool        bookstand = false; // a bookstand (cell, item = its index in the bookstands of the cell)
      bool        shrine = false;    // a statue of a god (gEUseType_Shrine = 107): talked to, owner = its entity
      std::string owner;
      };
    Focus focusItem(const Float3& feet, const Float3& dir) const;
    // the life bars over the heads of those fighting near the hero (or hurt): the top of the head, the part of
    // life left, a friend of the hero
    struct LifeBar { Float3 head; float frac = 1; bool ally = false; };
    std::vector<LifeBar> lifeBars(const Float3& hero) const;
    float                bodyReach(const std::string& kind) const;   // how far past its middle a body reaches (cm)
    // the focus of a blow (as the game turns the hero to the enemy he attacks): the nearest one fighting within
    // 4 m and 75 degrees of where he looks
    bool                 blowFocus(const Float3& hero, float yaw, Float3& at);
    bool                 blowTargetAt(Float3& at) const;    // the one his blow going on is meant for
    int                  blowTarget = -1;
    int                  focusNpc = -1;      // the enemy the hero keeps his blows on (until it falls or is far)
    int                  lastHit = -1;                       // the one his last blow struck
    // takes it out of the world; false when it is no more there
    bool  takeItem(const Focus& f, g3::ItemTemplate& out);
    // chests (Script_Game.dll 0x1006d000, the use of a gCLock_PS): open when it has no lock or is unlocked, or the
    // hero has its key (KeyAmount of it, at least 1); otherwise Difficulty above 3 cannot be picked, a lockpick
    // (It_Key_Lockpick) and the skill Perk_LockPick_1 are needed, for Difficulty 2 and 3 also Perk_LockPick_2 / _3.
    // count: how many of a template (by name) the hero carries. Opened: true and its things in out; not: the
    // message of the game in msg
    bool  openChest(const Focus& f, const std::function<int(const std::string&)>& count,
                    std::vector<std::pair<std::string,int>>& out, std::string& msg, uint64_t& id);
    void  takeChestLoot(uint64_t id, std::vector<std::pair<std::string,int>> left);   // what stays in it
    // the lid of the chest opened last: Hero_Kneel_None_None_P0_OpenChest_Begin/Loop/End _I_ (the motions of the
    // item in the use of a chest), Begin then Loop while its window is open, End when it is closed
    void  updateChest(float dt, uint8_t frame, bool open);
    // he is on his knees and the lid is up (or there are no such motions): the window of its things may show
    bool  chestOpened() const;
    // saved games: chests opened (their id) and what is left in them
    const std::unordered_map<uint64_t,std::vector<std::pair<std::string,int>>>& chestStates() const { return chestLoot; }
    void  setChestStates(std::unordered_map<uint64_t,std::vector<std::pair<std::string,int>>> c) { chestLoot = std::move(c); }
    std::string itemTitle(const g3::ItemTemplate& t) const;
    std::string gameText(const std::string& key) const;   // stringtable.ini in the language of the game; empty when missing
    const std::string& gameLanguage() const { return language; }
    // the dialogues of the game (compiledinfos_g3_world_01.bin) and the entity name of a person (Hamlar)
    const Dialogs& dialogs() const { return talks; }
    std::string    npcEntity(size_t i) const;
    std::string    npcRoutines(size_t i) const;      // its RoutineNames, the current one marked
    // teaching: what a person teaches (gCNPC_PS TeachAttribs / TeachSkills of its entity, else of its template) and
    // whether it teaches from the start (TeachEnabled); the perk or spell a GUID names (LearnPoints, ReqSkill1,
    // ReqAttrib*), looked for once in the templates
    bool           npcTradesFromStart(size_t i) const { return i<npcs.size() && npcs[i].e.trade; }
    bool           teacher(size_t i, bool& enabled, std::vector<std::string>& attribs, std::vector<std::string>& skills) const;
    const g3::SkillTemplate* skillByGuid(const std::string& guid) const;
    const g3::SkillTemplate* skillByName(const std::string& name) const;
    // where an entity of that name stands (FP_Reddock: the destination of a guide), looked for in the files of a town
    bool           entityPos(const std::string& name, const std::string& town, Float3& out) const;
    // the name of a template (its .tple file without the folder part) by its GUID: first among the files whose name
    // has the hint in it, then among all; empty when not found
    std::string    templateNameByGuid(const std::string& guid, const std::string& hint) const;
    // the damage type (gEDamageType) of the weapon of the hero: -1 none (the fists)
    void           setHeroWeaponDamageType(int t) { heroWeaponDamageType = t; }
    int            heroWeaponDamageType = -1;
    mutable std::unordered_map<std::string,std::string> tmplNameGuid;
    mutable int    tmplNameScan = 0;
    mutable std::unordered_map<std::string,std::pair<bool,Float3>> entityPosCache;
    mutable std::vector<g3::SkillTemplate>                         skillTemplates;
    mutable std::unordered_map<std::string,size_t>                 skillGuid;     // GUID -> skillTemplates
    mutable int                                                    skillsLoaded = 0;   // 1: perks and spells, 2: all templates
    void                                                           loadSkills(bool all) const;
    bool           entityPosFind(const std::string& name, const std::string& town, Float3& out) const;
    std::string    npcTitle(size_t i) const;
    Float3         npcPos(size_t i) const;
    Float3         npcHome(size_t i) const { return i<npcs.size() ? npcs[i].home : Float3{}; }   // where it stood in the file
    void           npcFace(size_t i, const Float3& at);   // the person turns to it (smoothly)
    // the hands of the person move as in a talk for a while (a line of its voice without a talk)
    void           npcGesture(size_t i, float seconds) { if(i<npcs.size() && npcs[i].ch) npcs[i].ch->talkLeft = seconds; }
    // the person moves its mouth: (time, pose of the mouth) from the .xlip of the line; empty keys: silent
    void           npcSpeak(size_t i, std::vector<std::pair<float,int>> keys);
    void           heroSpeak(std::vector<std::pair<float,int>> keys);
    // the city a point is in (ardea, geldern, braga...): the nearest middle of its people, up to 60 m; else empty
    std::string    cityAt(const Float3& p) const;
    // the land a point is in (myrtana, varant, nordmar): the sector of the nearest person or creature, up to 400 m
    std::string    regionAt(const Float3& p) const;
    // the story (Ardea): all orcs of the beginning dead; the persons by entity; following, leading, staying
    bool           ardeaFreed();
    // the story knows Ardea is free (G3A_ArdeaFreed of a loaded game): the raiders are not counted again - after
    // loading they are not all down (or not there), freed stayed false and the people of Ardea fighters at the side
    // of the hero for good: none to strike, none reacting to his weapon
    void           setArdeaFreedKnown() { freedKnown = true; }
    bool           raidGoesOn() { return !ardeaFreed() && !raiders.empty(); }
    // the freeing of a town held by the orcs (Geldern, Montera...): the hero strikes one of its orcs and the town
    // rises: all its orcs fight, its slaves and rebels with him, the friends hunt the orcs over the town until the
    // last falls. The town of the battle going on near p ("" none); a town just freed (once)
    std::string    battleAt(const Float3& p) const;
    std::string    takeTownFreed() { auto s = townFreed; townFreed.clear(); return s; }
    std::vector<std::pair<std::string,int>> battleStates() const;   // town, 1 going on / 2 won (for the saves)
    void           setBattleState(const std::string& town, int state);
    void           resetBattles();                                   // all towns at peace again (new game, loading)
    int            nearestFriend(const Float3& p) const;      // an ally with a voice near p (-1: none)
    std::string    npcVoice(size_t i) const { return i<npcs.size() ? npcs[i].voice : std::string(); }
    int            npcByEntity(const std::string& name) const;
    // the console (test mode): names to suggest, and a person killed (it falls where it is built, else lies dead)
    std::vector<std::string> itemNames() const;
    std::vector<std::string> cityNames() const;
    void           killNpc(size_t i);
    // the person fights the hero (Attack of the scripts of the dialogues, _AI_Attack)
    // ZS_ReactToWeapon of Script_Game.dll: the people within 10 m of the hero with his weapon drawn warn him, warn
    // again after 4 s, attack after 4 s more (called by the viewer in the game, not in talks)
    void           reactToWeapon(float dt, const Float3& hero);
    int            npcAttackReason(size_t i) const { return i<npcs.size() ? npcs[i].attackReason : 0; }
    void           npcAttackHero(size_t i) { if(i<npcs.size() && !npcs[i].down()) { npcs[i].hostile = true; npcs[i].provoked = true; npcs[i].foe = -1; npcs[i].ally = false; npcs[i].follow = 0; } }
    bool           cityCentre(const std::string& city, Float3& out) const;
    // a guard (gCNPC_PS GuardPoint, GuardStatus of the entity): where the entity it guards stands (known once the
    // places of its town were looked up); its status from the world file
    bool           npcGuardPoint(size_t i, Float3& out) const { if(i>=npcs.size() || !npcs[i].hasGuardPt) return false; out = npcs[i].guardPos; return true; }
    bool           npcHasGuardPoint(size_t i) const { return i<npcs.size() && !npcs[i].e.guardPoint.empty(); }
    int            npcGuardStatus(size_t i) const { return i<npcs.size() ? npcs[i].e.guardStatus : 3; }
    bool           npcPerson(size_t i) const { return i<npcs.size() && npcs[i].e.kind.empty(); }
    bool           npcHostile(size_t i) const { return i<npcs.size() && npcs[i].hostile; }
    bool           npcProvoked(size_t i) const { return i<npcs.size() && npcs[i].provoked; }
    int            npcType(size_t i) const { return i<npcs.size() ? npcs[i].e.npcType : 0; }
    int            npcAlignment(size_t i) const { return i<npcs.size() ? npcs[i].alignment : -1; }
    int            npcSpecies(size_t i) const { return i<npcs.size() ? npcs[i].species : -1; }
    // the crimes of the hero (gEPlayerCrime: 1 Livestock, 2 Attack, 3 Theft, 4 Murder) on whom, since the last call
    struct Crime { size_t npc; int type; };
    std::vector<Crime> takeCrimes() { auto c = std::move(crimes); crimes.clear(); return c; }
    void           addCrime(size_t npc, int type) { crimes.push_back({npc,type}); }
    void           setFollow(size_t i, int mode, const Float3& to = Float3{});
    // a guide (mode 3) walks this way to its place, not one planned by us (the points measured in the game where
    // the navigation of the game leads; it begins at the first point nearer the place than the guide itself)
    // endsThere: the last point is the place itself (instead of the place it was given)
    void           setGuideWay(size_t i, const std::vector<Float3>& way, bool endsThere = false);
    int            followMode(size_t i) const { return i<npcs.size() ? npcs[i].follow : 0; }
    // a state of the routines (ZS_Smith, ZS_Sleep, ZS_HangAround ...) set by a script: to its own point of that
    // state when it has one, else at its place; false: not a state of the routines
    bool           setTask(size_t i, const std::string& zs, const std::string& from);
    // SetRoutine of the infos: the person takes its routine of that name (RoutineNames) and goes to its points
    // (in another town too: Reddock, Gotha); false: no routine of that name (why says so)
    bool           setRoutine(size_t i, const std::string& name, std::string& why, bool now = false);
    // the routines changed by the story (for the saved game) and back to the first ones (loading)
    std::vector<std::pair<size_t,std::string>> routineChanges() const {
      std::vector<std::pair<size_t,std::string>> out;
      for(size_t i=0; i<npcs.size(); ++i)
        if(npcs[i].routine>0 && size_t(npcs[i].routine)<npcs[i].e.routines.size()) out.push_back({i,npcs[i].e.routines[size_t(npcs[i].routine)]});
      return out;
      }
    void           resetRoutines() {
      std::string why;
      for(size_t i=0; i<npcs.size(); ++i)
        if(npcs[i].routine>0 && !npcs[i].e.routines.empty()) setRoutine(i,npcs[i].e.routines[0],why,true);
      }
    std::string    npcTask(size_t i) const { return i<npcs.size() ? npcs[i].task + (npcs[i].taskSub.empty() ? "" : "_" + npcs[i].taskSub) : std::string(); }
    bool           guideArrived(size_t i) const { return i<npcs.size() && npcs[i].arrived; }
    void           stayHere(size_t i);       // SetRoutine: its places become where it stands now
    void           stayAt(size_t i, const Float3& p);
    std::vector<std::pair<size_t,int>> storyNpcs() const;   // following (1) or staying (-1): for saving
    bool           npcAlive(size_t i) const { return i<npcs.size() && !npcs[i].off && !npcs[i].down(); }
    // beaten or killed (an enemy: dead; a friend: down for a while)
    bool           npcDefeated(size_t i) const { return i<npcs.size() && (npcs[i].down() || (npcs[i].hpMax>0 && npcs[i].hp<=0)); }
    // the middle of a town by its name in any spelling (KapDun, Kap_Dun); key: how we name it (kap_dun)
    bool           townCentre(const std::string& name, Float3& p, std::string* key = nullptr) const {
      auto norm = [](const std::string& s) { std::string o; for(char c:s) if(c!='_') o += char(std::tolower(static_cast<unsigned char>(c))); return o; };
      const std::string n = norm(name);
      for(auto& [k,v]:cityCentres) if(norm(k)==n && v.second>0) { p = v.first*(1.f/float(v.second)); if(key) *key = k; return true; }   // (a sum of the positions and their count)
      return false;
      }
    bool           isTown(const std::string& c) const { return cityCentres.count(g3::lowerName(c))>0; }
    // fighting: the enemies run at the hero and strike; his blows hurt them (World::updateNpcs)
    bool           combatEnabled = false;
    bool           freedKnown = false;
    // the fight (the blows of the hero, the fighting of the people and creatures) off: the old one is out, a new
    // sword fight is being made. True gives the old one back
    bool           combatOn = false;
    bool           orcsHostile = true;      // the raiders of Ardea attack (the beginning of the story)
    float          hourNow = 9.f;           // the hour of the day (the plans of the people)
    int            talkNpc = -1;            // the person the hero talks to (stays where it is)   // set by the viewer: in the game, not in talks or menus
    float          heroBlow = 20.f;         // the damage of a blow of the hero
    float          takeHeroDamage() { float d = heroDamage; heroDamage = 0; return d; }
    // the hero thrown back by a blow (the game: the stumble carries 1 m, GetCombatMoveLength; beaten down he flies
    // back as he falls): the step of this frame, along the ground; the viewer moves him (walls stop it)
    bool           heroKnockStep(float dt, Float3& step) {
      if(heroKnockT<=0) return false;
      const float f = std::min(dt,heroKnockT);
      heroKnockT -= dt;
      step = {heroKnockV.x*f,0,heroKnockV.z*f};
      return true;
      }
    // armour: the body of an armour template (G3_Hero_Body_Paladin.fxa) with its texture variant; empty: his own
    bool           setHeroBody(const std::string& body, int materialSwitch);
    int            takeKillXp() { int x = killXp; killXp = 0; return x; }
    // the fallen (indices of npcs, the same order on every load): kept in saves
    std::vector<size_t> deadNpcs() const { std::vector<size_t> v; for(size_t i=0; i<npcs.size(); ++i) if(npcs[i].down()) v.push_back(i); return v; }
    void           setNpcDead(size_t i) { if(i<npcs.size()) { npcs[i].fight = 6; npcs[i].hp = 0; npcs[i].hpMax = 1; } }
    bool           npcLooted(size_t i) const { return i<npcs.size() && npcs[i].looted; }
    void           setNpcLooted(size_t i) { if(i<npcs.size()) { npcs[i].looted = true; npcs[i].weapon = nullptr; } }
    // where a body lies and what is still on it (once searched): kept in saves, so a body is where it fell and
    // carries the same after loading
    bool           npcLootMade(size_t i) const { return i<npcs.size() && npcs[i].lootMade && !npcs[i].looted; }
    const std::vector<std::pair<std::string,int>>& npcLoot(size_t i) const { return npcs[i].loot; }
    void           setNpcLoot(size_t i, std::vector<std::pair<std::string,int>> l) {
      if(i<npcs.size()) { npcs[i].lootMade = true; npcs[i].loot = std::move(l); }
      }
    void           setNpcBodyAt(size_t i, const Float3& p, float yaw) {
      if(i<npcs.size()) { npcs[i].pos = p; npcs[i].yaw = npcs[i].yawTarget = yaw; placeNpc(npcs[i]); }
      }
    float          npcYaw(size_t i) const { return i<npcs.size() ? npcs[i].yaw : 0.f; }
    void           reviveAll() {
      freed = false;
      for(auto& n:npcs) {
        if(n.militia) n.ally = true;
        n.fight = 0; n.hp = n.hpMax = 0; n.looted = false; n.armed = false; n.lootMade = false; n.loot.clear();
        if(n.follow!=0 || n.stayed) { n.follow = 0; n.arrived = false; n.stayed = false; n.pos = n.home = n.start; n.phase = -1; n.walk = 0; placeNpc(n); }
        }
      }
    // a blow taken staggers him only now and then and not in the middle of his own blow (several enemies would
    // keep him staggering: he could never strike back)
    // hit (OnHit of the scripts): every blow not parried makes him reel - a quick stumble for a weak one, else a
    // stumble - and carries him back as far as the motion says (the hero with a one-handed weapon: 1 m in 0.4 s)
    void           heroStagger() {
      if(!heroAnim || heroAnim->react>=2) return;
      auto& a = *heroAnim;
      // from behind (the blow goes the way he faces): the reeling forward of the game (_Hit_N_Back, 90 cm)
      const bool back = heroHitDir.x*heroModel.m[8]+heroHitDir.z*heroModel.m[10]>0.3f;
      const int sb = back ? (a.stumbleBack[a.rng&1]>=0 ? a.stumbleBack[a.rng&1] : a.stumbleBack[0]) : -1;
      const int s = sb>=0 ? sb : (a.stumble[a.rng&1]>=0 ? a.stumble[a.rng&1] : a.stumble[0]);
      // strength 4 and more (OnHit, close combat): knocked down to sitting (ZS_SitKnockDown), then up again
      if(heroHitStrength>=4 && a.sitDown>=0 && a.react!=7 && a.react!=8) {
        a.react = 7; a.attack = 0; a.parrying = false; a.reactMotion = a.sitDown;
        const auto& mo = *a.motions[size_t(a.sitDown)];
        if(mo.move>0 && mo.duration>0.05f) {
          heroKnockV = {heroHitDir.x*reelCarry(mo.move)/mo.duration,0,heroHitDir.z*reelCarry(mo.move)/mo.duration};
          heroKnockT = mo.duration;
          }
        if(onLog && debugFight) onLog("hero knocked to sitting (strength " + std::to_string(heroHitStrength) + ")");
        return;
        }
      if(a.react==7 || a.react==8) return;
      const int m = heroHitStrength<2 && a.quick>=0 && !back ? a.quick : s;
      if(m<0) return;
      a.reactAgain = a.react==1;
      a.react = 1; a.reactMotion = m;
      a.attack = 0; a.parrying = false;
      const auto& mo = *a.motions[size_t(m)];
      if(mo.move>0 && mo.duration>0.05f) {
        heroKnockV = {heroHitDir.x*reelCarry(mo.move)/mo.duration,0,heroHitDir.z*reelCarry(mo.move)/mo.duration};
        heroKnockT = mo.duration;
        }
      if(onLog && debugFight)
        onLog("hero reels (strength " + std::to_string(heroHitStrength) + ", " + std::to_string(int(mo.move)) + " cm in " +
              std::to_string(int(mo.duration*100.f)) + "/100 s)");
      }
    // the enemy to show the life of (top of the screen): the nearest one fighting the hero
    // (the one he last struck or aims at comes first: as the focus of the game)
    // the enemy of the bar at the top: its name, life and where its head is (the game writes the name there, in red)
    bool           enemyBar(const Float3& hero, std::string& title, float& life, Float3& head) const {
      auto headOf = [](const Npc& n) {
        const float h = n.e.kind.empty() ? 195.f : n.e.kind=="orc" ? 225.f : 130.f;
        return Float3{n.pos.x,n.pos.y+h*n.scale,n.pos.z};
        };
      for(int k:{focusNpc,blowTarget,lastHit})
        if(k>=0 && size_t(k)<npcs.size()) {
          const auto& n = npcs[size_t(k)];
          const float dx = n.pos.x-hero.x, dz = n.pos.z-hero.z;
          if(n.ch && !n.down() && n.hpMax>0 && dx*dx+dz*dz<900.f*900.f) {
            title = n.title; life = std::clamp(n.hp/n.hpMax,0.f,1.f); head = headOf(n); return true;
            }
          }
      float best = 900.f*900.f; bool any = false;
      for(auto& n:npcs) {
        if(!n.ch || !n.hostile || n.fight<1 || (n.fight>4 && n.fight!=7) || n.hpMax<=0) continue;
        const float dx = n.pos.x-hero.x, dz = n.pos.z-hero.z, d = dx*dx+dz*dz;
        if(d<best) { best = d; title = n.title; life = std::clamp(n.hp/n.hpMax,0.f,1.f); head = headOf(n); any = true; }
        }
      return any;
      }
    bool           fightingNow() const { for(auto& n:npcs) if(n.fighting() && n.fight!=7) return true; return false; }
    void           heroKnockDown(bool killed = false);
    void           heroGetUp() { if(heroAnim && heroAnim->react==3) heroAnim->react = 4; }
    void           heroDie() { heroKnockDown(true); }
    void           heroRevive() { if(heroAnim) heroAnim->react = 0; }
    bool           heroLying() const { return heroAnim && heroAnim->react>=2; }
    // shouts of the fight (SVM of the game): the voice of the one shouting, what, where
    struct Shout { std::string voice, key; Float3 pos; };
    std::vector<Shout> takeShouts() { return std::move(shouts); }
    // sounds of the fight (Sound pak, foley): the beginning of the file names (one of them at random), where
    struct Sfx { std::string prefix; Float3 pos; };
    std::vector<Sfx> takeSfx() { return std::move(sfx); }
    bool           lastHitByBeast = false;   // the last blow taken came from a beast (they kill; orcs knock down)
    void           heroDown() {
      bool said = false;
      // only those fighting him leave him (and wait a while); the others go on with their fights
      for(auto& n:npcs) if(n.fighting() && n.fight!=7 && n.foe==-1) {
        n.fight = 7; n.cool = 9.f; n.foe = -2;
        if(!said && !n.voice.empty()) { shouts.push_back({n.voice,"battlewon",n.pos}); said = true; }
        }
      }
    // sectors switched on and off by the story (SetSectorStatus): their people come and go
    void           setSector(const std::string& name, bool on);
    void           resetSectors();
    const std::map<std::string,bool>& sectorChanges() const { return sectorChanged; }
    std::string itemDescription(const g3::ItemTemplate& t) const;
    void  setLanguage(const std::string& lang) { language = lang; }
    // saved games: the items taken out of the world; setting them reloads the cells around the point
    const std::unordered_set<uint64_t>& takenItems() const { return taken; }
    void  setTakenItems(const std::unordered_set<uint64_t>& t);   // the cells load again (update / loading screen)
    const g3::ItemTemplate* itemByName(const std::string& name) const;
    // the things on a fallen enemy (its treasure sets: plunder, weapon; of the trophies of beasts only the meat
    // until the skills of hunting are there); once
    std::vector<std::pair<std::string,int>> lootNpc(size_t i);
    // the goods of a trader: its treasure sets TS_Trader_* and TS_Refresh_* (all their stacks), made once; what the
    // hero bought is gone from them, what he sold is added
    std::vector<std::pair<std::string,int>>& tradeGoods(size_t i);
    void           takeLoot(size_t i);   // all taken: the body is empty
    // the template whose name contains all the words (lower case), with a model; the most damage first
    const g3::ItemTemplate* findItem(std::initializer_list<const char*> words, bool weapon) const;
    // the corners of the world shown by the map of the world (It_Map_World, gCMap_PS): x,z top left, x,z bottom right
    bool worldMap(float area[4]) const;
    // draws the model of an item filling a square target (its picture in the inventory), turned by yaw
    void  drawThumbnail(Tempest::Encoder<Tempest::CommandBuffer>& enc, const Tempest::RenderPipeline& pso,
                        const std::string& meshName, float aspect);

    // The people of the world (NPC entities of the locations): their models are built near the hero, they stand
    // and breathe (now and then an idle motion); hero: where he is (what is near), the frame in flight to skin into
    void updateNpcs(const Float3& hero, float dt, uint8_t frame);
    bool npcBlocks(const Float3& p, float radius) const;   // a person stands there
    size_t npcCount() const { return npcs.size(); }

    // the lights of fires near the point into the scene constants (the nearest 8), strength by day/night
    void nearLights(const Float3& p, float night, SceneUbo& ubo) const;
    // with a flame of a fire or torch (minFlame 85: only campfires and fireplaces)
    bool nearestFire(const Float3& p, Float3& at, float& dist, float minFlame = 30.f, bool noTorch = false) const;
    // the flames of the fires near the camera (additive, after the solid world)
    void drawFires(Tempest::Encoder<Tempest::CommandBuffer>& enc, const Tempest::RenderPipeline& pso,
                   const Mat4& viewProj, const Float3& camPos, const Float3& camRight, float time);
    // footsteps of the hero: grows by one with each foot set down; gait of the last one (0 walk, 1 run, 2 sprint)
    uint32_t heroSteps() const { return heroAnim ? heroAnim->steps : 0; }
    int      heroStepGait() const { return heroAnim ? heroAnim->stepGait : 0; }
    size_t collisionTriangles() const { return col.tris.size()/3; }
    // Height of the highest surface at (x,z) not above yMax; false: none (or collision not built there yet)
    bool groundHeight(float x, float z, float yMax, float& y) const;
    bool collisionReady() const { return col.valid; }

    // settings: how far grass and small plants are drawn (1 = as the game)
    void setVegetationScale(float s) { vegScale = s; }
    void setRelief(bool on) { reliefOn = on; }
    // The settings of the game's Ini folder (ge3.ini, imagequality.ini). quality: 0 Low, 1 Medium, 2 High - the
    // LOD-Quality.<x> of imagequality.ini for the textures loaded from now on. Logs what it read.
    void readGameIni(const std::string& iniDir, int textureQuality);
    void setTextureQuality(int quality);
    // ge3.ini [Engine.Setup] Entity.ROI: the dynamic entities (people, animals) are processed within it (cm)
    float roi = 4000.f;
    bool  aiModeCP = true;      // ge3.ini [Game] AIMode: the extended A.I. of the Community Patch
    // a picture of the game for the menus (by its name without .ximg); nullptr: not in the archives
    const Tempest::Texture2d* uiTexture(const std::string& name);
    // any file of the archives (music of the menu); empty: not found
    std::vector<uint8_t> readFile(const std::string& name) const { return vfs.read(g3::lowerName(name)); }
    std::vector<std::string> findFiles(std::string_view contains) const { return vfs.find(contains); }

    // The hero (a stand-in figure until the character models are read): feet position and direction
    void setHero(bool visible, const Float3& feet, float yaw);
    // What the hero does, for his motions
    struct HeroState {
      float speed  = 0;        // cm/s over the ground
      int   dir    = 0;        // the way he moves relative to where he looks: 0 forward, 1 back, 2 left, 3 right
      bool  sprint = false;
      bool  air    = false;    // not on the ground
      bool  jumped = false;    // jumped in this frame
      int   turn   = 0;        // turning on the spot: -1 left, 1 right
      };
    // Plays the motions of the hero (stand, walk, run, sprint, turn, jump, fall, now and then an idle one)
    // and skins his meshes into the vertex buffer of this frame in flight.
    void animateHero(float dt, const HeroState& st, uint8_t frame);
    // the hero bends down and takes something: false when the motions are missing (take at once then)
    // height: of the item above his feet (cm): low ones he bends down for, higher ones he reaches with his hand
    bool startHeroTake(float height, bool plant = false);
    // kneeling (or standing) at a use: 0 chest, 1 a body searched, 2 a bookstand; ended by endHeroKneel (a bookstand
    // ends by itself)
    bool startHeroKneel(int kind);
    void endHeroKneel(int onlyKind = -1);
    bool focusIsPlant(const Focus& f) const;
    bool heroStriking() const { return heroAnim && heroAnim->attack!=0; }
    bool heroParrying() const { return heroAnim && heroAnim->parrying && heroAnim->attack==0; }
    bool heroBusy() const { return heroAnim && (heroAnim->taking!=0 || heroAnim->drawing!=0 || heroAnim->attack!=0 ||
                                                heroAnim->parrying || heroAnim->kneel!=0); }
    // fighting with the weapon drawn: a blow (tapped again during it: the next one of the combo), the parade
    // while held; the step of a blow forward (cm/s, the viewer moves him)
    bool  heroAttack();
    void  heroParry(bool held);
    float heroLunge() const { return heroAnim ? heroAnim->lunge : 0.f; }
    // the weapon of the hero (an .xcmsh; empty: none): on his back, drawn into the right hand
    void setHeroWeapon(const std::string& mesh, const float* bladeFrom = nullptr, const float* bladeTo = nullptr);
    bool heroHasWeapon() const { return heroWeapon!=nullptr; }
    void setHeroShield(const std::string& mesh);
    bool heroHasShield() const { return heroShield!=nullptr; }
    bool heroArmed() const { return heroAnim && (heroAnim->stance==1 || heroAnim->drawing==1); }
    // draws or puts away the weapon (with the motions); false when there is no weapon or no motions
    bool heroToggleWeapon();
    // grows by one when his hand reaches the item (the moment it leaves the world)
    uint32_t heroGrabs() const { return heroAnim ? heroAnim->grabs : 0; }
    // eating or drinking: the motion of using (to the mouth and back); not with the weapon in the hand
    bool     startHeroUse(bool drink);

  private:
    struct Part {
      uint32_t                 first = 0, count = 0;
      const Tempest::Texture2d* tex   = nullptr;
      const Tempest::Texture2d* tex2  = nullptr;  // second texture of blended terrain, nullptr = none
      float                    cutoff  = 0;
      float                    uvScale = 1;
      bool                     water   = false;  // drawn translucent, after everything else
      uint8_t                  sway    = 0;      // wind: 1 small plants, 2 leaves of trees
      uint8_t                  blend   = 0;      // BlendMode of its material: 1 alpha blended, 2 added light,
                                                 // 3 blended by the brightness of a picture without alpha;
                                                 // drawn after the solid world, no depth written, no shadow
      };
    struct GpuMesh {
      Tempest::VertexBuffer<g3::Vertex> vbo;
      Tempest::IndexBuffer<uint32_t>    ibo;
      std::vector<Part>                 parts;
      Float3                              center;
      float                             radius = 0;
      float                             top = 0;   // highest point (model space)
      std::vector<Float3>               cpuPos;    // collision: positions and the indices of the solid parts
      std::vector<uint32_t>             solidIdx;
      std::vector<uint8_t>              solidSurf; // per solid triangle: Surface (for the footsteps)
      };
    struct Instance {
      const GpuMesh* mesh = nullptr;
      Mat4           model;     // game matrix, row vectors
      Float3         center;    // bounding sphere in the world
      float          radius = 0;
      float          maxDist = 0;  // > 0: drawn only closer than that (vegetation)
      };

    const GpuMesh*            mesh(const std::string& name);
    const Tempest::Texture2d* texture(const std::string& name);
    const Tempest::Texture2d* textureIfAny(const std::string& name);   // white when no such file, not logged
    std::unique_ptr<GpuMesh>  makeTree(const std::string& sptName);
    // leaf atlas of SpeedTree: the texture and the rectangles (uv) of its leaf clusters
    struct LeafAtlas { const Tempest::Texture2d* tex = nullptr; std::vector<std::array<float,4>> clusters; };
    const LeafAtlas&          leafAtlas(const std::string& name);
    std::unordered_map<std::string, LeafAtlas> atlases;
    Tempest::Texture2d        bark, leaves, cloth, skin;
    std::unique_ptr<GpuMesh>  heroMesh;
    Mat4                      heroModel;
    bool                      heroVisible = false;
    // body: the .xact of the body (an armour puts on another one), materialSwitch: its texture variant. With the hero
    // already built, only his mesh and skin are made anew (on his skeleton: the motions stay bound)
    std::unique_ptr<GpuMesh>  makeHero(const std::string& body = "g3_hero_body_player.xact", int materialSwitch = 0);
    struct HeroAnim {
      g3::Skeleton                          skeleton;
      std::vector<g3::Vertex>               bind;
      std::vector<g3::Influence>            influences;
      std::vector<std::unique_ptr<g3::Motion>> motions;
      std::vector<g3::Skeleton::Bound>      bound;
      std::vector<float>                    speed;        // cm/s the motion was made for (0: in place)
      // the motions in use (copied from one of the sets: unarmed, one-handed weapon drawn)
      int                                   stand = -1, sprint = -1, jump = -1, fall = -1, land = -1;
      int                                   walk[4] = {-1,-1,-1,-1}, run[4] = {-1,-1,-1,-1};  // fwd back left right
      int                                   turn[2] = {-1,-1};                               // left right
      struct Set {
        int stand = -1, sprint = -1, jump = -1, fall = -1, land = -1;
        int walk[4] = {-1,-1,-1,-1}, run[4] = {-1,-1,-1,-1}, turn[2] = {-1,-1};
        std::vector<int> idles;
        };
      Set                                   sets[2];
      int                                   stance = 0;       // 0 unarmed, 1 one-handed weapon in the hand
      int                                   drawBegin = -1, drawEnd = -1;   // HoldRight_Begin / _End
      int                                   drawing = 0;      // 1 drawing the weapon, 2 putting it away
      float                                 swapDraw = 0, swapHolster = 0;  // when the hand holds the hilt
      bool                                  inHand = false;   // the weapon in the right hand (else on the back)
      int                                   handSlot = -1, backSlot = -1;   // skeleton nodes of the slots
      Mat4                                  weaponLocal;      // the weapon in the model space of the hero
      // the shield: on the back, on the left forearm while the weapon is drawn (it changes over with the sword)
      int                                   shieldHand = -1, shieldBack = -1;
      Mat4                                  shieldLocal;
      bool                                  shieldBackOk = false;
      // how fast drawing and putting away play (their motion time per second): fitted to the original on PC
      float                                 drawRate = 1, holsterRate = 1;   // (unused since Fix 283)
      // Drawing is two motions: Hold*_Begin reaches for the hilt on the back (0.2 s), Hold*_End pulls the weapon
      // out to the front; putting away plays them backwards (End, then Begin). With a shield worn the motions of
      // both hands (Hero_Stand_Shield_1H_P0_Hold_Begin/_End). The speed of each part fitted to the original on PC.
      int                                   drawBeginS = -1, drawEndS = -1;
      int                                   drawPhase = 0;      // 0 the first motion, 1 the second
      bool                                  reverse = false, prevReverse = false;   // played backwards
      bool                                  joinFade = false;   // the change between the two parts of drawing
      bool                                  shieldWorn = false;
      float                                 rateReach = 1, rateOut = 1, rateIn = 1, rateDown = 1;
      // the same for the blows of the combo (raise and strike of each together) and recovering
      float                                 atkRate[3] = {0.8f,0.8f,0.8f}, recoverRate = 0.8f;
      bool                                  takeMirror = false;  // taking with the left hand (the right holds the weapon)
      std::vector<int>                      mirrorOf;         // per node: its node of the other side (Left <-> Right)
      std::vector<g3::Affine>               mats2;
      int                                   atkRaise[3] = {-1,-1,-1}, atkHit[3] = {-1,-1,-1};  // fwd, left, right
      float                                 atkDist[3]  = {0,0,0};    // how far a blow steps forward (cm)
      int                                   atkRecover = -1, paradeBegin = -1, paradeStand = -1, paradeEnd = -1;
      int                                   paradeWalk[4] = {-1,-1,-1,-1};   // in the parade: fwd back left right
      int                                   attack = 0;      // 1 raising, 2 striking, 3 recovering
      int                                   combo  = 0;
      bool                                  queued = false;  // the next blow was asked for
      bool                                  parryHeld = false, parrying = false;
      float                                 lunge  = 0;
      std::vector<char>                     once;         // per motion: played once, not looped
      std::vector<std::vector<float>>       contacts;     // per motion: times a foot is set down (gaits)
      std::vector<int>                      gait;         // per motion: -1, or 0 walk, 1 run, 2 sprint
      uint32_t                              steps = 0;
      int                                   stepGait = 0;
      float                                 airTime = 0;
      float                                 hitStop = 0;     // the blow met a body: it halts there a moment (s)
      float                                 bagT = 0;        // the blade through a body: slowed, as into a hanging bag
      float                                 bounceT = 0;     // the blade on a weapon held up: halted, sprung back
      bool                                  bouncing = false;
      int                                   takeBegin = -1, takeEnd = -1;     // the current way of taking
      int                                   bendBegin = -1, bendEnd = -1;     // down to the ground (whole body)
      int                                   reachBegin = -1, reachEnd = -1;   // the right hand reaches out
      int                                   eatBegin = -1, eatEnd = -1;       // Hero_Stand_None_Meat_P0_Use_*
      int                                   drinkBegin = -1, drinkEnd = -1;   // Hero_Stand_None_Potion_P0_Use_*
      int                                   taking = 0;      // 1 reaching down, 2 rising with it
      // opening a chest: Hero_Kneel_None_None_P0_OpenChest_Begin/Loop/End _N_ (the motions of the one using it)
      int                                   chestBegin = -1, chestLoop = -1, chestEnd = -1;
      int                                   kneel = 0;       // 1 kneeling down, 2 at the open chest, 3 rising
      // the same three steps for the other uses (by the action in the name of the motion, gEUseType of Game.dll):
      // searching a body (kneeling as at a chest), reading at a bookstand (_BookStand_), praying (_Kneel_Begin)
      int                                   kB = -1, kL = -1, kE = -1;   // the motions of the use going on
      int                                   kneelKind = 0;   // 0 chest, 1 body, 2 bookstand, 3 statue (praying)
      int                                   prayBegin = -1;   // Hero_Stand_None_None_P0_Kneel_Begin
      float                                 kneelTime = 0;   // in the middle step (s)
      int                                   bookBegin = -1, bookLoop = -1, bookEnd = -1;
      int                                   pickBegin = -1, pickEnd = -1;   // a plant from the ground (_PickGround_)
      uint32_t                              grabs = 0;
      uint32_t                              uses = 0;
      std::vector<int>                      idles;
      // talking: as the people (the animated head of the hero and its lip motion)
      std::unique_ptr<g3::Motion>           lip;
      g3::Skeleton::Bound                   lipBound;
      std::vector<std::pair<float,int>>     lipKeys;
      float                                 lipT = 0;
      double                                lipStart = 0;   // when the line began (s, real time: as its voice)
      bool                                  speaking = false;
      // hit and beaten: 1 staggering, 2 falling, 3 lying, 4 getting up, 5 falling dead, 9 dying on the ground, 6 dead
      int                                   react = 0;
      int                                   stumble[2] = {-1,-1}, knock = -1, lie = -1, getUp = -1, die = -1;
      int                                   knockB = -1, lieB = -1, getUpB = -1, dieB = -1;   // the same from behind
      bool                                  downBack = false;    // went down from a blow from behind (forward)
      int                                   quick = -1;          // a quick stumble (a weak blow)
      int                                   stumbleBack[2] = {-1,-1};   // reeling from a blow from behind
      int                                   sitDown = -1, sitUp = -1;   // knocked to sitting, up again (react 7, 8)
      bool                                  reactAgain = false;  // hit again while reeling: the reeling starts over
      int                                   reactMotion = -1;    // the reeling chosen (stumble or quick)
      int                                   cur = -1, prev = -1;
      float                                 t = 0, tPrev = 0, fade = 1;
      float                                 idleWait = 8;
      uint32_t                              rng = 12345;
      std::vector<g3::Affine>               mats;
      std::vector<g3::Vertex>               out;
      std::array<std::unique_ptr<GpuMesh>,2> frames;      // vertex buffers per frame in flight
      int                                   drawFrame = -1;
      };
    struct NpcChar {
      g3::Skeleton                          skeleton;
      std::vector<g3::Vertex>               bind, out;
      std::vector<g3::Influence>            influences;
      std::vector<g3::Affine>               mats;
      std::array<std::unique_ptr<GpuMesh>,2> frames;
      std::vector<g3::Skeleton::Bound>      bound;      // the motions of the people, bound to this skeleton
      int                                   cur = 0;
      float                                 t = 0, wait = 6;
      // the motion before, faded out over a fifth of a second (no jump from one pose to the next)
      int                                   shown = -1, prev = -1;
      float                                 tShown = 0, tPrev = 0, fade = 1;
      float                                 fadeTime = 0.2f;    // of the fade into the motion shown now
      int                                   drawFrame = -1;
      uint32_t                              rng = 1;
      // talking: the poses of the mouth (<animated head>_LipSync.xmot) and the movement of the line
      std::unique_ptr<g3::Motion>           lip;
      g3::Skeleton::Bound                   lipBound;
      std::vector<std::pair<float,int>>     lipKeys;
      float                                 lipT = 0;
      double                                lipStart = 0;   // when the line began (s, real time: as its voice)
      bool                                  speaking = false;
      float                                 talkLeft = 0;   // seconds of its line left: gestures meanwhile
      int                                   handSlot = -1;  // Slot_RightHand_Weapon
      int                                   backSlot = -1;  // the weapon put away: the slot on the back of the hero
      // the collision shapes of its bones, made from its mesh as the game makes them at run time (they are not in
      // the files of the skeleton): per node a capsule from the node to the middle of its children (or the node
      // alone), thick enough to hold most of the vertices it carries; 0: no shape
      std::vector<float>                    boneR;
      std::vector<std::vector<int>>         boneTo;
      // its motions: those of the people (npcMotions) or of its kind of creature
      const std::vector<std::unique_ptr<g3::Motion>>* motions = nullptr;
      size_t                                idleEnd = 0;
      bool                                  person = true;
      // killed: the body as a rag doll (ZS_RagDollDead: gCCharacterMovement_PS::SetMovementMode(14), PhysX bodies on
      // the bones). Ours: a particle on each node (model space, the model frozen where it died), the bones held at
      // their length, gravity, the ground; the pose rebuilt from the particles (World::ragdoll)
      struct Rag {
        bool                                on = false, tried = false, rest = false;
        float                               t = 0, still = 0, groundT = 0;
        std::vector<Float3>                 p, prev, p0;    // the particles now, a substep before, at the start
        std::vector<float>                  floor;           // the ground under each particle (model y)
        std::vector<g3::Affine>             g0, skin0;       // the nodes and the skinning at the start
        std::vector<std::vector<int>>       kids;
        struct Link { int a, b; float len, k; };
        std::vector<Link>                   links;
        std::vector<g3::Affine>             mats;            // the pose at rest (kept)
        };
      Rag                                   rag;
      // the shoulders turned by a blow (the nodes of the spine, from the root up; per node all below it)
      std::vector<int>                      spine;
      std::vector<std::vector<int>>         spineSub;
      bool                                  spineDone = false;
      };
    struct Npc {
      g3::NpcEntry                          e;
      Mat4                                  model;
      Float3                                pos;
      std::string                           title;      // its name in the language of the game (FO_<entity>)
      std::unique_ptr<NpcChar>              ch;
      bool                                  failed = false;
      float                                 yaw = 0, yawTarget = 0, scale = 1;   // turning to someone (talks)
      bool                                  turning = false;
      std::string                           sector;     // its sector (lower case): off with the sector
      bool                                  off = false;
      // fighting: 0 calm, 1 running at the hero, 2 raising a blow, 3 striking, 4 staggering, 5 dying, 6 dead,
      // 7 waiting between blows, 8 getting up, 9 holding a parade (5 and 6 only are down: down())
      bool                                  hostile = false;
      int                                   level = -1;
      int                                   levelMax = -1;      // LevelMax of its template (it grows up to it)
      float                                 hp = 0, hpMax = 0;
      int                                   fight = 0;
      bool                                  down() const { return fight==5 || fight==6; }
      bool                                  fighting() const { return (fight>=1 && fight<=4) || fight==7 || fight==9; }
      bool                                  weaponInHand() const { return fighting() || hostile || !e.kind.empty(); }
      int                                   parries = 0;        // the blows of the hero it parried one after another
      float                                 parryT = 0;         // since the last of them
      int                                   lastMove = 0;       // the move it chose last (gEAction): not the same attack twice
      float                                 sinceStrike = 9;    // since its own blow landed (CanHit: still recovering)
      float                                 staggerCool = 0;    // reeled lately: blows do not stagger it now
      float                                 reelT0 = 0;         // the reeling began this far into its motion (s)
      float                                 impX = 0, impZ = 0;  // thrown by a blow: speed (cm/s), dying away
      float                                 twist = 0;           // turned by a blow: the yaw still to come (rad)
      float                                 carryK = 1;          // of the carry of this reeling (the hero's blows: less)
      int                                   reelSide = -1;       // the next reeling: 0 StumbleL, 1 StumbleR, -1 by lot
      bool                                  hitPtOk = false;     // where the last blow of the hero met it (world) and
      Float3                                hitPt, hitSwing;     // the way the blade went there (unit, level)
      float                                 dragT = 0;           // the blade still in the body: it pushes it along (s)
      float                                 shoulderT = 9;       // since the blow turned its shoulders (s)
      float                                 shoulderSign = 0;    // which way (+: about +y)
      float                                 hitDirX = 0, hitDirZ = 0;   // the way the last blow carries the body
      int                                   hitStrength = 2;    // of the last blow (OnHit): under 2 a quick stumble
      int                                   sitPhase = 0;       // knocked to sitting: 1 going down, 2 getting up
      bool                                  deathBack = false;  // the blow that felled it came from behind
      int                                   blowMove = 1;       // the move of the blow it strikes now (gEAction 1, 2, 3)
      bool                                  quickLeft = false;  // its next quick attack from the left (right, left, right...)
      int                                   blockSwing = -1;    // the blow of the hero it decided about
      int                                   blocking = -1;      // the blow of the hero its weapon is up against
      float                                 fightT = 0, cool = 0;
      bool                                  struck = false;
      bool                                  ally = false;       // fights the enemies with the hero
      int                                   foe = -2;           // fights: -1 the hero, >=0 another, -2 none
      int                                   hitReq = 0;         // hit by another this frame: 1 staggers, 2 falls
      const GpuMesh*                        weapon = nullptr;   // in its right hand (from its treasure sets)
      int                                   weaponDamage = 0;
      int                                   weaponDamageType = -1;   // gEDamageType of the weapon (1 Impact, 2 Blade)
      bool                                  knockedOut = false;      // down unconscious, not dead (IsDeadlyDamage)
      Mat4                                  weaponLocal;
      bool                                  armed = false;      // weapon looked for
      std::string                           voice;              // Voice of its template (shouts)
      std::vector<std::string>              treasure;           // its treasure sets (TS_Plunder_..., TS_Trophy_...)
      bool                                  looted = false;
      // ZS_RansackBody (Script_Game.dll 0x1001f7c0): ransacked by an NPC (PSNpc::PropertyRansacked); the body it
      // goes to now (index into npcs, -1 none), the time on its knees, the next look round for a body
      bool                                  ransacked = false;
      int                                   ransack = -1;
      float                                 ransackT = 0, ransackLookT = 0;
      bool                                  lootMade = false;
      std::vector<std::pair<std::string,int>> loot;            // what it carries (made at the first search)
      // the plan of the day: its places (work, rest, sleep: World::Place), home (where it stood in the file),
      // the phase of the day it follows, walking there (1) or being there (2)
      struct Place { Float3 pos; float yaw = 0; int use = -1; std::string name; bool ok = false; };
      Place                                 place[3];
      bool                                  placesLooked = false;
      Float3                                guardPos;            // its GuardPoint (hasGuardPt: found)
      bool                                  hasGuardPt = false;
      Float3                                home;
      float                                 homeYaw = 0;
      int                                   phase = -1;
      float                                 arrivedHour = -1;   // the hour it came to its destination (OnProcessRoutine waits)
      // its state (ZS_*): SelectRoutineTask for the point of its routine, CurrentTask of the world file for those
      // that stay where they are, or set by a script; taskSub: the part of the state (Anvil, Bench, Bed ...)
      std::string                           task, taskSub;
      int                                   routine = 0;        // index into e.routines (SetRoutine), 0: Start
      // life of those standing about (ours, not of the scripts): a free seat near home for a while, a chat with
      // another one standing near (ZS_Smalltalk); seat: index into seats, idleT: seconds to the next choice
      int                                   seat = -1;
      float                                 idleT = -1, seatT = 0;
      Float3                                idleBack;
      float                                 idleBackYaw = 0;
      int                                   chatWith = -1;
      float                                 chatT = 0, chatTurnT = 0;
      bool                                  chatLeader = false;  // ZS_Smalltalk_Leader (else _Partner)
      uint16_t                              smalltalkUsed = 0;   // the Smalltalk_00..09 lines said (one of each first)
      int                                   walk = 0;
      Float3                                target;
      float                                 targetYaw = 0;
      int                                   action = 0;         // motion (npcMotions) at the place, 0: standing
      std::vector<Float3>                   route;              // the points of the navigation on the way there
      size_t                                routeAt = 0;
      // the story: 1 goes with the hero (JoinPlayer), 2 comes to the hero to speak, 3 leads him to guideTo, 4 goes to
      // guideTo and stays there (_AI_Goto_Ext)
      int                                   follow = 0;
      Float3                                guideTo;
      bool                                  arrived = false;    // led him there
      bool                                  roadFixed = false;  // its way given (setGuideWay): not planned again
      float                                 guideLogT = 0;      // the next line of the leading in the log (s)
      Float3                                via, stuckAt;       // a guide caught at one place: a point aside first
      float                                 viaT = 0;
      std::vector<Float3>                   road;               // the points of the roads it goes along (a guide)
      size_t                                roadAt = 0;
      float                                 roadT = 0;      // till the way of a guide is planned again
      bool                                  stayed = false;     // stays where it was left (SetRoutine)
      float                                 stuck = 0, lastTd = 0;   // running at the foe without getting nearer
      bool                                  goodsMade = false;
      std::vector<std::pair<std::string,int>> goods;            // a trader: what it sells
      bool                                  militia = false;    // a man of Ardea: fights the raiders until they fall
      bool                                  raider = false;     // one of the orcs of the raid on Ardea
      bool                                  defender = false;   // fights for his town whatever his alignment (Hamlar)
      bool                                  undead = false;     // a zombie, skeleton, mummy on the human skeleton (an enemy)
      bool                                  provoked = false;   // an orc of a town at peace struck by the hero
      int                                   attackReason = 0;   // gEAttackReason of its fight with the hero (6 ReactToWeapon, 9 ReactToDamage)
      bool                                  foughtHero = false; // LastFightAgainstPlayer: it has fought him before (LookingForTroubleAgain)
      int                                   warn = 0;           // ZS_ReactToWeapon: 1 warned once, 2 twice (then it attacks)
      float                                 warnT = 0;          // the time of its state (GetStateTime)
      std::vector<Float3>                   path;               // the way it goes (findPath)
      Float3                                prevPos;            // where it was the frame before (its real speed)
      bool                                  prevSet = false;
      float                                 moveSpd = 0;        // how fast it really moves (cm/s, smoothed)
      float                                 dayStuck = 0;       // walking its day without getting on
      int                                   dayStuckN = 0;      // how often in a row
      float                                 groundCheck = 0;    // the next look whether it is under the ground (s)
      float                                 fileY = 0;          // its height in the file of the world (the first update)
      bool                                  fileYSet = false;
      bool                                  deepLogged = false; // deep under a surface but left there: written once
      float                                 detourT = 0;        // going round what stopped it (s left)
      float                                 strafeT = 0;        // stepping aside round the one it fights (s left)
      int                                   strafeDir = 0;      // -1 left, 1 right, 0 standing
      float                                 asideT = 0;         // blocked: stepping aside instead of pushing on
      float                                 knockX = 0, knockZ = 0;  // pushed by a blow that struck it (cm/s)
      float                                 knockT = 0;         // how long the push lasts yet (s)
      int                                   avoidFoe = -2;      // one it could not get to lately
      float                                 avoidT = 0;         // how long it rather takes another (s)
      Float3                                detourDir;
      int                                   detourSide = 0;
      size_t                                pathAt = 0;
      Float3                                pathGoal;
      float                                 pathT = 0;
      int                                   battle = -1;        // an orc holding a town: the index of its battle
      std::string                           town;               // the town of a person (from its sector)
      int                                   alignment = -1;     // gEPoliticalAlignment of its template: 1 orc,
                                                                // 3 rebel, 8 slave (see docs/formats.md)
      int                                   species = -1;       // gESpecies of its template (0 human, 5 orc ...)
      Float3                                start;              // where it stood in the file
      };
    std::vector<Npc>                        npcs;
    // IsDeadlyDamage of Script_Game.dll: the blow that took the last life kills (else: unconscious)
    bool           blowIsDeadly(const Npc& n, int damageType, bool spell) const;
    std::vector<std::unique_ptr<g3::Motion>> npcMotions;   // 0: standing, then idle ones
    void                                    loadNpcs();
    std::unique_ptr<NpcChar>                buildNpc(const g3::NpcEntry& e);
    void                                    addHeadPart(NpcChar& ch, const std::string& name, uint16_t headBone,
                                                        std::vector<g3::Vertex>& vbo, std::vector<uint32_t>& ibo,
                                                        std::vector<Part>& parts, std::string& log);
    const Tempest::Texture2d*               actorTexture(const g3::ActorMesh& m, const std::vector<g3::ActorMesh>& all,
                                                         float& cutoff, std::string& log);
    std::unique_ptr<HeroAnim> heroAnim;
    const GpuMesh*            heroWeapon = nullptr;
    bool                      heroWeaponInstance(Instance& out) const;
    bool                      heroShieldInstance(Instance& out) const;
    const GpuMesh*            heroShield = nullptr;
    void                      loadHeroMotions();
    static void               useSet(HeroAnim& a, int k);
    const GpuMesh*            heroDraw() const;
  public:
    std::string               heroLog;      // what the loading of the hero found (written to the log by main)
  private:

    struct Collision {
      bool                               valid  = false;
      Float3                             center;
      int                                n = 0;          // buckets per side
      float                              x0 = 0, z0 = 0;
      std::vector<Float3>                tris;           // 3 points per triangle, world space
      std::vector<uint8_t>               surf;           // per triangle: Surface
      std::vector<std::vector<uint32_t>> buckets;        // triangles touching each square
      };
    Collision                 col;
    bool                      collisionDirty = false;
    static constexpr float    kColHalf   = 3500.f;    // half size of the square around the hero
    static constexpr float    kColBucket = 100.f;
    void                      buildCollision(const Float3& p);
    // the log: how the items, chests and people around p stand on the collision (once per cell of p)
    void                      placementCheck(const Float3& p);
    std::unordered_set<int64_t> placementChecked;
    struct Cell;
    void                      addObject(Cell& cell, const std::string& mesh, const float* m, float maxDist = 0);
    void                      loadCell(int64_t key, Cell& cell);
    void                      addBookstand(Cell& cell, const g3::PlacedObject& o);
    void                      addShrine(Cell& cell, const g3::PlacedObject& o);
    int                       bookstandLogged = 0;
    int                       shrineLogged = 0;
    static int64_t            cellKey(int x, int z) { return (int64_t(x)<<32) ^ int64_t(uint32_t(z)); }
    static int                cellCentre(float v);

    Tempest::Device&  device;
    const g3::Vfs&    vfs;
    Tempest::Texture2d white;
    Tempest::Texture2d flatNormal;     // a normal map that changes nothing (128,128,255)
    // the normal map of a picture (<name>_Normal_NN next to <name>_Diffuse_NN), or the flat one
    std::unordered_map<const Tempest::Texture2d*,const Tempest::Texture2d*> normalMaps;
    bool reliefOn = true;
    // imagequality.ini: for each folder of pictures (g3_level, g3_items ...) the largest mip levels left out and the
    // size they stop at; "" holds RootDir (pictures of no known folder)
    struct TexQ { int skip = 0; uint32_t min = 0; std::string group; };
    std::vector<std::pair<std::string,TexQ>> texQ;          // folder (lower case) -> quality
    std::string                              iniDir;
    std::map<std::string,int>                texQUsed;      // group -> pictures loaded (log)
    int                                      texQLogged = 0;
    const TexQ* texQualityOf(const std::string& key) const;
    const Tempest::Texture2d& normalOf(const Tempest::Texture2d* diffuse) const {
      if(diffuse==nullptr || !reliefOn) return flatNormal;
      auto it = normalMaps.find(diffuse);
      return it!=normalMaps.end() ? *it->second : flatNormal;
      }

    std::unordered_map<std::string, std::unique_ptr<GpuMesh>>            meshes;
    std::unordered_map<std::string, std::unique_ptr<Tempest::Texture2d>> textures;
    int                                   boxLogged = 0;
    int                                   landLogged = 0;
    int                                   lostLogged = 0;
    std::set<std::string>                 faceMissLogged;
    size_t                                problemLines = 0;    // lines of the log about what was not loaded
    void                                  loadProblem(const std::string& what);
    std::map<std::string,size_t>          cellClasses;         // classes (*_PS) in the cells loaded: in how many
    std::map<std::string,size_t>          notVisualKinds;      // files of blocks not drawn, by their extension
    size_t                                censusCells = 0;
    struct MaterialRef { std::string texture; float cutoff = 0; float uvScale = 1; bool water = false; std::string texture2;
                         uint32_t blendMode = 0; };
    std::unordered_map<std::string, MaterialRef> materials;
    std::unordered_set<std::string> cutoutTextures;
    std::unordered_set<std::string> alphaTextures;
    std::map<uint32_t,size_t>       blendParts;    // parts of the world by the BlendMode of their material (log)
    bool                            blendLogged = false;
    std::set<std::string>           blendNoAlpha;  // blended pictures without alpha (log)
    const Tempest::RenderPipeline*  blendPso = nullptr;   // alpha blended parts
    const Tempest::RenderPipeline*  addPso   = nullptr;   // parts adding light
  public:
    void setBlendPipelines(const Tempest::RenderPipeline* alpha, const Tempest::RenderPipeline* add) { blendPso = alpha; addPso = add; }
  private:
    // the world is a grid of 10000 x 10000 cells, named by their centre (G3_World_01_x-55000y0z45000_CStat.node)
    struct Cell {
      int                              x = 0, z = 0;
      std::string                      file;       // _CStat.node, may be empty
      std::vector<g3::PlacedObject>    locations;  // objects of the locations (cities, camps) in this cell
      std::vector<Instance>            instances;
      struct Fire { Float3 pos; float color[3]; float radius; float flame; };  // flame: height (cm), 0 none
      std::vector<Fire>                fires;      // fires, torches, candles and other lights
      struct Item { size_t instance; const g3::ItemTemplate* tmpl; Float3 pos; uint64_t id; };
      std::vector<Item>                items;      // items lying there (their instances can be taken away)
      // loc: its object in locations; inst: its model in instances (none: SIZE_MAX)
      struct Chest { Float3 pos; uint64_t id; size_t loc; size_t inst = SIZE_MAX; };
      std::vector<Chest>               chests;     // chests (gEUseType_Chest) standing there
      struct Stand { Float3 pos; Float3 fwd; };
      std::vector<Stand>               bookstands; // bookstands (gEUseType_Bookstand = 64), static and of the locations
      struct Shrine { Float3 pos; std::string owner; };
      std::vector<Shrine>              shrines;    // statues of Innos and Beliar (gEUseType_Shrine = 107)
      bool                             loaded = false;
      };
    std::unordered_map<int64_t, Cell> cells;
    size_t                            npcIdleEnd = 0;
    size_t                            npcGestureEnd = 0;  // then the motions of the day: walking, sitting, sleeping
    std::vector<std::string>          npcGestureKind;     // per gesture (from npcIdleEnd): ambient, angry, point...
    int                               npcWalk = -1, npcRun = -1, npcSitBench = -1, npcSitGround = -1, npcSleepBed = -1, npcSleepGround = -1;
    // the motions of the states at their points (anvil, forge, sitstool, pickore ...): the action word -> npcMotions
    std::unordered_map<std::string,int> npcTaskMotion;
    int                               taskMotion(const char* act) const;
    bool                              seatedMotion(int m) const;   // sitting, lying, kneeling (not a work at a point)
    // SelectRoutineTask (Script_Game.dll 0x100a9440): the state for the use of a point (gEInteractionUseType), by
    // the kind of the person (empty: human, "orc", else a creature); sub: its part, act: our motion there
    static std::string routineTask(const std::string& kind, int use, std::string& sub, const char*& act);
    std::unordered_map<std::string,bool> placesDone;      // cities whose places were looked up
    // the places to sit of the towns (stools, benches, the ground by fires: gCInteraction_PS UseType 83, 84, 88-90)
    struct Seat { Float3 pos; float yaw = 0; int use = -1; std::string name; int user = -1; };
    std::vector<Seat>                 seats;
    uint32_t                          lifeRng = 12345;
    float                             lifeRnd() { lifeRng = lifeRng*1664525u+1013904223u; return float(lifeRng>>8)/float(1u<<24); }
    bool                              idleOne(const Npc& n) const;
    int                               freeSeat(const Npc& n, float maxDist) const;
    void                              idleLife(Npc& n, float dt, bool near);
    void                              leaveSeat(Npc& n);
    void                              resolvePlaces(const std::string& city);
    void                              planDay(Npc& n, float dt, bool near);
    // the navigation of the cities: rooms (zones: the inside of a house, a floor) and the paths between them
    // (doors, stairs); outside the rooms everything is walked straight
    struct NavRoom { std::vector<Float3> poly; float y = 0, area = 0, minX = 0, maxX = 0, minZ = 0, maxZ = 0; };
    struct NavDoor { std::vector<Float3> pts; int a = -1, b = -1; };   // a: the room of its first point, b: of its last
    std::vector<NavRoom>              navRooms;
    std::vector<NavDoor>              navDoors;
    int                               navRoomOf(const Float3& p) const;
    std::vector<Float3>               navRoute(const Float3& from, const Float3& to) const;
    std::unordered_map<std::string,bool> sectorDefault;   // as the .sec of the game says (the flag at its end)
    std::map<std::string,bool>        sectorChanged;      // switched by the story since the beginning
    bool                              sectorOn(const std::string& lowerName);
    // the motions of the creatures, per kind (orc, wolf, ...): standing, then the idle ones
    struct MotionSet {
      std::vector<std::unique_ptr<g3::Motion>> list;
      size_t                                   idleEnd = 0;
      // the motions of fighting (indices into list, -1: none)
      int run = -1, raise = -1, hit = -1, stumble[2] = {-1,-1}, die = -1, dead = -1;
      int stand2 = -1, run2 = -1, raise2 = -1, hit2 = -1;   // with a two-handed weapon (orcs)
      int getUp = -1;                                       // getting up after a knock-down (people)
      int parade = -1, parade2 = -1;                        // the weapon raised against a blow (1h, 2h)
      int strafe[2] = {-1,-1};                              // stepping aside round the one fought (left, right)
      int quick = -1, quick2 = -1;                          // a quick stumble (a weak blow), with the 2h weapon
      int stumble2[2] = {-1,-1};                            // reeling with the 2h weapon (orcs: 2 m back)
      int paradeStumble = -1;                               // pushed back holding the parade (90 cm)
      int stumbleBack[2] = {-1,-1}, stumbleBack2[2] = {-1,-1};   // reeling from a blow from behind (90 cm forward)
      int sitDown = -1, sitDown2 = -1, sitUp = -1, sitUp2 = -1;   // knocked to sitting (strength 4 and more), up again
      int fall = -1;                                        // dying: the fall from standing to the ground (then die)
      int fallB = -1, dieB = -1, deadB = -1, getUpB = -1;   // the same for a blow from behind (_N_Back: down on the face)
      // a power attack and a quick attack (gEAction 2, 3): raising (may be none) and the blow, without and with the 2h
      int powerRaise = -1, powerHit = -1, powerRaise2 = -1, powerHit2 = -1;
      int quickRaise = -1, quickHit = -1, quickRaise2 = -1, quickHit2 = -1;          // QuickAttackR
      int quickRaiseL = -1, quickHitL = -1, quickRaiseL2 = -1, quickHitL2 = -1;      // QuickAttackL
      // after a blow (..._Hit_...) the game plays its ..._Recover_...: the weapon comes back (Raise, Hit, Recover)
      std::map<int,int> recover;
      };
    std::map<std::string,MotionSet>   kindMotions;
    std::set<std::string>             kindByName;         // creatures known by the name of their entity (logged once)
    MotionSet                         personFight;        // indices into npcMotions
    std::vector<int>                  nearFighters;
    float                             heroDamage = 0;     // taken since the viewer last asked
    Float3                            heroKnockV, heroHitDir{0,0,1};   // thrown back: speed; the way the last blow went
    float                             heroKnockT = 0;
    int                               heroHitStrength = 2;               // of the last blow taken (OnHit)
    std::vector<Shout>                shouts;
    float                             warnShoutT = 0;     // since a warning was last said (one voice at a time, not a choir)
    bool                              warnArmed = false;  // his weapon drawn at the last call (written to the log when it changes)
    float                             fightWatchT = 0;    // since a bystander last said ThereIsAFight
    float                             staggerCool = 0;
    // per motion of reeling: when the body is bent the most by the blow (s; NpcChar's skeleton, first use)
    std::unordered_map<const g3::Motion*,float> reelPeak;
    std::vector<Sfx>                  sfx;
    int                               heroAttackPrev = 0;
    std::unordered_map<std::string,g3::ItemTemplate> itemsByGuid;
    void                              armNpc(Npc& n);
    int                               killXp = 0;
    std::vector<Crime>                crimes;
    bool                              heroStrikeDone = false;
    // the blow of the hero going on: how near its blade came to the one before him (for the log when it misses)
    int                               swingWho = -1;
    float                             swingBoneGap = 1e9f, swingBodyGap = 1e9f, swingDist = 0;
    bool                              swingOn = false;
    int                               heroSwing = 0, heroSwingAtt = 0;   // blows of the hero counted (their raising)
    const MotionSet*                  setOf(const NpcChar& c) const;
    void                              placeNpc(Npc& n);
    const MotionSet*                  motionsOf(const std::string& kind);
    std::unordered_map<std::string,g3::GuidEntity> pointsKnown;   // places of routines found (by GUID; not read again)
    std::unordered_set<std::string> pointsNowhere;   // GUIDs of places of routines found in no world file (not searched again)
    std::map<std::string,std::pair<Float3,int>> cityCentres;   // the middle of the people of each city (ardea)
    bool                              freed = false;
    std::vector<int>                  attackers;
    std::string                       backSlotName = "Slot_MeleeBackRight";   // the one the hero uses            // how many fight each one (this frame); [npcs]: hero
    float                             fightLogT = 0;
  public:
    Float3                            bladeA, bladeB;       // the blade of the hero in a blow (world)
    Float3                            bladePrevA, bladePrevB; // the frame before (the blade sweeps between them)
    bool                              bladeOk = false, bladePrevOk = false;
    Float3                            bladeFrom{0,0,10}, bladeTo{0,0,110};   // along the weapon (eCStrip_PS)
    bool                              bladeKnown = false;
    bool                              bladeMeets(const Npc& n) const;
    void                              bladeGaps(const Npc& n, float& boneGap, float& bodyGap) const;
    bool                              debugFight = false;   // the test mode: the fighters written to the log
    int                               heroLevel = 1;        // the characters grow with him (GetCurrentLevel)
    bool                              altBalance = false;   // the alternative balancing of the game's options
  private:
    std::vector<size_t>               raiders;              // the orcs of the raid on Ardea
    struct Battle {
      std::string         town;
      std::vector<size_t> orcs;
      int                 state = 0;     // 0 at peace, 1 going on, 2 won
      };
    std::vector<Battle>               battles;
    std::string                       townFreed;
    void                              startBattle(int b);
    // a step of a person along (dx,dz): not into a wall (the collision around the hero); turned up to 80 degrees
    // aside to slide along it; false when every way is shut
    bool                              stepNpc(Npc& n, float dx, float dz, float step);
  public:
    // the hero stepping from 'from' to 'to': a body in the way he would come nearer to (out of one he may walk);
    // away: the side of it facing him, to slide along; who: its name (for the log)
    bool                              bodyInWay(const Float3& from, const Float3& to, float radius, Float3& away,
                                                std::string& who) const;
  private:
    float                             personRadius(const Npc& n) const;   // how much room a body takes (cm)
    // a way between two points over the ground around the hero (A* on a grid of 75 cm, walls from the collision,
    // steps up to 70 cm), straightened; empty: none found (or no collision there)
    std::vector<Float3>               findPath(const Float3& from, const Float3& to, int budget = 5000) const;
    // the roads of the game: the navigation paths of the whole world (gCNavPath_PS of the navzone files), their
    // points a graph (one path after the other, the ends that meet, the ends inside one zone); a way along them
    struct Roads {
      std::vector<Float3>              pts;
      std::vector<std::vector<int>>    next;
      struct Zone { std::vector<Float3> poly; float minX, maxX, minZ, maxZ, y; std::vector<int> ends; };
      std::vector<Zone>                zones;
      bool                             loaded = false;
      };
    Roads                             roads;
    void                              loadRoads();
    std::vector<Float3>               roadRoute(const Float3& from, const Float3& to);
    std::vector<Float3>               longPath(const Float3& from, const Float3& to) const;
    bool                              clearLine(const Float3& a, const Float3& b) const;
    bool                              shove(Npc& n, float dx, float dz);
    void                              boneShapes(NpcChar& c);
    std::set<std::string>             shapesLogged;
    int                               normalLogged = 0, normalTried = 0;       // the kinds whose bone shapes are in the log
    void                              startDetour(Npc& n, const Float3& goal);
    float                             frameDt = 0.016f;
    // a person goes towards goal along a found way (looked for again every 1.5 s or when the goal moved)
    void                              moveTo(Npc& n, const Float3& goal, float step);
    int                               pathsThisFrame = 0;
    float                             overlapLog = 0;
    Float3                            heroAt;
    int                               battleGoingOn(const Float3& p) const;   // the battle near p (-1 none)
    bool                              raidersLooked = false;
    void                              separateNpcs(const Float3& hero);
    float                             freedCheck = 0;
    void                              followHero(Npc& n, const Float3& hero, float dt, bool near);
    bool                              ransackStep(Npc& n, float dt, bool near);
    void                              turnShoulders(Npc& n, float dt);   // the shoulders turned by a blow of the hero
    void                              ragdoll(Npc& n, float dt);   // a killed body as a rag doll (ZS_RagDollDead)
    float                             worldMapArea[4] = {};
    bool                              hasWorldMap = false;
    std::vector<Instance>             horizon;      // low detail world, drawn beyond the loaded cells
    struct LocationSum { double x = 0, y = 0, z = 0; size_t n = 0; };
    std::unordered_map<std::string, LocationSum> locationSums;
    std::unordered_map<std::string, g3::ItemTemplate> itemsByMesh;   // lower case model name -> item
    g3::StringTable                   strings;
    std::string                       language = "Polish";
    Dialogs                           talks;
    std::unordered_set<uint64_t>      taken;        // items taken out of the world (by place and model)
    // chests opened: what is left in them (made from their treasure sets and stacks when first opened)
    std::unordered_map<uint64_t,std::vector<std::pair<std::string,int>>> chestLoot;
    int                               chestLogged = 0;
    // the chest being opened or closed: its model skinned in the motions of the lid, drawn in place of its still model
    struct ChestAnim {
      uint64_t                 id = 0;
      int64_t                  cell = 0;
      size_t                   inst = SIZE_MAX;
      const GpuMesh*           still = nullptr;
      std::unique_ptr<NpcChar> ch;
      int                      phase = -1;      // 0 Begin, 1 Loop, 2 End, -1 none
      };
    ChestAnim                         chestAnim;
    std::vector<std::unique_ptr<g3::Motion>> chestMotions;   // Begin, Loop, End of the item (_I_)
    bool                              chestMotionsTried = false;
    void                              startChestAnim(Cell& c, const Cell::Chest& ch, const g3::PlacedObject& o);
    void                              stopChestAnim();
    int                               actorObjLogged = 0;
    void                              loadItems();
    float                             loadRadius = 20000.f;
    float                             vegScale   = 1.f;
    Stats                 st;
  };
