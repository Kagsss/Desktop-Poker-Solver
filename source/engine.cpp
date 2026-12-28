// Postflop solver for 2 or 3 players, flop / turn / river. Discounted CFR with exact card removal.
// Build: g++ -O3 -std=c++17 -pthread solver3.cpp viewer3.cpp -o solver
#include "common.h"
#include <stdexcept>
#include "pool.h"
#if defined(__AVX2__) && defined(__FMA__) && !defined(__wasm__)
#include <immintrin.h>
#endif

static const int MAXN = 3;
static int N = 2;
struct Hand { uint8_t a, b; float w; };
static vector<Hand> hands[MAXN];
// Omaha: K hole cards (4, 5 or 6), kept in ascending order. hands[] still holds each hand's weight.
static int K = 2, POTLIMIT = 0;
struct HandO { uint8_t c[6]; };
static vector<HandO> handsO[2];
static vector<uint32_t> subTab[2];          // per hand: where each of its card subsets lives in the removal table
static int NSUB = 0, subHi[64], subPc[64]; static uint32_t subOff[8], CH[53][8]; static size_t WSIZE = 0; static double subSign[64];
static int nH[MAXN], maxNH;
static string pname[MAXN];
static vector<int> cardHands[MAXN][52], sameIdx2[2], swp[MAXN][4][4];
static vector<int> board;
static int n0, maxDepth;
static bool onBoard[52];
static int slot1[52], rep1[52], slot2[52][52], rep2[52][52], nSlots[3] = {1, 0, 0}, suitCls[4];

static double POT = 100, STACK = 900, ALLIN_THR = 0.67, TARGET = 0.3, MAXMEM = 0;
static int RAISE_CAP = 1, ITERS = 1000, CHECK_EVERY = 10, THREADS = 0, ISO = 1, EXPORT_STREETS = 2, COMP = 0, LEAN = 0, PREVAGG = -1, FORCEBET = -1;
static double DCFR_A = 1.5, DCFR_NEG = 0.5, DCFR_G = 5.0;      // discounting: positive-regret power, negative-regret factor, strategy power
static vector<double> betSz[3][MAXN], raiseSz[3][MAXN], donkSz[3];
static bool donkSet[3] = {false, false, false}, checkSet = false;

struct SD { vector<uint16_t> ord[MAXN]; vector<uint32_t> ordO[2]; vector<int> str[MAXN]; vector<uint8_t> ca[MAXN], cb[MAXN]; };
static vector<SD> sdTab;
static inline int sdKey(int depth, const int* dealt) {
    if (depth == 0) return 0;
    if (depth == 1) return dealt[0];
    int a = min(dealt[0], dealt[1]), b = max(dealt[0], dealt[1]); return a * 52 + b;
}

// ---------------------------------------------------------------- tree
enum { ACTION = 0, CHANCE = 1, TERMINAL = 2 };
struct Node {
    int type = 0, player = 0, depth = 0, active = 0;
    double commit[MAXN] = {0, 0, 0};
    vector<int> child; vector<string> label; vector<char> isFold;
    float* reg = nullptr; float* ss = nullptr; int16_t* reg16 = nullptr; int16_t* ss16 = nullptr; float* regSc = nullptr; float* ssSc = nullptr;
    vector<vector<float>> rec;              // acting player: reach, strategy, EV per action
    vector<vector<float>> aux[MAXN];        // every player: reach, EV, equity
};
static vector<Node> nodes;
struct State { int depth; double commit[MAXN]; bool folded[MAXN], acted[MAXN]; double bet, base, lastInc; bool opened; int raises, cur, prevAgg, agg; };
static string fmt(double x) { char b[64]; snprintf(b, sizeof b, "%.10g", round(x * 100) / 100); return b; }
static int nextToAct(const State& s, int from) {
    for (int k = 1; k <= N; k++) { int q = (from + k) % N; if (!s.folded[q] && s.commit[q] < STACK - 1e-9 && (!s.acted[q] || s.commit[q] < s.bet - 1e-9)) return q; }
    return -1;
}
static int newNode(const State& s, int type) {
    int id = (int)nodes.size(); nodes.emplace_back(); Node& n = nodes[id];
    n.type = type; n.depth = s.depth;
    for (int p = 0; p < N; p++) { n.commit[p] = s.commit[p]; if (!s.folded[p]) n.active |= 1 << p; }
    return id;
}
static int buildAction(State s);
static int streetEnd(State s) {
    if (s.depth == maxDepth) return newNode(s, TERMINAL);
    int id = newNode(s, CHANCE);
    State t = s; t.depth++; t.base = s.bet; t.opened = false; t.raises = 0; t.lastInc = 0; t.prevAgg = s.agg; t.agg = -1;
    for (int p = 0; p < N; p++) t.acted[p] = false;
    t.cur = -1; for (int p = 0; p < N; p++) if (!t.folded[p]) { t.cur = p; break; }
    // a street with no bet sizes for anyone is dealt and skipped: no decision points are stored for it
    int st = n0 - 3 + t.depth; bool none = st <= 2 && !(donkSet[st] && !donkSz[st].empty()); for (int p = 0; p < N && none; p++) if (!betSz[st][p].empty()) none = false;
    int c = (s.bet >= STACK - 1e-9 || none) ? streetEnd(t) : buildAction(t);
    nodes[id].child.push_back(c);
    return id;
}
static int buildAction(State s) {
    int id = newNode(s, ACTION); int p = s.cur, street = n0 - 3 + s.depth; nodes[id].player = p;
    double pot = POT; for (int q = 0; q < N; q++) pot += s.commit[q];
    vector<int> ch; vector<string> lb; vector<char> fo;
    auto sizesTo = [&](const vector<double>& sizes, double from, double potRef, double minTo) {
        vector<double> out; const double cap = POTLIMIT ? min(STACK, from + potRef) : STACK;      // pot limit: no bet or raise bigger than the pot
        for (double f : sizes) {
            double to = f < 0 ? STACK : from + f * potRef; to = max(to, minTo);
            if (to >= STACK - 1e-9 || (to - s.base) >= ALLIN_THR * (STACK - s.base)) to = STACK;
            if (to > cap) to = cap;
            bool dup = false; for (double x : out) if (fabs(x - to) < 1e-6) dup = true;
            if (!dup) out.push_back(to);
        }
        sort(out.begin(), out.end()); return out;
    };
    auto go = [&](State t, const string& l, bool fold) {
        t.acted[p] = true; int alive = 0; for (int q = 0; q < N; q++) alive += !t.folded[q];
        int c;
        if (alive == 1) c = newNode(t, TERMINAL);
        else { t.cur = nextToAct(t, p); c = t.cur < 0 ? streetEnd(t) : buildAction(t); }
        ch.push_back(c); lb.push_back(l); fo.push_back(fold);
    };
    if (s.commit[p] < s.bet - 1e-9) {
        { State t = s; t.folded[p] = true; go(t, "Fold", true); }
        { State t = s; t.commit[p] = s.bet; go(t, "Call", false); }
        if (s.bet < STACK - 1e-9 && s.raises < RAISE_CAP)
            for (double to : sizesTo(raiseSz[street][p], s.bet, pot + (s.bet - s.commit[p]), s.bet + max(s.lastInc, 1e-6))) {
                State t = s; t.commit[p] = to; t.lastInc = to - s.bet; t.bet = to; t.raises++; t.agg = p; for (int q = 0; q < N; q++) t.acted[q] = false;
                int pct = (int)lround(100 * (to - s.bet) / (pot + s.bet - s.commit[p]));
                go(t, (fabs(to - STACK) < 1e-9 ? string("AI") : "R" + to_string(pct)) + "|" + fmt(to - s.base), false);
            }
    } else {
        bool donk0 = donkSet[street] && s.prevAgg > p && !s.folded[s.prevAgg];
        bool forced = FORCEBET == p && s.depth == 0 && !s.opened && !donk0 && !betSz[street][p].empty();
        if (!forced) { State t = s; go(t, "Check", false); }
        bool donk = donkSet[street] && s.prevAgg > p && !s.folded[s.prevAgg];     // leading into the previous street's aggressor
        for (double to : sizesTo(donk ? donkSz[street] : betSz[street][p], s.base, pot, s.base + 1e-6)) {
            State t = s; t.commit[p] = to; t.lastInc = to - s.base; t.bet = to; t.opened = true; t.agg = p; for (int q = 0; q < N; q++) t.acted[q] = false;
            int pct = (int)lround(100 * (to - s.base) / pot);
            go(t, (fabs(to - STACK) < 1e-9 ? string("AI") : "B" + to_string(pct)) + "|" + fmt(to - s.base), false);
        }
    }
    Node& n = nodes[id]; n.child = ch; n.label = lb; n.isFold = fo;
    return id;
}

