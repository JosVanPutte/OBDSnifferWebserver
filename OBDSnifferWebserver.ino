#include <WiFi.h>
#include <WiFiAP.h>
#include <ESPAsyncWebServer.h>
#include <ESP32-TWAI-CAN.hpp>
#include <time.h>
#include <ArduinoJson.h>
#include "storage.h"
#include "rootHtml.h"
#include "resetWiFiHtml.h"
#include "configHtml.h"
#include "testNumberHtml.h"
#include "testPieHtml.h"
#include "testBarHtml.h"
#include "testGraphHtml.h"
#include "monitorNumberHtml.h"
#include "monitorPieHtml.h"
#include "monitorBarHtml.h"
#include "monitorGraphHtml.h"

uint16_t PID;

#define BUILTIN 2
#define GREEN 26
#define BLUE 27

// non volatile ram
nvs_handle_t nvs;

String ssid = "";
String password = "";

void tryConnect() {
  String ap_mode = getNonVolatile(nvs, "ap_mode");
  ssid = getNonVolatile(nvs, "ssid");
  password = getNonVolatile(nvs, "password");
  if (ap_mode == "1" || ssid.isEmpty()) {
    digitalWrite(GREEN, HIGH);
    Serial.println("AP mode WiFi 'OBDSniffer'");
    if (!WiFi.softAP("OBDSniffer", "")) {
      Serial.println("Soft AP creation failed.");
    }
    IPAddress myIP = WiFi.softAPIP();
    Serial.print("OBDSniffer IP address: ");
    Serial.println(myIP);
  } else {
    WiFi.mode(WIFI_STA);
    Serial.print("Connecting to WiFi ssid ");
    Serial.print(ssid);
    Serial.print(" password ");
    Serial.println(password);
    WiFi.begin(ssid, password);
    for (int i=0; i<60; i++) {
      delay(1000);
      if (WiFi.status() == WL_CONNECTED) {
        break;
      }
      if (i == 30) {
        Serial.println(";");
      } else {
        Serial.print(".");
      }
    }
    bool connected = WiFi.status() == WL_CONNECTED;
    Serial.printf(".\n%sconnected to the WiFi.\n", connected ? "" : "NOT ");
    if (!connected) {
      // out in the car we need AP mode
      setNonVolatile(nvs, "ap_mode", "1");
      // start the AP right away so the CYD/phone can still connect this boot
      WiFi.mode(WIFI_AP);
      WiFi.softAP("OBDSniffer", "");
      Serial.print("OBDSniffer IP address: ");
      Serial.println(WiFi.softAPIP());
    } else {
      IPAddress myIP = WiFi.localIP();
      Serial.print("OBDSniffer IP address: ");
      Serial.println(myIP);
    }
  }
}
// Web server
AsyncWebServer OBDServer(80);

const size_t capacity = JSON_OBJECT_SIZE(14);
StaticJsonDocument<capacity> jsonConfig;
boolean jsonValid = false;

struct CANConfig {
    uint16_t reqId;
    uint8_t mode;
    int offset;
    int bits;
    float factor;
    float minValue;
    bool isByte;
    bool isInteger;
    bool isLittleEndian;
    int ms;
};

const char *getConfig(const char *id) {
  if (jsonValid && jsonConfig.containsKey(id)) {
    return (const char *)jsonConfig[id];
  }
  return "";
}
int getIntConfig(const char *id) {
  String val = getConfig(id);
  if (val.isEmpty()) {
    return 0;
  }
  return atoi(val.c_str());
}

float getFloatConfig(const char *id) {
  String val = getConfig(id);
  if (val.isEmpty()) {
    return 0;
  }
  return atof(val.c_str());
}

uint16_t getHexConfig(const char *id, uint16_t defaultVal) {
  String val = getConfig(id);
  val.trim();
  if (val.isEmpty()) {
    return defaultVal;
  }
  return (uint16_t)strtol(val.c_str(), NULL, 16);
}


