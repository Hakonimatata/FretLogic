# Ferdigtrente gitarmodeller mot dagens analyse: resultat

Runde 3, punkt 6. Målt 3. desember 2026. Alt eksperimentelt ligger i
[research/model_eval/](../research/model_eval/). Vekter og datasett ligger i de gitignorerte
mappene `_weights/`, `_data/` og `_ext/`, resultatene i `_out/`.

Alle tall er fra `fl_bench`, altså samme `scoreTab` som appens benchmark. Notene fra
modellene leses inn med det nye flagget `--notes`. Programmets standardoppførsel er ikke
endret.

## 1. Anbefaling

**Bytt notemodell til xavriley sin gitarmodell (guitar-gaps), som et valg i
analyseinnstillingene, på «quant»-nivå.** Det betyr modellens noter, uten
Basic Pitch-oppryddingen, men med teknikker, dynamikk, tempo, kvantisering og vår
fingersetting.

Tommelfingerregelen var minst 5 F1-poeng bedre på sanger reglene ikke er tunet på. Det
klarer modellen med god margin:

| Held-out-snitt (4 sanger, 940 referansenoter) | F1 | Mot i dag |
|---|---|---|
| Basic Pitch, hele kjeden (i dag) | 0.817 | |
| **xavriley, quant** | **0.915** | **+9.8** |
| xavriley, rå noter (ingen kvantisering) | 0.883 | +6.6 |
| guitab, quant | 0.887 | +7.0 |

Modellen er bedre på alle fire held-out-sangene:

| Sang | xavriley quant | I dag | Forskjell |
|---|---|---|---|
| The Odyssey | 0.953 | 0.824 | +12.9 |
| Sadness and Sorrow | 0.900 | 0.772 | +12.8 |
| 21 Guns | 0.872 | 0.772 | +10.0 |
| Fireflies | 0.936 | 0.899 | +3.7 |

På de to sangene reglene er tunet på, er den også bedre: Army Dreamers 0.942 mot 0.863, og
Loneliness 0.919 mot 0.818. Der har vi en hjemmebanefordel, og modellen vinner likevel.

**Det sterkeste uavhengige beviset er GuitarSet.** Basic Pitch er trent på GuitarSet.
xavriley-modellen har aldri sett GuitarSet. Likevel gir xavriley pooled note-F1 0.915, mot
0.845 for Basic Pitch.

**Gevinsten kommer fra modellen, ikke fra nivået.** Som kontroll kjørte jeg Basic Pitch på
samme quant-nivå, altså uten oppryddingsregler. Det ga 0.743, bare +2.2 over Basic Pitch
rå. Hele oppryddingen vår er verdt rundt 7 poeng for Basic Pitch. xavriley trenger den
ikke, og blir faktisk dårligere med den (full: 0.866).

**Hvorfor xavriley og ikke guitab:**

- guitab er også over terskelen (quant +7.0), men 2.8 poeng svakere enn xavriley.
- guitab-vektene er CC BY-NC-SA. Det er greit for personlig bruk, men ShareAlike og
  NonCommercial binder mer enn MIT, som xavriley har.
- guitab kjenner bare standardstemming. På Army Dreamers (Drop D) gir den ingen posisjoner.
- guitab er trent på GuitarSet. Det gjør GuitarSet-tallet dens mindre verdt.
- guitab har to fordeler:
  - Den er 3× raskere og 4× mindre (21 MB ONNX, allerede publisert).
  - Dens egen streng/bånd-gjetning er best, se punkt 2c. Fingersettingen vår er likevel
    like god eller bedre på tre av fire sanger.

**Det som taler imot:**

1. **Størrelse:** Modellfilen er 99 MB (fp32 .pth), mot 225 kB for Basic Pitch. I fp16 blir
   den omtrent 50 MB.
2. **Hastighet:**
   - 48 s CPU for 63.5 s lyd, i PyTorch med 4 tråder, alene på maskinen. Det er omtrent
     0.76× sanntid.
   - Basic Pitch bruker 1.6 s for det samme, så xavriley er omtrent 30× tregere.
   - En 4-minutters sang tar rundt 3 minutter.
