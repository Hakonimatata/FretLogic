# Runde 4: legato, strengvalg, capo/stemming, gjentakelser og opptak (3. desember 2026)

Alle tall er fra `fl_bench` på de seks benchmark-sangene. **Army Dreamers og Loneliness er
tuningsanger**: alle terskler og vekter er valgt på dem. **Fireflies, Sadness and Sorrow,
The Odyssey og 21 Guns er held-out**: ingen terskel er valgt på dem, så tallene der er
uavhengige målinger. Begge notemodellene er målt (BP = Basic Pitch, standard; G = gitarmodellen).

## 1. Hammer-on / pull-off

**Problem.** Med gitarmodellen var legato-presisjonen 0.27 på Army Dreamers. Gitarmodellen
avslutter en note når neste note starter, selv når strengen ringer videre, så nesten alle
melodinoter ble legato-kandidater. Den gamle regelen (anslag under 0.9 × median og
energisprang under 2.5) skilte dem ikke. En falsk legato tvinger også noten over på strengen
til forrige note, og det gikk ut over streng/bånd.

**Undersøkelse.** `fl_bench --legato-csv` skriver alle kandidater med alle kjennetegn og
fasitens svar. Median på tuningsangene, gitarmodellen:

| Kjennetegn | legato | plukket |
|---|---|---|
| anslagsstyrke / median | 0.62 | 0.71 |
| energisprang (ny tone etter / gammel før) | 0.45 | 14.4 |
| **utdøing av gammel tone** (etter / før) | **0.11** | **0.99** |
| gitarmodellens velocity | 0.78 | 0.78 |
| Basic Pitch onset | 0.86 | 0.88 |

- Anslagsstyrke, Basic Pitchs onset og gitarmodellens velocity skiller ikke. Velocity er
  nesten konstant: modellen er trent på GAPS, som ser ut til å mangle velocity.
- Det nye kjennetegnet er **utdøing av den gamle tonen**. Én streng gir én tone, så legato
  stopper den gamle. En note plukket på en annen streng lar den gamle ringe.
- Halvtoner er et unntak: 50 ms-vinduet skiller ikke to toner 17 Hz fra hverandre.

**Regel** (logistisk regresjon på tuningsangenes kandidater, begge modellene):

    z = -1.3 - 1.7·log10(energisprang) - 1.5·log10(max(0.05, utdøing))   (intervall ≥ 2)
    z = -1.3 - 1.7·log10(energisprang) + 3.1                              (halvtone)
    hammer-on/pull-off når z > 0.4 og anslaget er under 2 × median

- Kravet til anslag (under 2 × median) og gulvet 0.05 på utdøing endrer ingenting på noen
  av de seks sangene.
- De to tilleggene trengs for en syntetisk testfrase. Der demper synthen hver tone nøyaktig
  når neste starter, noe som ellers ser ut som legato.
- Å legge Basic Pitchs aktiveringer inn i skåren («kombinere modellene») ga ingen målbar
  gevinst utover dette.

**Resultat** (legato P / R, før → etter; samme fasit og samme kode ellers):

| Sang | BP før | BP etter | G før | G etter |
|---|---|---|---|---|
| Army Dreamers (tuning) | 0.75 / 0.64 | 0.91 / 0.71 | 0.27 / 0.46 | 0.64 / 0.54 |
| Loneliness (tuning) | 0.83 / 0.50 | 1.00 / 0.80 | 0.83 / 0.50 | 0.90 / 0.90 |
| Fireflies | 0.80 / 0.21 | 1.00 / 0.47 | 0.35 / 0.33 | 0.79 / 0.83 |
| Sadness and Sorrow | 0.78 / 0.35 | 0.64 / 0.35 | 0.63 / 0.24 | 0.62 / 0.38 |
| The Odyssey | 1.00 / 0.08 | 1.00 / 0.08 | 0 / 0 | 0 / 0 |
| 21 Guns | 0 / 0 | 0.33 / 0.06 | 0 / 0 | 0 / 0 |
| **Held-out, snitt F1** | **0.24** | **0.34** | **0.17** | **0.32** |

