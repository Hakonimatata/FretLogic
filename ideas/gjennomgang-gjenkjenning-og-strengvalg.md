# Gjennomgang: tonegjenkjenning og strengvalg (3. desember 2026)

Leser: Håkon, og AI-agenten som skal gjøre neste runde. Alt under er lest ut av koden og målt
med `fl_bench` på de seks benchmarksangene. Ingenting er endret i koden.

## 1. Slik virker det i dag

```
lyd ─▶ Basic Pitch (standard) eller gitarmodellen (valg) ─▶ rånoter
    ─▶ note_cleanup (re-onsets, overtoner, noter uten onset, splitting ved re-pluck)
    ─▶ techniques (hammer-on/pull-off/slide) ─▶ dynamics ─▶ puls/takt ─▶ kvantisering
    ─▶ optimizeFingering: Viterbi over (streng/bånd-kombinasjon × håndposisjon) per hendelse
```

Fingersettingen (`src/guitar/fingering.cpp`) minimerer en sum av statiske kostnader per hendelse
(strekk, fingre, høyde på halsen, bonus for løse strenger, mål-posisjon) og overgangskostnader
mellom hendelser (håndflytting i mm × hastverk, posisjonsbytte, strenghopp, klingende streng som
kuttes, legato som bytter streng). «Easiest to play» er standardvektene; de ble valgt med
`--fingering-sweep` på Army Dreamers og Loneliness i runde 4.

## 2. Hvorfor strengvalget blir rart i appen

Benchmarken viser 95–98 % riktig streng/bånd. Da er det ikke selve Viterbi-søket som gir de rare
resultatene i appen, men hva det får inn og hvordan kostnadene er bygget. Rangert etter hvor
sannsynlig det er at nettopp dette er det du ser:

### 2.1 Skjulte noter er med i fingersettingen

`optimize()` i `src/app/editing.cpp` kjører `optimizeFingering(p.notes, …)` på **alle** notene,
også de under konfidensfilteret. Filteret (`isVisible`) skjuler bare noter for visning, avspilling
og eksport, og `setMinConfidence` kjører ingen ny fingersetting.

Konsekvens: en falsk, usynlig note (ofte en oktav over bassen, eller en overtone) tvinger hånda
et sted, og de synlige notene rundt velger streng ut fra den. Du ser et hopp uten å se årsaken.

Omfang på benchmark (Basic Pitch): 14–25 noter per sang har konfidens under 0,4, og over
halvparten av dem er falske (Army Dreamers 8 av 14, Loneliness 13 av 24, Sadness 13 av 20,
21 Guns 18 av 25).

Omvei i dag: **Delete hidden notes** kjører fingersettingen på nytt uten dem.

Forslag: fingersett bare synlige noter (eller vekt kostnadene til skjulte noter med konfidensen),
og kjør ny fingersetting når konfidens-slideren slippes.

### 2.2 Høydestraffen betales per hendelse, ikke per posisjon

`height = 0.6` per bånd over bånd 1 legges på **hver** hendelse. En passasje i 5. posisjon koster
2,4 per note, mens et posisjonsbytte koster 0,5 og flytting rundt 1 per bånd. Da lønner det seg
å rømme ned til åpen posisjon mellom notene, og å bruke en løs streng midt i en melodi som ellers
ligger i 5. posisjon.

Det er akkurat det som står igjen av feil på benchmark: i Sadness and Sorrow er alle 10
posisjonsfeil «løs streng i stedet for bånd 5 på strengen under» (E4 som 1:0 i stedet for 2:5,
G4 som 1:3 i stedet for 2:8), i Loneliness 7 av 7, i Army Dreamers 5 av 7. Motsatt vei i 21 Guns:
der velges 6:5 i stedet for løs A-streng fordi hånda alt står i 5. posisjon.

