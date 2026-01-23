#include <stdio.h>
#include "mpi.h"
#include "benvconf.h"
#include "hwdesc.h"
#include "nodeinfo.h"

/* Test the hwdesc codes. Starting with the convenience routine for
   node information */
int main(int argc, char **argv)
{
    int nodenum, nodeidx, noderank;
    MPI_Comm nodecomm;
    MPI_Init(&argc, &argv);

    BENV_HwdescCvarInit();

    BENV_NodeGetNodeComm(MPI_COMM_WORLD, &nodecomm, &nodenum, &nodeidx);
    MPI_Comm_rank(nodecomm, &noderank);
    printf("Node %d of %d, process is %d on node\n",
	   nodeidx, nodenum, noderank);
    MPI_Comm_free(&nodecomm);
    MPI_Finalize();
    return 0;
}
