/**
 * Lådan ritad som geometri — ren data, ingen React.
 *
 * Ritningen bor här och inte i komponenten
 * ([components/pod-box-stage.tsx](../components/pod-box-stage.tsx)) av två
 * skäl. Den ena är att lådan är fem lager som rör sig var för sig (inredningen,
 * telefonen, kroppen, locket fram och locket bak), och de måste dela exakt
 * samma projektion för att hänga ihop. Den andra är att samma data går att
 * rendera till en bild utanför appen, och det är så ritningen prövas mot
 * fotona.
 *
 * **Projektionen är sned (kavaljer), inte perspektiv.** Lådans framsida ligger
 * i bildplanet och djupet går snett uppåt höger (`KX`, `KY`). Det är så
 * fotona är tagna — rakt framifrån, lite ovanifrån, med högra gaveln synlig —
 * och det gör att framsidan och displayen förblir raka rektanglar, så att
 * skärmens innehåll kan ritas som vanliga vyer ovanpå.
 *
 * **Måtten är CAD:ens** (december 2026, på begäran): lådans parametriska
 * modell, `pausepod_box.py` (build123d) i PausePod-mappen under
 * `Version8_Bottenplatta/.../cad`, i millimeter — en enhet här är en mm.
 * Lådan 220 × 130 × 70 med ett lock på 14, lodräta hörn med radien 16, en
 * fas på 3,5 längs botten och lockets överkant, väggar på 10. Displayfönstret
 * 44 × 23 mitt på framsidan med en fas på 1, skärmen 2 mm in. Pausmärket
 * nedsänkt i lockets ovansida. På högra gaveln USB-uttaget och hålet för
 * telefonens laddkabel. Telefonen ligger på täckplattan (46 över botten)
 * med nederkanten mot stoppet, taggen 16 mm från nederkanten. Ändras
 * modellen ska talen här följa med. Materialet är slätt beige, utan
 * ådring (på begäran: ekens ådring togs bort) — bara ljuset ger formen.
 *
 * Förut följde måtten fotona (236 × 118 × 74, locket 12, två skåror på
 * gaveln, displayen i en grå ram); skårorna och ramen finns inte på lådan.
 */

export const VIEW_W = 360;
export const VIEW_H = 300;

// Snedprojektionens djupriktning: en enhet djup flyttar så här långt åt höger
// och uppåt på skärmen.
const KX = 0.34;
const KY = 0.3;
const OX = 54;
const OY = 248;

/**
 * Lådan i mm, ur CAD:en: bredd (`length`), kroppens höjd (`boxHeight`), djup
 * (`width`), lockets höjd (`lidHeight`), väggens tjocklek (`wall`),
 * täckplattans ovansida (`baseHeight + supportHeight + coverHeight`), de
 * lodräta hörnens radie (`cornerFillet`) och fasen (`topAndBottomChamfer`).
 */
export const BOX = { W: 220, H: 70, D: 130, LID: 14, T: 10, COVER: 46, R: 16, CH: 3.5 };

/**
 * Telefonen ligger skärmen uppåt med taggen nedåt; `HOVER_Y` är dess undersida
 * när den hålls ovanför lådan. 162 lång (CAD:ens Galaxy S24 Ultra), centrerad,
 * nederkanten (`x1`) mot stoppet.
 */
const PHONE = { x0: 29, x1: 191, z0: 26, z1: 104, thick: 8, HOVER_Y: 140 };
/** Taggens mitt från telefonens nederkant (`tagFromBottom`). */
const TAG_FROM_BOTTOM = 16;

/** Hur långt telefonen sjunker på skärmen från att hållas ovanför till att ligga på täckplattan. */
export const PHONE_DROP = PHONE.HOVER_Y - BOX.COVER;

export type Pt = [number, number];
export const project = (x: number, y: number, z: number): Pt => [OX + x + z * KX, OY - y - z * KY];

export type Prim = {
  d: string;
  fill?: string;
  opacity?: number;
  stroke?: string;
  sw?: number;
  evenOdd?: boolean;
};

export type Stop = [offset: number, color: string, opacity?: number];
export type Grad =
  | { id: string; kind: 'linear'; x1: number; y1: number; x2: number; y2: number; stops: Stop[] }
  | { id: string; kind: 'radial'; cx: number; cy: number; rx: number; ry: number; stops: Stop[] };

