// Device side of httpPerform: esp_http_client with the CA bundle that ships in the ESP32 core.
#ifndef FANSETUP_HOST

#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <string.h>

#include "FsHttp.h"

namespace fansetup {

struct EspCtx {
  HttpSink* sink;
  bool statusSent;
};

static esp_err_t onEvent(esp_http_client_event_t* e) {
  EspCtx* ctx = (EspCtx*)e->user_data;
  switch (e->event_id) {
    case HTTP_EVENT_ON_HEADER:
      ctx->sink->header(e->header_key, e->header_value);
      break;
    case HTTP_EVENT_ON_DATA:
      if (!ctx->statusSent) {
        ctx->statusSent = true;
        ctx->sink->status(esp_http_client_get_status_code(e->client));
      }
      ctx->sink->data((const char*)e->data, (size_t)e->data_len);
      break;
    default:
      break;
  }
  return ESP_OK;
}

int httpPerform(const HttpRequest& req, HttpSink& sink) {
  if (strncmp(req.url, "https://", 8) != 0) return HTTP_NO_CONNECTION;  // never plain HTTP, whatever a server sends
  EspCtx ctx = {&sink, false};
  esp_http_client_config_t cfg = {};
  cfg.url = req.url;
  cfg.timeout_ms = req.timeoutMs;
  cfg.event_handler = onEvent;
  cfg.user_data = &ctx;
  cfg.buffer_size = 4096;     // long Set-Cookie and Location lines
  cfg.buffer_size_tx = 4096;  // long query strings and Cookie lines
  cfg.disable_auto_redirect = true;
  cfg.crt_bundle_attach = esp_crt_bundle_attach;  // certificates are checked, never skipped
  cfg.keep_alive_enable = false;
  cfg.max_authorization_retries = -1;  // a 401 is an answer for us, not a reason to resend the request

  esp_http_client_handle_t client = esp_http_client_init(&cfg);
  if (!client) return HTTP_NO_CONNECTION;

  esp_http_client_set_method(client, req.method[0] == 'P' ? HTTP_METHOD_POST : HTTP_METHOD_GET);
  for (size_t k = 0; k < req.headerCount; k++) {
    esp_http_client_set_header(client, req.headers[k].name, req.headers[k].value);
  }
  if (req.hasBody) esp_http_client_set_post_field(client, req.body ? req.body : "", (int)req.bodyLen);

  esp_err_t err = esp_http_client_perform(client);
  int result;
  const int code = esp_http_client_get_status_code(client);
  if (err == ESP_OK || code >= 100) {
    // With a status line we have an answer, even if esp_http_client reports an error afterwards
    // (it does for a 401 without WWW-Authenticate). A cut body is caught by the JSON checks.
    result = code;
  } else if (err == ESP_ERR_HTTP_CONNECT) {
    result = HTTP_NO_CONNECTION;
  } else {
    result = HTTP_TIMEOUT;  // no answer in time (the Xiaomi long poll ends this way)
  }
  esp_http_client_cleanup(client);
  return result;
}

}  // namespace fansetup

#endif  // !FANSETUP_HOST
