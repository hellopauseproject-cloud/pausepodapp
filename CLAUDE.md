# Pause Pod — protokoll och arkitektur

Källan till sanning för BLE-protokollet är firmwaren:
**[firmware/pausepod_firmware_v8/pausepod_firmware_v8.ino](firmware/pausepod_firmware_v8/pausepod_firmware_v8.ino)**

Detta dokument är destillerat ur den källkoden (inte ur någon separat spec) —
vid osäkerhet, läs `.ino`-filen igen istället för att lita på det här dokumentet
om de skulle divergera efter en firmware-uppdatering.

## Grundprincip

Appen startar ritualen, lådan äger den sedan hela vägen och producerar alla
händelser. Appen är ett register: den hjälper användaren fram till locket och
tar emot färdiga sessioner efteråt.

**Appen skickar sju notiser: två lokala och fem push, och de två sorterna är
olika hela vägen ner.** Den sjunde är påminnelsen om den globala pausen (se
*Den globala pausen*). De fyra som kom närmast före den — kretsens chatt, stödförfrågan,
stödsvaret, pausinbjudan — beskrivs under *De sociala notiserna* nedan; de byggdes på
begäran, och varje fick ett eget tak innan den fick finnas.
Räkningen gick 0 → 2 → 0 → 2 → 6, och varje steg var ett beslut. De gamla två
var en vän-push (`is_pausing` false → true) och en lokal dagspåminnelse; båda
revs för att appen kändes som att den *pepprade*. De som finns nu är nya
funktioner byggda från början, inte de gamla återställda. Klientsidan av båda
bor i [lib/notifications.ts](lib/notifications.ts).

**1. Dagspåminnelsen — lokal, från den egna telefonen:**

> **Ready for a pause?**
> 1h 30min left of today's goal.

Klockan 20 lokalt ([`REMINDER_HOUR`](lib/notifications.ts)), högst en per dygn.

**2. Kretsens dagsmål — push, från någon annans telefon:**

> **Anna hit today's goal**
> Celebrate in the chat.

Ägs av [supabase/circle_goal_notify.sql](supabase/circle_goal_notify.sql) och
edge-funktionen `notify-circle-goal-reached`. Beskrivs i sin egen del nedan.

**Att det finns två gör inte en tredje billigare, och skälet är inte
sparsamhet utan form.** Dagspåminnelsen kommer från den egna telefonen och
kan inte växa. Kretsnotisen kommer från andra — men har ett **strukturellt**
tak: en krets är högst 10 personer, man är med i högst tre, och varje person
kan nå sitt dagsmål en gång per dygn. 27 i värsta fall (varje mottagare får
den högst en gång per person), och taket är
primärnyckeln `(user_id, day)` snarare än en regel ovanpå. En notis vars antal
i stället beror på hur aktiva andra är — ett "X pausar nu" — har inget sådant
tak, och det är den gränsen som avgör vad som får finnas. Chatten var en
sådan källa, och fick finnas först när taket flyttades från hur mycket de
andra skriver till hur ofta man själv läser (se *De sociala notiserna*).

**Det är ingen push, och det är hela skälet att den fick finnas.**
`pause_sessions` skrivs från pausskärmen ([app/pausing.tsx](app/pausing.tsx))
och krasch-återställningen ([app/_layout.tsx](app/_layout.tsx)), båda i
appen, så resttiden ändras normalt inte medan appen är stängd och en text som
räknas ut vid schemaläggningen är sällan gammal när den visas. Ingen
push-token, ingen trigger, ingen edge-funktion, inget `pg_net`.

**Undantaget är en lådpaus**, och det är ett pris och inte ett förbiseende:
`box-session` skriver raden utan att appen är inblandad, så ligger telefonen i
lådan klockan 20 kan notisen säga en resttid som redan är inhämtad. Fönstret
läggs om vid appstart och vid `AppState`-byten, så felet rättar sig själv — och
en notis som ber om en paus man just tagit är billigare än en push.

Samma insikt ger de framtida dagarna: har appen inte varit öppen finns ingen
ny session, så resten vid klockan 20 i morgon är hela målet. Därför
schemaläggs ett helt fönster (`WINDOW_DAYS` = 7) i förväg med korrekta
siffror, och fönstret är också en broms — ligger appen oöppnad en vecka
tystnar påminnelsen av sig själv.

**Tre tystnader, och de är funktionen snarare än undantag från den:**

- **Inget dagsmål satt → ingen notis.** Det finns inget tal att räkna ner, och
  den som inte satt ett mål har inte bett om en siffra.
- **Målet redan nått → ingen notis den dagen.** Det är den regeln som skiljer
  en påminnelse från en gnällspik.
- **Behörighet saknas → ingen notis, och ingen klagan.** `syncDailyReminder()`
  frågar aldrig; den läser statusen och tiger.

**Behörigheten frågas på ett enda ställe: när ett dagsmål sparas.**
`enableDailyReminder()` anropas från `setDailyGoal()` i
[lib/circles.ts](lib/circles.ts), bredvid dess `track()` och av samma skäl —
Hem och Kretsen sätter samma tal genom samma funktion, och två anrop hade
glidit isär. Det är också det enda ögonblick frågan är begriplig: användaren
har just lovat sig själv ett tal, och notisen handlar om precis det. Att fråga
i introduktionen hade lagt ett femte steg i ett flöde som kortades från åtta
till fyra; att fråga vid appstart hade frågat om ingenting för den som inte
satt ett mål.

**Texten är medvetet inte "Don't forget to PAUSE!".** Skuld är fel motor i en
app vars löfte är lättnad, och versaler är appens *displaykonvention* — i
notisfältet, bredvid varje annan app, läses `PAUSE!` som skrik. Rubriken
speglar i stället Hems `Ready for a pause?`, så att notisen låter som den
skärm den öppnar.

**Det finns ingen rad i Settings, och ska inte finnas förrän det finns en
andra notis.** Appen har exakt en, så att stänga av appens notiser i OS:et är
att stänga av just den här; en egen växel hade varit en notissektion för en
sak. Omräkningen sker i stället av sig själv, från
[app/_layout.tsx](app/_layout.tsx): vid start, vid `AppState` `'active'`
(dygnet kan ha vänt) och vid `'background'` (där har pauserna hunnit landa).
Den globala `phase === 'ended'`-effekten vore den uppenbara fjärde platsen,
men raden i `pause_sessions` är inte skriven än i det ögonblicket — en synk
där hade räknat med en paus som inte syns i RPC:n. Loggas användaren ut rivs
fönstret: ett utlagt `1h 30min left` mot ingens mål vore värre än tyst.

**Vad som revs då och fortfarande är rivet:**

- **Push-kedjan.** `supabase/notifications.sql` och edge-funktionen
  `notify-friends-pausing` — kedjan `is_pausing` false → true → trigger →
  `net.http_post` → edge-funktion → Expo finns inte. Dagspåminnelsen rör
  ingenting av det.
- **Token-registreringen vid inloggning** och lyssnaren som tog ett tryck på
  en notis till `/pause`. `setNotificationHandler` är tillbaka men med motsatt
  uppgift: den *döljer* notisen som landar medan appen ligger framme (en
  påminnelse om att öppna appen har ingenting att säga den som redan är i
  den). Ett tryck gör inget särskilt — grinden i `app/_layout.tsx` äger
  routningen, och Hem visar ändå samma ring som notisen räknade på.
- **Notissektionen i Settings** ([app/onboarding.tsx](app/onboarding.tsx)).

**Databasrivningen står kvar och är fortfarande inte valfri.**
[supabase/notifications-teardown.sql](supabase/notifications-teardown.sql) körs
i SQL-editorn (samma konvention som resten av mappen), och dagspåminnelsen
ändrar ingenting i den bedömningen: `profiles.is_pausing` skrivs
**fortfarande** av pausskärmen — flaggan bär "pausing now" i Friends — så låg
triggern `profiles_notify_friends_pausing` kvar skulle varje paus fortsätta
posta till Expo för tokens som redan ligger på profilraderna, helt utan
appkod inblandad.

Filen droppar triggern, `claim_friend_pause_recipients()`,
`release_friend_pause_ping()`, `prune_friend_pause_pings()` och tabellen
`friend_pause_pings`, och nollar `push_token` på alla rader. Kolumnerna
`push_token`, `notify_friend_pausing` och `tz_offset_minutes` står kvar oläsa
och oskrivna (kolumner droppas inte i den mappen — samma linje som
`circle_members.daily_target_seconds`). **Dagspåminnelsen läser ingen av dem:**
den är lokal, så dygnsgränsen kommer ur `Date.getTimezoneOffset()` i klienten
precis som ringen på Hem, inte ur `tz_offset_minutes`. `pg_net` droppas inte:
extensionen är delad.

**`expo-notifications` är installerat igen** (`~0.32.17`, SDK 54) och dess
config-plugin är tillbaka i `app.json` med `color: "#2e86de"` — appens
accent, så att Androids lilla ikon tonas rätt — och `icon:
"./assets/images/notification-icon.png"`, pausens två streck i vitt på
transparent, eftersom Android bara läser alfakanalen (utan den blev appikonen
en grå klump). Appikonen är webbsidans märke (joinpausepod.com:s
favicon, något större glipa mellan strecken) i pausknappens ljus: strecken som
upplyst glas, ljusa upptill och djupare nedtill med en hårfin kant och ett
svagt sken, framför PAUSE-glöden på en navy som mörknar nedåt. Androids
adaptiva ikon är samma bild i två lager (skenet i förgrunden), inzoomad så att
den ser likadan ut efter beskärningen. Android-behörigheterna
`POST_NOTIFICATIONS` och `RECEIVE_BOOT_COMPLETED` står uttryckligen i
`app.json` trots att biblioteket deklarerar dem själv i sitt manifest —
explicit, så att manifestet och det här dokumentet inte kan säga olika.
Den andra är vad som gör att ett utlagt fönster överlever en omstart.
`VIBRATE` står kvar i `app.json` men har ingen användare längre: samtalsskärmen
som ringde med `Vibration.vibrate()` är riven (se *Stödsvaren*). Notiskanalen
sätter med flit `vibrationPattern: null` — en påminnelse som skakar telefonen
motsäger det den ber om.

**Vill någon ha en tredje notis är det fortfarande en ny funktion.** Den gamla
push-halvan hade ett tak (2 vän-notiser + 1 påminnelse = 3 per dygn), en
strypning på 6 timmar, ett nattfönster på 08–21 räknat ur mottagarens
`tz_offset_minutes`, och en bokning under rådgivande lås så att taket var ett
tak och inte ett riktvärde. Allt det var avvägningar, och de bör göras om från
början snarare än grävas upp ur git. Av de fyra är det bara nattfönstret som
kom tillbaka, och bara för att dess skäl inte var borta: en medlem i en annan
tidszon ska inte kunna knacka klockan tre. De tre andra ersattes av tak som är
strukturella i stället för bokförda — och det, snarare än antalet, är
frågan att ställa om en tredje: **kan den växa av sig själv?**

## De sociala notiserna

> **Anna wrote in the chat** — Tap to read.
> **Anna asked for support** — Send a few words.
> **Anna sent you support** — Open it now.
> **Anna invited you to pause** — Join in.

Fyra triggers i [supabase/social_notify.sql](supabase/social_notify.sql)
(körs för hand efter `circle_goal_notify.sql`, `circle_chat.sql`,
`wishlist.sql` och `pause_invites.sql`), på samma rör som kretsens dagsmål: samma `notify_config`,
samma edge-funktion, samma nattfönster 08–21 i mottagarens tid, och samma
princip att mottagare och text räknas i SQL. Edge-funktionen tar numera en
`channel` och måste deployas om.

**Varje notis har sitt eget tak, och taket är skälet att den fick finnas:**

- **Chatten: en per oläst svit.** `circle_members.chat_notified_at` mot
  `chat_read_at` (eller `joined_at`). Första meddelandet efter att man läst
  knackar, resten är tysta tills man öppnat chatten. Antalet meddelanden
  avgör alltså ingenting — det var det som gjorde chatten till den
  bullrigaste källan, och det är det som är borta. Bokningen och urvalet är
  samma `update … returning`, så två meddelanden samtidigt kan inte båda
  knacka.
- **Stödförfrågan: högst en per avsändare och dygn**, till accepterade vänner (eller bara de man valt, `recipient_ids`).
  Vänlistan har inget tak, så taket sitter i avsändaren:
  `support_request_pings (sender_id, day)`, i avsändarens lokala dygn.
- **Stödsvaret: buntat tills öppnat.** Ett förseglat svar säger *Take a pause to open.* i stället för *Open it now.* `support_inbox_pings.notified_at`: har
  man redan knackats om ett svar som fortfarande ligger oöppnat
  (`delivered_at is null`), är nästa svar tyst. **Svaren överlever
  förfrågan:** en förfrågan står i 24 timmar (`expires_at`, båda vägarna in,
  se [lib/supportStories.ts](lib/supportStories.ts)), men inkorgen, brickan,
  luren och den här spärren räknar svar på *alla* egna stories — också
  utgångna och borttagna — genom `unopenedResponsesQuery`. Förr räknades
  bara aktiva, och då hade en släckt story både gömt sina svar och tystat
  notisen för alltid. Raden i Friends heter **Support requests** (substantiv,
  alltid synlig); *Ask for support* står kvar där man faktiskt ber.
- **Pausinbjudan: varje inbjudan knackar.** Taket är handen och inte en
  räknare: en inbjudan är handplockad på Hem och valet töms när pausen
  startar, så varje push är en person som just valt en annan. Den kan inte
  växa med vänlistan eller av sig själv — bara av att någon bjuder in igen.
  Bara nattfönstret gäller. Förr var taket en per avsändare och dygn
  (`pause_invite_pings`, tabellen står kvar oläst), och det togs bort på
  begäran: en andra inbjudan samma dag syntes bara i Friends och missades.
  Triggern sitter på `pause_invites` — se *Pausa tillsammans* nedan. (Den
  första versionen satt på `pause_sessions`, takade på tio minuter, och rivs
  av samma fil.)

**Den som filtrerats bort av nattfönstret bokförs aldrig.** Ett chattmeddelande
klockan 23 ska inte äta upp morgonens knackning, och en förfrågan när alla
vänner sover ska inte tysta förmiddagens. Bokföringen sker också först när
`push_enabled()` säger att konfigen är ifylld.

**Ingen av dem bär innehåll.** Chatten säger vem, inte vad. Stödsvaret säger
aldrig vad — läses det på låsskärmen tror appen att det är oläst och
öppningsritualen i [app/support-view-text.tsx](app/support-view-text.tsx) går
förbi. Förfrågan säger inte om vad: ämnet kan vara en punkt ur någons att
göra-lista.

- **Triggers och inte RPC:er**, till skillnad från dagsmålet. Där måste
  bedriften räknas ut; här är händelsen själva inserten, och den görs från
  sex ställen i klienten. Varje trigger har ett `exception when others`-block
  — en knackning som inte gick att skicka får aldrig fälla meddelandet eller
  svaret den hänger på.
- **En Android-kanal per sort** (`PUSH_CHANNELS` i lib/notifications.ts,
  `CHANNELS` i edge-funktionen, `p_channel` i SQL — tre ställen som måste
  stämma). Det är appens av-knapp för en sort i taget, eftersom Settings
  fortfarande saknar notisrader.
- **I förgrunden visas alla fyra** (de handlar om någon annan), **utom
  chatten medan chatten står framme** — `setChatScreenOpen` från
  [app/circle-chat.tsx](app/circle-chat.tsx). Läsmärket flyttas först när
  pollen hämtat meddelandet, så notisen kan hinna landa ovanpå det.
- **Ett tryck:** chatten öppnar kretsens chatt (som dagsmålet),
  stödförfrågan och pausinbjudan öppnar Friends, och stödsvaret öppnar kuvertet
  (`app/support-arrived.tsx`) — innehållet visas först när man öppnat det,
  för öppningen är en del av svaret. Pausinbjudan bär pausens id
  (`data.shared_id`), så att Friends kan säga *Anna's pause has ended.* när
  dörren hunnit stängas i stället för att bara inte visa något kort.
- **Behörigheten frågas** (`enablePushNotifications`, tidigare
  `enableCircleNotifications`) när man skapar eller går med i en krets, ber om
  stöd, och skickar eller accepterar en vänförfrågan. Det sista behövs för
  att den som aldrig själv bett om stöd ska kunna nås av vänners frågor.

## Pausa tillsammans

**Man väntar inte på ett ja — man bjuder in till en paus som redan pågår.**
Schemat bor i [supabase/pause_invites.sql](supabase/pause_invites.sql),
klienten i [lib/pauseInvites.ts](lib/pauseInvites.ts). Förr satt inbjudaren på
en väntskärm (`app/pause-invite-waiting.tsx`, raderad) tills vännen svarade:
appen bad en stirra på telefonen, ett nej blev en skärm att läsa, och en
inbjudan som aldrig besvarades hade inget slut.

- **Raden för Global Pause är en kapsel i designsystemets ribbon**, i flikarnas ljusa toner (`#8CC4FF → #7FE0B0 → #FFB77D`), lite genomskinlig med en mjuk glans upptill och ingen kant. Ett mörkblått jordklot är namnet i alla lägen, och texten är mörk navy: *Next · 18:00*, *Tomorrow · 18:00*, *In 1h 20min*, *12 pausing now* (*Join Global Pause* när ingen pausar än och dörren är öppen, aldrig *0 pausing now*), och *Done* en kvart efter slutet, sedan nästa. En prick andas vid jordklotet medan den pågår. En ribbon som bara kant, och dessförinnan honung, prövades och föll. Honung prövades och föll på begäran: den lästes som en varning. Den står överst på Hem, under topbaren och utanför blocket. `BLOCK_LIFT` håller blocket högre, så att PAUSE inte hamnar för långt ner. Raden har luft mot topbaren (`marginTop`), och lyftet är höjt i samma andetag så att blocket under inte flyttade ner.
- **PAUSE står i ett eget sken** ([components/pause-ambience.tsx](components/pause-ambience.tsx)), på Hem och i Global Pause-rummet: en bred ljusblå och en tät accentblå radiell glöd bakom knappen som andas på 6 s.
- **Global Pause-raden är grå tills den pågår.** Då tänds ribbon, glansen och en ljusreflex som sveper över den, och pricken vid jordklotet skiftar genom ribbonens tre färger. Raden svävar mitt emellan topbaren och Day/Night (`bannerTop`), medan platsen den tar i flödet står kvar så att blocket inte flyttar sig.
- **PAUSE är ett material, inte en platt färg** ([components/pause-button-face.tsx](components/pause-button-face.tsx)): en toning ljus upptill och djup nedtill, designsystemets ljusa pausblå som ett ljus inifrån uppe i mitten, och en hårfin ljuskant som är starkast upptill (Liquid Glass spekulära kant, Linears inre ljuslinje). Den ligger under hållfyllningen (`background`). En platt ljus övre halva prövades först och föll: två färger är inte ett material. Inbjudan bor i knappen bredvid PAUSE.
- **Valet görs på Hem.** Knappen
  ([components/pause-invite-row.tsx](components/pause-invite-row.tsx)) är bara
  en symbol bredvid PAUSE, på begäran, och visar den första valda vännens
  ansikte och antalet. Väljaren
  visar en vän som redan pausar nedtonad som *Anna is already pausing…* —
  synlig men inte valbar. Knappen i Friends-listans rad är en genväg dit: den
  lägger till vännen och går till Hem.
- **Inbjudan går ut när pausen startar**, och tas ur valet i
  [app/pausing.tsx](app/pausing.tsx) — inte på Hem — så att den följer med
  vilken väg pausen än startades. Valet töms då: nästa ensamma paus bjuder
  inte in samma personer igen. Ingen inbjudan i nattläge; natten är privat.
- **Dörren står öppen så länge värden pausar, högst 30 minuter.** Två
  spärrar: `closed_at` (värden slutade — pausskärmen, övergivandet och
  krasch-återställningen sätter den) och `expires_at` (den hårda gränsen, för
  när värdens app dör utan att hinna säga till; ett hjärtslag går inte, för
  telefonen ligger nedåt och appen sover). Spärren sitter i
  `join_pause_invite`, klienten gömmer bara utgångna kort.
- **Det finns inget nej.** *Not now* tar bort kortet tyst, och den som
  aldrig hängde på syns ingenstans hos värden. Den som bjöd in och som ingen
  hängde på slutar på Hem som efter en ensam paus.
- **Inbjudan är inte en paus.** Den bor i `pause_invites`, inte som rader i
  `pause_sessions` med `invite_status` som förr. Var och en skriver sin paus
  när den slutar, som vilken paus som helst, med `shared_session_id` och
  `is_shared`. Den gamla modellens RPC:er och kolumner står kvar oanvända.
- **Sammanfattningen** visar en rad per person ur `get_shared_pause_people`
  — *Anna joined in · still pausing*, *Steve joined in · paused 5 min*, och
  för en gäst *Anna invited you · …* — och hämtar om medan någon pausar.
  Inget pronomen. Hälsningen går till dem som slutat, för den hänger på deras
  `pause_sessions`-rad, och den som fortfarande pausar har ingen än.

## Den globala pausen

En gång om dagen pausar alla samtidigt. Schema och regler i
[supabase/global_pause.sql](supabase/global_pause.sql) (körs för hand efter
`circles.sql`), klienten i [lib/globalPause.ts](lib/globalPause.ts), rummet i
[app/global-pause.tsx](app/global-pause.tsx) och raden på Hem i
[components/global-pause-line.tsx](components/global-pause-line.tsx). Svaret på
"ingen använder appen": något att göra samtidigt som andra.

- **Rummet är en enda sak: en mjuk gloria.** Två versioner föll: siffror med en lista var platt, och en himmel med en prick per person var rörig. Nu står tiden eller antalet i en gloria, under den ansikten och en rad som byter person (*Anna is reading*). Sidan rullar inte. Alla finns bakom ansiktena, i ett ark med ett rutnät: `PEOPLE_SHOWN` visas först, och *20 more* / *+100 more* (avrundat nedåt) visar resten. *I'll join* är ett tryck och ser därför inte ut som PAUSE, som hålls in: en ram och ingen fyllning. Den anmäler direkt, och intentionen väljs i ett ark i stunden pausen startas. Bakom glorian roterar ett jordklot av linjer i ribbon-färgerna ([components/globe-grid.tsx](components/globe-grid.tsx)), ett varv på 90 s och tonat mot kanten; det står still med reducerad rörelse. Rummets klot har inget märke i mitten; det prövades och togs bort på begäran. Statistikens lilla klot och veckans kort har pausens två streck i mörkblått med en ljus glöd bakom (`mark` på `GlobeGrid`), och på veckans kort andas det. PAUSE är samma knapp och storlek som på Hem och står i ungefär samma höjd (`ACTIONS_BOTTOM`). Efter *I'll join* går det inte att gå ur: *Leave* togs bort på begäran. När den är slut står *You were there.* för den som pausade i den (`last.was_there`). Siffran i glorian är display, Arial Black 900 och tät. Raden och ansiktena ligger absolut över glorians nederkant, så att klotet står på samma plats i alla lägen. Rummet hör till `night`. **Inga statusord:** *on hold* och *done* står inte om någon person; klockan står bara still.
- **Den heter *Global Pause*** (`GLOBAL_PAUSE_NAME` i lib/notifications.ts). *Pause Hour*, *Phones Down* och några till prövades eller föreslogs och valdes bort: namnet ska säga rakt ut att det är en paus för alla.
- **Ett enda ögonblick för hela världen**, visat i lokal tid. Ingen väljer
  tidszon: det hade delat rummet. Schemat är en rad per veckodag i
  `global_pause_schedule`, i Stockholmstid, och ändras bara där. Tiderna är
  valda på begäran: mån 19, tis 18, ons 17, tors 20, fre 18, lör 11, sön 13,
  en timme var. Tiderna ska ses över om appen får användare långt bort.
- **Dörren står öppen 10 minuter före till 30 minuter efter starten.** Den
  egna pausen går hur länge som helst. Den globala blir DONE vid sitt slut och
  rör aldrig pausen; rummet säger DONE i en kvart (`last`). **Den som gått ut
  får gå in igen** så länge dörren står öppen: PAUSE står i rummet igen
  (`me.finished`), `report_global_pause` öppnar raden på nytt och tiden läggs
  till, och sammanfattningen visas en gång till (`rejoinGlobalPause`).
- **Man anmäler sig, och sedan räknas man.** En lådpaus har ingen intention, eftersom den väljs när pausen startas i appen, så den står som *is pausing*. Bara den med en rad
  i `global_pause_joins` syns; en vanlig paus rapporterar också, men utan rad
  är det en no-op i SQL. Påbörjad före dörren öppnats räknas pausen inte, för
  rapporten kommer bara vid start och frysning.
- **Klockan i rummet är pausens klocka.** `report_global_pause` tar `running`,
  `held` och `finished` från [app/pausing.tsx](app/pausing.tsx), och tiden räknas
  i SQL. *On hold* stämmer så länge appen hinner rapportera; en sovande telefon
  ligger efter tills nästa rapport kommer, av samma skäl som hjärtslag inte går
  (se *Pausa tillsammans*).
- **Lådpauser syns live** (december 2026): lådans startnotis ställer den
  anmälda i rummet med en klocka som går, och triggern på `pause_sessions`
  räknar klart tiden när pausen sparas (`box-session`, se *NFC-pausens väg
  till databasen*). Kom startnotisen aldrig fram räknas pausen som förut, när
  den sparas. Anmäld + telefonen i lådan inom dörren räcker; ingenting görs
  i appen. ON HOLD syns inte i rummet — lådan säger inte till när locket
  öppnas, och de högst 30 sekunderna är inte värda en notis till.
  Den som har en registrerad tagg får raden *Or put your phone in your Pod
  when it starts.* under *You're in* (`fetchMyTags`); ingen annan ser den.
- **Alla i rummet syns med användarnamn**, på begäran: *Someone* var opersonligt, och att anmäla sig är att kliva in i rummet. `global_pause_joins` har inga grants och `get_global_pause` lämnar aldrig ut ett `user_id`. Vänner och kretskamrater står först, i rummens kulörer. En egen intention är fritext och visas som *is pausing* för alla andra.
- **Inga bottar, och siffrorna är alltid de riktiga.**
- **Överst i rummet står all tid alla pausat**, i alla lägen: *403 h 48 m paused together* (november 2026, på begäran). Varje paus i appen och i lådan, inte nätterna och inte testkontona, alltid i timmar och minuter. Talet kommer ur `get_total_paused_seconds()` i global_pause.sql, som bara lämnar ut summan, och hämtas en gång i minuten i stället för var femte sekund. Raden har fast höjd, så att klotet inte hoppar när talet landar.
- **Påminnelsen är lokal**, 10 minuter före, och läggs ut av *I'll join*. Den
  är appens sjunde notis, och den kan inte växa av sig själv: man väljer den
  själv, en gång per global paus. Egen Android-kanal. **Är appens notiser
  avstängda säger rummet det** under *You're in* (*Notifications are off ·
  Turn on*, öppnar telefonens inställningar), för har man en gång sagt nej kan
  appen inte fråga igen, och anmälan stod annars utan påminnelse utan att det
  syntes. Det är inte en klagan i dagspåminnelsens mening: man har just bett om
  att bli påmind. Slås notiserna på läggs påminnelsen ut när appen kommer
  tillbaka. Utfallet loggas som `global_pause_reminder` (`scheduled`,
  `no_permission`, `too_late`, `error`). Android-kanalen sätts på **triggern**,
  inte i `content` — den här versionen av expo-notifications läser den bara där.
- **Efter en paus i en Global Pause** visar sammanfattningen ([components/global-pause-summary.tsx](components/global-pause-summary.tsx)) jordklotet, pausens tid, hur många man pausade med och tiden tillsammans (ingetdera om man var ensam — *You held the room.* stod där och var kryptisk), och under det nästa Global Pause med *I'll join* (ett tryck byter knappen mot *You're in*, tiden står kvar), i nattrummet, och stannar tills *Back to start*. Har man sett den visar rummet nästa i stället för DONE (`wasSummarized`). Statistiksidan och Support-fliken har ingen sidrubrik (*YOUR PAUSES* och *SUPPORT* togs bort på begäran). På pausens kort står jordklotet nere i högra hörnet, centrerat under lådan. Veckans sammanfattning (my-wrapped) har ett ribbonkort med antalet Global Pauses de senaste sju dagarna ([components/global-pause-week-card.tsx](components/global-pause-week-card.tsx)), bara när det är minst en. `get_my_last_global_result()` avgör, inom tio minuter efter att ens rad slutat (eller medan den ännu går, eftersom `finished` kan komma efter), och den visas en gång per Global Pause. En vanlig ensam paus byter som förut direkt till Hem.
- **I statistiken** står samma jordklot under lådan på en paus som låg i en Global Pause. Kortet matchar på tid mot `get_my_global_pauses()` (en minuts marginal), utan någon kolumn på `pause_sessions`.
- **Inget här får stoppa en paus.** `reportGlobalPause` väntas aldrig in, och
  triggern har `exception when others`.

## Kretsens dagsmålsnotis

> **Anna hit today's goal**
> Celebrate in the chat.

Schema, mottagarlista och text bor i
[supabase/circle_goal_notify.sql](supabase/circle_goal_notify.sql) (körs för
hand i SQL-editorn efter `circles.sql` och `dailygoal.sql`, samma konvention
som resten av mappen). Utskicket går via edge-funktionen
`notify-circle-goal-reached`
([supabase/functions/](supabase/functions/notify-circle-goal-reached/index.ts)).

- **Mottagarna är kretsen, inte vänlistan, och det är hela skälet att den
  fick finnas.** En krets är högst 10 personer och man är med i högst tre
  (`circle_max_per_user()`). Notisen går till alla ens kretsar, ett utskick
  per krets så att trycket landar i rätt chatt, och den som delar två kretsar
  med avsändaren får den bara en gång. Vänlistan har ingen övre gräns, och
  samma notis över den hade varit "X pausar nu" igen med ett annat ord.
- **`profiles.show_stats` gäller inte, och det är ingen ny regel.**
  `get_circle_progress()` ignorerar redan flaggan med samma motivering: inne
  i en cirkel är din andel av ett mål ni satt ihop hela poängen. Det finns
  därför ingen personlig synlighetsväxel för de här notiserna — ska det
  finnas är det en ny flagga, samma linje som kretsmärket på vänkortet.
- **Taket är en primärnyckel.** `daily_goal_achievements (user_id, day)` är
  unik, så en person kan utlösa notisen en gång per dygn hur många pauser hen
  än lägger ovanpå. Det finns ingen `friend_pause_pings`-motsvarighet och det
  är inte en glömska: det som gjorde den tabellen nödvändig — en händelse som
  kunde fyra obegränsat — är borta.
- **Dagen är bedriftens egen, inte kretsens.** Det ser ut att motsäga regeln
  under *Circles* om att en dagsbedrift kräver en delad dygnsgräns, men den
  regeln gällde ett **delat tal**: potten summerar medlemmar mot varandra, och
  då måste alla mena samma sak med "idag". Den här bedriften jämför ingen med
  någon — den säger att Anna nådde *sitt* mål under *sin* dag, och bara Annas
  egen telefon avgör det. Ingen annan behöver vara överens, och därför behövs
  ingen delad gräns.
- **Summan kommer ur de egna `pause_sessions`**, samma källa som ringen på
  Hem (`get_daily_goal_progress`), så notisen kan aldrig påstå något som Hem
  motsäger. Den kom förr ur `circle_pause_ledger`, men med flera kretsar står
  samma paus på flera ledgerrader och "dagens summa" blev en fråga om vilken
  krets man menar.
- **Upptäckten sker i `recordPauseInCircle()`** ([lib/circles.ts](lib/circles.ts)),
  direkt efter `record_circle_pause` och inte före — bedriften räknas ur
  ledgern, och det är den raden som lägger pausen där. Enda stället båda
  pausflödena går genom, av samma skäl som funktionen finns.
  - **Ett eget RPC och inte en gren i `record_circle_pause`.** Det hade varit
    den naturligare platsen, men en ny parameter där skapar en överlagring i
    stället för att ersätta, alltså krävs ett `drop function` — och då måste
    hela kroppen kopieras in i den andra filen. Två kopior av den funktionen
    hade glidit isär vid nästa ändring i `circles.sql`. Priset är ett extra
    anrop per paus.
- **Klienten får inte påstå något.** Den skickar bara sin tidszon; summan,
  målet och jämförelsen läses i RPC:n. Samma princip som
  `record_circle_pause`, som bara tar emot ett `session_id` och läser längden
  själv.
- **Edge-funktionen talar aldrig med databasen.** Mottagarlistan och texten
  räknas fram i SQL och skickas med i anropet, så funktionen behöver ingen
  service-nyckel, kan inte läsa en profil, och kan inte skicka till någon SQL
  inte redan valt. Spärren är `x-pause-secret` mot `PAUSE_NOTIFY_SECRET` i
  dess miljö, och den deployas med `--no-verify-jwt` eftersom anroparen är
  Postgres och inte har någon användar-JWT. Den gamla
  `notify-friends-pausing` gjorde motsatsen och slog upp mottagarna själv.
- **Url och hemlighet bor i tabellen `notify_config`** (inga grants, läses
  bara av `security definer`-funktionen), inte som literaler i SQL-filen —
  filen ligger i git och hemligheten ska inte göra det. Är raderna ofyllda
  blir utskicket en tyst no-op i stället för ett fel vid varje paus.
- **Ingen pronomen i texten, och det är inte en stilfråga.** Appen lagrar
  inte någons pronomen och får inte gissa det ur ett användarnamn, så varken
  "her" eller "his" går att skriva. `today's` bär dessutom något rubriken
  behöver — vilken dag det gäller. Regeln gäller varje framtida notistext.
- **Ett tryck landar i kretsens chatt**, för det är vad notisen ber om och det
  enda stället i appen man kan säga något till en kretsmedlem — det finns
  ingen väg att skicka ett oombett meddelande till en vän. Kallstart hämtas
  med `getLastNotificationResponseAsync` bakom ett färskhetsfönster
  (`COLD_START_TAP_MAX_MS`): utan det hade ett enda tryck skickat appen till
  chatten vid varje start därefter.
