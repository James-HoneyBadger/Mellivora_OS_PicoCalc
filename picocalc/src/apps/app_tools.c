/*
 * apps/app_tools.c — File/system tools, media toys, and language extras.
 */
#include "apps.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/app_internal.h"
#include "audio.h"
#include "core/gfx.h"
#include "gfx_lcd.h"
#include "lcd.h"
#include "pipe.h"
#include "syscall.h"
#include "shell.h"
#include "ui/ui.h"

/* Indexed canvas: one byte per pixel, zero is the background/eraser. */
static const uint32_t paint_palette[16] = {
    LCD_BLACK, LCD_WHITE, LCD_RED, LCD_GREEN, LCD_BLUE, LCD_YELLOW,
    LCD_CYAN, LCD_MAGENTA, LCD_ORANGE, LCD_GREY, LCD_RGB(128,64,0),
    LCD_RGB(128,0,128), LCD_RGB(255,128,160), LCD_RGB(128,200,255),
    LCD_RGB(128,255,128), LCD_RGB(240,220,180)
};
#define PAINT_X ((LCD_WIDTH - PAINT_WIDTH) / 2)
#define PAINT_Y 32

static void paint_redraw(const uint8_t *canvas) {
    uint8_t rgb[PAINT_WIDTH * 3];
    for (int y = 0; y < PAINT_HEIGHT; ++y) {
        watchdog_update();
        for (int x = 0; x < PAINT_WIDTH; ++x) {
            uint32_t c = paint_palette[canvas[y * PAINT_WIDTH + x] & 15];
            rgb[x*3] = (uint8_t)(c >> 16); rgb[x*3+1] = (uint8_t)(c >> 8); rgb[x*3+2] = (uint8_t)c;
        }
        lcd_blit_row(PAINT_X, PAINT_Y+y, PAINT_WIDTH, rgb);
    }
    lcd_draw_rect(PAINT_X-1, PAINT_Y-1, PAINT_WIDTH+2, PAINT_HEIGHT+2, LCD_GREY);
}
static void paint_stamp(uint8_t *canvas, int x, int y, int size, unsigned ink) {
    for (int j = y-size/2; j < y-size/2+size; ++j)
        for (int i = x-size/2; i < x-size/2+size; ++i)
            if (i >= 0 && i < PAINT_WIDTH && j >= 0 && j < PAINT_HEIGHT) {
                canvas[j*PAINT_WIDTH+i] = (uint8_t)ink;
                lcd_draw_pixel(PAINT_X+i, PAINT_Y+j, paint_palette[ink]);
            }
}
/* Non-destructive brush outline and crosshair: restore underlying pixels
 * before moving or stamping, including at canvas edges. */
