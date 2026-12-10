# Description.md «Runde 13»: opptak i tidslinjen, raskere avspilling, lydtap, A/B, slides og repetisjoner i PDF (6. desember 2026)

Fila heter runde14 fordi nummereringen ligger ett hakk foran (se [runde13-resultat.md](runde13-resultat.md)).

## Kort oppsummert

| Ønske | Resultat |
|---|---|
| 1. Opptak uten eget vindu, rett i tidslinjen | Opptaksvinduet er borte. Du armerer et spor med ringen i sporets venstre felt (eller lar være: da blir det et nytt spor) og trykker opptaksknappen i transportlinja (Ctrl+Shift+N). Etter inntellingen spiller sangen med, bølgeformen vokser i sporet og notene du spiller dukker opp i tabben. Space, Stopp eller opptaksknappen igjen gjør opptaket til et klipp. Ctrl+Z fjerner det, og Esc kaster det. Inngang, kanal, boost, nivåmåler og inntelling ligger i en liten meny på pila ved opptaksknappen. |
| 2. Forsinkelse før en importert fil kan spilles | Omsamplingen er omtrent 4 ganger raskere, og klippendringer omsampler ikke lenger lyden på nytt. Mens lyd lastes, viser play-knappen en roterende ring. Trykker du Play da, starter avspillingen av seg selv når lyden er klar. |
| 3. Lyden forsvinner av og til, gjerne etter nytt prosjekt og import | Fant og rettet seks årsaker (se under). |
| 4. «Original»-teksten i A/B flytter GUI-et | Teksten er borte. Knappen for kilden du hører (Original eller Tab) lyser i stedet, så ingenting i linja flytter seg. |
| 5. En slide kan ikke alltid fjernes | Fjerning virker nå alltid, og du kan klikke på selve slide-streken eller buen. |
| 6. Kondenser det som gjentas i PDF-en | Nytt valg i PDF-dialogen: like takter skrives én gang mellom repetisjonstegn med «3x», med 1. og 2. ending når siste takt er ulik. Valgfritt kan også nesten like takter slås sammen (merket ≈). Dialogen viser hvor mange takter som blir skrevet ut. |

## 1. Opptak i tidslinjen

Slik virker det:

- **Armering.** Hvert spor har en liten ring i venstre felt. Klikk på den, så går neste opptak dit (klikk igjen for å fjerne armeringen). Høyreklikkmenyen på sporet har også *Arm for Recording*. I menyen ved opptaksknappen kan du velge *Into*: automatisk, et bestemt spor eller *A new lane*. Er et nytt spor valgt, vises en ekstra rad «new» under sporene med fylt rød ring.
- **Uten armering** går opptaket på første spor i et tomt prosjekt, ellers på et nytt spor. Ingenting blir overskrevet uten at du har valgt det.
- **Start.** Opptaket starter fra playhead. Inntellingen er av, 1 eller 2 takter (standard 1) i sangens tempo. Deretter spiller sangen med. Det kan slås av med *Hear the song while recording*, og da er original og tab dempet mens du spiller. Metronomen, hvis den er på, fortsetter så lenge opptaket varer. Opptaket kan gå forbi slutten av sangen.
- **Mens du spiller.** Et rødt klipp «Recording 3.9 s» vokser i sporet. Notene Basic Pitch hører vises med røde rammer på strengene i tidslinje-tabben og i sidevisningen, omtrent et halvt sekund forsinket. Opptaksknappen lyser rødt (bare rød kant under inntellingen). I verktøylinja står det *Stop Recording*.
- **Stopp.** Space, Stopp, opptaksknappen eller *Stop Recording* beholder opptaket. Det lagres som WAV i `Dokumenter/FretLogic/Recordings` og blir et klipp fra der du startet. På et armert spor med lyd erstatter det det sporet hadde i opptakets tidsrom, på samme måte som før. Ett angresteg («Record take» / «Record over …») fjerner det. Esc kaster opptaket.
- **Analyse etterpå** (avkrysning i menyen) analyserer bare klippet med opptaket når det er mikset inn.
- **Menyen** på pila ved opptaksknappen: spor, inngangsenhet, kanal (miks, venstre eller høyre for lydkort), boost 0–30 dB, nivåmåler (viser inngangen mens menyen er åpen, gul nær −6 dB, rød ved klipping), inntelling, spill med og analyse etterpå. Valgene huskes.
- **Timing.** Inngang og utgang er to enheter. Når inntellingen er ferdig og sangen begynner å gå, noterer opptakeren 15 ganger hvor mange inngangssampler den har og hvor transporten står, legger til begge enhetenes forsinkelse og bruker medianen. Opptaket kuttes der, så klippet treffer der du hørte sangen.
- Under opptak gjør klikk i tidslinjen ingenting (unntatt midtknapp for å panorere), så opptaket blir liggende der det startet. Opptak krever 100 % hastighet.
- *Edit › Audio Clips › Record a Layer* starter et opptak på et nytt spor uansett armering.