3. **Taktstreker og tempo blir litt dårligere på noen sanger:**
   - 21 Guns: 14/19 taktstreker innen 80 ms, mot 16/19 i dag.
   - Sadness and Sorrow: 14/17 mot 15/17.
   - Loneliness: 19/26 mot 22/26.
   - Fireflies blir bedre: 21/21 mot 19/21.
   - Trolig årsak: tempotrackeren får en konstant onset-styrke (0.9) i stedet for
     Basic Pitch sin onset-aktivering.
4. **Streng/bånd på quant-nivå er lavere enn på rå-nivå** (0.927 mot 0.962). Det er samme
   noter og samme Viterbi, men hele kjeden bruker notevarighetene i kostnaden for
   klingende konflikter. Modellens varigheter ser ut til å straffes der. Dette må fikses
   ved integrering, ellers taper vi noe av gevinsten i selve taben.
5. **Ingen dynamikk fra modellen:** Velocity er nesten konstant (0.78–0.79), så vår egen
   lydmålte dynamikk fra runde 3 må beholdes.
6. **Lite datagrunnlag:** fire utdrag på rundt ett minutt hver. Støyen er grovt ±2–3 poeng
   per sang. Konklusjonen holder fordi modellen vinner på alle seks sangene og på
   GuitarSet, men størrelsen på gevinsten er usikker.
7. **Mulig domenefordel:** GAPS er klassisk gitar. The Odyssey (nylon) er sangen modellen
   vinner mest på. Fireflies (stålstreng, pop) har minst gevinst.

## 2. Tabeller

### a) Benchmark: modell × sang × nivå

Nivåene:

- **raw:** notene rett fra modellen (Basic Pitch: dekoderens noter). Ingen opprydding.
  Onsets innen 35 ms regnes som én hendelse. Posisjoner kommer fra modellen hvis den har
  dem, ellers fra vår fingersetting.
- **quant:** ingen oppryddingsregler, men teknikker, tempo, kvantisering og vår
  fingersetting.
- **full:** hele dagens kjede, inkludert Basic Pitch-oppryddingen.
- **guitab+viterbi:** guitab sine noter med posisjonene fjernet, fingersatt av oss.

Andre kolonner:

- **str/bånd:** andelen matchede noter som har samme streng og bånd som referansen.
- **takt:** referansens taktstreker innen 80 ms. Det finnes bare der det lages en
  takttidslinje.

