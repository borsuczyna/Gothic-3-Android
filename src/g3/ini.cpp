#include "ini.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

using namespace g3;

namespace {
std::string low(std::string s) {
  std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c){ return char(std::tolower(c)); });
  return s;
  }
std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while(a<b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  while(b>a && std::isspace(static_cast<unsigned char>(s[b-1]))) --b;
  return s.substr(a,b-a);
  }
}

bool Ini::load(const std::string& file) {
  FILE* f = std::fopen(file.c_str(),"rb");
  if(f==nullptr)
    return false;
  std::string sec, line;
  char buf[4096];
  while(std::fgets(buf,sizeof(buf),f)!=nullptr) {
    line = buf;
    if(auto c = line.find(';'); c!=std::string::npos) line.resize(c);
    line = trim(line);
    if(line.empty()) continue;
    if(line.front()=='[') {
      auto e = line.find(']');
      sec = low(trim(line.substr(1,e==std::string::npos ? std::string::npos : e-1)));
      continue;
      }
    auto eq = line.find('=');
    if(eq==std::string::npos) continue;
    data[sec][low(trim(line.substr(0,eq)))] = trim(line.substr(eq+1));
    }
  std::fclose(f);
  return true;
  }

const std::map<std::string,std::string>* Ini::section(const std::string& s) const {
  auto it = data.find(low(s));
  return it==data.end() ? nullptr : &it->second;
  }

std::string Ini::get(const std::string& s, const std::string& k, const std::string& def) const {
  auto* sec = section(s);
  if(sec==nullptr) return def;
  auto it = sec->find(low(k));
  return it==sec->end() ? def : it->second;
  }

float Ini::getF(const std::string& s, const std::string& k, float def) const {
  auto v = get(s,k);
  if(v.empty()) return def;
  return float(std::atof(v.c_str()));     // "800.0f" reads as 800
  }

int Ini::getI(const std::string& s, const std::string& k, int def) const {
  auto v = get(s,k);
  return v.empty() ? def : std::atoi(v.c_str());
  }

bool Ini::getB(const std::string& s, const std::string& k, bool def) const {
  auto v = low(get(s,k));
  if(v.empty()) return def;
  return v=="true" || v=="1" || v=="on";
  }
