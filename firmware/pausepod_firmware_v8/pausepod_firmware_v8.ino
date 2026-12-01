// Pause Pod — firmware v8.6 (sparad som pausepod_firmware_v8.ino; originalet ligger i pausepod_firmware_v8.ino.bak)
// v8 med mjukare skärm. Allt annat är som i v8.
//
// NYTT I v8.6 — WIFI FRÅN APPEN.
//  - Appen ställer in lådans WiFi över Bluetooth: wifi_begin → lådan visar en
//    sexsiffrig kod och söker fram näten → appen skickar nätet, koden och
//    lösenordet → lådan provar, och sparar nätet bara om det gick. Se
//    "WiFi från appen" nedan och PAUSPOST_KONTRAKT.md för protokollet.
//    Koden på skärmen är grinden: bara den som står vid lådan ser den.
//  - Inställningsnätet (PausePod-XXXX) finns kvar som reserv. När en mobil
//    anslutit till det byter skärmen till en andra QR-kod (SCAN AGAIN) som
//    öppnar 192.168.4.1 — telefonerna öppnar inte alltid sidan själva.
//  - ensureWifi() och startPortal() stänger av stationens egna
//    återanslutningsförsök. De sökte igenom alla kanaler i bakgrunden, och
//    inställningsnätet följde med bort från kanal 1 medan mobilen anslöt.
//  - BLEDevice::setMTU(185): nätnamn och lösenord ryms i ett meddelande.
//  - Lådan annonserar vidare medan en app är ansluten, så att en
//    kvarhängande anslutning aldrig stänger ute telefonen.
//  - FEL LÖSENORD SÄGS RAKT UT, i appen, på lådans skärm och på
//    inställningssidan (som frågar lådan med /status medan den ansluter).
//    Skälet läses ur WiFi-händelsen (staDisconnectReason).
//  - Inställningssidan sparar inte längre nätet först: den går samma väg som
//    appen, och nätet sparas bara om anslutningen gick.
//
// EN LÄSARE, SDA PÅ GPIO 17. Försöket med två läsare är borta; den koden
// ligger kvar i pausepod_firmware_v8_3_tva_lasare.ino.bak.
//
// NYTT I v8.4:
//  - Startceremonin är kortare: bocken → märket. CLOCK ON.-texten och
//    uppräkningen 00:01–00:03 är BORTTAGNA, och med dem konstanterna
//    STARTED_TEXT_MS, COUNT_SECONDS, COUNT_FADE_MS, CER_TEXT_END,
//    CER_COUNT_END och CER_FADE_END.
//  - Kritiskt batteri: texten LOW BATTERY är BORTTAGEN. Batterisymbolen
//    blir röd i stället (C_RED).
//  - NO WIFI / SET UP WIFI: två rader i fyra sekunder när lådan vaknar, men
//    bara när tre eller fler pauser ligger oskickade. Se renderNeedsWifi().
//  - BLE-meddelandet "net:<uppe>:<sparat>:<i kön>:<nätnamn>" för appens
//    nätverksstatus-sida. Skickas vid anslutning och när läget ändras.
//  - Startnotis till servern när en NFC-paus börjar (box-session med
//    event: "start"). Se doStartNotice() och PAUSPOST_KONTRAKT.md.
//  - Nytt BLE-meddelande "boxid:<BOX_ID>" i handskakningen, så att appen kan
//    bygga samma box_seq som lådan. Appar som inte känner igen det struntar
//    i det.
//
// NYTT I v8.5 — APPEN STARTAR INTE LÄNGRE EN LÅDPAUS.
// En paus är antingen en app-paus (helt i telefonen, lådan vet ingenting) eller
// en lådpaus (telefonen ner, taggen läses, locket stängs). Lådan gör bara det
// senare, och pausen går bara via WiFi.
//
// BORTTAGET: enum Owner och sessionOwner, fasen AWAITING_LID och
// renderAwaitingLid(), phonePlaced, PHONE_WAIT_MAX_MS, AWAIT_LID_MAX_MS,
// BLE-meddelandena set_mode / phone_down / phone_up / session_ack /
// session_started / session_ended / checkin_complete, hela Bluetooth-kön
// (SessionRecord-kön queueBuf, QUEUE_SIZE, queuePush, queueRemoveSeq,
// q_count/q_data i NVS), backlogen (sendNextBacklog, ACK_TIMEOUT_MS,
// BACKLOG_START_MS) och cp_owner i kontrollpunkten.
//
// NYTT: BLE-meddelandet "ready_to_close" när en känd tagg ligger i lådan med
// locket öppet — appen kan då visa CLOSE THE POD TO START.
//
// NYTT: seriekommandot "glom" glömmer de sparade näten, så att lådan går
// tillbaka till NO WIFI och inställningssidan kan provas om. Se
// handleSerialCommand() längst ner för varför det INTE är samma sak som att
// radera flashminnet.
//
// SessionRecord och de oanvända faserna i pausepod_types.h är kvar och kan
// städas separat.
//
// ÄNDRAT MOT v8:
//  - Skärmen tonas upp när lådan vaknar (locket öppnas, eller skärmvilan tar
//    slut) i stället för att blinka till. Bilden ritas medan ljuset är släckt.
//  - Skärmen tonas ut innan den somnar: djupsömn, skärmvila och pausdvala
//    (där den tonas ner till det svaga paustecknet).
//  - Uppräkningen 00:01–00:03 i startceremonin står still: varje siffra syns
//    direkt, utan in- och uttoning.
//  - SCANNED ✓ mellan QR-koden och HI, NAMN: när någon öppnat parkopplings-
//    länken (servern svarar "scanned": true) men inte bekräftat än.
//
// ── Från v8 ──
//
// SÅ STARTAS EN LÅDPAUS
//
//    Telefonen med sin registrerade Pause-tagg läggs i lådan → displayen
//    säger HI, <NAMN> → locket stängs → pausen startar (bocken → märket).
//    Ingen app behövs.
//    Okänd tagg → QR-koden för registrering, som i pause_pod_nfc.
//    Pausen sparas av lådan själv via WiFi (edge-funktionen box-session),
//    också när appen är stängd.
//
//    Här stod ett andra sätt: appen över Bluetooth, set_mode → PLACE PHONE
//    IN BOX → phone_down → locket stängs. Det togs bort i v8.5, både här och
//    i appen (se högst upp). Lådan startar bara NFC-pausen; en app-paus sker
//    helt i telefonen, och lådan får aldrig veta om den.
//
// UT
//
//    Locket öppnas → klockan fryser, ON HOLD, ringen krymper i 30 s.
//    Stängs locket igen fortsätter pausen.
//    Taggen borta (telefonen lyft) → pausen klar, completed=1.
//    Rinner fristen ut avslutas den ändå, completed=0.
//
// Pausen går bara EN väg: över WiFi, till box-session. Appen får inte veta
// att den pågår — `state` säger alltid idle — för en app som trodde att
// pausen var dess egen skulle fastna i väntan på ett session_ended som
// inte kommer.
//
// ÄNDRAT MOT v7:
//  - Tumplattorna, STATS-sidorna och SHOWING_TIME är borta. Pinnarna 2 och 3
//    är lediga.
//  - RC522-läsaren på SPI (SDA 17, SCK 12, MOSI 11, MISO 13, RST 16).
//    RST låg på GPIO 1 i NFC-testet — där sitter magnetsensorn. FLYTTA RST
//    till GPIO 16 (eller koppla den till 3.3V och sätt RC522_RST_PIN till
//    UINT8_MAX nedan).
//  - WiFi och allt nätverk körs i en egen task, så att skärmen, locket och
//    Bluetooth aldrig fryser medan lådan väntar på servern.
//  - Skärmbufferten (108 kB) läggs i PSRAM: Verktyg → PSRAM: "OPI PSRAM"
//    måste vara på, annars räcker inte minnet till Bluetooth + WiFi + TLS.

#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
// WebServer före TFT_eSPI: TFT_eSPI läser FS.h med FS_NO_GLOBALS, och då
// hittar WebServer inte FS om den kommer efter.
#include <WebServer.h>
#include <DNSServer.h>
#include <TFT_eSPI.h>
#include <Preferences.h>
#include <SPI.h>
#include <MFRC522.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <stdarg.h>
#include "esp_sleep.h"
#include <sys/time.h>
#include "driver/rtc_io.h"
#include "qrcode.h"
#include "pausepod_types.h"
#include "secrets.h"

// ─── Egna typer ─────────────────────────────────────────────
// Står överst med flit: Arduino lägger in en deklaration av varje funktion
// före den första funktionen i filen, och en deklaration som nämner en typ
// som inte finns än ger "does not name a type".

// Vem äger pausen

// WiFi-kön: NFC-pauser som väntar på servern. Egen struct — SessionRecord i
// pausepod_types.h lagras redan i NVS och dess layout får inte ändras.
struct WifiRecord {
  uint32_t      seq;
  uint32_t      durationMs;
  unsigned long endedAtMillis;   // 0 = okänd (återställd ur checkpoint)
  uint8_t       completed;
  char          tagUid[21];
};

// Vad servern sa om taggen som ligger i lådan
enum TagInfo : uint8_t { TI_NONE, TI_PENDING, TI_KNOWN, TI_UNKNOWN, TI_OFFLINE };

// ─── Hårdvara ───────────────────────────────────────────────

#define LID_PIN         1
#define POWER_PIN        15
#define BATTERY_ADC_PIN  4

#define RC522_SS_PIN     17
#define RC522_SCK_PIN    12
#define RC522_MOSI_PIN   11
#define RC522_MISO_PIN   13
#define RC522_RST_PIN    16

#define SERVICE_UUID        "12345678-1234-1234-1234-123456789012"
#define CHARACTERISTIC_UUID "abcdefab-cdef-abcd-efab-cdefabcdefab"

const char* PAIR_URL_FALLBACK = "https://joinpausepod.com/pair";

// ─── Beteendekonstanter ─────────────────────────────────────

// Startceremonin, segment för segment
const unsigned long CHECK_DRAW_MS       = 400;
const unsigned long CHECK_HOLD_MS       = 400;
const unsigned long CHECK_FADE_MS       = 200;
const unsigned long LOGO_FADE_MS        = 1000;

// Bocken ritas och tonas ut, sedan tonar märket in. Inget däremellan.
const unsigned long CER_CHECK_END = CHECK_DRAW_MS + CHECK_HOLD_MS;
const unsigned long CER_END       = CER_CHECK_END + LOGO_FADE_MS;
const unsigned long RESPITE_MS          = 30000;
const unsigned long MIN_SESSION_MS      = 5000;   // TESTVÄRDE — sätt 60000 innan skarp drift
const unsigned long ENDED_SHOW_MS       = 5000;
const unsigned long CHECKPOINT_MS       = 600000;
const unsigned long BATTERY_REPORT_MS   = 300000;
const unsigned long HANDSHAKE_DELAY_MS  = 600;
const unsigned long HEAP_LOG_MS         = 30000;
const unsigned long DEBOUNCE_MS         = 40;

// NFC
const unsigned long TAG_POLL_MS         = 150;    // hur ofta läsaren frågas
const unsigned long TAG_GONE_MS         = 1500;   // så länge utan läsning = taggen borta
const unsigned long READER_CHECK_MS     = 5000;   // självkontroll av läsaren
const unsigned long PAIR_POLL_MS        = 3000;   // QR visas: fråga servern så här ofta
const unsigned long LOOKUP_RETRY_MS     = 5000;   // nätet nere: försök igen
const unsigned long UPLOAD_RETRY_MS     = 30000;  // misslyckad uppladdning: vänta
const int           WIFI_QUEUE_SIZE     = 20;

// ─── Ljud ───────────────────────────────────────────────────

void playStartTone()   { /* TODO: MAX98357A */ }
void playEndTone()     { /* TODO: MAX98357A */ }

// ─── Vem äger pausen ────────────────────────────────────────

char  sessionTagUid[21] = "";

// ─── Beständig lagring ──────────────────────────────────────

Preferences prefs;

// Bluetooth-kön, som v7: app-pauser som väntar på appens ack.
uint32_t nextSeq    = 1;
String   boxIdBle   = "";   // v7:s chip-id, det appen känner lådan som över Bluetooth

WifiRecord wifiQueue[WIFI_QUEUE_SIZE];
int        wifiQueueCount = 0;

uint64_t statTotalMs   = 0;
uint32_t statLongestMs = 0;
uint32_t statLatestMs  = 0;
uint32_t statCount     = 0;

void loadPersisted() {
  prefs.begin("pausepod", false);

  boxIdBle = prefs.getString("box_id", "");
  if (boxIdBle.length() == 0) {
    uint64_t chipId = ESP.getEfuseMac();
    char buf[16];
    sprintf(buf, "%04X%08X", (uint16_t)(chipId >> 32), (uint32_t)chipId);
    boxIdBle = String(buf);
    prefs.putString("box_id", boxIdBle);
  }

  nextSeq       = prefs.getUInt("next_seq", 1);
  statTotalMs   = prefs.getULong64("total_ms", 0);
  statLongestMs = prefs.getUInt("longest_ms", 0);
  statLatestMs  = prefs.getUInt("latest_ms", 0);
  statCount     = prefs.getUInt("count", 0);


  wifiQueueCount = prefs.getInt("wq_count", 0);
  if (wifiQueueCount > WIFI_QUEUE_SIZE || wifiQueueCount < 0) wifiQueueCount = 0;
  if (wifiQueueCount > 0) {
    prefs.getBytes("wq_data", wifiQueue, sizeof(WifiRecord) * wifiQueueCount);
    // millis() började om vid omstarten — sluttiden är inte längre känd.
    for (int i = 0; i < wifiQueueCount; i++) wifiQueue[i].endedAtMillis = 0;
  }
}

void saveQueue() {
}

void saveWifiQueue() {
  prefs.putInt("wq_count", wifiQueueCount);
  if (wifiQueueCount > 0) prefs.putBytes("wq_data", wifiQueue, sizeof(WifiRecord) * wifiQueueCount);
}

void saveStats() {
  prefs.putULong64("total_ms", statTotalMs);
  prefs.putUInt("longest_ms", statLongestMs);
  prefs.putUInt("latest_ms", statLatestMs);
  prefs.putUInt("count", statCount);
}



void wifiQueuePush(const WifiRecord& r) {
  if (wifiQueueCount >= WIFI_QUEUE_SIZE) {
    for (int i = 1; i < WIFI_QUEUE_SIZE; i++) wifiQueue[i - 1] = wifiQueue[i];
    wifiQueueCount = WIFI_QUEUE_SIZE - 1;
  }
  wifiQueue[wifiQueueCount++] = r;
  saveWifiQueue();
}

void wifiQueueRemoveSeq(uint32_t seq) {
  int w = 0;
  for (int i = 0; i < wifiQueueCount; i++) {
    if (wifiQueue[i].seq != seq) wifiQueue[w++] = wifiQueue[i];
  }
  if (w == wifiQueueCount) return;
  wifiQueueCount = w;
  saveWifiQueue();
}

// ─── BLE ────────────────────────────────────────────────────

BLECharacteristic* pCharacteristic;
bool deviceConnected     = false;
// Varje ny anslutning ska få hello/boxid/net/battery, också när en annan
// redan finns (deviceConnected ändras då inte).
volatile bool newConnection = false;
bool lastDeviceConnected = false;

static portMUX_TYPE bleValueMux = portMUX_INITIALIZER_UNLOCKED;

unsigned long handshakeAt       = 0;
unsigned long lastBatteryReport = 0;

// Nätverksläget som appen senast fick, så att det bara skickas när det
// ändras. -1 = inget skickat än.
int           lastNetUp      = -1;
int           lastNetSaved   = -1;
int           lastNetQueued  = -1;



void sendBLE(const char* fmt, ...) {
  if (!deviceConnected) return;
  char buf[96];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);
  portENTER_CRITICAL(&bleValueMux);
  pCharacteristic->setValue((uint8_t*)buf, strlen(buf));
  pCharacteristic->notify();
  portEXIT_CRITICAL(&bleValueMux);
  Serial.printf("→ %s\n", buf);
}

// ─── Tillstånd ──────────────────────────────────────────────

Phase phase = IDLE;

// Det appen får veta om lådans fas. En NFC-paus rapporteras som idle: appen
// äger den inte, och ett "active" hade fått appen att hoppa in i sin
// pausskärm (RESTORE vid återanslutning) för en paus den inte ska spara.
// Lådan säger "idle" till appen också under en paus. Skälet är inte att den
// är sysslolös, utan att en app som tror att pausen är dess egen skulle fastna
// på pausskärmen och vänta på ett session_ended som inte längre finns.
// TODO: rapportera den riktiga fasen när appen är uppdaterad.
const char* phaseName(Phase p) {
  (void)p;
  return "idle";
}

unsigned long phaseStartMs = 0;
extern char lastDrawnQr[64];

// Senaste gången något hände: locket, en tagg, appen, inställningssidan, en
// ny fas. Viloläget räknar från den. Skrivs också från Bluetooth-tråden,
// därför volatile (en unsigned long skrivs i ett svep på ESP32).
volatile unsigned long lastActivityMs = 0;

void setPhase(Phase p) {
  phase = p;
  phaseStartMs = millis();
  lastActivityMs = phaseStartMs;
  lastDrawnQr[0] = 0;   // QR-bilden ritas bara om vid byte — tvinga det här
}

uint32_t      activeSeq        = 0;
unsigned long sessionSegmentMs = 0;
unsigned long sessionAccumMs   = 0;
unsigned long lastCheckpointMs = 0;
unsigned long respiteStartMs   = 0;
uint32_t      endedDurationMs  = 0;
bool          endedWasRecord   = false;

bool sessionRunning() {
  return phase == ACTIVE || phase == CHECKED_IN;
}

bool sessionExists() {
  return sessionRunning() || phase == RESPITE;
}

unsigned long elapsedMs() {
  if (sessionRunning()) return sessionAccumMs + (millis() - sessionSegmentMs);
  return sessionAccumMs;
}

bool lidClosed  = false;
bool lastLidRaw = false;
unsigned long lastLidChangeMs = 0;

// ─── NFC: läsaren ───────────────────────────────────────────

MFRC522 rfid(RC522_SS_PIN, RC522_RST_PIN);

bool          tagPresent   = false;   // avstudsad: borta först efter TAG_GONE_MS
char          tagUid[21]   = "";      // senast lästa taggen
unsigned long tagLastSeenMs = 0;
unsigned long lastTagPollMs = 0;
unsigned long lastReaderCheckMs = 0;

// Utan standardargument: Arduino flyttar funktionsdeklarationerna överst och
// klarar inte ett standardvärde i dem.
void startReaderQuiet() {
  rfid.PCD_Init();
  delay(50);
  rfid.PCD_SetAntennaGain(rfid.RxGain_max);   // kopior (0x88) läser bättre med full förstärkning
}

void startReader() {
  startReaderQuiet();
  rfid.PCD_DumpVersionToSerial();
}

// Läsaren kan svara rätt på sin version och ändå ha tappat antennen eller
// förstärkningen — ett glapp på SPI kan skriva fel i ett register. Då läser
// den ingen tagg alls och ser ändå frisk ut. Därför kollas alla tre.
bool readerOk() {
  byte v = rfid.PCD_ReadRegister(MFRC522::VersionReg);
  if (!(v == 0x88 || v == 0x90 || v == 0x91 || v == 0x92 || v == 0x12 || v == 0xB2)) return false;
  if ((rfid.PCD_ReadRegister(MFRC522::TxControlReg) & 0x03) != 0x03) return false;   // antennen av
  if ((rfid.PCD_ReadRegister(MFRC522::RFCfgReg) & 0x70) != rfid.RxGain_max) return false;
  return true;
}

