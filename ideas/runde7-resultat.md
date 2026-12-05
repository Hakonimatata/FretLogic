# Description.md «Runde 6»: pull-offs, transportlinje, gain, stretching og piano roll (4. desember 2026)

Fila heter runde7 fordi [runde6-resultat.md](runde6-resultat.md) beskriver Description.md «Runde 5».

Tallene er fra `fl_bench` på de seks benchmark-sangene:

- **Tuningsanger:** Army Dreamers og Loneliness. Terskler og vekter er valgt på dem.
- **Held-out:** Fireflies, Sadness and Sorrow, The Odyssey og 21 Guns. Ingen terskel er valgt på dem.
- **Forkortelser:** BP = Basic Pitch, G = gitarmodellen.

## Kort oppsummert

| Punkt | Resultat |
|---|---|
| Pull-offs uten transient | Hovedårsaken var at note-modellen avsluttet kildenoten litt for tidlig, eller lot den ringe forbi den nye noten. Da fant ikke legato-søket noen kildenote som sluttet innen 50 ms. Nå finnes en *løs overlevering*: kilden kan slutte inntil 0,25 s før eller etter den nye noten, og lyden må da gi legatoScore over 0,8. Legato-F1 med begge modellene samlet: tuning 0,69 → 0,75, held-out 0,38 → 0,44. **I appen som standard.** Det endrer bare teknikkmerkene, ikke notene. |
| Avspillingsverktøy | Transportlinja ligger nå rett over lydsporet som én smal linje. Gitarvalg og romklang er flyttet til *Sound…*. Volum, mute og solo for opptak og tab ligger i en *Mix*-meny. |
| Gain per opptak | *Boost* (0–30 dB) i opptaksvinduet virker allerede under opptaket. I tillegg har hvert klipp *Clip Gain* i høyreklikkmenyen: en glider fra −24 til +24 dB, *Normalize* og *Reset*. |
| Stretche før modellen | Målt med WSOLA-stretching (0,9×, 0,75× og 0,5× fart), med tidene skalert tilbake. **Det blir dårligere i alle tilfellene**, 2–13 F1-poeng. Ikke i appen. |
| Piano roll | En tredje visning av taben ved siden av *Timeline* og *Page*. Noter legges inn og flyttes etter tonehøyde, med valgfritt grid eller uten snapping. Taben finner selv den enkleste fingersettingen for dem. |

## 1. Pull-offs og hammer-ons uten tydelig anslag

**Diagnose** (`fl_bench --legato-miss`): for hver legato-note i fasiten som ikke ble merket, skriver den om noten
ble funnet i det hele tatt, og hva som stoppet den. Svært få legato-noter mangler helt; modellene hører at tonen
endres. De ble ikke merket fordi kandidatsøket krevde at en note på nabotonehøyden sluttet innen 50 ms fra den nye
noten. På en pull-off uten nytt anslag er det nettopp her modellene er unøyaktige:

- noen ganger avsluttes kildenoten for tidlig, fordi energien faller;
- andre ganger fortsetter den forbi skiftet, fordi overtonene til de to tonene overlapper.

**Løsning** (`TechniqueSettings::looseHandoverS`, `looseScoreMin` i `analysis/techniques.h`): når ingen kildenote
slutter innen 50 ms, gis en ny sjanse.

- Den siste noten innen 3 halvtoner som slutter innen ±0,25 s blir kandidat, merket `looseHandover`.
- Lyden avgjør. Kandidaten krever legatoScore ≥ 0,8, mot 0,5 for vanlige kandidater, fordi forholdet i tid er svakere.
- En løs kandidat blir aldri merket som slide.
- Den nye sjansen brukes bare når analysen har lyden (alltid i appen).

**Valg av terskler** (`fl_bench --loose-sweep`, bare tuningsangene). Legato presisjon/recall:

