/**
 * Datei    StreamServer.h / StreamServer.cpp
 *
 * Zweck    Kleiner Shoutcast/Icecast-artiger HTTP-Server für einen
 *          MP3-Livestream.
 *
 *          - Die Frames werden in Echtzeit in einen Ringpuffer geschrieben
 *            (pushFrame). Alle Hörer lesen aus diesem Puffer, jeder an seiner
 *            eigenen Position, und hören dasselbe Programm.
 *          - Neue Hörer bekommen zuerst die letzten ca. 2 s auf einmal
 *            ("Burst"), damit ihr Puffer sofort gefüllt ist und die
 *            Wiedergabe ohne Wartezeit beginnt.
 *          - Fragt der Hörer mit "Icy-MetaData: 1" an (macht das Radio, das
 *            ICYStream der audio-tools benutzt), werden alle 16000 Bytes
 *            ICY-Metadaten eingefügt: StreamTitle='Interpret - Titel';
 *          - Gesendet wird nicht blockierend: Ein langsamer Hörer hält weder
 *            die anderen noch das Display auf.
 *
 *          Antwort: "HTTP/1.0 200 OK", Content-Type audio/mpeg, keine Länge,
 *          kein Chunked-Encoding. Das verstehen das Radio, Browser, VLC usw.
 */
#pragma once
#include <Arduino.h>
#include <WiFi.h>

class StreamServer
{
public:
  bool begin(uint16_t port, const String &name);
  void pushFrame(const uint8_t *data, size_t len, uint16_t bitrateKbps);
  void setTitle(const String &title);
  void loop();
  int  listeners() const;

private:
  static const int      MAX_CLIENTS   = 4;
  static const size_t   RING_SIZE     = 32 * 1024;   // ca. 2 s bei 128 kbit/s (mehr fehlt dem WLAN als Reserve)
  static const uint32_t BURST_SECONDS = 2;
  static const uint32_t META_INT      = 16000;       // Bytes Audio zwischen zwei Metadatenblöcken
  static const size_t   MAX_TITLE     = 176;         // audio-tools verwirft Metadaten > 200 Bytes
  static const int      FRAME_SLOTS   = 512;         // gemerkte Frame-Anfänge im Ringpuffer
  static const uint32_t REQUEST_TIMEOUT_MS = 3000;
  static const uint32_t STALL_TIMEOUT_MS   = 20000;  // Hörer nimmt so lange nichts an -> trennen

  enum class State : uint8_t { Free, Request, Streaming };

  struct Client
  {
    WiFiClient sock;
    State      state = State::Free;
    String     request;
    uint32_t   since = 0;           // Zeitpunkt der Verbindung
    uint32_t   lastProgress = 0;    // letzter erfolgreicher Versand
    uint64_t   pos = 0;             // Leseposition im Gesamtstrom
    bool       icy = false;
    uint32_t   metaLeft = 0;        // Audio-Bytes bis zum nächsten Metadatenblock
    uint8_t    meta[1 + 12 * 16];   // Längenbyte + max. 192 Bytes Text
    uint16_t   metaLen = 0, metaSent = 0;
    uint32_t   titleVer = 0;        // zuletzt an diesen Hörer gesendeter Titel
  };

  void     acceptClients();
  void     readRequest(Client &c);
  void     handleRequest(Client &c);
  void     sendData(Client &c);
  void     buildMeta(Client &c);
  void     reply(Client &c, const char *status);
  void     closeClient(Client &c, const char *why);
  int      sendRaw(Client &c, const uint8_t *p, size_t n);
  uint64_t burstStart() const;

  WiFiServer *_server = nullptr;
  Client      _clients[MAX_CLIENTS];
  String      _name;

  uint8_t    *_ring = nullptr;
  uint64_t    _head = 0;                  // insgesamt geschriebene Bytes
  uint64_t    _frames[FRAME_SLOTS];       // Startpositionen der letzten Frames
  int         _frameIdx = 0;
  uint16_t    _bitrate  = 0;

  String      _title;
  uint32_t    _titleVer = 0;
};
