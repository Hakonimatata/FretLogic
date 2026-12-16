# Runde 21: resultat

Ligger på grenen `compact-alike`, og ingenting er committet. Samme arbeidskopi har også *Compact*/*Select Alike*-arbeidet ([kompakt-og-like-resultat.md](kompakt-og-like-resultat.md)).

## Fra Description.md

1. **Live-noter hopet seg opp på Page.**
   - Siden vokser nå mens du tar opp. Den holder seg alltid to takter foran opptaket.
   - Notene du spiller havner derfor i sine egne takter, ikke stablet på slutten av siden.
   - Når opptaket er transkribert, får siden tilbake sin vanlige lengde.
   - Teknisk: `LayoutOptions::minEndTick`, og `PageView::followLiveTake`.
2. **Live-visning i piano roll.**
   - Live-notene vises som røde rammer på tonehøyde-radene, akkurat som i Timeline og Page.
   - Piano roll ruller opp eller ned slik at notene alltid er synlige.
3. **Strekke deler av opptaket lineært (warp-markører).**
   - Slik setter du en markør:
     - dobbeltklikk i bølgeformen til et klipp, på en note;
     - eller høyreklikk › *Warp*.
   - Sett markører på tre noter og dra den midterste. Da skjer dette:
     - lyden på den ene siden presses sammen, og på den andre siden strekkes den, i rette linjer;
     - tonehøyden beholdes (WSOLA, samme metode som hastighetsknappen bruker);
     - mens du drar, vises farten på hver side, for eksempel 77 % og 143 %.
   - Markøren snapper til gridet. Hold inne Alt for å flytte fritt.
   - Grenser:
     - markøren holder seg mellom naboene sine;
     - et stykke kan strekkes eller presses høyst 4 ganger.
   - Dobbeltklikk på en markør fjerner den.
   - *Warp › Clear Warp Markers* fjerner alle markørene i klippet.
   - **Notene følger lyden.** Noter som er transkribert fra samme kanal, flytter seg med lyden og snapper til gridet på nytt. Når du retter timingen i opptaket, rettes altså taben også.
   - Hver endring er ett angresteg, og markørene lagres i prosjektet.
   - Du kan dele, trimme og klippe et warpet klipp, og timingen blir beholdt.
4. **En fin lasteindikator under transkripsjon.**
   - Området som transkriberes lyser opp i bølgeformen, i Timeline og i piano roll.
   - I bølgeformen sveiper et mykt lys over området, og en liten pille med spinner viser «Transcribing… N %».
   - Page viser pillen øverst i det du ser.
   - Etter et opptak blir live-notene stående, falmet og stiplet, til de ekte notene kommer.
   - Med *View › Animations* slått av står alt stille. Båndet, pillen og prosenten vises fortsatt.
5. **Bug: playhead hoppet til det markerte området, mens lyden ble tatt opp fra playhead.**
   - Årsak: når loop var på, flyttet transporten avspillingen til loop-start. Opptaket ble likevel plassert der playhead sto.
   - Nå starter opptaket alltid ved starten av det markerte området.
   - **Med loop på:** området spilles om og om igjen. Hver runde blir et eget klipp på en egen kanal («Pass 2», «Pass 3», …), og alle klippene kommer fra samme opptak. Det siste hele passet høres, og de andre er dempet så du kan sammenligne. Én Ctrl+Z fjerner alle.
     - Bølgeformen viser hvilket pass du er på.
     - Bare passet som høres, transkriberes.
     - En rest kortere enn 1 s på slutten kastes.
   - **Med loop av:** opptaket stopper av seg selv ved slutten av området.

## Ekstra rettelser underveis
- Bølgeformpanelet er nå høyt nok for opptil fem kanaler.
  - Før havnet kanal 4 under kanten når lanene allerede var på minstehøyden. Det ble lett et problem med loop-opptak.
- Klippvolum over +12 dB ble lest inn som +12 dB når du åpnet et lagret prosjekt. Nå leses det inn riktig, opptil +24 dB.
- Hinten for tom side («Empty page – …») vises ikke lenger oppå notene mens du tar opp.
- Når du dobbeltklikker for å sette en markør, flyttes playhead dit. Før tok neste trykk på markøren tak i playhead. Nå vinner markøren.

## Tester
- `test_round21` (9 nye testtilfeller), alle ok. De dekker:
  - loop-pass: oppdeling, kanaler, hvilket pass som høres, kort rest og ett pass;
  - warp-kartet: å dra den midterste markøren, grenser, siste markør, fjerne og tømme;
  - deling, trimming og klipping av et warpet klipp;
  - at notene følger lyden;
  - miksen: lyden flyttes til markøren, og tonehøyden er fortsatt 1 kHz;
  - lagring av prosjektet;
  - at transporten looper i fri kjøring.
- `--smoke-view round21`: bruker simulert input og ekte museklikk og dobbeltklikk i et nytt prosjekt. Alle 28 sjekkene var ok.
  - Bildene viser siden med live-noter i egne takter, live-noter i piano roll, «Transcribing»-båndet med falmede noter, og warp-dragingen med 77 %/143 %.
- Hele testsuiten: 237 testtilfeller, alle ok.

## Ikke testet
- Ekte mikrofon og lydkort. Alt opptak i testene er simulert input.
- Hvordan warpet lyd faktisk høres ut på ekte gitar. Testen sjekker bare at tonehøyden og tidspunktet stemmer for en tone.
- Loop-opptak med count-in på 1–2 takter. Røyktesten bruker 0.

## Etterpå: penere Layout-meny
Ønske: «Gjør layout menyen som kommer opp litt penere, og er litt rart å få "write it out again" valg som det der.»
- *Layout ▾* er nå et panel i stedet for en vanlig meny. Det står åpent mens du velger, så du ser siden endre seg bak.
- Valget for en del som kommer igjen senere er nå tre kort. Hvert kort har en liten skisse (A B A), et kort navn og én linje om hva det betyr når du leser:
  - **Print it in full:** skrives ut på nytt, akkurat som første gang.
  - **Print it in full, labelled:** skrives ut på nytt med en liten «= bars 9–12» over.
  - **Point back to it:** én kort takt med «play bars 9–12». Kortest side, men du må hoppe tilbake for å lese.
- Over kortene står *Compact* som avkrysning, så det er tydelig hvorfor kortene er grå når Compact er av.
- *Bars per row* er en rad med knapper (As many as fit, 2–8).
- PDF-dialogen bruker de samme kortene i stedet for nedtrekkslisten.
- Testet: `--smoke-view compact` åpner panelet med et ekte klikk, klikker kortet *Point back to it* og sjekker at panelet står åpent og at siden får 19 takter. Deretter klikkes *Print it in full*. Alle 29 sjekkene er ok, og bildet er sett. Hele testsuiten: 237 testtilfeller, alle ok.
- Ikke testet: PDF-dialogen med kortene er ikke åpnet i en test, bare kompilert.

## Etterpå: mute av kanaler, kopi av lydklipp, warp-zoom
Ønsker: «Kan du legge til at jeg enkelt kan mute en kanal? Litt fl studio style?», «la meg også dupplisere et lydklipp, og bruke ctrl c + ctrl v» og «Add warp marker flytter på viewen, den zoomer ut lydklippet».
- **Mute-bryter per kanal:** et grønt lys til venstre i hver kanal, som i FL Studio.
  - Klikk: mute eller unmute.
  - Dra over flere brytere: alle får samme tilstand. Det blir ett angresteg.
  - Høyreklikk eller Ctrl+klikk: solo, så bare den kanalen høres. Gjør det igjen, så høres alle.
  - *Solo Lane* finnes også i kanalmenyen.
- **Kopi av lydklipp:** marker et klipp og bruk Ctrl+C, Ctrl+X, Ctrl+V eller Ctrl+D. Det samme ligger i høyreklikkmenyen på klippet.
  - Ctrl+D legger kopien rett etter klippet.
  - Ctrl+V limer inn ved playhead, på valgt kanal. Står det noe der, havner kopien etter det, så et klipp dekker aldri et annet.
  - *Paste Clip Here* i høyreklikkmenyen limer inn der du klikket.
  - Kopien har samme lyd, volum og warp-markører.
  - Tastene gjelder klippet når bølgeformen har fokus eller ingen noter er markert. Ellers gjelder de notene som før.
- **Warp-zoom fikset:** hver ny miks (warp-markør, mute, klippvolum, flytting) zoomet ut til hele sangen. Nå tilpasses visningen bare når ny lyd åpnes eller importeres.
- **Opptaksringen** ble skjult bak markeringen på valgt kanal. Det er fikset.
- Testet:
  - 2 nye testtilfeller i `test_round21` for mute og solo og for kopi, lim og duplisering. Hele testsuiten: 239 testtilfeller, alle ok.
  - `--smoke-view lanemute` med ekte klikk, dra og høyreklikk på bryterne. Den sjekker også at warp-markøren beholder zoom og scroll etter ny miks, og at Copy, Duplicate og Paste legger kopiene riktig. Alle 24 sjekkene er ok, og bildene er sett.
- Ikke testet:
  - Ctrl+C/V som ekte tastetrykk. Røyktesten trigger menyvalgene.
  - At bølgeformen får fokus ved et ekte klikk i et aktivt vindu. Røyktesten kjører uten aktivt vindu.

## Etterpå: Shift+drag der noter møtes, playhead som snapper
Ønsker: «holde inn shift og dra mellom to noter som starter og endrer på samme punkt», som i FL Studio, og «få også playhead til å snappe til grid med mindre man holder inne alt».
- **Shift+drag der to noter møtes** (den ene slutter der den neste starter) flytter skjøten. Den første noten blir lengre eller kortere. Den neste starter der og beholder slutten sin.
  - Akkordnoter som slutter eller starter samme sted, flytter med.
  - Er flere noter markert, gjelder det bare de markerte.
  - Ingen note blir kortere enn ett gridsteg. Med Alt kan du dra fritt.
  - Markøren blir en delepil når du holder Shift over en slik kant.
  - Shift+drag midt på en note kopierer den som før.
  - Det blir ett angresteg: «Move where notes meet».
- **Playhead snapper til gridet** når du klikker eller drar i bølgeformen, Timeline-visningen og linjalen i piano roll. Med Alt havner den der musen er.
  - Bølgeformen og Timeline bruker prosjektets grid. Piano roll bruker sin egen snap-innstilling.
- Testet:
  - Nytt testtilfelle i `test_round21` for å finne skjøten og flytte den, med akkorder, grenser og markering. Hele testsuiten: 240 testtilfeller, alle ok.
  - `--smoke-view junction`: Shift-markøren, Shift+drag til slag 4, angre, Shift+drag i midten kopierer fortsatt, og playhead snapper med og uten Alt. Alle sjekkene er ok i tre kjøringer på rad.
    - En tidligere kjøring rett etter bygging feilet fordi visningen ikke var ferdig lagt ut. Testen venter nå og måler etter trykket.
  - `--smoke-view lanemute` sjekker playhead-snapping i bølgeformen. Ok.
- Ikke testet:
  - Playhead-snapping i Timeline-visningen med musen. Den bruker samme gridfunksjon som noteplasseringen der.
  - Shift+drag på skjøter med låste noter.

## Etterpå: nye ikoner, forslag til programikon
- De ti ikonforslagene er lagt inn i `src/gui/icons.cpp`: Analyze, Transcribe, Tuning, Lanes, Confidence, Select Alike, Warp, Let ring, Project og Follow.
  - Analyze er satt tilbake til det gamle ikonet (lydbølge med pluss). Plekteret passet ikke, siden programmet er mer rettet mot fingerspill.
  - Tuning så ut som et par briller i appen. Den er tegnet om som en stemmeskrue sett ovenfra, med stolpe, girhus og vinge.
- Ny utviklerkommando `--smoke-icons out.png` tegner alle ikonene i 16, 24 og 48 px og programikonet i 16–128 px. Jeg har sett på arket.
- Seks retninger for et nytt programikon er laget som en egen side, med dagens ikon til sammenligning. Valget venter på deg.

## Etterpå: nytt programikon og temaet Charcoal
- **Programikonet** er nå «Myk» i fargene «Korall på kull»: en korall F på en rund kullgrå flate, med fire strenger og et bånd bak.
  - Det tegnes i `appIconImage` i `src/gui/icons.cpp`. I 16 og 24 px er strekene litt tykkere, så strengene fortsatt synes.
  - `resources/fretlogic.ico`, `fretlogic.png` og installer-bildene i `resources/installer/` er laget på nytt.
  - Installer-veiviseren bruker også kull og korall nå: bakgrunn, gripebrett, fingersetting og «Logic» i ordmerket.
- **Nytt tema: Charcoal.** Nøytrale kullgrå flater fra ikonet, varm off-white tekst og korall `#ff6b57` som aksent.
  - Tekst på korall-knapper har kontrast 6.4:1. Sløyfeområdet er kjølig blått, så det aldri blandes med korallen.
  - Det ligger mellom Rosewood og Daylight i *View › Theme and accent colour…*.
  - Charcoal er nå standardtemaet ved ny installasjon (før: Rosewood). Har du valgt et tema selv, beholdes det.
- Rettet: byggemålene `icon` og `installer_art` lenket ikke lenger (de manglet `motion.cpp` og `dwmapi`).
- Testet:
  - Hele testsuiten: 240 testtilfeller, alle ok. Aksenttestene går gjennom alle temaer, også Charcoal: kontrast mot flatene og tekst på aksenten.
  - `--smoke-view theme` klikker nå også på Charcoal og sjekker korall-aksenten og kontrasten. RESULT ok. Jeg har sett på skjermbildene av vinduet og dialogen.
  - `--smoke-icons`: programikonet i 16–128 px. Jeg har sett på arket og på veiviserbildet.
- Ikke testet:
  - Selve installeren (`.\build.cmd package`) er ikke bygget. Bildene er laget, men ikke sett inne i Inno Setup.
  - Ikonet i Windows' oppgavelinje og Utforsker. Windows kan vise det gamle ikonet fra hurtigbufferen en stund.
