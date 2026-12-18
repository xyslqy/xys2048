#include<bits/stdc++.h>
#define NOMINMAX
#include<windows.h>
#include<conio.h>
void setCursorVisible(bool visible) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_CURSOR_INFO info;
    GetConsoleCursorInfo(hOut, &info);
    info.bVisible = visible ? TRUE : FALSE;
    SetConsoleCursorInfo(hOut, &info);
}
void gotoxy(int y, int x) {
	HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
	COORD pos = { static_cast<SHORT>(x), static_cast<SHORT>(y) };
	SetConsoleCursorPosition(hOut, pos);
}
void setConsoleFont(short fontSize) {
    HANDLE hConsole = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hConsole == INVALID_HANDLE_VALUE) return;

    CONSOLE_FONT_INFOEX cfi = {0};
    cfi.cbSize = sizeof(cfi);
    if (!GetCurrentConsoleFontEx(hConsole, FALSE, &cfi)) return;
    cfi.dwFontSize.Y = fontSize;
    SetCurrentConsoleFontEx(hConsole, FALSE, &cfi);
}
bool setConsoleSize(int cols, int rows) {
    if (cols <= 0 || rows <= 0) return false;

    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h == INVALID_HANDLE_VALUE) return false;

    CONSOLE_SCREEN_BUFFER_INFOEX info{};
    info.cbSize = sizeof(info);
    if (!GetConsoleScreenBufferInfoEx(h, &info)) return false;
    info.dwSize = COORD{
        (SHORT)std::max<int>(info.dwSize.X, cols),
        (SHORT)std::max<int>(info.dwSize.Y, rows)
    };
    info.srWindow = SMALL_RECT{0, 0, (SHORT)(cols - 1), (SHORT)(rows - 1)};

    if (!SetConsoleScreenBufferInfoEx(h, &info)) return false;

    SMALL_RECT rect{0, 0, (SHORT)(cols - 1), (SHORT)(rows - 1)};
    return SetConsoleWindowInfo(h, TRUE, &rect) != 0;
}
int a[5][5],b[5][5],lst[5][5],old[5][5];
bool overflg=false;
int history[50000][5][5],hispos=0;
int score,maxscore;
std::string name;
int load() {
    std::ifstream f(name);
    int v = 0;
    if (f) f >> v;
    return v;
}
void save(int v) {
    std::ofstream f(name);
    if (f) f << v;
}
char c;
bool hasinput=0;
void input() {
	if(_kbhit()) {
		c=_getch();
		if(c=='w'||c=='a'||c=='s'||c=='d'||c=='z') hasinput=1;
	}
}
void run() {
	for(int j=0;j<4;j++) {
		for(int i=0;i<4;i++) {
			for(int k=i+1; k<4; k++) {
				if(a[i][j]==a[k][j]) {
					a[k][j]=0;
					score+=a[i][j];
					a[i][j]*=2;
					break;
				}
				if(a[k][j]) break;
			}
			for(int k=i-1;k>=0; k--) {
				if(a[k][j]==0){
					a[k][j]=a[k+1][j];
					a[k+1][j]=0;
				}else{
					break;
				}
			}
		}
	}
}
template <typename T>
const T& randomElement(const std::vector<T>& v) {
	assert(!v.empty());
	static thread_local std::mt19937 gen {std::random_device{}()};
	std::uniform_int_distribution<std::size_t> dist(0, v.size() - 1);
	return v[dist(gen)];
}
std::vector<int> nw{2, 2, 2, 2, 2, 2, 2, 2, 2, 4};
void span() {
	std::vector<std::pair<int,int>> vec;
	for(int i=0; i<4; i++) {
		for(int j=0; j<4; j++) {
			if(a[i][j]==0) vec.push_back({i,j});
		}
	}
	if(vec.empty()) return;
	auto pos=randomElement(vec);
	a[pos.first][pos.second]=randomElement(nw);
}
void saveHistory(){
	hispos++;
    for(int i=0;i<4;i++){
        for(int j=0;j<4;j++){
            history[hispos][i][j]=a[i][j];
		}
	}
}
void calc() {
	if(hasinput) {
		hasinput=0;
		memcpy(old,a,sizeof(a));
		if(c=='w') {
			run();
		}
		if(c=='s') {
			memcpy(b,a,sizeof(a));
			for(int i=0; i<4; i++) {
				for(int j=0; j<4; j++) {
					a[i][j]=b[3-i][j];
				}
			}
			run();
			memcpy(b,a,sizeof(a));
			for(int i=0; i<4; i++) {
				for(int j=0; j<4; j++) {
					a[i][j]=b[3-i][j];
				}
			}
		}
		if(c=='a') {
			memcpy(b,a,sizeof(a));
			for(int i=0; i<4; i++) {
				for(int j=0; j<4; j++) {
					a[i][j]=b[3-j][i];
				}
			}
			run();
			memcpy(b,a,sizeof(a));
			for(int i=0; i<4; i++) {
				for(int j=0; j<4; j++) {
					a[i][j]=b[j][3-i];
				}
			}
		}
		if(c=='d') {
			memcpy(b,a,sizeof(a));
			for(int i=0; i<4; i++) {
				for(int j=0; j<4; j++) {
					a[i][j]=b[j][3-i];
				}
			}
			run();
			memcpy(b,a,sizeof(a));
			for(int i=0; i<4; i++) {
				for(int j=0; j<4; j++) {
					a[i][j]=b[3-j][i];
				}
			}
		}
		if(memcmp(old, a, sizeof(a)) != 0) {
            span();
            saveHistory();
        }
        if(c=='z'&&hispos>1&&!overflg){
        	hispos--;
        	for(int i=0;i<4;i++){
        		for(int j=0;j<4;j++){
        			a[i][j]=history[hispos][i][j];
				}
			}
		}
	}
}
void display() {
	setCursorVisible(0);
	for(int i=0; i<4; i++) {
		for(int j=0; j<4; j++){
			if(lst[i][j]!=a[i][j]){
				gotoxy(i*2+3,j*5+3);
				printf("    ");
				lst[i][j]=a[i][j];
			}
			gotoxy(i*2+3,j*5+3);
			if(a[i][j]!=0) printf("%d",a[i][j]);
			if(a[i][j]==0) printf("    ");
		}
	}
	gotoxy(0,0);
	if(score>maxscore){
		maxscore=score;
		save(maxscore);
	}
	printf("maxscore: %d\nscore: %d",maxscore,score);
}
bool inmap(int x,int y) {
	if(x>3||x<0||y>3||y<0) return false;
	return true;
}
int dx[]= {0,0,1,-1};
int dy[]= {-1,1,0,0};
bool isover() {
	for(int i=0; i<4; i++) {
		for(int j=0; j<4; j++) {
			if(a[i][j]==0) return false;
			for(int k=0; k<4; k++) {
				int nx=i+dx[k];
				int ny=j+dy[k];
				if(inmap(nx,ny)) {
					if(a[nx][ny]==a[i][j]) {
						return false;
					}
				}
			}
		}
	}
	overflg=true;
	return true;
}
std::pair<std::string, double> findMaxScore(const std::string& dir = "scores") {
    const std::string suffix = ".score";
    double maxVal = -std::numeric_limits<double>::infinity();
    std::string bestName;
    bool found = false;

    std::string pattern = dir + "\\*" + suffix;
    WIN32_FIND_DATAA data;
    HANDLE hFind = FindFirstFileA(pattern.c_str(), &data);
    if (hFind == INVALID_HANDLE_VALUE) {
        return {"", maxVal};
    }

    do {
        std::string fname = data.cFileName;
        if (fname == "." || fname == "..") continue;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (fname.size() <= suffix.size() ||
            fname.compare(fname.size() - suffix.size(), suffix.size(), suffix) != 0)
            continue;

        std::string fullPath = dir + "\\" + fname;
        std::ifstream in(fullPath);
        if (!in) continue;

        double val;
        if (!(in >> val)) continue;

        if (!found || val > maxVal) {
            maxVal = val;
            bestName = fname.substr(0, fname.size() - suffix.size());
            found = true;
        }
    } while (FindNextFileA(hFind, &data));

    FindClose(hFind);

    if (!found) return {"", maxVal};
    return {bestName, maxVal};
}
void over() {
	gotoxy(10,10);
	printf("Game Over");
	save(maxscore);
	auto res=findMaxScore();
	gotoxy(11,0);
	std::cout<<res.first<<" "<<res.second;
}
void init(){
	setConsoleSize(24,12);
	setCursorVisible(0);
	setConsoleFont(24);
	span();
	saveHistory();
	if (!CreateDirectoryA("scores", NULL)) {
        DWORD err = GetLastError();
        if (err != ERROR_ALREADY_EXISTS) {
            std::cout << "无法创建 scores 目录, 错误码: " << err << "\n";
            std::system("pause");
        }
    }
	std::cout<<"username:\n";
	std::cin>>name;
	name="scores\\"+name+".score";
	maxscore=load();
}
int main(){
	init();
	while(1){
		input();
		calc();
		display();
		if(isover()) {
			over();
		}
	}
	return 0;
}
