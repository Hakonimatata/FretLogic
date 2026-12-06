# Description.md «Runde 11»: lydfiler som referanse, analyse fra klipp i timelinen, splitt, volum per kanal og farge per kanal (6. desember 2026)

Fila heter runde12 fordi nummereringen ligger ett hakk foran (se [runde11-resultat.md](runde11-resultat.md)).

## Kort oppsummert

| Ønske | Resultat |
|---|---|
| Lydfiler kun som referanse | **File › Import Audio as Reference…** legger fila på et eget spor (lane) som høres, men holdes utenfor når opptaket analyseres. Et spor kan også gjøres til referanse senere: høyreklikk navnet til venstre i timelinen › *Reference Only*, eller trykk **R** i mikseren. Waveformen tegnes i sporets farge og merkes REF. |
| Analysere fra lydfila i timelinen | **Analyze** følger det du har valgt i timelinen: loop-området i valgt spor, ellers valgt klipp eller spor, ellers hele opptaket. Knappen sier hva den skal lytte til («Analyze Clip», «Analyze Loop in Lane 2» …). Den finnes i venstre panel, i transportlinja og som Ctrl+Shift+R. Høyreklikk et klipp for *Analyze Clip* og *Analyze Loop Range in This Lane*, eller høyreklikk et spornavn for *Analyze This Lane*. |
| Bare notene fra området eller kanalen | En analyse av et klipp eller spor erstatter bare notene det sporet ga før, i det området. Andre spor og noter du har redigert blir stående. Tempoet beholdes. Noter som allerede står i taben (samme tone på samme sted) legges ikke inn to ganger, og statuslinja sier hvor mange som ble lagt til. |
| Splitt-knapp | ✂ i transportlinja deler klippene under spillehodet (som S). Er et spor valgt, deles bare det. Velg så den ene delen og trykk Analyze. |
| Fjern «Recording» i venstre panel | Fjernet. Filnavn og lengde står nå på én linje under prosjektet. *Store audio in the project* er flyttet til **File › Store Audio in Project**. |
| Importere rett inn i timelinen først | **Import Audio** (Ctrl+I, ⤓ i transportlinja eller slipp en fil) legger fila i timelinen. Har prosjektet ingen lyd, blir fila opptaket. Har det lyd fra før, blir fila et nytt spor. Ingenting erstattes, og ingenting analyseres før du ber om det. |
| Volum per kanal | Fantes delvis fra før: volum for sporene opptak, tab og metronom, og *Clip Gain* per klipp. Nytt nå er volum, mute og referanse per **spor (lane)**. Når det er mer enn ett spor, dukker *Recording lanes* opp i Mix-kortet med en fader, M og R per spor. Høyreklikkmenyen på spornavnet har det samme. Alt lagres i prosjektet og kan angres. |
| Generert note har en annen shade | Farge per kanal (som du valgte). Spor 2 og utover har hver sin farge (fiolett, grønn, rosa, gul, blå, lime): stripe og navn i timelinen, klipphodet og faderen i mikseren. Noter analysert fra sporet får et svakt skjær av samme farge i Timeline, Page (også hvit papirvisning på skjermen) og Piano Roll. PDF-eksporten er uendret. Spor 1 (opptaket) gir ingen farge, så vanlig analyse ser ut som før. |

## Slik henger det sammen

- **Spor (lane)** har nå innstillinger i prosjektfila (`lanes`: navn, volum, mute, referanse). Hver note husker hvilket spor den ble analysert fra (`sourceLane`). Eldre prosjekter åpnes som før.
- **Hele opptaket** (Ctrl+R / *Whole Recording*) lytter til alle spor som ikke er mutet eller referanse, med sporvolumet. Noter som et referansespor eller et mutet spor ga, blir stående.
- **Et klipp eller spor** analyseres alene med fullt volum, også når sporet er mutet eller referanse: du ba om akkurat den lyden. Et klipp som selv er mutet, analyseres aldri.
- Lyden for analysen mikses i bakgrunnen. GUI-en fryser ikke.
- **Sporvolum** gjelder også det du hører. Fader-drag oppdateres maks hver 120 ms, så ikke hele sangen mikses på nytt for hver piksel.
- Velg et spor ved å klikke navnet helt til venstre i timelinen (klikk igjen for å fjerne valget). Valgt spor får lys bakgrunn, og navnet lyser i mikseren.
- Importerte klipp heter nå som fila. Innspilte tagninger heter fortsatt «Take N».

## Tester og røyktest

- `fl_tests`: 163 testtilfeller, alle grønne (kjørt fra `build/`, der lydbanken finnes). Fire nye i `test_round11`:
  - Sporinnstillinger og `sourceLane` gjennom prosjektfila, også gamle filer uten feltene.
  - Sporvolum og mute når fram til miksen.
  - Hva hver analyse lytter til: miks, spor, klipp og splittet klipp.
  - En analyse av ett spor erstatter bare sitt eget og beholder tempoet. Opptaksanalysen beholder notene fra referansesporet.
- Ny røyktest `--smoke-view lanes` på Army Dreamers, med samme WAV importert som referanse:
  - Lanes = 2, og referansesporet er utenfor miksen.
  - Sporvolum −6 dB.
  - Knappen viste «Analyze Loop in army_dreamers».
  - Analysen av 10–20 s i spor 2 ga «7 notes added (40 were in the tab already)». Notene fra spor 1 sto urørt (374), og angre-teksten var «Analyze army_dreamers».
  - Skjermbildet viser sporstripene, REF −6, Mix-kortet med sporstriper og de nye notene i takt 7.

## Ikke testet

- Høyreklikkmenyene (spor og klipp) og klikk på spornavnet er ikke trykket med mus i røyktesten. De kaller de samme funksjonene som røyktesten bruker.
- Fargeskjæret er sett i Timeline, men ikke i Piano Roll og Page under denne røyktesten.
- Med samme lydfil som referanse er de fleste notene allerede i taben. Et ekte eksempel (f.eks. en egen gitarstemme på spor 2) gir flere nye noter. Det er ikke prøvd.
- Spor 1 kan også gjøres til referanse. Da analyserer *Whole Recording* bare de andre sporene. Det virker, men knappen sier fortsatt «Analyze Recording».
