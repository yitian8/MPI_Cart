/*
 * Copyright (C) by University of Illinois 2023
 */

#include "benvconf.h"

#if defined(HAVE_GETCPU) || defined(HAVE_SCHED_GETCPU)
#define _GNU_SOURCE
#endif

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "mpi.h"
#define BENV_WITHMPI 1
#include "benvutil.h"
#include "hwdesc.h"
#include "nodeinfo.h"
#include "hwdescimpl.h"


/* FIXME: Use? */
/*@ BENV_NodeGetNodeComm - Convenience routine to return node communicators

  Input Parameter:
. comm - Communicator of processes. Typically 'MPI_COMM_WORLD' but can be
   any communicator

  Output Parameters:
+ nodecomm - Communicator of processes withn 'comm' that are on the same node
. nodenum  - Number of distinct nodes
- nodeidx  - Number of this node within 'comm'.

  Return value:
  Returns 0 on success. May return non-zero error if the node communicators
  are not the same size.

  Notes:
  <say something about a debug option. Extra argument? Routine call?>
  @*/
int BENV_NodeGetNodeComm(MPI_Comm comm, MPI_Comm *nodecomm, int *nodenum,
    int *nodeidx)
{
#if 0
    hwdesc_t hw[MAX_HW_DEPTH];
    int      hwdepth, rc;

    rc = BENV_NodeGetComms(comm, hw, MAX_HW_DEPTH, &hwdepth);
#else
    hwdescCtx_t *hwc;
    int          hwdepth, rc;
    rc = BENV_HwdescGetDescGeneral(comm, BENV_HWDESC_USE_ALL, 0, &hwc);
    hwdepth = hwc->hwlevel;
#endif

    /* Sanity check that we have a usable decomposition: nodes are
       all of the same size */
    if (hwdepth > 1) {
	int n[2];
	MPI_Comm_size(hwc->hw[1].comm, &n[0]);
	n[1] = -n[0];
	MPI_Allreduce(MPI_IN_PLACE, n, 2, MPI_INT, MPI_MAX, comm);
	if (n[0] != -n[1]) {
	    /* Nodes have different numbers of processes */
	    rc = MPI_ERR_OTHER;
	}
    }
    else {
	/* No node information */
	rc = MPI_ERR_OTHER;
    }

    /* Will return the return code. */
    if (!rc) {
	/* For now, assume node is entry 1 in the hw array */
	MPI_Comm_dup(hwc->hw[1].comm, nodecomm);
	*nodenum  = hwc->hw[1].nDistinct;
	*nodeidx  = hwc->hw[1].idx;
    }

    /* Free the hwdesc. Or attach it as an attribute to comm (with a delete
       routine) */
    BENV_HwdescFreeCtx(hwc);

    return rc;
}

/* FIXME: Is this already in hwdescutil.c???? */
/*@
  BENV_NodeFreeComms - Free the elements in an hwdesc_t

Input Parameters:
+ hw - An 'hwdesc_t' initialized by 'BENV_NodeGetComms'
- hwdepth - Number of elements in 'hw', returned by 'BENV_NodeGetComms'

Note:
Does not free 'hw[0].comm'
  @*/
void BENV_NodeFreeComms(hwdesc_t *hw, int hwdepth)
{
    int i;

    if (hw[0].descstr) free((char *)hw[0].descstr);
    for (i=1; i<hwdepth; i++) {
	MPI_Comm_free(&hw[i].comm);
	if (hw[i].leaders) free(hw[i].leaders);
	if (hw[i].descstr) free((char *)hw[i].descstr);
    }
}


/* Routines to get information just about the node. Many of these depend on the availabiliy of
   particular features or libraries; others are generic.
   There are two types of routines:
   1. HW configuration only. This gives the number of resources, but doesn't
      say anything about where a particular process/thread is running.
   2. Placement in that configuration, i.e., on which HW elements the
      process/thread is running

   A special case in (2) is if there is a routine to get the core
   number on which a thread/process is running, but nothing else. This
   can be combined with a *policy* about how cores are numbered, e.g.,
   consecutively across packages (and numa regions).
*/

/* Information about the hardware, but not the process. E.g., the number of cores or sockets */
static hwdescNode_t *allocateHwdescNode(int nlevel);

static hwdescNode_t *allocateHwdescNode(int nlevel)
{
    hwdescNode_t *h;

    h = (hwdescNode_t *)malloc(nlevel * sizeof(hwdescNode_t));
    if (!h) {
	BENVi_MallocErr("hwdesc node", nlevel, "hwdescNode_t");
	/* Aborts on failure */
    }
    return h;
}


