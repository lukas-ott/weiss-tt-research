/*
  Weiss is a UCI compliant chess engine.
  Copyright (C) 2019-2026 Terje Kirstihagen

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "board.h"
#include "evaluate.h"
#include "makemove.h"
#include "move.h"
#include "movegen.h"
#include "search.h"
#include "threads.h"
#include "tests.h"
#include "time.h"
#include "transposition.h"


// Benchmark-only switch: 0 keeps the original helper policy; 1 caps helpers at
// the requested iterative-deepening depth. Edit this default or build with
// CPPFLAGS=-DBENCH_CAP_HELPERS=1. Normal UCI searches keep the original policy.
#ifndef BENCH_CAP_HELPERS
#define BENCH_CAP_HELPERS 0
#endif
#if BENCH_CAP_HELPERS != 0 && BENCH_CAP_HELPERS != 1
#error "BENCH_CAP_HELPERS must be 0 or 1"
#endif

/* Benchmark heavily inspired by Ethereal */

static const char *BenchmarkFENs[] = {
    "r3k2r/2pb1ppp/2pp1q2/p7/1nP1B3/1P2P3/P2N1PPP/R2QK2R w KQkq a6 0 14",
    "4rrk1/2p1b1p1/p1p3q1/4p3/2P2n1p/1P1NR2P/PB3PP1/3R1QK1 b - - 2 24",
    "r3qbrk/6p1/2b2pPp/p3pP1Q/PpPpP2P/3P1B2/2PB3K/R5R1 w - - 16 42",
    "6k1/1R3p2/6p1/2Bp3p/3P2q1/P7/1P2rQ1K/5R2 b - - 4 44",
    "8/8/1p2k1p1/3p3p/1p1P1P1P/1P2PK2/8/8 w - - 3 54",
    "7r/2p3k1/1p1p1qp1/1P1Bp3/p1P2r1P/P7/4R3/Q4RK1 w - - 0 36",
    "r1bq1rk1/pp2b1pp/n1pp1n2/3P1p2/2P1p3/2N1P2N/PP2BPPP/R1BQ1RK1 b - - 2 10",
    "3r3k/2r4p/1p1b3q/p4P2/P2Pp3/1B2P3/3BQ1RP/6K1 w - - 3 87",
    "2r4r/1p4k1/1Pnp4/3Qb1pq/8/4BpPp/5P2/2RR1BK1 w - - 0 42",
    "4q1bk/6b1/7p/p1p4p/PNPpP2P/KN4P1/3Q4/4R3 b - - 0 37",
    "2q3r1/1r2pk2/pp3pp1/2pP3p/P1Pb1BbP/1P4Q1/R3NPP1/4R1K1 w - - 2 34",
    "1r2r2k/1b4q1/pp5p/2pPp1p1/P3Pn2/1P1B1Q1P/2R3P1/4BR1K b - - 1 37",
    "r3kbbr/pp1n1p1P/3ppnp1/q5N1/1P1pP3/P1N1B3/2P1QP2/R3KB1R b KQkq b3 0 17",
    "8/6pk/2b1Rp2/3r4/1R1B2PP/P5K1/8/2r5 b - - 16 42",
    "1r4k1/4ppb1/2n1b1qp/pB4p1/1n1BP1P1/7P/2PNQPK1/3RN3 w - - 8 29",
    "8/p2B4/PkP5/4p1pK/4Pb1p/5P2/8/8 w - - 29 68",
    "3r4/ppq1ppkp/4bnp1/2pN4/2P1P3/1P4P1/PQ3PBP/R4K2 b - - 2 20",
    "5rr1/4n2k/4q2P/P1P2n2/3B1p2/4pP2/2N1P3/1RR1K2Q w - - 1 49",
    "1r5k/2pq2p1/3p3p/p1pP4/4QP2/PP1R3P/6PK/8 w - - 1 51",
    "q5k1/5ppp/1r3bn1/1B6/P1N2P2/BQ2P1P1/5K1P/8 b - - 2 34",
    "r1b2k1r/5n2/p4q2/1ppn1Pp1/3pp1p1/NP2P3/P1PPBK2/1RQN2R1 w - - 0 22",
    "r1bqk2r/pppp1ppp/5n2/4b3/4P3/P1N5/1PP2PPP/R1BQKB1R w KQkq - 0 5",
    "r1bqr1k1/pp1p1ppp/2p5/8/3N1Q2/P2BB3/1PP2PPP/R3K2n b Q - 1 12",
    "r1bq2k1/p4r1p/1pp2pp1/3p4/1P1B3Q/P2B1N2/2P3PP/4R1K1 b - - 2 19",
    "r4qk1/6r1/1p4p1/2ppBbN1/1p5Q/P7/2P3PP/5RK1 w - - 2 25",
    "r7/6k1/1p6/2pp1p2/7Q/8/p1P2K1P/8 w - - 0 32",
    "r3k2r/ppp1pp1p/2nqb1pn/3p4/4P3/2PP4/PP1NBPPP/R2QK1NR w KQkq - 1 5",
    "3r1rk1/1pp1pn1p/p1n1q1p1/3p4/Q3P3/2P5/PP1NBPPP/4RRK1 w - - 0 12",
    "5rk1/1pp1pn1p/p3Brp1/8/1n6/5N2/PP3PPP/2R2RK1 w - - 2 20",
    "8/1p2pk1p/p1p1r1p1/3n4/8/5R2/PP3PPP/4R1K1 b - - 3 27",
    "8/4pk2/1p1r2p1/p1p4p/Pn5P/3R4/1P3PP1/4RK2 w - - 1 33",
    "8/5k2/1pnrp1p1/p1p4p/P6P/4R1PK/1P3P2/4R3 b - - 1 38",
    "8/8/1p1kp1p1/p1pr1n1p/P6P/1R4P1/1P3PK1/1R6 b - - 15 45",
    "8/8/1p1k2p1/p1prp2p/P2n3P/6P1/1P1R1PK1/4R3 b - - 5 49",
    "8/8/1p4p1/p1p2k1p/P2npP1P/4K1P1/1P6/3R4 w - - 6 54",
    "8/8/1p4p1/p1p2k1p/P2n1P1P/4K1P1/1P6/6R1 b - - 6 59",
    "8/5k2/1p4p1/p1pK3p/P2n1P1P/6P1/1P6/4R3 b - - 14 63",
    "8/1R6/1p1K1kp1/p6p/P1p2P1P/6P1/1Pn5/8 w - - 0 67",
    "1rb1rn1k/p3q1bp/2p3p1/2p1p3/2P1P2N/PP1RQNP1/1B3P2/4R1K1 b - - 4 23",
    "4rrk1/pp1n1pp1/q5p1/P1pP4/2n3P1/7P/1P3PB1/R1BQ1RK1 w - - 3 22",
    "r2qr1k1/pb1nbppp/1pn1p3/2ppP3/3P4/2PB1NN1/PP3PPP/R1BQR1K1 w - - 4 12",
    "2r2k2/8/4P1R1/1p6/8/P4K1N/7b/2B5 b - - 0 55",
    "6k1/5pp1/8/2bKP2P/2P5/p4PNb/B7/8 b - - 1 44",
    "2rqr1k1/1p3p1p/p2p2p1/P1nPb3/2B1P3/5P2/1PQ2NPP/R1R4K w - - 3 25",
    "r1b2rk1/p1q1ppbp/6p1/2Q5/8/4BP2/PPP3PP/2KR1B1R b - - 2 14",
    "6r1/5k2/p1b1r2p/1pB1p1p1/1Pp3PP/2P1R1K1/2P2P2/3R4 w - - 1 36",
    "rnbqkb1r/pppppppp/5n2/8/2PP4/8/PP2PPPP/RNBQKBNR b KQkq c3 0 2",
    "2rr2k1/1p4bp/p1q1p1p1/4Pp1n/2PB4/1PN3P1/P3Q2P/2RR2K1 w - f6 0 20",
    "3br1k1/p1pn3p/1p3n2/5pNq/2P1p3/1PN3PP/P2Q1PB1/4R1K1 w - - 0 23",
    "2r2b2/5p2/5k2/p1r1pP2/P2pB3/1P3P2/K1P3R1/7R w - - 23 93",
};

