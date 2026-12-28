// Solving on the graphics card. The whole tree lives in the card's memory. All decision points at the same depth of a
// street, on every board, are handled by one launch, so the card gets big batches and nothing is copied back and forth.
// If the tree is larger than the card's memory, the lines that do not fit are solved by the processor at the same time.
#define CL_TARGET_OPENCL_VERSION 120
#define CL_USE_DEPRECATED_OPENCL_1_2_APIS
#include "CL/cl.h"
#include "gpu_kernels.h"
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef TEXT
#undef CHANCE
#else
#include <dlfcn.h>
#endif
#define CLF(X) X(clGetPlatformIDs) X(clGetPlatformInfo) X(clGetDeviceIDs) X(clGetDeviceInfo) X(clCreateContext) X(clCreateCommandQueue) X(clCreateBuffer) X(clCreateProgramWithSource) X(clBuildProgram) X(clGetProgramBuildInfo) \
 X(clCreateKernel) X(clSetKernelArg) X(clEnqueueNDRangeKernel) X(clEnqueueReadBuffer) X(clEnqueueWriteBuffer) X(clFinish) X(clFlush) X(clReleaseMemObject) X(clReleaseKernel) X(clReleaseProgram) X(clReleaseCommandQueue) X(clReleaseContext) X(clGetEventProfilingInfo) X(clReleaseEvent)
