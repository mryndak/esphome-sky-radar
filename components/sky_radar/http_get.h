#pragma once
// Minimal streaming HTTP(S) GET on top of esp_http_client, usable as an ArduinoJson reader.
// Runs in the component's own FreeRTOS task, never on the ESPHome main loop.

#ifdef USE_ESP32

#include <esp_http_client.h>

#include <cstddef>
#include <string>

namespace esphome {
namespace sky_radar {

class HttpGet {
 public:
  explicit HttpGet(const std::string &url, int timeout_ms = 12000);
  ~HttpGet();
  HttpGet(const HttpGet &) = delete;
  HttpGet &operator=(const HttpGet &) = delete;

  /// Send the request and read the headers. Returns the HTTP status, or a negative esp_err_t.
  int open();
  // ArduinoJson reader interface.
  int read();
  size_t readBytes(char *buf, size_t len);

 private:
  bool fill_();
  esp_http_client_handle_t client_{nullptr};
  bool opened_{false};
  char buf_[512];
  int len_{0}, pos_{0};
  bool eof_{false};
};

}  // namespace sky_radar
}  // namespace esphome

#endif