bool BenchmarkRunning = false;

typedef struct BenchResult {
    uint64_t wallNS, cpuNS;
    uint64_t nodes, mainNodes;
    int score, depth;
    Move best;
} BenchResult;

// Reject malformed settings rather than silently searching a different workload.
static int BenchArgument(const char *text, const char *name, int minimum, int maximum) {
    char *end;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (errno || end == text || *end || value < minimum || value > maximum) {
        fprintf(stderr, "Invalid benchmark %s: '%s' (expected %d..%d)\n",
                name, text, minimum, maximum);
        exit(EXIT_FAILURE);
    }
    return (int)value;
}

uint64_t BenchClock(clockid_t clock) {
    struct timespec timestamp;
    if (clock_gettime(clock, &timestamp) != 0) {
        perror("benchmark clock_gettime");
        exit(EXIT_FAILURE);
    }
    return (uint64_t)timestamp.tv_sec * UINT64_C(1000000000) + timestamp.tv_nsec;
}

#ifdef TT_DIAGNOSTICS
static const char *const metricNames[TT_METRIC_COUNT] = {
    [TT_HIT] = "hit",
    [TT_EMPTY_MISS] = "empty_miss",
    [TT_FULL_MISS] = "full_miss",
    [TT_AB_PROBES] = "ab_probes",
    [TT_QS_PROBES] = "qs_probes",
    [TT_AB_CUTOFFS] = "ab_cutoffs",
    [TT_QS_CUTOFFS] = "qs_cutoffs",
    [TT_FIRST_TT_MOVE] = "first_tt_move",
    [TT_FIRST_TT_MOVE_CUTOFF] = "first_tt_move_cutoff",
    [TT_STORE_EMPTY] = "store_empty",
    [TT_STORE_SAME] = "store_same",
    [TT_STORE_REPLACE] = "store_replace",
    [TT_STORE_SKIP] = "store_skip",
    [TT_REPLACED_DEPTH_SUM] = "replaced_depth_sum",
    [TT_REPLACED_DEPTH_0] = "replaced_depth_0",
    [TT_REPLACED_DEPTH_1_7] = "replaced_depth_1_7",
    [TT_REPLACED_DEPTH_8_15] = "replaced_depth_8_15",
    [TT_REPLACED_DEPTH_16_PLUS] = "replaced_depth_16_plus",
    [TT_CHANGED_DEEPER_REPLACEMENTS] = "changed_deeper_replacements",
    [TT_SAMPLED_STORES] = "sampled_stores",
    [TT_CHANGED_SLOTS] = "changed_slots",
};

