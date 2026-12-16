## Nye prompts

## Runde 1

- Fiks slik at kapo velges mer forståelig. Nå må jeg slette "No capo" og skive inn et tall. Kanskje heller en dropdown eller pil opp ned? Noe som er mer intuitivt. Gå over andre steder hvor tilsvarende forvirringer kan skje og fiks.

- Gjør timelinen med scrubbing osv lettere å bruke. La med dra markøren feks.

- Programmet bør fungere bra med fingerspill. Det er det jeg kommer til å bruke det til. Vi kan ha en benchmark av denne https://www.youtube.com/watch?v=PJILKqIUPh4&list=LL&index=1. Her har vi video av fasiten også, altså tabs helt i bunnen av videoen. Lagre fasiten i prosjektet i en benchmark mappe.


- Nå funker analyze ikke så bra. Du må finne ut noen bedre teknikker for å gjenkjenne sangen. Gjerne ta benchmark og prøv deg fram. Så kan du spille av det du har laget i tabs for sammenlikning etterpå. Mulig dette kan gjøres som en test når du forbedrer algoritmen eller kanskje en del av selve algoritmen? Flere noter samtidig bør være standard, men hva med å fargekode hvor sikker hver note er, så kan man heller filtrere bort noen?

- Sanger som analyseres og spilles av følger ikke alltid et fast tempo. Det kan være litt dynamisk. Det høres veldig robotisk ut og timing kan bli veldig off når den analyseres (låses til helt feil grid). Kan algoritmen finne tempo litt dynamisk, så kan vi heller velge å gjøre tempo konstant etterpå om vi vil (som en option).

- Jeg vil at tab editoren ser mer ut som et noteark. La meg gjøre den hvitt som et ark om jeg vil. Bruk symboler som er standard for tabs. Det skal være intuitivt å bruke og gjerne legg til en vektøylinje om det passer. Det skal se ut som et A4 ark helst som kan scrolles opp og ned slik at man ser det man printer.



## Runde 2

- Bedre tab eksport. Jeg vil velge å ha den ganske enkel om jeg vil. Den skal også ha med hver bar som en linje. Sjekk at linjer og tall blir fin størrelse i tråd med standard tabs man får kjøpt. Gå over og gjør den pen. Gi meg også en preview når jeg velger hva som skal med av tekst, symboler osv.

- Legg til en ny benchmark https://www.youtube.com/watch?v=3QX1X1RdF3U. Tabs er i videoen (kan være litt utydelig). Sjekk at det blir en til en så og si. Bruk tid på å ta i bruk flere teknikker dersom nødvendig. 

## Runde 3

- Ta hensyn til volumet hver note i fingerspill. Det er mye som er litt lavere volum, men som er en definert note. Jeg vil ta hensyn til dynamikken i spillingen når den gjenkjennes i analyseringen og spilles av.

- Bedre gitarlyd, litt mer organisk og realistik om du får til. Kanskje flere samples som spilles av litt på random. Jeg vil også velge tone, og få en litt rundere lyd om jeg vil. Gi meg mulighetene.

- Få inn en slider for reverb, og instillinger for reverben.

- Jeg vil ikke scrolle for å bytte "style" i "fingering" fordi det er sted jeg må scolle på og da bytter jeg med et uhell. Fiks alle slike tilfeller i gui.


- Nye benchmarks: https://www.youtube.com/watch?v=s0mHMk0m1Lk&list=LL&index=13, https://www.youtube.com/watch?v=THM8liAy6kM&list=LL&index=4, https://www.youtube.com/watch?v=CDHjy3hCu1E&list=LL&index=15, https://www.youtube.com/watch?v=1e6F_Ud_q4E&list=LL&index=41

- **Mål ferdigtrente gitarmodeller mot dagens analyse** (se detaljene under).

### Detaljer: måling av ferdigtrente gitarmodeller

**Mål:** Finn ut om en ferdigtrent gitarmodell gjenkjenner tab klart bedre enn dagens analyse, før vi eventuelt bruker uker på å trene en egen. Resultatet er tall og en anbefaling, ikke en ny funksjon ennå.

