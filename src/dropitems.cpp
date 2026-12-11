// DropHandItems (Script_Game.dll 0x10024d10, ZS_Stumble.cpp): what a person holds in the hands falls to the ground
// when he dies. Kill (0x1001bc30) and ZS_PiercedDead (0x1001b2d0) call RemoveNonCombatItems (0x10024ef0: the stacks
// of work in the hands are put away, PSInventory::HoldStacks -1,-1) and then DropHandItems; Defeat (0x10027510),
// ZS_MagicSleep (0x10059350), ZS_MagicHypnosis (0x100599d0) and _AI_UseInventoryItem (0x1004cdd0) do the same.
// DropHandItems takes the items of the right and the left hand; the ones of a kind that may fall (FUN_10010970: an
// item of a category other than 0 whose gEUseType is 2, 3, 5, 6, 9, 0xc, 0x18, 0x33 or 0x34 - a one- or two-handed
// weapon, a bow, a crossbow, a shield, a staff, a torch ...) go out of the slot by PSInventory::DropItemsFromSlot; a
// person of gESpecies 4 (Demon) makes them decay (Entity::Decay). docs/walka.md, "Upuszczanie przedmiotów".
//
// The port: the weapon in the right hand of a body (World::Npc::weapon) leaves the hand where the hand was and falls
// to the ground (the game lets PhysX do it - the shape of the fall is OURS: gravity 981 cm/s2, the blade laid flat).
// It is not a separate item to pick up: the body keeps its loot as before, and looting the body takes the dropped
// weapon away with it (GUESSED, no item objects of dropped things in the port).

#include "world.h"
#include "g3/rules.h"

#include <algorithm>
#include <cmath>

namespace {
// the rotation of the row-vector convention (p' = p*M) that turns the unit vector a onto b
Mat4 turnTo(const Float3& a, const Float3& b) {
  Mat4 r;
  const Float3 ax = cross(a,b);
  const float s = ax.length(), c = dot(a,b);
  if(s<1e-5f) return r;
  const Float3 k = ax*(1.f/s);
  // Rodrigues for column vectors, transposed
  const float t = 1.f-c;
  const float K[3][3] = {{c+k.x*k.x*t, k.x*k.y*t-k.z*s, k.x*k.z*t+k.y*s},
                         {k.y*k.x*t+k.z*s, c+k.y*k.y*t, k.y*k.z*t-k.x*s},
                         {k.z*k.x*t-k.y*s, k.z*k.y*t+k.x*s, c+k.z*k.z*t}};
  for(int i=0; i<3; ++i)
    for(int j=0; j<3; ++j)
      r.m[i*4+j] = K[j][i];
  return r;
  }
}

void World::dropNpcHandItems(size_t i, const Mat4& handWorld, const char* why) {
  if(i>=npcs.size()) return;
  auto& n = npcs[i];
  if(!n.weapon || n.weaponDropped) return;
  n.weaponDropped = true;
  const GpuMesh* mesh = n.weapon;
  if(n.weaponUseType>=0 && !g3::rules::dropsFromHand(n.weaponUseType)) {
    if(onLog) onLog("DropHandItems (0x10024d10): " + n.e.name + " (" + why + ") holds an item of gEUseType " + std::to_string(n.weaponUseType) +
                    ", FUN_10010970: it does not fall");
    return;
    }
  // the weapons of the bodies have the use type of their kind in the template (1H 2, 2H 3, bow 5, crossbow 6); the
  // port carries only the damage type, a weapon that deals damage is of a kind that falls (FUN_10010970)
  if(n.species==4) {
    if(onLog) onLog("DropHandItems (0x10024d10): " + n.e.name + " (" + why + ") is a Demon (gESpecies 4): its weapon decays at once (Entity::Decay)");
    n.weapon = nullptr;
    return;
    }
  DroppedItem d;
  d.mesh  = mesh;
  d.name  = n.weaponMesh;
  d.owner = int(i);
  d.m     = handWorld;
  d.pos   = {handWorld.m[12],handWorld.m[13],handWorld.m[14]};
  d.m.m[12] = d.m.m[13] = d.m.m[14] = 0.f;
  // laid flat: the axis of the blade (or, with no blade known, the weapon as it was held) turned to the ground
  if(n.weaponBlade) {
    const Float3 lf{n.weaponBladeFrom.x,n.weaponBladeFrom.y,n.weaponBladeFrom.z}, lt{n.weaponBladeTo.x,n.weaponBladeTo.y,n.weaponBladeTo.z};
    const Float3 loc = normalize(lt-lf);
    const Float3 a = normalize(Float3{loc.x*d.m.m[0]+loc.y*d.m.m[4]+loc.z*d.m.m[8],
                                      loc.x*d.m.m[1]+loc.y*d.m.m[5]+loc.z*d.m.m[9],
                                      loc.x*d.m.m[2]+loc.y*d.m.m[6]+loc.z*d.m.m[10]});
    Float3 flat{a.x,0.f,a.z};
    if(flat.length()<0.05f) flat = Float3{std::sin(n.yaw),0.f,std::cos(n.yaw)};
    d.m = d.m*turnTo(a,normalize(flat));
    }
  const Float3 c = mesh->center;
  const float cy = c.x*d.m.m[1]+c.y*d.m.m[5]+c.z*d.m.m[9];
  float gy = d.pos.y-150.f;
  if(!groundHeight(d.pos.x,d.pos.z,d.pos.y+60.f,gy)) gy = d.pos.y-150.f;
  d.targetY = gy+3.f-cy;      // its centre 3 cm over the ground (GUESSED: the shape of the item is not used)
  d.landed  = d.pos.y<=d.targetY;
  if(d.landed) d.pos.y = d.targetY;
  droppedItems.push_back(d);
  if(droppedItems.size()>48) droppedItems.erase(droppedItems.begin());
  n.weapon = nullptr;
  if(onLog)
    onLog("DropHandItems (0x10024d10): " + n.e.name + " (" + why + ") lets its weapon " + d.name + " fall from the right hand, " +
          std::to_string(int(std::max(0.f,d.pos.y-d.targetY))) + " cm to the ground" + (n.toolOn ? "; RemoveNonCombatItems (0x10024ef0): its tools put away" : ""));
  }

void World::setNpcLooted(size_t i) {
  if(i>=npcs.size()) return;
  npcs[i].looted = true;
  npcs[i].weapon = nullptr;
  const auto before = droppedItems.size();
  droppedItems.erase(std::remove_if(droppedItems.begin(),droppedItems.end(),[&](const DroppedItem& d) { return d.owner==int(i); }),droppedItems.end());
  if(onLog && droppedItems.size()!=before)
    onLog("DropHandItems: the body of " + npcs[i].e.name + " looted - the weapon that fell from it goes with the loot");
  }

void World::updateDroppedItems(float dt) {
  for(auto& d:droppedItems) {
    if(d.landed) continue;
    d.vy -= 981.f*dt;
    d.pos.y += d.vy*dt;
    if(d.pos.y<=d.targetY) { d.pos.y = d.targetY; d.landed = true; d.vy = 0.f; }
    }
  }

bool World::droppedInstance(const DroppedItem& d, Instance& out) const {
  if(!d.mesh) return false;
  out.mesh  = d.mesh;
  out.model = d.m;
  out.model.m[12] = d.pos.x; out.model.m[13] = d.pos.y; out.model.m[14] = d.pos.z;
  out.center = out.model.transformPoint(d.mesh->center);
  out.radius = d.mesh->radius;
  return true;
  }