// ---------------------------------------------------------------- terminal values
// Two players: plain sums with card removal.
static void allWeight2(int i, const float* const* reach, float* out) {
    int o = 1 - i; const float* ro = reach[o]; double cs[52] = {0}; double tot = 0;
    const Hand* ho = hands[o].data();
    for (int h = 0; h < nH[o]; h++) { float r = ro[h]; if (r == 0) continue; tot += r; cs[ho[h].a] += r; cs[ho[h].b] += r; }
    const Hand* hp = hands[i].data(); const int* same = sameIdx2[i].data();      // sums and the subtraction stay in double: a small legal remainder next to a large blocked weight must survive
    for (int h = 0; h < nH[i]; h++) { double v = tot - cs[hp[h].a] - cs[hp[h].b]; if (same[h] >= 0) v += ro[same[h]]; out[h] = (float)v; }
}
static void showdown2(int i, const SD& sd, const float* const* reach, float* out, float T, float c, float* all) {
    // One sweep through both players' hands in strength order. For each of our hands it collects the weight of
    // opponent hands that are weaker, and weaker-or-equal; carrying the second sum to the end gives the total.
    int o = 1 - i, np = (int)sd.ord[i].size(), no = (int)sd.ord[o].size(); const float* ro = reach[o];
    const uint16_t* op = sd.ord[i].data(); const uint16_t* oo = sd.ord[o].data(); const int* sp = sd.str[i].data(); const int* so = sd.str[o].data();
    const uint8_t* pa = sd.ca[i].data(); const uint8_t* pb = sd.cb[i].data();
    const uint8_t* oa = sd.ca[o].data(); const uint8_t* ob = sd.cb[o].data();
    const int* same = sameIdx2[i].data();
    memset(out, 0, sizeof(float) * nH[i]); memset(all, 0, sizeof(float) * nH[i]);
    double cs[52] = {0}; double sum = 0; int j = 0, x = 0;
    while (x < np) {
        const int s = sp[x];
        while (j < no && so[j] < s) { float r = ro[oo[j]]; sum += r; cs[oa[j]] += r; cs[ob[j]] += r; j++; }      // strictly weaker hands
        const int x0 = x;
        for (; x < np && sp[x] == s; x++) { int h = op[x]; out[h] = (float)(sum - cs[pa[x]] - cs[pb[x]]); }
        while (j < no && so[j] == s) { float r = ro[oo[j]]; sum += r; cs[oa[j]] += r; cs[ob[j]] += r; j++; }     // hands of exactly our strength
        for (int y = x0; y < x; y++) { int h = op[y]; all[h] = (float)(sum - cs[pa[y]] - cs[pb[y]]); }
    }
    while (j < no) { float r = ro[oo[j]]; sum += r; cs[oa[j]] += r; cs[ob[j]] += r; j++; }
    const double sumE = sum; const double* csE = cs;
    const float hT = 0.5f * T;
    for (int x = 0; x < np; x++) {
        int h = op[x]; float sm = same[h] >= 0 ? ro[same[h]] : 0.0f;       // the identical combo was subtracted twice
        float less = out[h], le = all[h] + sm, al = (float)(sumE - csE[pa[x]] - csE[pb[x]] + sm);
        out[h] = hT * (less + le) - c * al;                                    // win the pot against weaker hands, split it on ties
        all[h] = al;
    }
}
// Omaha, two players. An opponent hand is possible when it shares no card with ours. With K cards each that is counted by
// inclusion-exclusion: total weight, minus the weight holding each one of our cards, plus each pair of them, and so on.
// The table W holds the opponent weight for every set of 1 to K-1 cards; the full K-card set is the identical hand.
static void initOmaha() {
    for (int n = 0; n <= 52; n++) for (int k = 0; k < 8; k++) CH[n][k] = k == 0 ? 1 : n == 0 ? 0 : CH[n - 1][k - 1] + CH[n - 1][k];
    subOff[1] = 0; for (int sz = 1; sz < K; sz++) subOff[sz + 1] = subOff[sz] + CH[52][sz];
    WSIZE = subOff[K]; NSUB = (1 << K) - 2;
    for (int m = 1; m < (1 << K); m++) { subHi[m] = 31 - __builtin_clz(m); subPc[m] = __builtin_popcount(m); subSign[m] = (subPc[m] & 1) ? -1.0 : 1.0; }
}
static inline void subIdx(const uint8_t* c, uint32_t* idx) {      // idx[m-1] for every subset m of the K cards except the empty and the full one
    uint32_t val[64]; val[0] = 0; const int full = (1 << K) - 1;
    for (int m = 1; m < full; m++) { int j = subHi[m], sz = subPc[m]; val[m] = val[m ^ (1 << j)] + CH[c[j]][sz]; idx[m - 1] = subOff[sz] + val[m]; }
}
static thread_local vector<double> tlsW;
static inline double* cleanW() { if (tlsW.size() != WSIZE) tlsW.assign(WSIZE, 0.0); else memset(tlsW.data(), 0, WSIZE * sizeof(double)); return tlsW.data(); }
static void allWeightOd(int i, const float* const* reach, double* out) {
    int o = 1 - i; const float* ro = reach[o]; double* W = cleanW(); double tot = 0; const int ns = NSUB;
    const uint32_t* to = subTab[o].data();
    for (int h = 0; h < nH[o]; h++) { float r = ro[h]; if (r == 0) continue; tot += r; const uint32_t* ix = to + (size_t)h * ns; for (int m = 0; m < ns; m++) W[ix[m]] += r; }
    const uint32_t* ti = subTab[i].data(); const int* same = sameIdx2[i].data(); const double fs = (K & 1) ? -1.0 : 1.0;
    for (int h = 0; h < nH[i]; h++) { const uint32_t* ix = ti + (size_t)h * ns; double v = tot; for (int m = 0; m < ns; m++) v += subSign[m + 1] * W[ix[m]]; if (same[h] >= 0) v += fs * ro[same[h]]; out[h] = v; }
}
static void allWeightO(int i, const float* const* reach, float* out) {
    static thread_local vector<double> t; t.resize(nH[i]); allWeightOd(i, reach, t.data()); for (int h = 0; h < nH[i]; h++) out[h] = (float)t[h];
}
static void showdownO(int i, const SD& sd, const float* const* reach, float* out, float T, float c, float* all) {
    int o = 1 - i, np = (int)sd.ordO[i].size(), no = (int)sd.ordO[o].size(); const float* ro = reach[o]; const int ns = NSUB;
    const uint32_t* op = sd.ordO[i].data(); const uint32_t* oo = sd.ordO[o].data(); const int* sp = sd.str[i].data(); const int* so = sd.str[o].data();
    const uint32_t* ti = subTab[i].data(); const uint32_t* to = subTab[o].data(); const int* same = sameIdx2[i].data();
    memset(out, 0, sizeof(float) * nH[i]); memset(all, 0, sizeof(float) * nH[i]);
    double* W = cleanW(); double sum = 0; int j = 0, x = 0; const double fs = (K & 1) ? -1.0 : 1.0;
    auto add = [&](int g) { float r = ro[g]; if (r == 0) return; sum += r; const uint32_t* ix = to + (size_t)g * ns; for (int m = 0; m < ns; m++) W[ix[m]] += r; };
    auto qry = [&](int h) -> double { const uint32_t* ix = ti + (size_t)h * ns; double v = sum; for (int m = 0; m < ns; m++) v += subSign[m + 1] * W[ix[m]]; return v; };
    while (x < np) {
        const int s = sp[x];
        while (j < no && so[j] < s) add(oo[j++]);                                   // strictly weaker hands
        const int x0 = x;
        for (; x < np && sp[x] == s; x++) out[op[x]] = (float)qry(op[x]);
        const int j0 = j;
        while (j < no && so[j] == s) add(oo[j++]);                                  // hands of exactly our strength
        if (j == j0) { for (int y = x0; y < x; y++) all[op[y]] = out[op[y]]; }
        else for (int y = x0; y < x; y++) { int h = op[y]; double v = qry(h); if (same[h] >= 0) v += fs * ro[same[h]]; all[h] = (float)v; }
    }
    while (j < no) add(oo[j++]);
    const float hT = 0.5f * T;
    for (int y = 0; y < np; y++) {
        int h = op[y]; double al = qry(h); if (same[h] >= 0) al += fs * ro[same[h]];
        out[h] = hT * (out[h] + all[h]) - c * (float)al; all[h] = (float)al;
    }
}
// Three players: sums over pairs of opponent hands that share no card with each other or with ours.
struct WSet {
    float S, c1[52], c2[52][52]; int nt; uint16_t touched[1326];      // single precision: twice the SIMD width, half the memory traffic
    // only the combos that were added need wiping, not the whole 52x52 table
    void clear() { for (int x = 0; x < nt; x++) { int a = touched[x] / 52, b = touched[x] % 52; c2[a][b] = c2[b][a] = 0; } nt = 0; S = 0; memset(c1, 0, sizeof c1); }
};
struct PairD { float tot, d1[52]; void clear() { memset(this, 0, sizeof *this); } };
static inline void addTo(WSet& X, int a, int b, float w, PairD** ds, WSet** partners, int np) {
    for (int i = 0; i < np; i++) { float dl = w * partners[i]->c2[a][b]; ds[i]->tot += dl; ds[i]->d1[a] += dl; ds[i]->d1[b] += dl; }
    X.S += w; X.c1[a] += w; X.c1[b] += w; X.c2[a][b] += w; X.c2[b][a] += w; X.touched[X.nt++] = (uint16_t)(a * 52 + b);
}
static inline double query(const WSet& X, const WSet& Y, const PairD& D, int a, int b) {
    double sx = (double)X.S - X.c1[a] - X.c1[b] + X.c2[a][b], sy = (double)Y.S - Y.c1[a] - Y.c1[b] + Y.c2[a][b];
    float cross = 0;
    const float* xa = X.c2[a]; const float* xb = X.c2[b]; const float* ya = Y.c2[a]; const float* yb = Y.c2[b];
    #pragma omp simd reduction(+:cross)
    for (int c = 0; c < 52; c++) cross += (X.c1[c] - xa[c] - xb[c]) * (Y.c1[c] - ya[c] - yb[c]);
    double fix = (double)(X.c1[a] - xa[a] - xb[a]) * (Y.c1[a] - ya[a] - yb[a]) + (double)(X.c1[b] - xa[b] - xb[b]) * (Y.c1[b] - ya[b] - yb[b]);
    return sx * sy - ((double)cross - fix) + (double)D.tot - D.d1[a] - D.d1[b] + (double)X.c2[a][b] * Y.c2[a][b];
}
static void allWeight3(int i, const float* const* reach, float* out) {
    int j = (i + 1) % 3, k = (i + 2) % 3;
    static thread_local WSet X, Y; static thread_local PairD D; X.clear(); Y.clear(); D.clear();
    for (int h = 0; h < nH[j]; h++) if (reach[j][h] != 0) addTo(X, hands[j][h].a, hands[j][h].b, reach[j][h], nullptr, nullptr, 0);
    PairD* ds[1] = {&D}; WSet* ps[1] = {&X};
    for (int h = 0; h < nH[k]; h++) if (reach[k][h] != 0) addTo(Y, hands[k][h].a, hands[k][h].b, reach[k][h], ds, ps, 1);
    for (int h = 0; h < nH[i]; h++) out[h] = (float)query(X, Y, D, hands[i][h].a, hands[i][h].b);
}
static void showdown3(int i, int active, const SD& sd, const float* const* reach, float* out, double T, double c, const float* all) {
    int j = (i + 1) % 3, k = (i + 2) % 3; bool inJ = active >> j & 1, inK = active >> k & 1;
    static thread_local WSet Lj, Ej, Lk, Ek; static thread_local PairD dLL, dEE, dLE, dEL;   // E sets hold "weaker or equal"
    Lj.clear(); Ej.clear(); Lk.clear(); Ek.clear(); dLL.clear(); dEE.clear(); dLE.clear(); dEL.clear();
    auto addLj = [&](int h) { PairD* ds[2] = {&dLL, &dLE}; WSet* ps[2] = {&Lk, &Ek}; addTo(Lj, hands[j][h].a, hands[j][h].b, reach[j][h], ds, ps, 2); };
    auto addEj = [&](int h) { PairD* ds[2] = {&dEE, &dEL}; WSet* ps[2] = {&Ek, &Lk}; addTo(Ej, hands[j][h].a, hands[j][h].b, reach[j][h], ds, ps, 2); };
    auto addLk = [&](int h) { PairD* ds[2] = {&dLL, &dEL}; WSet* ps[2] = {&Lj, &Ej}; addTo(Lk, hands[k][h].a, hands[k][h].b, reach[k][h], ds, ps, 2); };
    auto addEk = [&](int h) { PairD* ds[2] = {&dEE, &dLE}; WSet* ps[2] = {&Ej, &Lj}; addTo(Ek, hands[k][h].a, hands[k][h].b, reach[k][h], ds, ps, 2); };
    const uint16_t* oj = sd.ord[j].data(); const int* sj = sd.str[j].data(); int nj = (int)sd.ord[j].size();
    const uint16_t* ok = sd.ord[k].data(); const int* sk = sd.str[k].data(); int nk = (int)sd.ord[k].size();
    int lj = 0, ej = 0, lk = 0, ek = 0;
    if (!inJ) { for (int h = 0; h < nH[j]; h++) if (reach[j][h] != 0) { addLj(h); addEj(h); } lj = ej = nj; }   // a folded player's hand never beats us
    if (!inK) { for (int h = 0; h < nH[k]; h++) if (reach[k][h] != 0) { addLk(h); addEk(h); } lk = ek = nk; }
    memset(out, 0, sizeof(float) * nH[i]);
    int ni = (int)sd.ord[i].size();
    for (int x = 0; x < ni; x++) {
        int h = sd.ord[i][x], s = sd.str[i][x];
        while (lj < nj && sj[lj] < s) { if (reach[j][oj[lj]] != 0) addLj(oj[lj]); lj++; }
        while (ej < nj && sj[ej] <= s) { if (reach[j][oj[ej]] != 0) addEj(oj[ej]); ej++; }
        while (lk < nk && sk[lk] < s) { if (reach[k][ok[lk]] != 0) addLk(ok[lk]); lk++; }
        while (ek < nk && sk[ek] <= s) { if (reach[k][ok[ek]] != 0) addEk(ok[ek]); ek++; }
        int a = hands[i][h].a, b = hands[i][h].b;
        // only pay for the tie terms when an opponent actually holds a hand of exactly our strength
        bool tj = ej != lj, tk = ek != lk;
        double LL = query(Lj, Lk, dLL, a, b), share = LL;
        if (tj && tk) { double EE = query(Ej, Ek, dEE, a, b), LE = query(Lj, Ek, dLE, a, b), EL = query(Ej, Lk, dEL, a, b); share = LL + ((EL - LL) + (LE - LL)) / 2 + (EE - EL - LE + LL) / 3; }
        else if (tj) share = LL + (query(Ej, Lk, dEL, a, b) - LL) / 2;
        else if (tk) share = LL + (query(Lj, Ek, dLE, a, b) - LL) / 2;
        out[h] = (float)(T * share - c * all[h]);
    }
}
static void equityRec(int i, int depth, int start, int* dealt, const float* const* reach, double* win, double* all, Arena& A) {
    auto mk = A.mark();
    if (depth == maxDepth) {
        const SD& sd = sdTab[sdKey(depth, dealt)]; float* o = A.alloc(nH[i]); float* al = A.alloc(nH[i]);
        if (K > 2) { showdownO(i, sd, reach, o, 1.0f, 0.0f, al); for (uint32_t h : sd.ordO[i]) { win[h] += o[h]; all[h] += al[h]; } }
        else { showdown2(i, sd, reach, o, 1.0f, 0.0f, al); for (uint16_t h : sd.ord[i]) { win[h] += o[h]; all[h] += al[h]; } }
    } else {
        for (int c = 0; c < 52; c++) {
            if (onBoard[c] || (depth >= 1 && c == dealt[0]) || (depth > start && c < dealt[depth - 1])) continue;
            const float* rr[2];
            for (int q = 0; q < 2; q++) { float* r2 = A.alloc(nH[q]); memcpy(r2, reach[q], sizeof(float) * nH[q]); for (int h : cardHands[q][c]) r2[h] = 0; rr[q] = r2; }
            dealt[depth] = c; equityRec(i, depth + 1, start, dealt, rr, win, all, A);
        }
    }
    A.release(mk);
}
static inline void allWeight(int i, const float* const* reach, float* out) { if (K > 2) allWeightO(i, reach, out); else if (N == 2) allWeight2(i, reach, out); else allWeight3(i, reach, out); }

