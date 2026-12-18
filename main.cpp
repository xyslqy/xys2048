// 2048 for Windows and Linux, C++14.
//
// Linux / MinGW:
//   g++ -std=c++14 -O2 -Wall -Wextra main.cpp -o 2048
// MSVC:
//   cl /std:c++14 /EHsc main.cpp

#include <algorithm>
#include <array>
#include <cassert>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <csignal>

#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0601
#  endif
#  include <windows.h>
#  include <conio.h>
#else
#  include <dirent.h>
#  include <poll.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <termios.h>
#  include <time.h>
#  include <unistd.h>
#endif

namespace platform {

volatile std::sig_atomic_t g_interrupted = 0;
bool g_inputClosed = false;

void handleSignal(int) {
    g_interrupted = 1;
}

void installSignalHandlers() {
    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);
}

bool interrupted() {
    return g_interrupted != 0;
}

bool inputClosed() {
    return g_inputClosed;
}

#if defined(_WIN32)

bool g_cursorVisible = true;

HANDLE stdOutputHandle() {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h == NULL || h == INVALID_HANDLE_VALUE) return NULL;
    return h;
}

void setCursorVisible(bool visible) {
    if (g_cursorVisible == visible) return;
    HANDLE h = stdOutputHandle();
    if (h == NULL) return;

    CONSOLE_CURSOR_INFO info;
    if (!GetConsoleCursorInfo(h, &info)) return;
    info.bVisible = visible ? TRUE : FALSE;
    if (SetConsoleCursorInfo(h, &info)) g_cursorVisible = visible;
}

void gotoxy(int y, int x) {
    // Keep the console API call in sync with buffered std::cout output.
    std::cout.flush();
    HANDLE h = stdOutputHandle();
    if (h == NULL) return;

    COORD pos;
    pos.X = static_cast<SHORT>(x);
    pos.Y = static_cast<SHORT>(y);
    SetConsoleCursorPosition(h, pos);
}

void setConsoleFont(int fontSize) {
    HANDLE h = stdOutputHandle();
    if (h == NULL) return;

    CONSOLE_FONT_INFOEX info;
    std::memset(&info, 0, sizeof(info));
    info.cbSize = sizeof(info);
    if (!GetCurrentConsoleFontEx(h, FALSE, &info)) return;
    info.dwFontSize.Y = static_cast<SHORT>(fontSize);
    SetCurrentConsoleFontEx(h, FALSE, &info);
}

bool setConsoleSize(int cols, int rows) {
    if (cols <= 0 || rows <= 0) return false;
    HANDLE h = stdOutputHandle();
    if (h == NULL) return false;

    CONSOLE_SCREEN_BUFFER_INFOEX info;
    std::memset(&info, 0, sizeof(info));
    info.cbSize = sizeof(info);
    if (!GetConsoleScreenBufferInfoEx(h, &info)) return false;

    info.dwSize.X = static_cast<SHORT>(std::max<int>(info.dwSize.X, cols));
    info.dwSize.Y = static_cast<SHORT>(std::max<int>(info.dwSize.Y, rows));
    info.srWindow.Left = 0;
    info.srWindow.Top = 0;
    info.srWindow.Right = static_cast<SHORT>(cols - 1);
    info.srWindow.Bottom = static_cast<SHORT>(rows - 1);

    if (!SetConsoleScreenBufferInfoEx(h, &info)) return false;

    SMALL_RECT rect;
    rect.Left = 0;
    rect.Top = 0;
    rect.Right = static_cast<SHORT>(cols - 1);
    rect.Bottom = static_cast<SHORT>(rows - 1);
    return SetConsoleWindowInfo(h, TRUE, &rect) != 0;
}

void clearScreen() {
    std::cout.flush();
    HANDLE h = stdOutputHandle();
    if (h == NULL) return;

    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(h, &info)) return;

    const DWORD cellCount =
        static_cast<DWORD>(info.dwSize.X) * static_cast<DWORD>(info.dwSize.Y);
    DWORD written = 0;
    COORD home;
    home.X = 0;
    home.Y = 0;
    FillConsoleOutputCharacterA(h, ' ', cellCount, home, &written);
    FillConsoleOutputAttribute(h, info.wAttributes, cellCount, home, &written);
    SetConsoleCursorPosition(h, home);
}

void enableRawInput() {}
void disableRawInput() {}

bool keyAvailable() {
    return _kbhit() != 0;
}

int readKey() {
    return _getch();
}

