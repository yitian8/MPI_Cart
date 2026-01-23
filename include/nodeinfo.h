#ifndef NODEINFO_H_INCLUDED
#define NODEINFO_H_INCLUDED 1

int BENV_HwdescGetByShared(MPI_Comm comm, hwdesc_t hw[], int maxdepth,
			   int *depth);

int BENV_NodeGetComms(MPI_Comm comm, hwdesc_t hw[], int maxdepth, int *depth);
void BENV_NodeFreeComms(hwdesc_t *hw, int hwdepth);
int BENV_NodeCvarInit(void);
void BENV_NodeCvarSet(const char *name, int value);
void BENV_NodeSetHWForDebug(int wsize);
int BENV_NodeGetNodeComm(MPI_Comm comm, MPI_Comm *nodecomm, int *nodenum,
			 int *nodeidx);
#endif
