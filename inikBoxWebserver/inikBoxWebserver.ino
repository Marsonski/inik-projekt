/*
  IniK-Box - Messwerte auf dem Display, auf einer eigenen Webseite,
  4-Seiten-Menue (inkl. Nachricht) per Taster und Webseite, Warnung per RGB-LED,
  Seite /ueber sowie optionaler Access-Point-Modus (192.168.4.1)
  Informatik im Kontext, WiSe 26/27 - Uebungszettel 08, Aufgabe 4

  Hardware: Carenuity C3 Mini auf der Platine IniK-Box v1.3
  In der Arduino IDE als Board "LOLIN C3 MINI" auswaehlen.

  Pin         Funktion
  ----------  ------------------------------------------
  GPIO 4      roter Taster     - zurueck zur ersten Seite (Index 0)
  GPIO 5      schwarzer Taster - weiter ((menuIndex + 1) % 4)
  GPIO 7      RGB-LED (WS2812B) - Warnung bei Luftfeuchte < 30% oder > 60%
  GPIO 8      SDA (I2C) - Sensor und Display
  GPIO 10     SCL (I2C) - Sensor und Display

  Bauteile am I2C-Bus und ihre Adressen
  BMP280   0x77   Luftdruck und Temperatur
  AHT20    0x38   Luftfeuchte und Temperatur
  Display  0x3C   OLED, 64 x 48 Pixel

  Benoetigte Bibliotheken (Bibliotheksverwalter der Arduino IDE):
  U8g2, Adafruit AHTX0, Adafruit BMP280 Library, Adafruit NeoPixel
  WiFi und WebServer gehoeren zum ESP32-Boardpaket und muessen nicht
  installiert werden.

  WLAN-Name und Passwort stehen in der Datei zugangsdaten.h, nicht hier.
  Trag dort dein WLAN ein. Damit die Datei nicht in dein Repository kommt,
  traegst du zugangsdaten.h in die Datei .gitignore deines Repositorys ein.

  Aufbau nach dem EVA-Prinzip:
  messen()              Eingabe      - Werte vom Sensor holen
  zeigeAufDisplay()     Ausgabe 1a   - Alle Werte auf das Display
  zeigeWert(int i)      Ausgabe 1b   - Ausgewaehlte Seite (0..3) auf das Display
  sendeSeite()          Ausgabe 2a   - Werte, Formular, Nachricht und Links an den Browser
  sendeUeber()          Ausgabe 2b   - Steckbrief und Ziele unter /ueber
  nimmNachricht()       Steuerung    - Route /nachricht nimmt Text an und springt auf Seite 3
  handleWeiter()        Steuerung    - Route /weiter schaltet um eine Seite weiter
  handleStart()         Steuerung    - Route /start springt auf Seite 0 zurueck
  aktualisiereWarnung() Ausgabe 3    - Warnung per LED bei kritischer Luftfeuchte
*/

#include <Wire.h>
#include <U8g2lib.h>
#include <Adafruit_AHTX0.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_NeoPixel.h>
#include <WiFi.h>
#include <WebServer.h>
#include "zugangsdaten.h"

// Auf true setzen, wenn die Box ohne fremdes WLAN ihr eigenes WLAN (192.168.4.1) oeffnen soll:
const bool EIGENES_WLAN_AP = false;
const char* AP_SSID = "IniK-Box-Vorname";
const char* AP_PASS = "mindestens8";

U8G2_SSD1306_64X48_ER_F_HW_I2C display(U8G2_R0, U8X8_PIN_NONE);
Adafruit_AHTX0  aht;
Adafruit_BMP280 bmp;
WebServer server(80);        // 80 ist der uebliche Port fuer Webseiten

const int PIN_LED = 7;       // RGB-LED an GPIO 7
Adafruit_NeoPixel led(1, PIN_LED, NEO_GRB + NEO_KHZ800);

const int TASTER_ROT     = 4;   // zurueck zur ersten Seite
const int TASTER_SCHWARZ = 5;   // weiter

