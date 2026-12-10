# Runde 14: resultat

Grenen `runde14`, ikke committet. Den inneholder også tilleggene etter runde 13 (se slutten av `runde14-resultat.md`).

## Fra Description.md

- **Auto Legato virker bare på markerte noter.**
  - Ctrl+L og knappen endrer bare utvalget.
  - Uten utvalg skjer ingenting, og statuslinja sier «Quick legato: select the notes first (Ctrl+drag or Ctrl+A)».

## GUI-opprydding (punkt 1–3 fra forslagene)

1. **Én rad med knapper i stedet for to.**
   - Hovedverktøylinja er fjernet, og knappene har flyttet inn i transportlinja:
     - panelknappene i hver ende;
     - *Follow Playhead* som liten knapp etter «return to start»;
     - Undo og Redo;
     - én *Export ▾*-knapp med PDF og MIDI.
   - New, Open og Save ligger i File-menyen (Ctrl+N/O/S).
   - I et smalt vindu blir linja kompakt i stedet for å gjøre vinduet bredere: Analyze og Export viser bare ikon, og klokketiden skjules. Takt.slag står fortsatt.
2. **Ingen dobbeltknapper.**
   - Import og Analyze fantes både i verktøylinja og i transportlinja. Nå finnes de bare i transportlinja, der Analyze følger utvalget.
   - Det er bare én zoom: zoom og tilpass i editorlinja virker i alle visninger. I Timeline og Piano Roll zoomer de tidsaksen (bølgeformen følger med), i Page arket. Ctrl++, Ctrl+- og Ctrl+0 gjør det samme.
3. **Notekommandoene vises bare med utvalg.**
   - Uten utvalg står et dempet hint der: «Select notes for techniques, note values and legato».
   - Kommandoene er de siste i linja, så ingenting annet flytter seg. Røyktesten måler at expand-knappen står på samme x-posisjon før og etter.
   - Byttet tones kort inn og følger *View › Animations*.

Punkt 4 (Note-kortet) er ikke gjort, siden du ikke vil ha GUI som hopper.

## Tester

- **`fl_tests`**: 187 testtilfeller, alle grønne.
- **`--smoke-view toolbar` (ny)**:
  - hovedverktøylinja er borte, og Export og Undo ligger i transportlinja;
  - uten utvalg vises hintet og ingen notekommandoer;
  - Ctrl+L uten utvalg endrer ingenting;
  - et ekte klikk på en note gir verktøyene, og expand-knappen står på x 393 både før og etter;
  - Quick legato på 374 markerte noter endret 186;
  - i et vindu på 1280 px får transportlinja plass i kompakt form.
- **`--smoke-record`**: RESULT ok.
- **`--smoke-view clips`**: alle verdiene ble som forventet, inkludert loop-kantene.

## Ikke testet

- Daylight-temaet med den nye raden.
- Hvordan raden oppfører seg med begge sidepanelene åpne på en liten skjerm. Røyktesten kjørte med panelene slik de var lagret.
- Zoomknappene i Page. Koden er den samme som før, bare flyttet.
