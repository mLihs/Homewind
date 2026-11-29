// Dyson cloud: e-mail code login and device list with the local MQTT credentials.
// Steps as in opendyson and libdyson-rest. /v2/authorize/iot-credentials is never called.
#pragma once
#include <string>
#include <vector>

namespace proto {

struct DysonDevice {
  std::string name, model, serial, type, variant, category, connectionCategory;
  std::string mqttType;    // mqttRootTopicLevel, the type that goes into the MQTT topic
  std::string credential;  // decrypted apPasswordHash; never shown, only its length
  std::string support;     // "ok", "experimentell", "nicht unterstuetzt", "kein MQTT", "Entschluesselung fehlgeschlagen"
};

// localBrokerCredentials (base64) -> apPasswordHash. Tolerates any padding and data after the JSON.
bool dysonDecryptCredential(const std::string& encryptedB64, std::string& credential);
const char* dysonSupport(const std::string& mqttType);

class DysonSession {
 public:
  ~DysonSession() { wipeSecrets(); }
  std::string country = "DE";
  std::string culture = "de-DE";
  std::string userAgent = "okhttp/4.12.0";
  int timeoutMs = 15000;

  // Asks Dyson to mail the code. Returns the HTTP status of the failing step, 200 on success.
  int requestCode(const std::string& email, std::string& err);
  int verify(const std::string& email, const std::string& code, const std::string& password, std::string& err);
  int manifest(std::vector<DysonDevice>& out, std::string& err);
  void wipeSecrets();

 private:
  std::string base() const;
  std::string challengeId_, token_;
  bool provisioned_ = false;
};

}  // namespace proto