| Modell | Sang | Av | 0,25 s / 0,8 |
|---|---|---|---|
| G | Army Dreamers | 0,636 / 0,538 | 0,706 / 0,923 |
| G | Loneliness | 0,900 / 0,900 | 0,909 / 1,000 |
| BP | Army Dreamers | 0,909 / 0,714 | 0,786 / 0,786 |
| BP | Loneliness | 1,000 / 0,800 | 0,889 / 0,800 |

**Held-out** (treff/predikerte legato-noter, av → på):

| Modell | Fireflies | Sadness | Odyssey | 21 Guns |
|---|---|---|---|---|
| G | 15/19 → 15/19 | 8/13 → 8/15 | 0/1 → 0/1 | 0/2 → 1/3 |
| BP | 9/12 → 15/18 | 7/17 → 9/20 | 1/2 → 1/2 | 1/12 → 1/13 |

Samlet går legato-F1 på held-out fra 0,38 til 0,44. Den største gevinsten kommer med BP på Fireflies (+6 treff) og Sadness (+2).
5-poengskravet gjelder notenes F1. Her endres bare teknikkmerket, og det kan brukeren fjerne med ett tastetrykk.
Derfor er regelen på som standard. Den kan slås av med `looseHandoverS = 0`.

**Test:** `test_round7` lager en E4 som går over i D4 uten nytt anslag, der modellen har avsluttet E4 0,2 s for tidlig.
Den gamle regelen gir ingen teknikk, den nye gir pull-off fra 64. En knipset note mens nabonoten ringer blir ikke legato.

## 2. Avspillingsverktøyene over lydsporet

- **Transportlinja** (`gui/transport_bar.cpp`) ligger øverst i lydsporområdet. Den har:
  - spill, stopp og loop;
  - takt.slag, tid og tempo;
  - Original / Tab / Both / A/B (hva som høres, vises bare i A/B);
  - metronom og fart;
  - *Mix* og *Sound…*.
- **Mix** er en liten meny med en stripe per spor, *Recording* og *Tab*: volumglider, M (mute) og S (solo).
  Metronomvolumet ligger der også.
- **Gitarvalg og romklang** er bare i *Sound…*. Verktøytipset på knappen viser hvilken gitar som er valgt.
- Verktøylinja nederst er fjernet, så tab-området blir høyere.

## 3. Gain per opptak

- **Boost i opptaksvinduet:** 0–30 dB, huskes mellom øktene. Forsterkningen brukes på det som tas opp, på nivåmåleren
  og på den lagrede innspillingen. Over −1 dBFS går den over i en myk tanh-begrensning, så et høyt slag ikke klipper
  hardt.
- **Clip Gain** (høyreklikk på et klipp i lydsporet):
  - en glider fra −24 til +24 dB, som brukes når du slipper den;
  - *Normalize (Loudest Peak at −1 dB)*;
  - *Reset to 0 dB*.

  Klipphodet viser «+x.x dB» når gain ikke er 0. Alt kan angres. Maks klippforsterkning er hevet fra +12 til +24 dB.
- **Gain og analysen:** analysen bruker den miksede lyden, så klipp-gain gjelder også det modellen hører. Et svakt
  opptak bør derfor heves (*Normalize*) før analysen. Boost under opptak gir i tillegg live-notene og nivåmåleren mer
  signal.

## 4. Stretche opptaket før modellen?

`fl_bench --stretch s` strekker opptaket med WSOLA, som holder tonehøyden. Ved s = 0,75 spilles det i 75 % fart.
Modellen analyserer den langsomme versjonen, og alle notetider, tempo og tidsområder skaleres tilbake.

Note-F1 på tuningsangene:

| Modell | Sang | 1,0 (normal) | 0,9 | 0,75 | 0,5 |
|---|---|---|---|---|---|
| BP | Army Dreamers | 0,863 | 0,826 | 0,816 | 0,763 |
| BP | Loneliness | 0,818 | 0,775 | 0,769 | 0,686 |
| G | Army Dreamers | 0,945 | – | 0,931 | – |
| G | Loneliness | 0,919 | – | 0,860 | – |