// Ett slumpat ID (4 byte som börjar på 0x08, enligt ISO 14443-3) är inte en
// tagg utan en telefon som själv låtsas vara ett NFC-kort, och det byts vid
// varje läsning. Registrerades ett sådant stod det NEW TAG varje gång
// telefonen lades i lådan. Pause-taggen (NTAG, börjar på 04) har ett fast ID.
bool uidIsRandom() {
  return rfid.uid.size == 4 && rfid.uid.uidByte[0] == 0x08;
}

// Läser taggen om den ligger på läsaren, även om den lästs nyss (WakeupA
// väcker också en tagg som satts i HALT efter förra läsningen).
// Svarar telefonen först läggs den i HALT, och läsaren frågar igen med
// RequestA, som bara når kort som inte är i HALT — alltså taggen.
bool readTagOnce(char* out) {
  byte atqa[2];
  byte size = sizeof(atqa);
  if (rfid.PICC_WakeupA(atqa, &size) != MFRC522::STATUS_OK) return false;
  if (!rfid.PICC_ReadCardSerial()) return false;
  if (uidIsRandom()) {
    rfid.PICC_HaltA();
    size = sizeof(atqa);
    if (rfid.PICC_RequestA(atqa, &size) != MFRC522::STATUS_OK) return false;
    if (!rfid.PICC_ReadCardSerial()) return false;
    if (uidIsRandom()) { rfid.PICC_HaltA(); return false; }
  }
  int n = 0;
  for (byte i = 0; i < rfid.uid.size && n <= 18; i++) {
    n += sprintf(out + n, "%02X", rfid.uid.uidByte[i]);
  }
  out[n] = 0;
  rfid.PICC_HaltA();
  return n > 0;
}

// ─── NFC: vad servern sa om taggen ──────────────────────────

TagInfo tagInfo = TI_NONE;
char    tagOwnerName[33] = "";

// QR-koden står kvar när telefonen lyfts. Man måste ju lyfta den för att
// skanna koden med samma telefon, och förr försvann koden i samma stund.
// Lådan minns taggen och fortsätter fråga servern tills koden använts,
// koden gått ut, eller en telefon läggs i igen.
const unsigned long PAIR_HOLD_MS     = 300000;  // som kodens giltighet på servern
const unsigned long PAIRED_SHOW_MS   = 4000;    // "HI, NAMN" efter registreringen
bool          pairHold        = false;
char          pairHoldUid[21] = "";
unsigned long pairHoldUntil   = 0;
unsigned long pairedShownAt   = 0;   // >0 = visa bekräftelsen
char          pairedName[33]  = "";
char    pairCode[11] = "";
char    pairUrl[96] = "";
// Någon har öppnat länken och appen har kollat koden: personen ser "Tag
// found. Is it yours?" i telefonen men har inte bekräftat än. Gäller bara
// den kvarstående QR-koden (telefonen lyft) — den som skannar är ju samma
// telefon som låg i lådan.
const unsigned long SCANNED_CHECK_MS = 400;   // bocken ritas in
bool          pairScanned   = false;
unsigned long pairScannedAt = 0;
unsigned long lastLookupMs = 0;
bool    startWhenKnown = false;   // locket stängdes medan svaret var på väg

// ─── Nätverks-task ──────────────────────────────────────────
//
// Allt som går över nätet sker här, på kärna 0. Loopen (kärna 1) lägger ett
// jobb och läser svaret när det är klart; den väntar aldrig. NVS skrivs bara
// i loopen.

SemaphoreHandle_t netMutex;

// Uppslag av en tagg (box-tag)
volatile bool lookupRequested = false;
volatile bool lookupDone      = false;
char  lookupUid[21]  = "";       // frågan (skrivs av loopen)
char  lookupResultUid[21] = "";  // vilken tagg svaret gäller (skrivs av tasken)
bool  lookupOk       = false;
char  lookupStatus[12] = "";
char  lookupName[33] = "";
char  lookupCode[11] = "";
char  lookupUrl[96]  = "";
bool  lookupScanned  = false;   // "scanned" i svaret (saknas = false: äldre server)

// Uppladdning av en NFC-paus (box-session)
volatile bool uploadRequested = false;
volatile bool uploadDone      = false;
WifiRecord    uploadRec;
unsigned long uploadAgoMs     = 0;
int           uploadResult    = 0;   // 1 = klar (ta bort ur kön), 0 = försök igen
unsigned long lastUploadTryMs = 0;
bool          uploadBusy      = false;

// Startnotis (box-session, event: "start"). Skickas när en NFC-paus börjar,
// så att servern vet NÄR den började också om lådan dör mitt i pausen. Se
// PAUSPOST_KONTRAKT.md. Skicka och släpp: lyckas den inte läggs den inte i
// någon kö, för servern räknar då ut starttiden baklänges ur slutposten.
volatile bool startNoticeRequested = false;
uint32_t      startNoticeSeq       = 0;
char          startNoticeTag[21]   = "";

volatile bool wifiUp = false;

// ─── WiFi från appen (v8.6) ─────────────────────────────────
//
// Appen ställer in nätet över Bluetooth i stället för via inställningsnätet:
//
//   app → wifi_begin            lådan visar en sexsiffrig kod och söker nät
//   låda → wifi_setup:ready     koden står på skärmen
//   låda → wifi_net:<rssi>:<öppet 0/1>:<nätnamn>   ett per nät, starkast först
//   låda → wifi_scan_done:<antal>
//   app → wifi_scan             sök igen
//   app → wifi_ssid:<nätnamn>   nätet som valts (allt efter första kolonet)
//   app → wifi_join:<kod>:<lösenord>   (allt efter andra kolonet är lösenordet)
//   låda → wifi_result:<connecting|ok|failed|wrong_code|locked|expired|busy|no_ssid>
//   app → wifi_cancel
//
// GRINDEN är koden på skärmen. Bluetooth-länken är oautentiserad, och utan
// grind kunde vem som helst inom räckvidd peka lådan mot sitt eget nät. Tre
// fel kod avslutar inställningen, och en ny går inte att starta på 30 s.
//
// LÖSENORDET går okrypterat över Bluetooth. Den som lyssnar med rätt
// utrustning inom några meter, i just den sekunden, kan fånga det. Det är
// samma nivå som inställningsnätet (öppet WiFi, lösenordet i klartext) — men
// inför försäljning bör länken krypteras: BLE-parkoppling med kod
// (LE Secure Connections, ESP_IO_CAP_OUT) där koden ovan blir parkopplingens.
//
// Nätet sparas BARA om anslutningen gick. Inställningssidan sparar först och
// provar sedan, så ett felskrivet lösenord låg kvar bland de sparade näten.

const unsigned long BLE_WIFI_IDLE_MS    = 300000;  // ingen fråga från appen på 5 min: avsluta
const unsigned long BLE_WIFI_LOCK_MS    = 30000;   // efter tre fel kod
const int           BLE_WIFI_MAX_FAILS  = 3;
const int           BLE_NETS_MAX        = 15;

struct ScanNet { char ssid[33]; int8_t rssi; uint8_t open; };

bool          bleWifiActive    = false;
char          bleWifiCode[7]   = "";
char          bleWifiSsid[33]  = "";
int           bleWifiFails     = 0;
unsigned long bleWifiLastMs    = 0;    // senaste kommandot från appen
unsigned long bleWifiLockUntil = 0;
// 0 väntar på appen, 1 ansluter, 2 gick inte (fel lösenord?)
int           bleWifiStage     = 0;

// Sökningen och anslutningen görs i nätverks-tasken, som allt annat på nätet.
volatile bool bleScanRequested = false;
volatile bool bleScanDone      = false;
ScanNet       bleNets[BLE_NETS_MAX];
int           bleNetCount      = 0;
int           bleNetSent       = -1;   // nästa nät att skicka; -1 = inget att skicka
unsigned long bleNetSentAt     = 0;

volatile bool bleJoinRequested = false;
volatile bool bleJoinDone      = false;
bool          bleJoinOk        = false;
char          bleJoinSsid[33]  = "";
char          bleJoinPass[65]  = "";

// Kommandon från appen. onWrite körs i Bluetooth-tråden; den lägger bara
// strängen här och loopen gör jobbet. Fyra platser räcker: appen väntar på
// svar för varje skrivning, så fler än två ligger aldrig i kö.
const int BLE_CMD_SLOTS = 4;
char      bleCmdBuf[BLE_CMD_SLOTS][100];
volatile int bleCmdHead = 0;   // skrivs av Bluetooth-tråden
volatile int bleCmdTail = 0;   // skrivs av loopen
static portMUX_TYPE bleCmdMux = portMUX_INITIALIZER_UNLOCKED;

// ─── WiFi: sparade nät och inställningsnätet ────────────────
//
// Lådan kommer ihåg upp till fem nät (NVS, namnrymden "wifi"), senast
// inställda först, plus nätet i secrets.h om det finns ett. Den letar efter
// alla och ansluter till det starkaste den hittar.
//
// Hittar den inget startar den ett eget öppet nät, "PausePod-XXXX". Den som
// ansluter till det med mobilen får upp en sida där man väljer WiFi och
// skriver lösenordet (som när man loggar in på ett café-WiFi). Skärmen visar
// en QR-kod som ansluter mobilen till nätet. När lådan väl är uppkopplad
// stängs nätet igen. Så kan lådan ställas in hemma hos vem som helst utan
// dator och utan att koden laddas om.

const int  WIFI_SAVED_MAX = 5;
const unsigned long WIFI_RETRY_MS     = 20000;  // nere: leta igen så här ofta
// Med inställningsnätet uppe letar lådan mycket mer sällan: sökningen byter
// radiokanal ett par sekunder, och en mobil som ansluter just då kastas ut
// ("anslutningen misslyckades"). Så länge en mobil är ansluten letar den inte alls.
const unsigned long PORTAL_RETRY_MS   = 300000;   // var 90 s; sökningen kastade ut mobiler mitt i anslutningen
const unsigned long PORTAL_LINGER_MS  = 20000;  // uppkopplad: låt sidan hinna svara
const unsigned long WIFI_OK_SHOW_MS   = 5000;   // "CONNECTED" på skärmen

struct WifiCred { char ssid[33]; char pass[65]; };
WifiCred wifiSaved[WIFI_SAVED_MAX];
int      wifiSavedCount = 0;
Preferences wifiPrefs;

// Inställningsnätet. Startas och stängs bara i loopen; nätverks-tasken
// läser bara flaggorna.
WebServer portalServer(80);
DNSServer portalDns;
volatile bool portalActive     = false;
volatile bool wifiNeedsSetup   = false;  // tasken: inget känt nät gick att nå
volatile bool connectRequested = false;  // sidan: anslut nu till det nya nätet
volatile int  wifiSetupResult  = 0;      // 0 inget, 1 ansluter, 2 klart, 3 misslyckades
// Varför sista försöket inte gick: 0 vet inte, 1 fel lösenord, 2 nätet syns inte.
volatile int  wifiFailReason   = 0;
// Senaste skälet ur ARDUINO_EVENT_WIFI_STA_DISCONNECTED (sätts i setup()).
volatile int  staDisconnectReason = 0;
// Försöket kom från inställningssidan och inte från appen.
bool          joinFromPortal   = false;
char          apName[24]       = "PausePod";
char          connectedSsid[33] = "";
unsigned long portalStopAt     = 0;
unsigned long wifiOkShownAt    = 0;

void loadWifiSaved() {
  wifiPrefs.begin("wifi", true);
  int n = wifiPrefs.getInt("n", 0);
  wifiSavedCount = 0;
  for (int i = 0; i < n && i < WIFI_SAVED_MAX; i++) {
    char k[4];
    sprintf(k, "s%d", i);
    wifiPrefs.getString(k, wifiSaved[wifiSavedCount].ssid, sizeof(wifiSaved[0].ssid));
    sprintf(k, "p%d", i);
    wifiPrefs.getString(k, wifiSaved[wifiSavedCount].pass, sizeof(wifiSaved[0].pass));
    if (wifiSaved[wifiSavedCount].ssid[0]) wifiSavedCount++;
  }
  wifiPrefs.end();
  Serial.printf("WiFi: %d sparade nät\n", wifiSavedCount);
}

void storeWifiSaved() {
  wifiPrefs.begin("wifi", false);
  wifiPrefs.putInt("n", wifiSavedCount);
  for (int i = 0; i < wifiSavedCount; i++) {
    char k[4];
    sprintf(k, "s%d", i);
    wifiPrefs.putString(k, wifiSaved[i].ssid);
    sprintf(k, "p%d", i);
    wifiPrefs.putString(k, wifiSaved[i].pass);
  }
  wifiPrefs.end();
}

// Lägger nätet först. Fanns det redan byts lösenordet; listan hålls på fem.
void addWifiSaved(const char* ssid, const char* pass) {
  xSemaphoreTake(netMutex, portMAX_DELAY);
  WifiCred c;
  strncpy(c.ssid, ssid, sizeof(c.ssid) - 1); c.ssid[sizeof(c.ssid) - 1] = 0;
  strncpy(c.pass, pass, sizeof(c.pass) - 1); c.pass[sizeof(c.pass) - 1] = 0;
  WifiCred out[WIFI_SAVED_MAX];
  int n = 0;
  out[n++] = c;
  for (int i = 0; i < wifiSavedCount && n < WIFI_SAVED_MAX; i++) {
    if (strcmp(wifiSaved[i].ssid, c.ssid) != 0) out[n++] = wifiSaved[i];
  }
  memcpy(wifiSaved, out, sizeof(out));
  wifiSavedCount = n;
  xSemaphoreGive(netMutex);
  storeWifiSaved();
}

void forgetWifiSaved() {
  xSemaphoreTake(netMutex, portMAX_DELAY);
  wifiSavedCount = 0;
  xSemaphoreGive(netMutex);
  storeWifiSaved();
}

bool tryConnect(const char* ssid, const char* pass, unsigned long timeoutMs) {
  staDisconnectReason = 0;
  WiFi.begin(ssid, pass);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) delay(200);
  return WiFi.status() == WL_CONNECTED;
}

// Varför ett försök inte gick, ur WiFi-drivrutinens skäl. Måste läsas FÖRE
// WiFi.disconnect(), som själv ger skälet 8 (ASSOC_LEAVE) och skriver över.
// Talen är drivrutinens (wifi_err_reason_t); de står som tal för att namnen
// har bytts mellan IDF-versionerna medan talen stått still.
int classifyJoinFailure() {
  int r = staDisconnectReason;
  // 202 AUTH_FAIL, 15 4WAY_HANDSHAKE_TIMEOUT, 204 HANDSHAKE_TIMEOUT,
  // 14 MIC_FAILURE, 23 802_1X_AUTH_FAILED: lösenordet stämmer inte.
  if (r == 202 || r == 15 || r == 204 || r == 14 || r == 23) return 1;
  // 201 NO_AP_FOUND (210–212 är dess varianter i nyare IDF): nätet syns inte,
  // oftast för att det bara finns på 5 GHz eller ligger för långt bort.
  if (r == 201 || (r >= 210 && r <= 212) || WiFi.status() == WL_NO_SSID_AVAIL) return 2;
  return 0;
}

// Samma skäl i ord, för skärmen och inställningssidan.
const char* failText(int why) {
  if (why == 1) return "Wrong password.";
  if (why == 2) return "Network not found.";
  return "Didn't connect.";
}

// Letar efter alla kända nät och ansluter till det starkaste. Körs bara i
// nätverks-tasken.
bool ensureWifi() {
  if (WiFi.status() == WL_CONNECTED) { wifiUp = true; return true; }
  WiFi.mode(portalActive ? WIFI_AP_STA : WIFI_STA);

  WifiCred cands[WIFI_SAVED_MAX + 1];
  int n = 0;
  xSemaphoreTake(netMutex, portMAX_DELAY);
  for (int i = 0; i < wifiSavedCount; i++) cands[n++] = wifiSaved[i];
  xSemaphoreGive(netMutex);
#ifdef WIFI_SSID
  if (strlen(WIFI_SSID) > 0) {
    bool dup = false;
    for (int i = 0; i < n; i++) if (strcmp(cands[i].ssid, WIFI_SSID) == 0) dup = true;
    if (!dup) {
      strncpy(cands[n].ssid, WIFI_SSID, sizeof(cands[n].ssid) - 1); cands[n].ssid[sizeof(cands[n].ssid) - 1] = 0;
      strncpy(cands[n].pass, WIFI_PASSWORD, sizeof(cands[n].pass) - 1); cands[n].pass[sizeof(cands[n].pass) - 1] = 0;
      n++;
    }
  }
#endif
  if (n == 0) {
    Serial.println("WiFi: inga nät inställda");
    wifiUp = false;
    return false;
  }

  int found = WiFi.scanNetworks();
  int best = -1, bestRssi = -1000;
  for (int i = 0; i < found; i++) {
    String seen = WiFi.SSID(i);
    for (int c = 0; c < n; c++) {
      if (seen == cands[c].ssid && WiFi.RSSI(i) > bestRssi) { best = c; bestRssi = WiFi.RSSI(i); }
    }
  }
  WiFi.scanDelete();
  if (found < 0 && n > 0) best = 0;   // sökningen misslyckades: prova det senaste

  if (best < 0) {
    Serial.println("WiFi: inget känt nät i närheten");
    wifiUp = false;
    return false;
  }
  wifiUp = tryConnect(cands[best].ssid, cands[best].pass, 12000);
  if (wifiUp) {
    strncpy(connectedSsid, cands[best].ssid, sizeof(connectedSsid) - 1);
    Serial.printf("WiFi OK: %s (%s)\n", connectedSsid, WiFi.localIP().toString().c_str());
  } else {
    // Sluta försöka. Annars fortsätter stationen ansluta i bakgrunden, söker
    // igenom alla kanaler, och inställningsnätet följer med bort från kanal 1
    // medan en mobil försöker ansluta till det. Tasken försöker igen själv.
    WiFi.disconnect();
    Serial.printf("WiFi: kunde inte ansluta till %s\n", cands[best].ssid);
  }
  return wifiUp;
}

// ── Inställningsnätets sida ──

String htmlEscape(const String& in) {
  String out;
  for (unsigned int i = 0; i < in.length(); i++) {
    char c = in[i];
    if (c == '<') out += "&lt;";
    else if (c == '>') out += "&gt;";
    else if (c == '&') out += "&amp;";
    else if (c == '"') out += "&quot;";
    else out += c;
  }
  return out;
}

// Näten i menyn söks fram INNAN inställningsnätet öppnas och sparas här.
// En sökning medan mobilen är ansluten byter radiokanal i flera sekunder, och
// sidan hann aldrig fram — mobilen visade en vit sida.
const int PORTAL_SSIDS_MAX = 15;
String portalSsids[PORTAL_SSIDS_MAX];
int    portalSsidCount = 0;

void scanForPortal() {
  portalSsidCount = 0;
  int found = WiFi.scanNetworks();
  // Starkast först, varje namn en gång
  for (int pass = 0; pass < found && portalSsidCount < PORTAL_SSIDS_MAX; pass++) {
    int best = -1;
    for (int i = 0; i < found; i++) {
      String ssid = WiFi.SSID(i);
      if (ssid.length() == 0) continue;
      bool taken = false;
      for (int j = 0; j < portalSsidCount; j++) if (portalSsids[j] == ssid) taken = true;
      if (taken) continue;
      if (best < 0 || WiFi.RSSI(i) > WiFi.RSSI(best)) best = i;
    }
    if (best < 0) break;
    portalSsids[portalSsidCount++] = WiFi.SSID(best);
  }
  WiFi.scanDelete();
  Serial.printf("WiFi: %d nät till inställningssidan\n", portalSsidCount);
}

