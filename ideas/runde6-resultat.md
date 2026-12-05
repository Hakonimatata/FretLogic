# Description.md «Runde 5»: analyse ved syntese og raske gevinster (3. desember 2026)

Fila heter runde6 fordi [runde5-resultat.md](runde5-resultat.md) beskriver Description.md «Runde 4».

Tallene er fra `fl_bench` på de seks benchmark-sangene:

- **Tuningsanger:** Army Dreamers og Loneliness. Alle terskler og vekter er valgt på dem.
- **Held-out:** Fireflies, Sadness and Sorrow, The Odyssey og 21 Guns. Ingen terskel er
  valgt på dem, så tallene der er uavhengige målinger.
- **Forkortelser:** BP = Basic Pitch, G = gitarmodellen.
- **Kravet** (fra Description.md): minst 5 F1-poeng på held-out for å bli automatisk, ellers et forslag
  brukeren godkjenner.

## Kort oppsummert

| Punkt | Resultat |
|---|---|
| Analyse ved syntese | Bygget og målt (`analysis/resynth`, `fl_bench --resynth-csv`). Den skiller gale tab-noter fra riktige med AUC 0,70–0,77 alene, men den eksisterende konfidensen er bedre, og sammen med den gir den bare +0,4 F1-poeng. Som forslag ville den med G flagget mest riktige noter (bare 20–29 % av de flaggede er gale). **Ikke i appen.** |
| Strengvalg via syntese | Ikke mulig med dagens samples: GeneralUser-gitarene har én sample per tonehøyde, uansett streng. Åpen og grepet streng låter likt i syntesen. Det krever samples per streng (ROADMAP «Per-string guitar samples»). |
| Flere varianter (TTA) | ±1 halvtone og en halv modellramme forskjøvet. Signalet er sterkt, men overlapper med den kombinerte konfidensen: +0,1 (BP) og +0,6 (G) F1-poeng på held-out. Det koster 3× modelltid (med G 2–5 min ekstra per utdrag). **Ikke i appen**; finnes i `fl_bench --tta-csv`. |
| Kombinert konfidens | Logistisk regresjon på modellens konfidens, Basic Pitch-aktiveringer ved noten og repetisjonsstøtte. Held-out AUC: BP 0,84 → 0,87, G 0,82 → 0,90. **I appen** som notens konfidens: farger, filter og gjennomgang. Filteret er fortsatt av som standard (gevinsten er under kravet). |
| Gjennomgang note for note | **F3** / Shift+F3 hopper til neste/forrige tvilsomme eller vanskelige note og spiller opptaket og så taben rundt den. Ctrl+F3 sammenligner den valgte noten. |
| Underveis | Høyreklikk-dra markerer loop-område, venstreklikk scrubber. *Tuning & capo*-kortet står under *Transcription*. Alle gitarlydene er nivåjustert til samme lydstyrke (innen 0,4 dB). |

## 1. Analyse ved syntese

**Slik virker det** (`src/analysis/resynth.h`):

1. Hver note i taben spilles alene gjennom gitarstemmen (den samplede stålstrenggitaren) og blir
   en «lapp» i et halvtonespektrogram (4096-FFT ved 22,05 kHz, 20 ms hopp, MIDI 28–108). Lappen har
   grunntonen, overtonene og utklingingen slik gitaren spiller dem.
2. Opptaket forklares som summen av lappene, med én forsterkning per note. Forsterkningene tilpasses
   med multiplikative oppdateringer som minimerer KL-avviket (NMF med faste, tidsvarierende maler).
3. Per note rapporteres:
   - **relativ forsterkning** (mot medianen av tab-notene innen 5 s);
   - **forklart andel** (hvor mye av avviket i lappen noten fjerner);
   - **uforklart stigning** ved anslaget (en ny knipsing stiger, en tone som bare ringer videre gjør det ikke).
4. Kandidater til nye noter kommer fra Basic Pitch med løse terskler (onset 0,3, frame 0,2), minus det
   som allerede er i taben.