static void paint_cursor(const uint8_t *canvas, int x, int y, int size, bool show) {
    int left=x-size/2-1, top=y-size/2-1;
    int right=left+size+1, bottom=top+size+1;
    int reach=size/2+3;
    for(int j=y-reach;j<=y+reach;++j) {
        for(int i=x-reach;i<=x+reach;++i) {
            if(i<0||i>=PAINT_WIDTH||j<0||j>=PAINT_HEIGHT) continue;
            bool outline=((i==left||i==right)&&j>=top&&j<=bottom)||
                         ((j==top||j==bottom)&&i>=left&&i<=right);
            bool cross=(i==x&&(j<top||j>bottom))||(j==y&&(i<left||i>right));
            if(!outline&&!cross&&!(i==x&&j==y)) continue;
            uint32_t c=paint_palette[canvas[j*PAINT_WIDTH+i]&15];
            if(show) {
                unsigned lum=((c>>16)&255)*3+((c>>8)&255)*6+(c&255);
                c=lum>1275?LCD_BLACK:LCD_WHITE;
            }
            lcd_draw_pixel(PAINT_X+i,PAINT_Y+j,c);
        }
    }
}
static void paint_ui(unsigned ink, int size, bool drawing, bool eraser, int x, int y) {
    char line[40];
    lcd_fill_rect(0,0,LCD_WIDTH,30,LCD_BLACK);
    lcd_draw_str(0,0,"PAINT | arrows move | SPACE pen",LCD_WHITE,LCD_BLACK);
    snprintf(line,sizeof line,"%dpx %s %s  X:%d Y:%d",size,eraser?"ERASE":"COLOR",drawing?"DOWN":"UP",x,y);
    lcd_draw_str(0,16,line,LCD_WHITE,LCD_BLACK);
    for (unsigned i=0;i<16;++i) {
        int px=8+i*19, py=244;
        lcd_fill_rect(px+2,py+2,15,12,paint_palette[i]);
        lcd_draw_rect(px,py,19,16,i==ink?LCD_WHITE:LCD_DKGREY);
        if(i==ink) lcd_draw_rect(px+1,py+1,17,14,LCD_WHITE);
    }
    lcd_draw_str(0,264,"P color +/- size E erase C clear",LCD_WHITE,LCD_BLACK);
    lcd_draw_str(0,280,"S save L load Q quit",LCD_WHITE,LCD_BLACK);
}
void app_paint(const char *arg) {
    (void)arg;
    const size_t bytes=(size_t)PAINT_WIDTH*PAINT_HEIGHT;
    uint8_t *canvas=calloc(bytes,1);
    if (!canvas) { ui_error("paint","insufficient memory"); return; }
    int x=PAINT_WIDTH/2,y=PAINT_HEIGHT/2,size=1;
    unsigned ink=1;
    bool drawing=false,eraser=false;
    bool cursor_was_enabled=lcd_cursor_enabled(), cursor_block=lcd_cursor_is_block();
    lcd_cursor_enable(false,false);
    sys_clear(); paint_redraw(canvas);
    while (1) {
        paint_ui(ink,size,drawing,eraser,x,y);
        paint_cursor(canvas,x,y,size,true);
        int ch=sys_getchar();
        paint_cursor(canvas,x,y,size,false);
        if (ch=='q'||ch=='Q'||ch==3) break;
        if (ch==27) {
            int seq=sys_getchar();
            if (seq=='[') { int dir=sys_getchar(); ch=dir=='A'?0xB5:dir=='B'?0xB4:dir=='D'?0xB6:dir=='C'?0xB7:0; }
            else ch=0;
        }
        if (ch==0xB5 && y>0) --y;
        else if (ch==0xB4 && y<PAINT_HEIGHT-1) ++y;
        else if (ch==0xB6 && x>0) --x;
        else if (ch==0xB7 && x<PAINT_WIDTH-1) ++x;
        else if (ch==' ') drawing=!drawing;
        else if (ch=='p'||ch=='P') { ink=(ink%15)+1; eraser=false; }
        else if (ch=='e'||ch=='E') eraser=!eraser;
        else if ((ch=='+'||ch=='=')&&size<15) size+=2;
        else if (ch=='-'&&size>1) size-=2;
        else if (ch=='c'||ch=='C') { memset(canvas,0,bytes); drawing=false; paint_redraw(canvas); }
        else if (ch=='s'||ch=='S'||ch=='l'||ch=='L') {
            bool save=ch=='s'||ch=='S';
            drawing=false;
            char filename[28],abs[APP_TOKEN_MAX];
            kbd_clear_repeat();
            lcd_fill_rect(0,0,LCD_WIDTH,32,LCD_BLACK);
            lcd_set_cursor(0,0);
            uint32_t oldfg=lcd_get_fg(); lcd_set_fg(LCD_WHITE);
            int len=app_read_line(save?"Save to: ":"Load from: ",filename,sizeof filename);
            if (len>0) {
                app_make_abs(filename,abs,sizeof abs);
                if (save) {
                    /* Encode once and create the entire file in one FAT operation.
                     * Avoid reopening and walking the cluster chain for every row. */
                    const size_t total=6+bytes/2;
                    uint8_t *encoded=malloc(total);
                    if (!encoded) sys_print("Insufficient save memory\n");
                    else {
                        memcpy(encoded,"HBP4B\n",6);
                        for(size_t i=0;i<bytes;i+=2) encoded[6+i/2]=(uint8_t)((canvas[i]<<4)|(canvas[i+1]&15));
                        sys_print("Saving...\n");
                        fat_result_t result=fat_create(abs,encoded,(uint32_t)total);
                        free(encoded);
                        sys_print(result==FAT_OK?"Saved\n":result==FAT_ERR_EXISTS?"File exists - use another name\n":"Save failed\n");
                    }
                } else {
                    fat_file_t f;
                    if(fat_open(abs,&f)!=FAT_OK) sys_print("Cannot open file\n");
                    else {
                        uint8_t *loaded=calloc(bytes,1);
                        if (!loaded) sys_print("Insufficient memory\n");
                        else {
                            uint8_t chunk[128]; int32_t n; int xx=0,yy=0; bool first=true,color=false,packed=false,valid=true; size_t pixels=0, expected=bytes;
                            while(yy<PAINT_HEIGHT&&(n=fat_read(&f,chunk,sizeof chunk))>0) {
                                watchdog_update(); int start=0;
                                if(first) { first=false; if(n>=6&&!memcmp(chunk,"HBP16\n",6)) {color=true;start=6;} else if(n>=6&&!memcmp(chunk,"HBP4B\n",6)) {packed=true;start=6; if(f.size==6+304u*224u/2u && PAINT_WIDTH==304) expected=304u*224u; else if(f.size!=6+bytes/2) valid=false;} }
                                for(int32_t i=start;i<n&&yy<PAINT_HEIGHT;++i) {
                                    unsigned char c=chunk[i]; if(packed) { if(pixels+2>expected) {valid=false;break;} if(pixels+2<=bytes) { loaded[pixels]=c>>4; loaded[pixels+1]=c&15; } pixels+=2; continue; } if(c=='\r') continue;
                                    if(c=='\n') {++yy;xx=0;continue;}
                                    int v=color?(c>='0'&&c<='9'?c-'0':c>='A'&&c<='F'?c-'A'+10:-1):(c=='#'?1:c==' '?0:-1);
                                    if(v<0) {valid=false;break;}
                                    if(xx<PAINT_WIDTH) loaded[yy*PAINT_WIDTH+xx]=(uint8_t)v;
                                    ++xx;
                                }
                                if(!valid) break;
                            }
                            if(valid&&(n>=0||n==FAT_ERR_EOF)&&((packed&&pixels==expected)||(!packed&&yy>0))) { memcpy(canvas,loaded,bytes); sys_print("Loaded\n"); } else sys_print("Invalid drawing\n");
                            free(loaded);
                        }
                    }
                }
            }
            /* Keep the result visible briefly, then clear only the message area.
             * Feed the watchdog while waiting; the canvas and palette stay intact. */
            if (len>0) {
                for (int tick=0;tick<12;++tick) {
                    watchdog_update();
                    sleep_ms(100);
                }
            }
            lcd_fill_rect(0,0,LCD_WIDTH,32,LCD_BLACK);
            lcd_set_fg(oldfg); paint_redraw(canvas);
        }
        if (drawing) paint_stamp(canvas,x,y,size,eraser?0:ink);
    }
    free(canvas); sys_clear(); lcd_cursor_enable(cursor_was_enabled,cursor_block);
}

/* ============================================================
 * New utilities: watch, diff, env, lock, xxd, strings, yes, tee
 * ============================================================ */

/* watch CMD [SEC] — repeat a shell command every N seconds */
void app_watch(const char *arg) {
    const char *p = skip_ws(arg);
    if (!*p) { print_line("usage: watch CMD [SECONDS]"); return; }

    /* Also accept the legacy interval-first form: watch 5 ls. */
    char first[APP_TOKEN_MAX];
    const char *rest = next_token(p, first, sizeof first);
    int interval = 2;
    char cmd_buf[APP_TOKEN_MAX];

    if (*first && isdigit((unsigned char)first[0])) {
        interval = atoi(first);
        copy_cstr(cmd_buf, sizeof cmd_buf, skip_ws(rest));
    } else {
        copy_cstr(cmd_buf, sizeof cmd_buf, p);
        const char *last = strrchr(cmd_buf, ' ');
        if (last && last[1] && isdigit((unsigned char)last[1])) {
            interval = atoi(last + 1);
            cmd_buf[(size_t)(last - cmd_buf)] = '\0';
        }
    }
    if (interval <= 0) interval = 2;
    if (!*cmd_buf) { print_line("usage: watch CMD [SECONDS]"); return; }

    while (1) {
        sys_clear();
        char hdr[APP_TOKEN_MAX + 32];
        snprintf(hdr, sizeof hdr, "Every %ds: %s", interval, cmd_buf);
        print_line(hdr);
        print_line("---");

        (void)shell_run_command(cmd_buf);

        for (int tick = 0; tick < interval * 10; tick++) {
            watchdog_update();
            int ch = getchar_timeout_us(0);
            if (ch == PICO_ERROR_TIMEOUT) ch = kbd_getc();
            if (ch == 'q' || ch == 'Q' || ch == 0x03) return;
            sleep_ms(100);
        }
    }
}

