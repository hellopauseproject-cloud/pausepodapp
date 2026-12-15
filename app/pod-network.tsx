import { FontAwesome5 } from '@expo/vector-icons';
import { router } from 'expo-router';
import { useEffect, useMemo, useState } from 'react';
import {
  ActivityIndicator, AppState, KeyboardAvoidingView, Linking, Modal, Platform, Pressable, ScrollView,
  StyleSheet, Text, TextInput, TouchableOpacity, View,
} from 'react-native';
import { useSafeAreaInsets } from 'react-native-safe-area-context';
import { PodBoxIcon } from '../components/pod-box-icon';
import { PodInGlow } from '../components/pod-glow';
import { roomShell, ScreenBackground } from '../components/screen-background';
import { AppPalette, Radius, Spacing } from '../constants/appTheme';
import { useBLEControl } from '../context/BLEContext';
import { RoomProvider, usePalette } from '../contexts/ThemeContext';
import { track } from '../lib/analytics';
import { BOX_NAME_MAX, fetchMyBoxes, type MyBox, renameBox } from '../lib/boxes';

/**
 * Hör till **pause-rummet**, se ROOMS i constants/appTheme.ts.
 *
 * Lådans läge. Ingången är PausePod-delen i Settings
 * ([app/onboarding.tsx](onboarding.tsx)), bredvid *How it works ›*.
 *
 * **Sidan svarar på en fråga och visar sedan hur den kom fram till svaret**
 * (december 2026, på begäran — den förra var ett ensamt ord bredvid en liten
 * låda, och det gick inte att se om Bluetooth var på eller behövdes):
 *
 * 1. **Lådan stort, med ett sken bakom** i rummets kulör när allt fungerar
 *    och i `warning` när något behöver göras. Under den svaret i ett ord och
 *    en rad om vad man gör härnäst.
 * 2. **En panel med kedjan, uppifrån och ner:** Bluetooth → lådan → Wi-Fi
 *    (och batteri och väntande pauser när de finns). Varje rad har en prick:
 *    hue = fungerar, warning = gör något här, grå = vet inte än. Det första
 *    som inte fungerar är det man ska åtgärda, och det är samma läge som
 *    svaret ovanför.
 * 3. **En knapp**, bara när det finns något att göra.
 *
 * **Sidan påstår aldrig något den inte vet.** Allt om lådan kommer ur dess
 * `net`-meddelande, som skickas vid anslutning och när läget ändras. Har det
 * inte kommit frågar appen igen (`wifi_status`, firmware v8.6+); svarar
 * lådan ändå inte står Wi-Fi som *Unknown* och sidan säger att lådans
 * programvara är äldre. Är lådan inte ansluten står raderna under den som
 * streck i stället för ett gammalt läge.
 *
 * **Den säger inte varför wifi inte fungerar.** Lådan vet oftast inte om det
 * är lösenordet, routern eller internet; det får man veta i inställningen.
 *
 * **Kön är ingen oro.** Att pauser väntar är hur lådan är byggd, så raden
 * står bara när något väntar, och först från tre och uppåt — samma tröskel som
 * lådans NO WIFI-skärm (`WIFI_NOTICE_MIN_QUEUE`) — får den `warning`.
 *
 * **Wifi-inställningen bor i [app/pod-wifi.tsx](./pod-wifi.tsx)**. Knappen
 * finns också när lådans programvara är äldre: skärmen där säger själv att
 * lådan behöver uppdateras.
 */
export default function PodNetworkRoom() {
  return (
    <RoomProvider room="pause">
      <View style={roomShell}>
        <ScreenBackground room="pause" />
        <PodNetworkScreen />
      </View>
    </RoomProvider>
  );
}

/** Från och med den här siffran är kön något användaren bör agera på. */
const QUEUE_NOTICE_FROM = 3;
/** Så länge väntar sidan på lådans `net:` innan den säger att firmwaren är äldre. */
const NET_WAIT_MS = 5000;

type Tone = 'ok' | 'warn' | 'unknown';

