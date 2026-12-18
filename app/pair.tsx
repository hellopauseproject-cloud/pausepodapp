import { FontAwesome5 } from '@expo/vector-icons';
import * as Haptics from 'expo-haptics';
import { router, useLocalSearchParams } from 'expo-router';
import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import {
  ActivityIndicator,
  Keyboard,
  Platform,
  ScrollView,
  StyleSheet,
  Text,
  TextInput,
  TouchableOpacity,
  useWindowDimensions,
  View,
} from 'react-native';
import { useSafeAreaInsets } from 'react-native-safe-area-context';
import { PauseButtonFace } from '../components/pause-button-face';
import { PauseTagBadge } from '../components/pause-tag-badge';
import { PodBoxStage, type PodStageState } from '../components/pod-box-stage';
import { roomShell, ScreenBackground } from '../components/screen-background';
import { AppPalette, Radius, Spacing } from '../constants/appTheme';
import { useAuth } from '../contexts/AuthContext';
import { RoomProvider, usePalette } from '../contexts/ThemeContext';
import { track } from '../lib/analytics';
import { BOX_NAME_MAX, fetchMyBoxes, type MyBox, renameBox } from '../lib/boxes';
import { supabase } from '../lib/supabase';
import {
  claimTagPairing,
  normalizePairCode,
  PAIR_ERROR_TEXT,
  type PairError,
  previewTagPairing,
  setPendingPairCode,
} from '../lib/tagPairing';

/**
 * Koppla en Pause-tagg till kontot.
 *
 * Nås på två sätt: QR-koden på lådan (`pauseapp://pair?code=ABC123`, via
 * joinpausepod.com/pair) och raden *Register a Pause tag* i Settings, där man
 * knappar in koden som står under QR-koden. Samma skärm, med eller utan kod.
 *
 * Skärmen frågar först (`preview`) och kopplar först efter ett ja, så att en
 * skannad kod aldrig gör något man inte sett.
 *
 * Frågan gäller **taggen**, inte telefonen. Den hette *Is this your phone?*,
 * men man håller redan telefonen man skannade med, så frågan gick inte att
 * förstå. Nu ger skanningen ett kvitto — en haptik och taggen som poppar fram
 * (`PauseTagBadge`) — och raden säger vad ett ja leder till: lådan säger
 * *HI, <NAMN>* med användarnamnet, samma som lådan själv visar.
 */
export default function PairRoom() {
  return (
    <RoomProvider room="pause">
      <View style={roomShell}>
        <ScreenBackground room="pause" />
        <PairScreen />
      </View>
    </RoomProvider>
  );
}

type Step =
  | { kind: 'enter' }
  | { kind: 'checking' }
  | { kind: 'confirm'; boxName: string }
  | { kind: 'claiming'; boxName: string }
  | { kind: 'done'; alreadyYours: boolean }
  | { kind: 'error'; error: PairError };

