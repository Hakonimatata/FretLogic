# Description.md «Runde 9»: lyd og reverb med knotter, animasjoner, temafeil (5. desember 2026)

Fila heter runde10 fordi [runde9-resultat.md](runde9-resultat.md) beskriver Description.md «Runde 8».

## Kort oppsummert

| Punkt | Resultat |
|---|---|
| Lyd-GUI med knotter og visualisering | *Guitar sound* har knotter i to rader: Tone (Tone, Attack, Body, Sustain og den nye **Release**) og Feel (Variation, Dynamics, Detune, Strum, Timing). Over knottene er en ekte note som valgt gitar spiller, delt i sonene Attack, Sustain og Release. |
| Reverb som en liten plugin | Frontplate med skruer, av/på-knapp med LED, rom-presets med ‹ ›, en visning av reverbens svar på et klikk og fem knotter. |
| Animasjoner | Temabytte og visningsbytte toner over. F7, «Advanced settings» og forslagslinja glir. Knotter og visninger glir til nye verdier. Menyer og verktøytips toner inn. Alt kan slås av under *View › Animations*. |
| Temafeil | Verktøylinja mellom bølgeform og editor beholdt det gamle temaet. Nå styres den av temaet, og det samme gjelder skillelinjene i transportlinja, «▶ Tab/Original» og editor-splitteren. |
| Note-kortet (ønsket underveis) | Kortet har fast høyde i alle tilstander, så panelene under flytter seg ikke når du klikker en note. |
| Panel-animasjon (ønsket underveis) | Holder 60 fps i stedet for rundt 20 fps, og reagerer når du trykker ned. |

## Knotter

- Dra opp eller mot høyre for å skru opp. Musepekeren skjules og står stille, så du kan dra så langt du vil.
- Shift gir fin justering. Dobbeltklikk eller Ctrl+klikk gir standardverdien.
- Piltaster, Page Up/Down og Home/End virker også.
- Hjulet virker bare når knotten har fokus, slik som skyveknappene, så rulling i panelet aldri skrur på noe.
- Knotten lyser opp når du holder musa over den.
- Tone er en bipolar knott: buen går ut fra midten.
- Release har logaritmisk skala: x0.25 til venstre, x1 i midten og x4 til høyre.

## Konvoluttvisningen (Guitar sound)

- Viser en ekte A3 som er holdt 1,6 s og så sluppet. Den er rendret med valgt gitar og tone i bakgrunnen.
- Tidsaksen er delt i tre:
  - Attack: de første 100 ms, strukket ut så anslaget synes.
  - Sustain: mens noten holdes.
  - Release: 1,2 s etter at noten slippes.
- Dra i en sone for å skru på den sonens knott. Klikk for å høre noten, med reverb.
- Når en innstilling endres, glir bildet over til den nye formen.

## Release (ny lydinnstilling)

- `ToneSettings::release` er en faktor (0,25–4) på stemmens egen release. Den virker på både Karplus-Strong og SoundFont-stemmene.
- Den lagres som `playback/release`. Standard er x1, som gir samme lyd som før.

## Reverb-modulen

- Visningen viser reverbens svar på et klikk:
  - det tørre klikket
  - pre-delay-gapet, med en klamme
  - halen på dB-skala, der høyden følger Amount
  - en egen linje for diskanten, som viser Damping
  - DECAY: tiden halen bruker på å falle 60 dB (RT60, Schroeder-integrasjon)
  - to sirkler som viser stereobredden
- Tidsaksen bruker kvadratrot, så pre-delay og den tidlige delen får plass.
- Av/på husker hvilken Amount du hadde. Når reverben er av, er visningen og knottene (unntatt Amount) gråe. Skrur du opp Amount, slås reverben på igjen.

## Panel-animasjonen

- Før ble kolonnebredden endret i hver frame. Da måtte editoren i midten (bølgeform og tab-side) legges ut og tegnes på nytt hver gang, og det ble 4–5 bilder på 200 ms.
- Nå får editoren den nye bredden én gang. Deretter glir et ferdig tegnet bilde av panelet over et bilde av det som ligger under.
- Målt i røyktesten (`--smoke-log`):

  | Panel | Bilder | Lengste pause | Fra klikk til start |
  |---|---|---|---|
  | Høyre ut | 12 på 190 ms | 17 ms | 50–60 ms |
  | Høyre inn | 15 på 230 ms | 17 ms | 50–60 ms |
  | Venstre ut og inn | 12 / 15 | 17 ms | 40 ms |

- Pila på kanten reagerer når du trykker ned.
- En QSplitter tar inn alle nye barn som en ekstra kolonne. Derfor ligger bildet som glir på vinduet og ikke på splitteren. Crossfade-hjelperen har samme vern.

## Tester og røyktest

- `fl_tests`: 152 testtilfeller, alle grønne. Nye i `test_round9`:
  - Release forkorter og forlenger synthens klang etter at noten slippes. Den holdte delen er uendret.
  - Release virker også på samplede gitarer.
  - Decay øker med romstørrelse og er 0 når reverben er av.
  - Impulsresponsen starter med det tørre klikket og er stille til pre-delay.
- `--smoke-sound-dialog out.png --smoke-log log.txt [prosjekt]` sendte disse musehendelsene:

  | Handling | Resultat |
  |---|---|
  | Dra Sustain 40 px | x1.00 → x1.20 |
  | Dobbeltklikk | x1.00 |
  | Dra Release-sonen | x1.00 → x1.52 |
  | Dra Size | 0,55 → 0,82, decay 1,2 s → 2,7 s |
  | Av/på | Amount 0 → 0,18 |

  Lydinnstillingene dine ble satt tilbake.
- `--smoke-theme Daylight` viste at verktøylinja mellom bølgeform og editor nå følger temaet. Det lagrede temaet ble satt tilbake.

## Ikke testet

- Crossfade og knotter som glir er bare sett i stillbilder.
- Uendelig dra med skjult musepeker er ikke testet. Røyktesten sender syntetiske hendelser, som ikke flytter pekeren.