export type Art = {
  grads: Grad[];
  shadow: Prim[];
  interior: Prim[];
  phone: Prim[];
  /** Telefonen med skärmen upp, samma kontur. */
  phoneFront: Prim[];
  /** Skenet runt taggen, som scenen pulserar när kameran står på den. */
  tagGlow: Prim[];
  /** Pause-dekalen på telefonens rygg, ett eget lager så att den kan klistras på. */
  tag: Prim[];
  /** Var dekalen sitter på skärmen, för dess eget lager i scenen. */
  tagCenter: Pt;
  body: Prim[];
  lid: Prim[];
  /** Displayens synliga yta, i vyns enheter. */
  screen: { x: number; y: number; w: number; h: number };
  /** Mitten av taggen när telefonen hålls ovanför lådan — dit kameran zoomar. */
  phoneFocus: Pt;
  /** Mitten av telefonen som hålls ovanför lådan, och dess längd och djup på skärmen. */
  phoneCenter: Pt;
  phoneLength: number;
  phoneDepth: number;
};

// ─── Hjälpare ──────────────────────────────────────────────

const f = (n: number) => Math.round(n * 100) / 100;
const pathOf = (pts: Pt[], close = true) =>
  pts.map((p, i) => `${i ? 'L' : 'M'}${f(p[0])} ${f(p[1])}`).join('') + (close ? 'Z' : '');


/**
 * En rundad rektangel i ett plan, projicerad. `plane(u, v)` ger punkten i
 * lådans koordinater; hörnradierna går moturs från (u0, v0).
 */
function roundedFace(
  plane: (u: number, v: number) => Pt,
  u0: number, u1: number, v0: number, v1: number,
  r: [number, number, number, number],
): Pt[] {
  const pts: Pt[] = [];
  const corners: [number, number, number, number][] = [
    // cu, cv, startvinkel, radie
    [u0 + r[0], v0 + r[0], Math.PI, r[0]],
    [u1 - r[1], v0 + r[1], 1.5 * Math.PI, r[1]],
    [u1 - r[2], v1 - r[2], 0, r[2]],
    [u0 + r[3], v1 - r[3], 0.5 * Math.PI, r[3]],
  ];
  for (const [cu, cv, a0, rad] of corners) {
    const steps = rad > 0 ? Math.max(6, Math.ceil(rad)) : 0;
    for (let i = 0; i <= steps; i++) {
      const a = a0 + (i / Math.max(steps, 1)) * 0.5 * Math.PI;
      pts.push(plane(cu + Math.cos(a) * rad, cv + Math.sin(a) * rad));
    }
  }
  return pts;
}

const front = (z: number) => (u: number, v: number) => project(u, v, z);     // u = x, v = y
const side = (x: number) => (u: number, v: number) => project(x, v, u);      // u = z, v = y
const top = (y: number) => (u: number, v: number) => project(u, y, v);       // u = x, v = z

function ellipseInPlane(plane: (u: number, v: number) => Pt, cu: number, cv: number, r: number, n = 28): Pt[] {
  const pts: Pt[] = [];
  for (let i = 0; i < n; i++) {
    const a = (i / n) * Math.PI * 2;
    pts.push(plane(cu + Math.cos(a) * r, cv + Math.sin(a) * r));
  }
  return pts;
}

// ─── Ritningen ─────────────────────────────────────────────