function PairScreen() {
  const Palette = usePalette();
  const styles = useMemo(() => makeStyles(Palette), [Palette]);
  const insets = useSafeAreaInsets();
  const { width: windowWidth, height: windowHeight } = useWindowDimensions();
  // Scenen tar det som blir över av höjden: sidan rullar inte, och rubriken,
  // stegen, fältet och knappen behöver ~470 punkter. Scenen är 0,83 så hög
  // som bred (VIEW_H / VIEW_W i lib/podBoxArt.ts).
  const stageWidth = Math.max(180, Math.min(windowWidth - Spacing.xl * 2, 300, (windowHeight - 470) / 0.83));
  const { user, loading } = useAuth();
  const params = useLocalSearchParams<{ code?: string }>();
  const linkCode = normalizePairCode(typeof params.code === 'string' ? params.code : '');

  const [code, setCode] = useState(linkCode);
  const [step, setStep] = useState<Step>(linkCode ? { kind: 'checking' } : { kind: 'enter' });
  const [name, setName] = useState<string | null>(null);

  // Samma namn som lådan säger hi med (`profiles.username`), som på app/pod.tsx.
  useEffect(() => {
    if (!user) return;
    let alive = true;
    supabase.from('profiles').select('username').eq('id', user.id).maybeSingle()
      .then(({ data }) => { if (alive && data?.username) setName(data.username); });
    return () => { alive = false; };
  }, [user]);
  const hi = name ? `HI, ${name.toUpperCase()}` : 'hi';

  // Utloggad: parkera koden, grinden i _layout tar upp den efter inloggningen.
  useEffect(() => {
    if (loading || user || !linkCode) return;
    setPendingPairCode(linkCode).then(() => router.replace('/auth/login' as never));
  }, [loading, user, linkCode]);

  const check = useCallback(async (value: string) => {
    const c = normalizePairCode(value);
    if (c.length < 6) return;
    setStep({ kind: 'checking' });
    const res = await previewTagPairing(c);
    Haptics.notificationAsync(
      res.ok ? Haptics.NotificationFeedbackType.Success : Haptics.NotificationFeedbackType.Error,
    ).catch(() => {});
    setStep(res.ok ? { kind: 'confirm', boxName: res.boxName } : { kind: 'error', error: res.error });
  }, []);

  useEffect(() => {
    if (!loading && user && linkCode) check(linkCode);
  }, [loading, user, linkCode, check]);

  const confirm = async () => {
    if (step.kind !== 'confirm') return;
    setStep({ kind: 'claiming', boxName: step.boxName });
    const res = await claimTagPairing(normalizePairCode(code));
    if (res.ok) {
      track('pause_tag_paired', { already_yours: res.alreadyYours });
      Haptics.notificationAsync(Haptics.NotificationFeedbackType.Success).catch(() => {});
      setStep({ kind: 'done', alreadyYours: res.alreadyYours });
      // Lådan man just parade är den senast rörda. Heter den fortfarande
      // förvalet frågar kvittot efter ett namn — en gång, sedan ändras det
      // på *Pod and Wi-Fi*.
      fetchMyBoxes().then(boxes => {
        const b = boxes?.[0];
        if (b && !b.named) setUnnamedBox(b);
      });
    } else {
      setStep({ kind: 'error', error: res.error });
    }
  };

  const [unnamedBox, setUnnamedBox] = useState<MyBox | null>(null);
  const [boxName, setBoxName] = useState('');
  const [savingName, setSavingName] = useState(false);
  const [nameError, setNameError] = useState<string | null>(null);

  const finishDone = async () => {
    const typed = boxName.trim();
    if (unnamedBox && typed) {
      setSavingName(true);
      setNameError(null);
      const res = await renameBox(unnamedBox.id, typed);
      setSavingName(false);
      if (!res.ok) { setNameError(res.message); return; }
      track('pod_named', { from: 'pair' });
    }
    // Tillbaka dit man kom ifrån: *Pod and Wi-Fi* (också inifrån
    // introduktionen, som annars hade kastats ut) eller Settings. Bara en
    // skannad kod utan något bakom landar på Hem.
    leave();
  };

  const leave = () => {
    if (router.canGoBack()) router.back();
    else router.replace('/(tabs)' as never);
  };

  // Sidan står still tills tangentbordet kommer upp; då får den rulla, med
  // tangentbordets höjd som luft nertill, och rullar ner så att fältet och
  // knappen står ovanför tangenterna. KeyboardAvoidingView räckte inte: med
  // `edgeToEdgeEnabled` gör den ingenting på Android, och på iOS krympte den
  // bara en sida som inte rullar, så fältet låg kvar under tangenterna.
  // Samma höjd ur `Keyboard`-händelserna som circle-chat.tsx.
  const scrollRef = useRef<ScrollView>(null);
  const [keyboardHeight, setKeyboardHeight] = useState(0);
  useEffect(() => {
    const showEvt = Platform.OS === 'ios' ? 'keyboardWillShow' : 'keyboardDidShow';
    const hideEvt = Platform.OS === 'ios' ? 'keyboardWillHide' : 'keyboardDidHide';
    const show = Keyboard.addListener(showEvt, e => setKeyboardHeight(e.endCoordinates.height));
    const hide = Keyboard.addListener(hideEvt, () => setKeyboardHeight(0));
    return () => { show.remove(); hide.remove(); };
  }, []);
  useEffect(() => {
    if (keyboardHeight <= 0) return;
    const t = setTimeout(() => scrollRef.current?.scrollToEnd({ animated: true }), 60);
    return () => clearTimeout(t);
  }, [keyboardHeight]);
  const keyboardPad = keyboardHeight > 0
    ? keyboardHeight + 16 + (Platform.OS === 'android' ? insets.bottom : 0)
    : 0;

  return (
    <ScrollView
      ref={scrollRef}
      style={{ flex: 1 }}
      contentContainerStyle={[
        styles.container,
        { paddingTop: Math.max(70, insets.top + 8), paddingBottom: keyboardPad },
      ]}
      scrollEnabled={keyboardHeight > 0}
      keyboardShouldPersistTaps="handled"
      keyboardDismissMode="on-drag"
      showsVerticalScrollIndicator={false}
    >
        <TouchableOpacity
          style={styles.backBtn}
          onPress={leave}
          activeOpacity={0.7}
          accessibilityRole="button"
          accessibilityLabel="Back"
        >
          <FontAwesome5 name="arrow-left" size={16} color={Palette.accent} />
        </TouchableOpacity>

        {step.kind === 'enter' && (
          <View style={styles.block}>
            <Text style={styles.title}>Register your tag.</Text>
            {/* Lådan visar vägen fram till koden — samma scen som *How it
                works* på lådsidan: dekalen på, telefonen vänd och ner i
                lådan, och koden på lådans skärm. Sedan stegen i ord. Fältet
                tar inte fokus själv: tangentbordet hade dolt scenen. */}
            <View style={styles.stageWrap}>
              <PairStage width={stageWidth} name={name ?? 'you'} />
            </View>
            <View style={styles.steps}>
              {PAIR_STEPS.map((text, i) => (
                <View key={i} style={styles.stepRow}>
                  <Text style={styles.stepN}>{i + 1}</Text>
                  <Text style={styles.stepText}>{text}</Text>
                </View>
              ))}
            </View>
            <TextInput
              style={styles.codeInput}
              value={code}
              onChangeText={t => setCode(normalizePairCode(t))}
              placeholder="ABC123"
              placeholderTextColor={Palette.textTertiary}
              autoCapitalize="characters"
              autoCorrect={false}
              maxLength={10}
              returnKeyType="go"
              onSubmitEditing={() => check(code)}
              accessibilityLabel="Code from the Pod's screen"
            />
            <PrimaryButton
              label="NEXT"
              disabled={normalizePairCode(code).length < 6}
              onPress={() => check(code)}
              styles={styles}
            />
          </View>
        )}

        {step.kind === 'checking' && (
          <View style={styles.center}>
            <ActivityIndicator color={Palette.accent} />
          </View>
        )}

        {(step.kind === 'confirm' || step.kind === 'claiming') && (
          <View style={styles.block}>
            <View style={styles.badge}>
              <PauseTagBadge checked={false} />
            </View>
            <Text style={[styles.title, styles.centered]}>Tag found.</Text>
            <Text style={[styles.subtitle, styles.centered]}>
              Tag registered in {step.boxName}. Is it yours? 
            </Text>
            <PrimaryButton
              label="IT'S MY PHONE"
              pauseFace
              busy={step.kind === 'claiming'}
              onPress={confirm}
              styles={styles}
            />
            <TouchableOpacity onPress={leave} style={styles.secondary} disabled={step.kind === 'claiming'}>
              <Text style={styles.secondaryText}>Not mine</Text>
            </TouchableOpacity>
          </View>
        )}

        {step.kind === 'done' && (
          <View style={styles.block}>
            <View style={styles.badge}>
              <PauseTagBadge checked />
            </View>
            <Text style={[styles.title, styles.centered]}>
              {step.alreadyYours ? 'Already yours.' : "It's yours."}
            </Text>
            <Text style={[styles.subtitle, styles.centered]}>
              Put your phone back in the box. It will say {hi}.
            </Text>
            {unnamedBox && (
              <>
                <Text style={styles.nameLabel}>NAME YOUR POD</Text>
                <TextInput
                  style={styles.nameInput}
                  value={boxName}
                  onChangeText={t => setBoxName(t.slice(0, BOX_NAME_MAX))}
                  placeholder="Kitchen, Bedroom…"
                  placeholderTextColor={Palette.textTertiary}
                  autoCapitalize="words"
                  maxLength={BOX_NAME_MAX}
                  returnKeyType="done"
                  onSubmitEditing={finishDone}
                  accessibilityLabel="Name your Pod"
                />
                {!!nameError && <Text style={styles.nameError}>{nameError}</Text>}
              </>
            )}
            <PrimaryButton label="DONE" busy={savingName} onPress={finishDone} styles={styles} />
          </View>
        )}

        {step.kind === 'error' && (
          <View style={styles.block}>
            <Text style={styles.title}>Didn&apos;t work.</Text>
            <Text style={styles.subtitle}>{PAIR_ERROR_TEXT[step.error]}</Text>
            <PrimaryButton
              label="ENTER CODE"
              onPress={() => {
                setCode('');
                setStep({ kind: 'enter' });
              }}
              styles={styles}
            />
          </View>
        )}
    </ScrollView>
  );
}

