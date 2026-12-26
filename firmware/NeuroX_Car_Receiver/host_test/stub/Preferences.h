#pragma once
#include <map>
#include <string>
struct Preferences { static std::map<std::string, uint32_t> &m() { static std::map<std::string, uint32_t> x; return x; }
  bool begin(const char *, bool) { return true; } void end() {}
  uint32_t getUInt(const char *k, uint32_t d) { return m().count(k) ? m()[k] : d; } size_t putUInt(const char *k, uint32_t v) { m()[k] = v; return 4; } };
