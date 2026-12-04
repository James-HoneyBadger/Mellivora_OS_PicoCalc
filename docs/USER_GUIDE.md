# Pico/OS User Guide

This guide explains everyday use of Pico/OS. It is aimed at users who want to work directly from RASH (Ratel Shell) and the built-in apps.

## 1. What Pico/OS Is

Pico/OS is a compact shell environment for PicoCalc-class hardware using RP2040 (Pico), RP2350 (Pico 2), and RP2350 + CYW43 (Pico 2W) boards. It is designed to make the device feel like a tiny portable workstation with:

- a text shell
- mirrored LCD and serial output
- an SD-card-backed filesystem
- built-in productivity tools
- lightweight creative tools and games
- small programming environments for BASIC and Tiny C

## 2. First Things to Know

When the firmware boots, you arrive at the command prompt.

Useful shell behavior:

- Up and Down browse history
- `Tab` completes command names and file paths; press it again to cycle
  through the candidates
- `Ctrl-U` clears the current line
- `Ctrl-L` redraws the screen
- `Ctrl-C` cancels the current line or exits many interactive tools
- `help` and `man` show built-in documentation
- `help -k KEYWORD` searches command names and groups

Advanced shell features:

- **Command chaining**: separate commands with `;` to run several on one line (e.g. `mount ; ls`)
- **Output redirection**: `cmd > FILE` writes output to a file, `cmd >> FILE` appends
- **Quoted arguments**: wrap an argument in double quotes to preserve spaces (e.g. `echo "hello world"`)
- **Alias expansion**: aliases expand automatically up to 8 levels deep
- **Key repeat**: holding a key generates repeated keystrokes after a short delay

## 3. Essential System Commands

| Command | What it does |
| --- | --- |
| `help` | Show the command overview |
| `man TOPIC` | Show a deeper help page |
| `history` | Show or replay recent commands |
| `alias` | Create a persistent shortcut command |
| `unalias` | Remove a saved alias |
| `uname` | Show platform details |
| `uptime` | Show time since boot |
| `battery` | Report battery state when available |
| `backlight N` | Set keyboard backlight from 0 to 255 |
| `clear` | Clear the display and console |
| `echo TEXT` | Print text to the console |
| `reboot` | Restart the device |

## 4. Working with Files and Storage

Before using storage-backed tools, insert your SD card and run:

```text
mount
```

`sdcheck` performs a read-only card initialization and sector-0 check.
`sdinfo` shows mounted filesystem geometry and free space. Neither command
repairs or writes to the card.

### Back up and restore user data

```text
backup create
backup list
backup restore
```

By default, backups are stored in `/BACKUP` as a directory snapshot. Choose
another directory to create a separate backup. A format marker identifies
the backup version. Restore adds only files missing from the root and never
replaces existing files. Copy the backup directory to another device for
protection against SD-card failure. Any legacy `/WIFI.CFG` is included and may contain readable credentials. The onboard vault is not included.

Common file commands:

- `ls` or `dir` to list files
- `cd` to change directory
- `pwd` to print the current path
- `cat FILE` to display a text file
- `touch FILE` to create an empty file
- `write FILE TEXT` to replace a file with text
- `mkdir DIR` to create a directory
- `rm PATH` to remove a file or empty directory
- `cp SRC DST` to copy files (also copies directories one level deep)
- `mv SRC DST` to move or rename files
- `rename OLD NEW` to rename a file in the same directory
- `stat FILE` for quick file details
- `tree` for a recursive directory view
- `du` for directory size totals
- `df` for total, used, and free space
- append `| more` to long output when you want paging on the LCD

Text processing commands:

