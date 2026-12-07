#include "FtpServer.h"
#include "NetUtil.h"
#include <time.h>

void FtpServer::begin(fs::FS &fs, const String &user, const String &password)
{
  _fs = &fs;
  _user = user;
  _password = password;
  _ctrlServer.begin();
  _ctrlServer.setNoDelay(true);
  _dataServer.begin();
  _dataServer.setNoDelay(true);
  Serial.printf("FTP-Server auf Port %u (Benutzer %s)\n", CTRL_PORT, _user.c_str());
}

bool FtpServer::takeChanged(uint32_t quietMs)
{
  if (!_changed || _xfer != Xfer::None || millis() - _lastChange < quietMs) return false;
  _changed = false;
  return true;
}

void FtpServer::changed()
{
  _changed = true;
  _lastChange = millis();
}


// ----------------------------------------------------------------------------
//  Hauptschleife
// ----------------------------------------------------------------------------

void FtpServer::loop()
{
  // neue Steuerverbindung
  // abgebrochene Steuerverbindung erkennen
  if (_session && !ctrlAlive()) closeControl();

  WiFiClient nc = _ctrlServer.accept();
  if (nc)
  {
    if (_session)
    {
      nc.print("421 Nur eine Verbindung gleichzeitig erlaubt.\r\n");
      nc.stop();
    }
    else
    {
      _ctrl = nc;
      _ctrl.setNoDelay(true);
      _session = true;
      _cwd = "/";
      _line = "";
      _userOk = _loggedIn = false;
      _failedLogins = 0;
      _lastActivity = millis();
      Serial.printf("FTP: Verbindung von %s\n", _ctrl.remoteIP().toString().c_str());
      reply(220, "CYD Stream-Server FTP");
    }
  }

  if (!_session)
  {
    // keine Sitzung: liegengebliebene Datenverbindungen abweisen
    WiFiClient stray = _dataServer.accept();
    if (stray) stray.stop();
    return;
  }

  // Datenverbindung annehmen (PASV). Danach nur noch direkt über den Socket
  // lesen/schreiben, nicht über WiFiClient (der puffert selbst).
  if (_pasv && !_dataOpen)
  {
    WiFiClient dc = _dataServer.accept();
    if (dc) { _data = dc; _data.setNoDelay(true); _dataOpen = true; }
  }

  // Befehle lesen (während einer Übertragung nur ABOR/NOOP sinnvoll, die gehen auch)
  while (_ctrl.available())
  {
    char c = _ctrl.read();
    if (c == '\n')
    {
      String l = _line;
      _line = "";
      l.trim();
      if (!l.isEmpty()) handleLine(l);
      if (!_session) return;
    }
    else if (c != '\r' && _line.length() < 512)
    {
      _line += c;
    }
  }

  if (_xfer != Xfer::None) runTransfer();
  else if (millis() - _lastActivity > IDLE_TIMEOUT_MS)
  {
    reply(421, "Zeitüberschreitung");
    closeControl();
  }
}

void FtpServer::reply(int code, const String &text)
{
  String s = String(code) + " " + text + "\r\n";
  _ctrl.write((const uint8_t *)s.c_str(), s.length());
}

bool FtpServer::ctrlAlive()
{
  if (_ctrl.available() > 0) return true;       // gepufferte Befehle erst abarbeiten
  SockState s = socketState(_ctrl.fd());
  return s == SockState::Data || s == SockState::Idle;
}

void FtpServer::closeData()
{
  _data.stop();
  _dataOpen = false;
  _pasv = false;
}

void FtpServer::closeControl()
{
  if (_file) _file.close();
  if (_dir) _dir.close();
  if (_xfer == Xfer::Stor) changed();          // abgebrochener Upload: Datei liegt trotzdem da
  _xfer = Xfer::None;
  closeData();
  if (_session) Serial.println("FTP: Verbindung beendet");
  _ctrl.stop();
  _session = false;
  _loggedIn = _userOk = false;
}


// ----------------------------------------------------------------------------
//  Befehle
// ----------------------------------------------------------------------------