#include <errno.h>
#ifdef HAVE_SYSCTLBYNAME
#include <sys/sysctl.h>
int BENV_HwdescNode_config_sysctl(void *context, int *nlevel, hwdescNode_t **hwnode)
{
    int    rc, totalcores = -1, totalpackages=-1, mcores;
    size_t nlen=sizeof(int);

    /* Use machdep first, then hw */
    rc = sysctlbyname("machdep.cpu.core_count", &totalcores, &nlen, NULL, 0);
    if (rc) {
	fprintf(stderr, "machdep.cpu.core_count: %s\n", strerror(errno));
	rc = sysctlbyname("hw.physicalcpu", &totalcores, &nlen, NULL, 0);
    }

    /* determine the number of sockets (packages) */
    rc = sysctlbyname("machdep.cpu.cores_per_package", &mcores, &nlen, NULL, 0);
    if (rc) {
	fprintf(stderr, "machdep.cpu.cores_per_package: %s\n", strerror(errno));
	rc = sysctlbyname("hw.packages", &totalpackages, &nlen, NULL, 0);
	if (rc) {
	    fprintf(stderr, "hw.packages: %s\n", strerror(errno));
	}
    }
    else {
	totalpackages = totalcores / mcores;
    }

    rc = 1;
    if (totalcores > 0 && totalpackages > 0) {
	hwdescNode_t *hnew;
	hnew = allocateHwdescNode(2);
	hnew[0].nobj = totalpackages;
	hnew[0].idx  = -1;
	hnew[0].descstr = strdup("Socket");
	hnew[0].kind = BENV_HWDESCNODE_SOCKET;

	hnew[1].nobj = totalcores / totalpackages;
	hnew[1].idx  = -1;
	hnew[1].descstr = strdup("Core");
	hnew[1].kind = BENV_HWDESCNODE_CORE;

	*nlevel = 2;
	*hwnode = hnew;
	rc = 0;
    }
    return rc;
}
#endif

int BENV_HwdescNode_config_env(void *context, int *nlevel, hwdescNode_t **hwnode)
{
    int nsocket=1, /* Default is one socket */
        ncore=-1;  /* Default is unknown number of cores */
    int rc;

    /* Get external configuration */
    if (BENV_GetIntFromEnv("TOPO_SOCKETSPERNODE", &nsocket) != 0) {
        BENV_GetIntFromEnv("TOPO_CHIPSPERNODE", &nsocket);
    }
    BENV_GetIntFromEnv("TOPO_CORESPERCHIP", &ncore);

// These could use CDBG macros
//    if (verbose) fprintf(stdout, "getNsocketNcore: sockets=%d, cores=%d\n",
//			 nsocket, ncore);
    rc = 1;
    /* FIXME: replace with common routine */
    if (ncore > 0 && nsocket > 0) {
	hwdescNode_t *hnew;
	hnew = allocateHwdescNode(2);
	hnew[0].nobj = nsocket;
	hnew[0].idx  = -1;
	hnew[0].descstr = strdup("Socket");
	hnew[0].kind = BENV_HWDESCNODE_SOCKET;

        hnew[1].nobj = ncore;
	hnew[1].idx  = -1;
	hnew[1].descstr = strdup("Core");
	hnew[1].kind = BENV_HWDESCNODE_CORE;

	*nlevel = 2;
	*hwnode = hnew;
	rc = 0;
    }
    return rc;
}


