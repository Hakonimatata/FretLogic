# Feilretting: klipp-for-klipp-transkripsjon og spillehodet (6. desember 2026)

Ikke en Description.md-runde, men en feilmelding: «når jeg klipper i opptakene og stykkevis transkriberer dem, blir det forskjellige tempoer, og timingen på notene blir forskjellig. Spillehodet henger heller ikke med.»

## Hva var galt

| Feil | Årsak | Retting |
|---|---|---|
| Notene i klipp 1 klemt sammen til noen få steder, takt 1 nesten 20 s lang | Tempokartet ble laget av det **første** klippet som ble analysert (her 17,4–26,8 s). Alt før det klippet havnet foran takt 1. Etter at takt 1 ble flyttet til 0, ble det første «slaget» 17,9 s langt (autosaven hadde slagene `[0, 17.89, 18.35, …]`), og 1/16-rutenettet i det slaget var 4,5 s. | En analyse av et klipp, spor eller loop-område sporer nå tempoet på nytt fra **alle** noter som er funnet så langt, så lenge tempoet bare kommer fra slike delanalyser. Hver sammenhengende del spores for seg, og hull som ikke er analysert, får jevne slag. Takt 1 havner ved første note i sangen. |
| Noter fra en tidligere analyse fikk feil tid når tempokartet ble laget på nytt | Bare de nye notene ble lagt på det nye kartet. Gamle noter (og redigerte) beholdt tick-posisjonen fra det gamle kartet. | Alle noter beholder tiden sin i opptaket og legges på det nye kartet når det endres (også ved ny analyse av hele opptaket). |
| Et kjempeslag foran første slag når takt 1 flyttes langt fram (*Set Bar 1*, dra takt 1-merket) | `buildTempoMap` satte takt 1 og så første sporede slag rett etter hverandre. | Jevne slag i mellom (bare når hullet er lengre enn et holdt slag, så rubato-resultatene er urørt). |
| Noter før takt 1 når du har satt tempoet selv | Et tempo du har satt, beholdes, men notene før takt 1 havnet på første slag. | Hele takter legges foran takt 1, slik at taktstrekene står der de sto. |
| Spillehodet i Timeline-visningen sto stille | Ved lav zoom flytter spillehodet seg under 1 px per tikk. Koden husket hvert lille steg som «tegnet», så stripa ble aldri tegnet på nytt. | Posisjonen huskes først når stripa faktisk er tegnet på nytt. Waveform og Timeline husker den bare når hele spillehodet var med i tegningen. |
| Tidsetikettene i waveform-linjalen kunne ligge oppå hverandre | Avstanden ble regnet ut fra bredden til den visningen som sist endret størrelse. | Avstanden følger zoomen (minst ca. 70 px), og etikettene går helt ut til høyre kant. |

## Regler

- Et tempo fra **hele opptaket** eller et tempo **du har endret** (tempo, tap tempo, ÷2/×2, konstant eller følg framføringen, takt 1, taktart) beholdes når du analyserer et klipp. Feltet `analysis.tempoFromSections` i prosjektfila styrer dette. Eldre filer der siste analyse var en del, regnes som «fra deler», så den neste klippanalysen retter et ødelagt kart.
- Analyse av hele opptaket etter klipp gir hele opptakets tempo igjen.

## Tester og røyktest

- `fl_tests`: 173 testtilfeller, alle grønne (kjørt fra `build/`). Seks nye i `test_clip_tempo`:
  - Første klipp gir et kart over hele opptaket.
  - Neste klipp sporer tempoet på nytt, og notene fra begge klippene ligger på pulsen uten å klemmes sammen.
  - Et tempo fra hele opptaket og et tempo du har satt, beholdes.
  - Hele opptaket etter klipp.
  - Takt 1 flyttet langt fram.
  - Flagget gjennom prosjektfila, også gamle filer.
- Ny røyktest `--smoke-view sections` på Army Dreamers, med samme klippgrenser som i autosaven din:
  - Etter klipp 3: 131,4 BPM, takt 1 ved 17,46 s, lengste slag 0,477 s.
  - Etter klipp 1: 65,7 BPM i 3/4 (som fasiten), takt 1 ved 0,57 s, lengste slag 0,936 s.
  - Ingen note mer enn 49 ms fra der den ble spilt. 63 noter i klipp 1 fordelt på 35 rutenettposisjoner.
  - Spillehodet flyttet i 150 steg under én piksel: både gammel og ny kolonne ble tegnet på nytt.

## Ikke gjort

- Noter følger ikke med når du flytter et klipp etter at det er analysert. Notene står der lyden var da den ble analysert.
- Delene sporer tempoet hver for seg når det går mer enn ca. 2,5 s uten noter (eller 5 slag). Innenfor én analyse av hele opptaket er ingenting endret.