/** Stegen fram till koden, i den ordning scenen visar dem. */
const PAIR_STEPS = [
  'Stick the tag on the back of your phone, near the bottom.',
  'Put the phone in the Pod, tag down.',
  'Type the code the Pod shows.',
];

// Scenen i en slinga: lådan öppen, telefonen hålls ovanför med ryggen upp,
// dekalen klistras på, telefonen vänds och läggs i, lådan läser taggen och
// visar koden. Samma lägen som *Tag on, phone in* i app/pod.tsx.
const PAIR_START: PodStageState = { lid: 2, phone: 'away', screen: 'logo', zoom: 'none', side: 'tag', sticker: false, app: 'none' };
const PAIR_LOOP: { ms: number; set: Partial<PodStageState> }[] = [
  { ms: 900, set: PAIR_START },
  { ms: 1300, set: { phone: 'hover' } },
  { ms: 1600, set: { zoom: 'phone' } },
  { ms: 2400, set: { sticker: true } },
  { ms: 1000, set: { zoom: 'none' } },
  { ms: 1100, set: { side: 'screen' } },
  { ms: 1300, set: { phone: 'in' } },
  { ms: 1300, set: { screen: 'checking' } },
  { ms: 4200, set: { screen: 'pair' } },
  { ms: 1100, set: { phone: 'away', screen: 'logo' } },
];