| Sang | Modell / nivå | P | R | F1 | str/bånd | takt |
|---|---|---|---|---|---|---|
| fireflies | basic_pitch raw | 0.647 | 0.970 | 0.776 | 0.997 | |
| | basic_pitch quant | 0.662 | 0.973 | 0.788 | 0.997 | 19/21 |
| | **basic_pitch full (i dag)** | 0.877 | 0.923 | **0.899** | 0.971 | 19/21 |
| | xavriley raw | 0.952 | 0.920 | 0.936 | 1.000 | |
| | **xavriley quant** | 0.952 | 0.920 | **0.936** | 0.960 | 21/21 |
| | xavriley full | 0.914 | 0.927 | 0.921 | 0.957 | 19/21 |
| | guitab raw | 0.882 | 0.947 | 0.913 | 0.975 | |
| | guitab quant | 0.887 | 0.947 | 0.916 | 0.972 | 21/21 |
| | guitab full | 0.976 | 0.823 | 0.893 | 0.939 | 21/21 |
| | guitab+viterbi raw | 0.882 | 0.947 | 0.913 | 0.993 | |
| sadness_and_sorrow | basic_pitch raw | 0.521 | 0.839 | 0.643 | 0.866 | |
| | basic_pitch quant | 0.567 | 0.897 | 0.694 | 0.830 | 15/17 |
| | **basic_pitch full (i dag)** | 0.702 | 0.857 | **0.772** | 0.864 | 15/17 |
| | xavriley raw | 0.814 | 0.825 | 0.820 | 0.897 | |
| | **xavriley quant** | 0.894 | 0.906 | **0.900** | 0.842 | 14/17 |
| | xavriley full | 0.810 | 0.897 | 0.851 | 0.815 | 16/17 |
| | guitab raw | 0.753 | 0.901 | 0.820 | 0.995 | |
| | guitab quant | 0.832 | 0.933 | 0.879 | 0.851 | 14/17 |
| | guitab full | 0.950 | 0.861 | 0.904 | 0.906 | 12/17 |
| | guitab+viterbi raw | 0.753 | 0.901 | 0.820 | 0.945 | |
| the_odyssey | basic_pitch raw | 0.640 | 0.915 | 0.753 | 0.950 | |
| | basic_pitch quant | 0.647 | 0.915 | 0.758 | 0.950 | 29/32 |
| | **basic_pitch full (i dag)** | 0.818 | 0.831 | **0.824** | 0.963 | 29/32 |
| | xavriley raw | 0.952 | 0.908 | 0.929 | 0.992 | |
| | **xavriley quant** | 0.976 | 0.931 | **0.953** | 0.983 | 28/32 |
| | xavriley full | 0.784 | 0.923 | 0.848 | 0.950 | 28/32 |
| | guitab raw | 0.898 | 0.877 | 0.887 | 0.974 | |
| | guitab quant | 0.913 | 0.885 | 0.898 | 0.974 | 28/32 |
| | guitab full | 0.897 | 0.800 | 0.846 | 0.971 | 27/32 |
| | guitab+viterbi raw | 0.898 | 0.877 | 0.887 | 0.991 | |
| twenty_one_guns | basic_pitch raw | 0.624 | 0.826 | 0.711 | 0.966 | |
| | basic_pitch quant | 0.645 | 0.843 | 0.731 | 0.967 | 16/19 |
| | **basic_pitch full (i dag)** | 0.782 | 0.763 | **0.772** | 0.945 | 16/19 |
| | xavriley raw | 0.866 | 0.833 | 0.849 | 0.958 | |
| | **xavriley quant** | 0.891 | 0.854 | **0.872** | 0.922 | 14/19 |
| | xavriley full | 0.865 | 0.826 | 0.845 | 0.954 | 17/19 |
| | guitab raw | 0.772 | 0.920 | 0.839 | 0.973 | |
| | guitab quant | 0.796 | 0.927 | 0.857 | 0.966 | 19/19 |
| | guitab full | 0.925 | 0.770 | 0.840 | 0.959 | 16/19 |
| | guitab+viterbi raw | 0.772 | 0.920 | 0.839 | 0.973 | |
| army_dreamers (tunet) | basic_pitch raw | 0.659 | 0.872 | 0.750 | 0.941 | |
| | basic_pitch quant | 0.676 | 0.886 | 0.767 | 0.891 | 27/27 |
| | **basic_pitch full (i dag)** | 0.898 | 0.830 | **0.863** | 0.964 | 27/27 |
| | xavriley raw | 0.936 | 0.943 | 0.940 | 0.966 | |
| | **xavriley quant** | 0.941 | 0.943 | **0.942** | 0.961 | 27/27 |
| | xavriley full | 0.890 | 0.943 | 0.916 | 0.953 | 27/27 |
| | guitab raw ¹ | 0.809 | 0.891 | 0.848 | 0.975 | |
| | guitab quant | 0.820 | 0.891 | 0.854 | 0.953 | 27/27 |
| | guitab full | 0.973 | 0.704 | 0.817 | 0.940 | 27/27 |
| loneliness (tunet) | basic_pitch raw | 0.527 | 0.805 | 0.637 | 0.928 | |
| | basic_pitch quant | 0.583 | 0.891 | 0.705 | 0.930 | 7/26 |
| | **basic_pitch full (i dag)** | 0.756 | 0.891 | **0.818** | 0.969 | 22/26 |
| | xavriley raw | 0.762 | 0.774 | 0.768 | 0.950 | |
| | **xavriley quant** | 0.912 | 0.926 | **0.919** | 0.966 | 19/26 |
| | xavriley full | 0.795 | 0.907 | 0.847 | 0.961 | 19/26 |
| | guitab raw | 0.774 | 0.774 | 0.774 | 0.945 | |
| | guitab quant | 0.822 | 0.809 | 0.816 | 0.952 | 23/26 |
| | guitab full | 0.931 | 0.634 | 0.755 | 0.945 | 21/26 |
| | guitab+viterbi raw | 0.774 | 0.774 | 0.774 | 0.960 | |

