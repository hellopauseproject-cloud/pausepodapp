import { supabase } from './supabase';

/**
 * Lådans namn (supabase/box_names.sql). Frågas efter första parningen
 * (app/pair.tsx) och ändras på *Pod and Wi-Fi* (app/pod-network.tsx).
 * Lådan har ingen ägare: alla som registrerat en tagg i den eller pausat i
 * den får döpa om den.
 */

export type MyBox = { id: string; name: string; named: boolean };

export const BOX_NAME_MAX = 24;

/** Ens lådor, senast använd först. `null` = nätet svarade inte. */
export async function fetchMyBoxes(): Promise<MyBox[] | null> {
  const { data, error } = await supabase.rpc('get_my_boxes');
  if (error) return null;
  return ((data as unknown[]) ?? []).map(r => {
    const b = r as Record<string, unknown>;
    return { id: String(b.id), name: String(b.name), named: b.named === true };
  });
}

/** Svarar med det sparade namnet, eller ett fel att visa. */
export async function renameBox(id: string, name: string): Promise<{ ok: true; name: string } | { ok: false; message: string }> {
  const { data, error } = await supabase.rpc('rename_box', { p_box_id: id, p_name: name });
  if (error) return { ok: false, message: error.message || 'Could not save. Try again.' };
  return { ok: true, name: String(data) };
}
