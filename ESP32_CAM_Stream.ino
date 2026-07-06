/*
  ESP32-CAM Continuous MJPEG Streaming Server
  --------------------------------------------
  - Connects to WiFi
  - Streams camera frames as fast as possible over HTTP as MJPEG
    (multipart/x-mixed-replace) at:  http://<ESP32-IP>/stream
  - Listens for single-character MODE commands from Arduino Uno
    over hardware Serial (U0R/U0T), and adjusts frame size / JPEG
    quality based on the received mode.

  Board: AI-Thinker ESP32-CAM
  Tools > Board > ESP32 Arduino > AI Thinker ESP32-CAM

  IMPORTANT:
  - GPIO0 must be disconnected from GND for normal (non-flashing) run.
  - After boot, U0R/U0T (used for flashing) are reused here for
    runtime communication with the Uno. This is normal and safe as
    long as GPIO0 is left floating/high during normal operation.
*/

#include "esp_camera.h"
#include <WiFi.h>
#include <WebServer.h>

// ---------- USER CONFIG ----------
const char* WIFI_SSID     = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
// ----------------------------------

// AI-Thinker ESP32-CAM pin map
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

WebServer server(80);

// Current operating mode (changed by Uno over serial)
// '1' = Normal, '2' = High-Res, '3' = Low-Latency/Fast, etc. Extend as needed.
char currentMode = '1';

// MJPEG multipart boundary
static const char* STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=frame";
static const char* STREAM_BOUNDARY     = "\r\n--frame\r\n";
static const char* STREAM_PART_HEADER  = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

void applyModeSettings(char mode) {
  sensor_t* s = esp_camera_sensor_get();
  if (!s) return;

  switch (mode) {
    case '2': // High resolution, better quality (slower)
      s->set_framesize(s, FRAMESIZE_SVGA);   // 800x600
      s->set_quality(s, 10);                 // lower number = higher quality
      break;

    case '3': // Fast / low-latency (smaller frames, more fps)
      s->set_framesize(s, FRAMESIZE_QVGA);   // 320x240
      s->set_quality(s, 15);
      break;

    case '1': // Normal / balanced (default)
    default:
      s->set_framesize(s, FRAMESIZE_VGA);    // 640x480
      s->set_quality(s, 12);
      break;
  }
}

void handleModeCommand() {
  // Check if Uno sent a mode command over Serial
  if (Serial.available() > 0) {
    char c = Serial.read();

    // Accept only expected mode characters, ignore noise/newlines
    if (c == '1' || c == '2' || c == '3') {
      if (c != currentMode) {
        currentMode = c;
        applyModeSettings(currentMode);
        Serial.print("MODE_ACK:");
        Serial.println(currentMode);
      }
    }
  }
}

// Streams frames continuously, as fast as the camera + network allow
void handleStream() {
  WiFiClient client = server.client();

  String response = "HTTP/1.1 200 OK\r\n";
  response += "Content-Type: ";
  response += STREAM_CONTENT_TYPE;
  response += "\r\n\r\n";
  server.sendContent(response);

  while (client.connected()) {
    // Check for mode-switch commands from Uno between frames
    handleModeCommand();

    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) {
      delay(10);
      continue;
    }

    char partHeader[64];
    size_t headerLen = snprintf(partHeader, sizeof(partHeader), STREAM_PART_HEADER, fb->len);

    client.print(STREAM_BOUNDARY);
    client.write((const uint8_t*)partHeader, headerLen);
    client.write(fb->buf, fb->len);

    esp_camera_fb_return(fb);

    if (!client.connected()) break;
    // No delay here - send frames as fast as possible (max speed)
  }
}

void handleRoot() {
  String html = "<html><body><h2>ESP32-CAM Stream</h2>";
  html += "<img src=\"/stream\" style=\"width:100%;max-width:640px;\">";
  html += "</body></html>";
  server.send(200, "text/html", html);
}

void setupCamera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sscb_sda = SIOD_GPIO_NUM;
  config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;

  if (psramFound()) {
    config.frame_size = FRAMESIZE_VGA;
    config.jpeg_quality = 12;
    config.fb_count = 2;         // double buffer for smoother continuous capture
  } else {
    config.frame_size = FRAMESIZE_QVGA;
    config.jpeg_quality = 15;
    config.fb_count = 1;
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed with error 0x%x\n", err);
    delay(1000);
    ESP.restart();
  }
}

void setupWiFi() {
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
    Serial.print(".");
  }
  Serial.println();
  Serial.print("Connected. IP address: ");
  Serial.println(WiFi.localIP());
}

void setup() {
  Serial.begin(115200);
  Serial.setDebugOutput(false); // keep serial clean for mode-command parsing
  delay(500);

  setupCamera();
  applyModeSettings(currentMode);
  setupWiFi();

  server.on("/", HTTP_GET, handleRoot);
  server.on("/stream", HTTP_GET, handleStream);
  server.begin();

  Serial.println("READY");
}

void loop() {
  server.handleClient();
  handleModeCommand();
}