function PairStage({ width, name }: { width: number; name: string }) {
  const [stage, setStage] = useState<PodStageState>(PAIR_START);
  const frame = useRef(0);
  useEffect(() => {
    let timer: ReturnType<typeof setTimeout>;
    const tick = () => {
      const f = PAIR_LOOP[frame.current];
      setStage(s => ({ ...s, ...f.set }));
      frame.current = (frame.current + 1) % PAIR_LOOP.length;
      timer = setTimeout(tick, f.ms);
    };
    tick();
    return () => clearTimeout(timer);
  }, []);
  return <PodBoxStage width={width} state={stage} name={name} />;
}

function PrimaryButton({
  label,
  onPress,
  disabled,
  busy,
  pauseFace,
  styles,
}: {
  label: string;
  onPress: () => void;
  disabled?: boolean;
  busy?: boolean;
  /** PAUSE-knappens material från Hem i stället för platt accent. */
  pauseFace?: boolean;
  styles: ReturnType<typeof makeStyles>;
}) {
  const Palette = usePalette();
  return (
    <TouchableOpacity
      style={[styles.primary, (disabled || busy) && styles.primaryDisabled]}
      onPress={onPress}
      disabled={disabled || busy}
      activeOpacity={0.85}
      accessibilityRole="button"
    >
      {pauseFace && <PauseButtonFace radius={28} />}
      {busy ? <ActivityIndicator color={Palette.onAccent} /> : <Text style={styles.primaryText}>{label}</Text>}
    </TouchableOpacity>
  );
}

