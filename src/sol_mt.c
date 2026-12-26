#include "sol_internal.h"

#define SOL__MT_MAX_THREADS 16
#define SOL__MT_MAX_WORKERS (SOL__MT_MAX_THREADS - 1)

#if !defined(SOL_FREESTANDING) && !defined(SOL_NO_THREADS)

    #ifdef _WIN32
        #ifndef WIN32_LEAN_AND_MEAN
            #define WIN32_LEAN_AND_MEAN
        #endif
        #ifndef NOMINMAX
            #define NOMINMAX
        #endif
        #include <windows.h>
    #else
        #include <pthread.h>
        #include <unistd.h>
        #if !defined(SOL_NO_STDIO)
            #include <stdio.h>
        #endif
    #endif

static int32_t sol__mt_detect_cores(void) {
    #ifdef _WIN32
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return (si.dwNumberOfProcessors > 0u) ? (int32_t)si.dwNumberOfProcessors : 1;
    #elif defined(_SC_NPROCESSORS_ONLN)
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return (n > 0L) ? (int32_t)n : 1;
    #elif !defined(SOL_NO_STDIO)
    /* Fallback for strict -std=c99 glibc headers where _SC_NPROCESSORS_ONLN may be hidden */
    FILE *fp = fopen("/sys/devices/system/cpu/online", "rb");
    if (fp != NULL) {
        char buf[64];
        size_t nr = fread(buf, 1u, sizeof(buf) - 1u, fp);
        fclose(fp);
        if (nr > 0u) {
            int32_t max_id = 0;
            size_t i;
            buf[nr] = '\0';
            for (i = 0u; i < nr; ++i) {
                if (buf[i] >= '0' && buf[i] <= '9') {
                    int32_t v = 0;
                    while (i < nr && buf[i] >= '0' && buf[i] <= '9') {
                        v = v * 10 + (int32_t)(buf[i] - '0');
                        i++;
                    }
                    if (v > max_id) {
                        max_id = v;
                    }
                }
            }
            return max_id + 1;
        }
    }
    return 4;
    #else
    return 4;
    #endif
}

typedef struct sol__mt_state {
    bool initialized;
    int32_t total_threads; /* 1 + num_workers */
    int32_t num_workers;

    /* Current parallel_for job */
    sol_mt_range_fn fn;
    void *user_data;
    int32_t job_start;
    int32_t job_end;
    int32_t chunk_sz;
    int32_t total_chunks;
    bool in_dispatch;

    #ifdef _WIN32
    HANDLE workers[SOL__MT_MAX_WORKERS];
    HANDLE kick_evs[SOL__MT_MAX_WORKERS];
    HANDLE done_ev;
    volatile LONG next_chunk;
    volatile LONG active_threads;
    volatile LONG shutdown_flag;
    CRITICAL_SECTION ttf_cs;
    volatile LONG ttf_cs_state; /* 0=uninit, 1=initing, 2=ready */
    #else
    pthread_t workers[SOL__MT_MAX_WORKERS];
    pthread_mutex_t mtx;
    pthread_cond_t cond_work;
    pthread_cond_t cond_done;
    pthread_mutex_t chunk_mtx;
    pthread_mutex_t ttf_mtx;
    uint64_t generation;
    int32_t next_chunk;
    int32_t active_threads;
    bool shutdown_flag;
    #endif
} sol__mt_state_t;

static sol__mt_state_t g_mt;

static void sol__mt_run_chunks(void) {
    for (;;) {
        int32_t cidx;
    #ifdef _WIN32
        cidx = (int32_t)InterlockedIncrement(&g_mt.next_chunk) - 1;
    #else
        pthread_mutex_lock(&g_mt.chunk_mtx);
        cidx = g_mt.next_chunk++;
        pthread_mutex_unlock(&g_mt.chunk_mtx);
    #endif
        if (cidx >= g_mt.total_chunks) {
            break;
        }
        {
            int32_t s = g_mt.job_start + cidx * g_mt.chunk_sz;
            int32_t e = s + g_mt.chunk_sz;
            if (e > g_mt.job_end) {
                e = g_mt.job_end;
            }
            if (s < e) {
                g_mt.fn(s, e, g_mt.user_data);
            }
        }
    }
}

    #ifdef _WIN32

