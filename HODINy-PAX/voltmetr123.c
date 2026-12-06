#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdio.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <string.h>
#include <termios.h>

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <linux/soundcard.h>


#define SEGMENT_COUNT 16
#define ASCII_START 32
#define ASCII_END 127

// Mapování segmentů pro jednotlivé ASCII znaky (32-127)

// Definice segmentů pro 16segmentový displej
#include <stdint.h>
#define _DP 0x10000
#define _U  0x08000
#define _T  0x04000
#define _S  0x02000
#define _R  0x01000
#define _P  0x00800
#define _N  0x00400
#define _M  0x00200
#define _K  0x00100
#define _H  0x00080
#define _G  0x00040
#define _F  0x00020
#define _E  0x00010
#define _D  0x00008
#define _C  0x00004
#define _B  0x00002
#define _A  0x00001
 
// Mapování segmentů pro 16segmentový displej pro různé znaky, číslice a symboly
const uint32_t SixteenSegmentASCII[96] = {
      0                                                                 , /* (mezera) */
    _DP                                                |_D |_C         , /* ! */
                                _M                         |_C         , /* " */
    _U     |_S     |_P     |_M             |_F |_E |_D |_C         , /* # */
    _U     |_S     |_P     |_M     |_H     |_F |_E |_D     |_B |_A , /* $ */
    _U |_T |_S     |_P |_N |_M     |_H         |_E |_D         |_A , /* % */
    _U         |_R         |_M |_K     |_G |_F |_E             |_A , /* & */
                                _M                                     , /* ' */
                    _R     |_N                                         , /* ( */
            _T                     |_K                                 , /* ) */
    _U |_T |_S |_R |_P |_N |_M |_K                                 , /* * */
    _U     |_S     |_P     |_M                                     , /* + */
            _T                                                         , /* , */
    _U             |_P                                             , /* - */
    _DP                                                                , /* . */
            _T             |_N                                         , /* / */
            _T             |_N         |_H |_G |_F |_E |_D |_C |_B |_A , /* 0 */
                            _N                         |_D |_C         , /* 1 */
    _U                 |_P                 |_G |_F |_E     |_C |_B |_A , /* 2 */
                        _P                     |_F |_E |_D |_C |_B |_A , /* 3 */
    _U             |_P             |_H             |_D |_C         , /* 4 */
    _U         |_P                 |_H     |_F |_E |_D     |_B |_A , /* 5 */
    _U             |_P             |_H |_G |_F |_E |_D     |_B |_A , /* 6 */
                                                    _D |_C |_B |_A , /* 7 */
    _U             |_P             |_H |_G |_F |_E |_D |_C |_B |_A , /* 8 */
    _U             |_P             |_H     |_F |_E |_D |_C |_B |_A , /* 9 */
            _S             |_M                                     , /* : */
        _T                 |_M                                     , /* ; */
    _U         |_R     |_N                                         , /* < */
    _U             |_P                     |_F |_E                 , /* = */
        _T         |_P         |_K                                 , /* > */
    _DP        |_S     |_P                                 |_C |_B |_A , /* ? */
                        _P     |_M     |_H |_G |_F |_E     |_C |_B |_A , /* @ */
    _U             |_P             |_H |_G         |_D |_C |_B |_A , /* A */
            _S     |_P     |_M             |_F |_E |_D |_C |_B |_A , /* B */
                                    _H |_G |_F |_E         |_B |_A , /* C */
            _S             |_M             |_F |_E |_D |_C |_B |_A , /* D */
    _U                             |_H |_G |_F |_E         |_B |_A , /* E */
    _U                             |_H |_G                 |_B |_A , /* F */
                    _P             |_H |_G |_F |_E |_D     |_B |_A , /* G */
    _U             |_P             |_H |_G         |_D |_C         , /* H */
            _S             |_M             |_F |_E         |_B |_A , /* I */
                                        _G |_F |_E |_D |_C         , /* J */
    _U         |_R     |_N         |_H |_G                         , /* K */
                                    _H |_G |_F |_E                 , /* L */
                        _N     |_K |_H |_G         |_D |_C         , /* M */
                _R             |_K |_H |_G         |_D |_C         , /* N */
                                    _H |_G |_F |_E |_D |_C |_B |_A , /* O */
    _U             |_P             |_H |_G             |_C |_B |_A , /* P */
                _R                 |_H |_G |_F |_E |_D |_C |_B |_A , /* Q */
    _U         |_R |_P             |_H |_G             |_C |_B |_A , /* R */
    _U             |_P             |_H     |_F |_E |_D     |_B |_A , /* S */
            _S             |_M                             |_B |_A , /* T */
                                    _H |_G |_F |_E |_D |_C         , /* U */
        _T             |_N         |_H |_G                         , /* V */
        _T     |_R                 |_H |_G         |_D |_C         , /* W */
        _T     |_R     |_N     |_K                                 , /* X */
    _U             |_P             |_H     |_F |_E |_D |_C         , /* Y */
        _T             |_N                 |_F |_E         |_B |_A , /* Z */
            _S             |_M                 |_E         |_B     , /* [ */
                _R             |_K                                 , /* \ */
            _S             |_M             |_F                 |_A , /* ] */
        _T     |_R                                                 , /* ^ */
                                        _F |_E                 , /* _ */
                            _K                                 , /* ` */
    _U     |_S                         |_G |_F |_E                 , /* a */
    _U     |_S                     |_H |_G |_F                     , /* b */
    _U                                 |_G |_F                     , /* c */
            _S     |_P                         |_E |_D |_C         , /* d */
    _U |_T                             |_G |_F                     , /* e */
    _U     |_S     |_P     |_M                             |_B     , /* f */
    _U     |_S             |_M     |_H     |_F                 |_A , /* g */
    _U     |_S                     |_H |_G                         , /* h */
            _S                                                     , /* i */
            _S             |_M         |_G |_F                     , /* j */
            _S |_R     |_N |_M                                     , /* k */
                                    _H |_G                         , /* l */
    _U     |_S     |_P                 |_G         |_D             , /* m */
    _U     |_S                         |_G                         , /* n */
    _U     |_S                         |_G |_F                     , /* o */
    _U                     |_M     |_H |_G                     |_A , /* p */
    _U     |_S             |_M     |_H                         |_A , /* q */
    _U                                 |_G                         , /* r */
    _U     |_S                     |_H     |_F                 |_A , /* s */
    _U                             |_H |_G |_F                     , /* t */
            _S                         |_G |_F                     , /* u */
        _T                             |_G                         , /* v */
        _T     |_R                     |_G         |_D             , /* w */
        _T     |_R     |_N     |_K                                 , /* x */
                    _P     |_M                 |_E |_D |_C         , /* y */
    _U |_T                                 |_F                     , /* z */
    _U     |_S             |_M                 |_E         |_B     , /* { */
            _S             |_M                                     , /* | */
            _S     |_P     |_M             |_F                 |_A , /* } */
    _U |_T         |_P |_N                                         , /* ~ */
    0                                                                  , /* (del) */
};