void FtpServer::handleLine(String line)
{
  _lastActivity = millis();
  int sp = line.indexOf(' ');
  String cmd = sp < 0 ? line : line.substring(0, sp);
  String arg = sp < 0 ? String() : line.substring(sp + 1);
  cmd.toUpperCase();
  command(cmd, arg);
}

String FtpServer::resolve(const String &arg) const
{
  String p = arg.startsWith("/") ? arg : (_cwd == "/" ? "/" + arg : _cwd + "/" + arg);
  // "." und ".." auflösen
  String out;
  int i = 0;
  while (i <= (int)p.length())
  {
    int j = p.indexOf('/', i);
    if (j < 0) j = p.length();
    String part = p.substring(i, j);
    if (part == "..")
    {
      int k = out.lastIndexOf('/');
      out = k > 0 ? out.substring(0, k) : String();
    }
    else if (!part.isEmpty() && part != ".")
    {
      out += "/" + part;
    }
    i = j + 1;
  }
  return out.isEmpty() ? String("/") : out;
}

void FtpServer::command(const String &cmd, const String &arg)
{
  // ohne Anmeldung erlaubt
  if (cmd == "USER")
  {
    _userOk = (arg == _user);
    _loggedIn = false;
    reply(331, "Passwort bitte");
    return;
  }
  if (cmd == "PASS")
  {
    if (_userOk && arg == _password)
    {
      _loggedIn = true;
      _failedLogins = 0;
      reply(230, "Angemeldet");
    }
    else
    {
      reply(530, "Benutzer oder Passwort falsch");
      if (++_failedLogins >= 3) closeControl();
    }
    return;
  }
  if (cmd == "QUIT") { reply(221, "Tschüss"); closeControl(); return; }
  if (cmd == "NOOP") { reply(200, "OK"); return; }
  if (cmd == "SYST") { reply(215, "UNIX Type: L8"); return; }
  if (cmd == "FEAT")
  {
    _ctrl.print("211-Features:\r\n UTF8\r\n MLSD\r\n SIZE\r\n MDTM\r\n REST STREAM\r\n EPSV\r\n PASV\r\n211 Ende\r\n");
    return;
  }
  if (cmd == "OPTS") { reply(200, "OK"); return; }      // OPTS UTF8 ON
  if (!_loggedIn) { reply(530, "Bitte anmelden"); return; }

  if (cmd == "PWD" || cmd == "XPWD") { reply(257, "\"" + _cwd + "\" ist das aktuelle Verzeichnis"); return; }
  if (cmd == "CWD" || cmd == "XCWD")
  {
    String p = resolve(arg);
    File d = _fs->open(p);
    bool ok = d && d.isDirectory();
    if (d) d.close();
    if (ok) { _cwd = p; reply(250, "OK"); }
    else reply(550, "Verzeichnis nicht gefunden");
    return;
  }
  if (cmd == "CDUP" || cmd == "XCUP") { _cwd = resolve(".."); reply(250, "OK"); return; }
  if (cmd == "TYPE" || cmd == "MODE" || cmd == "STRU") { reply(200, "OK"); return; }

  if (cmd == "PASV" || cmd == "EPSV")
  {
    closeData();
    _pasv = true;
    if (cmd == "EPSV")
    {
      reply(229, "Passive Mode (|||" + String(DATA_PORT) + "|)");
    }
    else
    {
      IPAddress ip = _ctrl.localIP();
      char b[64];
      snprintf(b, sizeof(b), "Passive Mode (%u,%u,%u,%u,%u,%u)", ip[0], ip[1], ip[2], ip[3], DATA_PORT >> 8, DATA_PORT & 0xFF);
      reply(227, b);
    }
    return;
  }
  if (cmd == "PORT" || cmd == "EPRT") { reply(502, "Nur Passive Mode"); return; }

  if (cmd == "REST") { _restOffset = arg.toInt(); reply(350, "OK"); return; }

  if (cmd == "LIST" || cmd == "NLST" || cmd == "MLSD")
  {
    String a = arg;
    while (a.startsWith("-")) { int s = a.indexOf(' '); a = s < 0 ? String() : a.substring(s + 1); }   // "-la"
    _xferPath = resolve(a);
    startTransfer(cmd == "LIST" ? Xfer::List : cmd == "NLST" ? Xfer::Nlst : Xfer::Mlsd);
    return;
  }
  if (cmd == "RETR") { _xferPath = resolve(arg); startTransfer(Xfer::Retr); return; }
  if (cmd == "STOR" || cmd == "APPE")
  {
    _xferPath = resolve(arg);
    _file = _fs->open(_xferPath, cmd == "APPE" ? FILE_APPEND : FILE_WRITE);
    if (!_file) { reply(550, "Datei kann nicht geschrieben werden"); return; }
    startTransfer(Xfer::Stor);
    return;
  }

  if (cmd == "DELE")
  {
    if (_fs->remove(resolve(arg))) { reply(250, "Gelöscht"); changed(); }
    else reply(550, "Löschen fehlgeschlagen (Datei läuft gerade?)");
    return;
  }
  if (cmd == "MKD" || cmd == "XMKD")
  {
    String p = resolve(arg);
    if (_fs->mkdir(p)) { reply(257, "\"" + p + "\" angelegt"); changed(); }
    else reply(550, "Anlegen fehlgeschlagen");
    return;
  }
  if (cmd == "RMD" || cmd == "XRMD")
  {
    if (_fs->rmdir(resolve(arg))) { reply(250, "Gelöscht"); changed(); }
    else reply(550, "Löschen fehlgeschlagen (Verzeichnis nicht leer?)");
    return;
  }
  if (cmd == "RNFR")
  {
    _renameFrom = resolve(arg);
    if (_fs->exists(_renameFrom)) reply(350, "Neuen Namen bitte");
    else { _renameFrom = ""; reply(550, "Nicht gefunden"); }
    return;
  }
  if (cmd == "RNTO")
  {
    if (!_renameFrom.isEmpty() && _fs->rename(_renameFrom, resolve(arg))) { reply(250, "Umbenannt"); changed(); }
    else reply(550, "Umbenennen fehlgeschlagen");
    _renameFrom = "";
    return;
  }
  if (cmd == "SIZE" || cmd == "MDTM")
  {
    File f = _fs->open(resolve(arg));
    if (!f || f.isDirectory()) { if (f) f.close(); reply(550, "Nicht gefunden"); return; }
    if (cmd == "SIZE") reply(213, String((uint32_t)f.size()));
    else
    {
      time_t t = f.getLastWrite();
      struct tm tm;
      gmtime_r(&t, &tm);
      char b[20];
      strftime(b, sizeof(b), "%Y%m%d%H%M%S", &tm);
      reply(213, b);
    }
    f.close();
    return;
  }
  if (cmd == "ABOR")
  {
    if (_xfer != Xfer::None) endTransfer(426, "Abgebrochen");
    reply(226, "OK");
    return;
  }
  reply(502, "Befehl nicht unterstützt");
}