Det blir dårligere i alle tilfellene, så held-out ble ikke kjørt. Grunner:

1. Modellene ser allerede lyden i 10–12 ms rammer. Det er finere enn en menneskelig lytter, så det er ingenting å vinne
   på mer tid.
2. Time-stretching lager artefakter som modellene ikke er trent på: utsmurte anslag og «doble» transienter når WSOLA
   gjentar et stykke. Det gir både tapte og ekstra noter. Med BP faller presisjonen mest.
3. Anslaget på en gitar er kort og bredbåndet. Det er nettopp det stretching ødelegger.

At det er lettere for et menneske å høre langsomt, skyldes hørselens og hukommelsens tempo, ikke informasjonen i
signalet. Appens fartsvalg (50–100 %) er fortsatt nyttig når du selv kontrollerer taben.

## 5. Piano roll

Velg **Piano Roll** i verktøylinja over taben, ved siden av *Timeline* og *Page*. Den deler tidsakse, zoom og
avspillingsmarkør med lydsporet.

| Gjøre | Slik |
|---|---|
| Legge inn en note | Klikk i en tom rad. Dra mot høyre for en lengre note. Standardlengden er ett grid-steg, eller 1/8 når snapping er av. |
| Velge | Klikk på en note. Ctrl+klikk legger til eller fjerner, Shift+dra over tomrom velger et område, Ctrl+A velger alle. |
| Flytte | Dra noten i tid og tonehøyde. ↑/↓ flytter en halvtone, Shift+↑/↓ en oktav, ←/→ ett grid-steg. |
| Endre lengde/start | Dra høyre eller venstre kant. |
| Snapping | *Snap*-boksen: *Grid (project)*, *Off*, 1/4, 1/8, 1/16, 1/32, 1/8-trioler, 1/16-trioler. Hold **Alt** mens du drar for å slippe fritt. |
| Høre | Noten spilles når du legger den inn eller flytter den. Klikk på tangentene til venstre for å høre en tone. Klikk i linjalen for å flytte avspillingsmarkøren. |
| Slette | Del eller Backspace. |
| Rulle/zoome | Hjulet ruller i tid, Shift+hjul i tonehøyde, Ctrl+hjul zoomer. |
| Høyreklikk | Play Note, Lock/Unlock Fingering, Delete, Play from Here, Paste Here. |

**Fingersetting:** noter du legger inn eller flytter her er *ulåste*. Etter hver endring kjører appen
fingersettingsoptimaliseringen på nytt, med stilen og posisjonen som er valgt under *Fingering*. Notene plasseres der
det er enklest å spille dem. Hver note viser «streng/bånd» som den havnet på. Ønsker du en bestemt plassering, sett den i
taben eller lås noten med høyreklikk → *Lock Fingering*. Låste noter blir stående, og resten tilpasses rundt dem.

Fargene er de samme som i taben: konfidens for analyserte noter og egen farge for noter du har lagt inn. Vanskelige noter
har en rød kant. Alt kan angres.

**Motor** (`app/editing.h`), testet i `test_round7`:

- `addPitchNote`: tonehøyde → spillbar posisjon, ulåst. Kaster unntak når instrumentet ikke kan spille tonen.
- `movePitchNotes`: tid og tonehøyde, låser opp, fjerner teknikken når tonen endres og fingersetter på nytt. Et ugyldig
  flytt endrer ingenting.
- `setNoteSpan`: start og lengde fra en kant.

## Annet

- Gitarlydene er nivåjustert (fra runde 5). Testen «every guitar voice plays at about the same loudness» krever under
  1 dB spredning.
- `FretLogic.exe --smoke-view piano --smoke-screenshot x.png prosjekt.fretlogic` lager et skjermbilde av en visning.
  Det er et utviklerverktøy for å sjekke tegningen.
- **Tester:** 134, alle består.
