#ifndef P9_PC64_FPCONTEXT_H
#define P9_PC64_FPCONTEXT_H

/* FXSAVE64 image immediately below the aligned machine trap frame.
 * The current pc64 boot ABI enables x87/SSE, not XSAVE/AVX. */
#define P9_FXSAVE_BYTES 512

#endif
