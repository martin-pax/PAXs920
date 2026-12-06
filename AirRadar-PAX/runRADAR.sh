
#arm-none-eabi-gcc -shared -fPIC -I /usr/arm-linux-gnueabi/include/  -o radar.so radarHTTPS.c -nostartfiles -static 
arm-none-eabi-gcc -shared -fPIC \
  -I /usr/arm-linux-gnueabi/include/ \
  -I ../external/mbedtls/include/ \
  -I ../external/mbedtls/tf-psa-crypto/include/ \
  -I ../external/mbedtls/tf-psa-crypto/drivers/builtin/include/ \
  -o https_test.so https_test.c https.c mbedtls_entropy.c \
  ../external/mbedtls/build/library/libmbedtls.a \
  ../external/mbedtls/build/library/libmbedx509.a \
  ../external/mbedtls/build/library/libmbedcrypto.a \
  -nostartfiles -static
python3 ../client.py ACM0 push https_test.so /data/app/MAINAPP/lib/PMI80.so
#python3 ../client.py ACM0 push PMI80_rom.h /data/app/MAINAPP/PMI80_rom.h
#python3 ../client.py ACM0 push megaROM2.h /data/app/MAINAPP/megaROM2.h