// ---------------------------------------------------------------- CFR
enum { M_CFR = 0, M_BR = 1, M_EV = 2 };
struct Ctx { int i, mode, depth, slot, dealt[2]; float posD, negD, strD; int focus = 0; };
// focus: a pass along one turn card and one river card only, used to show a river spot on demand
static int focusCard[2] = {-1, -1}; static vector<vector<float>> focusRec, focusAux[MAXN];
static int exportDepth = 1;
// LEAN: streets that are never shown (the river of a flop solve) keep regrets only and play their current strategy,
// which halves their storage. Exploitability is still measured on exactly the strategies that are used.
static inline bool hasAvg(int depth) { return !LEAN || depth <= exportDepth; }
static void makeStrategy(const float* src, int nA, int n, float* s, float* tmp) {
    for (int h = 0; h < n; h++) tmp[h] = 0;
    for (int a = 0; a < nA; a++) { const float* r = src + (size_t)a * n; float* d = s + (size_t)a * n; for (int h = 0; h < n; h++) { float v = r[h] > 0 ? r[h] : 0; d[h] = v; tmp[h] += v; } }
    float u = 1.0f / nA;
    for (int h = 0; h < n; h++) tmp[h] = tmp[h] > 0 ? 1.0f / tmp[h] : 0.0f;
    for (int a = 0; a < nA; a++) { float* d = s + (size_t)a * n; for (int h = 0; h < n; h++) d[h] = tmp[h] > 0 ? d[h] * tmp[h] : u; }
}
static void makeStrategy16(const int16_t* src, int nA, int n, float* s, float* tmp) {
    for (int h = 0; h < n; h++) tmp[h] = 0;
    for (int a = 0; a < nA; a++) { const int16_t* r = src + (size_t)a * n; float* d = s + (size_t)a * n; for (int h = 0; h < n; h++) { float v = r[h] > 0 ? (float)r[h] : 0; d[h] = v; tmp[h] += v; } }
    float u = 1.0f / nA;
    for (int h = 0; h < n; h++) tmp[h] = tmp[h] > 0 ? 1.0f / tmp[h] : 0.0f;
    for (int a = 0; a < nA; a++) { float* d = s + (size_t)a * n; for (int h = 0; h < n; h++) d[h] = tmp[h] > 0 ? d[h] * tmp[h] : u; }
}
static int DITHER = 0; static uint32_t ditherSeed = 1;
static inline float maxAbs(const float* v, size_t n) { float mx = 0; for (size_t i = 0; i < n; i++) { float a = fabsf(v[i]); mx = a > mx ? a : mx; } return mx; }
// 16-bit storage. mx is the largest absolute value in v (the caller finds it while producing v, which saves a pass).
// With DITHER the rounding is randomised so that small changes are kept on average instead of being rounded away
// every time, which is what made big trees stall. seed makes the pattern repeatable from run to run.
static inline float encode16(const float* v, int16_t* dst, size_t n, float mx, uint32_t seed) {
    if (mx <= 0) { memset(dst, 0, n * sizeof(int16_t)); return 0; }
    float enc = 32767.0f / mx;
    if (!DITHER) { for (size_t i = 0; i < n; i++) { float x = v[i] * enc; dst[i] = (int16_t)(int)(x + (x >= 0 ? 0.5f : -0.5f)); } }
    else {
        const uint32_t sd = ditherSeed * 2654435761u ^ seed;
        size_t i = 0;
#if defined(__AVX2__) && defined(__FMA__) && !defined(__wasm__)
        {   // same arithmetic as the scalar loop below, 16 at a time; fmadd matches the scalar FMA contraction
            const __m256 venc = _mm256_set1_ps(enc), vscale = _mm256_set1_ps(1.0f / 16777216.0f), vmax = _mm256_set1_ps(32767.0f);
            const __m256i vsd = _mm256_set1_epi32((int)sd), vgold = _mm256_set1_epi32((int)0x9E3779B9u);
            const __m256i idx = _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7);
            for (; i + 16 <= n; i += 16) {
                __m256i qv[2];
                for (int k = 0; k < 2; k++) {
                    __m256i z = _mm256_mullo_epi32(_mm256_add_epi32(_mm256_add_epi32(idx, _mm256_set1_epi32((int)i + k * 8)), vsd), vgold);
                    __m256 r = _mm256_mul_ps(_mm256_cvtepi32_ps(_mm256_srli_epi32(z, 8)), vscale);
                    __m256 x = _mm256_fmadd_ps(_mm256_loadu_ps(v + i + k * 8), venc, r);
                    qv[k] = _mm256_cvtps_epi32(_mm256_min_ps(_mm256_floor_ps(x), vmax));
                }
                _mm256_storeu_si256((__m256i*)(dst + i), _mm256_permute4x64_epi64(_mm256_packs_epi32(qv[0], qv[1]), 0xD8));
            }
        }
#endif
        for (; i < n; i++) {
            uint32_t z = ((uint32_t)i + sd) * 0x9E3779B9u;      // golden-ratio sequence: evenly spread, one multiply
            float x = v[i] * enc + (float)(z >> 8) * (1.0f / 16777216.0f);
            int q = (int)floorf(x); dst[i] = (int16_t)(q > 32767 ? 32767 : q);
        }
    }
    return mx / 32767.0f;
}
// reach[q] for every player q, including the traverser's own reach.
// dead = some opponent cannot reach this node: all values below are zero, but our average strategy is still kept up to date.
static void trav(int ni, const Ctx& cx, const float* const* reach, float* out, Arena& A, bool dead) {
    Node& nd = nodes[ni]; const int i = cx.i, np = nH[i];
    if (nd.type == TERMINAL) {
        if (dead) { memset(out, 0, sizeof(float) * np); return; }
        double T = POT; for (int q = 0; q < N; q++) T += nd.commit[q];
        double c = nd.commit[i];
        auto mk = A.mark(); float* all = A.alloc(np);
        if (nd.active == (1 << i)) { allWeight(i, reach, all); float m = (float)(T - c); for (int h = 0; h < np; h++) out[h] = m * all[h]; }
        else if (K > 2) showdownO(i, sdTab[sdKey(cx.depth, cx.dealt)], reach, out, (float)T, (float)c, all);
        else if (N == 2) showdown2(i, sdTab[sdKey(cx.depth, cx.dealt)], reach, out, (float)T, (float)c, all);
        else { allWeight3(i, reach, all); showdown3(i, nd.active, sdTab[sdKey(cx.depth, cx.dealt)], reach, out, T, c, all); }
        A.release(mk); return;
    }
    auto mk = A.mark();
    if (nd.type == CHANCE) {
        int d = cx.depth, reps[52], nr = 0, others[52], nOth = 0;
        for (int c = 0; c < 52; c++) {
            if (onBoard[c] || (d == 1 && c == cx.dealt[0])) continue;
            int r = d == 0 ? rep1[c] : rep2[cx.dealt[0]][c];
            if (r == c) reps[nr++] = c; else others[nOth++] = c;
        }
        if (cx.focus) { nr = 0; nOth = 0; reps[nr++] = focusCard[d]; }
        float* vbuf = A.alloc((size_t)nr * np); int child = nd.child[0];
        function<void(int)> body = [&](int x) {
            Arena& B = tlsArena; auto m = B.mark(); int c = reps[x];
            const float* rr[MAXN];
            for (int q = 0; q < N; q++) { float* r2 = B.alloc(nH[q]); memcpy(r2, reach[q], sizeof(float) * nH[q]); for (int h : cardHands[q][c]) r2[h] = 0; rr[q] = r2; }
            Ctx c2 = cx; c2.depth = d + 1; c2.dealt[d] = c; c2.slot = d == 0 ? slot1[c] : slot2[cx.dealt[0]][c];
            float* v = vbuf + (size_t)x * np;
            trav(child, c2, rr, v, B, dead);
            for (int h : cardHands[i][c]) v[h] = 0;
            B.release(m);
        };
        if (d == 0 && !cx.focus) pool.run(nr, body); else for (int x = 0; x < nr; x++) body(x);
        memset(out, 0, sizeof(float) * np);
        for (int x = 0; x < nr; x++) { const float* v = vbuf + (size_t)x * np; for (int h = 0; h < np; h++) out[h] += v[h]; }
        for (int k = 0; k < nOth; k++) {
            int c = others[k], r = d == 0 ? rep1[c] : rep2[cx.dealt[0]][c], x = 0; while (reps[x] != r) x++;
            const float* v = vbuf + (size_t)x * np; const int* pm = swp[i][r & 3][c & 3].data();
            for (int h = 0; h < np; h++) out[h] += v[pm[h]];
        }
        float sc = 1.0f / (52 - n0 - d - K * N);
        for (int h = 0; h < np; h++) out[h] *= sc;
        A.release(mk); return;
    }
    const int p = nd.player, nA = (int)nd.child.size(), n = nH[p];
    const size_t off = (size_t)cx.slot * nA * n; const bool comp = COMP != 0;
    const bool avg = hasAvg(nd.depth);
    float* reg = comp ? nullptr : nd.reg + off; float* ss = (comp || !avg) ? nullptr : nd.ss + off;
    int16_t* reg16 = comp ? nd.reg16 + off : nullptr; int16_t* ss16 = (comp && avg) ? nd.ss16 + off : nullptr;
    float* tmp = A.alloc(maxNH);
    float* sg = A.alloc((size_t)nA * n);
    bool useAvg = cx.mode != M_CFR && avg;
    if (!(p == i && cx.mode == M_BR)) { if (comp) makeStrategy16(useAvg ? ss16 : reg16, nA, n, sg, tmp); else makeStrategy(useAvg ? ss : reg, nA, n, sg, tmp); }
    const float* rr[MAXN]; for (int q = 0; q < N; q++) rr[q] = reach[q];
    float* r2 = A.alloc(n); rr[p] = r2;
    if (p == i) {
        float* cv = A.alloc((size_t)nA * np);
        for (int a = 0; a < nA; a++) {
            float* c = cv + (size_t)a * np;
            if (nd.isFold[a]) {                            // once we fold our result is fixed: lose what we put in
                if (dead) memset(c, 0, sizeof(float) * np);
                else { allWeight(i, reach, c); float m = -(float)nd.commit[i]; for (int h = 0; h < np; h++) c[h] *= m; }
                continue;
            }
            if (cx.mode == M_BR) trav(nd.child[a], cx, reach, c, A, dead);
            else { const float* s = sg + (size_t)a * np; for (int h = 0; h < np; h++) r2[h] = reach[i][h] * s[h]; trav(nd.child[a], cx, rr, c, A, dead); }
        }
        if (cx.mode == M_BR) {
            memcpy(out, cv, sizeof(float) * np);
            for (int a = 1; a < nA; a++) { const float* c = cv + (size_t)a * np; for (int h = 0; h < np; h++) out[h] = max(out[h], c[h]); }
        } else {
            for (int h = 0; h < np; h++) out[h] = 0;
            for (int a = 0; a < nA; a++) { const float* c = cv + (size_t)a * np; const float* s = sg + (size_t)a * np; for (int h = 0; h < np; h++) out[h] += s[h] * c[h]; }
            if (cx.mode == M_CFR) {
                const float pd = cx.posD, ngd = cx.negD, sd = cx.strD; const float* own = reach[i];
                if (comp) {
                    float sc = 0;
                    if (avg) { sc = nd.ssSc[cx.slot] * sd;      // average strategy first (sg is overwritten), then regrets
                    float mx = 0; const uint32_t seed = (uint32_t)ni * 40503u + (uint32_t)cx.slot * 2246822519u;
#ifdef __wasm__
                    for (int a = 0; a < nA; a++) { float* s = sg + (size_t)a * np; const int16_t* acc = ss16 + (size_t)a * np; for (int h = 0; h < np; h++) s[h] = acc[h] * sc + own[h] * s[h]; }
                    mx = maxAbs(sg, (size_t)nA * np);      // measured: a separate pass is faster in the phone build, a merged one on desktop
#else
                    for (int a = 0; a < nA; a++) { float* s = sg + (size_t)a * np; const int16_t* acc = ss16 + (size_t)a * np;
                        #pragma omp simd reduction(max:mx)
                        for (int h = 0; h < np; h++) { float v = acc[h] * sc + own[h] * s[h]; s[h] = v; mx = v > mx ? v : mx; } }
#endif
                    nd.ssSc[cx.slot] = encode16(sg, ss16, (size_t)nA * np, mx, seed); }
                    sc = nd.regSc[cx.slot];
                    float mxr = 0; const uint32_t seedr = (uint32_t)ni * 40503u + (uint32_t)cx.slot * 2246822519u + 0x5bd1e995u;
#ifdef __wasm__
                    for (int a = 0; a < nA; a++) { float* c = cv + (size_t)a * np; const int16_t* r = reg16 + (size_t)a * np; for (int h = 0; h < np; h++) { float x = r[h] * sc; c[h] = x * (x > 0 ? pd : ngd) + c[h] - out[h]; } }
                    mxr = maxAbs(cv, (size_t)nA * np);
#else
                    for (int a = 0; a < nA; a++) { float* c = cv + (size_t)a * np; const int16_t* r = reg16 + (size_t)a * np;
                        #pragma omp simd reduction(max:mxr)
                        for (int h = 0; h < np; h++) { float x = r[h] * sc; float v = x * (x > 0 ? pd : ngd) + c[h] - out[h]; c[h] = v; float av = fabsf(v); mxr = av > mxr ? av : mxr; } }
#endif
                    nd.regSc[cx.slot] = encode16(cv, reg16, (size_t)nA * np, mxr, seedr);
                } else {
                    if (avg) for (int a = 0; a < nA; a++) { const float* s = sg + (size_t)a * np; float* acc = ss + (size_t)a * np; for (int h = 0; h < np; h++) acc[h] = acc[h] * sd + own[h] * s[h]; }
                    for (int a = 0; a < nA; a++) { const float* c = cv + (size_t)a * np; float* r = reg + (size_t)a * np; for (int h = 0; h < np; h++) { float x = r[h]; r[h] = x * (x > 0 ? pd : ngd) + c[h] - out[h]; } }
                }
            } else if (cx.depth <= exportDepth ? !cx.focus : cx.focus) {
                vector<float>& rc = cx.focus ? focusRec[ni] : nd.rec[cx.slot]; rc.resize((size_t)np * (1 + 2 * nA));
                if (dead) memset(tmp, 0, sizeof(float) * np); else allWeight(i, reach, tmp);
                memcpy(rc.data(), reach[i], sizeof(float) * np);
                memcpy(rc.data() + np, sg, sizeof(float) * nA * np);
                float base = (float)nd.commit[i];
                for (int a = 0; a < nA; a++) { const float* c = cv + (size_t)a * np; float* e = rc.data() + (size_t)(1 + nA + a) * np; for (int h = 0; h < np; h++) e[h] = tmp[h] > 1e-12f ? c[h] / tmp[h] + base : 0; }
            }
        }
    } else {
        float* cv = A.alloc(np);
        for (int h = 0; h < np; h++) out[h] = 0;
        for (int a = 0; a < nA; a++) {
            const float* s = sg + (size_t)a * n; float any = 0;
            for (int h = 0; h < n; h++) { r2[h] = reach[p][h] * s[h]; any += r2[h]; }
            if (any <= 0 && cx.mode == M_BR) continue;
            trav(nd.child[a], cx, rr, cv, A, dead || any <= 0);
            for (int h = 0; h < np; h++) out[h] += cv[h];
        }
    }
    if (cx.mode == M_EV && (cx.depth <= exportDepth ? !cx.focus : cx.focus)) {
        vector<float>& ax = cx.focus ? focusAux[i][ni] : nd.aux[i][cx.slot]; ax.assign((size_t)3 * np, 0);
        if (!dead) {
            allWeight(i, reach, tmp); float base = (float)nd.commit[i];
            memcpy(ax.data(), reach[i], sizeof(float) * np);
            for (int h = 0; h < np; h++) ax[np + h] = tmp[h] > 1e-12f ? out[h] / tmp[h] + base : 0;
            if (N == 2) {
                vector<double> win(np, 0), all(np, 0); int dealt[2] = {cx.dealt[0], cx.dealt[1]};
                equityRec(i, cx.depth, cx.depth, dealt, reach, win.data(), all.data(), A);
                for (int h = 0; h < np; h++) ax[2 * np + h] = all[h] > 1e-12 ? (float)(win[h] / all[h]) : 0;
            }
        }
    }
    A.release(mk);
}
static double rootRun(int i, int mode, int iter, vector<float>& out) {
    Ctx cx; cx.i = i; cx.mode = mode; cx.depth = 0; cx.slot = 0; cx.dealt[0] = cx.dealt[1] = -1;
    double t = iter; cx.posD = (float)(pow(t, DCFR_A) / (pow(t, DCFR_A) + 1)); cx.negD = (float)DCFR_NEG; cx.strD = (float)pow(t / (t + 1), DCFR_G);
    vector<float> w[MAXN]; const float* reach[MAXN];
    for (int q = 0; q < N; q++) { w[q].resize(nH[q]); for (int h = 0; h < nH[q]; h++) w[q][h] = hands[q][h].w; reach[q] = w[q].data(); }
    out.assign(nH[i], 0);
    trav(0, cx, reach, out.data(), tlsArena, false);
    double ev = 0; for (int h = 0; h < nH[i]; h++) ev += (double)hands[i][h].w * out[h];
    return ev;
}