void initConfig() {
    currentCfg.reqId = getHexConfig("req_id", 0x7DF);
    currentCfg.mode = (uint8_t)getHexConfig("mode", 0x01);
    currentCfg.offset = getIntConfig("offset");
    currentCfg.bits = getIntConfig("bits");
    currentCfg.factor = getFloatConfig("factor");
    currentCfg.minValue = getFloatConfig("min");

    const char* type = getConfig("datatype");
    currentCfg.isByte = (strcmp(type, "byte") == 0);
    currentCfg.isInteger = (strcmp(type, "integer") == 0);

    const char* endian = getConfig("endian");
    currentCfg.isLittleEndian = (strcmp(endian, "little") == 0);

    int ms = getIntConfig("ms");
    if (ms < 100) {
      ms = 500;
    }
    currentCfg.ms = ms;
} CANConfig currentCfg; // De actieve configuratie

StaticJsonDocument<1024> jsonConfig;
boolean jsonValid = false;

void config(AsyncWebServerRequest *request) {
  int pars = request->params();
  Serial.print("GOT HTTP_POST params =");
  Serial.println(pars);
  while (--pars >= 0) {
    const AsyncWebParameter *p = request->getParam(pars);
    Serial.printf("%s = %s\n", p->name().c_str(), p->value().c_str());
    jsonConfig[p->name().c_str()] = p->value().c_str();
  }

  jsonValid = true;

  String configStr;
  if (!serializeJson(jsonConfig, configStr)) {
    Serial.println("Failed to serialize");
  } else {
    Serial.println(configStr);
    setNonVolatile(nvs, "config", configStr.c_str());
    initConfig();
    PID = (uint16_t)strtol(getConfig("code"), NULL, 16);
    Serial.printf("label %s req_id 0x%X mode 0x%X PID %s = %d\n",
                  getConfig("name"), currentCfg.reqId, currentCfg.mode,
                  getConfig("code"), PID);
  }
  request->send(200, "text/html", (uint8_t *)rootHtml, strlen(rootHtml));
}

void wifi(AsyncWebServerRequest *request) {
  int pars = request->params();
  Serial.print("GOT HTTP_POST params =");
  Serial.println(pars);
  while(--pars >= 0) {
    const AsyncWebParameter *p = request->getParam(pars);
    Serial.printf("%s = %s\n", p->name().c_str(), p->value().c_str());
    setNonVolatile(nvs, p->name().c_str(), p->value().c_str());
  }
  request->send(200, "text/html", (uint8_t *)rootHtml, strlen(rootHtml));
}

// Can Frame
CanFrame CANFrame;
// protects CANFrame (written by CANReader task, read by web handler)
portMUX_TYPE frameMux = portMUX_INITIALIZER_UNLOCKED;

// get the 16 bits value at the byte offset
int16_t getInt16(const uint8_t *charPtr, bool isLittleEndian) {
    // We lezen expliciet byte 0 en byte 1
    uint16_t b0 = charPtr[0];
    uint16_t b1 = charPtr[1];
    uint16_t result;

    if (isLittleEndian) {
        // Little Endian: Byte 0 is de 'Least Significant Byte' (LSB)
        // Voorbeeld: [0xAA, 0xBB] wordt 0xBBAA
        result = (b1 << 8) | b0;
    } else {
        // Big Endian: Byte 0 is de 'Most Significant Byte' (MSB)
        // Voorbeeld: [0xAA, 0xBB] wordt 0xAABB
        result = (b0 << 8) | b1;
    }

    return (int16_t)result;
}
// Find the PID in the data of an OBD2 frame. OBD2 uses a 2-byte PID for Extended CAN frames, but 1 byte for Standard CAN frames
int16_t getPID(const CanFrame& frame)
{
  int8_t pidLengthInBytes = frame.extd ? 2 : 1;
  return (pidLengthInBytes == 1) ? frame.data[2] : getInt16(&frame.data[2], true);
}

struct RawLogEntry {
  uint32_t id;
  uint8_t dlc;
  uint8_t data[8];
};

const size_t RAW_LOG_SIZE = 24;
RawLogEntry rawLog[RAW_LOG_SIZE];
size_t rawLogHead = 0;
size_t rawLogCount = 0;
portMUX_TYPE rawLogMux = portMUX_INITIALIZER_UNLOCKED;