void sleepMs(int ms) {
    if (ms > 0) ::Sleep(static_cast<DWORD>(ms));
}

#else

bool g_cursorVisible = true;
bool g_rawMode = false;
bool g_haveTermios = false;
struct termios g_originalTermios;

void setCursorVisible(bool visible) {
    if (g_cursorVisible == visible) return;
    g_cursorVisible = visible;
    std::cout << (visible ? "\x1b[?25h" : "\x1b[?25l") << std::flush;
}

void gotoxy(int y, int x) {
    std::cout << "\x1b[" << (y + 1) << ';' << (x + 1) << 'H';
}

void setConsoleFont(int) {}

bool setConsoleSize(int, int) {
    // Terminals do not provide a portable way to resize the window or set a
    // font.
    return false;
}

void clearScreen() {
    std::cout << "\x1b[2J\x1b[H" << std::flush;
}

bool enableRawInput() {
    if (g_rawMode) return true;
    if (!::isatty(STDIN_FILENO)) return false;
    if (::tcgetattr(STDIN_FILENO, &g_originalTermios) != 0) return false;
    g_haveTermios = true;

    struct termios raw = g_originalTermios;
    raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    if (::tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) return false;

    g_rawMode = true;
    return true;
}

void disableRawInput() {
    if (g_rawMode && g_haveTermios) {
        ::tcsetattr(STDIN_FILENO, TCSANOW, &g_originalTermios);
    }
    g_rawMode = false;
}

bool keyAvailable() {
    if (g_inputClosed) return false;

    struct pollfd pfd;
    pfd.fd = STDIN_FILENO;
    pfd.events = POLLIN;
    pfd.revents = 0;
    const int rc = ::poll(&pfd, 1, 0);
    return rc > 0 && (pfd.revents & (POLLIN | POLLHUP)) != 0;
}

int readKey() {
    unsigned char ch = 0;
    const ssize_t n = ::read(STDIN_FILENO, &ch, 1);
    if (n == 1) return static_cast<int>(ch);
    if (n == 0) g_inputClosed = true;
    return -1;
}

void sleepMs(int ms) {
    if (ms <= 0) return;

    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = static_cast<long>(ms % 1000) * 1000000L;
    while (::nanosleep(&ts, &ts) != 0 && errno == EINTR) {
        if (interrupted()) return;
    }
}

#endif

// Reads one line in canonical mode (before raw input is enabled).  On POSIX
// this uses read(2) directly so that std::cin cannot buffer later game keys.
std::string readLine() {
#if defined(_WIN32)
    std::string line;
    if (!std::getline(std::cin, line)) g_inputClosed = true;
    return line;
#else
    std::string line;
    while (!interrupted()) {
        char ch = 0;
        const ssize_t n = ::read(STDIN_FILENO, &ch, 1);
        if (n == 1) {
            if (ch == '\n') break;
            if (ch != '\r') line.push_back(ch);
            continue;
        }
        if (n == 0) {
            g_inputClosed = true;
            break;
        }
        if (errno == EINTR) continue;
        break;
    }
    return line;
#endif
}

void shutdownTerminal() {
    disableRawInput();
    setCursorVisible(true);
}

void waitForEnter() {
    while (!interrupted() && !inputClosed()) {
        if (keyAvailable()) {
            const int key = readKey();
            if (key < 0 || key == '\n' || key == '\r') return;
        } else {
            sleepMs(10);
        }
    }
}

std::string joinPath(const std::string& dir, const std::string& name) {
    if (dir.empty()) return name;
    if (name.empty()) return dir;

    const char last = dir[dir.size() - 1];
    if (last == '/' || last == '\\') return dir + name;

#if defined(_WIN32)
    return dir + '\\' + name;
#else
    return dir + '/' + name;
#endif
}

