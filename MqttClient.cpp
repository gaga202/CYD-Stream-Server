#include "MqttClient.h"
#include <WiFi.h>
#include <ESPmDNS.h>
#include <lwip/sockets.h>
#include <lwip/netdb.h>
#include <errno.h>
#include <vector>

static const uint32_t CONNECT_TIMEOUT_MS = 6000;   // TCP-Verbindung + CONNACK
static const uint32_t MAX_RETRY_MS       = 120000;

// ----------------------------------------------------------------------------
//  Paket-Bausteine
// ----------------------------------------------------------------------------

/** Restlänge im MQTT-Format (1-4 Bytes). Liefert die Anzahl Bytes. */
static size_t encodeLen(uint8_t *p, size_t len)
{
  size_t n = 0;
  do
  {
    uint8_t b = len % 128;
    len /= 128;
    if (len) b |= 0x80;
    p[n++] = b;
  } while (len && n < 4);
  return n;
}

/** Hilfsklasse: Paket zusammenbauen und dann am Stück in den Ausgangspuffer legen. */
struct Packet
{
  std::vector<uint8_t> body;
  void u8(uint8_t v)        { body.push_back(v); }
  void u16(uint16_t v)      { body.push_back(v >> 8); body.push_back(v & 0xFF); }
  void str(const String &s) { u16(s.length()); raw((const uint8_t *)s.c_str(), s.length()); }
  void raw(const uint8_t *p, size_t n) { body.insert(body.end(), p, p + n); }
};


// ----------------------------------------------------------------------------
//  Öffentliche Funktionen
// ----------------------------------------------------------------------------

void MqttClient::begin(const String &host, uint16_t port, const String &user, const String &password,
                       const String &clientId, const String &willTopic, const String &willPayload)
{
  _host = host;
  _host.trim();
  _port = port ? port : 1883;
  _user = user;
  _password = password;
  _clientId = clientId;
  _willTopic = willTopic;
  _willPayload = willPayload;
  _retryAt = millis() + 2000;          // kurz nach dem Start, wenn das WLAN steht
  if (enabled()) Serial.printf("MQTT: Broker %s:%u\n", _host.c_str(), _port);
}

String MqttClient::stateText() const
{
  if (!enabled()) return "aus";
  switch (_state)
  {
    case State::Connected:  return "verbunden mit " + _host;
    case State::Connecting:
    case State::WaitAck:    return "verbinde mit " + _host + " ...";
    default:                return "getrennt (" + _lastError + ")";
  }
}

bool MqttClient::publish(const String &topic, const String &payload, bool retain)
{
  if (_state != State::Connected) return false;
  Packet pk;
  pk.str(topic);
  pk.raw((const uint8_t *)payload.c_str(), payload.length());
  uint8_t hdr[5];
  hdr[0] = 0x30 | (retain ? 0x01 : 0x00);
  size_t h = 1 + encodeLen(hdr + 1, pk.body.size());
  if (h + pk.body.size() > space()) return false;   // Puffer voll: QoS 0, Nachricht entfällt
  queue(hdr, h);
  queue(pk.body.data(), pk.body.size());
  flush();
  return true;
}

bool MqttClient::subscribe(const String &topic)
{
  if (_state != State::Connected) return false;
  Packet pk;
  pk.u16(_packetId++);
  if (_packetId == 0) _packetId = 1;
  pk.str(topic);
  pk.u8(0);                                         // QoS 0
  uint8_t hdr[5];
  hdr[0] = 0x82;
  size_t h = 1 + encodeLen(hdr + 1, pk.body.size());
  if (h + pk.body.size() > space()) return false;
  queue(hdr, h);
  queue(pk.body.data(), pk.body.size());
  flush();
  return true;
}

