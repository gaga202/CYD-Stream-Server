#include "HomeAssistant.h"
#include "MqttClient.h"
#include "Util.h"
#include <WiFi.h>

namespace
{
  MqttClient mqtt;

  String base;                 // eigener Topic, z.B. "cyd-stream"
  String nodeId;               // eindeutige Geräte-ID, z.B. "cyd_stream_6d17e0"
  String deviceJson;           // "dev"-Block der Discovery-Nachrichten
  String devName;
  String ipAddr;

  // Discovery wird Nachricht für Nachricht gesendet, sobald Platz im Puffer ist
  int  discoveryNext = -1;     // -1 = nichts zu senden
  bool subscribed = false;

  String   lastState;          // zuletzt gesendeter Zustand
  uint32_t lastStateMs = 0;
  bool     stateDirty = false;   // lastState ist neu und muss gesendet werden
  bool     forceState = true;    // Zustand neu aufbauen und senden (nach Verbindung/Discovery)
  const uint32_t STATE_REFRESH_MS = 60000;   // WLAN-Signal, Laufzeit: spätestens jede Minute

  HaCmd cmdQueue[8];
  int   cmdHead = 0, cmdTail = 0;

  // Auswahl "Musikordner"
  std::vector<String> folders = { "/" };
  bool   folderConfigDirty = false;      // Liste geändert: Discovery der Auswahl neu senden
  String requestedFolder;
  const size_t MAX_OPTIONS_BYTES = 1200;

  void pushCmd(HaCmd c)
  {
    int next = (cmdHead + 1) % 8;
    if (next == cmdTail) return;
    cmdQueue[cmdHead] = c;
    cmdHead = next;
  }

  bool isOn(String p)
  {
    p.trim();
    p.toUpperCase();
    return p == "ON" || p == "1" || p == "TRUE";
  }

  // --------------------------------------------------------------------------
  //  Entitäten
  // --------------------------------------------------------------------------

  struct Entity
  {
    const char *component;     // sensor, switch, button
    const char *object;        // Objekt-ID
    const char *name;          // Anzeigename in Home Assistant
    const char *extra;         // weitere JSON-Felder (ohne führendes Komma)
  };

  const Entity ENTITIES[] = {
    { "sensor", "title",      "Titel",          "\"val_tpl\":\"{{ value_json.title }}\",\"ic\":\"mdi:music\"" },
    { "sensor", "artist",     "Interpret",      "\"val_tpl\":\"{{ value_json.artist }}\",\"ic\":\"mdi:account-music\"" },
    { "sensor", "track",      "Stück",          "\"val_tpl\":\"{{ value_json.track }}\",\"ic\":\"mdi:playlist-music\"" },
    { "sensor", "listeners",  "Hörer",          "\"val_tpl\":\"{{ value_json.listeners }}\",\"stat_cla\":\"measurement\",\"ic\":\"mdi:account-multiple\"" },
    { "sensor", "format",     "Format",         "\"val_tpl\":\"{{ value_json.format }}\",\"ent_cat\":\"diagnostic\",\"ic\":\"mdi:file-music\"" },
    { "sensor", "rssi",       "WLAN-Signal",    "\"val_tpl\":\"{{ value_json.rssi }}\",\"dev_cla\":\"signal_strength\",\"unit_of_meas\":\"dBm\",\"stat_cla\":\"measurement\",\"ent_cat\":\"diagnostic\"" },
    { "sensor", "uptime",     "Laufzeit",       "\"val_tpl\":\"{{ value_json.uptime }}\",\"dev_cla\":\"duration\",\"unit_of_meas\":\"s\",\"ent_cat\":\"diagnostic\"" },
    { "sensor", "stream_url", "Stream-Adresse", "\"val_tpl\":\"{{ value_json.stream_url }}\",\"ent_cat\":\"diagnostic\",\"ic\":\"mdi:link\"" },
    { "switch", "play",       "Wiedergabe",     "\"val_tpl\":\"{{ value_json.playing }}\",\"cmd_t\":\"~/cmd/play\",\"ic\":\"mdi:play-pause\"" },
    { "switch", "shuffle",    "Zufall",         "\"val_tpl\":\"{{ value_json.shuffle }}\",\"cmd_t\":\"~/cmd/shuffle\",\"ic\":\"mdi:shuffle-variant\"" },
    { "select", "folder",     "Musikordner",    "\"val_tpl\":\"{{ value_json.folder }}\",\"cmd_t\":\"~/cmd/folder\",\"ic\":\"mdi:folder-music\"" },
    { "button", "next",       "Weiter",         "\"cmd_t\":\"~/cmd/next\",\"ic\":\"mdi:skip-next\"" },
    { "button", "prev",       "Zurück",         "\"cmd_t\":\"~/cmd/prev\",\"ic\":\"mdi:skip-previous\"" },
    { "button", "rescan",     "Playlist neu einlesen", "\"cmd_t\":\"~/cmd/rescan\",\"ent_cat\":\"config\",\"ic\":\"mdi:playlist-check\"" },
    { "button", "restart",    "Neustart",       "\"cmd_t\":\"~/cmd/restart\",\"dev_cla\":\"restart\",\"ent_cat\":\"config\"" },
  };
  const int ENTITY_COUNT = sizeof(ENTITIES) / sizeof(ENTITIES[0]);

