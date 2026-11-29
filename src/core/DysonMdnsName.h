/**
 * @file DysonMdnsName.h
 * @brief Arduino-free match of a Dyson mDNS instance name against a stored serial
 *
 * Refactoring/DYSON_MDNS_SETUP.md §3: a Dyson announces `_dyson_mqtt._tcp` as
 * `<prefix>_<serial>`, e.g. `438_K3G-EU-PNA4034A`. The prefix is not the topic
 * product type and is ignored. Shared by DysonLocator and
 * tests/dyson_mdns_name_test.cpp.
 */

#ifndef HOMEWIND_DYSON_MDNS_NAME_H
#define HOMEWIND_DYSON_MDNS_NAME_H

namespace hw {

inline char dysonAsciiUpper(char c) {
  return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
}

inline bool dysonSerialChar(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
}

// True if `instance` is `<prefix>_<serial>` and its serial equals `serial`
// (ASCII case-insensitive, as DNS names are).
inline bool dysonInstanceMatches(const char* instance, const char* serial) {
  if (!instance || !serial || !serial[0]) return false;
  const char* sep = instance;
  while (*sep && *sep != '_') ++sep;
  if (*sep != '_' || sep == instance) return false;
  const char* p = sep + 1;
  const char* s = serial;
  for (; *p && *s; ++p, ++s) {
    if (!dysonSerialChar(*p) || dysonAsciiUpper(*p) != dysonAsciiUpper(*s)) return false;
  }
  return *p == '\0' && *s == '\0';
}

}  // namespace hw

#endif  // HOMEWIND_DYSON_MDNS_NAME_H