export function buildPodBoxArt(): Art {
  const { W, H, D, LID, T, COVER, R: CR, CH } = BOX;
  const grads: Grad[] = [];
  const lin = (id: string, a: Pt, b: Pt, stops: Stop[]) => {
    grads.push({ id, kind: 'linear', x1: a[0], y1: a[1], x2: b[0], y2: b[1], stops });
    return `url(#${id})`;
  };
  const rad = (id: string, c: Pt, rx: number, ry: number, stops: Stop[]) => {
    grads.push({ id, kind: 'radial', cx: c[0], cy: c[1], rx, ry, stops });
    return `url(#${id})`;
  };

  // ── Skuggan: en mjuk skugga under lådan och en tät linje där den står ──
  const [scx, scy] = project(W / 2, 0, D / 2);
  const shadow: Prim[] = [
    { d: ellipsePath(scx + 6, scy + 6, 190, 44), fill: rad('pbShadowSoft', [scx + 6, scy + 6], 190, 44, [[0, '#000', 0.34], [0.6, '#000', 0.12], [1, '#000', 0]]) },
    { d: ellipsePath(scx, project(W / 2, 0, 0)[1] - 6, 150, 14), fill: rad('pbShadowNear', [scx, project(W / 2, 0, 0)[1] - 6], 150, 14, [[0, '#000', 0.32], [1, '#000', 0]]) },
  ];
  // Ingen fot: bottenplattan sitter i liv med lådans botten (`bottomPlate`).

  // ── Inredningen: täckplattan, bakväggen och vänster innervägg ──
  // Telefonen ligger på täckplattan, 24 mm under kanten — elektroniken bor
  // under den. Stoppet tvärs över plattan, med en lucka för laddkabeln, tar
  // emot telefonens nederkant.
  const floor = roundedFace(top(COVER), T, W - T, T, D - T, [5, 5, 5, 5]);
  const back = roundedFace(front(D - T), T, W - T, COVER, H, [0, 0, 0, 0]);
  const leftWall = roundedFace(side(T), T, D - T, COVER, H, [0, 0, 0, 0]);
  const interior: Prim[] = [
    { d: pathOf(floor), fill: lin('pbCover', project(T, COVER, D - T), project(W - T, COVER, T), [[0, '#5e4329'], [1, '#76573a']]) },
    { d: pathOf(back), fill: lin('pbBack', project(0, H, D - T), project(0, COVER, D - T), [[0, '#d2b48a'], [1, '#8b6a44']]) },
    { d: pathOf(leftWall), fill: lin('pbLeft', project(T, H, D / 2), project(T, COVER, D / 2), [[0, '#b99668'], [1, '#6d5034']]) },
    // Hörnet där väggarna möts är mörkare.
    { d: pathOf([project(T, H, D - T), project(T, COVER, D - T)], false), stroke: '#4a321c', sw: 1.2, opacity: 0.35 },
  ];
  // Stoppet: 5 djupt, 4 högt, 90 långt tvärs över, med en lucka på 16 i mitten.
  const SX0 = PHONE.x1, SX1 = PHONE.x1 + 5, SY = COVER + 4;
  for (const [z0, z1] of [[D / 2 - 45, D / 2 - 8], [D / 2 + 8, D / 2 + 45]]) {
    interior.push(
      { d: pathOf(roundedFace(front(z0), SX0, SX1, COVER, SY, [0, 0, 1.5, 1.5])), fill: '#4c3520' },
      { d: pathOf(roundedFace(side(SX1), z0, z1, COVER, SY, [0, 0, 1.5, 1.5])), fill: '#5a3f26' },
      { d: pathOf(roundedFace(top(SY), SX0, SX1, z0, z1, [1.5, 1.5, 1.5, 1.5])), fill: '#8f6c46' },
    );
  }

  // ── Telefonen, hållen ovanför lådan: ryggen med taggen upp (`phone`)
  // eller skärmen upp (`phoneFront`). Den vänds innan den läggs ner, så att
  // taggen pekar nedåt mot lådans läsare. ──
  const P = PHONE;
  const py = P.HOVER_Y;
  const phoneFace = (y: number) => roundedFace(top(y), P.x0, P.x1, P.z0, P.z1, [9, 9, 9, 9]);
  const phoneEdge: Prim[] = [];
  // Tjockleken: samma kontur staplad nedåt, så att kanterna sveper ihop.
  for (let i = 0; i < 6; i++) {
    phoneEdge.push({ d: pathOf(phoneFace(py + (P.thick * i) / 6)), fill: '#16181c' });
  }
  const top0 = py + P.thick;
  const phone: Prim[] = [...phoneEdge];
  const phoneFront: Prim[] = [
    ...phoneEdge,
    { d: pathOf(phoneFace(top0)), fill: '#05070b' },
    { d: pathOf(phoneFace(top0)), stroke: '#8b939d', sw: 0.7, opacity: 0.55 },
    // Den släckta skärmen innanför ramen, och glasets reflex.
    { d: pathOf(roundedFace(top(top0), P.x0 + 4, P.x1 - 4, P.z0 + 4, P.z1 - 4, [7, 7, 7, 7])), fill: lin('pbScreen', project(P.x0, top0, P.z1), project(P.x1, top0, P.z0), [[0, '#16223d'], [0.5, '#0a0f1c'], [1, '#05070b']]) },
    { d: pathOf(roundedFace(top(top0), P.x0 + 9, P.x0 + 16, P.z0 + 26, P.z1 - 26, [3.5, 3.5, 3.5, 3.5])), fill: '#000000' },
    { d: pathOf([project(P.x0 + 20, top0, P.z1 - 4), project(P.x0 + 58, top0, P.z1 - 4), project(P.x0 + 36, top0, P.z0 + 4), project(P.x0 + 6, top0, P.z0 + 4)]), fill: '#ffffff', opacity: 0.06 },
  ];
  phone.push(
    { d: pathOf(phoneFace(top0)), fill: lin('pbPhone', project(P.x0, top0, P.z1), project(P.x1, top0, P.z0), [[0, '#454b54'], [0.55, '#2b3037'], [1, '#1d2127']]) },
    // En mjuk reflex över glasryggen.
    { d: pathOf(roundedFace(top(top0), P.x0 + 30, P.x0 + 70, P.z0 + 4, P.z1 - 4, [8, 8, 8, 8])), fill: '#ffffff', opacity: 0.05 },
    { d: pathOf(phoneFace(top0)), stroke: '#8b939d', sw: 0.7, opacity: 0.55 },
  );
  // Kameran.
  const bump = roundedFace(top(top0 + 1), P.x0 + 8, P.x0 + 40, P.z1 - 32, P.z1 - 6, [7, 7, 7, 7]);
  phone.push({ d: pathOf(bump), fill: '#2f343b', stroke: '#596069', sw: 0.6 });
  for (const [cx, cz] of [[P.x0 + 17, P.z1 - 14], [P.x0 + 31, P.z1 - 14], [P.x0 + 17, P.z1 - 25]]) {
    phone.push({ d: pathOf(ellipseInPlane(top(top0 + 1.5), cx, cz, 5)), fill: '#0b0d11', stroke: '#6b737d', sw: 0.8 });
    phone.push({ d: pathOf(ellipseInPlane(top(top0 + 1.5), cx - 1.2, cz + 1.4, 1.4)), fill: '#9fb4d8', opacity: 0.5 });
  }
  // Pause-taggen: en kvadratisk dekal, 20 × 20 mm med lätt rundade hörn, i
  // appikonens stil — pausens två streck som upplyst glas, ljusa upptill och
  // djupare nedtill, med ett sken bakom, på en navy som mörknar nedåt
  // (assets/images/icon.png). Den var rund (Ø 28) och är kvadratisk som den
  // riktiga taggen. Ändras den ska PauseTagBadge följa med.
  // Längst ner på telefonen: kameran sitter i `x0`-änden, som är toppen.
  // Mitten 16 mm från nederkanten (CAD:ens `tagFromBottom`), alltså kanten
  // 6 mm innanför.
  const tagC = { x: P.x1 - TAG_FROM_BOTTOM, z: (P.z0 + P.z1) / 2 };
  const tz = top0 + 0.5;
  /** Halva sidan (kanten), och hörnens radie. */
  const TAG_HALF = 10;
  const TAG_R = 2.5;
  // Strecken: samma mått som när dekalen var rund (skalan 0,85 då).
  const TK = 0.85;
  const sq = (y: number, half: number, r: number, dx = 0, dz = 0) =>
    pathOf(roundedFace(top(y), tagC.x + dx - half, tagC.x + dx + half, tagC.z + dz - half, tagC.z + dz + half, [r, r, r, r]));
  const bar = (x0: number, x1: number, grow = 0) =>
    pathOf(roundedFace(top(tz + 0.1), x0 - grow, x1 + grow, tagC.z - 7.5 * TK - grow, tagC.z + 7.5 * TK + grow, [1.8 * TK + grow, 1.8 * TK + grow, 1.8 * TK + grow, 1.8 * TK + grow]));
  // Dekalen är ett eget lager (`tag`), så att den kan klistras på i scenen.
  const inner = TAG_HALF - 0.9;
  const tag: Prim[] = [
    { d: sq(top0 + 0.4, TAG_HALF + 0.3, TAG_R + 0.3, 0.7, -1), fill: '#000', opacity: 0.35 },
    // En ljus kant runt dekalen, så att den syns mot den mörka glasryggen.
    { d: sq(tz, TAG_HALF, TAG_R), fill: lin('pbTagRim', project(tagC.x, tz, tagC.z + TAG_HALF), project(tagC.x, tz, tagC.z - TAG_HALF), [[0, '#f4f8ff'], [1, '#9fb3cf']]) },
    { d: sq(tz, inner, TAG_R - 0.6), fill: lin('pbTag', project(tagC.x, tz, tagC.z + inner), project(tagC.x, tz, tagC.z - inner), [[0, '#2b4b98'], [0.55, '#1a3172'], [1, '#0b1636']]) },
    // PAUSE-glöden bakom strecken.
    { d: pathOf(ellipseInPlane(top(tz), tagC.x, tagC.z, inner - 0.2)), fill: rad('pbTagGlow', project(tagC.x, tz, tagC.z), inner - 0.2, 4 * TK, [[0, '#4f86c6', 0.75], [1, '#4f86c6', 0]]) },
    // Strecken: ett mjukt sken runt, sedan glaset.
    { d: bar(tagC.x - 6 * TK, tagC.x - 2 * TK, 1.4 * TK), fill: '#9fd0ff', opacity: 0.22 },
    { d: bar(tagC.x + 2 * TK, tagC.x + 6 * TK, 1.4 * TK), fill: '#9fd0ff', opacity: 0.22 },
    { d: bar(tagC.x - 6 * TK, tagC.x - 2 * TK), fill: lin('pbTagBar', project(tagC.x, tz, tagC.z + 7.5 * TK), project(tagC.x, tz, tagC.z - 7.5 * TK), [[0, '#e6f2ff'], [0.45, '#a6d0ff'], [1, '#5e9de6']]) },
    { d: bar(tagC.x + 2 * TK, tagC.x + 6 * TK), fill: 'url(#pbTagBar)' },
    { d: sq(tz, inner, TAG_R - 0.6), stroke: '#8cbcff', sw: 0.5, opacity: 0.45 },
  ];
  // Skenet på dekalens plats när kameran visar den: fyllda former staplade
  // på varandra och inte en radiell toning — en utdragen radiell toning
  // ritades inte av react-native-svg. Där de överlappar, i mitten, är skenet
  // starkast. Utan dekal visar det var den ska sitta; med dekal ligger den
  // ovanpå skenet (eget lager i scenen) och bleks inte.
  const tagGlow: Prim[] = Array.from({ length: 18 }, (_, i) => ({
    d: sq(tz, TAG_HALF + 1.5 + i * 0.5, TAG_R + 1.5 + i * 0.5),
    fill: '#8cc4ff',
    opacity: 0.035,
  }));

  // ── Kroppen: framsidan, de rundade hörnen, gaveln, överkanten ──
  // Hörnen är lodräta cylindrar med radien `CR`: framsidan och gaveln är
  // platta mellan dem.
  //
  // **Manteln är en enda form**, inte framsida + hörn + kortsida bredvid
  // varandra: två ytor som bara nuddar varandra får en ljus linje av
  // kantutjämningen, och den syntes där hörnet börjar böja. Formen går från
  // vänstra hörnets siluett, längs framsidan, runt högra hörnet och kortsidan
  // till bakre hörnets siluett. Toningarna läggs ovanpå som hela former med
  // en enda toning var, med noll där de börjar, så att inget steg syns.
  const Q = Math.PI / 2;
  // Siluettvinkeln: där en lodrät cylinder slutar synas i snedprojektionen.
  // Bortom den vetter hörnet bort, och ritades bågen ändå hela vägen stack
  // den ut en knapp enhet över och under kanten (en "elefantfot" nederst,
  // små utbuktningar vid locket).
  const SIL = Math.atan(KX);
  const arc = (cx: number, cz: number, a0: number, a1: number, y: number, n = 12): Pt[] =>
    Array.from({ length: n + 1 }, (_, i) => {
      const a = a0 + ((a1 - a0) * i) / n;
      return project(cx + CR * Math.cos(a), y, cz + CR * Math.sin(a));
    });
  /** Mantelns kant på en höjd: vänster hörn → framsidan → höger hörn → kortsidan → bakre hörnet. */
  const rimEdge = (y: number): Pt[] => [
    ...arc(CR, CR, 2 * Q + SIL, 3 * Q, y),
    ...arc(W - CR, CR, 3 * Q, 4 * Q, y),
    ...arc(W - CR, D - CR, 0, SIL, y),
  ];
  /** Manteln mellan två höjder, som en form. */
  const wrap = (y0: number, y1: number): Pt[] => [...rimEdge(y1), ...rimEdge(y0).reverse()];
  /** Bara den högra delen: högra hörnet, kortsidan och bakre hörnet. */
  const rightPart = (y0: number, y1: number): Pt[] => {
    const e = (y: number) => [...arc(W - CR, CR, 3 * Q, 4 * Q, y), ...arc(W - CR, D - CR, 0, SIL, y)];
    return [...e(y1), ...e(y0).reverse()];
  };
  /** Bara vänstra hörnet. */
  const leftPart = (y0: number, y1: number): Pt[] =>
    [...arc(CR, CR, 2 * Q + SIL, 3 * Q, y1), ...arc(CR, CR, 2 * Q + SIL, 3 * Q, y0).reverse()];
  // Skuggan som djupnar när manteln vänder sig bort åt höger: noll där
  // framsidan slutar, 0,4 där kortsidan börjar, 0,62 längst bak.
  const xs = {
    r0: project(W - CR, 0, 0)[0],
    r1: project(W, 0, CR)[0],
    r2: project(W - CR + CR * Math.cos(SIL), 0, D - CR + CR * Math.sin(SIL))[0],
    l0: project(CR + CR * Math.cos(2 * Q + SIL), 0, CR + CR * Math.sin(2 * Q + SIL))[0],
    l1: project(CR, 0, 0)[0],
  };
  const turn = (id: string, c: string): string =>
    lin(id, [xs.r0, 0], [xs.r2, 0], [[0, c, 0], [(xs.r1 - xs.r0) / (xs.r2 - xs.r0), c, 0.4], [1, c, 0.62]]);
  const turnLeft = (id: string, c: string): string =>
    lin(id, [xs.l0, 0], [xs.l1, 0], [[0, c, 0.3], [1, c, 0]]);

  const rimOuter = roundedFace(top(H), 0, W, 0, D, [CR, CR, CR, CR]);
  const rimInner = roundedFace(top(H), T, W - T, T, D - T, [5, 5, 5, 5]);
  const body: Prim[] = [
    { d: pathOf(wrap(0, H)), fill: lin('pbFront', project(0, H, 0), project(0, 0, 0), [[0, '#e2c8a2'], [0.7, '#d2b388'], [1, '#c3a173']]) },
    // Fönsterljuset från vänster tonar ut över manteln.
    { d: pathOf(wrap(0, H)), fill: lin('pbLight', [OX, 0], [OX + W, 0], [[0, '#fff8ec', 0.16], [0.5, '#fff8ec', 0], [1, '#3a2510', 0.06]]) },
    { d: pathOf(rightPart(0, H)), fill: turn('pbTurn', '#a88559') },
    { d: pathOf(leftPart(0, H)), fill: turnLeft('pbTurnL', '#a88559') },
    // Fasen längs botten: bara en aning mörkare, som en mjuk skugga nedåt.
    { d: pathOf(wrap(0, CH)), fill: '#8a6842', opacity: 0.16 },
    // Väggarnas överkant, syns när locket är av.
    { d: pathOf(rimOuter) + pathOf(rimInner), fill: '#e4cba6', evenOdd: true },
    { d: pathOf(rimInner), stroke: '#8a6a44', sw: 0.7, opacity: 0.45 },
    // Skarven under locket, obruten runt hela kanten. Den börjar en bit in
    // från vänstra siluetten (`slice(3)`): en linje med bredd som börjar
    // precis i kanten stack ut som en liten krok.
    { d: pathOf(rimEdge(H).slice(3), false), stroke: '#5c3f22', sw: 1, opacity: 0.4 },
  ];

  // ── Gaveln: USB-uttaget nere och hålet för laddkabeln uppe ──
  // Båda mitt på gaveln (`usbY`, laddhålet på stoppets gavel). USB-C:
  // öppningen 9,4 × 3,65 med metallhylsan i, 20 över botten. Laddhålet:
  // 14 × 10 med radien 3, i höjd med telefonens laddport.
  const zc = D / 2;
  const usb = roundedFace(side(W), zc - 4.7, zc + 4.7, 20 - 1.83, 20 + 1.83, [1.8, 1.8, 1.8, 1.8]);
  const usbHole = roundedFace(side(W), zc - 3.6, zc + 3.6, 20 - 0.9, 20 + 0.9, [0.9, 0.9, 0.9, 0.9]);
  const chargeY = COVER + 5.5 + 5;
  const charge = roundedFace(side(W), zc - 7, zc + 7, chargeY - 5, chargeY + 5, [3, 3, 3, 3]);
  const chargeLip = roundedFace(side(W), zc - 7, zc + 7, chargeY - 5.8, chargeY - 3.6, [2, 2, 2, 2]);
  body.push(
    { d: pathOf(usb), fill: lin('pbUsb', project(W, 22, zc), project(W, 18, zc), [[0, '#c9ced4'], [1, '#7c838b']]) },
    { d: pathOf(usbHole), fill: '#111318' },
    { d: pathOf(chargeLip), fill: '#f0dcbc', opacity: 0.6 },
    { d: pathOf(charge), fill: lin('pbCharge', project(W, chargeY + 5, zc), project(W, chargeY - 5, zc), [[0, '#2a1a0c'], [1, '#5a3c20']]) },
  );

  // ── Displayen: ett fönster i träet, ingen ram ──
  // 44 × 23 mitt på framsidan, mitten 23 över botten (kortets ficka börjar på
  // 10, kortet är 26 högt). Fasen på 1 runt fönstret är ljust ändträ, och
  // skärmen sitter 2 mm in (`displayRecess`): sett lite ovanifrån och från
  // höger syns urtagets golv och vänstra vägg.
  const winC = { u: W / 2, v: 10 + 26.3 / 2 };
  const scr = { u0: winC.u - 22, u1: winC.u + 22, v0: winC.v - 11.5, v1: winC.v + 11.5 };
  const RR = (a: number) => [a, a, a, a] as [number, number, number, number];
  const CHW = 1;
  const SINK = 2;
  body.push(
    // Fasen: en ljus ram av ändträ, lite större än fönstret.
    { d: pathOf(roundedFace(front(0), scr.u0 - CHW, scr.u1 + CHW, scr.v0 - CHW, scr.v1 + CHW, RR(2))), fill: lin('pbChamfer', project(0, scr.v1 + CHW, 0), project(0, scr.v0 - CHW, 0), [[0, '#9b7a52'], [0.5, '#e6cfa8'], [1, '#f3e3c6']]) },
    // Urtagets botten (bakom skärmen), golv och vänstra vägg.
    { d: pathOf(roundedFace(front(SINK), scr.u0, scr.u1, scr.v0, scr.v1, RR(1))), fill: '#05070a' },
    { d: pathOf([project(scr.u0, scr.v0, 0), project(scr.u1, scr.v0, 0), project(scr.u1, scr.v0, SINK), project(scr.u0, scr.v0, SINK)]), fill: '#b89668' },
    { d: pathOf([project(scr.u0, scr.v0, 0), project(scr.u0, scr.v1, 0), project(scr.u0, scr.v1, SINK), project(scr.u0, scr.v0, SINK)]), fill: '#6d5034' },
    { d: pathOf(roundedFace(front(SINK), scr.u0, scr.u1, scr.v0, scr.v1, RR(1))), fill: '#03060e' },
  );
  // Skärmens yta, där displayens innehåll ritas: i det nedsänkta planet.
  const [sx0, sy1] = project(scr.u0, scr.v1, SINK);
  const [sx1, sy0] = project(scr.u1, scr.v0, SINK);

  // ── Locket, stängt: samma mantel, fasen längs överkanten och pausmärket
  // nedsänkt mitt på ovansidan (6 × 24, glipan 6, 2,5 djupt). ──
  // Fasen ritas som en mjuk ljuskant överst på manteln, inte som ett eget
  // plan: som eget plan blev den en liten avsats vid hörnen. På 3,5 mm syns
  // den ändå mest som ljus. Den är fem tunna remsor med avtagande ljus,
  // var och en manteln mellan två höjder, så att den följer kanten runt
  // hörnet och längs kortsidan.
  const LY = H, LT = H + LID;
  const lidTop = roundedFace(top(LT), 0, W, 0, D, RR(CR));
  const BEVEL_STRIPS = 5;
  const lid: Prim[] = [
    { d: pathOf(wrap(LY, LT)), fill: lin('pbLidFront', project(0, LT, 0), project(0, LY, 0), [[0, '#ecd7b5'], [0.25, '#dcc199'], [1, '#cfb085']]) },
    { d: pathOf(rightPart(LY, LT)), fill: turn('pbLidTurn', '#b18e62') },
    { d: pathOf(leftPart(LY, LT)), fill: turnLeft('pbLidTurnL', '#b18e62') },
    ...Array.from({ length: BEVEL_STRIPS }, (_, i) => ({
      d: pathOf(wrap(LT - ((i + 1) * CH) / BEVEL_STRIPS, LT - (i * CH) / BEVEL_STRIPS)),
      fill: '#fff4e0',
      opacity: 0.42 * (1 - i / BEVEL_STRIPS),
    })),
    { d: pathOf(lidTop), fill: lin('pbLidTop', project(0, LT, 0), project(W, LT, D), [[0, '#f0dcbb'], [0.6, '#e4cba5'], [1, '#d4b78e']]) },
    // Lockets underkant, obruten runt hela kanten — rak på framsidan och
    // böjd runt hörnen, som skarven den ligger på.
    { d: pathOf(rimEdge(LY).slice(3), false), stroke: '#5c3f22', sw: 1.1, opacity: 0.5 },
  ];
  // Pausmärket: två streck nedsänkta 2,5. Botten i ett nedsänkt streck syns
  // 2,5 lägre på skärmen, och det är samma punkt som ovansidans plan 2,5/KY
  // längre fram och 2,5·KX/KY längre åt höger. Därför ritas allt i
  // ovansidans plan: öppningen (bakväggen, som vetter mot betraktaren),
  // vänsterväggen som ett band, och den synliga botten — öppningen minus
  // de två banden. Att rita botten i sitt eget plan gav en förskjuten form
  // som stack ut under öppningen.
  const SD = 2.5;
  const dz = SD / KY;          // bakväggen, i ovansidans z
  const dx = (SD / KY) * KX;   // vänsterväggen, i ovansidans x
  for (const bx of [W / 2 - 6, W / 2 + 6]) {
    const x0 = bx - 3, x1 = bx + 3, z0 = D / 2 - 12, z1 = D / 2 + 12;
    lid.push(
      // Öppningen = bakväggen, i skugga.
      { d: pathOf(roundedFace(top(LT), x0, x1, z0, z1, RR(0.8))), fill: '#a3825a' },
      // Vänsterväggen vetter åt höger, som gaveln.
      { d: pathOf(roundedFace(top(LT), x0, Math.min(x1, x0 + dx), z0, z1 - dz, RR(0.6))), fill: '#b8966b' },
      // Botten, som får ljus ovanifrån men ligger i skuggan av kanten.
      { d: pathOf(roundedFace(top(LT), Math.min(x1, x0 + dx), x1, z0, z1 - dz, RR(0.6))), fill: '#d3b78f' },
    );
  }

  return {
    grads,
    shadow,
    interior,
    phone,
    phoneFront,
    tagGlow,
    tag,
    tagCenter: project(tagC.x, tz, tagC.z),
    body,
    lid,
    screen: { x: sx0, y: sy1, w: sx1 - sx0, h: sy0 - sy1 },
    phoneFocus: project(tagC.x, top0 + 0.5, tagC.z),
    phoneCenter: project((P.x0 + P.x1) / 2, top0, (P.z0 + P.z1) / 2),
    phoneLength: P.x1 - P.x0,
    phoneDepth: (P.z1 - P.z0) * KY + P.thick,
  };
}

function ellipsePath(cx: number, cy: number, rx: number, ry: number) {
  return `M${f(cx - rx)} ${f(cy)}A${f(rx)} ${f(ry)} 0 1 0 ${f(cx + rx)} ${f(cy)}A${f(rx)} ${f(ry)} 0 1 0 ${f(cx - rx)} ${f(cy)}Z`;
}