  String discoveryTopic(const Entity &e)
  {
    return String("homeassistant/") + e.component + "/" + nodeId + "/" + e.object + "/config";
  }

  String discoveryPayload(const Entity &e)
  {
    String j = "{\"~\":\"" + jsonEscape(base) + "\"";
    j += ",\"name\":\"" + String(e.name) + "\"";
    j += ",\"uniq_id\":\"" + nodeId + "_" + e.object + "\"";
    j += ",\"obj_id\":\"" + nodeId + "_" + e.object + "\"";
    j += ",\"avty_t\":\"~/status\"";
    if (strcmp(e.component, "button") != 0) j += ",\"stat_t\":\"~/state\"";
    j += ",";
    j += e.extra;
    if (strcmp(e.component, "select") == 0)
    {
      // Auswahlliste; begrenzt, damit die Nachricht in den Sendepuffer passt
      j += ",\"ops\":[";
      size_t used = 0;
      for (size_t i = 0; i < folders.size(); i++)
      {
        String o = "\"" + jsonEscape(folders[i]) + "\"";
        if (used + o.length() > MAX_OPTIONS_BYTES) break;
        if (i) j += ",";
        j += o;
        used += o.length() + 1;
      }
      j += "]";
    }
    j += ",\"dev\":" + deviceJson + "}";
    return j;
  }

  int entityIndex(const char *object)
  {
    for (int i = 0; i < ENTITY_COUNT; i++)
      if (strcmp(ENTITIES[i].object, object) == 0) return i;
    return -1;
  }

  /** Nach dem Verbinden: abonnieren, online melden, Discovery und Zustand senden. */
  void onConnected()
  {
    subscribed = false;
    discoveryNext = 0;
    forceState = true;
  }

  void onMessage(const String &topic, const String &payload)
  {
    if (topic == "homeassistant/status")
    {
      if (isOn(payload) || payload == "online")
      {
        Serial.println("MQTT: Home Assistant online - sende Discovery");
        discoveryNext = 0;
        forceState = true;
      }
      return;
    }
    String cmdBase = base + "/cmd/";
    if (!topic.startsWith(cmdBase)) return;
    String c = topic.substring(cmdBase.length());
    Serial.printf("MQTT: Befehl %s %s\n", c.c_str(), payload.c_str());
    if      (c == "play")    pushCmd(isOn(payload) ? HaCmd::Play : HaCmd::Pause);
    else if (c == "shuffle") pushCmd(isOn(payload) ? HaCmd::ShuffleOn : HaCmd::ShuffleOff);
    else if (c == "next")    pushCmd(HaCmd::Next);
    else if (c == "prev")    pushCmd(HaCmd::Prev);
    else if (c == "rescan")  pushCmd(HaCmd::Rescan);
    else if (c == "restart") pushCmd(HaCmd::Restart);
    else if (c == "folder")
    {
      String f = payload;
      f.trim();
      if (!f.isEmpty()) { requestedFolder = f; pushCmd(HaCmd::Folder); }
    }
  }
}

