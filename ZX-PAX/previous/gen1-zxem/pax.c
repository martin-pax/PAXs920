#include <stdint.h>         /* For uint32_t definition                        */
#include <stdbool.h>
#include <string.h>

/*
 This is really ugly PAX-specific ZX emulation code.
 
 No sound yet, otherwise should be working. 
*/
#include <stdlib.h>
#include <stdio.h>

#include <unistd.h>
#include <fcntl.h>
#include <linux/input.h>

#include "zxem.h"
#include "screens.h"   // od ikona obrazek klavesnice 


static int keypad_fd = -1; // keypad input device
static int dsp_fd = -1;   // sound device, not finished yet
unsigned short *fblines; // memory mapped framebuffer

/*
 Handle Linux input events. this maps keystrokes to ZX spectrum keylines
*/
void
event ()
{
  struct input_event ev0;
  int rd;
  rd = read (keypad_fd, &ev0, sizeof (struct input_event));
  if (rd < sizeof (struct input_event))
    return 0;
    
  if (ev0.type != 1)
    return;
    
  // xxx there are probably many missing keys for manic miner 
  switch (ev0.code)
    {
    case 223: // X / ESC key
      exit (1);
      break;
      
    case 2:
      break;
      printf ("Key 1\n"); // copied from a test app so as you know what # means what key
      break;
    case 3:
      break;
      printf ("Key 2\n");
      break;
    case 4:
      break;
      printf ("Key 3\n");
      break;
    case 5:             // "4"
    case 8: // 7
    case 102: // func
      if (ev0.value == 1)
	kbdlines[5] = ~(1 << 1);	/* o */
      else
	kbdlines[5] = 0xff;
      break;
      printf ("Key 4\n");
      break;
    case 11: // 0
    case 6:  // 5
    case 9: // 8
      if (ev0.value == 1)
	kbdlines[7] = ~(1 << 0);	/* space */
      else
	kbdlines[7] = 0xff;
      break;
      printf ("Key 5\n");
      break;
    case 69:   // alpha
    case 10: // 9
    case 7: // 6
      if (ev0.value == 1)
	kbdlines[2] = ~(1 << 1);	/* w */
      else
	kbdlines[2] = 0xff;
      break;

    case 14:
      break;
      printf ("Key CLR\n");
      break;
    case 28: // enter 
      if (ev0.value == 1)
	kbdlines[6] = ~(1 << 0);	/* enter */
      else
	kbdlines[6] = 0xff;
      break;
    default:
      break;
    }
}

/*
 This handles keyboard. Originally this was for X11
*/
void
handle_x ()
{
  fd_set rfds;
  struct timeval tv;
  int retval;

  /* Watch stdin (fd 0) to see when it has input. */
  FD_ZERO (&rfds);
  FD_SET (keypad_fd, &rfds);
  tv.tv_sec = 0;
  tv.tv_usec = 0;
  retval = select (1, &rfds, NULL, NULL, &tv);

  if (retval == -1)
    perror ("select()");

  else if (retval)
    event ();

  return 0;
}


// 565 LCD
#define RGB(r,g,b)  (((r&0x1F)<<11) | ((g&0x2F)<<5) | ((b&0x1F))) 
/* black, blue, red, magenta, green, cyan, yellow and white */
const unsigned short speccolors[8] = {RGB(0,0,0), RGB(0,0,0xff), RGB(0xff,0,0),  RGB(0xFF,0,0xFF), RGB(0,0xFF,0), RGB(0,0xff,0xff), RGB(0xFF,0xFF,0x00), RGB(0xff,0xff,0xff)};

#define LCD_HEIGHT 320
#define LCD_WIDTH 240

/*
 Output pixel at specified ZX spectrum xy coordinate
*/
void
putpix (int x, int y, int color )
{
  int lcdx, lcdy;

 // sanity checks  
  if (y < 0 || y>= 192) 
    return ;
    
  if (x >= 256)
    return ;

  if (x >= 256)
    return ;

  if (color > 7)
    return ;    
  
  // swap orientation and remove some pixels to fit PAX LCD resolution
  lcdx = 320-y; //was MHI 191-y;
  lcdy = x-(x/16);
  
  fblines[lcdx + lcdy * LCD_HEIGHT] = speccolors[color];
} 


/*
 This initializes all PAX related stuff.
 
 Originally there was X11 screen init
*/
void screen_init (void)
{
  int fd;
  int i1, j1;
  
  // xxx add checks ! 
  keypad_fd = open ("/dev/keypad", O_RDWR);
  dsp_fd = open ("/dev/dsp", O_RDWR);
  fd = open ("/dev/fb", O_RDWR);
  
  
  // sound test, does not work, to be analyzed later
  // write(dsp_fd,xxx,0x1000);
  
  // fill space above
  fblines = mmap (0, 320 * 240 * 2, 3, 1, fd, 0);
  for (i1 = 0; i1 < 240; i++)
    for (j1 = 0; j1 < 320; j++)
      {
	fblines[j1 + i1 * 320] = RGB(0,0xff,0xff); //i1 * j1;
      }
// nakresleni klavesnice dole


   unsigned char a,ink,pap,pal;
    uint16_t in=0,pa=7;
    unsigned char c;
    unsigned char std=0; //was 1
    unsigned int x,y,i,j,k,l,m,pos;
    
    uint16_t palette64[64];
	unsigned int line[256];
    // if w is 0 it shows help screen, otherwise it shows screen in current memory[]
    
    int START_X = 100;
    x=START_X;
    y=100; //START_Y;  

    for (j=0;j<3;j++) {              // Screen "third"
        for (i=0;i<8;i++) {          // Line in third
            for (k=0;k<8;k++) {      // Microline
                for (l=32;l>0;l--) { // Byte
                   	    c = screens[j * 2048 + k * 256 + i * 32 + (l-1)];        // Pixel byte
		    	    a = screens[6144 + j * 256 + i * 32 + (l-1)];            // Attr byte
		    /*
                    if (std) {                                              // Handle attributes as ULA
                        ink = a & 0x07;
                        pap = ( a >> 3 ) & 0x07;
			// Na PAXe nemame bright :(
                        //if ( (a & 0x40) == 0x40 ) {  // Bright1 - not for black (0)
                        //    ink += 8;
                        //    pap += 8;
                        //}
						//in = colors[ink];
						//pa = colors[pap];
                    } else {                                                // Otherwise treat as ULA+
                        pal = a >> 6;                                       // Palette suffix
                        ink = a & 0x07;
                        pap = ( a >> 3 ) & 0x07;
                        //in = palette64[pal*16+ink];
                        //pa = palette64[pal*16+8+pap]; 
                    } // 
                    end if
*/     ink =0 ;
       pap = 6; 
                    for (m=0;m<8;m++) {                                     // Pixel

                        if ( (c & 0x01) == 0x01 ) {
				putpix(y,x,ink); //was (256-x,y,ink);
                        } else {
                            	putpix(y,x,pap); //was (256-x,y,pap);
                        } // end if
                        
                        
                        x++;
                        c >>= 1;
                    } // end for m
	
                }  }  
                }  } 
                }



