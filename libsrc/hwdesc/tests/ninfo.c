#include "benvconf.h"
#include <stdio.h>
#include <stdlib.h>
#include "mpi.h"
#include "hwdesc.h"
#include "seq.h"

void copyhwconfig(int nlevel, hwdescNode_t *ohw, hwdescNode_t *nhw);
typedef struct {
    hwdescNodeIdx_t *nidx;
    const char *desc;
} IdxList;
typedef struct {
    hwdescNode_t *hw;
    int          nlevel;
    const char *desc;
} ConfigList;

int main(int argc, char **argv)
{
    int rc, nlevel, wrank, wsize;
    void *context = 0;
    hwdescNode_t *hwnodehwloc=0, *hwnodesysctl=0, *hwnodecpuinfo=0,
	*hwnodeenv=0;
    hwdescNodeIdx_t *nidx;
    static const char *policy = "B:B";
    int     nonnode, nsocket, nnuma;
    IdxList idxl[10];      /* Use this to keep track of available NodeIdx */
    int     nidxl = 0;
    ConfigList confl[10];  /* Use this to keep track of available
			      configurations */
    int        nconfl = 0;

    MPI_Init(&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &wrank);
    MPI_Comm_size(MPI_COMM_WORLD, &wsize);

    /* TEMP: Need to know some things about configuration when using
       policy to assign processes */
    nonnode = wsize / 2;
    nsocket = 2;
    nnuma   = 1;

#ifdef HAVE_HWLOC
    BENV_SeqBegin(MPI_COMM_WORLD);
    if (wrank == 0) {
        fprintf(stdout, "Using hwloc for config\n");
	fflush(stdout);
    }
    rc = BENV_HwdescNode_config_hwloc(context, &nlevel, &hwnodehwloc);
    if (rc == 0) {
	BENV_HwdescNode_print(stdout, nlevel, hwnodehwloc);
	confl[nconfl].hw     = hwnodehwloc;
	confl[nconfl].nlevel = nlevel;
	confl[nconfl++].desc = "Hwloc";
	fflush(stdout);
    }
    BENV_SeqEnd(MPI_COMM_WORLD);
#endif
#ifdef HAVE_SYSCTLBYNAME
    BENV_SeqBegin(MPI_COMM_WORLD);
    if (wrank == 0) {
        fprintf(stdout, "Using sysctl for config\n");
	fflush(stdout);
    }
    rc = BENV_HwdescNode_config_sysctl(context, &nlevel, &hwnodesysctl);
    if (rc == 0) {
	BENV_HwdescNode_print(stdout, nlevel, hwnodesysctl);
	confl[nconfl].hw     = hwnodesysctl;
	confl[nconfl].nlevel = nlevel;
	confl[nconfl++].desc = "Sysctl";
	fflush(stdout);
    }
    BENV_SeqEnd(MPI_COMM_WORLD);
#endif
#ifdef HAVE_CPUINFO
    BENV_SeqBegin(MPI_COMM_WORLD);
    if (wrank == 0) {
        fprintf(stdout, "Using cpuinfo for config\n");
	fflush(stdout);
    }
    rc = BENV_HwdescNode_config_cpuinfo(context, &nlevel, &hwnodecpuinfo);
    if (rc == 0) {
	BENV_HwdescNode_print(stdout, nlevel, hwnodecpuinfo);
	confl[nconfl].hw     = hwnodecpuinfo;
	confl[nconfl].nlevel = nlevel;
	confl[nconfl++].desc = "/proc/cpuinfo";
	fflush(stdout);
    }
    BENV_SeqEnd(MPI_COMM_WORLD);
#endif
    BENV_SeqBegin(MPI_COMM_WORLD);
    if (wrank == 0) {
        fprintf(stdout, "Using env variables for config\n");
	fflush(stdout);
    }
    rc = BENV_HwdescNode_config_env(context, &nlevel, &hwnodeenv);
    if (rc == 0) {
	BENV_HwdescNode_print(stdout, nlevel, hwnodeenv);
	confl[nconfl].hw     = hwnodeenv;
	confl[nconfl].nlevel = nlevel;
	confl[nconfl++].desc = "Env variables";
	fflush(stdout);
    }
    BENV_SeqEnd(MPI_COMM_WORLD);

    BENV_SeqBegin(MPI_COMM_WORLD);
    if (wrank == 0) {
        fprintf(stdout, "Using sched policy for assignment\n");
	fflush(stdout);
    }
    /* Special case: Need to know the configuration (in part) to map
       rank to indices. */
    nidx = (hwdescNodeIdx_t *)malloc(sizeof(hwdescNodeIdx_t));
    rc = BENV_HwdescNode_info_policy(context, policy, wrank,
				     nonnode, nsocket, nnuma,
				     nidx);
    if (rc == 0) {
	BENV_HwdescNode_printRinfo(stdout, nidx);
	fflush(stdout);
	idxl[nidxl].nidx   = nidx;
	idxl[nidxl++].desc = "Scheduler policy";
	nidx = 0;
    }
    else {
	free(nidx);
    }
    BENV_SeqEnd(MPI_COMM_WORLD);
#ifdef HAVE_GETCPU
    BENV_SeqBegin(MPI_COMM_WORLD);
    if (wrank == 0) {
        fprintf(stdout, "Using getcpu for assignment\n");
	fflush(stdout);
    }
    nidx = (hwdescNodeIdx_t *)malloc(sizeof(hwdescNodeIdx_t));
    rc = BENV_HwdescNode_info_getcpu(context, nidx);
    if (rc == 0) {
	BENV_HwdescNode_printRinfo(stdout, nidx);
	fflush(stdout);
	idxl[nidxl].nidx   = nidx;
	printf("nidx for getcpu at %p\n", nidx);
	idxl[nidxl++].desc = "getcpu";
	nidx = 0;
    }
    else {
	free(nidx);
    }
    BENV_SeqEnd(MPI_COMM_WORLD);
#endif
#ifdef HAVE_SCHED_GETCPU
    BENV_SeqBegin(MPI_COMM_WORLD);
    if (wrank == 0) {
        fprintf(stdout, "Using sched_getcpu for assignment\n");
	fflush(stdout);
    }
    nidx = (hwdescNodeIdx_t *)malloc(sizeof(hwdescNodeIdx_t));
    rc = BENV_HwdescNode_info_schedgetcpu(context, nidx);
    if (rc == 0) {
	BENV_HwdescNode_printRinfo(stdout, nidx);
	fflush(stdout);
	idxl[nidxl].nidx   = nidx;
	idxl[nidxl++].desc = "sched_getcpu";
	nidx = 0;
    }
    else {
	free(nidx);
    }
    BENV_SeqEnd(MPI_COMM_WORLD);
#endif

    /* Merge the configuration and assignment information for each choice */
    for (int j=0; j<nconfl; j++) {
	int nlevel = confl[j].nlevel;
	printf("Merging j=%d with nlevel=%d\n", j, nlevel);fflush(stdout);
	for (int i=0; i<nidxl; i++) {
	    hwdescNode_t hwnode[5];
	    if (nlevel > 5) fprintf(stderr, "Nlevel = %d > 5, PANIC!\n", nlevel);
	    fflush(stderr);
	    printf("With i=%d\n", i);fflush(stdout);
	    BENV_SeqBegin(MPI_COMM_WORLD);
	    if (wrank == 0) {
		fprintf(stdout, "Updated node info for %s with %s:\n",
			confl[j].desc, idxl[i].desc);
		fflush(stdout);
	    }
	    printf("Copy config to hwnode using %p\n", confl[j].hw);
	    fflush(stdout);
	    copyhwconfig(nlevel, confl[j].hw, hwnode);
	    printf("About to combine descriptions with node from %s\n",
		idxl[i].desc); fflush(stdout);
	    rc = BENV_HwdescNodeCombine(nlevel, hwnode, idxl[i].nidx);
	    printf("Completed combine, about to print\n"); fflush(stdout);
	    BENV_HwdescNode_print(stdout, nlevel, hwnode);
	    fflush(stdout);
	    BENV_SeqEnd(MPI_COMM_WORLD);
	}
    }

    /* Clean up by freeing the information */
    if (wrank == 0) {
	fprintf(stdout, "About to free config descriptions...\n");
	fflush(stdout);
    }
    for (int i=0; i<nconfl; i++) {
	BENV_HwdescNode_free(confl[i].nlevel, confl[i].hw);
    }

    MPI_Finalize();
    return 0;
}

/* Copy ohw into nhw */
void copyhwconfig(int nlevel, hwdescNode_t *ohw, hwdescNode_t *nhw)
{
    for (int i=0; i<nlevel; i++) {
	printf("Copying elements for index %d\n", i); fflush(stdout);
	nhw[i] = ohw[i];
    }
    printf("Done copying hwconfig\n"); fflush(stdout);
}
