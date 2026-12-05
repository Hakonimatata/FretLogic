# Plan: mye bedre tab-gjenkjenning fra lyd

Skrevet 2026-12-02. Leser: en AI-agent (eller utvikler) som skal gjøre arbeidet, og Håkon som
skal godkjenne valgene.

## Konklusjon

Dagens kjede er Basic Pitch + håndskrevne opprydningsregler + Viterbi for streng/bånd. Den gir
note-F1 0,87 på én sang. Videre regeltuning gir lite og overtilpasser den ene sangen. Tre grep
gir mest, i denne rekkefølgen:

1. **Mål bredere før noe endres.** Flere sanger og et åpent datasett, med et testsett som aldri
   brukes til tuning.
2. **Bytt notemodellen til en gitartrent modell.** Dette er det største løftet.
3. **La lyden være med på å bestemme streng.** I dag velges streng bare ut fra spillbarhet.

Teknikker (h/p/slide/bend) og rytme kommer etterpå. De blir bedre av seg selv når notene er riktige.

## Hva forskningen sier

| Funn | Tall | Betydning for FretLogic |
|---|---|---|
| Basic Pitch er svak på gitar sammenlignet med gitartrente modeller | GuitarSet onset-F1: Basic Pitch 79,0, gitartilpasset Kong-modell 86,9–89,7, beste 91,1. På kommersielle opptak: 66,1 mot 84,7 [1] | Modellbytte kan fjerne rundt halvparten av notefeilene. Ingen regel gir like mye. |
| Arkitekturen som vinner er en CRNN med egne utganger for onset, frame, offset og velocity (Kong m.fl.), finjustert på gitar [1][2] | TART: F1 0,704 uten og 0,838 med gitarfinjustering [2] | Velocity-utgangen gir volum per note, som Runde 3 ber om, og fanger svake indre stemmer. |
| Syntetisk lyd fra tab hjelper generalisering | SynthTab: forhåndstrening på syntetisk lyd reduserer overtilpasning mellom datasett [3] | Vi kan lage ubegrenset treningsdata med fasit for streng, bånd og teknikk. |
| Streng kan høres | Inharmonisitet og plukkposisjon gir 1,5 % feil på streng/bånd for enkeltnoter, uten treningsdata [4] | Akustisk strengbevis kan legges inn som kostnad i dagens Viterbi. |
| Ren «MIDI-til-tab»-transformer er ikke moden | TART: 42,1 % tab-nøyaktighet på DadaGP [2] | Behold Viterbi med spillbarhetskostnader. Ikke bytt den ut. |
| Teknikk-klassifisering er datafattig | 76 % nøyaktighet, svakest på bend/slide/vibrato [2] | Lav prioritet. Krever egne data. |
| Beat This! gir takt og «ener» uten DBN [5] | Kode og vekter oppgis som MIT | Kandidat hvis meterdeteksjonen svikter på nye sanger. |

## Lisenser

Oppdatert 2026-12-02: FretLogic er kun til eget bruk, ikke kommersielt. Ikke-kommersielle
lisenser (CC BY-NC) er derfor greie. Det som står igjen er vilkår som krever søknad eller
forskningsformål.

| Kilde | Status | Bruk |
|---|---|---|
| GuitarSet (akustisk, strengvis fasit fra heksafonisk pickup) | CC BY 4.0 | Ja: trening og test |
| Guitar-TECHS (elgitar, teknikker) | CC BY 4.0 | Ja |
| GOAT (5,9 t, streng/bånd og teknikker) | Artikkelen er CC BY 4.0. Lisensen på datafilene er ikke bekreftet | Sjekk nedlastingssiden |
| GAPS (klassisk gitar, 14 t) | Ikke-kommersiell forskning, krever signert avtale | Bare hvis avtalen dekker eget bruk |
| Ferdigtrente modeller: xavriley (MIT), guitab (CC BY-NC-SA) | Ikke-kommersielt holder | Ja |
| DadaGP / SynthTab-data | DadaGP deles for forskning (fra hukommelsen). SynthTab-lisens ikke funnet | Sjekk vilkårene først |
| YouTube-opptak (benchmark) | Opphavsrettsbeskyttet | Måling. Trening til eget bruk er en gråsone, men gir uansett for lite data |
| Beat This! | MIT ifølge sekundærkilder | Ja |

## Oppskriften

Alt eksperimentelt gjøres i Python i `research/`. C++ endres først når et steg har vunnet på
målingene. Hvert steg har et stoppkriterium, og neste steg starter ikke før det er nådd eller
steget er forkastet med tall.

### Steg 0: Målegrunnlag

- Last ned GuitarSet. Del på spiller: 4 til trening, 1 til utvikling, 1 til test.
- Lag et skript som kjører dagens C++-kjede (`fl_bench`) på GuitarSet og gir note-F1 (50 ms),
  streng/bånd-treff og F1 per stil (komp/solo).
- Legg til 3–5 egne benchmarksanger med ulik stil (`loneliness` er påbegynt).
- Skriv tallene i `benchmark/README.md`. Dette er nullpunktet alle senere steg måles mot.

Ferdig når: én kommando gir en tabell for alle sett, og testsettet er låst.

### Steg 1: Egne treningsdata

- **Syntetisk:** generer tab prosedyrisk (fingerspillmønstre, akkorder, melodi over bass,
  hammer-on/pull-off/slide, ulike stemminger og kapo). Render med flere gitarklanger, og varier
  plukkposisjon, romklang, EQ, støy og kompresjon. Fasit for note, streng, bånd, velocity og
  teknikk følger med gratis. Bruk klanger vi har rett til: egen Karplus-Strong pluss fritt
  lisensierte samples.
