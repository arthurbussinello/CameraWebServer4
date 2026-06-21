// CameraWebServer4 - Optimized ESP32 OV2640 AI-THINKER with Watchdog
// Note: You MUST select "ESP32 Wrover" or a board WITH PSRAM in Tools menu!

#define CAMERA_MODEL_AI_THINKER

#include "esp_camera.h"
#include <WiFi.h>
#include "camera_pins.h"

#include "credentials.h"

// Watchdog
unsigned long lastStreamTime = 0;
int watchdogTimeout = 30000; // timeout ms for freeze detection
int rebootCount = 0;

void startCameraServer();

void setup() {
  Serial.begin(115200);

  // Wait for serial to be ready (prevents losing boot logs on some clones)
  delay(3000);
  Serial.println("=== Camera Web Server Starting ===");

  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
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
  config.grab_mode = CAMERA_GRAB_LATEST;
  config.fb_count = 1; // Default to 1 to reduce memory pressure

  if(psramFound()){
    config.frame_size = FRAMESIZE_SVGA; 
    config.jpeg_quality = 12;
    config.fb_count = 2;
    config.fb_location = CAMERA_FB_IN_PSRAM;
    Serial.println("PSRAM found, using 2 frame buffers");
  } else {
    config.frame_size = FRAMESIZE_CIF;  
    config.jpeg_quality = 12;
    config.fb_count = 1;
    config.fb_location = CAMERA_FB_IN_DRAM;
    Serial.println("No PSRAM, using CIF resolution");
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed: 0x%x\n", err);
    delay(1000);
    esp_restart(); // will reboot automatically
    return;
  }

  Serial.println("Camera ready!");

  sensor_t * s = esp_camera_sensor_get();
  if (s) {
    s->set_framesize(s, FRAMESIZE_SVGA);
    s->set_quality(s, 12);
    // Reduce contrast/brightness to save CPU
    s->set_contrast(s, 0);
    s->set_brightness(s, 0);
  }

  // Configure GPIO4 for flash LED (output)
  pinMode(GPIO_NUM_4, OUTPUT);
  digitalWrite(GPIO_NUM_4, LOW);

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password); // ssid and password defined in credentials.h
  WiFi.setSleep(false); // Important! Prevents WiFi from shutting down and stopping camera clock

  Serial.printf("Connecting to '%s'\n", ssid);

  unsigned long startConnect = millis();
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
    if (millis() - startConnect > 10000) {
      Serial.println("\nWiFi error. Restarting...");
      rebootCount++;
      esp_restart();
    }
  }

  Serial.printf("\nConnected! IP: %s\n", WiFi.localIP().toString().c_str());

  startCameraServer();

  lastStreamTime = millis();
  Serial.println("=== System ready ===");
}

void loop() {
  yield(); // Allow ESP tasks to run (watchdog/tasks)
}