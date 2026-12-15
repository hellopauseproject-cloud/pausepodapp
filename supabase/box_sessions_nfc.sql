-- Lådans egna pauser (NFC-taggen + locket, firmware v8) och överlämningen
-- från appen till lådan. Körs för hand i Supabase SQL-editorn, efter
-- tag_pairing.sql, pause_invites.sql, pausing_flag.sql och global_pause.sql,
-- och FÖRE appen (pausskärmen anropar start_pod_handoff). Idempotent.
--
-- Edge-funktionen `box-session` (supabase/functions/box-session) tar emot
-- lådans `start` och `end` och anropar record_box_session_start() och
-- record_box_session() härifrån. `box-tag` anropar note_pod_tag_seen() när en
-- känd tagg lagts i lådan. Formatet står i
-- firmware/pausepod_firmware_v8/PAUSPOST_KONTRAKT.md.
--
-- Funktionerna låg tidigare bara i databasen (deployade utanför repot). Det
-- här är deras version från december 2026, hämtad därifrån, plus det nya:
--
-- ── Överlämningen (pod_handoffs) ────────────────────────────────────────────
--
-- En paus går bara en väg: antingen i telefonen eller i lådan. Men den som
-- startat en paus i appen — oftast en paus tillsammans, efter en inbjudan —
-- ska kunna lägga telefonen i lådan i stället. Då lämnar appen över:
--
--   1. *I'm pausing with my Pod* på pausskärmen → start_pod_handoff(). Appens
--      egen paus sparas inte.
--   2. Lådan läser taggen och frågar box-tag → note_pod_tag_seen(), och appen
--      (som frågar get_pod_handoff()) säger CLOSE THE LID.
--   3. Locket stängs, startnotisen kommer → record_box_session_start() sätter
--      `started_at`, och appen lämnar pausskärmen.
--   4. Lådans slutpost → record_box_session() sparar raden som en del av den
--      delade pausen (`shared_session_id`, `is_shared`) och stänger
--      inbjudans bokföring.
--
-- **Utan knappen fungerar det ändå** (pod_shared_for nedan): har man gått med
-- i en inbjudan, eller har man en öppen dörr som värd, kopplas en lådpaus som
-- startar då till den delade pausen. Den som släcker telefonen efter *Join*
-- och lägger den i lådan får alltså en paus tillsammans, och appen ser när
-- den öppnas att lådan tagit över (se app/pausing.tsx).
--
-- Appen frågar servern och inte lådan över Bluetooth: servern vet att det är
-- *din* tagg, och ingen Bluetooth-fråga behövs mitt i pausstarten.


-- ── Startnotiserna ──────────────────────────────────────────────────────────

create table if not exists public.box_session_starts (
  box_id      text not null,
  seq         bigint not null,
  tag_uid     text,
  user_id     uuid,
  started_by  text not null default 'tag',
  started_at  timestamptz not null default now(),
  primary key (box_id, seq)
);
-- Den delade pausen som lådpausen kopplades till när den startade.
alter table public.box_session_starts
  add column if not exists shared_id   uuid,
  add column if not exists shared_role text;

-- Bara edge-funktionen (service_role) rör tabellen.
alter table public.box_session_starts enable row level security;
revoke all on public.box_session_starts from anon, authenticated;


-- ── Överlämningen ───────────────────────────────────────────────────────────
--
-- En rad per person: en ny överlämning ersätter den gamla. `expires_at` är
-- hur länge appen väntar på att telefonen ska hamna i lådan.

create table if not exists public.pod_handoffs (
  user_id      uuid primary key references public.profiles(id) on delete cascade,
  shared_id    uuid,
  shared_role  text check (shared_role in ('host', 'guest')),
  created_at   timestamptz not null default now(),
  expires_at   timestamptz not null,
  tag_seen_at  timestamptz,
  started_at   timestamptz,
  ended_at     timestamptz,
  box_id       text,
  box_seq      bigint,
  session_id   uuid
);

alter table public.pod_handoffs enable row level security;
revoke all on public.pod_handoffs from anon, authenticated;

create or replace function public.pod_handoff_window()
returns interval
language sql
immutable
as $$ select interval '15 minutes' $$;


