# Runde 20: resultat

På grenen `accent-colour` (laget fra `runde15`), ikke committet. I samme arbeidskopi ligger også aksentfarge per tema (se under).

## Fra Description.md

1. **Lengden huskes når du legger ned noter i Timeline og Page.**
   - En ny note (dobbeltklikk, eller et tall skrevet ved markøren) får lengden til den siste noten du la ned.
   - Endrer du lengden etterpå (notelengdene i verktøylinjen, + − . eller *Length* i notelinja), er det den nye lengden som huskes.
   - Før du har lagt ned noen note er lengden ett grid-steg (minst en sekstendedel), som før.
   - Å bare klikke på en eksisterende note endrer ikke lengden som huskes. Det er en forskjell fra piano roll, som tar lengden fra noten du klikker på, slik FL Studio gjør.
   - Hinten etter en ny note sier hvilken lengde den fikk, for eksempel «Note added (dotted eighth, the last length you used)».
   - Timeline og Page deler samme editor, så de husker samme lengde.
2. **Ctrl+← / → flytter markerte noter langs gridet.**
   - Det virker som Ctrl+↑ / ↓ for strenger: ett steg om gangen, og noten forblir markert.
   - En note som ligger utenfor gridet hopper til neste gridlinje i den retningen, så den havner på gridet.
   - Flere markerte noter flyttes sammen og beholder avstanden mellom seg.
   - Noter flyttes ikke forbi starten av sangen.
   - Du kan ikke flytte en note dit en annen note på samme streng starter. Da kommer en melding i statuslinja, og ingenting endres.
   - Alt+← / → gjorde allerede omtrent det samme (uten snapping). Nå bruker begge samme logikk.
   - Vanlig ← / → hopper fortsatt mellom notene.
   - Hver flytting kan angres med Ctrl+Z.
   - Notelinja og *Help › Keyboard Shortcuts* viser den nye snarveien.

## Tester
- `test_round20` (4 nye testtilfeller): ett steg hver vei, snapping fra utenfor gridet (åttendedeler og trioler), flere noter samtidig, starten av sangen og kollisjon på samme streng.
- `--smoke-view round20`: bruker ekte museklikk og tastetrykk i et nytt prosjekt, i både Timeline og Page. Alle 15 sjekkene var ok.
- Hele testsuiten: 221 testtilfeller, alle ok.

## Utenom Description.md: aksentfarge per tema
- *View › Theme and accent colour…* viser temaene som små bilder av vinduet og aksentfargene som fargerunder.
- Hvert tema husker sin egen aksentfarge.
- Detaljer står i CHANGELOG. Testet med `test_accent` og `--smoke-view theme`.
