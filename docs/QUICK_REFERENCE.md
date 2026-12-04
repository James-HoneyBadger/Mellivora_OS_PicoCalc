# Mellivora PicoCalc Quick Reference

Use this page for command syntax at a glance. The
[User Guide](USER_GUIDE.md) explains workflows; the
[Command Reference](COMMANDS.md) is the categorized command listing.

## Keyboard Shortcuts

| Key | Action |
| --- | --- |
| `Up` / `Down` | Browse command history |
| `Tab` | Complete command/path; repeat to cycle candidates |
| `Ctrl-C` | Cancel the current input or interrupt supported tools |
| `Ctrl-U` | Clear current line |
| `Ctrl-L` | Redraw screen |
| `!!` | Re-run last command |
| `!N` | Re-run history entry N |

## Shell Features

| Feature | Syntax | Example |
| --- | --- | --- |
| Chain commands | `cmd1 ; cmd2` | `mount ; ls` |
| Conditional chain | `cmd1 && cmd2` / `cmd1 \|\| cmd2` | `mount && ls` |
| Redirect output | `cmd > FILE` | `ls > DIR.TXT` |
| Append output | `cmd >> FILE` | `echo hi >> LOG.TXT` |
| Pipe | `cmd1 \| cmd2` | `ls \| grep TXT` |
| Pipe to pager | `cmd \| more` | `cat FILE \| more` |
| Read pipeline / stdin | `CMD -` or omit the file | `cat FILE \| wc` |
| Wildcards | `*`, `?`, `[abc]` | `rm *.TXT` |
| Variables | `$NAME` / `${NAME}` | `echo $PROMPT` |
| Arithmetic | `$((EXPR))` | `echo $((2+3*4))` |
| Read input | `read [-p TEXT] NAME...` | `read NAME` |
| Locate a command | `which CMD` / `type CMD` | `which ls` |
| Evaluate an expression | `expr EXPR` | `expr 6*7` |
| Quoted args | `"text with spaces"` | `echo "hello world"` |
| Aliases | `alias NAME VALUE` | `alias ll ls` |
| Prompt | `set PROMPT='%c> '` | `%c` cwd, `%t` time, `%b` battery |
| Startup profile | `/PROFILE.CFG` | aliases, variables, startup commands |

## System Commands

| Command | Description |
| --- | --- |
| `help` | Command overview |
| `man TOPIC` | Detailed help |
| `history` | Command history |
| `alias` / `unalias` | Manage aliases |
| `clear` | Clear screen |
| `reboot` | Restart device |
| `uname` | Platform info |
| `uptime` | Time since boot |
| `battery` | Battery level |
| `backlight N` | Keyboard backlight (0-255) |
| `mount` | Mount SD card |
| `umount` | Unmount SD card |
| `sdinfo` | SD card status |

## File Commands

| Command | Syntax |
| --- | --- |
| `ls` / `dir` | `ls [PATH]` |
| `cd` | `cd [PATH]` |
| `pwd` | Print working directory |
| `cat` | `cat FILE` |
| `touch` | `touch FILE` |
| `write` | `write FILE TEXT` |
| `mkdir` | `mkdir DIR` |
| `rm` | `rm [-rRf] PATH` |
| `cp` | `cp [-r] SRC DST` (directories supported) |
| `mv` | `mv SRC DST` (streams across directories) |
| `rename` | `rename OLD NEW` |
| `stat` | `stat PATH` |
| `tree` | `tree [-L DEPTH] [PATH]` |
| `du` | `du [PATH]` |
| `df` | Disk usage summary |

## Text Processing

| Command | Syntax |
| --- | --- |
| `grep` | `grep [-n] [-e] PATTERN FILE` |
| `sort` | `sort [-r] [-n] FILE` |
| `find` | `find [PATH] [-name PAT] [-type f\|d]` |
| `head` | `head [-n NUM] FILE` |
| `tail` | `tail [-n NUM] FILE` |
| `cut` | `cut [-d CHAR] [-f NUM] FILE` |
| `wc` | `wc FILE` |
| `rev` | `rev FILE` |
| `seq` | `seq N` |
| `od` | `od FILE` |
| `hexdump` | `hexdump FILE` |