-- Vilken delad paus en lådpaus som börjar vid `p_at` hör till, om någon.
-- Ordningen: en uttrycklig överlämning, sedan en inbjudan man gått med i,
-- sedan en öppen dörr som värd.
create or replace function public.pod_shared_for(p_user uuid, p_at timestamptz)
returns table (shared_id uuid, shared_role text)
language plpgsql
stable
security definer
set search_path = ''
as $$
begin
  return query
    select h.shared_id, h.shared_role
      from public.pod_handoffs h
     where h.user_id = p_user
       and h.shared_id is not null
       and h.created_at <= p_at + interval '1 minute'
       and h.expires_at >= p_at
       and h.ended_at is null;
  if found then return; end if;

  -- Gäst: gått med, inte slutat, och inte för länge sedan.
  return query
    select i.shared_id, 'guest'::text
      from public.pause_invites i
     where i.invitee_id = p_user
       and i.joined_at is not null
       and i.finished_at is null
       and i.joined_at between p_at - public.pause_invite_window() and p_at + interval '1 minute'
     order by i.joined_at desc
     limit 1;
  if found then return; end if;

  -- Värd: dörren står öppen.
  return query
    select i.shared_id, 'host'::text
      from public.pause_invites i
     where i.host_id = p_user
       and i.closed_at is null
       and i.expires_at >= p_at
       and i.created_at <= p_at + interval '1 minute'
     order by i.created_at desc
     limit 1;
end;
$$;

revoke execute on function public.pod_shared_for(uuid, timestamptz) from public, anon, authenticated;


-- Appen: *I'm pausing with my Pod*. Ett shared_id som inte är ens eget
-- (värd, eller gäst som gått med) ignoreras tyst.
create or replace function public.start_pod_handoff(p_shared_id uuid default null, p_role text default null)
returns void
language plpgsql
security definer
set search_path = ''
as $$
declare
  v_me uuid := auth.uid();
  v_shared uuid;
  v_role text;
begin
  if v_me is null then raise exception 'You are not signed in.'; end if;

  if p_shared_id is not null and p_role = 'host' and exists (
    select 1 from public.pause_invites where shared_id = p_shared_id and host_id = v_me
  ) then
    v_shared := p_shared_id; v_role := 'host';
  elsif p_shared_id is not null and p_role = 'guest' and exists (
    select 1 from public.pause_invites
     where shared_id = p_shared_id and invitee_id = v_me and joined_at is not null
  ) then
    v_shared := p_shared_id; v_role := 'guest';
  end if;

  insert into public.pod_handoffs as h (user_id, shared_id, shared_role, created_at, expires_at)
  values (v_me, v_shared, v_role, now(), now() + public.pod_handoff_window())
  on conflict (user_id) do update
     set shared_id = excluded.shared_id,
         shared_role = excluded.shared_role,
         created_at = excluded.created_at,
         expires_at = excluded.expires_at,
         tag_seen_at = null, started_at = null, ended_at = null,
         box_id = null, box_seq = null, session_id = null;
end;
$$;

grant execute on function public.start_pod_handoff(uuid, text) to authenticated;


-- Appen: tillbaka till telefonens paus. Har lådan redan startat är det för
-- sent — då är det lådans paus.
create or replace function public.cancel_pod_handoff()
returns void
language sql
security definer
set search_path = ''
as $$
  delete from public.pod_handoffs
   where user_id = auth.uid() and started_at is null;
$$;

grant execute on function public.cancel_pod_handoff() to authenticated;


-- Appen frågar var lådan är. Bara ens egen rad, och bara tider.
create or replace function public.get_pod_handoff()
returns jsonb
language sql
stable
security definer
set search_path = ''
as $$
  select jsonb_build_object(
           'created_at', h.created_at,
           'expires_at', h.expires_at,
           'tag_seen_at', h.tag_seen_at,
           'started_at', h.started_at,
           'ended_at', h.ended_at)
    from public.pod_handoffs h
   where h.user_id = auth.uid();
$$;

grant execute on function public.get_pod_handoff() to authenticated;


-- box-tag: en känd tagg ligger i lådan. Bara en väntande överlämning rörs.
create or replace function public.note_pod_tag_seen(p_box_id text, p_tag_uid text)
returns void
language sql
security definer
set search_path = ''
as $$
  update public.pod_handoffs h
     set tag_seen_at = now(), box_id = p_box_id
    from public.pause_tags t
   where t.tag_uid = p_tag_uid
     and t.deactivated_at is null
     and h.user_id = t.user_id
     and h.started_at is null
     and h.expires_at > now();
$$;

