/**
 * Datei    MqttClient.h / MqttClient.cpp
 *
 * Zweck    Kleiner MQTT-3.1.1-Client (nur QoS 0), der den Livestream nicht
 *          aufhält:
 *          - Verbindungsaufbau ohne Warten (nicht blockierendes connect)
 *          - Senden über einen eigenen Ausgangspuffer; was nicht sofort
 *            rausgeht, wird in den nächsten loop()-Durchläufen nachgeschoben
 *          - Brokername: IP-Adresse oder Name (DNS, "xyz.local" über mDNS).
 *            Die Adresse wird gemerkt und nur nach Fehlschlägen neu gesucht,
 *            weil die Namensauflösung kurz blockiert.
 *          - Last Will: bei Verbindungsabbruch setzt der Broker den
 *            Verfügbarkeits-Topic auf "offline"
 *          - Neuer Versuch nach 10 s, bei wiederholten Fehlern bis 2 min
 */
#pragma once
#include <Arduino.h>
#include <functional>

class MqttClient
{
public:
  using Handler = std::function<void(const String &topic, const String &payload)>;

  void begin(const String &host, uint16_t port, const String &user, const String &password,
             const String &clientId, const String &willTopic, const String &willPayload);
  void loop();
  void onMessage(Handler h) { _handler = h; }
  void onConnect(std::function<void()> h) { _onConnect = h; }

  bool   connected() const { return _state == State::Connected; }
  bool   enabled() const   { return !_host.isEmpty(); }
  String stateText() const;                 // für Weboberfläche/Serial

  /** Freier Platz im Ausgangspuffer (vor großen Nachrichten prüfen). */
  size_t space() const { return OUT_SIZE - _outLen; }
  bool   publish(const String &topic, const String &payload, bool retain = false);
  bool   subscribe(const String &topic);

private:
  static const size_t   OUT_SIZE = 2048;
  static const size_t   IN_SIZE  = 512;
  static const uint16_t KEEPALIVE_S = 30;

  enum class State : uint8_t { Idle, Connecting, WaitAck, Connected };

  bool   resolve();
  void   startConnect();
  void   drop(const char *why);
  bool   queue(const uint8_t *p, size_t n);
  void   flush();
  void   readInput();
  void   handlePacket(uint8_t type, const uint8_t *p, size_t len);

  String   _host, _user, _password, _clientId, _willTopic, _willPayload;
  uint16_t _port = 1883;
  uint32_t _ip = 0;                // aufgelöste Adresse (Netzwerk-Byte-Reihenfolge), 0 = unbekannt
  int      _fd = -1;
  State    _state = State::Idle;
  uint32_t _since = 0;             // Beginn des aktuellen Zustands
  uint32_t _retryAt = 0;
  uint32_t _retryDelay = 10000;
  uint8_t  _failures = 0;
  uint32_t _lastRx = 0, _lastTx = 0;
  String   _lastError = "noch nicht verbunden";
  uint16_t _packetId = 1;

  uint8_t  _out[OUT_SIZE];
  size_t   _outLen = 0;
  uint8_t  _in[IN_SIZE];
  size_t   _inLen = 0;

  Handler  _handler;
  std::function<void()> _onConnect;
};
