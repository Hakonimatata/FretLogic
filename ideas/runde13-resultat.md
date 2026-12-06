# Description.md «Runde 12»: klipp kan ikke overlappe i samme kanal (6. desember 2026)

Fila heter runde13 fordi nummereringen ligger ett hakk foran (se [runde12-resultat.md](runde12-resultat.md)).

## Kort oppsummert

| Ønske | Resultat |
|---|---|
| Et lydklipp kan ikke dras over et annet i samme kanal, men skal stoppe inntil det | Klipp overlapper aldri i samme spor. Drar du et klipp inn i et annet, stopper det kant i kant med det. Drar du videre, til mer enn halvveis forbi, hopper det over til ledig plass på andre siden. Slik kan du fortsatt bytte rekkefølge på klipp i samme spor. Det samme gjelder når du drar et klipp til et annet spor: det legges på nærmeste ledige plass der. Trimming av kantene stopper også mot naboklippet. |

## Slik virker det

- Regelen er «nærmeste ledige plass»: klippet havner der det passer i sporet, så nær musa som mulig. Mens du drar inn i naboen, er det nærmest å ligge kant i kant. Først når du har dratt mer enn halvveis forbi, er plassen på andre siden nærmere.
- Et hull som er for lite til klippet, hoppes over. Etter siste klipp er det alltid plass.
- Snap til rutenettet gjelder fortsatt. Kant-i-kant-plasseringen vinner over snap, så klippene alltid ligger helt inntil hverandre uten glipe eller overlapp.
- Andre spor stopper ingenting: klipp i forskjellige spor kan godt ligge samtidig i tid.
- Regelen sitter i `app/clips` (`freeClipStart`, `clipRoom`). Både forhåndsvisningen mens du drar og selve flyttingen og trimmingen bruker den, så den gjelder uansett hvor et klipp flyttes fra.
- Eldre prosjekter som allerede har overlappende klipp, åpnes som før. En trimming tvinger dem ikke fra hverandre. Flytter du et av dem, legges det på ledig plass.

## Tester og røyktest

- `fl_tests`: 167 testtilfeller, alle grønne (kjørt fra `build/`). Fire nye i `test_round12`:
  - Stopper inntil klippet før og etter.
  - Hopper over når du drar langt nok.
  - Til et annet spor havner klippet på ledig plass, og andre spor sperrer ikke.
  - For små hull hoppes over.
  - Aldri under 0 s.
  - Trimming stopper ved naboen.
  - Gamle overlapp tvinges ikke fra hverandre av en trimming.
- Endret test: i `test_clips` vokste høyre del av et splittet klipp tilbake til 2 s, altså oppå venstre del (0–3 s). Nå stopper den på 3 s, som er nettopp det nye ønsket.
- Ny røyktest `--smoke-view clips` på Army Dreamers med ekte musehendelser (Alt = uten snap). Opptaket deles i A [0, 10] og B [14, 78,1]:
  - Trim A sin høyrekant til 16 s: A slutter på 14,000 (stopper ved B).
  - Angre, flytt B −2 s: B starter på 12,000 (fri plass).
  - Flytt B −5 s til: B starter på 10,000 (kant i kant med A).
  - Skjermbildet viser B helt inntil A.

## Ikke testet

- Drag med snap på (røyktesten bruker Alt). Snap kjøres før regelen og bruker samme kode som før.
- Hoppet over et klipp er testet i enhetstestene, men ikke med mus i røyktesten.
