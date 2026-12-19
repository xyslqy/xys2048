// 2048 for Windows and Linux, C++14.
//
// Controls: w/a/s/d or arrow keys move, z undo, q save and exit, Ctrl+C exit.
//
// Linux / MinGW:
//   g++ -std=c++14 -O2 -Wall -Wextra main.cpp -o 2048
// MSVC:
//   cl /std:c++14 /EHsc main.cpp

#include <algorithm>
#include <array>
#include <cassert>
#include <cerrno>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <istream>
#include <ostream>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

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

// Platform-specific terminal, input, and filesystem helpers.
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

bool g_colorAttributesCaptured = false;
WORD g_defaultAttributes = 0;

WORD defaultConsoleAttributes() {
    if (!g_colorAttributesCaptured) {
        g_defaultAttributes =
            FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
        const HANDLE h = stdOutputHandle();
        if (h != NULL) {
            CONSOLE_SCREEN_BUFFER_INFO info;
            if (GetConsoleScreenBufferInfo(h, &info)) {
                g_defaultAttributes = info.wAttributes;
            }
        }
        g_colorAttributesCaptured = true;
    }
    return g_defaultAttributes;
}

void setColor(int color) {
    std::cout.flush();
    const HANDLE h = stdOutputHandle();
    if (h == NULL) return;

    WORD attribute = 0;
    if ((color & 1) != 0) attribute |= FOREGROUND_RED;
    if ((color & 2) != 0) attribute |= FOREGROUND_GREEN;
    if ((color & 4) != 0) attribute |= FOREGROUND_BLUE;
    if ((color & 8) != 0) attribute |= FOREGROUND_INTENSITY;

    const WORD base = defaultConsoleAttributes();
    SetConsoleTextAttribute(h, static_cast<WORD>((base & 0xF0) | attribute));
}

void resetColor() {
    std::cout.flush();
    const HANDLE h = stdOutputHandle();
    if (h == NULL) return;
    SetConsoleTextAttribute(h, defaultConsoleAttributes());
}

void enableRawInput() {}
void disableRawInput() {}

bool keyAvailable() {
    return _kbhit() != 0;
}

