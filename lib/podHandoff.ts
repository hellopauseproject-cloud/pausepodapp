import { supabase } from './supabase';

/**
 * Överlämningen från appens paus till lådan (supabase/box_sessions_nfc.sql).
 *
 * Pausskärmen ([app/pausing.tsx](../app/pausing.tsx)) visar *I'm pausing with
 * my Pod* för den som har en tagg. Trycker man lämnar appen över: dess egen
 * paus sparas inte, och skärmen följer lådans display — PUT PHONE IN POD,
 * CLOSE THE LID när taggen lästs, PAUSING IN YOUR POD när locket stängts.
 *
 * Appen frågar servern och inte lådan över Bluetooth: servern vet att det är
 * just ens egen tagg, och ingen Bluetooth-fråga behövs mitt i pausstarten.
 */

export type PodHandoff = {
  createdAt: number;
  expiresAt: number;
  tagSeenAt: number | null;
  startedAt: number | null;
  endedAt: number | null;
};

const ms = (v: unknown) => (typeof v === 'string' ? new Date(v).getTime() : null);

/** `sharedId`/`role` kopplar lådpausen till en paus tillsammans. */
export async function startPodHandoff(sharedId: string | null, role: 'host' | 'guest' | null): Promise<boolean> {
  const { error } = await supabase.rpc('start_pod_handoff', {
    p_shared_id: sharedId,
    p_role: role,
  });
  if (error) console.log('start_pod_handoff:', error.message);
  return !error;
}

/** Tillbaka till telefonens paus. Har lådan startat gör den ingenting. */
export async function cancelPodHandoff(): Promise<void> {
  const { error } = await supabase.rpc('cancel_pod_handoff');
  if (error) console.log('cancel_pod_handoff:', error.message);
}

/** `null` = ingen rad, eller nätet svarade inte. */
export async function fetchPodHandoff(): Promise<PodHandoff | null> {
  const { data, error } = await supabase.rpc('get_pod_handoff');
  if (error || !data) return null;
  const d = data as Record<string, unknown>;
  return {
    createdAt: ms(d.created_at) ?? 0,
    expiresAt: ms(d.expires_at) ?? 0,
    tagSeenAt: ms(d.tag_seen_at),
    startedAt: ms(d.started_at),
    endedAt: ms(d.ended_at),
  };
}
