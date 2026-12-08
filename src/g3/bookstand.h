#pragma once

#include <algorithm>
#include <array>
#include <string>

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

}