const int ANZAHL_SEITEN = 4;    // 0: Temp, 1: Feuchte, 2: Druck, 3: Nachricht
int menuIndex    = 0;
int letzterIndex = -1;

String nachricht = "";

float temperatur = 0;        // Grad Celsius
float feuchte    = 0;        // Prozent relative Luftfeuchte
float druck      = 0;        // Hektopascal

unsigned long letzteMessung = 0;
const unsigned long MESS_ABSTAND = 2000;   // alle 2 Sekunden messen

unsigned long letztesBlinken = 0;
const unsigned long BLINK_INTERVALL = 500; // alle 500 ms umschalten
bool warnLedAn = false;

bool istLuftfeuchteKritisch() {
  return !isnan(feuchte) && (feuchte < 30.0 || feuchte > 60.0);
}

String aktuelleAdresseText() {
  if (EIGENES_WLAN_AP) {
    return WiFi.softAPIP().toString();
  }
  if (WiFi.status() == WL_CONNECTED) {
    return WiFi.localIP().toString();
  }
  return "kein WLAN";
}

void zeichneNachrichtAufDisplay() {
  display.setFont(u8g2_font_6x10_tf);
  display.setCursor(0, 10);
  display.print("Nachricht:");

  const int maxZeichenProZeile = 10;
  int yPos = 21;
  int startPos = 0;
  int len = nachricht.length();

  while (startPos < len && yPos <= 37) {
    int chunkLen = min(maxZeichenProZeile, len - startPos);
    String zeile = nachricht.substring(startPos, startPos + chunkLen);
    display.setCursor(0, yPos);
    display.print(zeile);
    startPos += chunkLen;
    yPos += 10;
  }
}

// ---------- Eingabe ----------
void messen() {
  temperatur = bmp.readTemperature();

  sensors_event_t f, t;
  aht.getEvent(&f, &t);
  feuchte = f.relative_humidity;

  druck = bmp.readPressure() / 100.0;
}

// ---------- Ausgabe 1a: Display (alle Werte) ----------
void zeigeAufDisplay() {
  display.clearBuffer();
  display.setFont(u8g2_font_6x10_tf);
  display.setCursor(0, 10);
  display.print(temperatur, 1);
  display.print(" C");

  display.setCursor(0, 21);
  display.print(feuchte, 1);
  display.print(" %");

  display.setCursor(0, 32);
  display.print(druck, 1);
  display.print(" hPa");

  display.setFont(u8g2_font_4x6_tf);   // kleine Schrift, damit die Adresse passt
  display.setCursor(0, 46);
  display.print(aktuelleAdresseText());
  display.sendBuffer();
}

// ---------- Ausgabe 1b: Display (4 Seiten per Menue) ----------
void zeigeWert(int i) {
  display.clearBuffer();
  display.setFont(u8g2_font_6x10_tf);
  display.setCursor(0, 12);

  if (i == 0) {
    display.println("Temperatur");
    display.setCursor(0, 28);
    display.print(temperatur, 1);
    display.print(" C");
  } else if (i == 1) {
    display.println("Feuchte");
    display.setCursor(0, 28);
    display.print(feuchte, 1);
    display.print(" %");
  } else if (i == 2) {
    display.println("Luftdruck");
    display.setCursor(0, 28);
    display.print(druck, 1);
    display.print(" hPa");
  } else {
    zeichneNachrichtAufDisplay();
  }

  display.setFont(u8g2_font_4x6_tf);   // kleine Schrift, damit die Adresse passt
  display.setCursor(0, 46);
  display.print(aktuelleAdresseText());
  display.sendBuffer();
}