I koden er det nye `Recorder` (`src/gui/recorder.*`), som eies av kontrolleren. Transporten har fått `playWithCountIn` (inntellingsklikk først mens posisjonen holdes, så sangen i samme lydbuffer) og `setFreeRun` (går forbi slutten). `RecordDialog` er slettet.

## 2. Forsinkelse før avspilling

Målt på en fil på 344 s:

- Omsampling til utgangsraten tok 1152 ms. Den går nå parallelt på opptil 16 tråder med samme resultat, og tar 271 ms.
- SHA-256 av fila (for prosjektet) regnes nå samtidig med dekodingen i stedet for etterpå.
- Miksen av klippene til avspilling bruker kilder som allerede er omsamplet til utgangsraten. De lages én gang per opptak og gjenbrukes, så en klippendring mikser på nytt uten ny omsampling. Bølgeformen mikses i kildens rate.
- Du forventet at avspillingen virker når det ikke vises noe lastesymbol. Derfor finnes det nå et lastesymbol: play-knappen viser en roterende ring (stillestående når *View › Animations* er av) så lenge lyd lastes, mikses eller strekkes. Verktøytipset sier hva som skjer. Trykker du Play da, starter avspillingen av seg selv når lyden er klar. Play igjen avbryter det. Den tomme bølgeformen viser også «Loading…».

## 3. Lyd som forsvinner

Årsaker som ble funnet og rettet:

1. Når et spor ble fjernet fra transporten (nytt prosjekt), forsvant også volum, demping og solo for sporet.
2. *Hear Tab*, A/B eller solo på Tab ga stillhet når det ikke fantes noen tab ennå (nytt prosjekt, ikke analysert). Nå spilles opptaket i stedet.
3. Loop-området fra forrige prosjekt ble liggende i transporten, så avspillingen kunne starte i en loop utenfor den nye lyden.
4. En pågående tidsstrekking (hastighet ≠ 100 %) fra forrige prosjekt kunne lande i det nye.
5. Demping, solo og kildevalg ble med over til et nytt prosjekt. Nå begynner et nytt prosjekt med alt på.
6. Windows kan stoppe utgangsenheten (bytte av hodetelefoner, dvale). Ingenting startet den igjen. Nå sjekker en vakthund enheten omtrent én gang i sekundet, starter den på nytt og bygger transporten om hvis raten er endret.

## 4. A/B-indikator

Den egne «Original»-etiketten er fjernet. I A/B-modus får Original- eller Tab-knappen en farget bakgrunn og kant (blå for opptaket, oransje for tabben) fra temaets stilark. Bare fargene endres, aldri tekst eller bredde.

## 5. Fjerne slides

Fjerning av en slide kunne feile fordi samme sjekk ble brukt for å legge til og for å fjerne. Den krever en gyldig note før på samme streng. Nå:

- Har alle valgte noter teknikken allerede, fjernes den uten sjekk.
- Trykker du / (eller H) på noten sliden *starter* fra, fjernes sliden ut av den i stedet for å gi en feilmelding.
- Noter som er skjult av konfidensfilteret, teller ikke som «noten før».
- Hammer-on og pull-off regnes som samme familie, så H fjerner også en pull-off.
- Du kan klikke rett på slide-streken eller buen i tabben. Da velges noten den går til, statuslinja sier «Slide selected - press / …», og pekeren blir en hånd med verktøytips.

## 6. Repetisjoner i PDF

**Hvordan det virker.** Takter sammenlignes på det som skrives ut: 16-delsposisjon, streng, bånd og teknikk. En blokk på 1–8 takter som gjentas rett etter seg selv, skrives én gang mellom repetisjonstegn med «Nx». Blokkene velges grådig, den som sparer flest takter først. Hvis bare siste takt i gjentakelsen er ulik, blir det 1. og 2. ending (volta). Tomme takter slås aldri sammen. En lang pause skal ikke bli «gjenta 8 ganger». Siden og PDF-en bruker samme `TabLayout`, og overskriften sier «N bars, repeats written once».

**Hvorfor toleranse.** Undersøkelsen viste at helt like takter er sjeldne i ekte transkripsjoner:

| Kilde | Takter | Skrevet ut |
|---|---|---|
| Referansetabben til *loneliness* (den eneste referansen med rytme) | 26 | 26 (ingen helt like) |
| Analysert Army Dreamers, helt like | 29 | 28 |
| Analysert Army Dreamers, 1 note ulik | 29 | 26 |
| Analysert Army Dreamers, 2 noter ulike | 29 | 24 |
| Analysert Army Dreamers, 3 noter ulike | 29 | 23 |

