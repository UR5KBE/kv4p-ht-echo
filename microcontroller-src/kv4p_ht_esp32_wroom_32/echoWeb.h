#pragma once

#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <stdlib.h>
#include <math.h>

WebServer echoWebServer(80);
uint32_t echoRestartAt = 0;

float loadEchoFrequency() {
  const float defaultFrequency = hw.rfModuleType == RF_SA818_UHF
    ? 435.0f : KV4P_ECHO_FREQUENCY_MHZ;
  Preferences settings;
  if (!settings.begin("echo", true)) {
    _LOGW("Cannot read echo settings; using default frequency");
    return defaultFrequency;
  }
  float frequency = settings.getFloat("frequency", defaultFrequency);
  settings.end();
  if (!RadioModule::validFrequency(hw.rfModuleType, frequency)) {
    _LOGE("Stored echo frequency is outside the module range");
    return defaultFrequency;
  }
  return frequency;
}

bool validEchoWebHost() {
  return echoWebServer.hostHeader() == WiFi.softAPIP().toString();
}

void echoWebPage() {
  if (!validEchoWebHost()) {
    echoWebServer.send(403, "text/plain", "Invalid host");
    return;
  }
  String page =
    F("<!doctype html><html lang='uk'><head><meta charset='utf-8'>"
      "<meta name='viewport' content='width=device-width,initial-scale=1'>"
      "<title>KV4P Echo</title></head><body>"
      "<h1>KV4P Echo</h1><p>Задана частота: ");
  page += String(desiredState.freq_rx, 4);
  page += F(" МГц</p><p>Радіо: ");
  page += radioModuleStatus == RADIO_MODULE_FOUND && radioConfigReady()
    ? F("готове") : F("не готове: перевірте радіомодуль");
  page += F("</p><p>Відкрита мережа: будь-хто поблизу може змінити частоту.</p>"
            "<p>Використовуйте лише дозволену для автоматичної роботи частоту.</p>"
            "<form method='post' action='/frequency'>"
            "<label>Частота simplex, МГц <input name='frequency' type='number' "
            "step='0.0001' required></label> <button>Зберегти і перезапустити</button>"
            "</form></body></html>");
  echoWebServer.sendHeader("Cache-Control", "no-store");
  echoWebServer.send(200, "text/html; charset=utf-8", page);
}

void echoWebFrequency() {
  const String origin = "http://" + WiFi.softAPIP().toString();
  if (!validEchoWebHost() || echoWebServer.header("Origin") != origin) {
    echoWebServer.send(403, "text/plain", "Invalid origin");
    return;
  }
  if (echoRestartAt != 0 || mode != MODE_RX || !squelched ||
      echoRepeater.state() != SimplexEchoRepeater::IDLE ||
      radioModuleStatus != RADIO_MODULE_FOUND || !radioConfigReady()) {
    echoWebServer.send(409, "text/plain; charset=utf-8",
                       "Радіо зайняте або не готове. Повторіть пізніше.");
    return;
  }
  const String input = echoWebServer.arg("frequency");
  const char *start = input.c_str();
  char *end = nullptr;
  float frequency = strtof(start, &end);
  if (start == end || *end != '\0' ||
      !RadioModule::validFrequency(hw.rfModuleType, frequency)) {
    echoWebServer.send(400, "text/plain; charset=utf-8",
                       "Неприпустима частота для встановленого радіомодуля.");
    return;
  }
  frequency = roundf(frequency * 10000.0f) / 10000.0f;
  Preferences settings;
  if (!settings.begin("echo", false)) {
    _LOGE("Cannot open echo settings for writing");
    echoWebServer.send(500, "text/plain", "Settings storage unavailable");
    return;
  }
  size_t written = settings.putFloat("frequency", frequency);
  settings.end();
  if (written != sizeof(frequency)) {
    _LOGE("Cannot save echo frequency");
    echoWebServer.send(500, "text/plain", "Could not save frequency");
    return;
  }
  echoWebServer.send(200, "text/plain; charset=utf-8",
                     "Збережено. Пристрій перезапускається; підключіться знову.");
  echoRestartAt = millis() + 1000;
}

void echoWebSetup() {
  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP("KV4P-Echo")) {
    _LOGE("Cannot start echo Wi-Fi access point");
    return;
  }
  const char *headers[] = {"Origin"};
  echoWebServer.collectHeaders(headers, 1);
  echoWebServer.on("/", HTTP_GET, echoWebPage);
  echoWebServer.on("/frequency", HTTP_POST, echoWebFrequency);
  echoWebServer.onNotFound([] { echoWebServer.send(404, "text/plain", "Not found"); });
  echoWebServer.begin();
  _LOGI("Echo hotspot KV4P-Echo: http://192.168.4.1/");
}

void echoWebLoop() {
  echoWebServer.handleClient();
  if (echoRestartAt && (int32_t)(millis() - echoRestartAt) >= 0) ESP.restart();
}