static DWORD WINAPI sol__mt_worker_proc(LPVOID arg) {
    int32_t idx = (int32_t)(intptr_t)arg;
    for (;;) {
        WaitForSingleObject(g_mt.kick_evs[idx], INFINITE);
        if (g_mt.shutdown_flag != 0) {
            break;
        }
        sol__mt_run_chunks();
        if (InterlockedDecrement(&g_mt.active_threads) == 0) {
            SetEvent(g_mt.done_ev);
        }
    }
    return 0;
}

sol_status_t sol_mt_init(int32_t num_threads) {
    int32_t req;
    int32_t i;

    if (g_mt.initialized) {
        return SOL_OK;
    }

    req = (num_threads <= 0) ? sol__mt_detect_cores() : num_threads;
    if (req < 1) {
        req = 1;
    } else if (req > SOL__MT_MAX_THREADS) {
        req = SOL__MT_MAX_THREADS;
    }

    g_mt.num_workers = req - 1;
    g_mt.total_threads = req;
    g_mt.shutdown_flag = 0;

    if (g_mt.num_workers > 0) {
        g_mt.done_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (g_mt.done_ev == NULL) {
            g_mt.num_workers = 0;
            g_mt.total_threads = 1;
            g_mt.initialized = true;
            return SOL_OK;
        }
        for (i = 0; i < g_mt.num_workers; ++i) {
            g_mt.kick_evs[i] = CreateEventW(NULL, FALSE, FALSE, NULL);
            if (g_mt.kick_evs[i] == NULL) {
                break;
            }
            g_mt.workers[i] =
                CreateThread(NULL, 0u, sol__mt_worker_proc, (LPVOID)(intptr_t)i, 0u, NULL);
            if (g_mt.workers[i] == NULL) {
                CloseHandle(g_mt.kick_evs[i]);
                g_mt.kick_evs[i] = NULL;
                break;
            }
        }
        g_mt.num_workers = i;
        g_mt.total_threads = 1 + i;
    }

    g_mt.initialized = true;
    return SOL_OK;
}

void sol_mt_shutdown(void) {
    int32_t i;
    if (!g_mt.initialized) {
        return;
    }
    if (g_mt.num_workers > 0) {
        g_mt.shutdown_flag = 1;
        for (i = 0; i < g_mt.num_workers; ++i) {
            if (g_mt.kick_evs[i] != NULL) {
                SetEvent(g_mt.kick_evs[i]);
            }
        }
        WaitForMultipleObjects((DWORD)g_mt.num_workers, g_mt.workers, TRUE, INFINITE);
        for (i = 0; i < g_mt.num_workers; ++i) {
            CloseHandle(g_mt.workers[i]);
            CloseHandle(g_mt.kick_evs[i]);
            g_mt.workers[i] = NULL;
            g_mt.kick_evs[i] = NULL;
        }
        if (g_mt.done_ev != NULL) {
            CloseHandle(g_mt.done_ev);
            g_mt.done_ev = NULL;
        }
    }
    g_mt.num_workers = 0;
    g_mt.total_threads = 1;
    g_mt.initialized = false;
}