#ifdef USE_GPU
#include "gpu.h"
#else
static int GPU_ON = 0, GPU_PROF = 0, GPU_SWEEP = 0; static string GPU_OPTS; static double GPU_MEM_MB = 0, GPU_BATCH_MB = 0;
#endif

// ---------------------------------------------------------------- spot file
static vector<double> parseSizes(const string& v) {
    vector<double> out;
    for (auto& t : splitTok(v, ", \t%")) { string l = lower(t); if (l == "allin" || l == "a" || l == "all-in") out.push_back(-1); else { double x = atof(t.c_str()); if (x <= 0) die("Bad bet size: " + t); out.push_back(x / 100.0); } }
    return out;
}
// Omaha range text. Entries are separated by commas or new lines; each may end in :weight (0 to 1).
//   AhKhQsJs        one exact hand
//   AA**  AKQJ  ****   ranks, * for any card; every suit combination. AA** means any hand with at least two aces.
//   AA**$ds  $ss  $r   only double-suited, single-suited or rainbow versions
// Rank entries are applied in order (a later one overrides an earlier one); exact hands always override rank entries.
#include <unordered_map>
struct OPat { int need[13]; int suit; float w; };
static void parseOmaha(const string& str, int p) {
    unordered_map<uint64_t, float> ex; vector<OPat> pats;
    for (auto tok : splitTok(str, ", \t\r\n;")) {
        float x = 1; size_t col = tok.find(':');
        if (col != string::npos) { x = (float)atof(tok.substr(col + 1).c_str()); tok = tok.substr(0, col); }
        if (x < 0 || x > 1) die("Range weight must be between 0 and 1: " + tok);
        int suit = 0; size_t dl = tok.find('$');
        if (dl != string::npos) { string q = lower(tok.substr(dl + 1)); suit = q == "ds" ? 1 : q == "ss" ? 2 : q == "r" ? 3 : -1; if (suit < 0) die("Suit filter must be $ds, $ss or $r: " + tok); tok = tok.substr(0, dl); }
        if ((int)tok.size() == 2 * K && suit == 0) {
            uint64_t m = 0; bool ok = true;
            for (int k = 0; k < K && ok; k++) { int r = rankOf(tok[2 * k]), su = suitOf(tok[2 * k + 1]); if (r < 0 || su < 0 || (m >> (r * 4 + su) & 1)) ok = false; else m |= 1ull << (r * 4 + su); }
            if (ok) { ex[m] = x; continue; }
        }
        if ((int)tok.size() != K) die("Can't read this hand for a " + to_string(K) + "-card game: " + tok);
        OPat pt; memset(pt.need, 0, sizeof pt.need); pt.suit = suit; pt.w = x;
        for (char ch : tok) { if (ch == '*' || ch == 'x' || ch == 'X') continue; int r = rankOf(ch); if (r < 0) die("Can't read this hand: " + tok); pt.need[r]++; }
        pats.push_back(pt);
    }
    auto push = [&](const uint8_t* c, float w) { HandO h; memset(h.c, 0, 6); for (int k = 0; k < K; k++) h.c[k] = c[k]; handsO[p].push_back(h); hands[p].push_back({c[0], c[1], w}); };
    if (pats.empty()) {
        vector<pair<uint64_t, float>> v(ex.begin(), ex.end()); sort(v.begin(), v.end());
        for (auto& e : v) { if (e.second <= 0) continue; uint8_t c[6]; int n = 0; bool dead = false; for (int k = 0; k < 52; k++) if (e.first >> k & 1) { if (onBoard[k]) dead = true; c[n++] = (uint8_t)k; } if (!dead) push(c, e.second); }
        return;
    }
    uint8_t c[6]; int live[52], nl = 0; for (int k = 0; k < 52; k++) if (!onBoard[k]) live[nl++] = k;
    int ix[6]; for (int k = 0; k < K; k++) ix[k] = k;
    for (;;) {
        int cnt[13] = {0}, sc[4] = {0}; uint64_t m = 0;
        for (int k = 0; k < K; k++) { c[k] = (uint8_t)live[ix[k]]; cnt[c[k] >> 2]++; sc[c[k] & 3]++; m |= 1ull << c[k]; }
        int ns2 = 0; for (int t = 0; t < 4; t++) ns2 += sc[t] >= 2;
        float w = 0;
        for (int q = (int)pats.size() - 1; q >= 0; q--) { const OPat& pt = pats[q];
            if (pt.suit == 1 && ns2 < 2) continue; if (pt.suit == 2 && ns2 != 1) continue; if (pt.suit == 3 && ns2 != 0) continue;
            bool ok = true; for (int r = 0; r < 13 && ok; r++) if (cnt[r] < pt.need[r]) ok = false;
            if (ok) { w = pt.w; break; } }
        if (!ex.empty()) { auto it = ex.find(m); if (it != ex.end()) w = it->second; }
        if (w > 0) push(c, w);
        int k = K - 1; while (k >= 0 && ix[k] == nl - K + k) k--;
        if (k < 0) break; ix[k]++; for (int t = k + 1; t < K; t++) ix[t] = ix[t - 1] + 1;
    }
}
static void loadSpot(const string& text) {
    istringstream f(text);
    string line; vector<pair<string, string>> kv; vector<string> rs;
    while (getline(f, line)) {
        size_t h = line.find('#'); if (h != string::npos) line = line.substr(0, h);
        size_t eq = line.find('='); if (eq == string::npos) continue;
        string key = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        if (lower(key).rfind("range_", 0) == 0) { if ((int)rs.size() >= MAXN) die("At most 3 ranges."); string nm = key.substr(6); for (auto& c : nm) c = toupper(c); pname[rs.size()] = nm; rs.push_back(v); }
        else kv.push_back({lower(key), v});
    }
    N = (int)rs.size(); if (N < 2) die("Spot file needs 2 or 3 range_ lines, in the order the players act after the flop.");
    const char* st[3] = {"flop", "turn", "river"};
    for (auto& [k, v] : kv) {
        bool done = false;
        for (int s = 0; s < 3 && !done; s++) {
            string S = st[s];
            if (k == S + "_bet") { for (int p = 0; p < N; p++) betSz[s][p] = parseSizes(v); done = true; }
            else if (k == S + "_raise") { for (int p = 0; p < N; p++) raiseSz[s][p] = parseSizes(v); done = true; }
            else if (k == S + "_donk") { donkSz[s] = parseSizes(v); donkSet[s] = true; done = true; }
            for (int p = 0; p < N && !done; p++) {
                string nm = lower(pname[p]);
                if (k == S + "_bet_" + nm) betSz[s][p] = parseSizes(v), done = true;
                else if (k == S + "_raise_" + nm) raiseSz[s][p] = parseSizes(v), done = true;
            }
        }
        if (done) continue;
        if (k == "game") { string g = lower(v); K = g == "plo4" || g == "plo" ? 4 : g == "plo5" ? 5 : g == "plo6" ? 6 : g == "nlh" ? 2 : 0; if (!K) die("Unknown game: " + v); if (K > 2) POTLIMIT = 1; }
        else if (k == "pot_limit") POTLIMIT = atoi(v.c_str());
        else if (k == "board") { string b; for (char c : v) if (!isspace((unsigned char)c) && c != ',') b += c; if (b.size() % 2) die("Bad board: " + v);
            for (size_t x = 0; x < b.size(); x += 2) { int r = rankOf(b[x]), s = suitOf(b[x + 1]); if (r < 0 || s < 0) die("Bad board card in: " + v); board.push_back(r * 4 + s); } }
        else if (k == "pot") POT = atof(v.c_str()); else if (k == "stack") STACK = atof(v.c_str());
        else if (k == "allin_threshold") ALLIN_THR = atof(v.c_str()); else if (k == "raise_cap") RAISE_CAP = atoi(v.c_str());
        else if (k == "max_iterations") ITERS = atoi(v.c_str()); else if (k == "target_exploitability" || k == "target") TARGET = atof(v.c_str());
        else if (k == "threads") THREADS = atoi(v.c_str()); else if (k == "isomorphism") ISO = atoi(v.c_str());
        else if (k == "export_streets") EXPORT_STREETS = atoi(v.c_str()); else if (k == "check_every") { CHECK_EVERY = max(1, atoi(v.c_str())); checkSet = true; }
        else if (k == "compression") COMP = atoi(v.c_str()); else if (k == "gpu") GPU_ON = atoi(v.c_str()); else if (k == "gpu_opts") { if (v.find("SW=") != string::npos) GPU_SWEEP = atoi(v.c_str() + v.find("SW=") + 3); GPU_OPTS = v; } else if (k == "gpu_prof") GPU_PROF = atoi(v.c_str()); else if (k == "gpu_memory_mb") GPU_MEM_MB = atof(v.c_str()); else if (k == "gpu_batch_mb") GPU_BATCH_MB = atof(v.c_str()); else if (k == "lean") LEAN = atoi(v.c_str()); else if (k == "dither") DITHER = atoi(v.c_str()); else if (k == "prev_aggressor") PREVAGG = atoi(v.c_str()); else if (k == "force_bet") FORCEBET = atoi(v.c_str());
        else if (k == "dcfr_a") DCFR_A = atof(v.c_str()); else if (k == "dcfr_neg") DCFR_NEG = atof(v.c_str()); else if (k == "dcfr_g") DCFR_G = atof(v.c_str()); else if (k == "max_memory_gb") MAXMEM = atof(v.c_str());
        else die("Unknown setting in spot file: " + k);
    }
    if (board.size() < 3 || board.size() > 5) die("Board must have 3, 4 or 5 cards.");
    for (size_t x = 0; x < board.size(); x++) for (size_t y = 0; y < x; y++) if (board[x] == board[y]) die("Duplicate card on board.");
    if (POT <= 0 || STACK < 0) die("pot must be > 0 and stack >= 0.");
    n0 = (int)board.size(); maxDepth = 5 - n0; for (int c : board) onBoard[c] = true;
    for (int p = 0; p < N; p++) {
        if (K > 2) { if (N != 2) die("Omaha solves are heads-up (two ranges)."); parseOmaha(rs[p], p); }
        else { vector<float> w; parseRange(rs[p], w);
        for (int a = 0; a < 52; a++) for (int b = a + 1; b < 52; b++) if (w[a * 52 + b] > 0 && !onBoard[a] && !onBoard[b]) hands[p].push_back({(uint8_t)a, (uint8_t)b, w[a * 52 + b]}); }
        nH[p] = (int)hands[p].size(); if (!nH[p]) die("Range is empty after removing board cards: " + pname[p]);
        if (K > 2) { for (int h = 0; h < nH[p]; h++) for (int k = 0; k < K; k++) cardHands[p][handsO[p][h].c[k]].push_back(h); }
        else for (int h = 0; h < nH[p]; h++) { cardHands[p][hands[p][h].a].push_back(h); cardHands[p][hands[p][h].b].push_back(h); }
        maxNH = max(maxNH, nH[p]);
    }
}


