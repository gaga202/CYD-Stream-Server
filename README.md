# CYD Stream-Server

![CYD Stream-Server](bilder/projektbild.png)

Ein eigener kleiner Webradio-Sender auf einem **ESP32-2432S028R** („Cheap Yellow Display“, CYD). Er spielt die MP3-Dateien von der SD-Karte nacheinander und endlos im Kreis ab und sendet sie als Livestream ins WLAN.

Gedacht als Gegenstück zum Webradio [Radio Lala](https://github.com/gaga202/Home-Assistant-Internetradio-mit-CYD) ([Projektseite](https://www.gluth.mobi/index.php/projekte/14-radio-lala)): Dort trägt man einfach die Adresse dieses Senders ein. Browser, VLC, Home Assistant usw. spielen den Stream ebenfalls.

| Dienst | Adresse |
|---|---|
| Stream | `http://<IP>:8000/stream.mp3` |
| Weboberfläche | `http://<IP>/` |
| FTP | `ftp://<IP>` (Benutzer/Passwort: `cyd` / `cyd`, änderbar) |

---

## Funktionen

- Spielt alle `*.mp3` im Musikordner und seinen Unterordnern ab, alphabetisch oder gemischt, endlos.
- **Kein Umkodieren**: Die MP3-Daten werden unverändert weitergereicht. Der ESP32 zerlegt sie nur in Frames und gibt sie **in Echtzeit** aus, wie ein echter Sender.
- **Saubere Übergänge**: ID3-Tags, Xing/LAME-Kopfframes und Datenmüll zwischen den Frames werden nicht mitgesendet.
- **Titelanzeige im Radio** über ICY-Metadaten („Interpret - Titel“). Die Angaben kommen aus dem ID3-Tag, notfalls aus dem Dateinamen.
- Bis zu **4 Hörer** gleichzeitig, alle hören dasselbe Programm. Neue Hörer bekommen zuerst ca. 1,5 s auf einmal (bei 128 kbit/s), damit die Wiedergabe sofort startet.
- **Weboberfläche**: zeigt, was gerade läuft, mit den Tasten zurück, Pause, weiter und Zufall. Dazu alle Einstellungen, Playlist neu einlesen und Neustart.
- **WLAN-Einrichtungsportal**: Ohne WLAN-Verbindung öffnet der CYD sein eigenes WLAN **„CYD-Stream-Setup“**, und die Einstellungsseite erscheint automatisch.
- **FTP-Server**: Musik und `config.txt` lassen sich ändern, ohne die Karte auszubauen. Die Playlist wird danach automatisch neu eingelesen.
- **Home Assistant** über MQTT: erscheint automatisch als Gerät mit laufendem Titel, Hörern, Wiedergabe-/Zufall-Schalter und Tasten für weiter, zurück und Neustart.
- **Display** (Hochformat): Stream-Adresse, Hörer, laufendes Stück, Fortschritt, Adresse der Weboberfläche und FTP-Zugang. Der Touch wird nicht benutzt.

---

## Teile

| Anzahl | Teil |
|---|---|
| 1 | ESP32-2432S028R (CYD) |
| 1 | microSD-Karte, FAT32 formatiert (bis 32 GB problemlos) |
| 1 | Handelsübliches USB-Netzteil 5 V, das CYD braucht nicht viel Strom |

---

## Software

### Arduino IDE

1. **ESP32-Boardpaket** von Espressif, Version 3.x (getestet mit **3.3.12**).
2. Bibliotheken über den Bibliotheksverwalter installieren, alle auch im Radio-Projekt benutzt:

| Bibliothek | getestete Version |
|---|---|
| **LovyanGFX** | 1.2.x |
| **ESP Async WebServer** (ESP32Async) | 3.12.0 |
| **Async TCP** (ESP32Async) | 3.5.0 |

   WLAN, SD, mDNS und DNSServer gehören zum Boardpaket. Eine FTP-Bibliothek ist nicht nötig, der FTP-Server ist eingebaut.

3. Board-Einstellungen:

| Einstellung | Wert |
|---|---|
| Board | **ESP32 Dev Module** |
| Partition Scheme | **Huge APP (3MB No OTA/1MB SPIFFS)** |
| Upload Speed | 921600 (bei Problemen 460800) |

4. Der Ordner muss `CYD_StreamServer` heißen (wie die `.ino`-Datei). `CYD_StreamServer.ino` öffnen und hochladen.

### arduino-cli

```powershell
arduino-cli compile --fqbn esp32:esp32:esp32:PartitionScheme=huge_app CYD_StreamServer
```

```powershell
arduino-cli upload --fqbn esp32:esp32:esp32:PartitionScheme=huge_app -p COM10 CYD_StreamServer
```

---

## Erste Inbetriebnahme

1. MP3-Dateien auf eine FAT32-Karte kopieren, ins Hauptverzeichnis oder in Unterordner. Karte in den CYD stecken.
2. CYD einschalten. Ist noch kein WLAN eingetragen, zeigt das Display **„WLAN einrichten“**.
3. Mit dem Handy oder Laptop das WLAN **CYD-Stream-Setup** verbinden (offen, ohne Passwort). Die Einstellungsseite öffnet sich automatisch. Falls nicht, im Browser `http://192.168.4.1/` aufrufen.
4. **Suchen** tippen, das eigene WLAN in der Liste antippen (nur 2,4 GHz!), Passwort eingeben, **Speichern**.
5. Der CYD startet neu und verbindet sich. Auf dem Display stehen jetzt die Stream-Adresse (gelb), die Weboberfläche und der FTP-Zugang.

Wer mag, kann stattdessen die Vorlage [`config.txt`](config.txt) ausfüllen und auf die Karte kopieren.

Kommt der CYD später nicht ins WLAN (falsches Passwort, Router aus), öffnet er nach 30 s wieder das Einrichtungsportal. Ist das Portal 5 Minuten lang unbenutzt, startet er neu und versucht es erneut mit dem eingetragenen WLAN.

---

## Im Radio eintragen

1. Die gelbe Adresse vom Display abschreiben oder aus der Weboberfläche kopieren, z. B. `http://192.168.178.60:8000/stream.mp3`.
2. Auf der Konfigurationsseite des Radios (`http://<IP-des-Radios>/`) in einem freien Senderspeicher eintragen.
3. Den Sender am Radio wählen. Nach ca. 1 s läuft die Musik, Interpret und Titel erscheinen auf dem Radio.

**Wichtig: feste IP-Adresse.** Das Radio braucht eine Adresse, die sich nicht ändert. Dafür im Router eine **feste DHCP-Zuordnung** für den CYD einrichten (Hostname `cyd-stream`) oder in der Weboberfläche unter *Netzwerk* eine feste IP eintragen.

`http://cyd-stream.local/` (mDNS) funktioniert in Browsern am PC, Mac und Handy. Das Radio kann `.local`-Namen aber in der Regel **nicht** auflösen, dort also die IP-Adresse verwenden.

---

## Weboberfläche

`http://<IP>/`, die Adresse steht unten auf dem Display.

![Weboberfläche](bilder/weboberflaeche.png)

- **Jetzt läuft**: Interpret, Titel, Fortschritt, Format sowie die Tasten zurück (in den ersten 3 s voriges Stück, danach Stück von vorn), Pause/Weiter, nächstes Stück und Zufall. In der Pause wird Stille gesendet, die Radios bleiben verbunden.
- **Stream**: Adresse für das Radio, Zahl der Hörer, FTP, WLAN-Signal, MQTT-Verbindung, Laufzeit, außerdem *Playlist neu einlesen* und *Neustart*.
- **Einstellungen**: WLAN (mit Suche), Sendername, Musikordner, Stream-Port, Zufall beim Start, Display-Ausrichtung, feste IP, FTP-Zugang und Passwort der Weboberfläche. *Speichern* schreibt `config.txt` neu und startet den CYD neu. Leere Passwortfelder bedeuten „unverändert“.

Mit einem **Passwort der Weboberfläche** fragt der Browser nach Benutzer `admin` und diesem Passwort. Im Einrichtungsportal gibt es keinen Passwortschutz, es ist ja nur in der Nähe des CYD erreichbar.

---

## FTP

| | |
|---|---|
| Server | IP des CYD, Port 21 |
| Benutzer / Passwort | `cyd` / `cyd`, bitte in der Weboberfläche ändern |
| Modus | **Passiv** (Datenport 50021) |
| Verbindungen | **nur eine gleichzeitig** |

- **FileZilla**: Servermanager → Übertragungseinstellungen → Übertragungsmodus *Passiv*, Haken bei *Anzahl der Verbindungen begrenzen* und *1* eintragen. Ohne diese Einstellung öffnet FileZilla eine zweite Verbindung und bekommt „421“.
- **Windows-Explorer**: `ftp://cyd@<IP>/` in die Adresszeile eingeben.
- Hoch- und Herunterladen, Löschen, Umbenennen und Ordner anlegen funktionieren. 3 s nach der letzten Änderung liest der CYD die Playlist neu ein. Das laufende Stück spielt dabei weiter.
- Das gerade laufende Stück kann nicht gelöscht werden, solange es läuft.
- Die Dateien `.playlist.txt` (Playlist) und `.playlist.new` legt der CYD selbst an. Sie werden bei jedem Einlesen neu geschrieben und können gelöscht werden.
- Übertragen wird mit ca. 300 bis 600 KB/s, denn der Livestream hat Vorrang. Für große Musiksammlungen ist ein Kartenleser schneller.

---

## Home Assistant (MQTT)

Der CYD meldet sich über MQTT bei Home Assistant an und erscheint dort automatisch als Gerät (MQTT Discovery).

**Voraussetzung:** In Home Assistant läuft ein MQTT-Broker (z. B. das Add-on *Mosquitto broker*), und die Integration *MQTT* ist eingerichtet.

**Einrichten:** Weboberfläche → Einstellungen → *MQTT / Home Assistant*:

| Feld | Inhalt |
|---|---|
| Broker | IP-Adresse oder Name des Brokers, z. B. `192.168.178.10` oder `homeassistant.local`. Leer = MQTT aus |
| Port | 1883 |
| Benutzer / Passwort | Zugang zum Broker (beim Mosquitto-Add-on ein Home-Assistant-Benutzer) |
| Topic | leer = Hostname (`cyd-stream`) |

Nach dem Speichern startet der CYD neu. Der Verbindungsstatus steht in der Weboberfläche unter *Stream → MQTT*.

**In Home Assistant:**

| Art | Entitäten |
|---|---|
| Sensoren | Titel, Interpret, Stück („12 / 238“), Hörer, Format, WLAN-Signal, Laufzeit, Stream-Adresse |
| Schalter | Wiedergabe (an = läuft, aus = Pause), Zufall |
| Auswahl | Musikordner: alle Ordner der Karte mit MP3s (bis 4 Ebenen, höchstens 60), `/` = alles. Die Auswahl wechselt sofort, beginnt mit dem ersten Stück und wird als `music_dir` gespeichert. |
| Tasten | Weiter, Zurück, Playlist neu einlesen, Neustart |

Fällt der CYD aus, setzt der Broker ihn auf „nicht verfügbar“ (Last Will).

**Topics** (für eigene Automationen, `<topic>` = Hostname):

| Topic | Inhalt |
|---|---|
| `<topic>/status` | `online` / `offline` |
| `<topic>/state` | Zustand als JSON (title, artist, track, listeners, playing, shuffle, format, stream_url, ip, folder, rssi, uptime) |
| `<topic>/cmd/play` | `ON` = abspielen, `OFF` = Pause |
| `<topic>/cmd/shuffle` | `ON` / `OFF` |
| `<topic>/cmd/folder` | Ordner, z. B. `/Fruehling` oder `/` |
| `<topic>/cmd/next`, `prev`, `rescan`, `restart` | beliebiger Inhalt |

Der MQTT-Client blockiert nie: Ist der Broker nicht erreichbar, versucht der CYD es alle 10 s bis 2 min erneut, und der Stream läuft ungestört weiter. Nur die Namensauflösung (`homeassistant.local`) kann beim ersten Versuch bis zu 1,5 s dauern. Eine feste IP-Adresse des Brokers vermeidet das.

---

## MP3-Format

Am besten haben alle Dateien dasselbe Format, z. B. **128 kbit/s, 44,1 kHz, Stereo**. Wechselt die Samplerate (44,1 → 48 kHz) oder Mono/Stereo zwischen zwei Stücken, startet der Decoder im Radio kurz neu. Unterschiedliche Bitraten und VBR machen nichts.

Umwandeln mit [ffmpeg](https://ffmpeg.org). Alle MP3s im aktuellen Ordner nach `out\`, Titel und Interpret bleiben erhalten, Coverbilder werden entfernt:

```powershell
New-Item -ItemType Directory -Force out | Out-Null; Get-ChildItem *.mp3 | ForEach-Object { ffmpeg -hide_banner -loglevel error -i $_.FullName -map 0:a -c:a libmp3lame -b:a 128k -ar 44100 -ac 2 -map_metadata 0 -id3v2_version 3 (Join-Path out $_.Name) }
```

Nur MP3 wird gesendet (MPEG-1/2/2.5 Layer III, auch VBR), kein FLAC, M4A oder OGG.

---

## config.txt

Alle Einstellungen stehen in `/config.txt` auf der SD-Karte. Die Weboberfläche schreibt die Datei beim Speichern komplett neu, Kommentare von Hand gehen dabei verloren. Vorlage mit Erklärungen: [`config.txt`](config.txt).

| Schlüssel | Standard | Bedeutung |
|---|---|---|
| `ssid`, `password` | – | WLAN (2,4 GHz) |
| `name` | CYD-Stream | Sendername (Display, `icy-name`) |
| `music_dir` | `/` | Musikordner, Unterordner werden mit durchsucht (bis 4 Ebenen, max. 3000 Dateien) |
| `shuffle` | nein | Zufallswiedergabe beim Start |
| `stream_port` | 8000 | Port des Streams |
| `hostname` | cyd-stream | Name im WLAN / mDNS |
| `ip`, `gateway`, `subnet`, `dns` | leer | feste IP-Adresse, leer = DHCP |
| `ftp_user`, `ftp_password` | cyd / cyd | FTP-Zugang |
| `web_password` | leer | Passwort der Weboberfläche (Benutzer `admin`) |
| `mqtt_host` | leer | MQTT-Broker für Home Assistant, leer = aus |
| `mqtt_port` | 1883 | Port des Brokers |
| `mqtt_user`, `mqtt_password` | leer | Zugang zum Broker |
| `mqtt_topic` | leer | eigener Topic, leer = Hostname |
| `rotation` | 3 | 3 = hoch/USB unten, 1 = hoch/USB oben, 2 = quer/USB links, 0 = quer/USB rechts |

---

## Technische Details

- **Taktung**: Jeder MP3-Frame hat eine feste Dauer (1152 Samples bei MPEG-1, z. B. 26,12 ms bei 44,1 kHz). Der Server schreibt die Frames genau in diesem Takt in einen 32-KB-Ringpuffer. Jeder Hörer liest daraus an seiner eigenen Position.
- **Langsame Hörer**: Läuft ein Hörer mehr als ca. 1,7 s hinterher (bei 128 kbit/s), springt er nach vorn, statt getrennt zu werden. Nimmt ein Hörer 20 s lang gar nichts an, wird er getrennt.
- **HTTP-Antwort des Streams**: `HTTP/1.0 200 OK`, `audio/mpeg`, ohne Length und Chunked-Encoding, mit `icy-name`, `icy-br` und `icy-metaint: 16000`, letzteres nur bei `Icy-MetaData: 1`. Die Metadaten sind UTF-8 mit höchstens 176 Bytes Titel, weil die audio-tools-Bibliothek des Radios Blöcke über 200 Bytes verwirft.
- **Alles in einer Schleife**: Stream, Lesen von der SD-Karte, FTP und MQTT laufen nacheinander in `loop()` und blockieren nie lange. So greift immer nur ein Programmteil auf die SD-Karte zu. Die Weboberfläche läuft im eigenen Task von AsyncTCP und gibt Befehle über eine abgesicherte Warteschlange weiter.
- **Touch**: Der Touch wird nicht benutzt. Dadurch bleibt der SPI-Bus VSPI frei für die SD-Karte.
- **Speicher**: Der WLAN-Treiber braucht bei viel Verkehr kurzzeitig 40 KB und mehr. Deshalb liegt die Playlist als `.playlist.txt` auf der Karte, und im RAM stehen nur die Positionen der Zeilen (4 Byte je Stück). Im Einrichtungsportal laufen Stream, FTP und Playlist gar nicht. Die Weboberfläche nimmt höchstens 4 Anfragen gleichzeitig an und verwirft neue, wenn der Speicher knapp wird.

---

## Fehlersuche

| Problem | Ursache / Abhilfe |
|---|---|
| „Keine SD-Karte gefunden“ | Karte nicht FAT32 oder nicht richtig eingesteckt. In `CYD_StreamServer.ino` `SD_FREQ` auf `10000000` senken. |
| Display zeigt „WLAN einrichten“ | Kein WLAN eingetragen oder keine Verbindung. Der Grund steht in der dritten Zeile, z. B. „Passwort falsch?“ oder „WLAN nicht gefunden (nur 2,4 GHz)“. Mit „CYD-Stream-Setup“ verbinden und neu einstellen. |
| Portal-Seite öffnet sich nicht von selbst | Im Browser `http://192.168.4.1/` aufrufen. Mobile Daten am Handy ggf. kurz ausschalten. |
| Home Assistant findet den CYD nicht | In der Weboberfläche unter *Stream → MQTT* steht der Grund, z. B. „Benutzer/Passwort abgelehnt“ oder „Broker nicht erreichbar“. In Home Assistant muss die MQTT-Integration eingerichtet sein. |
| „Keine abspielbaren MP3-Dateien“ | Musikordner falsch oder keine echten MP3s. Die Karte wird alle 30 s neu gelesen. |
| Radio meldet keinen Empfang | Adresse mit `:8000` eingetragen? Im Browser am PC testen. |
| FileZilla: „421 Nur eine Verbindung“ | In FileZilla die Verbindungen auf 1 begrenzen, siehe [FTP](#ftp). |
| FTP: Verbindung klappt, Verzeichnisliste nicht | Passiven Modus einstellen. Eine Firewall darf Port 50021 nicht blockieren. |
| Weboberfläche fragt nach Passwort | Benutzer `admin` und das eingestellte Passwort eingeben. Vergessen? `web_password =` in `config.txt` per FTP oder Kartenleser leeren. |
| Knacken bzw. kurze Pause beim Stückwechsel | Die Dateien haben verschiedene Sampleraten, siehe [MP3-Format](#mp3-format). |

Der serielle Monitor (115200 Baud) zeigt IP-Adresse, WLAN-Fehlergründe, laufendes Stück, Hörer und FTP-Verbindungen.

---

## Dateien

| Datei | Inhalt |
|---|---|
| `CYD_StreamServer.ino` | Ablauf: SD, Konfiguration, WLAN/Portal, Sendetakt, Befehle |
| `Mp3Source.*` | Playlist, Frame-Erkennung, ID3-Tags, Stille-Frames |
| `StreamServer.*` | HTTP/ICY-Stream, Ringpuffer, Hörerverwaltung |
| `WebUi.*`, `WebPage.h` | Weboberfläche, API, Captive Portal |
| `FtpServer.*` | FTP-Server für die SD-Karte |
| `MqttClient.*` | MQTT-Client (nicht blockierend) |
| `HomeAssistant.*` | Home-Assistant-Anbindung: Discovery, Zustand, Befehle |
| `Ui.*` | Display |
| `Config.*` | Lesen und Schreiben von `config.txt` |
| `lgfx_cyd.h` | LovyanGFX-Einstellungen für den CYD |
| `Calibri*pt8b.h` | Fonts mit Umlauten, aus dem Radio-Projekt übernommen |
| `config.txt` | Vorlage für die SD-Karte |

---

## Danksagung

- **Charles Geiser** (<https://www.dodeka.ch>): CYD-Internetradio, aus dem die Display-Einstellungen und die Schriften des Radio-Projekts stammen
- **lovyan03**: [LovyanGFX](https://github.com/lovyan03/LovyanGFX) für das Display
- **ESP32Async**: [ESPAsyncWebServer](https://github.com/ESP32Async/ESPAsyncWebServer) und [AsyncTCP](https://github.com/ESP32Async/AsyncTCP) für die Weboberfläche
- **Espressif**: [Arduino-ESP32](https://github.com/espressif/arduino-esp32) (WLAN, SD, mDNS, DNS-Server)
- **Kris Kasprzak**: [FontConvert](https://github.com/KrisKasprzak/FontConvert) für die Schriften mit Umlauten
- **Claude** (KI-Assistent von Anthropic): Die Firmware ist zusammen mit Claude entstanden, vom Sendetakt über die Weboberfläche bis zum FTP-Server.
- CYD-Community: [ESP32-Cheap-Yellow-Display](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display)

Für die verwendeten Bibliotheken gelten deren jeweilige Lizenzen.

## Lizenz

Frei für private, nicht kommerzielle Nutzung, Anpassung und kostenlose Weitergabe mit Lizenzhinweis. Kommerzielle Nutzung, Einbau in verkaufte Produkte, Verkauf und Download-Portale nur mit Zustimmung. Ohne Gewähr. Siehe [LIZENZ.txt](LIZENZ.txt).

CROFT-Works · Dennis Gluth · <https://www.gluth.mobi>
