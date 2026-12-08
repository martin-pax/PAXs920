/*
 * Copyright (C) 2017 BlueKitchen GmbH
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of the copyright holders nor the names of
 *    contributors may be used to endorse or promote products derived
 *    from this software without specific prior written permission.
 * 4. Any redistribution, use, or modification is done solely for
 *    personal benefit and not for any commercial purpose or for
 *    monetary gain.
 *
 * THIS SOFTWARE IS PROVIDED BY BLUEKITCHEN GMBH AND CONTRIBUTORS
 * ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 * FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL BLUEKITCHEN
 * GMBH OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 * BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS
 * OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED
 * AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF
 * THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 *
 * Please inquire about commercial licensing options at 
 * contact@bluekitchen-gmbh.com
 *
 */

#define BTSTACK_FILE__ "hid_host_demo.c"

/*
 * hid_host_demo.c
 */

/* EXAMPLE_START(hid_host_demo): HID Host Classic
 *
 * @text This example implements a HID Host. For now, it connects to a fixed device.
 * It will connect in Report protocol mode if this mode is supported by the HID Device,
 * otherwise it will fall back to BOOT protocol mode. 
 */

#include <inttypes.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>

#include "btstack_config.h"
#include "btstack.h"

#define MAX_ATTRIBUTE_VALUE_SIZE 300

#ifndef REMOTE_ADDR_STRING
#define REMOTE_ADDR_STRING "00:1A:7D:DA:71:01"
#endif
static const char * remote_addr_string = REMOTE_ADDR_STRING;

static bd_addr_t remote_addr;