Forslag: la høyden koste én gang per *opphold* i en posisjon (ved inngang, eller per sekund), ikke
per note. Legg til en egen straff for å blande en løs streng inn i en melodilinje som ellers
ligger høyt (klangforskjell og demping er grunnen gitarister unngår det). Bonusen for løse
strenger bør gjelde bass og akkordgrunn, ikke melodien.

### 2.3 Klingende-konflikt bygger på modellens varigheter

`ringingConflict = 0.4` straffer at en streng som «fortsatt klinger» (etter `endTick`) brukes
igjen. `endTick` kommer fra Basic Pitchs offset, som er upresis for gitar: en bass som ringer
lenge blokkerer strengen sin, en for kort offset frigir den for tidlig. Modellmålingen viste
dette direkte: samme noter, samme Viterbi, men streng/bånd 0,962 → 0,927 når varighetene fra
gitarmodellen ble med (`ideas/takmaling-resultat.md`, punkt 4).

Forslag: mål om strengen faktisk klinger ved neste anslag med `harmonicEnergy` (finnes i
`techniques.cpp`) i stedet for å stole på offset, eller skaler straffen med hvor sikker offseten
er. Skill mellom «let ring»-noter og noter med klar slutt.

### 2.4 Fallback for «uspillbare» akkorder kan legge to noter på samme streng

Når `chordCandidates` ikke finner en spillbar kombinasjon (flere enn 4 fingre uten barré, strekk
over `maxSpan`, flere noter enn strenger), lages én tilstand med kostnad 50 der hver note får sitt
**laveste bånd uavhengig av de andre** (`statesFor`, linje 107–131). To noter kan da havne på
samme streng (E4 → 1:0 og A4 → 1:5), og bånd/strenger ser tilfeldige ut. Dette utløses lettest
av en falsk ekstranote i en akkord, som punkt 2.1.

Forslag: fjern i stedet den minst sikre noten fra akkorden til den blir spillbar, og marker den
med lav konfidens. Eller la fallbacken i det minste kreve unike strenger.

### 2.5 Håndposisjonen for enkeltnoter er fri, og høyden regnes fra pekefingeren

For en enkelt note på bånd 5 enumereres håndposisjoner 2–5 (pekefinger til lillefinger). Høyde
regnes fra pekefingeren, så «spill bånd 5 med lillefingeren» koster 0,6 mot 2,4 med pekefingeren.
Optimereren «velger» altså alltid fingeren som gir lavest høyde, og håndflyttingen regnes mellom
disse fiktive posisjonene. Det gjør avstandsmodellen inkonsistent og gjør at reelle hopp ser små ut.

Forslag: regn høyde fra midten av grepet eller fra båndet som faktisk spilles, og la finger-
valget koste noe (lillefinger på strekk er ikke gratis).

### 2.6 Nesten ingen straff for strenghopp i melodi

`stringJump = 0.05` per streng. En melodi som går trinnvis kan hoppe mellom streng 1 og 4 nesten
gratis, så lenge båndene er lave. Litteraturen og gitarister holder trinnvise melodier på samme
eller nabostrengen. Det eneste som binder noter til samme streng i dag er legato-flagget.

Forslag: en «melodilinje»-kostnad: påfølgende noter med lite intervall og kort tid mellom
foretrekker samme eller nabostreng. Skill melodi fra bass (tommel) etter tonehøyde og stemme.

### 2.7 Feil capo eller stemming flytter alt opp på halsen

Hvis sangen er spilt med capo 5 og prosjektet står på capo 0, ligger hele taben 5 bånd for høyt
og alle kombinasjonene blir rare. **Instrument › Detect Tuning & Capo…** treffer riktig på alle
12 kjøringer på benchmark, men kjøres ikke automatisk.

Forslag: kjør gjetningen etter analysen, og tilby å bytte når forslaget vinner klart.

### 2.8 Vektene er valgt på to sanger, for hånd