- **Ekte, eget opptak:** Håkon spiller inn 20–30 minutter av tab han kan, på egen gitar.
  Tab og lyd justeres automatisk mot hverandre med DTW over modellaktiveringer og snapping til
  nærmeste onset-topp [1]. Dette er det eneste datasettet som treffer akustisk fingerspill helt.
- **Augmentering** på alt: transponering ±2 halvtoner, EQ, romklang, støy [1].

Ferdig når: en modell trent kun på syntetiske data slår Basic Pitch på utviklingssettet. Hvis
ikke er de syntetiske dataene for urealistiske og må forbedres før steg 2.

### Steg 2: Ny notemodell

- Arkitektur: CRNN på log-mel med utgangene onset (regresjon), frame, offset og velocity.
  Start lite (1–5 M parametre) så den går raskt på CPU. Øk bare hvis målingene krever det.
- Trening: forhåndstren på syntetisk, finjuster på GuitarSet + eget opptak (+ Guitar-TECHS/GOAT
  hvis lisensen holder).
- Eksporter til ONNX og kjør i dagens ONNX Runtime. Fyll samme `Activations`-struktur, slik at
  `decodeAnalysis` og `fl_bench` virker uendret. Legg modellvalget bak et flagg for A/B.
- Kjør opprydningsreglene på nytt mot den nye modellen. Slå av én regel om gangen og behold bare
  de som fortsatt hjelper. Mange ble laget for å rette Basic Pitch-feil (overtoner, re-onsets).
- Krever GPU i noen timer. Avklar med Håkon: egen maskin eller leid sky-GPU.

Ferdig når: GuitarSet test-F1 ≥ 0,87 (litteraturen: 0,87–0,91) og Army Dreamers ≥ 0,92, uten
at noen benchmarksang blir dårligere.

### Steg 3: Streng fra lyd

- Legg til en strengutgang på modellen (6 strenger per note, som TabCNN/FretNet), trent på
  GuitarSet og syntetiske data. Alternativ uten trening: mål inharmonisitet per note [4].
- Bruk sannsynligheten som emisjonskostnad i `optimizeFingering`, sammen med dagens
  spillbarhetskostnader. Vekten mellom de to tunes på utviklingssettet.
- Tilpass Viterbi-vektene til data (GuitarSet) i stedet for for hånd.

Ferdig når: streng/bånd ≥ 0,97 på benchmark og målbart bedre enn ren Viterbi på GuitarSet.

### Steg 4: Teknikker og rytme (etter behov)

- Teknikker: liten klassifiserer per onset, trent på syntetiske data og Guitar-TECHS. Sammenlign
  med dagens regler. Mål: legato-F1 over 0,80.
- Rytme: test Beat This! mot dagens tempo/meter på alle benchmarksanger. Bytt bare hvis den
  vinner. 6/8 mot 3/4 løses her.

## Arbeidsregler for AI-agenten

1. Én endring om gangen. Mål før og etter på hele utviklingssettet, og før resultatet inn i en
   tabell i `benchmark/README.md`.
2. Tune aldri på testsettet. Det kjøres bare når et steg skal godkjennes.
3. En endring som hjelper én sang og skader en annen, forkastes eller gjøres generell.
4. Start med feilanalyse (`fl_bench --diag/--features`). Velg den største feilkilden, lag en
   hypotese, og test den billigst mulig i Python.
5. Sjekk lisensen før et datasett eller en vektfil lastes ned. Spør Håkon ved tvil.
6. Port til C++ først når Python-forsøket har vunnet. Oppdater da terskelen i `[benchmark]`-testen
   slik at gevinsten ikke kan gå tapt.
7. Rapporter ærlig: tall som gikk ned, og forsøk som ikke virket, skal med.

## Åpne avgjørelser for Håkon

- GPU til trening: egen maskin eller leid (anslag: noen timer per treningsrunde).
- Vil du spille inn 20–30 minutter kjent tab som treningsdata? Det gir trolig mest per time.
- Hvor stor modellfil og hvor lang analysetid er akseptabelt i produktet?

## Kilder

1. Riley, Edwards, Dixon: High Resolution Guitar Transcription via Domain Adaptation (ICASSP 2024). <https://arxiv.org/abs/2402.15258>
2. TART: Technique-Aware Audio-to-Tab Guitar Transcription (2025). <https://arxiv.org/abs/2510.02597>
3. SynthTab: Leveraging Synthesized Data for Guitar Tablature Transcription (ICASSP 2024). <https://arxiv.org/abs/2309.09085>
4. Hjerrild, Willemsen, Christensen: Physical Models for Fast Estimation of Guitar String, Fret and Plucking Position (WASPAA 2019). <https://vbn.aau.dk/ws/portalfiles/portal/307980405/WASPAA19_paper.pdf>
5. Beat This! (ISMIR 2024). <https://arxiv.org/abs/2407.21658>
6. Datasett: GuitarSet <https://ismir2018.ismir.net/doc/pdfs/188_Paper.pdf>, Guitar-TECHS <https://arxiv.org/abs/2501.03720>, GOAT <https://arxiv.org/abs/2509.22655>, GAPS <https://aim-qmul.github.io/GAPS>
7. Fretting-Transformer (2025) <https://arxiv.org/abs/2506.14223> og MIDI-to-Tab (ISMIR 2024) <https://arxiv.org/abs/2408.05024>