void MqttClient::loop()
{
  if (!enabled()) return;

  if (WiFi.status() != WL_CONNECTED)
  {
    if (_state != State::Idle) drop("WLAN weg");
    return;
  }

  uint32_t now = millis();
  switch (_state)
  {
    case State::Idle:
      if ((int32_t)(now - _retryAt) >= 0) startConnect();
      break;

    case State::Connecting:
    {
      // nicht blockierend: ist die Verbindung schon aufgebaut?
      fd_set w;
      FD_ZERO(&w);
      FD_SET(_fd, &w);
      timeval tv = { 0, 0 };
      int r = select(_fd + 1, nullptr, &w, nullptr, &tv);
      if (r > 0)
      {
        int err = 0;
        socklen_t len = sizeof(err);
        getsockopt(_fd, SOL_SOCKET, SO_ERROR, &err, &len);
        if (err) { drop(err == ECONNREFUSED ? "Verbindung abgelehnt" : "Broker nicht erreichbar"); _ip = (_failures >= 3) ? 0 : _ip; return; }

        // CONNECT senden
        Packet pk;
        pk.str("MQTT");
        pk.u8(4);                                   // Protokoll 3.1.1
        uint8_t flags = 0x02;                       // clean session
        if (!_willTopic.isEmpty()) flags |= 0x04 | 0x20;   // Last Will, retain
        if (!_user.isEmpty())      flags |= 0x80;
        if (!_password.isEmpty())  flags |= 0x40;
        pk.u8(flags);
        pk.u16(KEEPALIVE_S);
        pk.str(_clientId);
        if (!_willTopic.isEmpty()) { pk.str(_willTopic); pk.str(_willPayload); }
        if (!_user.isEmpty())      pk.str(_user);
        if (!_password.isEmpty())  pk.str(_password);
        uint8_t hdr[5];
        hdr[0] = 0x10;
        size_t h = 1 + encodeLen(hdr + 1, pk.body.size());
        _outLen = 0;
        _inLen = 0;
        queue(hdr, h);
        queue(pk.body.data(), pk.body.size());
        flush();
        _state = State::WaitAck;
        _since = now;
      }
      else if (now - _since > CONNECT_TIMEOUT_MS)
      {
        drop("Broker antwortet nicht");
        if (_failures >= 3) _ip = 0;                // Adresse beim nächsten Mal neu suchen
      }
      break;
    }

    case State::WaitAck:
      flush();
      readInput();
      if (_state == State::WaitAck && now - _since > CONNECT_TIMEOUT_MS) drop("keine Antwort auf CONNECT");
      break;

    case State::Connected:
      flush();
      readInput();
      if (_state != State::Connected) break;
      now = millis();                 // flush()/readInput() setzen _lastTx/_lastRx auf eine spätere Zeit als das alte now
      if (now - _lastTx > KEEPALIVE_S * 500UL && space() >= 2)   // nach halber Keepalive-Zeit ein Ping
      {
        const uint8_t ping[2] = { 0xC0, 0x00 };
        queue(ping, 2);
        flush();
      }
      if (now - _lastRx > KEEPALIVE_S * 1500UL) drop("Broker antwortet nicht mehr");
      break;
  }
}


// ----------------------------------------------------------------------------
//  Verbindung
// ----------------------------------------------------------------------------

bool MqttClient::resolve()
{
  if (_ip) return true;
  IPAddress a;
  if (a.fromString(_host))
  {
    _ip = (uint32_t)a;
    return true;
  }
  String lower = _host;
  lower.toLowerCase();
  if (lower.endsWith(".local"))
  {
    a = MDNS.queryHost(_host.substring(0, _host.length() - 6), 1500);   // blockiert höchstens 1,5 s
    if ((uint32_t)a == 0) return false;
  }
  else if (!WiFi.hostByName(_host.c_str(), a) || (uint32_t)a == 0)
  {
    return false;
  }
  _ip = (uint32_t)a;
  Serial.printf("MQTT: %s = %s\n", _host.c_str(), a.toString().c_str());
  return true;
}

void MqttClient::startConnect()
{
  _since = millis();
  if (!resolve()) { drop("Brokername nicht gefunden"); return; }

  _fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (_fd < 0) { drop("kein Socket frei"); return; }
  fcntl(_fd, F_SETFL, fcntl(_fd, F_GETFL, 0) | O_NONBLOCK);
  int one = 1;
  setsockopt(_fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));

  sockaddr_in sa = {};
  sa.sin_family = AF_INET;
  sa.sin_port = htons(_port);
  sa.sin_addr.s_addr = _ip;
  int r = ::connect(_fd, (sockaddr *)&sa, sizeof(sa));
  if (r < 0 && errno != EINPROGRESS) { drop("Broker nicht erreichbar"); return; }
  _state = State::Connecting;
}