// ---------- Ausgabe 2a: Webseite & Umschalt-Routen ----------
// Wird jedes Mal aufgerufen, wenn ein Browser die Adresse der Box oeffnet.
void sendeSeite() {
  String seite = "<!DOCTYPE html><html><head>";
  seite += "<meta charset='utf-8'>";
  seite += "<meta name='viewport' content='width=device-width'>";
  seite += "<title>IniK-Box</title></head><body>";
  seite += "<h1>Meine IniK-Box</h1>";
  seite += "<p>Temperatur: " + String(temperatur, 1) + " &deg;C</p>";
  seite += "<p>Luftfeuchtigkeit: " + String(feuchte, 1) + " %</p>";
  seite += "<p>Luftdruck: " + String(druck, 1) + " hPa</p>";
  seite += "<p>Nachricht: " + nachricht + "</p>";

  if (istLuftfeuchteKritisch()) {
    if (feuchte < 30.0) {
      seite += "<p style='color:red;font-weight:bold;'>Warnung: Luftfeuchtigkeit zu niedrig (&lt; 30 %)!</p>";
    } else {
      seite += "<p style='color:red;font-weight:bold;'>Warnung: Luftfeuchtigkeit zu hoch (&gt; 60 %)!</p>";
    }
  }

  seite += "<form action='/nachricht' method='post'> <input name='text' maxlength='40'> <button>Senden </button></form>";
  seite += "<p><a href='/weiter'>Weiter</a> | <a href='/start'>Start</a> | <a href='/ueber'>Über diese Box</a></p>";
  seite += "</body></html>";
  server.send(200, "text/html", seite);
}

// ---------- Ausgabe 2b: Zweite Seite /ueber ----------
void sendeUeber() {
  String seite = R"(<!DOCTYPE html>
<html lang="de">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width">
  <title>Über diese Box</title>
</head>
<body>
  <h1>Über diese Box</h1>
  <h2>Steckbrief</h2>
  <p>In meinem Zimmer merkt man oft zu spät, wenn die Luft verbraucht ist oder die Luftfeuchte zu hoch steigt. Davon profitieren ich selbst sowie Mitbewohner*innen oder Gäste im selben Raum. Die erweiterte Box zeigt Messwerte und Kurznachrichten an, warnt visuell und stellt Informationen direkt über ihr eigenes Netz bereit. Anders als eine einfache Wetterstation aus dem Kaufhaus lässt sie sich selbst programmieren, über den Browser steuern und gezielt erweitern.</p>
  <h2>Ziele (Stand: 17.12.2026)</h2>
  <ul>
    <li>Temperatur, Luftfeuchte und Luftdruck anzeigen sowie bei kritischer Luftfeuchte warnen - mit vorhandener Hardware (C3-Mini, AHT20/BMP280, Display, RGB-LED)</li>
    <li>Kurze Nachrichten per Webseite an das Display senden - mit vorhandener Hardware (C3-Mini, WLAN/Webserver, Display)</li>
    <li>Lokale Über-Seite (/ueber) im eigenen WLAN der Box bereitstellen - mit vorhandener Hardware (C3-Mini im AP-Modus)</li>
    <li>Akustisches Signal bei Grenzwertüberschreitung ausgeben - zusätzliches Bauteil: Buzzer</li>
    <li>Raumluftqualität (z. B. CO2/VOC) zusätzlich erfassen - zusätzliches Bauteil: Luftgütesensor</li>
  </ul>
  <p><a href="/">Zurück zu den Messwerten</a></p>
</body>
</html>)";

  server.send(200, "text/html", seite);
}

void nimmNachricht() {
  nachricht = server.arg("text");
  menuIndex = 3;
  zeigeWert(menuIndex);
  letzterIndex = menuIndex;
  server.sendHeader("Location", "/");
  server.send(303);
}

void handleWeiter() {
  menuIndex = (menuIndex + 1) % ANZAHL_SEITEN;
  zeigeWert(menuIndex);
  letzterIndex = menuIndex;
  server.sendHeader("Location", "/");
  server.send(303, "text/plain", "Weiter");
}

void handleStart() {
  menuIndex = 0;
  zeigeWert(menuIndex);
  letzterIndex = menuIndex;
  server.sendHeader("Location", "/");
  server.send(303, "text/plain", "Start");
}

