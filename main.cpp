#include <iostream>
#include <vector>
#include <queue>
#include <sstream>
#include <chrono>
#include <fstream>

//* X11 Graphics Library
#include <X11/Xlib.h>
#include <X11/keysym.h>

#include <sys/wait.h>
#include <poll.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <dirent.h>

using namespace std;

bool is_running = true;

class TerminalDisplay
{
    Display *display;
    int screen;
    Window window;

    //* for text processing
    XIM xim;
    XIC xic;

    GC gc;

    //* Window Configuration
    int window_width;
    int window_height;

public:
    TerminalDisplay();
    ~TerminalDisplay();
    void redraw(vector<string>, int, bool, int);
    Display *getDisplay();
    Window *getWindow();
    void setWindowConfig(int, int);
    int getWindowHeight();
    int getWindowWidth();
    void setName(string);
};

class Terminal;

class Tab
{
    //* input buffer
    vector<string> lines;
    string current_input;

    string display_input;
    int multilineIndex;

    //* Scrolling
    int scroll_offset = 0;

    //* Cursor Blinking
    bool cursor_visible;
    bool show_cursor;
    int cursor_pos;

    //* FDs
    int p2cFd;
    int c2pFd;
    int pid;

    chrono::time_point<chrono::steady_clock> last_toggle;

    //* Auto Complete
    bool isAC;
    vector<string> fnameAC;
    int idx_AC;
    int len_idx;
    string target;

    //* history
    deque<string> history;
    int history_count;
    int dirty_count;

    //* Seach
    string search_input;
    bool isSearch;

public:
    Tab();
    ~Tab();
    void setPipeFds(int, int);
    void setPid(int);
    string getPath();
    vector<string> autoComplete(string &);
    void initHistory();
    string search();

    friend class Terminal;
};

class Terminal
{
    TerminalDisplay td;
    XEvent event;

    //* for text processing
    XIM xim;
    XIC xic;

    //* PollFds
    std::vector<struct pollfd> pollfds;

    //* Tabs
    vector<Tab> tabs;
    int tab_idx;

public:
    chrono::time_point<chrono::steady_clock> last_toggle;
    Terminal();
    ~Terminal();
    void run();
    void runGUI();
    bool getEvent();
    void handleEvent();
    Display *getDisplay();
    void handleKeyPress();
    void exeCommand(string);
    void read_output(int);


    void setCursorPosition(int);
    void toggleCursor();

    void createTab();
    void setTerminalName();
};

int main()
{
    Terminal term;
    term.run();
    return 0;
}

int longestCommonSubstring(const string &a, const string &b)
{
    int n = a.size(), m = b.size();
    if (n == 0 || m == 0)
        return 0;
    vector<vector<int>> dp(n + 1, vector<int>(m + 1, 0));
    int ans = 0;

    for (int i = 1; i <= n; i++)
    {
        for (int j = 1; j <= m; j++)
        {
            if (a[i - 1] == b[j - 1])
            {
                dp[i][j] = dp[i - 1][j - 1] + 1;
                ans = max(ans, dp[i][j]);
            }
        }
    }
    return ans;
}

TerminalDisplay::TerminalDisplay()
{
    display = XOpenDisplay(nullptr);
    if (display == nullptr)
        throw runtime_error("Cannot Open the Display !!");

    screen = DefaultScreen(display);

    window = XCreateSimpleWindow(display, RootWindow(display, screen), 0, 0, 800, 600, 1, BlackPixel(display, screen), BlackPixel(display, screen));

    XStoreName(display, window, "MyTerminal");
    XSelectInput(display, window, KeyPressMask | ExposureMask | StructureNotifyMask);
    XMapWindow(display, window);

    
    gc = XCreateGC(display, window, 0, NULL);
    XSetForeground(display, gc, WhitePixel(display, screen));
}

TerminalDisplay::~TerminalDisplay()
{
    XFreeGC(display, gc);
    XDestroyWindow(display, window);
    XCloseDisplay(display);
}

