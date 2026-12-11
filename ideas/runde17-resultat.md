# Runde 16: resultat

Også på grenen `runde15`, ikke committet. Runde 15 er ikke committet ennå, så de to rundene ligger sammen i arbeidskopien. CHANGELOG har dem som egne avsnitt.

## Fra Description.md

1. **Bedre og mer organiske gitarlyder.**
   - Jeg lette etter gratis gitarsamples med en lisens vi kan bruke:
     - Ichiyanagi-gitaren til Kazuma Yamamoto og Ziya Mete Demircan (HEDSound) var det beste funnet: en ekte klassisk gitar spilt inn med én kondensatormikrofon, med naturlig utklingning;
     - lisensen er CC BY-NC 4.0, som prosjektreglene tillater, og musikk laget med den er fri å bruke;
     - for stålstrengsgitar fant jeg ingen fri multisample med klar lisens.
   - **Nye stemmer** i Instrument-lista:
     - «Classical nylon (Ichiyanagi)», naturlig klang;
     - «Classical nylon, bright (Ichiyanagi)», lysere redigering;
     - «12-string acoustic (sampled)», 12-strengs gitar fra GeneralUser GS (bank 8), som vi allerede hadde men ikke brukte.
   - Alle de nye stemmene er målt og nivåjustert til samme lydstyrke som de andre, −22 dB på referansefrasen.
   - `tools/fetch_soundfont_ichiyanagi.sh` henter Ichiyanagi-fila (22 MB, ikke i git) og sjekker SHA-256. Bygget kopierer den til `build/soundfonts/`, og `package.sh` tar den med i pakken.
   - Lisens og kreditering ligger i `resources/soundfonts/LICENSE-Ichiyanagi.txt`, `THIRD_PARTY_NOTICES.txt` og `resources/soundfonts/README.md`.
   - Stemmene vet nå hvilken SoundFont-fil de bruker (`VoiceEntry::font`), og kontrolleren laster hver fil én gang, første gang den trengs.
2. **Chorus og andre clean-effekter.**
   - En ny **Effects**-modul i sidepanelet ligger mellom Guitar Sound og Reverb, i samme plugin-stil. Den har fem pedaler:
     - **Vibrato** (rate, dybde i cent): tonehøyden svinger, uten forsinkelse, så notene står på slaget;
     - **Tremolo** (rate, dybde): volumet pulserer;
     - **Phaser** (rate, dybde, resonans): fire sveipende all-pass-ledd, med venstre og høyre side forskjøvet en kvart periode;
     - **Chorus** (rate, dybde, mix): én sveipende kopi på hver side, så gitaren blir stereo og bred;
     - **Delay** (tid, gjentakelser, mix): ekko vekselvis venstre og høyre, litt mørkere for hver gang. Tiden kan være fri (ms) eller følge sangens tempo (1/4, 1/8 punktert, 1/8, 1/4 triol, 1/16).
   - Brikkene øverst velger hvilken pedal du ser, og en brikke lyser når pedalen er på. Hver pedal har sin egen av/på-knapp.
   - Sidene er like høye, så ingenting hopper når du bytter pedal.
   - Presets med ‹ ›, som i Reverb: Clean, Shimmer chorus, Vintage vibrato, Surf tremolo, Slow phaser, Ambient echoes, Dream.
   - Effektene rendres i bakgrunnen sammen med reverben (`processTabSound`). Hele kjeden tar 0,2–0,6 s for en sang på 80 s.
   - Med alle effektene av er lyden bit for bit lik den gamle, og det er testet.
   - Innstillingene lagres som de andre lydinnstillingene (`playback/fx/*`).

## Tester

- **`fl_tests`**: 196 testtilfeller, alle grønne (9 nye i `test_effects`):
  - effekter av gir tørr gitar og nøyaktig den gamle reverben;
  - stereo-reverb er lik mono-reverb for mono-signal;
  - tremolo går ned til 1 − dybde fire ganger i sekundet ved 4 Hz;
  - vibrato svinger ±30 cent rundt 440 Hz uten å endre lengden;
  - chorus gjør sidene ulike og holder nivået innen 3 dB;
  - delay gir ekko til venstre etter 250 ms (1/8 ved 120 bpm), så høyre, og hvert ekko er svakere;
  - phaser endrer lyden innen 6 dB;
  - alle presets er endelige og hørbare;
  - Ichiyanagi-stemmene ligger på felles lydstyrke innen 1 dB.
- **`--smoke-sound-dialog`**:
  - et ekte klikk på Chorus-brikken og av/på-knappen slo chorus på, og brikken lyste;
  - Dream-preseten satte vibrato, chorus og delay (1/4);
  - reverbknappen, knottene og panelglidingen virker som før;
  - skjermbilde av Effects-modulen.
- **`--smoke-view panels`**: grønn.

## Ikke testet

- Hvordan effektene og Ichiyanagi-gitaren faktisk *høres ut*. Jeg kan bare måle, ikke lytte, så det må du gjøre:
  - prøv Dream og Shimmer chorus på en rolig låt;
  - prøv Ichiyanagi mot «Classical nylon (sampled)».
- Ichiyanagi har bare ett velocity-lag og 8 samples over hele registeret. Dynamikken kommer derfor fra filteret og volumet vårt, ikke fra ulike opptak.
- Daylight-temaet med Effects-modulen.