Alle vektene i «Easiest» er valgt med et grid-sweep på to tuningsanger. Det er lite data, og
sweep-grid’et dekker bare fire av vektene. Det finnes titusener av menneskeskrevne tabs
(DadaGP: 26 181 filer) som kan brukes til å *lære* vektene uten GPU: finn vektene som gjør
fasitens tab til Viterbi-optimum (strukturert perceptron / max-margin, standard for lineære
kostnadsmodeller). Da får hver stil sine vekter, og «Easiest» får en reell betydning.

## 3. Gjenkjenningen (noter)

- Det største løftet er alt målt: gitarmodellen (xavriley / GAPS) gir +9,8 F1 på held-out
  (`ideas/takmaling-resultat.md`). Den er fortsatt et *valg* (`NoteModel::BasicPitch` er
  standard i `project.h`). Så lenge Basic Pitch er standard, kjører hverdagsbruken på den svakeste
  modellen. Gjør gitarmodellen til standard, med Basic Pitch som fallback når ONNX-filen mangler.
- Resterende feil med Basic Pitch er **falske ekstranoter**, ikke manglende: Loneliness P 0,756
  / R 0,891, Sadness P 0,702 / R 0,857, 21 Guns P 0,782 / R 0,763. Det er oktaven av en ringende
  bass og re-onsets. Reglene i `note_cleanup.cpp` er tunet på to sanger og har 8 terskler som
  samvirker; flere regler gir lite nå (planen i `bedre-tab-gjenkjenning.md` sier det samme).
- Med gitarmodellen blir takt/tempo litt dårligere fordi tempotrackeren får konstant onset-styrke
  0,9 (punkt 3 i modellmålingen). Bruk spektral-fluks-anslaget (`attackStrength`) eller
  gitarmodellens onset-rull som styrke i stedet.
- Gitarmodellen gir ingen velocity (GAPS mangler det). Vår lydmålte dynamikk må beholdes. Det
  finnes et nytt arbeid på nettopp velocity for gitartranskripsjon (se kilder), verdt å lese før
  man eventuelt trener selv.
- Legato-rekall er lav på to held-out-sanger fordi kandidatsøket krever at forrige note slutter
  ved anslaget. Slides (Sadness 18, 21 Guns 19 i fasiten) er uløst.

## 4. Hva forskningen sier

### Fingersetting / streng fra MIDI

- HMM/Viterbi med håndformer som tilstander er standardmetoden (Hori & Sagayama). Deres
  **minimax-/Lᵖ-Viterbi** minimerer den *verste* overgangen i stedet for summen, og gir
  jevnere fingersetting uten ett umulig hopp. Billig å prøve i vår kode: bytt `+` med `max`
  (eller en p-norm) i overgangsleddet.
- Nyere systemer legger samme vekter som oss, men posisjonsbyttet veier typisk dobbelt så mye
  som strengbytte, og høyde er en liten faktor (arXiv 2407.09052; FretPath for MuseScore).
- **Fretting-Transformer** (2025) og **MIDI-to-Tab via masked language modeling** (2024) lærer
  tab fra DadaGP. Fretting-Transformer vinner spillbarhet mot Guitar Pro og A*, men kun standard-
  stemming uten capo. Konklusjonen i planen står: behold Viterbi, men *lær vektene* fra samme data.
- Spillbarhetsbevisst diffusjonsmodell lyd→tab (arXiv 2608.30854) har kode og vekter publisert.
  Mulig referansepunkt, ikke noe å bytte til.

### Streng fra lyd

- Inharmonisitet (Barbancho m.fl.; Hjerrild & Christensen, WASPAA 2019) skiller streng på
  enkeltnoter med rundt 1,5 % feil, uten trening. Krever at én bånd per streng måles på
  brukerens gitar (kan gjøres ved opptak). I vårt opplegg blir det en emisjonskostnad i Viterbi.
- Lærte spektraltrekk: Abeßer (2013) F 0,90 på elgitar; Fretiq (2026) gjør det i nettleser med
  håndlagde trekk og rapporterer på fri spilling. Mennesker klarer det ikke (F 0,16), så dette er
  reelt tilleggsbevis, ikke noe en gitarist ville sett.