void TerminalDisplay::redraw(vector<string> lines, int scroll_offset, bool cursor_visible, int cursor_pos)
{
    int line_height = 20;

    //*Scrolling
    int visible_lines = window_height / line_height;
    int total_lines = lines.size();
    int max_scroll = std::max(0, total_lines - visible_lines);
    //* Clamp scroll_offset
    if (scroll_offset > max_scroll)
        scroll_offset = max_scroll;
    if (scroll_offset < 0)
        scroll_offset = 0;

    int start = total_lines - visible_lines - scroll_offset;
    if (start < 0)
        start = 0;
    //* End Scrolling

    XClearWindow(display, window);
    int y = 30;
    if (total_lines >= visible_lines)
        start++;
    for (size_t i = start; i < total_lines && i < start + visible_lines; ++i)
    {
        XDrawString(display, window, gc, 10, y, lines[i].c_str(), lines[i].length());
        y += line_height;
    }
    if (cursor_visible)
    {
        int cx = (cursor_pos + 1) * 6;
        int cy = y - 20;
        XDrawLine(display, window, gc, cx + 4, cy, cx + 4, cy - 10);
    }
    XFlush(display);
}

Display *TerminalDisplay::getDisplay()
{
    return display;
}

Window *TerminalDisplay::getWindow()
{
    return &window;
}

void TerminalDisplay::setWindowConfig(int w_h, int w_w)
{
    window_height = w_h;
    window_width = w_w;
}

int TerminalDisplay::getWindowHeight()
{
    return window_height;
}

int TerminalDisplay::getWindowWidth()
{
    return window_width;
}

Terminal::Terminal()
{
    is_running = true;

    //* Input Method Setup (needed for Xutf8LookupString) ---
    XSetLocaleModifiers("");
    xim = XOpenIM(td.getDisplay(), NULL, NULL, NULL);
    if (!xim)
    {
        XSetLocaleModifiers("@im=none");
        xim = XOpenIM(td.getDisplay(), NULL, NULL, NULL);
    }
    if (!xim)
    {
        throw runtime_error("Failed to open input method\n");
    }

    xic = XCreateIC(xim,
                    XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
                    XNClientWindow, *td.getWindow(),
                    XNFocusWindow, *td.getWindow(),
                    NULL);
    if (!xic)
    {
        throw runtime_error("Failed to create input method\n");
    }

    //* Registering the X11 Events in poll
    int x11fd = XConnectionNumber(td.getDisplay());

    struct pollfd pfd;
    pfd.fd = x11fd;
    pfd.events = POLLIN;
    pfd.revents = 0;

    pollfds.push_back(pfd);

    // todo create the first tab
    createTab();
}

Terminal::~Terminal()
{

    for (int i = 0; i < tabs.size(); i++)
    {
        tab_idx = i;
        exeCommand("exit");
        close(tabs[tab_idx].p2cFd);
        close(tabs[tab_idx].c2pFd);
    }

    XDestroyIC(xic);
    XCloseIM(xim);
}

void Terminal::run()
{
    //! todo Handle the loop for GUI and Tab Communication
    while (is_running)
    {
        int ret = poll(pollfds.data(), pollfds.size(), 10);

        if (ret == -1)
        {
            perror("poll");
        }
        else if (ret == 0)
        {
            // std::cout << "Timeout.\n";
        }
        else
        {
            if (pollfds[0].revents & POLLIN)
            {
                runGUI();
            }
            for (int i = 1; i < pollfds.size(); i++)
            {
                if (int re = pollfds[i].revents)
                {
                    if (re & POLLIN)
                    {
                        read_output(i - 1);
                    }
                    if (re & POLLHUP)
                    {
                        read_output(i - 1);
                    }
                }
            }
        }

        auto now = chrono::steady_clock::now();
        if (chrono::duration_cast<std::chrono::milliseconds>(now - last_toggle).count() > 500)
        {
            toggleCursor();
            last_toggle = now;
        }
    }
    exeCommand("exit");
}