- `grep [-n] [-e] PATTERN FILE` to search file contents (`-n` shows line numbers, `-e` forces regex)
- `sort [-r] [-n] FILE` to sort lines (`-r` reverse, `-n` numeric order)
- `find [PATH] [-name PATTERN] [-type f|d]` to find files or directories
- `head [-n NUM] FILE` to show the first N lines
- `tail [-n NUM] FILE` to show the last N lines
- `cut [-d CHAR] [-f NUM] FILE` to extract fields
- `wc FILE` for line, word, and byte counts
- `rev FILE` to reverse each line
- `seq N` to print numbers 1 through N
- `od FILE` for octal/hex dump
- `hexdump FILE` for hex + ASCII dump

## 5. Interactive File Tools

### File browser

Run:

```text
browse
```

Use it to move around the SD card, inspect files, and open content quickly.
Long file names are shown and preserved; the browser works with either the
long name or the generated 8.3 alias, so editing, viewing, and deleting
work with either name.

The lower pane previews the highlighted entry: a directory summary, or the
first few lines of a text file with name and size. Only a small bounded
read is performed, so large files open instantly. Keys are listed in the
footer bar.

### Text editor

Run:

```text
edit /NOTES.TXT
```

This opens the compact line editor for writing notes, scripts, and small source files.

### Hex editor

Run:

```text
hexedit /FILE.BIN
```

Use it to inspect or patch files at the byte level. The `find` subcommand searches for hex byte sequences within the file.

## 6. Personal Productivity Apps

Pico/OS includes several persistent apps backed by files on the SD card.

### Notes

```text
notes
```

Opens the default notes file in the built-in editor.

### Todo list

```text
todo
```

Use it to manage simple tasks and keep a portable to-do list.

### Planner

```text
planner
```

Stores dated agenda items and helps you review upcoming events.

`planner export [FILE]` writes `YYYY-MM-DD|TEXT` records, defaulting to
`/PLANNER-EXPORT.TXT`. `planner import FILE` validates and merges records
from that format, skips duplicates, and leaves existing entries intact.
Malformed records and overlong entries are rejected. When the clock has
been set or synchronized, today's entries are shown once at startup; use
`planner remind` to show them again.

### Journal

```text
journal
```

Keeps dated journal entries for logs, thoughts, or field notes.

### Habits

```text
habits
```

Tracks recurring routines and completion counts. The habits tracker maintains current and best streaks for consecutive daily completions.

### Bookmarks

```text
bookmarks
```

Saves favorite files, paths, and launch targets for quick access. Each bookmark stores the current working directory at creation time so relative paths work correctly when opened later.

### Settings

```text
settings
set backlight 180
```

Settings persist across boots and can control behavior such as defaults and startup preferences.

## 7. Launchers and Status Views

### Home launcher

```text
home
```

A simple menu for jumping into the most common tools.

### Dashboard

```text
dashboard
```

Shows system status, path information, and app shortcuts.

### System monitor

```text
sysmon
```

Provides a more detailed status readout.

## 8. Creative and Fun Tools

### Paint

```text
paint
```

A 16-color pixel-art editor. On Pico 2 / Pico 2 W the canvas is 304 × 208 pixels. Arrows move the brush; Space toggles drawing; P cycles colors; + and - adjust brush size (1–15 pixels); E toggles the eraser; C clears; S saves; L loads; Q exits. Use a new filename when saving. Older monochrome and HBP16 drawings load into the canvas. Packed HBP4B drawings from the earlier 304 × 224 candidate are clipped at the bottom.

### Sprite editor

```text
sprite
```

A tiny sprite editing utility for pixel patterns and experiments.

### Terminal mode

```text
terminal
```

Switches into a raw terminal view for direct character interaction.

### Games pack

```text
games
snake
dice 2 6
coin 5
guess
```

These commands provide quick play sessions and simple demos. Snake maintains a persistent high score saved to the SD card.

## 9. Calculator and Scripting

### Calculator

```text
calc 2+2*8
```

Useful for quick arithmetic from the shell.

### Script runner

```text
script /AUTOEXEC.SH
. /AUTOEXEC.SH
```

Scripts run line by line through the normal shell parser, so variables,
aliases, `;`/`&&`/`||`, redirection, pipes, `$((...))`, and wildcards all
work. Lines beginning with `#` are comments, and script lines are not added
to the interactive history. Nested scripts are supported up to four levels.