// Sidan följer PausePod-designsystemet (joinpausepod.com): marinblå botten
// (bg #0a1330), en upphöjd panel (panel #111c3f) med 2 px ring-line (#1c2b58),
// ljusblått som enda handlingsfärg (accent #9ccbff, marinblå text ovanpå),
// pausmärket och ordmärket överst, rubrik i tjocka versaler, piller-knapp,
// fält med radius-field. Ingen emoji, inga utropstecken. Hela sidan bor i
// lådan och laddar ingenting utifrån — mobilen har ju inget internet här.
const char PORTAL_HEAD[] PROGMEM = R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>PausePod WiFi</title>
<style>
:root{--bg:#0a1330;--panel:#111c3f;--line:#1c2b58;--fg:#eef3ff;--muted:#b3c1de;--accent:#9ccbff;--honey:#f0b978;
--display:"Arial Black","Arial Bold",Arial,"Helvetica Neue",Helvetica,sans-serif;--body:Arial,"Helvetica Neue",Helvetica,sans-serif}
*{box-sizing:border-box}
html,body{margin:0;background:var(--bg);color:var(--fg);font:400 17px/27px var(--body);-webkit-text-size-adjust:100%}
.w{max-width:26rem;margin:0 auto;padding:28px 16px 40px}
.brand{display:flex;align-items:center;gap:12px;margin-bottom:44px}
.mark{display:flex;gap:4px}.mark i{display:block;width:6px;height:22px;border-radius:99px;background:var(--accent)}
.brand b{font:900 14px/14px var(--display);letter-spacing:.24em}
.k{font:900 12px/12px var(--display);letter-spacing:.2em;text-transform:uppercase;color:var(--accent);margin:0 0 14px}
h1{font:900 36px/36px var(--display);letter-spacing:-.02em;text-transform:uppercase;margin:0 0 16px}
p{margin:0 0 28px;color:var(--muted)}
.panel{background:var(--panel);border-radius:1.6rem;box-shadow:0 0 0 2px var(--line);padding:22px 18px 24px}
label{display:block;font:700 15px/24px var(--body);margin:0 0 8px}
.f{margin-bottom:18px}
select,input{width:100%;height:3.4rem;padding:0 16px;background:var(--bg);color:var(--fg);border:0;border-radius:.95rem;
box-shadow:inset 0 0 0 2px var(--line);font:400 17px var(--body);-webkit-appearance:none;appearance:none}
select{background-image:linear-gradient(45deg,transparent 50%,var(--muted) 50%),linear-gradient(135deg,var(--muted) 50%,transparent 50%);
background-position:calc(100% - 22px) 50%,calc(100% - 16px) 50%;background-size:6px 6px;background-repeat:no-repeat;padding-right:40px}
.pw{position:relative}.pw input{padding-right:76px}
.pw button{position:absolute;right:6px;top:6px;height:calc(3.4rem - 12px);padding:0 14px;border:0;border-radius:99px;background:transparent;
color:var(--accent);font:900 12px var(--display);letter-spacing:.08em;text-transform:uppercase}
.go{display:block;width:100%;height:3.4rem;margin-top:24px;border:0;border-radius:99px;background:var(--accent);color:var(--bg);
font:900 14px/14px var(--display);letter-spacing:.08em;text-transform:uppercase}
.note{margin:0 0 20px;color:var(--honey);font:700 15px/24px var(--body)}
.small{font-size:15px;line-height:24px;color:var(--muted);margin:0}
.quiet{display:block;margin:28px auto 0;padding:10px 16px;min-height:44px;border:0;background:none;color:var(--muted);
font:400 15px var(--body);text-decoration:underline;text-underline-offset:3px}
.hide{display:none}
:focus-visible{outline:3px solid var(--accent);outline-offset:3px}
</style></head><body><div class="w">
<div class="brand"><span class="mark"><i></i><i></i></span><b>PAUSEPOD</b></div>
)HTML";

const char PORTAL_SCRIPT[] PROGMEM = R"HTML(<script>
var s=document.getElementById('ssid'),o=document.getElementById('other');
function t(){if(s)o.classList.toggle('hide',s.value!=='');}
if(s){s.onchange=t;t();}
var b=document.getElementById('show'),p=document.getElementById('pass');
b.onclick=function(){var h=p.type==='password';p.type=h?'text':'password';b.textContent=h?'Hide':'Show';};
</script>)HTML";

// Anslutningssidan: frågar /status tills lådan vet. r = wifiSetupResult,
// why = wifiFailReason (se failText).
const char PORTAL_POLL_SCRIPT[] PROGMEM = R"HTML(<script>
function set(h,m){document.getElementById('h').textContent=h;document.getElementById('msg').textContent=m;}
function poll(){fetch('/status',{cache:'no-store'}).then(function(r){return r.json();}).then(function(s){
if(s.r==1){setTimeout(poll,1500);return;}
if(s.r==3){set("Didn't connect",s.why==1?'Wrong password. Check it and try again.':s.why==2?"The box can't find that network. It needs 2.4 GHz.":'That didn\'t work. Try again.');
document.getElementById('again').classList.remove('hide');return;}
set('Connected','The box is online. You can close this page.');
}).catch(function(){setTimeout(poll,2000);});}
setTimeout(poll,1500);
</script>)HTML";

void sendPortalPage(const String& body) {
  String page = FPSTR(PORTAL_HEAD);
  page += body;
  page += "</div></body></html>";
  portalServer.send(200, "text/html; charset=utf-8", page);
}

void handlePortalRoot() {
  lastActivityMs = millis();
  Serial.println("WiFi-sidan: visar inställningssidan");
  String body;
  body += "<p class=\"k\">WiFi setup</p><h1>Connect<br>your box</h1>";
  body += "<p>Choose the WiFi at home. The box saves your pauses through it.</p>";
  body += "<form class=\"panel\" method=\"post\" action=\"/save\">";
  if (wifiSetupResult == 3) {
    body += "<p class=\"note\">";
    body += wifiFailReason == 1 ? "Wrong password. Check it and try again."
          : wifiFailReason == 2 ? "The box can't find that network. It needs 2.4 GHz."
          : "That didn't work. Try again.";
    body += "</p>";
  }

  if (portalSsidCount > 0) {
    body += "<div class=\"f\"><label for=\"ssid\">Network</label><select id=\"ssid\" name=\"ssid\">";
    for (int i = 0; i < portalSsidCount; i++) body += "<option>" + htmlEscape(portalSsids[i]) + "</option>";
    body += "<option value=\"\">Other network</option></select></div>";
    body += "<div class=\"f hide\" id=\"other\">";
  } else {
    body += "<div class=\"f\" id=\"other\">";
  }
  body += "<label for=\"ssid2\">Network name</label>"
          "<input id=\"ssid2\" name=\"ssid2\" autocapitalize=\"none\" autocorrect=\"off\" spellcheck=\"false\"></div>";

  body += "<div class=\"f\"><label for=\"pass\">Password</label><div class=\"pw\">"
          "<input id=\"pass\" name=\"pass\" type=\"password\" autocapitalize=\"none\" autocorrect=\"off\" spellcheck=\"false\">"
          "<button type=\"button\" id=\"show\">Show</button></div></div>";
  body += "<p class=\"small\">2.4 GHz only. If the router has a 5G network, pick the other one.</p>";
  body += "<button class=\"go\" type=\"submit\">Connect</button></form>";
  body += "<form method=\"post\" action=\"/forget\"><button class=\"quiet\" type=\"submit\">Forget saved networks</button></form>";
  body += FPSTR(PORTAL_SCRIPT);
  sendPortalPage(body);
}

void handlePortalSave() {
  lastActivityMs = millis();
  String ssid = portalServer.arg("ssid2");
  ssid.trim();
  if (ssid.length() == 0) ssid = portalServer.arg("ssid");
  String pass = portalServer.arg("pass");
  if (ssid.length() == 0) {
    portalServer.sendHeader("Location", "/");
    portalServer.send(302, "text/plain", "");
    return;
  }
  // Samma väg som appen: nätverks-tasken provar, och loopen sparar nätet
  // först när det gick (handleBleWifi). Förr sparades det här, före
  // försöket, och ett felskrivet lösenord låg sedan kvar bland näten.
  if (wifiSetupResult != 1 && !bleJoinRequested) {
    Serial.printf("WiFi: nytt nät från sidan: %s\n", ssid.c_str());
    xSemaphoreTake(netMutex, portMAX_DELAY);
    strncpy(bleJoinSsid, ssid.c_str(), sizeof(bleJoinSsid) - 1);
    bleJoinSsid[sizeof(bleJoinSsid) - 1] = 0;
    strncpy(bleJoinPass, pass.c_str(), sizeof(bleJoinPass) - 1);
    bleJoinPass[sizeof(bleJoinPass) - 1] = 0;
    xSemaphoreGive(netMutex);
    joinFromPortal = true;
    wifiFailReason = 0;
    wifiSetupResult = 1;
    lastDrawnQr[0] = 0;
    bleJoinDone = false;
    bleJoinRequested = true;
  }
  String body;
  body += "<p class=\"k\">WiFi setup</p><h1 id=\"h\">Connecting</h1>";
  body += "<p id=\"msg\">Look at the box too. It says CONNECTED when it's done.</p>";
  body += "<div class=\"panel\"><p class=\"small\">Network: <b style=\"color:var(--fg)\">" + htmlEscape(ssid) + "</b></p></div>";
  body += "<a id=\"again\" class=\"go hide\" href=\"/\" style=\"line-height:3.4rem;text-align:center;text-decoration:none\">Try again</a>";
  body += FPSTR(PORTAL_POLL_SCRIPT);
  sendPortalPage(body);
}

// Sidan frågar lådan hur det gick. Svarar lådan inte (mobilen tappar nätet en
// stund medan lådan ansluter) frågar den igen; texten om lådans skärm står
// kvar under tiden.
void handlePortalStatus() {
  char buf[40];
  snprintf(buf, sizeof(buf), "{\"r\":%d,\"why\":%d}", (int)wifiSetupResult, (int)wifiFailReason);
  portalServer.sendHeader("Cache-Control", "no-store");
  portalServer.send(200, "application/json", buf);
}

void handlePortalForget() {
  forgetWifiSaved();
  Serial.println("WiFi: sparade nät glömda");
  portalServer.sendHeader("Location", "/");
  portalServer.send(302, "text/plain", "");
}

// Allt annat (mobilernas egna "finns det internet?"-frågor) skickas till
// sidan. Det är så sidan dyker upp av sig själv när mobilen ansluter.
void handlePortalOther() {
  Serial.printf("WiFi-sidan: mobilen frågade efter %s%s\n",
                portalServer.hostHeader().c_str(), portalServer.uri().c_str());
  portalServer.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/");
  portalServer.send(302, "text/plain", "");
}

bool portalRoutesAdded = false;

void startPortal() {
  // Ingen anslutning i bakgrunden medan nätet är uppe: den byter kanal (se
  // ensureWifi). Nätverks-tasken letar själv i sin egen takt.
  WiFi.setAutoReconnect(false);
  WiFi.disconnect();
  WiFi.mode(WIFI_STA);
  scanForPortal();   // innan någon mobil hunnit ansluta
  WiFi.mode(WIFI_AP_STA);
  // DNS måste anges uttryckligen: utan det delar ESP32 inte ut någon DNS till
  // mobilen, mobilens "finns det internet?"-koll når aldrig lådan, och mobilen
  // kopplar ner och byter till ett annat nät. Med lådan som DNS svarar den
  // på kollen med sin egen sida, och mobilen visar "Logga in på nätverket".
  const IPAddress apIp(192, 168, 4, 1);
  WiFi.softAPConfig(apIp, apIp, IPAddress(255, 255, 255, 0), IPAddress(192, 168, 4, 2), apIp);
  static bool eventsAdded = false;
  if (!eventsAdded) {
    // Vad som händer när en mobil ansluter, rad för rad i Serial Monitor.
    // Fastnar det före "fick IP" är det radion; efter, är det sidan.
    WiFi.onEvent([](WiFiEvent_t e, WiFiEventInfo_t) {
      if (e == ARDUINO_EVENT_WIFI_AP_STACONNECTED)    Serial.println("WiFi: en mobil anslöt till inställningsnätet");
      if (e == ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED)   Serial.println("WiFi: mobilen fick IP-adress");
      if (e == ARDUINO_EVENT_WIFI_AP_STADISCONNECTED) Serial.println("WiFi: mobilen kopplade ner från inställningsnätet");
    });
    eventsAdded = true;
  }
  WiFi.softAP(apName, nullptr, 1, 0, 4);
  delay(100);
  portalDns.start(53, "*", WiFi.softAPIP());
  if (!portalRoutesAdded) {
    portalServer.on("/", HTTP_GET, handlePortalRoot);
    portalServer.on("/save", HTTP_POST, handlePortalSave);
    portalServer.on("/forget", HTTP_POST, handlePortalForget);
    portalServer.on("/status", HTTP_GET, handlePortalStatus);
    // Mobilernas egna kontroller (Android, iPhone, Windows): svara med en
    // omdirigering till sidan, så att de förstår att det är ett inloggningsnät.
    portalServer.on("/generate_204", handlePortalOther);
    portalServer.on("/gen_204", handlePortalOther);
    portalServer.on("/hotspot-detect.html", handlePortalOther);
    portalServer.on("/library/test/success.html", handlePortalOther);
    portalServer.on("/connecttest.txt", handlePortalOther);
    portalServer.on("/ncsi.txt", handlePortalOther);
    portalServer.onNotFound(handlePortalOther);
    portalRoutesAdded = true;
  }
  portalServer.begin();
  portalActive = true;
  portalStopAt = 0;
  lastDrawnQr[0] = 0;
  Serial.printf("WiFi: inställningsnätet %s är uppe (%s)\n", apName, WiFi.softAPIP().toString().c_str());
}

void stopPortal() {
  portalServer.stop();
  portalDns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  portalActive = false;
  wifiNeedsSetup = false;
  lastDrawnQr[0] = 0;
  Serial.println("WiFi: inställningsnätet stängt");
}

// Körs i loopen: öppnar nätet när inget känt nät nås, stänger det en stund
// efter att lådan kommit upp.
void handlePortal() {
  if (portalActive) {
    portalDns.processNextRequest();
    portalServer.handleClient();
  }
  unsigned long now = millis();
  // Ställer appen in nätet behövs inget inställningsnät — och dess sökning
  // hade krockat med appens.
  if (!portalActive && wifiNeedsSetup && !wifiUp && !bleWifiActive) startPortal();
  if (portalActive && wifiUp && portalStopAt == 0) portalStopAt = now + PORTAL_LINGER_MS;
  if (portalActive && portalStopAt != 0 && (long)(now - portalStopAt) >= 0) stopPortal();
  if (wifiSetupResult == 2 && wifiOkShownAt == 0) wifiOkShownAt = now;
  if (wifiOkShownAt != 0 && now - wifiOkShownAt > WIFI_OK_SHOW_MS) {
    wifiSetupResult = 0;
    wifiOkShownAt = 0;
  }
}

// En telefon som står på inställningssidan ska inte tappa nätet för att
// lådan letar i bakgrunden (sökningen byter kanal en stund).
bool phoneOnPortal() {
  return portalActive && WiFi.softAPgetStationNum() > 0;
}

// POST till en edge-funktion. Returnerar HTTP-koden (0 = inget svar).
int postToFunction(const char* fn, const String& body, String& response) {
  // Med inställningsnätet uppe letar bara tasken efter WiFi, i sin egen takt.
  if (WiFi.status() != WL_CONNECTED && portalActive) return 0;
  if (!ensureWifi()) return 0;
  WiFiClientSecure client;
  client.setInsecure();   // PROTOTYP: certifikatet kontrolleras inte. setCACert före lansering.
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(client, String(SUPABASE_URL) + "/functions/v1/" + fn)) return 0;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("x-box-id", BOX_ID);
  http.addHeader("x-box-key", BOX_KEY);
  int code = http.POST(body);
  response = http.getString();
  http.end();
  return code;
}

void doLookup() {
  char uid[21];
  xSemaphoreTake(netMutex, portMAX_DELAY);
  strncpy(uid, lookupUid, sizeof(uid));
  xSemaphoreGive(netMutex);

  String response;
  int code = postToFunction("box-tag", String("{\"tag_uid\":\"") + uid + "\"}", response);

  JsonDocument doc;
  bool ok = (code == 200) && !deserializeJson(doc, response);

  xSemaphoreTake(netMutex, portMAX_DELAY);
  lookupOk = ok;
  if (ok) {
    strncpy(lookupStatus, doc["status"] | "", sizeof(lookupStatus) - 1);
    strncpy(lookupName,   doc["username"] | "", sizeof(lookupName) - 1);
    strncpy(lookupCode,   doc["code"] | "", sizeof(lookupCode) - 1);
    strncpy(lookupUrl,    doc["url"] | "", sizeof(lookupUrl) - 1);
    lookupScanned = doc["scanned"] | false;
  } else {
    lookupScanned = false;
    Serial.printf("box-tag svarade %d: %s\n", code, response.c_str());
  }
  // Loopen kan ha frågat om en annan tagg medan anropet pågick, så svaret
  // märks med taggen det gäller — lookupUid är frågan, inte svaret.
  strncpy(lookupResultUid, uid, sizeof(lookupResultUid));
  xSemaphoreGive(netMutex);
}

void doUpload() {
  WifiRecord r;
  unsigned long ago;
  xSemaphoreTake(netMutex, portMAX_DELAY);
  r = uploadRec;
  ago = uploadAgoMs;
  xSemaphoreGive(netMutex);

  char body[200];
  snprintf(body, sizeof(body),
           "{\"tag_uid\":\"%s\",\"seq\":%lu,\"duration_ms\":%lu,\"completed\":%s,\"ended_ago_ms\":%lu}",
           r.tagUid, (unsigned long)r.seq, (unsigned long)r.durationMs,
           r.completed ? "true" : "false", ago);

  String response;
  int code = postToFunction("box-session", String(body), response);
  JsonDocument doc;
  bool parsed = (code == 200) && !deserializeJson(doc, response);
  const char* status = parsed ? (doc["status"] | "") : "";
  Serial.printf("box-session seq %lu → %d %s\n", (unsigned long)r.seq, code, response.c_str());

  // saved/duplicate = sparad. unknown_tag/invalid = kommer aldrig att lyckas,
  // så den tas också bort i stället för att stå och skickas om för evigt.
  int result = (parsed && status[0] != 0) ? 1 : 0;
  xSemaphoreTake(netMutex, portMAX_DELAY);
  uploadResult = result;
  xSemaphoreGive(netMutex);
}

void doStartNotice() {
  uint32_t seq;
  char     tag[21];
  xSemaphoreTake(netMutex, portMAX_DELAY);
  seq = startNoticeSeq;
  strncpy(tag, startNoticeTag, sizeof(tag));
  xSemaphoreGive(netMutex);

  char body[160];
  snprintf(body, sizeof(body),
           "{\"event\":\"start\",\"tag_uid\":\"%s\",\"seq\":%lu,\"started_by\":\"tag\"}",
           tag, (unsigned long)seq);

  String response;
  int code = postToFunction("box-session", String(body), response);
  Serial.printf("box-session seq %lu start → %d %s\n",
                (unsigned long)seq, code, response.c_str());
}

// Näten till appen: starkast först, varje namn en gång, dolda nät utelämnade.
void doBleScan() {
  WiFi.mode(portalActive ? WIFI_AP_STA : WIFI_STA);
  int found = WiFi.scanNetworks();
  ScanNet nets[BLE_NETS_MAX];
  int n = 0;
  for (int pass = 0; pass < found && n < BLE_NETS_MAX; pass++) {
    int best = -1;
    for (int i = 0; i < found; i++) {
      String ssid = WiFi.SSID(i);
      if (ssid.length() == 0 || ssid.length() > 32) continue;
      bool taken = false;
      for (int j = 0; j < n; j++) if (ssid == nets[j].ssid) taken = true;
      if (taken) continue;
      if (best < 0 || WiFi.RSSI(i) > WiFi.RSSI(best)) best = i;
    }
    if (best < 0) break;
    strncpy(nets[n].ssid, WiFi.SSID(best).c_str(), sizeof(nets[n].ssid) - 1);
    nets[n].ssid[sizeof(nets[n].ssid) - 1] = 0;
    nets[n].rssi = (int8_t)WiFi.RSSI(best);
    nets[n].open = WiFi.encryptionType(best) == WIFI_AUTH_OPEN ? 1 : 0;
    n++;
  }
  WiFi.scanDelete();
  xSemaphoreTake(netMutex, portMAX_DELAY);
  memcpy(bleNets, nets, sizeof(ScanNet) * n);
  bleNetCount = n;
  xSemaphoreGive(netMutex);
  Serial.printf("WiFi från appen: %d nät\n", n);
}