void Terminal::runGUI()
{
    while (is_running)
    {
        if (getEvent())
        {
            handleEvent();
        }
        else
            break;
    }
}

bool Terminal::getEvent()
{
    if (XPending(td.getDisplay()))
    {
        XNextEvent(td.getDisplay(), &event);
        return true;
    }
    return false;
}

void Terminal::handleEvent()
{
    if (event.type == Expose)
    {
        td.redraw(tabs[tab_idx].lines, tabs[tab_idx].scroll_offset, tabs[tab_idx].cursor_visible, tabs[tab_idx].cursor_pos);
    }
    if (event.type == ConfigureNotify)
    {
        td.setWindowConfig(event.xconfigure.height, event.xconfigure.width);
    }

    if (event.xkey.state & ControlMask)
    {
        if (event.xkey.keycode == XKeysymToKeycode(td.getDisplay(), XK_c))
        {
            kill(tabs[tab_idx].pid, SIGINT);
        }
        if (event.xkey.keycode == XKeysymToKeycode(td.getDisplay(), XK_z))
        {
            kill(tabs[tab_idx].pid, SIGTSTP);
        }
        if (event.xkey.keycode == XKeysymToKeycode(td.getDisplay(), XK_r))
        {
            if (tabs[tab_idx].multilineIndex == 0)
            {
                tabs[tab_idx].lines.pop_back();
                tabs[tab_idx].lines.push_back("(Enter Search Term):" + tabs[tab_idx].search_input);
                tabs[tab_idx].isSearch = true;
                tabs[tab_idx].show_cursor = false;
            }
        }
        if (event.xkey.keycode == XKeysymToKeycode(td.getDisplay(), XK_a))
        {
            tabs[tab_idx].cursor_pos = tabs[tab_idx].lines.back().length() - tabs[tab_idx].current_input.substr(tabs[tab_idx].multilineIndex).length();
        }
        if (event.xkey.keycode == XKeysymToKeycode(td.getDisplay(), XK_e))
        {
            setCursorPosition(tab_idx);
        }
        if (event.xkey.keycode == XKeysymToKeycode(td.getDisplay(), XK_t))
        {
            createTab();
            setTerminalName();
        }
        if (event.xkey.keycode == XKeysymToKeycode(td.getDisplay(), XK_Tab))
        {
            tab_idx = (tab_idx + 1) % tabs.size();
            setTerminalName();
        }
        return;
    }
    if (event.type == KeyPress)
    {
        handleKeyPress();
    }
}

Display *Terminal::getDisplay()
{
    return td.getDisplay();
}

void Terminal::exeCommand(string input)
{
    string to_send = input;
    to_send.push_back('\n'); // ensure newline so child's getline() wakes up

    ssize_t written = write(tabs[tab_idx].p2cFd, to_send.data(), to_send.size());

}

void Terminal::read_output(int idx)
{
    ssize_t n;
    char buffer[256];
    std::string output;
    while ((n = read(tabs[idx].c2pFd, buffer, sizeof(buffer))) > 0)
    {
        output.append(buffer, n);
    }
    // cout << output << endl;
    istringstream oss(output);
    string line;
    while (getline(oss, line))
    {
        tabs[idx].lines.push_back(line);
    }
    // Reset prompt
    tabs[idx].current_input.clear();
    setCursorPosition(idx);
    tabs[idx].display_input = tabs[idx].lines.back();
}



