#include <stdio.h>
#include <stdlib.h>
#include "mpi.h"
#include "hwdesc.h"
#include "seq.h"

/* Test the code to print the hwdesc. This is a parallel code (since the
   print code uses MPI communication) but creates hwdesc objects manually
*/

int main(int argc, char **argv)
{
    int wsize, wrank, nnobj, nobjs[3];
    int rc;
    hwdescCtx_t *hwc;
    const char *str;
    const char *policy;

    MPI_Init(&argc, &argv);
/*
    BENV_HwdescCvarSet("debug", 1);
    BENV_HwdescCvarSet("debugrank", MPI_ANY_SOURCE);
*/
    MPI_Comm_size(MPI_COMM_WORLD, &wsize);
    MPI_Comm_rank(MPI_COMM_WORLD, &wrank);

    /* 4 cores/socket, 2 sockets per node, so nodes = wsize / 8 */
    nobjs[0] = wsize / 8; // nodes
    nobjs[1] = 2;        // sockets
    nnobj = 2;
    policy   = "B:C";
    rc = BENV_HwdescGetDescFromPolicy(MPI_COMM_WORLD, policy, wsize, wrank,
				      nnobj, nobjs, &hwc);

    if (rc != 0) {
	fprintf(stderr, "Failed to get hw from policy!\n");
	MPI_Abort(MPI_COMM_WORLD, 1);
    }
    if (wrank == 0) {
	printf("Created hw from policy %s with %d levels (hw objs[%d,%d])\n",
	       policy, hwc->hwlevel, nobjs[0], nobjs[1]);
	fflush(stdout);
    }
    /* First, each process prints its hw to check that it was constructed
       properly */
    BENV_SeqBegin(MPI_COMM_WORLD);
#if 0
    for (int i=0; i<hwc->hwlevel; i++) {
	printf("Comm = %ld, desc=%s\n", (long)hw[i].comm, hw[i].descstr);
	printf("nDistinct = %d and idx = %d\n", hw[i].nDistinct, hw[i].idx);
    }
    fflush(stdout);
#endif
    printf("hw for rank %d\n", wrank);
    BENV_HwdescPrintCtxLocal(stdout, hwc, "");
    fflush(stdout);
    BENV_SeqEnd(MPI_COMM_WORLD);

    MPI_Barrier(MPI_COMM_WORLD);
    if (wrank == 0) {
	printf("Output hw array from each process\n");
	fflush(stdout);
    }

    /* Now, print the combined version */
    str = BENV_HwdescToStr(hwc);

    if (wrank == 0) {
	printf("Hwdesc from string:\n");
	puts(str);
	fflush(stdout);
	printf("Hwdesc from print all:\n");
    }

    BENV_HwdescPrintAll(stdout, MPI_COMM_NULL, hwc, 0);

    MPI_Barrier(MPI_COMM_WORLD);
    BENV_HwdescFreeCtx(hwc);

    nobjs[0] = wsize / 8; // nodes
    nobjs[1] = 2;        // sockets
    policy   = "C(2):C";
    rc = BENV_HwdescGetDescFromPolicy(MPI_COMM_WORLD, policy, wsize, wrank,
				      nnobj, nobjs, &hwc);

    if (rc != 0) {
	fprintf(stderr, "Failed to get hw from policy!\n");
	MPI_Abort(MPI_COMM_WORLD, 1);
    }
    if (wrank == 0) {
	printf("Created hw from policy %s with %d levels (hw objs[%d,%d])\n",
	       policy, hwc->hwlevel, nobjs[0], nobjs[1]);
	fflush(stdout);
    }
    /* Now, print the combined version */
    str = BENV_HwdescToStr(hwc);

    if (wrank == 0) {
	printf("Hwdesc from string:\n");
	puts(str);
	fflush(stdout);
	printf("Hwdesc from print all:\n");
    }

    BENV_HwdescPrintAll(stdout, MPI_COMM_NULL, hwc, 0);
    BENV_HwdescFreeCtx(hwc);

    MPI_Finalize();
    return 0;
}