- TabCNN (ISMIR 2019) og oppfølgere (arXiv 2204.08094: spillbarhet + parvis sannsynlighet som
  etterbehandling) estimerer streng direkte fra CQT, trent på GuitarSet. guitab, som alt er målt,
  er i denne familien og hadde best streng/bånd rått (0,995 på Sadness).

### Mønstre og skjulte noter (din tilleggsspørsmål)

Det er lite litteratur på akkurat «finn noten som er skjult under bassen», men metodene finnes:

1. **Piece-spesifikke gjentakelsesmodeller** (Nakamura m.fl., arXiv 1908.06969): bygg en
   modell av stykket selv (takter som gjentas) og bruk den som prior. Vi har alt
   `tab/repetition` som senker konfidens. Neste steg er å *foreslå* noten som finnes i alle
   andre gjentakelser av takten, og verifisere den i lyden.
2. **Musikalsk språkmodell som prior** (RNN-LM, Sigtia m.fl.; hybrid RNN): +3 F på piano. For
   gitar: joint transkripsjon av lead/bass/komp med egne språkmodeller per stemme
   (Shibata/Nakamura, ICASSP 2019). Fingerspill er nesten alltid *bass + melodi + mellomstemme*,
   og hver stemme er lett å modellere for seg.
3. **Masked language modeling på tab** (MIDI-to-Tab, arXiv 2408.05024): en modell trent på
   DadaGP til å fylle inn maskerte toner. Det er bokstavelig talt «gjett den skjulte noten».
4. **Akkordform som prior**: når hånda står i et grep, er en savnet mellomstemme nesten alltid en
   streng i grepet som ikke er brukt ennå. Viterbi-tilstanden vet hvilke strenger som er ledige.
5. **Betinget terskel (hypotese → verifikasjon)**: la mønsteret foreslå (tonehøyde, tidspunkt),
   og godta noten med *lavere* terskel enn normalt hvis lyden støtter den: Goertzel-energi på
   harmoniske rett etter anslaget (`harmonicEnergy`), onset-aktivering under normal terskel,
   og ingen overtone-forklaring. Den eksperimentelle «soft notes»-passen gjør halve jobben alt,
   men uten mønsterprior; den tapte fordi den godtok alt svakt. Med prior blir den presis.
6. **Korrelerte par**: i fingerspill følger bass og melodi faste par på slagene (tommel +
   finger). Tell (bass, melodi)-par i stykket; en melodinote på slaget uten bass, der paret
   ellers alltid forekommer, gir en kandidat. Samme for arpeggio-mønstre (p-i-m-a, Travis).

Rekkefølgen jeg ville gått i: 1 og 5 først (alt finnes i C++, ingen trening), så 6 og 4, og 3
bare om de første ikke gir nok.

## 5. Målbart neste steg

Før noe endres i fingersettingen trengs en måling som ser det du ser:

- `--confidence-csv` viser bare *matchede* noters posisjon. Legg til en «rar»-måling: antall
  håndposisjonshopp > 4 bånd innen 0,3 s, antall løse strenger inne i en passasje over bånd 4,
  antall fallback-tilstander, antall hendelser med to noter på samme streng.
- Kjør den med og uten skjulte noter, og med gitarmodellen. Da vises om 2.1 er hovedårsaken.

## 6. Forslag til prompts

Kopier én om gangen. Hver er avgrenset nok til én økt og har et stoppkriterium.

**A. Skjulte noter ut av fingersettingen (rask gevinst)**
> Fingersettingen (`optimize` i `src/app/editing.cpp`) kjører på alle noter, også de under
> konfidensfilteret. Endre slik at bare synlige noter fingersettes (skjulte noter får posisjon
> etterpå uten å påvirke de synlige), og kjør ny fingersetting når konfidens-slideren slippes.
> Mål streng/bånd på alle seks benchmarksanger før og etter med `fl_bench`, både med
> `--min-confidence 0.4` (legg til flagget om det mangler) og uten. Ikke endre vekter.