// ================================================================ app interface
#if defined(__wasm__) && defined(NOTHREADS)
extern "C" int __cxa_thread_atexit(void (*)(void*), void*, void*) { return 0; }
#endif
#define EXPORT(n) extern "C" __attribute__((export_name(#n)))
static string outBuf; static vector<float> vtmp; static double Z = 0, evs[MAXN] = {0, 0, 0}; static int itCount = 0; static double needBytes = 0; static int nThreads = 1;
static void js(string& o, const string& s) { o += '"'; o += s; o += '"'; }
EXPORT(e_malloc) void* e_malloc(int n) { return malloc(n); }
EXPORT(e_outlen) int e_outlen() { return (int)outBuf.size(); }
// parse the spot, build the tree, report what it needs. Nothing big is allocated yet.
EXPORT(e_init) const char* e_init(const char* txt, int len, int threads) {
    loadSpot(string(txt, len));
    if (N != 2) die("This app solves heads-up spots (two ranges).");
    static int hidx[MAXN][52][52]; memset(hidx, -1, sizeof hidx);
    for (int p = 0; p < N; p++) for (int h = 0; h < nH[p]; h++) hidx[p][hands[p][h].a][hands[p][h].b] = h;
    auto sw = [](int c, int a, int b) { int s = c & 3; return (c & ~3) | (s == a ? b : s == b ? a : s); };
    static unordered_map<uint64_t, int> hmO[2];
    if (K > 2) { initOmaha(); for (int p = 0; p < 2; p++) { hmO[p].reserve((size_t)nH[p] * 2); for (int h = 0; h < nH[p]; h++) { uint64_t m = 0; for (int k = 0; k < K; k++) m |= 1ull << handsO[p][h].c[k]; hmO[p][m] = h; } } }
    // index of the hand you get by swapping suits a and b in hand h of player p, in player q's list; -1 when q does not hold it
    auto swapIdx = [&](int q, int p, int h, int a, int b) -> int {
        if (K == 2) { int x = sw(hands[p][h].a, a, b), y = sw(hands[p][h].b, a, b); if (x > y) swap(x, y); return hidx[q][x][y]; }
        uint64_t m = 0; for (int k = 0; k < K; k++) m |= 1ull << sw(handsO[p][h].c[k], a, b);
        auto it = hmO[q].find(m); return it == hmO[q].end() ? -1 : it->second; };
    for (int p = 0; p < 2; p++) { sameIdx2[p].resize(nH[p]); for (int h = 0; h < nH[p]; h++) sameIdx2[p][h] = swapIdx(1 - p, p, h, 0, 0); }
    for (int s = 0; s < 4; s++) suitCls[s] = s;
    int bmask[4] = {0}; for (int c : board) bmask[c & 3] |= 1 << (c >> 2);
    for (int a = 0; a < 4; a++) for (int b = a + 1; b < 4; b++) {
        bool ok = ISO && bmask[a] == bmask[b]; vector<int> pm[MAXN];
        for (int p = 0; p < N && ok; p++) { pm[p].resize(nH[p]);
            for (int h = 0; h < nH[p] && ok; h++) { int j = swapIdx(p, p, h, a, b); if (j < 0 || hands[p][j].w != hands[p][h].w) ok = false; else pm[p][h] = j; } }
        if (ok) { for (int p = 0; p < N; p++) swp[p][a][b] = swp[p][b][a] = pm[p]; int ca = suitCls[a], cb = suitCls[b]; for (int s = 0; s < 4; s++) if (suitCls[s] == cb) suitCls[s] = ca; }
    }
    for (int a = 0; a < 4; a++) for (int b = a + 1; b < 4; b++) if (suitCls[a] == suitCls[b] && swp[0][a][b].empty())
        for (int p = 0; p < N; p++) { vector<int> pm(nH[p]); for (int h = 0; h < nH[p]; h++) pm[h] = swapIdx(p, p, h, a, b); swp[p][a][b] = swp[p][b][a] = pm; }
    memset(slot1, -1, sizeof slot1); memset(slot2, -1, sizeof slot2);
    if (maxDepth >= 1) for (int c = 0; c < 52; c++) { if (onBoard[c]) continue; int s = c & 3, rs = s; for (int t = 0; t < 4; t++) if (suitCls[t] == suitCls[s]) { rs = t; break; } rep1[c] = (c & ~3) | rs; if (rep1[c] == c) slot1[c] = nSlots[1]++; }
    if (maxDepth >= 2) for (int c1 = 0; c1 < 52; c1++) { if (onBoard[c1] || rep1[c1] != c1) continue;
        for (int c = 0; c < 52; c++) { if (onBoard[c] || c == c1) continue; int s = c & 3, rs = s;
            if (s != (c1 & 3)) for (int t = 0; t < 4; t++) if (suitCls[t] == suitCls[s] && t != (c1 & 3)) { rs = t; break; }
            rep2[c1][c] = (c & ~3) | rs; if (rep2[c1][c] == c) slot2[c1][c] = nSlots[2]++; } }
    State s0; s0.depth = 0; for (int p = 0; p < MAXN; p++) s0.commit[p] = 0, s0.folded[p] = p >= N, s0.acted[p] = false;
    s0.bet = 0; s0.base = 0; s0.lastInc = 0; s0.opened = false; s0.raises = 0; s0.cur = 0; s0.prevAgg = (PREVAGG >= 0 && PREVAGG < N) ? PREVAGG : -1; s0.agg = -1;
    if (STACK <= 1e-9) streetEnd(s0); else buildAction(s0);
    exportDepth = min(maxDepth, max(0, EXPORT_STREETS - 1));
    double bytes = 0; size_t nAct = 0;      // a double: on a phone build size_t is 32 bits and big trees wrapped around to a small number
    for (auto& n : nodes) if (n.type == ACTION) { nAct++; bytes += (double)nSlots[n.depth] * n.child.size() * nH[n.player] * (COMP ? 2 : 4) * (hasAvg(n.depth) ? 2 : 1); }
    if (K > 2) { double runs = maxDepth == 0 ? 1 : maxDepth == 1 ? 52 - n0 : (52 - n0) * (51 - n0) / 2.0;      // showdown order for every runout, and the card-removal tables
        bytes += runs * (nH[0] + nH[1]) * 8.0 + (double)(nH[0] + nH[1]) * NSUB * 4.0 + (double)WSIZE * 8.0 * max(1, threads); }
    needBytes = bytes; nThreads = max(1, threads);
    char b[256]; string& o = outBuf; o.clear();
    snprintf(b, sizeof b, "{\"k\":%d,\"pot\":%.10g,\"stack\":%.10g,\"exportDepth\":%d,\"n0\":%d,\"bytes\":%.0f,\"nAct\":%d,\"slots\":[%d,%d,%d],\"names\":[", K, POT, STACK, exportDepth, n0, bytes, (int)nAct, nSlots[0], nSlots[1], nSlots[2]); o += b;
    for (int p = 0; p < N; p++) { if (p) o += ','; js(o, pname[p]); }
    o += "],\"board\":["; for (int x = 0; x < n0; x++) { if (x) o += ','; js(o, cardName(board[x])); }
    o += "],\"hands\":[";
    for (int p = 0; p < N; p++) { o += p ? ",[" : "["; for (int h = 0; h < nH[p]; h++) { if (h) o += ','; if (K > 2) { string nm; for (int k = K - 1; k >= 0; k--) nm += cardName(handsO[p][h].c[k]); js(o, nm); } else js(o, cardName(hands[p][h].b) + cardName(hands[p][h].a)); } o += "]"; }
    o += "],\"nodes\":[";
    for (size_t x = 0; x < nodes.size(); x++) {
        Node& n = nodes[x];
        snprintf(b, sizeof b, "%s{\"t\":%d,\"p\":%d,\"d\":%d,\"act\":%d,\"cm\":[%.10g,%.10g],\"c\":[", x ? "," : "", n.type, n.player, n.depth, n.active, n.commit[0], n.commit[1]); o += b;
        for (size_t k = 0; k < n.child.size(); k++) { if (k) o += ','; o += to_string(n.child[k]); }
        o += "],\"l\":["; for (size_t k = 0; k < n.label.size(); k++) { if (k) o += ','; js(o, n.label[k]); }
        o += "]}";
    }
    o += "],\"slot1\":{";
    { bool fi = true; if (maxDepth >= 1) for (int c = 0; c < 52; c++) { if (onBoard[c] || rep1[c] != c) continue; if (!fi) o += ','; js(o, cardName(c)); o += ':' + to_string(slot1[c]); fi = false; } }
    o += "},\"iso\":{";
    { bool fi = true; if (maxDepth >= 1) for (int c = 0; c < 52; c++) { if (onBoard[c] || rep1[c] == c) continue;
        snprintf(b, sizeof b, "%s\"%s\":[\"%s\",\"%c\",\"%c\"]", fi ? "" : ",", cardName(c).c_str(), cardName(rep1[c]).c_str(), SUITS[rep1[c] & 3], SUITS[c & 3]); o += b; fi = false; } }
    o += "}}";
    return o.c_str();
}
// allocate and precompute. Returns 0 when memory ran out.
// Grow the heap now, on the calling thread, so that helper threads never have to. In the browser a helper that is handed
// memory another thread has only just grown can trap before it learns the new size, which froze or crashed solves.
static void headroom(double bytes) { if (bytes > 1.5e9) bytes = 1.5e9; void* p = malloc((size_t)bytes); if (p) free(p); }
// which: 1 regrets, 2 averages. Streets before fromDepth are skipped.
static bool allocStore(int which, int fromDepth) {
    for (auto& n : nodes) if (n.type == ACTION && n.depth >= fromDepth) {
        size_t k = (size_t)nSlots[n.depth] * n.child.size() * nH[n.player]; const bool av = hasAvg(n.depth);
        if (COMP) {
            if ((which & 1) && !n.reg16) { n.reg16 = (int16_t*)calloc(k, 2); n.regSc = (float*)calloc(nSlots[n.depth], 4); if (!n.reg16) return false; }
            if ((which & 2) && av && !n.ss16) { n.ss16 = (int16_t*)calloc(k, 2); n.ssSc = (float*)calloc(nSlots[n.depth], 4); if (!n.ss16) return false; }
        } else {
            if ((which & 1) && !n.reg) { n.reg = (float*)calloc(k, 4); if (!n.reg) return false; }
            if ((which & 2) && av && !n.ss) { n.ss = (float*)calloc(k, 4); if (!n.ss) return false; }
        } }
    return true;
}
EXPORT(e_alloc) int e_alloc() {
#ifdef USE_GPU
    if (GPU_ON) LEAN = 0;
#endif
    if (!GPU_ON && !allocStore(3, 0)) return 0;
    for (auto& n : nodes) if (n.type == ACTION) {
        if (n.depth <= exportDepth) { n.rec.resize(nSlots[n.depth]); for (int p = 0; p < N; p++) n.aux[p].resize(nSlots[n.depth]); }
    }
    sdTab.resize(maxDepth == 0 ? 1 : maxDepth == 1 ? 52 : 52 * 52);
    vector<array<int, 2>> runs;
    if (maxDepth == 0) runs.push_back({-1, -1});
    else if (maxDepth == 1) { for (int c = 0; c < 52; c++) if (!onBoard[c]) runs.push_back({c, -1}); }
    else for (int a = 0; a < 52; a++) for (int b = a + 1; b < 52; b++) if (!onBoard[a] && !onBoard[b]) runs.push_back({a, b});
    function<void(int)> body = [&](int x) {
        int cards[7], nb = 0; for (int c : board) cards[nb++] = c;
        int d[2] = {runs[x][0], runs[x][1]}; for (int k = 0; k < 2; k++) if (d[k] >= 0) cards[nb++] = d[k];
        SD& sd = sdTab[sdKey(maxDepth, d)];
        if (K > 2) {      // Omaha: exactly two hole cards with exactly three board cards. Best value of every two-card holding first, then each hand takes its best pair.
            static thread_local vector<int> pv; pv.assign(52 * 52, 0);
            static const int T3[10][3] = {{0,1,2},{0,1,3},{0,1,4},{0,2,3},{0,2,4},{0,3,4},{1,2,3},{1,2,4},{1,3,4},{2,3,4}};
            bool used[52] = {false}; for (int k = 0; k < 5; k++) used[cards[k]] = true;
            for (int a = 0; a < 52; a++) { if (used[a]) continue; for (int b = a + 1; b < 52; b++) { if (used[b]) continue; int best = 0, c5[5]; c5[3] = a; c5[4] = b;
                for (int t = 0; t < 10; t++) { c5[0] = cards[T3[t][0]]; c5[1] = cards[T3[t][1]]; c5[2] = cards[T3[t][2]]; best = max(best, evalHand(c5, 5)); }
                pv[a * 52 + b] = best; } }
            for (int p = 0; p < 2; p++) { vector<pair<int, int>> v; v.reserve(nH[p]);
                for (int h = 0; h < nH[p]; h++) { const uint8_t* c = handsO[p][h].c; bool dead = false; for (int k = 0; k < K; k++) if (c[k] == d[0] || c[k] == d[1]) dead = true; if (dead) continue;
                    int s = 0; for (int k1 = 0; k1 < K; k1++) for (int k2 = k1 + 1; k2 < K; k2++) s = max(s, pv[c[k1] * 52 + c[k2]]); v.push_back({s, h}); }
                sort(v.begin(), v.end()); sd.str[p].reserve(v.size()); sd.ordO[p].reserve(v.size()); for (auto& e : v) { sd.str[p].push_back(e.first); sd.ordO[p].push_back((uint32_t)e.second); } }
            return;
        }
        for (int p = 0; p < N; p++) { vector<pair<int, int>> v;
            for (int h = 0; h < nH[p]; h++) { int a = hands[p][h].a, b = hands[p][h].b; if (a == d[0] || a == d[1] || b == d[0] || b == d[1]) continue; cards[5] = a; cards[6] = b; v.push_back({evalHand(cards, 7), h}); }
            sort(v.begin(), v.end()); for (auto& e : v) { sd.str[p].push_back(e.first); sd.ord[p].push_back((uint16_t)e.second); sd.ca[p].push_back(hands[p][e.second].a); sd.cb[p].push_back(hands[p][e.second].b); } }
    };
    if (K > 2) for (int p = 0; p < 2; p++) { subTab[p].resize((size_t)nH[p] * NSUB); for (int h = 0; h < nH[p]; h++) subIdx(handsO[p][h].c, subTab[p].data() + (size_t)h * NSUB); }
    headroom(64e6 + 24e6 * nThreads + 16.0 * runs.size() * (nH[0] + nH[1]));
    pool.start(nThreads); pool.run((int)runs.size(), body);
    { vector<float> w[MAXN]; const float* reach[MAXN]; for (int q = 0; q < N; q++) { w[q].resize(nH[q]); for (int h = 0; h < nH[q]; h++) w[q][h] = hands[q][h].w; reach[q] = w[q].data(); }
      if (K > 2) { vector<double> all(nH[0]); allWeightOd(0, reach, all.data()); for (int h = 0; h < nH[0]; h++) Z += (double)hands[0][h].w * all[h]; }
      else if (N == 2) { for (int h = 0; h < nH[0]; h++) { const Hand& x = hands[0][h]; if (x.w <= 0) continue; double t = 0;      // exact, in double: a tiny legal remainder must not vanish
            for (int g = 0; g < nH[1]; g++) { const Hand& y = hands[1][g]; if (y.a == x.a || y.a == x.b || y.b == x.a || y.b == x.b) continue; t += y.w; } Z += (double)x.w * t; } }
      else { vector<float> all(nH[0]); allWeight(0, reach, all.data()); for (int h = 0; h < nH[0]; h++) Z += (double)hands[0][h].w * all[h]; } }
    if (Z <= 0) die("These two ranges cannot be dealt together on this board.");
    headroom(64e6 + 64e6 * nThreads);      // scratch memory the solving threads will ask for
#ifdef USE_GPU
    if (GPU_ON) {
        char b[256];
        if (gpu.init()) { int k = snprintf(b, sizeof b, "Solving on %s, %.1f GB of its memory", gpu.dev.name.c_str(), gpu.used / 1073741824.0); if (gpu.compact) k += snprintf(b + k, sizeof b - k, ", compact storage"); if (gpu.share < 0.9999) snprintf(b + k, sizeof b - k, ", and %.0f%% of the tree on the processor", (1 - gpu.share) * 100); gpuMsg = b; if (!gpu.cpuT.empty() && !allocStore(3, maxDepth)) return 0; }
        else { gpuMsg = "Solving on the processor: " + gpu.err; if (gpu.cx) gpu.release(); GPU_ON = 0; if (!allocStore(3, 0)) return 0; }
    }
#endif
    return 1;
}
EXPORT(e_iterate) int e_iterate() { itCount++; ditherSeed = (uint32_t)itCount;
#ifdef USE_GPU
    if (gpu.on) { for (int i = 0; i < N; i++) gpu.run(i, Gpu::G_CFR, itCount); if (gpu.failed) throw std::runtime_error("The graphics card stopped: " + gpu.err + ". Switch \"Solve on\" to Processor and run it again."); return itCount; }
#endif
    for (int i = 0; i < N; i++) rootRun(i, M_CFR, itCount, vtmp); return itCount; }