// ----------------------------------------------------------------------------
//  Datenübertragung
// ----------------------------------------------------------------------------

void FtpServer::startTransfer(Xfer t)
{
  if (!_pasv)
  {
    if (_file) _file.close();
    reply(425, "Erst PASV senden");
    return;
  }
  if (t == Xfer::Retr)
  {
    _file = _fs->open(_xferPath, FILE_READ);
    if (!_file || _file.isDirectory())
    {
      if (_file) _file.close();
      reply(550, "Datei nicht gefunden");
      return;
    }
    if (_restOffset) _file.seek(_restOffset);
  }
  else if (t != Xfer::Stor)
  {
    _dir = _fs->open(_xferPath);
    if (!_dir) { reply(550, "Verzeichnis nicht gefunden"); return; }
    if (!_dir.isDirectory())
    {
      // LIST auf eine Datei: nur diese eine Zeile
      _file = _dir;
      _dir = File();
    }
  }
  _restOffset = 0;
  _xfer = t;
  _xferStarted = false;
  _xferRequested = millis();
  _bufLen = _bufPos = 0;
  reply(150, "Datenverbindung wird geöffnet");
}

void FtpServer::endTransfer(int code, const char *text)
{
  if (_file) _file.close();
  if (_dir) _dir.close();
  if (_xfer == Xfer::Stor) changed();
  _xfer = Xfer::None;
  closeData();
  reply(code, text);
}


