// Desktop app: the solver engine behind a small local web server. The page in the browser is the user interface.
//   solver.exe                    starts the app and opens the browser
//   solver.exe --engine --port P  one solve, started by the app for each solve
#define APP_SERVER
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
typedef SOCKET sock_t;
#define CLOSESOCK closesocket
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
typedef int sock_t;
#define CLOSESOCK close
#define INVALID_SOCKET (-1)
#endif
#define USE_GPU
#include "engine.cpp"
extern const char* PAGE_HTML;

// ---------------------------------------------------------------- a river spot on demand
static int focusKey = -1;
static void focusRun(int r1, int r2) {
    if (focusKey == r1 * 52 + r2) return;
    focusRec.assign(nodes.size(), {}); for (int p = 0; p < N; p++) focusAux[p].assign(nodes.size(), {});
    focusCard[0] = r1; focusCard[1] = r2;
    for (int i = 0; i < N; i++) {
        Ctx cx; cx.i = i; cx.mode = M_EV; cx.depth = 0; cx.slot = 0; cx.dealt[0] = cx.dealt[1] = -1; cx.posD = cx.negD = cx.strD = 0; cx.focus = 1;
        vector<float> w[MAXN]; const float* reach[MAXN];
        for (int q = 0; q < N; q++) { w[q].resize(nH[q]); for (int h = 0; h < nH[q]; h++) w[q][h] = hands[q][h].w; reach[q] = w[q].data(); }
        vector<float> out(nH[i]); trav(0, cx, reach, out.data(), tlsArena, false);
    }
    focusKey = r1 * 52 + r2;
}
// data for a river decision on real cards c1 (turn) and c2 (river); the solve stores each suit pattern once, so map to the stored one and back
static bool riverGet(bool aux, int p, int node, int c1, int c2, vector<float>& out) {
    if (maxDepth != 2 || node < 0 || node >= (int)nodes.size() || c1 < 0 || c2 < 0 || c1 == c2 || onBoard[c1] || onBoard[c2]) return false;
    Node& n = nodes[node]; if (n.type != ACTION || n.depth != 2 || (aux && (p < 0 || p >= N))) return false;
    auto swc = [](int c, int a, int b) { int s = c & 3; return (c & ~3) | (s == a ? b : s == b ? a : s); };
    int r1 = rep1[c1], c2p = r1 == c1 ? c2 : swc(c2, r1 & 3, c1 & 3), r2 = rep2[r1][c2p];
    focusRun(r1, r2);
    int pl = aux ? p : n.player; const vector<float>& src = aux ? focusAux[p][node] : focusRec[node]; if (src.empty()) return false;
    int nh = nH[pl], rows = (int)(src.size() / nh); out.resize(src.size());
    const int* s1 = r1 == c1 ? nullptr : swp[pl][r1 & 3][c1 & 3].data(); const int* s2 = r2 == c2p ? nullptr : swp[pl][r2 & 3][c2p & 3].data();
    for (int h = 0; h < nh; h++) { int g = h; if (s1) g = s1[g]; if (s2) g = s2[g]; for (int k = 0; k < rows; k++) out[(size_t)k * nh + h] = src[(size_t)k * nh + g]; }
    return true;
}

// ---------------------------------------------------------------- tiny HTTP server
static void sendAll(sock_t s, const char* d, size_t n) { while (n) { int k = (int)::send(s, d, (int)(n > (1u << 20) ? (1u << 20) : n), 0); if (k <= 0) return; d += k; n -= k; } }
static void respond(sock_t s, int code, const char* type, const string& body) {
    char h[512]; snprintf(h, sizeof h, "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nAccess-Control-Allow-Origin: *\r\nAccess-Control-Allow-Methods: GET, POST, OPTIONS\r\nAccess-Control-Allow-Headers: *\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n", code, code < 300 ? "OK" : "Error", type, body.size());
    sendAll(s, h, strlen(h)); sendAll(s, body.data(), body.size());
}
static bool readReq(sock_t s, string& method, string& path, string& body) {
    string buf; char tmp[65536]; size_t he = string::npos;
    while ((he = buf.find("\r\n\r\n")) == string::npos) { int k = (int)::recv(s, tmp, sizeof tmp, 0); if (k <= 0) return false; buf.append(tmp, k); if (buf.size() > (1u << 20)) return false; }
    size_t sp1 = buf.find(' '), sp2 = buf.find(' ', sp1 + 1); if (sp1 == string::npos || sp2 == string::npos) return false;
    method = buf.substr(0, sp1); path = buf.substr(sp1 + 1, sp2 - sp1 - 1);
    string head = buf.substr(0, he); for (auto& c : head) c = (char)tolower((unsigned char)c);
    size_t cl = head.find("content-length:"), len = 0; if (cl != string::npos) len = (size_t)atoll(head.c_str() + cl + 15);
    body = buf.substr(he + 4);
    while (body.size() < len) { int k = (int)::recv(s, tmp, sizeof tmp, 0); if (k <= 0) return false; body.append(tmp, k); }
    return true;
}
static sock_t listenOn(int& port) {
    sock_t ls = ::socket(AF_INET, SOCK_STREAM, 0); if (ls == INVALID_SOCKET) return INVALID_SOCKET;
#ifndef _WIN32
    int one = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, (const char*)&one, sizeof one);