bool createDirectory(const std::string& path) {
#if defined(_WIN32)
    if (CreateDirectoryA(path.c_str(), NULL) != 0) return true;
    if (GetLastError() != ERROR_ALREADY_EXISTS) return false;

    const DWORD attributes = GetFileAttributesA(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    if (::mkdir(path.c_str(), 0755) == 0) return true;
    if (errno != EEXIST) return false;

    struct stat info;
    return ::stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
#endif
}

bool fileExists(const std::string& path) {
#if defined(_WIN32)
    const DWORD attributes = GetFileAttributesA(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
#else
    struct stat info;
    return ::stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode);
#endif
}

std::vector<std::string> listFiles(const std::string& dir) {
    std::vector<std::string> files;

#if defined(_WIN32)
    WIN32_FIND_DATAA data;
    HANDLE hFind = FindFirstFileA(joinPath(dir, "*").c_str(), &data);
    if (hFind == INVALID_HANDLE_VALUE) return files;

    do {
        const std::string fname(data.cFileName);
        if (fname == "." || fname == "..") continue;
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
        files.push_back(fname);
    } while (FindNextFileA(hFind, &data) != 0);

    FindClose(hFind);
#else
    DIR* directory = ::opendir(dir.c_str());
    if (directory == NULL) return files;

    struct dirent* entry;
    while ((entry = ::readdir(directory)) != NULL) {
        const std::string fname(entry->d_name);
        if (fname == "." || fname == "..") continue;

        struct stat info;
        const std::string fullPath = joinPath(dir, fname);
        if (::stat(fullPath.c_str(), &info) != 0 || S_ISDIR(info.st_mode))
            continue;
        files.push_back(fname);
    }
    ::closedir(directory);
#endif

    return files;
}

} // namespace platform

int a[5][5], b[5][5], lst[5][5], old[5][5];
bool overflg = false;

using Board = std::array<std::array<int, 4>, 4>;

struct HistoryEntry {
    Board board;
    int score;
};

const char kHistoryMagic[] = "HISTORY_V2";

std::vector<HistoryEntry> history;

int score = 0, maxscore = 0;
std::string name, scorePath, historyPath;

Board currentBoard() {
    Board board;
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            board[i][j] = a[i][j];
        }
    }
    return board;
}

void applyBoard(const Board& board) {
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            a[i][j] = board[i][j];
        }
    }
}

void applyHistoryEntry(const HistoryEntry& entry) {
    applyBoard(entry.board);
    score = entry.score;
}

bool readUsername() {
    while (!platform::interrupted() && !platform::inputClosed()) {
        std::cout << "username:\n" << std::flush;
        const std::string line = platform::readLine();
        if (platform::interrupted() || platform::inputClosed()) return false;

        const std::size_t first = line.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) continue;

        const std::size_t last = line.find_first_of(" \t\r\n", first);
        name = line.substr(first, last == std::string::npos ? std::string::npos
                                                            : last - first);
        return true;
    }
    return false;
}

const char* current_datetime() {
    static thread_local char buf[64];
    std::time_t now = std::time(nullptr);
    std::tm* lt = std::localtime(&now);
    if (!lt) {
        buf[0] = '\0';
        return buf;
    }
    if (std::strftime(buf, sizeof buf, "%Y-%m-%d_%H-%M-%S", lt) == 0) {
        buf[0] = '\0';
    }
    return buf;
}

int loadScore() {
    std::ifstream f(scorePath.c_str());
    int v = 0;
    if (f) f >> v;
    return v;
}

void saveScore(int v) {
    std::ofstream f(scorePath.c_str());
    if (f) f << v;
}

char c = 0;
bool hasinput = false;

void input() {
    if (!platform::keyAvailable()) return;

    const int key = platform::readKey();
    if (key < 0) return;

    const char keyChar = static_cast<char>(key);
    if (keyChar == 'w' || keyChar == 'a' || keyChar == 's' || keyChar == 'd' ||
        keyChar == 'z') {
        c = keyChar;
        hasinput = true;
    }
}

void run() {
    for (int j = 0; j < 4; j++) {
        for (int i = 0; i < 4; i++) {
            for (int k = i + 1; k < 4; k++) {
                if (a[i][j] == a[k][j]) {
                    a[k][j] = 0;
                    score += a[i][j];
                    a[i][j] *= 2;
                    break;
                }
                if (a[k][j]) break;
            }
            for (int k = i - 1; k >= 0; k--) {
                if (a[k][j] == 0) {
                    a[k][j] = a[k + 1][j];
                    a[k + 1][j] = 0;
                } else {
                    break;
                }
            }
        }
    }
}

template <typename T>
const T& randomElement(const std::vector<T>& v) {
    assert(!v.empty());
    static thread_local std::mt19937 gen{std::random_device{}()};
    std::uniform_int_distribution<std::size_t> dist(0, v.size() - 1);
    return v[dist(gen)];
}

std::vector<int> nw{2, 2, 2, 2, 2, 2, 2, 2, 2, 4};

