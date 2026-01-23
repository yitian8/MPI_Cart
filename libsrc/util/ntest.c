/*
 * Copyright (C) by University of Illinois 2025
 */
#include "benvconf.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "mpi.h"
#include "benvutil.h"
#include "ntest.h"

//#define DO_DEBUG 1
#include "benvdbg.h"
/* These routines determine the number of tests to perform. The goal is
   to ensure that the the tests take at least ntestWT times the resolution
   of the timer, which is given (we hope!) by MPI_Wtick. This is estimated
   by assuming the simple performance model, T = s = rn, where s is the latency
   and r is the inverse rate. Provisions are made to extend this to the maxrate
   model, T = s + (1/max(1/rmax,nc*1/r1))n, where nc is the number of
   concurrently communicating processes. Using this formula, ntest can
   be estimate as

   ntest * 2(s+rn) = ntestWT * MPI_Wtick

   (2 since the test is a ping-pong, so there are two communiations in each
   test).

   Thus,

       ntest = ntestWT * MPI_Wtick / (2 (s + rn))

   As a sanity check, ntest is also constrained to be between ntestMIN and
   ntestMAX.
*/

/*@ BENV_NtestInit - Create and initialize an ntext context

Input Parameter:
. comm - Communicator of processes that will share the values in this context

Return value:
Pointer to an 'ntestctx_t' that can be used with the other Ntest routines

Notes:
The Ntest routines estimate the number of times to repeat a test to ensure
that the measured time is long enough to be accurate. It is based on a simple
time estimate involving two terms - 'T=s + r n', where 'n' is the number
of elements and 's' and 'r' are parameters in the timing model. By default,
this is initialized for internode communication on a high performance
network.

See also:
BENV_NtestGetVal, BENV_NtestTimeEst, BENV_NtestInitInto, BENV_NtestSaveInfo,
BENV_NtestPrintInfo, BENV_NtestArg, BENV_NtestPrintUsage, BENV_NtestFree
  @*/
ntestctx_t *BENV_NtestInit(MPI_Comm comm)
{
    ntestctx_t *new;
    double wt = MPI_Wtick();
    double t, t1;

    new = (ntestctx_t *)malloc(sizeof(ntestctx_t));
    if (!new) return 0;

    /* Set default values for elements of new */
    new->ntestMIN   = 10;
    new->ntestMAX   = 10000;
    new->ntestWT    = 100;
    new->ntestS     = 2.0e-6;
    new->ntestR     = 1.0e-9;
    new->ntestWtick = 1.0e-9;
    new->ninfo      = 0;

    /* Also examine the average cost of a call to
       MPI_Wtime - which is also relevant to the accuracy of the
       times from MPI_Wtime */
    t = MPI_Wtime();
    for (int i=0; i<20; i++) {
	t1 = MPI_Wtime();
    }
    t = (t1 - t) / 20;
    if (wt < t) wt = t;

    MPI_Allreduce(MPI_IN_PLACE, &wt, 1, MPI_DOUBLE, MPI_MAX, comm);
    if  (wt > 1.0e-9)
	new->ntestWtick = wt;

    return new;
}

