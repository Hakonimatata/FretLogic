# Runde 15: resultat

Grenen `runde15`, ikke committet. Runde 14 ble committet (75a91dd) og flettet inn i `main` før arbeidet startet. Runden tar også med de tre punktene fra runde 14 som sto igjen.

## Fra Description.md, runde 15

1. **VST-stil på alle gruppene i panelet.**
   - `PluginModule` tegner hver gruppe som en liten plugin-front med skruer og børstet flate.
   - Hver gruppe har sin egen nøytrale grånyanse, uten farger:
     - Mix er mørkest;
     - Guitar Sound er lysest;
     - Reverb ligger midt imellom.
   - Hver modul har en tittel og en undertittel («tracks · faders · meters», «voice · tone · feel»).
   - En første versjon hadde fargetoner og fargede striper. De passet ikke med temaet og er fjernet etter tilbakemelding.
   - Mute og Solo i Mix er nå ekte, hevede knapper. M lyser i opptaksrødt og S i temaets aksentfarge når de er på.
2. **Note-boksen er blitt én linje under editoren (note-linja).**
   - En første versjon hadde en Note-boks i sidepanelet med fast høyde og et dra-håndtak. Den tok for mye plass, så den er erstattet av én linje under editoren med:
     - tone og streng;
     - bånd;
     - Positions;
     - lengde;
     - velocity;
     - hvor sikker deteksjonen er;
     - hvordan noten spilles;
     - «Try E5» (oktav);
     - lås;
     - takt.
   - Linja er 32 px høy både med og uten valgt note, så ingenting flytter seg. Uten note viser den et hint med tastene.
   - **Positions** (knappen, eller A) viser de andre strengene noten kan spilles på, rett i taben, i både Timeline og Page:
     - posisjonene står som stiplede bokser i notens kolonne, og den letteste er merket «easiest»;
     - hover fyller boksen, og tooltipen sier hvor mye vanskeligere den er;
     - et klikk flytter noten dit og låser den, og Ctrl+Z angrer;
     - modusen står på mens du klikker andre noter;
     - Esc eller A skjuler posisjonene. Første Esc tar bare posisjonene, ikke utvalget;
     - i Piano Roll er knappen grå, siden den visningen ikke har strenger.
   - Sidepanelet har nå bare Mix, Guitar Sound og Reverb.
3. **Innstillingene ligger som knapper i en ny prosjektrad.**
   - Prosjektraden ligger over transportlinja. Hver innstilling har en liten ikonknapp med verdien sin på:
     - sang;
     - Transcription;
     - Tuning («Drop D · capo 2»);
     - Tempo;
     - Fingering;
     - Confidence.
   - Et klikk åpner hele den gamle innstillingssiden som en popup under knappen, og knappen lyser mens popupen er åpen. Ingen funksjoner er fjernet: Advanced i Transcription og forslagene i Tuning er der fortsatt.
   - Import, Split og Analyze ligger i samme rad, med Undo, Redo og Export ytterst til høyre. Transportlinja har bare avspilling igjen.
   - I et smalt vindu viser knappene bare ikon.
4. **Det som var til høyre, ligger nå til venstre.**
   - Det finnes bare ett sidepanel: View › Side Panel, eller knappen helt til venstre i prosjektraden.
   - Den gamle bredden på høyrepanelet blir overført første gang.

## Rest fra runde 14

- **Piano roll hopper når den første noten legges til.**
  - Utsnittet holder seg der det er.
  - Når notene endrer tonehøydeområdet, flyttes scrollen like mye. Utsnittet sentreres bare hvis ingen noter er synlige.
- **Note-innholdet er mer kompakt.** Det er løst med note-linja over: forslagslista er erstattet av posisjonene i taben.
- **Ny lane når et klipp dras.**
  - En full lane spretter ikke lenger opp. Mens du drar, glir en tynn rad (12 px) med «+» inn under lanene.
  - Drar du klippet ned i raden, vokser den jevnt til en full lane, og slipper du der, får klippet en ny lane.
  - Raden glir bort igjen etterpå.
  - Animasjonene går gjennom `motion.h` og følger *View › Animations*.

## Tester

- **`fl_tests`**: 187 testtilfeller, alle grønne.
- **`--smoke-view panels` (ny)**:
  - alle seks innstillingsknappene åpnet popupen sin og lyste;
  - Transcription-popupen vokste fra 316 til 469 px da Advanced ble åpnet;
  - mute på og av;
  - note-linja er 32 px både uten og med valgt note, og editoren står stille (623 px før og etter);
  - Positions ga 4 posisjoner i timelinen. Et klikk på streng 3, bånd 4 flyttet noten dit (låst, angre «Change position»), og den gamle plassen ble en av de 4 nye;
  - Page-visningen viste også 4 posisjoner;
  - Esc skjulte posisjonene og lot noten være valgt, og A slo dem på igjen;
  - klippdraget viste «+»-raden på 12 px, som vokste til 110 px over raden; ingen endring etter at klippet ble sluppet tilbake;
  - i piano rollen sto toppnoten på 78 før og etter den første noten.
- **`--smoke-view toolbar`**:
  - prosjektraden får plass i kompakt form i et vindu på 1280 px;
  - notekommandoene flytter ikke noe.
- **`--smoke-sound-dialog`**:
  - knotter, konvolutt og reverb virker som før;
  - sidepanelet glir ut på 12 bilder og inn på 15, med lengste pause 16,9 ms.
- **`--smoke-record`**: RESULT ok.
- **`--smoke-view clips`**: alle verdiene ble som forventet.

## Ikke testet

- Daylight-temaet med de nye modulnyansene og popupene.
- Popupene på en ekte skjerm nær skjermkanten. Koden holder dem innenfor skjermen, men det er bare sett i røyktesten.
- Overføringen av den gamle høyrepanelbredden. Koden er skrevet, men den kjører bare én gang per maskin.
