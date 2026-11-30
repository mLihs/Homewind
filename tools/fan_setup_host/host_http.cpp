// Host-test stand-in for esp_http_client: plain HTTP to the fake cloud on 127.0.0.1.
// The real host name travels in the Host header, so the fake can route by it.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <string>

#include "FsHttp.h"

namespace fansetup {

static bool sendAll(int fd, const std::string& s) {
  size_t off = 0;
  while (off < s.size()) {
    ssize_t n = send(fd, s.data() + off, s.size() - off, 0);
    if (n <= 0) return false;
    off += (size_t)n;
  }
  return true;
}

int httpPerform(const HttpRequest& req, HttpSink& sink) {
  Fixed<128> host;
  Fixed<4096> rest;
  if (!splitUrl(req.url, host, rest)) return HTTP_NO_CONNECTION;
  if (strncmp(req.url, "https://", 8) != 0) return HTTP_NO_CONNECTION;  // the device only speaks TLS
  const char* port = getenv("FANSETUP_FAKE_PORT");
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in addr = {};
  addr.sin_family = AF_INET;
  addr.sin_port = htons((uint16_t)atoi(port ? port : "18080"));
  inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
  timeval tv = {req.timeoutMs / 1000, (req.timeoutMs % 1000) * 1000};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  if (connect(fd, (sockaddr*)&addr, sizeof addr) != 0) {
    close(fd);
    return HTTP_NO_CONNECTION;
  }
  std::string out = std::string(req.method) + " " + rest.c_str() + " HTTP/1.1\r\nHost: " + host.c_str() + "\r\nConnection: close\r\n";
  for (size_t k = 0; k < req.headerCount; k++) out += std::string(req.headers[k].name) + ": " + req.headers[k].value + "\r\n";
  if (req.hasBody || req.method[0] == 'P') out += "Content-Length: " + std::to_string(req.bodyLen) + "\r\n";
  out += "\r\n";
  if (req.body) out.append(req.body, req.bodyLen);
  if (!sendAll(fd, out)) {
    close(fd);
    return HTTP_NO_CONNECTION;
  }

  // Tiny reads on purpose: the streaming decoders must cope with any chunking.
  std::string head;
  char buf[37];
  size_t bodyStart = std::string::npos;
  while (bodyStart == std::string::npos) {
    ssize_t n = recv(fd, buf, sizeof buf, 0);
    if (n <= 0) {
      close(fd);
      return n == 0 ? HTTP_NO_CONNECTION : HTTP_TIMEOUT;
    }
    head.append(buf, (size_t)n);
    bodyStart = head.find("\r\n\r\n");
  }
  std::string firstBody = head.substr(bodyStart + 4);
  head.resize(bodyStart);
  int status = atoi(head.c_str() + 9);
  size_t pos = head.find("\r\n");
  while (pos != std::string::npos) {
    size_t next = head.find("\r\n", pos + 2);
    std::string line = head.substr(pos + 2, next == std::string::npos ? std::string::npos : next - pos - 2);
    size_t colon = line.find(':');
    if (colon != std::string::npos) {
      size_t v = colon + 1;
      while (v < line.size() && line[v] == ' ') v++;
      sink.header(line.substr(0, colon).c_str(), line.substr(v).c_str());
    }
    pos = next;
  }
  bool statusSent = false;
  if (!firstBody.empty()) {
    sink.status(status);
    statusSent = true;
    sink.data(firstBody.data(), firstBody.size());
  }
  for (;;) {
    ssize_t n = recv(fd, buf, sizeof buf, 0);
    if (n < 0) {
      close(fd);
      return HTTP_TIMEOUT;
    }
    if (n == 0) break;
    if (!statusSent) {
      sink.status(status);
      statusSent = true;
    }
    sink.data(buf, (size_t)n);
  }
  close(fd);
  return status;
}

}  // namespace fansetup