**B. Rar-måling for fingersetting**
> Lag en diagnose i `fl_bench` (`--fingering-diag`) som teller: håndposisjonshopp over 4 bånd
> innen 0,3 s, løse strenger brukt midt i en passasje som ellers ligger over bånd 4, hendelser
> som havnet i fallback-tilstanden i `statesFor`, og hendelser med to noter på samme streng.
> Skriv ut per sang og totalt, og list de verste stedene med tidspunkt. Ikke endre algoritmen.

**C. Høyde per posisjon, ikke per note**
> I `src/guitar/fingering.cpp` betales `height` per hendelse, så en passasje i 5. posisjon
> koster 2,4 per note. Gjør om slik at høyden koster ved inngang til en posisjon (eller per
> sekund hånda står der), og legg til en straff for å blande en løs streng inn i en melodilinje
> som ellers ligger over bånd 4. Tune på Army Dreamers og Loneliness med `--fingering-sweep`,
> rapporter held-out-sangene separat. Målet er at de gjenværende feilene av typen «1:0 i stedet
> for 2:5» i Sadness and Sorrow forsvinner uten at noe annet går ned.

**D. Klingende streng fra lyd, ikke fra offset**
> `ringingConflict` bruker `endTick`, som kommer fra modellens offset. Bruk heller
> `harmonicEnergy` i `techniques.cpp` til å måle om strengens tone fortsatt klinger ved neste
> anslag, og la konflikten bare gjelde da. Sammenlign streng/bånd med Basic Pitch og
> gitarmodellen (`--note-model guitar`) på alle seks sanger. Gevinsten skal vises på
> gitarmodellen, der varighetene i dag koster 0,96 → 0,93.

**E. Spillbar fallback for akkorder**
> Når `chordCandidates` ikke finner en spillbar kombinasjon, legger fallbacken i `statesFor`
> hver note på sitt laveste bånd uavhengig av hverandre, og kan bruke samme streng to ganger.
> Endre til å fjerne den minst sikre noten (lavest konfidens) til akkorden blir spillbar, og
> gi den fjernede noten konfidens 0,1 i stedet for å plassere den vilkårlig. Legg til en
> enhetstest med en 5-noters akkord der dette før ga to noter på én streng.

**F. Lær vektene fra ekte tabs**
> Skriv et Python-skript i `research/` som leser Guitar Pro-filer fra DadaGP (sjekk lisensen
> først) og de seks referansene i `benchmark/`, og tilpasser `FingeringWeights` med strukturert
> perceptron slik at fasitens streng/bånd blir Viterbi-optimum oftest mulig. Bruk samme
> kostnadsfunksjon som C++ (port den eller kall `fl_bench --fingering-eval` med vekter fra fil).
> Rapporter streng/bånd på held-out før og etter. Ikke endre standardvektene før tallene er klare.

**G. Minimax-Viterbi som alternativ**
> Legg til en variant av Viterbi i `fingering.cpp` som minimerer den største overgangskostnaden
> i stedet for summen (Hori & Sagayamas minimax, eventuelt Lᵖ med p som parameter), bak et flagg.
> Mål streng/bånd og antall store hopp (fra prompt B) på alle sanger. Behold bare om det vinner
> på held-out.

**H. Gitarmodellen som standard**
> Gjør `NoteModel::Guitar` til standard når `resources/models/guitar_gaps.onnx` finnes, med
> Basic Pitch som fallback. Fiks samtidig tempotrackerens onset-styrke for gitarmodellen (bruk
> `attackStrength` eller modellens onset-rull i stedet for konstant 0,9), og mål taktstreker
> innen 80 ms på alle seks sanger. Oppdater `[benchmark]`-testen med de nye tallene.

