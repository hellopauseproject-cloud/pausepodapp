// Anslutningen till lådan, och allt lådan säger om sig själv.
//
// Sedan firmware v8.5 startar appen aldrig en lådpaus, så det här är inte
// längre en kanal appen *styr* lådan genom — den skickar ingenting. Lådan
// berättar vilken låda den är, om den har nät och hur mycket batteri den
// har; appen lyssnar. Det är därför den gamla BLEMessageContext med sina
// prenumeranter och sändare (`set_mode`, `phone_down`, `phone_up`,
// `session_ack`) är borta: det fanns ingen händelse kvar att prenumerera
// på, bara tillstånd, och tillstånd hör hemma i den här contexten.
//
// Undantaget sedan firmware v8.6 är WiFi-inställningen (`wifiSetup` nedan,
// skärmen är app/pod-wifi.tsx): appen skickar nätet, koden från lådans
// skärm och lösenordet. Det är det enda appen skriver till lådan.

import React, { createContext, useContext, useRef, useState } from 'react';
import { PermissionsAndroid, Platform } from 'react-native';
import type { Device } from 'react-native-ble-plx';
import { ConnectionPriority, getManager } from './bleManager';
import { track } from '../lib/analytics';
import {
  base64ToText,
  encodeWifiBegin,
  encodeWifiCancel,
  encodeWifiJoin,
  encodeWifiScan,
  encodeWifiSsid,
  encodeWifiStatus,
  parseBoxMessage,
  textToBase64,
  type WifiResult,
} from '../lib/bleProtocol';

const SERVICE_UUID = '12345678-1234-1234-1234-123456789012';
const CHARACTERISTIC_UUID = 'abcdefab-cdef-abcd-efab-cdefabcdefab';

const REQUESTED_MTU = 185;
const RECONNECT_DELAY_MS = 1500;
// Skanningen gav aldrig upp: utan låda i närheten (det vanliga) stod sidan
// på *Looking…* för alltid och telefonen skannade i bakgrunden.
const SCAN_TIMEOUT_MS = 15_000;
// Anslutningen och tjänstupptäckten hade ingen gräns. Hängde de (en låda med
// en kvarhängande anslutning, svag signal) stod appen i 'ansluter' för
// alltid: den sökte inte, var inte ansluten, och Connect gjorde ingenting
// eftersom spärren trodde att ett försök pågick. Bara en omstart hjälpte.
const CONNECT_TIMEOUT_MS = 12_000;

/** Varför det inte går att leta, när det inte går. Null = det går. */
export type BluetoothProblem = 'off' | 'denied' | 'unsupported' | null;

/** Lådans nätverksläge, senast den sa något. Null tills ett `net` kommit. */
export interface BoxNetStatus {
  wifiUp: boolean;
  networkSaved: boolean;
  /** Pauser som väntar i lådans kö på att nå servern. */
  queued: number;
  ssid: string;
}

/** Ett nät lådan ser, ur `wifi_net`. */
export interface WifiNetwork {
  ssid: string;
  rssi: number;
  open: boolean;
}

/**
 * Var WiFi-inställningen står.
 * - `idle`: ingen inställning pågår.
 * - `starting`: `wifi_begin` skickat, lådan har inte svarat än.
 * - `ready`: koden står på lådans skärm; appen väntar på nät, kod och lösenord.
 * - `unsupported`: lådan svarade inte på `wifi_begin` — äldre firmware.
 * - `error`: skrivningen till lådan gick inte (länken föll mitt i).
 * - resten är lådans egna svar (`wifi_result`).
 */
export type WifiSetupStatus = 'idle' | 'starting' | 'ready' | 'unsupported' | 'error' | WifiResult;

export interface WifiSetupState {
  status: WifiSetupStatus;
  /** Starkast först, som lådan skickar dem. */
  networks: WifiNetwork[];
  /** Lådan söker: listan är inte komplett än. */
  scanning: boolean;
}