namespace HomeAssistant
{

void begin(const ServerConfig &cfg)
{
  if (cfg.mqttHost.isEmpty()) return;

  uint8_t mac[6];
  WiFi.macAddress(mac);
  char id[32];
  snprintf(id, sizeof(id), "cyd_stream_%02x%02x%02x", mac[3], mac[4], mac[5]);
  nodeId  = id;
  base    = cfg.mqttTopic.isEmpty() ? cfg.hostname : cfg.mqttTopic;
  devName = cfg.name;
  ipAddr  = WiFi.localIP().toString();

  deviceJson  = "{\"ids\":[\"" + nodeId + "\"]";
  deviceJson += ",\"name\":\"" + jsonEscape(devName) + "\"";
  deviceJson += ",\"mdl\":\"ESP32-2432S028R (CYD)\"";
  deviceJson += ",\"mf\":\"CYD_StreamServer\"";
  deviceJson += ",\"sw\":\"" __DATE__ "\"";
  deviceJson += ",\"cu\":\"http://" + ipAddr + "/\"}";

  mqtt.onConnect(onConnected);
  mqtt.onMessage(onMessage);
  mqtt.begin(cfg.mqttHost, cfg.mqttPort, cfg.mqttUser, cfg.mqttPassword,
             nodeId, base + "/status", "offline");
}

void loop()
{
  if (!mqtt.enabled()) return;
  mqtt.loop();
  if (!mqtt.connected()) return;

  // 1. abonnieren und online melden
  if (!subscribed && mqtt.space() > 200)
  {
    mqtt.subscribe(base + "/cmd/+");
    mqtt.subscribe("homeassistant/status");
    mqtt.publish(base + "/status", "online", true);
    subscribed = true;
    return;
  }

  // 2. Discovery, eine Nachricht je Durchlauf
  if (discoveryNext >= 0 && discoveryNext < ENTITY_COUNT)
  {
    const Entity &e = ENTITIES[discoveryNext];
    String t = discoveryTopic(e);
    String p = discoveryPayload(e);
    if (mqtt.space() > t.length() + p.length() + 8)
    {
      mqtt.publish(t, p, true);
      if (++discoveryNext >= ENTITY_COUNT)
      {
        discoveryNext = -1;
        forceState = true;
        Serial.printf("MQTT: Discovery gesendet (%d Entitäten)\n", ENTITY_COUNT);
      }
    }
    return;
  }

  // 2b. Ordnerliste geändert (z.B. nach FTP-Upload): nur die Auswahl neu melden
  if (folderConfigDirty)
  {
    const Entity &e = ENTITIES[entityIndex("folder")];
    String t = discoveryTopic(e);
    String p = discoveryPayload(e);
    if (mqtt.space() > t.length() + p.length() + 8)
    {
      mqtt.publish(t, p, true);
      folderConfigDirty = false;
      forceState = true;
    }
    return;
  }

  // 3. Zustand
  if (stateDirty && !lastState.isEmpty() &&
      mqtt.space() > lastState.length() + base.length() + 16)
  {
    if (mqtt.publish(base + "/state", lastState, true))
    {
      stateDirty = false;
      lastStateMs = millis();
    }
  }
}

void setFolders(const std::vector<String> &list)
{
  if (list == folders) return;
  folders = list;
  if (discoveryNext < 0) folderConfigDirty = true;   // läuft gerade die volle Discovery, ist die neue Liste dabei
}

String takeFolder() { return requestedFolder; }

void update(const UiStatus &s, int rssi, const String &streamUrl, const String &ip, const String &folder)
{
  if (!mqtt.enabled()) return;

  // Der Zustand ohne die ständig wechselnden Werte entscheidet, ob sofort gesendet wird
  String core = "{\"title\":\"" + jsonEscape(s.title) + "\"";
  core += ",\"artist\":\"" + jsonEscape(s.artist) + "\"";
  core += ",\"track\":\"" + (s.trackCount ? String(s.trackNo) + " / " + String(s.trackCount) : String("-")) + "\"";
  core += ",\"listeners\":" + String(s.listeners);
  core += ",\"playing\":\"" + String(s.paused ? "OFF" : "ON") + "\"";
  core += ",\"shuffle\":\"" + String(s.shuffle ? "ON" : "OFF") + "\"";
  String fmt = s.bitrate ? String(s.bitrate) + " kbit/s, " + String(s.sampleRate / 1000.0f, 1) + " kHz, " + (s.channels == 1 ? "Mono" : "Stereo") : String("-");
  fmt.replace(".", ",");
  core += ",\"format\":\"" + fmt + "\"";
  core += ",\"stream_url\":\"" + jsonEscape(streamUrl) + "\"";
  core += ",\"ip\":\"" + ip + "\"";
  core += ",\"folder\":\"" + jsonEscape(folder) + "\"";

  static String lastCore;
  if (core != lastCore)
  {
    lastCore = core;
    stateDirty = true;
  }
  if (forceState || millis() - lastStateMs > STATE_REFRESH_MS) stateDirty = true;   // auch WLAN-Signal, Laufzeit auffrischen
  forceState = false;
  if (stateDirty)
    lastState = core + ",\"rssi\":" + String(rssi) + ",\"uptime\":" + String(millis() / 1000) + "}";
}

HaCmd takeCommand()
{
  if (cmdTail == cmdHead) return HaCmd::None;
  HaCmd c = cmdQueue[cmdTail];
  cmdTail = (cmdTail + 1) % 8;
  return c;
}

bool   enabled()   { return mqtt.enabled(); }
String stateText() { return mqtt.stateText(); }

}