void Terminal::createTab()
{
    Tab tab;

    int child_in[2], child_out[2];
    pipe(child_in);
    pipe(child_out);

    pid_t pid = fork();
    // cout<< pid << endl;
    if (pid == 0)
    {
        //* Child Process Tab
        close(child_out[0]);
        close(child_in[1]);

        dup2(child_in[0], STDIN_FILENO);
        dup2(child_out[1], STDOUT_FILENO);
        dup2(child_out[1], STDERR_FILENO);

        close(child_in[0]);
        close(child_out[1]);

        char *const argv_child[] = {const_cast<char *>("terminal"), nullptr};
        execvp("./terminal", argv_child);
        cout << "Child Process Not Spawned" << endl;
        _exit(0);
    }
    else
    {
        //* Parent Process Tab
        close(child_in[0]);
        close(child_out[1]);

        int flags = fcntl(child_out[0], F_GETFL, 0);
        fcntl(child_out[0], F_SETFL, flags | O_NONBLOCK);
    }

    // todo Set the Fd in Tab Object
    int p2cFd = child_in[1];
    int c2pFd = child_out[0];

    tab.setPipeFds(p2cFd, c2pFd);
    tab.setPid(pid);

    pollfds.push_back({.fd = c2pFd, .events = POLLIN, .revents = 0});

    tabs.push_back(tab);
    tab_idx = tabs.size() - 1;

    
}

void Terminal::setTerminalName()
{
    ostringstream oss;
    oss << "MyTerminal " << tab_idx+1 << " / "<<tabs.size();
    td.setName(oss.str());
}