På syntetiske data virker det som tenkt (`test_round6`): en falsk note og en oktav-overtone får null
forsterkning, og en manglende note får full.

**På ekte opptak** (tab-noter, AUC for «riktig mot gal»):

| | BP tuning | G tuning | BP held-out | G held-out |
|---|---|---|---|---|
| Konfidens (før denne runden) | 0,84 | 0,75 | 0,84 | 0,82 |
| Relativ forsterkning alene | 0,77 | 0,70 | | |
| Kombinert uten syntese | 0,87 | 0,81 | 0,87 | 0,90 |
| Kombinert med syntese | 0,87 | 0,82 | 0,88 | 0,88 |

**Som fjerneforslag** (fjern tab-noter med relativ forsterkning under x og forklart andel under 0,05):

| x | G held-out: flagget | av dem gale | F1 hvis fjernet |
|---|---|---|---|
| 0,05 | 23 | 22 % | 0,920 → 0,912 |
| 0,10 | 38 | 29 % | 0,920 → 0,909 |
| 0,20 | 73 | 26 % | 0,920 → 0,895 |

Med BP er 70–77 % av de flaggede gale på held-out, men på tuning-sangene bare ca. 50 %, og F1 endres
under ett poeng. Ingen terskel valgt på tuning-sangene gir en gevinst.

**Kandidater til nye noter:** med G finnes det nesten ingen manglende noter å hente: 6 og 2 av
1500 kandidater på tuning-sangene. Med BP er 24 av 29 riktige kandidater på Army Dreamers en ny
knipsing av en tone som allerede ringer. Spekteret kan ikke skille det fra at tonen ringer videre,
og heller ikke stigningsmålet klarte det (AUC 0,50).

**Hvorfor det ikke holdt:**

- Klangen til GM-gitaren er ikke klangen i opptaket. Overtonebalansen er annerledes, så modellen bruker
  falske noter til å forklare overtoneenergi (harmoniske kandidater fikk høyere forsterkning enn de riktige).
- Ekte noter ringer ulikt lenge (demping, legato).
- Svake indre stemmer i akkorder blir maskert av sterkere noter.

Neste steg hvis det skal prøves igjen: tilpass malene til opptaket (lær én klangprofil per
streng/register fra de sikre notene først), eller bruk samples per streng.

## 2. Flere varianter med stemming (TTA)

Opptaket analyseres på nytt i tre varianter:

- forskjøvet en halvtone ned (resamplet, så tempoet endres med 2^(1/12) samtidig);
- forskjøvet en halvtone opp;
- forsinket en halv Basic Pitch-ramme (5,8 ms), som gir en annen rammeinndeling.

Notene mappes tilbake. En tab-note som finnes igjen i en variant (samme tonehøyde, innen 60 ms) får en stemme.

±5 % tempo alene krever tidsstrekking, og artefaktene fra den har modellene ikke sett. Derfor er
rammeforskyvningen brukt i stedet.

Tab-noter etter antall stemmer 0/1/2/3, med andelen riktige:

| | 0 | 1 | 2 | 3 |
|---|---|---|---|---|
| BP tuning | 9 (33 %) | 14 (29 %) | 33 (73 %) | 621 (86 %) |
| G tuning | 0 | 27 (30 %) | 49 (86 %) | 591 (97 %) |

| BP held-out | 17 (29 %) | 38 (32 %) | 88 (51 %) | 857 (86 %) |
| G held-out | 2 (50 %) | 31 (29 %) | 88 (83 %) | 794 (96 %) |

Logistisk regresjon på [kombinert konfidens, stemmer], valgt på tuning-sangene:

| | AUC held-out | F1 med filter, held-out |
|---|---|---|
| BP, kombinert konfidens | 0,869 | 0,839 |
| BP, + stemmer | 0,870 | 0,840 |
| G, kombinert konfidens | 0,897 | 0,918 |
| G, + stemmer | 0,901 | 0,926 |

Stemmene gir +0,1 F1-poeng med BP og +0,8 med G (mot 0,920 uten filter: +0,6). Det er langt under 5 poeng,
og det koster tre ekstra modellkjøringer. Med G betyr det 130–325 s ekstra per utdrag på ca. ett minutt.

