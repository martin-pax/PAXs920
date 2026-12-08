// btinput.h - Bluetooth keyboard / mouse / joystick state shared by pax_hid_host
// (writer, BTstack on the PAX) and our emulators (readers).
//
// The writer keeps /tmp/btinput.state (one struct, mmap'ed MAP_SHARED) up to date.
// Readers mmap it read-only and poll it every frame:
//   - keys:   bitmap of pressed HID keyboard usages (page 0x07), incl. modifiers 0xE0..0xE7
//   - mouse:  accumulated relative motion (diff against your previous read) + buttons
//   - joy:    absolute axes normalised to -32767..32767, hat (-1 = centre, 0..7 = N,NE,E..NW), buttons
// Polling at 50 Hz loses nothing except taps shorter than one frame.
//
// Minimal reader:
//   static btin_reader_t r;
//   btin_open(&r);                          // returns 0 when BT is not running (try again later)
//   btin_poll(&r, on_key, on_mouse, user);  // callbacks for key press/release + mouse delta
#ifndef BTINPUT_H
#define BTINPUT_H
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>

#define BTIN_PATH  "/tmp/btinput.state"
#define BTIN_MAGIC 0x4E495442u               /* "BTIN" */

#define BTIN_CONN_KEYBOARD 1u
#define BTIN_CONN_MOUSE    2u
#define BTIN_CONN_JOYSTICK 4u

typedef struct {
    uint32_t magic;            // BTIN_MAGIC once initialised
    volatile uint32_t seq;     // incremented after every update
    uint32_t connected;        // BTIN_CONN_* bits of currently connected devices
    uint8_t  keys[32];         // bit n = HID usage n pressed
    int32_t  mouse_dx, mouse_dy, mouse_wheel;   // running sums (wrap around)
    uint32_t mouse_buttons;    // bit0 left, bit1 right, bit2 middle
    int32_t  joy_axis[6];      // X Y Z Rx Ry Rz
    int32_t  joy_hat;          // -1 centre, 0..7
    uint32_t joy_buttons;      // bit n = button n+1
    uint32_t reserved[8];
} btin_state_t;

static inline int btin_key_down(const btin_state_t *s, int usage){
    return (s->keys[(usage >> 3) & 31] >> (usage & 7)) & 1;
}

typedef struct {
    const btin_state_t *s;
    int fd;
    uint32_t last_seq;
    uint8_t  last_keys[32];
    int32_t  last_dx, last_dy, last_wheel;
    uint32_t last_buttons;
} btin_reader_t;

static inline int btin_open(btin_reader_t *r){
    if (r->s) return 1;
    int fd = open(BTIN_PATH, O_RDONLY);
    if (fd < 0) return 0;
    void *p = mmap(0, sizeof(btin_state_t), PROT_READ, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED){ close(fd); return 0; }
    r->s = (const btin_state_t *)p; r->fd = fd;
    if (r->s->magic != BTIN_MAGIC){ munmap(p, sizeof(btin_state_t)); close(fd); r->s = 0; return 0; }
    r->last_seq = r->s->seq;
    memcpy(r->last_keys, r->s->keys, 32);
    r->last_dx = r->s->mouse_dx; r->last_dy = r->s->mouse_dy; r->last_wheel = r->s->mouse_wheel;
    r->last_buttons = r->s->mouse_buttons;
    return 1;
}

// on_key(usage, pressed, user); on_mouse(dx, dy, wheel, buttons, user) - either may be NULL.
// Returns 1 if something changed.
static inline int btin_poll(btin_reader_t *r,
                            void (*on_key)(int usage, int pressed, void *user),
                            void (*on_mouse)(int dx, int dy, int wheel, unsigned buttons, void *user),
                            void *user){
    if (!r->s && !btin_open(r)) return 0;
    const btin_state_t *s = r->s;
    uint32_t seq = s->seq;
    if (seq == r->last_seq) return 0;
    r->last_seq = seq;
    uint8_t k[32]; memcpy(k, s->keys, 32);
    for (int i = 0; i < 32; i++){
        uint8_t d = k[i] ^ r->last_keys[i];
        if (!d) continue;
        for (int b = 0; b < 8; b++) if (d & (1 << b))
            if (on_key) on_key(i * 8 + b, (k[i] >> b) & 1, user);
    }
    memcpy(r->last_keys, k, 32);
    int32_t dx = s->mouse_dx, dy = s->mouse_dy, w = s->mouse_wheel; uint32_t mb = s->mouse_buttons;
    if (dx != r->last_dx || dy != r->last_dy || w != r->last_wheel || mb != r->last_buttons){
        if (on_mouse) on_mouse(dx - r->last_dx, dy - r->last_dy, w - r->last_wheel, mb, user);
        r->last_dx = dx; r->last_dy = dy; r->last_wheel = w; r->last_buttons = mb;
    }
    return 1;
}

// HID keyboard usage codes most emulators need
enum {
    BTK_A = 0x04, BTK_Z = 0x1D, BTK_1 = 0x1E, BTK_0 = 0x27,
    BTK_ENTER = 0x28, BTK_ESC = 0x29, BTK_BACKSPACE = 0x2A, BTK_TAB = 0x2B, BTK_SPACE = 0x2C,
    BTK_MINUS = 0x2D, BTK_EQUAL = 0x2E, BTK_LBRACKET = 0x2F, BTK_RBRACKET = 0x30, BTK_BACKSLASH = 0x31,
    BTK_SEMICOLON = 0x33, BTK_QUOTE = 0x34, BTK_GRAVE = 0x35, BTK_COMMA = 0x36, BTK_DOT = 0x37, BTK_SLASH = 0x38,
    BTK_CAPSLOCK = 0x39, BTK_F1 = 0x3A, BTK_F12 = 0x45,
    BTK_PRINTSCREEN = 0x46, BTK_SCROLLLOCK = 0x47, BTK_PAUSE = 0x48,
    BTK_INSERT = 0x49, BTK_HOME = 0x4A, BTK_PAGEUP = 0x4B, BTK_DELETE = 0x4C, BTK_END = 0x4D, BTK_PAGEDOWN = 0x4E,
    BTK_RIGHT = 0x4F, BTK_LEFT = 0x50, BTK_DOWN = 0x51, BTK_UP = 0x52,
    BTK_NUMLOCK = 0x53, BTK_KP_SLASH = 0x54, BTK_KP_STAR = 0x55, BTK_KP_MINUS = 0x56, BTK_KP_PLUS = 0x57,
    BTK_KP_ENTER = 0x58, BTK_KP_1 = 0x59, BTK_KP_0 = 0x62, BTK_KP_DOT = 0x63,
    BTK_LCTRL = 0xE0, BTK_LSHIFT = 0xE1, BTK_LALT = 0xE2, BTK_LGUI = 0xE3,
    BTK_RCTRL = 0xE4, BTK_RSHIFT = 0xE5, BTK_RALT = 0xE6, BTK_RGUI = 0xE7
};
#endif
