/**
 * Datei    HomeAssistant.h / HomeAssistant.cpp
 *
 * Zweck    Anbindung an Home Assistant über MQTT mit automatischer Erkennung
 *          (MQTT Discovery). Nach dem Eintragen des Brokers erscheint der
 *          CYD in Home Assistant als Gerät mit:
 *
 *          Sensoren  Titel, Interpret, Stück (z.B. "12 / 238"), Hörer,
 *                    Format, WLAN-Signal, Laufzeit, Stream-Adresse
 *          Schalter  Wiedergabe (an = läuft, aus = Pause), Zufall
 *          Auswahl   Musikordner (alle Ordner mit MP3s, "/" = alles)
 *          Tasten    Weiter, Zurück, Playlist neu einlesen, Neustart
 *
 * Topics   <topic>/status       online / offline (Last Will, retained)
 *          <topic>/state        Zustand als JSON (retained)
 *          <topic>/cmd/play     ON / OFF
 *          <topic>/cmd/shuffle  ON / OFF
 *          <topic>/cmd/folder   Ordner, z.B. "/Fruehling" oder "/"
 *          <topic>/cmd/next | prev | rescan | restart   (beliebiger Inhalt)
 *          homeassistant/<typ>/<geräte-id>/<objekt>/config   Discovery
 *
 *          <topic> ist mqtt_topic aus config.txt (Standard: der Hostname).
 *          Startet Home Assistant neu (homeassistant/status = online),
 *          werden Discovery und Zustand erneut gesendet.
 */
#pragma once
#include <Arduino.h>
#include "Config.h"
#include "Ui.h"
#include <vector>

enum class HaCmd : uint8_t { None, Play, Pause, ShuffleOn, ShuffleOff, Next, Prev, Rescan, Restart, Folder };

namespace HomeAssistant
{
  void   begin(const ServerConfig &cfg);
  void   loop();                                        // jeder loop()-Durchlauf
  void   update(const UiStatus &s, int rssi, const String &streamUrl, const String &ip,
                const String &folder);                  // z.B. alle 500 ms
  void   setFolders(const std::vector<String> &folders);  // Auswahl "Musikordner"
  String takeFolder();                                  // gewünschter Ordner nach HaCmd::Folder
  HaCmd  takeCommand();
  bool   enabled();
  String stateText();                                   // "aus", "verbunden mit ...", "getrennt (...)"
}
