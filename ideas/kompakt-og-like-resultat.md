# Kompakt side og «Select Alike» (16. desember 2026)

Utgangspunktet var PDF-en av *Bloom* (61 takter). Formen er A (1–16), B (17–32), B' (33–48) og A' (49–61). B' er nesten lik takt 17–30 og har en ny slutt i 47–48. Den gamle repetisjonsfunksjonen tok bare blokker på 1–8 takter som gjentas rett etter hverandre, og 1./2. ending bare når siste takt var ulik. Derfor fant den bare små biter og aldri den store gjentakelsen.

Valgene dine: (1b) nesten like takter foreslås gjort like i stedet for å slås sammen med ≈; (2) en seksjon som kommer igjen senere er et valg, fordi det kan være forvirrende å hoppe i notene; (3) uthevingen av like steder vises bare når du slår den på.

## Compact

- **Én knapp**, *Compact*, i verktøylinja i Page. Den erstatter *Show What Repeats*, *Write Repeats Once* og de tre toleransevalgene. PDF-eksporten bruker samme valg.
- **De lengste stykkene først.** Alle mulige sammenslåinger i hele låten veies, og de som sparer flest takter velges først:
  - et stykke på 2–32 takter som spilles igjen med en gang («3x»);
  - eller et stykke som spilles to ganger med ulik slutt, med 1. og 2. ending på 1–4 takter.

  En enkelt takt slås aldri sammen alene.
- **En seksjon som kommer igjen senere** (minst 4 takter): *Layout*-menyen har tre valg:
  - skriv den ut igjen;
  - skriv den ut med en tynn klamme som sier «= bars 9–12» (standard);
  - erstatt den med én kort takt som sier «Play bars 9–12».

  Taktene det pekes til får taktnummeret sitt skrevet over seg.
- **Nesten like takter.** En takt som ville blitt slått sammen hvis den var lik en annen, får et ≈-merke på skjermen (ikke i PDF-en). Det gjelder når taktene skiller seg med én note eller bare med teknikk eller notelengde.
  - Holder du musa over merket, lyser notene som er ulike opp i begge taktene.
  - Klikker du, får du en meny: *Make Bar 22 Like Bar 6* eller omvendt. Valget kan angres, og passasjen slås da sammen.
- En ending på flere takter får én klamme over alle taktene.

## Select Alike

- **Edit › Select Alike** (Ctrl+Shift+A) legger til alle takter som har de valgte notene på samme sted i takten. Kommandoen finnes også som knapp blant noteverktøyene og i høyreklikkmenyen.
  - Det som telles likt: samme streng, bånd og teknikk, med samme avstand mellom notene.
  - Notene kan ligge inntil en 64-del unna gridet.
- Etterpå gjelder redigeringen alle stedene:
  - en teknikk (H, /, B, …);
  - Ctrl+↑/↓;
  - et bånd du skriver inn: det endrer *samme note* på hvert sted, så 3-eren blir 4 overalt mens 2-eren står.

  Alt angres med én Ctrl+Z.
- **Edit › Highlight Alike** er av som standard. Når den er på, får de like stedene en svak aksentbakgrunn mens du har noter valgt, uten at de velges.
- **Retting:** H eller / på et valgt løp (2-eren og 3-eren) legger nå teknikken bare på den senere noten. Før ble 2-eren også en slide fra noten foran utvalget. Etter Select Alike teller et løp bare innenfor hvert sted, også når to steder ligger rett etter hverandre.

## Tester og røyktest

- `fl_tests`: 228 testtilfeller, alle grønne (kjørt fra `build/`).
  - Ny fil `test_compact`, med 7 tilfeller. Se tabellen i DEVELOPMENT.md.
  - `test_round13` er oppdatert. Fire like takter blir nå `|: A A :|`, og toleransetesten bruker stykker på to takter. Testen for *Show What Repeats* er fjernet sammen med funksjonen.
- `--smoke-view compact` gikk gjennom med alle 24 sjekker (RESULT ok), med ekte klikk:
  - Compact-knappen;
  - ≈-merket (hover og klikk, «Make Bar 22 Like Bar 6»), og etterpå 36 → 22 takter;
  - de tre valgene for seksjoner;
  - Select Alike: klikk og Shift+klikk, `/` og `4`, og angring.

  Skjermbildene er kontrollert.

## Ikke testet

- Din egen *Bloom*-fil. Den er ikke lagret som `.fretlogic`, så tallene over er lest av PDF-en. Kjør Compact på den og se hvilke ≈-merker du får.
- Ctrl+Shift+A som ekte tastetrykk. Røyktesten utløser menykommandoen, mens snarveien er satt på den samme handlingen.
- Utskrift av «Play bars»-takter og «= bars»-klammer i en ekte PDF. Bare skjermbildet er sett, men det er den samme tegnekoden.
