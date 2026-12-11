# Runde 19: resultat

Også på grenen `runde15`, ikke committet. Rundene 15–19 ligger sammen i arbeidskopien. CHANGELOG har dem som egne avsnitt.

## Fra Description.md

1. **Raskere og mer responsiv lydrendering.**
   - **Hvorfor det var tregt:** hver endring av lyd eller effekt rendret hele sangen på nytt (gitarstemmene, effektene og reverben) etter 350 ms venting. På Army Dreamers (78 s) tok det 1,1–1,3 s, altså rundt 1,5 s før du hørte endringen. En lengre sang blir tregere i samme forhold.
   - **Hva som er gjort:**
     - **Spillehodet først:** først rendres 6 s fra spillehodet (med 3 s forkjøring, så effekter og klang er «varme»). Den biten legges inn i sporet som spiller, med 15 ms overtoning, og deretter erstatter hele sangen den i bakgrunnen.
     - **Mens du vrir en knott** kommer en ny bit ca. hvert tiende sekund (begrenset til 50 ms, én om gangen, nyeste innstilling vinner). Hele sangen rendres 300 ms etter siste endring.
     - **Den tørre gitaren gjenbrukes:** endrer du bare effekter eller reverb, rendres ikke gitaren på nytt.
     - **Effektene kjenner tiden i sangen,** så tremolo, vibrato, phaser, chorus og tape-wobble ligger i samme fase i biten som i hele sangen. Hver note beholder sin egen tid, så den tilfeldige variasjonen per anslag blir lik.
     - **Venstre og høyre side** regnes i hver sin tråd for phaser, chorus og reverb.
     - **Gamle renderinger stopper** ved neste trinn i stedet for å regne ferdig.
   - **Målt i appen** (`--smoke-view round19`, Army Dreamers):

     | Endring | Før | Nå |
     |---|---|---|
     | Effekt (chorus) | ca. 1,5 s | hørt ved spillehodet etter **94–170 ms**, hele sangen etter 0,55–0,8 s |
     | Tonen på gitaren | ca. 1,5 s | hørt etter **243–354 ms** (notene rundt spillehodet må rendres), hele sangen etter 1,7–2,1 s |
     | Knott vridd i 1 s (33 endringer) | hørt først etter at du slipper | første gang hørt etter 140–180 ms, 11–14 oppdateringer mens du vrir |

   - Det samme gjelder noteendringer: biten ved spillehodet kommer først.
2. **Page-visningen i mørk modus.**
   - Den svarte rammen kom av at rullefeltet hadde temaets lyse «backdrop», mens siden rundt arket ble malt nesten svart. Nå er bakgrunnen jevnt mørk rundt hele arket (via stilarket i `theme.cpp`).
   - Arket har fått en **myk skygge** (lag som toner ut, litt forskjøvet nedover), så det løfter seg fra bakgrunnen. Det gjelder også med hvitt ark.
3. **Knapp for å lagre preset.**
   - «Custom (⋯ to save)» og ⋯-menyene er borte.
   - Ved siden av *SOUND*-lista og i Effects-hodet er det nå en **lagreknapp** (diskett) og en **søppelkasse**.
   - Lagreknappen har en aksentkant så lenge det du hører ikke er lagret.
   - Søppelkassen er aktiv bare når en egen preset er valgt, og tooltipen sier hvilken.
   - Effects-lista er gjort litt smalere, så panelet er 370 px bredt (366 før, 395 i runde 17).
4. **Page flyttet seg nedover når du gikk ut og inn.**
   - **Årsaken:** når Page skjules, flytter Qt tastaturfokuset videre, og `QScrollArea` ruller da for å vise widgeten som har fokus. Det er hele siden, så den ble sentrert: posisjonen hoppet til midten av dokumentet.
   - **Rettet** med en liten `QScrollArea`-variant som flytter fokus uten å rulle.
   - Målt: posisjonen står på 1351 gjennom tre bytter ut og inn (før: 1351 → 2027), også med en valgt note.

## Underveis (meldinger i runden)

- **Skraveringen nederst i piano roll er byttet ut.** Radene under stemmingen er en jevn, litt mørkere flate med én tynn linje der stemmingen slutter, og tangentene der er litt dempet.
- **Analyseinnstillingene ligger ved Analyze.** Transcription-knappen i prosjektlinja er erstattet av en pil rett ved *Analyze*. Den åpner de samme innstillingene (akkorder eller enkelttoner, notemodell, teknikker, tempo, *Advanced*) rett under knappen. Den virker også før det finnes lyd. `--smoke-view panels` sjekker at popupen åpner under Analyze (venstrekant 775 = 775) og at Advanced fortsatt vokser (316 → 469 px).
- **Tittellinja følger temaet.** Baren øverst i vinduet får temaets farger (mørk eller lys bakgrunn, tekst og kant) på Windows 11, og bytter med temaet. Den er ikke med i skjermbildene fra smoke-testene, så sjekk den ved å starte appen.
- **Kjent:** `--smoke-view panels` får `open=0` på kanten mens din egen FretLogic er åpen. Kanten åpner bare når FretLogic-vinduet selv ligger under pekeren, og det gjorde ikke testvinduet. Med appen lukket gikk sjekken gjennom tidligere i runden.

## Tester

- **`fl_tests`**: 212 testtilfeller, 569 531 assertions, alle grønne. Nye i `test_round19`:
  - en bit rendret alene låter som samme bit av hele sangen, både fra tørr gitar og fra notene rundt, med og uten alle effekter (under 2 og 3 % RMS-avvik);
  - helt likt helt i starten og stille etter slutten;
  - skjøting med overtoning, og sporet forlenges når biten går forbi slutten.
  - Skjult `[.render-timing]` måler hvor tiden går, per trinn og per effekt.
- **`--smoke-view round19`** (ny): tallene i tabellen over, Page-posisjonen og presetknappene. Skjermbildene `out_page.png` og `out_paper.png` viser arket med skygge.
- **Uendret og grønne:**
  - `--smoke-view round18` (flagg, Shift+tall, video, expand);
  - `panels`, `toolbar`;
  - `--smoke-sound-dialog`: A-punktet 0 → 97 ms, presetet Dream, lyden gjenopprettet;
  - `--smoke-record` (RESULT ok).
- **`--smoke-view piano`**: i én av to kjøringer fant ikke steget for flagg 1 taggen (x = −1). Alene gikk det gjennom (0,569 → 3,524 s). Det ser ut som en ustabil røyktest, ikke en feil i appen.

## Ikke testet / kjent

- Hvordan overgangene **høres ut**:
  - biten tones inn og ut over 15 ms;
  - med lang delay-feedback eller stor reverb mangler det litt hale fra før forkjøringen, til hele sangen er ferdig (et halvt til to sekunder etter).
- Hvor raskt det går på en tregere PC. Tallene over er fra denne maskinen.
- Skyggen med temaene Daylight og Paper. Jeg har bare sett Rosewood (mørk) og hvitt ark.
- FreePats-stålstrengen (GPL v3 med unntak) venter fortsatt på ditt ja eller nei.