void logRawFrame(const CanFrame &f) {
  portENTER_CRITICAL(&rawLogMux);
  rawLog[rawLogHead].id = f.identifier;
  rawLog[rawLogHead].dlc = f.data_length_code;
  for (int i = 0; i < 8; i++) {
    rawLog[rawLogHead].data[i] = (i < f.data_length_code) ? f.data[i] : 0;
  }
  rawLogHead = (rawLogHead + 1) % RAW_LOG_SIZE;
  if (rawLogCount < RAW_LOG_SIZE) rawLogCount++;
  portEXIT_CRITICAL(&rawLogMux);
}

void CANReader(void *par) {
  uint32_t lastReq = 0;

  while (1) {
    uint32_t now = millis();
    uint32_t interval = currentCfg.ms > 0 ? (uint32_t)currentCfg.ms : 500;
    uint16_t reqId = currentCfg.reqId > 0 ? currentCfg.reqId : 0x7DF;
    uint8_t mode = currentCfg.mode > 0 ? currentCfg.mode : 0x01;
    uint16_t expectedRespId = reqId + 8; // bijv. 0x7DF -> 0x7E7/0x7E8, 0x7E4 -> 0x7EC

    // 1. Periodiek request sturen op basis van reqId, mode en PID
    if (now - lastReq >= interval) {
      lastReq = now;

      CanFrame req = {0};
      req.identifier = reqId;
      req.extd = 0;
      req.rtr = 0;
      req.data_length_code = 8;

      if (mode == 0x22) {
        // UDS ReadDataByIdentifier (2-byte ID in PID, bijv. 0x0105 -> 03 22 01 05)
        req.data[0] = 0x03;
        req.data[1] = 0x22;
        req.data[2] = (uint8_t)((PID >> 8) & 0xFF);
        req.data[3] = (uint8_t)(PID & 0xFF);
      } else {
        // Standaard OBD-II single-frame request (1-byte PID, bijv. 0x05 -> 02 01 05)
        req.data[0] = 0x02;
        req.data[1] = mode;
        req.data[2] = (uint8_t)(PID & 0xFF);
      }

      ESP32Can.writeFrame(req);
    }

    // 2. Binnenkomende frames lezen en verwerken
    CanFrame rxFrame;
    while (ESP32Can.readFrame(rxFrame)) {
      if (rxFrame.extd || rxFrame.data_length_code < 3) {
        continue;
      }

      // A. Single-frame antwoord (bijv. standaard OBD-II op 0x7E8)
      uint8_t pciType = rxFrame.data[0] & 0xF0;
      if (pciType == 0x00 && rxFrame.identifier >= 0x7E8 && rxFrame.identifier <= 0x7EF) {
		logRawFrame(rxFrame);
        uint8_t respService = rxFrame.data[1];
        uint8_t respPid = rxFrame.data[2];
        if (respService == (uint8_t)(mode + 0x40) && respPid == (uint8_t)(PID & 0xFF)) {
          digitalWrite(BLUE, HIGH);
          portENTER_CRITICAL(&frameMux);
          CANFrame = rxFrame;
          portEXIT_CRITICAL(&frameMux);
        }
      }
      // B. Multi-frame ISO-TP op verwachte response-ID (bijv. 0x7EC voor Kona BMS 0x7E4)
      else if (rxFrame.identifier == expectedRespId) {
        if (pciType == 0x10) {
          // First Frame: stuur Flow Control (Continue To Send) terug naar reqId
          CanFrame fc = {0};
          fc.identifier = reqId;
          fc.extd = 0;
          fc.rtr = 0;
          fc.data_length_code = 8;
          fc.data[0] = 0x30;
          fc.data[1] = 0x00;
          fc.data[2] = 0x00;
          ESP32Can.writeFrame(fc);
        } else if (pciType == 0x20) {
          // Consecutive Frame (0x21..0x2F): bewaar het frame met de gezochte byte
          // Pas 0x24 en offset aan op basis van je Serial-log op het voertuig
          if (rxFrame.data[0] == 0x24) {
            digitalWrite(BLUE, HIGH);
            portENTER_CRITICAL(&frameMux);
            CANFrame = rxFrame;
            portEXIT_CRITICAL(&frameMux);
          }
        }
      }
    }

    delay(1);
    digitalWrite(BLUE, LOW);
  }
}

