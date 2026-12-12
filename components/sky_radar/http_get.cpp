#ifdef USE_ESP32

#include "http_get.h"

#include <algorithm>
#include <cstring>

#include "esphome/core/log.h"

#if CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
#include <esp_crt_bundle.h>
#endif

namespace esphome {
namespace sky_radar {

static const char *const TAG = "sky_radar.http";

HttpGet::HttpGet(const std::string &url, int timeout_ms) {
  esp_http_client_config_t cfg = {};
  cfg.url = url.c_str();
  cfg.method = HTTP_METHOD_GET;
  cfg.timeout_ms = timeout_ms;
  cfg.buffer_size = 1024;
  cfg.buffer_size_tx = 512;
  cfg.user_agent = "esphome-sky-radar/1.0 (+https://github.com/mryndak/esphome-sky-radar)";
  cfg.disable_auto_redirect = false;
  cfg.keep_alive_enable = false;
#if CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
  cfg.crt_bundle_attach = esp_crt_bundle_attach;
#endif
  client_ = esp_http_client_init(&cfg);
  if (client_ != nullptr) esp_http_client_set_header(client_, "Accept", "application/json");
}

HttpGet::~HttpGet() {
  if (client_ != nullptr) {
    if (opened_) esp_http_client_close(client_);
    esp_http_client_cleanup(client_);
  }
}

int HttpGet::open() {
  if (client_ == nullptr) return -1;
  // Follow up to 3 redirects manually (open/read does not do it for us).
  for (int hop = 0; hop < 4; hop++) {
    esp_err_t err = esp_http_client_open(client_, 0);
    if (err != ESP_OK) {
      ESP_LOGW(TAG, "open failed: %s", esp_err_to_name(err));
      return -static_cast<int>(err);
    }
    opened_ = true;
    if (esp_http_client_fetch_headers(client_) < 0 && !esp_http_client_is_chunked_response(client_)) {
      // Content length unknown and not chunked: still readable until close.
    }
    int status = esp_http_client_get_status_code(client_);
    if ((status == 301 || status == 302 || status == 307 || status == 308) && hop < 3) {
      esp_http_client_set_redirection(client_);
      esp_http_client_close(client_);
      opened_ = false;
      continue;
    }
    return status;
  }
  return -1;
}

bool HttpGet::fill_() {
  if (eof_ || !opened_) return false;
  int n = esp_http_client_read(client_, buf_, sizeof(buf_));
  if (n <= 0) {
    eof_ = true;
    return false;
  }
  len_ = n;
  pos_ = 0;
  return true;
}

int HttpGet::read() {
  if (pos_ >= len_ && !fill_()) return -1;
  return static_cast<unsigned char>(buf_[pos_++]);
}

size_t HttpGet::readBytes(char *out, size_t len) {
  size_t k = 0;
  while (k < len) {
    if (pos_ >= len_ && !fill_()) break;
    size_t take = std::min(len - k, static_cast<size_t>(len_ - pos_));
    memcpy(out + k, buf_ + pos_, take);
    pos_ += static_cast<int>(take);
    k += take;
  }
  return k;
}

}  // namespace sky_radar
}  // namespace esphome

#endif
