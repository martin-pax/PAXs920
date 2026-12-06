
#include <stdlib.h>
#include <unistd.h>
#include <stdio.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <string.h>
#include <termios.h>




#include "z80emu.c" // bez toho nejni Z80reset
// #include "z80emu.h" // bez toho nejni zxout
#include "zxem.h"
#include "PMI80_rom.h"
#include "megaROM2.h"
//#include "megaROM_Andy.h"

#define Z80_SPH          12
#define Z80_SPL          13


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


unsigned char *memory;  // memory space including ROM, screenbuffer, etc.
unsigned char kbdlines[8];	// keyboard lines, as per http://www.breakintoprogram.co.uk/hardware/computers/zx-spectrum/keyboard

#include "img.h" // soubor s hexadecimálními daty obrázku klávesnice PMI

void PrintAsBinary(int x)
{
                char bits[16];
                int i = 0;

                while(i < 16)
                {
                                bits[i] = (x & 0x8000) ? '1' : '0';
                                x <<= 1;
                                i++;
                }
                bits[32] = '\0';
                printf("BIN: %s", bits);
}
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
void HEXL(int seq,int t)  //seq je pozice 0-9 a t je RGB color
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
if (!((prevSEq == seq) & (value ==0x7f)))
 {
 
      if (~value & 0x40)   {HEXG1(seq,red); HEXG2(seq,red);}    
      if (~value & 0x20)   HEXF(seq,red);
      if (~value & 0x10)   HEXE(seq,red);
      if (~value & 0x08)   { HEXD1(seq,red); HEXD2(seq,red);}
      if (~value & 0x04)   HEXC(seq,red);
      if (~value & 0x02)   HEXB(seq,red);
      if (~value & 0x01)   { HEXA1(seq,red); HEXA2(seq,red);}
// kdyz nema sviti smazeme

      if (!(~value & 0x40))   {HEXG1(seq,tma); HEXG2(seq,tma);}    
      if (!(~value & 0x20))   HEXF(seq,tma);
      if (!(~value & 0x10))   HEXE(seq,tma);
      if (!(~value & 0x08))   { HEXD1(seq,tma); HEXD2(seq,tma);}
      if (!(~value & 0x04))   HEXC(seq,tma);
      if (!(~value & 0x02))   HEXB(seq,tma);
      if (!(~value & 0x01))   { HEXA1(seq,tma); HEXA2(seq,tma);}
   }
   prevSEq = seq;
}


/*
 ZX OUT port
 
 this should be implemented for sound
*/
void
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
       //           keyOUT = 0x00;
                  return (1+2+4+8+(1)*16+(0)*32+(1)*64+128); 
                  break;
                   }
                if (c == 0x0a ) {  //num 0
       //           keyOUT = 0x00;
                  return (1+2+4+8+(1)*16+(1)*32+(0)*64+128); 
                  break;
                   }
               return 0xff; 
               break;

               case 0x0e:  // S 6 4
                if (c == 0x06 ) {  //num 6
       //           keyOUT = 0x00;
                  return (1+2+4+8+(1)*16+(0)*32+(1)*64+128); 
                  break;
                   }
                if (c == 0x04 ) { //num 4
       //           keyOUT = 0x00;
                  return (1+2+4+8+(1)*16+(1)*32+(0)*64+128); 
                  break;
                   }
               return 0xff; 
               break;
               
               case 0x0d:  // L A 8
                if (c == 0x11 ) {  //num domeček = A
        //          keyOUT = 0x00;
                  return (1+2+4+8+(1)*16+(0)*32+(1)*64+128); 
                  break;
                   }
                if (c == 0x08 ) { //num 8
        //          keyOUT = 0x00;
                  return (1+2+4+8+(1)*16+(1)*32+(0)*64+128); 
                  break;
                   }
               return 0xff; 
               break;
               
               case 0x0c: // Er R GO(execute)
                if (c == 0x127 ) { // PAX zluta klaesa = GO nebo EXecute
        //          keyOUT = 0x00;
                 printf("here GO");
                 fflush(stdout);
                  return (1+2+4+8+(1)*16+(1)*32+(0)*64+128); 
                  break;
                   }
               return 0xff; 
               break;
               
               case 0x0b:  //BR F D
               if (c == 0x15 ) {  //num SPACE = Br 
        //          keyOUT = 0x00;
                  return (1+2+4+8+(0)*16+(1)*32+(1)*64+128); 
                  break;
                   }
                if (c == 0x0c ) {  //num * = F 
       //           keyOUT = 0x00;
                  return (1+2+4+8+(1)*16+(0)*32+(1)*64+128); 
                  break;
                   }
                if (c == 0x14 ) { // kallukačka = D
       //           keyOUT = 0x00;
                  return (1+2+4+8+(1)*16+(1)*32+(0)*64+128); 
                  break;
                   }
               return 0xff; 
               break;

               case 0x0a:   // M E C
                
                if (c == 0x0b) {  // num/ -> E
       //           keyOUT = 0x00;
                  return (1+2+4+8+(1)*16+(0)*32+(1)*64+128); 
                  break;
                   }

                if (c == 0x13 ) { // num obálka -> C
       //           keyOUT = 0x00;
                  return (1+2+4+8+(1)*16+(1)*32+(0)*64+128); 
                  break;
                   }
              return 0xff; 
              break;

                case 0x09:  // Er 9 B
               if (c == 0x12 ) {  //num tab -> B
       //           keyOUT = 0x00; 
                  return (1+2+4+8+(1)*16+(0)*32+(1)*64+128); 
                  break;
                   }
                if (c == 0x09 ) {  //num9
      //            keyOUT = 0x00; 
                  return (1+2+4+8+(1)*16+(1)*32+(0)*64+128); 
                  break;
                   }
              return 0xff; 
              break;


              case 0x08:  // Er 7 5
               if (c == 0x07 ) {  //num7
      //            keyOUT = 0x00; 
                  return (1+2+4+8+(1)*16+(0)*32+(1)*64+128); 
                  break;
                   }
                if (c == 0x05 ) {  //num 5
     //             keyOUT = 0x00; 
                  return (1+2+4+8+(1)*16+(1)*32+(0)*64+128); 
                  break;
                   }
              return 0xff; 
              break;


               case 0x07:   
                if (c == 0x0F ) {  //num ENT
     //             keyOUT = 0x00;
                  return (1+2+4+8+(0)*16+(1)*32+(1)*64+128); 
                  break;
                   }
                 if (c == 0x03 ) {  // num 3
     //             keyOUT = 0x00;
                  return (1+2+4+8+(1)*16+(0)*32+(1)*64+128); 
                  break;
                   }
                if (c == 0x01 ) {  //num 1
     //             keyOUT = 0x00;
                  return (1+2+4+8+(1)*16+(1)*32+(0)*64+128); 
                  break;
                   }
              return 0xff; 
              break;
            }          
 */
    default:
        return 0xff;
    }
