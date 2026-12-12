# Bygging – kortversjon

Alle kommandoene kjøres i PowerShell fra repo-mappen. Første gang installeres verktøyene i
`.toolchain\` automatisk (tar noen minutter). Detaljer står i [DEVELOPMENT.md](DEVELOPMENT.md).

## Vanlig bygg (utvikling)

```powershell
.\build.cmd          # bygger til build\ og kjører testene
.\build.cmd run      # bygger og starter programmet
```

Programmet ligger i `build\FretLogic.exe`. Lukk det før du bygger, ellers feiler linkingen.

## Installer uten ny versjon (test)

```powershell
.\build.cmd package
```

Bygger til `build-release\`, kjører testene og lager i `dist\`:

- `FretLogic-Setup-<versjon>.exe` er installeren (Inno Setup, installeres automatisk første gang)
- `FretLogic-<versjon>-win64.zip` er samme program som zip, uten installasjon

Versjonsnummeret endres ikke, og ingenting committes.

## Release (ny versjon)

1. Sørg for at alt er merget til `main` og at `CHANGELOG.md` har punkter under `## Unreleased`.
2. Arbeidskopien må være helt ren (`git status` viser ingenting), også uten nye filer git ikke
   følger med på. Commit dem, legg dem i `.gitignore` (som `promo\`), eller flytt dem ut av repo-mappen.
3. Kjør:

   ```powershell
   git switch main
   .\build.cmd release 1.1.0
   ```

   Den gjør dette:
   - setter versjonen i `CMakeLists.txt`
   - daterer changelogen
   - bygger, tester og lager installeren og zip-filen i `dist\`
   - committer «Release 1.1.0» og lager taggen `v1.1.0`

4. Ingenting pushes automatisk. For å publisere skriver skriptet ut disse kommandoene:

   ```powershell
   git push origin main v1.1.0
   gh release create v1.1.0 dist\FretLogic-Setup-1.1.0.exe dist\FretLogic-1.1.0-win64.zip --title "FretLogic 1.1.0" --notes-from-tag
   ```

**Versjonsnummer** (MAJOR.MINOR.PATCH):

| Hva er endret | Neste versjon |
|---|---|
| En runde med nye funksjoner | MINOR (1.0.0 → 1.1.0) |
| Bare feilrettinger | PATCH (1.1.0 → 1.1.1) |
| Store endringer, eller prosjektfiler eldre versjoner ikke kan åpne | MAJOR (1.x → 2.0.0) |

## Hvis noe mangler

Gitarmodellen og SoundFontene er store filer som ikke ligger i git. Pakkingen advarer hvis de
mangler. Hent dem i Git Bash:

```bash
tools/fetch_guitar_model.sh
tools/fetch_soundfont.sh
tools/fetch_soundfont_ichiyanagi.sh
```

`.\build.cmd clean` sletter `build\`, `build-release\` og `dist\` hvis du vil starte på nytt.
