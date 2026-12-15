#ifndef NOTHREADS
#include <thread>
#include <mutex>
#include <condition_variable>
#endif
#include <atomic>
#include <functional>
#include <memory>
#include <array>
// ---------------------------------------------------------------- arena + thread pool
struct Arena {
    vector<unique_ptr<float[]>> blocks; vector<size_t> cap; size_t bi = 0, off = 0;
    float* alloc(size_t n) {
        for (;;) {
            if (bi < blocks.size()) {
                if (off + n <= cap[bi]) { float* p = blocks[bi].get() + off; off += n; return p; }
                bi++; off = 0; continue;
            }
            size_t c = max(n, (size_t)1 << 20);
            blocks.emplace_back(new float[c]); cap.push_back(c);
        }
    }
    pair<size_t, size_t> mark() const { return {bi, off}; }
    void release(pair<size_t, size_t> m) { bi = m.first; off = m.second; }
};
static thread_local Arena tlsArena;
static thread_local bool inParallel = false;

#ifdef NOTHREADS
struct Pool { void start(int) {} void run(int n, const function<void(int)>& f) { for (int i = 0; i < n; i++) f(i); } };
#else
struct Pool {
    vector<thread> th; mutex mu; condition_variable cv, cvDone;
    const function<void(int)>* job = nullptr; atomic<int> next{0}; int total = 0, pending = 0; uint64_t gen = 0; bool stop = false;
    void work() { inParallel = true; for (;;) { int i = next.fetch_add(1); if (i >= total) break; (*job)(i); } inParallel = false; }
    void loop() {
        uint64_t seen = 0; unique_lock<mutex> lk(mu);
        for (;;) {
            cv.wait(lk, [&] { return stop || gen != seen; });
            if (stop) return;
            // every helper answers every job exactly once, and run() waits for all of them,
            // so no helper can still be looking at a job after run() has returned
            seen = gen; lk.unlock(); work(); lk.lock(); pending--;
            if (pending == 0) cvDone.notify_all();
        }
    }
#ifdef __wasm__
    vector<pthread_t> pth;        // explicit 2 MB stacks: the default thread stack is too small for the tree walk
    static void* entry(void* a) { ((Pool*)a)->loop(); return nullptr; }
    void start(int n) { pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 2 << 20);
        for (int i = 1; i < n; i++) { pthread_t t; if (pthread_create(&t, &at, entry, this) == 0) pth.push_back(t); } }
    bool none() const { return pth.empty(); }
    int helpers() const { return (int)pth.size(); }
    ~Pool() {}
#else
    void start(int n) { for (int i = 1; i < n; i++) th.emplace_back([this] { loop(); }); }
    bool none() const { return th.empty(); }
    int helpers() const { return (int)th.size(); }
    ~Pool() { { lock_guard<mutex> lk(mu); stop = true; } cv.notify_all(); for (auto& t : th) t.join(); }
#endif
    void run(int n, const function<void(int)>& f) {
        if (none() || inParallel || n <= 1) { for (int i = 0; i < n; i++) f(i); return; }
        { lock_guard<mutex> lk(mu); job = &f; total = n; next = 0; gen++; pending = helpers(); }
        cv.notify_all();
        work();
        unique_lock<mutex> lk(mu);
        cvDone.wait(lk, [&] { return pending == 0; });
    }
};
#endif
static Pool pool;

static string b64(const float* d, size_t n) {
    static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const uint8_t* b = (const uint8_t*)d; size_t len = n * 4; string o; o.reserve(len * 4 / 3 + 4);
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = b[i] << 16 | (i + 1 < len ? b[i + 1] << 8 : 0) | (i + 2 < len ? b[i + 2] : 0);
        o += T[v >> 18]; o += T[(v >> 12) & 63]; o += i + 1 < len ? T[(v >> 6) & 63] : '='; o += i + 2 < len ? T[v & 63] : '=';
    }
    return o;
}
