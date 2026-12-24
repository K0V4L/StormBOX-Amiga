# StormBOX Amiga

Klient poczty dla AmigaOS 3.2 wzorowany na StormBOX, w pikselowym motywie Retro.
Napisany w C, z oknami MUI, szyfrowaniem AmiSSL i bazą SQLite.

Na razie jest tu **StormTest**, program próbny. Sprawdza na prawdziwej Amidze okno w motywie Retro,
polskie litery, bazę SQLite i logowanie do Gmaila przez TLS. Poczty nie zmienia.
Instrukcja: [docs/CzytajTo.txt](docs/CzytajTo.txt).

## Budowanie

Potrzebny jest `m68k-amigaos-gcc` z NDK 3.2 i nagłówkami MUI, na przykład z obrazu Dockera
`amigadev/crosstools:m68k-amigaos`, oraz `curl`, `lha` i Python 3.

    make dist     # dist/StormTest.lha
    make check    # testy części przenośnej, na zwykłym komputerze

`tools/fetch.sh` pobiera SQLite 3.50.2 oraz SDK AmiSSL 5.27 i 6.2 i sprawdza ich sumy SHA-256.
AmiSSL 5 i 6 nie są zgodne binarnie, więc `src/amiga/tls.c` kompiluje się dwa razy,
a program wybiera wersję po uruchomieniu.

## Układ

- `src/core`: IMAP i zestawy znaków, bez zależności od Amigi
- `src/db`: SQLite na dos.library
- `src/amiga`: okno, motyw, sieć, TLS
- `src/gen`: pliki tworzone przez `tools/make_art.py` i `tools/make_logo.py`

Czcionka VT323 jest na licencji OFL (`third_party/VT323-OFL.txt`).