#ifdef HAVE_HWLOC
#include "hwloc.h"
static hwloc_topology_t hwtopology;
static int hwloc_topo_init=0;
int BENV_HwdescNode_config_hwloc(void *context, int *nlevel, hwdescNode_t **hwnode)
{
    int depth, ncore, nsocket, nnuma, rc=1;

    if (hwloc_topo_init) {
	/* FIXME. Save sockets/cores? */
	return 0;
    }

    hwloc_topology_init(&hwtopology);
    hwloc_topology_load(hwtopology);
    hwloc_topo_init = 1;

    depth = hwloc_get_type_depth(hwtopology, HWLOC_OBJ_SOCKET);
    if (depth == HWLOC_TYPE_DEPTH_UNKNOWN) {
	/* Can't get values - leave them as -1 */
//	if (verbose) fprintf(stdout, "getNsocketNcore: sockets failed with DEPTH_UNKNONW\n");
	hwloc_topology_destroy(hwtopology);
	return 1;
    }
    nsocket = hwloc_get_nbobjs_by_depth(hwtopology, depth);

    depth = hwloc_get_type_depth(hwtopology, HWLOC_OBJ_CORE);
    if (depth == HWLOC_TYPE_DEPTH_UNKNOWN) {
	/* Return leaving ncoreVal set to -1 */
//	if (verbose) fprintf(stdout, "getNsocketNcore: cores failed with DEPTH_UNKNONW\n");
	hwloc_topology_destroy(hwtopology);
	return 1;
    }
    ncore = hwloc_get_nbobjs_by_depth(hwtopology, depth) / nsocket;

    nnuma = 0;
    depth = hwloc_get_type_depth(hwtopology, HWLOC_OBJ_NUMANODE);
    if (depth != HWLOC_TYPE_DEPTH_UNKNOWN) {
	/* Assume the number of numa regions/node in each chip is the same */
	/* Could also test depth between socket and core */
	nnuma = hwloc_get_nbobjs_by_depth(hwtopology, depth) / nsocket;
    }
    hwloc_topology_destroy(hwtopology);

    if (ncore > 0 && nsocket > 0) {
	hwdescNode_t *hnew;
	int nl=0;

	hnew = allocateHwdescNode(3);
	hnew[0].nobj = nsocket;
	hnew[0].idx  = -1;
	hnew[0].descstr = strdup("Socket");
	hnew[0].kind = BENV_HWDESCNODE_SOCKET;

	nl = 1;
	/* NUMA information is optional. getcpu will return numa
	   idx */
	if (nnuma > 0) {
	    hnew[nl].nobj = nnuma;
	    hnew[nl].idx  = -1;
	    hnew[nl].descstr = strdup("NUMA");
	    hnew[nl].kind = BENV_HWDESCNODE_NUMA;
	    nl++;
	}
        hnew[nl].nobj = ncore;
	hnew[nl].idx  = -1;
	hnew[nl].descstr = strdup("Core");
	hnew[nl].kind = BENV_HWDESCNODE_CORE;

	*nlevel = nl+1;
	*hwnode = hnew;
	rc = 0;
    }
    return rc;
}
#endif

#ifdef HAVE_PROC_CPUINFO
int BENV_HwdescNode_config_cpuinfo(void *context, int *nlevel, hwdescNode_t **hwnode)
{
}
#endif


#ifdef HAVE_GETCPU
#include <sched.h>
int BENV_HwdescNode_info_getcpu(void *context, hwdescNodeIdx_t *nidx)
{
    int rc;
    unsigned int cpunum, numanum;

    rc = getcpu(&cpunum, &numanum);
    if (1/*verbose*/) fprintf(stdout, "Using sched_getcpu: cpu # = %d\n", cpunum);

    if (rc == 0) {
	nidx->sockidx = -1;
	nidx->numaidx = numanum;
	nidx->coreidx = cpunum;
	nidx->numarel = 0;
	nidx->corerel = 0;
    }

    return rc;
}
#endif

#ifdef HAVE_SCHED_GETCPU
#ifndef HAVE_GETCPU
#include <sched.h>
#endif
int BENV_HwdescNode_info_schedgetcpu(void *context, hwdescNodeIdx_t *nidx)
{
    int cpunum, rc = 1;

    cpunum = sched_getcpu();
//    if (verbose) fprintf(stdout, "Using sched_getcpu: cpu # = %d\n", cpunum);

    if (cpunum >= 0) {
	nidx->sockidx = -1;
	nidx->numaidx = -1;
	nidx->coreidx = cpunum;
	nidx->numarel = 0;
	nidx->corerel = 0;
	rc = 0;
    }
    return rc;
}
#endif

/* Given a rank and a policy, fill out the node info.
   Policy assumes just socket mapping?
   Input:
   policy - string, starting with policy for socket. No code for NUMA yet
   rank   - rank on node
   nonode - number of threads/processes on the node (needed to apply policy
            to rank)
   nsocket - number of sockets on node
   nnuma   - number of NUMA regions in a socket
   Output:
   nidx    - node assignment information

   ToDo: Test program with single process
*/
int BENV_HwdescNode_info_policy(void *context, const char *policy,
				int rank, int nonnode, int nsocket, int nnuma,
				hwdescNodeIdx_t *nidx)
{
    int rc=-1, loc, blocksocket;
    int sockidx, numaidx, coreidx;

    loc = 0;
    blocksocket = BENVi_GetBlocksizeFromString(policy, &loc, nonnode/nsocket);
    if (policy[loc]) {
	/* Expected null! */
    }
    sockidx = (rank / blocksocket) % nsocket;
    /* Compute rank on socket before computing numa/core */
    rank = ((rank / blocksocket ) / nsocket) * blocksocket +
	(rank % blocksocket);
    /* Assume consequtive assignment to numa */
    if (nnuma > 1) {
	int numonsock = nonnode/nsocket;
	numaidx = rank / numonsock;
	/* Compute rank on numa */
	rank    = rank % (numonsock / nnuma);
    }

    return rc; /* Not implemented */
}