void MqttClient::drop(const char *why)
{
  bool wasConnected = (_state == State::Connected);
  if (_fd >= 0)
  {
    if (wasConnected)
    {
      const uint8_t disc[2] = { 0xE0, 0x00 };      // sauber abmelden (sonst sendet der Broker den Last Will)
      ::send(_fd, disc, 2, MSG_DONTWAIT);
    }
    ::close(_fd);
  }
  _fd = -1;
  _state = State::Idle;
  _outLen = 0;
  _inLen = 0;
  _lastError = why;
  if (wasConnected)
  {
    _failures = 0;
    _retryDelay = 10000;
  }
  else
  {
    _failures++;
    _retryDelay = std::min<uint32_t>(_retryDelay * 2, MAX_RETRY_MS);
    if (_failures == 1) _retryDelay = 10000;
  }
  _retryAt = millis() + _retryDelay;
  Serial.printf("MQTT: %s, neuer Versuch in %lu s\n", why, _retryDelay / 1000);
}


// ----------------------------------------------------------------------------
//  Senden und Empfangen
// ----------------------------------------------------------------------------

bool MqttClient::queue(const uint8_t *p, size_t n)
{
  if (n > space()) return false;
  memcpy(_out + _outLen, p, n);
  _outLen += n;
  return true;
}

void MqttClient::flush()
{
  if (_fd < 0 || _outLen == 0) return;
  int s = ::send(_fd, _out, _outLen, MSG_DONTWAIT);
  if (s > 0)
  {
    memmove(_out, _out + s, _outLen - s);
    _outLen -= s;
    _lastTx = millis();
  }
  else if (s < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != ENOMEM)
  {
    drop("Sendefehler");
  }
}

void MqttClient::readInput()
{
  while (_fd >= 0)
  {
    if (_inLen >= IN_SIZE) { drop("Nachricht zu groß"); return; }
    int r = ::recv(_fd, _in + _inLen, IN_SIZE - _inLen, MSG_DONTWAIT);
    if (r == 0) { drop("Broker hat getrennt"); return; }
    if (r < 0)
    {
      if (errno == EAGAIN || errno == EWOULDBLOCK) break;
      drop("Empfangsfehler");
      return;
    }
    _inLen += r;
    _lastRx = millis();

    // vollständige Pakete abarbeiten
    while (_inLen >= 2)
    {
      size_t len = 0, mult = 1, i = 1;
      bool complete = false;
      while (i < _inLen && i <= 4)
      {
        len += (_in[i] & 0x7F) * mult;
        mult *= 128;
        if (!(_in[i++] & 0x80)) { complete = true; break; }
      }
      if (!complete) break;
      if (i + len > IN_SIZE) { drop("Nachricht zu groß"); return; }
      if (_inLen < i + len) break;
      handlePacket(_in[0], _in + i, len);
      if (_fd < 0) return;
      memmove(_in, _in + i + len, _inLen - i - len);
      _inLen -= i + len;
    }
  }
}

void MqttClient::handlePacket(uint8_t type, const uint8_t *p, size_t len)
{
  switch (type >> 4)
  {
    case 2:   // CONNACK
      if (len >= 2 && p[1] == 0)
      {
        _state = State::Connected;
        _failures = 0;
        _retryDelay = 10000;
        _lastRx = _lastTx = millis();
        Serial.printf("MQTT: verbunden mit %s\n", _host.c_str());
        if (_onConnect) _onConnect();
      }
      else
      {
        uint8_t rc = len >= 2 ? p[1] : 0xFF;
        drop(rc == 4 || rc == 5 ? "Benutzer/Passwort abgelehnt" : "Verbindung abgelehnt");
      }
      break;

    case 3:   // PUBLISH
    {
      if (len < 2) break;
      size_t tl = (p[0] << 8) | p[1];
      if (2 + tl > len) break;
      size_t off = 2 + tl;
      if ((type >> 1) & 3) off += 2;                // QoS > 0: Paket-ID (kommt bei QoS-0-Abos nicht vor)
      if (off > len) break;
      String topic, payload;
      topic.concat((const char *)p + 2, tl);
      payload.concat((const char *)p + off, len - off);
      if (_handler) _handler(topic, payload);
      break;
    }

    default:  // SUBACK, PINGRESP, ...: nichts zu tun
      break;
  }
}