// Provar nätet appen skickade. Sparar ingenting — det gör loopen, och bara
// om det gick.
void doBleJoin() {
  char ssid[33], pass[65];
  xSemaphoreTake(netMutex, portMAX_DELAY);
  strncpy(ssid, bleJoinSsid, sizeof(ssid));
  strncpy(pass, bleJoinPass, sizeof(pass));
  xSemaphoreGive(netMutex);
  ssid[sizeof(ssid) - 1] = 0;
  pass[sizeof(pass) - 1] = 0;

  WiFi.mode(portalActive ? WIFI_AP_STA : WIFI_STA);
  WiFi.disconnect();   // byt nät även om ett gammalt nås
  delay(100);
  bool ok = tryConnect(ssid, pass, 15000);
  int why = 0;
  if (ok) {
    strncpy(connectedSsid, ssid, sizeof(connectedSsid) - 1);
    Serial.printf("WiFi-inställning OK: %s (%s)\n", ssid, WiFi.localIP().toString().c_str());
  } else {
    int raw = staDisconnectReason;
    why = classifyJoinFailure();   // före disconnect, som skriver över skälet
    WiFi.disconnect();             // inga försök i bakgrunden (se ensureWifi)
    Serial.printf("WiFi-inställning: kom inte in på %s (skäl %d: %s)\n",
                  ssid, raw, failText(why));
  }
  wifiUp = ok;
  memset(pass, 0, sizeof(pass));
  xSemaphoreTake(netMutex, portMAX_DELAY);
  bleJoinOk = ok;
  wifiFailReason = why;
  xSemaphoreGive(netMutex);
}

void netTask(void*) {
  if (!ensureWifi()) wifiNeedsSetup = true;
  unsigned long lastWifiTry = millis();
  for (;;) {
    if (bleJoinRequested) {
      // Före allt annat: någon står vid lådan med appen och väntar.
      bleJoinRequested = false;
      doBleJoin();
      lastWifiTry = millis();
      bleJoinDone = true;
    } else if (bleScanRequested) {
      bleScanRequested = false;
      doBleScan();
      bleScanDone = true;
    } else if (lookupRequested) {
      lookupRequested = false;
      doLookup();
      lookupDone = true;
    } else if (startNoticeRequested) {
      startNoticeRequested = false;
      doStartNotice();
    } else if (uploadRequested) {
      uploadRequested = false;
      doUpload();
      uploadDone = true;
    } else {
      if (WiFi.status() != WL_CONNECTED) wifiUp = false;
      bool requested = connectRequested;
      unsigned long retryMs = portalActive ? PORTAL_RETRY_MS : WIFI_RETRY_MS;
      // Medan appen ställer in nätet letar tasken inte själv: en sökning mitt
      // i hade bytt kanal under appens försök.
      if (requested || (!wifiUp && !phoneOnPortal() && !bleWifiActive && millis() - lastWifiTry > retryMs)) {
        connectRequested = false;
        lastWifiTry = millis();
        if (requested) WiFi.disconnect();   // byt till det nya nätet även om ett gammalt nås
        bool ok = ensureWifi();
        if (requested) wifiSetupResult = ok ? 2 : 3;
        if (!ok) wifiNeedsSetup = true;
      }
      vTaskDelay(pdMS_TO_TICKS(30));
    }
  }
}

void requestLookup(const char* uid) {
  xSemaphoreTake(netMutex, portMAX_DELAY);
  strncpy(lookupUid, uid, sizeof(lookupUid) - 1);
  lookupUid[sizeof(lookupUid) - 1] = 0;
  xSemaphoreGive(netMutex);
  lookupDone = false;
  lookupRequested = true;
  lastLookupMs = millis();
}

// ─── Display ────────────────────────────────────────────────
//
// Skärmen följer PausePod-designsystemet, och lådan bor i appens NATTRUM
// (app-night-*): det är rummet där en paus pågår, och det är mörkt i båda
// lägena. Det betyder:
//
//  - Marinblå botten, gräddvitt bläck (aldrig rent vitt eller grått).
//  - Pausmärket — två stående rundade staplar — i appens accent #2e86de.
//    Det är det enda "ifyllda" på skärmen, som PAUSE-knappen i appen.
//  - Rummets ljusblå (night-hue) för etiketter och mätare.
//  - Grönt är lådans bekräftelse och syns bara i startceremonins bock.
//  - Honung är den varma vändningen: ON HOLD och PAUSE DONE.
//  - Rubriker i versaler, tjocka (närmast Arial Black som går att få ur
//    TFT_eSPI: FreeSansBold ritad två gånger med en pixels förskjutning).
//    Instruktioner på tre till fyra ord, inga utropstecken, inga pronomen.
//  - Mätare är stående rundade staplar, som märket.
//  - Bakgrunden rör sig inte. Bara märket andas på startsidan.
//
// Utan PSRAM ritas skärmen i 8 bitar, och då blir marinblått svart och
// tonerna grövre. Slå på Verktyg → PSRAM → "OPI PSRAM" för rätt färger.

TFT_eSPI tft = TFT_eSPI();
TFT_eSprite sprite = TFT_eSprite(&tft);
bool spriteOK = false;

// Rgb bor i pausepod_types.h: Arduino lägger funktionsdeklarationer överst i
// filen, före allt annat, så en typ i en funktions signatur måste finnas där.

// Ur designsystemet (tokens.json i PausePod-systemet)
// Botten, ytan och spåren är mörkare än appens night-bg (#0b1630): på lådans
// IPS-skärm lyste den marinblå som intensivt blå. Nästan svart med en aning
// blått ger märket och glorian något att lysa mot.
const Rgb C_BG     = {0x03, 0x06, 0x0e};  // nästan svart, en aning blått
const Rgb C_SURF   = {0x0a, 0x11, 0x24};  // yta i pillerna
const Rgb C_LINE   = {0x16, 0x22, 0x44};  // spår, tomma staplar, ringar
const Rgb C_HUE    = {0x8c, 0xbc, 0xff};  // app-night-hue: etiketter, mätare
const Rgb C_ACCENT = {0x2e, 0x86, 0xde};  // app-accent: pausmärket
const Rgb C_INK    = {0xff, 0xf4, 0xec};  // gräddvitt bläck, rgba(255,244,236,a)
const Rgb C_HONEY  = {0xf0, 0xb9, 0x78};  // honey: den varma vändningen
const Rgb C_GREEN  = {0x3c, 0xc8, 0x78};  // lådans GREEN: bara bocken
const Rgb C_RED    = {0xe8, 0x5c, 0x4f};  // bara batterisymbolen under 10 %

uint16_t BG, SURF, LINE, HUE, ACCENT, INK, INK_2, INK_3, HONEY, GREEN, RED;

uint16_t col(Rgb c) { return tft.color565(c.r, c.g, c.b); }

// a → b, k = 0..1. Används för toningar och för bläckets alfanivåer.
uint16_t mix(Rgb a, Rgb b, float k) {
  if (k < 0.0) k = 0.0;
  if (k > 1.0) k = 1.0;
  return tft.color565(a.r + (b.r - a.r) * k + 0.5,
                      a.g + (b.g - a.g) * k + 0.5,
                      a.b + (b.b - a.b) * k + 0.5);
}

// En färg tonad upp ur botten.
uint16_t fadeIn(Rgb c, float k) { return mix(C_BG, c, k); }

void initColors() {
  BG     = col(C_BG);
  SURF   = col(C_SURF);
  LINE   = col(C_LINE);
  HUE    = col(C_HUE);
  ACCENT = col(C_ACCENT);
  INK    = col(C_INK);
  INK_2  = mix(C_BG, C_INK, 0.68);   // brödtext
  INK_3  = mix(C_BG, C_INK, 0.50);   // tredje nivån, aldrig under 0.5
  HONEY  = col(C_HONEY);
  GREEN  = col(C_GREEN);
  RED    = col(C_RED);
}

const int SCREEN_W = 320;
const int SCREEN_H = 170;
const int CENTER_X = 160;
const int CENTER_Y = 85;
const int RING_R = 46;
const unsigned long BREATH_CYCLE_MS = 8000;

unsigned long lastFrame = 0;
const unsigned long FRAME_INTERVAL_MS = 33;

// ── Former ──

// Pausmärket: två stående staplar med helt rundade ändar.
void drawPauseMark(int cx, int cy, int h, uint16_t color) {
  int w   = max(4, (h * 10) / 36);
  int gap = max(3, (w * 4) / 5);
  int x   = cx - w - gap / 2;
  int y   = cy - h / 2;
  sprite.fillSmoothRoundRect(x, y, w, h, w / 2, color);
  sprite.fillSmoothRoundRect(x + w + gap, y, w, h, w / 2, color);
}

// En pill: helt rundad rektangel. Med `ring` ritas bara en 2 px kant runt
// `fill` — designsystemets ring-line i stället för skugga.
void drawPill(int cx, int cy, int w, int h, uint16_t fill, uint16_t ring) {
  int x = cx - w / 2, y = cy - h / 2;
  if (ring != fill) {
    sprite.fillSmoothRoundRect(x, y, w, h, h / 2, ring);
    sprite.fillSmoothRoundRect(x + 2, y + 2, w - 4, h - 4, h / 2 - 2, fill);
  } else {
    sprite.fillSmoothRoundRect(x, y, w, h, h / 2, fill);
  }
}

// Hel ring, kantutjämnad.
void drawRing(int cx, int cy, int r, int thickness, uint16_t color) {
  sprite.fillSmoothCircle(cx, cy, r + thickness / 2, color);
  sprite.fillSmoothCircle(cx, cy, r - thickness / 2, BG);
}

void drawCheck(int cx, int cy, int size, int thickness, float progress, uint16_t color) {
  if (progress <= 0.0) return;
  if (progress > 1.0) progress = 1.0;
  float ax = cx - size * 0.42, ay = cy + size * 0.05;
  float bx = cx - size * 0.10, by = cy + size * 0.34;
  float ex = cx + size * 0.45, ey = cy - size * 0.32;
  const float SHORT_PART = 0.35;
  if (progress <= SHORT_PART) {
    float t = progress / SHORT_PART;
    sprite.drawWideLine(ax, ay, ax + (bx - ax) * t, ay + (by - ay) * t, thickness, color);
  } else {
    float t = (progress - SHORT_PART) / (1.0 - SHORT_PART);
    sprite.drawWideLine(ax, ay, bx, by, thickness, color);
    sprite.drawWideLine(bx, by, bx + (ex - bx) * t, by + (ey - by) * t, thickness, color);
  }
}

// Mjuk gloria bakom pausmärket, räknad pixel för pixel: ljusast närmast
// märket och borta vid kanten, utan trappsteg. Står still — det är inte
// bakgrunden som rör sig, det är märket som lyser.
//
// En gloria behöver många mellantoner av blått, och i 8 bitar (PSRAM av)
// finns bara fyra blå nivåer: den blev hackiga ringar. Där ritas ingen.
bool deepColor = true;   // sätts i setup(): 16 bitar = PSRAM finns