¹ Army Dreamers er i Drop D. guitab gir ingen posisjoner der, så alle Army-radene for
guitab bruker vår fingersetting.

Snitt over de fire held-out-sangene:

| Modell / nivå | F1 | str/bånd |
|---|---|---|
| basic_pitch raw | 0.721 | 0.945 |
| basic_pitch quant | 0.743 | 0.936 |
| **basic_pitch full (i dag)** | **0.817** | 0.936 |
| xavriley raw | 0.883 | 0.962 |
| **xavriley quant** | **0.915** | 0.927 |
| xavriley full | 0.866 | 0.919 |
| guitab raw | 0.865 | **0.979** |
| guitab quant | 0.887 | 0.941 |
| guitab full | 0.871 | 0.944 |
| guitab+viterbi raw | 0.865 | 0.976 |

Rå-nivået straffer rullede akkorder. Én akkord spredt over mer enn 35 ms blir flere
hendelser. Derfor gir Loneliness xavriley 0.768 rå, men 0.919 quant: kvantiseringen samler
akkorden igjen.

### b) GuitarSet-delsett: note-F1 med mir_eval

Oppsett:

- Datasett: GuitarSet, spiller 05, progresjon 1 av hver sjanger, comp og solo. Det gir
  10 opptak, mono-mikrofon.
- Måling: mir_eval, onset ±50 ms, uten offset.
- «Indre stemmer»: referansenoter som starter mens en lavere tone fortsatt klinger. Det er
  239 slike noter.

| Modell / nivå | P | R | F1 (pooled) | F1 (snitt per spor) | Indre stemmer, recall |
|---|---|---|---|---|---|
| basic_pitch raw | 0.807 | 0.887 | 0.845 | 0.860 | 0.900 |
| basic_pitch full (i dag) | 0.893 | 0.801 | 0.845 | 0.869 | 0.883 |
| xavriley raw | 0.921 | 0.908 | 0.915 | 0.916 | **0.937** |
| xavriley quant | 0.921 | 0.908 | 0.914 | 0.915 | 0.937 |
| xavriley full | 0.896 | 0.904 | 0.900 | 0.898 | 0.933 |
| guitab raw | 0.908 | 0.947 | **0.927** | **0.930** | **0.937** |
| guitab quant | 0.908 | 0.946 | 0.927 | 0.929 | 0.937 |
| guitab full | 0.941 | 0.905 | 0.922 | 0.913 | 0.921 |

Viktig om treningsdata:

- **Basic Pitch** er trent på GuitarSet.
- **guitab** er trent på spillerne 00–03. Spiller 05 er dens egen testspiller, men den har
  sett samme sanger og samme opptaksforhold.
- **xavriley** (GAPS, klassisk gitar) har aldri sett GuitarSet.

At xavriley likevel slår Basic Pitch med 7 poeng her, er den mest uavhengige målingen vi
har.

Basic Pitch varierer mye mellom spor: fra 0.64 på Rock1 comp (recall 0.48, tette
strummede akkorder) til 0.95.

### c) Streng/bånd: guitab sin egen gjetning mot vår Viterbi på samme noter

Målt på rå-nivå, med samme noter i begge kolonner:

| Sang | guitab-modellen | Vår Viterbi |
|---|---|---|
| fireflies | 0.975 | **0.993** |
| sadness_and_sorrow | **0.995** | 0.945 |
| the_odyssey | 0.974 | **0.991** |
| twenty_one_guns | 0.973 | 0.973 |
| army_dreamers (Drop D) | – (bare standardstemming) | 0.975 |