Notene som alle tre variantene finner, men som taben mangler: 0–3 per sang, og nesten ingen av dem er
riktige. Varianter gir altså ikke flere noter.

## 3. Kombinert konfidens

`src/analysis/confidence_model.h`: logistisk regresjon, én per notemodell, trent på tab-notene i
tuning-sangene. Inndata:

- modellens konfidens etter repetisjonsjusteringen;
- Basic Pitch onset-aktivering (maks innen ±2 rammer) og note-aktivering (snitt de første 100 ms)
  ved noten. Basic Pitch kjører også ved siden av G;
- repetisjonsstøtte (andelen like takter som har noten; 0,5 uten bevis).

G-modellens egne aktiveringer (onset/frame-rull) ble prøvd, men ga ikke noe ekstra på held-out
(AUC 0,900 mot 0,897), og syntesemålene heller ikke. Begge er utelatt.

| | AUC før | AUC etter | F1 uten filter | F1 med filter (terskel fra tuning) |
|---|---|---|---|---|
| BP held-out | 0,84 | 0,87 | 0,817 | 0,843 (terskel 0,52; gammel konfidens: 0,819) |
| G held-out | 0,82 | 0,90 | 0,920 | 0,918 (terskel 0,72) |

Kontrollert gjennom den ekte koden (`fl_bench --min-confidence`): uten filter er F1 identisk med før på
alle seks sangene. Med filteret: BP Fireflies 0,899 → 0,914, Sadness 0,772 → 0,826, Odyssey 0,824 → 0,850,
21 Guns 0,772 → 0,782.

**Avgjørelse:** med BP gir filteret +2,6 F1-poeng og med G ingenting. Det er under 5 poeng, så
standardfilteret forblir av. Konfidensen er nå en sannsynlighet for at noten er riktig, og den rangerer
klart bedre. Det er den fargene og gjennomgangen bruker. En note under 0,7 regnes som tvilsom.

## 4. Gjennomgang note for note

- **F3:** velger neste tvilsomme (konfidens under 0,7) eller vanskelige note etter den valgte noten
  (eller spillehodet), og spiller opptaket fra 0,35 s før noten, så taben over samme strekning. Deretter
  går avspillingen tilbake til modusen og loopen du hadde. Statuslinja sier hvilken note det er og hvorfor
  den er med («doubtful (43 % sure)», «hard to play»).
- **Shift+F3** går bakover, og **Ctrl+F3** sammenligner den valgte noten.
- **Mellomrom** avbryter.
- Del fjerner noten, og F3 går videre.

## 5. Underveis

- **Mus i bølgeformen:** venstreknappen scrubber overalt (klikk eller dra), og klipphoder og kanter
  flytter og trimmer fortsatt. Høyreknapp-dra markerer loop-området, og et høyreklikk uten å dra åpner menyen.
- **Tuning & capo:** kortet står under *Transcription*. Det har en forklaring som endrer seg før og etter
  analysen. Knappen heter *Suggest Tuning & Capo…* og er aktiv først når det finnes noter.
- **Gitarlydene:** alle stemmene var opptil 7,8 dB fra hverandre (nylon, jazz og clean sampled var
  sterkest, synth-stemmene svakest). `voiceLoudnessDb` måler en referansefrase (enkeltnoter over halsen og
  strummede akkorder) K-vektet med portstyrt snitt, som LUFS. Hver stemme i katalogen har nå en
  nivåjustering som gir ca. −22 dB. Målt spredning etterpå: 0,4 dB. `test_sound` krever under 1 dB.

## Nye kommandoer i fl_bench

```sh
sh tools/bench.sh --resynth-csv r.csv                 # syntese: per tab-note og kandidat
sh tools/bench.sh --resynth --rs-remove 0.1,0.05      # bruk den (--rs-add, --rs-onset, --rs-frame)
sh tools/bench.sh --tta-csv t.csv                     # stemmer fra variantene (--tta: sammendrag)
```