void span() {
    std::vector<std::pair<int, int>> vec;
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            if (a[i][j] == 0) vec.push_back(std::make_pair(i, j));
        }
    }
    if (vec.empty()) return;

    const std::pair<int, int> pos = randomElement(vec);
    a[pos.first][pos.second] = randomElement(nw);
}

void saveHistory() {
    HistoryEntry entry;
    entry.board = currentBoard();
    entry.score = score;
    history.push_back(entry);

    std::ofstream historyFile(historyPath.c_str());
    if (!historyFile) return;
    historyFile << kHistoryMagic << '\n';
    historyFile << history.size() << '\n';
    for (std::size_t k = 0; k < history.size(); k++) {
        for (int i = 0; i < 4; i++) {
            for (int j = 0; j < 4; j++) {
                historyFile << history[k].board[i][j] << ' ';
            }
            historyFile << '\n';
        }
        historyFile << history[k].score << '\n';
        historyFile << '\n';
    }
}

bool loadHistory() {
    if (!platform::fileExists(historyPath)) return false;

    std::ifstream historyFile(historyPath.c_str());
    if (!historyFile) return false;

    std::string header;
    if (!(historyFile >> header)) return false;

    if (header == kHistoryMagic) {
        std::size_t loadedCount = 0;
        if (!(historyFile >> loadedCount)) return false;
        if (loadedCount == 0) return false;

        std::vector<HistoryEntry> loaded;
        for (std::size_t k = 0; k < loadedCount; k++) {
            HistoryEntry entry;
            for (int i = 0; i < 4; i++) {
                for (int j = 0; j < 4; j++) {
                    if (!(historyFile >> entry.board[i][j])) return false;
                }
            }
            if (!(historyFile >> entry.score)) return false;
            loaded.push_back(entry);
        }

        history.swap(loaded);
        applyHistoryEntry(history.back());
        return true;
    }

    // Old unversioned format: count, boards..., final score.
    std::istringstream countStream(header);
    std::size_t loadedCount = 0;
    if (!(countStream >> loadedCount)) return false;
    if (loadedCount == 0) return false;
    char extra = 0;
    if (countStream >> extra) return false;

    std::vector<Board> boards;
    for (std::size_t k = 0; k < loadedCount; k++) {
        Board board;
        for (int i = 0; i < 4; i++) {
            for (int j = 0; j < 4; j++) {
                if (!(historyFile >> board[i][j])) return false;
            }
        }
        boards.push_back(board);
    }

    int loadedScore = 0;
    if (!(historyFile >> loadedScore)) return false;

    std::vector<HistoryEntry> loaded;
    for (std::size_t k = 0; k < boards.size(); k++) {
        HistoryEntry entry;
        entry.board = boards[k];
        entry.score = loadedScore;
        loaded.push_back(entry);
    }

    history.swap(loaded);
    applyHistoryEntry(history.back());
    return true;
}

void turnB() {
    std::memcpy(b, a, sizeof(a));
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            a[i][j] = b[3 - i][j];
        }
    }
}

void turnR() {
    std::memcpy(b, a, sizeof(a));
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            a[i][j] = b[3 - j][i];
        }
    }
}

void turnL() {
    std::memcpy(b, a, sizeof(a));
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            a[i][j] = b[j][3 - i];
        }
    }
}

void calc() {
    if (!hasinput) return;
    hasinput = false;

    std::memcpy(old, a, sizeof(a));
    if (c == 'w') {
        run();
    }
    if (c == 's') {
        turnB();
        run();
        turnB();
    }
    if (c == 'a') {
        turnR();
        run();
        turnL();
    }
    if (c == 'd') {
        turnL();
        run();
        turnR();
    }

    if (std::memcmp(old, a, sizeof(a)) != 0) {
        span();
        saveHistory();
    }

    if (c == 'z' && history.size() > 1 && !overflg) {
        history.pop_back();
        applyHistoryEntry(history.back());
    }
}

void display() {
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            platform::gotoxy(i * 2 + 3, j * 5 + 3);
            std::cout << "    ";
            if (lst[i][j] != a[i][j]) {
                lst[i][j] = a[i][j];
            }
            platform::gotoxy(i * 2 + 3, j * 5 + 3);
            if (a[i][j] != 0) std::cout << a[i][j];
            if (a[i][j] == 0) std::cout << "    ";
        }
    }

    platform::gotoxy(0, 0);
    if (score > maxscore) {
        maxscore = score;
        saveScore(maxscore);
    }
    std::cout << "maxscore: " << maxscore << "\nscore: " << score << std::flush;
}

