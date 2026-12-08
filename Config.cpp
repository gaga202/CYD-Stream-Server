#include "Config.h"
#include "Util.h"

static bool toBool(String v)
{
  v.toLowerCase();
  return v == "1" || v == "ja" || v == "yes" || v == "true" || v == "on" || v == "an";
}

bool setConfigValue(ServerConfig &cfg, String key, String val)
{
  key.trim();
  key.toLowerCase();
  val.trim();
  if      (key == "ssid")                                    cfg.ssid        = val;
  else if (key == "password" || key == "passwort")           cfg.password    = val;
  else if (key == "name")                                    cfg.name        = val;
  else if (key == "hostname")                                cfg.hostname    = val;
  else if (key == "stream_port" || key == "port")            cfg.streamPort  = (uint16_t)val.toInt();
  else if (key == "music_dir" || key == "ordner")            cfg.musicDir    = val;
  else if (key == "shuffle" || key == "zufall")              cfg.shuffle     = toBool(val);
  else if (key == "rotation")                                cfg.rotation    = (uint8_t)(val.toInt() & 3);
  else if (key == "ip")                                      cfg.ip          = val;
  else if (key == "gateway")                                 cfg.gateway     = val;
  else if (key == "subnet")                                  cfg.subnet      = val;
  else if (key == "dns")                                     cfg.dns         = val;
  else if (key == "ftp_user")                                cfg.ftpUser     = val;
  else if (key == "ftp_password")                            cfg.ftpPassword = val;
  else if (key == "web_password")                            cfg.webPassword = val;
  else if (key == "mqtt_host" || key == "mqtt_broker")       cfg.mqttHost     = val;
  else if (key == "mqtt_port")                               cfg.mqttPort     = (uint16_t)val.toInt();
  else if (key == "mqtt_user")                               cfg.mqttUser     = val;
  else if (key == "mqtt_password")                           cfg.mqttPassword = val;
  else if (key == "mqtt_topic")                              cfg.mqttTopic    = val;
  else return false;
  return true;
}

void normalizeConfig(ServerConfig &cfg)
{
  if (cfg.streamPort == 0 || cfg.streamPort == 80 || cfg.streamPort == 21) cfg.streamPort = 8000;  // 80 = Web, 21 = FTP
  if (cfg.hostname.isEmpty()) cfg.hostname = "cyd-stream";
  if (cfg.name.isEmpty()) cfg.name = "CYD-Stream";
  if (cfg.musicDir.isEmpty()) cfg.musicDir = "/";
  if (!cfg.musicDir.startsWith("/")) cfg.musicDir = "/" + cfg.musicDir;
  while (cfg.musicDir.length() > 1 && cfg.musicDir.endsWith("/"))
    cfg.musicDir.remove(cfg.musicDir.length() - 1);
  if (cfg.ftpUser.isEmpty()) cfg.ftpUser = "cyd";
  if (cfg.mqttPort == 0) cfg.mqttPort = 1883;
  while (cfg.mqttTopic.endsWith("/")) cfg.mqttTopic.remove(cfg.mqttTopic.length() - 1);
}

bool loadConfig(fs::FS &fs, const char *path, ServerConfig &cfg, String &err)
{
  File f = fs.open(path, FILE_READ);
  if (!f)
  {
    err = String(path) + " fehlt";
    return false;
  }

  while (f.available())
  {
    String line = f.readStringUntil('\n');
    if (line.startsWith("\xEF\xBB\xBF")) line.remove(0, 3);   // UTF-8-BOM (Windows-Editor)
    line.trim();
    if (line.isEmpty() || line[0] == '#' || line[0] == ';') continue;

    int eq = line.indexOf('=');
    if (eq < 0) continue;
    String key = line.substring(0, eq);
    if (!setConfigValue(cfg, key, line.substring(eq + 1)))
      Serial.printf("config.txt: unbekannter Eintrag '%s' ignoriert\n", key.c_str());
  }
  f.close();
  normalizeConfig(cfg);

  if (cfg.ssid.isEmpty())
  {
    err = "kein WLAN eingetragen";
    return false;
  }
  return true;
}