/* diff FILE1 FILE2 — simple line-by-line diff */
void app_diff(const char *arg) {
    const char *p = skip_ws(arg);
    if (!*p) { print_line("usage: diff <file1> <file2>"); return; }
    char f1[256], f2[256];

    const char *tok = p;
    while (*p && !isspace((unsigned char)*p)) p++;
    size_t len1 = (size_t)(p - tok);
    if (len1 >= sizeof f1) len1 = sizeof f1 - 1;
    memcpy(f1, tok, len1);
    f1[len1] = '\0';

    p = skip_ws(p);
    if (!*p) { print_line("usage: diff <file1> <file2>"); return; }
    strncpy(f2, p, sizeof f2 - 1);
    f2[sizeof f2 - 1] = '\0';
    /* Trim trailing whitespace */
    for (int i = (int)strlen(f2) - 1; i >= 0 && isspace((unsigned char)f2[i]); i--)
        f2[i] = '\0';

    static char buf1[APP_READ_MAX + 1];
    static char buf2[APP_READ_MAX + 1];
    int n1 = read_text_file(f1, buf1, sizeof buf1, "diff");
    if (n1 < 0) return;
    int n2 = read_text_file(f2, buf2, sizeof buf2, "diff");
    if (n2 < 0) return;

    /* Compare line by line */
    char *l1 = buf1, *l2 = buf2;
    int lineno = 0;
    bool same = true;
    while (*l1 || *l2) {
        lineno++;
        char *e1 = l1; while (*e1 && *e1 != '\n') e1++;
        char *e2 = l2; while (*e2 && *e2 != '\n') e2++;
        size_t s1 = (size_t)(e1 - l1);
        size_t s2 = (size_t)(e2 - l2);

        if (s1 != s2 || memcmp(l1, l2, s1) != 0) {
            same = false;
            char out[80];
            snprintf(out, sizeof out, "%d:", lineno);
            sys_print(out);
            uint32_t sf = lcd_get_fg();
            lcd_set_fg(ui_color(UI_ERROR));
            sys_print("< ");
            char lineout[64];
            size_t cp = s1 < sizeof lineout - 1 ? s1 : sizeof lineout - 1;
            memcpy(lineout, l1, cp); lineout[cp] = '\0';
            print_line(lineout);
            lcd_set_fg(ui_color(UI_SUCCESS));
            sys_print("> ");
            cp = s2 < sizeof lineout - 1 ? s2 : sizeof lineout - 1;
            memcpy(lineout, l2, cp); lineout[cp] = '\0';
            print_line(lineout);
            lcd_set_fg(sf);
        }

        l1 = *e1 ? e1 + 1 : e1;
        l2 = *e2 ? e2 + 1 : e2;
    }
    if (same) print_line("Files are identical");
}

/* xxd — hex dump with offset+ASCII (like Unix xxd) */
void app_xxd(const char *arg) {
    const char *path = skip_ws(arg);
    if (!*path && !pipe_input_active()) { print_line("usage: xxd <file>"); return; }
    char *buf = (char *)g_app_io_buf;
    int n = read_text_file(path, buf, APP_READ_MAX, "xxd");
    if (n < 0) return;

    for (int off = 0; off < n; off += 16) {
        char line[80];
        int pos = snprintf(line, sizeof line, "%08x: ", off);
        int end = off + 16 < n ? off + 16 : n;
        for (int i = off; i < end; i++) {
            pos += snprintf(line + pos, sizeof line - (size_t)pos, "%02x",
                           (unsigned char)buf[i]);
            if ((i - off) % 2 == 1 && pos < (int)sizeof line - 1)
                line[pos++] = ' ';
        }
        while (pos < 50 && pos < (int)sizeof line - 1) line[pos++] = ' ';
        for (int i = off; i < end && pos < (int)sizeof line - 1; i++) {
            unsigned char c = (unsigned char)buf[i];
            line[pos++] = (c >= 0x20 && c <= 0x7e) ? (char)c : '.';
        }
        line[pos] = '\0';
        print_line(line);
    }
}

/* strings — print printable strings from a file */
void app_strings(const char *arg) {
    const char *path = skip_ws(arg);
    if (!*path && !pipe_input_active()) { print_line("usage: strings <file>"); return; }
    char *buf = (char *)g_app_io_buf;
    int n = read_text_file(path, buf, APP_READ_MAX, "strings");
    if (n < 0) return;

    char cur[80];
    int ci = 0;
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)buf[i];
        if (c >= 0x20 && c <= 0x7e) {
            if (ci < (int)sizeof cur - 1) cur[ci++] = (char)c;
        } else {
            if (ci >= 4) { cur[ci] = '\0'; print_line(cur); }
            ci = 0;
        }
    }
    if (ci >= 4) { cur[ci] = '\0'; print_line(cur); }
}

/* yes [STRING] — repeatedly print a string */
void app_yes(const char *arg) {
    const char *s = skip_ws(arg);
    if (!*s) s = "y";
    while (1) {
        watchdog_update();
        print_line(s);
        int ch = getchar_timeout_us(0);
        if (ch == PICO_ERROR_TIMEOUT) ch = kbd_getc();
        if (ch == 'q' || ch == 0x03) return;
    }
}

