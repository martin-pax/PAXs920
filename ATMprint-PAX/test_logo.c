#include <stdio.h>
#include "logo.h"

int main() {
    // Otevřeme soubor pro zápis
    FILE *fp = fopen("logo.pbm", "wb");
    if (!fp) {
        printf("Chyba: Nelze vytvorit soubor logo.pbm\n");
        return 1;
    }

    // Zapíšeme PBM hlavičku
    // P4 = binární formát
    // 256 = šířka
    // 128 = výška
    fprintf(fp, "P4\n%d %d\n", LOGO_WIDTH_PX, LOGO_HEIGHT_PX);

    // Zapíšeme surová data
    // Protože vaše data jsou MSB First (standardní), 
    // formát PBM je sežere přesně tak, jak jsou.
    fwrite(logo_cs, 1, sizeof(logo_cs), fp);

    fclose(fp);
    printf("Uspesne vytvoreno: logo.pbm\n");
    printf("Nyni tento soubor otevrete v prohlizeci obrazku.\n");
    return 0;
}
