#include "StreamServer.h"
#include "Util.h"
#include "NetUtil.h"

bool StreamServer::begin(uint16_t port, const String &name)
{
  _name = name;
  for (auto &f : _frames) f = UINT64_MAX;
  if (!_ring) _ring = (uint8_t *)malloc(RING_SIZE);
  if (!_ring)
  {
    Serial.println("StreamServer: kein Speicher für den Ringpuffer");
    return false;
  }
  _server = new WiFiServer(port, MAX_CLIENTS + 2);
  _server->begin();
  _server->setNoDelay(true);
  Serial.printf("StreamServer: Port %u, Ringpuffer %u KB\n", port, (unsigned)(RING_SIZE / 1024));
  return true;
}

void StreamServer::pushFrame(const uint8_t *data, size_t len, uint16_t bitrateKbps)
{
  if (!_ring || len == 0) return;
  _frames[_frameIdx] = _head;
  _frameIdx = (_frameIdx + 1) % FRAME_SLOTS;

  size_t idx   = _head % RING_SIZE;
  size_t first = std::min(len, RING_SIZE - idx);
  memcpy(_ring + idx, data, first);
  if (len > first) memcpy(_ring, data + first, len - first);
  _head += len;
  if (bitrateKbps) _bitrate = bitrateKbps;
}

void StreamServer::setTitle(const String &title)
{
  String t = title;
  t.replace("';", "' ;");          // "';" beendet den Titel im ICY-Format
  utf8Truncate(t, MAX_TITLE);
  if (t == _title) return;
  _title = t;
  _titleVer++;
}

int StreamServer::listeners() const
{
  int n = 0;
  for (auto &c : _clients) if (c.state == State::Streaming) n++;
  return n;
}

void StreamServer::loop()
{
  if (!_server) return;
  acceptClients();
  for (auto &c : _clients)
  {
    if      (c.state == State::Request)   readRequest(c);
    else if (c.state == State::Streaming) sendData(c);
  }
}


// ----------------------------------------------------------------------------
//  Verbindungen und Anfragen
// ----------------------------------------------------------------------------