int prikllad() {
    // Příklad použití mapování segmentů
char text[] = "789"; // Zvolený text k zobrazení na displeji

    printf("Zobrazovaný text: %s\n", text);

    printf("Mapování segmentů:\n");
    for (int i = 0; text[i] != '\0'; ++i) {
        char c = text[i];
        if (c >= 32 && c <= 127) {
            uint32_t segments = SixteenSegmentASCII[c - 32]; // Získání mapování pro daný znak

            if (segments != 0) {
                printf("Znak '%c': %08X\n", c, segments);
                
            } else {
                printf("Znak '%c' není podporován na 16segmentovém displeji.\n", c);
            }
        } else {
            printf("Znak '%c' není platný ASCII znak.\n", c);
        }
    }

    return 0;
}

/*
// Funkce pro zobrazení znaku na 16segmentovém displeji na dané pozici
void displayCharacter(char character, int position) {
    // Převod znaku na index v mapovací tabulce
    int index = (int)character - ASCII_START;

    // Kontrola platnosti indexu
    if (index >= 0 && index <= (ASCII_END - ASCII_START)) {
        // Zobrazení segmentů znaku na dané pozici
        printf("%s", &segmentMap[index][position * 2]);
        printf(" ----------1 %s", &segmentMap[index][1]);
        printf("-2 %s", &segmentMap[index][2]);
        printf("-3 %s", &segmentMap[index][3]);
        printf("\n");
        fflush(stdout);
    } else {
        // Zobrazení prázdného segmentu, pokud znak není podporován
        printf("                \n");
    }
}
*/
// Funkce pro zobrazení textu na 16segmentovém displeji
void displayText(const char *text) {
    int length = strlen(text);

    // Zobrazení textu znak po znaku na 16segmentovém displeji
    for (int position = 0; position < 8; position++) {  // 8 pozic na displeji
        for (int i = 0; i < length; i++) {
            displayCharacter(text[i], position);
        }
    }
}


