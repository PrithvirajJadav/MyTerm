# MyTerm — A Custom Terminal with X11 GUI

**Course:** Computing Lab (CS69201)
**Author:** Prithvirajsinh Jadav (ID: 25CS60R62)

A lightweight terminal emulator built from scratch using Linux system calls and the X11 graphics library. MyTerm renders text and handles keyboard events directly through Xlib, and supports command execution, I/O redirection, pipelines, multiple tabs, shell history with reverse search, and filename auto-complete.

> Full design documentation: [`MyTerminal.pdf`](./MyTerminal.pdf)

## Features

- Custom GUI terminal rendered with X11 (no external terminal emulator dependency)
- Multiple tabs (`Ctrl+T` to open, `Ctrl+TAB` to switch)
- External command execution via `fork()` + `execvp()`
- Input/output redirection (`cmd < file`, `cmd > file`)
- Pipelines (`cmd1 | cmd2 | cmd3 | ...`)
- `multiWatch` — run several commands in parallel and stream their output as it becomes available
- Line navigation (`Ctrl+A` start of line, `Ctrl+E` end of line)
- Signal handling for foreground jobs (`Ctrl+C` → `SIGINT`, `Ctrl+Z` → `SIGTSTP`) with background-job bookkeeping
- Searchable shell history (`Ctrl+R`, last 1000 commands, persisted to `.term_history.txt`)
- Filename auto-complete (`TAB`, with disambiguation when multiple files match a prefix)

## System Architecture

![MyTerm Architecture](./architecture.png)

The diagram above (Figure 1 in the design doc) shows the high-level architecture:

- **Bold** boxes are the major components of the system; *italic* labels are the libraries/system calls used to move data between them.
- Stacked rectangles for **Terminal Tab** and **Command Execution** indicate that multiple tabs and multiple commands can exist and run simultaneously.
- Dashed lines indicate optional communication paths, present only depending on user input/interaction (e.g. signal delivery, I/O redirection).

**Data flow at a glance:**

1. **X Server ↔ main.cpp (X Client / Main Process):** The X server delivers `XEvent`s (keypresses, exposure, etc.) via `Xlib`; the main process issues redraw calls back to the X server.
2. **main.cpp ↔ terminal.cpp (Terminal Tab):** The main process communicates with each tab's `terminal` process over `stdin`/`stdout` pipes (set up with `dup2`), using **polling** to read tab output non-blockingly.
3. **terminal.cpp ↔ command:** Each tab parses the input command and forks a child process; the command's `stdin`/`stdout` are redirected through a `pipe`/`dup2` to the tab, and the command is executed with `fork()` + `execvp()`. The tab waits on the job with non-blocking `waitpid`.
4. **Signals:** `Ctrl+C`/`Ctrl+Z` in the GUI are turned into `kill()` calls targeted at the active tab's process group, which the tab forwards to the running command.
5. **File System:** Executables are resolved from the system `PATH`; shell history is persisted to and reloaded from `.term_history.txt`, with `stdin`/`stdout` redirection to arbitrary files handled via `dup2`.

## Major Components

| Component | File | Responsibility |
|---|---|---|
| **Main process (GUI)** | `main.cpp` | Owns the X11 window, event loop, and all GUI concerns: tab switching, cursor handling, scrolling, multiline input, reverse search, auto-complete, and forwarding signals/input to the active tab. |
| **Terminal (tab process)** | `terminal.cpp` | A CLI program spawned per tab. Reads commands from `stdin`, parses/executes them, handles redirection, pipelines, signal handling, and `cd`. Uses the `Job` class to track running commands via non-blocking `waitpid`. |
| **command** | (child processes) | The actual external programs (from `PATH`), with `stdin`/`stdout` redirected via pipes. All commands ignore signals directly; killing is handled by the parent `terminal` process. |
| **multiWatch** | `multiwatch.cpp` | Standalone executable implementing the `multiWatch cmd1, cmd2, cmd3` command — runs several commands concurrently and prints their output in the order it becomes available, using polling. |

### Data Structure Classes (`main.cpp`)

- **`TerminalDisplay`** — Handles all text drawing on the GUI and the X server connection setup. Owned by `Terminal`.
- **`Tab`** — Holds the display buffer, cursor state, scroll offset, auto-complete state, and history for one tab. Forks the `terminal` process and registers its file descriptor for polling.
- **`Terminal`** — Manages communication between the X server and all `Tab` instances: spawns tabs, polls their file descriptors, routes signals, and forwards input for execution.
- **`Job`** (`terminal.cpp`) — Tracks the PIDs of a command/pipeline, and whether it is running in the background or has been killed.

## Building

### Requirements

- g++ (C++ compiler)
- X11 development headers (`libx11-dev` on Debian/Ubuntu)

```bash
sudo apt-get install libx11-dev   # if X11 headers are not already installed
```

### Using `make`

```bash
make
./myTerm
```

### Manual compilation

```bash
g++ multiwatch.cpp -o multiwatch
g++ terminal.cpp -o terminal
g++ main.cpp -o myTerm -lX11

./myTerm
```

### Cleaning build artifacts

```bash
make clean
```

## Running

```bash
./myTerm
```

This opens the X11 GUI window with a single terminal tab. Type commands as you would in any shell.

### Keyboard shortcuts

| Shortcut | Action |
|---|---|
| `Ctrl+T` | Open a new tab |
| `Ctrl+TAB` | Switch to the next tab |
| `Ctrl+A` | Move cursor to start of line |
| `Ctrl+E` | Move cursor to end of line |
| `Ctrl+C` | Send `SIGINT` to the foreground job in the active tab |
| `Ctrl+Z` | Send `SIGTSTP` to the foreground job (moves it to background) |
| `Ctrl+R` | Reverse search through command history |
| `TAB` | Auto-complete a filename in the current working directory |
| `ESC` | Exit MyTerm |

### Shell syntax supported

```bash
command arg1 arg2            # run a command
command < input_file         # redirect stdin from a file
command > output_file        # redirect stdout to a file
command1 | command2 | ...    # pipeline of n commands (n-1 pipes)
multiWatch cmd1, cmd2, cmd3   # run commands in parallel, print output as it arrives
```

### History

- Command history is persisted to `.term_history.txt` and reloaded whenever a tab starts.
- Up to the most recent 1000 commands are kept.
- `Ctrl+R` searches for the most recent exact match, falling back to the command with the longest common substring (≥ 3 characters) if no exact match exists.

## Project Structure

```
.
├── main.cpp             # GUI / main process (X11 event loop, tabs, input handling)
├── terminal.cpp         # Per-tab shell process (parsing, execution, redirection, pipes, jobs)
├── multiwatch.cpp       # multiWatch command implementation
├── Makefile             # Build rules
├── MyTerminal.pdf       # Full design documentation
├── architecture.png     # System architecture diagram (from the design doc)
└── .term_history.txt    # Persisted shell command history (generated at runtime)
```

## Design Documentation

For a detailed walkthrough of the implementation — including the X11 screen setup, input flow, command execution, redirection, pipelines, signal handling, history, and auto-complete — see the full design document: [`MyTerminal.pdf`](./MyTerminal.pdf).