// ---------- Ausgabe 3: Warn-LED ----------
void aktualisiereWarnung() {
  if (!istLuftfeuchteKritisch()) {
    warnLedAn = false;
    led.clear();
    led.show();
    return;
  }

  unsigned long jetzt = millis();
  if (jetzt - letztesBlinken >= BLINK_INTERVALL) {
    letztesBlinken = jetzt;
    warnLedAn = !warnLedAn;

    if (warnLedAn) {
      led.setPixelColor(0, led.Color(255, 0, 0)); // Rot blinken
    } else {
      led.clear();
    }
    led.show();
  }
}

void setup() {
  Serial.begin(115200);
  Wire.begin(8, 10);

  pinMode(TASTER_ROT, INPUT_PULLUP);
  pinMode(TASTER_SCHWARZ, INPUT_PULLUP);

  display.begin();
  display.enableUTF8Print();
  display.clearBuffer();
  display.setFont(u8g2_font_6x10_tf);
  display.setCursor(0, 20);
  display.print("Verbinde");
  display.sendBuffer();

  led.begin();
  led.setBrightness(40);   // volle Helligkeit blendet
  led.clear();
  led.show();

  if (!aht.begin())     Serial.println("AHT20 meldet sich nicht (0x38)");
  if (!bmp.begin(0x77)) Serial.println("BMP280 meldet sich nicht (0x77)");

  // ---------- WLAN / Access Point ----------
  if (EIGENES_WLAN_AP) {
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASS);
    Serial.print("Eigenes WLAN aktiv: ");
    Serial.println(AP_SSID);
    Serial.print("Adresse: http://");
    Serial.println(WiFi.softAPIP());
  } else {
    WiFi.mode(WIFI_STA);
    WiFi.begin(WLAN_NAME, WLAN_PASSWORT);
    // Verbindet sich deine Box nicht, entferne die beiden // vor der
    // naechsten Zeile. Sie senkt die Sendeleistung; bei manchen C3-Mini-
    // Platinen klappt die Verbindung erst dann.
    // WiFi.setTxPower(WIFI_POWER_8_5dBm);

    Serial.print("Verbinde mit ");
    Serial.println(WLAN_NAME);
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
      delay(500);
      Serial.print(".");
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED) {
      Serial.print("Adresse: http://");
      Serial.println(WiFi.localIP());
    } else {
      Serial.println("Keine Verbindung - WLAN-Name und Passwort in zugangsdaten.h pruefen");
    }
  }

  // ---------- Webserver starten ----------
  server.on("/", sendeSeite);               // Adresse "/" -> Funktion sendeSeite
  server.on("/ueber", sendeUeber);           // Adresse "/ueber" -> Funktion sendeUeber
  server.on("/nachricht", HTTP_POST, nimmNachricht); // Formular absenden
  server.on("/weiter", handleWeiter);         // Adresse "/weiter" -> eine Seite weiter
  server.on("/start", handleStart);           // Adresse "/start" -> zurueck auf Seite 0
  server.begin();

  messen();
  zeigeWert(menuIndex);
  letzterIndex = menuIndex;
  aktualisiereWarnung();
}

void loop() {
  server.handleClient();        // Hat ein Browser angefragt? Dann antworten.

  if (digitalRead(TASTER_SCHWARZ) == LOW) {
    menuIndex = (menuIndex + 1) % ANZAHL_SEITEN;
    delay(200);
  }
  if (digitalRead(TASTER_ROT) == LOW) {
    menuIndex = 0;
    delay(200);
  }
  if (menuIndex != letzterIndex) {
    zeigeWert(menuIndex);
    letzterIndex = menuIndex;
  }

  if (millis() - letzteMessung >= MESS_ABSTAND) {
    letzteMessung = millis();
    messen();
    zeigeWert(menuIndex);
  }

  aktualisiereWarnung();
}