#define X(f) static decltype(&::f) p_##f = nullptr;
CLF(X)
#undef X
struct GpuDev { cl_platform_id pl; cl_device_id id; string name; double mem = 0, maxAlloc = 0; bool cpu = false, unified = false; };
static bool clLoad() {
    static int st = 0; if (st) return st == 1; st = 2;
#ifdef _WIN32
    HMODULE m = LoadLibraryA("OpenCL.dll"); if (!m) return false;
#define X(f) p_##f = (decltype(&::f))(void*)GetProcAddress(m, #f); if (!p_##f) return false;
#else
    void* m = dlopen("libOpenCL.so.1", RTLD_NOW); if (!m) return false;
#define X(f) p_##f = (decltype(&::f))dlsym(m, #f); if (!p_##f) return false;
#endif
    CLF(X)
#undef X
    st = 1; return true;
}
// the best card in the computer: a separate card before one built into the processor, then the most memory
static bool gpuPick(GpuDev& best) {
    if (!clLoad()) return false;
    cl_platform_id pl[16]; cl_uint np = 0; if (p_clGetPlatformIDs(16, pl, &np) != CL_SUCCESS) return false; np = min(np, (cl_uint)16);
    const bool any = getenv("PFS_GPU_ANY") != nullptr; bool found = false; double bs = -1;
    for (cl_uint a = 0; a < np; a++) { cl_device_id dv[16]; cl_uint nd = 0;
        if (p_clGetDeviceIDs(pl[a], any ? CL_DEVICE_TYPE_ALL : CL_DEVICE_TYPE_GPU, 16, dv, &nd) != CL_SUCCESS) continue;
        for (cl_uint b = 0; b < min(nd, (cl_uint)16); b++) { GpuDev d; d.pl = pl[a]; d.id = dv[b]; char nm[256] = {0}; p_clGetDeviceInfo(d.id, CL_DEVICE_NAME, 255, nm, nullptr); d.name = trim(nm);
            cl_ulong v = 0; p_clGetDeviceInfo(d.id, CL_DEVICE_GLOBAL_MEM_SIZE, 8, &v, nullptr); d.mem = (double)v; v = 0; p_clGetDeviceInfo(d.id, CL_DEVICE_MAX_MEM_ALLOC_SIZE, 8, &v, nullptr); d.maxAlloc = (double)v;
            cl_bool u = 0; p_clGetDeviceInfo(d.id, CL_DEVICE_HOST_UNIFIED_MEMORY, sizeof u, &u, nullptr); d.unified = u; cl_device_type t = 0; p_clGetDeviceInfo(d.id, CL_DEVICE_TYPE, sizeof t, &t, nullptr); d.cpu = !(t & CL_DEVICE_TYPE_GPU);
            cl_ulong lm = 0; p_clGetDeviceInfo(d.id, CL_DEVICE_LOCAL_MEM_SIZE, 8, &lm, nullptr); if (lm < 24000) continue;
            if (d.unified && !any) continue;      // graphics built into the processor shares its memory and is no faster than the processor here
            double s = d.mem; if (s > bs) { bs = s; best = d; found = true; } } }
    return found;
}
static int GPU_ON = 0, GPU_PROF = 0, GPU_SWEEP = 0; static string GPU_OPTS; static double GPU_MEM_MB = 0, GPU_BATCH_MB = 0; static string gpuMsg;
static const int GE = 32, GMAXA = 12;
struct Gpu {
    GpuDev dev; cl_context cx = nullptr; cl_command_queue q = nullptr; cl_program pr = nullptr; bool on = false; int launches = 0;
    enum { K_FWD, K_BWD, K_BOPP, K_DEAL, K_CHANCE, K_SD, K_FOLD, K_FOLDU, K_FWDU, K_BWDU, NK }; cl_kernel k[NK] = {0};
    // 16-bit values one decision point takes on one board of the last street
    int blk(int nA, int n) const { return rb == 1 ? (nA * 2 + 1) * n / 2 : (2 * nA + 1) * n; }
    struct Lv { int p, ls, cnt, own; };      // own: how many of these the acting player still needs his own reach below
    struct Lists { vector<vector<Lv>> lev; int sd[2] = {0, 0}, nsd[2] = {0, 0}, fo[2] = {0, 0}, nfo[2] = {0, 0}, deal = 0, ch = 0, nroot = 0; double ids = 0, rel = 0; };      // ids: scratch rows per board, rel: storage per board
    struct Group { vector<int> roots, chNode; Lists L; };
    struct Batch { int g, t0, t1, s0, S, page; cl_uint base; size_t len; bool gpu; };
    struct CpuTask { int ch, t, vid; };
    vector<Group> groups; vector<Batch> batches; vector<CpuTask> cpuT; vector<int> tbl; vector<Lists> up;
    vector<int> vid, rid[2], rowOf, par, ls0, slotCard, dep; vector<int> relOf; vector<int> parentOf, actOf;
    int D = 0, SP = 0, SL = 0, nB[2], nU[2], nL[2], NSU = 0, NSL = 0, scrRows = 0; size_t upBase[2] = {0, 0}, upLen = 0;
    vector<uint16_t> ordH[2];
    cl_mem mTbl = nullptr, mPar[2] = {0, 0}, mOrd[2][2] = {{0}}, mInv[2][2] = {{0}}, mPerm[2] = {0}, mCst[2] = {0}, mCen[2] = {0}, mRec[2] = {0}, mLst[2] = {0}, mLc[2] = {0}, mRecU[2] = {0}, mLstU[2] = {0}, mLcU[2] = {0}, mScr = nullptr, mUp[2] = {0}, mStU = nullptr;
    bool bitsSet = false, compact = false; int rb = 2, ab = 2, padP = 0, lcN[2] = {1, 1}, lcUN[2] = {1, 1}; vector<cl_mem> pages; double used = 0, budget = 0, pageMax = 0;
    vector<cl_mem> allMem; bool failed = false; string err;
    vector<float> rIn[2], vOut;
    void bad(const string& m) { if (!failed) { failed = true; err = m; } }
    cl_mem buf(size_t bytes, const void* data = nullptr, bool ro = false) { cl_int e = 0; bytes = max(bytes, (size_t)16);
        cl_mem m = p_clCreateBuffer(cx, ro ? CL_MEM_READ_ONLY : CL_MEM_READ_WRITE, bytes, nullptr, &e); if (e != CL_SUCCESS || !m) { bad("the card refused " + to_string(bytes >> 20) + " MB"); return nullptr; }
        used += bytes; allMem.push_back(m); if (data && (e = p_clEnqueueWriteBuffer(q, m, CL_TRUE, 0, bytes, data, 0, nullptr, nullptr)) != CL_SUCCESS) bad("could not copy to the card (" + to_string(e) + ")"); return m; }
    template <class T> cl_mem bufV(vector<T>& v) { if (v.empty()) v.resize(1); while (v.size() * sizeof(T) < 16) v.push_back(T()); return buf(v.size() * sizeof(T), v.data(), true); }
    void zero(cl_mem m, size_t bytes) { static vector<char> z((size_t)16 << 20, 0); for (size_t o = 0; o < bytes && !failed; o += z.size()) if (p_clEnqueueWriteBuffer(q, m, CL_TRUE, o, min(z.size(), bytes - o), z.data(), 0, nullptr, nullptr) != CL_SUCCESS) bad("could not clear the card's memory"); }
    struct A { Gpu& g; cl_kernel k; int n = 0; template <class T> A& operator()(const T& v) { cl_int e = p_clSetKernelArg(k, n++, sizeof(T), &v); if (e) g.bad("argument " + to_string(n - 1) + ": " + to_string(e)); return *this; } A& loc(size_t b) { p_clSetKernelArg(k, n++, b, nullptr); return *this; } };
    vector<pair<int, cl_event>> evs_; double tk[NK] = {0}; int nk[NK] = {0};
    void drain() { for (auto& e : evs_) { cl_ulong a = 0, b = 0; p_clGetEventProfilingInfo(e.second, CL_PROFILING_COMMAND_START, 8, &a, nullptr); p_clGetEventProfilingInfo(e.second, CL_PROFILING_COMMAND_END, 8, &b, nullptr); tk[e.first] += (b - a) * 1e-9; nk[e.first]++; p_clReleaseEvent(e.second); } evs_.clear(); }
    void go(int kk, int n, int s, int c, size_t lz = 0) { if (c <= 0 || s <= 0 || failed) return; size_t L0 = lz ? lz : 64, gl[3] = {(n + L0 - 1) / L0 * L0, (size_t)s, (size_t)c}, lo[3] = {L0, 1, 1}; cl_event ev = nullptr; cl_int e = p_clEnqueueNDRangeKernel(q, k[kk], 3, nullptr, gl, lo, 0, nullptr, GPU_PROF ? &ev : nullptr); launches++; if (ev) evs_.push_back({kk, ev}); if (e != CL_SUCCESS) bad("launch " + to_string(kk) + " failed: " + to_string(e)); }
    int wg = 64, jb = 8; void goSD(int kk, int s, int c) { go(kk, wg, s, c, wg); }

