# Description.md «Runde 4»: lyd, opptak i tidslinjen, temaer, strengvalg og skjulte noter (3. desember 2026)

Fila heter runde5 fordi [runde4-resultat.md](runde4-resultat.md) allerede beskriver en
tidligere runde med ønsker som ikke kom fra Description.md.

Tallene er fra `fl_bench` på de seks benchmark-sangene:

- **Tuningsanger:** Army Dreamers og Loneliness. Alle terskler og vekter er valgt på dem.
- **Held-out:** Fireflies, Sadness and Sorrow, The Odyssey og 21 Guns. Ingen terskel er
  valgt på dem, så tallene der er uavhengige målinger.
- **Forkortelser:** BP = Basic Pitch, G = gitarmodellen.

## Kort oppsummert

| Punkt | Resultat |
|---|---|
| Organisk gitarlyd | Samplede gitarer fra GeneralUser GS (fri lisens), som nå er standard. Humanisering for alle stemmer: detune per streng og båndstrekk, tonehøydeglidning i anslaget, strum ned/opp og løsere timing. |
| Rødt opptaksikon | Rød prikk med glorie, tegnet i temaets opptaksfarge. Opptaksknappen i dialogen bruker samme ikon. |
| Opptak i tidslinjen | Klipp på spor: flytt, trim, del, slett, demp og kutt område. Opptak fra spillehodet blir enten et nytt lag eller overskriver deler. Sangen spiller med, og forsinkelsen kompenseres. Alt kan angres. |
| Beste modell som standard | Nye prosjekter bruker gitarmodellen. Hvis modellfila mangler, faller appen tilbake til Basic Pitch med en melding. |
| Stilrene temaer | Seks temaer under View › Theme: Studio, Graphite, Midnight, Rosewood, Daylight og Sand. |
| Markør i Page-visningen | Klikk til venstre for en rad gir starten av raden, til høyre gir slutten. Klikk mellom rader gir nærmeste rad. En stiplet «spøkelsesmarkør» viser hvor du havner. |
| Strengvalg | Bare synlige noter fingersettes, og det fingersettes på nytt når slideren slippes. Akkordfallbacken dropper den minst sikre noten. Vanskelige noter markeres. Forslag om capo og stemming kommer etter analysen. |
| Skjulte noter fra mønstre | Gevinsten var under kravet, så funksjonen er ikke automatisk. Den finnes som kommandoen Analysis › Suggest Notes from Repeated Bars. |

## 1. Gitarlyden

**Samples.** `playback/soundfont.h` er en liten SF2-leser og sampler:

- Den leser presets, soner, loop, stemming, volumkurve (DAHDSR) og lavpassfilter.
- Den spiller GM-gitarene i GeneralUser GS v2.0.3: steel, nylon, clean og jazz.

GeneralUser GS er laget av S. Christian Collins. Lisensen lar deg bruke den fritt, også i
programvare. Fila er på 32 MB og ligger ikke i git: `tools/fetch_soundfont.sh` laster den
ned fra en låst commit og sjekker SHA-256. Uten fila brukes den innebygde KS-synthen.

Valgene ligger under Sound › Instrument. De samplede gitarene står først, og «… (synth)»
er de gamle.

**Humanisering** (`playback/humanize.h`) gjelder både samplene og synthen:

- **Detune:** hver streng er fast ±0–2,4 cent ut av stemming i hele sangen. Båndnoter blir
  litt skarpe (0,12 cent per bånd × mengde). Et anslag starter 3–12 cent skarpt og faller
  på plass etter 25–55 ms. Så kommer en langsom drift på cirka 1 cent.
- **Strum:** akkorder med tre eller flere noter spres over 5–9 ms per streng. Bass til
  diskant er nedslag, motsatt er oppslag. Retningen veksler når slagene kommer tett, og
  oppslag er litt svakere. To-note-«pinch» holdes sammen.
- **Timing:** hver hendelse flyttes ±6 ms × mengde.

Sound-vinduet har nye glidebrytere for Detune, Strum og Timing, med standardverdiene
40 %, 50 % og 30 %. Alt er seedet, så en rendring er reproduserbar.

**Mål.** Hele Army Dreamers (78 s) rendres med samples på 0,25 s, mot 0,65 s med synthen.
Toppnivået er 0,46 med samples og 0,41 med synthen, så det klipper ikke. Testene viser at
GeneralUser-gitarene er stemt på streng 6, 3 og 1, og at sampleren følger detune på centen.

## 2. Opptak og klipp i tidslinjen

**Modell.** `Project` har nå disse feltene:

- `takes`: eksterne WAV-filer, som aldri bygges inn i prosjektfila;
- `clips`: kilde, start, kildeoffset, lengde, spor, demping og gain;
- `clipsEdited`.

Før første klippredigering spilles hele opptaket som ett implisitt klipp. Da er lyden
identisk med før, og miksingen kjører ikke. Redigeringsfunksjonene i `app/clips.h` er rene
funksjoner på `Project` og går via `Controller::edit`, så de kan angres.

**Mix.** `audio/clip_mix.h` summerer klippene som ikke er dempet. Opptak med en annen
samplerate blir resamplet, og klippkanter får 4 ms fade. Miksen erstatter originalen
overalt: i bølgeformen, i avspillingen og i analysen.

**UI.** Bølgeformen er nå spor med klipp, som i FL Studio:

