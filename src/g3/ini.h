#pragma once

#include <map>
#include <string>

namespace g3 {

// The text settings of the game's Ini folder (ge3.ini, imagequality.ini): [Section] Key=Value, ';' comments.
// Sections and keys are kept in lower case. Values as written (without spaces at the ends).
class Ini {
  public:
    bool load(const std::string& file);
    bool empty() const { return data.empty(); }
    std::string get(const std::string& section, const std::string& key, const std::string& def = {}) const;
    float       getF(const std::string& section, const std::string& key, float def) const;
    int         getI(const std::string& section, const std::string& key, int def) const;
    bool        getB(const std::string& section, const std::string& key, bool def) const;
    const std::map<std::string,std::string>* section(const std::string& s) const;

  private:
    std::map<std::string,std::map<std::string,std::string>> data;
  };

}
