#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace g3 {

struct BookReading {
  int series = -1;
  int firstLine = 0;
  bool exhausted = false;
};

inline BookReading bookReading(const std::string& state, const std::array<int,3>& counts) {
  int series = -1;
  if(state=="bs_ancientwisdom") {
    for(int i=0; i<3; ++i)
      if(counts[size_t(i)]<(i==0 ? 18 : 8)) { series = i; break; }
    if(series<0) return {-1,0,true};
    }
  else if(state=="bs_bookofflood") series = 0;
  else if(state=="bs_bookofrhobar") series = 1;
  else if(state=="bs_bookofzuben") series = 2;
  else return {};
  const int count = std::max(0,counts[size_t(series)]);
  if(count >= (series==0 ? 18 : 8)) return {-1,0,true};
  return {series,count,false};
  }

inline std::vector<std::string> bookLines(const BookReading& reading) {
  if(reading.series<0 || reading.series>2 || reading.exhausted) return {};
  static const char* names[] = {"bookofflood_","bookofrhobar_","bookofzuben_"};
  std::vector<std::string> keys;
  for(int n=reading.firstLine; n<reading.firstLine+2; ++n)
    keys.push_back(std::string(names[reading.series])+(n<10 ? "0" : "")+std::to_string(n));
  return keys;
  }

inline bool bookVoiceFile(const std::string& file, const std::string& key, const std::string& language) {
  const std::string base = "svm_player_"+key;
  const std::string tail = "_"+language+".ogg";
  if(file.size()<base.size()+tail.size() || !file.starts_with(base) || !file.ends_with(tail)) return false;
  const auto extra = file.substr(base.size(),file.size()-base.size()-tail.size());
  return extra.empty() || (extra.size()==3 && extra[0]=='_' &&
                           extra[1]>='0' && extra[1]<='9' && extra[2]>='0' && extra[2]<='9');
  }

}
