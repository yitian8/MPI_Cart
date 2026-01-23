#ifndef HWDESCIMPL_H_INCLUDED
#define HWDESCIMPL_H_INCLUDED 1
int BENVi_GetNodeSocketFromPolicy(const char *policy,
				  int np, int rank,
				  const int nobjs[2],
				  int *node, int *socket, int *rins);
int BENVi_FindLeadersInSplit(MPI_Comm pcomm, MPI_Comm comm, hwdesc_t *hw);
hwdescCtx_t *BENVi_HwdescCreateCtx(int maxlevel);
int BENVi_HwdescGetDebugDecomp(int r, int np, const int objs[],
			       const int bsize[], int nobjs, int idxs[]);
int BENVi_GetBlocksizeFromString(const char *policy, int *loc, int defblock);

int BENVi_DistribRankByPolicy(int np, int rank, int nobj,
			      int blocksize, int *objidx, int *rankinobj,
			      int *npinobj);

#endif
