import { FontAwesome5 } from '@expo/vector-icons';
import { router } from 'expo-router';
import { useEffect, useMemo, useRef, useState } from 'react';
import {
  ActivityIndicator,
  KeyboardAvoidingView,
  Platform,
  ScrollView,
  StyleSheet,
  Text,
  TextInput,
  TouchableOpacity,
  View,
} from 'react-native';
import { useSafeAreaInsets } from 'react-native-safe-area-context';
import { PodInGlow } from '../components/pod-glow';
import { roomShell, ScreenBackground } from '../components/screen-background';
import { AppPalette, Radius, Spacing } from '../constants/appTheme';
import { useBLEControl, type WifiNetwork } from '../context/BLEContext';
import { RoomProvider, usePalette } from '../contexts/ThemeContext';
import {
  PASSWORD_MAX_BYTES,
  PASSWORD_MIN_CHARS,
  SSID_MAX_BYTES,
  utf8ByteLength,
  WIFI_CODE_LENGTH,
} from '../lib/bleProtocol';

/**
 * Hör till **pause-rummet**, som statussidan den nås från (app/pod-network.tsx).
 *
 * Lådans WiFi ställs in härifrån, över Bluetooth (firmware v8.6+):
 *
 * 1. Sidan ansluter till lådan och skickar `wifi_begin`. Lådan visar en
 *    sexsiffrig kod på sin skärm och söker fram näten den ser.
 * 2. Man väljer nät, skriver lösenordet och koden från lådan.
 * 3. Lådan provar nätet och sparar det **bara om det gick**. Gick det inte
 *    står koden kvar, så att man kan rätta lösenordet direkt.
 *
 * **Koden är grinden.** Bluetooth-länken är oautentiserad; utan koden kunde
 * vem som helst inom räckvidd peka lådan mot sitt eget nät. Tre fel kod och
 * lådan avslutar, och en ny inställning går inte att starta på 30 s.
 *
 * **Lösenordet går okrypterat över Bluetooth.** Se "WiFi från appen" i
 * firmware-filen och PAUSPOST_KONTRAKT.md — krypteringen är ett eget steg
 * före försäljning.
 *
 * Inställningsnätet i lådan (PausePod-XXXX och sidan på 192.168.4.1) finns
 * kvar som reserv för den som inte har appen till hands.
 */
export default function PodWifiRoom() {
  return (
    <RoomProvider room="pause">
      <View style={roomShell}>
        <ScreenBackground room="pause" />
        <PodWifiScreen />
      </View>
    </RoomProvider>
  );
}

/** Vald i listan, eller skriven för hand (`other`). */
type Choice = { ssid: string; open: boolean; other: boolean } | null;

