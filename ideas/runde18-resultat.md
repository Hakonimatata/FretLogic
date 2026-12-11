# Runde 17: resultat

Også på grenen `runde15`, ikke committet. Rundene 15, 16 og 17 ligger sammen i arbeidskopien. CHANGELOG har dem som egne avsnitt.

## Fra Description.md

1. **Lydpanelet er et overlay fra høyre.**
   - Fører du musen helt inn mot høyre kant av vinduet, glir panelet inn over alt det andre (`SoundOverlay`, `src/gui/sound_overlay.*`). Det åpner seg etter 110 ms hvile ved kanten, så et kjapt besøk på rullefeltet åpner det ikke.
   - Resten av vinduet skygges 36 %. Ingenting bak flytter seg: noteark, waveform og editor står der de sto.
   - Når musen har vært ute av panelet i 250 ms, glir det ut igjen. Det skjer ikke mens en nedtrekksliste er åpen, mens du drar en knott eller mens en dialog er oppe.
   - Panelknappen ligger nå ytterst til høyre i prosjektraden, ved kanten panelet kommer fra. View › Sound Panel og **F9** åpner også panelet. Åpnet slik blir det stående til musen har vært inne og gått ut igjen, til du klikker på det skyggede vinduet, eller til du trykker Esc.
   - Glidingen går gjennom `motion.h` og følger *View › Animations*. Mens panelet glir, tegner skyggen et bilde av vinduet og et bilde av panelet. Da slipper Qt å tegne alt bak på nytt for hvert bilde, og glidingen holder 60 bilder i sekundet.
   - Den gamle `ColumnSplitter` (kolonnen med dra-kant) er fjernet.
   - **Kompakt, én kolonne** (etter tilbakemelding: et første forsøk med to kolonner var for bredt):
     - tonepresetet ligger i Guitar sound-hodet, som presetene i Effects og Reverb;
     - *Reset Sound* ligger på FEEL-linja;
     - Mix-hintet er en tooltip;
     - knottene er litt mindre (32 px);
     - konvolutt- og reverbvisningen er lavere;
     - marger og avstander er strammere.
   - Panelet er 395 px bredt, og innholdet er 888 px høyt. Det får plass uten rulling i et vindu på 1728×1080 (125 %). Er vinduet lavere, kommer det et rullefelt.