    // ---- tables that describe the tree
    int row() { tbl.resize(tbl.size() + GE, 0); return (int)(tbl.size() / GE) - 1; }
    static int fb(double x) { float f = (float)x; int i; memcpy(&i, &f, 4); return i; }
    // lists for the part of one street that hangs below the given roots; ids and storage are numbered from zero for this part
    void mkLists(const vector<int>& roots, Lists& L, bool last) {
        int ids = 0; double rel = 0; vector<vector<int>> lv(1); vector<int> all;
        for (int r : roots) { rid[0][r] = ids++; rid[1][r] = ids++; vid[r] = ids++; lv[0].push_back(r); }
        for (size_t l = 0; l < lv.size(); l++) { vector<int> nx;
            for (int x : lv[l]) { all.push_back(x); Node& n = nodes[x]; if (n.type != ACTION) continue; int nA = (int)n.child.size(), p = n.player;
                relOf[x] = (int)rel; rel += last ? blk(nA, nL[p]) : (2.0 * nA + 1) * nU[p];
                for (int a = 0; a < nA; a++) { int c = n.child[a]; rid[p][c] = ids++; rid[1 - p][c] = rid[1 - p][x]; vid[c] = ids++; nx.push_back(c); } }
            if (!nx.empty()) lv.push_back(nx); }
        L.ids = ids; L.rel = rel; L.lev.assign(lv.size(), {});
        // a player's own reach is only needed below a node if he still acts there, or if the next street starts there
        vector<int> need(nodes.size(), 0);
        for (size_t z = all.size(); z-- > 0;) { Node& n = nodes[all[z]]; if (n.type == CHANCE) need[all[z]] = 3; else if (n.type == ACTION) { int m = 1 << n.player; for (int c : n.child) m |= need[c]; need[all[z]] = m; } }
        for (size_t l = 0; l < lv.size(); l++) for (int p = 0; p < 2; p++) { int ls = (int)(tbl.size() / GE), cnt = 0, own = 0;
            for (int part = 0; part < 2; part++) for (int x : lv[l]) { Node& n = nodes[x]; if (n.type != ACTION || n.player != p) continue; bool nd = false; for (int c : n.child) nd |= need[c] >> p & 1; if (nd != (part == 0)) continue; own += nd; int r = row(); int* e = &tbl[(size_t)r * GE]; int nA = (int)n.child.size(); cnt++;
                e[0] = relOf[x]; e[1] = nA; e[2] = rid[p][x]; e[4] = vid[x]; e[5] = (int)((uint32_t)x * 40503u); for (int a = 0; a < nA; a++) { int c = n.child[a]; if (need[c] >> p & 1) e[3] |= 1 << a; e[8 + a] = rid[p][c]; e[20 + a] = vid[c]; } }
            if (cnt) L.lev[l].push_back({p, ls, cnt, own}); }
        for (int i = 0; i < 2; i++) { vector<char> fused(nodes.size(), 0); int o = 1 - i;
            L.sd[i] = (int)(tbl.size() / GE);
            for (int x : all) { Node& n = nodes[x]; if (n.type != TERMINAL || n.active != 3) continue; int r = row(); int* e = &tbl[(size_t)r * GE]; double T = POT + n.commit[0] + n.commit[1];
                e[2] = rid[o][x]; e[4] = vid[x]; e[5] = -1; e[6] = fb(0.5 * T); e[7] = fb(n.commit[i]); L.nsd[i]++;
                int pa = parentOf[x]; if (pa >= 0 && nodes[pa].type == ACTION && nodes[pa].player == i && nodes[pa].isFold[0]) { int f = nodes[pa].child[0]; fused[f] = 1; e[5] = vid[f]; e[8] = fb(-nodes[pa].commit[i]); } }
            L.fo[i] = (int)(tbl.size() / GE);
            for (int x : all) { Node& n = nodes[x]; if (n.type != TERMINAL || n.active == 3 || fused[x]) continue; int r = row(); int* e = &tbl[(size_t)r * GE]; e[2] = rid[o][x]; e[4] = vid[x]; L.nfo[i]++;
                e[6] = n.active == (1 << i) ? fb(POT + n.commit[o]) : fb(-n.commit[i]); } }
    }
    static uint16_t same16(int p, int h) { return sameIdx2[p][h] < 0 ? 0xFFFF : (uint16_t)sameIdx2[p][h]; }
    // running-total positions for one hand order. oo: opponent's hands in order (0xFFFF none). st/so: strengths, or null when nobody shows down here
    static void mkRec(int i, int nI, const uint16_t* oi, const int* si, int cntI, int nO, const uint16_t* oo, const int* so, int cntO, const vector<int>& posO, uint16_t* rec, uint16_t* cst, uint16_t* cl) {
        int o = 1 - i, cnt[52] = {0}; for (int j = 0; j < cntO; j++) { if (oo[j] == 0xFFFF) continue; cnt[hands[o][oo[j]].a]++; cnt[hands[o][oo[j]].b]++; }
        cst[0] = 0; for (int c = 0; c < 52; c++) cst[c + 1] = (uint16_t)(cst[c] + cnt[c]);
        int fill[52]; for (int c = 0; c < 52; c++) fill[c] = cst[c]; for (int j = 0; j < cntO; j++) { if (oo[j] == 0xFFFF) continue; const Hand& h = hands[o][oo[j]]; cl[fill[h.a]++] = (uint16_t)j; cl[fill[h.b]++] = (uint16_t)j; }
        int les[52] = {0}, leq[52] = {0}; int j0 = 0, j1 = 0;
        for (int x = 0; x < nI; x++) { uint16_t* r = rec + (size_t)x * 8; for (int z = 0; z < 8; z++) r[z] = 0xFFFF; if (x >= cntI || oi[x] == 0xFFFF) continue; int h = oi[x]; const Hand& H = hands[i][h];
            r[6] = (uint16_t)(H.a | H.b << 8); int sm = sameIdx2[i][h]; r[7] = sm < 0 ? 0xFFFF : (uint16_t)posO[sm]; if (!si) continue;
            while (j0 < cntO && so[j0] < si[x]) { les[hands[o][oo[j0]].a]++; les[hands[o][oo[j0]].b]++; j0++; } while (j1 < cntO && so[j1] <= si[x]) { leq[hands[o][oo[j1]].a]++; leq[hands[o][oo[j1]].b]++; j1++; }
            r[0] = (uint16_t)j0; r[1] = (uint16_t)j1; r[2] = (uint16_t)(cst[H.a] + les[H.a]); r[3] = (uint16_t)(cst[H.b] + les[H.b]); r[4] = (uint16_t)(cst[H.a] + leq[H.a]); r[5] = (uint16_t)(cst[H.b] + leq[H.b]); }
    }
    void release() { for (auto m : allMem) p_clReleaseMemObject(m); allMem.clear(); pages.clear(); for (auto& x : k) if (x) p_clReleaseKernel(x), x = nullptr; if (pr) p_clReleaseProgram(pr); if (q) p_clReleaseCommandQueue(q); if (cx) p_clReleaseContext(cx); pr = nullptr; q = nullptr; cx = nullptr; on = false; }

