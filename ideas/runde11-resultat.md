# Description.md «Runde 10»: Mix, en konvoluttlinje som viser Attack og Sustain, og optimalisering (5. desember 2026)

Fila heter runde11 fordi [runde10-resultat.md](runde10-resultat.md) beskriver Description.md «Runde 9».

## Kort oppsummert

| Punkt | Resultat |
|---|---|
| Mix | En kanalstripe per spor (opptak, tab, metronom): fader med levende nivåmåler, nivå i dB, M og S. Klikk et navn eller trykk **Alt+1/2/3** for å høre bare det sporet. Samme tast igjen gir alle spor. **Alt+Shift+1/2/3** muter, **Alt+0** slår alt på igjen. Tastene ligger også under *Playback › Mix*. |
| Konvoluttlinje | Noten i *Guitar sound* vises nå på en dB-skala med en ren linje oppå: anslag, topp, nivået mens noten holdes, note off og slutten på releasen. Punktene i sonen du justerer lyser. |
| Attack var nesten usynlig og uhørbar | Det stemte. På de samplede gitarene endret Attack bare et diskantfilter, under 1 dB. Nå former Attack selve anslaget på alle stemmer. |
| Sustain gjorde lite | Det stemte også. Utklingingen ligger i selve opptaket, og Sustain endret bare SF2-konvolutten. Nå måles notens egen utklinging, og Sustain endrer den: x0,5 mot x1,6 skiller nå 10–17 dB etter 1,4 s, mot 1–6 dB før. |
| Optimalisering | Lengdeendring på mange noter: 14,2 s → 0,05 s. Hvert bilde mens du drar: 118 → 20–27 ms. Timeline og Page tegner bare det som endres under avspilling. Detaljer under. |

## Funnet underveis

- **Samplede noter startet for sent.** GeneralUsers nylonsamples har 14–46 ms før strengen klinger, ulikt for hver tone, og stål opptil 17 ms. Taben spilte derfor etter takten, og akkorder ble utsmurt. Nå starter hver note ved anslaget (−20 dB av toppen, minus 2 ms). Alle tangenter er nå innenfor 8 ms, målt 3–4 ms.
- **Synth-gitarene ble svakere med høy Attack.** Attack 1 var 7–10 dB svakere enn 0,35 gjennom hele noten, fordi pluggestøyen normaliseres etter topp. Nå er nivået kompensert med en målt tabell, så Attack endrer anslaget og ikke volumet.
- **Venstre kant i piano roll gjorde ingenting.** Ved slipp ble endringen regnet som høyre kant, fordi dra-tilstanden allerede var nullstilt. Nå virker venstre kant.
- **Forhåndslyden ved dra** (noten du hører når du flytter i tonehøyde) ble rendret på GUI-tråden. Nå rendres den i bakgrunnen, og bare den nyeste spilles.
- Verktøytipsene i transportlinja lovet tastene 1–4 og M. De riktige er Ctrl+1–4 og Ctrl+K, og tipsene sier det nå.

## Attack og Sustain (`playback/envelope_shape.h`)

- **Attack 0,35** (standard) lar stemmen være som før, så standardlyden er uendret.
- **Under 0,35** stiger anslaget over opptil 25 ms, og de første ~100 ms holdes nede med opptil 7 dB. Det gir den runde starten fra fingertuppen.
- **Over 0,35** får de første ~60 ms opptil +6 dB. Det gir smellet fra plekter eller negl.
- Etter ca. 150 ms er nivået det samme. Diskantfilteret fra før er beholdt.
- **Sustain** på samplede gitarer: notens utklingingsrate måles fra den rendrede noten (linje gjennom 10 ms-nivåer). Deretter vippes nivået til utklingingen tar x ganger så lang tid.
  - Økningen er begrenset til +15 dB.
  - En lengre sustain gjør aldri at en jevn tone vokser.
  - Nivået ved note off beholdes, så Release starter der.
  - Synth-gitarene endrer strengtapet som før.
- Alle stemmene ligger fortsatt innenfor 1 dB av hverandre ved standardinnstillingene (testen fra runde 4 er grønn).

## Optimalisering

Målt med den nye røyktesten `--smoke-view perf` på Army Dreamers (374 noter, alle valgt):

| Måling | Før | Etter |
|---|---|---|
| Endre lengde på alle, slipp | 14 250 ms | 45 ms (135 ms med tegning) |
| Flytte alle, slipp | 59 ms (314 ms med tegning) | 54 ms (136 ms med tegning) |
| Angre | 154–173 ms | 52–70 ms |
| Ett bilde mens du drar | 112–118 ms | 20–27 ms |
| Tegne hele piano roll | 91 ms | 17–23 ms |
| Avspillingssteg i Timeline | 38 ms (hele visningen) | 5 ms (bare stripa som endres) |
| Avspillingssteg i Page | 25 ms (hele siden) | 12–14 ms (bare linja spillehodet står i) |

Hva som ble gjort:

1. **Lengdeendring på mange noter** kjørte hele fingersettingen én gang per note (40 ms × 374). Nå er det `setNoteSpans`: én endring og én fingersetting.
2. **Piano roll tegner noter som rene, pikseljusterte rektangler** med avkuttede hjørner, slik at de fortsatt ser avrundede ut.
   - Teksten «streng/bånd» legges ut én gang og gjenbrukes.
   - Prikkene i velocity-feltet er ferdige bilder.
   - Bare noter i området som faktisk tegnes på nytt blir tegnet.
3. **Timeline** tegner under avspilling bare stripa spillehodet flyttet seg over, og noter som begynner eller slutter å klinge. **Page** tegner bare linja (systemet) spillehodet står i og den forrige.
4. **Anslagspunktene i samplene** finnes én gang per lydbank og bufres.

## Tester og røyktest

- `fl_tests`: 159 testtilfeller, alle grønne. Sju nye i `test_round10`:
  - Attack-formen.
  - Attack på alle stemmer: over 6 dB forskjell i de første 30 ms, under 2 dB i den holdte delen.
  - Sustain på samplede gitarer: over 10 dB forskjell ved 1,3–1,55 s.
  - Sustain-vippen følger målt utklinging og lar en jevn tone være.
  - Samplede noter starter innen 8 ms.
  - `setNoteSpans`.
  - Nivåmåleren i mikseren.
- `--smoke-sound-dialog` med Army Dreamers: knotter, soner og reverb virker som før. Skjermbildet viser den nye mikseren og konvoluttlinja. Lydinnstillingene dine ble satt tilbake.
- `--smoke-view perf` er kjørt på Army Dreamers og Loneliness (tabellen over).

## Ikke testet

- Hurtigtastene Alt+1/2/3 og Alt+Shift+1/2/3 er ikke trykket i røyktesten. De ligger i menyen og bruker samme funksjon som klikk på navnet. Alt+Shift+tall avhenger av tastaturoppsettet (Shift+1 er «!»). Qt på Windows skal håndtere det, men det er ikke prøvd på norsk tastatur.
- Nivåmålerne er ikke sett under avspilling, bare i stillbilde uten lyd. Målerdelen i mikseren er testet.
- `fl_bench.exe` ble ikke lenket på nytt fordi den kjørte i en annen prosess under bygget.