const makeStyles = (Palette: AppPalette) =>
  StyleSheet.create({
    container: {
      flexGrow: 1,
      backgroundColor: 'transparent',
      paddingHorizontal: Spacing.xl,
    },
    backBtn: {
      alignSelf: 'flex-start',
      paddingVertical: 12,
      paddingHorizontal: 12,
      marginBottom: 4,
    },
    center: {
      flex: 1,
      alignItems: 'center',
      justifyContent: 'center',
    },
    block: {
      gap: 12,
    },
    badge: {
      alignSelf: 'center',
      marginBottom: 4,
    },
    centered: {
      textAlign: 'center',
    },
    title: {
      fontSize: 36,
      fontWeight: '800',
      color: Palette.textPrimary,
      letterSpacing: 0.2,
      lineHeight: 44,
    },
    subtitle: {
      fontSize: 15,
      color: Palette.textSecondary,
      letterSpacing: 0.2,
      marginBottom: 12,
    },
    codeInput: {
      backgroundColor: Palette.surface,
      borderRadius: Radius.md,
      borderWidth: 1,
      borderColor: Palette.surfaceBorder,
      paddingVertical: 16,
      paddingHorizontal: 16,
      fontSize: 28,
      fontWeight: '900',
      letterSpacing: 6,
      textAlign: 'center',
      color: Palette.textPrimary,
      marginBottom: 8,
    },
    stageWrap: { alignItems: 'center', marginTop: -8 },
    steps: { gap: 10, marginBottom: 8 },
    stepRow: { flexDirection: 'row', alignItems: 'baseline', gap: 12 },
    stepN: { fontSize: 14, fontWeight: '900', color: Palette.hue, width: 14 },
    stepText: { flex: 1, fontSize: 16, lineHeight: 22, color: Palette.textPrimary },
    nameLabel: {
      fontSize: 12,
      fontWeight: '900',
      letterSpacing: 2.4,
      color: Palette.hue,
      marginTop: 4,
    },
    nameInput: {
      backgroundColor: Palette.surface,
      borderRadius: Radius.md,
      borderWidth: 1,
      borderColor: Palette.surfaceBorder,
      paddingVertical: 14,
      paddingHorizontal: 16,
      fontSize: 18,
      color: Palette.textPrimary,
      marginBottom: 8,
    },
    nameError: {
      fontSize: 14,
      color: Palette.danger,
      marginTop: -4,
    },
    primary: {
      minHeight: 56,
      borderRadius: 999,
      backgroundColor: Palette.accent,
      alignItems: 'center',
      justifyContent: 'center',
      paddingHorizontal: 24,
    },
    primaryDisabled: {
      opacity: 0.45,
    },
    primaryText: {
      color: Palette.onAccent,
      fontSize: 15,
      fontWeight: '900',
      letterSpacing: 1.2,
    },
    secondary: {
      alignSelf: 'center',
      paddingVertical: 14,
      paddingHorizontal: 16,
    },
    secondaryText: {
      color: Palette.textSecondary,
      fontSize: 15,
    },
  });