- **`push_token` nollas vid utloggning**, i `signOut` och medan sessionen
  fortfarande finns. Det är lärdomen ur teardown-filen gjord till kod: en
  kvarlämnad token tar emot push långt efter att klienten slutat bry sig, och
  det var precis därför databasen måste rivas för hand förra gången.
- **Behörigheten frågas när man skapar eller går med i en krets**
  ([app/circle-create.tsx](app/circle-create.tsx),
  `handleAcceptInvite` i [app/(tabs)/circle.tsx](app/(tabs)/circle.tsx)). Den
  behövs utöver målsparningens fråga, för kretsnotisen handlar om *andras*
  mål — en medlem som aldrig satt ett eget dagsmål hade annars aldrig blivit
  tillfrågad.
- **`setNotificationHandler` skiljer på de två i förgrunden.**
  Dagspåminnelsen döljs (den som är i appen behöver ingen påminnelse om att
  öppna den); kretsnotisen visas (den handlar om någon annan, och att tysta
  den hade gjort funktionen sämst för den mest aktiva användaren). Skillnaden
  görs på `data.type`, vars sträng sätts i SQL och läses i
  `CIRCLE_GOAL_TYPE` — ingen typkontroll fångar ett stavfel över den gränsen.
- Tabellen har **inga grants** och klienten läser den aldrig, precis som
  `circle_pause_ledger`. Allt som ska visas av dagens siffror kommer redan ur
  `get_circle_progress()`. Därför finns den heller inte i
  [types/database.ts](types/database.ts).
- **Flödet i `circle_activity` får ingen rad.** Det var en möjlighet och inte
  ett förbiseende: dagens siffror står redan på kretsflikens *Today*-sida, så
  en rad per medlem och dygn hade lagt till upp till tio rader om dagen utan
  att visa något nytt — och begravt nivåhöjningarna flödet finns för.

**De två kandidaterna som stod här är byggda** — stödsvaret och den delade
pausinbjudan, se *De sociala notiserna* och *Pausa tillsammans*. Väntskärmen
som var pausinbjudans andra halva är riven: ingen väntar längre.

**Och några som är avfärdade, var och en av sitt eget skäl** — inte av ett
gemensamt tak, för skälen är olika:

- **"X pausar nu"** — det var just den som pepprade. N vänner × M pauser om
  dagen, utan övre gräns i någon av faktorerna.
- **Vänförfrågningar och kretsinbjudningar** — ingenting går förlorat på att
  se dem nästa gång appen öppnas.
- **Nivåhöjningar och veckans bedrift** — de är **inte** avfärdade för att de
  skulle peppra; båda är strängare takade än kretsens dagsmål (tio
  nivåhöjningar någonsin, en bedrift i veckan). Skälet är ett annat: de är
  *kretsens* händelser och inte en persons, de landar utan att någon
  mottagare kan göra något åt dem, och flödet i kretsfliken visar dem redan.
  Vill man ha dem är argumentet alltså helt annat än det som gäller här —
  läs inte den här raden som att de vore uteslutna på samma grund.

Allt det bärs av brickorna som finns: kuvert- och samtalskanalerna i Friends,
pricken på chattikonen i Circle, och flikradens två brickor.

**Flikbrickorna är siffror och ska förbli det.** De stod som ett `?` och
visade bara att *något* fanns. Det dolde en bugg: Circle-brickan
räknade enbart kretsinbjudningar, så ett läst chattmeddelande kunde omöjligt
få den att slockna — den som läste `?` som "nytt i chatten" fick en bricka som
aldrig gick ner, och det såg ut som att läsmärket var trasigt. Ett frågetecken
kan betyda vad som helst och går därför aldrig att motsäga; en siffra måste gå
ihop. Det var när den blev en siffra som chatten var tvungen att räknas med.

- **Circle grenar på samma villkor som fliken själv.** Fliken visar
  inbjudningar i tomvyn och bakom `+` i kretsraden, alltså så länge man är med
  i färre än tre kretsar. Brickan gör likadant: olästa chattmeddelanden räknas
  i **varje** krets man är med i, och pendande `circle_invites` räknas bara
  när det finns plats för en krets till.
  - Det andra ledet är en rättad bugg, inte en förenkling. Brickan räknade
    inbjudningar villkorslöst, så den som inte kunde gå med i fler fick en
    etta som ingenting i gränssnittet kunde släcka. Med tre kretsar ligger
    raden kvar som `pending`; fliken säger under kretsraden att den väntar
    och att man måste lämna en krets, men brickan räknar den inte.
  - **Regeln: brickan räknar det fliken visar.** Står det en siffra ska det
    finnas något att trycka på. Ändras grenen i `load()` ska den ändras i
    `fetchCircleBadge()` också — de två är ett par.
  - Olästa räknas med `countUnreadCircleMessages()`, exakt samma anrop som
    pricken inne i fliken gör, mot `circle_members.chat_read_at` (eller
    `joined_at` för den som aldrig öppnat chatten). Pricken står kvar:
    brickan säger *att* något finns, pricken säger *var* i fliken.
- **Friends = vänförfrågningar + öppna pausinbjudningar + oöppnade stödsvar**
  (förseglade inräknade).
  Inbjudningarna räknas med `countOpenPauseInvites()`, som är samma fråga
  som korten i fliken (`fetchIncomingPauseInvites`) — samma regel som Circle.
- **Bara det som väntar på ett svar räknas, aldrig det som bara hänt.**
  `circle_activity` fylls av varje paus och varje måländring och har inget
  läsmärke — en bricka som räknade flödet hade stått på ett tal för alltid och
  blivit omöjlig att nolla. Det är samma fälla som `?` var, bara med siffror.
- Taket är `9+` (`BADGE_MAX`), samma form som inkorgsbrickorna i Friends redan
  använder. Brickan har fast höjd, så det är bredden som växer med texten —
  en siffra som inte får plats i sin cirkel är den andra sidan av samma bugg
  som typskalans golv finns för att hindra.
- De två brickorna delar en `badgeStyle`. Två brickor på samma rad som ser
  olika ut är värre än en som ser fel ut; ändras måtten i den ena ska den
  andra följa med, och det gör den av sig själv nu.

Kretsinbjudningar syns alltså som förut först när mottagaren själv öppnar
appen. Följden är känd och accepterad. Kretsens chatt, stödförfrågningar,
stödsvar och pausinbjudningar knackar numera — se *De sociala notiserna*.

- **Alla skrivningar av `profiles.is_pausing` går genom
  [lib/pausingFlag.ts](lib/pausingFlag.ts).** Flaggan bär numera **en** sak:
  "pausing now" under en väns namn i Friends. (Den bar förr också triggern
  bakom vän-notisen, som bara fyrade på false → true; det är den halvan som
  försvann.) Den skrevs en gång med lösa `.update()` från tre ställen som inte
  inväntade varandra, och två HTTP-anrop har ingen inbördes ordning — ett
  `false` kunde landa efter det `true` det skulle föregått. En fjärde lös
  `.update({ is_pausing })` någonstans återinför det.
  - **Flaggan har ett utgångsdatum** (`profiles.pausing_until`,
    [supabase/pausing_flag.sql](supabase/pausing_flag.sql), november 2026,
    körs **före appen**). Skrivningen går genom RPC:n `set_pausing_state`
    med tre lägen, och servern sätter tiden: klockan går → till nästa lokala
    midnatt (en paus kan vara hur lång som helst, och vid midnatt blir den
    ändå en natt), klockan fryst → tio minuter
    (`BACKGROUND_RESTART_MAX_FROZEN_MS`), slut → `false`. Pausskärmen skriver
    läget vid varje fasbyte, bredvid Global Pause-rapporten. Dör appen släcks
    flaggan av sig själv i stället för att stå kvar tills appen öppnas.
    *Pausing now* läses **bara** genom `isPausingNow()` — en läsare som tar
    `is_pausing` rakt av visar den döda appens paus igen. En äldre app som
    skriver `is_pausing` direkt får 24 timmar av en trigger.
  - Pausskärmens montering sätter `true`, dess cleanup `false`. Tvångsstängs
    appen körs cleanup:en aldrig, så [app/_layout.tsx](app/_layout.tsx) nollar
    flaggan **en gång per appstart, villkorslöst**: vid start pausar man inte.
    Utan den stod en vän som pausande i all evighet. (Nollningen hade förr ett
    andra skäl — att en flagga som stod kvar på `true` gjorde övergången
    false → true omöjlig och därmed tystade nästa pausnotis. Det skälet är
    borta med notisen; det första räcker.) Fortsätter en lådpaus över
    omstarten sätts `true` igen när rutten monterar `/pausing`, och att den
    ordningen håller är just vad den delade kön är till för.
  - Städningen låg förr i krasch-återställningen, bakom både en checkpoint
    (som bara det manuella flödet skriver) och ett `duration < 5`-avhopp. Lägg
    den inte tillbaka där.
- **"pausing now" i Friends pollas var 5:e sekund**, inte bara via realtime
  ([`fetchPausingNow`](app/(tabs)/friends.tsx)). Realtime-kanalen på `profiles`
  kräver att tabellen ligger i publikationen `supabase_realtime`, och den är av
  som förval per tabell — utan pollningen gick statusen bara att framkalla med
  en dragning nedåt, eftersom `fetchAll()` bara körs vid montering och flikar
  inte avmonteras när man byter flik. **`profiles` ligger medvetet inte i
  publikationen:** RLS är på numera, men en policy släpper igenom varje rad
  till varje inloggad (kretsar, chatten och inbjudningarna läser namn och
  ansikte på icke-vänner), så realtime hade ändå skickat varje profiländring
  till alla. Fem sekunder är inte värt det. Se *Säkerhetshärdningen* nedan.
- **Statusraden under en vän visar bara veckans aktivitet** — *pausing now*,
  minuter, timmar, *paused yesterday*, *paused 6 days ago*, sedan ingenting
  (`STATUS_MAX_HOURS` = en vecka i `friendStatusText`). Återkopplingen var
  att en lång tid sedan senaste pausen gjorde läsaren själv omotiverad: en
  siffra om vad någon *inte* gjort. Grövre enheter (*2 weeks*, *1 month*)
  övervägdes och föll — de dyker bara upp när det gått länge och blir då
  listans tyngsta rader. En inbjudningsknapp med ord (*Invite*) där raden
  är tom prövades och togs bort; ⏸+ ser likadan ut på varje rad.

**Introduktionen bor i [app/intro.tsx](app/intro.tsx)**, med ett steg per
fil under [components/intro/](components/intro/). Den ersatte de gamla
`onboarding-flow.tsx` och `onboarding-complete.tsx`, som är raderade.

**Den är fyra skärmar: hälsning, namn, intentionerna, och det sociala.**
Intentionerna ([step-intentions.tsx](components/intro/step-intentions.tsx),
november 2026, på begäran) är profilens `IntentionSettings` i `bare`-läge,
med egna intentioner (emoji + namn); inget är förvalt, Next kräver minst en
vald, och varje tryck sparas direkt. **Namnet väljs här och inte vid registreringen**
(som bara frågar e-post och lösenord): namnsteget kräver ett namn och frågar
`username_available` före Next, med det egna nuvarande namnet som ledigt.
Tills dess bär profilen triggerns reserv (e-postens början). Den var åtta, sedan
fyra steg plus ett kvitto (hälsning, namn, lådan, dagsmål, kvitto). Lådsteget,
dagsmålet och kvittot togs bort på begäran: målet sätts på Hem (*Set a daily
goal*), och lådan går inte att välja i appen. I stället kom
[step-social.tsx](components/intro/step-social.tsx) — *Better together*, tre
block (**Friends / Support / Circle**) som tonar in efter varandra. Varje
block säger *vad* funktionen är och *varför* den finns; avsikten är det som
inte går att gissa sig till av knapparna senare. En första version hade en
liten attrapp att trycka i per funktion och var för pillig — man fick lära sig
attrappen före funktionen. Lägg inte tillbaka interaktionen. Sidan är sista
steget och sparar (`finish()`); ett upptaget namn visas där med en uppmaning
att gå tillbaka.

**Lådsteget är tillbaka, omskrivet** ([step-pod.tsx](components/intro/step-pod.tsx),
december 2026, på begäran), före det sociala steget och bara när lådan är ute
(`POD_LIVE`). *Got a PausePod?*: lådsidans ritade låda spelar ritualen i en
slinga och hälsar med namnet från namnsteget, och tre rader — *A tag on your
phone.* · *Phone in, lid on.* · *The pause saves itself.* *Set it up* öppnar
*Pod and Wi-Fi* ([app/pod-network.tsx](app/pod-network.tsx)) ovanpå
introduktionen — Bluetooth, lådan och dess WiFi, det en ny låda behöver
först (på begäran; lådsidans animerade inställning visar bara hur).
Bluetooth-frågan kommer alltså där, och bara för den som trycker. Tillbaka
därifrån står *Next →*. *Not yet* går vidare. v7:s
[step-box.tsx](components/intro/step-box.tsx), målsteget och kvittot ligger
kvar som oanvända filer.

**En växel för lådan: `POD_LIVE`** ([lib/podLaunch.ts](lib/podLaunch.ts)).
Den styr Settings PausePod-del (`POD_COMING_SOON = !POD_LIVE`), *Register a
Pause tag* på lådsidan och lådsteget. Står på `true` medan lådan provas —
**sätt `false` innan en butiksversion, om lådan inte går att köpa.**

**Lådan har ett namn** ([supabase/box_names.sql](supabase/box_names.sql),
[lib/boxes.ts](lib/boxes.ts), körs före appen). `boxes.name` (förval
*PausePod*) frågas en gång i parningens kvitto (*NAME YOUR POD*), och ändras
på tre ställen med samma ark ([components/box-name-sheet.tsx](components/box-name-sheet.tsx)):
Pod-raden på *Pod and Wi-Fi* (där namnet står i stället för `BOX001`), lådan
i listan under *Pod and Wi-Fi* i Settings (med en penna, utan Bluetooth —
namnet bor på servern), och *NEXT · Name your Pod* på *Pod and Wi-Fi*. Lådan
har ingen ägare: alla som registrerat en tagg i den eller pausat i den får
döpa om den (`rename_box`). En främmande låda i närheten visar sitt id och
går inte att döpa.

**Namnet kan inte frågas före taggen.** WiFi-inställningen sker bara mellan
telefonen och lådan, så servern vet inte att lådan är ens egen förrän en
tagg registrerats i den. Därför leder *Pod and Wi-Fi* vidare när WiFi
fungerar: utan tagg *NEXT · Register your tag* (till `/pair`, som frågar
efter namnet), med tagg och en namnlös låda *NEXT · Name your Pod*. Så hittar
den som kom från introduktionens *Set it up* hela vägen. Parningens *DONE*
går tillbaka dit man kom ifrån (`leave()`), inte till Hem — annars kastades
introduktionen bort.

Tidigare revs tre steg, och vart och ett hade redan en bättre hemvist:

- **Tema** — [app/onboarding.tsx](app/onboarding.tsx) (Settings) äger väljaren,
  valet sparas per enhet och gäller redan innan någon loggat in. Att fråga här
  var att låna ett val som inte var introduktionens.
- **Aktiviteter** — frågades innan användaren sett vad en paus är i den här
  appen, alltså exakt den sortens fråga som gör en tröskel hög.
  [app/pause.tsx](app/pause.tsx) ställer samma fråga i det ögonblick den
  betyder något, och Settings äger redigeringen inklusive egna aktiviteter.
  **Plusknappen vid `WHAT WILL YOU DO?` är därför ett frågetecken nu.** Pluset
  öppnade en lista att lägga till ur, och den listan står tom så fort alla
  aktiviteter är framme som förval — `All intentions have already been added.`
  var vad varje ny användare mötte. Tillägget sparades dessutom aldrig, så
  nästa paus började om från samma rad. Frågetecknet säger i stället var valet
  bor och leder dit (*GO TO SETTINGS*). Priset är att den som smalnat av sin
  lista inte längre kan plocka in en aktivitet bara för idag — den vägen går
  nu via Settings, och håller i stället.
  **Priset var att pausskärmens kategorirad blev tom**, eftersom
  `getSelectedCategories()` returnerade `[]` när inget sparats och raden
  renderas på `categories.length > 0`. Den grenen ger numera
  `DEFAULT_CATEGORIES` i stället — och den sitter kvar i `catch`, inte efter
  en längdkoll, just för att skilja "aldrig valt" (`readDoc` kastar) från
  "medvetet tömt i Settings" (ett sparat `[]`). Den som tömt sin lista
  behåller sitt val.
- **Stödförfrågningar** — visade ett story-kort för någon som ännu inte har en
  enda vän att fråga. Friends-fliken har en synlig plusknapp för samma sak, och
  den dyker upp när det finns någon att skicka till.

**Lådsteget är borta så länge lådan inte går att välja, och inte längre.**
Lådan är den enda delen av produkten som inte finns i telefonen, och den som
inte vet att den existerar hittar aldrig dit av sig själv. (Skälet var förr
också tummarnas grind, som ingen annanstans förklarades; tummarna är borta i
v8, och lådsteget ska skrivas om efter taggen när det kommer tillbaka.)

Wrapped introduceras ingenstans, och ska inte göra det: den sammanfattar en
historik som en ny användare per definition inte har. Samma logik som
kategorierna — ytan presenterar sig när den har något att visa.

**Och den går att hoppa över helt — på första sidan, ingen annanstans.**
*Set up later* uppe till höger i [app/intro.tsx](app/intro.tsx), bara på första sidan,
är en dörr och inte en nödutgång: man bestämmer sig innan man gått in. Ett skip
i foten på varje steg hade gjort flödet till något man förhandlar sig igenom.
Den hette inte *Skip for now* med flit — det gjorde målstegets länk, och två
sorters hopp med samma ord i samma flöde är precis det som gör en kort
introduktion förvirrande igen. Målsteget är borta, men ordet ska fortsätta
vara ledigt om det kommer tillbaka.

- **Skippet skriver inte `onboarding_completed`, och det är hela poängen.**
  Den flaggan betyder exakt en sak: att kvittots skrivning gått igenom. Sattes
  den av ett skip hade servern ljugit om att introduktionen körts, och
  eftersom det är samma flagga grinden läser hade användaren förlorat
  introduktionen för alltid i utbyte mot att slippa den en gång. I stället
  finns `deferIntro()`/`isIntroDeferred()` i
  [lib/introPrefs.ts](lib/introPrefs.ts) — per enhet, som temat och det
  parkerade målet.
- **Grinden i [app/_layout.tsx](app/_layout.tsx) läser båda och släpper förbi
  på endera.** Overlayen väntar också på båda: en gate som utvärderas innan
  AsyncStorage-läsningen landat skickar till `/intro` i en hundradel innan den
  ångrar sig, och blinket syns. `null` betyder "inte läst ännu" för båda.
- **Vägen tillbaka är *Finish setting up* under ringen på Hem**, i samma slot
  och form som *Set a daily goal* — den andra tystas medan den här syns, för
  två uppmaningar på samma rad är brus och målet är ändå ett av stegen bakom
  knappen. Den ligger **utanför** bådas grenar i
  [app/(tabs)/index.tsx](app/(tabs)/index.tsx): en skippare kan ha satt ett mål
  direkt på Hem, och en puff som bara renderades i den mållösa grenen hade
  försvunnit just när hen började använda appen. Den läses om vid varje fokus,
  eftersom flikar inte avmonteras.
- **Den går inte att avfärda, och behöver inte göra det:** den rivs av
  `finish()` när introduktionen faktiskt körts.
- **Introduktionen förifyller namn och foto ur den lokala profilen när den
  körs om.** Den som sköt upp introduktionen kan ha satt sitt namn i
  profilskärmen under tiden, och utan seedningen skriver `finish()` över det
  med sin fallback ur `user_metadata`. `'Yourself'` seedas inte — det är
  `getProfile()`s svar när ingen profil finns, alltså frånvaron av ett namn.
  Målet behöver ingen motsvarighet: `applyPendingDailyGoal()` skriver aldrig
  över ett mål som redan är satt.
- En egen rad i Settings för att köra om introduktionen finns **inte**. Puffen
  står kvar tills introduktionen är körd, så vägen är aldrig borta — en rad
  där vore en annan funktion (köra om den frivilligt), inte ett skyddsnät.
Grinden är oförändrad: `profiles.onboarding_completed` avgör, `AuthContext`
läser den, och `app/_layout.tsx` skickar den som inte kört den till `/intro`.
Flaggan sätts först i sista steget, tillsammans med namn och avatar — sätts
den tidigare och en uppladdning faller har användaren tappat sin chans att
fylla i namnet utan att veta om det.

`AuthContext` ser dessutom till att profilraden finns (insert om den saknas,
aldrig överskrivning). Det var förr onboardingens jobb ensamt; nu är det en
garanti som gäller även om introduktionen avbryts.

> **Obs:** [app/onboarding.tsx](app/onboarding.tsx) är **Settings**-skärmen
> trots filnamnet — den har aldrig varit onboarding och ska inte raderas.

**Lådläget går inte att välja i appen, och kommer inte att göra det.** WITH
PAUSEPOD i [app/pause.tsx](app/pause.tsx) är otryckbar, dämpad och säger
**COMING SOON**. Bakom den finns ingenting: `POD_COMING_SOON`, `sendSetMode`,
BLE-kollen, routningen till `/placeinbox` och hela `med-låda`-grenen i
`handleCheckIn` är borta sedan v8.5 (se *v8.5 tog bort appens lådflöde*).
Konstanten lovade att allt kom tillbaka i exakt samma skick om man släckte
den, och det löftet går inte att hålla när flödet inte finns.

Knappen **döljs inte**: att lådan finns är en del av vad appen är, och en
knapp som säger varför berättar det, medan en borttagen knapp bara gör
valskärmen till ett val mellan en sak. Vägen till lådan går via *How it
works ›* i Settings ([app/pod.tsx](app/pod.tsx)), och dess status via *Pod
and Wi-Fi ›* ([app/pod-network.tsx](app/pod-network.tsx)).

**Valskärmen går att stänga av: `SHOW_PAUSE_SETUP_VIEW`** i
[lib/pauseFlow.ts](lib/pauseFlow.ts) (står på `false`). Med `false` hålls
PAUSE på Hem in och
startar en lådlös paus direkt, och *I'll take a pause* efter ett stödsvar
(fem skärmar, alla via `openPauseStart()`) startar den utan att hållas —
de är redan ett avsiktligt val. Intentionen ställs då bara efteråt (se
taggarna nedan). Valskärmen står kvar i koden.

- **`startPhonePause()` är en kopia av `handleCheckIn`** (samma rutt,
  parametrar och händelse, plus `skipped_setup: true`) — ändras den ena måste
  den andra följa med.
- **Lådans väg går inte genom appen alls** (NFC-taggen, v8): ingen valskärm,
  ingen Bluetooth, inget `set_mode` — se protokolldelen.
- **Finish på pausskärmen hålls också in** ([app/pausing.tsx](app/pausing.tsx),
  båda knapparna — den under klockan och den i *PUT PHONE FACE DOWN*), och den
  är **röd** (`Palette.danger`), inte accent: att avsluta ska inte se ut som
  knappen man trycker på för att börja. Samma `finishPause` som förut; filen
  ändras bara i gest och utseende.
- **Ingen instruktion står under knappen.** Fyllningen säger själv att det är
  ett håll; först efter ett för kort tryck syns *Keep holding* en stund,
  svävande under knappen utan att ta plats i layouten (samma för CHECK IN).
  En permanent *Hold to start* stod där en kort tid och togs bort som störande.

**CHECK IN hålls in, den trycks inte.** `HOLD_TO_START` (på) i
[app/pause.tsx](app/pause.tsx) och `HOLD_TO_START_MS` (700, delad med PAUSE på
Hem i lib/pauseFlow.ts) gör knappen till en
[HoldToStartButton](components/hold-to-start-button.tsx): fyllning under
hållet, lätt haptik vid start och fast vid utlösning, *Keep holding* vid ett
för kort tryck, och knappens `activate`-åtgärd som direkt utlösning för
skärmläsare och brytarstyrning. Båda grenarna anropar samma `handleCheckIn` —
gesten är det enda som skiljer.

**Efter en paus: en ensam paus slutar på Hem.** Sammanfattningen
([app/pausesummary.tsx](app/pausesummary.tsx)) lämnar en lapp
(`setPendingPauseTag` i lib/pauseTags.ts) och byter sig själv mot Hem —
rutten dit sätts i app/_layout.tsx, som inte rörs. Hem läser lappen vid
fokus: klockan ringer, dagens siffra hämtas om efter 1,5 s så att strecken
stiger med pausen, och saknar pausen intention glider kortet *What did you
do instead?* upp underifrån ([components/pause-tag-sheet.tsx](components/pause-tag-sheet.tsx))
medan heron lyfts så att siffran och målraden syns ovanför det. En **delad**
paus stannar på sammanfattningen, för den har hjärtat till partnern — men
frågan ställs ändå på Hem: *Back to start* lämnar samma lapp (utan klocka,
den har redan ringt). Sammanfattningen handlar bara om vem man pausade med,
och frågan står på ett och samma ställe efter varje paus.

**Återkomsten ska belöna, och den gör det med fakta och färg — inte med
beröm.** Användare tyckte att efter-pausen var platt. Därför:

- **Siffran räknar upp på Hem.** Dagens förra summa står kvar tills pausens
  rad landat (`countHold`), sedan räknar siffran upp (`COUNT_UP_MS`) medan
  ringen glider efter, och när den landar kommer en haptik och en
  konfettiskur ur ringen — större om pausen tog en över dagsmålet.
- **Skuren** ([components/celebration-burst.tsx](components/celebration-burst.tsx))
  är wrapped-spektrumet, guldet och accenten, med fasta tal och **inget
  grönt** (grönregeln). Ingen skur med reducerad rörelse; haptiken står kvar.
- **Taggkortet svarar på ett val:** tiden står i grönt som kortets rubrik (se grönregelns femte undantag),
  chippen har var sin ton (`colorful` på `PauseTagChips`, samma
  toner som pausens kort i statistiken), och ett tryck fyller och studsar chippen, ger
  en skur och en haptik och byter frågan mot en rad som *Pages over
  scrolling.* (`REWARD_LINES`) innan kortet glider ner. Svaret är
  optimistiskt; faller sparningen visas felraden som förut. Raderna är tre
  till fyra ord, utan pronomen och utan bock.

**Efter en delad paus skickar man ett hjärta, inte en hälsning.** Ett
textfält på 200 tecken med *Send* och *Not this time* var för mycket att be
om precis efter en paus; nu är det ett hjärta som fylls vid ett tryck och
töms vid nästa. Det går till dem som redan slutat (deras rad i
`pause_sessions` är det hjärtat hänger på) och syns i statistiken som
avsändarens ansikte med ett litet hjärta, på mottagarens paus.

- **Egen tabell, `pause_cheers`** ([supabase/pause_cheers.sql](supabase/pause_cheers.sql),
  körs för hand efter `pause_invites.sql` och `sleep.sql`) — inte en ny
  `message_type` i `pause_messages`, vars check skapades utanför repot. Ett
  hjärta har inget innehåll och inget lästillstånd, och primärnyckeln
  `(session_id, sender_id)` gör att det finns ett per person och paus.
  Klientsidan är [lib/pauseCheers.ts](lib/pauseCheers.ts).
- Insert kräver `can_cheer()`: den andras paus, en riktig paus och inte en
  natt, i en delad paus man själv var med i. Bara avsändaren och mottagaren
  kan läsa raden.
- **Ingen notis.** Antalet hjärtan beror på hur aktiva andra är — se
  notisavsnittet högst upp.
- Gamla hälsningar ligger kvar i `pause_messages` men visas inte längre
  (november 2026): kuvertet på statistikens kort är borttaget, för tre
  oöppnade hälsningar från september–oktober låg begravda under dussintals
  nyare pauser. Tabellen och bucketarna `voice-messages`/`video-message(s)`
  rivs i en senare release; tills dess står de kvar i `ACCOUNT_BUCKETS`
  (contexts/AuthContext.tsx) och i `delete_my_account()`, som måste radera
  raderna eftersom de har `no action` mot profiles.
- Hjärtats kulör är `dangerSoft`, rosa: ett hjärta läses bara som ett hjärta
  i den färgen. Det är inte `danger`, som är Finish och raderingar.

**En paus utan intention kan taggas efteråt** — på Hem enligt ovan, efter
både ensamma och delade pauser: intentionerna som chips och ett *Skip*,
bara för pauser på minst en minut som startade utan intention, och aldrig som
ett hinder.
Skrivningen bor i [lib/pauseTags.ts](lib/pauseTags.ts) och är en enda:
`pause_sessions.intention` på en egen rad, med samma etikett pausskärmen
skriver. Tre saker att veta:

- **Sammanfattningen har inget sessions-id**; raden skrivs av pausskärmen i
  samma stund som `_layout.tsx` byter rutt, och ingen av dem rörs för det
  här. Raden letas upp — senaste egna paus med samma längd (±2 s) inom 15
  minuter, ett nytt försök efter 1,2 s. Hittas ingen sparas ingenting och
  kortet säger det.
- **Uppdateringen räknar ändrade rader** (`.select('id')`): RLS som nekar ger
  inget fel i PostgREST, bara noll rader.
- **I statistiken går taggen att sätta, byta och ta bort** på varje paus:
  taggen (eller *+ Add tag*) öppnar samma chips under kortet, och *Remove
  tag* skriver `null`. Där är id:t känt, så ingen rad letas upp. Chippen
  markeras oavsett om raden bär en etikett (`FOCUS`) eller ett id (`focus`,
  som lådflödets kö skriver).
- **Pausens kort i statistiken tar färg av taggen**: intentionens emoji i
  en tonad skiva, en ton över kortet och en kant i samma ton —
  `intentionTone()` i [components/pause-tag-chips.tsx](components/pause-tag-chips.tsx),
  samma ton som chippet på taggkortet efter pausen. Varje inbyggd
  intention har en egen kulör ur `INTENTION_TONES` — pastell i mörkt läge,
  samma kulörer djupare i ljust, eftersom tonen också är etikettens text.
  Egna intentioner får en av de tolv ur sitt id. Tonen följer
  kategorins id, inte dess plats i listan, så att den inte byter färg när
  någon ändrar sina val. En otaggad paus står i rummets blå med pausens
  symbol. Chippen under kortet är också färgade (`colorful`).
- **Diagrammet i statistiken är blått, och intentionerna står under det**
  ([components/pause-activity-chart.tsx](components/pause-activity-chart.tsx)):
  upp till fem rader med emoji, namn, ett tunt streck i accenten och talet,
  för perioden eller den valda stapeln. Otaggat står inte med. Staplar
  staplade i intentionernas toner prövades (också i pastell) och föll på
  begäran: för stökigt. Hems ring färgas inte heller — den svarar på *hur
  långt idag* och ska vara lugn bredvid PAUSE.
- **Statistikens hjärta är all tid någonsin** ([components/pause-total-heart.tsx](components/pause-total-heart.tsx)):
  *TOTAL TIME* och ett stort tal fritt på sidan, alltid timmar och minuter
  (`10h 32 min`), som tonar från en ljusare accent upptill via `#217bd4` till
  djup marin nedtill, med en mjuk skugga rakt ner för djup. Toningen är band
  om 1,5 pt av samma RN-text, var och en klippt till sin remsa (`FADE`,
  `BAND_PT`); 14 tjockare band gav synliga trappsteg. Det tonar fram och glider upp (1,6 s, en mjuk
  haptik) — känslan ska vara *mmm*, inte *ta-da*. Talet rörs inte av
  diagrammets bläddring, och bara pauser räknas. **Vanlig RN-text, inte
  svg:** svg-text med toning prövades två gånger och klippte slutet (`10h 0`)
  respektive centrerade fel. Det som föll på begäran: en ring mot milstolpar,
  ett räkneverk, svart text, en ljus toning, ett mörkt nattkort med klot och
  ljusreflex, och en glans i talet.
- **En lådpaus (`with_pod`) är ett vanligt kort med lådan i hörnet**
  ([components/pod-box-icon.tsx](components/pod-box-icon.tsx)): en liten
  ritad låda i ljus ek med displayens två blå streck, överst i kortets högra
  kolumn. Den ersatte den lilla ⏸-markeringen. Tre starkare varianter
  prövades och valdes bort på begäran: hela kortet i ek med eget brunt
  bläck, en ton av ek över kortet, och längden i en svart display i full
  storlek — alla var för starka bredvid resten av listan. Lådan är svg och
  inte renderingen som bild, eftersom bilden har en egen mörk botten.
- **Ett tryck vänder kortet** ([components/flip-card.tsx](components/flip-card.tsx)),
  och baksidan ([lib/pauseFacts.ts](lib/pauseFacts.ts)) har tre rader: en
  rekordrad som bara står när den är sann (längst hittills, längst den
  veckan, *your 3rd walk this month*, tidig/sen), ett citat, och när
  (`Tue 06:12 – 06:30`). Citaten (`PAUSE_QUOTES`, 50 st) är egna rader och
  tillskrivs ingen, och delas ut efter pausens plats i tidsordning — de
  första 50 pauserna får 50 olika. Uppskattningar per tagg (≈ 14 pages) och
  dagens summa stod där en kort stund och togs bort på begäran. Ett kort i
  taget står vänt.
- **Kretsen ser taggarna** (november 2026, på begäran) — se *Kretsens
  intentioner* under Circles. Flödet visar taggen läst ur pausen nu, så en
  tagg satt efteråt syns där; en egen intention står som *Other*.

**En paus startas på två sätt, och varje paus går bara en väg.** v8 har
NFC och WiFi, och tumplattorna är borta.