revoke execute on function public.note_pod_tag_seen(text, text) from public, anon, authenticated;
grant execute on function public.note_pod_tag_seen(text, text) to service_role;


-- ── Start ───────────────────────────────────────────────────────────────────
--
-- Lagras i box_session_starts (inte i pause_sessions: en rad utan längd hade
-- dykt upp i statistiken). Och tre saker som gör pausen synlig medan den
-- pågår: *pausing now*, Global Pause-rummet, och överlämningen.

create or replace function public.record_box_session_start(
  p_box_id text, p_tag_uid text, p_seq bigint, p_started_by text default 'tag'
)
returns jsonb
language plpgsql
security definer
set search_path = ''
as $$
declare
  v_user_id uuid;
  v_box_id  text;
  v_shared  uuid;
  v_role    text;
  v_local   timestamp := now() at time zone 'Europe/Stockholm';
begin
  if p_seq is null or p_seq <= 0 then
    return jsonb_build_object('status', 'invalid');
  end if;

  select t.user_id into v_user_id
    from public.pause_tags t
   where t.tag_uid = p_tag_uid and t.deactivated_at is null
   limit 1;

  if v_user_id is not null then
    select s.shared_id, s.shared_role into v_shared, v_role
      from public.pod_shared_for(v_user_id, now()) s
     limit 1;
  end if;

  insert into public.box_session_starts (box_id, seq, tag_uid, user_id, started_by, shared_id, shared_role)
  values (p_box_id, p_seq, nullif(p_tag_uid, ''), v_user_id, coalesce(p_started_by, 'tag'), v_shared, v_role)
  on conflict (box_id, seq) do nothing
  returning box_id into v_box_id;

  -- En startnotis som kommer två gånger är inget fel: lådan kan ha skickat om.
  if v_box_id is null then
    return jsonb_build_object('status', 'duplicate');
  end if;

  if v_user_id is not null then
    -- *Pausing now* till midnatt i Stockholm, samma regel som appens
    -- `set_pausing_state('running')`. Inte mellan 00 och 05: natten är privat.
    if extract(hour from v_local) >= 5 then
      update public.profiles
         set is_pausing = true,
             pausing_until = ((v_local::date + 1)::timestamp at time zone 'Europe/Stockholm')
       where id = v_user_id;
    end if;

    -- Överlämningen: appen ser att lådan tagit över. Finns ingen rad skrivs en,
    -- så att också en app som aldrig tryckte på knappen ser det.
    insert into public.pod_handoffs as h
      (user_id, shared_id, shared_role, created_at, expires_at, started_at, box_id, box_seq)
    values (v_user_id, v_shared, v_role, now(), now() + public.pod_handoff_window(), now(), p_box_id, p_seq)
    on conflict (user_id) do update
       set shared_id = excluded.shared_id,
           shared_role = excluded.shared_role,
           started_at = excluded.started_at,
           ended_at = null,
           session_id = null,
           box_id = excluded.box_id,
           box_seq = excluded.box_seq,
           tag_seen_at = coalesce(h.tag_seen_at, now());

    -- Global Pause: den anmälda står i rummet med en klocka som går, som
    -- när appen rapporterar `running`. Slutet räknas av triggern
    -- count_box_pause_in_global när raden sparas. Får aldrig fälla starten.
    begin
      perform set_config('request.jwt.claim.sub', v_user_id::text, true);
      perform set_config('request.jwt.claims',
        jsonb_build_object('sub', v_user_id, 'role', 'authenticated')::text, true);
      perform public.report_global_pause('running');
    exception when others then
      null;
    end;
  end if;

  return jsonb_build_object('status', 'saved');
end;
$$;

revoke execute on function public.record_box_session_start(text, text, bigint, text) from public, anon, authenticated;
grant execute on function public.record_box_session_start(text, text, bigint, text) to service_role;


-- ── Slut ────────────────────────────────────────────────────────────────────

create or replace function public.record_box_session(
  p_box_id text, p_tag_uid text, p_seq bigint, p_duration_ms bigint,
  p_completed boolean, p_ended_ago_ms bigint default 0
)
returns jsonb
language plpgsql
security definer
set search_path = ''
as $$
declare
  v_user_id  uuid;
  v_ended    timestamptz;
  v_started  timestamptz;
  v_start    public.box_session_starts%rowtype;
  v_shared   uuid;
  v_role     text;
  v_seconds  int := round(p_duration_ms / 1000.0)::int;
  v_id       uuid;
  v_tz       int;
