// The program's input: a thread reads the lines of stdin into a queue.
// Moved here from uci.cpp, to be shared by the xboard and UCI controllers.
// Written for this project.

#include <stdio.h>
#include <string.h>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#endif
#include "input.h"

namespace psion {

    static std::mutex input_lock;
    static std::condition_variable input_cond;
    static std::deque<std::string> input_lines;
    static bool input_eof = false;

    static void add_input_line(const std::string &line) {
        std::lock_guard<std::mutex> g(input_lock);
        input_lines.push_back(line);
        input_cond.notify_one();
    }

#ifdef _WIN32
    // A console echoes what is typed relative to where the cursor was when
    // the read started, so output written while a read is pending (always,
    // with this thread) would make the echo jump back. Hence a console is
    // read key by key, and the thread echoes the keys itself (as in
    // psion-uci).
    static void read_console(HANDLE in) {
        HANDLE out = CreateFileA("CONOUT$", GENERIC_READ | GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                 OPEN_EXISTING, 0, NULL);
        std::string line;
        for (;;) {
            INPUT_RECORD event;
            DWORD n;
            if (!ReadConsoleInputA(in, &event, 1, &n)) {
                return;
            }
            if (n == 0 || event.EventType != KEY_EVENT ||
                !event.Event.KeyEvent.bKeyDown) {
                continue;
            }
            char c = event.Event.KeyEvent.uChar.AsciiChar;
            const char *echo = NULL;
            std::string typed;
            if (event.Event.KeyEvent.wVirtualKeyCode == VK_RETURN ||
                c == '\r' || c == '\n') {
                add_input_line(line + "\n");
                line.clear();
                echo = "\r\n";
            } else if (c == '\b' || c == 127) {
                if (line.empty()) {
                    continue;
                }
                line.erase(line.size() - 1);
                echo = "\b \b";
            } else if (c == 26) { // Ctrl-Z: end of input
                return;
            } else if ((unsigned char)c >= 32) {
                line += c;
                typed = std::string(1, c);
                echo = typed.c_str();
            } else {
                continue;
            }
            if (out != INVALID_HANDLE_VALUE) {
                DWORD written;
                WriteConsoleA(out, echo, (DWORD)strlen(echo), &written, NULL);
            }
        }
    }
#endif

    static void input_thread() {
#ifdef _WIN32
        HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
        DWORD mode;
        if (GetConsoleMode(in, &mode)) {
            read_console(in);
        } else
#endif
        {
            char line[65536];
            while (fgets(line, sizeof(line), stdin)) {
                add_input_line(line);
            }
        }
        std::lock_guard<std::mutex> g(input_lock);
        input_eof = true;
        input_cond.notify_one();
    }

    // A line if one is there; eof at the end of the input.
    bool ReadInputLine(std::string &line, bool &eof) {
        std::lock_guard<std::mutex> g(input_lock);
        eof = false;
        if (!input_lines.empty()) {
            line = input_lines.front();
            input_lines.pop_front();
            return true;
        }
        eof = input_eof;
        return false;
    }

    // Blocks until a line (or the end of the input) is there.
    void WaitForInput() {
        std::unique_lock<std::mutex> g(input_lock);
        input_cond.wait(g, [] { return !input_lines.empty() || input_eof; });
    }

    void UnreadInputLine(const std::string &line) {
        std::lock_guard<std::mutex> g(input_lock);
        input_lines.push_front(line);
        input_cond.notify_one();
    }

    void StartInput() {
        static bool started = false;
        if (!started) {
            started = true;
            std::thread(input_thread).detach();
        }
    }

} // namespace psion