Example `/DEMO.SH`:

```text
# comments and blank lines are ignored
set COUNT=3
echo "Count is $COUNT"
echo "2 + 3 * 4 = $((2+3*4))"
read -p "Your name: " NAME
echo "Hello, $NAME"
ls *.BAS
```

### Wildcards, `read`, and `which`

```text
rm *.TXT              # runs rm once per matching file
read -p "Name: " NAME # read a line into a variable
which ls              # shell/app/alias/file lookup
expr 6*7              # integer expression result
```

Only the first wildcard argument on a line is expanded; the directory part
may not contain wildcards. Matches are capped at 16 per command.

### Pipelines and text tools

```text
ls | grep TXT
cat /NOTES.TXT | wc
cat /NOTES.TXT | tr a-z A-Z
sed s/foo/bar/g /NOTES.TXT
md /README.MD
```

Pipeline stages exchange data through bounded 4 KB RAM buffers. `| more` keeps the streaming pager so large outputs
are not limited by that buffer. Commands that accept a file also accept `-`,
or no file argument, to read the upstream stage. `tr` supports ranges and
escapes (`tr a-z A-Z`, `tr -d \r`); `sed` supports literal substitution with
an optional `g` flag.

### Startup profile and prompt

Create `/PROFILE.CFG` to run commands at boot, before the first prompt:

```text
alias ll ls
set PROMPT='[%t %b%%] %c> '
```

`PROMPT` supports `%c` (current directory), `%t` (time), `%b` (battery
percent), `%w` (WiFi state), and `%%`. The default prompt shows the
working directory in the theme accent colour with a muted `>` separator,
and a red `!` marker when the previous command failed.

### Themes, status bar, and menus

`theme` lists the built-in palettes; `theme NAME` applies one and saves it:

```text
theme            # list palettes (current one marked *)
theme noir       # neutral dark, teal accent (default)
theme paper      # light background
theme green      # classic phosphor
```

Available: `noir`, `paper`, `green`, `amber`, `cyan`, `blue`, `matrix`,
`white`, `dark`, `high-contrast`.

Colours are semantic, so every screen follows the theme: text, muted
text, accent, success, warning, error, borders, panels, selection bar,
and the status bar. The status bar shows SD mount state, WiFi, an
eight-cell battery gauge with charge level (red under 15 %, green while
charging), the working directory (or a transient notification), and the
clock.

`home` opens a full-screen launcher driven by the same selection widget
(up/down move, Enter select, Esc back) used by other menus.

### Samples

```text
samples
```

Lists or writes bundled example programs for exploration and learning.

## 10. BASIC

Start BASIC with:

```text
basic
```

Or run a stored program:

```text
basic /HELLO.BAS
```

BASIC supports:

- line-numbered program editing
- `RUN`, `LIST`, and `NEW`
- `PRINT`, `LET`, and `INPUT`
- `IF ... THEN ... ELSE`
- `FOR ... NEXT`
- `GOSUB` and `RETURN`
- `CLS`, `GOTO`, `END`, and `STOP`
- `DATA`/`READ`, `DIM`, and string variables such as `R$(1)`
- `RANDOMIZE [seed]`, plus `RND` (0-32767) and `TIMER` (seconds) in
  expressions
- `WAIT MS` to pause, and the hardware statements `GPIO`, `PWM`, and
  `I2CDETECT` (see the Hardware Workbench section)

Example:

```text
10 FOR A = 1 TO 3
20 PRINT A
30 NEXT A
RUN
```

## 11. Tiny C

Start Tiny C with:

```text
tcc
```

Or run a saved file:

```text
tcc /TEST.TC
```

Tiny C supports integer-oriented experiments such as:

- variable declarations
- small arrays
- arithmetic and bitwise operations
- `if` statements
- `while` and `for (init; cond; step)` loops
- `break` and `continue`
- `print`, `puts`, `vars`, and `clear`