void Terminal::handleKeyPress()
{
    KeySym keysym;
    char buf[64];
    Status status;

    // --- UTF-8 lookup ---
    int len = Xutf8LookupString(xic, &event.xkey, buf, sizeof(buf) - 1, &keysym, &status);
    buf[len] = '\0';
    if (tabs[tab_idx].isSearch)
    {
        if (keysym == XK_Escape)
            is_running = false;
        else if (keysym == XK_Return)
        {
            tabs[tab_idx].lines.pop_back();
            
            // todo Handle the auto completion

            string target = tabs[tab_idx].search();
            if (target.empty())
            {
                tabs[tab_idx].lines.back() = "(Enter Search Term)`" + tabs[tab_idx].search_input + "': No match Found";
                tabs[tab_idx].current_input.clear();
                tabs[tab_idx].lines.push_back(tabs[tab_idx].display_input + tabs[tab_idx].current_input);
                setCursorPosition(tab_idx);
            }
            else
            {
                tabs[tab_idx].current_input = target;
                tabs[tab_idx].lines.back() = tabs[tab_idx].display_input + tabs[tab_idx].current_input;
                setCursorPosition(tab_idx);
            }
            tabs[tab_idx].search_input.clear();
            tabs[tab_idx].isSearch = false;
            tabs[tab_idx].show_cursor = true;

            
        }
        else if (keysym == XK_BackSpace)
        {
            if (!tabs[tab_idx].search_input.empty())
            {
                tabs[tab_idx].search_input.pop_back();
                tabs[tab_idx].lines.pop_back();
                tabs[tab_idx].lines.push_back("(Enter Search Term): " + tabs[tab_idx].search_input);
            }
        }
        else if (!tabs[tab_idx].isAC && len > 0 && (status == XLookupChars || status == XLookupBoth))
        {

            tabs[tab_idx].search_input += buf;
            tabs[tab_idx].lines.back() = "(Enter Search Term): " + tabs[tab_idx].search_input;
        }
    }
    else
    {
        if (keysym == XK_Escape)
            is_running = false;
        //! Handle the enter very carefully
        else if (tabs[tab_idx].isAC && keysym == XK_Return)
        {
            // todo handle the autocompelete along with the delettion of the data
            tabs[tab_idx].idx_AC--;
            if (!(tabs[tab_idx].idx_AC >= 0 && tabs[tab_idx].idx_AC < tabs[tab_idx].fnameAC.size()))
            {
                tabs[tab_idx].idx_AC = 0;
            }

            string ans = tabs[tab_idx].fnameAC[tabs[tab_idx].idx_AC];

            //* cleaning the lines
            for (int i = 0; i < tabs[tab_idx].fnameAC.size(); i++)
            {
                tabs[tab_idx].lines.pop_back();
            }

            //? For setting up the auto completed word
            tabs[tab_idx].current_input = tabs[tab_idx].current_input.substr(0, tabs[tab_idx].current_input.size() - tabs[tab_idx].target.size()) + ans;
            tabs[tab_idx].lines.pop_back();
            tabs[tab_idx].lines.push_back(tabs[tab_idx].display_input + tabs[tab_idx].current_input);
            setCursorPosition(tab_idx);

            tabs[tab_idx].show_cursor = true;
            tabs[tab_idx].isAC = false;

            td.redraw(tabs[tab_idx].lines, tabs[tab_idx].scroll_offset, tabs[tab_idx].cursor_visible & tabs[tab_idx].show_cursor, tabs[tab_idx].cursor_pos);
        }
        else if (!tabs[tab_idx].isAC && keysym == XK_Return)
        {
            // todo Extra line
            

            //* MultiLine Input
            if (tabs[tab_idx].current_input.length() != 0 && tabs[tab_idx].current_input[tabs[tab_idx].current_input.length() - 1] == '\\')
            {
                tabs[tab_idx].current_input.pop_back();
                tabs[tab_idx].display_input = "> ";
                tabs[tab_idx].lines.push_back(tabs[tab_idx].display_input);
                tabs[tab_idx].multilineIndex = tabs[tab_idx].current_input.length();
                // cursor_pos = display_input.length();
                setCursorPosition(tab_idx);
            }
            else
            {
                tabs[tab_idx].history.push_back(tabs[tab_idx].current_input);
                tabs[tab_idx].dirty_count++;

                if (tabs[tab_idx].current_input == "exit")
                {
                    if(tabs.size() == 1)
                    {
                        is_running = false;
                        return;
                    }
                    else{
                        exeCommand("exit");
                        close(tabs[tab_idx].p2cFd);
                        close(tabs[tab_idx].c2pFd);
                        tabs.erase(tabs.begin()+tab_idx);
                        pollfds.erase(pollfds.begin()+tab_idx+1);
                        if(tab_idx == tabs.size())
                        {
                            tab_idx--;
                        }
                        setTerminalName();
                    }
                }
                exeCommand(tabs[tab_idx].current_input);
                
                // Reset prompt
                tabs[tab_idx].current_input.clear();
                tabs[tab_idx].multilineIndex = 0;
                setCursorPosition(tab_idx);
                // lines.push_back("$ ");
            }
        }
        else if (keysym >= XK_0 && keysym <= XK_9 && tabs[tab_idx].isAC)
        {
            int idx = keysym - XK_0;
            
            tabs[tab_idx].idx_AC = tabs[tab_idx].idx_AC * 10 + idx;
            tabs[tab_idx].len_idx;
            
        }
        else if (!tabs[tab_idx].isAC && keysym == XK_BackSpace)
        {
            if (!tabs[tab_idx].current_input.empty() && tabs[tab_idx].current_input.length() > tabs[tab_idx].multilineIndex && tabs[tab_idx].cursor_pos != tabs[tab_idx].display_input.length())
            {
                tabs[tab_idx].current_input.erase(tabs[tab_idx].multilineIndex + tabs[tab_idx].cursor_pos - tabs[tab_idx].lines.back().length() + tabs[tab_idx].current_input.substr(tabs[tab_idx].multilineIndex).length() - 1, 1);
                
                tabs[tab_idx].lines.back() = tabs[tab_idx].display_input + tabs[tab_idx].current_input.substr(tabs[tab_idx].multilineIndex);
                if (tabs[tab_idx].cursor_pos - tabs[tab_idx].lines.back().length() > 0)
                    tabs[tab_idx].cursor_pos--;
            }
        }
        else if (keysym == XK_Up)
        {
            if (tabs[tab_idx].scroll_offset < tabs[tab_idx].lines.size() - 1)
            {
                tabs[tab_idx].scroll_offset++;
                tabs[tab_idx].show_cursor = false;
            }
        }
        else if (keysym == XK_Down)
        {
            if (tabs[tab_idx].scroll_offset > 0)
            {
                tabs[tab_idx].scroll_offset--;
             
            }
            else if (tabs[tab_idx].scroll_offset == 0)
                tabs[tab_idx].show_cursor = true;
        }
        else if (!tabs[tab_idx].isAC && keysym == XK_Left)
        {
            if (tabs[tab_idx].cursor_pos - tabs[tab_idx].lines.back().length() + tabs[tab_idx].current_input.substr(tabs[tab_idx].multilineIndex).length() > 0)
                tabs[tab_idx].cursor_pos--;
        }
        else if (!tabs[tab_idx].isAC && keysym == XK_Right)
        {
            if (tabs[tab_idx].cursor_pos - tabs[tab_idx].lines.back().length() + tabs[tab_idx].current_input.substr(tabs[tab_idx].multilineIndex).length() < tabs[tab_idx].current_input.substr(tabs[tab_idx].multilineIndex).length())
                tabs[tab_idx].cursor_pos++;
        }
        else if (!tabs[tab_idx].isAC && keysym == XK_Delete)
        {

            if (tabs[tab_idx].cursor_pos - tabs[tab_idx].lines.back().length() + tabs[tab_idx].current_input.substr(tabs[tab_idx].multilineIndex).length() < tabs[tab_idx].current_input.substr(tabs[tab_idx].multilineIndex).length())
            {

                tabs[tab_idx].current_input.erase(tabs[tab_idx].multilineIndex + tabs[tab_idx].cursor_pos - tabs[tab_idx].lines.back().length() + tabs[tab_idx].current_input.substr(tabs[tab_idx].multilineIndex).length(), 1);
                tabs[tab_idx].lines.back() = tabs[tab_idx].display_input + tabs[tab_idx].current_input.substr(tabs[tab_idx].multilineIndex);
            }
        }
        else if (!tabs[tab_idx].isAC && keysym == XK_Tab)
        {

            string input = tabs[tab_idx].current_input.substr(tabs[tab_idx].multilineIndex);
            istringstream iss(input);
            string ele;
            string target;
            while (iss >> ele)
            {
                target = ele;
            }
            if (!target.empty())
            {
                vector<string> prefix = tabs[tab_idx].autoComplete(target);


                if (prefix.size() == 1)
                {
                    tabs[tab_idx].current_input = tabs[tab_idx].current_input.substr(0, tabs[tab_idx].current_input.size() - target.size()) + prefix[0];
                    tabs[tab_idx].lines.pop_back();
                    tabs[tab_idx].lines.push_back(tabs[tab_idx].display_input + tabs[tab_idx].current_input);
                    setCursorPosition(tab_idx);
                }
                else if (prefix.size() > 0)
                {
                    for (int i = 0; i < prefix.size(); i++)
                    {
                        stringstream oss;
                        oss << i + 1 << ". " << prefix[i];
                        tabs[tab_idx].lines.push_back(oss.str());
                        tabs[tab_idx].show_cursor = false;
                    }
                    // setup for auto complete
                    tabs[tab_idx].isAC = true;
                    tabs[tab_idx].len_idx = 0;
                    tabs[tab_idx].idx_AC = 0;
                    tabs[tab_idx].target = target;
                }

                td.redraw(tabs[tab_idx].lines, tabs[tab_idx].scroll_offset, tabs[tab_idx].cursor_visible & tabs[tab_idx].show_cursor, tabs[tab_idx].cursor_pos);
            }
            else
            {
                cout << "\a";
            }
        }

        else if (!tabs[tab_idx].isAC && len > 0 && (status == XLookupChars || status == XLookupBoth))
        {
            tabs[tab_idx].current_input.insert(tabs[tab_idx].multilineIndex + tabs[tab_idx].cursor_pos - tabs[tab_idx].lines.back().length() + tabs[tab_idx].current_input.substr(tabs[tab_idx].multilineIndex).length(), buf);
           
            tabs[tab_idx].lines.back() = tabs[tab_idx].display_input + tabs[tab_idx].current_input.substr(tabs[tab_idx].multilineIndex);
            tabs[tab_idx].cursor_pos += len;
           
        }
    }
    td.redraw(tabs[tab_idx].lines, tabs[tab_idx].scroll_offset, tabs[tab_idx].cursor_visible & tabs[tab_idx].show_cursor, tabs[tab_idx].cursor_pos);
}