bool inmap(int x, int y) {
    if (x > 3 || x < 0 || y > 3 || y < 0) return false;
    return true;
}

int dx[] = {0, 0, 1, -1};
int dy[] = {-1, 1, 0, 0};

bool isover() {
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            if (a[i][j] == 0) return false;
            for (int k = 0; k < 4; k++) {
                const int nx = i + dx[k];
                const int ny = j + dy[k];
                if (inmap(nx, ny)) {
                    if (a[nx][ny] == a[i][j]) return false;
                }
            }
        }
    }
    overflg = true;
    return true;
}

std::pair<std::string, double> findMaxScore(const std::string& dir = "scores") {
    const std::string suffix = ".score";
    double maxVal = -std::numeric_limits<double>::infinity();
    std::string bestName;
    bool found = false;

    const std::vector<std::string> files = platform::listFiles(dir);
    for (std::size_t index = 0; index < files.size(); ++index) {
        const std::string& fname = files[index];
        if (fname.size() <= suffix.size() ||
            fname.compare(fname.size() - suffix.size(), suffix.size(),
                          suffix) != 0) {
            continue;
        }

        const std::string fullPath = platform::joinPath(dir, fname);
        std::ifstream in(fullPath.c_str());
        if (!in) continue;

        double val = 0.0;
        if (!(in >> val)) continue;

        if (!found || val > maxVal) {
            maxVal = val;
            bestName = fname.substr(0, fname.size() - suffix.size());
            found = true;
        }
    }

    if (!found) return std::make_pair(std::string(), maxVal);
    return std::make_pair(bestName, maxVal);
}

bool archiveHistory() {
    if (!platform::fileExists(historyPath)) return false;

    if (!platform::createDirectory("records")) return false;
    const std::string userRecordDir = platform::joinPath("records", name);
    if (!platform::createDirectory(userRecordDir)) return false;

    std::string timestamp = current_datetime();
    if (timestamp.empty()) timestamp = "unknown";

    std::string recordName = timestamp + ".record";
    std::string recordPath = platform::joinPath(userRecordDir, recordName);
    int suffix = 1;
    while (platform::fileExists(recordPath)) {
        recordName = timestamp + "_" + std::to_string(suffix) + ".record";
        recordPath = platform::joinPath(userRecordDir, recordName);
        suffix++;
    }

    return std::rename(historyPath.c_str(), recordPath.c_str()) == 0;
}

void over() {
    saveScore(maxscore);
    archiveHistory();

    platform::gotoxy(10, 10);
    std::cout << "Game Over";

    const std::pair<std::string, double> res = findMaxScore();
    platform::gotoxy(11, 0);
    std::cout << res.first << ' ' << res.second << std::flush;
}

bool init() {
    platform::setConsoleSize(24, 12);
    platform::setConsoleFont(24);
    platform::clearScreen();
    platform::setCursorVisible(false);

    if (!platform::createDirectory("scores")) {
        std::cout << "Failed to create the 'scores' directory." << std::flush;
        return false;
    }
    if (!platform::createDirectory("histories")) {
        std::cout << "Failed to create the 'histories' directory."
                  << std::flush;
        return false;
    }

    if (!readUsername()) {
        if (!platform::interrupted()) {
            std::cout << "Failed to read username.\n" << std::flush;
        }
        return false;
    }

    scorePath = platform::joinPath("scores", name + ".score");
    historyPath = platform::joinPath("histories", name + ".history");

    maxscore = loadScore();
    if (!loadHistory()) {
        span();
        saveHistory();
    }

    platform::clearScreen();
    return true;
}

int main() {
    platform::installSignalHandlers();

    struct TerminalGuard {
        ~TerminalGuard() {
            platform::shutdownTerminal();
        }
    } guard;
    (void)guard;

    if (!init()) {
        if (!platform::interrupted()) {
            platform::setCursorVisible(true);
            std::cout << "\nPress Enter to exit..." << std::flush;
            platform::waitForEnter();
        }
        return 1;
    }
    if (platform::interrupted()) return 0;

    platform::enableRawInput();

    bool gameOver = false;
    while (!platform::interrupted() && !platform::inputClosed()) {
        input();
        calc();
        display();

        if (isover()) {
            over();
            gameOver = true;
            break;
        }
        platform::sleepMs(10);
    }

    if (gameOver && !platform::interrupted()) {
        platform::setCursorVisible(true);
        std::cout << "\nPress Enter to exit..." << std::flush;
        platform::waitForEnter();
    }

    return 0;
}
