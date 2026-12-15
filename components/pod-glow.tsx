import { StyleSheet, View } from 'react-native';
import Svg, { Defs, RadialGradient, Rect, Stop } from 'react-native-svg';
import { PodBoxIcon } from './pod-box-icon';

const W = 260;
const H = 190;

/**
 * Lådan i ett mjukt sken — heron på statussidan (app/pod-network.tsx) och på
 * WiFi-inställningen (app/pod-wifi.tsx). Svg-toning: en platt cirkel läser
 * som en skiva.
 */
export function PodInGlow({ color, scale = 1 }: { color: string; scale?: number }) {
  const w = W * scale;
  const h = H * scale;
  return (
    <View style={{ width: w, height: h, alignItems: 'center', justifyContent: 'center' }}>
      <Svg width={w} height={h} style={StyleSheet.absoluteFill as any} pointerEvents="none">
        <Defs>
          <RadialGradient id="podGlow" cx="50%" cy="55%" rx="50%" ry="50%">
            <Stop offset="0" stopColor={color} stopOpacity={0.34} />
            <Stop offset="0.55" stopColor={color} stopOpacity={0.1} />
            <Stop offset="1" stopColor={color} stopOpacity={0} />
          </RadialGradient>
        </Defs>
        <Rect x={0} y={0} width={w} height={h} fill="url(#podGlow)" />
      </Svg>
      <PodBoxIcon width={150 * scale} />
    </View>
  );
}