const uint8_t BAYER4[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

void drawHalo(int cx, int cy, int r, float k) {
  if (!deepColor || k <= 0.0) return;
  const float PEAK = 0.30;   // hur starkt den lyser mitt bakom märket
  const float r2 = (float)r * r;
  for (int y = -r; y <= r; y++) {
    for (int x = -r; x <= r; x++) {
      float d2 = (float)x * x + (float)y * y;
      if (d2 >= r2) continue;
      float t = 1.0 - sqrtf(d2) / r;      // 1 i mitten, 0 vid kanten
      float a = t * t * (3.0 - 2.0 * t);  // smoothstep: mjuk ut mot kanten
      float m = a * PEAK * k;
      if (m < 0.003) continue;   // ytterkanten: lämna botten orörd
      // Bayer-dither: skärmen har 32 nivåer rött/blått och 64 grönt, och i
      // de mörka tonerna syns stegen som ringar. Ett fint mönster av ±ett
      // halvt steg får ögat att se mellantonerna i stället.
      float n = (BAYER4[(y + r) & 3][(x + r) & 3] + 0.5) / 16.0 - 0.5;
      float rr = C_BG.r + (C_ACCENT.r - C_BG.r) * m + n * 8.0;
      float gg = C_BG.g + (C_ACCENT.g - C_BG.g) * m + n * 4.0;
      float bb = C_BG.b + (C_ACCENT.b - C_BG.b) * m + n * 8.0;
      sprite.drawPixel(cx + x, cy + y,
        // Aldrig mörkare än botten: annars blir glorians ytterkant en mörk ring.
        tft.color565(constrain(rr, (float)C_BG.r, 255.0f), constrain(gg, (float)C_BG.g, 255.0f),
                     constrain(bb, (float)C_BG.b, 255.0f)));
    }
  }
}

// ── Text ──

// Rubrik: versaler, tjock. Ritas två gånger med en pixel emellan, för
// TFT_eSPI har ingen Arial Black.
void drawHeavy(const String& s, int x, int y, uint16_t color) {
  sprite.setTextColor(color);
  sprite.drawString(s, x, y);
  sprite.drawString(s, x + 1, y);
}

// Största rubrikstorleken som får plats på `maxW`.
void fitHeadline(const String& s, int maxW) {
  sprite.setFreeFont(&FreeSansBold24pt7b);
  if (sprite.textWidth(s) + 1 <= maxW) return;
  sprite.setFreeFont(&FreeSansBold18pt7b);
  if (sprite.textWidth(s) + 1 <= maxW) return;
  sprite.setFreeFont(&FreeSansBold12pt7b);
}

// Liten etikett över en rubrik (designsystemets "kicker").
void drawKicker(const char* s, int x, int y, uint16_t color) {
  sprite.setFreeFont(&FreeSansBold9pt7b);
  sprite.setTextColor(color);
  sprite.drawString(s, x, y);
}

void drawBody(const char* s, int x, int y, uint16_t color) {
  sprite.setFreeFont(&FreeSans9pt7b);
  sprite.setTextColor(color);
  sprite.drawString(s, x, y);
}

// Instruktion i en pill med ring, centrerad.
void drawInstructionPill(const char* s, int cy, uint16_t text, uint16_t ring) {
  sprite.setFreeFont(&FreeSansBold9pt7b);
  int w = sprite.textWidth(s) + 40;
  drawPill(CENTER_X, cy, w, 32, BG, ring);
  sprite.setTextDatum(MC_DATUM);
  sprite.setTextColor(text);
  sprite.drawString(s, CENTER_X, cy);
}

// ── Tid ──

float breathProgress(unsigned long elapsed) {
  elapsed = elapsed % BREATH_CYCLE_MS;
  if (elapsed < BREATH_CYCLE_MS / 2) {
    float t = elapsed / (float)(BREATH_CYCLE_MS / 2);
    return 0.5 - 0.5 * cos(t * PI);
  }
  float t = (elapsed - BREATH_CYCLE_MS / 2) / (float)(BREATH_CYCLE_MS / 2);
  return 1.0 - (0.5 - 0.5 * cos(t * PI));
}

String formatDuration(uint64_t ms) {
  uint32_t totalSec = ms / 1000;
  uint32_t h = totalSec / 3600;
  uint32_t m = (totalSec % 3600) / 60;
  uint32_t s = totalSec % 60;
  char buf[16];
  if (h > 0) sprintf(buf, "%lu:%02lu:%02lu", (unsigned long)h, (unsigned long)m, (unsigned long)s);
  else       sprintf(buf, "%02lu:%02lu", (unsigned long)m, (unsigned long)s);
  return String(buf);
}

// Batterinivån ur spänningen. En LiPo är inte linjär: den ligger länge runt
// 3,7–3,9 V och faller sedan snabbt, så en rak linje 3,3–4,2 V visade 20 %
// när batteriet i själva verket nästan var tomt. Tabellen är en vanlig
// urladdningskurva för en cell; spänningen mäts genom kortets 2:1-delare.
// Med USB-C i ligger laddspänningen på och nivån visar nära 100 %.
int batteryPercent() {
  float v = analogReadMilliVolts(BATTERY_ADC_PIN) * 2.0 / 1000.0;
  const float V[] = {3.30, 3.50, 3.60, 3.65, 3.70, 3.75, 3.80, 3.90, 4.00, 4.10, 4.20};
  const int   P[] = {   0,    3,    8,   15,   25,   35,   45,   62,   77,   90,  100};
  if (v <= V[0]) return 0;
  for (int i = 1; i < 11; i++) {
    if (v <= V[i]) return P[i - 1] + (int)((v - V[i - 1]) / (V[i] - V[i - 1]) * (P[i] - P[i - 1]));
  }
  return 100;
}

// Batterinivån som skärmen visar. Läses var 20:e sekund och medelvärdesbildas,
// så att symbolen inte blinkar fram och tillbaka vid 20 %.
const int BATTERY_LOW_PCT      = 20;   // symbolen syns
const int BATTERY_CRITICAL_PCT = 10;   // symbolen blir röd
int shownBatteryPct = 100;
unsigned long lastBatteryReadMs = 0;

void updateShownBattery() {
  unsigned long now = millis();
  if (lastBatteryReadMs != 0 && now - lastBatteryReadMs < 20000) return;
  int p = batteryPercent();
  shownBatteryPct = (lastBatteryReadMs == 0) ? p : (shownBatteryPct * 3 + p) / 4;
  lastBatteryReadMs = now;
}

// En liten batterisymbol uppe till höger, bara när batteriet börjar ta slut.
// Honung under 20 %, designsystemets varma "observera". Under 10 % blir hela
// symbolen röd — ingen text, lådan säger det med färgen i stället.
void drawBatteryWarning() {
  if (shownBatteryPct > BATTERY_LOW_PCT) return;
  uint16_t c = (shownBatteryPct <= BATTERY_CRITICAL_PCT) ? RED : HONEY;
  const int w = 22, h = 11, x = SCREEN_W - 14 - w, y = 12;
  sprite.drawRoundRect(x, y, w, h, 3, c);
  sprite.fillRoundRect(x + w, y + 3, 3, 5, 1, c);   // knoppen
  int fill = max(2, (int)((w - 4) * shownBatteryPct / 100.0 + 0.5));
  sprite.fillRect(x + 2, y + 2, fill, h - 4, c);
}

// Alla skärmar lämnas till displayen härigenom, så att batterisymbolen
// hamnar överst på dem alla.
void pushFrame() {
  drawBatteryWarning();
  sprite.pushSprite(0, 0);
}

// Namnet i versaler och kortat så att det ryms på en rad.
String displayName() {
  String n = String(tagOwnerName);
  n.toUpperCase();
  if (n.length() > 14) n = n.substring(0, 14);
  return n;
}

// ─── Renderare ──────────────────────────────────────────────

// Ingen telefon: märket andas bredvid ordmärket.
void renderLogo() {
  sprite.fillSprite(BG);
  float b = breathProgress(millis() - phaseStartMs);

  sprite.setFreeFont(&FreeSansBold18pt7b);
  String word = "PAUSEPOD";
  int wordW = sprite.textWidth(word) + 1;
  const int markH = 34, markBox = 28, gap = 14;
  int x0 = (SCREEN_W - (markBox + gap + wordW)) / 2;

  drawPauseMark(x0 + markBox / 2, 72, markH, fadeIn(C_ACCENT, 0.45 + 0.55 * b));
  sprite.setTextDatum(ML_DATUM);
  drawHeavy(word, x0 + markBox + gap, 72, INK);

  sprite.setTextDatum(MC_DATUM);
  drawBody("Phone in to start.", CENTER_X, 124, INK_2);
  pushFrame();
}

// Taggen läst, servern tillfrågad: märkets staplar turas om att lysa.
void renderChecking() {
  sprite.fillSprite(BG);
  float t = ((millis() - phaseStartMs) % 1200) / 1200.0;
  float kl = 0.5 + 0.5 * cos(t * 2 * PI);
  const int h = 40, w = 11, gap = 9;
  int x = CENTER_X - w - gap / 2;
  sprite.fillSmoothRoundRect(x, 66 - h / 2, w, h, w / 2, fadeIn(C_ACCENT, 0.35 + 0.65 * kl));
  sprite.fillSmoothRoundRect(x + w + gap, 66 - h / 2, w, h, w / 2, fadeIn(C_ACCENT, 0.35 + 0.65 * (1 - kl)));

  sprite.setTextDatum(MC_DATUM);
  drawBody("Checking the tag.", CENTER_X, 122, INK_2);
  pushFrame();
}

// Känd tagg: hälsningen och vad som händer härnäst.
void renderHello() {
  sprite.fillSprite(BG);
  String hi = String("HI, ") + displayName();
  sprite.setTextDatum(MC_DATUM);
  fitHeadline(hi, SCREEN_W - 32);
  drawHeavy(hi, CENTER_X, 62, INK);
  drawInstructionPill("LID DOWN TO START", 118, HUE, LINE);
  pushFrame();
}

void renderOffline() {
  sprite.fillSprite(BG);
  drawPauseMark(CENTER_X, 50, 30, LINE);
  sprite.setTextDatum(MC_DATUM);
  sprite.setFreeFont(&FreeSansBold18pt7b);
  drawHeavy("NO CONNECTION", CENTER_X, 98, INK);
  drawBody(portalActive ? "Lift the phone to set up WiFi." : "Trying again.", CENTER_X, 134, INK_2);
  pushFrame();
}

// ── QR ──
//
// esp_qrcode ritar via en callback utan användardata, så rutan bor här.
const int QR_AREA = 138;   // den vita rutans sida
const int QR_X    = 14;
const int QR_PAD  = 8;     // tyst zon innanför den vita kanten

void drawQrToSprite(esp_qrcode_handle_t qr) {
  const int modules = esp_qrcode_get_size(qr);
  const int scale = (QR_AREA - 2 * QR_PAD) / modules;
  const int size = modules * scale;
  const int box = size + 2 * QR_PAD;
  const int bx = QR_X + (QR_AREA - box) / 2;
  const int by = (SCREEN_H - box) / 2;
  sprite.fillSmoothRoundRect(bx, by, box, box, 10, TFT_WHITE);
  for (int y = 0; y < modules; y++) {
    for (int x = 0; x < modules; x++) {
      if (esp_qrcode_get_module(qr, x, y)) {
        sprite.fillRect(bx + QR_PAD + x * scale, by + QR_PAD + y * scale, scale, scale, TFT_BLACK);
      }
    }
  }
}

// QR-koden till vänster och en spalt till höger: etikett, två rader rubrik,
// en rad text och en pill. Används av en ny tagg och av WiFi-inställningen.
void renderQrPanel(const char* qrText, const char* kicker, const char* h1, const char* h2,
                   const char* small, const char* pillText) {
  sprite.fillSprite(BG);
  esp_qrcode_config_t cfg = ESP_QRCODE_CONFIG_DEFAULT();
  cfg.display_func = drawQrToSprite;
  cfg.max_qrcode_version = 10;
  cfg.qrcode_ecc_level = ESP_QRCODE_ECC_LOW;
  esp_qrcode_generate(&cfg, qrText);

  const int x = QR_X + QR_AREA + 16;          // högerspaltens vänsterkant
  const int colW = SCREEN_W - x - 12;
  sprite.setTextDatum(TL_DATUM);
  drawKicker(kicker, x, 16, HUE);

  sprite.setFreeFont(&FreeSansBold18pt7b);
  if (sprite.textWidth(h1) + 1 > colW || sprite.textWidth(h2) + 1 > colW) sprite.setFreeFont(&FreeSansBold12pt7b);
  drawHeavy(h1, x, 40, INK);
  drawHeavy(h2, x, 72, INK);

  drawBody(small, x, 104, INK_2);

  // Pillen: koden med bokstäverna lite isär, eller ett längre namn i mindre stil.
  const int pillCy = 145, pillH = 32;
  sprite.setFreeFont(&FreeSansBold12pt7b);
  const int len = strlen(pillText);
  int track = 3;
  int total = 0;
  char ch[2] = {0, 0};
  for (int i = 0; i < len; i++) { ch[0] = pillText[i]; total += sprite.textWidth(ch) + (i ? track : 0); }
  if (total > colW - 20) {
    // Ett långt namn (nätets): pillen går ut till skärmkanten, texten i 9 pt.
    const int px = x - 6, pw = SCREEN_W - 4 - px;
    drawPill(px + pw / 2, pillCy, pw, pillH, SURF, LINE);
    sprite.setFreeFont(&FreeSansBold9pt7b);
    if (sprite.textWidth(pillText) > pw - 20) sprite.setFreeFont(&FreeSans9pt7b);
    sprite.setTextDatum(MC_DATUM);
    sprite.setTextColor(INK);
    sprite.drawString(pillText, px + pw / 2, pillCy);
  } else {
    drawPill(x + colW / 2, pillCy, colW, pillH, SURF, LINE);
    sprite.setTextColor(INK);
    int cx = x + (colW - total) / 2;
    sprite.setTextDatum(ML_DATUM);
    for (int i = 0; i < len; i++) {
      ch[0] = pillText[i];
      sprite.drawString(ch, cx, pillCy);
      cx += sprite.textWidth(ch) + track;
    }
  }
  pushFrame();
}

// Ny tagg: QR-koden till appen, och koden att skriva in.
void renderPairing() {
  renderQrPanel(pairUrl[0] ? pairUrl : PAIR_URL_FALLBACK,
                "NEW TAG", "SCAN TO", "PAIR", "Or type the code:", pairCode);
}

// Inget känt WiFi: QR-koden ansluter mobilen till lådans eget nät, och där
// dyker inställningssidan upp av sig själv.
void renderWifiSetup() {
  char qr[64];
  snprintf(qr, sizeof(qr), "WIFI:T:nopass;S:%s;;", apName);
  renderQrPanel(qr, "NO WIFI", "SCAN TO", "SET UP",
                wifiSetupResult == 3 ? failText(wifiFailReason) : "Or join the WiFi:", apName);
}

// Steg två på inställningsnätet: mobilen har anslutit, men alla telefoner
// öppnar inte sidan själva. Den här koden öppnar den i webbläsaren.
void renderWifiOpenPage() {
  renderQrPanel("http://192.168.4.1/", "WIFI SETUP", "SCAN", "AGAIN",
                wifiSetupResult == 3 ? failText(wifiFailReason) : "Or open in a browser:", "192.168.4.1");
}

// WiFi från appen: koden som appen ska skriva in, i tre plus tre siffror.
// Stage 1 = ansluter, 2 = gick inte (då står koden kvar för ett nytt försök).
void renderWifiCode() {
  sprite.fillSprite(BG);
  sprite.setTextDatum(MC_DATUM);
  if (bleWifiStage == 1) {
    drawPauseMark(CENTER_X, 56, 40, ACCENT);
    sprite.setFreeFont(&FreeSansBold18pt7b);
    drawHeavy("CONNECTING", CENTER_X, 108, INK);
    drawBody(bleWifiSsid, CENTER_X, 142, INK_2);
    pushFrame();
    return;
  }
  drawKicker("WIFI SETUP", CENTER_X, 22, HUE);
  char shown[8];
  snprintf(shown, sizeof(shown), "%.3s %.3s", bleWifiCode, bleWifiCode + 3);
  sprite.setFreeFont(&FreeSansBold24pt7b);
  drawHeavy(shown, CENTER_X, 78, INK);
  if (bleWifiStage == 2) {
    char line[40];
    snprintf(line, sizeof(line), "%s Try again.", failText(wifiFailReason));
    drawBody(line, CENTER_X, 132, HONEY);
  }
  else                   drawBody("Type the code in the app.", CENTER_X, 132, INK_2);
  pushFrame();
}

// Taggen registrerades medan QR-koden stod kvar.
void renderPaired() {
  sprite.fillSprite(BG);
  drawRing(CENTER_X, 46, 22, 5, GREEN);
  drawCheck(CENTER_X, 46, 22, 6, 1.0, GREEN);
  String n = String(pairedName);
  n.toUpperCase();
  if (n.length() > 14) n = n.substring(0, 14);
  String hi = String("HI, ") + n;
  sprite.setTextDatum(MC_DATUM);
  fitHeadline(hi, SCREEN_W - 32);
  drawHeavy(hi, CENTER_X, 100, INK);
  drawBody("Tag paired. Phone in to start.", CENTER_X, 140, INK_2);
  pushFrame();
}

// QR-koden skannad, inte bekräftad än. Samma upplägg som HI, NAMN, så att
// skärmarna läses som steg i rad: ringen står still, bocken ritas in.
// ─── "Lådan når inte servern" ────────────────────────────
//
// Pauser som väntar är normalt och ska inte sägas. Men ligger tre eller fler
// oskickade har ingen uppladdning lyckats på tre pauser, och då är något fel
// som bara användaren kan åtgärda. Villkoret räknar pauser i stället för tid,
// eftersom lådan inte har någon klocka och millis() nollställs vid omstart.
//
// Meddelandet visas i fyra sekunder när lådan vaknar, sedan den vanliga
// loggan. Aldrig mitt i en paus, och aldrig permanent: en tillsägelse varje
// gång locket öppnas hör inte hemma i den här produkten.
//
// TODO (steg 4, när appens wifi-skärm finns): byt texten mot en QR-kod som
// djuplänkar till wifi-inställningen för just den här lådan. Lådan ritar
// redan QR-koder i registreringsflödet, så det är samma kod med annan länk.
const unsigned long WIFI_NOTICE_MS        = 4000;
const int           WIFI_NOTICE_MIN_QUEUE = 3;
bool          wifiNoticeActive  = false;
unsigned long wifiNoticeStartMs = 0;

void maybeShowWifiNotice() {
  if (wifiQueueCount < WIFI_NOTICE_MIN_QUEUE) return;
  wifiNoticeActive  = true;
  wifiNoticeStartMs = millis();
}

bool wifiNoticeDue() {
  if (!wifiNoticeActive) return false;
  if (millis() - wifiNoticeStartMs >= WIFI_NOTICE_MS ||
      wifiQueueCount < WIFI_NOTICE_MIN_QUEUE) {
    wifiNoticeActive = false;
    return false;
  }
  return true;
}

// Två rader: vad som är fel och vad man ska göra. Ingen siffra — kön är
// lådans ensak, och appen är den som förklarar varför det inte går.
// Honung, aldrig rött: rött är batterisymbolen under 10 %.
void renderNeedsWifi() {
  sprite.fillSprite(BG);
  sprite.setTextDatum(MC_DATUM);
  bool everSetUp = wifiSavedCount > 0;
  String h = everSetUp ? "NO WIFI" : "SET UP WIFI";
  fitHeadline(h, SCREEN_W - 32);
  drawHeavy(h, CENTER_X, 70, HONEY);
  drawBody(everSetUp ? "Open the app to reconnect." : "Open the app to connect.",
           CENTER_X, 110, INK_2);
  pushFrame();
}

void renderScanned(float progress) {
  sprite.fillSprite(BG);
  drawRing(CENTER_X, 46, 22, 5, GREEN);
  drawCheck(CENTER_X, 46, 22, 6, progress, GREEN);
  sprite.setTextDatum(MC_DATUM);
  String h = "SCANNED";
  fitHeadline(h, SCREEN_W - 32);
  drawHeavy(h, CENTER_X, 100, INK);
  drawBody("Confirm on your phone.", CENTER_X, 140, INK_2);
  pushFrame();
}

// Inställningen gick igenom.
void renderWifiOk() {
  sprite.fillSprite(BG);
  drawRing(CENTER_X, 52, 24, 5, GREEN);
  drawCheck(CENTER_X, 52, 24, 6, 1.0, GREEN);
  sprite.setTextDatum(MC_DATUM);
  sprite.setFreeFont(&FreeSansBold18pt7b);
  drawHeavy("CONNECTED", CENTER_X, 108, INK);
  drawBody(connectedSsid, CENTER_X, 142, INK_2);
  pushFrame();
}

// IDLE visar det taggen säger: inget, kollar, hej, QR eller ingen anslutning.
// Utan tagg och utan WiFi visar den hur lådan ställs in. QR-bilderna ritas
// om bara när innehållet byts — de räknas inte fram 30 gånger i sekunden.
char lastDrawnQr[64] = "";

// Ritar en QR-skärm bara om nyckeln är ny.
bool qrNeedsDraw(const char* key) {
  if (strcmp(lastDrawnQr, key) == 0) return false;
  strncpy(lastDrawnQr, key, sizeof(lastDrawnQr) - 1);
  lastDrawnQr[sizeof(lastDrawnQr) - 1] = 0;
  return true;
}

void renderIdle() {
  // Appen ställer in WiFi: koden går före allt annat, för någon står vid
  // lådan och läser av den.
  if (bleWifiActive) {
    char key[24];
    snprintf(key, sizeof(key), "wcode:%s:%d:%d", bleWifiCode, bleWifiStage, (int)wifiFailReason);
    if (qrNeedsDraw(key)) renderWifiCode();
    return;
  }
  if (!tagPresent || tagInfo == TI_NONE) {
    if (pairedShownAt != 0) { lastDrawnQr[0] = 0; renderPaired(); return; }
    if (pairHold && pairCode[0]) {
      char key[24];
      if (pairScanned) {
        unsigned long since = millis() - pairScannedAt;
        if (since < SCANNED_CHECK_MS) {
          // Bocken ritas in: rita om varje bildruta tills den är klar.
          lastDrawnQr[0] = 0;
          renderScanned(since / (float)SCANNED_CHECK_MS);
        } else {
          // Sedan en stillbild, ritad en gång.
          snprintf(key, sizeof(key), "scanned:%s", pairCode);
          if (qrNeedsDraw(key)) renderScanned(1.0);
        }
        return;
      }
      snprintf(key, sizeof(key), "pair:%s", pairCode);   // samma nyckel: ingen omritning vid lyftet
      if (qrNeedsDraw(key)) renderPairing();
      return;
    }
    if (wifiSetupResult == 2 && wifiOkShownAt != 0) { lastDrawnQr[0] = 0; renderWifiOk(); return; }
    if (portalActive && !wifiUp) {
      // En mobil på lådans nät: steg två, QR-koden till sidan. Inte efter
      // att lösenordet skickats — då ska man titta på lådan, inte skanna.
      bool phoneOn = WiFi.softAPgetStationNum() > 0 && wifiSetupResult != 1;
      char key[48];
      snprintf(key, sizeof(key), "wifi:%s:%d:%d:%d", apName, wifiSetupResult == 3 ? 3 : 0,
               (int)wifiFailReason, phoneOn ? 1 : 0);
      if (qrNeedsDraw(key)) {
        if (phoneOn) renderWifiOpenPage();
        else         renderWifiSetup();
      }
      return;
    }
    if (wifiNoticeDue()) { lastDrawnQr[0] = 0; renderNeedsWifi(); return; }
    lastDrawnQr[0] = 0;
    renderLogo();
    return;
  }
  switch (tagInfo) {
    case TI_PENDING:
      lastDrawnQr[0] = 0;
      renderChecking();
      break;
    case TI_KNOWN:
      lastDrawnQr[0] = 0;
      renderHello();
      break;
    case TI_UNKNOWN: {
      char key[24];
      snprintf(key, sizeof(key), "pair:%s", pairCode);
      if (qrNeedsDraw(key)) renderPairing();
      break;
    }
    case TI_OFFLINE:
      lastDrawnQr[0] = 0;
      renderOffline();
      break;
    default:
      renderLogo();
  }
}

// Pausen som pågår: märket och dess gloria, inget annat. Locket är stängt.
void drawActiveMark(float k) {
  drawHalo(CENTER_X, CENTER_Y, 78, k);
  drawPauseMark(CENTER_X, CENTER_Y, 64, fadeIn(C_ACCENT, k));
}

// Startceremonin: grön bock (lådans bekräftelse) → märket tonar in.
// Klockan går redan under ceremonin.
void renderCheckedIn() {
  sprite.fillSprite(BG);
  unsigned long t = millis() - phaseStartMs;
  sprite.setTextDatum(MC_DATUM);

  if (t < CER_CHECK_END) {
    float draw = t / (float)CHECK_DRAW_MS;
    float fade = 1.0;
    unsigned long left = CER_CHECK_END - t;
    if (left < CHECK_FADE_MS) fade = left / (float)CHECK_FADE_MS;
    uint16_t g = fadeIn(C_GREEN, fade);
    drawRing(CENTER_X, CENTER_Y, RING_R, 6, g);
    drawCheck(CENTER_X, CENTER_Y, RING_R, 9, draw, g);
  } else {
    float k = (t - CER_CHECK_END) / (float)LOGO_FADE_MS;
    if (k > 1.0) k = 1.0;
    drawActiveMark(k);
  }
  pushFrame();
}

// Appens flöde: två steg, och en mätare av två staplar som säger var man är.

void renderActive() {
  sprite.fillSprite(BG);
  drawActiveMark(1.0);
  pushFrame();
}

// Locket öppet: klockan står, och fristen rinner ur en rad staplar — en per
// sekund, samma form som märket.
void renderRespite() {
  sprite.fillSprite(BG);
  unsigned long since = millis() - respiteStartMs;
  unsigned long left  = (since >= RESPITE_MS) ? 0 : (RESPITE_MS - since);

  sprite.setTextDatum(MC_DATUM);
  drawKicker("ON HOLD", CENTER_X, 20, HONEY);
  sprite.setFreeFont(&FreeSansBold24pt7b);
  drawHeavy(formatDuration(elapsedMs()), CENTER_X, 64, INK);

  const int bars = RESPITE_MS / 1000;
  const int bw = 5, bh = 18, bgap = 3;
  int total = bars * bw + (bars - 1) * bgap;
  int x = (SCREEN_W - total) / 2;
  float remaining = left / 1000.0;
  for (int i = 0; i < bars; i++) {
    float k = remaining - i;                 // 1 = full stapel, 0 = tom
    uint16_t c = (k >= 1.0) ? HUE : (k <= 0.0 ? LINE : mix(C_LINE, C_HUE, k));
    sprite.fillSmoothRoundRect(x + i * (bw + bgap), 102, bw, bh, 2, c);
  }
  drawBody("Lid down to go on.", CENTER_X, 146, INK_2);
  pushFrame();
}

// Klar: tiden, i honung och grädde. Rekordet får en honungsfylld pill med
// marinblå text (designsystemet: mörk text på honung).
void renderEnded() {
  sprite.fillSprite(BG);
  sprite.setTextDatum(MC_DATUM);
  drawKicker("PAUSE DONE", CENTER_X, 26, HONEY);
  sprite.setFreeFont(&FreeSansBold24pt7b);
  drawHeavy(formatDuration(endedDurationMs), CENTER_X, 76, INK);
  if (endedWasRecord) {
    sprite.setFreeFont(&FreeSansBold9pt7b);
    int w = sprite.textWidth("LONGEST YET") + 36;
    drawPill(CENTER_X, 128, w, 30, HONEY, HONEY);
    sprite.setTextColor(BG);
    sprite.drawString("LONGEST YET", CENTER_X, 128);
  }
  pushFrame();
}

// ─── Sessionslogik ──────────────────────────────────────────

// Startar klockan. Bara en app-paus berättar det för appen.
void startSession() {
  strncpy(sessionTagUid, tagUid, sizeof(sessionTagUid));

  activeSeq = nextSeq++;
  prefs.putUInt("next_seq", nextSeq);

  // Tala om för servern att pausen börjat.
  if (sessionTagUid[0]) {
    xSemaphoreTake(netMutex, portMAX_DELAY);
    startNoticeSeq = activeSeq;
    strncpy(startNoticeTag, sessionTagUid, sizeof(startNoticeTag));
    xSemaphoreGive(netMutex);
    startNoticeRequested = true;
  }
  sessionAccumMs   = 0;
  sessionSegmentMs = millis();
  lastCheckpointMs = millis();
  playStartTone();
  Serial.printf("Session %lu startad (%s)\n", (unsigned long)activeSeq, sessionTagUid);
  setPhase(CHECKED_IN);
}

void endSession(bool completed) {
  unsigned long dur = elapsedMs();
  sessionAccumMs = dur;

  if (dur < MIN_SESSION_MS) {
    Serial.println("Session för kort, kastas");
    prefs.remove("cp_seq");
    activeSeq = 0;
    setPhase(IDLE);
    return;
  }

  endedWasRecord = (dur > statLongestMs);

  WifiRecord w;
  w.seq = activeSeq;
  w.durationMs = dur;
  w.endedAtMillis = millis();
  w.completed = completed ? 1 : 0;
  strncpy(w.tagUid, sessionTagUid, sizeof(w.tagUid));
  wifiQueuePush(w);
  lastUploadTryMs = 0;   // försök direkt

  statTotalMs += dur;
  statLatestMs = dur;
  if (endedWasRecord) statLongestMs = dur;
  statCount++;
  saveStats();
  prefs.remove("cp_seq");

  Serial.printf("Session %lu slut: %lu ms, completed=%d\n",
                (unsigned long)activeSeq, dur, completed ? 1 : 0);
  endedDurationMs = dur;
  activeSeq = 0;
  setPhase(ENDED);
  playEndTone();
}

void checkpoint() {
  prefs.putUInt("cp_seq", activeSeq);
  prefs.putUInt("cp_ms", elapsedMs());
  prefs.putString("cp_tag", sessionTagUid);
  lastCheckpointMs = millis();
}

void recoverCheckpoint() {
  uint32_t cpSeq = prefs.getUInt("cp_seq", 0);
  if (cpSeq == 0) return;
  uint32_t cpMs = prefs.getUInt("cp_ms", 0);
  String tag = prefs.getString("cp_tag", "");
  Serial.printf("Återställer avbruten session %lu\n", (unsigned long)cpSeq);
  // Utan tagg går pausen inte att ladda upp (servern hittar användaren via
  // taggen), så en kontrollpunkt från en app-paus i äldre firmware slängs.
  if (cpMs >= MIN_SESSION_MS && tag.length() > 0) {
    WifiRecord w;
    w.seq = cpSeq; w.durationMs = cpMs; w.endedAtMillis = 0; w.completed = 0;
    strncpy(w.tagUid, tag.c_str(), sizeof(w.tagUid));
    w.tagUid[sizeof(w.tagUid) - 1] = 0;
    wifiQueuePush(w);
    statTotalMs += cpMs;
    statLatestMs = cpMs;
    if (cpMs > statLongestMs) statLongestMs = cpMs;
    statCount++;
    saveStats();
  }
  prefs.remove("cp_seq");
}


// ─── BLE-callbacks ──────────────────────────────────────────

class CharCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) {
    portENTER_CRITICAL(&bleValueMux);
    String raw = c->getValue().c_str();
    portEXIT_CRITICAL(&bleValueMux);
    // Otrimmad i kön: ett lösenord eller nätnamn kan börja eller sluta med
    // mellanslag. Trimmad bara för loggen.
    String msg = raw;
    msg.trim();
    // Lösenordet ska inte stå i Serial Monitor.
    if (msg.startsWith("wifi_join:")) Serial.println("← \"wifi_join:…\"");
    else Serial.printf("← \"%s\"\n", msg.c_str());
    lastActivityMs = millis();   // appen vill något: väck skärmen