- dra i tittelstripa for å flytte, også til et nytt spor nederst. Klippet fester seg til
  rutenettet, og Alt gir fri plassering;
- dra i kantene for å trimme;
- S deler ved spillehodet, Del sletter og M demper;
- høyreklikkmenyen har *Cut Audio in Loop Range*;
- Edit › Audio Clips har de samme kommandoene.

Klikk og dra i selve bølgeformen fungerer som før: sett spillehodet og løkke.

**Opptak.** Med lyd i prosjektet spør Record-dialogen om opptaket skal bli et lag (nytt
spor), overskrive deler (erstatter spor 0 i opptakets område) eller bli et nytt prosjekt.
Sangen spiller med fra spillehodet. Etter «Use Take» blir bare opptakets område analysert
på nytt.

Opptaket starter litt før du hører sangen. Det skyldes tiden fra inngangen starter til
avspillingen starter, pluss utgangslatensen. Den forskjellen trekkes fra klippets start. Er
opptaket fortsatt litt forskjøvet, kan du dra klippet på plass.

## 3. Strengvalg (fra ideas/gjennomgang-gjenkjenning-og-strengvalg.md)

| Tiltak | Status og mål |
|---|---|
| 1. Fingersett bare synlige noter, og fingersett på nytt når slideren slippes | Gjort. Ved konfidensfilter 0,4 gikk 21 Guns fra 6 til 2 vanskelige steder og fra 2 til 0 umulige. Sadness and Sorrow sank fra 0,957 til 0,946 i streng/bånd: en note som før var skjult, styrte tidligere naboene riktig. |
| 2. Høydekost per posisjon og straff for løs streng i høy melodi | Vektene `climb`, `openInMelody`, `melodyOpenFactor` og `melodyString` er laget og sveipet med `--fingering-sweep2`. De ga ingen gevinst på tuningsangene, så de er av. Alle 7 Loneliness-feil er «løs streng i stedet for bånd 4–5 på strengen under». |
| 3. Klinging målt med `harmonicEnergy` | Hoppet over: `ringingConflict 0.4` hjelper én note. Gitarmodellens streng/bånd (0,982 og 0,975) er allerede på høyde med Basic Pitch (0,979 og 0,969). |
| 4. Akkordfallback som fjerner den minst sikre noten | Gjort. Droppede noter får konfidens ≤ 0,1, så de skjules med filteret. Spillbare akkorder dropper aldri noter. |
| 5. «Rar»-måling i fl_bench | `--fingering-diag` teller store hopp, løse strenger i høye passasjer, fallback og to noter på én streng. |
| Perceptron fra DadaGP | Ikke gjort: lisensen krever en signert avtale. |
| Minimax-Viterbi | Ikke gjort. |
| Capo og stemming automatisk etter analysen | Gjort som et forslag (en stripe over editoren med *Use It* / *Keep Current*). Det vises bare når et annet oppsett er klart bedre (margin 0,08). Gjetningen er riktig på alle seks sangene. |
| Vanskelige noter (ønsket underveis) | Rød ramme og tooltip i Timeline og Page. Note-panelet har raden «Playing», og Edit har *Select Hard-to-Play Notes*, slik at du kan slette dem. Vurderingene er samme streng, for mange fingre, strekk, raskt hopp og legato over på en annen streng. |

Gitarmodellen fikk også målt anslagsstyrke og amplitude, siden modellens egne verdier er
konstante. Taktstreker innenfor 80 ms bedret seg fra 125 til 128. Held-out bedret seg fra
78 til 81, og 21 Guns fra 15 til 18.

## 4. Skjulte noter fra mønstre

**Metode.** En note som de andre repetisjonene av en takt har, men som denne takten
mangler, blir en kandidat. Den godtas bare når lyden støtter den:

- harmonisk energi stiger ved anslaget (≥ 1,2×);
- nivået er høyst 9,5 dB under samme note i repetisjonene;
- noten er ikke en overtone (oktav, duodesim eller dobbel oktav av en samtidig note).

Tersklene er valgt på tuningsangene. Der ble 16 av 39 kandidater godtatt, og 10 av dem var
riktige.

**Held-out, presisjon og rekall hver for seg:**

| | Godtatt (riktige) | 21 Guns rekall | 21 Guns presisjon | F1-snitt |
|---|---|---|---|---|
| BP | 11 (4) | 0,763 → 0,777 | 0,782 → 0,774 | 0,817 → 0,816 |
| G | 10 (2) | 0,847 → 0,854 | 0,890 → 0,863 | 21 Guns 0,868 → 0,858, resten uendret |

Kravet er minst 5 F1-poeng på held-out-sangene, og det ble ikke nådd. Funksjonen kjører
derfor ikke automatisk. Analysis › *Suggest Notes from Repeated Bars* legger forslagene til
som usikre noter (konfidens 0,35) og markerer dem, slik at du kan vurdere dem selv.

## Tester

Alle 123 testene består. Disse er nye:

- `test_round5`: akkordfallback, synlige og skjulte noter, spillbarhet, capo-forslag og
  mønsterforslag med syntetisk lyd;
- `test_sound`: SF2-leser på en generert bank, sampler (stemming, loop, release og detune),
  GeneralUser-gitarene og humanisering;
- `test_clips`: klippoperasjoner, lag og overskriving, mix og prosjektfil-rundtur.

Røyktesten `--smoke-layer` legger et opptak på et nytt spor, deler klippet og tar et
skjermbilde av sporene.