const WIFI_SETUP_IDLE: WifiSetupState = { status: 'idle', networks: [], scanning: false };
/** Svarar lådan inte på wifi_begin inom den här tiden är firmwaren äldre än v8.6. */
const WIFI_BEGIN_TIMEOUT_MS = 6000;
/** Lådan provar i 15 s; svarar den inte alls efter det har något gått fel. */
const WIFI_JOIN_TIMEOUT_MS = 30_000;
/** Har inget `net:` kommit så här länge efter anslutningen frågar appen igen. */
const NET_STATUS_RETRY_MS = 2500;

export const BLEControlContext = createContext<{
  connectToPausePod: () => void;
  /** Connect-knappen: släpper ett försök som hänger och börjar om. */
  reconnect: () => void;
  disconnect: () => void;
  isConnected: boolean;
  isScanning: boolean;
  /** Lådan är hittad och appen ansluter. */
  isConnecting: boolean;
  /** Lådans serverkända id (BOX001), ur `boxid`. Null i äldre firmware.
   *  Parningen i AsyncStorage är borta: den fanns bara för att hindra en
   *  främmande låda från att kapa skärmen med sitt `state`, och appen går
   *  inte in i någon lådas paus längre. Lådan säger vem den är vid varje
   *  anslutning, så det finns inget att minnas mellan dem. */
  serverBoxId: string | null;
  /** Lådans nätverksläge, ur `net`. Null i äldre firmware. */
  netStatus: BoxNetStatus | null;
  /** Lådans batteri i procent, ur `battery`. Null tills den sagt något. */
  batteryPercent: number | null;
  /** Bluetooth av eller nekad. Statussidan säger det i stället för NOT NEARBY. */
  bluetoothProblem: BluetoothProblem;
  /** Bluetooth är påslaget, sett av managern. Förr stod raden på *Needed*
   *  så fort appen varken sökte eller var ansluten, också med Bluetooth på. */
  bluetoothOn: boolean;
  /** WiFi-inställningen från appen (firmware v8.6+). */
  wifiSetup: WifiSetupState;
  /** Lådan visar en kod och söker nät. */
  beginWifiSetup: () => void;
  /** Sök nät igen. */
  rescanWifi: () => void;
  /** Prova nätet. `code` är de sex siffrorna på lådans skärm. */
  joinWifi: (ssid: string, code: string, password: string) => void;
  /** Avsluta: lådans skärm går tillbaka. */
  cancelWifiSetup: () => void;
} | null>(null);

const isConnectingRef = { current: false };
const isConnectedRef = { current: false };
const subscriptionRef = { current: null as any };