function PodNetworkScreen() {
  const Palette = usePalette();
  const styles = useMemo(() => makeStyles(Palette), [Palette]);
  const insets = useSafeAreaInsets();
  const {
    isConnected, serverBoxId, netStatus, batteryPercent,
    connectToPausePod, isScanning, bluetoothProblem,
  } = useBLEControl();

  // Det enda stället appen startar Bluetooth (se context/BLEContext.tsx):
  // frågan om behörighet kommer när någon letar efter sin låda, inte vid
  // första appstarten. Anslutningen står kvar när sidan stängs.
  useEffect(() => {
    connectToPausePod();
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  // Kommer man tillbaka från Settings efter att ha gett behörigheten ska
  // sidan försöka igen av sig själv.
  useEffect(() => {
    if (bluetoothProblem !== 'denied') return;
    const sub = AppState.addEventListener('change', next => {
      if (next === 'active') connectToPausePod();
    });
    return () => sub.remove();
  }, [bluetoothProblem, connectToPausePod]);

  // Ansluten men inget net: än — vänta en stund innan sidan säger att
  // programvaran är äldre. Appen frågar lådan igen under tiden.
  const [netWaitOver, setNetWaitOver] = useState(false);
  useEffect(() => {
    setNetWaitOver(false);
    if (!isConnected) return;
    const t = setTimeout(() => setNetWaitOver(true), NET_WAIT_MS);
    return () => clearTimeout(t);
  }, [isConnected]);

  // Lådans namn (supabase/box_names.sql), när lådan sagt vem den är.
  const [myBox, setMyBox] = useState<MyBox | null>(null);
  const [renaming, setRenaming] = useState(false);
  useEffect(() => {
    if (!serverBoxId) { setMyBox(null); return; }
    let alive = true;
    fetchMyBoxes().then(boxes => {
      if (alive) setMyBox(boxes?.find(b => b.id === serverBoxId) ?? null);
    });
    return () => { alive = false; };
  }, [serverBoxId]);

  // Ett läge, ett svar. Det första i kedjan som inte stämmer är det som står
  // stort — Bluetooth före lådan, lådan före Wi-Fi.
  const state =
    bluetoothProblem === 'off' && !isConnected ? 'btoff' as const
    : bluetoothProblem === 'denied' && !isConnected ? 'btdenied' as const
    : bluetoothProblem === 'unsupported' && !isConnected ? 'btnone' as const
    : !isConnected ? (isScanning ? 'looking' as const : 'away' as const)
    : netStatus === null ? (netWaitOver ? 'old' as const : 'reading' as const)
    : !netStatus.networkSaved ? 'nowifi' as const
    : !netStatus.wifiUp ? 'offline' as const
    : 'good' as const;

  const COPY = {
    btoff:    { word: 'BLUETOOTH OFF', line: 'Turn on Bluetooth to reach your pod.' },
    btdenied: { word: 'NO ACCESS',     line: 'Allow Bluetooth for Pause in Settings.' },
    btnone:   { word: 'NO BLUETOOTH',  line: "This phone can't reach the pod." },
    looking:  { word: 'SEARCHING',     line: 'Open the lid to wake your pod.' },
    away:     { word: 'NOT NEARBY',    line: 'Open the lid and stay close.' },
    reading:  { word: 'POD FOUND',     line: 'Reading the pod…' },
    old:      { word: 'POD FOUND',     line: "Older pod software. Wi-Fi status isn't shown." },
    nowifi:   { word: 'NO WI-FI',      line: 'Set up Wi-Fi so the pod can save your pauses.' },
    offline:  { word: 'NO SIGNAL',     line: "The pod can't reach its Wi-Fi." },
    // CONNECTED, samma ord som lådans egen display säger när nätet kommer
    // upp. Att appen och lådan säger samma sak om samma sak är värt mer än
    // ett käckare ord.
    good:     { word: 'CONNECTED',     line: 'Your pod is online and saves your pauses.' },
  }[state];

  const loud = state === 'btoff' || state === 'btdenied' || state === 'btnone'
    || state === 'nowifi' || state === 'offline';
  const heroColor = loud ? Palette.warning : Palette.hue;

  // ── Kedjan ──
  const bt: { value: string; tone: Tone } =
    bluetoothProblem === 'off' ? { value: 'Off', tone: 'warn' }
    : bluetoothProblem === 'denied' ? { value: 'Not allowed', tone: 'warn' }
    : bluetoothProblem === 'unsupported' ? { value: 'Not available', tone: 'warn' }
    : isConnected || isScanning ? { value: 'On', tone: 'ok' }
    : { value: 'Needed', tone: 'unknown' };

  const btBlocked = bluetoothProblem !== null && !isConnected;
  // Lådans namn i stället för dess id, och raden döper om den — men bara en
  // låda man är en av (registrerat en tagg i, eller pausat i). En främmande
  // låda i närheten visar sitt id och går inte att döpa.
  const podLabel = myBox?.name ?? serverBoxId;
  const pod: { value: string; tone: Tone } =
    isConnected ? { value: podLabel ? `Connected · ${podLabel}` : 'Connected', tone: 'ok' }
    : btBlocked ? { value: '—', tone: 'unknown' }
    : isScanning ? { value: 'Searching…', tone: 'unknown' }
    : { value: 'Not nearby', tone: 'warn' };

  const wifi: { value: string; tone: Tone } =
    !isConnected ? { value: '—', tone: 'unknown' }
    : netStatus === null ? { value: netWaitOver ? 'Unknown' : 'Checking…', tone: 'unknown' }
    : !netStatus.networkSaved ? { value: 'Not set up', tone: 'warn' }
    : !netStatus.wifiUp ? { value: 'No signal', tone: 'warn' }
    : { value: netStatus.ssid || 'Connected', tone: 'ok' };

  const queued = netStatus?.queued ?? 0;

  // ── Knappen ──
  let action: { label: string; onPress: () => void; quiet?: boolean; busy?: boolean } | null = null;
  if (state === 'btdenied') action = { label: 'Open Settings', onPress: () => Linking.openSettings().catch(() => {}) };
  else if (state === 'away') action = { label: 'Connect', onPress: connectToPausePod };
  else if (state === 'looking') action = { label: 'Searching…', onPress: () => {}, busy: true };
  else if (state === 'nowifi' || state === 'offline' || state === 'old') {
    action = { label: 'Set up Wi-Fi', onPress: () => router.push('/pod-wifi' as never) };
  } else if (state === 'good') {
    action = { label: 'Change Wi-Fi', onPress: () => router.push('/pod-wifi' as never), quiet: true };
  }

  return (
    <ScrollView
      style={styles.container}
      contentContainerStyle={{ paddingTop: insets.top + 8, paddingBottom: insets.bottom + 40 }}
      showsVerticalScrollIndicator={false}
    >
      <View style={styles.gutter}>
        <View style={styles.topRow}>
          <TouchableOpacity
            style={styles.backBtn}
            onPress={() => router.back()}
            activeOpacity={0.7}
            accessibilityLabel="Back"
          >
            <FontAwesome5 name="arrow-left" size={16} color={Palette.hue} />
          </TouchableOpacity>
          <Text style={styles.kicker}>POD AND WI-FI</Text>
          <View style={styles.backBtn} />
        </View>

        {/* Svaret: lådan i sitt sken, ordet och vad man gör härnäst. */}
        <View style={styles.hero}>
          <PodInGlow color={heroColor} />
          <Text style={[styles.word, { color: heroColor }]}>{COPY.word}</Text>
          <Text style={styles.line}>{COPY.line}</Text>
        </View>

        {/* Kedjan. Det första som inte fungerar är det man åtgärdar. */}
        <View style={styles.panel}>
          <StatusRow styles={styles} Palette={Palette} icon="bluetooth-b" brand label="Bluetooth" {...bt} />
          <StatusRow styles={styles} Palette={Palette} icon="box" pod label="Pod" {...pod}
            onPress={isConnected && myBox ? () => setRenaming(true) : undefined} />
          <StatusRow styles={styles} Palette={Palette} icon="wifi" label="Wi-Fi" {...wifi}
            onPress={() => router.push('/pod-wifi' as never)}
            last={batteryPercent === null && queued === 0} />
          {batteryPercent !== null && (
            <StatusRow
              styles={styles} Palette={Palette} icon="battery-three-quarters" label="Battery"
              value={`${batteryPercent}%`} tone={batteryPercent <= 10 ? 'warn' : 'ok'}
              last={queued === 0}
            />
          )}
          {queued > 0 && (
            <StatusRow
              styles={styles} Palette={Palette} icon="cloud-upload-alt" label="Waiting to upload"
              value={`${queued} ${queued === 1 ? 'pause' : 'pauses'}`}
              tone={queued >= QUEUE_NOTICE_FROM ? 'warn' : 'unknown'}
              last
            />
          )}
        </View>

        {action && (
          <TouchableOpacity
            style={[styles.btn, action.quiet && styles.btnQuiet, action.busy && styles.btnBusy]}
            onPress={action.onPress}
            disabled={action.busy}
            activeOpacity={0.8}
            accessibilityRole="button"
          >
            <Text style={action.quiet ? styles.btnQuietText : styles.btnText}>{action.label}</Text>
          </TouchableOpacity>
        )}
      </View>

      {myBox && (
        <RenameSheet
          visible={renaming}
          box={myBox}
          styles={styles}
          Palette={Palette}
          onClose={() => setRenaming(false)}
          onSaved={name => { setMyBox({ ...myBox, name, named: true }); setRenaming(false); }}
        />
      )}
    </ScrollView>
  );
}

/** Byt lådans namn. Tomt ger tillbaka förvalet (*PausePod*). */
function RenameSheet({
  visible, box, styles, Palette, onClose, onSaved,
}: {
  visible: boolean;
  box: MyBox;
  styles: ReturnType<typeof makeStyles>;
  Palette: AppPalette;
  onClose: () => void;
  onSaved: (name: string) => void;
}) {
  const [value, setValue] = useState(box.named ? box.name : '');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);
  useEffect(() => {
    if (visible) { setValue(box.named ? box.name : ''); setError(null); }
  }, [visible, box]);

  const save = async () => {
    setBusy(true);
    setError(null);
    const res = await renameBox(box.id, value);
    setBusy(false);
    if (!res.ok) { setError(res.message); return; }
    track('pod_named', { from: 'pod_network' });
    onSaved(res.name);
  };

  return (
    <Modal visible={visible} transparent animationType="fade" onRequestClose={onClose}>
      <KeyboardAvoidingView style={{ flex: 1 }} behavior={Platform.OS === 'ios' ? 'padding' : undefined}>
        <Pressable style={styles.scrim} onPress={onClose} accessibilityLabel="Close" />
        <View style={styles.sheet}>
          <Text style={styles.sheetTitle}>Name your Pod</Text>
          <TextInput
            style={styles.sheetInput}
            value={value}
            onChangeText={t => setValue(t.slice(0, BOX_NAME_MAX))}
            placeholder="Kitchen, Bedroom…"
            placeholderTextColor={Palette.textTertiary}
            autoCapitalize="words"
            autoFocus
            maxLength={BOX_NAME_MAX}
            returnKeyType="done"
            onSubmitEditing={save}
            accessibilityLabel="Pod name"
          />
          {!!error && <Text style={styles.sheetError}>{error}</Text>}
          <TouchableOpacity
            style={[styles.btn, styles.sheetBtn, busy && styles.btnBusy]}
            onPress={save}
            disabled={busy}
            activeOpacity={0.8}
            accessibilityRole="button"
          >
            {busy ? <ActivityIndicator color={Palette.onAccent} /> : <Text style={styles.btnText}>Save</Text>}
          </TouchableOpacity>
        </View>
      </KeyboardAvoidingView>
    </Modal>
  );
}

function StatusRow({
  styles,
  Palette,
  icon,
  brand,
  pod,
  label,
  value,
  tone,
  last,
  onPress,
}: {
  styles: ReturnType<typeof makeStyles>;
  Palette: AppPalette;
  icon: string;
  /** Bluetooth-märket finns bara bland Font Awesomes varumärkesikoner. */
  brand?: boolean;
  /** Lådan själv i miniatyr i stället för en ikon — samma låda som heron ovanför. */
  pod?: boolean;
  label: string;
  value: string;
  tone: Tone;
  last?: boolean;
  /** Raden leder vidare (Wi-Fi → inställningen) och får en pil. */
  onPress?: () => void;
}) {
  const dot = tone === 'ok' ? Palette.success : tone === 'warn' ? Palette.warning : Palette.ink20;
  const Row = onPress ? TouchableOpacity : View;
  return (
    <Row
      style={[styles.row, !last && styles.rowDivider]}
      accessible
      accessibilityLabel={`${label}: ${value}`}
      {...(onPress ? { onPress, activeOpacity: 0.7, accessibilityRole: 'button' as const } : {})}
    >
      <View style={styles.rowIcon}>
        {pod
          ? <PodBoxIcon width={24} />
          : <FontAwesome5 name={icon} size={14} color={Palette.hue} brand={brand} />}
      </View>
      <Text style={styles.rowLabel}>{label}</Text>
      <Text
        style={[styles.rowValue, tone === 'warn' && { color: Palette.warning }, tone === 'unknown' && { color: Palette.textTertiary }]}
        numberOfLines={1}
      >
        {value}
      </Text>
      <View style={[styles.dot, { backgroundColor: dot }]} />
      {onPress && <FontAwesome5 name="chevron-right" size={11} color={Palette.textTertiary} />}
    </Row>
  );
}

const makeStyles = (Palette: AppPalette) => StyleSheet.create({
  container: { flex: 1, backgroundColor: 'transparent' },
  gutter: { paddingHorizontal: Spacing.xl },
  topRow: { flexDirection: 'row', alignItems: 'center', justifyContent: 'space-between' },
  backBtn: { width: 44, height: 44, justifyContent: 'center' },
  kicker: { ...Palette.eyebrow, textAlign: 'center' },

  hero: { alignItems: 'center', marginTop: 12 },
  word: {
    fontSize: 32, lineHeight: 36, fontWeight: '900', letterSpacing: -0.4,
    textAlign: 'center', marginTop: 4,
  },
  line: {
    fontSize: 16, lineHeight: 23, color: Palette.textSecondary,
    textAlign: 'center', marginTop: Spacing.sm, maxWidth: 300,
  },

  panel: {
    marginTop: 36, backgroundColor: Palette.surface, borderRadius: Radius.xl,
    borderWidth: 1, borderColor: Palette.ink08, paddingHorizontal: Spacing.lg,
  },
  row: { flexDirection: 'row', alignItems: 'center', gap: Spacing.md, paddingVertical: 15 },
  rowDivider: { borderBottomWidth: 1, borderBottomColor: Palette.ink08 },
  rowIcon: {
    width: 32, height: 32, borderRadius: 16, backgroundColor: Palette.hueTint,
    alignItems: 'center', justifyContent: 'center',
  },
  rowLabel: { fontSize: 15, color: Palette.textSecondary },
  rowValue: {
    flex: 1, textAlign: 'right', fontSize: 15, fontWeight: '600', color: Palette.textPrimary,
  },
  dot: { width: 8, height: 8, borderRadius: 4 },

  scrim: { ...StyleSheet.absoluteFillObject, backgroundColor: Palette.scrim },
  sheet: {
    marginTop: 'auto', backgroundColor: Palette.modalSurface,
    borderTopLeftRadius: Radius.xl, borderTopRightRadius: Radius.xl,
    borderWidth: 1, borderColor: Palette.modalBorder,
    padding: Spacing.xl, paddingBottom: Spacing.xl + 16, gap: Spacing.md,
  },
  sheetTitle: { fontSize: 20, fontWeight: '800', color: Palette.textPrimary },
  sheetInput: {
    backgroundColor: Palette.surface, borderRadius: Radius.md, borderWidth: 1, borderColor: Palette.ink08,
    paddingVertical: 14, paddingHorizontal: 16, fontSize: 18, color: Palette.textPrimary,
  },
  sheetError: { fontSize: 14, color: Palette.danger },
  sheetBtn: { marginTop: 4 },

  btn: {
    marginTop: 28, backgroundColor: Palette.accent, borderRadius: Radius.pill,
    paddingVertical: 15, alignItems: 'center',
  },
  btnBusy: { opacity: 0.5 },
  btnText: { fontSize: 15, fontWeight: '600', color: Palette.onAccent },
  btnQuiet: { backgroundColor: 'transparent', borderWidth: 1, borderColor: Palette.ink20 },
  btnQuietText: { fontSize: 15, fontWeight: '600', color: Palette.hue },
});