**Les først:** [ideas/bedre-tab-gjenkjenning.md](ideas/bedre-tab-gjenkjenning.md) (planen), [benchmark/README.md](benchmark/README.md) (hvordan vi måler, og dagens tall) og [ARCHITECTURE.md](ARCHITECTURE.md).

**Bakgrunn**

- FretLogic er kun til eget bruk, ikke kommersielt. Modeller med ikke-kommersiell lisens (CC BY-NC) er derfor greie å bruke.
- Dagens analyse: Basic Pitch → håndskrevne opprydningsregler → kvantisering → Viterbi for streng/bånd. Note-F1 er 0,87 på Army Dreamers, men reglene er tunet på akkurat den sangen, så tallet er for gunstig.
- Største kjente tap: indre stemmer en oktav eller tolvtedel over en ringende bass (ca. 34 noter).
- Ingen GPU nå. Alt kjøres på CPU, som holder til inferens på noen få sanger.

**Modeller som skal måles**

1. **xavriley/midi-transcription-models**, gitarmodellen (Hugging Face), kjørt med [hf_midi_transcription](https://github.com/xavriley/hf_midi_transcription). Gir noter (MIDI). README sier «monophonic only». Finn ut om det stemmer på fingerspill, for det avgjør om den er brukbar.
2. **danmor/guitab** (Hugging Face). Gir streng og bånd direkte og er trent på fingerspill. Vektene er CC BY-NC-SA 4.0, som er greit til eget bruk.

Bruksmåten er hentet fra README-ene og er ikke prøvd. Sjekk den selv.

**Hva som skal måles**

- Alle sanger i `benchmark/` med ferdig `reference.json`, inkludert de nye benchmarkene over hvis de er laget først. Er en referanse uferdig, si fra i stedet for å fullføre den.
- Samme skåring for alle modeller: den tidsuavhengige justeringen i `src/bench` (`scoreTab`). Den ryddigste veien er trolig å la `fl_bench` lese noter fra en fil i stedet for å kjøre Basic Pitch, slik at kvantisering, Viterbi og skåring blir identiske. Ikke lag en ny skåring som gir tall vi ikke kan sammenligne.
- Hver modell på to nivåer, så vi skiller modellkvalitet fra reglene våre:
  - a) rå noter fra modellen, uten opprydningsreglene (også for Basic Pitch),
  - b) hele kjeden, med reglene på.
- For guitab i tillegg: streng/bånd rett fra modellen mot streng/bånd fra vår Viterbi.
- GuitarSet (CC BY 4.0): note-F1 ved 50 ms med `mir_eval` på et utvalg, som en nøytral sammenligning. Basic Pitch og guitab er trent på GuitarSet, så skriv det ved tallene.
- Indre stemmer over ringende bass: finner de nye modellene dem?
- Velocity: gir modellene et brukbart volum per note? Det trengs til dynamikk-punktet øverst i runden.

**Rammer**

- Alt eksperimentelt i `research/` (Python, uv). Vekter og datasett i en gitignored mappe.
- Ikke endre standardoppførselen til programmet. Nye flagg i `fl_bench` er greit.
- Bygg med `.\build.cmd`, kjør benchmark med `sh tools/bench.sh`. Feiler bygget med «failed recompaction: Permission denied», bygger en annen økt i samme mappe: vent og prøv igjen, ikke slett `build/`.
- Ikke commit. Ikke tune terskler på en sang og rapporter tallet for samme sang som en uavhengig måling.
- Lar en modell seg ikke laste ned eller kjøre, stopp på den og rapporter. Ikke bytt til en annen modell uten å spørre.

**Leveranse:** `ideas/takmaling-resultat.md`, kort:

1. Anbefalingen først: bør en ny modell inn i FretLogic, og hvilken? Tommelfingerregel: minst 5 F1-poeng bedre enn dagens analyse på sanger reglene ikke er tunet på. Si også hva som taler imot.
2. Én tabell: modell × sang × nivå, med presisjon, recall, F1 og streng/bånd.
3. Hva de nye modellene finner som vi mister, og omvendt, med to–tre konkrete eksempler.
4. Hva som ikke virket eller ikke ble målt, og hvorfor.
5. Hvis en modell vinner: en kort plan for å bygge den inn (ONNX i C++, valgbar i analyseinnstillingene), hvor stor modellfilen er og hvor lang analysetiden blir på CPU.