void Terminal::toggleCursor()
{
    tabs[tab_idx].cursor_visible = !tabs[tab_idx].cursor_visible;
    td.redraw(tabs[tab_idx].lines, tabs[tab_idx].scroll_offset, tabs[tab_idx].cursor_visible & tabs[tab_idx].show_cursor, tabs[tab_idx].cursor_pos);
}

void Terminal::setCursorPosition(int idx)
{
    tabs[idx].cursor_pos = tabs[idx].lines.back().length();
}

Tab::Tab()
{
    is_running = true;
    multilineIndex = 0;
    scroll_offset = 0;
    cursor_visible = true;
    cursor_pos = 0;
    show_cursor = true;
    lines.push_back("");
    display_input = "";
    last_toggle = chrono::steady_clock::now();
    p2cFd = -1;
    c2pFd = -1;
    pid = 0;

    isAC = false;
    isSearch = false;

    initHistory();
}

Tab::~Tab()
{
    for (int i = 0; i < history_count; i++)
    {
        history.pop_front();
    }

    ofstream fout(".term_history.txt", ios::app);

    while (!history.empty())
    {
        
        fout << history.front() << endl;
        
        history.pop_front();
    }
    fout.close();
}

void Tab::setPipeFds(int in, int out)
{
    p2cFd = in;
    c2pFd = out;
}

