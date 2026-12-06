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

static int keypad_fd = -1; // keypad input device
static int printer_fd = -1; // printer output device
static int dsp_fd = -1;   // sound device, not finished yet
unsigned short *fblines; // memory mapped framebuffer

void printscreen()
{
  unsigned char prnbuf[2+48*192];
  int i;
  
  prnbuf[0] = 0x04;
  prnbuf[1] = 0x00;
  memset(prnbuf + 2, 0, sizeof(prnbuf)-2);
  
  for (i=0;i<192;i++) {
    memcpy(&prnbuf[2+48*i + 6], &memory[0x4000 | (((i>>3)&7)<<5)| (((i>>0)&7)<<8) | (((i>>6)&3)<<11) ], 32);
  }
    
  write(printer_fd, prnbuf, 2+192*48);
}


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


  // some paxes return first event with weird value ... discard this one
  if (ev0.value != 0 && ev0.value != 1)
    return ;
    
  // xxx there are probably many missing keys for manic miner 
  switch (ev0.code)
    {
    case 223: // X / ESC key
      exit (1);
      break;
      
    case 2:  //1
      if (ev0.value == 1)
	kbdlines[1] = ~(1 << 2);/* key2 Lines1 0border 1Randomiye 2-D-rem 3goto 4gosub */
      else
	kbdlines[1] = 0xff;
      break;
      printf ("Key 1\n"); // copied from a test app so as you know what # means what key
      break;
    case 3:   //2
      if (ev0.value == 1)
	kbdlines[2] = ~(1 << 3);/* key2 Lines2 0q 1w 2e 3r 4t*/
      else
	kbdlines[2] = 0xff;
      break;
        printf ("Key 2\n");
      break;
    case 4:    //3
       if (ev0.value == 1)
	kbdlines[3] = ~(1 << 3);/* key3 Lines3 0-1 1-2 2-3 3-4 4-5*/
      else
	kbdlines[3] = 0xff;
      break;
      printf ("Key 3\n");
      break;
    case 5: // "4"
       if (ev0.value == 1)
	kbdlines[4] = ~(1 << 0);/* key4 Lines4 0-0 1-9 2-8 3-7 4-6*/
      else
	kbdlines[4] = 0xff;
      break;
      printf ("Key 4\n");
      break;
    case 8: // 7
      if (ev0.value == 1)
	kbdlines[1] = ~(1 << 4);/* key2 Lines1 0-a 1-s 2-D-rem 3-f 4-g */
      else
	kbdlines[1] = 0xff;
      break;
      printf ("Key 1\n"); // copied from a test app so as you know what # means what key
      break;
    case 102: // func
      if (ev0.value == 1)
	kbdlines[5] = ~(1 << 1);	/* o */
      else
	kbdlines[5] = 0xff;
      break;
      printf ("Key 4\n");
      break;
    case 7: // 6
      if (ev0.value == 1)
	kbdlines[2] = ~(1 << 1);	/* w */
      else
	kbdlines[2] = 0xff;
      break;
    case 9: // 8
      if (ev0.value == 1)
	kbdlines[7] = ~(1 << 0);	/* space */
      else
	kbdlines[7] = 0xff;
      break;
      printf ("Key 5\n");
      break;
    case 14:   // yellow <
    if (ev0.value == 1)
        printscreen();
      break;
    case 28: // enter 
      if (ev0.value == 1)
	kbdlines[6] = ~(1 << 0);	/* enter */
      else
	kbdlines[6] = 0xff;
      break;
    case 11: // 0
    case 6:  // 5
      if (ev0.value == 1)
	kbdlines[5] = ~(1 << 4);	/* y */
      else
	kbdlines[5] = 0xff;
      break;
      printf ("Key 4\n");
      break;
    case 69:   // alpha
    case 10: // 9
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

 
  event();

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
    
    // ikon
      // swap orientation and remove some pixels to fit PAX LCD resolution
  lcdx = x+32;
  lcdy = y+24;
  
  fblines[lcdx + lcdy * LCD_HEIGHT] = speccolors[color];
    // MHI
    /*
  // swap orientation and remove some pixels to fit PAX LCD resolution
  lcdx = 191-y;
  lcdy = x-(x/16);
  
  fblines[lcdx + lcdy * LCD_HEIGHT] = speccolors[color];
  */
} 


/*
 This initializes all PAX related stuff.
 
 Originally there was X11 screen init
*/
void screen_init (void)
{
  int fd;
  int i, j;
  
  // xxx add checks ! 

  keypad_fd = open ("/dev/keypad", O_RDWR);
  i = fcntl(keypad_fd, F_GETFL,0);
  fcntl(keypad_fd, F_SETFL, i| O_NONBLOCK);

  printer_fd = open ("/dev/printer", O_RDWR);

    
  dsp_fd = open("/dev/snd/dsp", O_WRONLY);
  fd = open ("/dev/fb", O_RDWR);
  
  
  // sound test, does not work, to be analyzed later
  // write(dsp_fd,xxx,0x1000);
  
  // fill space above
  fblines = mmap (0, 320 * 240 * 2, 3, 1, fd, 0);
  for (i = 0; i < 240; i++)
    for (j = 0; j < 320; j++)
      {
	fblines[j + i * 320] = RGB(0,0xff,0xff); //i * j;
      }
}
