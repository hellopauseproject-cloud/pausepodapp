// Tunt lager mellan BLE-strängar och typade meddelanden. All kunskap om
// exakt textformat bor här — om firmware landar på ett annat format är det
// den här filen som ändras, inget annat.
//
// Sedan firmware v8.5 startar appen aldrig en lådpaus. Lådan äger sina
// pauser hela vägen: taggen, locket, och uppladdningen över WiFi. Bluetooth
// bär därför bara lådans *tillstånd* — vilken låda det är, om den har nät,
// hur mycket batteri den har — och inga händelser i en ritual appen deltar
// i. Det är skälet att `set_mode`, `phone_down`, `phone_up` och
// `session_ack` inte längre kodas här, och att `checkin_complete`,
// `session_started`, `session_ended` och lockhändelserna inte längre
// parsas: lådan skickar dem inte, och en app som väntade på dem skulle
// fastna på en pausskärm för en paus den inte äger.
//
// Undantaget sedan v8.6 är WiFi-inställningen: det enda appen skriver till
// lådan är nätet den ska använda (`wifi_*`, längst ner).

/** Lådans fas i `state`. v8.5 säger alltid `idle` (med flit — se .ino),
 *  men meddelandet finns kvar och fasen kan komma tillbaka. Egen typ och
 *  inte sessionMachines `SessionPhase`: appens faser är det lådlösa
 *  flödets, och de två ska kunna ändras oberoende av varandra. */
export type BoxPhase = 'idle' | 'active' | 'respite';

/** Lådans svar på ett WiFi-försök från appen (firmware v8.6+). */
export type WifiResult =
  | 'connecting' | 'ok' | 'failed' | 'wrong_password' | 'not_found'
  | 'wrong_code' | 'locked' | 'expired' | 'busy' | 'no_ssid';

const WIFI_RESULTS: WifiResult[] = [
  'connecting', 'ok', 'failed', 'wrong_password', 'not_found',
  'wrong_code', 'locked', 'expired', 'busy', 'no_ssid',
];

export type BoxMessage =
  | { type: 'hello'; boxId: string }
  | { type: 'boxid'; serverBoxId: string }
  | { type: 'ready_to_close' }
  | { type: 'net'; wifiUp: boolean; networkSaved: boolean; queued: number; ssid: string }
  | { type: 'state'; phase: BoxPhase; elapsedMs: number; seq: string }
  | { type: 'battery'; percent: number }
  // WiFi från appen (v8.6). Se "Appen → lådan" längst ner.
  | { type: 'wifi_setup_ready' }
  | { type: 'wifi_net'; rssi: number; open: boolean; ssid: string }
  | { type: 'wifi_scan_done'; count: number }
  | { type: 'wifi_result'; result: WifiResult };

const BOX_PHASES: BoxPhase[] = ['idle', 'active', 'respite'];

function isBoxPhase(value: string): value is BoxPhase {
  return (BOX_PHASES as string[]).includes(value);
}

export function parseBoxMessage(raw: string): BoxMessage | null {
  const [head, ...rest] = raw.split(':');

  switch (head) {
    case 'hello': {
      const boxId = rest.join(':');
      return boxId ? { type: 'hello', boxId } : null;
    }
    // Lådans serverkända id (firmware v8.4+), t.ex. BOX001. Det är INTE
    // samma sak som `hello`, som bär chip-id:t. Utan det hamnar samma
    // fysiska låda i databasen under två olika id beroende på om det var
    // lådan eller appen som skrev raden.
    case 'boxid': {
      const serverBoxId = rest.join(':');
      return serverBoxId ? { type: 'boxid', serverBoxId } : null;
    }
    // En känd tagg ligger i lådan med locket öppet: pausen har inte börjat
    // än. Lådan startar den när locket stängs (firmware v8.5+). Ingen skärm
    // läser den än — den är ingången till *CLOSE THE POD TO START*.
    case 'ready_to_close':
      return { type: 'ready_to_close' };
    // Lådans nätverksläge (firmware v8.5+). Nätets namn ligger SIST och kan
    // innehålla kolon, så allt efter tredje fältet är namnet.
    case 'net': {
      const [upRaw, savedRaw, queuedRaw, ...ssidParts] = rest;
      const queued = Number(queuedRaw);
      if (upRaw === undefined || savedRaw === undefined || !Number.isFinite(queued)) return null;
      return {
        type: 'net',
        wifiUp: upRaw === '1',
        networkSaved: savedRaw === '1',
        queued,
        ssid: ssidParts.join(':'),
      };
    }
    case 'state': {
      const [phase, elapsedMsRaw, seq] = rest;
      if (!phase || !isBoxPhase(phase) || !seq) return null;
      const elapsedMs = Number(elapsedMsRaw);
      if (!Number.isFinite(elapsedMs)) return null;
      return { type: 'state', phase, elapsedMs, seq };
    }
    case 'battery': {
      const percent = Number(rest[0]);
      if (!Number.isFinite(percent)) return null;
      return { type: 'battery', percent };
    }
    // Koden står på lådans skärm, och lådan söker nät (v8.6+).
    case 'wifi_setup':
      return rest[0] === 'ready' ? { type: 'wifi_setup_ready' } : null;
    // Ett nät lådan ser. Namnet ligger sist och kan innehålla kolon.
    case 'wifi_net': {
      const [rssiRaw, openRaw, ...ssidParts] = rest;
      const rssi = Number(rssiRaw);
      const ssid = ssidParts.join(':');
      if (!Number.isFinite(rssi) || !ssid) return null;
      return { type: 'wifi_net', rssi, open: openRaw === '1', ssid };
    }
    case 'wifi_scan_done': {
      const count = Number(rest[0]);
      return Number.isFinite(count) ? { type: 'wifi_scan_done', count } : null;
    }
    case 'wifi_result': {
      const result = rest[0] as WifiResult;
      return WIFI_RESULTS.includes(result) ? { type: 'wifi_result', result } : null;
    }
    default:
      return null;
  }
}