Example:

```text
int n = 5;
print(n);
n = n + 1;
vars
```

## 12. Network Commands (Pico 2W Only)

If you are running the Pico 2W firmware build, the following WiFi and network commands are available.
Saved networks use AES-256-GCM authenticated encryption in onboard flash, with the key stored on the same device. This reduces exposure through the SD card but does not protect against full flash extraction or untrusted native code. Legacy /WIFI.CFG is migrated when possible; old cards, deleted sectors and backups may still contain readable passwords.

### Connect to WiFi

```text
wifi scan
wifi connect
```

You will be prompted for the SSID and password. Use `wifi once` for an unsaved connection, `wifi saved` to list remembered networks, and `wifi vault-reset` to erase the vault after confirmation. Once connected, the device has a full TCP/IP stack.

### Check connection status

```text
wifi status
ifconfig
```

### Useful network tools

| Command | What it does |
| --- | --- |
| `ping HOST` | Send ICMP echo requests to a host |
| `dns HOSTNAME` | Resolve a hostname to an IP address |
| `ntp` | Synchronise time from an NTP server |
| `fetch URL` | HTTP GET or verified HTTPS GET and display the response body |
| `wget URL FILE` | HTTP GET or verified HTTPS GET and save the response |
| `weather LOCATION` | Fetch weather data for a location |
| `irc` | Minimal IRC client |
| `telnet HOST [PORT]` | Minimal telnet client |
| `netstat` | Show network connection status |

### Disconnect

```text
wifi disconnect
```

### Install packages with mpkg

`mpkg` installs verified `.bite` modules, themes, and scripts from a
repository you trust. It needs a PEM certificate authority at `/CA.CRT` and a
valid clock, because every transfer is certificate-verified HTTPS.

```text
ntp                                        # set the clock first
mpkg repo https://example.org/index.json   # saved in /MPKG.CFG
mpkg update                                # cache the index in /apps/repo.json
mpkg list
mpkg info hello
mpkg install hello
mpkg upgrade --all
mpkg verify                                # re-hash everything installed
mpkg remove hello
```

In `mpkg list`, a `*` marks an installed package and `+` marks one with a
newer version available. Every artifact is checked against the SHA-256 in the
index before it is written, so a truncated or tampered download is rejected
and nothing is installed. The package manager is not present in the RP2040 or
plain Pico 2 images.

### User themes

Drop `NAME.thm` files into `/themes` and they appear in `theme` alongside the
built-in palettes:

```text
theme          # list everything available
theme ocean    # apply a card-loaded palette
```

A theme file is a list of `role = RRGGBB` lines. Roles are `bg`, `text`,
`muted`, `accent`, `success`, `warning`, `error`, `border`, `panel`,
`panel_text`, `select_bg`, `select_text`, `status_bg`, and `status_text`.
Omitted roles inherit from the `noir` palette. The starter pack includes
`OCEAN.THM` and `AMBER.THM` as examples.

## 13. Hardware Workbench

The workbench turns the PicoCalc into a pocket diagnostic tool. All of it is
available from the shell, and the pin tools are also callable from BASIC and
Forth.

### Serial terminal

```text
term                  # UART1 on GP4/GP5 at 115200 baud
term -b 9600 -e       # 9600 baud, local echo
term -p usb           # use the USB-CDC port instead
term -l /TERM.LOG     # append the raw session to the SD card
```

`term` is a real VT100/ANSI screen: cursor addressing, colours, scroll
regions, and full-screen apps from routers, switches, and Linux boxes render
correctly. Leave the terminal with **Ctrl-]** or **Ctrl-X**; every other key,
including Ctrl-C, is forwarded to the remote device. The bottom row shows the
port, baud rate, and whether logging is on.

### Pin map and availability

```text
hw pins
```