float getCANValue() {
    digitalWrite(BUILTIN, HIGH);
   
    float finalValue = 0;

    // take a consistent snapshot of the frame
    CanFrame frame;
    portENTER_CRITICAL(&frameMux);
    frame = CANFrame;
    portEXIT_CRITICAL(&frameMux);

    // keep reads inside the 8 byte payload
    int offset = currentCfg.offset;
    if (offset < 0) offset = 0;
    if (offset > 6) offset = 6;

    if (currentCfg.isByte) {
        // --- BYTE LOGICA (Unsigned 8-bit + Min Value) ---
        uint8_t rawByte = frame.data[offset];
       
        if (currentCfg.bits < 8 && currentCfg.bits > 0) {
            rawByte &= (uint8_t)((1 << currentCfg.bits) - 1);
        }
       
        // Formule: (Raw + Min) * Factor
        finalValue = (float)(rawByte + currentCfg.minValue) * currentCfg.factor;

    } else {
        // --- WORD LOGICA (Signed 16-bit) ---
        // We gaan ervan uit dat getInt16 de endianness correct afhandelt
        int16_t rawWord = getInt16(&frame.data[offset], currentCfg.isLittleEndian);
       
        if (currentCfg.bits < 16 && currentCfg.bits > 0) {
            uint16_t mask = (uint16_t)((1 << currentCfg.bits) - 1);
            uint16_t signBit = 1 << (currentCfg.bits - 1);
            uint16_t maskedValue = (uint16_t)rawWord & mask;
           
            // Pas Sign Extension toe als het getal negatief moet zijn
            if (maskedValue & signBit) {
                rawWord = (int16_t)(maskedValue - (1 << currentCfg.bits));
            } else {
                rawWord = (int16_t)maskedValue;
            }
        }
       
        finalValue = (float)rawWord * currentCfg.factor;
    }

    if (currentCfg.isInteger) {
        finalValue = round(finalValue);
    }

    if (isnan(finalValue) || isinf(finalValue)) finalValue = 0; // keep the JSON valid
    digitalWrite(BUILTIN, LOW);
    return finalValue;
}