// ─── Appen → lådan (firmware v8.6+) ─────────────────────────
//
// Det enda appen skriver till lådan: WiFi-inställningen. Ordningen är
// wifi_begin → (lådan visar koden och skickar näten) → wifi_ssid →
// wifi_join. Nätnamnet går i ett eget meddelande så att både namnet och
// lösenordet kan innehålla kolon: i wifi_join är koden alltid sex siffror,
// och allt efter den är lösenordet.
//
// Lösenordet går okrypterat över Bluetooth. Grinden är koden på lådans
// skärm, inte krypteringen — se "WiFi från appen" i .ino-filen.

export const encodeWifiBegin = () => 'wifi_begin';
export const encodeWifiScan = () => 'wifi_scan';
export const encodeWifiCancel = () => 'wifi_cancel';
/** Be lådan skicka `net:` igen (v8.6+). Handskakningens kan ha tappats. */
export const encodeWifiStatus = () => 'wifi_status';
export const encodeWifiSsid = (ssid: string) => `wifi_ssid:${ssid}`;
export const encodeWifiJoin = (code: string, password: string) => `wifi_join:${code}:${password}`;

/** Nätnamn och lösenord i WiFi är byte, inte tecken. */
export const SSID_MAX_BYTES = 32;
export const PASSWORD_MAX_BYTES = 63;
/** WPA kräver minst åtta tecken; ett öppet nät har inget lösenord alls. */
export const PASSWORD_MIN_CHARS = 8;
export const WIFI_CODE_LENGTH = 6;

// ─── Text ↔ base64 ──────────────────────────────────────────
//
// react-native-ble-plx bär värdena som base64. `atob`/`btoa` räknar med ett
// tecken per byte, så ett nätnamn som `Kaffestugan Åsljunga` blev fel åt
// båda hållen. De här två går genom UTF-8.

export function utf8ByteLength(text: string): number {
  return utf8Encode(text).length;
}

function utf8Encode(text: string): number[] {
  const bytes: number[] = [];
  for (const ch of text) {
    const cp = ch.codePointAt(0)!;
    if (cp < 0x80) bytes.push(cp);
    else if (cp < 0x800) bytes.push(0xc0 | (cp >> 6), 0x80 | (cp & 63));
    else if (cp < 0x10000) bytes.push(0xe0 | (cp >> 12), 0x80 | ((cp >> 6) & 63), 0x80 | (cp & 63));
    else bytes.push(0xf0 | (cp >> 18), 0x80 | ((cp >> 12) & 63), 0x80 | ((cp >> 6) & 63), 0x80 | (cp & 63));
  }
  return bytes;
}

function utf8Decode(bytes: number[]): string {
  let out = '';
  for (let i = 0; i < bytes.length; ) {
    const b = bytes[i];
    const need = b >= 0xf0 ? 3 : b >= 0xe0 ? 2 : b >= 0xc0 ? 1 : 0;
    if (b >= 0x80 && need === 0) { out += '�'; i++; continue; }   // lös fortsättningsbyte
    let cp = need === 0 ? b : b & (0x3f >> need);
    let ok = i + need < bytes.length;
    for (let k = 1; ok && k <= need; k++) {
      const c = bytes[i + k];
      if ((c & 0xc0) !== 0x80) ok = false;
      else cp = (cp << 6) | (c & 63);
    }
    if (!ok) { out += '�'; i++; continue; }
    out += String.fromCodePoint(cp);
    i += need + 1;
  }
  return out;
}

export function textToBase64(text: string): string {
  return btoa(String.fromCharCode(...utf8Encode(text)));
}

export function base64ToText(value: string): string {
  const binary = atob(value);
  const bytes: number[] = [];
  for (let i = 0; i < binary.length; i++) bytes.push(binary.charCodeAt(i) & 0xff);
  return utf8Decode(bytes);
}
