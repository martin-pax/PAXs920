#!/bin/bash
# ----------------------------------------------------------------------
# generate_fontCZ.sh
# Vygeneruje fontCZ.h z definice font[] v C souboru
# ----------------------------------------------------------------------

INPUT_C="testfb.c"   # zdrojový soubor s polem font[]
OUTPUT_H="fontCZ.h"       # výsledný hlavičkový soubor

# Zkontrolovat, že soubor existuje
if [ ! -f "$INPUT_C" ]; then
    echo "Chyba: Soubor $INPUT_C neexistuje."
    exit 1
fi

# Extrahovat pole font[]
echo "Generuji $OUTPUT_H z $INPUT_C..."

# Začátek hlavičkového souboru
cat <<EOT > $OUTPUT_H
#ifndef FONTCZ_H
#define FONTCZ_H

static const unsigned char fontCZ[] = {
EOT

# Vyextrahovat obsah pole (mezi { a };)
awk '/static const unsigned char font\[.*\] = \{/,/\};/' "$INPUT_C" \
    | sed '1d;$d' \
    >> $OUTPUT_H

# Konec hlavičkového souboru
cat <<EOT >> $OUTPUT_H
};

#endif // FONTCZ_H
EOT

echo "Hotovo! $OUTPUT_H byl vytvořen."