    // Bara WiFi-inställningen (v8.6). Loopen gör jobbet; här läggs strängen
    // bara i kön.
    if (!raw.startsWith("wifi_") || raw.length() >= sizeof(bleCmdBuf[0])) return;
    portENTER_CRITICAL(&bleCmdMux);
    int next = (bleCmdHead + 1) % BLE_CMD_SLOTS;
    if (next != bleCmdTail) {
      strncpy(bleCmdBuf[bleCmdHead], raw.c_str(), sizeof(bleCmdBuf[0]) - 1);
      bleCmdBuf[bleCmdHead][sizeof(bleCmdBuf[0]) - 1] = 0;
      bleCmdHead = next;
    }
    portEXIT_CRITICAL(&bleCmdMux);
  }
};

class ServerCallbacks : public BLEServerCallbacks {
  // Lådan annonserar vidare medan en app är ansluten. Annars stänger en
  // kvarhängande anslutning (en app som laddats om eller dödats medan
  // telefonens Bluetooth höll länken) ute varje telefon tills lådan startas
  // om — och lådan har ingen omstartsknapp. Räknaren i biblioteket är ännu
  // inte uppdaterad när callbackarna körs: i onDisconnect räknas den som
  // just gick fortfarande med.
  void onConnect(BLEServer* s) {
    deviceConnected = true;
    newConnection = true;
    Serial.printf("App ansluten (%u)\n", (unsigned)s->getConnectedCount() + 1);
    BLEDevice::startAdvertising();
  }
  void onDisconnect(BLEServer* s) {
    uint32_t left = s->getConnectedCount() > 0 ? s->getConnectedCount() - 1 : 0;
    deviceConnected = left > 0;
    if (!deviceConnected) handshakeAt = 0;
    Serial.printf("App frånkopplad (%u kvar)\n", (unsigned)left);
    BLEDevice::startAdvertising();
  }
};

// Lådans nätverksläge till appen, för nätverksstatus-sidan:
//   net:<wifi uppe 0/1>:<nät sparat 0/1>:<pauser i kön>:<nätets namn>
// Namnet ligger sist och kan innehålla kolon, så appen ska ta allt efter det
// tredje fältet som namn. Tomt när lådan inte är ansluten.
void sendNetStatus() {
  lastNetUp     = wifiUp ? 1 : 0;
  lastNetSaved  = wifiSavedCount > 0 ? 1 : 0;
  lastNetQueued = wifiQueueCount;
  sendBLE("net:%d:%d:%d:%s", lastNetUp, lastNetSaved, lastNetQueued,
          wifiUp ? WiFi.SSID().c_str() : "");
}

void onConnectedHandshake() {
  sendBLE("hello:%s", boxIdBle.c_str());
  delay(20);
  // Lådans ID som servern känner den vid, inte BLE-id:t. Utan det hamnar
  // samma fysiska låda i databasen under två olika ID beroende på om det var
  // lådan eller appen som skrev raden, och statistik per låda blir fel.
  // Eget meddelande och inte ett extra fält i hello: appens parser lägger
  // ihop allt efter "hello:" till ett id, så ett fält till hade förstört
  // lådans identitet i appar som inte uppdaterats.
  sendBLE("boxid:%s", BOX_ID);
  delay(20);
  sendBLE("state:%s:0:0", phaseName(phase));
  delay(20);
  sendBLE("battery:%d", batteryPercent());
  lastBatteryReport = millis();
  delay(20);
  sendNetStatus();
}

// ─── WiFi från appen: loopens del ───────────────────────────
//
// Protokollet står vid "WiFi från appen (v8.6)" längre upp. Här körs
// kommandona, här skickas näten ett i taget, och här sparas nätet när
// nätverks-tasken sagt att det gick.

void bleWifiEnd(const char* why) {
  if (!bleWifiActive) return;
  bleWifiActive = false;
  bleWifiStage  = 0;
  bleWifiCode[0] = 0;
  bleWifiSsid[0] = 0;
  bleNetSent = -1;
  lastDrawnQr[0] = 0;
  lastActivityMs = millis();
  Serial.printf("WiFi från appen: avslutad (%s)\n", why);
}

void bleWifiRequestScan() {
  bleNetSent = -1;
  bleScanDone = false;
  bleScanRequested = true;
}

void bleWifiBegin() {
  unsigned long now = millis();
  // Inte mitt i en paus: då ligger telefonen i lådan, och skärmen är pausens.
  if (phase != IDLE) { sendBLE("wifi_result:busy"); return; }
  if (bleWifiLockUntil != 0) {
    if ((long)(now - bleWifiLockUntil) < 0) { sendBLE("wifi_result:locked"); return; }
    bleWifiLockUntil = 0;
  }
  // Pågår inställningen redan (appen öppnade skärmen igen) står samma kod
  // kvar, och felräkningen med den.
  if (!bleWifiActive) {
    snprintf(bleWifiCode, sizeof(bleWifiCode), "%06lu", (unsigned long)(esp_random() % 1000000UL));
    bleWifiFails = 0;
    bleWifiSsid[0] = 0;
    Serial.println("WiFi från appen: koden visas på skärmen");
  }
  bleWifiActive = true;
  bleWifiStage  = 0;
  bleWifiLastMs = now;
  lastDrawnQr[0] = 0;
  sendBLE("wifi_setup:ready");
  bleWifiRequestScan();
}

// rest = "<kod>:<lösenord>"
void bleWifiJoin(const char* rest) {
  if (!bleWifiActive) { sendBLE("wifi_result:expired"); return; }
  if (bleWifiStage == 1) return;   // provar redan
  const char* colon = strchr(rest, ':');
  bool codeOk = colon != nullptr && colon - rest == 6 && strncmp(rest, bleWifiCode, 6) == 0;
  if (!codeOk) {
    bleWifiFails++;
    Serial.printf("WiFi från appen: fel kod (%d av %d)\n", bleWifiFails, BLE_WIFI_MAX_FAILS);
    if (bleWifiFails >= BLE_WIFI_MAX_FAILS) {
      bleWifiLockUntil = millis() + BLE_WIFI_LOCK_MS;
      sendBLE("wifi_result:locked");
      bleWifiEnd("tre fel kod");
    } else {
      sendBLE("wifi_result:wrong_code");
    }
    return;
  }
  if (!bleWifiSsid[0]) { sendBLE("wifi_result:no_ssid"); return; }
  const char* pass = colon + 1;
  if (strlen(pass) > 63) { sendBLE("wifi_result:failed"); return; }

  xSemaphoreTake(netMutex, portMAX_DELAY);
  strncpy(bleJoinSsid, bleWifiSsid, sizeof(bleJoinSsid) - 1);
  bleJoinSsid[sizeof(bleJoinSsid) - 1] = 0;
  strncpy(bleJoinPass, pass, sizeof(bleJoinPass) - 1);
  bleJoinPass[sizeof(bleJoinPass) - 1] = 0;
  xSemaphoreGive(netMutex);

  bleWifiStage = 1;
  lastDrawnQr[0] = 0;
  joinFromPortal = false;
  wifiFailReason = 0;
  bleJoinDone = false;
  bleJoinRequested = true;
  sendBLE("wifi_result:connecting");
}

void handleBleWifi() {
  // Kommandona från appen, i ordning.
  for (;;) {
    char cmd[sizeof(bleCmdBuf[0])];
    bool has = false;
    portENTER_CRITICAL(&bleCmdMux);
    if (bleCmdTail != bleCmdHead) {
      memcpy(cmd, bleCmdBuf[bleCmdTail], sizeof(cmd));
      memset(bleCmdBuf[bleCmdTail], 0, sizeof(cmd));
      bleCmdTail = (bleCmdTail + 1) % BLE_CMD_SLOTS;
      has = true;
    }
    portEXIT_CRITICAL(&bleCmdMux);
    if (!has) break;

    if (bleWifiActive) bleWifiLastMs = millis();
    if (strcmp(cmd, "wifi_begin") == 0) {
      bleWifiBegin();
    } else if (strcmp(cmd, "wifi_scan") == 0) {
      if (bleWifiActive && !bleScanRequested && bleWifiStage != 1) bleWifiRequestScan();
    } else if (strncmp(cmd, "wifi_ssid:", 10) == 0) {
      if (bleWifiActive && bleWifiStage != 1) {
        strncpy(bleWifiSsid, cmd + 10, sizeof(bleWifiSsid) - 1);
        bleWifiSsid[sizeof(bleWifiSsid) - 1] = 0;
      }
    } else if (strncmp(cmd, "wifi_join:", 10) == 0) {
      bleWifiJoin(cmd + 10);
    } else if (strcmp(cmd, "wifi_cancel") == 0) {
      bleWifiEnd("appen avbröt");
    } else if (strcmp(cmd, "wifi_status") == 0) {
      // Appen missade net: i handskakningen (notiser före prenumerationen
      // tappas) och frågar igen.
      sendNetStatus();
    }
    memset(cmd, 0, sizeof(cmd));   // lösenordet ska inte ligga kvar på stacken
  }

  unsigned long now = millis();

  // Sökningen klar: skicka näten ett i taget, så att inga notiser tappas.
  if (bleScanDone) {
    bleScanDone = false;
    if (bleWifiActive) { bleNetSent = 0; bleNetSentAt = 0; }
  }
  if (bleNetSent >= 0 && now - bleNetSentAt >= 25) {
    if (!deviceConnected) {
      bleNetSent = -1;
    } else {
      ScanNet n;
      int count;
      xSemaphoreTake(netMutex, portMAX_DELAY);
      count = bleNetCount;
      if (bleNetSent < count) n = bleNets[bleNetSent];
      xSemaphoreGive(netMutex);
      if (bleNetSent < count) {
        sendBLE("wifi_net:%d:%d:%s", n.rssi, n.open, n.ssid);
        bleNetSent++;
      } else {
        sendBLE("wifi_scan_done:%d", count);
        bleNetSent = -1;
      }
      bleNetSentAt = now;
    }
  }

  // Svaret från nätverks-tasken.
  if (bleJoinDone) {
    bleJoinDone = false;
    bool ok;
    int why;
    xSemaphoreTake(netMutex, portMAX_DELAY);
    ok = bleJoinOk;
    why = wifiFailReason;
    xSemaphoreGive(netMutex);
    if (ok) {
      addWifiSaved(bleJoinSsid, bleJoinPass);   // först nu: det gick
      wifiSetupResult = 2;                      // CONNECTED på skärmen
      if (!joinFromPortal) {
        sendBLE("wifi_result:ok");
        bleWifiEnd("ansluten");
      }
    } else if (joinFromPortal) {
      wifiSetupResult = 3;                      // sidan och QR-skärmen säger varför
      lastDrawnQr[0] = 0;
    } else {
      bleWifiStage = 2;                         // koden står kvar för ett nytt försök
      lastDrawnQr[0] = 0;
      sendBLE("wifi_result:%s", why == 1 ? "wrong_password" : why == 2 ? "not_found" : "failed");
    }
    joinFromPortal = false;
    xSemaphoreTake(netMutex, portMAX_DELAY);
    memset(bleJoinPass, 0, sizeof(bleJoinPass));
    xSemaphoreGive(netMutex);
    lastActivityMs = now;
  }

  // Inställningen slutar av sig själv. Aldrig mitt i ett försök: svaret ska
  // hinna komma.
  if (bleWifiActive && bleWifiStage != 1) {
    if (!deviceConnected) {
      bleWifiEnd("appen kopplade ner");
    } else if (phase != IDLE) {
      sendBLE("wifi_result:busy");
      bleWifiEnd("en paus började");
    } else if (now - bleWifiLastMs > BLE_WIFI_IDLE_MS) {
      sendBLE("wifi_result:expired");
      bleWifiEnd("tiden gick ut");
    }
  }
}

// ─── Locket ─────────────────────────────────────────────────

void handleLid() {
  bool raw = digitalRead(LID_PIN) == LOW;
  unsigned long now = millis();

  if (raw != lastLidRaw) { lastLidChangeMs = now; lastLidRaw = raw; }
  if (now - lastLidChangeMs < DEBOUNCE_MS) return;
  if (raw == lidClosed) return;

  lidClosed = raw;
  lastActivityMs = now;
  if (lidClosed) {
    // Locket på = klar med lådan. En kvarstående QR-kod försvinner.
    if (pairHold) {
      pairHold = false;
      pairScanned = false;
      pairCode[0] = 0;
      Serial.println("QR-koden borttagen (locket stängt)");
    }

    if (phase == RESPITE) {
      if (!tagPresent) {
        // Telefonen togs ur och locket stängdes över en tom låda.
        endSession(true);
      } else {
        sessionSegmentMs = millis();
        setPhase(ACTIVE);
        rfid.PCD_AntennaOff();   // spar ström tills locket öppnas igen
      }
    } else if (phase == IDLE && tagPresent) {
      // Lådans egen paus: en känd tagg ligger i lådan och locket stängdes.
      // Bara en stängning räknas, inte ett lock som redan var stängt vid
      // start — så en omstart med telefonen i lådan startar ingen paus.
      if (tagInfo == TI_KNOWN) startSession();
      else if (tagInfo == TI_PENDING || tagInfo == TI_OFFLINE) startWhenKnown = true;
    }
  } else {
    sendBLE("lid_opened");
    startWhenKnown = false;
    if (sessionRunning()) {
      sessionAccumMs += millis() - sessionSegmentMs;
      respiteStartMs = millis();
      rfid.PCD_AntennaOn();
      tagLastSeenMs = millis();   // ge läsaren en stund att se taggen igen
      setPhase(RESPITE);
    }
  }
}

// ─── Taggen ─────────────────────────────────────────────────

void onTagArrived() {
  Serial.printf("Tagg: %s\n", tagUid);
  lastActivityMs = millis();
  pairHold = false;        // en telefon i lådan går före en kvarstående QR-kod
  pairScanned = false;
  pairedShownAt = 0;
  tagInfo = TI_PENDING;
  tagOwnerName[0] = 0;
  pairCode[0] = 0;
  requestLookup(tagUid);
}

void onTagGone() {
  Serial.println("Taggen borta");
  lastActivityMs = millis();
  startWhenKnown = false;
  // Under en NFC-paus med öppet lock = telefonen lyftes ur → klar.
  if (phase == RESPITE) endSession(true);
  // Okänd tagg: låt QR-koden stå kvar så att den går att skanna.
  if (phase == IDLE && tagInfo == TI_UNKNOWN && pairCode[0]) {
    pairHold = true;
    pairScanned = false;     // ingen har skannat förrän servern säger det
    strncpy(pairHoldUid, tagUid, sizeof(pairHoldUid));
    pairHoldUntil = millis() + PAIR_HOLD_MS;
    Serial.println("QR-koden står kvar medan någon skannar");
    tagInfo = TI_NONE;
    tagOwnerName[0] = 0;
    return;   // pairCode och pairUrl behålls
  }
  tagInfo = TI_NONE;
  tagOwnerName[0] = 0;
  pairCode[0] = 0;
}

void pollTag() {
  unsigned long now = millis();
  // Locket stängt under en paus: telefonen kan inte tas ur, så läsaren vilar
  // med antennen avslagen (se handleLid). Taggen räknas som kvar.
  if (phase == ACTIVE && lidClosed) return;
  if (now - lastReaderCheckMs > READER_CHECK_MS) {
    lastReaderCheckMs = now;
    if (!readerOk()) {
      Serial.printf("Läsaren svarar inte rätt (version 0x%02X, antenn 0x%02X), startar om den\n",
                    rfid.PCD_ReadRegister(MFRC522::VersionReg),
                    rfid.PCD_ReadRegister(MFRC522::TxControlReg));
      startReader();
      tagLastSeenMs = millis();   // omstarten tappar taggen en stund
    } else if (!tagPresent) {
      // Ingen tagg på läsaren: starta om den tyst ändå. Läsaren kan fastna i
      // ett läge där inga register ser fel ut men ingen tagg läses — en
      // omstart löser det, och utan tagg finns inget att tappa. RST-sladden
      // till GPIO 16 gör samma sak hårdare om den sitter i.
      startReaderQuiet();
    }
  }

  if (now - lastTagPollMs < TAG_POLL_MS) return;
  lastTagPollMs = now;

  char uid[21];
  // En miss provas om direkt: kopiorna svarar ofta varannan gång.
  bool seen = readTagOnce(uid) || readTagOnce(uid);

  if (seen) {
    tagLastSeenMs = now;
    if (!tagPresent || strcmp(uid, tagUid) != 0) {
      bool replaced = tagPresent;
      strncpy(tagUid, uid, sizeof(tagUid));
      tagPresent = true;
      if (replaced) Serial.println("Annan tagg");
      onTagArrived();
    }
  } else if (tagPresent && now - tagLastSeenMs > TAG_GONE_MS) {
    tagPresent = false;
    onTagGone();
  }
}