function PodWifiScreen() {
  const Palette = usePalette();
  const styles = useMemo(() => makeStyles(Palette), [Palette]);
  const insets = useSafeAreaInsets();
  const {
    isConnected, isScanning, isConnecting, connectToPausePod, reconnect,
    wifiSetup, beginWifiSetup, rescanWifi, joinWifi, cancelWifiSetup,
  } = useBLEControl();

  const [choice, setChoice] = useState<Choice>(null);
  const [otherSsid, setOtherSsid] = useState('');
  const [password, setPassword] = useState('');
  const [showPassword, setShowPassword] = useState(false);
  const [code, setCode] = useState('');
  const [joinedSsid, setJoinedSsid] = useState('');

  // Bluetooth startar härifrån också, om sidan öppnas utan att statussidan
  // hunnit ansluta (se context/BLEContext.tsx).
  useEffect(() => {
    connectToPausePod();
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  // Ansluten → be lådan visa koden. Tappas länken nollas inställningen i
  // contexten, och den startas om här när lådan är tillbaka.
  const status = wifiSetup.status;
  useEffect(() => {
    if (isConnected && status === 'idle') beginWifiSetup();
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [isConnected, status]);

  // Lämnas sidan går lådans skärm tillbaka. Senaste funktionen via ref:
  // contextens funktioner byter identitet vid varje rendering.
  const cancelRef = useRef(cancelWifiSetup);
  cancelRef.current = cancelWifiSetup;
  useEffect(() => () => cancelRef.current(), []);

  // Koden och lösenordet ska inte stå kvar efter ett lyckat försök, och en
  // ny kod (ny inställning) gör den gamla ogiltig.
  useEffect(() => {
    if (status === 'ok') { setPassword(''); setCode(''); }
    if (status === 'locked' || status === 'expired') setCode('');
  }, [status]);

  const ssid = choice?.other ? otherSsid : choice?.ssid ?? '';
  const needsPassword = !choice?.open;
  const ssidOk = ssid.length > 0 && utf8ByteLength(ssid) <= SSID_MAX_BYTES;
  const passwordOk = !needsPassword
    || (password.length >= PASSWORD_MIN_CHARS && utf8ByteLength(password) <= PASSWORD_MAX_BYTES);
  const codeOk = new RegExp(`^\\d{${WIFI_CODE_LENGTH}}$`).test(code);
  const canJoin = isConnected && ssidOk && passwordOk && codeOk && status !== 'connecting';

  const onJoin = () => {
    if (!canJoin) return;
    setJoinedSsid(ssid);
    joinWifi(ssid, code, needsPassword ? password : '');
  };

  const back = () => router.back();

  // ── Lägen som tar hela sidan ──

  let full: { word: string; line: string; action?: { label: string; onPress: () => void } } | null = null;
  if (!isConnected) {
    full = {
      word: isConnecting ? 'CONNECTING' : isScanning ? 'SEARCHING' : 'NOT NEARBY',
      line: 'Open the lid, stay close.',
      action: isScanning || isConnecting ? undefined : { label: 'Connect', onPress: reconnect },
    };
  } else if (status === 'idle' || status === 'starting') {
    full = { word: 'WAKING THE POD', line: 'A code shows up on its screen.' };
  } else if (status === 'unsupported') {
    full = {
      word: 'UPDATE THE POD',
      line: 'Older pod software. Scan the code on its screen instead.',
    };
  } else if (status === 'connecting') {
    full = { word: 'CONNECTING', line: joinedSsid ? `Joining ${joinedSsid}…` : 'Watch the pod.' };
  } else if (status === 'ok') {
    full = {
      word: 'CONNECTED',
      line: joinedSsid ? `Online on ${joinedSsid}.` : 'Your pod is online.',
      action: { label: 'Done', onPress: back },
    };
  } else if (status === 'locked') {
    full = {
      word: 'TOO MANY TRIES',
      line: 'Wait 30 seconds, then start again.',
      action: { label: 'Start again', onPress: beginWifiSetup },
    };
  } else if (status === 'expired') {
    full = { word: 'TIMED OUT', line: 'The pod stopped waiting.', action: { label: 'Start again', onPress: beginWifiSetup } };
  } else if (status === 'busy') {
    full = {
      word: 'POD IS BUSY',
      line: 'Finish the pause first.',
      action: { label: 'Start again', onPress: beginWifiSetup },
    };
  }

  // Det lådan svarade på förra försöket, ovanför formuläret.
  // Lådan läser skälet ur WiFi-drivrutinen (firmware v8.6): fel lösenord och
  // ett nät som inte syns sägs rakt ut, allt annat är *Didn't connect*.
  const notice = status === 'wrong_password'
    ? 'Wrong password. Try again.'
    : status === 'not_found'
    ? "The pod can't find that network. It needs 2.4 GHz."
    : status === 'failed'
    ? "Didn't connect. Try again."
    : status === 'wrong_code'
      ? "Wrong code. Check the pod's screen."
      : status === 'no_ssid'
        ? 'Choose a network.'
        : status === 'error'
          ? 'Lost the pod. Try again.'
          : '';

  const busy = status === 'connecting' || status === 'starting' || status === 'idle'
    || (!isConnected && isScanning);
  const heroColor = status === 'locked' || status === 'busy' || (!isConnected && !isScanning)
    ? Palette.warning
    : Palette.hue;

  return (
    <KeyboardAvoidingView style={{ flex: 1 }} behavior={Platform.OS === 'ios' ? 'padding' : undefined}>
      <ScrollView
        style={styles.container}
        contentContainerStyle={{ paddingTop: insets.top + 8, paddingBottom: insets.bottom + 40 }}
        keyboardShouldPersistTaps="handled"
        showsVerticalScrollIndicator={false}
      >
        <View style={styles.gutter}>
          <View style={styles.topRow}>
            <TouchableOpacity
              style={styles.backBtn}
              onPress={choice && !full ? () => setChoice(null) : back}
              activeOpacity={0.7}
              accessibilityLabel="Back"
            >
              <FontAwesome5 name="arrow-left" size={16} color={Palette.hue} />
            </TouchableOpacity>
            <Text style={styles.kicker}>SET UP WI-FI</Text>
            <View style={styles.backBtn} />
          </View>

          {full ? (
            // Ett läge i taget, som statussidan: lådan i sitt sken, ordet,
            // en rad, och knappen om det finns något att göra.
            <View style={styles.hero}>
              <PodInGlow color={heroColor} />
              <Text style={[styles.word, { color: heroColor }]}>{full.word}</Text>
              {!!full.line && <Text style={styles.line}>{full.line}</Text>}
              {busy && <ActivityIndicator color={Palette.hue} style={styles.spinner} />}
              {full.action && (
                <TouchableOpacity
                  style={[styles.btn, styles.btnFull]}
                  onPress={full.action.onPress}
                  activeOpacity={0.8}
                  accessibilityRole="button"
                >
                  <Text style={styles.btnText}>{full.action.label}</Text>
                </TouchableOpacity>
              )}
            </View>
          ) : !choice ? (
            <>
              <View style={styles.head}>
                <PodInGlow color={Palette.hue} scale={0.5} />
                <Text style={styles.headWord}>CHOOSE A NETWORK</Text>
                <Text style={styles.line}>The Wi-Fi at home, 2.4 GHz.</Text>
              </View>
              <NetworkList
                styles={styles}
                Palette={Palette}
                networks={wifiSetup.networks}
                scanning={wifiSetup.scanning}
                onPick={n => { setChoice({ ssid: n.ssid, open: n.open, other: false }); setPassword(''); }}
                onOther={() => { setChoice({ ssid: '', open: false, other: true }); setPassword(''); }}
              />
              {!wifiSetup.scanning && (
                <TouchableOpacity onPress={rescanWifi} style={styles.quiet} accessibilityRole="button">
                  <FontAwesome5 name="redo-alt" size={12} color={Palette.hue} />
                  <Text style={styles.quietText}>Search again</Text>
                </TouchableOpacity>
              )}
              <Text style={styles.small}>
                If the router has a 5G network, pick the other one.
              </Text>
            </>
          ) : (
            <>
              <View style={styles.head}>
                <PodInGlow color={Palette.hue} scale={0.5} />
                <Text style={styles.headWord}>
                  {choice.other ? 'OTHER NETWORK' : 'ENTER PASSWORD'}
                </Text>
              </View>

              {!!notice && (
                <View style={styles.notice}>
                  <FontAwesome5 name="exclamation-circle" size={14} color={Palette.warning} />
                  <Text style={styles.noticeText}>{notice}</Text>
                </View>
              )}

              {choice.other ? (
                <Field styles={styles} label="Network name">
                  <TextInput
                    style={styles.input}
                    value={otherSsid}
                    onChangeText={setOtherSsid}
                    placeholderTextColor={Palette.textTertiary}
                    autoCapitalize="none"
                    autoCorrect={false}
                    autoFocus
                  />
                </Field>
              ) : (
                <TouchableOpacity
                  style={styles.chosenCard}
                  onPress={() => setChoice(null)}
                  activeOpacity={0.7}
                  accessibilityRole="button"
                  accessibilityLabel={`Network ${choice.ssid}. Change`}
                >
                  <View style={styles.rowIcon}>
                    <FontAwesome5 name="wifi" size={13} color={Palette.hue} />
                  </View>
                  <Text style={styles.chosen} numberOfLines={1}>{choice.ssid}</Text>
                  <Text style={styles.change}>Change</Text>
                </TouchableOpacity>
              )}

              {needsPassword && (
                <Field styles={styles} label="Password">
                  <View style={styles.inputRow}>
                    <TextInput
                      style={[styles.input, styles.inputBare]}
                      value={password}
                      onChangeText={setPassword}
                      secureTextEntry={!showPassword}
                      autoCapitalize="none"
                      autoCorrect={false}
                      autoComplete="off"
                      textContentType="password"
                      autoFocus={!choice.other}
                    />
                    <TouchableOpacity
                      onPress={() => setShowPassword(v => !v)}
                      style={styles.showBtn}
                      accessibilityRole="button"
                    >
                      <Text style={styles.showText}>{showPassword ? 'HIDE' : 'SHOW'}</Text>
                    </TouchableOpacity>
                  </View>
                </Field>
              )}

              <Field styles={styles} label="Code on the pod's screen">
                <TextInput
                  style={[styles.input, styles.codeInput]}
                  value={code}
                  onChangeText={t => setCode(t.replace(/\D/g, '').slice(0, WIFI_CODE_LENGTH))}
                  keyboardType="number-pad"
                  textContentType="oneTimeCode"
                  maxLength={WIFI_CODE_LENGTH}
                  placeholder="000000"
                  placeholderTextColor={Palette.textTertiary}
                />
              </Field>

              <TouchableOpacity
                style={[styles.btn, !canJoin && styles.btnOff]}
                onPress={onJoin}
                disabled={!canJoin}
                activeOpacity={0.8}
                accessibilityRole="button"
              >
                <Text style={styles.btnText}>Connect</Text>
              </TouchableOpacity>
            </>
          )}
        </View>
      </ScrollView>
    </KeyboardAvoidingView>
  );
}

function NetworkList({
  styles,
  Palette,
  networks,
  scanning,
  onPick,
  onOther,
}: {
  styles: ReturnType<typeof makeStyles>;
  Palette: AppPalette;
  networks: WifiNetwork[];
  scanning: boolean;
  onPick: (n: WifiNetwork) => void;
  onOther: () => void;
}) {
  return (
    <View style={styles.panel}>
      {networks.map(n => (
        <TouchableOpacity
          key={n.ssid}
          style={[styles.row, styles.rowDivider]}
          onPress={() => onPick(n)}
          activeOpacity={0.7}
          accessibilityRole="button"
          accessibilityLabel={`${n.ssid}${n.open ? ', open' : ''}`}
        >
          {/* Svag signal tonas ner: lådan når den kanske inte stadigt. */}
          <View style={[styles.rowIcon, n.rssi <= -75 && styles.rowIconWeak]}>
            <FontAwesome5 name="wifi" size={13} color={n.rssi > -75 ? Palette.hue : Palette.textTertiary} />
          </View>
          <Text style={styles.rowText} numberOfLines={1}>{n.ssid}</Text>
          {!n.open && <FontAwesome5 name="lock" size={11} color={Palette.textTertiary} />}
          <FontAwesome5 name="chevron-right" size={11} color={Palette.textTertiary} />
        </TouchableOpacity>
      ))}
      {scanning && (
        <View style={[styles.row, styles.rowDivider]}>
          <View style={styles.rowIcon}>
            <ActivityIndicator size="small" color={Palette.hue} />
          </View>
          <Text style={[styles.rowText, { color: Palette.textSecondary }]}>Searching…</Text>
        </View>
      )}
      <TouchableOpacity style={styles.row} onPress={onOther} activeOpacity={0.7} accessibilityRole="button">
        <View style={[styles.rowIcon, styles.rowIconWeak]}>
          <FontAwesome5 name="pen" size={11} color={Palette.textSecondary} />
        </View>
        <Text style={[styles.rowText, { color: Palette.textSecondary }]}>Other network</Text>
        <FontAwesome5 name="chevron-right" size={11} color={Palette.textTertiary} />
      </TouchableOpacity>
    </View>
  );
}

function Field({
  styles,
  label,
  children,
}: {
  styles: ReturnType<typeof makeStyles>;
  label: string;
  children: React.ReactNode;
}) {
  return (
    <View style={styles.field}>
      <Text style={styles.label}>{label}</Text>
      {children}
    </View>
  );
}

const makeStyles = (Palette: AppPalette) => StyleSheet.create({
  container: { flex: 1, backgroundColor: 'transparent' },
  gutter: { paddingHorizontal: Spacing.xl },
  // Samma topprad, hero och panel som statussidan (app/pod-network.tsx):
  // de två sidorna är samma ställe, ett steg in.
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
  spinner: { marginTop: Spacing.xl },

  head: { alignItems: 'center', marginTop: 4 },
  headWord: {
    fontSize: 22, lineHeight: 26, fontWeight: '900', letterSpacing: -0.2,
    textAlign: 'center', color: Palette.textPrimary,
  },

  notice: {
    flexDirection: 'row', alignItems: 'center', gap: Spacing.sm,
    marginTop: Spacing.xl, paddingVertical: 12, paddingHorizontal: Spacing.lg,
    borderRadius: Radius.lg, backgroundColor: Palette.ink06,
  },
  noticeText: { flex: 1, fontSize: 15, lineHeight: 21, fontWeight: '600', color: Palette.warning },
  small: {
    fontSize: 13, lineHeight: 19, color: Palette.textTertiary,
    textAlign: 'center', marginTop: Spacing.md,
  },

  panel: {
    marginTop: 28, backgroundColor: Palette.surface, borderRadius: Radius.xl,
    borderWidth: 1, borderColor: Palette.ink08, paddingHorizontal: Spacing.lg,
  },
  row: { flexDirection: 'row', alignItems: 'center', gap: Spacing.md, paddingVertical: 14 },
  rowDivider: { borderBottomWidth: 1, borderBottomColor: Palette.ink08 },
  rowIcon: {
    width: 32, height: 32, borderRadius: 16, backgroundColor: Palette.hueTint,
    alignItems: 'center', justifyContent: 'center',
  },
  rowIconWeak: { backgroundColor: Palette.ink06 },
  rowText: { flex: 1, fontSize: 16, color: Palette.textPrimary },
  quiet: {
    flexDirection: 'row', alignItems: 'center', gap: Spacing.sm,
    alignSelf: 'center', paddingVertical: 12, marginTop: Spacing.md,
  },
  quietText: { fontSize: 15, fontWeight: '600', color: Palette.hue },

  chosenCard: {
    flexDirection: 'row', alignItems: 'center', gap: Spacing.md,
    marginTop: 28, paddingVertical: 12, paddingHorizontal: Spacing.lg,
    backgroundColor: Palette.surface, borderRadius: Radius.xl,
    borderWidth: 1, borderColor: Palette.ink08,
  },
  chosen: { flex: 1, fontSize: 16, fontWeight: '600', color: Palette.textPrimary },
  change: { fontSize: 14, fontWeight: '600', color: Palette.hue },
  field: { marginTop: Spacing.xl },
  label: { ...Palette.eyebrow, marginBottom: Spacing.sm },
  inputRow: {
    flexDirection: 'row', alignItems: 'center',
    backgroundColor: Palette.surface, borderRadius: Radius.md,
    borderWidth: 1, borderColor: Palette.surfaceBorder,
  },
  input: {
    paddingVertical: 15, paddingHorizontal: 14, fontSize: 16, color: Palette.textPrimary,
    backgroundColor: Palette.surface, borderRadius: Radius.md,
    borderWidth: 1, borderColor: Palette.surfaceBorder,
  },
  // Inne i inputRow, som redan har ytan och kanten.
  inputBare: { flex: 1, borderWidth: 0, backgroundColor: 'transparent' },
  codeInput: { fontSize: 24, fontWeight: '700', letterSpacing: 6, textAlign: 'center' },
  showBtn: { paddingHorizontal: 14, paddingVertical: 12 },
  showText: { fontSize: 12, fontWeight: '900', letterSpacing: 1, color: Palette.hue },
  btn: {
    marginTop: 36, backgroundColor: Palette.accent, borderRadius: Radius.pill,
    paddingVertical: 15, alignItems: 'center',
  },
  btnFull: { alignSelf: 'stretch', marginTop: 32 },
  btnOff: { opacity: 0.4 },
  btnText: { fontSize: 15, fontWeight: '600', color: Palette.onAccent },
});
