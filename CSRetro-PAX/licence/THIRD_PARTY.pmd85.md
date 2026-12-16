# Materiál třetích stran

Licence MIT v souboru `LICENSE` se vztahuje jen na kód emulátoru (`src/`, `app.js`, `index.html`,
`test/`), na jeho dokumentaci a na ukázkovou pásku `tapes/demo.pmd` (vyrábí ji `test/makedemo.mjs`).
Níže uvedené soubory nejsou dílem tohoto projektu a licence MIT se na ně **nevztahuje**. Jsou
přiložené jen proto, aby emulátor mohl běžet a šlo ho otestovat.

| Soubory | Co to je | Původ |
|---|---|---|
| `roms/monit*.rom` | monitor PMD 85-1, 85-2, 85-2A, 85-3 (EPROM) | Tesla a autoři systémového programového vybavení PMD 85 |
| `modules/basic*.rmm` | BASIC-G pro PMD 85 (obraz ROM modulu) | autoři BASICu-G pro PMD 85 |

## Odkud kód vychází

- Jádro Intel 8080, 8255, video, zvuk, magnetofon, ROM modul a klávesnice jsou napsané v tomto
  projektu podle katalogových listů, dobové dokumentace a chování původních ROM.
- Délky instrukcí se zpomalením videoprocesorem se počítají ze strojových cyklů 8080
  (Intel 8080 Microcomputer Systems User's Manual) modelem signálu READY z webulátoru Maťo.
- Rozložení klávesnice je odvozené z obsluhy klávesnice v monitoru (monitor 1: rutina `84A1`,
  tabulka `8400`; monitor 2 a 3: tabulka `82D0`).
- Emulátor GPMD85 (Roman a Martin Bórikovi, GPL-3.0) a wiki pmd85.borik.net posloužily jen
  jako technická reference pro porovnání chování. Žádný kód GPMD85 projekt neobsahuje.