void sol_mt_parallel_for(int32_t start, int32_t end, int32_t min_grain, sol_mt_range_fn fn,
                         void *user_data) {
    int32_t count;
    int32_t grain;
    int32_t chunks;
    int32_t i;

    if (fn == NULL || end <= start) {
        return;
    }
    count = end - start;
    if (min_grain < 1) {
        min_grain = 1;
    }

    if (!g_mt.initialized || g_mt.num_workers <= 0 || g_mt.in_dispatch || count <= min_grain) {
        fn(start, end, user_data);
        return;
    }

    /* Aim for ~4 chunks per thread for dynamic load balance, >= min_grain */
    grain = count / (g_mt.total_threads * 4);
    if (grain < min_grain) {
        grain = min_grain;
    }
    chunks = (count + grain - 1) / grain;
    if (chunks <= 1) {
        fn(start, end, user_data);
        return;
    }

    g_mt.in_dispatch = true;
    g_mt.fn = fn;
    g_mt.user_data = user_data;
    g_mt.job_start = start;
    g_mt.job_end = end;
    g_mt.chunk_sz = grain;
    g_mt.total_chunks = chunks;
    g_mt.next_chunk = 0;
    g_mt.active_threads = g_mt.total_threads;

    for (i = 0; i < g_mt.num_workers; ++i) {
        SetEvent(g_mt.kick_evs[i]);
    }

    sol__mt_run_chunks();
    if (InterlockedDecrement(&g_mt.active_threads) > 0) {
        WaitForSingleObject(g_mt.done_ev, INFINITE);
    }
    g_mt.in_dispatch = false;
}

void sol__ttf_lock(void) {
    for (;;) {
        LONG st = g_mt.ttf_cs_state;
        if (st == 2) {
            break;
        }
        if (st == 0 && InterlockedCompareExchange(&g_mt.ttf_cs_state, 1, 0) == 0) {
            InitializeCriticalSection(&g_mt.ttf_cs);
            g_mt.ttf_cs_state = 2;
            break;
        }
        Sleep(0);
    }
    EnterCriticalSection(&g_mt.ttf_cs);
}

void sol__ttf_unlock(void) {
    LeaveCriticalSection(&g_mt.ttf_cs);
}

    #else /* POSIX pthread */

static pthread_mutex_t g_sol_ttf_mtx = PTHREAD_MUTEX_INITIALIZER;

static void *sol__mt_worker_proc(void *arg) {
    uint64_t seen_gen = 0ull;
    (void)arg;

    for (;;) {
        pthread_mutex_lock(&g_mt.mtx);
        while (!g_mt.shutdown_flag && g_mt.generation == seen_gen) {
            pthread_cond_wait(&g_mt.cond_work, &g_mt.mtx);
        }
        if (g_mt.shutdown_flag) {
            pthread_mutex_unlock(&g_mt.mtx);
            break;
        }
        seen_gen = g_mt.generation;
        pthread_mutex_unlock(&g_mt.mtx);

        sol__mt_run_chunks();

        pthread_mutex_lock(&g_mt.mtx);
        g_mt.active_threads--;
        if (g_mt.active_threads == 0) {
            pthread_cond_signal(&g_mt.cond_done);
        }
        pthread_mutex_unlock(&g_mt.mtx);
    }
    return NULL;
}

sol_status_t sol_mt_init(int32_t num_threads) {
    int32_t req;
    int32_t i;

    if (g_mt.initialized) {
        return SOL_OK;
    }

    req = (num_threads <= 0) ? sol__mt_detect_cores() : num_threads;
    if (req < 1) {
        req = 1;
    } else if (req > SOL__MT_MAX_THREADS) {
        req = SOL__MT_MAX_THREADS;
    }

    g_mt.num_workers = req - 1;
    g_mt.total_threads = req;
    g_mt.shutdown_flag = false;
    g_mt.generation = 0ull;

    if (g_mt.num_workers > 0) {
        pthread_mutex_init(&g_mt.mtx, NULL);
        pthread_mutex_init(&g_mt.chunk_mtx, NULL);
        pthread_cond_init(&g_mt.cond_work, NULL);
        pthread_cond_init(&g_mt.cond_done, NULL);

        for (i = 0; i < g_mt.num_workers; ++i) {
            if (pthread_create(&g_mt.workers[i], NULL, sol__mt_worker_proc, NULL) != 0) {
                break;
            }
        }
        g_mt.num_workers = i;
        g_mt.total_threads = 1 + i;
    }

    g_mt.initialized = true;
    return SOL_OK;
}