// exploitability, % of pot
EXPORT(e_exploit) double e_exploit() { double sum = -POT;
#ifdef USE_GPU
    if (gpu.on) { for (int i = 0; i < N; i++) sum += gpu.run(i, Gpu::G_BR, 1) / Z; if (gpu.failed) throw std::runtime_error("The graphics card stopped: " + gpu.err); return sum / POT * 100 / 2; }
#endif
    for (int i = 0; i < N; i++) sum += rootRun(i, M_BR, 1, vtmp) / Z; return sum / POT * 100 / 2; }
// final pass: EVs, equities and everything the browser shows
EXPORT(e_finish) void e_finish() {
#ifdef USE_GPU
    if (gpu.on) { for (auto& n : nodes) { free(n.reg); free(n.reg16); n.reg = nullptr; n.reg16 = nullptr; } if (!allocStore(2, 0)) throw std::bad_alloc(); if (!gpu.download()) throw std::runtime_error("Could not read the result from the graphics card"); gpu.release(); }
#endif
    for (auto& n : nodes) if (n.type == ACTION && n.depth <= exportDepth) {      // result buffers get their memory here, not inside the threads that fill them
        for (auto& r : n.rec) r.reserve((size_t)nH[n.player] * (1 + 2 * n.child.size()));
        for (int p = 0; p < N; p++) for (auto& a : n.aux[p]) a.reserve((size_t)3 * nH[p]); }
    headroom(64e6 + 64e6 * nThreads);
    for (int i = 0; i < N; i++) evs[i] = rootRun(i, M_EV, 1, vtmp) / Z; }
