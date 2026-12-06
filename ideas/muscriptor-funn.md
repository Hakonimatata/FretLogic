# MuScriptor: funn (2026-12-05) – droppet

MuScriptor (Kyutai og Mirelo) er en åpen transkripsjonsmodell for flere instrumenter. Koden er MIT, mens vektene er CC BY-NC 4.0
og låst bak vilkår på Hugging Face. Small og medium er testet på CPU med riggen i `research/model_eval/`.

## Resultat (F1 på noter)

| Sang | Gitarmodellen i appen | MuScriptor small | MuScriptor medium |
|---|---|---|---|
| Fireflies | **0,939** | 0,938 | 0,919 |
| Sadness and Sorrow | 0,900 | 0,930 | **0,949** |
| The Odyssey | 0,953 | 0,950 | **0,957** |
| 21 Guns | 0,872 | 0,848 | **0,896** |
| **Snitt, sangene vi ikke tuner på** | 0,916 | 0,916 | **0,930** |

## Funn

- **Medium er best**, men bare 1,4 poeng foran. Kravet for å bytte er +5. Small står likt med gitarmodellen.
- **Den er svært treg:**
  - small bruker 1,5–3 minutter per klipp på 70 sekunder;
  - medium bruker 3–10 minutter per klipp;
  - gitarmodellen bruker sekunder.
- Streng og bånd blir litt dårligere: 0,968 mot 0,982.
- Det hjelper ikke å begrense den til gitar på rene gitaropptak. Den kaller all gitar «nylon».
- Lisensen på vektene stopper oss fra å legge den med i installeren.

## Hvorfor droppet

Gevinsten er liten, kjøretiden lang, og lisensen hindrer distribusjon. Hvis vi tar den opp igjen, er det mest
lovende enten opptak med band via *Import MIDI*, eller å bruke enighet mellom to modeller som tillitssignal.

## Hva som ble beholdt

- `research/model_eval/muscriptor/run.py` og `pyproject.toml`, slik at målingen kan gjentas. Det krever at du godtar vilkårene
  på Hugging Face, kjører `uvx hf auth login` og deretter `uv sync`.
- Python-miljøet, de nedlastede vektene (omtrent 1,6 GB) og noteresultatene er slettet.