- **Lådans egen paus (NFC).** Telefonen bär en registrerad Pause-tagg. Läggs
  den i lådan slår lådan upp taggen (`box-tag`), visar **HI, <NAMN>**, och
  när locket stängs startar pausen — ingen app, ingen Bluetooth. Okänd tagg
  ger en QR-kod för registrering (`claim-tag`, [lib/tagPairing.ts](lib/tagPairing.ts),
  [supabase/tag_pairing.sql](supabase/tag_pairing.sql)). Lådan sparar pausen
  själv över WiFi, också när appen är stängd. **Appen får inget om den över
  Bluetooth**: `state` säger `idle` och lockhändelserna skickas inte medan en
  NFC-paus pågår (`phaseName()`, `tellApp` i `handleLid()`), annars hade
  appen hoppat in i sin pausskärm för en paus den inte ska spara.
- **Appens paus (helt i telefonen)**, [app/pausing.tsx](app/pausing.tsx):
  skärmen nedåt är locket, och lådan är inte inblandad. Den gick förr genom
  lådan över Bluetooth (`set_mode` → `phone_down` → locket →
  `session_ended`), och den vägen finns inte i någon ände längre — varken i
  firmwaren (v8.5) eller i appen.

**Ett stängt lock på en tom låda startar ingenting.** Det som i v7 var
tummarnas grind är nu taggen: utan en känd tagg i lådan händer ingenting när
locket stängs. Bara en *stängning* räknas — ett lock som redan var stängt vid
start startar ingen paus, så en omstart med telefonen i lådan loggar inget.

### NFC-pausens väg till databasen

Edge-funktionen `box-session` tar emot `{tag_uid, seq, duration_ms,
completed, ended_ago_ms}` med `x-box-id`/`x-box-key` (samma som `box-tag`)
och anropar `record_box_session()`. Den skriver en vanlig rad i
`pause_sessions` (`with_pod = true`, `source = 'nfc'`, `kind = 'pause'`,
`intention` null, dedupe på `box_seq = '<box>:<seq>'`), och för en avslutad
paus `record_circle_pause` och `record_daily_goal_reached` med Stockholms
tidszon. Raden når alltså kretsen, dagsmålet och **Global Pause** (triggern
`count_box_pause_in_global`) utan att appen är inblandad.

- **Funktionerna ligger i repot sedan december 2026**:
  [supabase/box_sessions_nfc.sql](supabase/box_sessions_nfc.sql)
  (`record_box_session_start()`, `record_box_session()`,
  `box_session_starts`, överlämningen) och
  [supabase/functions/box-session](supabase/functions/box-session/index.ts),
  hämtade ur databasen. Kör filen efter global_pause.sql och före appen, och
  deploya om `box-tag` (den anropar `note_pod_tag_seen`).
- **Startnotisen gör lådpausen synlig medan den pågår:** *pausing now* till
  midnatt i Stockholm (inte 00–05), och den anmälda står i Global
  Pause-rummet med en klocka som går (`report_global_pause('running')`).
  ON HOLD rapporteras inte — de högst 30 sekunderna syns inte, och det är
  valt.

### Lådan tar över en paus i appen

**En paus startad i appen kan lämnas över till lådan** (december 2026, på
begäran), för pauser tillsammans där man ändå vill använda lådan. Klienten i
[lib/podHandoff.ts](lib/podHandoff.ts), schemat i box_sessions_nfc.sql.

- *I'm pausing with my Pod* står under Finish i *PUT PHONE FACE DOWN*, bara
  för den som har en tagg och bara innan telefonens klocka gått. Appens paus
  sparas då inte, och skärmen följer lådans display: **PUT PHONE IN POD** →
  **CLOSE THE LID** (taggen läst, `note_pod_tag_seen` från box-tag) →
  **PAUSING IN YOUR POD** (startnotisen), och sedan Hem. *Pause with the
  phone instead* går tillbaka.
- **Appen frågar servern, inte lådan över Bluetooth** — servern vet att det är
  den egna taggen, och ingen Bluetooth-fråga behövs mitt i pausstarten.
- **Lådpausen blir en del av pausen tillsammans** (`shared_session_id`,
  `is_shared`), och servern sköter inbjudans bokföring när den slutar
  (gästens `finished_at`, värdens `closed_at`; tiden läggs till det appen
  redan skrivit).
- **Utan knappen fungerar det också** (`pod_shared_for`): har man gått med i
  en inbjudan, eller har en öppen dörr som värd, kopplas en lådpaus som
  startar då till den delade pausen. Öppnas appen efteråt ser pausskärmen att
  lådan tagit över (*YOUR POD TOOK OVER*) och kastar sin frusna paus — eller
  sparar den, om klockan hann gå en minut.
- I lådläget läser pausskärmen inte sensorn (telefonen ligger med skärmen upp
  i lådan) och skriver ingen checkpoint, och lämnas skärmen stängs inte
  inbjudan: lådan kan redan ha pausen. Händelserna är `pod_handoff_started`,
  `pod_handoff_cancelled` och `pause_handed_to_pod`.
- **Sluttiden är okänd efter en omstart.** Lådan har ingen klocka, så
  `ended_ago_ms` räknas ur `millis()`. Ligger pausen kvar i WiFi-kön över en
  omstart eller djupsömn — eller återställs den ur en checkpoint — skickas
  `0`, och pausen sparas som om den slutade när den laddades upp. Den kan då
  hamna på fel dag och missa (eller träffa) ett Global Pause-fönster.
- **Ingen intention, ingen "pausing now", ingen sammanfattning.** Appen vet
  inte att pausen pågår; den syns först i statistiken när den laddats upp.

### Lådsidan

**[app/pod.tsx](app/pod.tsx) visar vad lådan är och hur den ställs in**
(november 2026, på begäran), och nås från *How it works ›* i Settings
PausePod-del. Den är både en presentation och en bruksanvisning, med flit:
lådan skickas snart, och den som inte har en ska vilja ha en.