    // ---- set everything up. False (with a reason in err) means: use the processor instead.
    bool init() {
        if (K != 2 || N != 2) { err = "Omaha is solved on the processor"; return false; }
        if (maxDepth < 1) { err = "a single river is quicker on the processor"; return false; }
        for (auto& n : nodes) if (n.type == ACTION && n.child.size() > (size_t)GMAXA) { err = "more than 12 choices at one decision"; return false; }
        if (nodes[0].type != ACTION) { err = "nothing to decide on the first street"; return false; }
        if (!gpuPick(dev)) { err = "no graphics card that can compute was found"; return false; }
        cl_int e = 0; cl_context_properties cp[3] = {CL_CONTEXT_PLATFORM, (cl_context_properties)dev.pl, 0}; cx = p_clCreateContext(cp, 1, &dev.id, nullptr, nullptr, &e); if (e) { err = "the graphics driver did not start (" + to_string(e) + ")"; return false; }
        q = p_clCreateCommandQueue(cx, dev.id, GPU_PROF ? CL_QUEUE_PROFILING_ENABLE : 0, &e); if (e) { err = "the graphics driver did not start (" + to_string(e) + ")"; return false; }
        int mxA = 1; for (auto& n : nodes) if (n.type == ACTION) mxA = max(mxA, (int)n.child.size()); mxA = mxA <= 4 ? 4 : mxA <= 6 ? 6 : 12;
        { size_t z = GPU_OPTS.find("-DWG="); if (z != string::npos) wg = max(64, atoi(GPU_OPTS.c_str() + z + 5)); z = GPU_OPTS.find("bits="); if (z != string::npos) { int v = atoi(GPU_OPTS.c_str() + z + 5); rb = v / 10; ab = v % 10; bitsSet = true; GPU_OPTS.erase(z, 7); } z = GPU_OPTS.find("-DJB="); if (z != string::npos) jb = atoi(GPU_OPTS.c_str() + z + 5); }
        D = maxDepth; SP = nSlots[D - 1]; SL = nSlots[D]; for (int p = 0; p < 2; p++) nB[p] = nH[p];
        // last street: boards, and each player's hands in order of strength on each
        vector<array<int, 2>> bd(SL); par.assign(SL, 0); ls0.assign(SP + 1, 0);
        if (D == 1) { for (int c = 0; c < 52; c++) if (!onBoard[c] && rep1[c] == c) bd[slot1[c]] = {c, -1}; ls0[1] = SL; }
        else { for (int c1 = 0; c1 < 52; c1++) { if (onBoard[c1] || rep1[c1] != c1) continue; int t = slot1[c1]; for (int c = 0; c < 52; c++) if (!onBoard[c] && c != c1 && rep2[c1][c] == c) { int s = slot2[c1][c]; bd[s] = {c1, c}; par[s] = t; ls0[t + 1] = max(ls0[t + 1], s + 1); } } }
        for (int p = 0; p < 2; p++) { int m = 0; for (auto& b : bd) { int d[2] = {b[0], b[1]}; m = max(m, (int)sdTab[sdKey(D, d)].ord[p].size()); } nL[p] = (m + 15) / 16 * 16; nU[p] = (nB[p] + 15) / 16 * 16; }
        NSU = (max(nB[0], nB[1]) + 15) / 16 * 16; NSL = max(nL[0], nL[1]);
        budget = GPU_MEM_MB > 0 ? GPU_MEM_MB * 1048576 : dev.cpu ? 2e9 : dev.mem * 0.84 - 150e6;      // measured: past about 85% of a 6 GB card Windows starts moving memory off it and it gets four times slower
        if (GPU_OPTS.find("bits") == string::npos && !bitsSet) { double need = 0; for (auto& n : nodes) if (n.type == ACTION) need += (2.0 * n.child.size() + 1) * (n.depth == D ? (double)nL[n.player] * SL : (double)nU[n.player] * nSlots[n.depth]) * 2;
            need += 130e6 + SL * 45.0 * NSL; compact = need > budget; if (compact) rb = ab = 1; }
        const int q4 = 4 * wg, pn = (NSL + wg - 1) / wg * wg; for (int p = 0; p < 2; p++) { lcN[p] = (2 * NSL + q4 - 1) / q4 * q4; lcUN[p] = (2 * NSU + q4 - 1) / q4 * q4; } padP = pn;
        pr = p_clCreateProgramWithSource(cx, 1, &GPU_SRC, nullptr, &e); string opt = "-DCLN=" + to_string(lcN[0]) + " -DCLNU=" + to_string(lcUN[0]) + " -DPN=" + to_string(pn) + " -DNSLAST=" + to_string(NSL) + " -DNSUP=" + to_string(NSU) + tops() + " -DRB=" + to_string(rb) + " -DAB=" + to_string(ab) + " -cl-mad-enable -DMAXA=" + to_string(mxA) + " " + GPU_OPTS;
        bool built = !e && p_clBuildProgram(pr, 1, &dev.id, opt.c_str(), nullptr, nullptr) == CL_SUCCESS;
        if (!e && !built) { opt += " -DNOHINT"; p_clReleaseProgram(pr); pr = p_clCreateProgramWithSource(cx, 1, &GPU_SRC, nullptr, &e); built = !e && p_clBuildProgram(pr, 1, &dev.id, opt.c_str(), nullptr, nullptr) == CL_SUCCESS; }      // some drivers do not know the loop hint
        if (!built) { size_t n = 0; p_clGetProgramBuildInfo(pr, dev.id, CL_PROGRAM_BUILD_LOG, 0, nullptr, &n); string lg(n, 0); if (n) p_clGetProgramBuildInfo(pr, dev.id, CL_PROGRAM_BUILD_LOG, n, &lg[0], nullptr); fprintf(stderr, "%s\n", lg.c_str()); err = "the graphics driver could not build the solver"; return false; }
        const char* kn[NK] = {"fwd", "bwd", "bopp", "deal", "chance", "sd", "fold", "foldu", "fwdu", "bwdu"}; for (int x = 0; x < NK; x++) { k[x] = p_clCreateKernel(pr, kn[x], &e); if (e) { err = string("missing GPU program ") + kn[x]; return false; } }

        parentOf.assign(nodes.size(), -1); for (size_t x = 0; x < nodes.size(); x++) for (int c : nodes[x].child) parentOf[c] = (int)x;
        vid.assign(nodes.size(), -1); rid[0] = rid[1] = vid; relOf.assign(nodes.size(), 0);
        for (int p = 0; p < 2; p++) { ordH[p].assign((size_t)SL * nL[p], 0xFFFF); }
        vector<uint16_t> inv[2], rec[2], lst[2], lc[2];
        for (int p = 0; p < 2; p++) { inv[p].assign((size_t)SL * nB[p], 0xFFFF); rec[p].resize((size_t)SL * nL[p] * 8); lst[p].resize((size_t)SL * 53); lc[p].assign((size_t)SL * lcN[p], 0xFFFF); }
        pool.run(SL, [&](int s) { int d[2] = {bd[s][0], bd[s][1]}; SD& sd = sdTab[sdKey(D, d)]; vector<int> pos[2];
            for (int p = 0; p < 2; p++) { pos[p].assign(nB[p], 0xFFFF); int m = (int)sd.ord[p].size(); for (int x = 0; x < m; x++) { int h = sd.ord[p][x]; ordH[p][(size_t)s * nL[p] + x] = (uint16_t)h; inv[p][(size_t)s * nB[p] + h] = (uint16_t)x; pos[p][h] = x; } }
            for (int i = 0; i < 2; i++) { int o = 1 - i; mkRec(i, nL[i], sd.ord[i].data(), sd.str[i].data(), (int)sd.ord[i].size(), nL[o], sd.ord[o].data(), sd.str[o].data(), (int)sd.ord[o].size(), pos[o], &rec[i][(size_t)s * nL[i] * 8], &lst[o][(size_t)s * 53], &lc[o][(size_t)s * lcN[o]]); } });
        for (int p = 0; p < 2; p++) { mOrd[1][p] = bufV(ordH[p]); mInv[1][p] = bufV(inv[p]); mRec[p] = bufV(rec[p]); mLst[p] = bufV(lst[p]); mLc[p] = bufV(lc[p]); }
        // earlier streets keep the plain hand order; folds there use one table per board (all the same, blocked hands have no weight)
        int SUm = nSlots[D - 1];
        for (int i = 0; i < 2; i++) { int o = 1 - i; vector<uint16_t> oi(nB[i]), oo(nB[o]), r((size_t)nU[i] * 8), c(53), l(lcUN[o], 0xFFFF); vector<int> ps(nB[o]); for (int x = 0; x < nB[i]; x++) oi[x] = (uint16_t)x; for (int x = 0; x < nB[o]; x++) oo[x] = (uint16_t)x, ps[x] = x;
            mkRec(i, nU[i], oi.data(), nullptr, nB[i], nB[o], oo.data(), nullptr, nB[o], ps, r.data(), c.data(), l.data());
            vector<uint16_t> R, Cc, Ll; for (int s = 0; s < SUm; s++) { R.insert(R.end(), r.begin(), r.end()); Cc.insert(Cc.end(), c.begin(), c.end()); Ll.insert(Ll.end(), l.begin(), l.end()); }
            mRecU[i] = bufV(R); mLstU[o] = bufV(Cc); mLcU[o] = bufV(Ll); }
        // which stored board each real card uses, and how suits are swapped to get there
        for (int p = 0; p < 2; p++) { vector<uint16_t> pm((size_t)16 * nB[p]); for (int a = 0; a < 4; a++) for (int b = 0; b < 4; b++) for (int h = 0; h < nB[p]; h++) pm[(size_t)(a * 4 + b) * nB[p] + h] = swp[p][a][b].empty() ? (uint16_t)h : (uint16_t)swp[p][a][b][h]; mPerm[p] = bufV(pm); }
        auto cards = [&](int d) { vector<int> st, en; st.push_back(0); int np = nSlots[d];
            for (int t = 0; t < np; t++) { int c1 = -1; if (d == 1) for (int c = 0; c < 52; c++) if (!onBoard[c] && rep1[c] == c && slot1[c] == t) c1 = c;
                for (int c = 0; c < 52; c++) { if (onBoard[c] || c == c1) continue; int r = d == 0 ? rep1[c] : rep2[c1][c]; en.push_back(d == 0 ? slot1[r] : slot2[c1][r]); en.push_back(r == c ? -1 : (r & 3) * 4 + (c & 3)); } st.push_back((int)en.size() / 2); }
            mCst[d] = bufV(st); mCen[d] = bufV(en); };
        cards(0); if (D == 2) cards(1);
        mPar[D - 1] = bufV(par);
        slotCard.assign(nSlots[1], -1); for (int c = 0; c < 52; c++) if (!onBoard[c] && rep1[c] == c) slotCard[slot1[c]] = c;
        if (D == 2) { vector<int> z(nSlots[1], 0); mPar[0] = bufV(z); for (int p = 0; p < 2; p++) { vector<uint16_t> o((size_t)nSlots[1] * nB[p]); for (int s = 0; s < nSlots[1]; s++) for (int h = 0; h < nB[p]; h++) { int c = slotCard[s]; o[(size_t)s * nB[p] + h] = hands[p][h].a == c || hands[p][h].b == c ? 0xFFFF : (uint16_t)h; } mOrd[0][p] = bufV(o); mInv[0][p] = mOrd[0][p]; } }
        if (failed) return false;

        // earlier streets: one part per street. last street: groups of lines, cut into batches of boards
        up.resize(D); vector<int> roots = {0}; vector<int> chN[2];
        for (int d = 0; d < D; d++) { mkLists(roots, up[d], false); chN[d].clear(); for (size_t x = 0; x < nodes.size(); x++) if (nodes[x].type == CHANCE && nodes[x].depth == d) chN[d].push_back((int)x); roots.clear(); for (int c : chN[d]) roots.push_back(nodes[c].child[0]);
            up[d].deal = up[d].ch = (int)(tbl.size() / GE); up[d].nroot = 0; }
        if (D == 2) linkRoots(chN[0], up[1]);
        double wantScr = GPU_BATCH_MB > 0 ? GPU_BATCH_MB * 1048576 : 96e6;
        if (chN[D - 1].empty()) { err = "no later street to solve"; return false; }
        auto cost = [&](int r) { double ids = 3; vector<int> st = {r}; while (!st.empty()) { int x = st.back(); st.pop_back(); if (nodes[x].type == ACTION) { ids += 2.0 * nodes[x].child.size(); for (int c : nodes[x].child) st.push_back(c); } } return ids; };
        for (size_t z = 0; z < chN[D - 1].size();) { Group g; double c = 0; while (z < chN[D - 1].size()) { double w = cost(nodes[chN[D - 1][z]].child[0]); if (!g.roots.empty() && (c + w) * SL * NSL * 4 > wantScr) break; c += w; g.chNode.push_back(chN[D - 1][z]); g.roots.push_back(nodes[chN[D - 1][z]].child[0]); z++; } groups.push_back(g); }
        vector<int> keep[3]; double maxScr = 0; pageMax = min(max(dev.maxAlloc, 1e8), 3.9e9);      // positions inside a page are 32-bit counts of 16-bit values
        for (auto& g : groups) { for (int& x : g.roots) x = x; mkLists(g.roots, g.L, true); linkRoots(g.chNode, g.L); }
        for (int gi = 0; gi < (int)groups.size(); gi++) { Group& g = groups[gi];
            for (int t = 0; t < SP;) { int t1 = t + 1; while (t1 < SP && g.L.ids * (ls0[t1 + 1] - ls0[t]) * NSL * 4 <= wantScr && g.L.rel * (ls0[t1 + 1] - ls0[t]) * 2 <= pageMax) t1++;
                Batch b; b.g = gi; b.t0 = t; b.t1 = t1; b.s0 = ls0[t]; b.S = ls0[t1] - ls0[t]; b.len = (size_t)(g.L.rel * b.S); b.gpu = false; b.page = -1; b.base = 0; if (b.len * 2.0 > pageMax || g.L.rel > 2e9) { err = "one line of this tree is too big for the card"; return false; } batches.push_back(b); maxScr = max(maxScr, g.L.ids * b.S * NSL); t = t1; } }
        if (maxScr > 2e9) { err = "this tree is too wide for the card"; return false; }
        mTbl = bufV(tbl); mScr = buf((size_t)maxScr * 4);
        for (int d = 0; d < D; d++) { mUp[d] = buf((size_t)(up[d].ids * nSlots[d] * NSU * 4)); upBase[d] = upLen; upLen += (size_t)(up[d].rel * nSlots[d]); }
        if (upLen * 2.0 > pageMax || upLen > 4e9) { err = "the early streets are too big for the card"; return false; }
        mStU = buf(upLen * 2); if (failed) return false; zero(mStU, upLen * 2);
        // fill the card; what is left over goes to the processor
        double left = budget - used; size_t cur = 0; vector<size_t> pl; double gpuB = 0, cpuB = 0;
        for (auto& b : batches) { if (b.len * 2.0 > left) { cpuB += b.len * 2.0; continue; } if (pl.empty() || (pl.back() + b.len) * 2.0 > pageMax) pl.push_back(0); b.page = (int)pl.size() - 1; b.base = (cl_uint)pl.back(); pl.back() += b.len; b.gpu = true; left -= b.len * 2.0; gpuB += b.len * 2.0; }
        for (size_t n : pl) { cl_mem m = buf(n * 2); if (!m) break; zero(m, n * 2); pages.push_back(m); }
        if (failed) return false; if (pages.empty()) { err = "the card has too little free memory"; return false; }
        for (auto& b : batches) if (!b.gpu) for (size_t z = 0; z < groups[b.g].roots.size(); z++) for (int t = b.t0; t < b.t1; t++) cpuT.push_back({groups[b.g].chNode[z], t, 0});
        if (!cpuT.empty()) { sort(cpuT.begin(), cpuT.end(), [](const CpuTask& a, const CpuTask& b) { return a.ch != b.ch ? a.ch < b.ch : a.t < b.t; }); rIn[0].resize((size_t)(up[D - 1].ids * SP * NSU)); }
        share = gpuB / max(1.0, gpuB + cpuB); on = true; (void)cur; (void)keep;
        p_clFinish(q); return !failed;
    }
    // the largest regret and average the 8-bit form has to hold, as powers of two
    string tops() const { double w = 0; for (int p = 0; p < 2; p++) { double t = 0; for (auto& h : hands[p]) t += h.w; w = max(w, t); } char b[96]; snprintf(b, sizeof b, " -DRTOP=%.2ff -DATOP=1.0f", log2((POT + 2 * STACK) * w * 8) - 7); return b; }
    double share = 1;
    void linkRoots(const vector<int>& ch, Lists& L) {      // e: up reach / reach here for each player, value here / value above
        L.deal = L.ch = (int)(tbl.size() / GE); L.nroot = (int)ch.size();
        for (int c : ch) { int r = row(); int* e = &tbl[(size_t)r * GE]; int x = nodes[c].child[0]; e[0] = rid[0][c]; e[1] = rid[0][x]; e[2] = rid[1][c]; e[3] = rid[1][x]; e[4] = vid[x]; e[5] = vid[c]; } }