void Tab::setPid(int id)
{
    pid = id;
}

string Tab::getPath()
{
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/cwd", pid);

    char buf[4096];
    ssize_t len = readlink(path, buf, sizeof(buf) - 1);
    if (len != -1)
    {
        buf[len] = '\0';
       
        return buf;
    }
    return ".";
}

vector<string> Tab::autoComplete(string &prefix)
{
   
    fnameAC.clear();
    string path = getPath();
    DIR *dir = opendir(path.c_str());
    struct dirent *entry;

    while ((entry = readdir(dir)) != nullptr)
    {
        string name = entry->d_name;
        if (name.rfind(prefix, 0) == 0)
        { 
            fnameAC.push_back(name);
        }
    }
    closedir(dir);
    return fnameAC;
}

void Tab::initHistory()
{
   
    int fd = open(".term_history.txt", O_CREAT | O_RDONLY, 0644);
    if (fd == -1)
    {
        throw runtime_error("History fetchting failed !!");
    }

    ssize_t n;
    char buffer[256];
    std::string output;
   
    while ((n = read(fd, buffer, sizeof(buffer))) > 0)
    {
        output.append(buffer, n);
    }
   
    istringstream iss(output);
    string line;

    history_count = 0;
    dirty_count = 0;
    while (getline(iss, line))
    {
      
        history.push_back(line);
        history_count++;
        if (history.size() > 10000)
        {
            history.pop_front();
            history_count--;
        }
    }
  
    close(fd);
}

string Tab::search()
{
    ifstream fin(".term_history.txt");
    string line;
    string ans;
    int max = -1;
    while (getline(fin, line))
    {
        int m = longestCommonSubstring(search_input, line);
        if (m >= max)
        {
            max = m;
            ans = line;
        }
    }
    fin.close();
    if (max > 2)
        return ans;
    else if (max == search_input.size())
        return ans;
    else
        return "";
}

void TerminalDisplay::setName(string name)
{
    XStoreName(display, window, name.c_str());
}