Avslutt med en oppsummering til meg: hva som ble kjørt, hvilke tall som kom ut, og hvordan jeg kjører målingen selv.


## Runde 4

- Gjør gitarlyden mer organisk og mindre robotisk. Mulig du kan få til litt svak detune feks. Gjerne bruk noe samples du finner på nett feks. Trenger ikke syntetisere alt.

- Fiks en fin rødt ikon på record.

- Gjør så lydopptak er mer integrert med timelinen. La meg også klippe vekk eller overskrive visse deler av opptaket, eller legge på nye lag i høyden litt likt som fl studio, slik at jeg kan rette opp i ting, klippe og dra i timeline. Hent inspirasjon fra musikkprogrammer.

- I analyze bør den mest avanserte og beste modellen være default. 

- Legg til nye stilrene temaer. 

- Gjør det litt enklere å sette cursoren inne i "page" visningen. Kanskje la meg klikke litt til venstre for raden i arket så havner cursoren på starten. Finn en intuitiv løsning. 

- **Bedre strengvalg og gjenkjenning** (se [ideas/gjennomgang-gjenkjenning-og-strengvalg.md](ideas/gjennomgang-gjenkjenning-og-strengvalg.md) for funn, kilder og fulle prompts). Strengvalget blir rart i appen selv om benchmarken gir 95–98 % riktig streng/bånd. Årsaker funnet i koden, i prioritert rekkefølge:
  1. Skjulte noter (under konfidensfilteret) er med i fingersettingen (`optimize` i `src/app/editing.cpp`). Fingersett bare synlige noter, og kjør ny fingersetting når slideren slippes.
  2. Høydestraffen (0,6 per bånd) betales per note, ikke per posisjon, så hånda rømmer til åpen posisjon og bruker løse strenger midt i en melodi i 5. posisjon. Alle restfeilene på Sadness and Sorrow er av denne typen. La høyden koste ved inngang til en posisjon, og straff løs streng inne i en høy melodilinje.
  3. Klingende-konflikt bruker modellens offsets. Mål heller om strengen faktisk klinger ved neste anslag (`harmonicEnergy`).
  4. Fallbacken for uspillbare akkorder kan sette to noter på samme streng. Fjern heller den minst sikre noten til akkorden er spillbar.
  5. Lag først en «rar»-måling i `fl_bench`: store posisjonshopp, løse strenger i høye passasjer, fallback-tilstander, to noter på én streng. Tune kun på Army Dreamers og Loneliness.
  Videre: lær vektene fra ekte tabs (DadaGP) med strukturert perceptron, prøv minimax-Viterbi, og kjør capo/stemming-gjetningen automatisk etter analysen.

- **Skjulte noter fra mønstre.** Bruk gjentatte takter (`tab/repetition`), faste bass/melodi-par på slagene og akkordformen hånda står i til å *foreslå* noter som mangler, og godta dem bare når lyden støtter det (harmonisk energi etter anslaget, lav modellaktivering, ingen overtone-forklaring). Mål rekall og presisjon separat på held-out-sangene.



## Runde 5

- Flere deler av GUI får ikke tema. Fiks dette.

- Jeg vil at record ikke gir et nytt vindu, men er integrert direkte, slik at det dukker opp live i timelinen. Da kan jeg recorde over en kanal og overskrive eller recorde på en ny kanal så tab blir mer komplekst. Jeg vil at du lager fin interaktiv og intuitiv gui og arbeidsflyt på dette.


- **Analyse ved syntese.** Nå som taben spilles med ekte samples, kan den brukes til å sjekke seg selv:
  1. Render taben med den samplede gitaren.
  2. Sammenlign spektrogrammet med originalen, takt for takt.
  3. Der forskjellen er stor, foreslå rettelser: legg til en note der originalen har energi som taben mangler, og fjern eller flytt en note der taben har energi som originalen mangler.
  4. Godta et forslag bare når det minsker forskjellen tydelig.
  5. Bruk samme sammenligning til å rangere alternative strengvalg der klangen kan avgjøre (løs streng eller bånd).

  Mål effekten på held-out-sangene på samme måte som før: minst 5 F1-poeng for å bli automatisk, ellers et forslag brukeren godkjenner.