## Interactive Tools

| Command | Description |
| --- | --- |
| `browse` | File browser (j/k, Enter, d, n, m, u, q) |
| `edit FILE` | Line editor |
| `hexedit FILE` | Hex editor (find subcommand) |
| `pager FILE` | File pager (Space/Enter/q) |
| `notes` | Open default notes file |
| `paint` | 16-color pixel drawing (arrows, space, P palette, +/- brush, E eraser, C/S/L/Q) |
| `sprite` | Sprite editor |
| `terminal` | Raw terminal mode (Ctrl-X to exit) |

## Productivity Apps

| Command | Key Subcommands |
| --- | --- |
| `todo` | `list`, `add TEXT`, `done N`, `undo N`, `del N`, `purge`, `edit` |
| `planner` | `list`, `add DATE TEXT`, `today`, `month YYYY-MM`, `next`, `del N`, `edit` |
| `journal` | `list`, `add [DATE] TEXT`, `today`, `month YYYY-MM`, `edit` |
| `habits` | `list`, `add NAME`, `done N\|NAME [DATE]`, `reset N\|NAME`, `edit` |
| `bookmarks` | `list`, `add NAME TARGET`, `open N\|NAME`, `del N\|NAME`, `edit` |
| `settings` | `show`, `set KEY VALUE`, `save`, `load`, `reset` |

## Games

| Command | Description |
| --- | --- |
| `snake` | Step-based snake (wasd/hjkl, persistent high score) |
| `dice [N] [S]` | Roll N dice with S sides |
| `coin [N]` | Flip N coins |
| `guess` | Number guessing game (1-100) |
| `games` | Game selection menu |

## Languages

| Command | Description |
| --- | --- |
| `basic [FILE.BAS]` | BASIC interpreter |
| `tcc [FILE.TC]` | Tiny C interpreter |
| `calc [EXPR]` | Calculator / expression REPL |
| `script FILE` | Run a script through the full shell parser |
| `samples` | Bundled example programs |

## Additional Shell Commands

| Command | Description |
| --- | --- |
| `echo TEXT` | Print text to the console |
| `sleep N` | Pause for N seconds |
| `clock` | Show current time |
| `cal` | Show a calendar |
| `id` | Show current user identity |
| `basename PATH` | Print filename part of a path |
| `dirname PATH` | Print directory part of a path |
| `sdinfo` | SD card hardware status |
| `true` / `false` | Return success or failure |
| `tr [-d] SET1 [SET2] [FILE]` | Translate or delete characters |
| `sed s/OLD/NEW/[g] [FILE]` | Literal substitution |
| `md FILE` / `markdown` | Render Markdown |

## Launchers

| Command | Description |
| --- | --- |
| `home` | App launcher menu |
| `dashboard` | System status + shortcuts |
| `sysmon` | Detailed system monitor |

## Network Commands (Pico 2W Only)

| Command | Description |
| --- | --- |
| `wifi scan` | Scan for WiFi networks |
| `wifi connect SSID` | Connect to a WiFi network |
| `wifi status` | Show WiFi connection status |
| `wifi disconnect` | Disconnect from WiFi |
| `ping HOST` | ICMP echo to a host |
| `ifconfig` | Show IP, gateway, and DNS |
| `dns HOSTNAME` | Resolve hostname to IP |
| `ntp` | Sync time from NTP server |
| `fetch URL` | HTTP GET and display response |
| `wget URL FILE` | HTTP GET and save to file |
| `weather LOCATION` | Fetch weather for a location |
| `irc` | Minimal IRC client |
| `telnet HOST [PORT]` | Minimal telnet client |
| `netstat` | Show network status |
