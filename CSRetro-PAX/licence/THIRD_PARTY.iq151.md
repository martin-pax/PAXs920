# Materiál třetích stran

Licence MIT v souboru `LICENSE` se vztahuje jen na kód emulátoru (`src/`, `web.js`, `index.html`,
`css`, `test/`) a na jeho dokumentaci. Níže uvedené soubory nejsou dílem tohoto projektu a licence
MIT se na ně **nevztahuje**. Jsou přiložené jen proto, aby emulátor mohl běžet a šlo ho otestovat.

| Soubory | Co to je | Původ |
|---|---|---|
| `roms/Monitor-*.rom`, `roms/monitor-*.rom` | monitor IQ 151 (EPROM) | ZPA Nový Bor, podnik už neexistuje; obrazy z archivu iq151.net a z veřejně šířeného Java emulátoru, viz `ROM_INVENTORY.md` |
| `roms/chars.bin` | znakový generátor (EPROM) | ZPA Nový Bor, obraz z veřejně šířeného Java emulátoru |
| `modules/*.rom` | moduly BASIC 6, BASIC G, Pascal, Assembler aj. (EPROM) | ZPA Nový Bor a dobové instituce, viz `ROM_INVENTORY.md` |
| `bins/*`, `programs/*` | programy a hry pro IQ 151 | jejich původní autoři |
| `tapes/*` | nahrávky kazet | jejich původní autoři |
| `docs/modul_staper.pdf` | návod a technický popis modulu STAPER | ZPA Nový Bor, ze sapi.cz |

Kontrolní součty obrazů ROM jsou v `ROM_INVENTORY.md`.

## Odkud kód vychází

- Jádro Intel 8080, 8255, 8259, video, magnetofon, snímač STAPER a klávesnice jsou napsané
  v tomto projektu podle katalogových listů, dobové dokumentace a chování původních ROM.
- Rozložení klávesnice je odvozené z obsluhy klávesnice v monitoru (rutina `F8C9`, tabulka `F927`).
- Java emulátor IQ 151 posloužil jen jako technická reference pro porovnání chování.
  Žádný jeho kód projekt neobsahuje.
- Příspěvky Milana (joker07cz) z listopadu 2026 (zvuk reproduktoru, CTRL/AltGr, volba RAM)
  byly 2026-12-04 nahrazeny vlastní implementací, protože nebylo jisté, zda nevycházejí z kódu pod
  GPL. Jeho kód v projektu nezůstal, souhlas s licencí MIT dal i tak.
