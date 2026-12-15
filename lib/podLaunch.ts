/**
 * Lådan är ute — en enda växel för allt i appen som handlar om att ha en.
 *
 * `true`: PausePod-delen i Settings visar *How it works ›*, *Pod and Wi-Fi*
 * och taggarna (app/onboarding.tsx), *Register a Pause tag* går att trycka på
 * (app/pod.tsx), och introduktionen har lådsteget
 * (components/intro/step-pod.tsx).
 *
 * `false`: försmaken med väntelistan i Settings, registreringen grå, och
 * inget lådsteg.
 *
 * Det var tre lösa konstanter (`POD_COMING_SOON`, `TAG_REGISTRATION_OPEN`
 * och lådstegets frånvaro) som skulle hållas i takt för hand. **Sätt `false`
 * innan en version når butikerna, om lådan inte går att köpa än** — den står
 * på `true` medan lådan provas.
 */
export const POD_LIVE = true;
