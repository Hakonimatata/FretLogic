# Description.md «Runde 8»: FL-piano roll, paneler som skyves inn, avspilling (5. desember 2026)

Fila heter runde9 fordi [runde8-resultat.md](runde8-resultat.md) beskriver Description.md «Runde 7».

## Kort oppsummert

| Punkt | Resultat |
|---|---|
| Andre modeller (MuScriptor) | **Målt.** Snitt-F1 på sangene vi ikke tuner på: small 0,916, medium 0,930. Gitarmodellen i appen har 0,916. Medium er best, men under kravet om +5 poeng, og den er treg på CPU. Ikke bygget inn. Droppet, se [muscriptor-funn.md](muscriptor-funn.md). |
| Vinduer uten minimer og maksimer | Alle dialoger i appen har bare tittel og lukk. Sound-vinduet og Mix-menyen er borte; innholdet ligger i høyre panel. |
| Piano roll som FL Studio | Høyreklikk eller høyre-dra sletter noter. Shift+høyreklikk demper dem (grå). Dra kanten på en valgt note, så endres lengden på alle valgte. Velocity-felt under rullen der du tegner velocity. |
| Tilbake til start | Ny knapp i transportlinja og *Playback › Return to Start on Stop*. På som standard: Space stopper, og avspillingsmarkøren går tilbake dit avspillingen startet. |
| Follow playhead | Visningen glir 260 ms (myk inn) når markøren er 8 % fra høyre kant, og lander med markøren 10 % fra venstre. |
| Paneler | Venstre: oppskriften fra topp til bunn (prosjekt, opptak, transkripsjon, stemming, tempo og fingersetting). Høyre: Note, Mix, Guitar sound, Reverb. Ingen docking lenger. Klikk pila på kanten eller knappene ytterst i verktøylinja for å skyve et panel inn og ut. |
| Tomt prosjekt | Tegn noter i piano roll uten opptak. Rader under stemmingen er skravert; en note der bytter til en stemming som når den (Drop D for D2). *Suggest Tuning & Capo…* virker fra 3 noter. |

## Piano roll

| Gjøre | Slik |
|---|---|
| Slette | Høyreklikk på en note, eller høyre-dra over flere (de blir røde og stiplete mens du drar). Ett angresteg. Ingen meny på notene. |
| Dempe | Shift+høyreklikk eller Shift+høyre-dra. Er alle allerede dempet, slås dempingen av. **M** gjør det samme i alle visninger, og høyreklikkmenyen i taben har *Mute*. |
| Lengde på mange | Velg notene og dra høyre kant på én av dem: alle får like mye lengre. Venstre kant flytter starten like mye på alle. Hver note beholder en minste lengde. |
| Velocity | Velocity-feltet under rullen (knapp i verktøylinja slår det av og på). Dra for å tegne. Med et valg endres bare de valgte. Én dragning er ett angresteg. |
| Oktav | Ctrl eller Shift + ↑/↓. |
| Under stemmingen | Radene fra laveste forhåndsstemming (D2 på seks strenger) og ned til stemmingens laveste tone er skravert. Verktøytipset sier hvilken stemming du får. |

Dempede noter blir i prosjektet og lagres (`"muted": true`). De spilles ikke av og kommer ikke med i PDF eller MIDI.
De vises grå i alle visninger.

## Paneler

- `ColumnSplitter` erstatter dock-vinduene: tre kolonner med et håndtak på hver side.
  - Dra håndtaket for å endre bredden.
  - Klikk pila midt på håndtaket for å skyve panelet inn eller ut (220 ms animasjon).
  - Dra panelet helt igjen for å skjule det.
- Et panel blir aldri smalere enn innholdet trenger, så det ruller aldri sidelengs.
- Bredde og om panelet er skjult, lagres mellom øktene (`layout/*` i innstillingene).
- *View › Left Panel / Right Panel* og knappene ytterst i verktøylinja gjør det samme.
- Verktøylinja kan ikke flyttes eller skjules, og høyreklikk på den gir ingen meny.
- Angre, Gjør om og zoom vises nå bare som ikoner, så linja får plass i 1600 px.

## Tester og røyktest

- `fl_tests`: 148 testtilfeller, alle grønne. Nye tester:
  - Endringer med samme flettenøkkel blir ett angresteg.
  - Valg av stemming som når en tone.
  - Demping.
- Røyktesten for piano roll (`--smoke-view piano --smoke-log`) har fått nye punkter:

  | Punkt | Resultat |
  |---|---|
  | Høyreklikk | 374 → 373 noter, angre → 374 |
  | Shift+høyreklikk | 1 dempet |
  | Dra kanten med alle valgt | 374 av 374 noter ble lengre, angre |

  Det som var der fra før, er uendret:
  - Velocity med Alt+hjul 0,58 → 0,48.
  - Tangenthøyde 16,8 → 28,8 → 16,8.
  - Utvidet visning 527 → 795 px.
- Skjermbilder viser begge panelene og venstre panel skjult.

## Ikke gjort

- Ikke testet:
  - Animasjonene (paneler og follow playhead). Røyktesten tar bare stillbilder.
  - Fjerningen av minimer og maksimer på ekte dialoger.