#if 0
*ntestInit(options_t *options, MPI_Comm comm)
{
    /* Save the values from options, setting defaults if necessary */
    if (options->ntestMIN <= 0)
	ntestMIN = 10;
    else
	ntestMIN = options->ntestMIN;

    if (options->ntestMAX <= 0)
	ntestMAX = 10000;
    else
	ntestMAX = options->ntestMAX;

    if (options->ntestWT <= 0)
	ntestWT = 100;
    else
	ntestWT = options->ntestWT;

    if (options->ntestS <= 0)
	ntestS = 2.0e-6;
    else
	ntestS = options->ntestS;

    if (options->ntestR <= 0)
	/* Default is 1 gigaword/sec, or an inverse of 1e-9 */
	ntestR = 1.0e-9;
    else
	ntestR = options->ntestR;

    if (options->ntestWtick <= 0) {
	double wt = MPI_Wtick();
	/* Also examine the average cost of a call to
	   MPI_Wtime - which is also relevant to the accuracy of the
	   times from MPI_Wtime */
	double t, t1;
	t = MPI_Wtime();
	for (int i=0; i<20; i++) {
	    t1 = MPI_Wtime();
	}
	t = (t1 - t) / 20;
	if (wt < t) wt = t;

	MPI_Allreduce(MPI_IN_PLACE, &wt, 1, MPI_DOUBLE, MPI_MAX, comm);
	if  (wt > 1.0e-9)
	    ntestWtick = wt;
	else
	    /* FIXME: if wt is 0, MPI_Wtick is erroneous */
	    ntestWtick = 1.0e-9;
    }
    else
	ntestWtick = options->ntestWtick;

    //fprintf(stderr, "s = %.2e, r = %.2e, wt = %.2e, wtick = %.2e\n",
    //	    ntestS, ntestR, ntestWT , ntestWtick);
    //fflush(stderr);
    return 0;
}
#endif

/*@ BENV_NtestGetVal - Get the number of times to repeat a test

Input Parameters:
+ ctx - ntest context
. len - length parameter for ntest time estimate
- nc - ??

Return value:
Returns the number of times to repeat a test
@*/
int BENV_NtestGetVal(ntestctx_t *ctx, int len, int nc)
{
    int ntest;

    ntest = ctx->ntestWT * ctx->ntestWtick / ( 2.0 *
			  (ctx->ntestS + ctx->ntestR * len));

    if (ntest < ctx->ntestMIN) ntest = ctx->ntestMIN;
    if (ntest > ctx->ntestMAX) ntest = ctx->ntestMAX;

    return ntest;
}

/*@ BENV_NtestTimeEst - Return the time estimate for an ntest run

Input Parameters:
+ ctx - ntest context
- len - length parameter for ntest time estimate

Return value:
Returns the time that was estimated that each test would take
@*/
double BENV_NtestTimeEst(ntestctx_t *ctx, int len)
{
    return 2.0 * (ctx->ntestS + ctx->ntestR * len);
}

/*@ BENV_NtetInitInfo - Initialize an ntest for collecting information about runs

Input Parameters:
+ ctx - ntest context
- nmsgs - Number of different test lengths (e.g., message sizes) on which to
 store information

Notes:
Ntest can save information about how accurate its predictions of the time that
a test will take, for each different size of test. This routine initializes
space to collect that information.
  @*/
int BENV_NtestInitInfo(ntestctx_t *ctx, int nmsgs)
{
    if (ctx->ntestinfo) {
	ctx->ninfo = (ntestinfo_t *)malloc(nmsgs * sizeof(ntestinfo_t));
	ctx->ninfolen = nmsgs;
    }
    else {
	ctx->ninfo    = 0;
	ctx->ninfolen = 0;
    }
    return 0;
}

/*@
  BENV_NtestSaveInfo - 

Input Parameters:
+ ctx - ntest context
. midx - index of information to save
. nval - Number of times a test was repeated
- t - time that the test took

  @*/
int BENV_NtestSaveInfo(ntestctx_t *ctx, int midx, int nval, double t)
{
    if (midx >=0 && midx < ctx->ninfolen) {
	ctx->ninfo[midx].ntestval = nval;
	ctx->ninfo[midx].acttime = t;
    }
    return 0;
}

/*@ BENV_NtestPrintInfo - Print information about ntest

Input Parameters:
+ fp - file pointer for output
. ctx - ntest context
. nmsgs - Number of distinct test (message) sizes
- msgsizes - Size of each test. There are nmsgs values in this array

  @*/