guitab vinner bare på Sadness and Sorrow. Der forklarer flageoletter på 12. bånd og
strummede akkorder høyt oppe mye av forskjellen. Fingersettingen vår holder godt mål når
den får gode noter, så en egen posisjonsmodell er ikke verdt det nå.

### d) Velocity

- **xavriley:** velocity er nesten konstant (0.78–0.79 på alle noter) og er ikke nyttig.
- **guitab:** gir ikke velocity.
- **Vår egen lydmålte dynamikk** (`estimateDynamics`, runde 3):
  - Den spres fra p10 0.50 til p90 0.90.
  - Basstoner måles sterkere enn diskant i Army Dreamers, slik det høres.
  - Korrelasjonen med Basic Pitch sin amplitude er 0.42–0.49, så den måler noe annet enn
    aktiveringen.
- Det finnes ingen fasit for velocity i referansene våre eller i GuitarSet, så nytten er
  ikke målt som et tall.

## 3. Hva modellene finner som vi mister, og omvendt

Kategoriene kommer fra `fl_bench --stats`. «I dag» er Basic Pitch med hele kjeden, mot
modellen på quant-nivå.

| | Bomnoter i akkord | Ekstra: overtone/intervall | Ekstra: ny onset på klingende tone |
|---|---|---|---|
| Army Dreamers, i dag | 50 | 14 | 10 |
| Army Dreamers, xavriley | 19 | 13 | 5 |
| Sadness and Sorrow, i dag | 22 | 33 | 20 |
| Sadness and Sorrow, xavriley | 13 | 8 | 5 |
| Sadness and Sorrow, guitab | 11 | 16 | 13 |

**Eksempel 1: indre stemmer i fingerplukk (Army Dreamers, takt 7, 22.4–24.8 s).**