/* tee FILE — read stdin (line-by-line), write to both screen and file */
void app_tee(const char *arg) {
    const char *path = skip_ws(arg);
    if (!*path) { print_line("usage: tee <file>"); return; }

    if (pipe_input_active()) {
        char *data = (char *)g_app_io_buf;
        int n = pipe_input_read(data, APP_READ_MAX);
        if (n < 0) n = 0;
        data[n] = '\0';
        if (sys_fwrite(path, data, (uint32_t)n) < 0) {
            print_line("tee: write failed");
            return;
        }
        for (int i = 0; i < n; i++) sys_putchar(data[i]);
        return;
    }

    char buf[1024];
    int pos = 0;
    print_line("Enter text (Ctrl+D to finish):");
    while (1) {
        int ch = sys_getchar();
        if (ch == 0x04 || ch == 0x03) break; /* Ctrl+D or Ctrl+C */
        if (ch == '\r' || ch == '\n') {
            sys_putchar('\n');
            if (pos < (int)sizeof buf - 1) buf[pos++] = '\n';
            continue;
        }
        sys_putchar((char)ch);
        if (pos < (int)sizeof buf - 1) buf[pos++] = (char)ch;
    }
    buf[pos] = '\0';
    sys_fwrite(path, buf, (uint32_t)pos);
    char msg[64];
    snprintf(msg, sizeof msg, "\nWrote %d bytes to %s", pos, path);
    print_line(msg);
}