- **Raske gevinster i analysen:**
  - *Flere varianter med stemming:* analyser også kopier som er forskjøvet ±1 halvtone og ±5 % i tempo, flytt resultatet tilbake, og behold noter flertallet finner.
  - *Kombinert konfidens:* en liten klassifiserer som bruker aktiveringen fra både Basic Pitch og gitarmodellen, harmonisk energi og støtten fra repetisjoner. Den skal gi en mer pålitelig konfidens til filteret og markeringen av vanskelige noter.
  - *Gjennomgang note for note:* en tast som hopper til neste usikre eller vanskelige note og spiller originalen og taben for akkurat den noten, slik at man raskt kan godta, rette eller slette.



## Runde 6


- Det er noen pull offs som ikke registreres virker det som. De notene har ikke en tydelig transient start, men jeg hører tydelig at noten endres, og jeg mener derfor at programmet også bør ha mulighet å finne ut av dette.

- Flytt avspilling tools opp til der lydopptaket er. Føler det hører mer hjemme der som en liten bar.

- La meg endre på gainen i hvert opptak jeg tar. Mikrofonen på pcen min er så svak og hjelper lite å sette max på recorden nede. 

- får man bedre resultat ved å stretche lydopptak ut i tid med algoritmer som holder noter som musikkprogram gjør, så kjøre modellen? Dette er basert på at jeg synes det er enklere, kanskje det er en teknikk vi kan undersøke?

- Mulighet for å lage en piano roll visning, hvor jeg kan legge inn noter, velge grid og alt det der, holde alt for ingen snapping feks. Jeg vil kunne se det som en annen view av tabs. Da kan jeg feks lage det jeg hører i piano roll, så vil tabs automatisk finne ut hvordan det er enklest å spille dette for hånd.

## Runde 7

- La meg markere noter i piano roll slik som i fl studio ved å holde ctrl og dra over flere (hvis jeg husker riktig)

- Gjør quality of life forbedringer der du finner

- Bruk litt tid på mer research. Ikke legg til noe som ikke forbedrer algoritmen, men prøv ut nye ideer som man hjelpe for F1 score for algoritmen. 



## Runde 8

- Undersøk andre trente modeller som vi kan få inn. Test F1 score på benchmarks. Eksempel er MuScriptor. Det kan nemlig hende jeg vil ta en sang som ikke er ren gitar, men få ut midien slik at jeg kan spille den.

- Nye vinduer som dukker opp, som feks sound, vil jeg ikke ha muligheten å minimere og maksimere. Det skal være et vindu som åpnes og fjernes. Gjør det enkelt. Gjelder også andre steder.

- Fiks så piano roll er enda bedre. Veldig likt so fl studio! Jeg vil ha høyreklikk for å fjerne noter, shift + høyre klikk for å mute dem (blir grå). Jeg er veldig vant til fl studio workflow og vil beholde den her.

- Gi meg en knapp som lar meg toggle hvordan playback er. Ofte vil jeg klikke en plass, trykke space for å spille av og stoppe. Da vil jeg at playhead går tilbake dit den startet. Gi meg dette valget, og ha det på som standard.

- Ved follow playhead, lag en kort animasjon som viser at vi flytter oss. Det hjelper øyet litt. Pass på at det er litt padding før den flytter.

- Vi kan flytte tempo og fingering innholdet til panelet til venstre. Det er ting jeg ikke bruker noe serlig, kanskje en gang, slike ting føler jeg kan stå til venstre, slik at man har en liten oppskrift fra topp til bunn for å få noe som fungerer raskt, så er fokuset over til editoren og hjelpeverktøy på panelet til høyre. Der passer noteinformasjon veldig godt. Kanskje vi kan flytte mix og sound til høyre under note, fodri da kan jeg slide opp og ned mens jeg jobber og lytter

## Runde 9

- Endre gui for sound og reverb. Jeg vil ha skurknapper der det gir mening, få en visualisering av attack, sustain, release osv. Reverb delen bør se ut som en liten vst fra musikkprogrammer. FÅ det veldig fint.

- legg inn stilrene animasjoner for en smooth opplevelse med gui.

