# Ferdigtrente modeller for MIDI: hva finnes, og kan vi bruke noe? (5. desember 2026)

Leser: Håkon, som avgjør om noe skal måles videre.

Vi har allerede målt Basic Pitch, xavriley (gitar) og guitab, se [takmaling-resultat.md](takmaling-resultat.md).
xavriley *quant* gir 0,915 F1 på sangene vi ikke tuner på. Regelen er at en ny notemodell må være minst 5 poeng bedre,
altså rundt 0,965. Det er en høy terskel.

## Lyd til MIDI (notemodeller)

| Modell | Hva | Lisens | Vurdering |
|---|---|---|---|
| **MuScriptor** (Kyutai og Mirelo, juli 2026) | Transformer for flere instrumenter samtidig. Small ≈100M, medium ≈300M, large ≈1,3B parametre. Du kan oppgi hvilke instrumenter den skal se etter. | Koden er MIT. Vektene er CC BY-NC, som er greit til eget bruk. Nedlasting på Hugging Face krever at du godtar vilkårene med egen konto. | **Den mest interessante.** Ny, åpen og trent på ekte musikk. Ingen publiserte GuitarSet-tall. Mest aktuell for opptak med band, der gitarmodellen vår sliter. Tung på CPU, og en autoregressiv dekoder er vanskelig å eksportere til ONNX. |
| YourMT3+ (QMUL, 2024) | MT3-familien, flere instrumenter | Koden er Apache-2.0. Lisensen på vektene er ikke bekreftet. | MuScriptor bruker den som sammenligningsgrunnlag, så den er i praksis passert. Den er trent på GuitarSet, så GuitarSet-tallet er ikke uavhengig. Hopp over. |
| xavriley sine andre modeller (bass, piano, saksofon) | Samme CRNN som gitarmodellen vi bruker | MIT | Ikke nyttige for gitar. |
| Velocity-modell for gitar (Loth, Riley, Dixon, Benetos, EUSIPCO 2026) | Anslår hvor hardt hver note er spilt, forhåndstrent på syntetisk lyd | Fant ingen vekter | Vi måler allerede dynamikk fra lyden. Følg med. |

## Modeller som jobber direkte på MIDI

| Modell | Hva | Lisens | Vurdering |
|---|---|---|---|
| **PM2S** (Liu, Kong, Morfi, Benetos, ISMIR 2022) | Fra spilt MIDI til slag, taktstreker, kvantisering, taktart og toneart. En CRNN på notelister. | Koden ligger på GitHub (cheriell/PM2S). Om det følger med ferdige vekter, er ikke bekreftet. | **Den nest mest interessante.** Den gjør det samme som vår notestyrte pulssporing og taktstrek-DP. Den er liten, så ONNX går fint. Den er trent på piano, så nytten på gitar er usikker. Den er billig å måle på notelistene vi har. |
| Beyer og Dai 2024, MIDI til partitur | Transformer fra spilt MIDI til MusicXML | Koden og modellene skal ligge på GitHub | Piano, tyngre. Bare hvis PM2S lover godt. |
| Aria (EleutherAI, 2025) | Språkmodell for MIDI, ≈0,7–1B parametre, trent på pianotranskripsjoner | Vektene er Apache-2.0 | Kunne i teorien vurdere hvor sannsynlig en note er musikalsk. Spekulativt, pianodomene og stor. Lav prioritet. |
| MIDI-til-tab (Fretting-Transformer, MIDI-to-Tab) | Fra noter til streng og bånd | Trent på DadaGP, som krever avtale | Står allerede i [bedre-tab-gjenkjenning.md](bedre-tab-gjenkjenning.md): ikke modent. Viterbi beholdes. |

## Anbefaling

1. **Mål MuScriptor small og medium** med riggen i `research/model_eval/`: seks sanger og GuitarSet-utvalget.
   - Det krever at du godtar vilkårene på Hugging Face.
   - RTX 2060 holder for small og medium.
   - Å slå 0,965 er lite sannsynlig. Mer realistiske gevinster er et reservevalg for opptak med band, og at enighet
     mellom to modeller blir et signal i den kombinerte tilliten.
2. **Mål PM2S på taktstreker og tempo** fra notelistene vi allerede har, mot dagens pulssporing. Dette er billig.
3. Hopp over YourMT3+, Aria og MIDI-til-tab-modellene inntil videre.

**Allerede nå:** med *Import MIDI* kan du hente noter fra hvilken som helst transkriberer, for eksempel
MuScriptor-demoen på muscriptor.kyutai.org, som eksporterer MIDI. FretLogic finner da strenger og bånd.

## Kilder

- MuScriptor: <https://arxiv.org/abs/2607.08168>, <https://huggingface.co/MuScriptor/muscriptor-large>
- YourMT3+: <https://arxiv.org/abs/2407.04822>, <https://huggingface.co/mimbres/YourMT3>
- PM2S: <https://zenodo.org/records/7316682>, <https://github.com/cheriell/PM2S>
- MIDI til partitur med transformer: <https://arxiv.org/abs/2410.00210>
- Aria: <https://github.com/EleutherAI/aria>, <https://arxiv.org/abs/2506.23869>
- Velocity for gitar: <https://arxiv.org/abs/2606.24912>