int BENV_HwdescNode_free(int nlevel, hwdescNode_t *hwnode)
{
    for (int i=0; i<nlevel; i++) {
	if (hwnode[i].descstr) {
	    free((void *)hwnode[i].descstr);
	}
    }
    free(hwnode);
    return 0;
}

static const char *tonodekind[] = { "Unknown", "Socket", "NUMA", "Core",
				    "Other"};
int BENV_HwdescNode_print(FILE *fp, int nlevel, hwdescNode_t *hwnode)
{
    for (int i=0; i<nlevel; i++) {
	fprintf(fp, "[%d]: nobj = %d, idx = %d, kind = %s, desc = %s\n",
		i, hwnode[i].nobj, hwnode[i].idx, tonodekind[hwnode[i].kind],
		hwnode[i].descstr);
    }
    return 0;
}

int BENV_HwdescNode_printRinfo(FILE *fp, hwdescNodeIdx_t *nidx)
{
    if (nidx->sockidx >=0)
	fprintf(fp, "sockidx=%d, ", nidx->sockidx);
    if (nidx->numaidx >= 0) {
	fprintf(fp, "numaidx=%d", nidx->numaidx);
	if (nidx->numarel)
	    fputs(" (rel)", fp);
	fputc(',', fp);
    }
    if (nidx->coreidx >= 0) {
	fprintf(fp, "coreidx=%d ", nidx->coreidx);
	if (nidx->corerel)
	    fputs("(rel)", fp);
    }
    fputc('\n', fp);
    return 0;
}

/* Need to merge node info with config to update the config
 *
 * Thoughts:
 *   nodeinfo has too much ambiguity: new structure with kind
 *   field, flag as to whether numbers are per node or per parent
 *   object.
 *
 *   Merge with config determines index (if any) of calling process.
 *
 *   Separate routine takes hwnode and updates an hwdesc_t.
 */

/* Given a node configuration and node index (thread assignment) information,
   update the node description with the appropriate index information */
int BENV_HwdescNodeCombine(int nlevel, hwdescNode_t *hwnode,
			   hwdescNodeIdx_t *nidx)
{
#if 0
    int nsockets=-1;
#endif
    int sockidx = -1;
    printf("Starting combine...\n"); fflush(stdout);
    for (int i=0; i<nlevel; i++) {
	printf("Checking level %d\n", i); fflush(stdout);
	if (hwnode[i].kind == BENV_HWDESCNODE_SOCKET) {
	    printf("Type is socket\n"); fflush(stdout);
#if 0
	    nsockets = hwnode[i].nobj;
#endif
	    sockidx  = i;
	    if (nidx->sockidx >= 0) {
		printf("Setting socket to %d\n", nidx->sockidx);fflush(stdout);
		hwnode[i].idx = nidx->sockidx;
		printf("Finished setting hwnode idx\n"); fflush(stdout);
	    }
	}
	else if (hwnode[i].kind == BENV_HWDESCNODE_NUMA) {
	    printf("Type is numa\n"); fflush(stdout);
	    if (nidx->numaidx >= 0) {
		if (nidx->numarel) {
		    hwnode[i].idx = nidx->numaidx;
		}
		else {
		    hwnode[i].idx = nidx->numaidx % hwnode[i].nobj;
		}
	    }
	    else {
		hwnode[i].idx = 0;
	    }
	}
	else if (hwnode[i].kind == BENV_HWDESCNODE_CORE) {
	    printf("Type is core\n"); fflush(stdout);
	    if (nidx->coreidx >= 0) {
		if (nidx->corerel) {
		    hwnode[i].idx = nidx->coreidx;
		}
		else {
		    hwnode[i].idx = nidx->coreidx % hwnode[i].nobj;
		    /* Also determine the socket number */
		    if (sockidx >= 0)
			hwnode[sockidx].idx = nidx->coreidx / hwnode[i].nobj;
		}
	    }
	}
	else {
	    /* FIXME: What to do if there is an BENV_HWDESCNODE_OTHER? */
	}
    }
    printf("Return from combine\n"); fflush(stdout);
    return 0;
}