export function BLEProvider({ children }: { children: React.ReactNode }) {
  const [isConnected, setIsConnected] = useState(false);
  const [isScanning, setIsScanning] = useState(false);
  const [isConnecting, setIsConnecting] = useState(false);
  /** Lådan appen håller på att ansluta till, så att försöket kan avbrytas. */
  const pendingDeviceRef = useRef<string | null>(null);
  const [serverBoxId, setServerBoxId] = useState<string | null>(null);
  const [netStatus, setNetStatus] = useState<BoxNetStatus | null>(null);
  const [batteryPercent, setBatteryPercent] = useState<number | null>(null);
  const [bluetoothProblem, setBluetoothProblem] = useState<BluetoothProblem>(null);
  const [bluetoothOn, setBluetoothOn] = useState(false);
  const [wifiSetup, setWifiSetup] = useState<WifiSetupState>(WIFI_SETUP_IDLE);
  const deviceRef = useRef<Device | null>(null);
  const wifiTimerRef = useRef<ReturnType<typeof setTimeout> | null>(null);
  const netSeenRef = useRef(false);

  const clearWifiTimer = () => {
    if (wifiTimerRef.current) clearTimeout(wifiTimerRef.current);
    wifiTimerRef.current = null;
  };

  /** Det enda stället appen skriver till lådan. Kastar om länken är borta. */
  const writeToBox = async (text: string) => {
    const device = deviceRef.current;
    if (!device) throw new Error('not connected');
    await device.writeCharacteristicWithResponseForService(
      SERVICE_UUID, CHARACTERISTIC_UUID, textToBase64(text),
    );
  };

  /** En skrivning som inte gick blir ett läge på skärmen, aldrig ett kast. */
  const writeOrFail = (text: string) => {
    writeToBox(text).catch(e => {
      console.log('BLE: skrivningen till lådan gick inte:', e);
      clearWifiTimer();
      setWifiSetup(s => ({ ...s, status: 'error', scanning: false }));
    });
  };

  const beginWifiSetup = () => {
    if (!deviceRef.current) return;
    clearWifiTimer();
    setWifiSetup({ status: 'starting', networks: [], scanning: true });
    track('box_wifi_setup_started');
    // Äldre firmware ignorerar kommandot helt; då kommer inget svar alls.
    wifiTimerRef.current = setTimeout(() => {
      setWifiSetup(s => (s.status === 'starting' ? { ...s, status: 'unsupported', scanning: false } : s));
    }, WIFI_BEGIN_TIMEOUT_MS);
    writeOrFail(encodeWifiBegin());
  };

  const rescanWifi = () => {
    if (!deviceRef.current) return;
    setWifiSetup(s => ({ ...s, networks: [], scanning: true }));
    writeOrFail(encodeWifiScan());
  };

  const joinWifi = (ssid: string, code: string, password: string) => {
    if (!deviceRef.current) return;
    clearWifiTimer();
    setWifiSetup(s => ({ ...s, status: 'connecting' }));
    // Två skrivningar i ordning: lådan läser dem i samma ordning (se .ino).
    writeToBox(encodeWifiSsid(ssid))
      .then(() => writeToBox(encodeWifiJoin(code, password)))
      .then(() => {
        wifiTimerRef.current = setTimeout(() => {
          setWifiSetup(s => (s.status === 'connecting' ? { ...s, status: 'failed' } : s));
        }, WIFI_JOIN_TIMEOUT_MS);
      })
      .catch(e => {
        console.log('BLE: WiFi-uppgifterna nådde inte lådan:', e);
        setWifiSetup(s => ({ ...s, status: 'error' }));
      });
  };

  const cancelWifiSetup = () => {
    clearWifiTimer();
    setWifiSetup(WIFI_SETUP_IDLE);
    if (deviceRef.current) writeToBox(encodeWifiCancel()).catch(() => {});
  };

  /** Lådans svar på WiFi-inställningen. */
  const onWifiMessage = (parsed: ReturnType<typeof parseBoxMessage>) => {
    if (!parsed) return;
    switch (parsed.type) {
      case 'wifi_setup_ready':
        clearWifiTimer();
        setWifiSetup(s => ({ ...s, status: 'ready', networks: [], scanning: true }));
        break;
      case 'wifi_net':
        setWifiSetup(s => s.networks.some(n => n.ssid === parsed.ssid)
          ? s
          : { ...s, networks: [...s.networks, { ssid: parsed.ssid, rssi: parsed.rssi, open: parsed.open }] });
        break;
      case 'wifi_scan_done':
        setWifiSetup(s => ({ ...s, scanning: false }));
        break;
      case 'wifi_result':
        if (parsed.result !== 'connecting') {
          clearWifiTimer();
          track('box_wifi_setup_result', { result: parsed.result });
        }
        setWifiSetup(s => ({
          ...s,
          status: parsed.result,
          scanning: parsed.result === 'locked' || parsed.result === 'expired' || parsed.result === 'busy'
            ? false : s.scanning,
        }));
        break;
    }
  };

  /** Android frågar här; iOS frågar när managern skapas. False = nekad. */
  const requestPermissions = async (): Promise<boolean> => {
    if (Platform.OS !== 'android') return true;
    const result = await PermissionsAndroid.requestMultiple([
      PermissionsAndroid.PERMISSIONS.BLUETOOTH_SCAN,
      PermissionsAndroid.PERMISSIONS.BLUETOOTH_CONNECT,
      PermissionsAndroid.PERMISSIONS.ACCESS_FINE_LOCATION,
    ]);
    // Android 12+ behöver de två första; äldre bara platsen. En behörighet
    // som inte finns på telefonens version svaras som beviljad.
    const ok = (p: string) => result[p as keyof typeof result] === PermissionsAndroid.RESULTS.GRANTED;
    return Platform.Version >= 31
      ? ok(PermissionsAndroid.PERMISSIONS.BLUETOOTH_SCAN) && ok(PermissionsAndroid.PERMISSIONS.BLUETOOTH_CONNECT)
      : ok(PermissionsAndroid.PERMISSIONS.ACCESS_FINE_LOCATION);
  };

  const connectToPausePod = async () => {
    if (isConnectingRef.current || isConnectedRef.current) return;
    isConnectingRef.current = true;
    // Bluetooth startar först här, och det här anropas först när
    // *Pod and Wi-Fi* öppnas (app/pod-network.tsx) — inte vid appstart.
    if (!(await requestPermissions())) {
      setBluetoothProblem('denied');
      isConnectingRef.current = false;
      return;
    }
    const manager = getManager();

    // Måste tas bort så fort den använts — annars staplas en ny lyssnare
    // för varje anrop av connectToPausePod() (nu även vid automatisk
    // återanslutning efter tapp signal), och en enda BT-tillståndsändring
    // längre fram skulle trigga flera parallella skanningar på en gång.
    //
    // Står Bluetooth av ligger lyssnaren kvar och skanningen startar av sig
    // själv när den slås på. Nekad eller saknad kommer aldrig att ändras
    // medan appen är framme, så då släpps spärren och Connect frågar om.
    const stateSub = manager.onStateChange(async (state) => {
      if (state === 'PoweredOff') {
        setBluetoothOn(false);
        setBluetoothProblem('off');
        return;
      }
      if (state === 'Unauthorized' || state === 'Unsupported') {
        stateSub.remove();
        setBluetoothProblem(state === 'Unauthorized' ? 'denied' : 'unsupported');
        isConnectingRef.current = false;
        return;
      }
      if (state === 'PoweredOn') {
        stateSub.remove();
        setBluetoothOn(true);
        setBluetoothProblem(null);
        setIsScanning(true);
        console.log('BLE: Skannar efter PausePod...');
        // Lådans anslutningar lämnar inget spår i pause_sessions: en paus
        // som aldrig kom igång skriver ingen rad. Andelen box_connected mot
        // box_scan_started är det enda måttet på om hårdvaran hittas alls.
        track('box_scan_started');

        // Defensivt — om en tidigare skanning av någon anledning inte hann
        // stängas av (t.ex. snabb återanslutningscykel) kan Android annars
        // svara "Cannot start scanning operation" på nästa startDeviceScan.
        try { manager.stopDeviceScan(); } catch {}

        // En anslutning från förra appinstansen (en omladdning i Metro, en
        // app som dödades) lever kvar i telefonens Bluetooth-stack. Lådan tar
        // bara en anslutning och slutar annonsera medan den har en, så
        // skanningen hittar ingenting och sidan säger NOT NEARBY med lådan
        // bredvid sig. Släpp den först.
        try {
          const stale = await manager.connectedDevices([SERVICE_UUID]);
          for (const d of stale) {
            console.log('BLE: Släpper kvarlämnad anslutning', d.id);
            try { await manager.cancelDeviceConnection(d.id); } catch {}
          }
          if (stale.length > 0) track('box_stale_connection_released', { count: stale.length });
        } catch {}

        const scanTimeout = setTimeout(() => {
          try { manager.stopDeviceScan(); } catch {}
          track('box_scan_timed_out');
          setIsScanning(false);
          isConnectingRef.current = false;
        }, SCAN_TIMEOUT_MS);

        manager.startDeviceScan(null, null, async (error, device) => {
          if (error) {
            clearTimeout(scanTimeout);
            console.log('BLE scan-fel:', error);
            // Oftast Androids scan-throttling eller en nekad behörighet, och
            // båda ser likadana ut för användaren: lådan går inte att välja.
            track('box_scan_failed', { reason: String(error.message ?? error).slice(0, 120) });
            setIsScanning(false);
            isConnectingRef.current = false;
            return;
          }

          if (
            device?.name === 'PausePod' ||
            device?.localName === 'PausePod' ||
            device?.serviceUUIDs?.some((u) => u.toLowerCase() === SERVICE_UUID)
          ) {
            clearTimeout(scanTimeout);
            manager.stopDeviceScan();
            setIsScanning(false);
            console.log('BLE: Hittade PausePod, ansluter...');
            setIsConnecting(true);
            pendingDeviceRef.current = device.id;

            try {
              let timer: ReturnType<typeof setTimeout> | undefined;
              const connected = await Promise.race([
                (async () => {
                  const d = await device.connect();
                  await d.discoverAllServicesAndCharacteristics();
                  return d;
                })(),
                new Promise<never>((_, reject) => {
                  timer = setTimeout(() => reject(new Error('connect timeout')), CONNECT_TIMEOUT_MS);
                }),
              ]).finally(() => clearTimeout(timer));
              pendingDeviceRef.current = null;
              setIsConnecting(false);
              deviceRef.current = connected;
              isConnectedRef.current = true;
              setIsConnected(true);
              console.log('BLE: Ansluten till PausePod');
              track('box_connected');

              // Måste prenumereras INNAN MTU/prioritet förhandlas. Lådan
              // skickar hello+boxid+net+battery direkt vid anslutning
              // (onConnectedHandshake i .ino) — notiser som kommer innan vi
              // hunnit skriva CCCD (dvs innan monitorCharacteristicForService
              // är klar) tappas helt av BLE-stacken, ingen kö, inget
              // ombesänt. Låg vi kvar bakom requestMTU + requestConnectionPriority
              // (två extra tur-och-retur) missade vi ofta hela handskakningen,
              // och då stod statussidan tom för en låda som faktiskt svarade.
              subscriptionRef.current = connected.monitorCharacteristicForService(
                SERVICE_UUID,
                CHARACTERISTIC_UUID,
                (err, characteristic) => {
                  if (err) {
                    console.log('BLE monitor-fel:', err);
                    return;
                  }
                  if (!characteristic?.value) return;

                  // UTF-8, inte atob rakt av: ett nätnamn med å, ä eller ö
                  // blev annars fel (se lib/bleProtocol.ts).
                  const decoded = base64ToText(characteristic.value);
                  const parsed = parseBoxMessage(decoded);
                  if (!parsed) return;

                  // Allt lådan säger är tillstånd, och allt tillstånd landar
                  // här. `hello` (chip-id), `state` och `ready_to_close` har
                  // ingen läsare än — se lib/bleProtocol.ts.
                  switch (parsed.type) {
                    case 'boxid':
                      setServerBoxId(parsed.serverBoxId);
                      break;
                    case 'net':
                      netSeenRef.current = true;
                      setNetStatus({
                        wifiUp: parsed.wifiUp,
                        networkSaved: parsed.networkSaved,
                        queued: parsed.queued,
                        ssid: parsed.ssid,
                      });
                      break;
                    case 'battery':
                      setBatteryPercent(parsed.percent);
                      break;
                    case 'wifi_setup_ready':
                    case 'wifi_net':
                    case 'wifi_scan_done':
                    case 'wifi_result':
                      onWifiMessage(parsed);
                      break;
                  }
                }
              );

              // Lådan skickar net: direkt vid anslutning, men en notis som
              // kommer före prenumerationen tappas. Har den inte kommit efter
              // en stund frågar appen igen (firmware v8.6+; äldre ignorerar
              // frågan, och sidan säger då att firmwaren är äldre).
              netSeenRef.current = false;
              setTimeout(() => {
                if (!netSeenRef.current && deviceRef.current === connected) {
                  writeToBox(encodeWifiStatus()).catch(() => {});
                }
              }, NET_STATUS_RETRY_MS);

              // En stängd låda kan dämpa signalen tillräckligt för att tappa
              // länken helt utan att appen annars märker det — utan den här
              // lyssnaren fastnar isConnectedRef på true för alltid och
              // connectToPausePod() vägrar då någonsin skanna igen.
              connected.onDisconnected(() => {
                console.log('BLE: Lådan kopplade ner — försöker återansluta om', RECONNECT_DELAY_MS, 'ms');
                track('box_disconnected');
                resetConnectionState();
                // Fördröjning innan nytt startDeviceScan — kopplar lådan ner/upp
                // snabbt i cykler (svag signal) slår annars Androids interna
                // scan-throttling till efter ett fåtal försök på kort tid,
                // vilket gör att ALL framtida skanning nekas ("Cannot start
                // scanning operation") tills throttlingen släpper.
                setTimeout(() => connectToPausePod(), RECONNECT_DELAY_MS);
              });

              try {
                const negotiated = await connected.requestMTU(REQUESTED_MTU);
                // Firmware v8.6 sätter sin egen MTU till 185
                // (BLEDevice::setMTU), så att WiFi-meddelandena ryms. Äldre
                // firmware gör det inte, och där kan negotiated.mtu stanna på
                // standardvärdet 23 även om den här lyckas.
                console.log(`BLE: MTU förhandlad till ${negotiated.mtu} (begärde ${REQUESTED_MTU})`);
              } catch (e) {
                console.log('BLE: MTU-förhandling misslyckades (ok, faller tillbaka på standard 23):', e);
              }

              // Android-only — begär kort connection interval under incheckning.
              // iOS saknar motsvarande API på central-sidan; där måste lådan
              // själv föreslå parametrarna (esp_ble_gap_update_conn_params).
              if (Platform.OS === 'android') {
                try {
                  await connected.requestConnectionPriority(ConnectionPriority.High);
                } catch (e) {
                  console.log('BLE: connection priority-förfrågan misslyckades:', e);
                }
              }
            } catch (e) {
              console.log('BLE anslutningsfel:', e);
              // Lådan hittades men gick inte att ansluta till — ett annat
              // fel än att den inte syns alls, och vyn
              // analytics.box_connections håller dem åtskilda.
              track('box_connect_failed', { reason: String((e as Error)?.message ?? e).slice(0, 120) });
              // Ett försök som hängde lämnas inte halvöppet: lådan tar bara en
              // anslutning, och nästa Connect hade annars inte hittat den.
              try { await manager.cancelDeviceConnection(device.id); } catch {}
              pendingDeviceRef.current = null;
              setIsConnecting(false);
              isConnectingRef.current = false;
            }
          }
        });
      }
    }, true);
  };

  const resetConnectionState = () => {
    subscriptionRef.current?.remove();
    subscriptionRef.current = null;
    deviceRef.current = null;
    isConnectedRef.current = false;
    isConnectingRef.current = false;
    pendingDeviceRef.current = null;
    setIsConnected(false);
    setIsConnecting(false);
    // Allt lådan sagt om sig själv gäller den låda vi var anslutna till.
    // Stod det kvar skulle statussidan visa en annan lådas wifi och batteri
    // som om det var den här.
    setServerBoxId(null);
    setNetStatus(null);
    setBatteryPercent(null);
    // En inställning som pågick gäller inte längre: lådan avslutar sin när
    // appen kopplar ner, och skärmen börjar om när den är tillbaka.
    clearWifiTimer();
    setWifiSetup(WIFI_SETUP_IDLE);
  };

  /**
   * Connect-knappen. Står ett försök kvar (sökningen eller en anslutning som
   * hänger) släpps det först, så att knappen alltid gör något. Är appen redan
   * ansluten gör den ingenting.
   */
  const reconnect = async () => {
    if (isConnectedRef.current) return;
    if (isConnectingRef.current) {
      track('box_reconnect_forced');
      const manager = getManager();
      try { manager.stopDeviceScan(); } catch {}
      const pending = pendingDeviceRef.current;
      if (pending) { try { await manager.cancelDeviceConnection(pending); } catch {} }
      pendingDeviceRef.current = null;
      setIsConnecting(false);
      setIsScanning(false);
      isConnectingRef.current = false;
    }
    connectToPausePod();
  };

  const disconnect = () => {
    deviceRef.current?.cancelConnection();
    resetConnectionState();
  };

  const controlValue = {
    connectToPausePod, reconnect, disconnect, isConnected, isScanning, isConnecting,
    serverBoxId, netStatus, batteryPercent, bluetoothProblem, bluetoothOn,
    wifiSetup, beginWifiSetup, rescanWifi, joinWifi, cancelWifiSetup,
  };

  return (
    <BLEControlContext.Provider value={controlValue}>
      {children}
    </BLEControlContext.Provider>
  );
}

export function useBLEControl() {
  const ctx = useContext(BLEControlContext);
  if (!ctx) throw new Error('useBLEControl måste användas inom BLEProvider');
  return ctx;
}