    enum { G_CFR = 0, G_BR = 1 };
    void forward(const Lists& L, int i, int mode, bool last, int S, cl_uint base, cl_mem st, cl_mem scr, float strD, cl_uint seed) {
        for (auto& lv : L.lev) for (auto& v : lv) { int own = v.p == i; if (own && mode == G_BR) continue; int n = last ? nL[v.p] : nU[v.p];
            const int kf = last ? K_FWD : K_FWDU; A{*this, k[kf]}(mTbl)(v.ls)(n)(S)(last ? NSL : NSU)(base)(st)(scr)(own)((int)(mode == G_BR))(seed); go(kf, n / 4, S, own ? v.own : v.cnt); } }
    void backward(const Lists& L, int i, int mode, bool last, int S, int s0, cl_uint base, cl_mem st, cl_mem scr, float pd, float nd, float strD, cl_uint seed) {
        int n = last ? nL[i] : nU[i], o = 1 - i, NS = last ? NSL : NSU;
        if (L.nsd[i]) { const int no = nL[o], pn = padP; A{*this, k[K_SD]}(mTbl)(L.sd[i])(L.nsd[i])(n)(S)(s0)(NS)(mRec[i])(mLst[o])(mLc[o])(scr).loc((size_t)(pn + 1) * 4).loc((size_t)(lcN[o] + 1) * 4).loc(52 * 8).loc((size_t)wg * 8)(no); goSD(K_SD, (L.nsd[i] + jb - 1) / jb, S); }
        if (L.nfo[i]) { const int cn = last ? lcN[o] : lcUN[o], fk = last ? K_FOLD : K_FOLDU; A{*this, k[fk]}(mTbl)(L.fo[i])(L.nfo[i])(n)(S)(s0)(NS)(last ? mRec[i] : mRecU[i])(last ? mLst[o] : mLstU[o])(last ? mLc[o] : mLcU[o])(scr).loc((size_t)(cn + 1) * 4).loc(52 * 4).loc((size_t)wg * 4).loc((size_t)(NSU + wg) * 4)(last ? nL[o] : nU[o]); goSD(fk, (L.nfo[i] + jb - 1) / jb, S); }
        for (size_t l = L.lev.size(); l-- > 0;) for (auto& v : L.lev[l]) {
            if (v.p == i) { const int kb = last ? K_BWD : K_BWDU; A{*this, k[kb]}(mTbl)(v.ls)(n)(S)(NS)(base)(st)(scr)((int)(mode == G_BR))(pd)(nd)(strD)(seed); go(kb, n / 4, S, v.cnt); }
            else { A{*this, k[K_BOPP]}(mTbl)(v.ls)(n)(S)(NS)(scr); go(K_BOPP, n / 4, S, v.cnt); } } }
    void doDeal(const Lists& L, int d, int i, int mode, int S, int s0, cl_mem from, cl_mem to) { bool last = d + 1 == D;
        for (int p = 0; p < 2; p++) { if (mode == G_BR && p == i) continue; int n = last ? nL[p] : nB[p], NS = last ? NSL : NSU; A{*this, k[K_DEAL]}(mTbl)(L.deal)(n)(S)(s0)(NS)(nSlots[d])(NSU)(mPar[d])(n)(mOrd[last][p])(from)(to)(2 * p); go(K_DEAL, NS, L.nroot, S); } }
    void doChance(const Lists& L, int d, int i, int S, int s0, int t0, int t1, cl_mem to, cl_mem from) { bool last = d + 1 == D; float sc = 1.0f / (52 - n0 - d - 4);
        A{*this, k[K_CHANCE]}(mTbl)(L.ch)(nB[i])(S)(s0)(last ? NSL : NSU)(nSlots[d])(t0)(NSU)(mCst[d])(mCen[d])(mPerm[i])(mInv[last][i])(to)(from)(sc); go(K_CHANCE, nB[i], t1 - t0, L.nroot); }
    // one pass for player i; returns his value for the whole hand
    double run(int i, int mode, int iter) {
        double t = iter; float pd = (float)(pow(t, DCFR_A) / (pow(t, DCFR_A) + 1)), nd = (float)DCFR_NEG, sd = (float)pow(t / (t + 1), DCFR_G); cl_uint seed = (cl_uint)(iter * 2654435761u + i * 97u);
        vector<float> w[2]; for (int p = 0; p < 2; p++) { w[p].assign(NSU, 0); for (int h = 0; h < nB[p]; h++) w[p][h] = hands[p][h].w; cl_int e = p_clEnqueueWriteBuffer(q, mUp[0], CL_TRUE, (size_t)rid[p][0] * NSU * 4, (size_t)NSU * 4, w[p].data(), 0, nullptr, nullptr); if (e) bad("copy to card: " + to_string(e)); }
        for (int d = 0; d < D; d++) { if (d) doDeal(up[d], d - 1, i, mode, nSlots[d], 0, mUp[d - 1], mUp[d]); forward(up[d], i, mode, false, nSlots[d], (cl_uint)upBase[d], mStU, mUp[d], sd, seed); }
        const int Pd = D - 1;
        if (!cpuT.empty() && !failed) { cl_int e = p_clEnqueueReadBuffer(q, mUp[Pd], CL_TRUE, 0, rIn[0].size() * 4, rIn[0].data(), 0, nullptr, nullptr); if (e) bad("copy from card: " + to_string(e)); }
        int since = 0;
        for (auto& b : batches) { if (!b.gpu || failed) continue; Lists& L = groups[b.g].L; cl_mem pg = pages[b.page];
            doDeal(L, Pd, i, mode, b.S, b.s0, mUp[Pd], mScr);
            forward(L, i, mode, true, b.S, b.base, pg, mScr, sd, seed + 1);
            backward(L, i, mode, true, b.S, b.s0, b.base, pg, mScr, pd, nd, sd, seed + 2);
            doChance(L, Pd, i, b.S, b.s0, b.t0, b.t1, mUp[Pd], mScr); if (++since == 4) { p_clFlush(q); since = 0; } }
        p_clFlush(q);
        if (!cpuT.empty() && !failed) { const int nC = (int)cpuT.size(); cpuOut.resize((size_t)nC * NSU);
            pool.run(nC, [&](int x) { const CpuTask& T = cpuT[x]; Ctx c; c.i = i; c.mode = mode == G_BR ? M_BR : M_CFR; c.depth = Pd; c.slot = T.t; c.dealt[0] = Pd == 1 ? slotCard[T.t] : -1; c.dealt[1] = -1; c.posD = pd; c.negD = nd; c.strD = sd;
                const float* rr[MAXN] = {0}; for (int p = 0; p < 2; p++) rr[p] = rIn[0].data() + ((size_t)rid[p][T.ch] * SP + T.t) * NSU;
                // measuring exploitability does not need our own reach, and the card did not compute it
                trav(T.ch, c, rr, cpuOut.data() + (size_t)x * NSU, tlsArena, false); });
            for (int x = 0; x < nC && !failed;) { int y = x + 1; while (y < nC && cpuT[y].ch == cpuT[x].ch && cpuT[y].t == cpuT[y - 1].t + 1) y++;
                cl_int e = p_clEnqueueWriteBuffer(q, mUp[Pd], CL_FALSE, ((size_t)vid[cpuT[x].ch] * SP + cpuT[x].t) * NSU * 4, (size_t)(y - x) * NSU * 4, cpuOut.data() + (size_t)x * NSU, 0, nullptr, nullptr); if (e) bad("copy to card: " + to_string(e)); x = y; } }
        for (int d = D - 1; d >= 0; d--) { backward(up[d], i, mode, false, nSlots[d], 0, (cl_uint)upBase[d], mStU, mUp[d], pd, nd, sd, seed + 3); if (d) doChance(up[d], d - 1, i, nSlots[d], 0, 0, nSlots[d - 1], mUp[d - 1], mUp[d]); }
        vOut.assign(NSU, 0); cl_int e = failed ? 0 : p_clEnqueueReadBuffer(q, mUp[0], CL_TRUE, (size_t)vid[0] * NSU * 4, (size_t)NSU * 4, vOut.data(), 0, nullptr, nullptr); if (e) bad("copy from card: " + to_string(e));
        if (GPU_PROF) drain();
        double ev = 0; for (int h = 0; h < nB[i]; h++) ev += (double)hands[i][h].w * vOut[h]; if (!std::isfinite(ev)) bad("the card returned numbers that make no sense"); return ev;
    }
    vector<float> cpuOut;