static void PrintTTDiagnostics(int workers, bool header) {
    uint64_t histogram[BUCKET_SIZE + 1] = {0};
    if (!header) {
        for (uint64_t b = 0; b < TT.count; ++b) {
            int occupied = 0;
            for (int i = 0; i < BUCKET_SIZE; ++i)
                occupied += !EntryEmpty(&TT.table[b].entries[i]);
            histogram[occupied]++;
        }
    }
    for (int i = 0; i <= BUCKET_SIZE; ++i) {
        if (header) printf(",tt_buckets_%d", i);
        else printf(",%" PRIu64, histogram[i]);
    }
    for (int helpers = 0; helpers <= 1; ++helpers) {
        for (int m = 0; m < TT_METRIC_COUNT; ++m) {
            if (header) {
                printf(",tt_%s_%s", helpers ? "helpers" : "main", metricNames[m]);
            } else {
                uint64_t sum = 0;
                for (int t = helpers; t < (helpers ? workers : 1); ++t)
                    sum += Threads[t].ttCounters[m];
                printf(",%" PRIu64, sum);
            }
        }
    }
}
#endif

void Benchmark(int argc, char **argv) {

    if (argc > 6) {
        fprintf(stderr, "Usage: %s bench [depth [threads [hash_mb [rotate_root_moves]]]]\n", argv[0]);
        exit(EXIT_FAILURE);
    }
    // Runtime parameters; omitted arguments retain the original benchmark defaults.
    Limits.depth = argc > 2 ? BenchArgument(argv[2], "depth", 1, MAX_PLY) : 14;
    int threadCount = argc > 3 ? BenchArgument(argv[3], "threads", 1, 2048) : 1;
    Limits.capHelpers = BENCH_CAP_HELPERS;
    Limits.rotateRootMoves = argc > 5 ? BenchArgument(argv[5], "rotate_root_moves", 0, 1) : false;
    TT.requestedMB = argc > 4 ? BenchArgument(argv[4], "hash_mb", HASH_MIN, HASH_MAX) : HASH_DEFAULT;
#if defined(__linux__)
    if (TT.requestedMB % 2 != 0) {
        fprintf(stderr, "Benchmark hash_mb must be even for Linux's 2 MiB aligned allocation.\n");
        exit(EXIT_FAILURE);
    }
#endif

    Position pos;
    BenchmarkRunning = true;
    InitThreads(threadCount);
    InitTT();

    int FENCount = sizeof(BenchmarkFENs) / sizeof(char *);
    uint64_t totalWallNS = 0, totalCpuNS = 0, totalNodes = 0;

    printf("BENCH_CONFIG depth=%d threads=%d hash_mb=%" PRIu64
           " bucket_size=%d entry_bytes=%zu bucket_bytes=%zu buckets=%" PRIu64
           " entry_prefetch=%d cap_helpers=%d rotate_root_moves=%d cpu_binding=%s cpu_list=",
           Limits.depth, threadCount, TT.currentMB, BUCKET_SIZE,
           sizeof(TTEntry), sizeof(TTBucket), TT.count, TT_ENTRY_PREFETCH, Limits.capHelpers,
           Limits.rotateRootMoves, ThreadBindingEnabled() ? "physical" : "none");
    if (ThreadBindingEnabled()) {
        for (int i = 0; i < threadCount; ++i)
            printf("%s%d", i ? "," : "", ThreadCPUForIndex(i));
    } else {
        printf("none");
    }
    putchar('\n');

    fputs("BENCH_POSITION_HEADER,position,depth,wall_ns,cpu_ns,main_nodes,nodes,bestmove,score_type,score,raw_score,helper_max_started_iteration,helper_max_completed_iteration,helper_nodes_beyond_depth,helper_launch_ns,time_to_depth_ns,helper_stop_to_join_ns", stdout);
    TT_DIAG(PrintTTDiagnostics(threadCount, true);)
    putchar('\n');
    for (int i = 0; i < FENCount; ++i) {
        printf("[# %2d] %s\n", i + 1, BenchmarkFENs[i]);
        fflush(stdout);

        // Preserve the original benchmark's position order and retained histories.
        // TT allocation/clearing, FEN parsing and result printing are not timed.
        ParseFen(BenchmarkFENs[i], &pos);
        ABORT_SIGNAL = false;
        Limits.start = Now();
        uint64_t wallStart = BenchClock(CLOCK_MONOTONIC);
        uint64_t cpuStart = BenchClock(CLOCK_PROCESS_CPUTIME_ID);
        SearchPosition(&pos);
        uint64_t cpuEnd = BenchClock(CLOCK_PROCESS_CPUTIME_ID);
        uint64_t wallEnd = BenchClock(CLOCK_MONOTONIC);

        // Helpers have joined: node counters can now be read without active writers.
        BenchResult result;
        BenchResult *r = &result;
        r->wallNS = wallEnd - wallStart;
        r->cpuNS = cpuEnd - cpuStart;
        r->nodes = TotalNodes();
        r->mainNodes = Threads[0].pos.nodes;
        r->depth = MIN(Threads[0].depth, Limits.depth);
        r->score = Threads[0].rootMoves[0].score;
        r->best = Threads[0].rootMoves[0].move;

        int helperStarted = 0, helperCompleted = 0;
        uint64_t helperBeyondNodes = 0;
        for (int t = 1; t < threadCount; ++t) {
            Thread *helper = &Threads[t];
            helperStarted = MAX(helperStarted, helper->startedDepth);
            helperCompleted = MAX(helperCompleted, helper->completedDepth);
            if (helper->completedDepth >= Limits.depth)
                helperBeyondNodes += helper->pos.nodes - helper->nodesAtDepthLimit;
        }

        totalWallNS += r->wallNS;
        totalCpuNS += r->cpuNS;
        totalNodes += r->nodes;
        uint64_t timeToDepthNS = SearchTiming.targetReachedNS >= wallStart
                               ? SearchTiming.targetReachedNS - wallStart : 0;

        // Emit each completed position immediately, outside the timed interval.
        bool mate = isMate(r->score);
        int distance = (MATE - abs(r->score) + 1) / 2;
        int score = mate ? (r->score > 0 ? distance : -distance) : r->score;
        printf("BENCH_POSITION,%d,%d,%" PRIu64 ",%" PRIu64 ",%" PRIu64
               ",%" PRIu64 ",%s,%s,%d,%d,%d,%d,%" PRIu64
               ",%" PRIu64 ",%" PRIu64 ",%" PRIu64,
               i + 1, r->depth, r->wallNS, r->cpuNS, r->mainNodes, r->nodes,
               MoveToStr(r->best), mate ? "mate" : "cp", score, r->score,
               helperStarted, helperCompleted, helperBeyondNodes,
               SearchTiming.helperLaunchNS, timeToDepthNS, SearchTiming.helperStopToJoinNS);
        TT_DIAG(PrintTTDiagnostics(threadCount, false);)
        putchar('\n');
        ClearTT();
        fflush(stdout);
    }
    printf("BENCH_TOTAL wall_ns=%" PRIu64 " cpu_ns=%" PRIu64 "\n", totalWallNS, totalCpuNS);

    // Retain the existing runner's OVERALL format; precise time is above.
    uint64_t elapsedMS = MAX(UINT64_C(1), totalWallNS / 1000000);
    uint64_t nps = totalWallNS ? (uint64_t)(1e9 * totalNodes / totalWallNS) : 0;
    printf("OVERALL: %7" PRIu64 " ms %13" PRIu64 " nodes %10" PRIu64 " nps\n",
           elapsedMS, totalNodes, nps);
    BenchmarkRunning = false;
}