**I. Skjulte noter fra gjentakelser (mønster → verifikasjon)**
> `tab/repetition` finner takter som gjentas. Lag et steg etter opprydningen som foreslår noter
> som finnes i alle andre gjentakelser av en takt men mangler i denne, og godtar dem bare når
> lyden støtter det: harmonisk energi (`harmonicEnergy`) rett etter forventet anslag over et
> gulv, Basic Pitch-aktivering over en lav terskel, og ingen forklaring som overtone. Mål
> note-F1 og presisjon separat på held-out. Målet er høyere rekall uten at presisjonen faller.

**J. Korrelerte bass/melodi-par**
> Fingerspill har faste par av bass og melodi på slagene. Tell parene (bassstreng, melodinote)
> per slag i stykket, finn slag der melodien finnes men bassen mangler (eller omvendt) der paret
> ellers alltid forekommer, og verifiser kandidaten i lyden som i prompt I. Rapporter hvor mange
> av fasitens savnede noter (`--diag`) dette finner på hver sang.

**K. Automatisk capo/stemming**
> Etter analysen: kjør `guessInstrument`. Hvis beste forslag har klart lavere kostnad per note
> enn dagens instrument (finn marginen på benchmark), vis en ikke-blokkerende melding med
> «Bruk capo N / stemming X» som setter instrumentet og fingersetter på nytt. Analyser på nytt
> automatisk når den nye stemmingen har lavere omfang.

## Kilder

- Hori & Sagayama, Minimax Viterbi for HMM-basert fingersetting; Lᵖ-Viterbi (SMC 2017):
  <http://smc2017.aalto.fi/media/materials/proceedings/SMC17_p386.pdf>
- From MIDI to rich tablatures (2024): <https://arxiv.org/html/2407.09052>
- FretPath (MuseScore-plugin, Viterbi over grep × håndposisjon): <https://github.com/mylegitches/fretpath>
- Fretting-Transformer (2025): <https://arxiv.org/html/2506.14223v1>
- MIDI-to-Tab via masked language modeling (2024): <https://arxiv.org/html/2408.05024v1>
- A Machine Learning Approach for MIDI to Guitar Tablature Conversion (2025): <https://arxiv.org/html/2510.10619v1>
- Playability-Aware Audio-to-Tablature via Diffusion Models: <https://arxiv.org/pdf/2608.30854>
- TART, modulært verktøy for teknikkbevisst lyd→tab: <https://arxiv.org/pdf/2609.11904>
- Velocity Prediction in Automatic Guitar Transcription: <https://arxiv.org/pdf/2606.24912>
- GAPS datasett og modell (xavriley): <https://arxiv.org/html/2408.08653>, <https://zenodo.org/records/17152440>
- Riley m.fl., High Resolution Guitar Transcription via Domain Adaptation: <https://www.semanticscholar.org/paper/7420ada97abf5b320648de3ea2eba141bdfb244d>
- Inharmonisitet for tab: <https://www.researchgate.net/publication/260691838_Inharmonicity-Based_Method_for_the_Automatic_Generation_of_Guitar_Tablature>;
  Hjerrild & Christensen (WASPAA 2019): <https://vbn.aau.dk/ws/portalfiles/portal/307980405/WASPAA19_paper.pdf>
- Fretiq, strengklassifisering med spektraltrekk (2026): <https://arxiv.org/pdf/2607.18303>
- TabCNN (ISMIR 2019): <https://archives.ismir.net/ismir2019/paper/000033.pdf>;
  spillbarhet og parvis sannsynlighet som etterbehandling: <https://arxiv.org/pdf/2204.08094>
- Nakamura m.fl., Bayesian piece-specific score models (gjentakelse som prior): <https://arxiv.org/pdf/1908.06969>
- RNN-språkmodell som prior for transkripsjon: <https://www.researchgate.net/publication/278677808>;
  hybrid RNN: <https://arxiv.org/pdf/1411.1623>
- Shibata/Nakamura, joint transkripsjon av lead, bass og komp med språkmodeller (ICASSP 2019):
  <https://eita-nakamura.github.io/articles/Shibata_etal_GuitarTranscription_ICASSP2019.pdf>