    // ---- after the solve: bring the average strategies back for the result screens
    void store(int x, int slot, const uint16_t* b, int n, const uint16_t* ord, int RBy, int ABy) {
        Node& nd = nodes[x]; int p = nd.player, nA = (int)nd.child.size(), nh = nB[p]; size_t off = (size_t)slot * nA * nh;
        if (COMP) nd.ssSc[slot] = 1;
        const uint8_t* av = (const uint8_t*)b + (size_t)nA * n * RBy; auto at = [&](int a, int j) -> float { size_t z = (size_t)a * n + j; return ABy == 1 ? (float)av[z] : (float)((const uint16_t*)av)[z]; };
        for (int j = 0; j < n; j++) { int h = ord ? ord[j] : j; if (h == 0xFFFF || h >= nh) continue; float s = 0; for (int a = 0; a < nA; a++) s += at(a, j); if (s <= 0) continue; float f = (COMP ? 32000.0f : 1.0f) / s;
            for (int a = 0; a < nA; a++) { float v = at(a, j) * f; if (COMP) nd.ss16[off + (size_t)a * nh + h] = (int16_t)(v + 0.5f); else nd.ss[off + (size_t)a * nh + h] = v; } } }
    void inGroup(int r, vector<int>& out) { vector<int> st = {r}; while (!st.empty()) { int x = st.back(); st.pop_back(); if (nodes[x].type == ACTION) { out.push_back(x); for (int c : nodes[x].child) st.push_back(c); } } }
    bool download() {
        vector<uint16_t> t(upLen); if (p_clEnqueueReadBuffer(q, mStU, CL_TRUE, 0, upLen * 2, t.data(), 0, nullptr, nullptr)) { bad("copy from card"); return false; }
        for (size_t x = 0; x < nodes.size(); x++) { Node& n = nodes[x]; if (n.type != ACTION || n.depth >= D) continue; int nn = nU[n.player]; size_t B = (2 * n.child.size() + 1) * nn; int S = nSlots[n.depth]; const uint16_t* b = t.data() + upBase[n.depth] + (size_t)relOf[x] * S; for (int s = 0; s < S; s++) store((int)x, s, b + s * B, nn, nullptr, 2, 2); }
        for (auto& b : batches) { if (!b.gpu) continue; t.resize(b.len); if (p_clEnqueueReadBuffer(q, pages[b.page], CL_TRUE, (size_t)b.base * 2, b.len * 2, t.data(), 0, nullptr, nullptr)) { bad("copy from card"); return false; }
            vector<int> ns; for (int r : groups[b.g].roots) inGroup(r, ns);
            pool.run((int)ns.size(), [&](int z) { int x = ns[z]; Node& n = nodes[x]; int nn = nL[n.player]; size_t B = (size_t)blk((int)n.child.size(), nn); const uint16_t* p = t.data() + (size_t)relOf[x] * b.S; for (int s = 0; s < b.S; s++) store(x, b.s0 + s, p + s * B, nn, &ordH[n.player][(size_t)(b.s0 + s) * nn], rb, ab); }); }
        return true;
    }
};
static Gpu gpu;