bool saveConfig(fs::FS &fs, const char *path, const ServerConfig &cfg)
{
  // erst in eine Hilfsdatei schreiben, dann umbenennen: bei Stromausfall bleibt die alte Datei erhalten
  String tmp = String(path) + ".new";
  File f = fs.open(tmp, FILE_WRITE);
  if (!f) return false;

  f.print("# CYD_StreamServer - Einstellungen\n"
          "# Wird von der Weboberfläche neu geschrieben. Format: schluessel = wert\n\n");
  f.print("# --- WLAN (nur 2,4 GHz) ---\n");
  f.printf("ssid     = %s\n", cfg.ssid.c_str());
  f.printf("password = %s\n\n", cfg.password.c_str());
  f.print("# --- Sender ---\n");
  f.printf("name        = %s\n", cfg.name.c_str());
  f.printf("music_dir   = %s\n", cfg.musicDir.c_str());
  f.printf("shuffle     = %s\n", cfg.shuffle ? "ja" : "nein");
  f.printf("stream_port = %u\n\n", cfg.streamPort);
  f.print("# --- Netzwerk (ip leer = DHCP) ---\n");
  f.printf("hostname = %s\n", cfg.hostname.c_str());
  f.printf("ip       = %s\n", cfg.ip.c_str());
  f.printf("gateway  = %s\n", cfg.gateway.c_str());
  f.printf("subnet   = %s\n", cfg.subnet.c_str());
  f.printf("dns      = %s\n\n", cfg.dns.c_str());
  f.print("# --- Zugang ---\n");
  f.printf("ftp_user     = %s\n", cfg.ftpUser.c_str());
  f.printf("ftp_password = %s\n", cfg.ftpPassword.c_str());
  f.print("# Passwort der Weboberfläche (Benutzer admin), leer = ohne Passwort\n");
  f.printf("web_password = %s\n\n", cfg.webPassword.c_str());
  f.print("# --- MQTT / Home Assistant (mqtt_host leer = aus, mqtt_topic leer = Hostname) ---\n");
  f.printf("mqtt_host     = %s\n", cfg.mqttHost.c_str());
  f.printf("mqtt_port     = %u\n", cfg.mqttPort);
  f.printf("mqtt_user     = %s\n", cfg.mqttUser.c_str());
  f.printf("mqtt_password = %s\n", cfg.mqttPassword.c_str());
  f.printf("mqtt_topic    = %s\n\n", cfg.mqttTopic.c_str());
  f.print("# --- Display: 3 = hoch/USB unten, 1 = hoch/USB oben, 2 = quer/USB links, 0 = quer/USB rechts ---\n");
  f.printf("rotation = %u\n", cfg.rotation);
  f.close();

  fs.remove(path);
  return fs.rename(tmp, path);
}

String configJson(const ServerConfig &cfg)
{
  String j = "{";
  j += "\"ssid\":\"" + jsonEscape(cfg.ssid) + "\",";
  j += "\"password_set\":" + String(cfg.password.isEmpty() ? "false" : "true") + ",";
  j += "\"name\":\"" + jsonEscape(cfg.name) + "\",";
  j += "\"hostname\":\"" + jsonEscape(cfg.hostname) + "\",";
  j += "\"stream_port\":" + String(cfg.streamPort) + ",";
  j += "\"music_dir\":\"" + jsonEscape(cfg.musicDir) + "\",";
  j += "\"shuffle\":" + String(cfg.shuffle ? "true" : "false") + ",";
  j += "\"rotation\":" + String(cfg.rotation) + ",";
  j += "\"ip\":\"" + jsonEscape(cfg.ip) + "\",";
  j += "\"gateway\":\"" + jsonEscape(cfg.gateway) + "\",";
  j += "\"subnet\":\"" + jsonEscape(cfg.subnet) + "\",";
  j += "\"dns\":\"" + jsonEscape(cfg.dns) + "\",";
  j += "\"ftp_user\":\"" + jsonEscape(cfg.ftpUser) + "\",";
  j += "\"ftp_password_set\":" + String(cfg.ftpPassword.isEmpty() ? "false" : "true") + ",";
  j += "\"web_password_set\":" + String(cfg.webPassword.isEmpty() ? "false" : "true") + ",";
  j += "\"mqtt_host\":\"" + jsonEscape(cfg.mqttHost) + "\",";
  j += "\"mqtt_port\":" + String(cfg.mqttPort) + ",";
  j += "\"mqtt_user\":\"" + jsonEscape(cfg.mqttUser) + "\",";
  j += "\"mqtt_password_set\":" + String(cfg.mqttPassword.isEmpty() ? "false" : "true") + ",";
  j += "\"mqtt_topic\":\"" + jsonEscape(cfg.mqttTopic) + "\"";
  j += "}";
  return j;
}