The Odyssey og 21 Guns har nesten ingen legato-treff med noen av reglene. De fleste av
fasitens legato-noter der er slides eller får ingen kandidat, fordi forrige note ikke slutter
ved anslaget. Det er neste steg for legato.

## 2. Strengvalg: «langt opp på halsen når en lysere streng gikk»

**Problem.** `fl_bench --confidence-csv` viser at 45 av 67 gale posisjoner med Basic Pitch var
samme tone én streng tykkere og 4–5 bånd høyere, ofte hele passasjer. Eksempel: bånd 5 på
G-strengen i stedet for bånd 1 på B-strengen.

**Årsak.** Høydestraffen var 0.08 per bånd, mot 0.5 for et posisjonsbytte. Når hånda først var
oppe, var det billig å bli der.

**Endring.**

- Høydestraff 0.08 → 0.6. Valgt med `fl_bench --fingering-sweep` på tuningsangene; platået går
  fra 0.4 til 0.6.
- Høyden telles nå fra capoen. En gitarist med capo 5 tenker «åpen posisjon», og med absolutt
  høyde ble alle capo-sanger straffet, noe som ødela capo-gjenkjenningen.
- «Minimum movement» beholder 0.08, fordi det forhåndsvalget handler om å holde hånda i ro.
  «Beginner» får 0.9, slik at det fortsatt holder seg lavest. Den verdien er ikke målt.

**Resultat** (streng/bånd på riktige noter; «før» er før runde 4):

| Sang | BP før | BP etter | G før | G etter |
|---|---|---|---|---|
| Army Dreamers (tuning) | 0.964 | 0.979 | 0.961 | 0.982 |
| Loneliness (tuning) | 0.969 | 0.969 | 0.962 | 0.975 |
| Fireflies | 0.971 | 0.996 | 0.960 | 1.000 |
| Sadness and Sorrow | 0.864 | 0.948 | 0.843 | 0.946 |
| The Odyssey | 0.963 | 0.981 | 0.976 | 0.976 |
| 21 Guns | 0.945 | 0.973 | 0.922 | 0.988 |
| **Held-out, snitt** | **0.936** | **0.975** | **0.925** | **0.978** |

- Legato-regelen alene ga Sadness 0.864 → 0.838 (BP) og 0.843 → 0.819 (G). De nye
  vektene tok igjen dette og mer.
- Note-F1 er uendret, bortsett fra Fireflies med gitarmodellen: 0.936 → 0.939.

## 3. Gjenkjenning av stemming og capo

**Metode.** `guessInstrument` (`guitar/fingering`) prøver alle 6-strengs stemminger i
forhåndsvalgene med capo 0–7, og rangerer dem etter kostnaden for beste fingersetting av
tonehøydene. Et stykke ligger naturlig i sin egen stemming: lite håndflytting og åpne
strenger.

Alternativer som gir samme åpne strenger (Full step down med capo 2 = standard uten capo)
avgjøres av en prior. Den legger til 0.1 per note for andre stemminger enn standard. Med
`fl_bench --guess-instrument` gir alle verdier fra 0.02 til 0.15 riktig svar på begge
tuningsangene (Drop D med capo 2, og standard med capo 5). Jeg valgte midten, 0.1, uten
capo-straff.

**Resultat.** Høyest rangert er riktig stemming **og** riktig capo på alle tolv kjøringene
(seks sanger × to modeller), også held-out: Fireflies (capo 3), Sadness (0), Odyssey (0) og
21 Guns (capo 5). Testen `held-out benchmark songs keep their scores` vokter dette.

**Forbehold.**

- Seks sanger er lite. Fem av dem bruker standardstemming.
- Når analysen kjøres med feil stemming, kan toner under den laveste strengen bli borte
  (dekodingen begrenses til instrumentets omfang). Etter at du har valgt en lavere stemming,
  bør du analysere på nytt.

