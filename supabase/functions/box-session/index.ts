// box-session: lådan skickar sina egna pauser (NFC-taggen + locket) via WiFi.
// Se PAUSPOST_KONTRAKT.md för formatet och reglerna.
//
// POST, header x-box-id + x-box-key (samma som box-tag).
//
// Start, när pausen börjar:
//   { "event": "start", "tag_uid": "9B3C31CA", "seq": 12,
//     "started_by": "tag" }
//   Lagras i box_session_starts, så att servern vet när pausen började också
//   om lådan dör mitt i den. Skrivs INTE till pause_sessions.
//
// Slut, när pausen är klar (och det som gammal firmware skickar utan event):
//   { "event": "end", "tag_uid": "9B3C31CA", "seq": 12,
//     "duration_ms": 1847000, "completed": true, "ended_ago_ms": 0 }
//   Finns en startnotis används dess tid som started_at, och slutet räknas
//   som start + längd. Annars räknas det baklänges från nu, som förut.
//
// Svar: { status: "saved" | "duplicate" | "unknown_tag" | "invalid" }
//   Alla fyra är lyckade: lådan kan ta bort posten ur kön. Vid 5xx eller
//   nätfel ligger den kvar och skickas om.
//
// Skrivningen sker i record_box_session() och record_box_session_start()
// (supabase/box_sessions_nfc.sql). Deployas med --no-verify-jwt: anroparen
// är lådan och har ingen användar-JWT.

import "jsr:@supabase/functions-js/edge-runtime.d.ts";
import { createClient } from "npm:@supabase/supabase-js@2.45.4";

const admin = createClient(
  Deno.env.get("SUPABASE_URL")!,
  Deno.env.get("SUPABASE_SERVICE_ROLE_KEY")!,
  { auth: { persistSession: false } },
);

function json(body: unknown, status = 200) {
  return new Response(JSON.stringify(body), {
    status,
    headers: { "Content-Type": "application/json" },
  });
}

async function sha256Hex(text: string) {
  const buf = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(text));
  return [...new Uint8Array(buf)].map((b) => b.toString(16).padStart(2, "0")).join("");
}

Deno.serve(async (req) => {
  if (req.method !== "POST") return json({ error: "method_not_allowed" }, 405);

  const boxId = req.headers.get("x-box-id") ?? "";
  const boxKey = req.headers.get("x-box-key") ?? "";
  if (!boxId || !boxKey) return json({ error: "missing_box_credentials" }, 401);

  const { data: box, error: boxError } = await admin
    .from("boxes")
    .select("id, key_hash, active")
    .eq("id", boxId)
    .maybeSingle();
  if (boxError) {
    console.error("box-session: kunde inte läsa boxes", boxError);
    return json({ error: "db_error" }, 500);
  }
  if (!box || !box.active || box.key_hash !== (await sha256Hex(boxKey))) {
    console.warn(`box-session: nekad låda ${boxId}`);
    return json({ error: "invalid_box" }, 401);
  }
  await admin.from("boxes").update({ last_seen_at: new Date().toISOString() }).eq("id", boxId);

  let body: {
    event?: string;
    tag_uid?: string;
    seq?: number;
    duration_ms?: number;
    completed?: boolean;
    ended_ago_ms?: number;
    started_by?: string;
  };
  try {
    body = await req.json();
  } catch {
    return json({ error: "invalid_json" }, 400);
  }

  // Utan event är det ett slut. Gammal firmware skickar inget event.
  const event = (body.event ?? "end").toLowerCase();
  if (event !== "start" && event !== "end") return json({ status: "invalid" });

  const tagUid = (body.tag_uid ?? "").toUpperCase().replace(/[^0-9A-F]/g, "");
  const seq = Number(body.seq);
  if (tagUid.length < 8 || tagUid.length > 20 || !Number.isInteger(seq) || seq <= 0) {
    return json({ status: "invalid" });
  }

  if (event === "start") {
    const startedBy = body.started_by === "app" ? "app" : "tag";
    const { data, error } = await admin.rpc("record_box_session_start", {
      p_box_id: boxId,
      p_tag_uid: tagUid,
      p_seq: seq,
      p_started_by: startedBy,
    });
    if (error) {
      console.error("box-session: record_box_session_start", error);
      return json({ error: "db_error" }, 500);
    }
    console.log(`box-session: ${boxId} seq ${seq} start → ${data?.status}`);
    return json({ status: data?.status ?? "invalid" });
  }

  const durationMs = Number(body.duration_ms);
  if (!Number.isFinite(durationMs) || durationMs <= 0) return json({ status: "invalid" });

  const { data, error } = await admin.rpc("record_box_session", {
    p_box_id: boxId,
    p_tag_uid: tagUid,
    p_seq: seq,
    p_duration_ms: Math.round(durationMs),
    p_completed: body.completed === true,
    p_ended_ago_ms: Math.max(0, Math.round(Number(body.ended_ago_ms) || 0)),
  });
  if (error) {
    console.error("box-session: record_box_session", error);
    return json({ error: "db_error" }, 500);
  }

  console.log(`box-session: ${boxId} seq ${seq} end → ${data?.status}`);
  return json({ status: data?.status ?? "invalid" });
});