#endif
    sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((unsigned short)port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::bind(ls, (sockaddr*)&a, sizeof a) != 0 || ::listen(ls, 16) != 0) { CLOSESOCK(ls); return INVALID_SOCKET; }
    if (port == 0) { socklen_t l = sizeof a; getsockname(ls, (sockaddr*)&a, &l); port = ntohs(a.sin_port); }
    return ls;
}
static string qp(const string& path, const string& key) {
    size_t q = path.find('?'); if (q == string::npos) return "";
    for (auto& kv : splitTok(path.substr(q + 1), "&")) { size_t e = kv.find('='); if (e != string::npos && kv.substr(0, e) == key) return kv.substr(e + 1); }
    return "";
}
static string route(const string& path) { size_t q = path.find('?'); return q == string::npos ? path : path.substr(0, q); }
// one request to a local port; used to check a child is up and to tell it to quit
static bool poke(int port, const char* req) {
    sock_t s = ::socket(AF_INET, SOCK_STREAM, 0); if (s == INVALID_SOCKET) return false;
    sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((unsigned short)port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bool ok = ::connect(s, (sockaddr*)&a, sizeof a) == 0;
    if (ok && req) { sendAll(s, req, strlen(req)); char t[256]; ::recv(s, t, sizeof t, 0); }
    CLOSESOCK(s); return ok;
}

// ---------------------------------------------------------------- engine process: one solve
static int cardOf(const string& s) { return s.size() == 2 && rankOf(s[0]) >= 0 && suitOf(s[1]) >= 0 ? rankOf(s[0]) * 4 + suitOf(s[1]) : -1; }
static void putFloats(string& o, const float* d, size_t n) { uint32_t len = d ? (uint32_t)n : 0; o.append((const char*)&len, 4); if (len) o.append((const char*)d, 4 * n); }
static int engineMain(int port) {
    sock_t ls = listenOn(port); if (ls == INVALID_SOCKET) return 2;
    for (;;) {
        sock_t c = ::accept(ls, nullptr, nullptr); if (c == INVALID_SOCKET) continue;
        string method, path, body; bool quit = false;
        if (readReq(c, method, path, body)) {
            string r = route(path);
            try {
                if (method == "OPTIONS") respond(c, 204, "text/plain", "");
                else if (r == "/ping") respond(c, 200, "text/plain", "ok");
                else if (r == "/init") { int th = atoi(qp(path, "threads").c_str()); string j = e_init(body.c_str(), (int)body.size(), th > 0 ? th : 1); respond(c, 200, "application/json", j); }
                else if (r == "/alloc") { int ok = 0; try { ok = e_alloc(); } catch (std::bad_alloc&) { ok = 0; } respond(c, 200, "text/plain", ok ? "1" : "0"); }
                else if (r == "/device") respond(c, 200, "text/plain", gpuMsg);
                else if (r == "/iterate") respond(c, 200, "text/plain", to_string(e_iterate()));
                else if (r == "/exploit") { char b[64]; snprintf(b, sizeof b, "%.6f", e_exploit()); respond(c, 200, "text/plain", b); }
                else if (r == "/finish") { e_finish(); respond(c, 200, "text/plain", "ok"); }
                else if (r == "/usage") { string j = e_usage(); respond(c, 200, "application/json", j); }
                else if (r == "/ev") { char b[96]; snprintf(b, sizeof b, "[%.8g,%.8g]", e_ev(0), e_ev(1)); respond(c, 200, "application/json", b); }
                else if (r == "/get") {
                    string o; vector<float> tmp;
                    for (auto& key : splitTok(body, "\n\r")) {
                        vector<string> a = splitTok(key, ":"); const float* d = nullptr; size_t len = 0;
                        if (a.size() == 3 && a[0] == "r") { int nd = atoi(a[1].c_str()); if (nd >= 0 && nd < (int)nodes.size()) { d = e_rec(nd, atoi(a[2].c_str())); len = (size_t)nH[nodes[nd].player] * (1 + 2 * nodes[nd].child.size()); } }
                        else if (a.size() == 4 && a[0] == "a") { int p = atoi(a[1].c_str()), nd = atoi(a[2].c_str()); if (p >= 0 && p < N && nd >= 0 && nd < (int)nodes.size()) { d = e_aux(p, nd, atoi(a[3].c_str())); len = (size_t)nH[p] * 3; } }
                        else if (a.size() == 4 && a[0] == "R") { if (riverGet(false, 0, atoi(a[1].c_str()), cardOf(a[2]), cardOf(a[3]), tmp)) { d = tmp.data(); len = tmp.size(); } }
                        else if (a.size() == 5 && a[0] == "A") { if (riverGet(true, atoi(a[1].c_str()), atoi(a[2].c_str()), cardOf(a[3]), cardOf(a[4]), tmp)) { d = tmp.data(); len = tmp.size(); } }
                        putFloats(o, d, len);
                    }
                    respond(c, 200, "application/octet-stream", o);
                }
                else if (r == "/quit") { respond(c, 200, "text/plain", "bye"); quit = true; }
                else respond(c, 404, "text/plain", "unknown");
            } catch (std::bad_alloc&) { respond(c, 500, "text/plain", "The computer ran out of memory for this tree. Use fewer bet sizes or narrower ranges.");
            } catch (std::exception& e) { respond(c, 500, "text/plain", e.what()); }
        }
        CLOSESOCK(c);
        if (quit) return 0;
    }
}

// ---------------------------------------------------------------- app process: serves the page, starts engines
static string selfPath;
#define selfPathG selfPath
static bool startEngine(int port) {
    string ps = to_string(port);
#ifdef _WIN32
    string cl = "\"" + selfPath + "\" --engine --port " + ps; STARTUPINFOA si; memset(&si, 0, sizeof si); si.cb = sizeof si; PROCESS_INFORMATION pi;
    if (!CreateProcessA(NULL, &cl[0], NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return false;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
#else
    pid_t pid = fork(); if (pid < 0) return false;
    if (pid == 0) { execl(selfPath.c_str(), selfPath.c_str(), "--engine", "--port", ps.c_str(), (char*)nullptr); _exit(3); }
#endif
    for (int k = 0; k < 200; k++) { if (poke(port, "GET /ping HTTP/1.1\r\nHost: x\r\n\r\n")) return true; this_thread::sleep_for(chrono::milliseconds(50)); }
    return false;
}
static double physMemMB() {
#ifdef _WIN32
    MEMORYSTATUSEX m; m.dwLength = sizeof m; if (GlobalMemoryStatusEx(&m)) return (double)m.ullTotalPhys / 1048576.0; return 8192;
#else
    return (double)sysconf(_SC_PHYS_PAGES) * (double)sysconf(_SC_PAGE_SIZE) / 1048576.0;
#endif
}

// ---------------------------------------------------------------- flop-list runs: one spot solved on every flop of a list, each result saved to a file
//   solver.exe --batch job.txt            runs the list; flops that already have a file are skipped, so a stopped run carries on where it was
//   solver.exe --solve1 spot out ...      one flop, started by the batch for each flop so every solve gets clean memory
#include <filesystem>
namespace fs = std::filesystem;
static string exeDir() { return fs::path(selfPathG).parent_path().string(); }
static uint16_t f16(float f) {      // half precision, round to nearest
    uint32_t x; memcpy(&x, &f, 4); uint32_t sign = (x >> 16) & 0x8000; int e = (int)((x >> 23) & 0xFF) - 127 + 15; uint32_t m = x & 0x7FFFFF;
    if (((x >> 23) & 0xFF) == 0xFF) return (uint16_t)(sign | 0x7C00 | (m ? 0x200 : 0));
    if (e >= 31) return (uint16_t)(sign | 0x7C00);
    if (e <= 0) { if (e < -10) return (uint16_t)sign; m |= 0x800000; int sh = 14 - e; uint32_t h = m >> sh; if ((m >> (sh - 1)) & 1) h++; return (uint16_t)(sign | h); }
    uint32_t h = sign | ((uint32_t)e << 10) | (m >> 13); if (m & 0x1000) h++; return (uint16_t)h;
}
static void put32(string& o, uint32_t v) { o.append((const char*)&v, 4); }
static void putRow(string& o, const float* d, int n, int enc) {      // enc 0: full floats; 1: half floats; 2: a share 0..1 in one byte
    o += (char)enc;
    if (enc == 0) { o.append((const char*)d, (size_t)4 * n); return; }
    if (enc == 2) { for (int h = 0; h < n; h++) { float v = d[h]; int q = (int)lrintf((v < 0 ? 0 : v > 1 ? 1 : v) * 255.0f); o += (char)(uint8_t)q; } }
    else { size_t at = o.size(); o.resize(at + (size_t)2 * n); for (int h = 0; h < n; h++) { uint16_t v = f16(d[h]); memcpy(&o[at + (size_t)2 * h], &v, 2); } }
}
static string jsonEsc(const string& s) { string o; for (char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if (c == '\n') o += "\\n"; else if ((unsigned char)c >= 32) o += c; } return o; }
static double nowSecs() { return chrono::duration<double>(chrono::steady_clock::now().time_since_epoch()).count(); }
static string hms(double s) { char b[64]; int t = (int)(s + 0.5); if (t >= 3600) snprintf(b, sizeof b, "%dh %02dm", t / 3600, t / 60 % 60); else if (t >= 60) snprintf(b, sizeof b, "%dm %02ds", t / 60, t % 60); else snprintf(b, sizeof b, "%ds", t); return b; }
// how each flop decision is played by the whole range: one entry per decision, named by the actions that lead to it
static string flopFreqJson() {
    string o = "["; bool first = true; char b[256];
    vector<string> pathOf(nodes.size()); vector<int> st = {0};
    while (!st.empty()) { int x = st.back(); st.pop_back(); Node& n = nodes[x]; if (n.type != ACTION || n.depth != 0) continue;
        for (size_t a = 0; a < n.child.size(); a++) { string l = n.label[a]; size_t bar = l.find('|'); if (bar != string::npos) l = l.substr(0, bar);
            pathOf[n.child[a]] = pathOf[x] + (pathOf[x].empty() ? "" : " ") + pname[n.player] + ":" + l; st.push_back(n.child[a]); } }
    for (size_t x = 0; x < nodes.size(); x++) { Node& n = nodes[x]; if (n.type != ACTION || n.depth != 0 || n.rec.empty() || n.rec[0].empty()) continue;
        int p = n.player, q = 1 - p, np = nH[p], nA = (int)n.child.size(); const vector<float>& rc = n.rec[0]; const vector<float>& ax = n.aux[q][0]; if (ax.empty()) continue;
        vector<float> cm(np); { const float* rr[MAXN] = {0}; rr[q] = ax.data(); rr[p] = rc.data(); allWeight(p, rr, cm.data()); }
        double mass = 0, evs = 0, combos = 0; vector<double> f(nA, 0);      // action shares count each hand by its weight, as the result screen does; EV and reach also count what the hand can be dealt against
        const vector<float>& own = n.aux[p][0];
        for (int h = 0; h < np; h++) { double w = (double)rc[h] * (cm[h] > 0 ? cm[h] : 0); mass += w; if (!own.empty()) evs += w * own[np + h]; combos += rc[h]; for (int a = 0; a < nA; a++) f[a] += (double)rc[h] * rc[(size_t)(1 + a) * np + h]; }
        snprintf(b, sizeof b, "%s{\"node\":%d,\"player\":\"%s\",\"line\":\"%s\",\"reach\":%.6g,\"ev\":%.5g,\"actions\":[", first ? "" : ",", (int)x, pname[p].c_str(), jsonEsc(pathOf[x]).c_str(), mass / Z, mass > 0 ? evs / mass : 0); o += b; first = false;
        for (int a = 0; a < nA; a++) { string l = n.label[a]; size_t bar = l.find('|'); if (bar != string::npos) l = l.substr(0, bar); snprintf(b, sizeof b, "%s[\"%s\",%.5f]", a ? "," : "", l.c_str(), combos > 0 ? f[a] / combos : 0); o += b; }
        o += "]}"; }
    return o + "]";
}
static int solveOne(int argc, char** argv) {      // --solve1 spot out threads target maxIters memMB weight saveTurns
    g_noPause = true;
    if (argc < 10) return 2;
    string spotPath = argv[2], outPath = argv[3]; int threads = atoi(argv[4]); double target = atof(argv[5]); int maxIters = atoi(argv[6]); double memMB = atof(argv[7]); string weight = argv[8]; int saveTurns = atoi(argv[9]);
    ifstream f(spotPath, ios::binary); stringstream ss; ss << f.rdbuf(); string spot = ss.str(); if (spot.empty()) { fprintf(stderr, "Could not read %s\n", spotPath.c_str()); return 2; }
    double t0 = nowSecs();
    string info = e_init(spot.c_str(), (int)spot.size(), threads);
    if (needBytes / 1048576.0 > memMB) { fprintf(stderr, "This tree needs %.0f MB and the limit is %.0f MB. Use fewer bet sizes.\n", needBytes / 1048576.0, memMB); return 3; }
    int ok = 0; try { ok = e_alloc(); } catch (std::bad_alloc&) { ok = 0; }
    if (!ok) { fprintf(stderr, "The computer would not give the solver %.0f MB.\n", needBytes / 1048576.0); return 3; }
    printf("    %.0f MB, %d vs %d combos\n", needBytes / 1048576.0, nH[0], nH[1]); if (!gpuMsg.empty()) printf("    %s\n", gpuMsg.c_str()); fflush(stdout);
    int it = 0, next = 10, pIt = 0; double score = -1, pSc = 0;
    while (it < maxIters) { it = e_iterate();
        if (it >= next || it == maxIters) { score = e_exploit(); printf("\r    iteration %d, %.3f%% of pot, %s      ", it, score, hms(nowSecs() - t0).c_str()); fflush(stdout); if (score <= target) break;
            int gap = 10;      // the same rule as the app: check again shortly before the target should be reached
            if (pIt && score < pSc && target > 0) { double k = log(pSc / score) / log((double)it / pIt), pred = it * pow(score / target, 1 / k); if (k > 0.2 && std::isfinite(pred)) gap = (int)max(5.0, min(40.0, ceil((pred - it) * 0.85))); }
            pIt = it; pSc = score; next = it + gap; }
        else if (it % 2 == 0) { printf("\r    iteration %d", it); fflush(stdout); } }
    if (score < 0) score = e_exploit();
    double solveSecs = nowSecs() - t0;
    e_finish();
    string meta; { char b[512]; snprintf(b, sizeof b, "{\"v\":1,\"weight\":%s,\"score\":%.6g,\"iters\":%d,\"secs\":%.3f,\"ev\":[%.8g,%.8g],\"turns\":%d,\"flop\":", weight.c_str(), score, it, solveSecs, e_ev(0), e_ev(1), saveTurns); meta = b; meta += flopFreqJson() + "}"; }
    string o = "PFS1"; put32(o, (uint32_t)meta.size()); o += meta; put32(o, (uint32_t)info.size()); o += info; put32(o, (uint32_t)spot.size()); o += spot;
    size_t cntAt = o.size(); put32(o, 0); uint32_t cnt = 0;
    int top = min(exportDepth, saveTurns ? 1 : 0);
    // Each record keeps only the hands that can still be there (weight above one in a million, the same cut the result screen uses):
    // a bit per hand says which are kept, then the rows hold just those. About half of all hand slots are empty, so files halve.
    vector<float> pk; vector<int> keep;
    auto record = [&](char kind, int p, size_t x, int sl, const float* d, int rows, int nh, int nA) {
        keep.clear(); for (int h = 0; h < nh; h++) if (d[h] > 1e-6f) keep.push_back(h);
        int mk = (int)keep.size(); o += kind; o += (char)p; put32(o, (uint32_t)x); put32(o, (uint32_t)sl); put32(o, (uint32_t)rows); put32(o, (uint32_t)nh);
        size_t at = o.size(); o.resize(at + (size_t)(nh + 7) / 8, 0); for (int h : keep) o[at + h / 8] |= (char)(1 << (h & 7));
        pk.resize(mk);
        for (int r = 0; r < rows; r++) { for (int j = 0; j < mk; j++) pk[j] = d[(size_t)r * nh + keep[j]];
            int enc = r == 0 ? (x == 0 ? 0 : 1) : (kind == 'R' && r <= nA) ? 2 : 1;      // starting ranges exact; strategies one byte; the rest half precision
            putRow(o, pk.data(), mk, enc); }
        cnt++; };
    for (size_t x = 0; x < nodes.size(); x++) { Node& n = nodes[x]; if (n.type != ACTION || n.depth > top) continue; int nA = (int)n.child.size();
        for (int sl = 0; sl < (int)n.rec.size(); sl++) {
            if (!n.rec[sl].empty()) record('R', 0, x, sl, n.rec[sl].data(), 1 + 2 * nA, nH[n.player], nA);
            for (int p = 0; p < N; p++) if (sl < (int)n.aux[p].size() && !n.aux[p][sl].empty()) record('A', p, x, sl, n.aux[p][sl].data(), 3, nH[p], 0);
        } }
    memcpy(&o[cntAt], &cnt, 4);
    string tmp = outPath + ".part"; { ofstream w(tmp, ios::binary); w.write(o.data(), (streamsize)o.size()); if (!w) { fprintf(stderr, "Could not write %s. Is the disk full?\n", tmp.c_str()); return 4; } }
    std::error_code ec; fs::rename(tmp, outPath, ec); if (ec) { fprintf(stderr, "Could not save %s\n", outPath.c_str()); return 4; }
    printf("\r    done: %d iterations, %.3f%% of pot, %s, file %.1f MB            \n", it, score, hms(solveSecs).c_str(), o.size() / 1048576.0); fflush(stdout);
    return 0;
}
static int solveOneSafe(int argc, char** argv) { try { return solveOne(argc, argv); } catch (std::exception& e) { fprintf(stderr, "\n%s\n", e.what()); return 5; } }
// ---------------------------------------------------------------- speed test: the same spot on the processor and on the graphics card
//   solver.exe --time1 spot out label threads iters target      one timed solve, one line added to the file "out"
static int timeOne(int argc, char** argv) {
    g_noPause = true; if (argc < 8) return 2; string spotPath = argv[2], outPath = argv[3], label = argv[4]; int th = atoi(argv[5]), iters = atoi(argv[6]); double target = atof(argv[7]);
    auto say = [&](const string& s) { printf("%s\n", s.c_str()); fflush(stdout); ofstream f(outPath, ios::app); f << s << "\n"; };
    try { ifstream f(spotPath, ios::binary); stringstream ss; ss << f.rdbuf(); string spot = ss.str(); double t0 = nowSecs(); e_init(spot.c_str(), (int)spot.size(), th); if (!e_alloc()) { say(label + ": not enough memory"); return 3; }
        double t1 = nowSecs(); e_iterate(); double t2 = nowSecs(); int it = 1; double sc = -1, solve = 0;
        if (target > 0) { while (it < 1000) { it = e_iterate(); if (it % 20 == 0) { sc = e_exploit(); if (sc <= target) break; } } } else while (it < iters) it = e_iterate();
        double t3 = nowSecs(); solve = t3 - t1; if (sc < 0) sc = e_exploit(); double t4 = nowSecs(); int la = gpu.launches; e_finish(); double t5 = nowSecs();
        char b[900]; snprintf(b, sizeof b, "%s | tree %.0f MB | start %.2fs | first pass %.3fs | %.4f s per iteration | %d iterations %.2fs | check %.3fs | %.4f%% of pot | EV %.4f %.4f | results %.2fs | launches %d | %s", label.c_str(), needBytes / 1048576.0, t1 - t0, t2 - t1, (t3 - t2) / max(1, it - 1), it, solve, t4 - t3, sc, e_ev(0), e_ev(1), t5 - t4, la, gpuMsg.c_str()); say(b);
        if (GPU_PROF) { const char* nm[] = {"fwd", "bwd", "bopp", "deal", "chance", "sd", "fold", "foldu", "fwdu", "bwdu"}; string o = "   seconds per iteration:"; double tot = 0; for (int x = 0; x < Gpu::NK; x++) { snprintf(b, sizeof b, " %s %.4f (%d)", nm[x], gpu.tk[x] / it, gpu.nk[x] / it); o += b; tot += gpu.tk[x] / it; } snprintf(b, sizeof b, " | total on card %.4f", tot); say(o + b); } }
    catch (std::exception& e) { say(label + ": " + e.what()); return 5; } return 0; }
static int runChild(const vector<string>& args) {
#ifdef _WIN32
    string cl; for (auto& a : args) { if (!cl.empty()) cl += ' '; cl += "\"" + a + "\""; }
    STARTUPINFOA si; memset(&si, 0, sizeof si); si.cb = sizeof si; PROCESS_INFORMATION pi;
    if (!CreateProcessA(NULL, &cl[0], NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) return -1;
    WaitForSingleObject(pi.hProcess, INFINITE); DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return (int)code;
#else
    signal(SIGCHLD, SIG_DFL);
    pid_t pid = fork(); if (pid < 0) return -1;
    if (pid == 0) { vector<char*> av; for (auto& a : args) av.push_back((char*)a.c_str()); av.push_back(nullptr); execv(av[0], av.data()); _exit(3); }
    int stt = 0; waitpid(pid, &stt, 0); return WIFEXITED(stt) ? WEXITSTATUS(stt) : 1;
#endif
}
// the small text part at the front of a saved flop
static bool readMeta(const string& path, string& meta) {
    ifstream f(path, ios::binary); char mg[4]; uint32_t n = 0; if (!f.read(mg, 4) || memcmp(mg, "PFS1", 4) || !f.read((char*)&n, 4) || n > (64u << 20)) return false;
    meta.resize(n); return (bool)f.read(&meta[0], n);
}
static double jnum(const string& j, const string& key, size_t from = 0) { size_t a = j.find("\"" + key + "\":", from); return a == string::npos ? 0 : atof(j.c_str() + a + key.size() + 3); }
// report.csv: one row per flop, one column per action of every flop decision, and a weighted row for the whole list
static void writeReport(const string& outDir, const vector<pair<string, int>>& flops) {
    struct Dec { string name; vector<string> acts; vector<double> sum; double mass = 0, evSum = 0; }; vector<Dec> decs; vector<string> rows; double wAll = 0, evA[2] = {0, 0}, scA = 0; int done = 0;
    auto parse = [&](const string& meta, vector<vector<double>>& fr, vector<double>& reach, vector<double>& evn) {
        size_t at = meta.find("\"flop\":["); if (at == string::npos) return; size_t d = 0;
        while ((at = meta.find("{\"node\":", at)) != string::npos) {
            size_t e = meta.find("]}", at); string one = meta.substr(at, e - at + 2);
            size_t pa = one.find("\"player\":\"") + 10, pb = one.find('"', pa), la = one.find("\"line\":\"") + 8, lb = one.find('"', la);
            string name = one.substr(la, lb - la); name = (name.empty() ? "" : name + " > ") + one.substr(pa, pb - pa);
            vector<string> acts; vector<double> f; size_t x = one.find("\"actions\":[") + 11;
            while ((x = one.find("[\"", x)) != string::npos) { size_t y = one.find('"', x + 2); acts.push_back(one.substr(x + 2, y - x - 2)); f.push_back(atof(one.c_str() + y + 2)); x = y; }
            if (d >= decs.size()) { Dec D; D.name = name; D.acts = acts; D.sum.assign(acts.size(), 0); decs.push_back(D); }
            fr.push_back(f); reach.push_back(jnum(one, "reach")); evn.push_back(jnum(one, "ev")); d++; at = e; }
    };
    for (auto& fl : flops) { string meta; if (!readMeta(outDir + "/" + fl.first + ".pfs", meta)) continue;
        vector<vector<double>> fr; vector<double> reach, evn; parse(meta, fr, reach, evn);
        size_t ea = meta.find("\"ev\":[") + 6; double e0 = atof(meta.c_str() + ea), e1 = atof(meta.c_str() + meta.find(',', ea) + 1), sc = jnum(meta, "score"); int w = fl.second;
        char b[256]; snprintf(b, sizeof b, "%s,%d,%.0f,%.3f,%.0f,%.3f,%.3f", fl.first.c_str(), w, jnum(meta, "iters"), sc, jnum(meta, "secs"), e0, e1); string r = b;
        for (size_t d = 0; d < decs.size(); d++) for (size_t a = 0; a < decs[d].acts.size(); a++) { double v = d < fr.size() && a < fr[d].size() ? fr[d][a] : 0; snprintf(b, sizeof b, ",%.2f", v * 100); r += b;
            if (d < fr.size() && a < fr[d].size()) decs[d].sum[a] += w * reach[d] * v; }
        for (size_t d = 0; d < decs.size() && d < fr.size(); d++) { decs[d].mass += w * reach[d]; decs[d].evSum += w * reach[d] * evn[d]; }
        rows.push_back(r); wAll += w; evA[0] += w * e0; evA[1] += w * e1; scA += w * sc; done++; }
    if (!done) return;
    string hdr = "flop,weight,iterations,exploitability % of pot,seconds,EV " + pname[0] + ",EV " + pname[1];
    for (auto& D : decs) for (auto& a : D.acts) hdr += "," + D.name + " " + a + " %";
    char b[256]; snprintf(b, sizeof b, "ALL (weighted),%.0f,,%.3f,,%.3f,%.3f", wAll, scA / wAll, evA[0] / wAll, evA[1] / wAll); string all = b;
    for (auto& D : decs) for (size_t a = 0; a < D.acts.size(); a++) { if (D.mass > 0) { snprintf(b, sizeof b, ",%.2f", D.sum[a] / D.mass * 100); all += b; } else all += ","; }
    ofstream w(outDir + "/report.csv"); w << hdr << "\n" << all << "\n"; for (auto& r : rows) w << r << "\n";
}
static int batchMain(const string& jobPath) {
    g_noPause = true;
#ifdef _WIN32
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);      // keep the computer awake for the whole run (the screen may still switch off)
#endif
    auto fail = [](const string& m) { fprintf(stderr, "\n%s\n", m.c_str()); return 1; };
    ifstream jf(jobPath); if (!jf) return fail("Could not open the job file: " + jobPath);
    string base = fs::absolute(fs::path(jobPath)).parent_path().string(), line, spot, name = "run", flopsFile, outDir; double target = 0.5; int maxIters = 500, threads = 0, saveTurns = 1, limit = 0; double memMB = floor(physMemMB() * 0.8);
    while (getline(jf, line)) { string raw = line; size_t h = line.find('#'); if (h != string::npos) line = line.substr(0, h); size_t eq = line.find('='); if (eq == string::npos) continue;
        string k = lower(trim(line.substr(0, eq))), v = trim(line.substr(eq + 1));
        if (k == "run_name") name = v; else if (k == "run_flops") flopsFile = v; else if (k == "run_output") outDir = v; else if (k == "run_target") target = atof(v.c_str()); else if (k == "run_max_iterations") maxIters = atoi(v.c_str());
        else if (k == "run_threads") threads = atoi(v.c_str()); else if (k == "run_save_turns") saveTurns = atoi(v.c_str()); else if (k == "run_memory_mb") memMB = atof(v.c_str()); else if (k == "run_first") limit = atoi(v.c_str());
        else if (k == "board") continue; else spot += trim(raw) + "\n"; }
    if (flopsFile.empty()) return fail("The job file needs a run_flops line naming the flop list.");
    auto under = [&](const string& p) { fs::path q(p); return q.is_absolute() ? q.string() : (fs::path(base) / q).string(); };
    flopsFile = under(flopsFile); if (outDir.empty()) outDir = "solves/" + name; outDir = under(outDir);
    if (threads <= 0) threads = (int)max(1u, thread::hardware_concurrency());
    vector<pair<string, int>> flops; { ifstream ff(flopsFile); if (!ff) return fail("Could not open the flop list: " + flopsFile);
        while (getline(ff, line)) { size_t h = line.find('#'); if (h != string::npos) line = line.substr(0, h); line = trim(line); if (line.empty()) continue;
            size_t c = line.find_first_of(":,"); string fl = trim(c == string::npos ? line : line.substr(0, c)); int w = c == string::npos ? 1 : atoi(line.c_str() + c + 1);
            string cl; for (char ch : fl) if (!isspace((unsigned char)ch)) cl += ch; if (cl.size() != 6 || cardOf(cl.substr(0, 2)) < 0 || cardOf(cl.substr(2, 2)) < 0 || cardOf(cl.substr(4, 2)) < 0) continue;      // a header line or anything that is not a flop
            for (int x = 0; x < 6; x += 2) { cl[x] = (char)toupper(cl[x]); cl[x + 1] = (char)tolower(cl[x + 1]); } flops.push_back({cl, w > 0 ? w : 1}); } }
    if (flops.empty()) return fail("No flops were found in " + flopsFile);
    if (limit > 0 && limit < (int)flops.size()) flops.resize(limit);
    std::error_code ec; fs::create_directories(outDir, ec); if (!fs::is_directory(outDir)) return fail("Could not make the folder " + outDir);
    { ofstream w(outDir + "/job.txt"); w << "run_name = " << name << "\nrun_total = " << flops.size() << "\nrun_target = " << target << "\nrun_max_iterations = " << maxIters << "\n" << spot; }
    { istringstream sp(spot + "board = 2c 3d 4h\n"); stringstream keep; string l; while (getline(sp, l)) { size_t eq = l.find('='); if (eq != string::npos && lower(trim(l.substr(0, eq))).rfind("range_", 0) == 0) { string nm = trim(l.substr(0, eq)).substr(6); for (auto& c : nm) c = (char)toupper(c); static int k = 0; if (k < MAXN) pname[k++] = nm; } } }
    int total = (int)flops.size(), already = 0; for (auto& f : flops) if (fs::exists(outDir + "/" + f.first + ".pfs")) already++;
    printf("Flop-list run: %s\n  %d flops (%d already solved), target %.3g%% of pot, at most %d iterations, %d threads, memory limit %.0f MB\n  Saving to: %s\n  You can close this window to stop. Start it again and it carries on with the next flop.\n\n", name.c_str(), total, already, target, maxIters, threads, memMB, outDir.c_str()); fflush(stdout);
    double tRun = nowSecs(); int ran = 0, failed = 0; string spotTmp = outDir + "/_spot.tmp";
    for (int i = 0; i < total; i++) { const string& fl = flops[i].first; string out = outDir + "/" + fl + ".pfs"; if (fs::exists(out)) continue;
        string est; if (ran > 0) { int left = 0; for (int j = i; j < total; j++) if (!fs::exists(outDir + "/" + flops[j].first + ".pfs")) left++; est = ", about " + hms((nowSecs() - tRun) / ran * left) + " left"; }
        printf("[%d/%d] %s (weight %d)%s\n", i + 1, total, fl.c_str(), flops[i].second, est.c_str()); fflush(stdout);
        { ofstream w(spotTmp, ios::binary); w << "board = " << fl.substr(0, 2) << " " << fl.substr(2, 2) << " " << fl.substr(4, 2) << "\n" << spot; }
        char tg[32], mi[32], th[32], mm[32], wt[32], st[8]; snprintf(tg, 32, "%.6g", target); snprintf(mi, 32, "%d", maxIters); snprintf(th, 32, "%d", threads); snprintf(mm, 32, "%.0f", memMB); snprintf(wt, 32, "%d", flops[i].second); snprintf(st, 8, "%d", saveTurns);
        int code = runChild({selfPathG, "--solve1", spotTmp, out, th, tg, mi, mm, wt, st});
        if (code != 0) { failed++; printf("\n    This flop failed (code %d) and was skipped.\n", code); fflush(stdout); if (code == 2 || code == 3 || code == 4 || failed >= 3) { fs::remove(spotTmp, ec); return fail("Stopping the run: the same problem would hit every flop. Fix it and start again; solved flops are kept."); } }
        else { ran++; writeReport(outDir, flops); } }
    fs::remove(spotTmp, ec); writeReport(outDir, flops);
    int have = 0; for (auto& f : flops) if (fs::exists(outDir + "/" + f.first + ".pfs")) have++;
    printf("\nFinished: %d of %d flops saved in %s\n  report.csv in that folder has every flop and the weighted totals.\n  Open the solver and tap Saved solves to browse them.\n", have, total, outDir.c_str()); fflush(stdout);
    return 0;
}
int main(int argc, char** argv) {
#ifdef _WIN32
    WSADATA wd; WSAStartup(MAKEWORD(2, 2), &wd);
    { char b[MAX_PATH]; GetModuleFileNameA(NULL, b, MAX_PATH); selfPath = b; }
#else
    signal(SIGPIPE, SIG_IGN); signal(SIGCHLD, getenv("PFS_GPU_ANY") ? SIG_DFL : SIG_IGN);
    { char b[4096]; ssize_t k = readlink("/proc/self/exe", b, sizeof b - 1); selfPath = k > 0 ? string(b, k) : argv[0]; }
#endif
    if (argc >= 2 && string(argv[1]) == "--solve1") return solveOneSafe(argc, argv);
    if (argc >= 2 && string(argv[1]) == "--time1") return timeOne(argc, argv);
    if (argc >= 3 && string(argv[1]) == "--gpuprof") { g_noPause = true; string dir = exeDir(), out = dir + "/gpu_prof_result.txt"; const string th = to_string(max(1u, thread::hardware_concurrency())); { ofstream f(out);
#ifdef _WIN32
            SYSTEM_POWER_STATUS ps; if (GetSystemPowerStatus(&ps)) f << "plugged in: " << (int)ps.ACLineStatus << ", battery " << (int)ps.BatteryLifePercent << "%\n";
#endif
        }
        ifstream vf(argv[2]); string ln; while (getline(vf, ln)) { ln = trim(ln); size_t b1 = ln.find('|'); if (b1 == string::npos) continue; size_t b2 = ln.find('|', b1 + 1); string spot = trim(ln.substr(0, b1)), it = trim(ln.substr(b1 + 1, b2 - b1 - 1)), ex = trim(ln.substr(b2 + 1)), label = ln; for (auto& c : ex) if (c == ';') c = '\n';
            ifstream f(dir + "/test/" + spot, ios::binary); stringstream ss; ss << f.rdbuf(); string t = dir + "/test/_run.tmp"; { ofstream w(t, ios::binary); w << ss.str() << "\n" << ex << "\n"; } runChild({selfPathG, "--time1", t, out, label, th, it, "0"}); }
        ofstream f(out, ios::app); f << "finished\n"; printf("\nDone.\n"); return 0; }
    if (argc >= 2 && string(argv[1]) == "--gputest") { g_noPause = true; string dir = exeDir(), out = dir + "/gpu_test_result.txt"; const string th = to_string(max(1u, thread::hardware_concurrency())); { GpuDev g; bool ok = gpuPick(g); ofstream f(out); f << (ok ? g.name + ", " + to_string((int)(g.mem / 1048576)) + " MB, largest block " + to_string((int)(g.maxAlloc / 1048576)) + " MB" : string("no graphics card found")) << ", " << th << " threads\n"; }
        printf("Speed test: the same spots on the processor and on the graphics card.\nTakes a few minutes. Close other heavy programs and plug the laptop in.\n\n"); fflush(stdout);
        auto go = [&](const string& spot, const string& extra, const string& label, int iters, double target) { ifstream f(dir + "/test/" + spot, ios::binary); stringstream ss; ss << f.rdbuf(); string t = dir + "/test/_run.tmp"; { ofstream w(t, ios::binary); w << ss.str() << "\n" << extra << "\n"; } char tg[32]; snprintf(tg, 32, "%.4g", target); runChild({selfPathG, "--time1", t, out, label, th, to_string(iters), tg}); std::error_code ec; fs::remove(t, ec); };
        go("turn.spot", "", "turn, processor", 100, 0); go("turn.spot", "gpu = 1", "turn, card", 100, 0);
        for (const char* mb : {"96"}) go("flop.spot", string("gpu = 1\ngpu_batch_mb = ") + mb, "flop, card", 20, 0);
        go("flop.spot", "", "flop, processor", 10, 0);
        go("detailed.spot", "gpu = 1", "Detailed flop, card", 10, 0); go("detailed.spot", "", "Detailed flop, processor", 5, 0);
        go("detailed.spot", "gpu = 1", "Detailed flop to 0.5%, card", 0, 0.5);
        { ofstream f(out, ios::app); f << "finished\n"; } printf("\nDone. The results are in gpu_test_result.txt\n"); return 0; }
    if (argc >= 3 && string(argv[1]) == "--batch") { int rc = batchMain(argv[2]);
#ifdef _WIN32
        printf("\nPress Enter to close this window."); fflush(stdout); getchar();
#endif
        return rc; }
    bool engine = false, browser = true; int port = 0;
    for (int i = 1; i < argc; i++) { string a = argv[i]; if (a == "--engine") engine = true; else if (a == "--port" && i + 1 < argc) port = atoi(argv[++i]); else if (a == "--no-browser") browser = false; }
    if (engine) return engineMain(port);
    sock_t ls = INVALID_SOCKET; int base = port > 0 ? port : 8777;
    for (int k = 0; k < 20 && ls == INVALID_SOCKET; k++) { port = base + k; ls = listenOn(port); }
    if (ls == INVALID_SOCKET) { fprintf(stderr, "Could not open a local port for the app.\n"); return 1; }
    int cores = (int)max(1u, thread::hardware_concurrency()); double memMB = floor(physMemMB() * 0.8);
    string url = "http://localhost:" + to_string(port) + "/";
    printf("Postflop Solver is running.\n\n  Open in your browser:  %s\n\n  %d cores, memory limit %.0f MB.\n  Keep this window open while you use the solver. Close it to quit.\n", url.c_str(), cores, memMB); fflush(stdout);
#ifdef _WIN32
    if (browser) ShellExecuteA(NULL, "open", url.c_str(), NULL, NULL, SW_SHOWNORMAL);
#endif
    GpuDev gd; bool hasGpu = gpuPick(gd); if (hasGpu) printf("  Graphics card: %s, %.1f GB.\n", gd.name.c_str(), gd.mem / 1073741824.0); else printf("  No separate graphics card found: solving on the processor.\n"); fflush(stdout);
    string page = PAGE_HTML; { string nm = gd.name; for (const char* pre : {"NVIDIA ", "GeForce "}) if (nm.rfind(pre, 0) == 0) nm = nm.substr(strlen(pre)); char b[400]; snprintf(b, sizeof b, "{\"cores\":%d,\"memMB\":%.0f,\"gpu\":\"%s\"}", cores, memMB, hasGpu ? jsonEsc(nm).c_str() : ""); size_t at = page.find("/*NATIVE_INFO*/null"); if (at != string::npos) page.replace(at, 19, b); }
    vector<int> kids;
    for (;;) {
        sock_t c = ::accept(ls, nullptr, nullptr); if (c == INVALID_SOCKET) continue;
        string method, path, body;
        if (readReq(c, method, path, body)) {
            string r = route(path);
            if (r == "/" || r == "/index.html") respond(c, 200, "text/html; charset=utf-8", page);
            else if (r == "/spawn") { int p = 0; sock_t t = listenOn(p); if (t != INVALID_SOCKET) CLOSESOCK(t);
                if (p && startEngine(p)) { kids.push_back(p); respond(c, 200, "text/plain", to_string(p)); } else respond(c, 500, "text/plain", "Could not start a solver process."); }
            else if (r == "/saved") {      // every flop-list run in the solves folder, with the short summary of each saved flop
                string o = "["; std::error_code ec; string root = exeDir() + "/solves"; bool f1 = true; vector<string> runs;
                if (fs::is_directory(root, ec)) for (auto& d : fs::directory_iterator(root, ec)) if (d.is_directory(ec)) runs.push_back(d.path().filename().string());
                sort(runs.begin(), runs.end());
                for (auto& rn : runs) { vector<string> fl; for (auto& e : fs::directory_iterator(root + "/" + rn, ec)) if (e.path().extension() == ".pfs") fl.push_back(e.path().stem().string());
                    sort(fl.begin(), fl.end()); string items; for (auto& x : fl) { string meta; if (!readMeta(root + "/" + rn + "/" + x + ".pfs", meta)) continue; items += string(items.empty() ? "" : ",") + "{\"flop\":\"" + jsonEsc(x) + "\",\"meta\":" + meta + "}"; }
                    int total = 0; string nms; { ifstream jf(root + "/" + rn + "/job.txt"); string l; while (getline(jf, l)) { size_t eq = l.find('='); if (eq == string::npos) continue; string k = lower(trim(l.substr(0, eq)));
                        if (k == "run_total") total = atoi(l.c_str() + eq + 1); else if (k.rfind("range_", 0) == 0) { string nm = trim(l.substr(0, eq)).substr(6); for (auto& ch : nm) ch = (char)toupper(ch); nms += string(nms.empty() ? "" : ",") + "\"" + jsonEsc(nm) + "\""; } } }
                    if (items.empty() && total == 0) continue;
                    o += string(f1 ? "" : ",") + "{\"run\":\"" + jsonEsc(rn) + "\",\"total\":" + to_string(total) + ",\"names\":[" + nms + "],\"flops\":[" + items + "]}"; f1 = false; }
                respond(c, 200, "application/json", o + "]"); }
            else if (r == "/savedfile") {
                auto dec = [](const string& s) { string o; for (size_t i = 0; i < s.size(); i++) { if (s[i] == '%' && i + 2 < s.size()) { o += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; } else o += s[i] == '+' ? ' ' : s[i]; } return o; };
                string rn = dec(qp(path, "run")), fl = dec(qp(path, "flop")); auto bad = [](const string& s) { return s.empty() || s.find("..") != string::npos || s.find('/') != string::npos || s.find('\\') != string::npos || s.find(':') != string::npos; };
                string body2; if (!bad(rn) && !bad(fl)) { ifstream f(exeDir() + "/solves/" + rn + "/" + fl + ".pfs", ios::binary); stringstream ss; ss << f.rdbuf(); body2 = ss.str(); }
                if (body2.empty()) respond(c, 404, "text/plain", "That saved flop was not found."); else respond(c, 200, "application/octet-stream", body2); }
            else if (r == "/runlist") {      // start a flop-list run in its own window; the body is the flop list, a divider line, then the job
                auto dec = [](const string& s) { string o; for (size_t i = 0; i < s.size(); i++) { if (s[i] == '%' && i + 2 < s.size()) { o += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; } else o += s[i] == '+' ? ' ' : s[i]; } return o; };
                string nm; for (char ch : dec(qp(path, "name"))) if (isalnum((unsigned char)ch) || ch == ' ' || ch == '.' || ch == '_' || ch == '-') nm += ch; nm = trim(nm); while (!nm.empty() && nm.back() == '.') nm.pop_back();
                size_t cut = body.find("\n===JOB===\n");
                if (nm.empty() || cut == string::npos) respond(c, 400, "text/plain", "The run needs a name.");
                else { std::error_code ec; string dir = exeDir() + "/solves/" + nm; fs::create_directories(dir, ec);
                    string fp = dir + "/flops.txt", jp = dir + "/run.job.txt"; { ofstream w(fp); w << body.substr(0, cut) << "\n"; } { ofstream w(jp); w << "run_flops = flops.txt\nrun_output = .\n" << body.substr(cut + 11); }
                    bool ok = fs::exists(jp);
#ifdef _WIN32
                    if (ok) { string cl = "\"" + selfPath + "\" --batch \"" + jp + "\""; STARTUPINFOA si; memset(&si, 0, sizeof si); si.cb = sizeof si; PROCESS_INFORMATION pi;
                        ok = CreateProcessA(NULL, &cl[0], NULL, NULL, FALSE, CREATE_NEW_CONSOLE, NULL, NULL, &si, &pi) != 0; if (ok) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); } }
#else
                    if (ok) { pid_t pid = fork(); if (pid == 0) { string lg = dir + "/run.log"; FILE* f = freopen(lg.c_str(), "w", stdout); (void)f; execl(selfPath.c_str(), selfPath.c_str(), "--batch", jp.c_str(), (char*)nullptr); _exit(3); } ok = pid > 0; }
#endif
                    if (ok) respond(c, 200, "text/plain", "ok"); else respond(c, 500, "text/plain", "Could not start the run. Check that the solver's folder can be written to."); } }
            else if (r == "/reset") { for (int p : kids) poke(p, "POST /quit HTTP/1.1\r\nHost: x\r\nContent-Length: 0\r\n\r\n"); kids.clear(); respond(c, 200, "text/plain", "ok"); }
            else respond(c, 404, "text/plain", "not found");
        }
        CLOSESOCK(c);
    }
}