//**********************************************
  return 0xFF;
}


/*
 This handles writes to low memory to allow screen redraw. All changes are
 stored in global memory[] buffer
*/
void
z80lowmemwrite (int addr, int val)
{
  // pokus o zápis do dolního kila ROM paměti (podívej do z80user.h) < 0x400
      printf ("Unhandled ROMwrite addr=%X val= %X\n", addr, val);
}
        
int _init()
{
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
   
        
    // Figure out where in memory to put the picure
    for (y = 00; y < 240; y++)
        for (x = 00; x < 260; x++) {	
            location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) +
                       (y+vinfo.yoffset) * finfo.line_length;
             { 
             //assume 16bpp
                int b = 64 - (y-100)/16; //100;
                int g = (x-100)/6;     // A little green
                int r = x; //31-(y-100)/16;    // A lot of red
                int picturepos = ((260-x)*240+y);              // 6 0 0 
                unsigned short int t = img_data[picturepos*3] << 6 | img_data[picturepos*3+1] | img_data[picturepos*3+2] ; // r<<11 | g << 5 | b;
                *((unsigned short int*)(fbp + location)) = t;
            }
        }
       
       // mazeme hex display pozadi
    for (y = 00; y < 240; y++)
        for (x = 260; x < 320; x++) {	
            location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) +
                       (y+vinfo.yoffset) * finfo.line_length;
             { 
             //assume 16bpp
                int b = 0; //64 - (y-100)/16; //100;
                int g = 0; //(x-100)/6;     // A little green
                int r = 0; // x; //31-(y-100)/16;    // A lot of red
                int picturepos = ((320-x)*240+y);              // 6 0 0 
                unsigned short int t = r<<11 | g << 5 | b; //img_data[picturepos*3] << 6 | img_data[picturepos*3+1] | img_data[picturepos*3+2] ;  
                *((unsigned short int*)(fbp + location)) = t;
            }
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


  
     
         // emulovat 
         
  char *romfilename;
  int fd;
  int cycles;
  int i;
  struct stat sb;

  Z80_STATE state;

  memory = (unsigned char *) malloc (0x10000);
  memset (memory, 0, 0x10000);
  memcpy (&memory[0x0], &ROM[0x0], 1024); //zkopirujeme PMI-ROM do RAM
  memcpy (&memory[0x0400], &ROM2[0x1000], 1024); //zkopirujeme část megaROM2.h do RAM na 0x0400
/*  &ROM2[0x000] Cosmos a pong
    &ROM2[0x100] "br-Stop"
    &ROM2[0x200] "0400"
    &ROM2[0x1000] "pmi -80" A DALSI EFEKT / intension
    &ROM2[0x1400] "Spool"
*/
  for (i = 0; i < 8; i++)
    kbdlines[i] = 0x1f;


  

  Z80Reset (&state);

  state.pc = 0x0000;


  cycles = 0;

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
	
		
      cycles += Z80Emulate (&state, 200 /*cycles */ , NULL);
 //         for (int o = 0; o < (10000); o++) ; //zpomlait
     /*if (cycles > 1024*10)
	{
	  handle_x (); // handle keyboard (keypad)
	  Z80Interrupt (&state, 0, NULL);
	  cycles = 0;
	}
   */
      if (cycles > 3024000 * 200)
	{
	  // Z80Interrupt (&state, 0, NULL);
	  cycles = 0;
	  printf ("smycka dobehla\n");
	   for (x = 0; x < 320; x++) // CLS
	   for (y = 0; y < 240; y++)  {  		
              	 location = (x+vinfo.xoffset) * (vinfo.bits_per_pixel/8) + ((seq*27)+y+vinfo.yoffset) * finfo.line_length;
                *((unsigned short int*)(fbp + location)) = 0 | 0 | 0; }

          munmap(fbp, screensize);
          sleep (1);
           exit (1);
	}
      }

  return 0;
         // Uzavřít framebuffer
              

    close(fbfd);
    return 0;
}
