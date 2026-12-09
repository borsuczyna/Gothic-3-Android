#pragma once

// The music library of the game: Library/g3.mul (gCMusicLibrary of Game.dll, loaded by gCMusicModule::PostInitialize
// 0x10100f80). gCMusicLibrary::Read (0x100f4020): u16 version (2: a gCMusicTriggerList first), gCMusicFragmentList
// (0x100f3aa0: the fragments, each followed by its gCMusicLinkSequence, sorted by their id), gCMusicTransitionList.
// What the sequencer does with them: docs/formats.md ("Muzyka").

#include <cstdint>
#include <string>
#include <vector>

namespace g3 {

// gCMusicLink (offsets in the object: Offset 0xc, ConnectIn 0x10, ConnectOut 0x14, IsPriority 0x18, Type 0x20):
// a sync point of a fragment. Type gEMusicLink: 0 Exit, 1 Entrance, 2 Loop (entrance), 3 Generic (both)
struct MusicLink {
  uint32_t offset     = 0;     // ms from the beginning of the sample
  int      connectIn  = 0, connectOut = 0;
  bool     priority   = false;
  int      type       = 0;
  };

// gCMusicStream: Sample 0xc, Volume 0x10, LeadInEnd 0x14, LeadOutBegin 0x18, Duration 0x1c, Shuffled 0x20 (the
// sequencer uses it as "already chosen" when it picks among several)
struct MusicStream {
  std::string sample;          // as written in the library (.wav); the archives have it as .ogg
  float       volume   = 1.f;
  uint32_t    leadInEnd = 0, leadOutBegin = 0, duration = 0;
  bool        shuffled = false;
  };

// gCMusicFragment: Location 0x24, Situation 0x28, DayTime 0x2c, Variation 0x30, NextVariation 0x34, links 0x38
struct MusicFragment : MusicStream {
  std::string location, situation, dayTime, variation, nextVariation;
  std::vector<MusicLink> links;
  std::string id() const;      // "%s_%s_%s_%s" of location, situation, day time, variation (GetID)
  };

// gCMusicTransition: ConnectIn 0x28, ConnectOut 0x2c, FadeInBegin 0x30, FadeInEnd 0x34, FadeOutBegin 0x38,
// FadeOutEnd 0x3c, Offset 0x40, Timing 0x44 (gEMusicTransitionTiming)
struct MusicTransition : MusicStream {
  std::string id;
  int         connectIn = 0, connectOut = 0;
  uint32_t    fadeInBegin = 0, fadeInEnd = 0, fadeOutBegin = 0, fadeOutEnd = 0, offset = 0;
  int         timing = 0;
  };

struct MusicLibrary {
  std::vector<MusicFragment>   fragments;    // sorted by id, as gCMusicFragmentList::Read leaves them
  std::vector<MusicTransition> transitions;
  int                          triggers = 0; // gCMusicTrigger objects (their ids are logged only)
  std::string                  triggerIds;
  };

// false when the data holds no fragment
bool loadMusicLibrary(const std::vector<uint8_t>& data, MusicLibrary& out, std::string& log);

}