int CheckThreadAffinity(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "Usage: %s affinity-check <threads>\n", argv[0]);
        return EXIT_FAILURE;
    }

    int threadCount = BenchArgument(argv[2], "threads", 1, 2048);
    InitThreads(threadCount);
    return VerifyThreadAffinity();
}

#ifdef DEV

// Helper for Perft()
static uint64_t RecursivePerft(Position *pos, const Depth depth) {

    if (depth == 0) return 1;

    uint64_t leafnodes = 0;

    MoveList list;
    list.count = list.next = 0;
    GenAllMoves(pos, &list);

    for (int i = 0; i < list.count; i++) {
        if (!MoveIsLegal(pos, list.moves[i].move)) continue;
        MakeMove(pos, list.moves[i].move);
        leafnodes += RecursivePerft(pos, depth - 1);
        TakeMove(pos);
    }

    return leafnodes;
}

// Counts number of moves that can be made in a position to some depth
void Perft(char *str) {

    char *default_fen = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";

    strtok(str, " ");
    char *d = strtok(NULL, " ");
    char *fen = strtok(NULL, "\0") ?: default_fen;

    Depth depth = d ? atoi(d) : 5;
    ParseFen(fen, &Threads->pos);

    printf("\nPerft starting:\nDepth : %d\nFEN   : %s\n", depth, fen);
    fflush(stdout);

    const TimePoint start = Now();
    uint64_t leafNodes = RecursivePerft(&Threads->pos, depth);
    const TimePoint elapsed = TimeSince(start) + 1;

    printf("\nPerft complete:"
           "\nTime : %" PRId64 "ms"
           "\nNPS  : %" PRId64
           "\nNodes: %" PRIu64 "\n",
           elapsed, leafNodes * 1000 / elapsed, leafNodes);
    fflush(stdout);
}

void PrintEval(Position *pos) {
    printf("%d\n", EvalPositionWhitePov(pos, Threads->pawnCache));
    fflush(stdout);
}
#endif