static String fmtListLine(File &e, bool mlsd)
{
  bool   dir  = e.isDirectory();
  String name = e.name();
  int    sl   = name.lastIndexOf('/');
  if (sl >= 0) name = name.substring(sl + 1);
  time_t t = e.getLastWrite();
  struct tm tm;
  gmtime_r(&t, &tm);
  char b[96];
  if (mlsd)
  {
    char ts[20];
    strftime(ts, sizeof(ts), "%Y%m%d%H%M%S", &tm);
    if (dir) snprintf(b, sizeof(b), "type=dir;modify=%s; ", ts);
    else     snprintf(b, sizeof(b), "type=file;size=%u;modify=%s; ", (unsigned)e.size(), ts);
  }
  else
  {
    char ts[16];
    strftime(ts, sizeof(ts), "%b %d  %Y", &tm);
    snprintf(b, sizeof(b), "%s 1 cyd cyd %10u %s ", dir ? "drwxr-xr-x" : "-rw-r--r--", dir ? 0u : (unsigned)e.size(), ts);
  }
  return String(b) + name + "\r\n";
}

/** Nächste Verzeichniszeilen in den Puffer. false = Verzeichnis zu Ende. */
bool FtpServer::fillListing()
{
  _bufLen = _bufPos = 0;
  if (_file)   // LIST auf eine einzelne Datei
  {
    String l = (_xfer == Xfer::Nlst) ? String(_file.name()) + "\r\n" : fmtListLine(_file, _xfer == Xfer::Mlsd);
    _file.close();
    size_t n = std::min(l.length(), sizeof(_buf));
    memcpy(_buf, l.c_str(), n);
    _bufLen = n;
    return true;
  }
  if (!_dir) return false;

  for (int i = 0; i < 16; i++)
  {
    File e = _dir.openNextFile();
    if (!e) { _dir.close(); break; }
    String l;
    if (_xfer == Xfer::Nlst)
    {
      String name = e.name();
      int sl = name.lastIndexOf('/');
      l = (sl >= 0 ? name.substring(sl + 1) : name) + "\r\n";
    }
    else l = fmtListLine(e, _xfer == Xfer::Mlsd);
    e.close();
    if (_bufLen + l.length() > sizeof(_buf)) break;     // sehr lange Namen: Rest verwerfen (selten)
    memcpy(_buf + _bufLen, l.c_str(), l.length());
    _bufLen += l.length();
  }
  return _bufLen > 0;
}

void FtpServer::runTransfer()
{
  // auf die Datenverbindung warten
  if (!_dataOpen)
  {
    if (millis() - _xferRequested > DATA_TIMEOUT_MS) endTransfer(425, "Keine Datenverbindung");
    return;
  }
  _xferStarted = true;
  int fd = _data.fd();
  size_t budget = BUDGET;

  if (_xfer == Xfer::Stor)
  {
    // Upload: lesen, bis die Gegenstelle die Datenverbindung schliesst
    while (budget > 0)
    {
      int n = socketRecv(fd, _buf, std::min(sizeof(_buf), budget));
      if (n == 0) return;                                         // gerade nichts da
      if (n == -1) { endTransfer(226, "Übertragung abgeschlossen"); return; }
      if (n < 0)   { endTransfer(426, "Datenverbindung abgebrochen"); return; }
      if (_file.write(_buf, n) != (size_t)n) { endTransfer(552, "Schreibfehler (SD-Karte voll?)"); return; }
      budget -= n;
    }
    return;
  }

  // Senden: LIST/NLST/MLSD/RETR
  while (budget > 0)
  {
    if (_bufPos >= _bufLen)
    {
      bool more;
      if (_xfer == Xfer::Retr)
      {
        int n = _file.read(_buf, sizeof(_buf));
        _bufLen = n > 0 ? n : 0;
        _bufPos = 0;
        more = n > 0;
      }
      else more = fillListing();
      if (!more) { endTransfer(226, "Übertragung abgeschlossen"); return; }
    }
    int s = socketSend(fd, _buf + _bufPos, std::min(_bufLen - _bufPos, budget));
    if (s < 0) { endTransfer(426, "Datenverbindung abgebrochen"); return; }
    if (s == 0) return;
    _bufPos += s;
    budget -= s;
  }
}