/* base64 encode/decode */
static const char _b64_enc[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

void app_base64(const char *arg) {
    const char *s = skip_ws(arg);
    bool decode = false;
    char out_arg[APP_TOKEN_MAX];
    out_arg[0] = '\0';

    /* Parse options: -d (decode) and -o OUTFILE (output path), order-independent */
    while (s[0] == '-' && s[1]) {
        if (s[1] == 'd' && (s[2] == ' ' || s[2] == '\0')) {
            decode = true;
            s = skip_ws(s + 2);
        } else if (s[1] == 'o' && (s[2] == ' ' || s[2] == '\0')) {
            s = skip_ws(s + 2);
            next_token(s, out_arg, sizeof out_arg);
            while (*s && !isspace((unsigned char)*s)) s++;
            s = skip_ws(s);
        } else {
            break;
        }
    }

    char path[APP_TOKEN_MAX];
    next_token(s, path, sizeof path);
    if (!*path && !pipe_input_active()) { print_line("usage: base64 [-d] [-o OUT] FILE"); return; }

    uint8_t *buf = g_app_io_buf;
    int n = read_text_file(path, (char *)buf, APP_READ_MAX, "base64");
    if (n < 0) return;

    if (!decode) {
        /* Encode */
        char line_out[80];
        int lo = 0;
        int col = 0;
        for (int i = 0; i < n; i += 3) {
            uint32_t b0 = (uint8_t)buf[i];
            uint32_t b1 = (i + 1 < n) ? (uint8_t)buf[i + 1] : 0;
            uint32_t b2 = (i + 2 < n) ? (uint8_t)buf[i + 2] : 0;
            uint32_t v  = (b0 << 16) | (b1 << 8) | b2;
            line_out[lo++] = _b64_enc[(v >> 18) & 0x3F];
            line_out[lo++] = _b64_enc[(v >> 12) & 0x3F];
            line_out[lo++] = (i + 1 < n) ? _b64_enc[(v >> 6) & 0x3F] : '=';
            line_out[lo++] = (i + 2 < n) ? _b64_enc[ v       & 0x3F] : '=';
            col += 4;
            if (col >= 76) {
                line_out[lo] = '\0';
                print_line(line_out);
                lo = col = 0;
            }
        }
        if (lo > 0) { line_out[lo] = '\0'; print_line(line_out); }
    } else {
        /* Decode */
        static uint8_t dec_buf[APP_READ_MAX];
        int di = 0;
        uint32_t acc = 0;
        int bits = 0;
        for (int i = 0; i < n && di < APP_READ_MAX; i++) {
            char c = (char)buf[i];
            int v = -1;
            if (c >= 'A' && c <= 'Z') v = c - 'A';
            else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
            else if (c >= '0' && c <= '9') v = c - '0' + 52;
            else if (c == '+') v = 62;
            else if (c == '/') v = 63;
            else if (c == '=') break;
            if (v < 0) continue;
            acc = (acc << 6) | (uint32_t)v;
            bits += 6;
            if (bits >= 8) {
                bits -= 8;
                dec_buf[di++] = (uint8_t)((acc >> bits) & 0xFF);
            }
        }
        /* Decide where to write the decoded output. Never overwrite the
           input file (the original bug). Priority:
             1) explicit -o OUT
             2) strip trailing ".b64"/".B64" from input path
             3) append ".dec" to input path
           If even the derived path equals the input, fall back to printing
           the decoded bytes as text. */
        char out_path[APP_TOKEN_MAX];
        out_path[0] = '\0';
        if (out_arg[0]) {
            strncpy(out_path, out_arg, sizeof out_path - 1);
            out_path[sizeof out_path - 1] = '\0';
        } else {
            size_t plen = strlen(path);
            if (plen > 4 && (strcmp(path + plen - 4, ".b64") == 0 ||
                             strcmp(path + plen - 4, ".B64") == 0)) {
                size_t copy = plen - 4;
                if (copy >= sizeof out_path) copy = sizeof out_path - 1;
                memcpy(out_path, path, copy);
                out_path[copy] = '\0';
            } else if (plen + 4 < sizeof out_path) {
                snprintf(out_path, sizeof out_path, "%s.dec", path);
            }
        }

        bool wrote = false;
        if (out_path[0] && strcmp(out_path, path) != 0) {
            if (sys_fwrite(out_path, (const char *)dec_buf, (uint32_t)di) >= 0) {
                char msg[APP_TOKEN_MAX + 32];
                snprintf(msg, sizeof msg, "Decoded %d bytes -> %s", di, out_path);
                print_line(msg);
                wrote = true;
            } else {
                print_line("base64: cannot write output file");
            }
        }
        if (!wrote) {
            /* Fall back to printing decoded text (NUL-terminated). */
            if (di < APP_READ_MAX) dec_buf[di] = '\0';
            else dec_buf[APP_READ_MAX - 1] = '\0';
            print_line((const char *)dec_buf);
        }
    }
}

/* crc32 FILE — compute CRC-32 checksum */
void app_crc32(const char *arg) {
    const char *path = skip_ws(arg);
    if (!*path && !pipe_input_active()) { print_line("usage: crc32 FILE"); return; }

    uint8_t *buf = g_app_io_buf;
    int n = read_text_file(path, (char *)buf, APP_READ_MAX, "crc32");
    if (n < 0) return;

    /* CRC-32/ISO-HDLC polynomial 0xEDB88320 */
    uint32_t crc = 0xFFFFFFFFUL;
    for (int i = 0; i < n; i++) {
        uint32_t b = (uint8_t)buf[i];
        crc ^= b;
        for (int j = 0; j < 8; j++)
            crc = (crc >> 1) ^ (0xEDB88320UL & (uint32_t)(-(int32_t)(crc & 1)));
    }
    crc ^= 0xFFFFFFFFUL;

    char out[80];
    snprintf(out, sizeof out, "%08lX  %s", (unsigned long)crc, path);
    print_line(out);
}

/* Mandelbrot fractal renderer */
void app_mandelbrot(const char *arg) {
    (void)arg;
    sys_clear();
    print_line("Mandelbrot set (computing...)");

    /* Render to text grid: 38 cols x 17 rows */
    #define MBW 38
    #define MBH 17
    static char grid[MBH][MBW + 1];

    double x_min = -2.0, x_max = 1.0;
    double y_min = -1.2, y_max = 1.2;
    const char *shade = " .:-=+*#%@";
    int shade_len = 10;
    int max_iter = 50;

    for (int row = 0; row < MBH; row++) {
        for (int col = 0; col < MBW; col++) {
            double cr = x_min + (x_max - x_min) * col / MBW;
            double ci = y_min + (y_max - y_min) * row / MBH;
            double zr = 0, zi = 0;
            int iter = 0;
            while (zr * zr + zi * zi < 4.0 && iter < max_iter) {
                double tmp = zr * zr - zi * zi + cr;
                zi = 2.0 * zr * zi + ci;
                zr = tmp;
                iter++;
            }
            int idx = iter * (shade_len - 1) / max_iter;
            if (idx >= shade_len) idx = shade_len - 1;
            grid[row][col] = shade[idx];
        }
        grid[row][MBW] = '\0';
    }

    sys_clear();
    print_line("Mandelbrot set [-2,1]x[-1.2,1.2]");
    for (int row = 0; row < MBH; row++) print_line(grid[row]);
    print_line("Press any key...");
    (void)sys_getchar();
    sys_clear();
}

/* Piano — PWM audio using hardware PWM on GPIO 26/27 */
void app_piano(const char *arg) {
    (void)arg;
    sys_clear();
    print_line("Piano — press keys to play notes");
    print_line("  a s d f g h j k = C D E F G A B C'");
    print_line("  q = quit");

    /* Note frequencies (Hz) for one octave */
    static const uint16_t notes[] = {
        262, 294, 330, 349, 392, 440, 494, 523
    };
    static const char keys[] = "asdfghjk";

    audio_init();

    while (1) {
        int ch = sys_getchar();
        if (ch == 'q' || ch == 0x03) break;

        /* Find note */
        const char *k = strchr(keys, ch);
        if (!k) continue;
        int idx = (int)(k - keys);

        audio_beep(notes[idx], 200);
    }
    audio_stop();
    sys_clear();
}

/* Forth interpreter — minimal Forth with a small stack */

/* Graphics state for the Forth words below. Owned by the interpreter, freed
   when the session ends, so `gr` followed by `text` cannot leak. */
static gfx_surface_t *g_forth_gfx;
static uint8_t *g_forth_gfx_block;
static uint8_t g_forth_pen = 7;
static bool g_forth_dirty;

static void _forth_gfx_flush(void) {
    if (!g_forth_dirty || !g_forth_gfx) return;
    g_forth_dirty = false;
    int origin = (LCD_WIDTH - g_forth_gfx->width) / 2;
    gfx_present_lcd_dirty(g_forth_gfx, origin, origin);
}

static void _forth_gfx_exit(void) {
    g_forth_dirty = false;
    if (g_forth_gfx_block) {
        free(g_forth_gfx_block);
        g_forth_gfx_block = NULL;
        g_forth_gfx = NULL;
    }
}

static void _forth_gfx_enter(int size) {
    _forth_gfx_exit();
    if (size <= 0) size = 160;
    if (size < 8) size = 8;
    if (size > LCD_WIDTH) size = LCD_WIDTH;

    uint8_t *block = (uint8_t *)malloc(sizeof(gfx_surface_t) + (size_t)size * (size_t)size);
    if (!block) {
        print_line("forth: not enough RAM for graphics");
        return;
    }
    gfx_surface_t *surface = (gfx_surface_t *)block;
    if (!gfx_surface_init(surface, block + sizeof(gfx_surface_t), (uint16_t)size,
                          (uint16_t)size)) {
        free(block);
        return;
    }
    g_forth_gfx = surface;
    g_forth_gfx_block = block;
    g_forth_pen = 7;
    gfx_palette_reset();
    gfx_clear(surface, 0);
    gfx_present_lcd_full(surface, (LCD_WIDTH - size) / 2, (LCD_HEIGHT - size) / 2);
}

#define FORTH_STACK_SZ 64
#define FORTH_DICT_SZ 32
#define FORTH_WORD_MAX 32

typedef struct {
    char name[FORTH_WORD_MAX];
    char body[128];
} forth_word_t;

/* Execute a Forth body (used both for `:`-defined words and recursively for
   nested user-defined word calls). Returns nothing; mutates *psp and stack[].
   `depth` guards against runaway recursion / mutual recursion. */
static void _forth_exec_body(const char *body,
                             int32_t *stack, int *psp,
                             const forth_word_t *dict, int nwords,
                             int depth) {
    if (depth > 16) { print_line("forth: nesting too deep"); return; }
    char body_copy[128];
    strncpy(body_copy, body, sizeof body_copy - 1);
    body_copy[sizeof body_copy - 1] = '\0';
    char *bt = body_copy;
    int sp = *psp;
    while (*bt) {
        while (*bt == ' ') bt++;
        if (!*bt) break;
        char bw[FORTH_WORD_MAX];
        int bwi = 0;
        while (*bt && *bt != ' ' && bwi < FORTH_WORD_MAX - 1) bw[bwi++] = *bt++;
        bw[bwi] = '\0';

        char *endp;
        long val = strtol(bw, &endp, 10);
        if (*endp == '\0' && bwi > 0) {
            if (sp < FORTH_STACK_SZ) stack[sp++] = (int32_t)val;
        } else if (strcmp(bw, ".") == 0) {
            if (sp > 0) { char o[16]; snprintf(o, sizeof o, "%ld ", (long)stack[--sp]); sys_print(o); }
        } else if (strcmp(bw, "+") == 0) { if (sp >= 2) { sp--; stack[sp-1] += stack[sp]; } }
        else if (strcmp(bw, "-") == 0) { if (sp >= 2) { sp--; stack[sp-1] -= stack[sp]; } }
        else if (strcmp(bw, "*") == 0) { if (sp >= 2) { sp--; stack[sp-1] *= stack[sp]; } }
        else if (strcmp(bw, "/") == 0) { if (sp >= 2 && stack[sp-1]) { sp--; stack[sp-1] /= stack[sp]; } }
        else if (strcmp(bw, "mod") == 0) { if (sp >= 2 && stack[sp-1]) { sp--; stack[sp-1] %= stack[sp]; } }
        else if (strcmp(bw, "=") == 0) { if (sp >= 2) { sp--; stack[sp-1] = (stack[sp-1] == stack[sp]) ? -1 : 0; } }
        else if (strcmp(bw, "<") == 0) { if (sp >= 2) { sp--; stack[sp-1] = (stack[sp-1] <  stack[sp]) ? -1 : 0; } }
        else if (strcmp(bw, ">") == 0) { if (sp >= 2) { sp--; stack[sp-1] = (stack[sp-1] >  stack[sp]) ? -1 : 0; } }
        else if (strcmp(bw, "dup") == 0) { if (sp > 0 && sp < FORTH_STACK_SZ) { stack[sp] = stack[sp-1]; sp++; } }
        else if (strcmp(bw, "drop") == 0) { if (sp > 0) sp--; }
        else if (strcmp(bw, "swap") == 0) { if (sp >= 2) { int32_t t = stack[sp-1]; stack[sp-1] = stack[sp-2]; stack[sp-2] = t; } }
        else if (strcmp(bw, "over") == 0) { if (sp >= 2 && sp < FORTH_STACK_SZ) { stack[sp] = stack[sp-2]; sp++; } }
        else if (strcmp(bw, "cr") == 0) { sys_putchar('\n'); }
        else if (strcmp(bw, "emit") == 0) { if (sp > 0) sys_putchar((char)stack[--sp]); }
        else if (strcmp(bw, "gpio@") == 0) {
            if (sp > 0) {
                int value = hw_binding_gpio_read(stack[sp - 1]);
                stack[sp - 1] = value < 0 ? 0 : value;
            }
        } else if (strcmp(bw, "gpio!") == 0) {
            if (sp >= 2) {
                int pin = stack[sp - 1];
                int value = stack[sp - 2];
                sp -= 2;
                (void)hw_binding_gpio_write(pin, value);
            }
        } else if (strcmp(bw, "pwm!") == 0) {
            if (sp >= 3) {
                int pin = stack[sp - 1];
                int freq = stack[sp - 2];
                int duty = stack[sp - 3];
                sp -= 3;
                (void)hw_binding_pwm(pin, freq, duty);
            }
        } else if (strcmp(bw, "i2cdetect") == 0) {
            (void)hw_binding_i2c_scan();
        } else if (strcmp(bw, "ms") == 0) {
            /* Delay, presenting any pending drawing first so a `... show 250 ms`
               sequence animates instead of freezing. */
            if (sp > 0) {
                int delay = stack[--sp];
                _forth_gfx_flush();
                if (delay > 0) sys_sleep((uint32_t)delay);
            }
        }
        /* Graphics: coordinates follow the hardware-word convention, so the
           last argument pushed is on top of the stack. */
        else if (strcmp(bw, "gr") == 0) {
            int size = sp > 0 ? stack[--sp] : 160;
            _forth_gfx_enter(size);
        } else if (strcmp(bw, "text") == 0) {
            _forth_gfx_exit();
            sys_clear();
        } else if (strcmp(bw, "pen!") == 0) {
            if (sp > 0) g_forth_pen = (uint8_t)(stack[--sp] & 0xFF);
        } else if (strcmp(bw, "pset") == 0) {
            if (!g_forth_gfx) { print_line("forth: gr first"); }
            else if (sp >= 3) {
                int color = stack[sp - 1], y = stack[sp - 2], x = stack[sp - 3];
                sp -= 3;
                gfx_pixel(g_forth_gfx, x, y, (uint8_t)(color & 0xFF));
                g_forth_dirty = true;
            }
        } else if (strcmp(bw, "line") == 0) {
            if (!g_forth_gfx) { print_line("forth: gr first"); }
            else if (sp >= 5) {
                int color = stack[sp - 1], y2 = stack[sp - 2], x2 = stack[sp - 3];
                int y1 = stack[sp - 4], x1 = stack[sp - 5];
                sp -= 5;
                gfx_line(g_forth_gfx, x1, y1, x2, y2, (uint8_t)(color & 0xFF));
                g_forth_dirty = true;
            }
        } else if (strcmp(bw, "rect") == 0 || strcmp(bw, "frect") == 0) {
            if (!g_forth_gfx) { print_line("forth: gr first"); }
            else if (sp >= 5) {
                int color = stack[sp - 1], h = stack[sp - 2], w = stack[sp - 3];
                int y = stack[sp - 4], x = stack[sp - 5];
                sp -= 5;
                if (bw[0] == 'f')
                    gfx_fill_rect(g_forth_gfx, x, y, w, h, (uint8_t)(color & 0xFF));
                else
                    gfx_rect(g_forth_gfx, x, y, w, h, (uint8_t)(color & 0xFF));
                g_forth_dirty = true;
            }
        } else if (strcmp(bw, "circle") == 0 || strcmp(bw, "fcircle") == 0) {
            if (!g_forth_gfx) { print_line("forth: gr first"); }
            else if (sp >= 4) {
                int color = stack[sp - 1], r = stack[sp - 2];
                int y = stack[sp - 3], x = stack[sp - 4];
                sp -= 4;
                if (bw[0] == 'f')
                    gfx_fill_circle(g_forth_gfx, x, y, r, (uint8_t)(color & 0xFF));
                else
                    gfx_circle(g_forth_gfx, x, y, r, (uint8_t)(color & 0xFF));
                g_forth_dirty = true;
            }
        } else if (strcmp(bw, "color") == 0) {
            if (sp >= 4) {
                int b = stack[sp - 1], g = stack[sp - 2], r = stack[sp - 3];
                int index = stack[sp - 4];
                sp -= 4;
                gfx_palette_set((uint8_t)(index & 0xFF), (uint8_t)(r & 0xFF),
                                (uint8_t)(g & 0xFF), (uint8_t)(b & 0xFF));
                if (g_forth_gfx) gfx_invalidate(g_forth_gfx);
            }
        } else if (strcmp(bw, "show") == 0 || strcmp(bw, "flush") == 0) {
            _forth_gfx_flush();
        } else if (strcmp(bw, "sound") == 0) {
            if (sp >= 2) {
                int ms = stack[sp - 1], freq = stack[sp - 2];
                sp -= 2;
                audio_note(AUDIO_WAVE_SQUARE, freq, ms, 255, 1, 5, 0);
            }
        } else if (strcmp(bw, "noise") == 0) {
            if (sp >= 1) {
                int ms = stack[--sp];
                audio_note(AUDIO_WAVE_NOISE, 440, ms, 200, 1, 10, 1);
            }
        } else if (strcmp(bw, "nosound") == 0) {
            audio_stop();
        }
        else {
            /* Look up nested user-defined word */
            bool found = false;
            for (int i = nwords - 1; i >= 0; i--) {
                if (strcmp(bw, dict[i].name) == 0) {
                    *psp = sp;
                    _forth_exec_body(dict[i].body, stack, psp, dict, nwords, depth + 1);
                    sp = *psp;
                    found = true;
                    break;
                }
            }
            if (!found) {
                char msg[48];
                snprintf(msg, sizeof msg, "%s ?", bw);
                print_line(msg);
            }
        }
    }
    *psp = sp;
}

static void _forth_run_file(const char *path) {
    uint8_t source[APP_READ_MAX + 1];
    uint32_t length = 0;
    if (load_file_bytes(path, source, sizeof source, &length, "forth") < 0) return;
    source[length] = '\0';

    int32_t stack[FORTH_STACK_SZ];
    int sp = 0;
    forth_word_t dict[FORTH_DICT_SZ];
    int nwords = 0;
    char *cursor = (char *)source;

    while (*cursor) {
        while (*cursor && isspace((unsigned char)*cursor)) cursor++;
        if (!*cursor) break;
        if (*cursor == '\\') {
            while (*cursor && *cursor != '\n') cursor++;
            continue;
        }

        char word[FORTH_WORD_MAX];
        size_t wi = 0;
        while (*cursor && !isspace((unsigned char)*cursor) && wi < sizeof word - 1)
            word[wi++] = (char)tolower((unsigned char)*cursor++);
        word[wi] = '\0';
        while (*cursor && !isspace((unsigned char)*cursor)) cursor++;

        if (strcmp(word, ":") == 0) {
            char body[sizeof dict[0].body];
            char name[FORTH_WORD_MAX];
            size_t name_len = 0;
            while (*cursor && isspace((unsigned char)*cursor)) cursor++;
            while (*cursor && !isspace((unsigned char)*cursor) && name_len < sizeof name - 1)
                name[name_len++] = (char)tolower((unsigned char)*cursor++);
            name[name_len] = '\0';
            while (*cursor && !isspace((unsigned char)*cursor)) cursor++;
            size_t body_len = 0;
            bool closed = false;
            while (*cursor) {
                while (*cursor && isspace((unsigned char)*cursor)) cursor++;
                if (!*cursor) break;
                char token[FORTH_WORD_MAX];
                size_t token_len = 0;
                while (*cursor && !isspace((unsigned char)*cursor) &&
                       token_len < sizeof token - 1)
                    token[token_len++] = (char)tolower((unsigned char)*cursor++);
                token[token_len] = '\0';
                while (*cursor && !isspace((unsigned char)*cursor)) cursor++;
                if (strcmp(token, ";") == 0) {
                    closed = true;
                    break;
                }
                if (body_len && body_len + 1 < sizeof body) body[body_len++] = ' ';
                if (token_len > sizeof body - body_len - 1) {
                    body_len = sizeof body;
                    break;
                }
                memcpy(body + body_len, token, token_len);
                body_len += token_len;
            }
            if (!closed || body_len >= sizeof body || !name[0]) {
                print_line("forth: invalid or oversized definition");
                return;
            }
            if (nwords < FORTH_DICT_SZ) {
                memcpy(dict[nwords].name, name, strlen(name) + 1);
                memcpy(dict[nwords].body, body, body_len);
                dict[nwords].body[body_len] = '\0';
                nwords++;
            } else {
                print_line("forth: dictionary full");
                return;
            }
            continue;
        }
        if (strcmp(word, "bye") == 0) break;
        _forth_exec_body(word, stack, &sp, dict, nwords, 0);
        /* One present per source word: a loop of words is an animation. */
        _forth_gfx_flush();
    }
    _forth_gfx_flush();
    _forth_gfx_exit();
    audio_stop();
}

void app_forth(const char *arg) {
    const char *path = skip_ws(arg);
    if (*path) {
        _forth_run_file(path);
        return;
    }
    int32_t stack[FORTH_STACK_SZ];
    int sp = 0;
    forth_word_t dict[FORTH_DICT_SZ];
    int nwords = 0;

    sys_clear();
    print_line("Forth interpreter (type 'bye' to exit)");

    char line[128];
    while (1) {
        sys_print("forth> ");
        int li = 0;
        while (1) {
            int ch = sys_getchar();
            if (ch == '\r' || ch == '\n') { sys_putchar('\n'); break; }
            if ((ch == 0x08 || ch == 0x7F) && li > 0) {
                li--; sys_print("\b \b"); continue;
            }
            if (ch == 0x03) { sys_clear(); return; }
            if (isprint((unsigned char)ch) && li < (int)sizeof line - 1) {
                line[li++] = (char)ch;
                sys_putchar((char)ch);
            }
        }
        line[li] = '\0';

        /* Tokenize and execute */
        char *tok = line;
        bool defining = false;
        char def_name[FORTH_WORD_MAX] = {0};
        char def_body[128] = {0};
        int def_bpos = 0;

        while (*tok) {
            while (*tok == ' ') tok++;
            if (!*tok) break;
            char word[FORTH_WORD_MAX];
            int wi = 0;
            while (*tok && *tok != ' ' && wi < FORTH_WORD_MAX - 1)
                word[wi++] = (char)tolower((unsigned char)*tok++);
            word[wi] = '\0';

            if (defining) {
                if (strcmp(word, ";") == 0) {
                    defining = false;
                    if (nwords < FORTH_DICT_SZ) {
                        memcpy(dict[nwords].name, def_name, FORTH_WORD_MAX);
                        dict[nwords].name[FORTH_WORD_MAX - 1] = '\0';
                        memcpy(dict[nwords].body, def_body, sizeof dict[0].body);
                        dict[nwords].body[sizeof dict[0].body - 1] = '\0';
                        nwords++;
                    }
                } else {
                    if (def_bpos > 0 && def_bpos < (int)sizeof def_body - 1)
                        def_body[def_bpos++] = ' ';
                    for (int i = 0; word[i] && def_bpos < (int)sizeof def_body - 1; i++)
                        def_body[def_bpos++] = word[i];
                    def_body[def_bpos] = '\0';
                }
                continue;
            }

            if (strcmp(word, "bye") == 0) { sys_clear(); return; }
            if (strcmp(word, ":") == 0) {
                defining = true;
                def_bpos = 0;
                def_body[0] = '\0';
                /* Next word is the name */
                while (*tok == ' ') tok++;
                wi = 0;
                while (*tok && *tok != ' ' && wi < FORTH_WORD_MAX - 1)
                    def_name[wi++] = (char)tolower((unsigned char)*tok++);
                def_name[wi] = '\0';
                continue;
            }
            if (strcmp(word, ".") == 0) {
                if (sp > 0) {
                    char out[16];
                    snprintf(out, sizeof out, "%ld ", (long)stack[--sp]);
                    sys_print(out);
                } else sys_print("stack underflow ");
                continue;
            }
            if (strcmp(word, ".s") == 0) {
                char out[16];
                snprintf(out, sizeof out, "<%d> ", sp);
                sys_print(out);
                for (int i = 0; i < sp; i++) {
                    snprintf(out, sizeof out, "%ld ", (long)stack[i]);
                    sys_print(out);
                }
                sys_putchar('\n');
                continue;
            }
            if (strcmp(word, "cr") == 0) { sys_putchar('\n'); continue; }
            if (strcmp(word, "dup") == 0) {
                if (sp > 0 && sp < FORTH_STACK_SZ) { stack[sp] = stack[sp-1]; sp++; }
                continue;
            }
            if (strcmp(word, "drop") == 0) { if (sp > 0) sp--; continue; }
            if (strcmp(word, "swap") == 0) {
                if (sp >= 2) { int32_t t = stack[sp-1]; stack[sp-1] = stack[sp-2]; stack[sp-2] = t; }
                continue;
            }
            if (strcmp(word, "over") == 0) {
                if (sp >= 2 && sp < FORTH_STACK_SZ) { stack[sp] = stack[sp-2]; sp++; }
                continue;
            }
            if (strcmp(word, "+") == 0) { if (sp >= 2) { sp--; stack[sp-1] += stack[sp]; } continue; }
            if (strcmp(word, "-") == 0) { if (sp >= 2) { sp--; stack[sp-1] -= stack[sp]; } continue; }
            if (strcmp(word, "*") == 0) { if (sp >= 2) { sp--; stack[sp-1] *= stack[sp]; } continue; }
            if (strcmp(word, "/") == 0) {
                if (sp >= 2 && stack[sp-1] != 0) { sp--; stack[sp-1] /= stack[sp]; }
                else if (sp >= 2) { print_line("div by zero"); sp -= 2; }
                continue;
            }
            if (strcmp(word, "mod") == 0) {
                if (sp >= 2 && stack[sp-1] != 0) { sp--; stack[sp-1] %= stack[sp]; }
                continue;
            }
            if (strcmp(word, "=") == 0) { if (sp >= 2) { sp--; stack[sp-1] = (stack[sp-1] == stack[sp]) ? -1 : 0; } continue; }
            if (strcmp(word, "<") == 0) { if (sp >= 2) { sp--; stack[sp-1] = (stack[sp-1] < stack[sp]) ? -1 : 0; } continue; }
            if (strcmp(word, ">") == 0) { if (sp >= 2) { sp--; stack[sp-1] = (stack[sp-1] > stack[sp]) ? -1 : 0; } continue; }
            if (strcmp(word, "emit") == 0) { if (sp > 0) sys_putchar((char)stack[--sp]); continue; }
            if (strcmp(word, "words") == 0) {
                for (int i = 0; i < nwords; i++) { sys_print(dict[i].name); sys_putchar(' '); }
                sys_putchar('\n');
                continue;
            }

            /* Check dictionary */
            bool found = false;
            for (int i = nwords - 1; i >= 0; i--) {
                if (strcmp(word, dict[i].name) == 0) {
                    _forth_exec_body(dict[i].body, stack, &sp, dict, nwords, 0);
                    found = true;
                    break;
                }
            }
            if (found) continue;

            /* Try as number */
            char *endp;
            long val = strtol(word, &endp, 10);
            if (*endp == '\0' && wi > 0) {
                if (sp < FORTH_STACK_SZ) stack[sp++] = (int32_t)val;
            } else {
                /* Shared executor: covers the hardware words and reports
                   unknown words exactly as before. */
                _forth_exec_body(word, stack, &sp, dict, nwords, 0);
            }
        }
        if (defining) print_line("  compiled");
        _forth_gfx_flush();
    }
    _forth_gfx_exit();
    audio_stop();
}

