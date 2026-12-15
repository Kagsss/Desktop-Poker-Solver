// shared pieces: cards, hand evaluator, range parser
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>
#include <random>
using namespace std;
static const char* RANKS = "23456789TJQKA";
static const char* SUITS = "cdhs";
static string cardName(int c) { string s; s += RANKS[c >> 2]; s += SUITS[c & 3]; return s; }
static int rankOf(char ch) { ch = toupper(ch); const char* p = strchr(RANKS, ch); return (p && ch) ? int(p - RANKS) : -1; }
static int suitOf(char ch) { ch = tolower(ch); const char* p = strchr(SUITS, ch); return (p && ch) ? int(p - SUITS) : -1; }
#ifdef __wasm__
extern "C" __attribute__((import_module("env"), import_name("js_die"))) void js_die(const char*, int);
[[noreturn]] static void die(const string& m) { js_die(m.c_str(), (int)m.size()); __builtin_trap(); }
#else
static bool g_noPause = false;      // a flop-list run must never wait for a key press
[[noreturn]] static void die(const string& m) {
    fprintf(stderr, "\nERROR: %s\n", m.c_str());
#ifdef _WIN32
    if (!g_noPause) { fprintf(stderr, "Press Enter to exit."); getchar(); }
#endif
    exit(1);
}
#endif

// ---------------------------------------------------------------- hand evaluator
static inline int straightHigh(int m) {
    for (int h = 12; h >= 4; h--) if (((m >> (h - 4)) & 0x1F) == 0x1F) return h;
    if ((m & 0x100F) == 0x100F) return 3;
    return -1;
}
static inline int top5(int m) { while (__builtin_popcount(m) > 5) m &= m - 1; return m; }
static int evalHand(const int* cards, int n) {
    int rc[13] = {0}, sm[4] = {0}, rmask = 0;
    for (int i = 0; i < n; i++) { int r = cards[i] >> 2, s = cards[i] & 3; rc[r]++; sm[s] |= 1 << r; rmask |= 1 << r; }
    for (int s = 0; s < 4; s++) if (__builtin_popcount(sm[s]) >= 5) {
        int st = straightHigh(sm[s]);
        if (st >= 0) return (8 << 20) | st;
        return (5 << 20) | top5(sm[s]);
    }
    int quad = -1, trips[2] = {-1, -1}, nt = 0, pairs[3] = {-1, -1, -1}, np = 0;
    for (int r = 12; r >= 0; r--) {
        if (rc[r] == 4) quad = r;
        else if (rc[r] == 3) { if (nt < 2) trips[nt++] = r; }
        else if (rc[r] == 2) { if (np < 3) pairs[np++] = r; }
    }
    if (quad >= 0) { int k = -1; for (int r = 12; r >= 0; r--) if (r != quad && rc[r]) { k = r; break; } return (7 << 20) | (quad << 4) | k; }
    if (nt >= 1 && (nt >= 2 || np >= 1)) { int p = nt >= 2 ? max(trips[1], pairs[0]) : pairs[0]; return (6 << 20) | (trips[0] << 4) | p; }
    int st = straightHigh(rmask);
    if (st >= 0) return (4 << 20) | st;
    if (nt == 1) { int k[2], nk = 0; for (int r = 12; r >= 0 && nk < 2; r--) if (r != trips[0] && rc[r]) k[nk++] = r; return (3 << 20) | (trips[0] << 8) | (k[0] << 4) | k[1]; }
    if (np >= 2) { int k = -1; for (int r = 12; r >= 0; r--) if (r != pairs[0] && r != pairs[1] && rc[r]) { k = r; break; } return (2 << 20) | (pairs[0] << 8) | (pairs[1] << 4) | k; }
    if (np == 1) { int k[3], nk = 0; for (int r = 12; r >= 0 && nk < 3; r--) if (r != pairs[0] && rc[r]) k[nk++] = r; return (1 << 20) | (pairs[0] << 12) | (k[0] << 8) | (k[1] << 4) | k[2]; }
    return top5(rmask);
}

static string trim(const string& s) { size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n"); return a == string::npos ? "" : s.substr(a, b - a + 1); }
static string lower(string s) { for (auto& c : s) c = tolower(c); return s; }
static vector<string> splitTok(const string& s, const char* seps) {
    vector<string> out; string cur;
    for (char c : s) { if (strchr(seps, c)) { if (!cur.empty()) out.push_back(cur), cur.clear(); } else cur += c; }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
static void parseRange(const string& str, vector<float>& w) {  // w[52*52], a<b
    w.assign(52 * 52, 0);
    auto setCombo = [&](int a, int b, float x) { if (a == b) return; if (a > b) swap(a, b); w[a * 52 + b] = x; };
    auto addClass = [&](int r1, int r2, int type, float x) {  // type 0 both,1 suited,2 offsuit
        for (int s1 = 0; s1 < 4; s1++) for (int s2 = 0; s2 < 4; s2++) {
            if (r1 == r2) { if (s1 < s2) setCombo(r1 * 4 + s1, r2 * 4 + s2, x); }
            else { if ((s1 == s2 && type == 2) || (s1 != s2 && type == 1)) continue; setCombo(r1 * 4 + s1, r2 * 4 + s2, x); }
        }
    };
    auto parseClass = [&](const string& t, int& r1, int& r2, int& type) -> bool {
        if (t.size() < 2 || t.size() > 3) return false;
        r1 = rankOf(t[0]); r2 = rankOf(t[1]); if (r1 < 0 || r2 < 0) return false;
        type = 0;
        if (t.size() == 3) { char c = tolower(t[2]); if (c == 's') type = 1; else if (c == 'o') type = 2; else return false; }
        if (r1 < r2) swap(r1, r2);
        if (r1 == r2 && type != 0) return false;
        return true;
    };
    for (auto tok : splitTok(str, ", \t")) {
        float x = 1;
        size_t col = tok.find(':');
        if (col != string::npos) { x = (float)atof(tok.substr(col + 1).c_str()); tok = tok.substr(0, col); }
        if (x < 0 || x > 1) die("Range weight must be between 0 and 1: " + tok);
        if (tok.size() == 4 && rankOf(tok[0]) >= 0 && suitOf(tok[1]) >= 0 && rankOf(tok[2]) >= 0 && suitOf(tok[3]) >= 0) {
            setCombo(rankOf(tok[0]) * 4 + suitOf(tok[1]), rankOf(tok[2]) * 4 + suitOf(tok[3]), x); continue;
        }
        int r1, r2, ty;
        size_t dash = tok.find('-');
        if (dash != string::npos) {
            int a1, a2, at, b1, b2, bt;
            if (!parseClass(tok.substr(0, dash), a1, a2, at) || !parseClass(tok.substr(dash + 1), b1, b2, bt) || at != bt) die("Bad range token: " + tok);
            if (a1 == a2 && b1 == b2) { for (int r = min(a1, b1); r <= max(a1, b1); r++) addClass(r, r, 0, x); }
            else if (a1 == b1 && a1 != a2 && b1 != b2) { for (int r = min(a2, b2); r <= max(a2, b2); r++) addClass(a1, r, at, x); }
            else die("Bad range token: " + tok);
            continue;
        }
        bool plus = !tok.empty() && tok.back() == '+';
        if (plus) tok.pop_back();
        if (!parseClass(tok, r1, r2, ty)) die("Bad range token: " + tok);
        if (!plus) addClass(r1, r2, ty, x);
        else if (r1 == r2) { for (int r = r1; r <= 12; r++) addClass(r, r, 0, x); }
        else { for (int r = r2; r < r1; r++) addClass(r1, r, ty, x); }
    }
}
