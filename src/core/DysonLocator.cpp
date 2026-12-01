#include "../app/Config.h"

#if HW_ENABLE_FANS && HW_ENABLE_FAN_DYSON

#include "DysonLocator.h"

#include <Arduino.h>
#include <atomic>
#include <string.h>
#include <WiFi.h>
#include <lwip/dns.h>
#include <lwip/tcpip.h>
#include <mdns.h>

#include "DebugLog.h"
#include "DysonFanBlob.h"
#include "DysonMdnsName.h"

namespace {

enum class Phase : uint8_t { IDLE, MDNS, DNS };
enum : uint8_t { DNS_PENDING, DNS_FOUND, DNS_FAILED };

constexpr uint32_t kMdnsTimeoutMs = 1500;  // results come only at the end; the query is repeated after 1 s
constexpr uint32_t kDnsTimeoutMs = 2000;  // the router answers its own DHCP names in milliseconds
constexpr size_t kMdnsMaxResults = 8;
constexpr uint8_t kMdnsRounds = 2;  // multicast gets lost on Wi-Fi bridges/repeaters

Phase s_phase = Phase::IDLE;
char s_serial[hw::kDysonSerialMax];
mdns_search_once_t* s_search = nullptr;
uint8_t s_mdnsRound = 0;
uint32_t s_dnsStartMs = 0;
// Written by the lwIP callback in the tcpip thread.
std::atomic<uint8_t> s_dnsState{DNS_PENDING};
std::atomic<uint32_t> s_dnsIp{0};
std::atomic<uint32_t> s_dnsGen{0};

void onDnsFound(const char*, const ip_addr_t* addr, void* arg) {
  if (reinterpret_cast<uintptr_t>(arg) != s_dnsGen.load()) return;  // lookup already given up
  if (addr && IP_IS_V4(addr)) {
    s_dnsIp = ip4_addr_get_u32(ip_2_ip4(addr));
    s_dnsState = DNS_FOUND;
  } else {
    s_dnsState = DNS_FAILED;
  }
}

void startDns() {
  s_phase = Phase::DNS;
  s_dnsStartMs = millis();
  s_dnsState = DNS_PENDING;
  const uintptr_t gen = s_dnsGen.fetch_add(1) + 1;
  ip_addr_t addr;
  LOCK_TCPIP_CORE();
  const err_t err = dns_gethostbyname(s_serial, &addr, onDnsFound, reinterpret_cast<void*>(gen));
  UNLOCK_TCPIP_CORE();
  if (err == ERR_OK && IP_IS_V4(&addr)) {
    s_dnsIp = ip4_addr_get_u32(ip_2_ip4(&addr));
    s_dnsState = DNS_FOUND;
  } else if (err != ERR_INPROGRESS) {
    s_dnsState = DNS_FAILED;
  }
}

bool startMdns() {
  s_search = mdns_query_async_new(nullptr, "_dyson_mqtt", "_tcp", MDNS_TYPE_PTR, kMdnsTimeoutMs,
                                  kMdnsMaxResults, nullptr);
  if (!s_search) return false;
  s_mdnsRound++;
  s_phase = Phase::MDNS;
  return true;
}

// Some providers answer unknown names with a public address; the check would send the password there.
bool inStationSubnet(uint32_t ip) {
  const uint32_t mask = static_cast<uint32_t>(WiFi.subnetMask());
  return ip && mask && ((ip ^ static_cast<uint32_t>(WiFi.localIP())) & mask) == 0;
}

// Returns the IPv4 in the station's subnet of the result announcing `s_serial`, 0 if none.
uint32_t mdnsMatch(const mdns_result_t* results) {
  for (const mdns_result_t* r = results; r; r = r->next) {
    if (!hw::dysonInstanceMatches(r->instance_name, s_serial)) continue;
    for (const mdns_ip_addr_t* a = r->addr; a; a = a->next) {
      if (a->addr.type == ESP_IPADDR_TYPE_V4 && inStationSubnet(a->addr.u_addr.ip4.addr)) return a->addr.u_addr.ip4.addr;
    }
  }
  return 0;
}

}  // namespace

namespace DysonLocator {

bool busy() {
  return s_phase != Phase::IDLE;
}

bool start(const char* serial) {
  if (busy() || !serial || !serial[0]) return false;
  strncpy(s_serial, serial, sizeof(s_serial) - 1);
  s_serial[sizeof(s_serial) - 1] = '\0';
  s_mdnsRound = 0;
  startDns();
  return true;
}

Result poll(IPAddress& ip) {
  switch (s_phase) {
    case Phase::IDLE:
      return Result::NOT_FOUND;
    case Phase::MDNS: {
      mdns_result_t* results = nullptr;
      if (!mdns_query_async_get_results(s_search, 0, &results, nullptr)) return Result::BUSY;
      const uint32_t found = mdnsMatch(results);
      if (results) mdns_query_results_free(results);
      mdns_query_async_delete(s_search);
      s_search = nullptr;
      if (found) {
        ip = IPAddress(found);
        s_phase = Phase::IDLE;
        HW_DEBUG_PRINTF("[Fans] Dyson %s found via mDNS: %s\n", s_serial, ip.toString().c_str());
        return Result::FOUND;
      }
      if (s_mdnsRound < kMdnsRounds && startMdns()) return Result::BUSY;
      s_phase = Phase::IDLE;
      HW_DEBUG_PRINTF("[Fans] Dyson %s not found (DNS, mDNS)\n", s_serial);
      return Result::NOT_FOUND;
    }
    case Phase::DNS: {
      const uint8_t state = s_dnsState.load();
      if (state == DNS_FOUND && inStationSubnet(s_dnsIp.load())) {
        ip = IPAddress(s_dnsIp.load());
        s_phase = Phase::IDLE;
        HW_DEBUG_PRINTF("[Fans] Dyson %s found via DNS: %s\n", s_serial, ip.toString().c_str());
        return Result::FOUND;
      }
      if (state != DNS_PENDING || millis() - s_dnsStartMs >= kDnsTimeoutMs) {
        s_dnsGen.fetch_add(1);
        if (startMdns()) return Result::BUSY;
        s_phase = Phase::IDLE;
        HW_DEBUG_PRINTF("[Fans] Dyson %s not found (DNS, mDNS)\n", s_serial);
        return Result::NOT_FOUND;
      }
      return Result::BUSY;
    }
  }
  return Result::NOT_FOUND;
}

}  // namespace DysonLocator

#endif