void sol_mt_shutdown(void) {
    int32_t i;
    if (!g_mt.initialized) {
        return;
    }
    if (g_mt.num_workers > 0) {
        pthread_mutex_lock(&g_mt.mtx);
        g_mt.shutdown_flag = true;
        pthread_cond_broadcast(&g_mt.cond_work);
        pthread_mutex_unlock(&g_mt.mtx);

        for (i = 0; i < g_mt.num_workers; ++i) {
            pthread_join(g_mt.workers[i], NULL);
        }
        pthread_cond_destroy(&g_mt.cond_done);
        pthread_cond_destroy(&g_mt.cond_work);
        pthread_mutex_destroy(&g_mt.chunk_mtx);
        pthread_mutex_destroy(&g_mt.mtx);
    }
    g_mt.num_workers = 0;
    g_mt.total_threads = 1;
    g_mt.initialized = false;
}

void sol_mt_parallel_for(int32_t start, int32_t end, int32_t min_grain, sol_mt_range_fn fn,
                         void *user_data) {
    int32_t count;
    int32_t grain;
    int32_t chunks;

    if (fn == NULL || end <= start) {
        return;
    }
    count = end - start;
    if (min_grain < 1) {
        min_grain = 1;
    }

    if (!g_mt.initialized || g_mt.num_workers <= 0 || g_mt.in_dispatch || count <= min_grain) {
        fn(start, end, user_data);
        return;
    }

    grain = count / (g_mt.total_threads * 4);
    if (grain < min_grain) {
        grain = min_grain;
    }
    chunks = (count + grain - 1) / grain;
    if (chunks <= 1) {
        fn(start, end, user_data);
        return;
    }

    g_mt.in_dispatch = true;
    g_mt.fn = fn;
    g_mt.user_data = user_data;
    g_mt.job_start = start;
    g_mt.job_end = end;
    g_mt.chunk_sz = grain;
    g_mt.total_chunks = chunks;

    pthread_mutex_lock(&g_mt.chunk_mtx);
    g_mt.next_chunk = 0;
    pthread_mutex_unlock(&g_mt.chunk_mtx);

    pthread_mutex_lock(&g_mt.mtx);
    g_mt.active_threads = g_mt.total_threads;
    g_mt.generation++;
    pthread_cond_broadcast(&g_mt.cond_work);
    pthread_mutex_unlock(&g_mt.mtx);

    sol__mt_run_chunks();

    pthread_mutex_lock(&g_mt.mtx);
    g_mt.active_threads--;
    while (g_mt.active_threads > 0) {
        pthread_cond_wait(&g_mt.cond_done, &g_mt.mtx);
    }
    pthread_mutex_unlock(&g_mt.mtx);

    g_mt.in_dispatch = false;
}

void sol__ttf_lock(void) {
    pthread_mutex_lock(&g_sol_ttf_mtx);
}

void sol__ttf_unlock(void) {
    pthread_mutex_unlock(&g_sol_ttf_mtx);
}

    #endif /* _WIN32 */

int32_t sol_mt_thread_count(void) {
    return g_mt.initialized ? g_mt.total_threads : 1;
}

#else /* SOL_FREESTANDING || SOL_NO_THREADS */

sol_status_t sol_mt_init(int32_t num_threads) {
    (void)num_threads;
    return SOL_OK;
}

void sol_mt_shutdown(void) {
}

int32_t sol_mt_thread_count(void) {
    return 1;
}

void sol_mt_parallel_for(int32_t start, int32_t end, int32_t min_grain, sol_mt_range_fn fn,
                         void *user_data) {
    (void)min_grain;
    if (fn != NULL && end > start) {
        fn(start, end, user_data);
    }
}

void sol__ttf_lock(void) {
}

void sol__ttf_unlock(void) {
}

#endif
