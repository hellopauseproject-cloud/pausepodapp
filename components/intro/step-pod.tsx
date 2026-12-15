import { router, useFocusEffect } from 'expo-router';
import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { StyleSheet, Text, useWindowDimensions, View } from 'react-native';
import { AppPalette, Spacing } from '../../constants/appTheme';
import { track } from '../../lib/analytics';
import { PodBoxStage, PodStageState } from '../pod-box-stage';
import { IntroStep, useIntroStyles } from './intro-chrome';

/**
 * Lådan i introduktionen (december 2026, på begäran). Ersätter v7:s
 * step-box.tsx, som beskrev tummarna och ligger kvar oanvänd.
 *
 * Lådan är den enda delen av produkten som inte finns i telefonen, och den
 * som inte vet att den finns hittar aldrig dit. Steget säger därför bara
 * tre saker — taggen, locket, och att pausen sparas av sig själv — medan
 * samma ritade låda som på lådsidan (app/pod.tsx) spelar ritualen i en
 * slinga. Lådan hälsar med namnet från namnsteget.
 *
 * *Set it up* öppnar *Pod and Wi-Fi* (app/pod-network.tsx) ovanpå
 * introduktionen — där hittar appen lådan över Bluetooth och ställer in
 * dess WiFi, vilket är det första en ny låda behöver. Inte lådsidans
 * animerade inställning: den visar hur, men gör ingenting. Tillbaka därifrån
 * står man kvar här med *Next →*. *Not yet* går vidare.
 * Visas bara när lådan är ute (`POD_LIVE` i lib/podLaunch.ts).
 */

const START: PodStageState = { lid: 0, phone: 'away', screen: 'logo', zoom: 'none', side: 'tag', sticker: true, app: 'none' };

// Ritualen: lock av, telefonen in (HI), lock på (bocken, pausen), lock av,
// telefonen ut, lock på. Samma lägen som *How it works* på lådsidan.
const LOOP: { ms: number; set: Partial<PodStageState> }[] = [
  { ms: 1100, set: START },
  { ms: 900, set: { lid: 1 } },
  { ms: 1000, set: { lid: 2 } },
  { ms: 1100, set: { phone: 'hover' } },
  { ms: 1000, set: { side: 'screen' } },
  { ms: 1200, set: { phone: 'in' } },
  { ms: 1100, set: { screen: 'checking' } },
  { ms: 2200, set: { screen: 'hello' } },
  { ms: 1600, set: { lid: 0 } },
  { ms: 1300, set: { screen: 'check' } },
  { ms: 2800, set: { screen: 'active' } },
  { ms: 900, set: { lid: 1, screen: 'hold' } },
  { ms: 1100, set: { lid: 2 } },
  { ms: 1200, set: { phone: 'hover', screen: 'done' } },
  { ms: 1300, set: { phone: 'away', side: 'tag' } },
  { ms: 1500, set: { lid: 0, screen: 'logo' } },
];

const LINES = [
  { n: '1', text: 'A tag on your phone.' },
  { n: '2', text: 'Phone in, lid on.' },
  { n: '3', text: 'The pause saves itself.' },
];

export function StepPod({ name, onNext, onBack }: { name: string; onNext: () => void; onBack: () => void }) {
  const { Palette } = useIntroStyles();
  const local = useMemo(() => makeStyles(Palette), [Palette]);
  const { width } = useWindowDimensions();
  const stageWidth = Math.min(width - Spacing.xl * 2, 340);

  const [stage, setStage] = useState<PodStageState>(START);
  const frame = useRef(0);
  useEffect(() => {
    let timer: ReturnType<typeof setTimeout>;
    const tick = () => {
      const f = LOOP[frame.current];
      setStage(s => ({ ...s, ...f.set }));
      frame.current = (frame.current + 1) % LOOP.length;
      timer = setTimeout(tick, f.ms);
    };
    tick();
    return () => clearTimeout(timer);
  }, []);

  // Har man öppnat inställningen och kommit tillbaka är steget gjort.
  const [visitedSetup, setVisitedSetup] = useState(false);
  const leftForSetup = useRef(false);
  useFocusEffect(useCallback(() => {
    if (leftForSetup.current) setVisitedSetup(true);
  }, []));

  const openSetup = () => {
    track('intro_pod_setup_opened');
    leftForSetup.current = true;
    router.push('/pod-network' as never);
  };

  return (
    <IntroStep
      title={'Got a\nPausePod?'}
      titleSmall
      subtitle="Your phone gets its own place."
      primaryLabel={visitedSetup ? 'Next →' : 'Set it up'}
      onPrimary={visitedSetup ? onNext : openSetup}
      secondaryLabel={visitedSetup ? undefined : 'Not yet'}
      onSecondary={visitedSetup ? undefined : () => { track('intro_pod_skipped'); onNext(); }}
      onBack={onBack}
    >
      <View style={{ width: stageWidth }}>
        <PodBoxStage width={stageWidth} state={stage} name={name.trim() || 'you'} />
      </View>
      <View style={local.lines}>
        {LINES.map(l => (
          <View key={l.n} style={local.line}>
            <Text style={local.n}>{l.n}</Text>
            <Text style={local.text}>{l.text}</Text>
          </View>
        ))}
      </View>
    </IntroStep>
  );
}

const makeStyles = (Palette: AppPalette) => StyleSheet.create({
  lines: { gap: Spacing.sm, marginTop: Spacing.md, alignSelf: 'stretch', paddingHorizontal: Spacing.lg },
  line: { flexDirection: 'row', alignItems: 'baseline', gap: Spacing.md },
  n: { fontSize: 14, fontWeight: '900', color: Palette.hue, width: 16 },
  text: { fontSize: 16, lineHeight: 22, color: Palette.textPrimary },
});