// Svaret från box-tag, och omfrågningar medan QR visas eller nätet är nere.
void handleLookup() {
  unsigned long now = millis();

  if (lookupDone) {
    lookupDone = false;
    char uid[21], status[12], name[33], code[11], url[96];
    bool ok, scanned;
    xSemaphoreTake(netMutex, portMAX_DELAY);
    strncpy(uid, lookupResultUid, sizeof(uid));
    ok = lookupOk;
    strncpy(status, lookupStatus, sizeof(status));
    strncpy(name, lookupName, sizeof(name));
    strncpy(code, lookupCode, sizeof(code));
    strncpy(url, lookupUrl, sizeof(url));
    scanned = lookupScanned;
    xSemaphoreGive(netMutex);

    // Svar för den kvarstående QR-koden: har någon registrerat taggen?
    if (!tagPresent && pairHold && strcmp(uid, pairHoldUid) == 0) {
      if (ok && strcmp(status, "known") == 0) {
        pairHold = false;
        pairScanned = false;
        pairCode[0] = 0;
        strncpy(pairedName, name, sizeof(pairedName));
        pairedShownAt = now;
        Serial.printf("Taggen registrerad: %s\n", pairedName);
      } else if (ok && strcmp(status, "unknown") == 0) {
        if (strcmp(code, pairCode) != 0) pairScanned = false;   // ny kod: börja om från QR
        strncpy(pairCode, code, sizeof(pairCode));   // en ny kod om den gamla gått ut
        strncpy(pairUrl, url, sizeof(pairUrl));
        // Skannad: visa SCANNED ✓. Inte längre (ny kod utfärdad): tillbaka till QR.
        if (scanned && !pairScanned) {
          pairScannedAt = now;
          Serial.println("QR-koden skannad, väntar på bekräftelse");
        }
        pairScanned = scanned;
      }
      // Inget svar: koden står kvar, nästa fråga om en stund.
    }

    // Svar för en tagg som inte längre ligger där → släng.
    if (tagPresent && strcmp(uid, tagUid) == 0) {
      if (!ok) {
        tagInfo = TI_OFFLINE;
      } else if (strcmp(status, "known") == 0) {
        bool wasKnown = (tagInfo == TI_KNOWN);
        tagInfo = TI_KNOWN;
        strncpy(tagOwnerName, name, sizeof(tagOwnerName));
        if (!wasKnown) {
          Serial.printf("Känd tagg: %s\n", tagOwnerName);
          // En känd telefon ligger i lådan men locket är öppet: pausen har
          // INTE börjat än. Är appen framme kan den visa CLOSE THE POD TO
          // START. Pausen startar när locket stängs, inte här.
          if (!lidClosed && phase == IDLE) sendBLE("ready_to_close");
        }
      } else if (strcmp(status, "unknown") == 0) {
        tagInfo = TI_UNKNOWN;
        strncpy(pairCode, code, sizeof(pairCode));
        strncpy(pairUrl, url, sizeof(pairUrl));
      } else {
        tagInfo = TI_OFFLINE;
      }

      // Locket stängdes medan svaret var på väg.
      if (startWhenKnown && phase == IDLE && lidClosed && tagInfo == TI_KNOWN) {
        startWhenKnown = false;
        startSession();
      }
    }
  }

  // Den kvarstående QR-koden: släpp den när tiden gått ut eller lådan börjat
  // något annat, och fråga annars servern med jämna mellanrum.
  if (pairHold && (phase != IDLE || (long)(now - pairHoldUntil) >= 0)) {
    pairHold = false;
    pairScanned = false;
    pairCode[0] = 0;
    Serial.println("QR-koden borttagen");
  }
  if (pairHold && !tagPresent && !lookupRequested && now - lastLookupMs > PAIR_POLL_MS) {
    requestLookup(pairHoldUid);
  }
  if (pairedShownAt != 0 && now - pairedShownAt > PAIRED_SHOW_MS) pairedShownAt = 0;

  // Fråga igen: QR visas (har någon registrerat taggen?) eller nätet var nere.
  if (phase == IDLE && tagPresent && !lookupRequested) {
    if ((tagInfo == TI_UNKNOWN && now - lastLookupMs > PAIR_POLL_MS) ||
        (tagInfo == TI_OFFLINE && now - lastLookupMs > LOOKUP_RETRY_MS)) {
      requestLookup(tagUid);
    }
  }
}

// NFC-pauser till servern, en i taget, äldst först.
void handleUploads() {
  unsigned long now = millis();

  if (uploadDone) {
    uploadDone = false;
    uploadBusy = false;
    int result;
    uint32_t seq;
    xSemaphoreTake(netMutex, portMAX_DELAY);
    result = uploadResult;
    seq = uploadRec.seq;
    xSemaphoreGive(netMutex);
    if (result == 1) {
      wifiQueueRemoveSeq(seq);
      lastUploadTryMs = 0;   // nästa i kön direkt
    }
  }

  // Ett uppslag går före — det är någon som står vid lådan och väntar.
  // Likaså WiFi från appen: en uppladdning hade börjat leta efter de gamla
  // näten mitt i inställningen.
  if (uploadBusy || wifiQueueCount == 0 || lookupRequested || bleWifiActive) return;
  if (lastUploadTryMs != 0 && now - lastUploadTryMs < UPLOAD_RETRY_MS) return;

  lastUploadTryMs = now;
  uploadBusy = true;
  xSemaphoreTake(netMutex, portMAX_DELAY);
  uploadRec = wifiQueue[0];
  uploadAgoMs = wifiQueue[0].endedAtMillis > 0 ? (now - wifiQueue[0].endedAtMillis) : 0;
  xSemaphoreGive(netMutex);
  uploadDone = false;
  uploadRequested = true;
}

// ─── Setup / Loop ───────────────────────────────────────────

// ─── Viloläge ───────────────────────────────────────────────
//
// Två nivåer, för att lådan går på batteri:
//
// 1. DJUPSÖMN när locket varit stängt i 30 s utan att en paus pågår. Allt
//    stängs av utom en liten krets som vakar över locksensorn (GPIO 1). När
//    locket öppnas vaknar lådan och startar om från början: startskärmen
//    syns inom någon sekund, WiFi och Bluetooth är uppe några sekunder
//    senare. En paus kan inte startas medan den sover, men den kan inte
//    heller börja förrän locket öppnats och en telefon lagts i.
//
// 2. SKÄRMVILA när locket stått öppet i 5 minuter utan att något hänt.
//    Bara skärmen och bakgrundsljuset släcks; läsaren, WiFi och Bluetooth
//    är kvar, så en telefon i lådan, locket eller appen väcker skärmen
//    direkt. Djupsömn går inte här: med locket öppet finns ingen händelse
//    att vakna på, och lådan måste kunna se en tagg.
//
// Under en pågående paus sover lådan aldrig: klockan går i chipet.
//
// GPIO 15 (skärm och batterikrets) hålls PÅ under djupsömnen. Enligt
// LilyGO-forumet styr den också batterikretsen, och stängdes den av kunde
// kortet tappa strömmen helt på batteri — då vaknar det aldrig. Skärmen
// stängs i stället av med sina egna kommandon. Det kostar lite ström, men
// lådan kan inte råka stänga av sig själv.

#define LCD_BL_PIN 38

const unsigned long SLEEP_LID_CLOSED_MS   = 30000;   // locket stängt, inget händer → djupsömn
const unsigned long SCREEN_IDLE_MS        = 300000;  // locket öppet, inget händer → skärmvila
const unsigned long SLEEP_UPLOAD_GRACE_MS = 60000;   // pauser i kön: försök skicka så här länge först
const unsigned long SLEEP_OFFLINE_START_MS = 120000; // locket stängdes medan servern inte svarat

bool          screenOff      = false;
unsigned long screenOffSince = 0;

// ── Bakgrundsljusets styrka ──
//
// T-Display S3 har en LED-drivare (AW9364) med 16 steg. Steget ställs med
// korta pulser på GPIO 38 och ligger sedan kvar i drivaren så länge pinnen
// står hög — också när processorn sover djupt. Därför kan paustecknet lysa
// nedtonat genom hela pausdvalan: skärmen minns bilden själv, drivaren
// minns ljuset, och processorn behöver inte vara vaken för någotdera.
// (PWM med analogWrite fungerar inte i djupsömn, pulserna gör det.)
const uint8_t BL_STEPS          = 16;
const uint8_t PAUSE_SCREEN_LEVEL = 2;   // steg av 16 under pausdvalan
uint8_t blLevel = BL_STEPS;              // tft.init() tänder ljuset fullt

void setBacklightLevel(uint8_t level) {
  if (level > BL_STEPS) level = BL_STEPS;
  if (level == 0) {
    digitalWrite(LCD_BL_PIN, LOW);
    delay(3);                            // drivaren nollställs efter >2,5 ms låg
    blLevel = 0;
    return;
  }
  if (blLevel == 0) {
    digitalWrite(LCD_BL_PIN, HIGH);
    delayMicroseconds(30);
    blLevel = BL_STEPS;
  }
  int from = BL_STEPS - blLevel;
  int to   = BL_STEPS - level;
  int num  = (BL_STEPS + to - from) % BL_STEPS;
  for (int i = 0; i < num; i++) {
    digitalWrite(LCD_BL_PIN, LOW);
    digitalWrite(LCD_BL_PIN, HIGH);
  }
  blLevel = level;
}

// ── Mjuk tändning och släckning ──
//
// Drivarens 16 steg är jämna i ström, men ögat ser ljus ungefär som roten ur
// strömmen: stegen 1→2→3 i mörkret ser ut som stora hopp, 14→15→16 knappt
// alls. Toningen går därför jämnt i roten ur nivån — långsamt nere i mörkret,
// snabbare när det redan är ljust — så att den ser jämn ut.
const unsigned long BL_FADE_IN_MS  = 600;   // upp när lådan vaknar
const unsigned long BL_FADE_OUT_MS = 800;   // ner innan den somnar

bool          blFading    = false;
uint8_t       blFadeFrom  = 0;
uint8_t       blFadeTo    = 0;
unsigned long blFadeStart = 0;
unsigned long blFadeDur   = 1;

// Startar en toning från nuvarande nivå. Sköts sedan av updateBacklightFade()
// i loopen, så att skärmen fortsätter röra sig under tiden.
void startBacklightFade(uint8_t to, unsigned long ms) {
  if (to > BL_STEPS) to = BL_STEPS;
  blFadeFrom  = blLevel;
  blFadeTo    = to;
  blFadeStart = millis();
  blFadeDur   = ms > 0 ? ms : 1;
  blFading    = true;
}

void updateBacklightFade() {
  if (!blFading) return;
  float t = (millis() - blFadeStart) / (float)blFadeDur;
  if (t >= 1.0) t = 1.0;
  float a = sqrtf(blFadeFrom), b = sqrtf(blFadeTo);
  float r = a + (b - a) * t;
  uint8_t level = (t >= 1.0) ? blFadeTo : (uint8_t)(r * r + 0.5);
  if (level != blLevel) setBacklightLevel(level);
  if (t >= 1.0) blFading = false;
}

// Samma toning, men väntar tills den är klar. Används precis innan lådan
// somnar. Skärmen ritas om under tiden, så att märket fortsätter andas.
void fadeBacklightAndWait(uint8_t to, unsigned long ms) {
  startBacklightFade(to, ms);
  while (blFading) {
    unsigned long now = millis();
    if (spriteOK && !screenOff && now - lastFrame >= FRAME_INTERVAL_MS) {
      renderFrame();
      lastFrame = now;
    }
    updateBacklightFade();
    delay(5);
  }
}

// Sätts av hibernatePause(): djupsömnen ska lämna skärmen tänd.
bool sleepKeepScreen = false;

// ── Pausdvala ──
//
// En NFC-paus med stängt lock behöver ingenting förrän locket öppnas: ingen
// tittar på skärmen, telefonen kan inte tas ur, och pausen laddas upp först
// när den är slut. Därför sover lådan i djupsömn också under pausen. Tiden
// räknas med chippets RTC-klocka, som går genom djupsömnen; pausens läge
// sparas i RTC-minnet (överlever djupsömn, inte strömavbrott — för det finns
// NVS-checkpointen, som skrivs innan lådan somnar).
//
// När locket öppnas vaknar lådan, räknar ihop tiden och går direkt till
// ON HOLD, som om den varit vaken hela tiden. Lyfts telefonen ur slutar
// pausen som vanligt. RTC-klockan kan dra sig någon procent, så en
// flertimmarspaus kan skilja någon minut.
//
// Appens pauser sover inte: appen behöver Bluetooth hela vägen.
//
// Skärmen står kvar under dvalan med paustecknet på nedtonat ljus
// (PAUSE_SCREEN_LEVEL), så att man ser att pausen pågår. Det drar några mA
// mot under 1 mA med skärmen av — se setBacklightLevel().
const unsigned long PAUSE_SLEEP_AFTER_MS = 20000;   // pausmärket syns en stund först
const uint32_t SLEEP_PAUSE_MAGIC = 0x50415553;     // "PAUS"

struct SleepPause {
  uint32_t magic;
  uint32_t seq;
  uint32_t accumMs;
  int64_t  sleptAtUs;
  char     tagUid[21];
};
RTC_DATA_ATTR SleepPause sleepPause = {0, 0, 0, 0, ""};

bool          restoredFromPauseSleep = false;
unsigned long restoredAtMs           = 0;

int64_t rtcNowUs() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return (int64_t)tv.tv_sec * 1000000LL + tv.tv_usec;
}

void screenSleep() {
  fadeBacklightAndWait(0, BL_FADE_OUT_MS);   // tona ut först, sedan av
  tft.writecommand(TFT_DISPOFF);
  tft.writecommand(TFT_SLPIN);
  screenOff = true;
  screenOffSince = millis();
  Serial.println("Skärmvila");
}

void screenWake() {
  tft.writecommand(TFT_SLPOUT);
  delay(120);                       // ST7789 behöver 120 ms efter SLPOUT
  screenOff = false;
  lastDrawnQr[0] = 0;               // rita om allt, också en QR-kod
  maybeShowWifiNotice();
  // Rätt bild in i skärmen medan ljuset är släckt, sedan tonas den upp.
  // Annars syns bilden från innan skärmvilan en stund.
  if (spriteOK) { renderFrame(); lastFrame = millis(); }
  tft.writecommand(TFT_DISPON);
  startBacklightFade(BL_STEPS, BL_FADE_IN_MS);
  Serial.println("Skärmen vaken");
}

void goToDeepSleep() {
  Serial.printf("Djupsömn. Vaknar när locket öppnas. Batteri %d%% (%.2f V), vaken %lu s\n",
                batteryPercent(), batteryMv() / 1000.0, millis() / 1000);
  diagAdd(sleepKeepScreen ? 2 : 1, 0, 0);

  // Läsaren: mjuk power-down, och RST låg om sladden sitter på GPIO 16
  // (hård power-down, nästan ingen ström). Sitter RST på 3.3V gör det inget.
  rfid.PCD_SoftPowerDown();
  digitalWrite(RC522_RST_PIN, LOW);

  if (sleepKeepScreen) {
    // Pausdvala: skärmen står kvar med paustecknet och nedtonat ljus. Dess
    // styrpinnar hålls i viloläge så att inget brus når den under sömnen
    // (RST låg hade tömt den, CS låg hade kunnat skriva skräp i bilden).
    const int lcdPins[] = {TFT_CS, TFT_RST, TFT_WR, TFT_RD, TFT_DC};
    for (int p : lcdPins) {
      digitalWrite(p, HIGH);
      gpio_hold_en((gpio_num_t)p);
    }
  } else {
    // Tona ut, sedan skärmen av med egna kommandon.
    fadeBacklightAndWait(0, BL_FADE_OUT_MS);
    tft.writecommand(TFT_DISPOFF);
    tft.writecommand(TFT_SLPIN);
  }

  // Håll pinnarnas lägen genom sömnen (annars flyter de och läcker ström).
  gpio_hold_en((gpio_num_t)LCD_BL_PIN);
  gpio_hold_en((gpio_num_t)POWER_PIN);
  gpio_hold_en((gpio_num_t)RC522_RST_PIN);
  // Läsarens chip select hög: avmarkerad, så att brus på SPI-ledningarna
  // inte kan tas för kommandon medan lådan sover.
  digitalWrite(RC522_SS_PIN, HIGH);
  gpio_hold_en((gpio_num_t)RC522_SS_PIN);
  gpio_deep_sleep_hold_en();

  // Vakna när locket öppnas: reed-switchen släpper, GPIO 1 går HIGH.
  rtc_gpio_pullup_en((gpio_num_t)LID_PIN);
  rtc_gpio_pulldown_dis((gpio_num_t)LID_PIN);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)LID_PIN, 1);

  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  Serial.flush();
  delay(50);
  esp_deep_sleep_start();
}

// Släpper det goToDeepSleep() höll fast. Körs först i setup().
void releaseSleepHolds() {
  gpio_deep_sleep_hold_dis();
  gpio_hold_dis((gpio_num_t)LCD_BL_PIN);
  gpio_hold_dis((gpio_num_t)POWER_PIN);
  gpio_hold_dis((gpio_num_t)RC522_RST_PIN);
  gpio_hold_dis((gpio_num_t)RC522_SS_PIN);
  const int lcdPins[] = {TFT_CS, TFT_RST, TFT_WR, TFT_RD, TFT_DC};
  for (int p : lcdPins) gpio_hold_dis((gpio_num_t)p);
  if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0) {
    rtc_gpio_deinit((gpio_num_t)LID_PIN);   // tillbaka till vanlig GPIO
    Serial.println("Vaknade: locket öppnades");
  }
}

void hibernatePause() {
  checkpoint();                       // om batteriet skulle dö under sömnen
  sleepPause.seq       = activeSeq;
  sleepPause.accumMs   = elapsedMs();
  sleepPause.sleptAtUs = rtcNowUs();
  strncpy(sleepPause.tagUid, sessionTagUid, sizeof(sleepPause.tagUid));
  sleepPause.magic     = SLEEP_PAUSE_MAGIC;
  // Paustecknet står kvar, nedtonat, genom hela sömnen.
  renderActive();
  fadeBacklightAndWait(PAUSE_SCREEN_LEVEL, BL_FADE_OUT_MS);
  sleepKeepScreen = true;
  Serial.printf("Pausdvala: session %lu, %lu ms hittills\n",
                (unsigned long)activeSeq, (unsigned long)sleepPause.accumMs);
  goToDeepSleep();
}

// Körs sist i setup() när lådan vaknade ur pausdvalan: tillbaka till pausen,
// med locket öppet alltså ON HOLD.
void restorePauseFromSleep() {
  int64_t sleptMs = (rtcNowUs() - sleepPause.sleptAtUs) / 1000;
  if (sleptMs < 0) sleptMs = 0;
  activeSeq    = sleepPause.seq;
  strncpy(sessionTagUid, sleepPause.tagUid, sizeof(sessionTagUid));
  sessionAccumMs = sleepPause.accumMs + (uint32_t)sleptMs;
  sleepPause.magic = 0;
  restoredFromPauseSleep = true;
  restoredAtMs = millis();
  if (lidClosed) {                    // väckt på annat sätt med locket stängt
    sessionSegmentMs = millis();
    setPhase(ACTIVE);
  } else {
    respiteStartMs = millis();
    setPhase(RESPITE);
  }
  Serial.printf("Vaknade ur pausdvalan: session %lu, sov %lld s, %lu ms totalt\n",
                (unsigned long)activeSeq, sleptMs / 1000, (unsigned long)sessionAccumMs);
}