- Tema er fortsatt litt buggy. Jeg bytter og den baren i midten forblir en annen farge. Fiks. 

## Runde 10

- Mix bør gjøres finere med gui, og litt mer funksjonell med hotkeys og en enkel hotkey for å fokusere på en av dem.

- Liten overlay på lyden som viser en ren linje for attack sustain og release feks. Oppå lydfilen. Kan du også fikse så jeg ser at attck endres? Mulig bug nå, men ser ikke noe forskjell. Virker som at det ikke er så mye forskjell når jeg endrer sustain heller. Fiks dette.

- Kjør en runde for å optimalisere ting. Eksempel vis jeg drar mange noter utover i pano roll står ting stille en stund. 


## Runde 11

- Jeg vil ha muligheten til å legge til lydfiler kun som referanse. Jeg vil også analysere etter noter, men hva med å gjøre dette fra selve lydfilen i timeline i stedet. Da legegs kun de notene fra det området jeg har klippet ut, eller den kanalen jeg har valgt.  Gi meg en splitt knapp også. Fjern derfor "recording" i venstre panel. Man bør importere det rett inn i timelinen først og deretter analysere enten hele klippet eller en seksjon man har skjært ut. Så vil jeg enkelt endre volum til hver kanal. Mulig det er der fra før, men sjekk. Sjekk hvordan resten av panelet til venstre kan tilpasses for å få til denne workflowen.


## Runde 12

- Man kan ikke dra et lydklipp over et annet i samme kanal, da skal det stoppe inntill det andre.

- vil det at jeg klipper et opptak i to og kjører analyze på hver am dem påvirke resultatet? Blir tempo likt? Sjekk dette og fiks mulige feil

## Runde 13

- Opptak skal ikke ha eget vindu, men skje direkte i timelinen: arm et spor (eller nytt spor), trykk record i transportlinja (start fra spillehodet med innteller), se bølgeformen vokse i sporet og live-notene i taben mens jeg spiller. Ved stopp blir opptaket et klipp (overskriv eller nytt lag etter valgt spor), som kan angres. Inngang og boost flyttes til Mix-panelet eller en liten meny ved record-knappen.

- Det tar litt tid før jeg kan spille av opptaket etter å ha importert det. Det er litt lag og jeg forventer at det skal fungere hvis det ikke er noe loading symbol. Se over dette og fiks.

- Noen ganger mister jeg lyden. Det skjer typisk når jeg lager et nytt prosjekt og importerer en ny fil

- Når jeg bruker A/B for å høre på opptaket kommer det fram en "original" tekst som flytter på gui og er veldig forstyrrende. Lag en indikator som ikke flytter på GUI.
tips
- Kan ikke fjerne en slide ved å klikke på slide. Noen ganger funker det ikke.


- Mulighet for å ta det som repiterer seg og kondensere pdf man lager. Undersøke hvordan vi kan ha en repeat funksjon?

## Runde 14

- Auto Legato knappen bør kun fungere på markerte noter.

- Jeg legger inn en piano note så hopper visningen nedover (mulig bare første note det skjen).

- Gjør innholdet i note litt mer kompakt i høyden. Scrolling i noteforslag scroller hele vinduet til panelet også. Finn en løsning. 

- jeg vil dra et opptak uten at en kanal dukker opp. Flytter på mye og er forstyrrende. La meg heller få en veldig tynn bar nederst med "+" som jeg kan dra den inn i så blir den en større kanal. Få med animasjoner som er smooth.

## Runde 15

- Samme vst plugin stil som reverb på de andre gruppene i panelene. Gjerne gi litt forskjellig shade og gjør dem litt gjennkjennbare. Mix kan gjøres mye kulere, slideren er fin, men mute og solo kan bli knapper.

- La boksen med note ha en fast størrelse i høyden som man kan justere med en bar, så kan man scrolle ned til reverb feks uten at note forsvinner helt.

- Få alle valgene i panelet til å være enkle kanpper i toolbar med ekstra instillinger feks. Ikke fjern noe funksjonalitet, bare fytt og lag en ryddig løsning på det. Gjør det fint i stil med resten og gi dem ikoner. Hold de gruppert og relativt kompakt. Få det til å se litt minimalistisk ut.

