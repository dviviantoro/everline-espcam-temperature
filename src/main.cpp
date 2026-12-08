#include <Arduino.h>
#include <WiFi.h>

#include "cam.h"
#include "camera_pins.h"
#include "config.h"
#include "mlx90614.h"
#include "selftest.h"
#include "serial_link.h"
#include "web_ui.h"

static IPAddress address;

static void startWifi() {
  if (strlen(WIFI_SSID) > 0) {
    Serial.printf("Connecting to %s", WIFI_SSID);
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
      delay(500);
      Serial.print('.');
    }
    Serial.println();
    if (WiFi.status() == WL_CONNECTED) {
      WiFi.setSleep(false);  // much smoother streaming
      address = WiFi.localIP();
      return;
    }
    Serial.println("Connection failed, starting access point instead.");
  }

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  address = WiFi.softAPIP();
  Serial.printf("Access point \"%s\", password \"%s\"\n", AP_SSID, AP_PASSWORD);
}

static void printHelp() {
  Serial.println("Commands: t=self-test  i=info  m=temperature  f=flash  c=color bars  r=reboot  h=help");
  Serial.printf("Preview:  http://%s/\n", address.toString().c_str());
}

static void toggleColorBars() {
  if (!camReady()) return;
  CamLock lock;
  sensor_t *sensor = esp_camera_sensor_get();
  bool on = !sensor->status.colorbar;
  sensor->set_colorbar(sensor, on);
  Serial.printf("Color bars %s\n", on ? "on" : "off");
}

static void printTemperature() {
  TempReading t;
  if (mlxRead(t)) {
    Serial.printf("Object %.2f C, ambient %.2f C\n", t.object, t.ambient);
  } else {
    Serial.println("MLX90614 not responding");
  }
}

void setup() {
  Serial.begin(SERIAL_BAUD);
  delay(1000);
  Serial.println("\nESP32-CAM test firmware");

  pinMode(STATUS_LED_PIN, OUTPUT);
  digitalWrite(STATUS_LED_PIN, HIGH);  // off

  camBegin();
  mlxBegin();
  printBoardInfo();
  runSelfTest();

  startWifi();
  if (webBegin()) {
    digitalWrite(STATUS_LED_PIN, LOW);  // on: web server is up
  } else {
    Serial.println("Web server failed to start");
  }
  printHelp();
}

void loop() {
  int command = Serial.read();
  if (command < 0) {
    delay(5);
    return;
  }
  if (serialLinkCommand(command)) return;  // browser viewer

  switch (command) {
    case 't': runSelfTest(); break;
    case 'i': printBoardInfo(); break;
    case 'm': printTemperature(); break;
    case 'f':
      camSetFlash(!camFlash());
      Serial.printf("Flash %s\n", camFlash() ? "on" : "off");
      break;
    case 'c': toggleColorBars(); break;
    case 'r': ESP.restart(); break;
    case 'h': printHelp(); break;
  }
}