This prints which driver owns each GPIO, the pins that are free, and where a
new UART, I2C, or SPI instance can be placed. On the base Pico and Pico 2 you
have GP2-GP5, GP8, GP9, GP20, GP21, GP24, GP25, GP28, and GP29 to play with;
Pico 2 W gives up GP24, GP25, and GP29 to the radio.

### GPIO, PWM, and I2C

```text
gpio list                # free pins
gpio mode 5 out          # claim GP5 as an output
gpio 5 high              # drive it high
gpio read 5              # sample any pin
gpio pull 9 up           # internal pull-up
gpio free 5              # release it again

pwm 5 1000 50            # 1 kHz square wave at 50% on GP5
pwm 5 10                 # change the duty cycle
pwm 5 off                # stop

i2cdetect                # scan I2C0 (GP8/GP9)
i2cdetect --bus 1 0x50-0x5f
```

Pins that belong to the display, storage, keyboard, audio, radio, or the
serial console are refused; add `--force` when you really mean it.

### File transfer

```text
xmodem recv /LOGS/ROUTER.CFG -p uart1
xmodem send /NOTES.TXT -p usb
ymodem send /CFG.BIN
ymodem recv
```

Both protocols stream directly to and from the card, so file size is limited
by the SD card rather than RAM. YMODEM carries the file name and size, so
`ymodem recv` needs no argument and does not leave block padding on the end.

### From BASIC and Forth

```basic
10 GPIO 5, 1
20 PRINT GPIO READ 5
30 PWM 5, 1000, 50
40 I2CDETECT
```

```forth
1 5 gpio!         \ value pin --
5 gpio@ .         \ pin -- value
50 1000 5 pwm!    \ duty freq pin --
i2cdetect
```

## 14. Additional Shell Commands

These smaller built-in commands are useful in scripts and day-to-day work:

| Command | What it does |
| --- | --- |
| `echo TEXT` | Print text to the console |
| `sleep N` | Pause for N seconds |
| `clock` | Show the current time |
| `cal` | Show a calendar |
| `id` | Show the current user identity |
| `basename PATH` | Print the filename part of a path |
| `dirname PATH` | Print the directory part of a path |
| `sdinfo` | Show SD card hardware status |
| `sdread LBA` | Read a raw SD block (debugging) |
| `sdcheck` | Read-only SD initialization and sector-0 check |
| `true` / `false` | Return success or failure (for scripts) |
| `read NAME` | Read a line into a shell variable |
| `which CMD` | Locate a command, alias, or file |
| `expr EXPR` | Evaluate an integer expression |

## 15. Suggested Daily Workflow

A practical device-first session often looks like this:

1. boot the device
2. run `mount`
3. check `dashboard`
4. open `notes`, `todo`, or `planner`
5. browse files with `browse`
6. edit scripts or text with `edit`
7. use `calc`, `basic`, or `tcc` for quick work

## 16. If Something Fails

- run `mount` again if storage commands stop working
- use `pwd` and `ls` to confirm your location
- use `help fs` or `man TOPIC` for syntax reminders
- reboot if an interactive tool becomes unresponsive

## 17. Current Limitations

- Utilities focus on compact embedded behavior rather than full desktop compatibility
- Interactive language support is integer-oriented and intentionally small
- Some commands do not yet support every flag found in larger Unix systems
- Long file names are readable, listed by `ls` and `browse`, usable in
  paths, and preserved when files are created, renamed, or replaced
  on-device. A unique 8.3 alias is generated alongside each long name.
- `edit` accepts files that fit its RAM buffer (8 KiB on RP2350, 4 KiB on
  RP2040) and lines up to 95 characters; larger files are refused rather
  than truncated
- `hexedit` opens files larger than its buffer view-only and disables saving
- `edit` and `paint` save by streaming, so the file size is not limited by
  the editor buffer
- Pipelines support up to 4 stages, and intermediate output is capped at
  4 KiB per stage
- Script lines are limited to 255 characters; longer lines are truncated
  with a warning
- Maximum file size for in-memory operations is limited by available RAM