- Nå som flytter alt som er i panalet til venstre til toolbar, så kan vi flytte det som før var på høyre siden bare rett over på venstre side. Det føles mer naturlig

## Runde 16

- Bedre og mer organisk gitarlyder. Finn/lag noe bedre 

- Få inn chorus og ett par andre clean effekter. Feks lfo, vibrato osv. Man bør få lyst til å lage sanger her uten at gitaren er fysisk tilstede.

## Runde 17

- Endre visningen til at man drar musen til venstre så dukker audio panelet opp som et overlay. Det skal være fint animert inn, og alt det andre i bakgrunnen skal shades litt. Det skal ikke flytte på noe bak av noteark osv, men bare dukke opp over fra venstre. Vi kan egentlig flytte det til høyre i stedet. Likte det bedre. Når musepekeren går ut av panelet igjen så skal den animeres fint tilbake. Gjør også hele panelet litt mer kompak i høyden. Vil ikke scrolle.


- Endre tempo ikonet til et metronom ikon.

- Lyder: Acoustic steel og 12 string høres nesten helt like ut og har en mutet lyd som standard. Veldig lite høyfrekvent. Muffled lyd. Lchyanagi lydene har litt rar syntetisk attack. Finnes det ikke noen bedre lyder å bruke? Classical nylon sampled er best synes jeg 

- Envelope til lyd. Kan vi få den til å kontrolleres mer som feks xfer serum? Jeg er vant med det og vil ha det litt inspirert av det.


## Runde 18

Bedre effekter:
- Delay: Stereo offset, ping pong, vanlig osv.
- 

- Fjern mute og solo fra mix. Det blir redundant, vi har det i toolbaren som oppnår helt det samme.

- Mulighet for video export av lyd og tabs som spilles av samtidig. Man velger selv om man vil ha originallyd eller innspillt.


- Den knappen som expander editoren bør egentlig bare skjule hele linjen for opptak dersom det ikke er noe opptak der. Litt av grunnen til det er at man skal bruke programmet kun som en editor og lage sanger uten referanselyd.

- Jeg vil flagge områder som det startflagger gjør. Da får jeg 1 på start, så kan jeg legge ned nye flagg som blir nummerert. Da kan jeg bruke en hurtigtast for å spille av fra et flagg. Lag denne hurtigtasten (med nummer fra keyboard på ett vis).

- La meg lagre presets for lyd og effects chain. 


## Runde 19

- Finn ut om rendering av audio kan bli raskere og mer responsivt. Jeg endrer feks lyden og en effekt så tar det litt tid før endringen høres. Kan dette gjøres bedre?

- Page visningen i darkmode får en litt rar svart ramme rundt seg. Fiks dette. Det hadde uansett vært kult med litt shade bak den, så den popper litt ut. Kan du fikse det?

- "... to save" virker litt rart. Få en finere knapp for å lagre preset.

- Page har en tendens til å flytte seg (bli scrollet nedover) når jeg går ut og inn av den. Fiks dette.


## Runde 20

- Når jeg legger ned noter i timeline og page så vil jeg at duration huskes fra sist note jeg la ned. 

- når jeg har en note markert så kan jeg bruke ctrl opp og ned for å bytte streng som er veldig fint, men kan vi også få pil høyre og venstre for å flytte den i tid langs gridet?


## Runde 21

- Når jeg gjør live recording så hoper alle notene seg opp på "page" visningen, fordi den ikke utvider seg live. Kan vi fikse dette? Kan vi også få en live visning i piano roll?


- Gi meg muligheten å legge strekke deler i opptaket lineært for å fikse opp i timingen av opptaket. Da setter jeg feks ut en marker tre steder i opptake og flytter på den i midten, da komprimeres den på den ene siden og strekkes på den andre og timing kan fikses enkelt. 

- En litt fin loading indikator når notene transkriberes etter å ha spilt dem live.


- Bug? Når jeg markerer et område og tar opptakk så går playhead fra området mens lydopptaket skjer fra begynnelsen. Ta det i det markerte området som default og lag nye kanaler dersom loop er på. Hvis loop ikke er på så stopper den bare å ta opp når vi er utenfor markert område.