// ---- PAX S920 additions ----------------------------------------------------
// Finds a keyboard by inquiry (Class of Device) unless HID_ADDR is set, shows the
// pairing passkey, and writes state/keys to files for patch.so / emulators:
//   /tmp/bthid_state  one line: SEARCHING / FOUND name addr / PASSKEY nnnnnn /
//                     PIN 0000 / CONNECTED addr / READY / DISCONNECTED / FAILED x
//   /tmp/btkeys.txt   typed characters (appended)
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "btinput.h"
static btin_state_t *pax_in = 0;
static void pax_in_open(void){
    unlink(BTIN_PATH);
    int fd = open(BTIN_PATH, O_RDWR | O_CREAT, 0644);
    if (fd < 0) return;
    if (ftruncate(fd, sizeof(btin_state_t)) == 0){
        void *p = mmap(0, sizeof(btin_state_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (p != MAP_FAILED){ pax_in = p; memset(pax_in, 0, sizeof *pax_in); pax_in->joy_hat = -1; pax_in->magic = BTIN_MAGIC; }
    }
    fchmod(fd, 0644);
    close(fd);
}
static void pax_in_commit(void){ if (pax_in){ __sync_synchronize(); pax_in->seq++; } }
// joystick test file /tmp/btjoy.txt "x y z rz hat buttons"
static void pax_joy_write(void){
    if (!pax_in) return;
    FILE *f = fopen("/tmp/btjoy.tmp", "w");
    if (f){ fprintf(f, "%d %d %d %d %d %u\n", pax_in->joy_axis[0], pax_in->joy_axis[1], pax_in->joy_axis[2], pax_in->joy_axis[5], pax_in->joy_hat, pax_in->joy_buttons); fclose(f); rename("/tmp/btjoy.tmp", "/tmp/btjoy.txt"); }
}
static int pax_have_addr = 0;
#define PAX_LAST_KBD "/data/app/MAINAPP/btstack/last_kbd"
#define PAX_PAIRED   "/data/app/MAINAPP/btstack/paired"
static int pax_found = 0;
static uint32_t pax_found_cod = 0;
static int pax_noauth = 0;                 // current pairing target: connect without authentication
static int pax_list_noauth[8];
// scan list for the selection UI (/tmp/bthid_scan), commands from /tmp/bthid_cmd
static struct { bd_addr_t a; uint32_t cod; uint8_t psrm; uint16_t co; char name[40]; int named; } pax_scan[12];
static int pax_sn = 0, pax_name_busy = 0, pax_scanning = 0;
static const char *pax_cod_type(uint32_t cod){
    int major = (cod >> 8) & 0x1f;
    if (major == 5){
        if ((cod & 0xC0) == 0xC0) return "kbd+mouse";
        if (((cod >> 2) & 0xF) == 1) return "joystick";
        if (((cod >> 2) & 0xF) == 2) return "gamepad";
        if (cod & 0x40) return "keyboard";
        if (cod & 0x80) return "mouse";
        return "hid";
    }
    if (major == 4) return "audio";
    if (major == 2) return "phone";
    if (major == 1) return "computer";
    if (major == 3) return "network";
    return "other";
}
static void pax_scan_write(void){
    FILE *f = fopen("/tmp/bthid_scan.tmp", "w"); if (!f) return;
    for (int i = 0; i < pax_sn; i++)
        fprintf(f, "%s|%s|%s\n", bd_addr_to_str(pax_scan[i].a), pax_cod_type(pax_scan[i].cod), pax_scan[i].name);
    fclose(f); rename("/tmp/bthid_scan.tmp", "/tmp/bthid_scan");
}
// several HID devices (keyboard + mouse ...): paired list + connected slots
static bd_addr_t pax_list[8]; static int pax_n = 0, pax_idx = 0, pax_pairmode = 0, pax_connecting = 0, pax_quiet = 0;
static struct { uint16_t cid; bd_addr_t a; int mouse; int ready; uint8_t desc[1024]; int desc_len; } pax_dev[4];
static void pax_state(const char *fmt, ...);
static int pax_dev_find(uint16_t cid){ for (int i = 0; i < 4; i++) if (pax_dev[i].cid && pax_dev[i].cid == cid) return i; return -1; }
// HID descriptor: from BTstack (outgoing connection, SDP) or our saved copy (device reconnected by itself)
static void pax_desc_file(const bd_addr_t a, char *p, int n){ snprintf(p, n, "/data/app/MAINAPP/btstack/desc_%s.bin", bd_addr_to_str_with_delimiter(a, '-')); }
// order: our copy (saved, or taken over after a COMPLETE SDP download) first; BTstack's storage
// can hold a half-downloaded descriptor after a failed SDP query (status 0x07)
static int pax_desc_get(uint16_t cid, const uint8_t **d){
    for (int i = 0; i < 4; i++) if (pax_dev[i].cid == cid && pax_dev[i].desc_len > 0){ *d = pax_dev[i].desc; return pax_dev[i].desc_len; }
    int l = hid_descriptor_storage_get_descriptor_len(cid);
    if (l > 0){ *d = hid_descriptor_storage_get_descriptor_data(cid); return l; }
    *d = 0; return 0;
}
// descriptor downloaded completely: becomes our copy + saved for the device's own reconnects
static void pax_desc_take(uint16_t cid){
    int l = hid_descriptor_storage_get_descriptor_len(cid);
    for (int i = 0; i < 4; i++) if (pax_dev[i].cid == cid && l > 0 && l <= (int)sizeof pax_dev[i].desc){
        memcpy(pax_dev[i].desc, hid_descriptor_storage_get_descriptor_data(cid), l);
        pax_dev[i].desc_len = l;
        char fp[96]; pax_desc_file(pax_dev[i].a, fp, sizeof fp);
        FILE *f = fopen(fp, "wb"); if (f){ fwrite(pax_dev[i].desc, 1, l, f); fclose(f); }
        printf("descriptor %d bytes saved\n", l);
    }
}
static const uint8_t *pax_rd;
static int pax_addr_connected(bd_addr_t a){ for (int i = 0; i < 4; i++) if (pax_dev[i].cid && !memcmp(pax_dev[i].a, a, 6)) return 1; return 0; }
static void pax_devs_write(void){
    FILE *f = fopen("/tmp/bthid_devs.tmp", "w"); if (!f) return;
    for (int i = 0; i < 4; i++) if (pax_dev[i].cid)
        fprintf(f, "%s %s %s\n", bd_addr_to_str(pax_dev[i].a), pax_dev[i].mouse == 2 ? "joystick" : pax_dev[i].mouse ? "mouse" : "keyboard", pax_dev[i].ready ? "ready" : "connecting");
    fclose(f); rename("/tmp/bthid_devs.tmp", "/tmp/bthid_devs");
}
static void pax_summary(void){
    int k = 0, m = 0, j = 0;
    for (int i = 0; i < 4; i++) if (pax_dev[i].cid && pax_dev[i].ready){ if (pax_dev[i].mouse == 2) j++; else if (pax_dev[i].mouse) m++; else k++; }
    pax_devs_write();
    if (pax_in){
        pax_in->connected = (k ? BTIN_CONN_KEYBOARD : 0) | (m ? BTIN_CONN_MOUSE : 0) | (j ? BTIN_CONN_JOYSTICK : 0);
        if (!k) memset(pax_in->keys, 0, 32);            // no stuck keys after a disconnect
        if (!m) pax_in->mouse_buttons = 0;
        if (!j){ pax_in->joy_buttons = 0; pax_in->joy_hat = -1; memset(pax_in->joy_axis, 0, sizeof pax_in->joy_axis); }
        pax_in_commit();
    }
    if (k || m || j) pax_state("READY%s%s%s", k ? " keyboard" : "", m ? " mouse" : "", j ? " joystick" : "");
    else pax_state("WAITING - press a key / move mouse");
}
static void pax_paired_save(void){
    FILE *f = fopen(PAX_PAIRED, "w");
    if (f){ for (int i = 0; i < pax_n; i++) fprintf(f, "%s%s\n", bd_addr_to_str(pax_list[i]), pax_list_noauth[i] ? " noauth" : ""); fclose(f); }
}
static void pax_paired_add(bd_addr_t a, int noauth){
    for (int i = 0; i < pax_n; i++) if (!memcmp(pax_list[i], a, 6)){ if (noauth >= 0){ pax_list_noauth[i] = noauth; pax_paired_save(); } return; }
    if (pax_n < 8){ pax_list_noauth[pax_n] = noauth > 0; memcpy(pax_list[pax_n++], a, 6); }
    pax_paired_save();
}
static void pax_state(const char *fmt, ...){
    char b[128]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    FILE *f = fopen("/tmp/bthid_state.tmp", "w");
    if (f){ fprintf(f, "%s\n", b); fclose(f); rename("/tmp/bthid_state.tmp", "/tmp/bthid_state"); }
    printf("[STATE] %s\n", b); fflush(stdout);
}
static void pax_key(uint8_t c){
    FILE *f = fopen("/tmp/btkeys.txt", "a");
    if (f){ fputc(c, f); fclose(f); }
}
// mouse: absolute position on the 240x320 screen + buttons -> /tmp/btmouse.txt
static int pax_mx = 120, pax_my = 160, pax_mb = 0, pax_mw = 0;
static void pax_mouse_write(void){
    FILE *f = fopen("/tmp/btmouse.tmp", "w");
    if (f){ fprintf(f, "%d %d %d %d\n", pax_mx, pax_my, pax_mb, pax_mw); fclose(f); rename("/tmp/btmouse.tmp", "/tmp/btmouse.txt"); }
}
static btstack_timer_source_t pax_retry_timer;
static int pax_retries = 0;
static void pax_retry_handler(btstack_timer_source_t *ts);
static void pax_schedule_retry(void){
    if (pax_retries >= 6){ pax_state("FAILED - press 1 to retry"); return; }
    pax_retries++;
    printf("retry %d in 3 s\n", pax_retries);
    btstack_run_loop_set_timer_handler(&pax_retry_timer, pax_retry_handler);
    btstack_run_loop_set_timer(&pax_retry_timer, 3000);
    btstack_run_loop_add_timer(&pax_retry_timer);
}
static int pax_is_keyboard(uint32_t cod, const char *name){
    int major = (cod >> 8) & 0x1f;                  // 0x05 = peripheral
    if (major == 0x05 && (cod & 0xC0)) return 1;    // minor: keyboard (0x40) / pointing (0x80) bit
    if (name){
        char a[64]; int i; for (i = 0; name[i] && i < 63; i++) a[i] = (name[i]>='A'&&name[i]<='Z') ? name[i]+32 : name[i]; a[i] = 0;
        if (strstr(a, "keyboard") || strstr(a, "kbd") || strstr(a, "mouse")) return 1;
    }
    return 0;
}

static btstack_packet_callback_registration_t hci_event_callback_registration;

// Simplified US Keyboard with Shift modifier

#define CHAR_ILLEGAL     0xff
#define CHAR_RETURN     '\n'
#define CHAR_ESCAPE      27
#define CHAR_TAB         '\t'
#define CHAR_BACKSPACE   0x7f

/**
 * English (US)
 */
static const uint8_t keytable_us_none [] = {
    CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,             /*   0-3 */
    'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j',                   /*  4-13 */
    'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r', 's', 't',                   /* 14-23 */
    'u', 'v', 'w', 'x', 'y', 'z',                                       /* 24-29 */
    '1', '2', '3', '4', '5', '6', '7', '8', '9', '0',                   /* 30-39 */
    CHAR_RETURN, CHAR_ESCAPE, CHAR_BACKSPACE, CHAR_TAB, ' ',            /* 40-44 */
    '-', '=', '[', ']', '\\', CHAR_ILLEGAL, ';', '\'', 0x60, ',',       /* 45-54 */
    '.', '/', CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,   /* 55-60 */
    CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,             /* 61-64 */
    CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,             /* 65-68 */
    CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,             /* 69-72 */
    CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,             /* 73-76 */
    CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,             /* 77-80 */
    CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,             /* 81-84 */
    '*', '-', '+', '\n', '1', '2', '3', '4', '5',                       /* 85-97 */
    '6', '7', '8', '9', '0', '.', 0xa7,                                 /* 97-100 */
}; 

static const uint8_t keytable_us_shift[] = {
    CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,             /*  0-3  */
    'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J',                   /*  4-13 */
    'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T',                   /* 14-23 */
    'U', 'V', 'W', 'X', 'Y', 'Z',                                       /* 24-29 */
    '!', '@', '#', '$', '%', '^', '&', '*', '(', ')',                   /* 30-39 */
    CHAR_RETURN, CHAR_ESCAPE, CHAR_BACKSPACE, CHAR_TAB, ' ',            /* 40-44 */
    '_', '+', '{', '}', '|', CHAR_ILLEGAL, ':', '"', 0x7E, '<',         /* 45-54 */
    '>', '?', CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,   /* 55-60 */
    CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,             /* 61-64 */
    CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,             /* 65-68 */
    CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,             /* 69-72 */
    CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,             /* 73-76 */
    CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,             /* 77-80 */
    CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL, CHAR_ILLEGAL,             /* 81-84 */
    '*', '-', '+', '\n', '1', '2', '3', '4', '5',                       /* 85-97 */
    '6', '7', '8', '9', '0', '.', 0xb1,                                 /* 97-100 */
}; 

// SDP
static uint8_t hid_descriptor_storage[MAX_ATTRIBUTE_VALUE_SIZE];

// App
static enum {
    APP_IDLE,
    APP_CONNECTED
} app_state = APP_IDLE;

static uint16_t hid_host_cid = 0;
static bool     hid_host_descriptor_available = false;
static hid_protocol_mode_t hid_host_report_mode = HID_PROTOCOL_MODE_REPORT;

/* @section Main application configuration
 *
 * @text In the application configuration, L2CAP and HID host are initialized, and the link policies 
 * are set to allow sniff mode and role change. 
 */

/* LISTING_START(PanuSetup): Panu setup */
static void packet_handler (uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size);

static void hid_host_setup(void){

    // Initialize L2CAP
    l2cap_init();

#ifdef ENABLE_BLE
    // Initialize LE Security Manager. Needed for cross-transport key derivation
    sm_init();
#endif

    // Initialize HID Host
    hid_host_init(hid_descriptor_storage, sizeof(hid_descriptor_storage));
    hid_host_register_packet_handler(packet_handler);

    // Allow sniff mode requests by HID device and support role switch
    gap_set_default_link_policy_settings(LM_LINK_POLICY_ENABLE_SNIFF_MODE | LM_LINK_POLICY_ENABLE_ROLE_SWITCH);

    // try to become master on incoming connections
    hci_set_master_slave_policy(HCI_ROLE_MASTER);

    // register for HCI events
    hci_event_callback_registration.callback = &packet_handler;
    hci_add_event_handler(&hci_event_callback_registration);

    // make discoverable to allow HID device to initiate connection
    gap_discoverable_control(1);

    // Disable stdout buffering
    setvbuf(stdin, NULL, _IONBF, 0);
}
/* LISTING_END */

/*
 * @section HID Report Handler
 * 
 * @text Use BTstack's compact HID Parser to process incoming HID Report in Report protocol mode. 
 * Iterate over all fields and process fields with usage page = 0x07 / Keyboard
 * Check if SHIFT is down and process first character (don't handle multiple key presses)
 * 
 */

#define NUM_KEYS 6
static uint8_t last_keys[NUM_KEYS];
static bool hid_host_caps_lock;

static uint16_t hid_host_led_report_id;
static uint8_t  hid_host_led_report_len;
static uint8_t  hid_host_led_caps_lock_bit;

static void hid_host_set_leds(void){
    if (hid_host_led_report_len == 0) return;

    uint8_t output_report[8];

    uint8_t caps_lock_report_offset = hid_host_led_caps_lock_bit >> 3;
    if (caps_lock_report_offset >= sizeof(output_report)) return;

    memset(output_report, 0, sizeof(output_report));
    if (hid_host_caps_lock){
        output_report[caps_lock_report_offset] = 1 << (hid_host_led_caps_lock_bit & 0x07);
    }
    hid_host_send_report(hid_host_cid, hid_host_led_report_id, output_report, hid_host_led_report_len);
}

static void hid_host_demo_lookup_caps_lock_led(void){
    btstack_hid_usage_iterator_t iterator;
    const uint8_t *hid_descriptor;
    const uint16_t hid_descriptor_len = pax_desc_get(hid_host_cid, &hid_descriptor);
    if (!hid_descriptor_len) return;
    btstack_hid_usage_iterator_init(&iterator, hid_descriptor, hid_descriptor_len, HID_REPORT_TYPE_OUTPUT);
    while (btstack_hid_usage_iterator_has_more(&iterator)){
        btstack_hid_usage_item_t item;
        btstack_hid_usage_iterator_get_item(&iterator, &item);
        if (item.usage_page == HID_USAGE_PAGE_LED && item.usage == HID_USAGE_LED_CAPS_LOCK){
            hid_host_led_report_id     = item.report_id;
            hid_host_led_report_len    = btstack_hid_get_report_size_for_id(hid_host_led_report_id, HID_REPORT_TYPE_OUTPUT, hid_descriptor, hid_descriptor_len);
            hid_host_led_caps_lock_bit = (uint8_t) item.bit_pos;
            printf("Found CAPS LOCK in Output Report with ID 0x%04x at bit %3u\n", hid_host_led_report_id, hid_host_led_caps_lock_bit);
        }
    }
}

static int pax_enter_fix(uint16_t cid){
    static char list[512]; static long loaded = 0;
    if (!loaded){ loaded = 1; FILE *f = fopen("/data/app/MAINAPP/btstack/enter_fix", "r"); if (f){ size_t n = fread(list, 1, sizeof list - 1, f); list[n] = 0; fclose(f); } }
    int di = pax_dev_find(cid);
    return di >= 0 && list[0] && strstr(list, bd_addr_to_str(pax_dev[di].a)) != NULL;
}
static void hid_host_handle_interrupt_report(uint16_t cid, const uint8_t * report, uint16_t report_len){
    // check if HID Input Report
    if (report_len < 1) return;
    if (*report != 0xa1) return; 
    
    report++;
    report_len--;
    
    btstack_hid_parser_t parser;
    const uint8_t *pdesc; int pdesc_len = pax_desc_get(cid, &pdesc);
    if (!pdesc_len) return;
    btstack_hid_parser_init(&parser, pdesc, pdesc_len, 
        HID_REPORT_TYPE_INPUT, report, report_len);

    int pax_mouse_seen = 0, joy_seen = 0, kbd_seen = 0, rel_seen = 0;
    uint32_t btn = 0; int btn_seen = 0;
    uint8_t kmap[32]; memset(kmap, 0, sizeof kmap);
    bool shift = hid_host_caps_lock;
    uint8_t new_keys[NUM_KEYS];
    memset(new_keys, 0, sizeof(new_keys));
    int     new_keys_count = 0;

    while (btstack_hid_parser_has_more(&parser)){
        uint16_t usage_page;
        uint16_t usage;
        int32_t  value;
        btstack_hid_parser_get_field(&parser, &usage_page, &usage, &value);
        int relative = (parser.descriptor_usage_item.descriptor_item.item_value & 4) != 0;
        int lmin = parser.descriptor_usage_item.global_logical_minimum;
        int fsize = parser.descriptor_usage_item.size;
        if (usage_page == 0x01 && relative && (usage == 0x30 || usage == 0x31 || usage == 0x38)){   // mouse X / Y / wheel
            if (usage == 0x30){ pax_mx += value; if (pax_in) pax_in->mouse_dx += value; }
            else if (usage == 0x31){ pax_my += value; if (pax_in) pax_in->mouse_dy += value; }
            else { pax_mw += value; if (pax_in) pax_in->mouse_wheel += value; }
            if (pax_mx < 0) pax_mx = 0; if (pax_mx > 239) pax_mx = 239;
            if (pax_my < 0) pax_my = 0; if (pax_my > 319) pax_my = 319;
            pax_mouse_seen = 1; rel_seen = 1;
            continue;
        }
        if (usage_page == 0x01 && !relative && usage >= 0x30 && usage <= 0x35){            // joystick axes
            int32_t v;
            if (fsize <= 0 || fsize > 31) v = 0;
            else if (lmin < 0){ int32_t m = (1 << (fsize - 1)) - 1; v = m ? (int32_t)((int64_t)value * 32767 / m) : 0; }
            else { int32_t m = (1 << fsize) - 1; v = m ? (int32_t)(((int64_t)(value - lmin) * 65534 / (m - lmin > 0 ? m - lmin : 1)) - 32767) : 0; }
            if (v > 32767) v = 32767; if (v < -32767) v = -32767;
            if (pax_in) pax_in->joy_axis[usage - 0x30] = v;
            joy_seen = 1;
            continue;
        }
        if (usage_page == 0x01 && usage == 0x39){                                         // hat switch
            int h = value - lmin;
            if (pax_in) pax_in->joy_hat = (h >= 0 && h <= 7) ? h : -1;
            joy_seen = 1;
            continue;
        }
        if (usage_page == 0x09 && usage >= 1 && usage <= 32){                             // buttons (mouse or pad)
            if (value) btn |= 1u << (usage - 1);
            btn_seen = 1;
            continue;
        }
        if (usage_page != 0x07) continue;
        kbd_seen = 1;
        if (usage >= 0xE0 && usage <= 0xE7){ if (value) kmap[usage >> 3] |= 1 << (usage & 7); }
        else if (usage > 3 && usage < 256){
            int variable = (parser.descriptor_usage_item.descriptor_item.item_value & 2) != 0;
            if (!variable || value) kmap[usage >> 3] |= 1 << (usage & 7);   // array: listed = pressed
            if (variable && !value) continue;
        }
        switch (usage){
            case HID_USAGE_KEY_KEYBOARD_CAPS_LOCK:
                // Toggle Caps Lock
                hid_host_caps_lock = !hid_host_caps_lock;
                // update LEDs
                hid_host_set_leds();
                break;
            case HID_USAGE_KEY_KEYBOARD_LEFTSHIFT:
            case HID_USAGE_KEY_KEYBOARD_RIGHTSHIFT:
                if (value){
                    shift = 1;
                }
                continue;
            case HID_USAGE_KEY_RESERVED:
                continue;
            default:
                break;
        }
        if (usage >= sizeof(keytable_us_none)) continue;

        // store new keys
        new_keys[new_keys_count++] = (uint8_t) usage;

        // check if usage was used last time (and ignore in that case)
        int i;
        for (i=0;i<NUM_KEYS;i++){
            if (usage == last_keys[i]){
                usage = 0;
            }
        }
        if (usage == 0) continue;

        uint8_t key;
        if (shift){
            key = keytable_us_shift[usage];
        } else {
            key = keytable_us_none[usage];
        }
        if (key == CHAR_ILLEGAL) continue;
        if (key == CHAR_BACKSPACE){ 
            printf("\b \b");    // go back one char, print space, go back one char again
            continue;
        }
        printf("%c", key);
        fflush(stdout);
        pax_key(key);
    }
    if (btn_seen){
        if (rel_seen || (!joy_seen && pax_mouse_seen)){ pax_mb = btn & 0xff; if (pax_in) pax_in->mouse_buttons = btn & 0xff; pax_mouse_seen = 1; }
        else { if (pax_in) pax_in->joy_buttons = btn; joy_seen = 1; }
    }
    // klavesnice s vadnym Enterem (posila Ctrl+Alt+Delete): seznam adres v btstack/enter_fix
    if (kbd_seen && pax_enter_fix(cid)){
        uint8_t cad[32]; memset(cad, 0, 32);
        cad[0x4C >> 3] |= 1 << (0x4C & 7); cad[0xE0 >> 3] |= 1 << (0xE0 & 7); cad[0xE2 >> 3] |= 1 << (0xE2 & 7);
        if (!memcmp(kmap, cad, 32)){ memset(kmap, 0, 32); kmap[0x28 >> 3] |= 1 << (0x28 & 7); }
    }
    if (kbd_seen && pax_in) memcpy(pax_in->keys, kmap, 32);
    pax_in_commit();
    if (joy_seen) pax_joy_write();
    if (pax_mouse_seen){ pax_mouse_write(); return; }   // mouse report: keep keyboard state
    if (!kbd_seen) return;
    memcpy(last_keys, new_keys, NUM_KEYS);
}

/*
 * @section Packet Handler
 * 
 * @text The packet handler responds to various HID events.
 */

// device usable: classify from its HID descriptor (keyboard / mouse / joystick), update status
static void pax_dev_ready(uint16_t c){
    int di = pax_dev_find(c);
    if (di >= 0 && pax_dev[di].ready) return;
    const uint8_t *d;
    int dl = pax_desc_get(c, &d), mouse = 0, joy = 0, kbd = 0;
    if (dl <= 0) return;

    for (int i = 2; i + 1 < dl; i++) if (d[i] == 0x09 && d[i-2] == 0x05 && d[i-1] == 0x01){
        if (d[i+1] == 0x02) mouse = 1;
        if (d[i+1] == 0x04 || d[i+1] == 0x05) joy = 1;
        if (d[i+1] == 0x06) kbd = 1;
    }
    if (joy && !mouse && !kbd) mouse = 2;
    if (di >= 0){ pax_dev[di].mouse = mouse; pax_dev[di].ready = 1; }
    printf("device cid %u ready: %s\n", c, mouse == 2 ? "joystick" : mouse ? "mouse" : "keyboard");
    if (mouse == 1) pax_mouse_write();
    if (mouse == 2) pax_joy_write();
    if (!mouse || kbd){ hid_host_cid = c; hid_host_caps_lock = false; hid_host_led_report_len = 0; }
    pax_summary();
    if (!mouse || kbd) hid_host_demo_lookup_caps_lock_led();
}

static void pax_scan_start(void){
    pax_sn = 0; pax_scanning = 1; pax_name_busy = 0;
    unlink("/tmp/bthid_scan");
    pax_state("SCANNING ... (pairing mode on!)");
    gap_inquiry_start(8);                  // ~10 s
}
static void pax_name_next(void){
    for (int i = 0; i < pax_sn; i++) if (!pax_scan[i].named){
        pax_state("GETTING NAMES %d/%d", i + 1, pax_sn);
        pax_name_busy = 1;
        if (gap_remote_name_request(pax_scan[i].a, pax_scan[i].psrm, pax_scan[i].co | 0x8000) == 0) return;
        pax_name_busy = 0; pax_scan[i].named = 1;
    }
    pax_scan_write();
    pax_state(pax_sn ? "SELECT device number" : "NOTHING FOUND - press 1 rescan");
}
static void pax_pair_index(int n){
    if (n < 1 || n > pax_sn) return;
    if (pax_scanning){ gap_inquiry_stop(); pax_scanning = 0; }
    memcpy(remote_addr, pax_scan[n - 1].a, 6);
    pax_found = 1; pax_found_cod = pax_scan[n - 1].cod; pax_noauth = 0; pax_retries = 0;
    uint16_t c = 0;
    pax_state("CONNECTING %s", bd_addr_to_str(remote_addr));
    gap_set_security_level(LEVEL_2);
    if (hid_host_connect(remote_addr, hid_host_report_mode, &c) != ERROR_CODE_SUCCESS) pax_schedule_retry();
}
static void pax_connect_next(void);
// keep trying paired devices that are not connected (sleeping mouse / keyboard switched on later)
static btstack_timer_source_t pax_reconn_timer;
static void pax_reconn(btstack_timer_source_t *ts){
    if (!pax_connecting && !pax_found && !pax_scanning && !pax_name_busy && !pax_pairmode && pax_n > 0){
        int missing = 0;
        for (int i = 0; i < pax_n; i++) if (!pax_addr_connected(pax_list[i])) missing = 1;
        if (missing){ pax_idx = 0; pax_quiet = 1; pax_connect_next(); }
    }
    int any = 0; for (int i = 0; i < 4; i++) if (pax_dev[i].cid) any = 1;
    btstack_run_loop_set_timer(ts, any ? 60000 : 15000);    // less paging while playing
    btstack_run_loop_add_timer(ts);
}
static btstack_timer_source_t pax_cmd_timer;
static void pax_cmd_poll(btstack_timer_source_t *ts){
    FILE *f = fopen("/tmp/bthid_cmd", "r");
    if (f){
        char l[64] = ""; if (!fgets(l, sizeof l, f)) l[0] = 0; fclose(f); unlink("/tmp/bthid_cmd");
        int n;
        printf("CMD %s", l);
        if (!strncmp(l, "scan", 4)){ pax_found = 0; pax_pairmode = 1; pax_scan_start(); }
        else if (sscanf(l, "pair %d", &n) == 1) pax_pair_index(n);
        else if (!strncmp(l, "normal", 6)){          // left the pairing screen: back to normal reconnect mode
            if (pax_scanning){ gap_inquiry_stop(); pax_scanning = 0; }
            pax_pairmode = 0; pax_found = 0; pax_summary();
        }
    }
    btstack_run_loop_set_timer(ts, 300);
    btstack_run_loop_add_timer(ts);
}

static void pax_connect_next(void){
    while (pax_idx < pax_n){
        memcpy(remote_addr, pax_list[pax_idx++], 6);
        if (pax_addr_connected(remote_addr)) continue;
        uint16_t c = 0;
        if (!pax_quiet) pax_state("CONNECTING %s", bd_addr_to_str(remote_addr));
        else printf("background reconnect %s\n", bd_addr_to_str(remote_addr));
        gap_set_security_level(pax_list_noauth[pax_idx - 1] ? LEVEL_0 : LEVEL_2);
        if (hid_host_connect(remote_addr, hid_host_report_mode, &c) == ERROR_CODE_SUCCESS){ pax_connecting = 1; return; }
        gap_set_security_level(LEVEL_2);
    }
    pax_connecting = 0; pax_quiet = 0;
    pax_summary();
}

/* LISTING_START(packetHandler): Packet Handler */
static void packet_handler (uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    /* LISTING_PAUSE */
    UNUSED(channel);
    UNUSED(size);

    uint8_t   event;
    bd_addr_t event_addr;
    uint8_t   status;

    /* LISTING_RESUME */
    switch (packet_type) {
		case HCI_EVENT_PACKET:
            event = hci_event_packet_get_type(packet);
            
            switch (event) {            
                case BTSTACK_EVENT_STATE:
                    if (btstack_event_state_get_state(packet) == HCI_STATE_WORKING){
                        printf("BTstack WORKING (chip up)\n");
                        if (!pax_pairmode && pax_n > 0){
                            // paired devices reconnect BY THEMSELVES (key press / mouse move / pad button);
                            // our own outgoing attempt to a sleeping device blocked its incoming connection
                            pax_summary();
                        } else {
                            pax_pairmode = 1;
                            pax_scan_start();
                        }
                    }
                    break;

                case GAP_EVENT_INQUIRY_RESULT: {
                    bd_addr_t a; char name[64] = "";
                    gap_event_inquiry_result_get_bd_addr(packet, a);
                    uint32_t cod = gap_event_inquiry_result_get_class_of_device(packet);
                    if (gap_event_inquiry_result_get_name_available(packet)){
                        int nl = gap_event_inquiry_result_get_name_len(packet); if (nl > 63) nl = 63;
                        memcpy(name, gap_event_inquiry_result_get_name(packet), nl); name[nl] = 0;
                    }
                    printf("INQUIRY %s cod=0x%06x name='%s'\n", bd_addr_to_str(a), (unsigned)cod, name);
                    if (pax_scanning){
                        int i; for (i = 0; i < pax_sn && memcmp(pax_scan[i].a, a, 6); i++);
                        if (i == pax_sn && pax_sn < 12){
                            memset(&pax_scan[i], 0, sizeof pax_scan[i]);
                            memcpy(pax_scan[i].a, a, 6); pax_sn++;
                        }
                        if (i < 12){
                            pax_scan[i].cod = cod;
                            pax_scan[i].psrm = gap_event_inquiry_result_get_page_scan_repetition_mode(packet);
                            pax_scan[i].co = gap_event_inquiry_result_get_clock_offset(packet);
                            if (name[0]){ snprintf(pax_scan[i].name, sizeof pax_scan[i].name, "%s", name); pax_scan[i].named = 1; }
                            pax_scan_write();
                            pax_state("SCANNING ... %d found", pax_sn);
                        }
                    }
                    break;
                }

                case GAP_EVENT_INQUIRY_COMPLETE:
                    if (pax_scanning){
                        pax_scanning = 0;
                        printf("scan complete, %d devices\n", pax_sn);
                        pax_name_next();
                    }
                    break;

                case HCI_EVENT_REMOTE_NAME_REQUEST_COMPLETE: {
                    bd_addr_t a; hci_event_remote_name_request_complete_get_bd_addr(packet, a);
                    for (int i = 0; i < pax_sn; i++) if (!memcmp(pax_scan[i].a, a, 6)){
                        pax_scan[i].named = 1;
                        if (hci_event_remote_name_request_complete_get_status(packet) == 0)
                            snprintf(pax_scan[i].name, sizeof pax_scan[i].name, "%s", hci_event_remote_name_request_complete_get_remote_name(packet));
                        printf("NAME %s '%s'\n", bd_addr_to_str(a), pax_scan[i].name);
                    }
                    pax_scan_write();
                    if (pax_name_busy){ pax_name_busy = 0; pax_name_next(); }
                    break;
                }

                case GAP_EVENT_PAIRING_STARTED:
                    printf("PAIRING started ssp=%u initiator=%u\n", gap_event_pairing_started_get_ssp(packet), gap_event_pairing_started_get_initiator(packet));
                    pax_state("PAIRING ...");
                    break;
                case GAP_EVENT_PAIRING_COMPLETE:
                    printf("PAIRING complete status=0x%02x\n", gap_event_pairing_complete_get_status(packet));
                    if (gap_event_pairing_complete_get_status(packet) == 0) pax_state("PAIRED - connecting HID");
                    else {
                        if (pax_found && !(pax_found_cod & 0x40) && !pax_noauth) pax_state("no PIN, connecting ...");
                        else pax_state("PAIRING FAILED 0x%02x", gap_event_pairing_complete_get_status(packet));
                        if (pax_found && !(pax_found_cod & 0x40) && !pax_noauth){
                            pax_noauth = 1;            // mouse ignored PIN 0000 -> next try without authentication
                            printf("mouse: retry without PIN/authentication\n");
                        }
                    }
                    break;
                case HCI_EVENT_IO_CAPABILITY_RESPONSE:
                    printf("remote IO cap=%u oob=%u authreq=%u\n", packet[8], packet[9], packet[10]);
                    break;
                case HCI_EVENT_AUTHENTICATION_COMPLETE_EVENT:
                    printf("AUTH complete status=0x%02x\n", packet[2]);
                    break;
                case HCI_EVENT_DISCONNECTION_COMPLETE:
                    printf("DISCONNECT reason=0x%02x\n", packet[5]);
                    break;
                case HCI_EVENT_CONNECTION_COMPLETE:
                    printf("ACL connection status=0x%02x\n", packet[2]);
                    break;
                case HCI_EVENT_USER_PASSKEY_NOTIFICATION:
                    // keyboard pairing: user types this number on the keyboard + Enter
                    pax_state("PASSKEY %06u", (unsigned)hci_event_user_passkey_notification_get_numeric_value(packet));
                    break;
                /* LISTING_PAUSE */
                case HCI_EVENT_PIN_CODE_REQUEST:
                    // inform about legacy pairing with pin code - should only happen before Core v2.1
                    // legacy pairing (pre 2.1 keyboards): user types 0000 + Enter on the keyboard
                    hci_event_pin_code_request_get_bd_addr(packet, event_addr);
                    {   // legacy keyboards: host picks the PIN, user types it on the keyboard + Enter
                        static char pin[8];
                        if (!(pax_found_cod & 0x40)){
                            // mouse: no keys to type a PIN -> fixed 0000
                            pax_state("PAIRING (no keys) - wait ~35 s");
                            gap_pin_code_response(event_addr, "0000");
                            break;
                        }
                        unsigned r = (unsigned)btstack_run_loop_get_time_ms() * 2654435761u;
                        snprintf(pin, sizeof pin, "%04u", (r >> 8) % 10000);
                        pax_state("PIN %s", pin);
                        gap_pin_code_response(event_addr, pin);
                    }
                    break;

                case HCI_EVENT_USER_CONFIRMATION_REQUEST:
                    // inform about user confirmation request
                    printf("SSP User Confirmation Request with numeric value '%"PRIu32"'\n", little_endian_read_32(packet, 8));
                    printf("Accepting Pairing - TODO: require actual user action\n");
                    hci_event_user_confirmation_request_get_bd_addr(packet, event_addr);
                    gap_ssp_confirmation_response(event_addr);
                    break;

                /* LISTING_RESUME */
                case HCI_EVENT_HID_META:
                    switch (hci_event_hid_meta_get_subevent_code(packet)){

                        case HID_SUBEVENT_INCOMING_CONNECTION:
                            // There is an incoming connection: we can accept it or decline it

                            // If there are no resources to handle the connection,
                            // the status will be ERROR_CODE_MEMORY_CAPACITY_EXCEEDED

                            // The hid_host_report_mode in the hid_host_accept_connection function
                            // allows the application to request a protocol mode.

                            // For available protocol modes, see hid_protocol_mode_t in btstack_hid.h file.
                            printf("HID incoming connection\n");
                            if (hid_subevent_incoming_connection_get_status(packet) == ERROR_CODE_SUCCESS) {
                                hid_host_accept_connection(hid_subevent_incoming_connection_get_hid_cid(packet), hid_host_report_mode);
                            }
                            break;
                        
                        case HID_SUBEVENT_CONNECTION_OPENED:
                            // The status field of this event indicates if the control and interrupt
                            // connections were opened successfully.
                            status = hid_subevent_connection_opened_get_status(packet);
                            if (status != ERROR_CODE_SUCCESS) {
                                printf("Connection failed, status 0x%02x\n", status);
                                gap_set_security_level(LEVEL_2);
                                if (pax_found){ if (!pax_noauth || pax_retries > 1) pax_state("not connected (0x%02x), retrying", status); pax_schedule_retry(); }
                                else if (pax_connecting) pax_connect_next();
                                return;
                            }
                            {
                                bd_addr_t a; hid_subevent_connection_opened_get_bd_addr(packet, a);
                                uint16_t c = hid_subevent_connection_opened_get_hid_cid(packet);
                                app_state = APP_CONNECTED;
                                int i; for (i = 0; i < 4 && pax_dev[i].cid; i++);
                                if (i < 4){
                                    pax_dev[i].cid = c; memcpy(pax_dev[i].a, a, 6); pax_dev[i].mouse = 0; pax_dev[i].ready = 0; pax_dev[i].desc_len = 0;
                                    char fp[96]; pax_desc_file(a, fp, sizeof fp);
                                    FILE *f = fopen(fp, "rb");
                                    if (f){ pax_dev[i].desc_len = fread(pax_dev[i].desc, 1, sizeof pax_dev[i].desc, f); fclose(f); printf("saved descriptor %d bytes\n", pax_dev[i].desc_len); }
                                }
                                printf("HID Host connected %s cid %u.\n", bd_addr_to_str(a), c);
                                pax_retries = 0;
                                pax_paired_add(a, pax_found ? (gap_get_security_level() == LEVEL_0) : -1);
                                gap_set_security_level(LEVEL_2);
                                if (pax_found){ pax_found = 0; pax_pairmode = 0; }
                                pax_devs_write();
                                pax_state("CONNECTED %s", bd_addr_to_str(a));
                            }
                            break;

                        case HID_SUBEVENT_DESCRIPTOR_AVAILABLE:
                            // This event will follows HID_SUBEVENT_CONNECTION_OPENED event. 
                            // For incoming connections, i.e. HID Device initiating the connection,
                            // the HID_SUBEVENT_DESCRIPTOR_AVAILABLE is delayed, and some HID  
                            // reports may be received via HID_SUBEVENT_REPORT event. It is up to 
                            // the application if these reports should be buffered or ignored until 
                            // the HID descriptor is available.
                            status = hid_subevent_descriptor_available_get_status(packet);
                            if (status == ERROR_CODE_SUCCESS){
                                hid_host_descriptor_available = true;
                                printf("HID Descriptor available, please start typing.\n");
                                pax_desc_take(hid_subevent_descriptor_available_get_hid_cid(packet));
                                pax_dev_ready(hid_subevent_descriptor_available_get_hid_cid(packet));
                                if (pax_connecting) pax_connect_next();
                                break;
                                hid_host_demo_lookup_caps_lock_led();
                            } else {
                                printf("Cannot handle input report, HID Descriptor is not available, status 0x%02x\n", status);
                            }
                            break;

                        case HID_SUBEVENT_REPORT:
                            // Handle input report.
                            if (pax_desc_get(hid_subevent_report_get_hid_cid(packet), &pax_rd) > 0){
                                pax_dev_ready(hid_subevent_report_get_hid_cid(packet));   // incoming: no DESCRIPTOR_AVAILABLE yet
                                hid_host_handle_interrupt_report(hid_subevent_report_get_hid_cid(packet), hid_subevent_report_get_report(packet), hid_subevent_report_get_report_len(packet));
                            } else {
                                printf_hexdump(hid_subevent_report_get_report(packet), hid_subevent_report_get_report_len(packet));
                            }
                            break;

                        case HID_SUBEVENT_SET_PROTOCOL_RESPONSE:
                            // For incoming connections, the library will set the protocol mode of the
                            // HID Device as requested in the call to hid_host_accept_connection. The event 
                            // reports the result. For connections initiated by calling hid_host_connect, 
                            // this event will occur only if the established report mode is boot mode.
                            status = hid_subevent_set_protocol_response_get_handshake_status(packet);
                            if (status != HID_HANDSHAKE_PARAM_TYPE_SUCCESSFUL){
                                printf("Error set protocol, status 0x%02x\n", status);
                                break;
                            }
                            switch ((hid_protocol_mode_t)hid_subevent_set_protocol_response_get_protocol_mode(packet)){
                                case HID_PROTOCOL_MODE_BOOT:
                                    printf("Protocol mode set: BOOT.\n");
                                    break;  
                                case HID_PROTOCOL_MODE_REPORT:
                                    printf("Protocol mode set: REPORT.\n");
                                    break;
                                default:
                                    printf("Unknown protocol mode.\n");
                                    break; 
                            }
                            break;

                        case HID_SUBEVENT_CONNECTION_CLOSED: {
                            uint16_t c = hid_subevent_connection_closed_get_hid_cid(packet);
                            int di = pax_dev_find(c);
                            if (di >= 0) pax_dev[di].cid = 0;
                            if (c == hid_host_cid) hid_host_cid = 0;
                            printf("HID Host disconnected cid %u.\n", c);
                            pax_summary();
                            }
                            break;
                        
                        default:
                            break;
                    }
                    break;
                default:
                    break;
            }
            break;
        default:
            break;
    }
}
/* LISTING_END */

#ifdef HAVE_BTSTACK_STDIN
static void show_usage(void){
    bd_addr_t      iut_address;
    gap_local_bd_addr(iut_address);
    printf("\n--- Bluetooth HID Host Console %s ---\n", bd_addr_to_str(iut_address));
    printf("c      - Connect to %s in report mode, with fallback to boot mode.\n", remote_addr_string);
    printf("C      - Disconnect\n");
    
    printf("\n");
    printf("Ctrl-c - exit\n");
    printf("---\n");
}

static void stdin_process(char cmd){
    uint8_t status = ERROR_CODE_SUCCESS;
    switch (cmd){
        case 'c':
            printf("Connect to %s in report mode, with fallback to boot mode.\n", remote_addr_string);
            status = hid_host_connect(remote_addr, hid_host_report_mode, &hid_host_cid);
            break;
        case 'C':
            printf("Disconnect...\n");
            hid_host_disconnect(hid_host_cid);
            break;
        case '\n':
        case '\r':
            break;
        default:
            show_usage();
            break;
    }
    if (status != ERROR_CODE_SUCCESS){
        printf("HID host cmd \'%c\' failed, status 0x%02x\n", cmd, status);
    }
}
#endif

static void pax_retry_handler(btstack_timer_source_t *ts){
    (void)ts;
    if (!pax_found || pax_addr_connected(remote_addr)) return;
    uint16_t c = 0;
    pax_state("CONNECTING %s (retry %d%s)", bd_addr_to_str(remote_addr), pax_retries, pax_noauth ? ", no PIN" : "");
    gap_set_security_level(pax_noauth ? LEVEL_0 : LEVEL_2);
    uint8_t st = hid_host_connect(remote_addr, hid_host_report_mode, &c);
    if (st != ERROR_CODE_SUCCESS){ printf("connect cmd failed 0x%02x\n", st); pax_schedule_retry(); }
}

#include <signal.h>
#include <termios.h>
#include <unistd.h>
#include <sys/stat.h>
// PAX: quit without hanging in tty close (PL011 waits to drain TX with CTS low
// when the chip is off -> the process sat in D state holding ttyAMA1)
static void pax_quit(int sig){
    (void)sig;
    for (int fd = 3; fd < 64; fd++){
        if (!isatty(fd)) continue;
        struct termios t;
        tcflush(fd, TCIOFLUSH);
        if (tcgetattr(fd, &t) == 0){ t.c_cflag &= ~CRTSCTS; t.c_cflag |= CLOCAL; tcsetattr(fd, TCSANOW, &t); }
        tcflush(fd, TCIOFLUSH);
        close(fd);
    }
    _exit(0);
}

int btstack_main(int argc, const char * argv[]);
int btstack_main(int argc, const char * argv[]){

    (void)argc;
    (void)argv;

    signal(SIGTERM, pax_quit);
    signal(SIGHUP, pax_quit);
    setvbuf(stdout, NULL, _IONBF, 0);

    // optional fixed address from environment, else find keyboard by inquiry
    const char *env = getenv("HID_ADDR");
    if (env && sscanf_bd_addr(env, remote_addr)){ memcpy(pax_list[pax_n++], remote_addr, 6); }
    {
        const char *files[2] = { PAX_PAIRED, PAX_LAST_KBD };
        for (int fi = 0; fi < 2; fi++){
            FILE *lf = fopen(files[fi], "r"); char lb[40]; bd_addr_t a;
            if (!lf) continue;
            while (fgets(lb, sizeof lb, lf)){
                char *sp = strchr(lb, ' '); int na = sp && strstr(sp, "noauth");
                if (sp) *sp = 0; else { char *e = strpbrk(lb, "\r\n"); if (e) *e = 0; }
                if (!sscanf_bd_addr(lb, a)) continue;
                int dup = 0; for (int i = 0; i < pax_n; i++) if (!memcmp(pax_list[i], a, 6)) dup = 1;
                if (!dup && pax_n < 8){ pax_list_noauth[pax_n] = na; memcpy(pax_list[pax_n++], a, 6); printf("paired %s%s\n", lb, na ? " noauth" : ""); }
            }
            fclose(lf);
        }
        unlink(PAX_LAST_KBD);
        if (pax_n) pax_paired_save();
    }
    {   // a paired device without PIN (mouse / pad): accept its own reconnects without authentication
        int any_noauth = 0; for (int i = 0; i < pax_n; i++) if (pax_list_noauth[i]) any_noauth = 1;
        if (any_noauth){ gap_set_security_level(LEVEL_0); printf("incoming HID without authentication (no-PIN device paired)\n"); }
        hid_host_setup();                  // registers the HID services with the level above
        gap_set_security_level(LEVEL_2);   // outgoing default
    }
    pax_pairmode = getenv("PAIR") != NULL;
    unlink("/tmp/bthid_devs"); unlink("/tmp/bthid_cmd"); unlink("/tmp/bthid_scan"); unlink("/tmp/btjoy.txt");
    pax_in_open();
    (void)pax_reconn;                       // outgoing reconnect disabled (see HCI_STATE_WORKING)
    btstack_run_loop_set_timer_handler(&pax_cmd_timer, pax_cmd_poll);
    btstack_run_loop_set_timer(&pax_cmd_timer, 500);
    btstack_run_loop_add_timer(&pax_cmd_timer);
    gap_ssp_set_authentication_requirement(SSP_IO_AUTHREQ_MITM_PROTECTION_REQUIRED_GENERAL_BONDING);
    gap_connectable_control(1);         // paired keyboard reconnects on its own
    (void)remote_addr_string;

    // keyboards pair with Passkey Entry: we display, user types on the keyboard
    gap_ssp_set_io_capability(SSP_IO_CAPABILITY_DISPLAY_ONLY);
    pax_state("STARTING");

    // Turn on the device 
    hci_power_control(HCI_POWER_ON);
    return 0;
}

/* EXAMPLE_END */