// ── Sömnloggen ──
//
// Varje start och varje insomning skrivs till NVS (överlever både djupsömn
// och strömavbrott), de senaste DIAG_N. Loggen skrivs ut vid varje start och
// när man skriver "logg" i Serial Monitor. Den visar om lådan verkligen sov,
// hur länge den var vaken mellan gångerna, vad som väckte den, och hur
// batteriet sjönk — det enda sättet att se i efterhand vad som hände under
// en natt ingen tittade.
const int DIAG_N = 40;
DiagEntry diagLog[DIAG_N];
int       diagHead  = 0;      // nästa plats att skriva
int       diagCount = 0;
uint32_t  bootNo    = 0;
const char* sleepWhyNot = "";

uint16_t batteryMv() {
  return (uint16_t)(analogReadMilliVolts(BATTERY_ADC_PIN) * 2);
}

void diagLoad() {
  bootNo    = prefs.getUInt("dg_boot", 0);
  diagHead  = prefs.getInt("dg_head", 0);
  diagCount = prefs.getInt("dg_count", 0);
  if (diagHead < 0 || diagHead >= DIAG_N || diagCount < 0 || diagCount > DIAG_N) {
    diagHead = 0; diagCount = 0;
  }
  if (diagCount > 0 && prefs.getBytes("dg_data", diagLog, sizeof(diagLog)) != sizeof(diagLog)) {
    diagHead = 0; diagCount = 0;
  }
}

void diagAdd(uint8_t kind, uint8_t reason, uint8_t wake) {
  DiagEntry& e = diagLog[diagHead];
  e.boot    = bootNo;
  e.rtcS    = (uint32_t)(rtcNowUs() / 1000000LL);
  e.awakeMs = millis();
  e.mv      = batteryMv();
  e.kind    = kind;
  e.reason  = reason;
  e.wake    = wake;
  e.lid     = (digitalRead(LID_PIN) == LOW) ? 1 : 0;
  diagHead = (diagHead + 1) % DIAG_N;
  if (diagCount < DIAG_N) diagCount++;
  prefs.putBytes("dg_data", diagLog, sizeof(diagLog));
  prefs.putInt("dg_head", diagHead);
  prefs.putInt("dg_count", diagCount);
}

const char* resetReasonName(uint8_t r) {
  switch (r) {
    case ESP_RST_POWERON:   return "strömmen på";
    case ESP_RST_EXT:       return "extern reset";
    case ESP_RST_SW:        return "omstart i koden";
    case ESP_RST_PANIC:     return "KRASCH";
    case ESP_RST_INT_WDT:   return "HÄNGDE (int-wdt)";
    case ESP_RST_TASK_WDT:  return "HÄNGDE (task-wdt)";
    case ESP_RST_WDT:       return "HÄNGDE (wdt)";
    case ESP_RST_DEEPSLEEP: return "ur djupsömn";
    case ESP_RST_BROWNOUT:  return "BATTERIET FÖR SVAGT";
    case ESP_RST_USB:       return "USB-reset (uppladdning)";
    default:                return "okänd";
  }
}

const char* wakeName(uint8_t w) {
  switch (w) {
    case ESP_SLEEP_WAKEUP_EXT0:      return "locket öppnades";
    case ESP_SLEEP_WAKEUP_TIMER:     return "timer";
    case ESP_SLEEP_WAKEUP_UNDEFINED: return "-";
    default:                         return "annat";
  }
}

void printDuration(uint32_t s) {
  if (s >= 3600) Serial.printf("%lu h %02lu min", (unsigned long)(s / 3600), (unsigned long)(s % 3600 / 60));
  else if (s >= 60) Serial.printf("%lu min %02lu s", (unsigned long)(s / 60), (unsigned long)(s % 60));
  else Serial.printf("%lu s", (unsigned long)s);
}

void diagPrint() {
  uint32_t nowS = (uint32_t)(rtcNowUs() / 1000000LL);
  Serial.println();
  Serial.println("════════ Sömnloggen (äldst först) ════════");
  Serial.println("Tid = hur länge sedan, räknat på RTC-klockan. Klockan nollas när strömmen");
  Serial.println("bryts helt, så rader före ett strömavbrott har ingen tid.");
  int start = (diagHead - diagCount + DIAG_N) % DIAG_N;
  for (int i = 0; i < diagCount; i++) {
    const DiagEntry& e = diagLog[(start + i) % DIAG_N];
    Serial.printf("#%-4lu ", (unsigned long)e.boot);
    if (e.rtcS <= nowS) { printDuration(nowS - e.rtcS); Serial.print(" sedan"); }
    else Serial.print("(före strömavbrott)");
    Serial.printf("  %.2f V  lock %s  ", e.mv / 1000.0, e.lid ? "stängt" : "öppet");
    if (e.kind == 0) {
      Serial.printf("START: %s", resetReasonName(e.reason));
      if (e.reason == ESP_RST_DEEPSLEEP) Serial.printf(" (%s)", wakeName(e.wake));
    } else {
      Serial.print(e.kind == 2 ? "PAUSDVALA efter " : "SOMNADE efter ");
      printDuration(e.awakeMs / 1000);
      Serial.print(" vaken");
    }
    Serial.println();
  }
  Serial.println("Skriv \"logg\" för att visa igen, \"rensa\" för att tömma,\n\"glom\" för att glömma sparade nät.");
  Serial.println("══════════════════════════════════════════");
  Serial.println();
}

void handleSerialCommand() {
  static char buf[16];
  static int  len = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r' || c == '\n') {
      buf[len] = 0;
      if (strcmp(buf, "logg") == 0) diagPrint();
      else if (strcmp(buf, "rensa") == 0) {
        diagHead = 0; diagCount = 0;
        prefs.putInt("dg_head", 0);
        prefs.putInt("dg_count", 0);
        Serial.println("Sömnloggen tömd");
      }
      // Glömmer de fem sparade näten, så att lådan står på NO WIFI igen och
      // inställningssidan går att prova om. Finns ett nät i secrets.h läggs
      // det ändå alltid till som kandidat — då hjälper inte det här.
      //
      // Tömmer BARA namnrymden "wifi". Allt annat (next_seq, box_id,
      // checkpointen, sömnloggen) bor i "pausepod" och rörs inte, och det är
      // hela skälet att kommandot finns: raderar man i stället hela
      // flashminnet (Erase All Flash Before Sketch Upload) börjar next_seq om
      // på 1, och servern dedupar på (box_id, seq) — varje ny paus krockar
      // med en redan sparad och kastas tyst, utan att något felar.
      else if (strcmp(buf, "glom") == 0) {
        wifiPrefs.begin("wifi", false);
        wifiPrefs.clear();
        wifiPrefs.end();
        Serial.println("Sparade nät glömda — startar om");
        delay(200);
        ESP.restart();
      }
      len = 0;
    } else if (len < (int)sizeof(buf) - 1) {
      buf[len++] = c;
    }
  }
}

// Får lådan sova nu? Bara när den står på startskärmen och inget väntar.
// Svarar med skälet om den inte får det (syns i statusraden), annars nullptr.
const char* sleepBlocker(unsigned long now) {
  if (phase != IDLE) return "inte på startskärmen";
  if (lookupRequested) return "frågar servern om en tagg";
  if (uploadBusy) return "skickar en paus";
  // En mobil på inställningsnätet håller bara lådan vaken medan locket är
  // öppet. Mobiler ansluter av sig själva till ett öppet nät de varit på
  // förut, och då stod lådan med WiFi-nätet uppe hela natten med stängt lock
  // och tömde batteriet. Med locket stängt ställer ingen in WiFi.
  if (phoneOnPortal() && !lidClosed) return "en mobil är på WiFi-inställningsnätet";
  if (pairedShownAt != 0) return "visar HI, NAMN";
  if (bleWifiActive) return "appen ställer in WiFi";
  return nullptr;
}

void handleSleep() {
  unsigned long now = millis();
  unsigned long idleFor = now - lastActivityMs;

  // Efter pausdvalan: läsaren hann inte se taggen före lyftet → telefonen
  // togs ur direkt när locket öppnades. Samma sak som att lyfta den ur.
  if (restoredFromPauseSleep) {
    if (tagPresent || phase != RESPITE) restoredFromPauseSleep = false;
    else if (now - restoredAtMs > 3000) {
      restoredFromPauseSleep = false;
      Serial.println("Ingen tagg efter uppvaknandet: telefonen lyftes ur");
      endSession(true);
      return;
    }
  }

  // Pausdvala: NFC-paus, stängt lock, pausmärket har synts en stund.
  if (phase == ACTIVE && lidClosed &&
      now - phaseStartMs > PAUSE_SLEEP_AFTER_MS && !uploadBusy && !lookupRequested) {
    hibernatePause();
  }

  // Skärmen väcks av all aktivitet efter att den släcktes.
  if (screenOff && (long)(lastActivityMs - screenOffSince) > 0) screenWake();

  const char* blocker = sleepBlocker(now);
  if (blocker) { sleepWhyNot = blocker; return; }

  if (lidClosed) {
    if (idleFor < SLEEP_LID_CLOSED_MS) { sleepWhyNot = "väntar 30 s efter senaste händelsen"; return; }
    // Pauser som väntar på uppladdning: ge nätet en stund först. De ligger
    // kvar i minnet och skickas efter nästa uppvaknande annars.
    if (wifiQueueCount > 0 && idleFor < SLEEP_UPLOAD_GRACE_MS) { sleepWhyNot = "försöker skicka pauser"; return; }
    // Locket stängdes medan servern inte hunnit svara om taggen: vänta.
    if (startWhenKnown && idleFor < SLEEP_OFFLINE_START_MS) { sleepWhyNot = "väntar på servern"; return; }
    goToDeepSleep();
  } else {
    sleepWhyNot = "locket öppet";
    if (!screenOff && !tagPresent && !pairHold && idleFor > SCREEN_IDLE_MS) screenSleep();
  }
}

void setup() {
  Serial.begin(115200);
  releaseSleepHolds();
  pinMode(POWER_PIN, OUTPUT);
  digitalWrite(POWER_PIN, HIGH);
  pinMode(LID_PIN, INPUT_PULLUP);

  // Bakgrundsljuset AV innan skärmen startas. tft.init() slår på skärmen
  // innan något ritats och tänder ljuset sist — det var blinket: skärmminnets
  // slumpbild syntes en stund. Ur pausdvalan var pinnen dessutom hög hela
  // sömnen. Låg i >2,5 ms nollställer också drivaren.
  pinMode(LCD_BL_PIN, OUTPUT);
  digitalWrite(LCD_BL_PIN, LOW);
  tft.init();                       // tänder ljuset fullt på slutet…
  blLevel = 1;
  setBacklightLevel(0);             // …så det släcks direkt igen
  tft.setRotation(1);
  initColors();
  tft.fillScreen(BG);

  // 320x170 i 16 bitar = 108 kB. I PSRAM om den finns — internminnet behövs
  // till Bluetooth, WiFi och TLS samtidigt.
  //
  // Utan PSRAM (Verktyg → PSRAM avstängt) tog bufferten 108 kB av
  // internminnet, och efter Bluetooth och WiFi var bara ~19 kB kvar: varje
  // HTTPS-anrop föll med -1 och skärmen stod på NO CONNECTION. Då ritas
  // skärmen i 8 bitar i stället (54 kB). Färgerna blir lite grövre, men
  // lådan kommer ut på nätet.
  bool hasPsram = psramFound();
  Serial.printf("PSRAM: %s (%u byte)\n", hasPsram ? "ja" : "NEJ", ESP.getPsramSize());
  if (!hasPsram) {
    Serial.println("Ingen PSRAM: skärmen ritas i 8 bitar. Slå på Verktyg -> PSRAM -> OPI PSRAM.");
  }
  sprite.setColorDepth(hasPsram ? 16 : 8);
  deepColor = hasPsram;
  sprite.setAttribute(PSRAM_ENABLE, hasPsram);
  spriteOK = (sprite.createSprite(SCREEN_W, SCREEN_H) != nullptr);
  if (!spriteOK) {
    Serial.println("KRITISKT: sprite kunde inte allokeras");
    tft.setTextColor(TFT_RED, BG);
    tft.setTextDatum(MC_DATUM);
    tft.drawString("SPRITE ALLOC FAILED", CENTER_X, CENTER_Y, 2);
  }
  Serial.printf("Heap efter sprite: %u byte fri\n", ESP.getFreeHeap());

  loadPersisted();
  diagLoad();
  bootNo++;
  prefs.putUInt("dg_boot", bootNo);
  {
    uint8_t rr = (uint8_t)esp_reset_reason();
    uint8_t wc = (uint8_t)esp_sleep_get_wakeup_cause();
    Serial.printf("Start #%lu: %s, %s, batteri %.2f V\n", (unsigned long)bootNo,
                  resetReasonName(rr), wakeName(wc), batteryMv() / 1000.0);
    diagAdd(0, rr, wc);
  }
  diagPrint();
  // Vaknade lådan ur pausdvalan fortsätter pausen, och checkpointen är
  // bara en reserv (endSession tar bort den). Annars: vanlig återställning.
  bool resumePause = false;
  if (sleepPause.magic == SLEEP_PAUSE_MAGIC) {
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0) resumePause = true;
    else sleepPause.magic = 0;
  }
  if (!resumePause) recoverCheckpoint();
  loadWifiSaved();
  // Inställningsnätet heter efter lådans chip, t.ex. PausePod-A7AC.
  snprintf(apName, sizeof(apName), "PausePod-%s",
           boxIdBle.length() >= 4 ? boxIdBle.substring(boxIdBle.length() - 4).c_str() : "0000");

  SPI.begin(RC522_SCK_PIN, RC522_MISO_PIN, RC522_MOSI_PIN, RC522_SS_PIN);
  startReader();

  netMutex = xSemaphoreCreateMutex();
  // Varför en anslutning föll (fel lösenord, nätet syns inte). Läses av
  // classifyJoinFailure() efter ett försök.
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
    staDisconnectReason = info.wifi_sta_disconnected.reason;
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  // 10 kB räcker för TLS (NFC-koden körde samma anrop i loopTasks 8 kB), och
  // stacken tas ur internminnet — samma minne som HTTPS-anropet behöver.
  xTaskCreatePinnedToCore(netTask, "net", 10240, nullptr, 1, nullptr, 0);

  BLEDevice::init("PausePod");
  // Utan egen MTU stannar förhandlingen på 23 byte (20 nyttolast), och ett
  // wifi_net med ett långt nätnamn eller ett wifi_join med lösenord kapas.
  BLEDevice::setMTU(185);
  BLEServer* pServer = BLEDevice::createServer();
  pServer->setCallbacks(new ServerCallbacks());
  BLEService* pService = pServer->createService(SERVICE_UUID);
  pCharacteristic = pService->createCharacteristic(
    CHARACTERISTIC_UUID,
    BLECharacteristic::PROPERTY_NOTIFY | BLECharacteristic::PROPERTY_WRITE
  );
  pCharacteristic->setCallbacks(new CharCallbacks());
  pCharacteristic->addDescriptor(new BLE2902());
  pService->start();
  BLEAdvertising* adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(SERVICE_UUID);
  adv->start();

  lidClosed  = digitalRead(LID_PIN) == LOW;
  lastLidRaw = lidClosed;
  setPhase(IDLE);
  if (resumePause) restorePauseFromSleep();
  else maybeShowWifiNotice();

  // Första bilden ritas medan ljuset är släckt, sedan tonas den upp.
  if (spriteOK) renderFrame();
  lastFrame = millis();
  startBacklightFade(BL_STEPS, BL_FADE_IN_MS);

  Serial.printf("Pause Pod v8.6 redo. låda=%s ble_id=%s seq=%lu wifi-kö=%d heap=%u största block=%u\n",
                BOX_ID, boxIdBle.c_str(), (unsigned long)nextSeq, wifiQueueCount,
                ESP.getFreeHeap(), ESP.getMaxAllocHeap());
}

void loop() {
  handleSerialCommand();
  handlePortal();
  pollTag();
  handleLid();
  handleLookup();
  handleUploads();
  handleBleWifi();

  unsigned long now = millis();

  if (phase == CHECKED_IN && now - phaseStartMs > CER_END) {
    setPhase(ACTIVE);
    if (lidClosed) rfid.PCD_AntennaOff();
  }

  if (phase == ENDED && now - phaseStartMs > ENDED_SHOW_MS) {
    setPhase(IDLE);
  }

  // NFC-paus med öppet lock: ingen tagg sedan TAG_GONE_MS = telefonen lyft.
  // Fångar också fallet där ett läsglapp under stängt lock redan hade
  // markerat taggen som borta, så att onTagGone() aldrig kommer igen.
  if (phase == RESPITE && !tagPresent &&
      now - max(respiteStartMs, tagLastSeenMs) > TAG_GONE_MS) {
    endSession(true);
  }

  if (phase == RESPITE && now - respiteStartMs >= RESPITE_MS) {
    endSession(false);
  }

  if (sessionRunning() && now - lastCheckpointMs >= CHECKPOINT_MS) {
    checkpoint();
  }

  if (newConnection) {
    newConnection = false;
    handshakeAt = now + HANDSHAKE_DELAY_MS;
  }
  lastDeviceConnected = deviceConnected;

  if (handshakeAt != 0 && now >= handshakeAt) {
    handshakeAt = 0;
    onConnectedHandshake();
  }

  if (deviceConnected && now - lastBatteryReport > BATTERY_REPORT_MS) {
    sendBLE("battery:%d", batteryPercent());
    lastBatteryReport = now;
  }

  // Nätverksläget skickas bara när det ändras, inte med jämna mellanrum.
  if (deviceConnected &&
      ((wifiUp ? 1 : 0) != lastNetUp ||
       (wifiSavedCount > 0 ? 1 : 0) != lastNetSaved ||
       wifiQueueCount != lastNetQueued)) {
    sendNetStatus();
  }

  static unsigned long lastHeapLog = 0;
  if (now - lastHeapLog > HEAP_LOG_MS) {
    // Över 4,35 V kan ingen LiPo ligga: då läser kortet USB-laddarens egen
    // spänning, alltså är batteriet inte inkopplat (lös skarv eller ett
    // batteri som skyddskretsen kopplat bort).
    uint16_t mv = batteryMv();
    char batt[28];
    if (mv > 4350) snprintf(batt, sizeof(batt), "INGEN BATTERIKONTAKT?");
    else snprintf(batt, sizeof(batt), "%d%%", batteryPercent());
    Serial.printf("batteri=%s (%.2f V) heap=%u största block=%u fas=%s wifi=%s wifi-kö=%d sover inte: %s\n",
                  batt, mv / 1000.0,
                  ESP.getFreeHeap(), ESP.getMaxAllocHeap(), phaseName(phase),
                  wifiUp ? "uppe" : "nere", wifiQueueCount, sleepWhyNot);
    lastHeapLog = now;
  }

  handleSleep();
  updateShownBattery();

  if (spriteOK && !screenOff && now - lastFrame >= FRAME_INTERVAL_MS) {
    renderFrame();
    lastFrame = now;
  }
  updateBacklightFade();

  delay(1);
}

// Ritar skärmen för fasen lådan är i.
void renderFrame() {
    switch (phase) {
      case IDLE:         renderIdle();        break;
      case CHECKED_IN:   renderCheckedIn();   break;
      case ACTIVE:
        // Stillbild: rita en gång per fas, inte 30 gånger i sekunden.
        if (strcmp(lastDrawnQr, "active") != 0) {
          renderActive();
          strcpy(lastDrawnQr, "active");
        }
        break;
      case RESPITE:      renderRespite();     break;
      case ENDED:        renderEnded();       break;
      default:           renderActive();      break;   // STATS/CHECKING_IN/… nås inte längre
    }
}
