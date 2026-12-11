# Runde 18: resultat

Også på grenen `runde15`, ikke committet. Rundene 15–18 ligger sammen i arbeidskopien. CHANGELOG har dem som egne avsnitt.

## Fra Description.md

1. **Delay med flere typer.**
   - Ny nedtrekksliste *Echoes* på delay-pedalen med fire typer:
     - **Mono**: ekkoet i midten;
     - **Ping-pong**: venstre, så høyre, som før;
     - **Stereo offset**: høyre side kommer senere med en andel av tiden (ny Offset-knott, 0–50 %);
     - **Tape**: litt wobble (wow og flutter), myk metning og mørkere ekko.
   - Ny **Tone**-knott styrer hvor mørke gjentakelsene blir (et lavpassfilter i tilbakekoblingen).
   - Tidligere lagrede innstillinger og presetene låter som før, fordi standard er Ping-pong med samme tone.
2. **Mute og solo er fjernet fra Mix.** Det gjelder stripene for opptak, tab og metronom. *Original*, *Tab* og *Both* i transportlinja gjør det samme. Alt+1/2/3 fokuserer fortsatt ett spor. Opptaksfeltene (lanes) har fortsatt mute (M) og Reference (R), siden de ikke finnes andre steder.
3. **Videoeksport** (File › Export Video…, også under Export ▾):
   - MP4 (H.264 + AAC) der taben ruller med musikken og tonene lyser opp når de klinger;
   - en tittellinje viser sang, stemming, capo, tempo, takt og tid, og nederst går en framdriftslinje;
   - du velger lyd: **opptaket (originallyden)**, **taben (innspilt/tablyd)** eller **begge** (miksen slik den står nå);
   - du velger også 1080p eller 720p, og hele sangen eller bare loop-området;
   - et framdriftsvindu kan avbryte, og da slettes filen;
   - eksporten bruker Windows' egne kodere (Media Foundation), så den trenger ingen ffmpeg (GPL) og ingen installasjon. Windows N-utgaver trenger Media Feature Pack, og da sier feilmeldingen det.
4. **Expand-knappen** (F7) skjuler hele opptakslinja når det ikke finnes opptak.
   - Uten lyd blir bare transportlinja stående, og piano roll eller tab får resten av høyden.
   - Linja kommer tilbake når du slår av expand, importerer lyd eller armer et felt for opptak.
   - Med opptak fungerer knappen som før.
5. **Flagg** som i en DAW:
   - flagg **1** er takt 1 (den gamle «1»-taggen), og drar du det, flytter du nedslaget som før;
   - **Alt+T** (Playback › Add Flag at Playhead, eller høyreklikk i linjalen) setter et nytt flagg ved spillehodet, nummerert 2, 3, … (laveste ledige nummer);
   - **Shift+1…9** spiller fra flagget, fra alle visninger. Det virker også på norsk tastatur, der Shift+3 gir «#»: et filter leser den fysiske tasten;
   - dra et flagg for å flytte det (snapper til rutenettet, Alt gir fri plassering). Et klikk hopper dit. Høyreklikk gir *Play from Here*, *Rename Flag…* og *Delete Flag*;
   - flaggene vises i tidslinja og i piano roll-linjalen, lagres i prosjektet og kan angres;
   - menyen Playback › Play from Flag viser hvilke flagg som finnes.
6. **Egne presets.**
   - Øverst i lydpanelet er det en ny *SOUND*-linje med en liste over dine lagrede lyder. ⋯ gir *Save Sound As…* og *Delete*. En lyd tar med alt: gitar, tone, feel, effekter og reverb.
   - ⋯ i Effects-hodet lagrer bare **effektkjeden**. Den dukker opp under en strek i Effects-lista, etter de innebygde presetene.
   - Presetene lagres i innstillingene (QSettings) som JSON og følger ikke prosjektfilen.
7. **Envelope som i Serum** (punktet fra runde 17 som manglet):
   - bildet i Guitar sound viser en ekte note med en amplitudekonvolutt over seg. Den har punkter for **A**ttack, **H**old, **D**ecay med **S**ustain-nivå og **R**elease, og runde håndtak som bøyer attack- og decay-kurven;
   - under bildet ligger en rad med A H D S R-verdier som kan dras opp og ned;
   - dobbeltklikk gir standardverdien, og et klikk på bildet spiller noten;
   - når Hold er 0, ligger H-punktet oppå A-punktet. Da tar et dra A-punktet, og **Ctrl+dra** drar ut Hold;
   - tidsaksen tilpasser seg konvolutten, men står stille mens du drar;
   - knottene Attack og Sustain heter nå **Pick** og **Ring**, fordi det er det de gjør. Release-knotten er borte; den er R i konvolutten;
   - standardkonvolutten endrer ingenting, så gamle lyder låter som før.