void StreamServer::acceptClients()
{
  WiFiClient nc = _server->accept();
  while (nc)
  {
    Client *slot = nullptr;
    for (auto &c : _clients) if (c.state == State::Free) { slot = &c; break; }

    if (!slot)
    {
      nc.print("HTTP/1.0 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
      nc.stop();
      Serial.println("StreamServer: zu viele Hörer, Verbindung abgelehnt");
    }
    else
    {
      slot->sock = nc;
      slot->sock.setNoDelay(true);
      slot->state = State::Request;
      slot->request = "";
      slot->since = millis();
    }
    nc = _server->accept();
  }
}

void StreamServer::readRequest(Client &c)
{
  uint8_t tmp[256];
  while (c.sock.available() && c.request.length() < 2048)
  {
    int n = c.sock.read(tmp, sizeof(tmp));
    if (n <= 0) break;
    c.request.concat((const char *)tmp, n);
  }

  if (c.request.indexOf("\r\n\r\n") >= 0 || c.request.indexOf("\n\n") >= 0)
    handleRequest(c);
  else if (millis() - c.since > REQUEST_TIMEOUT_MS || c.request.length() >= 2048 || socketState(c.sock.fd()) == SockState::Closed || socketState(c.sock.fd()) == SockState::Error)
    closeClient(c, "ungültige Anfrage");
}

void StreamServer::handleRequest(Client &c)
{
  int sp1 = c.request.indexOf(' ');
  int sp2 = c.request.indexOf(' ', sp1 + 1);
  String method = c.request.substring(0, sp1 < 0 ? 0 : sp1);
  String path   = (sp1 > 0 && sp2 > sp1) ? c.request.substring(sp1 + 1, sp2) : String("/");

  if (method != "GET" && method != "HEAD") { reply(c, "405 Method Not Allowed"); return; }
  if (path == "/favicon.ico" || path == "/robots.txt") { reply(c, "404 Not Found"); return; }

  String lower = c.request;
  lower.toLowerCase();
  c.icy = lower.indexOf("icy-metadata: 1") >= 0 || lower.indexOf("icy-metadata:1") >= 0;

  // Jeder andere Pfad liefert den Stream (/, /stream.mp3, /live ...)
  String h = "HTTP/1.0 200 OK\r\n"
             "Content-Type: audio/mpeg\r\n"
             "Cache-Control: no-cache, no-store\r\n"
             "Pragma: no-cache\r\n"
             "Connection: close\r\n"
             "Access-Control-Allow-Origin: *\r\n"
             "icy-name: " + _name + "\r\n"
             "icy-pub: 0\r\n";
  if (_bitrate) h += "icy-br: " + String(_bitrate) + "\r\n";
  if (c.icy)    h += "icy-metaint: " + String(META_INT) + "\r\n";
  h += "\r\n";
  c.sock.write((const uint8_t *)h.c_str(), h.length());

  if (method == "HEAD") { closeClient(c, "HEAD"); return; }

  c.state        = State::Streaming;
  c.pos          = burstStart();
  c.metaLeft     = META_INT;
  c.metaLen      = 0;
  c.metaSent     = 0;
  c.titleVer     = 0;              // erster Metadatenblock enthält den Titel
  c.lastProgress = millis();
  c.request      = "";
  Serial.printf("Hörer verbunden: %s (%s, ICY %s), jetzt %d\n",
                c.sock.remoteIP().toString().c_str(), path.c_str(), c.icy ? "ja" : "nein", listeners());
}

void StreamServer::reply(Client &c, const char *status)
{
  String h = String("HTTP/1.0 ") + status + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
  c.sock.write((const uint8_t *)h.c_str(), h.length());
  closeClient(c, status);
}

void StreamServer::closeClient(Client &c, const char *why)
{
  bool wasStreaming = (c.state == State::Streaming);
  if (wasStreaming)
    Serial.printf("Hörer getrennt: %s (%s)\n", c.sock.remoteIP().toString().c_str(), why);
  c.sock.stop();
  c.state = State::Free;
  c.request = "";
}


// ----------------------------------------------------------------------------
//  Daten senden
// ----------------------------------------------------------------------------

/** Ältester gespeicherter Frame-Anfang, der höchstens BURST_SECONDS zurückliegt. */
uint64_t StreamServer::burstStart() const
{
  uint64_t keep   = RING_SIZE - 8192;      // Sicherheitsabstand zum Überschreiben
  uint64_t limit  = _head > keep ? _head - keep : 0;
  uint64_t burst  = _bitrate ? (uint64_t)_bitrate * 1000 / 8 * BURST_SECONDS : 16000;
  uint64_t target = _head > burst ? _head - burst : 0;
  if (target < limit) target = limit;

  uint64_t best = _head;
  for (auto s : _frames)
    if (s != UINT64_MAX && s >= target && s < best) best = s;
  return best;
}

/** Nicht blockierend senden: >0 gesendet, 0 = Puffer voll, -1 = Verbindung kaputt. */
int StreamServer::sendRaw(Client &c, const uint8_t *p, size_t n)
{
  return socketSend(c.sock.fd(), p, n);
}

void StreamServer::buildMeta(Client &c)
{
  if (c.titleVer != _titleVer)
  {
    String text = "StreamTitle='" + _title + "';";
    size_t len  = text.length();
    size_t blocks = (len + 15) / 16;
    if (blocks > 12) blocks = 12;                     // MAX_TITLE sorgt dafür, dass das nie greift
    memset(c.meta, 0, sizeof(c.meta));
    c.meta[0] = (uint8_t)blocks;
    memcpy(c.meta + 1, text.c_str(), std::min(len, blocks * 16));
    c.metaLen  = 1 + blocks * 16;
    c.titleVer = _titleVer;
  }
  else
  {
    c.meta[0] = 0;                                    // keine Änderung
    c.metaLen = 1;
  }
  c.metaSent = 0;
}

void StreamServer::sendData(Client &c)
{
  // Eingehende Daten verwerfen (zuerst den Puffer von WiFiClient), abgebaute Verbindung erkennen
  while (c.sock.available() > 0) c.sock.read();
  uint8_t junk[64];
  while (socketRecv(c.sock.fd(), junk, sizeof(junk)) > 0) {}
  SockState st = socketState(c.sock.fd());
  if (st == SockState::Closed || st == SockState::Error) { closeClient(c, "Verbindung beendet"); return; }

  int budget = 8192;                                  // pro Durchlauf und Hörer
  while (budget > 0)
  {
    // 1. ausstehender Metadatenblock
    if (c.metaLen)
    {
      int s = sendRaw(c, c.meta + c.metaSent, c.metaLen - c.metaSent);
      if (s < 0) { closeClient(c, "Sendefehler"); return; }
      if (s == 0) break;
      c.metaSent += s;
      budget -= s;
      c.lastProgress = millis();
      if (c.metaSent >= c.metaLen) { c.metaLen = 0; c.metaLeft = META_INT; }
      continue;
    }

    // 2. Audiodaten
    uint64_t avail = _head - c.pos;
    if (avail == 0) { c.lastProgress = millis(); break; }

    if (avail > RING_SIZE - 4096)
    {
      // Hörer liest langsamer als Echtzeit (z.B. Taktabweichung nach Stunden):
      // nach vorn springen statt trennen -> kurzer Aussetzer im Radio
      c.pos = burstStart();
      Serial.printf("Hörer %s zu langsam, springe vor\n", c.sock.remoteIP().toString().c_str());
      continue;
    }

    size_t idx = c.pos % RING_SIZE;
    size_t n   = std::min<uint64_t>(avail, RING_SIZE - idx);
    n = std::min<size_t>(n, budget);
    if (c.icy) n = std::min<size_t>(n, c.metaLeft);

    int s = sendRaw(c, _ring + idx, n);
    if (s < 0) { closeClient(c, "Sendefehler"); return; }
    if (s == 0) break;
    c.pos += s;
    budget -= s;
    c.lastProgress = millis();
    if (c.icy)
    {
      c.metaLeft -= s;
      if (c.metaLeft == 0) buildMeta(c);
    }
  }

  if (millis() - c.lastProgress > STALL_TIMEOUT_MS) closeClient(c, "nimmt keine Daten an");
}