#define MAX_BUF_SIZE 256

   char c;  
   char oldC = 255 ;
   int prevSEq = 255;
   
unsigned char LEDcontrol;
unsigned char prevLEDcon;
   
static int touchpad_fd = -1; // touchpad input device
static int keypad_fd = -1; // keypad input device
static int printer_fd = -1; // printer output device
static int dsp_fd = -1;   // sound device, not finished yet

    int fbfd = 0;    // framebuffer  nastavení rozlišeí atd.
    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;
    long int screensize = 0;
    char *fbp = 0;
    char *framebuffer;
    int x = 0, y = 0;
    int seq, t;
    
    long int location = 0;
    long int framebuffer_pos;
   // 	unsigned short int 
      int red = 254<<11 | 0 | 0;// ostrá červená = svítíme
      int tma = 100 | 0 | 0 ; // tmavě modrá


void HEXA1(int seq,int t)  //seq je pozice 0-9 a t je RGB color
{
//seg A1
	  for (y = 4; y < 11; y++)  { x = 319;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (y = 3; y < 11; y++)  { x = 318; 
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (y = 4; y < 11; y++)  { x = 317; 
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
}


void HEXA2(int seq,int t)  //seq je pozice 0-9 a t je RGB color
{
//seg A2
 
	  for (y = 13; y < 20; y++)  { x = 319;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (y = 13; y < 21; y++)  { x = 318; 
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (y = 14; y < 20; y++)  { x = 317; 
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
}

void HEXB(int seq,int t)  //seq je pozice 0-9 a t je RGB color
{
// seg B
	  for (x = 316; x > 293; x--)  { y = 21;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 317; x > 292; x--)  { y = 22;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 316; x > 292; x--)  { y = 23;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
 }
void HEXC(int seq,int t)  //seq je pozice 0-9 a t je RGB color
{               
// seg C
	  for (x = 289; x > 266; x--)  { y = 21;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 290; x > 265; x--)  { y = 22;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 290; x > 266; x--)  { y = 23;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
}

void HEXD1(int seq,int t)  //seq je pozice 0-9 a t je RGB color
{
//seg D1
	  for (y = 4; y < 10; y++)  { x = 265;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (y = 3; y < 11; y++)  { x = 264; 
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (y = 4; y < 11; y++)  { x = 263; 
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
                } 
void HEXD2(int seq,int t)  //seq je pozice 0-9 a t je RGB color
{
//seg D2 
	  for (y = 14; y < 20; y++)  { x = 265;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (y = 13; y < 21; y++)  { x = 264; 
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (y = 13; y < 20; y++)  { x = 263; 
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }

}

void HEXE(int seq,int t)  //seq je pozice 0-9 a t je RGB color
{
// seg E
	  for (x = 290; x > 266; x--)  { y = 1;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 290; x > 265; x--)  { y = 2;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 289; x > 266; x--)  { y = 3;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
                }
void HEXF(int seq,int t)  //seq je pozice 0-9 a t je RGB color
{                
// seg F
	  for (x = 316; x > 292; x--)  { y = 1;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 317; x > 292; x--)  { y = 2;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 316; x > 293; x--)  { y = 3;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
}

void HEXG1(int seq,int t)  //seq je pozice 0-9 a t je RGB color
{ 
//seg G1
	  for (y = 5; y < 10; y++)  { x = 292;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (y = 4; y < 11; y++)  { x = 291; 
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (y = 5; y < 10; y++)  { x = 290; 
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
}
void HEXG2(int seq,int t)  //seq je pozice 0-9 a t je RGB color
{ 
//seg G2 
	  for (y = 14; y < 19; y++)  { x = 292;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (y = 13; y < 20; y++)  { x = 291; 
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (y = 14; y < 19; y++)  { x = 290; 
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
}

void HEXH(int seq,int t)  //seq je pozice 0-9 a t je RGB color
{                           
// seg H
	  for (x = 315; x > 312; x--)  { y = 5;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 315; x > 303; x--)  { y = 6;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 312; x > 297; x--)  { y = 7;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (x = 305; x > 294; x--)  { y = 8;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 297; x > 294; x--)  { y = 9;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }      
}
void HEXI(int seq,int t)  //seq je pozice 0-9 a t je RGB color
{
// seg I
	  for (x = 316; x > 293; x--)  { y = 11;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 317; x > 292; x--)  { y = 12;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 316; x > 293; x--)  { y = 13;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
}
void HEXJ(int seq,int t)  //seq je pozice 0-9 a t je RGB color
{               
// seg J
	  for (x = 315; x > 312; x--)  { y = 19;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 315; x > 303; x--)  { y = 18;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 312; x > 297; x--)  { y = 17;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (x = 305; x > 294; x--)  { y = 16;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 297; x > 294; x--)  { y = 15;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }      
}
void HEXK(int seq,int t)  //seq je pozice 0-9 a t je RGB color
{                
// seg K
	  for (x = 270; x > 267; x--)  { y = 19;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 278; x > 267; x--)  { y = 18;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 285; x > 270; x--)  { y = 17;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (x = 288; x > 276; x--)  { y = 16;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 288; x > 285; x--)  { y = 15;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }  
}
void HEXL(int seq,int t)  //bseq je pozice 0-9 a t je RGB color
{                
// seg L
	  for (x = 289; x > 266; x--)  { y = 11;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 290; x > 265; x--)  { y = 12;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 289; x > 266; x--)  { y = 13;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }                    
}
void HEXM(int seq,int t)  //seq je pozice 0-9 a t je RGB color
{                
// seg M
	  for (x = 270; x > 267; x--)  { y = 5;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 278; x > 267; x--)  { y = 6;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 285; x > 270; x--)  { y = 7;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
          for (x = 288; x > 276; x--)  { y = 8;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }
	  for (x = 288; x > 285; x--)  { y = 9;  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = t; }  
}    


void display (int value, int seq )  // zobrazujeme na pozici seq obsah z value
{

 if (value & 0x01)   HEXA1(seq,red);
 if (value & 0x02)   HEXA2(seq,red);
 if (value & 0x04)   HEXB(seq,red);
 if (value & 0x08)   HEXC(seq,red);
 if (value & 0x10)   HEXD2(seq,red);
 if (value & 0x20)   HEXD1(seq,red);
 if (value & 0x40)   HEXE(seq,red);
 if (value & 0x80)   HEXF(seq,red);
 if (value & 0x800)   HEXG1(seq,red);
 if (value & 0x800)   HEXG2(seq,red);
 if (value & 0x100)   HEXH(seq,red);
 if (value & 0x200)   HEXI(seq,red);
 if (value & 0x400)   HEXJ(seq,red);
 if (value & 0x1000)   HEXK(seq,red);
 if (value & 0x2000)   HEXL(seq,red);
 if (value & 0x4000)   HEXM(seq,red);
 
 if (~value & 0x01)   HEXA1(seq,tma);
 if (~value & 0x02)   HEXA2(seq,tma);
 if (~value & 0x04)   HEXB(seq,tma);
 if (~value & 0x08)   HEXC(seq,tma);
 if (~value & 0x10)   HEXD2(seq,tma);
 if (~value & 0x20)   HEXD1(seq,tma);
 if (~value & 0x40)   HEXE(seq,tma);
 if (~value & 0x80)   HEXF(seq,tma);
 if (~value & 0x800)   HEXG1(seq,tma);
 if (~value & 0x800)   HEXG2(seq,tma);
 if (~value & 0x100)   HEXH(seq,tma);
 if (~value & 0x200)   HEXI(seq,tma);
 if (~value & 0x400)   HEXJ(seq,tma);
 if (~value & 0x1000)   HEXK(seq,tma);
 if (~value & 0x2000)   HEXL(seq,tma);
 if (~value & 0x4000)   HEXM(seq,tma);

}


zxout (int port, int value)
{
 // printf ("OUT %X %X\n", port, value);
  
  
switch (port & 0xFF) {
        /* Periferie PMI-80
         *   periferiemi se komunikovalo na adresách F8, F9, FA a FB 
         *   (klasická čtveřice registrů 8255 – PA, PB, PC, řídicí). 
         *   Displej používal budič a dekodér 1-z-9 typu MH1082, 
         *   připojený na port PC (=adresa FA), bity 0-3. 
         *   Tímto bitem se vybírala pozice na displeji. 
         *   Segmenty ovládal port PA (=adresa F8), 
         *   a to bity 0-6 (bit 7 nebyl zapojený, desetinná tečka nefungovala).
         *   PC4 5 6 slouží pro čtení klavesnice

         */    
    case 0xFA: //// 0xFA led control řídící bity 0-3  která pozice 0xF je poslední  a 7 je první a klavesnice sloupce
         prevLEDcon = LEDcontrol;
         LEDcontrol   = value & 0x0f; //B00001111;
        break;   
    case 0xF8: // 0xF8 led value - segmenty bity 0-6 - bacha jsou negované   PA-0xF8   a PB-0xFA (LEDcontrol)
         switch (LEDcontrol){           
               case 0x0F:  //první segmentofka 0xF
                 display ( value,0);
               break;
               case 0x0E:  //druhá segmentofka
                display ( value,1);
                break;
                case 0x0D:  //třetí segmentofka
                display ( value,2);
                break;
                case 0x0C:  //čtvrtá segmentofka
                 display ( value,3);
                break;
                case 0x0B:  //pátá segmentofka
                display ( value,4);
                break;
                case 0x0A:  //šestá segmentofka
                display ( value,5);
                break;
                case 0x09:  //sedmá segmentofka
                display ( value,6);
                break;
                case 0x08:  //osmá segmentofka
                display ( value,7);
                break;
                case 0x07:  //devátá segmentofka
                display ( value,8);
                break;
                                
               }
                  
             break;
        
          }

//**********************************************
}


/*
 Z80 in-port
*/
int
zxin (int port)
{
//**********************************************

// IO -- read a value from Port (currently defaults to 0)

    //if ((port & 0xFF) == 0xFA) ;;
//**********************************************
 switch (port & 0xFF) {
    case 0x05: //test
        return 0x0a;
        break;
    case 0xFA: //čtení klávesnice
    c = oldC ;
  // specialni podminka na ylute tlacitko 
    if ((LEDcontrol == 0x0c) & (c == 127)) 
      {
      printf (" bude GO %X %X\n", LEDcontrol, c);
      fflush(stdin);
      oldC = 255;
      return (1+2+4+8+(1)*16+(1)*32+(0)*64+128); 
      break;
      }
  // specialni podminka na Enter
    if ((LEDcontrol == 0x07) & (c == 13)) 
      {
      printf (" bude ENTER %X %X\n", LEDcontrol, c);
      fflush(stdin);
      oldC = 255;
      return (1+2+4+8+(0)*16+(1)*32+(1)*64+128);
      break;
      }
    // specialni podminka na 0
    if ((LEDcontrol == 0x0f) & (c == 48))  
      {
      printf (" bude nula %X %X\n", LEDcontrol, c);
      fflush(stdin);
      oldC = 255;
      return (1+2+4+8+(1)*16+(1)*32+(0)*64+128); 
      break;
      }
   // specialni podminka na 4
    if ((LEDcontrol == 0x0e) & (c == 52)) 
      {
      printf (" bude ctverka %X %X\n", LEDcontrol, c);
      fflush(stdin);
      oldC = 255;
      return (1+2+4+8+(1)*16+(1)*32+(0)*64+128); 
      break;
      }      
   /*  switch (LEDcontrol){
          
                           //07 = 3 1     ..mapováno na Ent 3 1
                           //08 Er 7 5    ..          nic 7 5 
                           //09 Er 9 b    ..          nic 9 tab
                           //0Aa M E C    ..     ..   nic / obálka
                           //0B Br F D    ..     ..   SPACE * kalkulačka
                           //0c Er  r GO  ..          nic nic NumLock 
                           //0d L  A  8   ..    ..    nic domeček 8
                           //0e S 6 4     ..           nic 6 4 
                           //0f Er 2 0    ..           nic 2 0
            case 0x0f:       //Er 2 0
                if (c == 0x02 ) { //num 2 
 */
    default:
        return 0xff;
    }
//**********************************************
  return 0xFF;
}

       
int _init()
{

    FILE *file;
    char buffer[MAX_BUF_SIZE];
    int capacity;
    int voltage;
//klavesnice init
	  
	//klavesnice init
	    const char * name = "/dev/tty1";
	    FILE * filePointer = stdin;
	    int fileDescriptor;
	    struct timeval timeout;
	    struct termios term;
	    fd_set rdset;
	    int result, iCycle, nCycles = 10;
	 

	    filePointer = filePointer = fopen( name , "r" ); 
	    if( !filePointer ) return fprintf( stderr, "failed to open %s", name ); 
	    fileDescriptor = fileno( filePointer );
	    setvbuf( filePointer, NULL, _IONBF, 0 );
	    term.c_lflag &= ~ICANON;
	    term.c_lflag &= ~ECHO;
	    tcsetattr( fileDescriptor, TCSANOW, &term );
        //keyinit konec
        //keyinit konec

    // Open the file for reading and writing
    fbfd = open("/dev/fb", O_RDWR);
    if (fbfd == -1) {
        perror("Error: cannot open framebuffer device");
        exit(1);
    }
    printf("The framebuffer device was opened successfully.\n");

    // Get fixed screen information
    if (ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo) == -1) {
        perror("Error reading fixed information");
        exit(2);
    }

    // Get variable screen information
    if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo) == -1) {
        perror("Error reading variable information");
        exit(3);
    }

   // printf("%dx%d, %dbpp\n", vinfo.xres, vinfo.yres, vinfo.bits_per_pixel);

    // Figure out the size of the screen in bytes
    screensize = vinfo.xres * vinfo.yres * vinfo.bits_per_pixel / 8;

    // Map the device to memory
    fbp = (char *)mmap(0, screensize, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if ((int)fbp == -1) {
        perror("Error: failed to map framebuffer device to memory");
        exit(4);
    }
   
       
// prostor pro display je y:0-240 a x:260-320
    // celý display zhasneme
        t = tma;
   	for (int seq = 0; seq < 9; seq++) {

	HEXA1 (seq,t);
	HEXA2 (seq,t);
	HEXB (seq,t);
	HEXC (seq,t);
        HEXD1 (seq,t);
	HEXD2 (seq,t);
	HEXE (seq,t);
	HEXF (seq,t);
	HEXG1 (seq,t);
	HEXG2 (seq,t);
	HEXH (seq,t);
	HEXI (seq,t);
        HEXJ (seq,t);
	HEXK (seq,t);
	HEXL (seq,t);
	HEXM (seq,t);
                                
}


  

  while (1)
    {


    
              FD_ZERO( &rdset );
        FD_SET( fileDescriptor, &rdset );
        timeout.tv_sec  = 0;
        timeout.tv_usec = 200;
        result = select(fileDescriptor+1, &rdset, NULL, NULL, &timeout ); //select( 1, &rdset, NULL, NULL, &timeout );
        c = fgetc( filePointer );
        if (c!=255) oldC = c;
		switch(c) {
	        
	        case '2' :  // cteme kapacitu
		
                         // Otevření souboru pro čtení
   			 file = fopen("/sys/class/power_supply/battery/capacity", "r");
    				if (file == NULL) {
        				perror("Chyba při otevírání souboru");
        			return 1;
    				}

  			  // Čtení obsahu souboru (kapacita baterie)
    				if (fgets(buffer, MAX_BUF_SIZE, file) == NULL) {
        				perror("Chyba při čtení souboru");
        			fclose(file);
        			return 1;
    				}

    		// Zavření souboru
    		fclose(file);

    		// Převedení načteného řetězce na číslo (kapacitu)
    		capacity = atoi(buffer);

    		// Výpis načtené kapacity baterie
    		printf("Kapacita baterie: %d%%\n", capacity);

  		  // Zobrazení načtené kapacity na 7segmentovém displeji
    		printf("7segmentové zobrazení:\n");
    		//display7Segment(capacity);
		fflush(stdout);
	  	     break ;

	case '3' :  // cteme napeti
		
                         // Otevření souboru pro čtení
   			 file = fopen("/sys/class/power_supply/battery/voltage_now", "r");
    				if (file == NULL) {
        				perror("Chyba při otevírání souboru");
        			return 1;
    				}

  			  // Čtení obsahu souboru (napeti baterie)
    				if (fgets(buffer, MAX_BUF_SIZE, file) == NULL) {
        				perror("Chyba při čtení souboru");
        			fclose(file);
        			return 1;
    				}

    		// Zavření souboru
    		fclose(file);

    		// Převedení načteného řetězce na číslo (napeti)
    		voltage = atoi(buffer);

    		// Výpis načtené kapacity baterie
    		printf("Napeti baterie: %d\ n", voltage);

  		  // Zobrazení načtené kapacity na 7segmentovém displeji
    		printf("7segmentové zobrazení:\n");
                                                                     fflush(stdout);
                                                                       char text[10];
                                                                  
                                                                       sprintf(text, "%d", voltage/1000);
                                                                       
                       vinfo.xoffset = 300;                                           
    printf("Zobrazovaný posun: %s\n", vinfo.xoffset);                                                                  

    printf("Zobrazovaný text: %s\n", text);

    printf("Mapování segmentů:\n");
    for (int i = 0; text[i] != '\0'; ++i) {
        char c = text[i];
        if (c >= 32 && c <= 127) {
            uint32_t segments = SixteenSegmentASCII[c - 32]; // Získání mapování pro daný znak

            if (segments != 0) {
                printf("Znak '%c': %08X\n", c, segments);
                display (segments, i ) ; // zobrazujeme na pozici i obsah z segments
            } else {
                printf("Znak '%c' není podporován na 16segmentovém displeji.\n", c);
            }
        } else {
            printf("Znak '%c' není platný ASCII znak.\n", c);
        }
    }

    		
		fflush(stdout);
	  	     break ;

	
		case 0 :
			printf("Game Aborted!!!\n");
	
			    /* restore canonicality (avoid having to type `reset` after every run) */
    				term.c_lflag |= ICANON;
				term.c_lflag |= ECHO;
				tcsetattr( fileDescriptor, TCSANOW, &term );
				if( filePointer != stdin ) fclose( filePointer );
				
			exit(0);
		default:
		if (c!=255) printf("klavesa: %c :%02d\n", c, c);
		 fflush(stdout);
				
			break;			
		}
	
	}
      

  return 0;
         // Uzavřít framebuffer
              

    close(fbfd);
    return 0;
}