begin
  if p_duration_ms is null or p_duration_ms <= 0 or p_seq is null then
    return jsonb_build_object('status', 'invalid');
  end if;

  select t.user_id into v_user_id
    from public.pause_tags t
   where t.tag_uid = p_tag_uid and t.deactivated_at is null
   limit 1;
  if v_user_id is null then
    return jsonb_build_object('status', 'unknown_tag');
  end if;

  -- Pausen är slut: ta ner "pausing now" även om raden visar sig vara en
  -- dubblett, annars kan flaggan stå kvar tänd.
  update public.profiles set is_pausing = false where id = v_user_id;

  select * into v_start
    from public.box_session_starts s
   where s.box_id = p_box_id and s.seq = p_seq;

  if v_start.started_at is not null then
    v_started := v_start.started_at;
    v_ended   := v_start.started_at + make_interval(secs => p_duration_ms / 1000.0);
    v_shared  := v_start.shared_id;
    v_role    := v_start.shared_role;
  else
    v_ended   := now() - make_interval(secs => greatest(coalesce(p_ended_ago_ms, 0), 0) / 1000.0);
    v_started := v_ended - make_interval(secs => p_duration_ms / 1000.0);
    -- Startnotisen kom aldrig fram: matcha på den uträknade starten.
    select s.shared_id, s.shared_role into v_shared, v_role
      from public.pod_shared_for(v_user_id, v_started) s
     limit 1;
  end if;

  insert into public.pause_sessions
    (user_id, started_at, ended_at, duration_seconds, intention, is_shared, shared_session_id,
     with_pod, completed, box_id, box_seq, source, kind)
  values
    (v_user_id, v_started, v_ended, v_seconds, null, v_shared is not null, v_shared,
     true, p_completed, p_box_id, p_box_id || ':' || p_seq, 'nfc', 'pause')
  on conflict (user_id, box_seq) where box_seq is not null do nothing
  returning id into v_id;

  -- Startnotisen har gjort sitt, oavsett om pausen var ny eller en dubblett.
  delete from public.box_session_starts
   where box_id = p_box_id and seq = p_seq;

  if v_id is null then
    return jsonb_build_object('status', 'duplicate');
  end if;

  -- Den delade pausens bokföring, som appen annars sköter när den slutar.
  -- Tiden läggs TILL: hann appens klocka gå en stund innan telefonen lades i
  -- lådan har appen redan skrivit sin del.
  if v_shared is not null and v_role = 'guest' then
    update public.pause_invites
       set finished_at = coalesce(finished_at, v_ended),
           guest_seconds = coalesce(guest_seconds, 0) + v_seconds
     where shared_id = v_shared and invitee_id = v_user_id and joined_at is not null;
  elsif v_shared is not null and v_role = 'host' then
    update public.pause_invites
       set closed_at = coalesce(closed_at, v_ended),
           host_seconds = coalesce(host_seconds, 0) + v_seconds
     where shared_id = v_shared and host_id = v_user_id;
  end if;

  update public.pod_handoffs
     set ended_at = v_ended, session_id = v_id
   where user_id = v_user_id and box_id = p_box_id and box_seq = p_seq;

  if p_completed then
    perform set_config('request.jwt.claim.sub', v_user_id::text, true);
    perform set_config('request.jwt.claims',
      jsonb_build_object('sub', v_user_id, 'role', 'authenticated')::text, true);
    v_tz := round(extract(epoch from (now() at time zone 'UTC') - (now() at time zone 'Europe/Stockholm')) / 60)::int;
    perform public.record_circle_pause(v_id, null, v_tz);
    perform public.record_daily_goal_reached(v_tz);
  end if;

  return jsonb_build_object('status', 'saved', 'session_id', v_id);
end;
$$;

revoke execute on function public.record_box_session(text, text, bigint, bigint, boolean, bigint) from public, anon, authenticated;
grant execute on function public.record_box_session(text, text, bigint, bigint, boolean, bigint) to service_role;


-- ── Kontroll ────────────────────────────────────────────────────────────────
--
-- Pågående lådpauser och vilken delad paus de hör till:
--   select box_id, seq, user_id, started_at, shared_id, shared_role
--     from box_session_starts order by started_at desc;
--
-- Överlämningar:
--   select * from pod_handoffs order by created_at desc;