I GUI-en: **Instrument › Detect Tuning & Capo…** viser de fem beste forslagene. Når du velger
ett, settes stemming og capo i ett angre-steg, og tabben fingersettes på nytt med de samme
tonehøydene.

## 4. Konfidens fra gjentakelser

**Metode.** `tab/repetition` sammenligner takter som mengder av (tone, 16-delsposisjon), med
én 16-del slingring. Takter med Jaccard-likhet ≥ 0.5 regnes som gjentakelser. En notes støtte
er andelen av taktens gjentakelser som har samme tone på samme sted.

**Funn** (andel riktige noter etter støtte; minst to gjentakelser):

| | ingen støtte | full støtte | uten gjentakelser |
|---|---|---|---|
| BP held-out | 0.43 | 0.88 | 0.78 |
| G held-out | 0.56 | 0.98 | 0.93 |

Signalet er tydelig, men gjelder få noter (rundt 20 per sett). Å heve konfidensen for noter
med god støtte gjorde AUC dårligere. Derfor brukes støtten bare til å **senke** konfidensen:
−0.2 × (1 − 2·støtte) når støtten er under 0.5. Vekten 0.2 ga best AUC på tuningsangene.

**Resultat** (AUC for konfidens, riktige mot gale noter):

| | før | etter |
|---|---|---|
| BP held-out | 0.815 | 0.823 |
| G held-out | 0.811 | 0.812 |

Beste F1 med konfidensfilter øker med 0.001–0.003. Det er en liten, men ærlig gevinst, og
ingen sang blir dårligere. En mer lovende bruk er å foreslå toner som mangler i én
gjentakelse, men finnes i alle de andre. Det er ikke gjort.

## 5. Opptak og live-noter

- **File › Record…** (Ctrl+Shift+N, eller knappen i verktøylinja) åpner opptaksvinduet. Det
  har valg av inngang og kanal (blandet, inngang 1 eller inngang 2 på et lydkort), nivåmåler
  med klippevarsel, og en live-tab som ruller med de siste 10 sekundene.
- **Live-analysen er Basic Pitch.** `BasicPitchModel::appendWindows` kjører modellens vanlige
  vinduer så snart opptaket fyller dem. Testen viser at aktiveringene blir de samme som i den
  vanlige analysen (største avvik under 1e-4). Det nyeste, ufullstendige vinduet kjøres
  foreløpig fire ganger i sekundet, så en spilt tone vises innen et halvt sekund (testet).
  Noter eldre enn 8 s fryses, slik at hver oppdatering tar like kort tid uansett hvor langt
  opptaket er.
- **Gitarmodellen kan ikke kjøres live.** Den bruker 10 s-vinduer og rundt 35 s per minutt.
  Den brukes i stedet når du trykker **Use Take**. Da lagres opptaket som WAV i
  `Documents/FretLogic/Recordings`, et nytt prosjekt med samme instrument og innstillinger
  opprettes, og den vanlige analysen kjører med valgt notemodell.
- Lydinngangen bruker miniaudio (WASAPI), som allerede var med for avspilling. Qt Multimedia
  trengs ikke.
- Røyktest: `FretLogic.exe --smoke-record shot.png --smoke-log log.txt` tok opp 3.0 s fra
  den innebygde mikrofonen (48 kHz). Det ga ingen feil, og live-tabben viste en tone.

## 6. Hva som gjenstår

- Legato på The Odyssey og 21 Guns, der kandidatsøket ikke finner fasitens legato-noter.
- Slides: Sadness har 18 og 21 Guns 19 i fasiten. Regelen for slides er ikke endret.
- Gjentakelser: foreslå manglende toner, ikke bare senke konfidensen.
- Stemming: analyser på nytt automatisk når den foreslåtte stemmingen har lavere omfang.
- Live: vis takt og rytme mens du spiller (i dag vises bare tid), og eventuelt en
  innteller eller metronom ved opptak.