- **Två manus i samma scen**, *How it works* och *Set it up*
  (`SegmentedPill`). Ritualen är NFC-pausen (lock av, telefon in, lock på,
  telefon ut, telefonen efteråt); appens lådväg visas inte. *Peek, if you
  must* (ON HOLD som eget steg) togs bort på begäran — ON HOLD syns ändå en
  stund när locket lyfts i *Phone out*. **Telefonen vänds innan den läggs
  ner**: ryggen med taggen syns först, och den ligger med taggen nedåt
  mot lådans läsare. Taggen är ritad i appikonens stil och sitter längst ner
  på telefonen (kameran är toppen). **Den klistras på i inställningens
  steg *Tag on, phone in*** (ritualen visar den redan på plats): kameran går fram till platsen, som skiner, och
  dekalen kommer ner böjd, tar i med vänsterkanten och rullas fast mot
  högerkanten (det fasta urklippt fram till kontaktlinjen, resten en lös flik
  vriden upp kring den) — ett eget lager (`tag`), så att
  den kan röra sig själv. Inställningen följer
  firmwaren: **NO WIFI · SCAN TO SET UP** → lådans eget nät och sidan där
  man väljer WiFi → bocken och **CONNECTED** → taggen på telefonen och telefonen i lådan → **NEW
  TAG · SCAN TO PAIR** → telefonen ut ur lådan (samma telefon: den lyfta
  telefonen reser sig och blir attrappen, `morph` i pod-box-stage.tsx, och
  lägger sig platt igen efteråt), kameran läser koden och
  öppnar `/pair` (*Tag found.*, *It's yours.*) → telefonen
  tillbaka, och lådan säger **HI, <NAMN>** → locket på, och den första
  pausen startar (bocken, märket) som i ritualen. **DONE** står i grönt (november 2026, på begäran).
- **Lådan är ritad, inte fotograferad** — geometrin i
  [lib/podBoxArt.ts](lib/podBoxArt.ts) (ren data i snedprojektion, **i
  CAD:ens millimeter** sedan december 2026, på begäran: `pausepod_box.py` i
  lådans CAD-mapp — 220 × 130 × 70, locket 14, hörnradien 16, fasen 3,5
  längs botten och lockets överkant, displayfönstret 44 × 23 i träet med en
  fas och skärmen 2 mm in, utan ram, pausmärket nedsänkt i locket, USB-uttaget
  och laddhålet på högra gaveln, telefonen på täckplattan mot stoppet.
  Materialet är slätt beige utan ådring (på begäran; ekens ådring togs bort),
  bara ljuset ger formen; ingen sladd, för lådan behöver ingen. Skårorna på gaveln och den grå ramen finns inte på lådan och är
  borta. Displayens text blev ungefär en tredjedel mindre med det smalare
  fönstret) och rörelsen i
  [components/pod-box-stage.tsx](components/pod-box-stage.tsx). Scenen tar ett
  *läge* (lock, telefon och vilken sida som är upp, display, kamera) och
  glider dit; tidslinjen bor i sidan. Kameran zoomar bara in på taggen —
  aldrig på displayen (på begäran) — första gången telefonen syns, och då
  pulserar ett sken runt taggen (`tagGlow`) så att det syns vad den pekar
  på. Allt ritas dubbelt så stort och skalas ner så att det inzoomade är
  skarpt.
- **Displayen är firmwarens ord, en stor rad i taget**
  ([components/pod-screen.tsx](components/pod-screen.tsx)): HI,
  ON HOLD i honung, den gröna bocken, men kortade så att texten klarar 11 px
  utan zoom; ett långt namn krymper i stället för att klippas. Ändras en
  skärm i `.ino`-filen ska den ändras där.
- Lådan säger **HI** med användarnamnet (`profiles.username`), samma som Hem
  och samma som lådan själv visar. Inte den lokala profilens namn: det kan
  skilja sig från användarnamnet. (Ett påhittat *ANNA* prövades och togs
  bort.)
- **Ritualen slutar i telefonen** (*Check your phone*,
  [components/pod-app-peek.tsx](components/pod-app-peek.tsx)): en telefon
  framför lådan visar Hem, där ringen fylls med pausens tid, och sedan
  statistiken, som rullar ner till pauskortet med lådan i hörnet. Där
  mörknar skärmen och den senaste pausen lyfts ur den, förstoras in och ut
  och får gå utanför skärmens kant (en kopia i telefonens koordinater). Skärmarna
  ska se ut exakt som appens (på begäran), så de byggs av samma komponenter
  i telefonens fulla storlek och skalas ner; topbaren, flikraden och
  pauskortet är avskrivna med samma mått. Ändras Hem eller statistiken ska
  kopian följa med.
- Måtten är CAD:ens (locket 14 av kroppens 70, fönstret 23 högt). De var
  förut 12 och 20 av 74, på begäran; CAD:en vann på begäran.

BLE: Service UUID `12345678-1234-1234-1234-123456789012`,
Characteristic UUID `abcdefab-cdef-abcd-efab-cdefabcdefab` (notify + write).

## Ritualen (v8)

**NFC-pausen:**

1. Telefonen läggs i lådan → taggen läses (`TAG_POLL_MS` 150) → uppslag
   mot `box-tag` → **HI, <NAMN>**.
2. Locket stängs → pausen startar: bock → märket (`CER_END`, ~1,8 s;
   **CLOCK ON.** och uppräkningen togs bort i v8.4). Klockan går redan under ceremonin. Stängs
   locket medan uppslaget är på väg startar pausen när svaret kommer
   (`startWhenKnown`).
3. Locket öppnas → klockan fryser, **ON HOLD**, 30 s frist (`RESPITE_MS`).
   Stängs locket igen med taggen kvar fortsätter pausen.
4. Taggen borta i `TAG_GONE_MS` (1,5 s) med locket öppet = telefonen lyft
   → klar, `completed = 1`. Stängs locket över en tom låda: också klar.
   Går fristen ut: `completed = 0`.

**Appens paus:**

1. `set_mode:<läge>:<UP|DOWN>:<sekunder>` (innehållet parsas inte) →
   `AWAITING_LID`, `phonePlaced = false`, **PLACE PHONE IN BOX**.
2. `phone_down` → **CLOSE BOX**. `phone_up` tar tillbaka till **PLACE
   PHONE IN BOX**, och steget kan upprepas. Är appen tyst i
   `PHONE_WAIT_MAX_MS` (20 s), eller kopplas den ner, visar lådan **CLOSE
   BOX** ändå.
3. Locket stängs → `lid_closed`, och **i samma stund** `checkin_complete`
   och `session_started:<seq>`. Ingen incheckning: locket *är* den. Appens
   reducer ska ändå aldrig villkora på ordningen mellan de två.
4. Locket öppnas → `lid_opened`, **ON HOLD**, 30 s frist. Stängs det igen
   fortsätter pausen.
5. `phone_up` under `RESPITE` → klar, `completed = 1`. Går fristen ut:
   `completed = 0`. Appen skickar `phone_up` bara medan den vet att en
   session pågår — se [app/_layout.tsx](app/_layout.tsx)s lyft-detektering.

## Protokoll — Lådan → Appen (notify)

Gäller bara appens pauser. Under en NFC-paus säger lådan `idle` och inget mer.

| Meddelande | Betydelse |
|---|---|
| `hello:<box_id>` | Vid anslutning. `box_id` är chip-id:t, inte WiFi-identiteten `BOX_ID`. |
| `boxid:<BOX_ID>` | **v8.4+.** Lådans serverkända id (`BOX001`), direkt efter `hello`. Utan det hamnar samma fysiska låda i databasen under två olika id beroende på om det var lådan eller appen som skrev raden — appens `box_seq` var `62` och lådans `BOX001:62`, så dedupen på `(user_id, box_seq)` kunde inte se att det var samma paus. Eget meddelande och inte ett fält till i `hello`, eftersom parsern lägger ihop allt efter `hello:` till ett id. |
| `ready_to_close` | **v8.5+.** En känd tagg ligger i lådan med locket öppet, alltså pausen har **inte** börjat än (den startar när locket stängs). Appen kan visa *CLOSE THE POD TO START*. |
| `net:<uppe>:<sparat>:<i kön>:<nätnamn>` | **v8.5+.** Lådans nätverksläge, vid anslutning och när det ändras. `uppe`/`sparat` är `0`/`1`, `i kön` är antalet pauser som väntar på servern. **Nätnamnet ligger sist och kan innehålla kolon** — allt efter tredje fältet är namnet, samma regel som `hello`. Bärs av [app/pod-network.tsx](app/pod-network.tsx). |
| `state:<fas>:<elapsedMs>:<seq>` | Nuläge. Fas: `idle`, `checked_in`, `awaiting_lid`, `active`, `respite` (allt annat → `idle`, `showing_time` → `active`; en NFC-paus → `idle:0:0`). `checking_in` finns inte längre. |
| `battery:<0-100>` | Vid anslutning, sedan var 5:e minut |
| `checkin_complete` | Locket stängdes under `AWAITING_LID` (förr: tummarna höll färdigt) |
| `session_started:<seq>` | Klockan går, samma stund som `checkin_complete` |
| `lid_closed` / `lid_opened` | Hall-sensorn — bara under appens paus eller `AWAITING_LID` |
| `session_ended:<seq>:<durationMs>:<completed>:<ageMs>` | Färdig session. `ageMs` är `0` för färska och för återställda ur en checkpoint (lådan vet inte deras sluttid). |

`touch_begin`/`touch_end` skickas inte längre.

## Protokoll — WiFi från appen (v8.6+)

Det enda appen skriver till lådan sedan v8.5. Skärmen är
[app/pod-wifi.tsx](app/pod-wifi.tsx), nådd från *Set up Wi-Fi* / *Change
Wi-Fi* på statussidan; tillståndet bor i `wifiSetup` i
[context/BLEContext.tsx](context/BLEContext.tsx), textformaten i
[lib/bleProtocol.ts](lib/bleProtocol.ts).

| Riktning | Meddelande | Betydelse |
|---|---|---|
| app → låda | `wifi_begin` | Lådan (bara i `IDLE`) visar en sexsiffrig kod och söker nät. Pågår inställningen redan står samma kod kvar. |
| låda → app | `wifi_setup:ready` | Koden står på skärmen. Kommer inget svar på 6 s är firmwaren äldre (`unsupported`). |
| låda → app | `wifi_net:<rssi>:<öppet 0/1>:<nätnamn>` | Ett per nät, starkast först, högst 15. Namnet sist, kan innehålla kolon. |
| låda → app | `wifi_scan_done:<antal>` | Listan är komplett. |
| app → låda | `wifi_scan` | Sök igen. |
| app → låda | `wifi_ssid:<nätnamn>` | Det valda nätet. Eget meddelande, så att både namn och lösenord kan innehålla kolon. |
| app → låda | `wifi_join:<kod>:<lösenord>` | Koden är alltid sex siffror; allt efter den är lösenordet (tomt för öppna nät). |
| låda → app | `wifi_result:<…>` | `connecting`, `ok`, `wrong_password`, `not_found` (nätet syns inte, oftast 5 GHz), `failed` (kom inte in av annat skäl) — i alla tre står koden kvar — `wrong_code`, `locked` (tre fel kod; ny inställning först om 30 s), `expired` (5 min utan kommando), `busy` (en paus pågår), `no_ssid`. |
| app → låda | `wifi_cancel` | Lådans skärm går tillbaka. Skickas när skärmen lämnas. |
| app → låda | `wifi_status` | Lådan skickar `net:` igen. Appen frågar om inget `net:` kommit 2,5 s efter anslutningen — notiser före prenumerationen tappas. |

- **Koden på lådans skärm är grinden.** Länken är oautentiserad. "Locket
  öppet och en känd tagg" var första tanken och föll: lådan behöver nätet
  för att fråga servern om taggen, så den grinden gick aldrig att passera
  när den behövdes.
- **Lösenordet går okrypterat över Bluetooth.** Samma nivå som lådans öppna
  inställningsnät, men inför försäljning bör länken krypteras med
  BLE-parkoppling (LE Secure Connections, lådan visar parkopplingskoden).
  Det kräver att BLE-säkerheten provas på riktig hårdvara: API:t skiljer
  sig mellan arduino-esp32 3.2 och 3.3.
- **Nätet sparas bara om anslutningen gick**, också från inställningssidan
  (som förr sparade först, så att ett felskrivet lösenord låg kvar).
- **Fel lösenord sägs rakt ut**: lådan läser skälet ur WiFi-drivrutinens
  frånkopplingshändelse (`classifyJoinFailure()`), och appen, lådans skärm
  och inställningssidan säger *Wrong password* respektive *Network not
  found*. Sidan frågar lådan med `/status` medan den ansluter.
- **`POD_LIVE` är `true`** ([lib/podLaunch.ts](lib/podLaunch.ts)), så att
  *Pod and Wi-Fi* går att nå medan WiFi-inställningen provas. Sätt `false`
  innan en butiksversion, om lådan inte säljs än.
- **Text går genom UTF-8** (`textToBase64`/`base64ToText`). `atob` rakt av
  gjorde nätnamn med å, ä, ö fel, också i `net:`.
- Lådan sätter sin MTU till 185 (`BLEDevice::setMTU`); utan den kapades
  långa nätnamn och lösenord.
- **Lådan annonserar vidare medan en app är ansluten** (`onConnect` i
  `.ino`), och varje ny anslutning får sin egen handskakning
  (`newConnection`). Förr slutade den synas vid första anslutningen, så en
  kvarhängande länk — en app som laddats om i Metro eller dödats — gav *Pod
  not nearby* med lådan bredvid, och lådan har ingen omstartsknapp. Appen
  släpper dessutom sina egna kvarlämnade anslutningar innan den skannar
  (`connectedDevices` i BLEContext).
- Inställningsnätet (`PausePod-XXXX`, sidan på 192.168.4.1) står kvar som
  reserv. När en mobil anslutit till det byter lådans skärm till en andra
  QR-kod, **SCAN AGAIN**, som öppnar sidan — telefonerna gör det inte alltid
  själva.

## Protokoll — Appen → Lådan (write), före v8.5

**Inget av det här finns längre** — se *v8.5 tog bort appens lådflöde*.
Tabellen står kvar som historik.

| Meddelande | Skickas när |
|---|---|
| `set_mode:<läge>:<UP\|DOWN>:<sekunder>` | Paus vald i appen. Innehållet parsas inte. Skicka `set_mode:session:UP:0`. Gäller bara från `IDLE`. |
| `phone_down` | Telefonen ligger platt. Under `AWAITING_LID` sätter den `phonePlaced` (**CLOSE BOX**). **I `IDLE` gör den samma sak — den startar alltså ett försök utan `set_mode`.** |
| `phone_up` | Under `RESPITE` i appens paus: klar (`completed = 1`). Under `AWAITING_LID`: tillbaka till **PLACE PHONE IN BOX**. En NFC-paus rörs aldrig av den. |
| `session_ack:<seq>` | Varje gång ett `session_ended` tagits emot och sparats lokalt |

Allt annat (också `time_sync:`) ignoreras.

## Fyra krav som tappar data om de missas

Gäller appens pauser; NFC-pauserna har sin egen kö och dedupe på servern.

1. **`device.requestMTU(185)`** direkt efter connect, före
   `monitorCharacteristicForService`. Standard-MTU ger 20 byte nyttolast;
   `session_ended:12:1847000:1:0` är längre. iOS förhandlar upp automatiskt,
   Android gör det inte — meddelanden kapas tyst annars.
2. **Acka alltid**, efter att sessionen skrivits till lokal lagring — inte
   före. Lådans kö (`queueBuf`, max 50, skickas om efter 3 s utan ack) töms
   bara av `session_ack:<seq>`.
3. **Deduplicera på `seq`** — unik och stigande per låda, och delad med
   NFC-pauserna (samma `nextSeq`), så det blir luckor i appens följd.
4. **Sluttid = `Date.now() - ageMs`**, inte mottagningstiden.

**Inget av de fyra gäller appen längre.** De beskrev leveransen av en
lådsession över Bluetooth, och den finns inte i v8.5: lådan laddar upp sina
pauser själv över WiFi, och servern dedupar på `(box_id, seq)` i
`record_box_session()`. `requestMTU(185)` står kvar i
[context/BLEContext.tsx](context/BLEContext.tsx) — inget meddelande behöver
den bredden idag, men ett `net:` med ett långt nätnamn kan komma nära, och
en förhandling som redan är gjord kostar ingenting.

## Kända firmware-begränsningar (kan inte fixas i appen, bara hanteras)

- **`MIN_SESSION_MS = 5000`** är ett testvärde (sätt `60000` innan skarp
  drift). Kortare pauser kastas helt.

**v8.5 tog bort appens lådflöde i firmwaren.** Lådan har inte längre
`AWAITING_LID`, `set_mode`, `phone_down`, `phone_up`, `session_ack`,
`session_started`, `session_ended`, `checkin_complete` eller sin
Bluetooth-kö. En paus är antingen en app-paus (helt i telefonen) eller en
lådpaus (taggen, locket, WiFi) — aldrig båda, och appen startar aldrig en
lådpaus. `state` säger fortfarande alltid `idle`, med flit: en app som tror
att pausen är dess egen skulle fastna på pausskärmen i väntan på ett
`session_ended` som inte finns.

**Appsidan är röjd i samma andetag**, och det som försvann är borta och inte
parkerat — `app/placeinbox.tsx` och `lib/sessionOutbox.ts` är raderade,
lådgrenen i `app/pause.tsx` likaså, `context/SessionContext.tsx` är bara
reducern, `lib/sessionMachine.ts` har bara den lådlösa pausens faser
(`idle`, `active`, `respite`, `ended`), lyft-detekteringen i
`app/_layout.tsx` är borta tillsammans med dess outbox-tömning och
återanslutningsrutt, och `context/BLEContext.tsx` har inga sändare och
ingen meddelandeprenumeration kvar. `app/pausing.tsx` är pausskärmen och
står kvar; den har bara tappat sina lådgrenar.

Fem följder värda att känna till, så att de inte läses som buggar:

- **`BLEMessageContext` och `useBLE()` finns inte längre.** Allt lådan säger
  är tillstånd, inte händelser, och tillstånd bor i `useBLEControl()`:
  `serverBoxId`, `netStatus`, `batteryPercent`. Fanns det en prenumerant
  skulle den vänta på meddelanden lådan inte skickar.
- **Parningen i AsyncStorage (`paired_box_id`) är borta.** Den fanns bara
  för att hindra en främmande låda från att kapa skärmen med sitt `state`,
  och appen går inte in i någon lådas paus. Lådan säger vem den är vid varje
  anslutning.
- **SLEEP-kapseln efter en paus är borta** (`sleepable` i lib/pauseTags.ts
  och components/pause-tag-sheet.tsx). Den gällde bara en ensam **lådpaus**,
  och en lådpaus har ingen sammanfattning i appen. Vägen finns kvar där den
  hör hemma: statistikens kort (`tag_pause_as_sleep`).
- **`with_pod` skrivs aldrig av appen.** Pausskärmen skriver `false`, och
  `true` kommer bara ur `record_box_session()` på servern. Fältet är också
  borta ur händelserna `pause_mode_selected` och `pause_completed`, och
  `placeinbox_shown` loggas aldrig mer — lådgrenen av
  `analytics.pause_funnel` (`nadde_lada`) står tom för alltid, inte bara
  tills lådan går att välja.
- **`POD_COMING_SOON` är borta ur `app/pause.tsx`.** Konstanten lovade att
  lådläget kom tillbaka i exakt samma skick om man släckte den, och det
  löftet går inte att hålla när flödet inte finns. WITH PAUSEPOD-knappen
  står kvar som ren upplysning.

**Det som återstår på appsidan är nytt, inte återställt:** en skärm *CLOSE
THE POD TO START*, driven av `ready_to_close`, för den som lägger en olåst
telefon i lådan.

Protokollet och reglerna för pausposter bor i
[firmware/pausepod_firmware_v8/PAUSPOST_KONTRAKT.md](firmware/pausepod_firmware_v8/PAUSPOST_KONTRAKT.md).

## App-arkitektur, kort

- [context/BLEContext.tsx](context/BLEContext.tsx) — BLE-anslutning
  (singleton `BleManager`, kopplas aldrig ner vid backgrounding) och allt
  lådan säger om sig själv. Appen lyssnar, och skriver bara
  WiFi-inställningen (`wifiSetup`, se *WiFi från appen*).
  **Bluetooth startar först när *Pod and Wi-Fi* öppnas** (november 2026):
  managern skapas vid första användningen (`getManager()` i
  context/bleManager.ts), eftersom `new BleManager()` på iOS ställer
  Bluetooth-frågan, och den ska inte komma vid första appstarten för alla
  som inte har en låda. Anslut inte vid appstart igen.
  **Skanningen ger upp efter 15 s** (`SCAN_TIMEOUT_MS`, händelsen
  `box_scan_timed_out`) — förr letade den för alltid utan låda i närheten,
  också i bakgrunden. **Anslutningen ger upp efter 12 s**
  (`CONNECT_TIMEOUT_MS`, december 2026): hittad låda men en anslutning som
  hängde lämnade appen i "ansluter" för alltid — sidan sa *Bluetooth: Needed*
  och *Not nearby* med lådan öppen bredvid, och *Connect* gjorde ingenting
  eftersom spärren trodde att ett försök pågick. Bara en omstart hjälpte.
  Nu avbryts försöket, *Connect* är `reconnect()` som alltid släpper ett
  hängande försök och börjar om, sidan visar **CONNECTING** medan appen
  ansluter (`isConnecting`), och Bluetooth-raden säger *On* när managern sett
  att det är på (`bluetoothOn`). `bluetoothProblem` säger om Bluetooth är av eller
  nekat, och statussidan visar då *BLUETOOTH OFF* (letar själv när det slås
  på) eller *NO ACCESS* med *Open Settings* (försöker igen när appen kommer
  tillbaka) i stället för ett NOT NEARBY som inte stämmer.
- [lib/bleProtocol.ts](lib/bleProtocol.ts) — enda platsen som känner till
  exakt textformat för varje meddelande.
- [context/SessionContext.tsx](context/SessionContext.tsx) — håller den
  pågående pausens tillstånd ([lib/sessionMachine.ts](lib/sessionMachine.ts))
  så att det överlever ett skärmbyte. [app/pausing.tsx](app/pausing.tsx)
  dispatchar, `app/_layout.tsx` läser `phase === 'ended'`.
- [app/pod-network.tsx](app/pod-network.tsx) — lådans nätverksstatus, nådd
  via *Pod and Wi-Fi ›* i Settings: lådan i ett sken (rummets kulör eller
  `warning`), svaret i ett ord, och en panel med kedjan Bluetooth → lådan →
  Wi-Fi (plus batteri och väntande pauser), så att det syns om Bluetooth är
  på eller behövs (december 2026, på begäran). Den säger aldrig något den
  inte vet och aldrig *varför* wifi inte fungerar. *Set up Wi-Fi* / *Change Wi-Fi*
  leder till [app/pod-wifi.tsx](app/pod-wifi.tsx), där nätet ställs in
  över Bluetooth.
- [lib/notifications.ts](lib/notifications.ts) — enda stället som rör
  notis-API:et: den lokala dagspåminnelsen, push-token, Android-kanalerna och
  vad som händer när en push landar eller trycks på. Se notisavsnittet högst
  upp innan något läggs till här.
- [app/pausing.tsx](app/pausing.tsx) — **skärmen nedåt är den lådlösa
  pausens lock.** Klockan går bara medan telefonen ligger nedåtvänd
  (`PHONE_RESTED`); vänds den upp eller lyfts den fryser den
  (`PHONE_LIFTED`) i samma `respite`-fas och samma `pausedMs`-bokföring som
  lådans lock använder. Regeln behöver aldrig skilja på låst skärm och
  appbyte — en nedåtvänd telefon går inte att scrolla i — vilket är tur,
  för `AppState` ger identiska signaler för de två på båda plattformarna.
  Tecknet på `g.z` är spegelvänt mellan iOS och Android, se `isFaceDown` i
  [lib/tilt.ts](lib/tilt.ts). **Lämnas appen räcker inte nedåtvänd — telefonen
  måste också ha stått still** den senaste sekunden (`rotationRate` och
  `acceleration` under `STILL_MAX_*`). Utan det gick det att hålla telefonen
  nedåtvänd i luften, byta app och scrolla medan klockan gick, eftersom
  sensorn tystnar i bakgrunden och lyftet aldrig kom. Trösklarna är
  startvärden; `pause_left_app` loggar topparna så att de kan kalibreras och
  så att det syns om ärliga pauser (en soffa, en säng) fryses av grinden.
  **I bakgrunden får sensorn starta klockan igen bara om telefonen lagt sig
  still** (`appActiveRef`, `assessSettled`, händelsen
  `pause_settled_after_leave`). Sensorn levererar 0,3–1 s efter att appen
  lämnats, och utan villkoret "lades" en telefon som hölls nedåtvänd i
  luften när hemknappen trycktes ner igen 400 ms efter att grinden fryst
  den — sedan tystnade sensorn och klockan gick medan man scrollade. Att
  förbjuda omstarten helt prövades och var fel: samma omstart räddade
  ärliga pauser i testveckan, dels Android-telefoner vars accelerometer
  brusar över grinden på ett bord (0,3–0,6 m/s² vid 0,02°/s), dels telefoner
  som låses i samma rörelse som de läggs ner. Provet läser därför bara
  gyrot, i ett kort fönster (`SETTLE_WINDOW_MS`). **Omstarten gäller bara
  ett kort avbrott:** har klockan stått frusen längre än
  `BACKGROUND_RESTART_MAX_FROZEN_MS` (10 min) startar den bara om appen
  öppnas och telefonen läggs ner igen (händelsen `pause_restart_blocked`).
  Utan taket gick en paus som frös 21:56 igång igen 01:04, när iOS väckte
  appen en stund och telefonen låg på nattduksbordet — natten räknades som
  paus och vännen stod som *pausing now*. Natten undantas: där är omstarten
  efter ett uppvaknande hela poängen. **En beröring medan klockan går fryser
  den** (`freezeOnTouch`, händelsen `pause_touched`), för ett bord rör aldrig
  skärmen, och klockan går igen först när telefonen vänts upp och lagts ner
  på nytt. Systemknapparna ligger utanför appen, så **på Android är
  navigeringsfältet gömt medan klockan går** ([lib/pauseNavBar.ts](lib/pauseNavBar.ts),
  `expo-navigation-bar`), och svepet som tar fram det fryser klockan på samma
  sätt (`source: 'nav_bar'`). Beteendet är `inset-swipe` — med
  `overlay-swipe` visas fältet ovanpå appen utan att appen får veta det.
  Modulen läses valfritt, så en dev-build utan den kör som förut i stället
  för att krascha. Med gestnavigering går hemsvepet troligen igenom direkt
  även med dolt fält; där är det stillhetsgrinden som gäller. iOS
  hemindikator går inte att gömma så att svepet syns för appen.
  Det som återstår är inte vattentätt: lägg
  telefonen nedåt, lås, vänd upp och lås upp så går klockan medan man
  scrollar. Riktig spärr kräver Screen Time (iOS) respektive
  `startLockTask()` (Android) — det är den gränsen lådan finns för.
- ~~`app/placeinbox.tsx`~~ — `standing`/`phonedown`-ritualen fram till
  locket stängs, plus `abandoned` när lådan tystnat. **Raderad** med appens
  lådflöde (v8.5). Lutningsdetekteringen i [lib/tilt.ts](lib/tilt.ts) står
  kvar för pausskärmen, men bara `isFaceDown()` — `tiltDegrees()` hade bara
  den här skärmen och lyft-detekteringen som läsare och är borta.
  Beskrivningen nedan gäller den raderade skärmen, och sparas eftersom
  avvägningarna gäller igen om en lådritual någon gång byggs i appen.
  - **Steget går åt båda håll:** reses telefonen upp igen (≥ 45° i 0,5 s) går
    vyn tillbaka till `standing`, för instruktionen ska alltid stämma med var
    telefonen faktiskt är. Glappet mot nedläggningens 8° är hysteresen — utan
    det vippar vyn på mätbrus. Detektorn lever bara medan reducern står i
    `awaiting_lid`: med locket stängt ligger telefonen i en låda som kan
    lyftas och bäras, och lutningen betyder då ingenting.
  - Vändningen skickas till lådan som `phone_up`, som nollar dess
    `phonePlaced` och tar displayen tillbaka till **PLACE PHONE IN BOX**. Det
    är därför fasen, inte meddelandet, som bär innebörden i protokollet:
    `phone_up` betyder "telefonen ligger inte ner" och får olika konsekvens i
    `RESPITE` och `AWAITING_LID`.
  - `awaitLidSinceRef` + `boxSawPhoneDownRef` är appens kopia av lådans
    `phaseStartMs` + `phonePlaced`, och finns för att fristen är ett **ankare,
    inte en omstart**. Firmware kör `setPhase(AWAITING_LID)` bara vid
    `set_mode`, vid ett `phone_down` som ändrar `phonePlaced` från false,
    vid `phone_up` som ändrar den från true, och (v8) när appen varit tyst i
    `PHONE_WAIT_MAX_MS` eller kopplats ner medan `phonePlaced` var false.
    (`checking_in` → `awaiting_lid` fanns i v7 och är borta.) Appen måste flytta sitt ankare på exakt de tillfällena och
    inga andra: startade den om vid varje vippning kunde skärmen stå kvar
    minuter efter att lådan gått till loggan, och nöjde den sig med ett fast
    ankare skulle den ge upp medan lådan fortfarande väntade.
- [app/_layout.tsx](app/_layout.tsx) — global `phase === 'ended'` → reset +
  navigering till `/pausesummary`, oavsett monterad skärm, plus
  krasch-återställningen. Routningen vid återanslutning och lyft-detekteringen
  (`phone_up`) är borta med lådflödet.
  **En dagpaus som dog sparas till sista pulsen, och ingen frågar** (november
  2026). En fråga om när telefonen lyftes byggdes och togs bort på begäran:
  utan spärr gick den att fuska med (svep bort appen, välj en sen tid), och
  spärren — batterinivån vid pulsen, `expo-battery` — var för omständlig
  för ett ovanligt fall. Priset är att en paus där batteriet tog slut sparas
  för kort. Det synliga problemet, en vän som stod som pausande, löses av
  flaggans utgångsdatum i stället.
- [app/pausesummary.tsx](app/pausesummary.tsx) — tar emot, beslutar
  ingenting. Siffra + mening överst, detaljer (kategori, partnerstatus,
  hjärtat) därunder.

### Säkerhetshärdningen

[supabase/security_hardening.sql](supabase/security_hardening.sql) (november
2026, före lansering) täpper tre hål utan att ändra vad appen gör:

- **Ingen kan godkänna sin egen vänförfrågan.** Bara mottagaren får
  uppdatera, bara till `accepted`, och bara kolumnen `status`. En insert
  måste vara `pending`. Förr kunde avsändaren sätta `accepted` själv och då
  läsa mottagarens pauser.
- **`profiles` har kolumnbehörigheter.** Raderna är läsbara för alla
  inloggade, men `push_token` (push till vem som helst via Expo) och de
  olästa kolumnerna går inte att välja. **En ny kolumn måste läggas till i
  `grant select (...)` i filen**, och `select('*')` mot profiles fungerar
  inte. `tz_offset_minutes` och `daily_target_seconds` står med för att RPC:er
  som körs som anroparen läser dem.
- **Stödsvarens media läses bara av avsändaren och mottagaren** — policyn
  går genom `support_responses` med dess RLS, alltså också förseglingen.
  Klienten hämtar signerade länkar (`signSupportMediaUrls` i
  lib/supportMedia.ts) och faller tillbaka på den publika URL:en.
  [supabase/security_private_media.sql](supabase/security_private_media.sql)
  gör bucketen privat och körs **först när alla har en app med
  signeringen** — en äldre app spelar annars inte upp någonting.

### Rapportera, blockera och användarvillkoren

Krav från Google Plays regler för användargenererat innehåll (november
2026), och det ska stämma med villkoren på
`joinpausepod.com/privacypolicy/#terms`. Schemat i
[supabase/moderation.sql](supabase/moderation.sql) (körs **före appen**, och
därefter `profiles_search.sql`, `global_pause.sql` och `social_notify.sql`
igen, som läser `private.blocked_pair()`), klienten i
[lib/moderation.ts](lib/moderation.ts) och arken i
[components/moderation.tsx](components/moderation.tsx).

- **Var det finns:** långtryck på någon annans innehåll ger bara *Report* —
  chatten, en väns stödförfrågan, och de fyra visningsskärmarna för stöd
  (brev, foto, röst, video). ⋯ på en person ger *Report* och *Block*: uppe
  till höger på profilkortet ([components/profile-card.tsx](components/profile-card.tsx)),
  och på raderna i *Add friend*-sökningen, som inte har något kort. Kortet
  öppnas med ett tryck på en vän eller förfrågan i Friends och på en medlem
  i kretsens medlemslista; där ligger det ovanpå listan (`inline`) och visar
  kretsarna och *Add friend*. ⋯ stod först på varje rad i vänlistan och
  flyttade till kortet på begäran, och *Remove friend* flyttade in i samma
  meny (neutral, överst) — kortet är personen, menyn relationen. Kortets
  *Invite to circle* har PAUSE-knappens material och versaler, och *Add
  friend* på en kretsmedlems kort är fylld i rummets `hue` — grön i Kretsen,
  under grönregelns tredje undantag (rummet, inte en bekräftelse). Båda på
  begäran.
  *Blocked users ›* står i profilen ([app/blocked-users.tsx](app/blocked-users.tsx)).
- **`useModeration()` är en hook, inte en provider**, så att arket tillhör
  rummet det öppnades från. `moderation.element` ska stå i skärmens rot och
  inte i en ScrollView (toasten är absolut), och arket öppnas med en paus
  efter ett annat Modal — två Modal ovanpå varandra fungerar inte på iOS.
  Undantaget är `inline`: då ritas arket som ett lager inne i ett Modal som
  redan står uppe, och det används i kretsens medlemslista så att arket
  lägger sig ovanpå listan i stället för att ersätta den.
- **Blockeringen gäller åt båda hållen, utom i kretsen.** Vänskapen och
  väntande inbjudningar rivs av en trigger, ny vänförfrågan och nytt stöd
  spärras, och personerna syns inte i sökningen, i Global Pause-rummet eller
  i kretsens flöde. I en delad krets ligger båda kvar, och bara den som
  blockerat slipper den andras chattmeddelanden (och chattnotisen). Den
  blockerade får aldrig veta. Unblock lägger inte tillbaka vänskapen.
- **`private.blocked_pair()` ligger utanför `public` med flit**: i `public`
  hade den gått att anropa över PostgREST och svarat på om någon blockerat
  en.
- **`reports` läses bara i dashboarden** — insert-grant, ingen select.
  Appen rapporterar genom `report_content`, som slår upp vem som skrev
  innehållet och sparar en kopia (`content_snapshot`): raderas meddelandet
  ska granskningen ha något kvar. Det är det enda stället appen kopierar
  någons text, och det är skälet. En trigger postar till edge-funktionen
  `notify-report`, som skickar push till kontona i
  `notify_config.report_admin_ids` och mejl via Resend om `RESEND_API_KEY`
  är satt. Den pushen är granskarens och räknas inte bland appens notiser.
- **Villkoren godkänns en gång** (`profiles.terms_accepted_at`, satt av
  servern i `accept_terms()`). Registreringen kräver kryssrutan för alla tre
  vägarna; e-postkontot bär tiden i `user_metadata` tills en session finns,
  Google och Apple i minnet. Alla andra möts av
  [components/terms-gate.tsx](components/terms-gate.tsx), ett lager över
  hela stacken i app/_layout.tsx, så att ingen väg in går förbi det. Ett
  läsfel släpper förbi, samma linje som `onboarding_completed`.

### Inloggningen: e-post, Google, och Apple på iOS

**Sign in with Apple finns på inloggningen och registreringen, bara på iOS**
(november 2026): Apple kräver den (guideline 4.8) när Google erbjuds.
Native, genom `expo-apple-authentication` och
`supabase.auth.signInWithIdToken` ([lib/appleAuth.ts](lib/appleAuth.ts)) —
ingen webbläsare, till skillnad från Google. Knappen är Apples egen
([components/apple-sign-in-button.tsx](components/apple-sign-in-button.tsx)),
inte en ritad: Apple granskar utseendet. Kräver Apple-leverantören i
Supabase med bundle-id:t som Client ID.

**Android-paketet heter `com.pausepod.app`**, samma som appen i Play
Console (ett paketnamn går aldrig att byta där). iOS bundle-id:t är
fortfarande `com.pauseprojectmaja.Pauseapp`, och de två behöver inte vara
lika. `google-services.json` måste vara Firebase-filen för
`com.pausepod.app`, annars faller Android-bygget.

### Radera kontot

**Längst ner i profilen, sista raden i panelen *Account*** (november 2026,
krav från App Store och Google Play). Panelen är *Blocked users ›*, *Log
out* och *Delete account* (i `danger`) med hårfina linjer emellan, i stället
för tre lösa knappar i olika former. *Privacy Policy · Terms of Use* står
som en tyst rad sist i Settings (`openPrivacyPolicy`/`openTerms` i
components/terms-checkbox.tsx). *Delete account* → *Delete your account?* med vad som
raderas → en nedräkning från 5 med *Cancel* → raderingen, och grinden skickar
till inloggningen. `deleteAccount` i [contexts/AuthContext.tsx](contexts/AuthContext.tsx),
`delete_my_account()` i [supabase/delete_account.sql](supabase/delete_account.sql)
(körs för hand **före appen**).

- **Filerna raderas av klienten först**, mappen `<user_id>/` i varje bucket:
  `storage.objects` går inte att radera med SQL. Bästa försök — en fil som
  inte gick får inte stoppa raderingen.
- **Kretsen överlever den som skapade den.** `circles.created_by` är
  `on delete cascade`, så funktionen går ur varje krets med `leave_circle`
  och flyttar `created_by` till ägaren innan profilen raderas.
- `friendships`, `pause_sessions` och `pause_messages` har `no action` och
  raderas för hand; resten följer med profilen. Chatten och flödet står kvar
  som *Someone*, och `app_events` blir anonyma.
- **En ny tabell med `no action` mot profiles stoppar raderingen** — lägg
  den i funktionen.
- Kön i lib/analytics.ts töms på kontots rader (`forgetAnalyticsUser`), annars
  stoppar de kön för nästa konto på telefonen.
- **Apple-kopplingen återkallas först**, för konton som loggat in med Apple
  (Apples krav): Apples ark visas en gång till för en färsk engångskod, och
  edge-funktionen `revoke-apple` byter den mot en token och återkallar den
  med nyckeln i Supabase-hemligheterna (`APPLE_*`). Stängs arket raderas
  ingenting. Misslyckas återkallelsen raderas kontot ändå
  (`apple_revoke_failed`).

### Användarnamn är unika, skiftlägesokänsligt

`profiles.username` bär ett unikt index på `lower(username)`
(`profiles_username_lower_key`, [supabase/usernames.sql](supabase/usernames.sql)).
Skalet är vikt och inte exakt därför att sökningen är det: `search_profiles`
matchar med `ilike`, så `Maja` och `maja` hade annars kunnat finnas samtidigt
och båda kommit tillbaka på samma sökning — i just de två lägen där man väljer
en människa på namnet (add-friend, circle-invite).

Profilraden skapas av triggern `on_auth_user_created` →
`handle_new_user()`, i **samma transaktion som `auth.users`-raden**. Allt den
kastar sänker alltså hela registreringen, och GoTrue rapporterar den sortens
fel som sitt generiska "Database error saving new user" — en text som inte går
att göra begriplig i efterhand. Därför ger den ett upptaget namn en siffra
(`maja` → `maja2`) i stället för att fela.

**Den siffran är ett skyddsnät, inte flödet.** Tre ställen ska fånga krocken
innan den når dit, och alla tre använder
[lib/username.ts](lib/username.ts) så att formuleringen är en och samma:

- Introduktionens namnsteg ([components/intro/step-profile.tsx](components/intro/step-profile.tsx))
  frågar `username_available` före Next. Registreringen frågar inte längre
  efter ett namn; [contexts/AuthContext.tsx](contexts/AuthContext.tsx)s
  `signUp` kontrollerar bara om den får ett. `null` från den frågan betyder
  "vet inte" (nätet), inte "upptaget" — då fortsätter registreringen och
  skalet i databasen får avgöra.
- [app/intro.tsx](app/intro.tsx)s `finish()` känner igen `23505` och ber
  användaren trycka på *Name* i kvittot i stället för att visa
  Postgres-texten.
- [app/profile.tsx](app/profile.tsx)s `handleSave` **läser sitt `error`**. Den
  gjorde det inte förut: resultatet kastades bort, skärmen sa "Saved!" och
  `originalName` flyttades fram, så en omdöpning till ett taget namn försvann
  tyst vid nästa inläsning. Ett `.update()` mot `profiles` vars fel inte läses
  är den buggen på nytt.

`username_available` är `security definer` och utdelad till **`anon`** — den
som ska fråga har per definition inget konto än. Den lämnar ut att ett exakt
namn är taget, och ingenting annat: inga rader, inga id:n, ingen lista.

## Statistik — två källor, bara en av dem retroaktiv

**Paustiden har alltid funnits.** `pause_sessions` skrivs från pausskärmen
([app/pausing.tsx](app/pausing.tsx)), krasch-återställningen
([app/_layout.tsx](app/_layout.tsx)) och — sedan v8.5 — lådans egen
`box-session` på servern, och har gjort det sedan början. Hur ofta
någon pausar och hur länge går alltså att läsa bakåt i tiden utan att något
behöver byggas — [supabase/analytics.sql](supabase/analytics.sql) är bara
vyer över rader som redan ligger där.

**Funktionsanvändningen hade aldrig någon logg.** Vilka skärmar folk öppnar,
var i introduktionen de hoppar av, hur många försök som faller på en tyst
timeout i lådan — ingenting av det lämnade ett spår. Det är det
[supabase/app_events.sql](supabase/app_events.sql) och
[lib/analytics.ts](lib/analytics.ts) finns för, och **talen börjar på noll
den dag en version med dem är ute.** Det går inte att räkna fram i efterhand,
och ett tomt `app_events` före det datumet är inte en bugg.

Tre regler bär händelseloggen:

- **Vyerna ligger i schemat `analytics` och har inga grants.** De aggregerar
  alla användares rader tvärs över RLS, en vy kör med sin ägares rättigheter
  (`security_invoker` är av som förval), och Supabase delar som förval ut
  select på nya objekt i `public` till `anon` och `authenticated` — en sådan
  vy i `public` vore en publik dump av hela användarbasen. Flytta dem inte
  dit, och grant:a dem inte till `authenticated` "bara för en adminskärm": en
  adminskärm behöver en `security definer`-RPC som kontrollerar *vem* som
  frågar.
- **`app_events` är skriv-bar och inget annat för klienten.** Bara
  `grant insert`, RLS med `user_id = auth.uid()`, ingen update och ingen
  delete. Appen har ingen skärm som läser loggen, och en logg man kan skriva
  om är ingen logg.
- **`track()` får aldrig kasta och aldrig vänta.** Den anropas från
  renderingar, knapptryck och BLE-callbacks. Kön är beständig och skickas i
  batch, och `occurred_at` sätts vid händelsen och inte vid inserten — samma
  skillnad som lådans `ageMs` bär. Raderna saknar `user_id` tills
  `AuthContext` avgjort sessionen och fylls i av `setAnalyticsUser` efteråt;
  de som aldrig får en ägare skickas aldrig.

**Vyerna droppas före sitt `create`, och det är inte slarv.** `create or
replace view` får bara *lägga till* kolumner sist: den vägrar byta datatyp
("cannot change data type of view column") och vägrar skjuta in en kolumn i
mitten — det senare med det förvirrande felet "cannot change name of view
column X to Y", som egentligen betyder att kolumnlistorna hamnat i otakt från
den punkten. Båda är helt normala ändringar i en analysvy, och utan droppen
blir filen omöjlig att köra om. En vy har ingen egen data, så droppen kostar
ingenting. Undantaget är grindarna nedan: de droppas **inte**, eftersom de
andra vyerna hänger på dem, och de behöver det inte heller — de är
`select *` och kan bara växa på slutet.

**Testkonton utesluts, de raderas inte.** `analytics.excluded_users` är
listan, och varje vy läser genom en av grindarna `counted_profiles`,
`counted_sessions` eller `counted_events` — aldrig `public.profiles`,
`public.pause_sessions` eller `public.app_events` direkt. En ny vy som
glömmer grinden räknar testkontona igen, och ingenting felar. Listan bor i
`analytics` och inte som en kolumn på `profiles`: appen ska inte kunna läsa
vilka konton som är testkonton, och "räknas inte i statistiken" är ett
påstående om analysen snarare än om användaren. Tabellen har medvetet ingen
främmande nyckel mot `auth.users` — raderas ett testkonto på riktigt nollas
`app_events.user_id` i stället för att försiktigt försvinna, och
uteslutningen måste överleva kontot. Frågorna för att hitta och utesluta dem
står i [supabase/analytics-queries.sql](supabase/analytics-queries.sql),
avsnitt 10.

**Skärmvisningarna räknas på ett enda ställe** — rutt-lyssnaren på
`usePathname()` i [app/_layout.tsx](app/_layout.tsx). Varje skärm hade kunnat
ropa själv, men då saknar varje ny skärm sin rad tills någon kommer ihåg
anropet. Lägg inte till ett `screen_view` i en skärm.

**Ingen text, aldrig.** Chattmeddelanden och stödsvar loggas med sin *längd*,
inte sitt innehåll: `circle_messages` och `support_responses` äger orden, och
en kopia i `app_events` hade gjort en raderad rad till en rad som finns kvar
någon annanstans. Samma linje som att chatten inte dubbleras i
`circle_activity`.

**Händelseloggen är ingen notiskanal.** Den skickar rader till en tabell som
bara SQL-editorn läser. Appens notiser (se högst upp) har sina egna
källor — dagspåminnelsen räknas ur `get_daily_goal_progress`, kretsens
dagsmål ur `circle_pause_ledger`, de sociala ur sina egna inserts — och ingen
av dem rör någonting i den här
filen. En händelse i `app_events` som fyrade en notis vore en helt annan
sorts funktion med helt andra avvägningar.

Städningen (`analytics.prune_app_events(days)`) körs för hand — det finns
ingen cron i projektet, samma linje som `evaluate_circle_goals()`. Händelser
växer snabbare än allt annat i databasen; en aktiv användare lägger lätt
hundra rader om dagen bara i skärmvisningar.

> **Obs:** appen startar aldrig en lådpaus, så lådgrenen av
> `analytics.pause_funnel` (`nadde_lada`, ur `placeinbox_shown`) står tom
> **för alltid** och inte bara tills lådan går att välja. `box_*`-händelserna
> lever däremot: de räknar Bluetooth-anslutningar till lådan, som finns kvar
> för nätverksstatussidan. Lådans pauser syns i `pause_sessions`
> (`source = 'nfc'`), inte i händelseloggen — lådan skriver dem själv och
> passerar aldrig `lib/analytics.ts`.

## Stödsvaren — fyra medier, två kanaler

**Ordet användaren ser är *support*, inte *pep*.** Funktionen hette "pep
message" på varje yta, och det var fel av två skäl. Det ena är att `pepp` är
svenska som smugit in i engelsk text (`PEPP` stod bokstavligen som rubrik i
[app/support-view-text.tsx](app/support-view-text.tsx)). Det andra är allvarligare:
`pepp: 'Pep'` är redan **en av de 24 tonerna** man kan be om, mellan
`Laughter` och `Cheering` — alltså samma ord för helheten och för en del av
den, precis den otydlighet som gjorde att Community blev Friends.

Tabell-, kolumn- och filnamn behåller `support_*` som förut; bara de strängar
användaren läser ändrades, samma linje som `Palette.community` och
aktivitetstypen `weekly_goal_updated` fick behålla sina namn. Formuleringarna
är **`Support for <namn>`** på de fyra svarsskärmarna (formatordet föll bort —
en skärm som *är* en kamera behöver inte heta "Photo"), **`Support from
<namn>`** / `SUPPORT FROM` / `SUPPORT` på de inkommande, och
`Write a few words of support to <namn>…` i textfältet.

**En känd skavank, vald och inte förbisedd:** `stöd: 'Support'` är också en av
de 24 tonerna, så kollisionen är inte helt borta — den är flyttad till ett ord
som i engelska är brett nog att bära båda betydelserna, och som redan är
domänens ord i hela kodbasen. `motivationstal: 'Pep talk'` står kvar som ton,
för där är det idiomatisk engelska och krockar inte längre med något
funktionsnamn. `pepp: 'Pep'` erbjuds inte längre (november 2026, på begäran;
`RETIRED_TONE_IDS` i friends.tsx), men etiketten står kvar så att gamla
förfrågningar visar den.

Ett svar på en stöd-story kan vara **text, röst, video eller foto**. De fyra
ligger som fyra piller i story-läsaren ([app/(tabs)/friends.tsx](app/(tabs)/friends.tsx)),
och raden har `flexWrap` sedan den fjärde kom till: fyra piller med etikett
ryms inte bredvid varandra på en iPhone SE, och en krympt etikett är samma fel
som typskalans golv finns för att hindra.

**Inget stödsvar ringer längre — alla fyra landar i ett kuvert.** Röst och
video kom förr som ett inkommande samtal (`app/call.tsx`, riven): ringsignal,
vibration, en grön lur och en röd. Det var så likt telefonens egen
samtalsskärm att det kändes påträngande, och text och foto låg samtidigt
bakom en annan ikon, så samma sak hade två ingångar. Nu är det ett kort
överst i fliken (*Anna sent you support · Open the envelope*,
`SupportInboxCard`) och en skärm,
[app/support-arrived.tsx](app/support-arrived.tsx): *Support coming your
way!*, ett kuvert som guppar lugnt med ett hjärta som sigill, och
*Open* / *Later*. Kuvertet ([components/support-envelope.tsx](components/support-envelope.tsx))
viker upp fliken, brevet glider ut (med fotot, textens början, eller
sortens ikon på), och tonar över i samma visningsskärmar som förut.

- **Väntar flera är kuverten en rad man sveper mellan** (november 2026, på
  begäran), det äldsta först. Det i mitten står fullt; grannarna krymper,
  sänks, tonas och lutar åt det håll de är på väg, allt räknat ur
  rullningen på UI-tråden. Prickarna under sträcks ut för det i mitten,
  raden *From Anna · A voice message* byts med det, och varje byte ger ett
  lätt knäpp. Ett tryck på en granne sveper dit; ett tryck på det i mitten
  (eller *Open*) öppnar det, och grannarna tonar bort. Kortet i fliken
  namnger däremot det senaste.
- **Öppningen börjar med att sigillet bryts:** hjärtat sväller, spricker
  mitt itu med ett hårt knäpp, och halvorna faller isär medan fliken viker
  sig upp. Sedan glider brevet ut och växer mot läsaren innan
  visningsskärmen tonar fram. Allt hoppas över med reducerad rörelse.
- **Man kommer tillbaka till raden.** Visningsskärmen öppnas med `push` och
  stängs med `closeSupportViewer` (lib/supportOpen.ts), som går tillbaka dit
  man kom ifrån — raden, som då visar det som är kvar, eller historiken.
  Är raden tom går den själv vidare tillbaka. Förr gick text och foto till
  Hem och röst och video till Support-fliken, så fem väntande svar betydde
  fem vändor.
- **Svaret räknas som öppnat i visningsskärmen, inte i kuvertet.** *Later*
  lämnar det oöppnat med brickan kvar.
- Ett tryck på notisen *Anna sent you support* går rakt till kuvertet.
- **Röst- och videovisningen är inte längre samtal**: ingen upplyftnings- och
  lurton, röst i högtalaren och inte i hörsnäckan, ingen högtalarknapp, och
  *Close* i stället för en röd lur. Videon visar inte längre den egna
  kamerabilden i hörnet och kräver därför ingen kamerabehörighet för att
  spelas. Samtalsljuden (`Ringsignal.mp3`, `Pickupsound.mp3`,
  `HangUpSound.mp3`) är raderade.
- **Kuvertet är nästan vitt med en aning persika**, i båda lägena: krämvit
  ficka, persikofärgad insida och flik, en tunn terrakottakant, skugga och en
  persikofärgad glöd bakom. Krämvitt utan kant smälte in i rummets botten,
  och ett blått kuvert prövades och föll på begäran. Sigillet är ett hjärta
  i ljust på terrakotta (först ett hjärta, sedan pausens två streck, och
  sedan november 2026 hjärtat igen, på begäran). Kuvertet står mitt på
  skärmen: rubriken och knapparna tar lika mycket höjd var. *Open* är appens
  vanliga platta blå knapp, inte versaler.
- **Textsvaret är ett brev, inte en sms-tråd** ([app/text-message.tsx](app/text-message.tsx)):
  samma krämvita papper som brevet i kuvertet (`LETTER_PAPER`), *From Anna*
  överst, texten handskriven i Kalam på linjer med samma steg (`LINE`), lite
  snett, och det glider in där kuvertets brev slutade. Kalam passar regeln:
  det är något någon skrivit.
- **Man kan skicka ett hjärta tillbaka** ([supabase/support_thanks.sql](supabase/support_thanks.sql),
  körs för hand efter support_photo.sql; [lib/supportThanks.ts](lib/supportThanks.ts)).
  Ett tomt hjärta, utan ord, står på alla fyra visningsskärmarna
  ([components/support-heart-button.tsx](components/support-heart-button.tsx);
  *Send a heart back* i en kapsel togs bort på begäran). Det fylls med ett
  *pop* — en studs och en ring som slår ut — i `dangerSoft` som pausens
  hjärta, och tömmer sig vid ett andra tryck så
  länge avsändaren inte sett det. **Avsändaren ser det bara i
  förfrågans cirkel**: så länge förfrågan står kvar bär cirkeln ett
  hjärta i stället för bocken. Ett rosa kort överst i Support-fliken
  (*Anna sent you a heart · For your support with …*) fanns och togs bort
  på begäran (november 2026); därmed markeras inget som sett längre, och
  `fetchUnseenThanks`/`markThanksSeen` i lib/supportThanks.ts står
  oanvända. Två kolumner på `support_responses` (`thanked_at`,
  `thanks_seen_at`), skrivna genom RPC:er. **Ingen notis**, och inget
  räknas in i flikbrickan.
  **Stöd man öppnat går att se igen i 24 timmar, sedan inte** (november
  2026, på begäran; [app/support-history.tsx](app/support-history.tsx)).
  Förr fanns ingen historik alls, med flit — ett svar syntes en gång, och
  det var en del av varför folk skickar. Fönstret är kompromissen: det går
  att gå tillbaka till det man fick i dag, men det blir inget arkiv.
  - Ingången är en klocka (`history`) i Support-flikens rubrikrad, och den
    syns bara när det finns något i fönstret.
  - **Fönstret räknas från första öppningen** (`delivered_at`), inte från
    när svaret skickades — ett förseglat svar kan ha väntat i dagar.
    Visningsskärmarna skriver `delivered_at` vid varje visning, så en
    trigger låser den första ([supabase/support_history.sql](supabase/support_history.sql),
    körs för hand efter support_sealed.sql). Utan den flyttar varje omtitt
    fram fönstret.
  - **Inget raderas**: raden filtreras bort vid läsning
    (`recentSupportQuery` i lib/supportStories.ts), samma linje som
    förfrågningarnas `liveStoryFilter` — det finns ingen cron.
  - Kuvertet och historiken öppnar svaret genom samma
    `openSupportResponse` ([lib/supportOpen.ts](lib/supportOpen.ts)).
  - **Två flikar, *Received* och *Sent*** (`SegmentedPill`). *Sent* visar
    stöd man skickat de senaste 24 timmarna, räknat från när det skickades,
    med *Opened* / *Not opened yet* / *Opens after a pause* — och **hjärtat
    tillbaka** som en rosa rad (*Anna sent you a heart*) och ett hjärta på
    ansiktet. Det är det andra stället hjärtat syns, bredvid förfrågans
    cirkel. Raderna går inte att öppna: visningsskärmarna markerar svaret
    som öppnat, och det får bara mottagaren göra. På *Received* betyder ett
    hjärta att man själv skickat ett tillbaka. *Sent* läses genom
    `get_my_sent_support` (samma SQL-fil), så att mottagaren går att
    namnge också när förfrågan är borttagen.
- **Den som skickar kan försegla stödet tills mottagaren pausat**
  ([supabase/support_sealed.sql](supabase/support_sealed.sql), körs för hand
  efter support_photo.sql och sleep.sql; kör om social_notify.sql efteråt).
  *CHOOSE WHEN DAG CAN OPEN IT* och ett smalt tvåläges-reglage, *Now /
  ⏸ After a pause*, står ovanför *Send* på alla fyra svarsskärmarna
  ([components/opens-picker.tsx](components/opens-picker.tsx)), med *Now*
  som förval. Det ska vara diskret: två stora piller under *OPENS* och en
  förklarande rad var för mycket och togs bort på begäran. Knappen heter
  *Send* i båda lägena. Efter ett förseglat svar trycks pausens sigill på
  ett litet kuvert som flyger iväg (`SealedSendOverlay`). Avsändarens
  cirkel bär **bocken** som vilket skickat svar som helst — ett pausmärke
  där lästes som att personen pausade. Bara två lägen och ingen ångra, med
  flit.
  - Mottagaren får notisen *Dag sent you support · Take a pause to open.*
    I Support-fliken står det förseglade på **samma kort** som det som går
    att öppna nu (november 2026, på begäran; förr ett eget kort med en
    *Pause*-knapp), och i kuvertraden står de förseglade sist, med ett
    **blått sigill** med pausens två streck, PAUSE-knappens *PAUSE TO OPEN*
    under sig och raden *Opens after 2 minutes of pause*. Ett tryck på ett
    förseglat kuvert ger bara en haptik. Efter en paus på minst **2 min**
    (`support_unlock_min_seconds`, speglat av `SUPPORT_UNLOCK_MIN_MINUTES` i
    lib/supportSealed.ts; var 3 min, `kind = 'pause'`) får kuvertet ett
    hjärtsigill och knappen *OPEN* som de andra. Hem säger ingenting om det
    längre: puffen *Your envelope is ready* togs bort på begäran (november
    2026). Båda knapparna under kuvertet (*OPEN*, *PAUSE TO OPEN*) är
    PAUSE-knappen från Hem.
  - **Spärren sitter i SQL:** en restriktiv SELECT-policy gör ett förseglat
    svar oläsligt för mottagaren tills en trigger på `pause_sessions` låst
    upp det, så inkorgens fråga ser det inte. `get_sealed_support()`
    lämnar bara ut vem och när. Ingen notis vid upplåsningen.
  - **En paus från *PAUSE TO OPEN* slutar vid kuvertet**, inte på Hem, om
    den var lång nog att låsa upp det: knappen lämnar en lapp
    (`setEnvelopeAfterPause` i lib/supportSealed.ts, i minnet, högst 6 h), och
    sammanfattningens överlämning lägger kuvertskärmen ovanpå Hem med
    `unlocked`. Upplåsningen kan landa strax efter, så skärmen frågar om i
    upp till sex sekunder och ställer kuvertet i mitten. Bara ensamma pauser;
    en delad paus och en Global Pause har sina egna sammanfattningar.
  - **Flikbrickan räknar ändå de förseglade**, ur `get_sealed_support()`
    (`fetchMessageCount` i app/(tabs)/_layout.tsx): kuvertraden visar dem,
    och brickan räknar det fliken visar. Ett upplåst svar lämnar den listan
    i samma stund som inkorgens fråga börjar se det.
- Både text och foto slutar med samma två val (*I'll take a pause* /
  *Not a good time*). Det är samma sorts pepp som landat på två sätt.

**Bildtexten brinner aldrig in i fotot.** Bilden går till bucketen
`support-media` som `content_url`, bildtexten ligger i `text_content` — samma
kolumn som textsvaret redan använder — och de två slås ihop först när bilden
visas. Det är inte en genväg utan den enda vägen: att platta ihop dem till en
ny JPEG kräver `react-native-view-shot`, alltså en native-modul och en ny
dev-build, samma skäl som [components/progress-ring.tsx](components/progress-ring.tsx)
ritas för hand. Följden är dessutom bättre än alternativet — texten skalar med
mottagarens skärm och kan aldrig bli en suddig inbränd rad.

- **Priset är `support_responses.caption_y`**
  ([supabase/support_photo.sql](supabase/support_photo.sql), körs för hand i
  SQL-editorn som resten av mappen). Bildtexten dras upp och ner över bilden
  när den skrivs, och var den hamnade är en del av meddelandet: en rad över en
  hand betyder inte samma sak som en rad under en himmel. Talet är en **andel**
  (0–1) av bildytans höjd och inte en pixel — ytan är hela skärmen hos både
  avsändaren och mottagaren, och de två skärmarna är sällan lika höga.
- **Allt som styr hur raden ser ut bor i [lib/photoCaption.ts](lib/photoCaption.ts)**,
  importerat av båda skärmarna. Två kopior av de talen hade inte bara glidit
  isär i koden utan i *meddelandet* — avsändaren ser raden på ett ställe och
  mottagaren får den på ett annat. Samma skäl som `duration-wheel.tsx` finns
  för, med en skarpare följd. `resizeMode="cover"` hör till samma lista: byter
  den ena skärmen måste den andra byta likadant.
- Bandet är en tonad svart remsa med vit text, och remsan är inte dekoration:
  utan den försvinner vit text i en vit himmel, och bilden är någon annans.
- `response_type` får ett fjärde värde. Vilken check-constraint som sitter på
  kolumnen står ingenstans i repot (tabellen skapades utanför det, som
  `support_stories`), så SQL-filen **letar upp** den i stället för att gissa.

**`uploadViaXhr` bor numera i [lib/supportMedia.ts](lib/supportMedia.ts).** Den
låg som en byte-identisk kopia i röst- och videoskärmen, och fotot hade gjort
den till tre — med bucket-namnet och Supabase-URL:en på tre ställen. XHR och
`FormData` och inte `supabase.storage.upload()`: klienten vill ha en Blob, och
React Natives `fetch` mot en `file://`-URI ger en tom sådan på Android.

## Design

Ljusblå accent (`#2e86de`) på plommonbotten. Bottnen var marinblå och är det
inte längre — se *Plommon, rum och bakgrunden* nedan — men accenten är samma
tal som förut, och den är det enda som är gemensamt för alla tre flikarna.

**Grönt (`#27ae60` appen / lådans `GREEN`-ton) används bara på lådan** — dess
enda bekräftelsefärg (checkmark i startceremonin). Använd inte grönt i appen som
**bekräftelse** — det är den betydelsen som hör lådan till. Tre undantag, och
alla tre är just undantag från betydelsen snarare än från kulören: svara-knappen
i ett inkommande samtal (`Palette.callAccept`), där grönt betyder "svara", de
två nedersta nivåmärkena i Kretsens stege (lime och smaragd i `JEWELS`), där
grönt är början på ett färgspektrum och står för *grodd*, inte för klart, och
**Kretsflikens rum** (`hue` `#6cc99a` mörkt / `#23845a` ljust), där grönt är
*vilket rum man står i*. Det tredje är det största och därför värt att säga
rakt ut: en hel flik är grön nu, och inget av det grönet betyder att något
gått vägen. Bekräftelse är fortfarande lådans, och den gröna fliken bekräftar
ingenting — den är en vägg, inte ett kvitto.
**Ett fjärde undantag bryter faktiskt mot betydelsen, och det är valt på
begäran:** en medlem som nått sitt mål visas i Kretsens *See everyone* som
`14h 10min / 6h ✓` i rummets `hue`. Det grönet *betyder* att något gått vägen.
Det är rummets egen kulör och inte lådans `GREEN`, och det står bara i den
raden — men det är en bekräftelse, och nästa gröna bekräftelse ska prövas mot
den här och inte glida in för att den här finns.
**Ett femte undantag, också på begäran:** `+6 min won back` överst i
taggkortet efter en paus står i `Palette.success`. Det grönet säger att man
vunnit något — en bekräftelse, alltså samma sort som det fjärde. Det gäller
bara den raden; svaret på ett val (`REWARD_LINES`) och konfettin är
fortfarande utan grönt.
**Ett sjätte undantag, på begäran:** intentionerna **READING** (mjukt grön,
åt gult) och **NATURE** (grön) har gröna toner (`INTENTION_TONES` i
[components/pause-tag-chips.tsx](components/pause-tag-chips.tsx)). Där är
grönt en *kategori* — skog och blad — och betyder inte att något gått vägen,
samma sorts undantag som Kretsens stege.
**Ett sjunde undantag, på begäran:** *Done* och dess gloria när Global Pause är slut ([app/global-pause.tsx](app/global-pause.tsx)), i `Palette.success`. Det är en bekräftelse, samma sort som det fjärde och femte.
**Ett åttonde undantag, på begäran:** prickarna i kedjan på *Pod and Wi-Fi* ([app/pod-network.tsx](app/pod-network.tsx)) är `Palette.success` när länken fungerar (*On*, *Connected*, nätnamnet, batteriet). Det är en statuslampa och en bekräftelse, samma sort som det fjärde.
Ett nytt grönt någon annanstans ska förklaras på samma sätt eller inte finnas.
Arial Black-liknande versaler (`fontWeight: '900'` + versaler) för
displaytext, vanlig vikt för brödtext. **Displaytypsnittet är Archivo Black** ([lib/displayFont.ts](lib/displayFont.ts)), den fria motsvarigheten till webbens Arial Black, och sätts av textomslaget i [lib/fontScaleCap.ts](lib/fontScaleCap.ts) på varje `Text` med `fontWeight: '900'` och ingen egen `fontFamily`. Sätt alltså `'900'` som förut och ingen familj för hand; `DISPLAY_FONT = false` ger tillbaka systemets snitt. Instruktioner på tre till fyra ord,
inte meningar.

### Flikarna heter Pause, Circle och Support

**Tredje fliken heter Support sedan november 2026, på begäran.** Stödet
skulle vara sidans huvudfunktion men låg gömt: två små ikoner på rubrikraden
och en plusbubbla med en grå rubrik bland vännernas ansikten, medan
vänlistans stora kort var det som syntes. Nu är ordningen väntande stöd
(ett kort, bara när något väntar), sedan **förfrågningarna som sidans
hjärta** (`SupportRequests`), sedan pausinbjudningar och vänförfrågningar,
och sist **vänlistan som lugna rader**: ingen egen yta, hårfina linjer, 38 px
ansikten, och *Add friend* som en länk på rubrikraden i stället för en hel
knapp. Ikonen är `hand-holding-heart`.

- **Förfrågningarna är cirklar i en rad, som stories** (`SupportRequests`, 76 px, med luft ovanför),
  och **den egna står alltid först**, skild från vännernas med en tunn
  lodrät linje. Den är ens eget ansikte i båda lägena: utan förfrågan med
  en streckad ring, ett fyllt plus i hörnet och etiketten *Ask*; med en ute
  med en grön ring (`peer`) och etiketten *Your request*. Grönt är här samma
  undantag som förut — det skiljer det egna från andras, det bekräftar
  ingenting. Vännernas har stödets ring (`community`); besvarade står sist,
  tonade, med en bock. Ett tryck öppnar story-läsaren som förut. Bakom varje
  cirkel som väntar står ett mjukt sken i ringens kulör som andas på 6 s
  (`BubbleGlow`, samma andning som skenet bakom PAUSE); besvarade har inget,
  och med reducerad rörelse står det still.
  Två andra former prövades och föll på begäran: stora kort med toning,
  toner och en rubrik (*Anna needs you*) var plottriga, och små textkort var
  otydliga. Cirklarna var det som fungerade — gå inte ifrån dem utan skäl.
- **En förfrågan går till alla vänner eller till dem man kryssar i.** Valet
  är en knapp överst i arkets första steg, bredvid rubriken: *Everyone ›*.
  Rörs den inte går förfrågan till alla, som förut. Ett tryck går in i en
  lista — *Everyone* överst, sedan vännerna med kryssrutor — och *Done* tar
  en tillbaka; knappen säger sedan *Anna, Dag* eller *3 friends*, och
  delningsknappen *Ask 2 friends* / *Ask everyone*. Ett eget tredje steg
  prövades först och föll på begäran. Valet bor i
  `support_stories.recipient_ids` (null = alla) och spärras av en
  **restriktiv** SELECT-policy i [supabase/wishlist.sql](supabase/wishlist.sql),
  som läggs ovanpå den befintliga utan att röra den. `activate_story` tar
  `p_recipient_ids` och filtrerar mot accepterade vänner; notistriggern i
  social_notify.sql knackar bara hos de valda. Den egna förfrågan säger i
  läsaren vilka den gick till (*Asked Anna, Dag*). **Kör om wishlist.sql och
  social_notify.sql** innan *Choose friends* används — *alla vänner* skickar
  inte parametern och fungerar även mot en gammal databas.
- **Intentionerna i arkets första steg är ett rutnät, inte piller:** alla på
  en gång, tre i bredd, emoji och etikett i var sin ton (`intentionTone`,
  samma som pausens kort i statistiken). Pillren bröt rad i en lång rad och
  gav ingen överblick.

Rutten, rummet och filnamnet
heter fortfarande `friends` — samma linje som `Palette.community` — och
resten av dokumentet säger ofta *Friends* om fliken. Asymmetrin nedan (en
grupp mot enskilda personer) bärs nu av vad fliken *gör* i stället för vad
den heter. Det som står nedan är historiken före bytet.

Tredje fliken hette **Community** och heter sedan en rapport om att ingen
förstod skillnaden mot **Circle** i stället `Friends`. Båda orden var
abstrakta gruppord — i vanligt språk *är* en circle en community — och inget
av dem sa vad man gör på ytan. `Friends` ger paret en asymmetri som går att
hålla i huvudet: **en grupp** mot **enskilda personer**. Fliken *är* vänlistan,
förfrågningarna, wrapped och pep-inkorgen.

`Palette.community` behöll sitt namn, och har gjort det genom två kulörbyten.
Nyckeln är en *kulör* och inte en rubrik: den var lilan i stödförfrågningarna
och är sedan Friends-rummet blev varmt en kakaobrun (`#bf8469` mörkt /
`#80522f` ljust). Ett namnbyte hade rört varenda story-yta utan att någon läst
något nytt — och eftersom namnet är funktionen och inte färgen håller det
även när färgen byts.

**Kretsens flikikon är en ring (`circle`, kontur) — inte `people-circle-outline`.**
De två flikarna bar förr var sin klump av människor, och vid 20 punkter är det
samma bild — flikraden är det enda stället i appen där de två orden står intill
varandra, och där hjälpte ikonerna inte till. Den var en tid `layer-group`
(stegen) och blev en ring på begäran: ringen är ordet självt och formen hela
ytan är byggd av. Kretsens tomvy använder fortfarande `layer-group`.

**`circle` blev inte `group`.** Frågan ställdes och svaret var nej: *group* är
ett vagare ord, inte ett tydligare, och saknar det *circle* har — en form, som
hela ytan är byggd av (heroringen, dagsringen, nivåmärkets skivor,
progressringen). De två rader i kretsfliken som sa *group* (`Open group
members`, `Create a small group with friends…`) finns inte längre. Kvar är
introduktionens *A small group of 2–10 friends.*
([step-social.tsx](components/intro/step-social.tsx)), där ordet förklarar
vad en *circle* är och inte är ett andra namn på den.

### Insikten är borttagen

**Veckans *insight* finns inte längre.** Den var en rad på 140 tecken som man
skrev i ett bottenark bakom nordstjärnan uppe i Friends-fliken (eller på en
egen sida i sin egen wrapped), och som sedan dök upp som en extra sida i
vännernas weekly summary. Den revs för att ingen använde den. Det som
försvann:

- Stjärnknappen i Friends-flikens rubrikrad och hela `insight`-modalen bakom
  den, plus den `titleRow` som bara fanns för att hålla ihop logotypen med
  knappen ([app/(tabs)/friends.tsx](app/(tabs)/friends.tsx)).
- `InsightSlide` och dess sida i [app/my-wrapped.tsx](app/my-wrapped.tsx) —
  det var skrivytans andra hälft, och en wrapped som går att redigera var
  hela skälet att den sidan hade ett `isInsightSlide`-undantag i sin
  annars rena `PageConfig`-lista. Listan är rena render-callbacks igen.
- Visningssidan i [app/friend-wrapped.tsx](app/friend-wrapped.tsx). Den var
  villkorlig (`makeBasePages` + `makeInsightPage` när vännen hade skrivit
  något), vilket är varför sidlistan nu bara heter `makePages` och byggs i
  ett led.

**Kolumnen `profiles.weekly_insight` står kvar** — oläst och oskriven, samma
linje som `push_token` och `circle_members.daily_target_seconds`: kolumner
droppas inte i `supabase/`-mappen. Gammal text ligger alltså kvar i basen men
syns ingenstans. Vill man ha funktionen tillbaka är den en ny funktion, och
frågan att svara på först är varför den ska finnas när den inte användes —
inte hur den såg ut.

### Botteninsetet har ett golv på Android

Flikraden i [app/(tabs)/_layout.tsx](app/(tabs)/_layout.tsx) räknar sin
underkant som `Math.max(insets.bottom, 24)` på Android, inte som
`insets.bottom` rakt av. Samsung-användare rapporterade att systemets egna
knappar låg ovanpå raden: på en del Android-skal kommer insetet tillbaka som
0 eller några få punkter trots att navigeringsfältet eller gest-strecket
faktiskt ritas där. Golvet ger raden något att stå på, och på en telefon som
rapporterar rätt (48 för tre knappar) ändrar `Math.max` ingenting. iOS får
inget golv — där stämmer insetet.

Ovanpå det ligger `TAB_LIFT` (10), som växer **både** höjden och
`paddingBottom`. Att bara öka paddningen hade krympt ytan mellan
paddningarna och tryckt ihop ikon och etikett; nu står de 44 punkter höga
som förut, bara högre upp.

**Golvet bor i [lib/bottomInset.ts](lib/bottomInset.ts)** (`safeBottom()`),
och fler skärmar än flikraden läser det: kretsens wrapped (prickarna låg
under Samsungs tre knappar med en fast `paddingBottom: 44`) och kretsens
meny. Övriga skärmar (`circle-chat`s skrivrad, `circle-invite`s fot) läser
fortfarande `insets.bottom` rakt av. Dyker samma rapport upp för dem är det
det här golvet som ska återanvändas, inte ett nytt tal per skärm.

### Grå text har ett kontrastgolv, inte bara en storlek

`textTertiary` låg på 0.40 (mörkt) / 0.48 (ljust) och gav **3.4:1** mot den
ljusaste ytan i appen — under AA, och rapporterat som text som "försvinner lite
i bakgrunden". Den står nu på **0.52 / 0.68**, de första stegen som klarar
4.5:1 överallt. Sätt den inte tillbaka.

**Starkare bläck är inte samma sak som mörkare.** I mörkt läge betyder
"tydligare" *ljusare*, och i ljust läge *mörkare* — det är alfan som ökar i
båda fallen, åt motsatta håll i RGB. En begäran om "mörkare grå text" i mörkt
läge menar alltid det förra.

**Den akuta boven var dock inte skalan utan vem som läste ur den.**
[components/pause-activity-chart.tsx](components/pause-activity-chart.tsx)
hämtade veckodagarna (`M T W T F S S`, `axisText`) ur `ink28` och måtten ur
`ink22`/`ink25` — alltså de steg som enligt ink-skalans egen regel är *ytor och
hårstreck*, använda som text. `ink28` ger 2.4:1. De ligger nu på
`ink50`–`ink60`, och av- och på-lägena flyttades tillsammans så att de
fortfarande går att skilja på.

**Regeln som följer:** text läser ur `textPrimary`/`textSecondary`/
`textTertiary` eller ur ett ink-steg **över 0.30**. Under 0.30 är stegen till
för kanter och ytor, och en etikett som hamnar där försvinner — oavsett hur
stor den är. Enda kvarvarande luckan är `textTertiary` på `modalSurface` i
mörkt läge (4.18:1, alltså AA bara för stor text); tertiärtext på modaler är
tidsstämplar och bildtexter, och att höja alfan ytterligare hade gjort
`textTertiary` och `textSecondary` till samma ton.

### Typskalans golv är 11

**Ingenting i appen är mindre än 11px.** Skalan höjdes efter att en äldre
användare sa att den minsta texten inte gick att läsa, och de minsta stegen
fick mest: 9 → 11 och 10 → 12, medan 11/12/13 bara flyttades ett snäpp till
12/13/14. 14 och uppåt rördes inte — de var aldrig problemet, och att flytta
dem hade tryckt om knappar och rader utan att någon läste bättre. `lineHeight`
följer alltid med sin `fontSize` lika många punkter; annars blir raderna
trängre ju större texten blir.

**Telefonens textstorlek förstorar högst 1,3 gånger** (`MAX_FONT_SCALE` i
[lib/fontScaleCap.ts](lib/fontScaleCap.ts)). Med textstorleken uppskruvad
flöt allt ut — iOS tillgänglighetsstorlekar går till ~3,1×, och brickor,
ringen och korten är byggda för text som växer lite. 1,3 är Androids största
vanliga steg och strax under iOS största före tillgänglighetsstorlekarna.
Taket sätts genom att React Natives `Text`- och `TextInput`-moduler byts mot
ett omslag, eftersom React 19 inte läser `defaultProps` på
funktionskomponenter. Det laddas från appens egen startfil
[index.js](index.js) före expo-router — **`main` i package.json måste peka
dit**, annars försvinner taket tyst. Ett eget `maxFontSizeMultiplier` på en
text vinner alltid.

Sätter man 9 eller 10 någonstans igen är det en regression, inte en nyans.
Tre brickor (`tabBarBadgeStyle`, `inboxBadge`, `sectionBadge`) har fast höjd
och fick växa med sin text — en siffra som inte får plats i sin cirkel är den
andra sidan av samma bugg.

### Ord som inte bär något tas bort

Etiketter upprepar inte vad sammanhanget redan sagt. Ringen på Hem *är*
dagsmålet, så `of 30 min` behöver inget `today`; stegen i Kretsen är
kretsens, så livstidssumman behöver inget `together`. Undantaget är potten i
veckopanelen, som står direkt under heron där samma sorts siffra visar *din*
vecka — där är `together` det enda ordet som skiljer de två åt, och det
stannar.

Raden `N/M TO GO` i veckopanelen är borttagen av samma skäl: den gick bara
att förstå genom att fälla ut listan ändå, och listan säger det bättre.
`N OF M GOALS SET` står kvar, för den rapporterar ett *annat* läge — att
målen inte ens är satta, vilket är varför potten är ofullständig och stapeln
dämpad. Utan den raden ser det tillståndet ut som en bugg i stället för ett
tomrum någon kan fylla.

### Två lägen, en palett

[constants/appTheme.ts](constants/appTheme.ts) exporterar `darkPalette` och
`lightPalette` med **identiska nycklar**. Accenten är samma `#2e86de` i båda —
det är bakgrunden som vänder, inte appens färg. Väljaren sitter i
[app/onboarding.tsx](app/onboarding.tsx) (skärmen heter *Settings* trots
filnamnet) och sparas per enhet i AsyncStorage av
[contexts/ThemeContext.tsx](contexts/ThemeContext.tsx), inte i `profiles`:
utseendet följer skärmen man tittar på och ska gälla redan innan någon loggat
in. `'system'` är ett val om var läget kommer ifrån, inte ett tredje utseende.

**Varje skärm bygger sina stilar av paletten, inte av en konstant:**

```tsx
export default function NågonSkärm() {
  const Palette = usePalette();
  const styles = useMemo(() => makeStyles(Palette), [Palette]);
  ...
}

const makeStyles = (Palette: AppPalette) => StyleSheet.create({ ... });
```

Parametern heter `Palette` med flit — den skuggar allt som förr importerades
under samma namn, så `Palette.accent` betyder samma sak ute i JSX som inne i
stilarna. `StyleSheet.create` fryser sina värden när modulen laddas, så en
palett som muteras vid lägesbyte skulle inte nå fram: `makeStyles` är inte
prydnad utan hela mekanismen. `Palette.eyebrow` och `Palette.cardShadow` bor
därför också på paletten.

Tre saker att inte gå vilse på:

- **Ink-skalan (`Palette.ink04` … `ink90`)** ersätter alla handskrivna
  `rgba(255,255,255,a)`. Alfavärdena är inte speglade rakt av: under ~0.30 är
  nivåerna ytor och hårstreck, och svart bläck biter hårdare på vitt än vitt
  gör på svart, så de tonas ned i ljusläget. Över ~0.30 är de text och följer
  med rakare. Skalan måste vara stigande i båda lägena — ett steg som inte är
  mörkare än steget under är en bugg, inte en nyans.
- **`Palette.textPrimary` och `Palette.onAccent` är inte samma vita.**
  `textPrimary` är brödtext och vänder med läget; `onAccent` är text och
  ikoner ovanpå en fylld blå (eller röd, eller lila) yta och är vit i båda
  lägena, eftersom ytan under den aldrig byter ton. Att blanda ihop dem ger
  osynlig knapptext i det ena läget.
- **`alpha(Palette.community, 0.15)`** i stället för en nedskriven rgba: tonen
  ska följa med när grundfärgen byter läge.

[app/video.tsx](app/video.tsx) och
[app/support-respond-video.tsx](app/support-respond-video.tsx) är undantagna
och har kvar sina svarta och vita literaler. Där är kamerabilden bakgrunden,
inte en yta appen målar, och ett ljust tema hade gett vit text på video.
`components/themed-text.tsx`, `components/ui/collapsible.tsx` och
`app/modal.tsx` är kvarlämnad Expo-mall som inget i appen leder till; de kör
fortfarande `constants/theme.ts` och rördes inte.

### Plommon, rum och bakgrunden

De två paletterna heter **Plommon härd** (mörkt) och **Plommon papper**
(ljust), och de är ett *par* snarare än två teman: mörklägets bläck är
ljuslägets papper (gräddvitt `rgba(255,244,236,a)`), och ljuslägets bläck är
plommonbrunt `rgba(42,31,40,a)`. Ink-skalan är alltså inte längre kulörlös, och
det är avsiktligt — ett grått hårstreck på en plommonbotten ser ut som smuts.

**Accenten är oförändrad: `#2e86de` i båda lägena.** Det är bottnen som bytte
kulör, inte appens färg. `Palette.shadow` är däremot inte längre accenten:
den var en blå glöd under varje kort i mörkt läge, och mot plommon blev det en
andra kulör i stället för ett lyft.

**Designsystemet är PausePod-systemet** (Claude Design, *PausePod Designsystem*): natt i Navy 900/800/700/950 med Sky 300, värme i honung och kräm, ett ljus per flik, Arial Black-versaler, kicker +0.2em, allt rundat, 1 px linjer i stället för skugga och glöd bara för det viktigaste. Pause-rummet i mörkt läge följer dess nattfärger exakt; de andra rummen är inte omlagda än.

**Varje flik har ett *rum*.** Ett rum byter fem nycklar — `hue`, `bg`,
`surface`, `surfaceAlt` och `sunken` — och tabellen står i `ROOMS` i
[constants/appTheme.ts](constants/appTheme.ts): Pause blå, Circle grön,
Friends varm terrakotta. `hue` är det som säger var man står (logotypen, `eyebrow`, den
aktiva flikikonen, tonade ytor, förloppsstaplarna), och `hueTint` är samma
kulör som yta (0.16 mörkt / 0.13 ljust — asymmetriskt av samma skäl som
ink-skalan är det).

- **Listan var tre nycklar och det var för få.** `surfaceAlt` och `sunken`
  låg kvar i basens plommon, och eftersom basens `surfaceAlt` är `#2f2630`
  mörkt och `#f1e8e6` ljust — en ljusbrun — satt den som **varma fläckar
  mitt i ett blått, grönt eller varmt rum**: temaväljaren och kategoripillren
  i Settings, `declineBtn` och avatarernas reservyta i Kretsen, en ram i
  Friends. Det rapporterades som "ljusbruna färgkoder i botten" och det var
  exakt vad det var.
- **Lutningsordningen måste följa basens, och den är inte samma i de två
  lägena.** Mörkt: `sunken < bg < surface < surfaceAlt` — den sekundära ytan
  är *ljusast*. Ljust: `sunken < surfaceAlt < bg < surface` — där är rent
  vitt högst och `surfaceAlt` en indragen ton *under* botten. Bryts ordningen
  i ett rum ser det ut som att två ytor bytt plats, och ingen typkontroll
  fångar det.
- **Lägger någon till en sjätte ytnyckel ska den in i `RoomTokens`** om den
  någonsin målar en bakgrund. Regeln att gå efter: en nyckel som är en *yta*
  hör till rummet, en nyckel som är en *roll* (`accent`, `community`,
  `peer`, `danger`, `highlight`) gör det inte. `modalSurface` är det
  avsiktliga undantaget — se modalstycket nedan.

**Ett rum är inte samma sak som en flik, och `study` är beviset.** Det fjärde
rummet har ingen flik: det bär statistiken ([app/stats.tsx](app/stats.tsx)),
Settings ([app/onboarding.tsx](app/onboarding.tsx)) och profilen
([app/profile.tsx](app/profile.tsx)) — de tre som nås från ikonerna i Hems
topbar. Dess `hue` är **identisk** med `pause`, för det är hue som säger
vilken färg rummet har, men `bg` och `surface` är mörkare. Man ska känna att
man gått en trappa djupare in i det blå rummet, inte att man bytt hus. Rummet
följer alltså *ärendet* och inte filträdet: `app/pause.tsx` ligger också
utanför `app/(tabs)/` och hör till `pause`, eftersom den är PAUSE-knappen
fortsatt ett steg.

- **Accenten byter aldrig rum, och det är hela mekaniken.** Det som är *ifyllt*
  är `#2e86de` i vartenda rum: PAUSE-knappen, CHECK IN, brickorna, dagsringen
  och de fyllda knapparna. Rummet är väggarna, accenten är möblerna, och det
  är den skillnaden som gör att fyra olikfärgade ytor läser som samma app.
  - **Men de fyrkantiga ikonknapparna gör det inte längre**, och det är en
    medveten ändring på begäran snarare än ett undantag som smugit sig in.
    Kretsens chatt- och veckoknapp, dess chevroner och `user-plus`, samt
    Friends lur och kuvert bär numera `hue` i ikon och ram — alltså
    ljusgrönt respektive terrakotta. Skälet är att de **sitter i rummets egen
    rubrikrad**: en blå ikon i en grön rubrik läste som att den hörde till
    något annat. Knappytan under dem är fortfarande `surface`, så det är
    teckningen som bytt kulör, inte fyllningen — gränsen går alltså numera
    vid *fylld yta*, inte vid *knapp*.
  Därför är `hue` en egen nyckel och inte en omskrivning av `accent`: hade
  rummen patchat accenten vore det enda gemensamma borta.
- **Rummet är en provider, inte ett argument.** `RoomProvider` i
  [contexts/ThemeContext.tsx](contexts/ThemeContext.tsx) gör att `usePalette()`
  svarar med rummets palett utan att anropsstället vet om det.
  `usePalette(room)` hade inte gått: `circle.tsx` och `friends.tsx` har ett
  tiotal egna komponenter var på modulnivå som anropar `usePalette()` själva,
  och ett argument hade missat varenda en av dem.
- **`roomPalette()` cachar per `mode:room`, och cachen är ett krav och inte en
  optimering** — varje skärm bygger sin StyleSheet med `useMemo` på paletten,
  så ett nytt palettobjekt per render hade byggt om varenda StyleSheet i appen
  vid varje omrendering. Samma skäl som `value` i ThemeContext är memoiserad.
- **Skärmen ligger i ett skal, och bakgrunden bor i skalet.** Mönstret är
  `HomeRoom` → `RoomProvider` → `roomShell` → `<ScreenBackground>` +
  `HomeScreen`. Två skäl: en komponent kan inte läsa sin egen provider, och en
  bakgrund i skalet täcker **varje** gren skärmen kan returnera — laddning,
  tomvy, innehåll — utan att någon av dem behöver minnas att rita den.
  Skärmarnas `container` är därför `'transparent'`; en färg där hade lagt sig
  ovanpå lagren.
- **Flikraden kan inte ligga i någon provider** (den står kvar medan flikarna
  byts), så den läser rummet ur rutten i stället. Raden ritas numera av appen,
  [components/room-tab-bar.tsx](components/room-tab-bar.tsx), och läser rummet
  ur den aktiva ruttens namn (`ROOM_BY_ROUTE`); layouten behåller
  `ROOM_BY_PATH` för botten bakom scenerna. Raden tar rummets `bg` och den
  aktiva ikonen dess `hue`, och en **markering i rummets kulör glider** bakom
  den aktiva fliken (500 ms) medan botten tonar över till nästa rum. Ikoner,
  etiketter och brickor läses fortfarande ur varje skärms `options`;
  brickorna är ifyllda och stannar i accenten.
- **Flikbytet glider och tonar:** den nya sidan kommer 28 px från sitt håll
  och tonar upp på 500 ms (`TAB_TRANSITION` i layouten, native-drivern). Med
  reducerad rörelse används ingen övergång. En botten i rummets `bg` ligger
  bakom scenerna, för mitt i övertoningen är båda sidorna halvgenomskinliga.

**Friends är det enda varma rummet, och det enda som äger sitt eget ljus.**
Rummet var lila och är mjuk terrakotta (`#e8a87c` mörkt / `#9d5520` ljust) på
varmbrun botten. Det ligger närmare basens "Plommon härd" än lilan gjorde —
bläcket *är* gräddvitt, och grädde på varmbrunt är parets egen logik — och
eftersom de tre andra rummen är svala får Friends en egen **temperatur** och
inte bara en egen kulör. Det är den tydligaste skillnad en flik kan ha.

- **Glöden och vinjetten går att skriva över per rum, och Friends är det enda
  som gör det** (`ROOM_GLOW_1`, `ROOM_GLOW_2`, `ROOM_VIGNETTE` i
  [components/screen-background.tsx](components/screen-background.tsx)). Det
  delade ljuset är blått, och blått ljus på varmbrun botten är
  komplementfärger: de blandar mot **grått**, så glöden hade grånat precis den
  botten den skulle lyfta. Tabellerna innehåller bara de rum som avviker, och
  allt annat faller tillbaka på förvalet — de svala rummen är oförändrade till
  sista decimalen.
- **Pause, Circle och Support mörknar uppifrån och nedifrån** (`ROOM_EDGES`
  i samma fil, på begäran): Pause i navy, Circle i mörkgrönt och Support i
  mörk terrakotta — rummets egen kulör och inte svart, så att kanten
  fördjupar rummet i stället för att gråna det.
- Ljuslägets vinjettkant är varmbrun (`rgb(80,50,30)`) i stället för plommon
  av samma skäl: en sval kant runt en varm botten läser som en smutsrand och
  inte som en skugga.
- **Stödets kulör följde med in i värmen.** `Palette.community` var lila och
  är kakaobrun (`#bf8469` / `#80522f`): plusset, story-ringarna, pillren för
  svarsformat och deras tryckytor. Den följer *funktionen* ut till
  support-skärmarna utanför fliken, så bytet nådde dem också — vilket är
  meningen, för stödflödet börjar här.
  - Den är **brunare och mörkare än rummets `hue`** (dE ≈ 16 mörkt, ≈ 18
    ljust) så att en story-ring har en egen kant mot en terrakotta
    sektionsrubrik. Det gamla lila paret behövde ingen sådan marginal — i
    ljust läge var `community` och rummets hue *samma* `#6c5ce7` — men två
    bruna toner intill varandra smälter ihop på ett sätt två lila inte gjorde.
  - **`Palette.peer` är kvar grön**, och det är avsiktligt: den är hela
    skillnaden mellan *din egen* story och *andras*. Två varma toner för den
    skillnaden hade varit svårare att se än en varm och en grön, och den
    gröna står under grönregelns undantag på samma grund som Kretsens stege.

**En modal tillhör rummet man öppnade den från.** `Palette.modalSurface` är
därför en av rummets nycklar, och `Palette.modalBorder` härleds ur `hue` — så
en sheet i Friends är varm, en i Kretsen grön och en på Hem blå, utan att någon
skärm vet om det.

- **Det var en enda blå för hela appen, och den regeln föll.** Motiveringen var
  att en modal är ett lager *framför* rummet och inte en del av det. Det höll
  så länge varje rum var svalt. Sedan Friends blev varmt hade "Ask for
  support"-arket tre temperaturer i samma bild — blå sheet, bruna valrader,
  varmbrunt rum bakom — och stödets egen kulör tappade kontrast mot sheeten
  (3.78:1). Det som bar den gamla motiveringen bärs ändå redan av
  `Palette.scrim`: **det är mörkningen bakom kortet som säger "det här ligger
  framför", inte kulören.**
- **Kvar av regeln är måttet, inte kulören.** Modalytan är alltid *ljusare* än
  sitt eget rums `bg` och, i mörkt läge, även än dess `surfaceAlt` — en modal
  i samma ton som sidan under ser ut som en del av sidan. Lägger man till ett
  rum måste dess `modalSurface` klara samma test.
- Alla tolv modalkort i appen pekar på den (fyra i Kretsen genom en delad
  `card`, fem i Friends, två på Hem, och en var i Settings, valskärmen,
  profilen och statistiken). `surfaceAlt` är kvar för det som *inte* är en
  modal — temaväljaren och kategoripillren i Settings, `declineBtn` och
  avatarernas reservyta.
- I ljust läge är lyftet litet i sig (1.1:1 mot rumsbotten) — där gör scrimen
  den tunga separationen och modalytan ser till att kortet ändå är det ljusaste
  i bilden.
- `modalBorder` är `alpha(hue, 0.22 mörkt / 0.16 ljust)` och beräknas i
  `derive()`, inte skriven per rum. Därför kan ett nytt rum inte glömma den.
  **Det är också skälet att `alpha()` står ovanför `derive()` i filen:**
  `derive` körs vid modulladdning, och en `const`-pil som deklarerats längre
  ner hade gett ReferenceError i TDZ.

**Rummet följer ärendet, inte filträdet.** Tjugo skärmar ligger i ett rum, och
bara tre av dem är flikar. Resten ärver rummet från vad de *handlar om*:

| Rum | Skärmar utöver fliken |
|---|---|
| `pause` | `pause`, `pod`, `pod-network`, `pausesummary` |
| `circle` | `circle-chat`, `circle-create`, `circle-invite`, `circle-welcome` |
| `friends` | `add-friend`, `support-story-create`, `support-view-text`, `support-respond-text`, `support-respond-voice`, `text-message`, `support-arrived`, `voice` |
| `study` | `stats`, `onboarding` (Settings), `profile` — ingen flik alls |
| `night` | `pausing`, `global-pause` — ingen flik, och **mörkt i båda lägena** |

**`night` är det enda rummet som inte byter läge.** Det bär pausen medan den
pågår, och natten är poängen. `roomMode()` svarar därför `dark` för det oavsett
val, i både `roomPalette` och bakgrunden — annars hamnar ljuslägets bruna bläck
på marinblått. Statusraden tvingas ljus på skärmen av samma skäl.

**Fem sorters skärmar står med flit utanför, och skälen är olika:**

- **De tre wrapped-sidorna** (`my-wrapped`, `friend-wrapped`,
  `circle-wrapped`) målar en egen `slideAccent` per sida. En rumsbotten hade
  aldrig synts, och rummets `hue` hade slagits med sidans egen kulör.
- **Kameraskärmarna** (`video`, `support-respond-video`,
  `support-respond-photo`) och fotovisaren (`support-view-photo`): där *är*
  bilden bakgrunden. Samma undantag som redan står under *Två lägen, en palett*.
- ~~**Introduktionen**~~ står numera i `pause`-rummet (november 2026, på
  begäran): blå som PAUSE-knappen man möter efteråt, i stället för basens
  plommon. Skälet att den stod utanför — att den körs innan man vet att
  flikarna finns — gäller fortfarande, men rummet behöver inte ärvas för att
  stå där.
- **Inloggningen** (`app/auth/`): samma sak, och dessutom inget konto än.
- **`app/modal.tsx`**: kvarlämnad Expo-mall som inget i appen leder till.

**[components/screen-background.tsx](components/screen-background.tsx) är fyra
lager underifrån: rummets bg, en skymningshimmel, två mjuka glöd, och en
vinjett.** Bottnen är en vanlig `backgroundColor`; de tre toningarna ligger i
ett enda `Svg` ovanpå den, och vinjetten ritas sist eftersom den ska mörkna
allt under sig.

- **Det här var appens första `react-native-svg`, och skälet biblioteket
  finns.** Regeln det bryter mot stod i progress-ring och nivåmärkena: ingen
  native-modul för ett enda element. Undantaget är att det här inte *är* ett
  element — det är botten i alla tre flikarna, och tre av lagren är toningar,
  som inte går att rita för hand utan att banda. Formerna ritas fortfarande
  för hand, och ska fortsätta göra det. Den andra användaren är vågytan i
  [components/liquid-bars.tsx](components/liquid-bars.tsx): en kurva, alltså
  inte heller en form av kanter — och svg:n är statisk där, allt som rör sig
  är transformer på View-ar. Biblioteket kräver en ny dev-build;
  `npx expo install react-native-svg` räcker inte för en telefon som redan har
  en gammal.
- **Bakgrunden rör sig inte, och det är ett beslut.** Här låg ett femte lager
  — "dust in lamplight", fjorton prickar som steg uppåt på UI-tråden — och det
  är borttaget på begäran. Det bodde **mellan** glöden och vinjetten, eftersom
  prickarna var View-ar och vinjetten skulle mörkna dem; det är därför
  toningarna en gång låg i två `Svg` i stället för ett. Med prickarna borta
  finns ingen anledning till skarven, och lagren ligger i ett `Svg` igen.
  - Det som försvann med dem: färgtokenen `DUST`, `SPECK_*`-konstanterna,
    `useReducedMotion()`-fallbacken (prickarna stod stilla på 0.6 i stället
    för att stiga) och hela Reanimated-importen i filen. **Reanimated är kvar
    i bundeln** — det är ett förval i Expos mall, låg i `package.json` långt
    före bakgrunden, och `app/_layout.tsx` har dessutom sidoeffekt-importen
    som expo-router kräver.
  - Vill någon ha rörelse här igen är det en **ny** funktion snarare än en
    återställning, och frågan att svara på först är varför en app som ber dig
    lägga ifrån dig telefonen ska ha något som rör sig i bakgrunden. Den gamla
    hade svar på det (fjorton prickar, 48–71 s per varv, en gloria på 5 px,
    aldrig `Math.random()` så att ytan inte hoppar vid flikbyte) — de
    avvägningarna bör göras om från början hellre än grävas upp ur git.

## Dagsmålet — ett personligt tal, med eller utan krets

`profiles.daily_target_seconds` är appens enda källa till sanning för dagsmålet
([supabase/dailygoal.sql](supabase/dailygoal.sql), som också flyttar över
gamla värden). Talet låg förr på `circle_members.daily_target_seconds`, och
det gjorde en personlig sak till något bara en grupp kunde ha: `set_daily_goal`
kastade "You are not in a circle." för alla andra, introduktionens målsteg
kunde inte spara siffran det just frågat om, och **ringen på Hem — appens mest
sedda yta — stod tom för den som pausar ensam.** Kretsen sätter inte
medlemmarnas mål och röstar inte om dem (se Circles nedan); platsen var fel,
inte regeln.

- **Kretsen läser talet, den äger det inte.** `evaluate_circle_goals`,
  `get_circle_progress` och `get_circle_wrapped` joinar `profiles`. Lägger du
  till en fjärde läsare, joina där också — en kopia tillbaka till
  `circle_members` och de två talen glider isär utan att något felar.
  Kolumnen på medlemsraden står kvar oläst och oskriven; kolumner droppas inte
  i den mappen.
- **Följden är att man tar sitt mål med sig in i en krets.** Avsiktligt, och
  det löser samtidigt "en medlem utan mål blockerar veckans bedrift" för alla
  som satt ett i introduktionen.
- **Ringen på Hem visas för alla som satt ett mål**: `of 30 min` utan `today`
  (ringen *är* dagen) och samma `DurationWheel` som Kretsen öppnar. Den är
  sidans huvudsak och tar nästan hela spalten — men **hur stor den blir
  räknas fram ur den uppmätta skärmen**, inte ur ett fast tal, och räkningen
  står vid `heroMetrics` i
  [app/(tabs)/index.tsx](app/(tabs)/index.tsx).
  **På Hem är ringen numera pausens två streck** ([components/liquid-bars.tsx](components/liquid-bars.tsx))
  med siffran under dem i stället för inuti. Räkningen är densamma:
  `hero.ring` är blockets höjd, och strecken tar det som blir kvar när
  siffran och målraden fått sitt. Kretsens hero har samma streck.
  **Strecken är numera en ring igen (`HOME_RING_VIEW = true`)** — samma ring
  som Kretsens ringvy ([components/progress-arc.tsx](components/progress-arc.tsx)),
  i rummets `hue` på `hueTrack`, med Kretsens proportioner (strecket 14/210,
  siffran 34/210) skalade mot den uppmätta storleken. Siffran står inuti och
  en bock när målet är nått; ringen får hela blocket utom målraden `− +`,
  aldrig bredare än spalten. `false` ger tillbaka strecken som de beskrivs här.
  **Ett tryck på ringen öppnar målratten (`RING_OPENS_GOAL = true`)**, och då
  står målet inuti ringen (`of 1h`) och raden `− 1h +` visas inte — ringen
  får dess höjd. `false` ger tillbaka raden och tar bort `of` ur ringen.
  **Rutan är [components/daily-goal-card.tsx](components/daily-goal-card.tsx)**
  (november 2026, på begäran — den var platt): **ringen är reglaget**
  ([components/goal-dial.tsx](components/goal-dial.tsx)). Man drar en knopp
  runt ringen; bågen är målet, från en liten båge vid 10 min till hela varvet
  vid 12 h, talet i mitten följer fingret, och släppt glider bågen till
  närmaste steg med haptik per steg. Den slår inte runt förbi tolv. Dagens
  tid visas **inte**: en kopia av Hems ring med dagens tid mot målet prövades
  först och stod tom och död vid 0 minuter. *Save goal* har PAUSE-knappens
  material. Kretsen öppnar fortfarande listan (`DurationWheel`), som fick en
  mjuk kapsel i `hueTint` i stället för linjer och en toning mot kortets yta.
  **De stora ringarna glöder** (`glow` på `ProgressArc`, Hem och Kretsens
  stora ring, inte brickorna): en bred båge under den skarpa, målad med en
  radiell toning som är starkast mitt på strecket och tonar bort ut och in
  (`GLOW_HALF`, `GLOW_PEAK`). Den ersatte tre lager i olika styrka, som gav
  synliga trappsteg. Inga svg-filter: Androids `FeGaussianBlur` bygger en
  RenderScript per bildruta medan bågen fylls. Glödbågen är förskjuten och
  kortad i båda ändar så att dess rundade ändar slutar där den skarpa bågens
  gör. **Ringen på Hem är 80 % av platsen den har (`HOME_RING_SCALE`), högst
  230 px** — hela blocket kändes för stort.
  **Vattnet i strecken flyter hela tiden** (Hem och Kretsen): två vågor i
  oändliga slingor, 9 s och 14 s per varv åt var sitt håll, på UI-tråden. De
  är olika långa (90 / 130) och låga (3 / 4), den bakre står lite högre,
  vattnet mörknar mot botten och en ljus reflex följer krönet — för att det
  ska läsa som vätska och inte som ett mönster som glider, men lugnt. Ett
  skvalp (ytan som gungade upp och ner) fanns en kort stund och togs bort: det
  rörde sig för mycket. Formen, toningen och reflexen ritas en gång; bara
  transformer rör sig.
  **Vattnet följer telefonens lutning** ([components/liquid-tilt.tsx](components/liquid-tilt.tsx)):
  ytan står vågrät i världen, upp till ~25°, med en fjäder som skvalpar till.
  Gravitationssensorn läses av Reanimated direkt på UI-tråden, **en sensor per
  skärm** (provider runt Hem och Kretsen) och inte per streck, och den lever
  bara medan skärmen har fokus. Ligger telefonen platt står vattnet rakt. Med
  reducerad rörelse startas sensorn inte. Tecknet skiljer mellan iOS och
  Android (`GRAVITY_SIGN`) — står vattnet åt fel håll på en plattform är det
  det talet som ska vändas.
  **Strecken är glasrör:** en ljus kant runt om, mörkare sidor än mitt
  (rundning) och två reflexer, allt statiskt ovanpå vattnet (`GlassOverlay`).
  **Små bubblor stiger i vattnet** (`bubbles`-propen): tre per streck på Hem,
  två på Kretsens smalare streck, med fasta i stället för slumpade tal så att
  ytan ser likadan ut när man kommer tillbaka — men olika per instans, så att
  medlemmarnas bubblor inte stiger i takt. Inga bubblor med reducerad rörelse.
  **Två saker håller det jämnt på Android, och ingen av dem får tas bort:**
  vågskikten har `renderToHardwareTextureAndroid` (de cachas som textur och
  flyttas utan omritning), och `package.json` slår på Reanimateds
  `ANDROID_SYNCHRONOUSLY_UPDATE_UI_PROPS`. Utan flaggan går varje bildruta av
  varje animerad vy genom React Natives skuggträd i New Architecture, och
  åtta streck i Kretsen räckte för att det skulle hacka. Flaggan läses vid
  bygget (Reanimateds android/build.gradle) — ändras den krävs en ny dev-build.
  Det är ett medvetet undantag från *Bakgrunden rör sig inte* — strecken är
  innehållet och inte bakgrunden, och de ska se ut som vatten. Slingorna
  stoppas när skärmen tappar fokus (flikar avmonteras inte) och står still med
  reducerad rörelse. De drev en tid bara efter en ändring och lade sig sedan;
  det ändrades på begäran.
  **Blocket står centrerat** i ytan mellan topbaren och flikraden, med jämn
  luft mellan streck, siffra, målrad och PAUSE-knapp (gapet mot knappen
  36–56). Det stod förankrat i nederkanten så länge att göra-lakanet låg där;
  med lakanet borta delas överskottet lika över och under.
  **Målet ändras på Hem med `− 1h +` under siffran**, inte genom att trycka
  på strecken; ratten finns kvar bara för det första målet (*Set a daily
  goal*). Stegen är ratten egna (`GOAL_OPTIONS`), och sparningen väntar
  `GOAL_SAVE_DELAY_MS` efter sista trycket så att en serie tryck blir en
  skrivning. Kretsens streck öppnar fortfarande ratten. (Med ringvyn och
  `RING_OPENS_GOAL` gäller det omvända: ringen öppnar ratten och raden döljs,
  se ringstycket ovan.)
  Dagssumman kommer alltid ur `get_daily_goal_progress()`, som summerar de
  egna `pause_sessions`. Den kom förr ur `get_circle_progress()` för den som
  var med i en krets; med upp till tre finns ingen enskild "kretsens dag", och
  ringen är ens eget tal. Enda skillnaden mot kretsflikens brickor är dagen
  man går med: ledgern räknar bara det som hänt medan man varit medlem.
- **Dagspåminnelsen räknar mot samma tal**, och läser det genom samma
  `get_daily_goal_progress()` som ringen utan krets — alltså inte en fjärde
  läsare av `profiles.daily_target_seconds` att hålla i takt, utan en andra
  anropare av en RPC som redan finns. Det är också skälet att notisens siffra
  följer reglerna för höjning och sänkning av sig själv: en sänkning ligger i
  `pending_target_seconds` och RPC:n svarar med ribban som faktiskt gäller.
  `enableDailyReminder()` anropas från `setDailyGoal()` — se notisavsnittet
  högst upp.
- **Utan mål står ringen ändå, tom, med *Set a goal* inuti** — ett tryck
  öppnar ratten. Förr stod bara rubriken `Ready for a pause?` med en länk
  *Set a daily goal* under, och länken doldes med krets och efter *Set up
  later*. Testare med nya konton såg då ingen ring alls och hittade målet bara
  via kretsfliken. Tomringen visas för alla, med eller utan krets: den är
  samma yta som sedan fylls, inte en uppmaning till. (Rubrikgrenen finns kvar
  bara för `HOME_RING_VIEW = false`.)
- **Solo-läget visar ringen och ingenting mer.** Potten, stegen, nivåmärket,
  flödet och reaktionerna kräver alla en krets och syns inte — och orden runt
  ringen nämner varken *circle* eller *together*, för det finns ingen och
  ingenting att dela. Ett tal man lovat sig själv är ett helt läge, inte en
  halv grupp.
- **`DurationWheel` bor i [components/duration-wheel.tsx](components/duration-wheel.tsx)**,
  inte längre inne i kretsfliken. Två skärmar väljer samma tal, och två kopior
  av ratten hade glidit isär — samma skäl som `intro-chrome.tsx` finns för att
  stegen inte ska bli sju skelett.

### Veckans taggar — en spegel i hörnet, inte ett mål

**Hems nedre vänstra hörn visar veckans taggar som streck**
([components/week-tally.tsx](components/week-tally.tsx),
[lib/weekTally.ts](lib/weekTally.ts), november 2026, på begäran): **ett
streck per taggad paus** sedan måndag i telefonens tid, ingen målsiffra och
inget tak. Utan taggar i veckan syns inte hörnet alls.

- **Exklusivt genom återhållsamhet och en avslöjning.** Hörnet är *THIS
  WEEK* i glesa versaler och en enda rad korta **platta, rundade streck**
  ([components/tally-rod.tsx](components/tally-rod.tsx)) i rummets kulör,
  alla med samma lucka (en större lucka mellan intentionerna föll på
  begäran: strecken lästes två och två). Över fjorton streck står
  resten som `+N`. **Kulören bor inuti:** ett tryck öppnar arket med varje
  intention — emoji, namn och sina streck i sin egen ton — och *Tag your
  pauses ›*, som öppnar statistiken nedrullad till *Recent pauses*
  (`/stats?focus=recent`). Arket har ingen förklarande text.
- Det som föll på begäran: emoji och kulör per intention i hörnet (rörigt),
  strecken i glas med PAUSE-knappens material och en ljusreflex, och raderna
  *N pauses with an intention* och *Every tagged pause adds a line*.
- Ett nytt streck växer upp ur raden med en haptik.
- **De otaggade står sist, i ljusgrått och utan emoji** (`ink20` för
  strecken, `ink40` för texten, en tom rund ruta i `ink08`), i hörnet och
  som raden *Untagged* i arket — pauser från en minut, samma gräns som taggkortet.
  Taggas en växer ett fullt streck fram och ett tonat försvinner; bara det
  taggade ger haptik. Hörnet syns alltså så fort veckan har en paus.

- **Det ersatte vanemålen** (nedan), av tre skäl. Tiden i ringen ska vara
  sidans enda löfte, och ett andra mål i en annan enhet slogs med den. Målen
  krävde en inställning som nästan ingen gjorde — en användare av 29, medan
  hälften av alla pauser redan taggas. Och den som nått ett vanemål fick
  ingenting för nästa paus; strecken har ingen ände.
- **Ringens språk, inte vattnets.** Ett nytt streck ritar sin kontur färdig
  med ringens svep (`strokeDashoffset`, ~0,9 s), fylls i intentionens ton med
  ett mjukt sken och landar med en haptik. Det går när räkningen stigit sedan
  hörnet senast visades: Hem byter `refreshKey` när taggkortet stängs och när
  pausens rad landat, och en tagg satt i statistiken syns när man kommer
  tillbaka till Hem.
- Formen kom ur en genomgång av prisade vaneappar (Streaks, (Not Boring)
  Habits, Gentler Streak, Duolingos tomma frysplatser), och den prövades i
  tre steg: en hel pausmarkering (två streck) per dag föll för ett streck per
  gång, och tonade kapslar sida vid sida med PAUSE-knappens stora streck föll
  för att de trängde sig på.
- Två rader ryms under PAUSE-knappens golv (56), som lappen. En tredje gör
  inte det: hörnet rapporterar sin höjd och Hem lyfter blocket med det som
  sticker upp (`cornerLift`, i extras och som blockets `paddingBottom`).
  Borta i nattläge och medan taggkortet står uppe.

### Vanorna — en intention och dagar i veckan (vilande)

**Ingen yta i appen läser eller sätter vanemålen längre** — se *Veckans
taggar* ovan. Koden och schemat står kvar så att de går att ta tillbaka;
det som följer beskriver dem som de var.

Efter önskemål från användare om mål kopplade till vanor och inte bara tid.
Ett vanemål är *📖 Reading · 3× a week*: en intention och ett antal dagar.
Schemat bor i [supabase/habits.sql](supabase/habits.sql) (körs för hand efter
`sleep.sql`), klienten i [lib/habits.ts](lib/habits.ts) och raderna i
[components/habit-goals-editor.tsx](components/habit-goals-editor.tsx).

- **Det är ingen ny registrering.** En vana räknas ur pauser som redan bär
  intentionen, vald före pausen eller taggad efteråt.
- **De sattes i en ruta på Hem**, först under dagsmålets ratt (*Your goals*)
  och sedan en kort tid i en egen ruta bakom hörnet. *Add a habit* byter
  rutans innehåll mot
  *Choose a habit*: alla intentioner som rutor, tre i bredd, i sina egna
  toner, och de som redan är vanor nedtonade med en bock. En rad chips att
  svepa i satt där först och gömde de flesta. Sist står **+ Your own**, med
  profilens två fält (emoji och namn): den nya intentionen sparas som en egen
  i samma fil (`addCustomCategory` i app/pauseLogger.ts), läggs till bland de
  som erbjuds före pausen, och blir direkt en vana.
- **Högst tre** (`MAX_HABITS`, speglat i `set_habit_goals`; var två och
  höjdes på begäran i november 2026). Rutan får plats på en iPhone SE nu
  när ratten inte delar den. **Kör om habits.sql** — en gammal databas
  vägrar den tredje.
- **Fyra regler i `get_habit_progress`:** dagar och inte pauser (två läspauser
  samma dag är en dag), veckan börjar måndag i användarens egen tid, pauser
  under fem minuter räknas inte, och bara `kind = 'pause'`.
- **Etikett eller id:** intentionen ligger som `READING` eller `read`, så
  målraden sparar båda (`label` kopieras vid sparningen) och räkningen
  matchar på endera.
- **Ingen notis.** Raden på taggkortet (*2 of 3 this week*) är nästa steg
  att pröva. Kretsen ser inte vanorna.

## Sömnläget — en natt är ingen paus

Användare lade telefonen nedåt över natten med en vanlig paus igång. Eftersom
dagen räknas på `ended_at` landade åtta timmar på **morgonen**: dagsringen
full klockan sju, kretsens pott och stege uppe åtta timmar på en natt, och
kretsens dagsmålsnotis ute för en natts sömn. Därför finns ett eget läge.
Schemat bor i [supabase/sleep.sql](supabase/sleep.sql), klientsidan i
[lib/sleep.ts](lib/sleep.ts) och [lib/homeMode.ts](lib/homeMode.ts).

- **En natt är `pause_sessions.kind = 'sleep'`**, och förvalet är `'pause'` —
  varje befintlig rad och skrivare (lådflödets kö, krasch-återställningen,
  delade pauser) skriver pauser utan att röras. Ingen gissning på längd eller
  klockslag: det är vad användaren tryckte på som avgör.
- **Varje läsare som räknar pauser filtrerar på `kind = 'pause'`.** I SQL:
  `get_daily_goal_progress`, `record_circle_pause` och grinden
  `analytics.counted_sessions`. I klienten: statistikens diagram, my-wrapped,
  `findOnce` i pauseTags, och vänfrågorna i friends/friend-wrapped. **En ny
  läsare som glömmer filtret räknar sömnen igen, och ingenting felar** —
  samma fälla som analysgrindarna finns för.
- **Natten är privat, och det är policyn som bär det.** SELECT-policyn på
  `pause_sessions` släpper bara igenom vänners rader med `kind = 'pause'`.
  Vänner läser `pause_sessions` rakt från klienten, så ett filter där vore
  bara en artighet. `record_circle_pause` vägrar en sömnrad även om en klient
  skickar dess id, så natten når aldrig ledgern — och därmed varken potten,
  stegen, veckomålet eller dagsmålsnotisen. `is_pausing` sätts inte under en
  natt, och natten loggas inte i den lokala pausloggen.
- **En natt hör till kvällen den började**, med gränsen vid lokal middag
  (`sleep_night_of()`). En sömn som börjar 01:00 tisdag är alltså
  måndagsnatten.
- **En paus som rörde natten frågar *Were you asleep?*** (november 2026, på
  begäran; ersatte reglerna från oktober nedan). Natten är 00:00–05:00 i
  telefonens tid (`isNightHours()`, `nightOverlap()` i [lib/homeMode.ts](lib/homeMode.ts)).
  - **SLEEP går att välja när som helst** och är då en natt hela vägen.
    Oförändrat.
  - **En paus går att starta efter midnatt, och fortsätter förbi den.** Hem
    står i nattläge som förval mellan 00 och 05, men *Day* går att välja. Ett
    eget dagval från kvällen står sig inte över midnatt (`refreshHomeMode`).
    *Join* på en pausinbjudan startar en vanlig paus också på natten.
  - **Frågan ställs när pausen slutar, före allt sparande** (`finishPause` i
    [app/pausing.tsx](app/pausing.tsx)), om minst 30 minuter
    (`ASK_ASLEEP_MIN_MS`) av pausen låg i natten. Före, för att kretsens
    dagsmålsnotis annars hinner gå ut för en natts sömn. *Yes*: tiden före
    natten blir en paus som slutar en sekund före midnatt (dagen räknas på
    `ended_at`), och resten en sömnrad från midnatt — eller från starten,
    om pausen började efter midnatt — till lyftet, utan uppvaknanden. Blir
    pausdelen under fem sekunder är det en natt hela vägen
    (`SESSION_ENDED.night`) och den slutar på Hem som en natt. *No*: en
    paus hela vägen. Händelsen är `pause_asleep_answered`.
  - **Det bygger på ärlighet, och kretsen ser tiderna.** En paus som rörde
    natten i medlemmens tid får `started_at`/`ended_at` i flödets metadata
    (`record_circle_pause`), och flödet säger *took a 7h pause · 23:10 –
    07:00* i läsarens tid. Kör om circles.sql.
  - **"Pausing now" visas inte mellan 00 och 05** (app/pausing.tsx skriver
    `off` då, och servern släcker flaggan vid midnatt).
  - **Dör appen frågar ingen:** krasch-återställningen kapar pausen vid
    midnatt som förut (och delar en gammal checkpoint med `nightStartAt`).
  - Taggningen efter pausen (`findOnce` i lib/pauseTags.ts) letar tillbaka
    till strax före senaste midnatt, för dagdelen taggas först på morgonen.
  - Förr (oktober 2026) startade varje väg in i en paus en natt mellan 00 och
    05, Hem låstes i nattläge, och en dagpaus blev en natt automatiskt vid
    midnatt. Det föll för att det inte gick att pausa efter midnatt.
  - Lådans session och regulate berörs inte.
- **Det finns inget nattmål, och det ska inte komma tillbaka utan ett nytt
  skäl.** Ett fanns en kort tid (`profiles.nightly_target_seconds`,
  `set_night_goal`, en ratt på 5–10 h) och togs bort. Appen kan inte få någon
  att sova längre — bara påverka telefonen: när den läggs ner och om den tas
  upp. Timmarna är mest hur länge någon sov, och ett missat nattmål läses som
  ett omdöme om natten, alltså skuld, som är fel motor i den här appen.
  Natten **spåras**: läggdags, längd, uppvaknanden. Kolumnen står kvar oläst
  (kolumner droppas inte); funktionen droppas i sleep.sql. Ingen notis heller.
- **Flödet är pausens eget** ([app/pausing.tsx](app/pausing.tsx),
  `pauseType: 'sleep'`), med samma frysning när telefonen lyfts. Skillnaderna:
  - Ett lyft efter första nedläggningen är ett **uppvaknande**. Det räknas
    (`wake_count`, `awake_seconds`) när telefonen läggs ner igen; lyftet som
    avslutar natten räknas inte.
  - Natten **tar slut av sig själv** när telefonen varit uppe i
    `SLEEP_AUTO_END_MS` (20 min) **med appen framme** — räknat från lyftet
    eller från att appen kom fram, det som är senast. Annars hade en natt
    avslutats i samma ögonblick som appen öppnades efter ett lyft vid tre.
    Skärmen säger det inte längre (raden *The night ends after 20 min
    awake* togs bort på begäran) — den visar bara *Clock paused*.
  - **Natten slutar vid lyftet**, inte vid knappen eller när fristen gick:
    `started_at` är första nedläggningen (läggdags), `ended_at` lyftet.
  - **Den går inte att backa ur** (BackHandler + `gestureEnabled: false`). En
    övergiven paus kastas — rätt för en paus, en förlorad natt för en natt.
  - Inget uppåtljud — ett pip vid tre väcker den som ligger bredvid.
  - Knappen heter **Finish**, som pausens — samma ord, röd och hållen.
    (Den hette en kort stund *End night*; ett eget ord för samma handling
    gav bara två knappar att lära sig.) Bara `accessibilityLabel` säger
    *Finish the night*.
  - Krasch-återställningen räknar en natt till **nu** om appen lämnades
    nedåtvänd och still (`runningAtLeave` i checkpointen), eftersom iOS gärna
    dödar en app i bakgrunden under natten; annars stannar den vid pulsen.
    Tak: `SLEEP_MAX_SECONDS` (16 h). Kortare än `SLEEP_MIN_SECONDS` (5 min)
    sparas inte.
- **Det som inte går att se är samma gräns som pausens, och den svider mer en
  natt.** Lyfts telefonen till en annan app syns det inte förrän Pause öppnas
  igen. Låser man telefonen i handen innan den läggs ner fryser klockan när
  appen lämnas, och står frusen tills appen öppnas — hela natten. Skärmen
  säger därför *let the screen turn off by itself* före första nedläggningen.
- **Hem byter läge med en Day / Night-kapsel** ovanför hälsningen.
  Förvalet följer klockan (natt 20–05); ett eget val står sig i fyra timmar.
  Läget bor i en delad butik ([lib/homeMode.ts](lib/homeMode.ts)) och inte i
  skärmen, för tre läsare måste vara överens: Hem, flikraden och botten bakom
  scenerna. **Nattläget flyttar Hem till `night`-rummet** — mörkt i båda
  lägena, samma rum som natten pågår i — och flikraden följer med, inklusive
  det inaktiva bläcket. Statusraden tvingas ljus bara medan fliken har fokus.
- **Nattläget är en måne och SLEEP-knappen, ingenting annat**
  ([components/night-moon.tsx](components/night-moon.tsx)). Ingen siffra,
  ingen klocka, inga uppvaknanden: allt om natten som gått står i
  statistiken, och sidan finns för knappen. Under månen står *Ready for bed?*.
  Att göra-lappen i hörnet visas inte heller i nattläge — den hör till dagen.
  - Den har varit två saker före månen, och båda togs bort: en **ring mot ett
    nattmål** (målet är borta, se ovan) och en **urtavla** med bågen från
    läggdags till uppvaknande, timmarna i mitten och `23:10 – 07:02 · woke
    2×` under. Urtavlan visade sånt statistiken redan visar, och drog blicken
    från det sidan är till för. Lägg inte tillbaka nattens siffror här.
  - Månen är svg: en gloria i rummets `hue`, skivan, skuggan som gör den till
    en skära (en **mask** — en cirkel målad i bakgrundens färg hade synts som
    en fläck mot toningen), och åtta stjärnor på fasta platser. **Inget rör
    sig.**
- Nattläget har ingen intention, ingen valskärm (SLEEP startar direkt, hållen)
  och ingen sammanfattning: natten slutar på Hem **i dagläge** — det är morgon
  (`markNightEnded` väljer `day`, som ett eget val så att gårdagens nattval
  inte står sig).
- **Statistiken har en liten sektion SLEEP** över pauserna, med tre tal:
  **sviten** (nätter i rad med SLEEP, oavsett längd), **snittläggdags** och
  **snittsömn**, över de senaste 30 nätterna. Den syns bara när det finns en
  natt, och har inga rader per natt — varje natt står redan som eget kort i
  listan. Ett veckodiagram (sju streck från läggdags till uppvaknande) stod
  där en kort tid och togs bort på begäran. Sammanfattningen ligger på samma
  natthimmel som nattkorten, med nattpalettens text.
  - Sviten belönar vanan att lägga undan telefonen, inte sömnen — därför
    räknas varje natt. Den börjar i natten som gäller nu eller natten innan
    (på eftermiddagen har kvällens natt inte börjat, och det är inte ett
    brott); en saknad natt bryter den. Vilken natt som "gäller nu" kommer ur
    `get_night_progress`, inte ur klientens klocka.
  - Läggdagens snitt räknas runt midnatt (`avgBedtime`): 23:30 och 00:30 ger
    00:00, inte 12:00.
  - **Nätterna står också i listan under *Recent pauses***, som egna kort med
    natthimmel och en SLEEP-tagg
    ([components/sleep-session-card.tsx](components/sleep-session-card.tsx)).
    Kortet läser all sin text ur **nattpaletten** och inte ur statistikens —
    himlen är mörk i båda lägena, och ljuslägets bläck hade försvunnit i den.
    Stjärnorna räknas ur radens id och står still. Inga taggar, ingen vän,
    inget meddelande; svepet raderar som för en paus, och SLEEP hämtas om.
  - **Himlen bor i [components/night-sky.tsx](components/night-sky.tsx)** och
    delas av nattkorten och sammanfattningen. Den **mäter sitt kort** och
    ritas i pixlar: som en svg med `width="100%"` över `absoluteFill` löstes
    procenten inte upp mot kortets verkliga höjd, och himlen såg avklippt ut.
    Gå inte tillbaka till procent.
  - **Diagrammet ovanför listan räknar bara pauser** (`pauseSessions`) — en
    natt hade gjort det till ett sömndiagram.
- **En paus kan taggas som natt i efterhand**, och det är så lådan får
  nätter: lådan vet inte vilket det är, så både NFC-pausen och appens lådpaus
  sparas som `'pause'`. *SLEEP* står sist bland intentionerna, på taggkortet
  på Hem och under pausens kort i statistiken, som en marinblå kapsel med
  månen (`SleepChip` i [components/pause-tag-chips.tsx](components/pause-tag-chips.tsx)).
  **Bara för ensamma lådpauser** (`with_pod`): en telefonpaus blir en natt
  genom att startas med SLEEP i nattläget. `tag_pause_as_sleep`
  ([supabase/sleep_tag.sql](supabase/sleep_tag.sql), körs efter sleep.sql och
  circles.sql, **före appen** — statistiken väljer `tagged_as_sleep`) gör
  raden till en natt och tar bort dess ledgerrader och flödesrader, så att
  natten är privat också i efterhand. Det som redan hänt står kvar
  (dagsmålsnotisen, en låst vecka, en nivå, tiden i en Global Pause). På en
  taggad natt går SLEEP att trycka på: intentionerna öppnas under kortet, och
  en av dem gör natten till en paus med den etiketten (`untag_sleep`), som
  räknas in i kretsen igen. En natt startad med SLEEP går inte att göra till
  en paus.
- **Körordning:** sleep.sql först, sedan om dailygoal.sql, circles.sql och
  analytics.sql. Klienten filtrerar på `kind`, så **en app med det här ute
  före SQL:en får tomma listor** i statistik, wrapped och Friends.

## Circles

Tredje fliken, [app/(tabs)/circle.tsx](app/(tabs)/circle.tsx) — en liten
grupp (2–10 personer, mjuk gräns, bara styr hur många man kan bjuda in). Man
kan vara med i upp till tre — se *Flera kretsar* nedan. Schema + RLS + RPC:er
ligger i
[supabase/circles.sql](supabase/circles.sql) — det finns inget
migrationsverktyg i det här projektet, filen körs för hand i Supabase
SQL-editorn (samma konvention som RPC-kommentaren högst upp i
`app/add-friend.tsx`).

- Allt utom `circle_weekly_goals` muteras bara via `security definer`-RPC:er
  (samma anda som `cancel_shared_pause`/`get_partner_session_status`) —
  det är där invarianterna sitter (max 8, en cirkel per person, reglerna för
  veckomålet nedan).
- **Att skapa en krets går genom
  [app/circle-create.tsx](app/circle-create.tsx), inte genom ett namnfält.**
  Två steg — vad en krets är, och sedan namnet — innan `create_circle`
  anropas. Det som inte går att gissa sig till är att dagsmålet är ditt eget
  och inte något kretsen delar ut, och att veckan ändå kräver allas
  (`goals_set_count = member_count`). Sidan säger just de två sakerna, delad
  i **YOU / THE CIRCLE / TOGETHER** — vem som gör vad, inte numrerade regler,
  för tre punkter i en lista läser alla som villkor.
  - **Mekaniken står inte här.** Ett utkast hade en tredje sida med potten på
    94%, stegen som inte skrivs om när någon lämnar, och varningen om att en
    medlem utan mål blockerar veckan. Allt tre är sant och allt tre beskriver
    siffror som står på kretsfliken — före en krets som ännu inte finns läses
    de som villkor för ingenting. Lägg inte tillbaka dem här; hör de hemma
    någonstans är det bredvid talen de handlar om.
  - Skärmen bygger sina steg av `IntroStep`/`useIntroStyles` i
    [components/intro/intro-chrome.tsx](components/intro/intro-chrome.tsx) —
    samma skelett som introduktionen, men båda stegen i en fil: de är text
    och ett textfält, och delar det enda tillstånd som finns.
  - Sista steget lämnar över till `circle-invite` med `replace` och
    `from=create` (inte `push`): kretsen finns redan, och att kunna backa in
    i namnfältet igen ger bara "You are already in a circle." Parametern är
    också det som ger invite-skärmen sin avslutsknapp — där bakåt annars
    betyder "tillbaka till kretsen" skulle den efter ett skapande läsas som
    ett ångrande.
  - **Den som tar emot en inbjudan får samma genomgång, på en sida.**
    [app/circle-welcome.tsx](app/circle-welcome.tsx) visar YOU / THE CIRCLE /
    TOGETHER efter bocken i `circle.tsx`s `invitesSection`. Det var förr en
    känd lucka: de flesta medlemmar kommer in just den vägen, och reglerna
    ovan nådde dem aldrig. Tre skillnader mot skaparens version, och alla tre
    är avsiktliga — rubriken namnger kretsen i stället för att beskriva vad en
    krets är (den finns ju redan), blocken är ett steg och inte tre (hen har
    redan tryckt ja och vill in), och det finns ingen bakåtlänk (det finns
    ingenstans att backa till).
    - **Blocken delar `IntroPart` med skaparens sida.** Komponenten bodde i
      `circle-create.tsx` och flyttade till
      [components/intro/intro-chrome.tsx](components/intro/intro-chrome.tsx)
      när den fick två läsare. Poängen med sidan är igenkänningen — den som
      läst den och senare själv skapar en krets ska möta samma sida — och två
      kopior hade glidit isär. Samma skäl som `duration-wheel.tsx` finns för.
    - **Flaggan sätts vid accepterandet och rivs vid `Got it`**, inte vid
      visning (`setPendingCircleWelcome`/`clearPendingCircleWelcome` i
      [lib/introPrefs.ts](lib/introPrefs.ts), per enhet som temat). Stängs
      appen mitt i sidan kommer den tillbaka. Att flaggan bara *sätts* vid
      ett accepterande är också det som gör att ingen befintlig medlem möts
      av sidan efter en uppdatering, och att skaparen aldrig ser den.
    - **Navigeringen sker i `load()`, inte i `handleAcceptInvite`**, så att
      vägen till sidan är en och samma oavsett om man kom via bocken eller
      via en app som stängdes. `welcomeCheckedRef` gör det till ett försök
      per montering: `load()` kör var fjärde sekund, och en navigering som
      upprepas så ofta vore en fälla och inte en sida.
- **Veckomålet är en tabell av personliga mål, inte ett tal.** Varje medlem
  sätter sitt eget `profiles.daily_target_seconds` (`set_daily_goal`) — talet
  bor på profilen och inte på medlemsraden, se Dagsmålet ovan.
  Cirkelns pott för veckan är summan av dem, men målet är nått först när
  **varje** medlem klarat sitt eget — potten kan alltså stå på 94% och ändå
  vara olåst. Det är meningen, och skärmen måste säga det rakt ut, annars
  läses det som en bugg — den gör det i den utfällbara listan, bredvid
  raderna som visar vem som fattas, där meningen blir begriplig i stället för
  kryptisk. Listan är hopfälld som förval; kortet är knappen som fäller ut
  den. Vecka = måndag 00:00 UTC (`circle_week_start()`), samma gräns för alla
  oavsett tidszon.
  - **Höjning gäller genast, sänkning alltid från nästa måndag.** Inget
    villkor om huruvida man hunnit pausa (den regeln fanns förr och är
    borttagen, liksom fältet `paused_this_week` som bara tjänade den) — den
    här är både enklare att förklara och omöjlig att spela: veckan kan aldrig
    vinnas på en ribba som sänkts medan den pågick. En sänkning parkeras i
    `pending_target_seconds` och är inert tills veckoskiftet promotar den, så
    varken potten eller utvärderingen kan se den. Höjer man medan en sänkning
    ligger och väntar rivs den — man har ändrat sig om att sänka.
  - Svaret från RPC:n har `deferred: true` vid en sänkning, vilket skärmen
    **måste** berätta, annars ser användaren sin gamla siffra kvar och tror
    att sparningen misslyckades. Regeln står inte skriven i modalen — raden
    **STARTS NEXT WEEK** dyker upp först när man snurrar under sitt
    nuvarande mål. Den är alltid renderad och bara osynlig när den inte
    gäller, annars flyttar sig knappen under fingret medan man snurrar. En
    väntande sänkning visas som "Next week: 30 min" under ringen i heron och
    i den egna raden.
  - Flödestexten för en sänkning säger bara "adjusted their goal from next
    week" — utan siffra, aldrig "lowered". En höjning loggas med
    `raised: true` i metadatan och blir "raised their goal to 1h"; ett
    första mål blir "set their weekly goal to 1h". Sätter man om samma
    siffra som redan gäller loggas ingenting alls.
  - **Ingen synlighetsinställning gäller de här raderna.** Det finns ingen
    per-användare-inställning för måländringar; `profiles.show_stats` styr
    vänner-fliken, skrivs `false` vid registrering och ignoreras medvetet
    inne i cirklar. Ska måländringar kunna döljas behövs en ny flagga.
  - Ingen röstar om någons siffra, och cirkeln har ingen delad fritext alls:
    `propose_group_goal`/`confirm_group_goal` och kolumnen `circles.group_goal`
    (som en kort stund hette `pact`) är borta. En röstning om ett tal någon
    annan ska leva upp till är meningslös, och en fritext som ingenting läser
    och vem som helst kan skriva över höll inte ihop det den skulle hålla
    ihop. Det delade är potten och stegen; det personliga är veckomålet och
    planerna.
  - **Ordvalet i UI:t:** siffran heter *goal*. Raderna som förr hette *plans*
    heter numera *to do* på båda skärmarna — se *Att göra* nedan. Ordet fick
    inte vara *goals* då och får inte vara det nu: annars finns det två olika
    saker med samma namn på samma skärm. Tabellen och aktivitetstypen
    `weekly_goal_updated` behåller sina gamla namn; bara orden användaren ser
    ändrades.
  - **Att göra är rivet (november 2026, på begäran).** Lappen på Hem gav
    plats åt veckans taggar (se *Veckans taggar*), kretsens lappar åt
    kretsens intentioner (se *Kretsens intentioner*), och
    `components/todo-sheet.tsx` och `lib/todos.ts` är raderade. *Ask for
    support* läser inte längre listan, så gruppen *On your list* står
    aldrig. `wishlist_items` står kvar oläst, och **`wishlist.sql` ska stå
    kvar**: den bär också förfrågningarnas `recipient_ids`-policy. Det som
    följer är historiken.
  - **Att göra är tillbaka, som en lapp och inte ett lakan.** Lakanet *To do*
    längst ner på Hem och kretsflikens sektion *To do* revs för att de tog för
    mycket plats. Listan kom tillbaka på begäran som **ett hörn av en post-it
    som sticker upp nere till vänster på Hem** (`TodoPostIt` i
    [components/todo-sheet.tsx](components/todo-sheet.tsx)), med arket bakom
    den, och i kretsfliken som **en rad lappar, en per medlem**
    (`CircleTodoNotes`).
    - **Lappen ligger under PAUSE-knappens golv**, alltså inom de 56 punkter
      som `MIN_BOTTOM_GAP` + `BOTTOM_PAD` alltid lämnar fria i
      [app/(tabs)/index.tsx](app/(tabs)/index.tsx). Därför behöver heronens
      räkning inte veta om den. `PEEK_H` är 54; blir lappen högre än 56 måste
      den in i `heroExtras`. Den döljs medan taggkortet står uppe, för de
      ligger över samma hörn.
    - **Lappen visar två punkter** (`POST_IT_ITEMS`), med små rutor och `+N`
      för resten, och etiketten `TO DO` bara när listan är tom. Den visade
      förr etiketten och en halv rad, och det var den halva raden som
      rapporterades som avklippt. Etiketten fick ge plats: rutorna säger
      redan "att göra".
    - **Lappen guppar upp `BOB` (18) varje gång Hem får fokus** och sjunker
      tillbaka — hörnet lästes annars som avklippt och inte som något att
      trycka på. Klippet är `BOB` högre med samma tal i `paddingTop`, så
      vilan är oförändrad och heronens räkning behöver inte veta om guppet.
      Inget gupp med reducerad rörelse.
    - **Pappret är inte palettstyrt** (`PAPER`), av samma skäl som regnbågen på
      nivåmärket: en post-it har sin egen kulör, och `highlight` är senapsbrun
      i ljust läge. Det är ett **varmt, nästan vitt papper** (designsystemets Cream ljusad,
      `#fbf6ec` ljust / dämpad `#e7dfd0` mörkt) med Navy-bläck och tunna
      neutrala linjer. Det var gult (för mycket uppmärksamhet, fanns ingen
      annanstans), en kort stund pastell-lila, och sedan Ice (blåvitt), som
      krockade med Kretsens gröna i ljust läge. Pappret ska vara neutralt nog
      för både det blå och det gröna rummet.
    - **Arket är den egna listan**: skriva, bocka av, ångra, radera. Avbockade
      punkter syns en vecka (`DONE_VISIBLE_DAYS`), sedan bara i databasen.
      - **Det är samma papper som lappen** (`PAPER`, inte rummets
        `modalSurface`), med tejp i stället för greppstreck och lappens bläck
        på bockarna. Plusknappen är däremot accentens blå — den är det enda
        ifyllda, och ifyllt är accenten i hela appen. Kretsens läsark delar
        utseendet.
      - **Det växer fram ur lappen**: lappens ruta mäts vid trycket
        (`NoteRect`), och arket börjar där i lappens storlek och vridning och
        krymper tillbaka dit när det stängs. Lappen döljs under tiden
        (`lifted`), annars finns den två gånger. Modalen har genomskinliga
        system-fält så att dess koordinater är fönstrets. Kretsens väg in har
        ingen lapp att växa ur och glider upp som förut. Inget växande med
        reducerad rörelse.
      - **Det är linjerat**: blå linjer och en röd marginal, som ett gult
        block. Varje rad är exakt `LINE` (36) hög och linjerna ritas bakom
        med samma steg, så texten står *på* linjerna. Allt i listan måste
        vara en multipel av `LINE` — en marginal förskjuter allt under sig,
        och därför har *Ticked off this week* en tom rad ovanför sig.
        Bocken, ögat och krysset står vid radens **första** linje, inte
        centrerade: en punkt som bryter är två `LINE` hög, och centrerat
        hamnade ikonerna rakt på linjen mellan raderna. Avbockade punkter
        har ingen tidsstämpel (*just now*) — rubriken säger redan veckan;
        den står bara kvar i `accessibilityLabel` på kretsens lappar.
      - **Att bocka av ger en pappersknäpp**: ett `Rigid` och ett `Light`
        70 ms senare. Att ångra ger bara ett `Soft`.
    - **Punkterna är handskrivna, i Kalam**
      ([lib/handFont.ts](lib/handFont.ts), `@expo-google-fonts/kalam`) — på
      lappen, i arket och på kretsens lappar. Bara punkterna, aldrig
      etiketter, knappar eller fotnoter: det någon *skrivit* ska se skrivet
      ut. Caveat satt där först och valdes bort på begäran; de rundare
      handstilarna läser som en barnbok. `useHand()` skalar storleken efter
      typsnittets x-höjd (`HAND_SCALE`, prövas om vid byte) och sätter ingen
      `fontFamily` förrän typsnittet är laddat.
    - **Arket lyfter sig själv över tangentbordet**, med höjden ur
      `Keyboard`-händelserna — samma lösning som circle-chat.tsx, och av
      samma skäl: med `edgeToEdgeEnabled` gör KeyboardAvoidingView ingenting
      på Android. Lägg inte tillbaka en KAV ovanpå, då räknas tangentbordet
      två gånger.
    - **`onChanged` läses ur en ref i arket.** Kretsfliken skickar en ny pil
      vid varje `load()`, och som beroende nollade den fältet mitt i
      skrivandet var fjärde sekund.
    - **Kretsens lappar står mellan ringen och flödet**, i ringens ordning
      (man själv först, aldrig sorterat efter tal). Varje lapp visar fyra
      punkter, öppna först och sedan veckans avbockade, överstrukna. Den egna
      lappen öppnar arket, de andras öppnar hela listan som bara går att läsa.
      Väljs någon i ringen rullas hens lapp fram och de andra tonas bak, som
      brickorna. Listorna hämtas i `load()` (var fjärde sekund), så en bock
      syns lika fort som i flödet.
    - **Bara kretsen ser listan, inte vännerna, och det står där man skriver**
      (*Your circle can see this list.* / *Only you see this list until you
      join a circle.*). Policyn på `wishlist_items` släpper igenom egna rader
      och kretskamraters (`shares_circle_with`,
      [supabase/wishlist.sql](supabase/wishlist.sql)). Vänner prövades en kort
      stund (`is_friend_with`, som filen nu droppar) och valdes bort av två
      skäl. Vänlistan har ingen övre gräns. Vänner ser inte ens pausaktivitet
      utan `show_stats`, så en lista som är mer personlig än pausminuter kan
      inte vara synlig för dem som förval. Vill man visa en enskild punkt för
      vänner gör man den till en story via *Ask for support*.
    - **En punkt kan döljas för kretsen** med ögat med streck i arket
      (`wishlist_items.hidden_from_circle`, inte `private`, som är reserverad
      för utmaningar). Ikonen visar läget som i ett lösenordsfält: öppet öga
      när kretsen ser punkten, överstruket när den är dold, båda i fullt
      bläck. (Först var det samma överstrukna öga i två styrkor, och det gick
      inte att se vilket läge som var vilket.) Den gäller alla ens kretsar på en gång.
      Spärren sitter i SELECT-policyn **och** i de två definer-funktionerna
      som går förbi den: `complete_wishlist_item` skriver ingen flödesrad för
      en dold punkt (raden bär texten), och `circle_weekly_completions`
      filtrerar bort den. En ny definer-läsare av listan måste filtrera
      likadant. Ens egna dolda punkter visas inte på den egna lappen i
      kretsfliken — den lappen visar vad kretsen ser — men står på Hem och i
      arket, och fotnoten säger *except hidden items*.
      **Kör wishlist.sql igen före appen:** klienten väljer kolumnen, och
      utan den blir listan tom.
    - **Att bocka av går genom `complete_wishlist_item`**, så kretsens flöde
      får sin `wishlist_completed`-rad som förut. Att ångra en bock är en
      direkt update, och flödets rad står kvar.
    - Allt lästes och skrevs i `lib/todos.ts` (raderad).
  - **Ringvyn (`CIRCLE_RINGS_VIEW = true`) ersätter streckvyn nedan.** Överst
    en ring för hela kretsen (allas minuter mot allas mål, `potTotals`), med
    etiketten `EVERYONE`; under den en liten ring per medlem, fem i bredd,
    man själv först och aldrig sorterat efter tal; varje ring fylls mot
    medlemmens eget mål för perioden och tar stopp vid full. **Ett tryck på
    en bricka låter den stora ringen visa den medlemmen** — ansiktet, namnet,
    tiden, `of {mål}` (med bock när det är nått), och bågen glider till hens
    andel av sitt eget mål — och de andra brickorna tonas bak. Ett tryck till
    på samma bricka, eller på ringen, går tillbaka till `EVERYONE`. Inget
    annat sätt ut finns, och det är valt: fem synliga vägar ut (en rad med
    en mening, sedan tre tal; en kapsel *‹ Whole circle*; en knapp till
    vänster om ringen; en *Everyone*-bricka; ett kryss på ansiktet) och ett
    mörkt tittskikt över sidan prövades och föll. Andelen av kretsens tid
    visas inte. Periodvalet står centrerat ovanför ringen, lyft en bit
    (`periodPill`), med datumet strax under sig.
    - **Man bläddrar bakåt med pilarna på var sin sida om datumet.** Kapseln
      heter därför *Week | Day* och inte *This week | Today*: den är stegets
      storlek, inte "nu". Idén kom från en testare, och poängen är att se
      både sina egna och de andras gångna veckor på samma ställe som talen
      redan står.
      - **Ett svep över ringen fanns en kort stund och togs bort på
        begäran:** ett vågrätt drag på en lodrät sida blev för lätt en
        rullning. Lägg inte tillbaka det.
      - **Den valda medlemmen följer med bakåt.** Medan en period hämtas
        står de nuvarande medlemmarna kvar, och den som är vald men inte var
        med då läggs till med noll — annars föll ringen tillbaka till
        `EVERYONE` mitt i bläddringen.
    - **Reglerna är statistikens** (`pause-activity-chart.tsx`): framåt tar
      stopp i nuet, byte av period eller krets landar i nuet igen, och bakåt
      tar stopp vid kretsens första dag (`circles.created_at`) — inget annat
      tak. *Back to this week ›* / *Back to today ›* står under datumet när
      man är bakåt; raden är alltid renderad och bara osynlig i nuet, så att
      ringen inte hoppar.
    - **Pågående period läses ur `get_circle_progress`, en gången ur
      `get_circle_period`** ([supabase/circles.sql](supabase/circles.sql)),
      en gång per bläddring och inte i fyrsekunderspollen. Den visar
      medlemmarna som var med då; den som lämnat står nedtonad, för timmarna
      ligger kvar i ledgern och brickorna ska gå ihop med summan. En gången
      period visar ingen *Set your goal* och ingen *N OF M GOALS SET* — de
      handlar om nu. En vunnen vecka visar `GOAL REACHED` (veckans nummer, *YOUR FIRST
      WEEK* / *WEEK N*, togs bort på begäran), med pokalen och ett sken i
      ljust guld (`GOAL_GOLD`, `#FFD84D`, inte palettstyrt) som andas på 1,6 s och raden som sväller 4 % i samma takt
      (`GoalReachedLine`); stilla med reducerad rörelse.
    - **Ett lätt konfettiregn när man kommer in i fliken och veckans mål är
      nått** (`ConfettiRain` i [components/celebration-burst.tsx](components/celebration-burst.tsx)):
      en gång per fokus och per kretsbyte, aldrig av fyrsekunderspollen.
      Samma kulörer och regler som skuren — inget grönt, fasta tal, ingenting
      med reducerad rörelse.
    - **Målen som gällde då sparas i `circle_week_goals`**, skriven av
      `snapshot_circle_week_goals()` från `evaluate_circle_goals` (raden för
      pågående vecka skrivs om tills veckan vänt). Målet bor annars bara på
      `profiles` och skrivs över, så **de verkliga målen börjar den dag
      tabellen kom till.** Veckorna före det fylldes en gång med varje
      persons *nuvarande* mål (på begäran, oktober 2026) — en uppskattning,
      för en tom ring med *no goal* lästes som att vännen inte haft något
      mål. Fyllnaden rör bara veckor före kretsens första sparade vecka och
      skriver aldrig över en sparad rad, så circles.sql går att köra om. En
      vecka helt utan rader visar timmarna med en tom ring och *no goals
      saved*. En gången dag räknas i tittarens tidszon, samma regel som
      `today_seconds` — den visar bara och låser aldrig upp något.
    - **Körordning:** kör om circles.sql före appen; utan den svarar
      `get_circle_period` med fel och en gången period står tom.
    Rubriken bär bara chatten; belöningen, veckan, medlemmarna och utgången
    står i kretsens meny (tryck på kretsens namn). **Totalkortet och *See
    everyone* står inte i ringvyn** — summan står i ringen och var och ens tal
    på brickan; bara kortets statusrad (`GOAL REACHED` eller `N OF M GOALS
    SET`) flyttade upp under ringen. Ett befintligt mål ändras därför på Hem
    (`− +`); *Set your goal ›* står under raden när det egna saknas. Flödet
    under är oförändrat. Ringarna är
    [components/progress-arc.tsx](components/progress-arc.tsx) — svg med
    `strokeDashoffset` på UI-tråden, fylls från tomt på ~0,9 s när skärmen
    öppnas och när perioden byts, platta färger. **Ingen "pausar nu"-prick:**
    kretsfliken har inte den uppgiften, och att hämta `profiles.is_pausing`
    vore en ny fråga. `false` ger tillbaka streckvyn som den beskrivs nedan.
  - **Potten är sidans huvudsak, i designreferensens ordning:** kapseln
    *Week / Day* (hette *This week / Today* före bakåtbläddringen) ([components/segmented-pill.tsx](components/segmented-pill.tsx)),
    raden `YOUR CIRCLE` med periodens datum, medlemmarnas streck över hela
    bredden, den valda medlemmen i ord, och summan i ett kort under. Det är **en** uppsättning streck och ett kort —
    pagern och prickarna är borta, och kapseln byter period genom att strecken
    glider till sina nya nivåer.
    - Kapseln är ett medvetet undantag från "inga kapslar": den är ett val,
      inte en etikett. Markeringen är **fylld i rummets kulör**, med vit text i
      ljust läge och rummets mörka botten som text i mörkt. Det är skälet att
      Kretsens ljusa `hue` är `#23845a` och inte `#2e8b57`: vitt på den förra
      är 4.7:1, på den senare 4.2:1.
  - **Varje medlem är ett streck i potten** ([components/liquid-bars.tsx](components/liquid-bars.tsx)),
    man själv först och resten i kretsens egen ordning, **aldrig sorterade efter tal** — potten är en
    summa, inte en topplista. Fyllnaden är medlemmens tal mot sitt eget mål för
    perioden; ett tryck väljer strecket och visar namn, tal och andel av
    potten under raden. Man själv är valt som förval. *See everyone* står kvar
    längst ner i kortet: den säger vem som saknar mål, vilket ett tomt streck
    inte gör.
    - **Vattnet är pausens blå, inte kretsens gröna** — samma `hue` som Hem
      (`roomPalette(mode, 'pause')`), med en blå ton som tomt rör. Strecken
      är pausens symbol och ska se likadana ut var de än står; rummet syns i
      allt runt omkring (markeringsringen, namnet, kapseln).
  - **Raden under strecken bär `Set your goal ›` när det egna målet saknas**,
    i rummets kulör och till höger. Länken gäller alltid en själv, vem som än
    är valt, för uppmaningen får inte gömmas — se *Set your goal* nedan. När
    ett mål finns står ingen länk där (`Your goal: 6h a day ›` var en stund och
    togs bort på begäran); målet ändras på Hem (`− +`) eller i den egna raden
    under *See everyone*.
    - **Veckan är förvalet, och ska förbli det.** Dagen avgör ingenting:
      trofén, sviten och `circle_goal_achievements` hänger alla på veckan.
      Leder man med dagen gömmer man belöningen bakom ett tryck och visar
      i stället ett tal som inte registreras någonstans.
    - Utfällningen (*See everyone*) följer perioden och visar dagens siffror
      när *Today* är vald.
    - **Dagens siffror räknas i klienten, inte i SQL.**
      `get_circle_progress()` skickar redan varje medlems `today_seconds` och
      `daily_target_seconds`, så dagens pott är summan av delar som finns i
      svaret. Ingen RPC och ingen migration behövdes — och veckoribban *är*
      dagsmålet gånger sju, så de två sidorna mäter samma löfte över två
      längder.
    - **Dagen låser aldrig upp något, och får inte börja göra det.** Veckan
      har `goal_reached` med `circle_goal_achievements` bakom sig. Dygnet
      räknas däremot mot klientens egen midnatt (`p_tz_offset_minutes`), så
      två medlemmar i olika tidszoner ser olika dagspotter. Det är ofarligt
      så länge dagen bara *visar* — därför saknar dagsidan trofén med flit.
      Skulle en **delad** dagsbedrift någon gång behövas måste dygnsgränsen
      först bli delad, precis som veckans måndag 00:00 UTC.
      - Ordet *delad* bär hela regeln, och det är värt att vara noggrann med:
        kravet gäller tal som jämför eller summerar medlemmar mot varandra,
        alltså potten. `daily_goal_achievements` (se *Kretsens
        dagsmålsnotis* högst upp) är en dagsbedrift som trots det **inte**
        kräver en delad gräns, eftersom den bara säger att en person nådde
        sitt eget mål under sin egen dag — ingen jämförs med någon, och bara
        den personens egen telefon avgör när hennes dygn började. Skulle
        den siffran någon gång börja räknas ihop till något kretsen äger
        gäller kravet igen.
- **Stegen räknas ur `circle_pause_ledger`, inte ur en summering vid
  läsning.** En rad per räknad paus, unik på `session_id`. Skillnaden syns
  först senare: en medlem som lämnar skulle annars radera timmar cirkeln
  faktiskt klättrat, och en ny medlem skulle teleportera cirkeln flera nivåer
  på historik hen samlat ensam. `session_id` är därför `on delete set null` —
  raderar någon en egen paus i `stats.tsx` skrivs inte gruppens historia om i
  efterhand.
  - **Tio nivåer med namn, och två källor som måste hållas i takt.**
    Trösklar i timmar: 0/5/12/25/50/100/200/400/800/1500, och nivå 10 är
    taket. *Numret* räknas i `circle_level_for_seconds()`
    ([supabase/circles.sql](supabase/circles.sql)), för det är där
    `circle_level_ups` och flödets `level_up` skrivs. *Namnen och listan* bor
    i [lib/circleLevels.ts](lib/circleLevels.ts), som speglar exakt samma
    trösklar för att kunna rita hela stegen utan en rundtur till servern.
    Ändras en siffra måste båda ändras — annars visar brickan en nivå och
    aktivitetsflödet en annan, och ingen typkontroll fångar det.
  - **Översta steget heter *Masters of PausePod* och bryter namnmönstret
    med flit.** Det saknar `Pausers`-suffixet så att toppen sticker ut mot
    stegen under; det är inte en inkonsekvens att städa bort. Det hette
    `MYTHICAL PAUSERS` och byttes på begäran (november 2026) — det lät som en
    spelrang. Nivå 9 heter `Legendary Pausers`. Namnen bor bara i klienten,
    så ett namnbyte kräver ingen SQL.
  - Skalan ersatte en äldre (5/15/40/100/250/500, sedan +500 utan tak). Rader
    som redan ligger i `circle_level_ups` behåller sina nummer men betyder nu
    andra timintervall. Hur den historiken städas står i SQL-filen vid
    funktionerna.
  - **Stegen har ingen egen sektion i fliken.** Ingången är nivåns märke,
    som kretsens vapen **till vänster om namnet**, med `LEVEL 6` under namnet
    och chatten ytterst till höger på samma rad (`crestRow`, november 2026,
    på begäran: märket och namnet på var sin rad läste som två rubriker).
    Versal accenttext, ingen kapsel, enligt layoutspråket nedan. Märket och
    `LEVEL` öppnar stegen, namnet menyn, och hela listan ligger i en modal. Nivåns namn stod förr på
    raden (`LEVEL 6 · UNSHAKEABLE PAUSERS`) och togs bort på begäran; det
    står i modalen och i `accessibilityLabel`.
  - **Märkena bor i
    [components/circle-level-badge.tsx](components/circle-level-badge.tsx)**,
    inte i `lib/circleLevels.ts`. Den filen är den rena, ställbara tabellen
    över namn och timmar; hur ett steg *ser ut* är en annan sak och hör till
    komponenten. Lägger man till ett steg måste båda listorna växa — de
    indexeras på samma sätt (index 0 = nivå 1).
    - **Skivan är svg och glänser** (november 2026, på begäran): de platta
      palettfärgerna lästes som appens förvalda grönt och blått, inte som
      märken. Skivan är en radiell toning från en ljus punkt uppe till vänster
      till en djup ton, med den djupa tonen som kant, en ljus linje innanför
      (fasningen), en glans över övre halvan och en liten skarp reflex.
      Ikonen är vit med en skugga i djup ton. Stjärnan och ringarna är
      fortfarande View-ar. Stjärnan bakom skivan är N kvadrater vridna
      `90 / N` grader ifrån varandra — två ger åtta uddar, fyra ger sexton.
      Geometrin hänger ihop: en kvadrat med sidan `0.66 × size` har hörnen
      `0.47 × size` från mitten medan skivan når `0.34`, och det glappet
      *är* uddarna. Ändrar man skivan måste kvadraterna följa med.
    - **Upptrappningen är hela poängen.** Tonen vandrar uppför spektrumet som
      ädelstenar: lime → smaragd → akvamarin → safir → indigo → ametist →
      magenta → rubin → guld → regnbåge. Samtidigt växer stjärnan (0 → 16
      uddar), ringen blir dubbel från steg 6 och glöden tänds vid 8. Stjärnan
      börjar på steg 5 med två kvadrater: en ensam kvadrat läste som en ruta
      bakom märket. Båda trapporna är monotona — ett steg får aldrig färre
      uddar eller tunnare ring än steget under.
    - **Tonerna är inte palettnycklar** (`JEWELS`, ljus/bas/djup per steg)
      och byter inte med ljust/mörkt läge — ett märke är ett föremål med egen
      kulör, som post-it-lappen. Det löser också den gamla buggen där steg 6
      lånade `community` och blev brunt när stödets kulör byttes: inget steg
      lånar längre en rollnyckel. Att steg 1–2 är gröna är ett medvetet
      undantag från grönregeln ovan — se den.
    - **Regnbågen på steg 10** är åtta hårdkodade kulörer: en diagonal toning
      över skivan, och två runda `View`-ar med fyra olika `border*Color` var,
      den yttre vriden 45° — React Native byter kantfärg längs diagonalerna,
      så de två ringarna blir åtta bågar.
    - Låsta märken ritas i `textDisabled` men med **samma form**: man ska
      kunna se vad man är på väg mot, inte bara att något saknas.
  - **Alla tio steg är synliga, men bara nästa räknar ner.** En stege vars
    översta pinnar är dolda är ingen stege, så namn och timkrav står framme
    hela vägen upp. Nedräkningen (`23h to go`) hör däremot bara till steget
    närmast ovanför — längre upp står tröskeln ensam. Ett `1448h to go` på
    nivå tio går inte att sikta mot, och nio sådana rader i följd läser som
    en skuld i stället för som en stege.
- **Ingen cron.** `evaluate_circle_goals()` anropas från varje väg som kan
  ändra utfallet (ny paus, nytt mål, någon lämnar, någon öppnar fliken) och
  är idempotent via UNIQUE på `circle_goal_achievements` och
  `circle_level_ups`. Det är där veckoskiftet sker: första läsningen efter
  måndag 00:00 UTC promotar parkerade sänkningar.
- **Layoutspråket i fliken:** grupperat innehåll ligger i en `panel` — en yta
  med `overflow: hidden`, så att rader kan gå ända ut i kanten och avdelas med
  hårfina linjer i stället för mellanrum. Utfällningen av veckans medlemmar
  ligger **inuti** samma panel som sammanfattningen, inte som lösa kort under
  den: det var syskonkorten som fick sidan att flyta ihop. Sektioner skiljs åt
  med mycket luft (36) och håller ihop internt med lite (12) — kontrasten
  mellan de två är det som gör att ögat ser grupper.
  - **Inga kantlinjer, och ingen ruta runt heron.** Ytan skiljer sig redan
    från bakgrunden; en ram ovanpå blir en andra gräns för samma kant, och
    summan av alla sådana linjer gjorde sidan rörig. Ringen *är* formen —
    en rektangel runt en cirkel får två former att slåss om samma yta. Heron
    står fritt och får luft i stället. Av samma skäl är status och nivå
    versal accenttext, inte kapslar: en pill runt tre tecken är ännu en liten
    rektangel.
  - **Veckan (kretsens wrapped) är en rad i kretsens meny**, *This week*,
    med samma `insights`-ikon som förut. Den var en ikonknapp i rubrikraden
    och flyttade in i menyn bakom namnet på begäran (se medlemslistan
    nedan).
    - **Tvillingen i [app/stats.tsx](app/stats.tsx) är kvar som knapp**:
      44 × 44, `insights`-ikonen, ingen text, `accessibilityLabel` bär
      meningen. I statistiken var *See the week that passed* ett brett kort
      som bara sa vad knappen redan var och sköt ner `RECENT PAUSES` en hel
      radhöjd.
    - **I statistiken sitter den i högra hörnet av `RECENT PAUSES`-raden**,
      inte uppe på bakåtraden: veckan hör ihop med pauserna den
      sammanfattar, och listan under rubriken är just de pauserna. Raden
      äger rubrikens marginaler — lämnade man dem på etiketten hade en
      `marginBottom` i en `center`-justerad rad förskjutit texten uppåt mot
      knappen i stället för att skilja rubriken från listan.
- **Heron är borttagen.** Överst i fliken stod förr den egna veckan — först en
  ring, sedan två streck — i en egen pager *Your week / Your day*. Den visade
  samma person två gånger på samma skärm, för man är också ett streck i
  potten. Nu är man själv det första strecket, valt som förval, och raden
  under strecken säger ens siffror (`4h 12min this week · 34% of the pot`,
  även för den som nått sitt mål — att målet är nått syns på strecket och i
  *See everyone*). Målet ändras på Hem (`− +`) eller via den egna raden
  under *See everyone*, som öppnar ratten; saknas det står `Set your goal ›`
  på raden under strecken. Medlemskortens
  `pencil-alt` är borta av ett annat skäl — se *Att göra* nedan.
  - **Målratten går i hela timmar, med en halvtimme som första steg**
    (`GOAL_OPTIONS`: 10, 20, 30, 45 min, sedan 1–12 h — sexton steg; golvet
    sänktes från 30 min på begäran i november 2026, och `set_daily_goal` tar
    emot ner till 5 min). Halvtimmessteg hela vägen gav detenter där hälften
    bara var `2h 30min`-varianter av sina grannar: stökigt att läsa utan att
    bli mer användbart. Under en timme är stegen verkligt olika löften. Ett äldre mål på en halvtimmesnivå snäppar till närmaste
    hela timme nästa gång ratten öppnas och sparas — `nearestGoalIndex()`
    avrundar nedåt vid exakt lika avstånd.
  - **Men *Set your goal* står alltid synlig när inget mål finns.**
    `evaluate_circle_goals()` kräver `goals_set_count = member_count`, så en
    enda medlem utan mål blockerar veckans bedrift för *hela* kretsen. Den
    uppmaningen får inte gömmas bakom ett val — därför gäller länken under
    strecken alltid en själv, även när någon annans streck är valt.
  ([components/progress-ring.tsx](components/progress-ring.tsx) används inte
  längre av någon skärm men står kvar.) Ringen ritas utan `react-native-svg` — biblioteket finns numera, men ringen
  är en form och inte en toning, samma linje som nivåmärkena ovan:
  två halvor som klipper var sin sida, med en hel cirkel inuti
  där bara topp- och högerkanten är färgade. Den inre cirkeln är lika stor
  som ringen, så dess mittpunkt ligger på ringens mitt och rotationen sveper
  kring centrum utan `transformOrigin`.
- `circle_pause_ledger` har **inga grants** — den är råmaterialet, inte något
  klienten bläddrar i. Allt som visas kommer aggregerat ur
  `get_circle_progress()`, som också är det enda stället som läser
  medlemmarnas `pause_sessions` tvärs över RLS. `profiles.show_stats`
  ignoreras medvetet där: inne i en cirkel är din andel av ett mål ni satt
  ihop hela poängen.
- **Veckans wrapped har en sida *Longest pause*** — vem, hur länge, och
  **när** (`Saturday, 06:00 – 20:00`, eller `Fri 23:10 – Sat 08:05` över
  midnatt), i tittarens lokala tid. Det är det enda stället där en medlem ser
  en annans enskilda paus och inte bara summor, och det är valt. Den är svaret
  på frågan om en natt med en vanlig paus igång som fyller potten: en paus får
  vara hur lång som helst och räknas hela vägen — en skärmfri dag ska belönas,
  och att bära kretsen en vecka är en bra känsla — men när den låg syns för
  kretsen. Inget tak, inget nattfönster; båda övervägdes och valdes bort. Bara
  tid och längd, aldrig intentionen. Kommer ur `longest_pause` i
  `get_circle_wrapped()`.
- **Kretsens meny öppnas genom att trycka på cirkelns namn.** Rubriken *är*
  knappen, med ett `⌄` bredvid: en rubrik som går att trycka på måste visa
  att den gör det. Namnet har `numberOfLines={1}` och krymper före `⌄`.
  - **Menyn är ett ark nerifrån** (som att göra-arket och taggkortet) med
    kretsens namn, inställningsraden, medlemmarna som ansikten, *Reward*
    (bara när belöningen är på), *This week* och *Leave circle*. Den var
    medlemslistan och växte till menyn när belöningen och veckan flyttade ut
    ur rubrikraden på begäran — användare ville ha en renare sida. Rubrikraden
    bär numera bara chatten (se *Kretsens chatt*).
  - **Medlemslistan ligger ett steg in, i samma kort** (`menuPage`), med en
    bakåtknapp. Sidan byts i kortet i stället för att en modal öppnas ovanpå,
    för två modaler ovanpå varandra fungerar inte på iOS. Rader som öppnar
    ett annat ark (inställningarna, belöningen) stänger menyn först.
  - **Pricken på `⌄`** betyder att något bakom menyn väntar på en själv —
    idag bara en ej lagd röst på belöningen — och raden inne i menyn bär
    samma prick. Det är den enda prick som får gömmas bakom menyn: allt med
    en prick som används ofta (chatten) står kvar framme.
  Medlemslistan är enda
  stället där cirkeln skriver till `friendships` — samma direkta insert som
  `app/add-friend.tsx:116`, ingen RPC. Relationerna hämtas när modalen öppnas
  och inte i `load()`, som kör var fjärde sekund. En väntande förfrågan visas
  som "Pending" utan riktning med flit: den kan gå åt båda hållen, och
  "Requested" hade ljugit när det var de som frågat dig. Att svara på den hör
  hemma i vänner-fliken.
  - **Utgången, *Leave circle*, bor sist i menyn** — med en linje ovanför
    och i `danger`. Den satt förr som en ikon bredvid inbjudan i
    rubrikraden. Att lämna är sällsynt och svårt att ångra och hör hemma
    där medlemskapet syns.
  - **Inbjudan bor i medlemslistan**, som en liten rund ikon (`user-plus`,
    rummets `hue`) till höger på listans rubrikrad. Den satt ytterst
    i kretsflikens rubrikrad och flyttade när belöningen tog plats där: att
    bjuda in hör till vilka som är med. En tid var den en hel rad,
    *Invite friends*, ovanför utgången; den krymptes till en ikon på
    begäran. Full krets ger en grå ikon som inte går att trycka på, och
    *The circle is full* står i `accessibilityLabel`.
  - **Ägaren kan ta bort en medlem, och ordet är *Remove*.** Knappen är en
    ikon (`user-times`, `Palette.danger`) sist på medlemmens rad, syns bara
    för `role = 'owner'` och aldrig på den egna raden — den som vill ut
    själv använder *Leave circle*. `remove_circle_member(p_user_id)` är
    `leave_circle` sett från andra hållet och gör medvetet inget mer: samma
    `evaluate_circle_goals()` efteråt, och timmarna stannar i
    `circle_pause_ledger` av samma skäl som vid ett frivilligt utträde.
    Ingen ägarbyte-gren behövs, för ägaren är den som ropar.
    - **Flödesraden är `member_left`, alltså "Maja left the circle."** Det
      är inte hela sanningen för den borttagna, och det är priset: kretsen
      ska inte kunna läsa ut vem som tog bort vem. En egen typ
      (`member_removed`) hade sagt det rakare men också hängt ut båda — det
      valet är gjort, inte förbisett.
- **Kretsmärket på en väns profilkort** (Friends-fliken) kommer från
  `get_friend_circle_badge(p_user_id)`, inte från en vanlig select. RLS på
  `circles`/`circle_members` släpper med flit bara igenom den krets man själv
  är med i, så en vän i en *annan* krets vore annars osynlig — RPC:n kör
  `security definer` av samma skäl som `get_partner_session_status`.
  - Den lämnar ut **två saker: kretsens namn och dess nivå.** Inte medlemmar,
    inte timmar, inte mål. Nivån är kretsens gemensamma — det finns ingen
    personlig nivå i systemet, och kortet får inte antyda att det gör det.
    Därför står kretsnamnet överst och nivån under som dess egenskap.
  - Kräver en vänskapsrad åt något håll, **oavsett status**, eller en delad
    krets: kortet öppnas för accepterade vänner, för inkommande förfrågningar
    och från kretsens medlemslista, och den som frågar om att få lägga till
    dig ska kunna visa vilken krets hen hör till.
  - `null` betyder både "ingen krets" och "inte vänner", och kortet skiljer
    inte på dem — ett "hen är med i en krets men du får inte se vilken" vore
    att läcka just det som inte lämnas ut. Raden uteblir helt.
  - **`profiles.show_stats` läses inte längre någonstans** (november 2026, på begäran): växeln *Show my stats* i profilen är borttagen, och vänner ser alltid pausstatistiken. Kolumnen står kvar oläst. Policyn på `pause_sessions` har aldrig läst den, så ingen SQL behövdes. *What do you do during your pause?* flyttade från Settings till profilen ([components/intention-settings.tsx](components/intention-settings.tsx)) och sparas vid varje tryck; Settings har ingen Spara-knapp längre.
  - **Intentionerna (valda och egna) bor i `user_intentions`** ([supabase/intentions.sql](supabase/intentions.sql), körs för hand), en egen tabell med RLS för ägaren — inte på `profiles`, där RLS är av och egna intentioner hade blivit läsbara för alla. Filerna `selectedCategories.json`/`customCategories.json` är en cache: varje skrivning går till filen och sedan upp, inloggningen hämtar ner (`syncIntentions` i app/pauseLogger.ts), och en installation utan rad skickar upp det som ligger lokalt. **Allt kontobundet på telefonen rivs vid utloggning** ([lib/localAccountData.ts](lib/localAccountData.ts)): profilen och fotot, intentionerna, pausloggen och några flaggor. Förr följde de med till nästa konto på samma telefon. Ny lokal data som hör till ett konto ska in i den listan.
- **`profiles.show_stats` gäller inte här.** Den flaggan styr pausaktivitet
    (senaste pausen, wrapped-knappen), står `false` som förval, och en
    kretstillhörighet är hemvist snarare än statistik — att gömma den bakom
    en flagga som nästan ingen slagit på hade gjort funktionen osynlig.
    Skulle den behöva kunna döljas krävs en egen flagga.
  - Hämtas när kortet öppnas, inte i listans `load()`: listan ritar upp till
    åtta rader, och åtta RPC-anrop för något som syns först vid ett tryck är
    åtta för mycket. Samma skäl som medlemslistan i Kretsen har.
- **Aktivitetsflödet** (`circle_activity`) sparar bara `type` + `metadata`,
  aldrig färdig engelsk text — texten byggs client-side av
  `formatActivity()` i [lib/circles.ts](lib/circles.ts), samma princip som
  `my-wrapped.tsx`/`friend-wrapped.tsx` redan använder för sin statistik.
  `recordPauseInCircle()` i samma fil anropas efter varje avslutad paus i
  appen (`app/pausing.tsx`) och no-opar tyst om användaren inte är med i
  någon cirkel. Den skickar bara sessionens id — RPC:n läser längd och
  sluttid ur `pause_sessions` själv, så ingen kan skriva in timmar som inte
  finns i den egna loggen, och dedupen på `session_id` gör den ofarlig att
  anropa om. Lådans pauser går inte genom appen: `record_box_session()` på
  servern anropar `record_circle_pause` själv.
  - **Tio rader, sedan en utfällning.** `load()` hämtar 50 rader men flödet
    visar `ACTIVITY_PREVIEW` (10) tills man trycker *Show more*. Foten är
    samma `panelFoot` som veckopanelens *See everyone* — två utfällningar på
    samma flik ska inte se ut som två olika sorters knapp — och renderas bara
    när det faktiskt finns fler rader än så. Taket på 50 är fortfarande
    hämtningens, inte utfällningens: *Show more* visar det som redan är
    laddat och frågar inte servern om mer.

### Flera kretsar

**Man kan vara med i upp till tre kretsar** (`circle_max_per_user()` i
[supabase/circles.sql](supabase/circles.sql), speglat av
`CIRCLE_MAX_PER_USER` i [lib/circles.ts](lib/circles.ts) — de två måste
stämma). `circle_members.user_id` är inte längre `UNIQUE`; paret
`(circle_id, user_id)` är det, och taket sitter i `create_circle` och
`accept_circle_invite`.

- **En paus räknas i varje krets man är med i.** `record_circle_pause`
  loopar över ens kretsar och skriver en ledgerrad och en flödesrad i var och
  en; dubblettskyddet är `(circle_id, session_id)`. Att välja krets per paus
  hade varit ett beslut efter varje paus, och det här går att säga på en rad —
  vilket `+`-vyn gör: *Every pause you take counts in all of them, and your
  daily goal is the same in each.*
- **Dagsmålet är ett.** Det bor på `profiles`; `set_daily_goal` loggar
  ändringen i varje krets flöde och utvärderar varje vecka. Samma sak gäller
  en avbockad att göra-punkt (`complete_wishlist_item`).
- **RPC:erna tar `p_circle_id`**, med `null` som förval. `null` betyder den
  krets man gick med i först (`resolve_my_circle`), så att en äldre app som
  inte skickar något id fungerar för den som bara har en. Ny kod skickar
  **alltid** id:t: `get_circle_progress`, `get_circle_wrapped`,
  `toggle_wrapped_heart`, `leave_circle`, `remove_circle_member`,
  `send_circle_message`, `mark_circle_chat_read`, `get_circle_reward`,
  `get_circle_reward_history`, `propose_circle_reward`. En röst eller ett
  tillbakadraget förslag bär sin krets genom förslagets id.
- **Kretsraden överst i fliken är kapslar** (`CircleSwitcher` i
  [app/(tabs)/circle.tsx](app/(tabs)/circle.tsx)): en per krets och ett
  `+` så länge det finns plats, i sidled rullbar. Den står där också med en
  enda krets, så att det syns att det går att ha fler. Den valda är en
  **grön ton med grön text** (`hueTint`, `hue`), utan kant och inte
  ifylld, och de andra är **bara grå text** utan yta (`textTertiary`) —
  bara `+` har en svag yta (`ink06`). En rad grå kapslar med kanter var för
  rörig (november 2026, på begäran): nu har bara den valda en form, raden
  har luft under sig, och vapenraden under är dämpad (märket 44, namnet 22,
  `⌄` grå och mindre, så att inte fyra saker på raden bär rummets grönt). Ifylld i
  `hue` stod den i exakt samma grönt som logotypen och läste som en del av
  den; ifylld i accenten kändes blått fel i det gröna rummet (båda föll på
  begäran). En prick på en annan krets betyder olästa i dess chatt, och på
  `+` en inbjudan man har plats för.
  - **Logotypen står ensam**: `| CIRCLES` och `| SUPPORT` bredvid den
    (`section` på `PausePodLogo`) togs bort på begäran. Propen finns kvar
    oanvänd.
  - **Under kapslarna står den valda kretsens namn som rubrik**
    (`CircleTitle`), och ett tryck på den öppnar medlemslistan direkt.
    Namnet står alltså två gånger — i kapseln och i rubriken — och det är
    priset. Nivåmärket står till vänster om namnet och chatten till höger,
    med `LEVEL` under namnet.
  - **Kapslarna togs tillbaka på begäran.** Däremellan var rubriken ett
    namn med `⌄` som öppnade en väljare (`CirclePicker`: kretsarna,
    *Members of …*, *Join or start another circle*); den är borttagen. En
    version med namnen som rubrik och de andra kretsarna bredvid i mindre
    grå text valdes också bort.
  - `+` visar samma *skapa eller tacka ja* som tomvyn (`JoinOrCreate`), med
    rubriken *Another circle*.
  - Med tre kretsar finns inget `+`, och en rad under kapslarna säger att en
    inbjudan väntar och att man måste lämna en krets.
- **Vilken krets fliken visar** sparas per enhet (`getSelectedCircleId`),
  och faller tillbaka på den första om man lämnat den. En nyss skapad krets
  väljs genom `requestCircleSelection` (fliken avmonteras inte och har sitt
  val i minnet), en nyss accepterad direkt i `handleAcceptInvite`.
  `load()` kastar sitt svar om valet ändrats medan det var på väg.
- **Hem läser inte längre kretsen** — se Dagsmålet. Kretsen avgör bara om
  *Set a daily goal* syns.
- **Vänkortet** visar alla en väns kretsar (`get_friend_circle_badge` har
  numera en lista `circles`); med en krets ser kortet ut som förut.
- **Chattnotisen döljs bara för den chatt som står framme**:
  `setChatScreenOpen(circleId)` jämförs med notisens `circle_id`.
- **Körordning:** circles.sql, sedan circle_chat.sql, circle_rewards.sql,
  circle_goal_notify.sql och wishlist.sql. Kör SQL:en **före** appen: den
  nya klienten skickar `p_circle_id`, som en gammal databas inte känner.

### Kretsens intentioner

**Vad kretsen gjorde med sina pauser står mellan ringen och flödet**, där
att göra-lapparna satt ([components/circle-intentions.tsx](components/circle-intentions.tsx),
[lib/circleIntentions.ts](lib/circleIntentions.ts),
[supabase/circle_intentions.sql](supabase/circle_intentions.sql), november
2026, på begäran): upp till fem rader med emoji, namn, ett platt rundat
streck i rummets kulör på `hueTrack` och **tiden** — *📖 Reading 6h*. Tid och inte antal: kretsen är
byggd kring en pott av tid, och tio personers pauser hade gjort antalet
streck oläsligt.

- **Sektionen heter *Habits*** (på begäran; *Intentions* var det första
  namnet). Ordet *intention* står kvar där man väljer en före pausen.
- **Den följer ringen**: samma period (vecka eller dag, nu eller bakåt) och
  samma val — en vald medlem visar bara hens (*Habits · Anna*). Talen är
  ledgerns räknade sekunder, så fördelningen säger aldrig mer än potten.
  **Otaggade pauser står sist som *Untagged*, i ljusgrått och utan emoji**,
  liksom en raderad
  paus vars ledgerrad står kvar — så att raderna tillsammans är potten. Hämtas när perioden byts och när flödet
  fått en ny pausrad eller tagg, inte i fyrsekunderspollen.
- **Taggarna är inte hemliga i en krets**, och det finns ingen inställning.
  **Egna intentioner lämnas aldrig ut med namn**: de blir *Other*
  (`circle_intention_key` i SQL, inte i klienten). Det är också vägen för
  den som vill hålla det för sig själv — samma regel som Global Pause.
- **Flödet visar taggen läst ur pausen nu** (`get_circle_activity_tags`), så
  att en tagg satt efteråt på Hem eller i statistiken syns inom fyra
  sekunder. Flödets pausrader bär därför `session_id` i metadatan
  (`record_circle_pause`), och äldre rader fick den en gång ur ledgern.
  *Other* blir *took a 40 min pause to do their own thing*.
- **Körordning:** circles.sql, sedan circle_intentions.sql. Utan den senare
  står sektionen tom och flödet visar bara intentionen som valdes före
  pausen — inget felar.

### Kretsens inställningar

Ägaren gör två val när kretsen skapas (sista steget i
[app/circle-create.tsx](app/circle-create.tsx)) och kan ändra dem från
raden överst i medlemslistan. Kolumnerna och reglerna står i
[supabase/circles.sql](supabase/circles.sql) under *Kretsens inställningar*,
formuläret i [components/circle-settings-form.tsx](components/circle-settings-form.tsx)
(delat av båda ställena), rutan i [components/circle-settings-sheet.tsx](components/circle-settings-sheet.tsx).
Sparningen går genom `set_circle_settings`, som bara ägaren får anropa.

- **Det är ägarens, och det är inte en motsägelse.** Ägaren har ingen
  särskild makt över kretsens *innehåll* (belöningsförslag, chatten), men
  hur kretsen räknar är en inställning, och någon måste kunna välja den
  innan det finns fler än en medlem.
- **Belöningen är valfri, och av som förval** (`rewards_enabled`). En fika
  varje vunnen vecka blir för mycket för många grupper. Av döljer kransen i
  rubriken; historiken står kvar. Se *Kretsens belöning*.
- **Räknefönstret** avgör vilka timmar och dagar en paus räknas i potten:
  hela timmar (`count_from`/`count_to`, båda null = dygnet runt) i varje
  medlems **egen** tid, och `count_workdays` för måndag–fredag.
  - **Det tillämpas när pausen skrivs**, i `record_circle_pause` via
    `circle_counted_seconds`: en paus 16:30–17:30 med fönster till 17 ger
    halva sin längd, och en paus helt utanför ger ingen ledgerrad och ingen
    flödesrad i den kretsen. Raden ändras aldrig efteråt, så stegen och
    historiken skrivs inte om när fönstret ändras. Därför skickar klienten
    `p_tz_offset_minutes` med varje paus.
  - **Veckans ribba är dagsmålet × antal räknade dagar**
    (`circle_count_days()`: 5 eller 7) — i `evaluate_circle_goals`,
    `get_circle_progress` och `get_circle_wrapped`. Utan det kunde en
    arbetsplats aldrig vinna en vecka. Klienten räknar inte ribban själv
    någonstans; den läser `target_seconds`.
  - **En ändring gäller från nästa måndag** (`pending_count_*`, flyttas fram
    av `promote_circle_settings()` vid veckoskiftet), utom under kretsens
    första vecka. Rutan säger det efter sparningen, och medlemslistan visar
    *From next week: …* tills dess.
  - **Hem påverkas inte.** Ringen där räknar alltid ens egna pauser dygnet
    runt. Formuläret säger bara *Only pauses in this time window go into the
    shared pot.* En andra mening om att alla pauser ändå räknas för en själv
    prövades och förvirrade mer än den lugnade.
  - **Circle-vyn visar bara datumen som räknas.** Datumraden under
    kapseln är bara datum, och med `count_workdays` slutar veckan på
    fredagen (*OCT 5 – OCT 9*). Den visade förr hela inställningen
    (*· 8–17, MON–FRI*), och det var för mycket; inställningen i ord står
    i medlemslistans rad. En statusrad ovanför kapseln (*COUNTING NOW ·
    UNTIL 17:00* / *NOT COUNTING · STARTS MON 8:00*) prövades och togs
    bort som onödig.
- **Körordning:** circles.sql före circle_rewards.sql — belöningens SQL
  läser `circles.rewards_enabled`.

### Kretsens chatt

Ett rum för de 2–10 personerna i en krets. Schemat bor i
[supabase/circle_chat.sql](supabase/circle_chat.sql) (körs för hand i
SQL-editorn efter `circles.sql`, samma konvention som resten), vägen dit i
[lib/circleChat.ts](lib/circleChat.ts), och skärmen i
[app/circle-chat.tsx](app/circle-chat.tsx).

- **Chatten knackar en gång per oläst svit**, inte en gång per meddelande —
  se *De sociala notiserna*. Den var länge avfärdad för att en chattnotis har
  ett tak som sätts av hur mycket de andra skriver; taket sitter nu i hur
  ofta man själv läser, och det var det som gjorde den möjlig. Notisen säger
  vem som skrev och aldrig vad. Pricken på chattikonen står kvar: notisen
  säger *att* något sagts, pricken *var*. (Tomvyns rad om att chatten är tyst
  är borttagen — den är inte sann längre.)
- **Egen skärm, inte en panel i fliken.** Ett samtal behöver hela höjden och
  en skrivrad som följer tangentbordet. Inne i kretsflikens rullning hade
  den slagits med potten och flödet om samma lodräta utrymme, och skrivraden
  hamnat under tangentbordet längst ner i en lång sida.
- **Ingången är den enda knappen kvar i rubrikraden (`crestRow`)**, ytterst
  till höger om nivåmärket och kretsens namn. Raden bar en gång fyra ikoner och
  sedan tre (belöningen, veckan, chatten); belöningen och veckan flyttade in
  i kretsens meny bakom namnet på begäran, för att sidan skulle bli renare.
  Chatten stannade framme för att den används oftast och för att dess prick
  måste synas — en prick bakom en meny blir en prick på menyn, och då säger
  den inte längre *vad*. Knapparna har vandrat: en stapel bredvid
  nivåmärket, en kolumn bredvid pottens streck, en rad till höger om
  nivån, och nu på namnets rad. Samma rad som namnet prövades en gång och
  flyttades tillbaka: namnet fick för lite plats. Nu delar den raden med
  märket också, och namnet står därför i 24 i stället för 30
  (`titleCompact`) och krymper med ellips före märket och chatten.
  - Samma kvadrat, radie och ram som veckoknappen i stats.tsx.
  - Ikonen är en **fylld** bubbla (`comment` med `solid`): den ska hittas
    utan att man letar, och en kontur försvinner bland kretsflikens
    hårfina linjer.
  - Pricken är allt som säger att något är osagt — ingen siffra, för
    antalet olästa är inte en uppgift man ska förhålla sig till. Den ligger
    **innanför** knappens kant: Android klipper absolut placerade barn mot
    en förälder med `borderRadius`, så ett negativt `top`/`right` hade gett
    en prick som syns på iOS och saknas på Android.
- **Klockslaget står utanför bubblan, till vänster om den, i grått.** Inne i
  bubblan delade det utrymme med texten och tvingade fram en luftrad under
  varje kort meddelande. Som egen kolumn i en `flex-end`-rad står siffran i
  linje med bubblans nederkant utan att trycka ihop orden, och den behöver
  inte längre två färger — `onAccent` gällde bara så länge den låg ovanpå
  den fyllda blå. Bubblans `maxWidth` är därför 70 % och inte 78: siffran
  och avataren tar sin bredd ur samma rad.
- **Chatten ligger inte i aktivitetsflödet, och ska inte läggas där.**
  `circle_activity` är till för det som *hänt* (pauser, mål, nivåer). Ett
  samtal som dubbleras rad för rad där begraver milstolparna flödet finns
  för att visa. `send_circle_message` loggar därför med flit ingenting.
- **Läsning direkt mot tabellen, skrivning genom RPC** — samma uppdelning
  som resten av kretsarnas tabeller. `circle_messages` har bara
  `grant select`, så ingen kan skriva i någon annans namn eller i en krets
  hen inte är med i, och trimningen plus 500-teckenstaket sitter i
  `send_circle_message` och inte bara i `TextInput`s `maxLength`.
- **Bara sitt eget går att radera, också för ägaren.** Att kunna ta bort
  någon annans ord ur ett rum med fyra personer är en helt annan sak än att
  ta bort en medlem, och den makten hör inte till rollen.
- **Hela historiken är synlig för varje medlem, också den som just gått
  med.** En chatt som börjar tom för nykomlingen läser som en bugg ("vart
  tog samtalet vägen?"), och kretsen är en liten grupp vänner snarare än ett
  forum. Priset — att det som sagts innan man kom är läsbart efteråt — är
  valt. Olästräknaren utgår däremot från `joined_at` för den som aldrig
  läst, så ingen möts av en prick för tvåhundra gamla rader.
- **`chat_read_at` bor på `circle_members`**, inte i en egen tabell: det
  finns exakt ett tal per person och krets, samma par som medlemsraden. Att
  läsa i en krets chatt släcker inte pricken i en annan. Läsmärket flyttas fram när skärmen öppnas, när ett nytt
  meddelande landar medan den är öppen, och av `send_circle_message` — den
  som skriver har läst allt ovanför.
- **`circle_messages` ligger i publikationen `supabase_realtime`**, till
  skillnad från `profiles`. Skillnaden är RLS: den är **på** här, så en
  prenumerant får bara rader ur sin egen krets — det var just avsaknaden av
  RLS som höll `profiles` utanför. Klienten pollar ändå var fjärde sekund
  (samma par som kretsfliken), så en databas där `alter publication` inte
  gick igenom blir långsam och inte trasig.
- **Sidan om är 40 rader, och början nås en gång.** `reachedStart` sätts när
  en bakåtbläddring kom tillbaka med mindre än en hel sida. Det är ett eget
  tillstånd och inte ett `hasMore` som pollen räknar om: pollen hämtar
  alltid den *senaste* sidan, och skulle den få räkna om talet vore svaret
  alltid "en hel sida, alltså finns det mer" — och *Load earlier* kom
  tillbaka varje gång man nått början. Bakåtbläddringen ankras på
  `created_at` och inte på ett offset, för ett nytt meddelande mellan två
  hämtningar hade förskjutit offseten och hoppat över en rad.
- **Pollens sammanfogning är inte ett rent tillägg.** Allt lokalt inom den
  hämtade sidans tidsfönster kastas och ersätts av svaret — det är så en
  radering syns. En radering längre bak än den senaste sidan syns först
  nästa gång chatten öppnas, och det är accepterat.
- `user_id` är `on delete set null`, precis som `circle_activity.actor_id`:
  ett raderat konto ska inte radera halva samtalet för de som är kvar.
  Raden renderas som "Someone".

### Kretsens belöning

Det kretsen gör ihop när veckans bedrift är låst — *AW på torsdag*, *vi
slutar en timme tidigare på fredag*, *fika*. Texten är gruppens egen, och
appen kan inte kontrollera att den blir av och försöker inte. Schemat bor i
[supabase/circle_rewards.sql](supabase/circle_rewards.sql) (körs för hand
efter `circles.sql`), klienten i [lib/circleRewards.ts](lib/circleRewards.ts),
modalen i [components/circle-reward-sheet.tsx](components/circle-reward-sheet.tsx).

- **En belöning i taget, och den står bakom en rad i kretsens meny, inte på
  sidan.** Raden bär en stjärna i en lagerkrans
  ([components/reward-wreath-icon.tsx](components/reward-wreath-icon.tsx),
  svg, eftersom en krans är blad längs en båge och inte går att bygga av
  kanter), fylld när kretsen har en belöning, och belöningens text till
  höger. Kransen stod förr först i rubrikraden och flyttade in i menyn på
  begäran. Plottret uppstår när flera saker står framme samtidigt, så
  ingenting om belöningen står framme.
- **Den är valfri per krets, och av som förval** (`circles.rewards_enabled`,
  ägarens val — se *Kretsens inställningar*). Av: ingen krans i rubriken,
  `propose_circle_reward` tar inte emot förslag, triggern låser ingenting,
  och `get_circle_reward` svarar med `enabled: false`. Historiken står kvar.
- **Belöningen är förslaget med flest ja — ingen gräns att nå.** Vid lika
  vinner det som föreslogs först. En första version krävde mer än hälften av
  kretsen och antog då förslaget; det gjorde att ett förslag med flest röster
  ändå inte gällde, och det gick inte att förklara utan ett `2 of 3` på
  raden. Nu räknas ledaren fram vid varje läsning (`circle_reward_leader`,
  den enda platsen regeln finns) och kan alltså byta medan veckan pågår.
- **En röst per person, och inte på sitt eget** (unikt index på
  `(circle_id, user_id)` i `circle_reward_votes`). Ett nytt ja flyttar
  rösten; ett tryck där den redan ligger tar tillbaka den. Fick man rösta på
  sitt eget gjorde alla det, allt blev lika, och bara vem som var först
  avgjorde.
- **Alla får föreslå, och ägaren har ingen särskild makt** — samma linje som
  att ägaren inte kan radera andras chattmeddelanden. Var och en har högst
  **ett** förslag (unikt index; ett nytt ersätter ens gamla, och dess röster
  följer inte med).
- **Allt börjar om varje måndag.** Förslag och röster bär `week_start`
  (samma måndag 00:00 UTC som potten), och allt som läses och skrivs gäller
  den pågående veckan. Utan det kunde röster från för en månad sedan avgöra
  den här veckans belöning, och datumen i modalens hörn hade inte stämt.
  Priset är att en krets som vill ha samma belöning varje vecka får föreslå
  den igen — det är också veckans lilla ritual. Gamla veckors rader står
  kvar men läses inte.
- **Skyddet mot trams är tre tak, ingen moderering.** Ett förslag blir
  belöningen först när **någon annan** sagt ja till det, så ingen kan göra
  sin egen text till kretsens. Ett förslag per person och vecka, så ingen
  kan spamma. Och veckan nollställs, så det ingen ville ha är borta på
  måndag. (En sjudagarsgräns för förslag utan röster, `expires_at`, fanns
  före veckan och läses inte längre.)
- **Det finns inget nej.** Ingen ska behöva rösta emot en kompis idé — man
  lägger sin röst på något annat.
- **Det är inte omröstningen som revs.** `circle_goal_proposals` var en
  röstning om ett *tal* någon annan skulle leva upp till, och fritexten
  `group_goal` var något ingenting läste och vem som helst kunde skriva
  över. En belöning är inget krav på någon, den hänger på
  `circle_goal_achievements`, och den byts bara genom röster.
- **Veckans belöning fryses när veckan låses**, av triggern
  `circle_goal_lock_reward` på `circle_goal_achievements` (en trigger så att
  circles.sql inte behöver röras, på samma insert som redan är veckans
  engångshändelse). Ledaren i det ögonblicket skrivs till
  `circle_reward_unlocks` och kan inte röstas bort i efterhand. Triggern har
  ett `exception when others`: en belöning som inte gick att låsa får aldrig
  fälla veckans bedrift.
- **Städningen sker i SQL, utan cron** (`settle_circle_rewards`, samma
  linje som `evaluate_circle_goals`), före varje läsning och förslag: den som
  lämnat tar med sig sitt förslag och sin röst.
- **Pricken** (på menyns rad och på `⌄` bredvid kretsens namn) betyder att man inte lagt sin röst än och att det
  finns andras förslag att lägga den på. När rösten väl ligger någonstans
  väntar ingenting, hur många förslag som än kommer till. Ingen siffra, och
  den räknas **inte** in i flikbrickan.
- **Ingen notis.** Antalet förslag och röster beror på hur aktiva andra är
  — se notisavsnittet högst upp.
- **Flödet får en rad bara när veckan låses** (`reward_unlocked`, *Reward
  unlocked: fika*, utan aktör). Inte när ledaren byter — den kan byta fram
  och tillbaka, och varje byte vore brus. `reward_adopted` är kvar i
  formateringen för rader från första versionen.
- **Modalen är tre saker och inget mer:** belöningen stort med en rad under
  (*When everyone hits their goal* / *Unlocked this week*), förslagen som
  rader där hela raden är knappen (en ring som fylls där ens röst ligger; på ens eget
  ett rött kryss, `danger`, som tar bort det efter en fråga), och en skrivrad med en pil som
  chattens. Ingen titel, inga sektionsrubriker, ingen stängknapp (tryck
  utanför). En första version hade en tonad ruta, etiketter, *SUGGESTIONS*,
  dagar kvar och en stor knapp, och lästes som ett formulär. Lägg inte
  tillbaka dem.
  - **Reglerna står bakom ett frågetecken** i kortets övre högra hörn, och
    bara där (`HOW_IT_WORKS`): flest röster vinner och äldst vid lika, en
    röst och inte på sitt eget, upplåst när veckan vinns, ett förslag var och
    omstart varje måndag. Rutan *ersätter* kortets innehåll i stället för
    att läggas över det — ett kort utan förslag är lägre än texten. Ändras
    en regel i SQL ska raden ändras där.
  - **Veckans datum står mellan kransen och belöningen**, i samma form som
    kretsflikens datumrad (`formatWeekRange`, *OCT 5 – OCT 11*), så att de
    två läses som samma vecka. De stod en tid ensamma uppe till vänster och
    läste som en etikett utan ägare; direkt ovanför belöningen säger de
    vilken vecka den gäller.
  - **Historiken står bakom vänstra hörnknappen** (en klocka, tvilling till
    frågetecknet), och byter kortets innehåll på samma sätt som reglerna.
    **Bara de vunna veckorna**, senaste först, högst 52
    (`get_circle_reward_history`): en stjärna i rummets kulör, den upplåsta
    belöningen, och datumen med månad (`formatWeekSpan`, *Sep 28 – Oct 4* —
    i gemener, och samma månad skrivs en gång). Det är ett ställe
    att fira, inte ett protokoll. En första version visade varje vecka sedan
    kretsen skapades, med tomma stjärnor och nedtonade förslag för de
    missade; det valdes bort på begäran, och de missade syns ändå i potten
    och i veckans wrapped. Hämtas när den öppnas, inte i fliken var fjärde
    sekund.
  - **Rösterna är bara antalet ja**, en siffra framför ringen. `2 of 3` och
    sedan prickar per behövt ja prövades och var båda för plottriga. Listan
    kommer sorterad ur SQL (flest först, äldst först vid lika), så översta
    raden med ett ja är belöningen, och dess siffra står i rummets kulör.
  - **En vunnen vecka gör belöningen till ett pris:** ett kort i rummets
    kulör med en radiell glöd bakom en större krans, och förslagen under
    tonas till 40 %. De går fortfarande att trycka på — de gäller nästa
    belöning — men de är bakgrund. Glöden är en svg-toning; en platt cirkel
    lästes som en skiva.
- Texten är högst 80 tecken, trimmad i RPC:n och inte bara i `maxLength`.