void setup() {
  Serial.begin(115200);
  nvs = initNvs();
  tryConnect();
  WiFi.setSleep(false); // power-save can make the SoftAP drop later requests
  pinMode(BUILTIN, OUTPUT);
  pinMode(GREEN, OUTPUT);
  pinMode(BLUE, OUTPUT);
  String saved = getNonVolatile(nvs, "config");
  if (!saved.isEmpty()) {
    Serial.println(saved);
    DeserializationError error = deserializeJson(jsonConfig, saved.c_str());
    if (error) {
      Serial.printf("failed to deserialize %s", saved.c_str());
    } else {
      jsonValid = true;
      Serial.println("deserialization OK");
      PID = (uint16_t)strtol(getConfig("code"), NULL, 16);
      initConfig();
      Serial.printf("label %s PID %s = %d\n", getConfig("name"),getConfig("code"), PID);
    }
  }

  // Web routes
  OBDServer.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(200, "text/html", (const uint8_t *)rootHtml, strlen_P(rootHtml));
  });
  OBDServer.on("/get-value", [](AsyncWebServerRequest *request) {
    float CANValue = getCANValue();
    int nrDecimals = strcmp("integer", getConfig("datatype")) ? 1 : 0;
    String json = "{\"waarde\": " + String(CANValue, nrDecimals) + "}";
    request->send(200, "application/json", json);
  });
  OBDServer.on("/help.html", HTTP_GET, [](AsyncWebServerRequest *request) {
  request->send(200, "text/html", (const uint8_t *)helpHtml, strlen_P(helpHtml));
  });
  OBDServer.on("/raw", HTTP_GET, [](AsyncWebServerRequest *request) {
	  String out = "<!DOCTYPE html><html><head><meta charset='UTF-8'><meta http-equiv='refresh' content='1'>"
				   "<style>body{font-family:monospace;padding:20px;}table{border-collapse:collapse;}td,th{border:1px solid #ccc;padding:6px 10px;}</style></head><body>"
				   "<h3>Laatste CAN frames</h3><table><tr><th>ID</th><th>Hex bytes</th><th>Dec bytes (0..7)</th></tr>";
	  portENTER_CRITICAL(&rawLogMux);
	  size_t count = rawLogCount;
	  size_t start = (rawLogHead + RAW_LOG_SIZE - count) % RAW_LOG_SIZE;
	  for (size_t i = 0; i < count; i++) {
		RawLogEntry e = rawLog[(start + i) % RAW_LOG_SIZE];
		out += "<tr><td>0x" + String(e.id, HEX) + "</td><td>";
		String decStr = "";
		for (int b = 0; b < e.dlc; b++) {
		  if (e.data[b] < 0x10) out += "0";
		  out += String(e.data[b], HEX) + " ";
		  decStr += String(b) + ":" + String(e.data[b]) + " ";
		}
		out += "</td><td>" + decStr + "</td></tr>";
	  }
	  portEXIT_CRITICAL(&rawLogMux);

	  out += "</table></body></html>";
	  request->send(200, "text/html", out);
  });
  OBDServer.on("/reset-wifi.html", [](AsyncWebServerRequest *request) {
    int pars = request->params();
    Serial.print("configuratie GOT params =");
    Serial.println(pars);
    String wifiPage = "/wifi.html";
    if (!ssid.isEmpty()) {
      wifiPage.concat( "?ssid=");
      wifiPage.concat(ssid);
      wifiPage.concat("&password=");
      wifiPage.concat(password);
      wifiPage.concat("&ap_mode=");
      wifiPage.concat(getNonVolatile(nvs, "ap_mode"));
      wifiPage.concat("&swap_mode=");
      wifiPage.concat(getNonVolatile(nvs, "swap_mode"));
       while(--pars >= 0) {
        const AsyncWebParameter *p = request->getParam(pars);
        Serial.printf("%s = %s\n", p->name().c_str(), p->value().c_str());
        wifiPage.concat("&");
        wifiPage.concat(p->name());
        wifiPage.concat("=");
        wifiPage.concat(p->value());
      }
    }
    Serial.println(wifiPage);
    request->redirect(wifiPage);
  });
  OBDServer.on("/wifi.html", [](AsyncWebServerRequest *request) {
    request->send(200, "text/html", (const uint8_t *)resetWiFiHtml, strlen_P(resetWiFiHtml));
  });
  OBDServer.on("/configuratie.html", [](AsyncWebServerRequest *request) {
    int pars = request->params();
    Serial.print("configuratie GOT params =");
    Serial.println(pars);
    if (!strlen(getConfig("viz_type"))) {
      request->send(200, "text/html", (uint8_t *)configHtml, strlen(configHtml));
    } else {
      char buf[10];
      String configPage = "/config.html?name=";
      configPage.concat(getConfig("name"));
	  configPage.concat("&req_id=");
      configPage.concat(getConfig("req_id"));
      configPage.concat("&mode=");
      configPage.concat(getConfig("mode"));
      configPage.concat("&code=");
      configPage.concat(getConfig("code"));
      configPage.concat("&offset=");
      configPage.concat(getConfig("offset"));
      configPage.concat("&number=");
      configPage.concat(getConfig("number"));
      configPage.concat("&datatype=");
      configPage.concat(getConfig("datatype"));
      configPage.concat("&endian=");
      configPage.concat(getConfig("endian"));
      configPage.concat("&max_value=");
      configPage.concat(getConfig("max_value"));
      configPage.concat("&min=");
      configPage.concat(getConfig("min"));
      configPage.concat("&factor=");
      configPage.concat(getConfig("factor"));
      configPage.concat("&viz_type=");
      configPage.concat(getConfig("viz_type"));
      configPage.concat("&bits=");
      configPage.concat(getConfig("bits"));
      configPage.concat("&ms=");
      itoa(currentCfg.ms, buf, 10);
      configPage.concat(buf);
      while(--pars >= 0) {
        const AsyncWebParameter *p = request->getParam(pars);
        Serial.printf("%s = %s\n", p->name().c_str(), p->value().c_str());
        configPage.concat("&");
        configPage.concat(p->name());
        configPage.concat("=");
        configPage.concat(p->value());
      }
      request->redirect(configPage);
    }
  });
  OBDServer.on("/config.html", [](AsyncWebServerRequest *request) {
      int pars = request->params();
      Serial.print("config GOT params =");
      Serial.println(pars);
      request->send(200, "text/html", (const uint8_t *)configHtml, strlen_P(configHtml));
  });
  OBDServer.on("/visualisation.html", [](AsyncWebServerRequest *request) {
    if (!strlen(getConfig("viz_type"))) {
      request->send(200, "text/html", (const uint8_t *)configHtml, strlen_P(configHtml));
    } else {
      String testingPage = "/visualisation";
      testingPage.concat(getConfig("viz_type"));
      testingPage.concat(".html?label=");
      testingPage.concat(getConfig("name"));
      testingPage.concat("&max=");
      testingPage.concat(getConfig("max_value"));
      testingPage.concat("&min=");
      testingPage.concat(getConfig("min"));
      Serial.println(testingPage);
      request->redirect(testingPage);
    }
  });
  OBDServer.on("/test.html", [](AsyncWebServerRequest *request) {
    if (!strlen(getConfig("viz_type"))) {
      request->send(200, "text/html", (const uint8_t *)configHtml, strlen_P(configHtml));
    } else {
      String testingPage = "/test";
      testingPage.concat(getConfig("viz_type"));
      testingPage.concat(".html?label=");
      testingPage.concat(getConfig("name"));
      testingPage.concat("&max=");
      testingPage.concat(getConfig("max_value"));
      testingPage.concat("&min=");
      testingPage.concat(getConfig("min"));
      Serial.println(testingPage);
      request->redirect(testingPage);
    }
  });
  OBDServer.on("/testnumber.html", [](AsyncWebServerRequest *request) {
    int pars = request->params();
    Serial.print("testNumber GOT params =");
    Serial.println(pars);
    while(--pars >= 0) {
      const AsyncWebParameter *p = request->getParam(pars);
      Serial.printf("%s = %s\n", p->name().c_str(), p->value().c_str());
    }
    request->send(200, "text/html", (const uint8_t *)testNumberHtml, strlen_P(testNumberHtml));
  });
  OBDServer.on("/testpie.html", [](AsyncWebServerRequest *request) {
    int pars = request->params();
    Serial.print("GOT params =");
    Serial.println(pars);
    while(--pars >= 0) {
      const AsyncWebParameter *p = request->getParam(pars);
      Serial.printf("%s = %s\n", p->name().c_str(), p->value().c_str());
    }
    request->send(200, "text/html", (const uint8_t *)testPieHtml, strlen_P(testPieHtml));
  });
  OBDServer.on("/testbar.html", [](AsyncWebServerRequest *request) {
    int pars = request->params();
    Serial.print("GOT params =");
    Serial.println(pars);
    while(--pars >= 0) {
      const AsyncWebParameter *p = request->getParam(pars);
      Serial.printf("%s = %s\n", p->name().c_str(), p->value().c_str());
    }
    request->send(200, "text/html", (const uint8_t *)testBarHtml, strlen_P(testBarHtml));
  });
  OBDServer.on("/testgraph.html", [](AsyncWebServerRequest *request) {
    int pars = request->params();
    Serial.print("GOT params =");
    Serial.println(pars);
    while(--pars >= 0) {
      const AsyncWebParameter *p = request->getParam(pars);
      Serial.printf("%s = %s\n", p->name().c_str(), p->value().c_str());
    }
    request->send(200, "text/html", (const uint8_t *)testGraphHtml, strlen_P(testGraphHtml));
  });
  OBDServer.on("/monitor.html", [](AsyncWebServerRequest *request) {
    if (!strlen(getConfig("viz_type"))) {
      request->send(404, "text/plain", "No value configured");
    } else {
      String testingPage = "/monitor";
      testingPage.concat(getConfig("viz_type"));
      testingPage.concat(".html?label=");
      testingPage.concat(getConfig("name"));
      testingPage.concat("&max=");
      testingPage.concat(getConfig("max_value"));
      testingPage.concat("&min=");
      testingPage.concat(getConfig("min"));
      testingPage.concat("&ms=");
      testingPage.concat(getConfig("ms"));
      Serial.println(testingPage);
      request->redirect(testingPage);
    }
  });
  OBDServer.on("/monitornumber.html", [](AsyncWebServerRequest *request) {
    int pars = request->params();
    Serial.print("GOT params =");
    Serial.println(pars);
    while(--pars >= 0) {
      const AsyncWebParameter *p = request->getParam(pars);
      Serial.printf("%s = %s\n", p->name().c_str(), p->value().c_str());
    }
    request->send(200, "text/html", (const uint8_t *)monitorNumberHtml, strlen_P(monitorNumberHtml));
  });
  OBDServer.on("/monitorpie.html", [](AsyncWebServerRequest *request) {
    int pars = request->params();
    Serial.print("GOT params =");
    Serial.println(pars);
    while(--pars >= 0) {
      const AsyncWebParameter *p = request->getParam(pars);
      Serial.printf("%s = %s\n", p->name().c_str(), p->value().c_str());
    }
    request->send(200, "text/html", (const uint8_t *)monitorPieHtml, strlen_P(monitorPieHtml));
  });
  OBDServer.on("/monitorbar.html", [](AsyncWebServerRequest *request) {
    int pars = request->params();
    Serial.print("GOT params =");
    Serial.println(pars);
    while(--pars >= 0) {
      const AsyncWebParameter *p = request->getParam(pars);
      Serial.printf("%s = %s\n", p->name().c_str(), p->value().c_str());
    }
    request->send(200, "text/html", (const uint8_t *)monitorBarHtml, strlen_P(monitorBarHtml));
  });
  OBDServer.on("/monitorgraph.html", [](AsyncWebServerRequest *request) {
    int pars = request->params();
    Serial.print("GOT params =");
    Serial.println(pars);
    while(--pars >= 0) {
      const AsyncWebParameter *p = request->getParam(pars);
      Serial.printf("%s = %s\n", p->name().c_str(), p->value().c_str());
    }
    request->send(200, "text/html", (const uint8_t *)monitorGraphHtml, strlen_P(monitorGraphHtml));
  });
  OBDServer.on("/config", HTTP_POST, config);
  OBDServer.on("/wifi", HTTP_POST, wifi);
  OBDServer.onNotFound([](AsyncWebServerRequest *request) {
    request->send(404, "text/plain", "Not found");
  });
  OBDServer.begin();
  Serial.println("Web server started. Open the IP in your browser.");
  // In setup(): accepteer 11-bit standaard frames rond 0x7E8 (of gebruik TWAI_FILTER_CONFIG_ACCEPT_ALL)
  twai_filter_config_t canFilter = TWAI_FILTER_CONFIG_ACCEPT_ALL(); 
  int canL = 4;
  int canH = 5;
  if (!strcmp("1", getNonVolatile(nvs, "swap_mode").c_str())) {
    Serial.println("CAN H and L swapped");
    canH = 4;
    canL = 5;
  }
  while (!ESP32Can.begin(TWAI_SPEED_500KBPS, canL, canH, 16, 16, &canFilter)) {
    Serial.println("CAN bus init failed");
    delay(5000);
  }
  TaskHandle_t Task0;
  xTaskCreatePinnedToCore(CANReader, "CANReader",  10000, NULL, 0,  &Task0, 0); 
  Serial.println("CAN bus started!");
}


void loop() {
  delay(1);
}