Fingerstyle-spill varierer litt hver gang, og analysen bommer også på en note her og der. Derfor har dialogen et valg *0, 1 eller 2 notes different*. Med toleranse må en takt ha minst 3 noter. Sammenslåtte takter som ikke er helt like, merkes «≈ 3x», og overskriften forklarer at ≈ betyr «nesten lik, varierer litt». Toleransen er et utskriftsvalg og påvirker ikke gjenkjenningen. Ingen terskler er tunet.

**Valget i dialogen.** *Write repeated bars once, with repeat signs* er av som standard og huskes. En linje viser «29 bars → 26 printed» mens du endrer valgene.

**Videre muligheter** (ikke laget): D.S./D.C. og coda for lengre former, «%» (gjenta forrige takt) for enkelttakter, og å bruke repetisjonene i analysen. `repetition` gjør allerede noe av det siste for konfidensen.

## Tester og røyktest

- `fl_tests`: 185 testtilfeller med 436 295 påstander, alle grønne (kjørt fra `build/`). Nye tester:
  - `test_round13`: fire slide-tester; repetisjoner med sammenslåing og «3x», 1./2. ending, bare helt like takter, aldri tomme takter, toleranse med ≈-merking, og at sidelayouten teller sang- og utskriftstakter. To skjulte rapporter `[.repeats]` ga tallene i tabellen over.
  - `test_clips`: et opptak på et armert spor erstatter bare det sporets tidsrom, og et nytt spor er antallet spor.
  - `test_transport`: inntelling (klikk først, så sangen i samme buffer) og fri kjøring forbi slutten, og at fjerning av et spor beholder volum, demping og solo.
- Ny røyktest `--smoke-record` (erstatter den gamle for opptaksvinduet). Den bruker en simulert inngang som spiller plukkede toner i sanntid, og ekte museklikk på ringen og opptaksknappen.
  - Army Dreamers (1 spor): ringklikk armerer spor 1 og fjerner armeringen igjen. Opptak fra 2 s til et nytt spor: inntelling, deretter 8 live-noter etter 4 s med riktige tonehøyder (57, 55, 52, 48, 50, 45). Klippet ble lagt på spor 2, start 2,000 s, lengde 5,1 s. Ett angresteg fjernet det. RESULT ok.
  - Tomt prosjekt: opptaket går på spor 1 fra 0 s (playhead kan ikke stå forbi slutten av en tom sang). RESULT ok.
  - Skjermbilder av menyen, det voksende klippet med live-noter i sidevisningen og resultatet er sjekket.
- `--smoke-view clips` og `--smoke-view piano` på Army Dreamers kjører som før.
- Under runden: import med analyse (`--smoke-import … --smoke-analyze`) spiller rett etter importen.

## Ikke testet

- **Opptak med en ekte mikrofon eller et lydkort.** Røyktesten bruker en simulert inngang uten forsinkelse. Forsinkelseskompensasjonen for ekte enheter (inngangens og utgangens buffere) er derfor ikke målt. Spill gjerne inn noe til et klikkspor og se om klippet treffer.
- Esc for å kaste et opptak, 2 takters inntelling, opptak uten å høre sangen og *Analyze the take when it is done* er bare kjørt i koden, ikke i røyktesten.
- At vakthunden starter utgangen igjen når en enhet faktisk forsvinner (koble fra hodetelefoner).
- Opptaksknappen og menyen i Daylight-temaet (fargene kommer fra temaets stilark).
- Svært lange opptak (metronomen dekker 5 minutter forbi starten).

## Slik starter du

Arbeidet ligger i en egen worktree på grenen `runde13` (ikke committet):

```powershell
cd C:\Users\hakon\repos\FretLogic-runde13
.\build.cmd        # bygg + tester
.\build.cmd run
```

## Tillegg etter runden (grenen `fix-record-button`)

- **Opptak, enklere:** bare opptaksknappen i transportlinja og ringen på et spor. Verktøylinjeknappen, *Record a Layer* og *Arm for Recording* er fjernet. Opptaksmenyen viser hvilket spor opptaket havner i, og pila ved knappen er ryddet opp.
- **Quick legato (Ctrl+L):** hver note varer til neste note starter, som i FL Studio. Gjelder utvalget, ellers alle noter, og finnes også som knapp. Loop er flyttet til Ctrl+Shift+L.
- **Loop-området** tegnes svakt over opptakene, og kantene kan dras (Alt gir fri plassering).
- **Page › Layout-menyen:**
  - *Show What Repeats* fargelegger første gang med «×N» og gjentakelsene med «= takter» eller «≈ takter».
  - *Write Repeats Once* kondenserer arket. Spillehodet går da over de gjentatte taktene igjen ved hver runde.
  - Antall takter per rad: flytende, eller 2–8.
  - *Show Note Values* slår rytmen av og på.
  - PDF-dialogen bruker de samme innstillingene.
- **Tester:**
  - 187 testtilfeller er grønne.
  - Røyktester:
    - `--smoke-view clips` dekker nå også loop-området (høyredrag, begge kantene);
    - `--smoke-layout` er ny;
    - `--smoke-record` er fortsatt OK.
