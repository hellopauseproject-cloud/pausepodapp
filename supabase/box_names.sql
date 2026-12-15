-- Lådans namn (december 2026, på begäran). Körs för hand i Supabase
-- SQL-editorn efter tag_pairing.sql och box_sessions_nfc.sql, och FÖRE appen
-- (parningen och *Pod and Wi-Fi* anropar get_my_boxes). Idempotent.
--
-- `boxes.name` fanns redan (förval 'PausePod') men lästes ingenstans. Nu
-- frågas namnet en gång, direkt efter första parningen på /pair, och går att
-- ändra på *Pod and Wi-Fi*. `boxes.id` (BOX001) är fortfarande lådans
-- tekniska id; namnet ersätter det inte, det visas i stället för det.
--
-- **Vem får döpa?** Lådan har ingen ägare, och ska inte få en: i ett hushåll
-- delas den. Lådans personer är de som registrerat en tagg i den
-- (`tag_pairing_codes.claimed_by`) eller pausat i den
-- (`pause_sessions.box_id`), och alla de får byta namn. Den som bara ställt in
-- lådans WiFi över Bluetooth syns inte för servern och räknas inte.
--
-- `boxes` har fortfarande inga grants: allt går genom funktionerna nedan, som
-- bara lämnar ut id och namn på ens egna lådor.

create or replace function public.box_default_name()
returns text
language sql
immutable
as $$ select 'PausePod'::text $$;

-- Är personen en av lådans? Hur nyligen, för ordningen i listan.
create or replace function public.box_last_touch(p_box_id text, p_user uuid)
returns timestamptz
language sql
stable
security definer
set search_path = ''
as $$
  select greatest(
    (select max(c.claimed_at) from public.tag_pairing_codes c
      where c.box_id = p_box_id and c.claimed_by = p_user),
    (select max(s.ended_at) from public.pause_sessions s
      where s.box_id = p_box_id and s.user_id = p_user)
  );
$$;

revoke execute on function public.box_last_touch(text, uuid) from public, anon, authenticated;


-- Ens lådor, senast använd först. `named` är falskt så länge lådan heter
-- förvalet — då frågar parningen efter ett namn.
create or replace function public.get_my_boxes()
returns jsonb
language sql
stable
security definer
set search_path = ''
as $$
  select coalesce(jsonb_agg(jsonb_build_object(
           'id', b.id,
           'name', b.name,
           'named', b.name <> public.box_default_name())
         order by t.touched desc), '[]'::jsonb)
    from (
      select box_id, max(at) as touched
        from (
          select c.box_id, c.claimed_at as at
            from public.tag_pairing_codes c
           where c.claimed_by = auth.uid() and c.claimed_at is not null
          union all
          select s.box_id, s.ended_at
            from public.pause_sessions s
           where s.user_id = auth.uid() and s.box_id is not null
        ) x
       group by box_id
    ) t
    join public.boxes b on b.id = t.box_id
   where b.active;
$$;

grant execute on function public.get_my_boxes() to authenticated;


-- Döp om. Svarar med det sparade namnet. Tomt ger tillbaka förvalet.
create or replace function public.rename_box(p_box_id text, p_name text)
returns text
language plpgsql
security definer
set search_path = ''
as $$
declare
  v_name text := nullif(btrim(regexp_replace(coalesce(p_name, ''), '\s+', ' ', 'g')), '');
begin
  if auth.uid() is null then raise exception 'You are not signed in.'; end if;
  if public.box_last_touch(p_box_id, auth.uid()) is null then
    raise exception 'That is not one of your Pods.';
  end if;
  if v_name is not null and char_length(v_name) > 24 then
    raise exception 'Keep the name under 24 characters.';
  end if;

  update public.boxes
     set name = coalesce(v_name, public.box_default_name())
   where id = p_box_id;
  return coalesce(v_name, public.box_default_name());
end;
$$;

grant execute on function public.rename_box(text, text) to authenticated;
