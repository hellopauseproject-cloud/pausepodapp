import { useEffect, useMemo, useState } from 'react';
import {
  ActivityIndicator, KeyboardAvoidingView, Modal, Platform, Pressable, StyleSheet, Text, TextInput,
  TouchableOpacity, View,
} from 'react-native';
import { useSafeAreaInsets } from 'react-native-safe-area-context';
import { AppPalette, Radius, Spacing } from '../constants/appTheme';
import { usePalette } from '../contexts/ThemeContext';
import { track } from '../lib/analytics';
import { BOX_NAME_MAX, type MyBox, renameBox } from '../lib/boxes';

/**
 * Byt lådans namn (supabase/box_names.sql). Ett ark nerifrån, öppnat från
 * Pod-raden på *Pod and Wi-Fi* och från pennan vid lådan i Settings. Tomt
 * ger tillbaka förvalet (*PausePod*). Arket tillhör rummet det öppnas från,
 * som alla modaler.
 */
export function BoxNameSheet({
  visible, box, from, onClose, onSaved,
}: {
  visible: boolean;
  box: MyBox;
  /** Var arket öppnades, för händelseloggen. */
  from: string;
  onClose: () => void;
  onSaved: (name: string) => void;
}) {
  const Palette = usePalette();
  const styles = useMemo(() => makeStyles(Palette), [Palette]);
  const insets = useSafeAreaInsets();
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
    track('pod_named', { from });
    onSaved(res.name);
  };

  return (
    <Modal visible={visible} transparent animationType="fade" onRequestClose={onClose}>
      <KeyboardAvoidingView style={{ flex: 1 }} behavior={Platform.OS === 'ios' ? 'padding' : undefined}>
        <Pressable style={styles.scrim} onPress={onClose} accessibilityLabel="Close" />
        <View style={[styles.sheet, { paddingBottom: Math.max(insets.bottom, 16) + Spacing.xl }]}>
          <Text style={styles.title}>Name your Pod</Text>
          <TextInput
            style={styles.input}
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
          {!!error && <Text style={styles.error}>{error}</Text>}
          <TouchableOpacity
            style={[styles.btn, busy && { opacity: 0.6 }]}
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

const makeStyles = (Palette: AppPalette) => StyleSheet.create({
  scrim: { ...StyleSheet.absoluteFillObject, backgroundColor: Palette.scrim },
  sheet: {
    marginTop: 'auto', backgroundColor: Palette.modalSurface,
    borderTopLeftRadius: Radius.xl, borderTopRightRadius: Radius.xl,
    borderWidth: 1, borderColor: Palette.modalBorder,
    padding: Spacing.xl, gap: Spacing.md,
  },
  title: { fontSize: 20, fontWeight: '800', color: Palette.textPrimary },
  input: {
    backgroundColor: Palette.surface, borderRadius: Radius.md, borderWidth: 1, borderColor: Palette.ink08,
    paddingVertical: 14, paddingHorizontal: 16, fontSize: 18, color: Palette.textPrimary,
  },
  error: { fontSize: 14, color: Palette.danger },
  btn: {
    marginTop: 4, backgroundColor: Palette.accent, borderRadius: Radius.pill,
    paddingVertical: 15, alignItems: 'center',
  },
  btnText: { color: Palette.onAccent, fontSize: 16, fontWeight: '700' },
});