- Referansen har `3:2+5:0`, deretter `1:0+3:2+4:2` (B over A-bass, så G#/B/E).
- I dag mangler G#-en (3:2, p59) i første akkord. I den andre akkorden kommer den høye
  E-en (1:0) en hendelse for tidlig, og blir både en bom og en ekstra note.
- xavriley har alle tonene i begge akkordene, på riktig tid.
- Dette er det største enkeltbidraget: «bom i akkord» faller fra 50 til 19.

**Eksempel 2: overtoner og gjentatte onsets (Sadness and Sorrow).**

- Basic Pitch lager 33 ekstra noter som er overtoner eller intervaller av riktige toner,
  og 20 nye onsets på toner som fortsatt klinger.
- Oppryddingen vår fjerner mange, men ikke alle, og den fjerner også ekte noter. Recall
  faller fra 0.897 (quant) til 0.857 (full).
- xavriley lager 8 og 5 slike. Den trenger ikke oppryddingen, og presisjonen er 0.894 uten
  den.

**Eksempel 3, omvendt: det vi finner som xavriley mister.**

- Notesett-sammenligning: per sang finner Basic Pitch 6–14 referansenoter som xavriley
  mister. xavriley finner 13–38 som Basic Pitch mister.
- Det vi finner alene, er særlig:
  - åpne mellomstrenger i tette akkorder, for eksempel 21 Guns takt 10 (`2:1 3:2 4:2`),
    der xavriley mister G og D;
  - korte enkelttoner etter en hammer-on eller pull-off, for eksempel The Odyssey takt 8–9
    og 16 (`3:2`, `2:0`, `3:0`).
- xavriley har også én kjent svakhet: den gjentar gjerne en tone som fortsatt klinger.
  Ett eksempel er Army Dreamers takt 7: `2:3` blir slått an på nytt på 24.24 s og 24.67 s,
  mens referansen bare har den på 23.15 s.
- På Fireflies er de omtrent like i recall (0.920 mot 0.923). Gevinsten der er presisjon
  (0.952 mot 0.877).

**Teknikker:** Modellene gir ingen onset-styrke per note. Legato-deteksjonen (hammer-on,
pull-off, slide) mister derfor ett av signalene, men bruker fortsatt lydens anslagsenergi.

Sadness and Sorrow har 7 legatonoter i referansen. Riktig teknikk ble gjenkjent på:

- 3 i dag (slide, pull-off, hammer-on);
- 2 med xavriley (slide, pull-off);
- 3 med guitab.

Det er for få noter til å konkludere, og det er ikke målt systematisk.

## 4. Hva som ikke virket, eller ikke ble målt

**Installasjon av xavriley:**

- `pip install hf-midi-transcription` fra README-en feiler: pakken finnes ikke på PyPI. Den
  er installert fra GitHub, låst til commit `96f6797`.
- README-ens `from_pretrained(...)` feiler med dagens huggingface_hub (TypeError om
  `proxies`/`resume_download`). Jeg brukte README-ens konstruktørform
  `MidiTranscriptionModel(instrument="guitar")`, som laster den samme sjekkpunktfila
  `guitar-gaps.pth`.
- På Windows trengs `PYTHONUTF8=1` (charmap-feil i utskriften).

**Målingene:**

- **guitab og Drop D:** guitab kjenner bare standardstemming. Army Dreamers har derfor
  ingen guitab-posisjoner, og bare tonehøydene er brukt.
- **Velocity-nytte:** ikke målbar uten fasit (se 2d).
- **Rytme:** de nye referansene har ingen rytme (videoene viser ikke rytme, eller den er
  ikke transkribert). Rytmescoren er derfor ikke med. Taktstreker er med der det finnes.
- **Utdrag:** bare de transkriberte utdragene, rundt 60–70 s per held-out-sang, er målt. Til
  sammen er det 940 referansenoter. Referansene er håndtranskribert fra tab-en i videoene
  og kan selv inneholde feil. Det rammer alle modellene likt.
- **CPU-tid:**
  - Målt i PyTorch, ikke ONNX Runtime: én kjøring per modell på Fireflies (63.5 s lyd), 4
    tråder, ingenting annet kjørte.
  - De første kjøringene (`timing_contended.json`) gikk samtidig og er ikke brukt.
  - Hvor raskt xavriley går i ONNX Runtime fra C++, er ikke målt.
- **ONNX-eksport:** ikke prøvd for xavriley. guitab sin publiserte ONNX-fil er ikke testet
  i onnxruntime.

**Hele kjeden på modellnoter:** Oppryddingsreglene er tunet for Basic Pitch sine feil. På
modellnoter gjør de mer skade enn nytte: xavriley full ligger 4.9 poeng under quant. For
guitab gir full høy presisjon, men recall faller. Unntaket er Sadness and Sorrow, der guitab
full når 0.904. Jeg har ikke tunet noen regler for modellene.

**Myk notepass (runde 3, av som standard):** et andre pass med lavere terskel for svakt
plukkede noter i Basic Pitch. Det ga ±1 poeng og ingen klar gevinst på held-out-sangene, så
det er slått av.

## 5. Integrasjonsplan for xavriley sin gitarmodell

Modellen er Kongs CRNN fra `piano_transcription_inference` (MIT), trent på gitar (GAPS):

- Inndata: 16 kHz mono i 10-sekunders segmenter, gjort om til log-mel i modellen.
- Utdata: onset-, offset-, frame- og velocity-ruller med 100 bilder/s.
- Etterbehandling: en regresjonsbasert prosessor som finner nøyaktige onset- og
  offsettider.

**Steg:**

1. **ONNX-eksport** (research/, Python):
   - `torch.onnx.export` av nettet med ett 10 s segment som inndata.
   - Mel-frontenden (torchlibrosa, conv1d-STFT) bør eksporteres med. Hvis ikke, lager vi
     log-mel i C++.
   - Verifiser at ONNX-utdata er like PyTorch-utdata (maks avvik under 1e-4).
   - Lag en fp16-variant og mål F1 på nytt. Prøv dynamisk int8 og mål igjen.
2. **C++-kjøring** (`src/analysis/guitar_model.{h,cpp}`):
   - Resampling 44.1 kHz → 16 kHz.
   - Segmentering med overlapp, som i Python-koden.
   - ONNX Runtime med samme oppsett som Basic Pitch.
   - Port av `RegressionPostProcessor` (rundt 300 linjer Python) til `std::vector<RawNote>`.
   - Onset-styrke = toppen av onset-rullen, så tempo og teknikker får tilbake signalet sitt
     (se punkt 3 under «Det som taler imot»).
3. **Pipeline:** Bruk `decodeAnalysisFromRaw` (finnes) med `cleanup.passthrough = true`
   (finnes). Det er nøyaktig quant-nivået som er målt her. Dynamikken kommer fra
   `estimateDynamics`, som før.
4. **Fingersetting:** Finn ut hvorfor streng/bånd faller fra 0.962 (rå Viterbi) til 0.927 i
   hele kjeden med modellens varigheter. Trolig er det kostnaden for klingende konflikter.
   Målet er minst like god streng/bånd som rå Viterbi.
5. **GUI:** Et nytt valg i analyseinnstillingene: «Note model: Basic Pitch (fast) / Guitar
   model (more accurate, slower)».
   - Standard forblir Basic Pitch til du bestemmer noe annet.
   - Fremdriftsvisning og avbryt finnes allerede for analysen. Modellaktiveringene bør
     caches i prosjektet, slik at ny analyse med andre innstillinger ikke kjører modellen
     på nytt.
   - Modellfila legges i `models/`. Finnes den ikke, er valget grået ut med en forklaring.
6. **Benchmark og test:**
   - `fl_bench --note-model guitar` i C++. Krav: samme F1 som Python-målingen her, ±0.01
     per sang.
   - Legg modellen til i held-out-testen (`test_rubato.cpp`) med egne terskler.
7. **Dokumentasjon:** lisens (MIT for kode og vekter, GAPS-datasettet sin lisens for
   treningsdata), filstørrelse og tid.

**Størrelse og tid:**

| | Modellfil | CPU, 63.5 s lyd | Relativt til sanntid |
|---|---|---|---|
| Basic Pitch (i dag, ONNX i C++) | 225 kB | 1.6 s | 0.03× |
| xavriley guitar-gaps (PyTorch, 4 tråder) | 99 MB fp32 (~50 MB fp16) | 48.4 s (+2.5 s lasting) | 0.76× |
| guitab E25 (PyTorch, 4 tråder) | 24.8 MB safetensors / 21.1 MB ONNX | 14.8 s | 0.23× |

En 4-minutters sang vil ta rundt 3 minutter med xavriley på denne maskinen. ONNX Runtime er
ofte noe raskere enn PyTorch på CPU, men det er ikke målt.

**Reserve:** Blir xavriley for tregt i praksis, er guitab nummer to. Den er også over
terskelen (+7.0 quant), tar 0.23× sanntid og har en ferdig ONNX-fil, men har
NC-SA-vekter og bare standardstemming.

## Slik kjører du målingen selv

Fra repo-roten, etter `.\build.cmd` og `sh benchmark/fetch_media.sh`:

```sh
# 1. Lydutdragene som fl_bench analyserer
uv run --no-project --with soundfile --with numpy python research/model_eval/prep_clips.py
# 2. xavriley (laster ned guitar-gaps.pth, 99 MB, til _weights/hf første gang)
cd research/model_eval/xavriley && PYTHONUTF8=1 HF_HOME=../_weights/hf uv run python run.py; cd ../../..
# 3. guitab (klon og venv: se research/model_eval/README.md)
research/model_eval/_ext/guitab/.venv/Scripts/python.exe research/model_eval/guitab_run.py
# 4. Tabellen over (skriver også _out/results.json)
uv run --no-project python research/model_eval/evaluate.py
# GuitarSet: legg JAMS og mic-wav for delsettet i _data/guitarset/sub, så:
uv run --no-project --with mir_eval --with numpy --with scipy python research/model_eval/guitarset.py prep
#   kjør steg 2 og 3 med FL_EVAL_SET=gs, eksporter Basic Pitch-noter (se README), så:
uv run --no-project --with mir_eval --with numpy --with scipy python research/model_eval/guitarset.py score
```

En enkelt sang med modellnoter:
`sh tools/bench.sh fireflies --notes research/model_eval/_out/notes/xavriley/fireflies.csv --notes-level quant`

## 6. Integrert (3. desember 2026)

xavriley sin gitarmodell er nå et valg i appen: **Note model › Guitar (accurate)** i
Transcription-panelet. Standard er fortsatt Basic Pitch.

**Slik er den bygget inn:**

- `tools/fetch_guitar_model.sh` laster ned vektene fra Hugging Face, låst til samme
  snapshot som er målt her. Den eksporterer dem til `resources/models/guitar_gaps.onnx`
  (98.7 MB, gitignorert) og sjekker ONNX-utdata mot PyTorch (maks avvik 1e-5).
- `src/analysis/guitar_model.{h,cpp}` gjør resten:
  - kjører ONNX Runtime på 16 kHz lyd i 10 s segmenter med 50 % overlapp;
  - har en port av etterbehandlingen (regresjon av onset- og offsettider).
- Pipelinen kjører fortsatt Basic Pitch (rundt 3 % av tiden). Aktiveringene derfra brukes
  til teknikker og dynamikk. Gitarnotene går uten oppryddingsregler, som på quant-nivået.
- Confidence kommer fra modellen selv: snittet av onset-toppen og frame-aktiveringen.
  Fargene og confidence-filteret virker dermed også med gitarmodellen.

**C++-målinger** (`fl_bench --note-model guitar`, CPU, 8 logiske kjerner):

| Sang | F1 | Python quant | str/bånd | takt | Tid |
|---|---|---|---|---|---|
| fireflies | 0.936 | 0.936 | 0.960 | 21/21 | 41.7 s / 63.5 s |
| sadness_and_sorrow | 0.909 | 0.900 | 0.843 | 14/17 | 34.9 s / 64.5 s |
| the_odyssey | 0.965 | 0.953 | 0.976 | 28/32 | 40.4 s / 72.2 s |
| twenty_one_guns | 0.868 | 0.872 | 0.922 | 15/19 | 34.2 s / 64.0 s |
| army_dreamers (tunet) | 0.945 | 0.942 | 0.961 | 27/27 | 42.5 s / 78.1 s |
| loneliness (tunet) | 0.919 | 0.919 | 0.962 | 20/26 | 75.0 s / 131.4 s |

- Held-out-snittet er 0.920 i C++, mot 0.915 i Python.
- Fireflies er identisk med Python, note for note. De små avvikene på de andre sangene
  kommer fra resamplingen til 16 kHz: vår resampler, mot soxr i librosa.
- Hastigheten er omtrent 0.55× sanntid, eller rundt 35 s per minutt lyd. Det er raskere
  enn PyTorch (0.76×).

**Hva som ikke er løst:**

- **Legato:** presisjonen er lav på gitarnotene (Army Dreamers: P 0.27, mot 0.75 med Basic
  Pitch). Modellen finner flere nabotoner som ser ut som kilder til en hammer-on.
  - En falsk legato tvinger noten over på forrige notes streng. Det er hele fallet i
    streng/bånd på Fireflies (1.000 uten teknikker, 0.960 med).
  - Jeg prøvde å gi gitarnotene Basic Pitch sin onset-styrke. Det endret ingenting, fordi
    onset-terskelen for legato i praksis er av (`legatoOnsetMax` 1.01). Endringen er
    fjernet igjen.
- **Sadness and Sorrow:** streng/bånd er 0.843, mot 0.897 rå. Det kommer ikke av teknikkene
  (0.827 uten), men trolig av akkordsamling og flageoletter. Ikke undersøkt videre.
- **Single notes only:** i denne modusen går gitarnotene gjennom de vanlige reglene, som
  reduserer til én stemme. Det er ikke målt.
