#ifndef TRACE_PCS_H
#define TRACE_PCS_H
/*
 * The FF2 pcs the CPS-1 sandbox acts on when the engine traces them (eng_trace): sandbox_trace's cases
 * (game/sandbox/main.c), which go on to sandbox_hook and later.c's later_trace. tools/build/check_trace_pcs.py
 * (build_sandbox.sh) fails the build when this list and sandbox_trace's cases differ.
 */
#define ENG_TRACE_PCS(X) \
    X(0x829AD5) X(0x82C718) X(0x82C991) X(0x82C9B8) X(0x82C9CC) X(0x82D08F) \
    X(0x80210C) X(0x80800C) X(0x80801E) X(0x808FE4) X(0x80A56F) X(0x80A620) \
    X(0x80D6D0) X(0x80D7AF) X(0x8180DA)
#endif