2. **Tempo-knappen har et metronomikon** (pyramideformet kasse, pendel med lodd).
3. **Lydene.**
   - **Stålstreng og 12-strengs hørtes dempet ut, og det var en feil hos oss.**
     - GeneralUser GS legger filteret til stålgitarene på 495 Hz.
     - Det er velocity som åpner filteret, gjennom en *modulasjonskonvolutt* og SF2-*modulatorer*. SF2-leseren vår leste verken modulatorene eller modulasjonskonvolutten, så filteret sto fast på 495 Hz.
     - Over 3 kHz lå gjengivelsen 35 dB under det rå samplet (−65 dB mot −30 dB).
   - **Det er nå rettet.**
     - Leseren tar med modulatorene (kilder, retning, polaritet, kurver).
     - Modulatorer fra velocity og toneart regnes ut per note.
     - Filteret sveipes av modulasjonskonvolutten.
   - **Slik låter det nå:**
     - stålstrengen er lys i anslaget og blir mykere mens tonen klinger, slik banken er laget;
     - over 3 kHz ligger den 15–29 dB høyere enn før (E3, E4, B4);
     - 12-strengs har fått tilbake oktavstrengene og skiller seg nå tydelig fra stålstrengen.
   - Begge er nivåjustert på nytt til −22 dB.
   - Classical nylon (sampled) er uendret (målt).
   - **Ichiyanagi.**
     - De dypeste tonene (E2–G#2) har to lag: strengen og en «knock» filtrert på 1 kHz.
     - Vi brukte det laveste filteret for hele tonen, så strengen ble også filtrert på 1 kHz. Nå filtreres hvert lag for seg.
     - Selve anslaget sammenlignet jeg med de rå samplene. Fontens egne startpunkter kutter ca. 1 ms før knipset, og gjengivelsen vår følger det rå samplet nesten likt.
     - Jeg fant ingen annen feil hos oss. Det «syntetiske» kommer trolig fra settet selv: 8 samples for hele registeret, hvert flyttet opptil ±3 halvtoner, og bare ett velocity-lag.
     - En sample som startes etter lead-in, får nå 1 ms inntoning, så den aldri kan begynne med et klikk.
   - **Bedre lyder?** Jeg lette etter frie stålstrengsgitarer:
     - eneste brukbare kandidat er FreePats «FSS Steel-String Acoustic Guitar» (FlameStudios' Seagull, 12 MB SF2);
     - lisensen er GPL v3 med et unntak som sier at musikk laget med lydene ikke blir GPL;
     - prosjektregelen sier at jeg skal spørre før GPL legges til, så den er ikke tatt med;
     - jeg fant ingen CC0/CC BY-stålstreng. Karoryfers CC0-gitarer er elektriske, og Ichiyanagi er fortsatt den eneste frie klassiske med kjent lisens.

## Underveis (meldinger i runden)

- **Piano roll som i FL Studio.**
  - Et klikk legger inn en note med sist brukte lengde, og drar du rett etter klikket, *flytter* du noten (tonehøyde og tid).
  - **Shift+dra** på tom plass setter lengden. Shift+dra på en note kopierer den fortsatt.
  - Før var det et vanlig dra som satte lengden.
- **Noten flytter seg med en gang.**
  - Når du flytter eller endrer lengden på noter, tegnes selve noten der den havner, ikke et omriss ved siden av originalen.
  - Ved Shift+dra-kopi blir originalen stående.
  - En ny tonehøyde får streng og bånd ved slipp, så tallet skjules mens du drar.
- **Høyreklikk på tom plass** fjerner markeringen og sletter ingenting.

## Tester

- **`fl_tests`**: 200 testtilfeller, alle grønne. 4 er nye, i `test_sf2_modulators`:
  - modulatorkilder og -kurver (velocity, toneart, negativ, bipolar, konkav, konveks, bryter, mengde-kilde, «no controller», CC med standardverdi);
  - filtersveip fra base + mengde ned til sustain, og velocity som åpner det;
  - GeneralUser-stålgitaren: over 15 dB mer diskant enn med låst filter, og diskanten faller utover i tonen. 12-strengs er minst like lys som nylon (−6 dB);
  - Ichiyanagi E2: knock-laget gjør ikke strengen mørkere (innen 6 dB av strengen alene).
- **`--smoke-view panels`**:
  - musen (simulert) på høyrekanten åpnet panelet: 17 bilder, 395×1033 px, innhold 888 px, ingen rullefelt, editoren flyttet seg ikke;
  - musen ut: lukket;
  - knappen: blir stående, og Esc lukker;
  - piano roll:
    - dra etter klikk flyttet noten (lengde 240 beholdt, tonehøyde 57 → 59), og `out_drawdrag.png` viser selve noten under musen;
    - Shift+dra satte lengden helt til musen (slutt x 507, mus 506);
    - høyreklikk på tom plass: markert 1 → 0, noter 4 → 4.
- **`--smoke-sound-dialog`**:
  - glidingen inn tok 15 bilder på 240 ms og ut 13 bilder på 200 ms, med lengste pause 17 ms;
  - oppsettet tar 60–70 ms (bilde av vinduet ca. 40 ms, av panelet ca. 25 ms);
  - knotter, konvolutt, reverb og effekter virker som før. Med Daylight er skyggen tydelig.
- **`--smoke-view piano`**: som før. Forskjellene kommer av at rullen er bredere uten sidekolonnen.
- **`--smoke-view toolbar`**: prosjektraden får plass i 1280 px.
- **`--smoke-record`**: RESULT ok.

## Ikke testet / kjent

- Hvordan stålstrengen, 12-strengs og Ichiyanagi faktisk *høres ut*. Jeg kan måle, men ikke lytte.
- Overlayet med en ekte mus. Røyktestene simulerer markøren, så kanten bør prøves for hånd:
  - åpner panelet seg for lett når du skal bruke rullefeltet til høyre i Page-visningen?
  - lukker det seg for fort?
- Et lavt vindu (under ca. 950 px høyde) får rullefelt i panelet.
- `--smoke-view panels`: klikket på en Positions-boks flytter ikke noten. Det feilet likt *før* endringene i denne runden (se første kjøring), så det er en eldre feil i røyktesten eller i Positions. Den er ikke undersøkt.
