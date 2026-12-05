# Description.md «Runde 7»: markering i piano roll og quality of life (4. desember 2026)

Fila heter runde8 fordi [runde7-resultat.md](runde7-resultat.md) beskriver Description.md «Runde 6».

## Kort oppsummert

| Punkt | Resultat |
|---|---|
| Ctrl+dra i piano roll | Som i FL Studio: Ctrl+dra hvor som helst, også fra en note, tegner et rektangel som velger notene. Notene vises som valgt mens du drar. Ctrl+Shift+dra legger til i valget. Ctrl+klikk på en note uten å dra slår den av og på. |
| Samme i taben | Timeline og Page oppfører seg likt: Ctrl+dra fra en note starter også et rektangel, og Ctrl+klikk slår noten av og på. |
| QoL i piano roll | Shift+dra kopierer en note. Nye noter får lengden du sist brukte. Raden og tangenten under musa lyser opp, med notenavn. Midtknappen panorerer. Tab-tastene virker også her. Valgt note rulles inn i bildet. |
| QoL ellers | *Duplicate* (Ctrl+D) i alle visninger, *Tap Tempo*, dra takt 1 i linjalen, midtknapp-panorering, Ctrl+V i piano roll limer inn ved avspillingsmarkøren, og en oppdatert hurtigtastliste. |

## 1. Markering i piano roll

| Gjøre | Slik |
|---|---|
| Velge flere | **Ctrl+dra**: et rektangel fra der du trykker. Det virker også om du starter på en note. Notene du treffer, blir markert mens du drar. |
| Legge til | **Ctrl+Shift+dra** legger rektangelet til det som alt er valgt. |
| Slå én note av og på | **Ctrl+klikk** eller **Shift+klikk** på noten. |
| Fjerne valget | Ctrl+klikk i tomrom, eller Esc. |
| Som før | Shift+dra i tomrom velger også. Klikk velger én note. Ctrl+A velger alle. |

Statuslinja viser hvor mange noter som ble valgt.

## 2. Quality of life

### Piano roll

- **Shift+dra en note kopierer den** (som i FL Studio). Er noten en del av et valg, kopieres hele valget. Flytter du
  kopien til en annen tonehøyde, blir den ulåst og fingersatt på nytt. Ett angresteg.
- **Lengden på nye noter** følger den siste noten du tegnet, endret lengde på eller klikket på. Det gjør det raskt å
  legge inn mange åttendeler eller halvnoter etter hverandre.
- **Rad og tangent under musa** lyser svakt opp. Tangenten viser notenavnet, ikke bare C-ene. Hold musa over
  tangentene for å se tonen, og klikk for å høre den.
- **Midtknappen** panorerer i tid og tonehøyde.
- **Tab-tastene** virker også i piano roll: H, /, B, N, R (teknikker), L (lås), S og J (del og slå sammen), + − .
  (lengde), Enter (spill fra noten), Home og End (første og siste note).
- **Valgt note rulles inn i bildet**, også i høyden. Det gjelder når du velger én note utenfor bildet, for eksempel med
  F3 (gjennomgang), Home eller End.
- **Ctrl+V uten valg** limer inn ved avspillingsmarkøren (piano roll har ingen markør for tekst). Med en valgt note
  limes det inn etter noten, som før.
- Høyreklikk på en note har fått *Copy* og *Duplicate*.

### Overalt

- **Edit › Duplicate (Ctrl+D)** kopierer valget og legger kopien rett etter det.
  - Kopien flyttes med valgets lengde, målt fra slaget den første noten står på.
  - Lengden rundes opp til hele slag, eller til hele takter når valget er minst én takt.
  - Én takt i 3/4 havner derfor i neste takt, og en figur på to slag rett etter seg selv.
  - Kopien blir valgt, så Ctrl+D flere ganger gir en rekke gjentakelser.
  - Strengen og båndet beholdes, som ved lim inn.
- **Tap Tempo** ligger ved siden av *Set Bar 1 at Playhead* i Tempo-panelet.
  - Klikk i takt med musikken. Det går fint mens opptaket spilles.
  - Knappen viser tempoet fra og med tredje trykk.
  - Etter 1,6 s uten trykk settes tempoet: konstant, ett angresteg, med beskjed i statuslinja.
  - Medianen av intervallene brukes, så ett trykk som kommer for sent drar ikke tempoet.
  - En pause på over 2 s starter en ny serie.
  - Knappen tar ikke fokus, så mellomrom fortsetter å starte og stoppe avspillingen.
- **Dra takt 1 i linjalen**: et lite farget «1»-merke øverst i lydsporets linjal viser hvor takt 1 er. Dra det, så
  følger taktstrekene med. Med variabelt tempo beholdes de spilte slagene etter det nye taktslaget, som med
  *Set Bar 1 at Playhead*. Et klikk på merket uten å dra flytter avspillingsmarkøren som før. Dette var ett av punktene
  i «Tempo UX» på veikartet.
- **Midtknapp-panorering** i lydsporet og i Timeline-taben.
- **Help › Keyboard Shortcuts** var utdatert. Den viser nå alt i to kolonner: avspilling, redigering, tab, piano roll,
  lydspor og visning. F3, Ctrl+D, Ctrl+dra, teknikktastene og bar-1-merket er med.

## Tester og kontroll

- `test_round8` (motoren, `app/editing.h`):
  - `duplicateNotes`: samme tonehøyde beholder streng og bånd, sortert etter tid.
  - `duplicateNotes`: ny tonehøyde gir en ulåst kopi som fingersettes, og originalen står urørt.
  - `duplicateNotes`: utenfor rekkevidde avvises uten endring.
  - `duplicateOffset` i 3/4: hele slag, hele takter fra én takt, målt fra slaget.
  - `tapTempoBpm`: median, og et sent trykk drar ikke.
- **Ekte musehendelser** (`--smoke-view piano --smoke-log`) på Army Dreamers:

  | Handling | Resultat |
  |---|---|
  | Ctrl+dra | 70 noter valgt |
  | Ny Ctrl+dra | erstattet valget (27) |
  | Ctrl+Shift+dra | 70 → 120 |
  | Ctrl+D | +120 noter |
  | Angre | 374 noter igjen |
  | Shift+dra en E4 opp | kopi på G4, originalen står, +1 note |
  | Dra takt 1-merket | takt 1 flyttet, angre tilbake |

  Loneliness ga tilsvarende resultat. Skjermbildet midt i draget viser rektangelet og de markerte notene.
- **Alle tester:** 138, alle består.