## Underveis (meldinger i runden)

- **Shift-note som i FL Studio.** Shift+klikk på tom plass i piano roll starter noten på minste lengde (ett rutenett-steg), og når du drar, strekkes den til musen. Før fikk den sist brukte lengde med en gang.
- **Avslutning nederst i piano roll.** Under den dypeste tangenten ligger nå en smal, tom stripe (6 px) med en tydelig strek, så du ser at rullen slutter der. Rutenettet stopper ved nederste rad.

## Tester

- **`fl_tests`**: 210 testtilfeller, 569 511 assertions, alle grønne. Nye i `test_round18`:
  - flagg: nummerering, gjenbruk ved samme tid, flytt/endre navn/fjern, alle numre tatt, lagre/laste, flagg 1 følger nedslaget;
  - delay: hver type plasserer ekkoene som navnet sier, og Tone gjør gjentakelsene mørkere;
  - envelope: standarden endrer ingenting, A/H/D/S former nivået, og en langsom attack fjerner knipset i en gjengitt note;
  - alle lydinnstillinger går tur-retur gjennom nøkkelen sin, og delene holdes adskilt;
  - presets som JSON (en effektkjede rører ikke gitaren);
  - videorendereren (spillehodet går, klingende toner lyser, linjene ruller) og en kort MP4 med lyd, pluss avbryt uten fil igjen.
- **`--smoke-view round18`** (ny), på army_dreamers:
  - Alt+T to ganger gir flagg 2 (4,00 s) og 3 (9,00 s), og et musedrag flytter flagg 2 til 7,15 s;
  - Shift+2 spilte fra 7,15 s, og Shift+3 sendt som «#» med fysisk tast 3 spilte fra 9,00 s;
  - video: 4 s 720p, ffmpeg-sjekk: H.264 1280×720 30 fps, AAC 48 kHz stereo, riktig vei opp, lyd med innhold. Frame-bildet viser rullende tab med opplyste toner;
  - etter angre er det 0 flagg;
  - nytt prosjekt uten opptak: expand skjuler opptakslinja (281 → 40 px, bare transportlinja), og av igjen gir 281 px.
- **`--smoke-sound-dialog`**:
  - konvolutten testet med ekte musehendelser: D-punkt ned gir S 100 → 45 %, A-punkt høyre gir A 0 → 105 ms, decay-bøy gir −0,40, A-verdi opp gir 105 → 277 ms, og R-punkt venstre gir release ×1,46 → ×1,17;
  - dobbeltklikk satte alt tilbake;
  - glidingen er som før (16 bilder, lengste pause 17 ms).
- **`--smoke-view panels`**: panelet er 366×1033 logiske px (smalere enn 395 i runde 17), med innhold 941 px og ingen rullefelt. Shift+dra i piano roll strekker noten til musen.
- **`--smoke-view piano`**:
  - dra flagg 1 gir 0,569 → 3,524 s, og angre gir 0,569 s;
  - expand: 623 → 775 → 623 px.
  - Røyktesten selv var rettet: den lette etter den gamle «Bar 1»-tooltipen og ventet ikke på expand-animasjonen.
- **`--smoke-view toolbar`** og **`--smoke-record`** (RESULT ok): som før.
- Appen kjørte mens jeg bygde, så røyktestene gikk på en midlertidig `build/FretLogic_smoke.exe`, som er slettet. `build/FretLogic.exe` er **ikke** linket på nytt. Kjør `.\build.cmd` etter at du har lukket appen.

## Ikke testet / kjent

- Hvordan delay-typene og konvolutten **høres ut**. Jeg har målt, ikke lyttet.
- Shift+tall med ekte tastatur. Røyktesten sender tastehendelser, både som «2» og som «#» med fysisk tast 3.
- Videoeksport på andre PC-er og på Windows N-utgaver. Lange sanger tar tid: 4 s video tok ca. 5–7 s her, altså omtrent sanntid.
- I videoen står sangtittelen fortsatt med liten skrift øverst på første side, i tillegg til tittellinja.
- Konvolutten med ekte mus: er punktene lette å treffe, og er det greit at Hold ligger bak A?
- `--smoke-view panels`: klikket på en Positions-boks flytter fortsatt ikke noten (eldre feil fra runde 17, ikke undersøkt).
- FreePats-stålstrengen (GPL v3 med unntak) venter fortsatt på ditt ja eller nei.