EXPORT(e_ev) double e_ev(int p) { return evs[p]; }
// How much each bet size is used, per street and player, weighted by how often each decision point is reached.
// Used to pick the best sizes when the app is asked to find them.
EXPORT(e_usage) const char* e_usage() {
    vector<pair<string, double>> acc;
    auto add = [&](const string& k, double w) { for (auto& e : acc) if (e.first == k) { e.second += w; return; } acc.push_back({k, w}); };
    int mult1[52] = {0}; if (maxDepth >= 1) for (int c = 0; c < 52; c++) if (!onBoard[c]) mult1[rep1[c]]++;
    for (size_t x = 0; x < nodes.size(); x++) {
        Node& n = nodes[x]; if (n.type != ACTION || n.depth > exportDepth || n.depth > 1 || n.isFold.empty() || n.isFold[0]) continue;      // only spots where the player may open the betting
        int p = n.player, o = 1 - p, np = nH[p], nA = (int)n.child.size();
        for (int sl = 0; sl < (int)n.rec.size(); sl++) {
            const vector<float>& rc = n.rec[sl]; const vector<float>& ax = n.aux[o][sl]; if (rc.empty() || ax.empty()) continue;
            vector<float> cm(np); { const float* rr[MAXN] = {0}; rr[o] = ax.data(); rr[p] = rc.data(); allWeight(p, rr, cm.data()); }      // opponent weight each hand can actually be dealt against
            double m = 1; if (n.depth == 1) { for (int c = 0; c < 52; c++) if (!onBoard[c] && slot1[c] == sl) m = mult1[c]; }
            for (int a = 0; a < nA; a++) { double f = 0; for (int h = 0; h < np; h++) f += (double)rc[h] * rc[(size_t)(1 + a) * np + h] * (cm[h] > 0 ? cm[h] : 0);
                string l = n.label[a]; size_t bar = l.find('|'); if (bar != string::npos) l = l.substr(0, bar);
                add(to_string(n.depth) + "|" + to_string(p) + "|" + l, f * m); }
        }
    }
    string& o = outBuf; o = "["; char b[160];
    for (size_t k = 0; k < acc.size(); k++) { const string& key = acc[k].first; size_t a = key.find('|'), c = key.find('|', a + 1);
        snprintf(b, sizeof b, "%s{\"d\":%s,\"p\":%s,\"l\":\"%s\",\"w\":%.6g}", k ? "," : "", key.substr(0, a).c_str(), key.substr(a + 1, c - a - 1).c_str(), key.substr(c + 1).c_str(), acc[k].second); o += b; }
    o += "]"; return o.c_str();
}
EXPORT(e_rec) const float* e_rec(int node, int slot) { Node& n = nodes[node]; if (n.type != ACTION || n.depth > exportDepth || slot < 0 || slot >= (int)n.rec.size() || n.rec[slot].empty()) return nullptr; return n.rec[slot].data(); }
EXPORT(e_aux) const float* e_aux(int p, int node, int slot) { Node& n = nodes[node]; if (n.type != ACTION || n.depth > exportDepth || slot < 0 || slot >= (int)n.aux[p].size() || n.aux[p][slot].empty()) return nullptr; return n.aux[p][slot].data(); }
#if !defined(__wasm__) && !defined(APP_SERVER)
int main(int argc, char** argv) {      // native check of the same interface
    ifstream f(argv[1]); stringstream ss; ss << f.rdbuf(); string t = ss.str();
    e_init(t.c_str(), (int)t.size(), argc > 2 ? atoi(argv[2]) : 2); printf("bytes %.0f\n", (double)needBytes); fflush(stdout); if (ITERS == 0) return 0; if (!e_alloc()) return 1;
#ifdef USE_GPU
    if (!gpuMsg.empty()) printf("%s\n", gpuMsg.c_str());
#endif
    auto T0 = chrono::steady_clock::now(); auto el = [&] { return chrono::duration<double>(chrono::steady_clock::now() - T0).count(); };
    double sc = 1e9; while (itCount < ITERS) { e_iterate(); if (itCount % CHECK_EVERY == 0) { sc = e_exploit(); printf("%d %.4f  %.2fs\n", itCount, sc, el()); fflush(stdout); if (sc <= TARGET) break; } }
    double x2 = -1; if (getenv("CHECK_CPU")) { e_finish(); x2 = 0; double s = -POT; for (int i = 0; i < N; i++) s += rootRun(i, M_BR, 1, vtmp) / Z; x2 = s / POT * 50; } else e_finish();
    printf("EV %.4f %.4f  cpu-check %.4f\n", evs[0], evs[1], x2);
    if (getenv("DUMP")) { FILE* f = fopen(getenv("DUMP"), "wb"); for (auto& n : nodes) if (n.type == ACTION && n.depth <= exportDepth) for (auto& r : n.rec) fwrite(r.data(), 4, r.size(), f); fclose(f); } return 0;
}
#endif