int readKey() {
    const int key = _getch();
    if (key != 0 && key != 0xE0) return key;

    switch (_getch()) {
    case 72:
        return 'w';
    case 80:
        return 's';
    case 75:
        return 'a';
    case 77:
        return 'd';
    default:
        return 0;
    }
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

void setColor(int color) {
    const int c = color & 15;
    const int code = c < 8 ? 30 + c : 90 + (c - 8);
    std::cout << "\x1b[" << code << 'm';
}

void resetColor() {
    std::cout << "\x1b[0m";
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

bool readByteWithTimeout(unsigned char& ch, int timeoutMs) {
    if (g_inputClosed) return false;

    struct pollfd pfd;
    pfd.fd = STDIN_FILENO;
    pfd.events = POLLIN;
    pfd.revents = 0;
    const int rc = ::poll(&pfd, 1, timeoutMs);
    if (rc <= 0) return false;
    if ((pfd.revents & POLLIN) == 0) {
        if ((pfd.revents & POLLHUP) != 0) g_inputClosed = true;
        return false;
    }

    const ssize_t n = ::read(STDIN_FILENO, &ch, 1);
    if (n == 1) return true;
    if (n == 0) g_inputClosed = true;
    return false;
}

int readKey() {
    unsigned char ch = 0;
    const ssize_t n = ::read(STDIN_FILENO, &ch, 1);
    if (n != 1) {
        if (n == 0) g_inputClosed = true;
        return -1;
    }
    if (ch != 0x1b) return static_cast<int>(ch);

    unsigned char next = 0;
    if (!readByteWithTimeout(next, 30)) return 0;
    if (next != '[' && next != 'O') return static_cast<int>(next);

    for (int i = 0; i < 16; ++i) {
        unsigned char code = 0;
        if (!readByteWithTimeout(code, 30)) return 0;
        if (code >= 0x40 && code <= 0x7E) {
            switch (code) {
            case 'A':
                return 'w';
            case 'B':
                return 's';
            case 'C':
                return 'd';
            case 'D':
                return 'a';
            default:
                return 0;
            }
        }
    }
    return 0;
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
    resetColor();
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

namespace {

constexpr int kBoardSize = 4;
constexpr int kConsoleWidth = 24;
constexpr int kConsoleHeight = 14;
constexpr int kStatusWidth = kConsoleWidth - 1;
constexpr int kBoardTop = 4;
constexpr int kBoardLeft = 3;
constexpr int kRowSpacing = 2;
constexpr int kColumnSpacing = 5;
constexpr int kTileWidth = 4;
constexpr int kGameOverRow = kConsoleHeight - 2;
constexpr int kTickMs = 10;

using Board = std::array<std::array<int, kBoardSize>, kBoardSize>;

struct HistoryEntry {
    Board board;
    int score;
};

struct RecordInfo {
    std::string fileName;
    int finalScore;
    bool valid;
};

enum class Direction { Up, Down, Left, Right };

struct Cell {
    int row;
    int col;
};

const char kHistoryMagic[] = "HISTORY_V2";
const char kHistoryMagicV3[] = "HISTORY_V3";
const char kHistoryMagicV4[] = "HISTORY_V4";
const char kScoreDirectory[] = "scores";
const char kHistoryDirectory[] = "histories";
const char kRecordDirectory[] = "records";
const char kRecordSuffix[] = ".record";
constexpr std::size_t kRecordsPerPage = 4;
constexpr std::size_t kLeaderboardPageSize = 8;
const std::vector<int> kNewTileValues{2, 2, 2, 2, 2, 2, 2, 2, 2, 4};

Board board{};
int score = 0;
int maxScore = 0;
int showPosition = 0;
std::string username;
std::string scorePath;
std::string historyPath;
// Every saved state, from the initial board to the current move.
std::vector<HistoryEntry> history;
bool historyAppendable = false;
bool historySaveFailed = false;
bool maxScoreSaveFailed = false;
unsigned int gameSeed = 0;
std::mt19937 rng;

template <typename T>
const T& randomElement(const std::vector<T>& values) {
    assert(!values.empty());
    std::uniform_int_distribution<std::size_t> distribution(0,
                                                            values.size() - 1);
    return values[distribution(rng)];
}

unsigned int makeRandomSeed() {
    std::random_device device;
    return static_cast<unsigned int>(device());
}

std::string currentDateTime() {
    const std::time_t now = std::time(nullptr);
    const std::tm* local = std::localtime(&now);
    if (local == nullptr) return "unknown";

    char buffer[32];
    if (std::strftime(buffer, sizeof(buffer), "%Y-%m-%d_%H-%M-%S", local) ==
        0) {
        return "unknown";
    }
    return std::string(buffer);
}

// Persistence

bool readBoard(std::istream& in, Board& target) {
    for (int row = 0; row < kBoardSize; ++row) {
        for (int col = 0; col < kBoardSize; ++col) {
            if (!(in >> target[row][col])) return false;
        }
    }
    return true;
}

void writeBoard(std::ostream& out, const Board& source) {
    for (int row = 0; row < kBoardSize; ++row) {
        for (int col = 0; col < kBoardSize; ++col) {
            out << source[row][col] << ' ';
        }
        out << '\n';
    }
}

bool parseCount(const std::string& text, std::size_t& count) {
    std::istringstream in(text);
    if (!(in >> count) || count == 0) return false;
    char extra = 0;
    return !(in >> extra);
}

bool readAppendHistoryEntries(std::istream& in,
                              std::vector<HistoryEntry>& loaded) {
    while (true) {
        int first = 0;
        if (!(in >> first)) {
            if (in.eof()) break;
            return false;
        }

        HistoryEntry entry{};
        entry.board[0][0] = first;
        bool ok = true;
        for (int row = 0; row < kBoardSize && ok; ++row) {
            for (int col = 0; col < kBoardSize; ++col) {
                if (row == 0 && col == 0) continue;
                if (!(in >> entry.board[row][col])) {
                    ok = false;
                    break;
                }
            }
        }
        if (!ok || !(in >> entry.score)) return false;
        loaded.push_back(entry);
    }
    return !loaded.empty();
}

bool readHistoryEntries(std::istream& in, const std::string& header,
                        std::vector<HistoryEntry>& loaded,
                        unsigned int* seedOut = nullptr) {
    if (header == kHistoryMagic) {
        std::size_t count = 0;
        if (!(in >> count) || count == 0) return false;

        for (std::size_t index = 0; index < count; ++index) {
            HistoryEntry entry;
            if (!readBoard(in, entry.board)) return false;
            if (!(in >> entry.score)) return false;
            loaded.push_back(entry);
        }
        return true;
    }

    if (header == kHistoryMagicV3) {
        return readAppendHistoryEntries(in, loaded);
    }

    if (header == kHistoryMagicV4) {
        unsigned int seed = 0;
        if (!(in >> seed)) return false;
        if (seedOut != nullptr) *seedOut = seed;
        return readAppendHistoryEntries(in, loaded);
    }

    // Legacy unversioned format: count, boards..., final score.
    std::size_t count = 0;
    if (!parseCount(header, count)) return false;

    std::vector<Board> boards;
    for (std::size_t index = 0; index < count; ++index) {
        Board savedBoard;
        if (!readBoard(in, savedBoard)) return false;
        boards.push_back(savedBoard);
    }

    int finalScore = 0;
    if (!(in >> finalScore)) return false;

    for (std::size_t index = 0; index < boards.size(); ++index) {
        HistoryEntry entry;
        entry.board = boards[index];
        entry.score = finalScore;
        loaded.push_back(entry);
    }
    return true;
}

bool readRecord(const std::string& path, std::vector<HistoryEntry>& loaded) {
    std::ifstream in(path.c_str());
    if (!in) return false;

    std::string header;
    if (!(in >> header)) return false;
    return readHistoryEntries(in, header, loaded) && !loaded.empty();
}

bool loadHistory(const std::string& path = historyPath) {
    if (!platform::fileExists(path)) return false;

    std::ifstream in(path.c_str());
    if (!in) return false;

    std::string header;
    if (!(in >> header)) return false;

    std::vector<HistoryEntry> loaded;
    unsigned int loadedSeed = 0;
    if (!readHistoryEntries(in, header, loaded, &loadedSeed)) return false;

    history.swap(loaded);
    board = history.back().board;
    score = history.back().score;
    if (header == kHistoryMagicV4) {
        gameSeed = loadedSeed;
        historyAppendable = true;
    } else {
        gameSeed = makeRandomSeed();
        historyAppendable = false;
    }
    rng.seed(gameSeed);
    return true;
}

void writeEntry(std::ostream& out, const HistoryEntry& entry) {
    writeBoard(out, entry.board);
    out << entry.score << '\n';
    out << '\n';
}

bool writeHistory() {
    std::ofstream out(historyPath.c_str());
    if (!out) return false;
    out << kHistoryMagicV4 << '\n';
    out << gameSeed << '\n';
    for (const HistoryEntry& entry : history) {
        writeEntry(out, entry);
    }
    out.flush();
    return out.good();
}

bool appendHistoryEntry() {
    std::ofstream out(historyPath.c_str(), std::ios::app);
    if (!out) return false;
    writeEntry(out, history.back());
    out.flush();
    return out.good();
}

bool saveHistory() {
    history.push_back(HistoryEntry{board, score});
    bool ok = false;
    if (historyAppendable && platform::fileExists(historyPath)) {
        ok = appendHistoryEntry();
    } else {
        ok = writeHistory();
        if (ok) historyAppendable = true;
    }
    if (!ok) historyAppendable = false;
    return ok;
}

int loadMaxScore() {
    std::ifstream in(scorePath.c_str());
    int value = 0;
    if (in) in >> value;
    return value;
}

bool saveMaxScore(int value) {
    std::ofstream out(scorePath.c_str());
    if (!out) return false;
    out << value;
    out.flush();
    return out.good();
}

bool ensureDirectory(const std::string& path) {
    if (platform::createDirectory(path)) return true;

    std::cout << "Failed to create the '" << path << "' directory."
              << std::flush;
    return false;
}

bool isValidUsername(const std::string& name) {
    if (name.empty()) return false;
    for (char ch : name) {
        const bool letter =
            (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
        const bool digit = ch >= '0' && ch <= '9';
        if (!letter && !digit && ch != '_' && ch != '-') return false;
    }
    return true;
}

bool readUsername() {
    while (!platform::interrupted() && !platform::inputClosed()) {
        std::cout << "username:\n" << std::flush;
        const std::string line = platform::readLine();
        if (platform::interrupted() || platform::inputClosed()) return false;

        const std::size_t first = line.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) continue;

        const std::size_t last = line.find_first_of(" \t\r\n", first);
        const std::string name =
            line.substr(first, last == std::string::npos ? std::string::npos
                                                         : last - first);
        if (!isValidUsername(name)) {
            std::cout << "Invalid username.\nUse A-Z a-z 0-9 _ -\n"
                      << std::flush;
            continue;
        }
        username = name;
        return true;
    }
    return false;
}

std::vector<std::pair<std::string, int>> loadScoreboard() {
    const std::string suffix = ".score";
    std::vector<std::pair<std::string, int>> scores;

    const std::vector<std::string> files = platform::listFiles(kScoreDirectory);
    for (const std::string& fileName : files) {
        if (fileName.size() <= suffix.size() ||
            fileName.compare(fileName.size() - suffix.size(), suffix.size(),
                             suffix) != 0) {
            continue;
        }

        const std::string fullPath =
            platform::joinPath(kScoreDirectory, fileName);
        std::ifstream in(fullPath.c_str());
        if (!in) continue;

        int value = 0;
        if (!(in >> value)) continue;

        scores.push_back(std::make_pair(
            fileName.substr(0, fileName.size() - suffix.size()), value));
    }

    std::sort(scores.begin(), scores.end(),
              [](const std::pair<std::string, int>& left,
                 const std::pair<std::string, int>& right) {
                  if (left.second != right.second) {
                      return left.second > right.second;
                  }
                  return left.first < right.first;
              });
    return scores;
}

bool archiveHistory() {
    if (!platform::fileExists(historyPath)) return false;
    if (!platform::createDirectory(kRecordDirectory)) return false;

    const std::string recordDirectory =
        platform::joinPath(kRecordDirectory, username);
    if (!platform::createDirectory(recordDirectory)) return false;

    const std::string timestamp = currentDateTime();
    std::string recordName = timestamp + ".record";
    std::string recordPath = platform::joinPath(recordDirectory, recordName);

    int suffix = 1;
    while (platform::fileExists(recordPath)) {
        recordName = timestamp + "_" + std::to_string(suffix) + ".record";
        recordPath = platform::joinPath(recordDirectory, recordName);
        ++suffix;
    }

    return std::rename(historyPath.c_str(), recordPath.c_str()) == 0;
}

// Game mechanics

unsigned int boardSeed() {
    unsigned int hash = 2166136261u;
    hash = (hash ^ gameSeed) * 16777619u;
    for (int row = 0; row < kBoardSize; ++row) {
        for (int col = 0; col < kBoardSize; ++col) {
            hash =
                (hash ^ static_cast<unsigned int>(board[row][col])) * 16777619u;
        }
    }
    hash = (hash ^ static_cast<unsigned int>(score)) * 16777619u;
    return hash;
}

void spawnTile() {
    std::vector<std::pair<int, int>> emptyCells;
    emptyCells.reserve(kBoardSize * kBoardSize);
    for (int row = 0; row < kBoardSize; ++row) {
        for (int col = 0; col < kBoardSize; ++col) {
            if (board[row][col] == 0) {
                emptyCells.push_back(std::make_pair(row, col));
            }
        }
    }
    if (emptyCells.empty()) return;

    const std::pair<int, int> position = randomElement(emptyCells);
    board[position.first][position.second] = randomElement(kNewTileValues);
}

Cell cellFor(Direction direction, int lineIndex, int position) {
    switch (direction) {
    case Direction::Up:
        return Cell{position, lineIndex};
    case Direction::Down:
        return Cell{kBoardSize - 1 - position, lineIndex};
    case Direction::Left:
        return Cell{lineIndex, position};
    case Direction::Right:
        return Cell{lineIndex, kBoardSize - 1 - position};
    }
    return Cell{0, 0};
}

int slideLine(std::array<int, kBoardSize>& line) {
    std::array<int, kBoardSize> compact{};
    int count = 0;
    for (int value : line) {
        if (value != 0) compact[count++] = value;
    }

    std::array<int, kBoardSize> merged{};
    int writeIndex = 0;
    int gained = 0;
    for (int readIndex = 0; readIndex < count;) {
        if (readIndex + 1 < count &&
            compact[readIndex] == compact[readIndex + 1]) {
            const int value = compact[readIndex] * 2;
            merged[writeIndex++] = value;
            gained += value;
            readIndex += 2;
        } else {
            merged[writeIndex++] = compact[readIndex];
            ++readIndex;
        }
    }
    line = merged;
    return gained;
}

void moveBoard(Direction direction) {
    for (int lineIndex = 0; lineIndex < kBoardSize; ++lineIndex) {
        std::array<int, kBoardSize> line{};
        for (int position = 0; position < kBoardSize; ++position) {
            const Cell cell = cellFor(direction, lineIndex, position);
            line[position] = board[cell.row][cell.col];
        }

        score += slideLine(line);

        for (int position = 0; position < kBoardSize; ++position) {
            const Cell cell = cellFor(direction, lineIndex, position);
            board[cell.row][cell.col] = line[position];
        }
    }
}

bool undoMove() {
    if (history.size() <= 1) return true;

    history.pop_back();
    const HistoryEntry& previous = history.back();
    board = previous.board;
    score = previous.score;
    const bool ok = writeHistory();
    historyAppendable = ok;
    return ok;
}

bool directionFromKey(char key, Direction& direction) {
    switch (key) {
    case 'w':
        direction = Direction::Up;
        return true;
    case 's':
        direction = Direction::Down;
        return true;
    case 'a':
        direction = Direction::Left;
        return true;
    case 'd':
        direction = Direction::Right;
        return true;
    default:
        return false;
    }
}

void handleKey(char key) {
    if (key == 'z') {
        historySaveFailed = !undoMove();
        return;
    }

    Direction direction = Direction::Up;
    if (!directionFromKey(key, direction)) return;

    const Board previous = board;
    moveBoard(direction);
    if (board == previous) return;

    rng.seed(boardSeed());
    spawnTile();
    historySaveFailed = !saveHistory();
}

void handleKeyRecord(char key) {
    if (key == 'a') {
        showPosition = std::max(0, showPosition - 1);
    } else if (key == 'd') {
        showPosition = std::min((int)history.size() - 1, showPosition + 1);
    }
}

char pollGameKey() {
    if (!platform::keyAvailable()) return '\0';

    const int key = platform::readKey();
    if (key < 0) return '\0';

    const char ch = static_cast<char>(key);
    if (ch == 'w' || ch == 'a' || ch == 's' || ch == 'd' || ch == 'z' ||
        ch == 'q') {
        return ch;
    }
    return '\0';
}

char pollRecordKey() {
    if (!platform::keyAvailable()) return '\0';

    const int key = platform::readKey();
    if (key < 0) return '\0';

    const char ch = static_cast<char>(key);
    if (ch == 'q' || ch == 'a' || ch == 'd') {
        return ch;
    }
    return '\0';
}

bool isGameOver() {
    for (int row = 0; row < kBoardSize; ++row) {
        for (int col = 0; col < kBoardSize; ++col) {
            if (board[row][col] == 0) return false;
            if (col + 1 < kBoardSize &&
                board[row][col] == board[row][col + 1]) {
                return false;
            }
            if (row + 1 < kBoardSize &&
                board[row][col] == board[row + 1][col]) {
                return false;
            }
        }
    }
    return true;
}

// Display

void writePadded(const std::string& text, std::size_t width) {
    std::cout << text;
    for (std::size_t index = text.size(); index < width; ++index) {
        std::cout << ' ';
    }
}

int tileColor(int value) {
    switch (value) {
    case 2:
        return 7;
    case 4:
        return 11;
    case 8:
        return 9;
    case 16:
        return 13;
    case 32:
        return 12;
    case 64:
        return 14;
    case 128:
        return 10;
    case 256:
        return 3;
    case 512:
        return 1;
    case 1024:
        return 5;
    case 2048:
        return 2;
    default:
        return 15;
    }
}

void writeTile(int value) {
    if (value == 0) {
        writePadded("", kTileWidth);
        return;
    }
    platform::setColor(tileColor(value));
    writePadded(std::to_string(value), kTileWidth);
    platform::resetColor();
}

void drawBorder() {
    const int left = kBoardLeft - 1;
    const int right =
        kBoardLeft + (kBoardSize - 1) * kColumnSpacing + kTileWidth;
    const int top = kBoardTop - 1;
    const int bottom = kBoardTop + (kBoardSize - 1) * kRowSpacing + 1;

    platform::setColor(15);

    platform::gotoxy(top, left);
    std::cout << '+';
    for (int col = left + 1; col < right; ++col)
        std::cout << '-';
    std::cout << '+';

    for (int row = top + 1; row < bottom; ++row) {
        platform::gotoxy(row, left);
        std::cout << '|';
        platform::gotoxy(row, right);
        std::cout << '|';
    }

    platform::gotoxy(bottom, left);
    std::cout << '+';
    for (int col = left + 1; col < right; ++col)
        std::cout << '-';
    std::cout << '+';

    platform::resetColor();
    std::cout << std::flush;
}

void display() {
    for (int row = 0; row < kBoardSize; ++row) {
        for (int col = 0; col < kBoardSize; ++col) {
            platform::gotoxy(kBoardTop + row * kRowSpacing,
                             kBoardLeft + col * kColumnSpacing);
            writeTile(board[row][col]);
        }
    }

    platform::gotoxy(0, 0);
    if (score > maxScore) {
        maxScore = score;
        maxScoreSaveFailed = !saveMaxScore(maxScore);
    }
    writePadded("maxscore: " + std::to_string(maxScore), kStatusWidth);
    std::cout << '\n';
    writePadded("score: " + std::to_string(score), kStatusWidth);

    std::string notice;
    if (historySaveFailed) {
        notice = "Save history failed.";
    } else if (maxScoreSaveFailed) {
        notice = "Save score failed.";
    }
    platform::gotoxy(2, 0);
    writePadded(notice, kStatusWidth);

    platform::gotoxy(kConsoleHeight - 2, 0);
    writePadded("w/a/s/d:move z:undo", kStatusWidth);
    platform::gotoxy(kConsoleHeight - 1, 0);
    writePadded("q:save & exit", kStatusWidth);
    std::cout << std::flush;
}

void displayRecord() {
    for (int row = 0; row < kBoardSize; ++row) {
        for (int col = 0; col < kBoardSize; ++col) {
            platform::gotoxy(kBoardTop + row * kRowSpacing,
                             kBoardLeft + col * kColumnSpacing);
            writeTile(history[showPosition].board[row][col]);
        }
    }
    platform::gotoxy(0, 0);
    writePadded("score: " + std::to_string(history[showPosition].score),
                kStatusWidth);
    platform::gotoxy(1, 0);
    writePadded("steps: " + std::to_string(showPosition + 1) + "/" +
                    std::to_string(history.size()),
                kStatusWidth);

    platform::gotoxy(kConsoleHeight - 2, 0);
    writePadded("a:previous d:next", kStatusWidth);
    platform::gotoxy(kConsoleHeight - 1, 0);
    writePadded("q:quit", kStatusWidth);
    std::cout << std::flush;
}

// Game over and initialization

void showGameOver() {
    maxScoreSaveFailed = !saveMaxScore(maxScore);
    const bool archived = archiveHistory();

    platform::gotoxy(kGameOverRow, 0);
    writePadded("Game Over  Enter:menu", kStatusWidth);
    platform::gotoxy(kConsoleHeight - 1, 0);
    writePadded("", kStatusWidth);

    std::string notice;
    if (!archived) {
        notice = "Archive failed.";
    } else if (historySaveFailed) {
        notice = "Save history failed.";
    } else if (maxScoreSaveFailed) {
        notice = "Save score failed.";
    }
    platform::gotoxy(2, 0);
    writePadded(notice, kStatusWidth);
    std::cout << std::flush;
}

bool initializeUserInformation() {
    if (!readUsername()) {
        if (!platform::interrupted()) {
            std::cout << "Failed to read username.\n" << std::flush;
        }
        return false;
    }

    scorePath = platform::joinPath(kScoreDirectory, username + ".score");
    historyPath = platform::joinPath(kHistoryDirectory, username + ".history");

    return true;
}

bool initializeWindow() {
    platform::setConsoleSize(kConsoleWidth, kConsoleHeight);
    platform::setConsoleFont(24);
    platform::clearScreen();

    if (!ensureDirectory(kScoreDirectory) ||
        !ensureDirectory(kHistoryDirectory)) {
        return false;
    }

    return true;
}

bool initializeGame() {
    maxScore = loadMaxScore();
    historySaveFailed = false;
    maxScoreSaveFailed = false;
    if (!loadHistory()) {
        gameSeed = makeRandomSeed();
        rng.seed(gameSeed);
        history.clear();
        board = Board{};
        score = 0;
        historyAppendable = false;
        spawnTile();
        spawnTile();
        historySaveFailed = !saveHistory();
    }

    platform::clearScreen();
    drawBorder();
    return true;
}

void drawRecordMenu(const std::vector<RecordInfo>& records,
                    std::size_t selected, const std::string& message) {
    const std::size_t pageCount =
        (records.size() + kRecordsPerPage - 1) / kRecordsPerPage;
    const std::size_t page = selected / kRecordsPerPage;
    const std::string suffix = kRecordSuffix;

    platform::clearScreen();

    platform::gotoxy(0, 0);
    const std::string header = "Select record " + std::to_string(page + 1) +
                               '/' + std::to_string(pageCount);
    writePadded(header, kStatusWidth);

    for (std::size_t row = 0; row < kRecordsPerPage; ++row) {
        const std::size_t index = page * kRecordsPerPage + row;
        std::string nameLine;
        std::string scoreLine;
        if (index < records.size()) {
            const RecordInfo& record = records[index];
            const std::string stem = record.fileName.substr(
                0, record.fileName.size() - suffix.size());
            nameLine = (index == selected ? "> " : "  ") + stem;
            if (record.valid) {
                scoreLine = "    final: " + std::to_string(record.finalScore);
            } else {
                scoreLine = "  invalid record";
            }
        }
        const bool isSelected = index < records.size() && index == selected;
        if (isSelected) platform::setColor(11);
        platform::gotoxy(1 + static_cast<int>(row) * 2, 0);
        writePadded(nameLine.substr(0, kStatusWidth), kStatusWidth);
        platform::gotoxy(2 + static_cast<int>(row) * 2, 0);
        writePadded(scoreLine.substr(0, kStatusWidth), kStatusWidth);
        if (isSelected) platform::resetColor();
    }

    platform::gotoxy(kConsoleHeight - 3, 0);
    writePadded("w/s:select a/d:page", kStatusWidth);
    platform::gotoxy(kConsoleHeight - 2, 0);
    writePadded("enter:load q:back", kStatusWidth);
    platform::gotoxy(kConsoleHeight - 1, 0);
    writePadded(message.substr(0, kStatusWidth), kStatusWidth);
    std::cout << std::flush;
}

bool initializeRecord() {
    const std::string recordDirectory =
        platform::joinPath(kRecordDirectory, username);
    const std::string suffix = kRecordSuffix;

    const std::vector<std::string> files = platform::listFiles(recordDirectory);
    std::vector<std::string> fileNames;
    for (const std::string& fileName : files) {
        if (fileName.size() <= suffix.size() ||
            fileName.compare(fileName.size() - suffix.size(), suffix.size(),
                             suffix) != 0) {
            continue;
        }
        fileNames.push_back(fileName);
    }
    std::sort(fileNames.rbegin(), fileNames.rend());

    std::vector<RecordInfo> records;
    records.reserve(fileNames.size());
    for (const std::string& fileName : fileNames) {
        RecordInfo record;
        record.fileName = fileName;
        record.finalScore = 0;
        record.valid = false;

        std::vector<HistoryEntry> loaded;
        const std::string recordPath =
            platform::joinPath(recordDirectory, fileName);
        if (readRecord(recordPath, loaded)) {
            record.finalScore = loaded.back().score;
            record.valid = true;
        }
        records.push_back(record);
    }

    platform::enableRawInput();

    if (records.empty()) {
        platform::clearScreen();
        platform::setCursorVisible(true);
        platform::gotoxy(0, 0);
        std::cout << "No records found.\nPress Enter to return menu..."
                  << std::flush;
        platform::waitForEnter();
        return false;
    }

    std::size_t selected = 0;
    std::string message;
    drawRecordMenu(records, selected, message);

    while (!platform::interrupted() && !platform::inputClosed()) {
        if (!platform::keyAvailable()) {
            platform::sleepMs(kTickMs);
            continue;
        }

        const int key = platform::readKey();
        if (key < 0) break;

        const char ch = static_cast<char>(key);
        if (ch == 'w' || ch == 's' || ch == 'a' || ch == 'd') {
            message.clear();
            const std::size_t pageCount =
                (records.size() + kRecordsPerPage - 1) / kRecordsPerPage;
            const std::size_t page = selected / kRecordsPerPage;
            if (ch == 'w' && selected > 0) {
                --selected;
            } else if (ch == 's' && selected + 1 < records.size()) {
                ++selected;
            } else if (ch == 'a' && page > 0) {
                selected = (page - 1) * kRecordsPerPage;
            } else if (ch == 'd' && page + 1 < pageCount) {
                selected = (page + 1) * kRecordsPerPage;
            }
            drawRecordMenu(records, selected, message);
        } else if (ch == '\n' || ch == '\r') {
            const std::string recordPath =
                platform::joinPath(recordDirectory, records[selected].fileName);
            std::vector<HistoryEntry> loaded;
            if (readRecord(recordPath, loaded)) {
                history.swap(loaded);
                return true;
            }
            message = "Failed to load record.";
            drawRecordMenu(records, selected, message);
        } else if (ch == 'q') {
            return false;
        }
    }

    return false;
}

void drawLeaderboard(const std::vector<std::pair<std::string, int>>& scores,
                     std::size_t page) {
    const std::size_t pageCount =
        (scores.size() + kLeaderboardPageSize - 1) / kLeaderboardPageSize;

    platform::clearScreen();
    platform::gotoxy(0, 0);
    const std::string header = "Leaderboard " + std::to_string(page + 1) + '/' +
                               std::to_string(pageCount);
    writePadded(header, kStatusWidth);

    for (std::size_t row = 0; row < kLeaderboardPageSize; ++row) {
        platform::gotoxy(1 + static_cast<int>(row), 0);
        const std::size_t index = page * kLeaderboardPageSize + row;
        std::string line;
        if (index < scores.size()) {
            const std::string& name = scores[index].first;
            const std::string scoreText = std::to_string(scores[index].second);
            const std::string prefix = std::to_string(index + 1) + ". ";

            std::size_t room = 0;
            if (kStatusWidth > prefix.size() + scoreText.size()) {
                room = static_cast<std::size_t>(kStatusWidth) - prefix.size() -
                       scoreText.size();
            }
            line = prefix + name.substr(0, room);
            if (line.size() + scoreText.size() <
                static_cast<std::size_t>(kStatusWidth)) {
                line.append(static_cast<std::size_t>(kStatusWidth) -
                                line.size() - scoreText.size(),
                            ' ');
            }
            line += scoreText;
        }
        writePadded(line.substr(0, kStatusWidth), kStatusWidth);
    }

    platform::gotoxy(1 + static_cast<int>(kLeaderboardPageSize), 0);
    writePadded("a:previous d:next", kStatusWidth);
    platform::gotoxy(2 + static_cast<int>(kLeaderboardPageSize), 0);
    writePadded("q:back", kStatusWidth);
    platform::gotoxy(3 + static_cast<int>(kLeaderboardPageSize), 0);
    writePadded("", kStatusWidth);
    std::cout << std::flush;
}

void showLeaderboard() {
    platform::enableRawInput();
    const std::vector<std::pair<std::string, int>> scores = loadScoreboard();

    if (scores.empty()) {
        platform::clearScreen();
        platform::setCursorVisible(true);
        platform::gotoxy(0, 0);
        std::cout << "No scores found.\nPress Enter to return menu..."
                  << std::flush;
        platform::waitForEnter();
        return;
    }

    const std::size_t pageCount =
        (scores.size() + kLeaderboardPageSize - 1) / kLeaderboardPageSize;
    std::size_t page = 0;
    drawLeaderboard(scores, page);

    while (!platform::interrupted() && !platform::inputClosed()) {
        if (!platform::keyAvailable()) {
            platform::sleepMs(kTickMs);
            continue;
        }

        const int key = platform::readKey();
        if (key < 0) break;

        const char ch = static_cast<char>(key);
        if (ch == 'q') {
            return;
        }
        if (ch == 'a' && page > 0) {
            --page;
            drawLeaderboard(scores, page);
        } else if (ch == 'd' && page + 1 < pageCount) {
            ++page;
            drawLeaderboard(scores, page);
        }
    }
}

} // namespace

int gameMain() {
    if (!initializeGame()) {
        if (!platform::interrupted()) {
            platform::setCursorVisible(true);
            std::cout << "\nPress Enter to exit..." << std::flush;
            platform::waitForEnter();
        }
        return platform::interrupted() ? 0 : 1;
    }
    if (platform::interrupted()) return 0;

    platform::enableRawInput();

    bool gameOver = false;
    while (!platform::interrupted() && !platform::inputClosed()) {
        const char key = pollGameKey();
        if (key == 'q') {
            const bool saved = writeHistory();
            historySaveFailed = !saved;
            historyAppendable = saved;
            if (saved) return 0;
        } else if (key != '\0') {
            handleKey(key);
        }

        display();

        if (isGameOver()) {
            showGameOver();
            gameOver = true;
            break;
        }
        platform::sleepMs(kTickMs);
    }

    if (gameOver && !platform::interrupted()) {
        platform::setCursorVisible(true);
        platform::waitForEnter();
    }

    return 0;
}

int watchRecord() {
    if (!initializeRecord()) {
        return 0;
    }
    if (platform::interrupted()) return 0;

    platform::enableRawInput();
    platform::clearScreen();
    drawBorder();

    showPosition = 0;
    while (!platform::interrupted() && !platform::inputClosed()) {
        const char key = pollRecordKey();
        if (key != '\0') handleKeyRecord(key);

        displayRecord();

        if (key == 'q') {
            break;
        }
        platform::sleepMs(kTickMs);
    }
    return 0;
}

void drawMenu(std::size_t selected) {
    static const char* const kMenuItems[] = {"play", "watch record",
                                             "scoreboard", "exit"};
    const std::size_t itemCount = sizeof(kMenuItems) / sizeof(kMenuItems[0]);

    platform::clearScreen();
    platform::gotoxy(0, 0);
    std::cout << "Select mode:";

    for (std::size_t index = 0; index < itemCount; ++index) {
        platform::gotoxy(2 + static_cast<int>(index), 0);
        if (index == selected) platform::setColor(11);
        const std::string line =
            std::string(index == selected ? "> " : "  ") + kMenuItems[index];
        writePadded(line, kStatusWidth);
        if (index == selected) platform::resetColor();
    }

    platform::gotoxy(kConsoleHeight - 1, 0);
    writePadded("up/down:select enter:ok", kStatusWidth);
    std::cout << std::flush;
}

char getMenuKey() {
    if (platform::interrupted() || platform::inputClosed()) return 0;
    platform::enableRawInput();
    platform::setCursorVisible(false);

    static const char kMenuKeys[] = "1234";
    const std::size_t itemCount = sizeof(kMenuKeys) - 1;
    std::size_t selected = 0;
    drawMenu(selected);

    while (!platform::interrupted() && !platform::inputClosed()) {
        if (!platform::keyAvailable()) {
            platform::sleepMs(kTickMs);
            continue;
        }
        const int key = platform::readKey();
        if (key < 0) break;
        const char ch = static_cast<char>(key);
        if (ch == 'w' && selected > 0) {
            --selected;
            drawMenu(selected);
        } else if (ch == 's' && selected + 1 < itemCount) {
            ++selected;
            drawMenu(selected);
        } else if (ch == '\n' || ch == '\r') {
            return kMenuKeys[selected];
        }
    }
    return 0;
}

int main() {
    platform::installSignalHandlers();

    struct TerminalGuard {
        ~TerminalGuard() {
            platform::shutdownTerminal();
        }
    } guard;
    (void)guard;

    if (!initializeWindow()) {
        return 1;
    }

    if (!initializeUserInformation()) {
        if (!platform::interrupted()) {
            platform::setCursorVisible(true);
            std::cout << "\nPress Enter to exit..." << std::flush;
            platform::waitForEnter();
        }
        return platform::interrupted() ? 0 : 1;
    }
    if (platform::interrupted()) return 0;

    platform::setCursorVisible(false);

    while (true) {
        const char key = getMenuKey();
        if (key == '1') {
            if (gameMain()) return 1;
        } else if (key == '2') {
            if (watchRecord()) return 1;
        } else if (key == '3') {
            showLeaderboard();
        } else if (key == '4') {
            return 0;
        } else {
            return 0;
        }
    }
}