int BENV_NtestPrintInfo(FILE *fp, ntestctx_t *ctx, int nmsgs,
			const int msgsizes[])
{
    ntestinfo_t *ntestinfo = ctx->ninfo;

    fprintf(fp, "Model ntest = %.2e * %.2e / (2 * (%.2e + %.2e * len))\n",
	    ctx->ntestWT, ctx->ntestWtick, ctx->ntestS, ctx->ntestR);
    if (ntestinfo) {
	fprintf(fp, "Ints\tntest\test time\tact time\n");
	for (int i=0; i<nmsgs; i++) {
	    fprintf(fp, "%d\t%d\t%.2e\t%.2e\n", msgsizes[i],
		    ntestinfo[i].ntestval,
		    BENV_NtestTimeEst(ctx,msgsizes[i])*ntestinfo[i].ntestval,
		    ntestinfo[i].acttime);
	}
    }
    fflush(fp);
    return 0;
}

/*@ BENV_NtestArg - Handle any ntest parameters in argv

Input Parameters:
+ argc - Argument count
- argv - Argument vector

Input/output Parameters:
+ argcnt - pointer to the index of the current argument. Will be updated
 if an ntest parameter is found by the number of values read, not counting
 the argument itself.
- ctx - An ntestctx, created by 'BENV_NtestInit'. Values in this context may
 be updated.

Return value:
Returns 1 if an argument was found, 0 if not, and -1 on an error in the
argument.
  @*/
int BENV_NtestArg(int argc, char **argv, int *argcnt, ntestctx_t *ctx)
{
    int i = *argcnt;
    int rc = 0;

    if (strcmp(argv[i], "-ntest-info") == 0) {
	ctx->ntestinfo = 1;
	rc = 1;
    }
    else if (strcmp(argv[i], "-ntest-min") == 0) {
	i++;
	if (BENV_ArgGetint(i, argc, argv, &ctx->ntestMIN))
	    rc = -1;
	else rc = 1;
    }
    else if (strcmp(argv[i], "-ntest-max") == 0) {
	i++;
	if (BENV_ArgGetint(i, argc, argv, &ctx->ntestMAX))
	    rc = -1;
	else rc = 1;
    }
    else if (strcmp(argv[i], "-ntest-wt") == 0) {
	i++;
	if (BENV_ArgGetdouble(i, argc, argv, &ctx->ntestWT))
	    rc = -1;
	else rc = 1;
    }
    else if (strcmp(argv[i], "-ntest-s") == 0) {
	i++;
	if (BENV_ArgGetdouble(i, argc, argv, &ctx->ntestS))
	    rc = -1;
	else rc = 1;
    }
    else if (strcmp(argv[i], "-ntest-r") == 0) {
	i++;
	if (BENV_ArgGetdouble(i, argc, argv, &ctx->ntestR))
	    rc = -1;
	else rc = 1;
    }
    else if (strcmp(argv[i], "-ntest-wtick") == 0) {
	i++;
	if (BENV_ArgGetdouble(i, argc, argv, &ctx->ntestWtick))
	    rc = -1;
	else rc = 1;
    }

    *argcnt = i;
    return rc;
}


/*@ BENV_NtestPrintUsage - Print usage information for ntest command line
 arguments

Input Parameter:
. fp - File pointer for output
@*/
void BENV_NtestPrintUsage(FILE *fp)
{
    fprintf(fp, "\
 -ntest-info - Write information on the 'ntest' value used and the time that\n\
 the tests took. This allows evaluation of how well the 'ntest' estimation is\n\
 working.\n\
 -ntest-min n - Minumum number for ntest\n\
 -ntest-max n - Maximum number for ntest\n\
 -ntest-wt f - Multiple of 'wtick' to use in estimating 'ntest'\n\
 -ntest-s f - Latency (in seconds) to use in estimating 'ntest'\n\
 -ntest-r f - Inverse bandwidth (in seconds/byte) to use in estimating 'ntest'\n\
 -ntest-wtick f - Value of clock tick to use instead of value from 'MPI_Wtick'\n\
\n");
}

/*@ BENV_NtestFree - Free an Ntest context

Input Parameter:
. ctx - Ntest context created with BENV_NtestInit

See also:
BENV_NtestInit
  @*/
void BENV_NtestFree(ntestctx_t *ctx)
{
    if (ctx->ninfo) {
	free(ctx->ninfo);
    }
    free(ctx);
}
