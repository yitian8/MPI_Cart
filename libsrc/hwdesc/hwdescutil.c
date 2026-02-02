/* -*- Mode: C; c-basic-offset:4 ; -*- */
/*
 * Copyright (C) by University of Illinois 2023
 */
#include "benvconf.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include "mpi.h"
/*#define BENV_WITHMPI 1*/
#include "benvutil.h"
#include "hwdesc.h"
#include "mstring.h"
#include "benvdbg.h"
#include "hwdescimpl.h"

/* Used to debug hwdesc routines by overriding the hw topology
   inquiry routines to specify a decomposition */
static int cvar_hwdesc_ppn = -1;
static int cvar_hwdesc_spn = -1;
static int cvar_hwdesc_numaps = -1;
static int cvar_hwdesc_debug = 0;
static int cvar_hwdesc_from_cvar = 0;   /* replaces split_debug */
static int cvar_hwdesc_addNodeName = 1;

CDBGDECL(GETDESC);
CDBGDECL(PRINTHW);

static char *getInfoString(MPI_Info info, const char *key);
static const char *hwdescline(int indent, int csize, int wrank, int idx,
			      const char *descstr);
static const char *hwdescrange(int indent, int range[3], const char *descstr);
static const char *hwdesclist(int indent, int n, int vec[],
			      const char *descstr);
static int compressListToRange(int n, int vec[], int range[3]);
static int descIsNode(const char *name);
static const char *getNodeName(const char *desc, MPI_Comm comm);
static const char *hwdescGetRankList(MPI_Comm comm, MPI_Comm refcomm,
				     int depth, const char *desc);
static const char *hwdescToStr(MPI_Comm pcomm, hwdesc_t *hw, int hwdepth,
			       int depth);

int BENVi_GetCommName(MPI_Comm comm, const char *defname, const char **cname);

/*@ BENV_HwdescCvarInit - Initialize the control variables for the hwdesc
    routines from environment variables

Environment Variables:
+ BENV_HWDESC_DEBUG - Enable debugging of node info
. BENV_HWDESC_DEBUG_PPN - Processes per node
. BENV_HWDESC_DEBUG_SPN - Sockets (packages) per node
. BENV_HWDESC_DEBUG_NUMA - Numa domains per socket
. BENV_HWDESC_DEBUG_FROM_CVAR - Debug creation of hwdescCtx_t using cvar values
- BENV_HWDESC_ADDNODENAME - If TRUE or true, add the node name in printing an
   hwdesc structure

Notes:
This routine should only be called once. If called again, it returns without
performing any action.
  @*/
int BENV_HwdescCvarInit(void)
{
    char *envstr;
    static int wascalled=0;

    /* Ignore this routine if it has already been called */
    if (wascalled) return 0;
    wascalled = 1;

    BENV_DebugFromEnv("HWDESC", (char *)0, &cvar_hwdesc_debug);

    /* Processes per node */
    envstr = getenv("BENV_HWDESC_DEBUG_PPN");
    if (envstr) {
	/* We define the processes per node, because that is more commonly
	   a property of a system, while the number of nodes is something
	   that the user implicitly selects by selecting the total number
	   of processes. */
	cvar_hwdesc_ppn = atoi(envstr);
	cvar_hwdesc_debug = 1;
    }
    /* Sockets per node */
    envstr = getenv("BENV_HWDESC_DEBUG_SPN");
    if (envstr) {
	if (cvar_hwdesc_ppn > 0)
	    cvar_hwdesc_spn = atoi(envstr);
	else {
	    fprintf(stderr, "spn requires ppn be set\n"); fflush(stderr);
	}
    }
    /* Numa regions per socket */
    envstr = getenv("BENV_HWDESC_DEBUG_NUMA");
    if (envstr) {
	if (cvar_hwdesc_spn > 0)
	    cvar_hwdesc_numaps = atoi(envstr);
	else {
	    fprintf(stderr, "numa requires spn be set\n"); fflush(stderr);
	}
    }
    /* Use debug information to create hwdescCtx_t */
    BENV_DebugFromEnv("HWDESC", "FROM_CVAR", &cvar_hwdesc_from_cvar);

    BENV_GetBooleanFromEnv("BENV_HWDESC_ADDNODENAME", &cvar_hwdesc_addNodeName);

    return 0;
}

/*@ BENV_HwdescCvarSet - Set control variables for hwdesc info routines

Input Parameters:
+ name - Name of cvar (valid are ppn, debug, sockets)
- value - Value for cvar

Valid Cvar Names:
+ ppn - Processes per node
. sockets - Sockets (packages) per node
. numa - NUMA regions per socket
. from_cvar - Create 'hwdescCtx_t' from other cvar information
- addnodename - Add the node name when generating output
  @*/
void BENV_HwdescCvarSet(const char *name, int value)
{
    if (strcmp(name, "ppn") == 0)
	cvar_hwdesc_ppn     = value;
    else if (strcmp(name, "debug") == 0)
	cvar_hwdesc_debug   = value;
    else if (strcmp(name, "sockets") == 0)
	cvar_hwdesc_spn     = value;
    else if (strcmp(name, "numa") == 0)
	cvar_hwdesc_numaps  = value;
    else if (strcmp(name, "from_cvar") == 0)
	cvar_hwdesc_from_cvar = value;
    else if (strcmp(name, "addnodename") == 0)
	cvar_hwdesc_addNodeName = value;
    else {
	fprintf(stderr, "Unrecognized cvar %s\n", name); fflush(stderr);
    }
}

/*
 * The next sets of routines create an hwdescCtx_t
 */

/*@
BENV_HwdescGetDescFromMPI - Using MPI, get information on the HW hierarchy

Input parameters:
. comm - Communicator of processes

Output Parameters:
. hwc - Pointer to hwdescCtx_t describing the hardware hierarchy

Notes:
While this routine returns only the local information for the calling rank,
it is a collective call over 'comm', and it includes information about
processes that are part of the same level of hierarchy, such as processes
with part of the same node.

This routine takes advantage of MPI Version of 4 or greater. For earlier
versions of MPI, a simplified hardware heirarchy is returned.

See also:
Routines to determine hardware description and process/thread assignment are
available and can be used to update an 'hwdescCtx_t'
  @*/
int BENV_HwdescGetDescFromMPI(MPI_Comm comm, hwdescCtx_t **hwc)
{
    hwdesc_t *hwdesc;
    hwdescCtx_t *hwcnew;
    int hwlevel = 0, maxlevel=16;

    hwcnew = BENVi_HwdescCreateCtx(maxlevel);  /* Aborts if null */
    hwdesc = hwcnew->hw;

    CDBGV(GETDESC,BASIC,"Start HwdescGetDescFromMPI with comm %ld\n", (long)comm);

    hwdesc[0].comm    = comm;
    /* Try to get the communicator name as the description. */
    BENVi_GetCommName(comm, "Top level communicator", &hwdesc[0].descstr);

    /* Extract the hw_unguided comms */
    while (hwdesc[hwlevel].comm != MPI_COMM_NULL) {
	int      lrank;

	CDBGV(GETDESC,DETAIL,"While hw[%d]...\n", hwlevel);
	/* Get the number of distinct communicators at this level. This is
	   the number of processes that have rank 0 in a communicator at this
	   level.
	   Also gather the ranks in the parent communicator of the leaders
	   (processes with rank 0 in a communicator at this level)
	*/
	MPI_Comm_rank(hwdesc[hwlevel].comm, &lrank);
	if (hwlevel == 0) {
	    hwdesc[hwlevel].nDistinct  = 1;
	    hwdesc[hwlevel].idx        = 0; /* Only comm at this level */
	    hwdesc[hwlevel].leaders    = 0; /* No parent so no leaders array */
	    hwdesc[hwlevel].allsizeone = 0;
	} else {
	    BENVi_FindLeadersInSplit(hwdesc[hwlevel-1].comm,
				     hwdesc[hwlevel].comm, &hwdesc[hwlevel]);
	    CDBGV(GETDESC,DETAIL,"leaders for level %d\n", hwlevel);
	}

	CDBGV(GETDESC,BASIC,"Running split comm at level %d\n", hwlevel);
	/* This split can fail to produce a new communicator. */
	MPIX_Comm_split_unguided(hwdesc[hwlevel].comm, lrank,
				 &hwdesc[hwlevel+1].descstr,
				 &hwdesc[hwlevel+1].comm);
	if (hwdesc[hwlevel+1].comm == MPI_COMM_NULL) {
	    CDBG(GETDESC,BASIC,"Split retunred MPI_COMM_NULL");
	}
	hwlevel ++;

	if (hwlevel >= maxlevel) {
	    BENV_ERRMSGV("Too many levels in hardware description");
	    return 1;
	}
    }
    hwcnew->hwlevel = hwlevel;
    /* MPIX_Comm_split_unguided may use different methods. */
    if (MPIX_Comm_split_method()) {
        /* This is only defined if split_unguided succeeded */
        hwcnew->source  = strdup(MPIX_Comm_split_method());
    }
    *hwc = hwcnew;

    CDBGV(GETDESC,BASIC,"hwlevel = %d\n", hwlevel);
    CDBG(GETDESC,BASIC,"Exiting HwdescGetDescFromMPI");
    return 0;
}

/*@
  BENV_HwdescGetDescFromShared - Create a description of the node hardware by using infomration on shared memory

Input Parameters:
. comm - Communicator of processes

Output Parameters:
. hwc - Pointer to hwdescCtx_t describing the hardware hierarchy

Notes:
 This routine used the 'MPI_COMM_TYPE_SHARED' split type to determine a two-level hierarchy of processes, with 'comm' as the top level and the communicator from 'MPI_Comm_split_type' with that type providing the second level.
  @*/
int BENV_HwdescGetDescFromShared(MPI_Comm comm, hwdescCtx_t **hwc)
{
    hwdesc_t *hw;
    hwdescCtx_t *hwcnew;

    hwcnew = BENVi_HwdescCreateCtx(4);  /* Aborts if null */
    hw     = hwcnew->hw;

    hw[0].comm    = comm;
    /* Try to get the communicator name as the description. */
    BENVi_GetCommName(comm, "Top level communicator", &hw[0].descstr);
    hw[0].nDistinct  = 1;
    hw[0].leaders    = 0; /* No parent so no leaders array */
    hw[0].idx        = 0;
    hw[0].allsizeone = 0;

    /* Try to get nodes based on type_shared */
    MPI_Comm_split_type(comm, MPI_COMM_TYPE_SHARED, 0,
			MPI_INFO_NULL, &hw[1].comm);
    /* We use node here because this is a common result and this matches
       expectations for other codes */
    hw[1].descstr = strdup("node");

    BENVi_FindLeadersInSplit(comm, hw[1].comm, &hw[1]);
    hwcnew->hwlevel = 2;
    hwcnew->source = strdup("Split on COMM_TYPE_SHARED");
    *hwc = hwcnew;

    return 0;
}


/*
 * Given the rank in COMM_WORLD and the scheduler's assignment strategy,
 * return a HW description.
 *
 * Known strategies:
 * B (Block): allocate in groups of consecutive ranks
 * C (Cyclic): allocate in a round-robin fashion across elements
 * C(n) (Cyclic with blocks): Like (C), but with blocks of size n.
 *       Cyclic is the same as C(1).  Block is the same as C(tot/nobj)
 *       where tot is the number of processes and nobj is the number
 *       of objects.
 *
 * These apply to nodes and to sockets. NUMA domains could be added if
 * needed.
 *
 * policy typically from getenv("SLURM_ASSIGNMENT_POLICY") (which needs
 * to be set by the user.
 */

/*@ BENV_HwdescGetDescFromPolicy - Create an hwdescCtx_t from a known
  scheduler policy and known rank in a communicator

Input Parameters:
+ comm - Communicator of processes. Typically 'MPI_COMM_WORLD'.
. policy - String with scheduler policy. See notes for valid policies.
. np - Number of processes
. rank - Rank (in 'MPI_COMM_WORLD') of this process
. nnobj - Number of defined objects - e.g., 'nobjs[0]' to 'nobjs[nnobj-1]'
  are valid. Must be less than 4.
- nobjs - There are 'nobjs[0]' nodes and 'nobjs[1]' sockets on each node
 'nobjs[2]' NUMA regions in each socket.

Output Parameters:
. hwc - Pointer to hwdescCtx_t describing the hardware hierarchy

Notes:
This routine provides an alternative way to create an 'hwdesc' description
of the hardware on which a parallel application is running. For example, an
MPI implementation may not provide MPI 4 features that provide this information,
or may not provide the level of detail needed. Applications have typically made
assumptions about the scheduler policy in assigning processes to nodes,
sockets, and cores, and this routine simply makes it easier to work with
node-aware and other approaches even when hardware information is not avaiable.
  @*/
int BENV_HwdescGetDescFromPolicy(MPI_Comm comm, const char *policy,
				 int np, int rank, int nnobj,
				 const int nobjs[], hwdescCtx_t **hwc)
{
    int         nn, socket, rins, rc;
    hwdesc_t    *hwdesc;
    hwdescCtx_t *hwcnew;
    int         maxlevel=16;
    static const char *hwdescstr[4] = { "Node", "Socket", "NUMA", "Core" };
    int         loc, nl, defblock;

    /* Check that we have a policy to examine */
    if (!policy) return 1;

    CDBG(GETDESC,BASIC,"Starting GetDescFromPolicy");

    hwcnew = BENVi_HwdescCreateCtx(maxlevel);  /* Aborts if null */
    hwdesc = hwcnew->hw;

    hwdesc[0].comm       = comm;
    BENVi_GetCommName(comm, "Top level communicator",
		      &hwdesc[0].descstr);
    hwdesc[0].nDistinct  = 1;
    hwdesc[0].idx        = 0;
    hwdesc[0].leaders    = 0;
    hwdesc[0].allsizeone = 0;

    loc = 0;
    // Set the default block size to (number of processes) / (number of nodes)
    defblock = np/nobjs[0];
    for (nl=0; nl<nnobj && policy[loc]; nl++) {
        int bs, rc, objidx, rankinobj;

        CDBGV(GETDESC,DETAIL,"nl=%d, policy[%d] = %s\n", nl, loc, &policy[loc]);
        //bs stores block size
        bs = BENVi_GetBlocksizeFromString(policy, &loc, defblock);
        if (bs <= 0) {
            fprintf(stderr, "breaking from GetBlocksize %s = %d\n",
                &policy[loc], bs);
            break;
        }
        if (policy[loc] == ':') loc++;
        CDBGV(GETDESC,DETAIL,"Distribute across %d objects\n", nobjs[nl]);
        rc = BENVi_DistribRankByPolicy(np, rank, nobjs[nl], bs,
                        &objidx, &rankinobj, &np);
        if (rc != 0) {
            fprintf(stderr, "breaking from DistribRankByPolicy\n");
            break;
        }
        MPI_Comm_split(hwdesc[nl].comm, objidx, rankinobj, &hwdesc[nl+1].comm);
        hwdesc[nl+1].nDistinct  = nobjs[nl];
        hwdesc[nl+1].idx        = objidx;
        hwdesc[nl+1].leaders    = 0;
        hwdesc[nl+1].allsizeone = 0;
        /* Special case: if there are only 3 objects, skip NUMA */
        if (nl == nnobj-1 && nnobj == 3)
            hwdesc[nl+1].descstr    = strdup(hwdescstr[nl+1]);
        else
            hwdesc[nl+1].descstr    = strdup(hwdescstr[nl]);
        BENVi_FindLeadersInSplit(hwdesc[nl].comm, hwdesc[nl+1].comm,
                    &hwdesc[nl+1]);
    }

    hwcnew->hwlevel = nl+1;
    hwcnew->source = BENV_StringCat2("Scheduler policy: ", policy);
    *hwc = hwcnew;

    CDBG(GETDESC,BASIC,"Returning from GetDescFromPolicy");

    return 0;
}

/* Use for debugging - create a simple split based on environment variables */
/* FIXME: Add B/RR/B(C) options */
/* FIXME: I need to explain the formula used */
/* FIXME: use the routine that applies policy to the distribution */
/*
Input parameters:
+ r - rank of p
. np - total number of processes
. objs - number of objects (nodes, sockets/node, numa regions/socket)
. bsize - number of processes to be allocated in a block at each level
- nobjs - Number of levels of objects (e.g., 1 if only objs[0] valid)

Output parameters:
. idxs - indices at each level, i.e., which object (relative the the next
 larger object). for idxs[nobjs], the numbering of this process it the object
 at level nobjs-1.

 */
int BENVi_HwdescGetDebugDecomp(int r, int np,
			       const int objs[], const int bsize[],
			       int nobjs, int idxs[])
{
    int i;

    for (i=0; i<nobjs; i++) {
	int d, k;
	idxs[i] = (r/bsize[i]) % objs[i];
	/* r is in which block? */
	k       = (r/bsize[i])/objs[i];
	/* where is it in that block? */
	d       = r - bsize[i]*(idxs[i] + k*objs[i]);
	/* Compute the new r */
	r = k * bsize[i] + d;
    }
    idxs[nobjs] = r;

    return 0;
}

/* FIXME: How does this differe from GetFromPolicy, with a policy of BBB? */
/*@
  BENV_HwdescGetDescFromDebug - Create an hwdescCtx_t for debugging

Input Parameters:
+ comm - Communicator of processes
. nnobj - The number of valid elements of 'nobjs'
- nobjs - There are 'nobjs[0]' nodes, 'nobjs[1]' sockets, and 'nobjs[2]' NUMA
 regions on each socket ('nnobj' indicates how many values are provided')

Output Parameters:
. hwc - Pointer to 'hwdescCtx_t' describing the hardware hierarchy

Notes:
This uses values set for several CVARs, as well as values in 'nobjs', to
create an 'hwdescCtx_t'.
  @*/
int BENV_HwdescGetDescFromDebug(MPI_Comm comm, int nnobj, const int nobjs[],
				hwdescCtx_t **hwc)
{
    int np, rank, rc;

    CDBG(GETDESC,BASIC,"Starting GetDescFromDebug");
    MPI_Comm_size(comm, &np);
    MPI_Comm_rank(comm, &rank);
    rc = BENV_HwdescGetDescFromPolicy(comm, "BBBB", np, rank, nnobj, nobjs,
				      hwc);
    return rc;
}

/*@ BENV_HwdescGetDescGeneral - Create an hwdescCtx using a selected method

Input parameters:
+ comm - Communicator of processes
. flags - Flags that control which methods may be used to determine the
 output hardware description
- parms - 'hwdescParms_t' structure with optional values that some methods
 require

Output Parameters:
. hwc - Pointer to hwdescCtx_t describing the hardware hierarchy

Notes:
This is a convenience routine that provides a single interface to
different methods for creating an 'hwdescCtx_t' hardware context.
This routine is collective over 'MPI_COMM_WORLD'.

These values from the 'parms' argument are used.
+ policy - Used only for 'BENV_HWDESC_USE_POLICY' to provide the policy string.
 This is often determined from an enviroment variable.
. nobjs - Used to communicate some elements of the hardware that are needed
 to determine a decomposition when other methods are not available. The elements
 are
.vs
 nobjs[0]: Number of nodes
 nobjs[1]: Number of sockets on a node
 nobjs[2]: Number of numa domains per socket
.ve

The flag 'BENV_HWDESC_USE_DEBUG' is a special case. If this is provided,
then there is an additional check made. First, if the value of flag is
exactly 'BENV_HWDESC_USE_DEBUG', then the debug method is used, using
information passed in 'parms'. Otherwise, the environment variable
'BENV_HWDESC_GET_DEBUG' is checked. Only if that value is 'true' or 'yes'
(independent of letter case) is the debug method used. This choice is made
to enable debug testing that is turned on only when the environment variable
is set.

See also:
BENV_DebugFromEnv, BENV_HwdescGetDescFromDebug
  @*/
int BENV_HwdescGetDescGeneral(MPI_Comm comm, int flags, hwdescParms_t *parms,
			      hwdescCtx_t **hwc)
{
    hwdescCtx_t *hwcnew=0;
    int rc=0;

    CDBGV(GETDESC,BASIC,"Starting GetDescGeneral with flags %d\n", flags);
    CDBGV(GETDESC,ALL,"About to check policy %s\n", parms->policy ? parms->policy : "No policy");
    if (flags & BENV_HWDESC_USE_DEBUG) {
        int hasval = 0;
        /* Special case. Only use debug if flags == DEBUG or
        environment variable says use debug. This allows for
        debug to be an option that is normally skipped, but can
        be enabled by setting the environment variable */
        if (flags != BENV_HWDESC_USE_DEBUG) {
            /* Check for BENV_HWDESC_GET_DEBUG */
            printf("Checking for debug. forcedebug=%d\n", parms->forcedebug);
            hasval = 0;
            BENV_DebugFromEnv("HWDESC_GET", 0, &hasval);
            if (parms->forcedebug) hasval = 1;
        } else {
            /* flags == BENV_HWDESC_USE_DEBUG */
            hasval = 1;
        }
        if (hasval) {
            rc = BENV_HwdescGetDescFromDebug(comm, parms->nnobj, parms->nobjs,
                            &hwcnew);
        }
    }
    if (!hwcnew && parms->policy && (flags & BENV_HWDESC_USE_POLICY)) {
        int np, rank;
        MPI_Comm_size(comm, &np);
        MPI_Comm_rank(comm, &rank);
        if (parms->nobjs[1] < 1) parms->nobjs[1] = 1; /* TEMP FOR DEBUGGING */
	    CDBGV(GETDESC,BASIC,"Check for hw by policy %s with objs (%d,%d)\n", parms->policy, parms->nobjs[0], parms->nobjs[1]);
        rc = BENV_HwdescGetDescFromPolicy(comm, parms->policy, np, rank,
                        parms->nnobj, parms->nobjs, &hwcnew);
    }
    if (!hwcnew && (flags & BENV_HWDESC_USE_MPI4)) {
        CDBG(GETDESC,BASIC,"Try to get hw from MPI");
        rc = BENV_HwdescGetDescFromMPI(comm, &hwcnew);
    }
    if (!hwcnew && (flags & BENV_HWDESC_USE_NODENAME)) {
	/* Unimplemented */
    }
    if (!hwcnew) {
	/* Query: What to do here? */
    }

    CDBG(GETDESC,BASIC,"Return from GetDescGeneral");
    *hwc = hwcnew;
    return rc;
}

/* Open MPI at this writing hasn't implemented MPI_COMM_TYPE_HW_UNGUIDED, but
   does have predefined splittypes that make it possible to emulate UNGUIDED.
   This also allows a fallback to MPI_COMM_TYPE_SHARED.
 */
/* This is the method used. It is set on first call to
   MPIX_Comm_split_unguided */
static char *mpix_comm_split_unguided_method=0;

int MPIX_Comm_split_unguided(MPI_Comm comm, int nrank, const char **desc,
			     MPI_Comm *newcomm)
{
#if MPI_VERSION > 3 || defined(HAS_MPI_COMM_TYPE_HW_UNGUIDED)
    MPI_Info hwinfo;
    MPI_Info_create(&hwinfo);

    CDBG(GETDESC,DETAIL,"Running split_type with HW_UNGUIDED");
    MPI_Comm_split_type(comm, MPI_COMM_TYPE_HW_UNGUIDED,
			nrank,/* Keep same process ordering as parent */
			hwinfo, newcomm);
    if (*newcomm != MPI_COMM_NULL) {
	*desc = getInfoString(hwinfo, "mpi_hw_resource_type");
	CDBGV(GETDESC,DETAIL,"Returned communicator for %s\n", *desc);
	if (!mpix_comm_split_unguided_method)
	    mpix_comm_split_unguided_method =
		strdup("Comm split with HW_UNGUIDED");
    }
    else {
	CDBG(GETDESC,DETAIL,"Returned null communicator for hw_unguided split");
	*desc = 0;
    }
    MPI_Info_free(&hwinfo);
#elif defined(HAS_OMPI_HWSPLITTYPES)
    int nsplittypes = 4, curtype=0;
    static int splittypes[4] = { OMPI_COMM_TYPE_NODE, OMPI_COMM_TYPE_SOCKET,
				 OMPI_COMM_TYPE_NUMA, OMPI_COMM_TYPE_CORE };
    static const char *splitname[4] = { "Node", "Socket", "NUMA", "Core" };
    MPI_Info hwinfo;

    CDBG(GETDESC,DETAIL,"Starting MPIX_Comm_split_unguided with OMPI_HWSPLITTYPES code");
    *newcomm = MPI_COMM_NULL; /* Set default (no split found) */
    MPI_Info_create(&hwinfo);
    while (curtype < nsplittypes) {
	MPI_Comm ncomm;
	CDBGV(GETDESC,DETAIL,"Trying to split with type %s (%d)\n", splitname[curtype],
	     curtype);
	MPI_Comm_split_type(comm,
			    splittypes[curtype],
			    nrank,/* Keep same process ordering as parent */
			    hwinfo, &ncomm);
	/* For next round, move on to the next split type */
	curtype++;
	/* Ensure that any output communicator is part of a strict
	   hierarchy */
	if (ncomm != MPI_COMM_NULL) {
	    int nsize, osize;
	    CDBG(GETDESC,DETAIL,"Split produced new communicator");
	    MPI_Comm_size(ncomm, &nsize);
	    MPI_Comm_size(comm, &osize);
	    if (nsize < osize) {
		/* Found a strict subset communicator */
		CDBGV(GETDESC,DETAIL,"Found split comm of size %d\n", nsize);
		*newcomm = ncomm;
		break;
	    }
	    /* Ignore this split comm */
	    CDBGV(GETDESC,DETAIL,"New comm is not subset (%d in %d)\n", nsize, osize);
	    MPI_Comm_free(&ncomm);
	}
    }
    if (*newcomm != MPI_COMM_NULL) {
	char *value;
	CDBG(GETDESC,DETAIL,"Get resource string");
	value =	getInfoString(hwinfo, "mpi_hw_resource_type");
	if (value) {
	    *desc = value;
	    CDBGV(GETDESC,BASIC,"Resource string is %s\n", value);
	}
	else
	    /* Use the default */
	    *desc = strdup(splitname[curtype-1]);
    }
    MPI_Info_free(&hwinfo);
    if (!mpix_comm_split_unguided_method)
	mpix_comm_split_unguided_method = strdup("Comm split with OpenMPI split types");
#elif defined(HAS_MPI_COMM_TYPE_SHARED)
    /* We can do type shared for node, and that's it */
    MPI_Comm ncomm;

    CDBG(GETDESC,DETAIL,"Running split_type with SHARED\n");
    MPI_Comm_split_type(comm, MPI_COMM_TYPE_SHARED, nrank,
			MPI_INFO_NULL, &ncomm);
    /* Check that ncomm is smaller than comm. If not, return MPI_COMM_NULL. */
    if (ncomm != MPI_COMM_NULL) {
	int nsize, osize;
	MPI_Comm_size(ncomm, &nsize);
	MPI_Comm_size(comm, &osize);
	if (nsize == osize) {
	    MPI_Comm_free(&ncomm);
	    *newcomm = MPI_COMM_NULL;
	    return MPI_SUCCESS;
	}
    }
    else {
	*newcomm = MPI_COMM_NULL;
	return MPI_SUCCESS;
    }
    /* Found a strict subset communicator */
    /* We use node here because this is a common result and this matches
       expectations for other codes */
    *desc    = strdup("Node");
    *newcomm = ncomm;
    if (!mpix_comm_split_unguided_method)
	mpix_comm_split_unguided_method = strdup("Comm split with SHARED");
#else
    /* Failure */
    *newcomm = MPI_COMM_NULL;
    if (!mpix_comm_split_unguided_method)
	mpix_comm_split_unguided_method = strdup("No mpix split type possible");

#endif /* MPI_VERSION and HW split types */
    return MPI_SUCCESS;
}

/* method is a string that indicates how the split was created.
 Need a better solution, as this is not threadsafe */
const char *MPIX_Comm_split_method(void)
{
    return mpix_comm_split_unguided_method;
}

/* Was BENV_HwdescPrintArray */
/*@
 BENV_HwdescPrintCtxLocal - Print the elements of an hwdescCtx_t

Input parameters:
+ fp - File pointer for output
. hwc - hwdescCtx_t pointer
- prefix - String to prefix each output line

Notes:
This is a local routine. Different processes should output to separate files.
If 'stdout' or 'stderr' is used as the file pointer, output may be lost or
interleaved. It is better to send output to a separate file for each process,
or ensure output is serialized to a single file (and due to buffering in
parallel runtime systems, this can be hard to accomplish for 'stdout' or
'stderr').
 @*/
int BENV_HwdescPrintCtxLocal(FILE *fp, hwdescCtx_t *hwc, const char *prefix)
{
    hwdesc_t *hw = hwc->hw;
    int hwdepth = hwc->hwlevel;

    for (int i=0; i<hwdepth; i++) {
	int lsize, lrank;
	if (hw[i].comm != MPI_COMM_NULL) {
	    MPI_Comm_rank(hw[i].comm, &lrank);
	    MPI_Comm_size(hw[i].comm, &lsize);
	}
	else {
	    lrank = -1;
	    lsize = 0;
	}
	if (lrank >= 0) {
	    fprintf(fp, "%s: [%d] comm(r=%d,size=%d): %s\n",
		    prefix, i, lrank, lsize, hw[i].descstr);
	}
	if (hw[i].nDistinct > 0) {
	    fprintf(fp, "%s: nleaders = %d, idx=%d, parent r=",
		    prefix, hw[i].nDistinct, hw[i].idx);
	    if (hw[i].leaders) {
		BENV_PrintIntList(fp, hw[i].nDistinct, hw[i].leaders, 1);
	    }
	    else {
		fputs("(none)\n", fp);
	    }
	}
    }
    fflush(fp);
    return 0;
}

/*@
 BENV_HwdescPrintAll - Generate a printed description of the hwdest_t
  description of the system

Input Parameters:
+ fp - FILE pointer for output
. pcomm - Communicator for all processes. Call is collective over pcomm.
  This is the parent of the communicator for 'hw[0]'. If this is
  'MPI_COMM_WORLD', this should be 'MPI_COMM_NULL'
. hwc - HwdescCtx_t from 'BENV_HwdescGetDescFromMPI' or similar
- depth - Used to control indentation of output. Use '0' unless a different
 indentation is desired

Notes:
This is a collective call over 'pcomm'. However, only the process with
rank 0 in 'pcomm' performs output. The implementation of this routine
recursively calls itself to output information about each level in 'hw'.
The 'depth' parameter is used to ensure that the output indents each level
with respect to the previous level.
  @*/
int BENV_HwdescPrintAll(FILE *fp, MPI_Comm pcomm, hwdescCtx_t *hwc,
			int depth)
{
    static const char *sblock = 0;

    CDBGV(PRINTHW,BASIC,"HwdescPrintAll(%d): Enter hwdepth=%d\n", depth, hwc->hwlevel);
    sblock = hwdescToStr(pcomm, hwc->hw, hwc->hwlevel, depth);
    if (sblock) {
	fputs(sblock, fp);
	free((void *)sblock);
	/* Only print source if there as something to print */
	if (hwc->source) {
	    fprintf(fp, "%s\n", hwc->source);
	}
	fflush(fp);
    }
    CDBGV(PRINTHW,BASIC,"HwdescPrintAll(%d): return\n", depth);
    return 0;
}

/* ------------------------------------------------------------------------ */
/* Check to see if name is "node" (case-independent). Return true or false */
static int descIsNode(const char *name)
{
    char *desclower = strdup(name);
    char *p;
    int rc;

    if (!desclower) {
	BENVi_MallocErr("node name", strlen(name), "descIsNode");
    }

    p = desclower;
    while (*p) {
	*p = tolower(*p);
	p++;
    }
    rc = (strcmp(desclower, "node") == 0);
    free(desclower);
    return rc;
}

/* Get the name of the node and postpend it to desc. This is a loca routine */
static const char *getNodeName(const char *desc, MPI_Comm comm)
{
    char nodename[MPI_MAX_PROCESSOR_NAME+1];
    const char *nname;
    int rlen, slen;

    MPI_Get_processor_name(nodename, &rlen);
    slen = rlen + 1 + strlen(desc) + 1;
    nname = (const char *)malloc(slen);
    if (!nname) {
	BENVi_MallocErr("node name", slen, "char");
    }
    snprintf((char *)nname, slen, "%s:%s", desc, nodename);

    return nname;
}

/* Only process with rank==0 in comm returns a string */
static const char *getSiblingRankList(int depth, const char *descstr,
				      MPI_Comm comm)
{
    int range[3], rank, size, *hwranks=0, wrank;
    const char *sblock=0, *rmsg;

    CDBGV(PRINTHW,DETAIL,"getSiblingRankList(%d) entry with %s\n", depth, descstr);
    MPI_Comm_rank(comm, &rank);
    if (rank == 0) {
	MPI_Comm_size(comm, &size);
	hwranks = (int *)malloc(size * sizeof(int));
	if (!hwranks) {
	    BENVi_MallocErr("sibling rank list", size, "int");
	    return 0;
	}
    }

    /* Compress the representation of a collection of communicators,
       all of size one.*/
    MPI_Comm_rank(MPI_COMM_WORLD, &wrank);
    MPI_Gather(&wrank, 1, MPI_INT, hwranks, 1, MPI_INT, 0, comm);
    if (rank == 0) {
	if (compressListToRange(size, hwranks, range) == 0) {
	    rmsg = hwdescrange(depth, range, descstr);
	}
	else {
	    rmsg = hwdesclist(depth, size, hwranks, descstr);
	}
	sblock = BENV_StringConcatFree(sblock, rmsg);
	free(hwranks);
    }
    CDBGV(PRINTHW,DETAIL,"getSiblingRankList(%d) returning %s\n", depth, sblock);
    return sblock;
}

/* ------------------------------------------------------------------------ */

/* FIXME: Separate into determine nDistinct/idx and setup leaders/allsizeone */
/* This is an internal routine, available to other parts of baseenv, which
   fills in a single hwdesc_t entry with information about the split of
   the parent communicator pcomm into disjoint comms, of which this process
   is an element of comm. The call is collective over pcomm.
   It sets the elements:
     nDistinct - number of distinct comm
     leaders   - Array of ranks in pcomm of the leaders (rank 0 in comm)
                 of the communicators comm (that resulted from a split of
		 pcomm)
     allsizeone - True if all comm are of size one.
*/
int BENVi_FindLeadersInSplit(MPI_Comm pcomm, MPI_Comm comm, hwdesc_t *hw)
{
    int *allleaders, *leaders, p_size, p_rank, is_lead, lrank, idx;

    MPI_Comm_rank(comm, &lrank);
    CDBG(GETDESC,ALL,"find leaders");
    is_lead = lrank == 0;
    MPI_Allreduce(&is_lead, &hw->nDistinct, 1, MPI_INT,
		  MPI_SUM, pcomm);
    CDBGV(GETDESC,ALL,"Number of distinct comms is %d\n", hw->nDistinct);

    /* Gather up the rank in the parent of the leaders of the
       communicators at this level. Algorithm is a simple
       brute-force approach - gather ranks for *all* processes
       at this level (array size of the parent comm) and look for
       ranks >= 0 (use -1 if a process is not a leader on this
       level) */
    MPI_Comm_size(pcomm, &p_size);
    allleaders = (int *)malloc(p_size * sizeof(int));
    if (!allleaders) {
	BENVi_MallocErr("find leaders in split", p_size, "int");
	MPI_Abort(MPI_COMM_WORLD, 1);
    }
    if (is_lead)
	MPI_Comm_rank(pcomm, &p_rank);
    else
	p_rank = -1;
    CDBG(GETDESC,ALL,"Gather ranks of leaders in parent");
    MPI_Gather(&p_rank, 1, MPI_INT, allleaders, 1, MPI_INT, 0, pcomm);

    /* On the root, compress this to remove the -1, then broadcast
       to the rest of the processes */
    CDBG(GETDESC,ALL,"Bcast leaders");
    leaders = (int *)malloc(hw->nDistinct * sizeof(int));
    if (!leaders) {
	BENVi_MallocErr("find leaders in split", hw->nDistinct, "int");
	MPI_Abort(MPI_COMM_WORLD, 0);
    }
    /* See above - if we did not already get the rank in parent of this
       process, get it now. */
    if (p_rank < 0)
	MPI_Comm_rank(pcomm, &p_rank);

    /* Only the rank=0 process in the parent has the gather results.
       Condense the information into just the ranks of the
       process leaders */
    if (p_rank == 0) {
	int j = 0;
	for (int i=0; i<p_size; i++) {
	    if (allleaders[i] >= 0) {
		if (j >= hw->nDistinct) {
		    fprintf(stderr,
		    "Found too many leaders at index %d; expected only %d\n",
			    i, hw->nDistinct);
		    fflush(stderr);
		}
		leaders[j++] = allleaders[i];
	    }
	}
    }
    CDBGV(GETDESC,ALL,"Bcast the leaders array of size %d\n",
	 hw->nDistinct);
    MPI_Bcast(leaders, hw->nDistinct, MPI_INT, 0, pcomm);
    hw->leaders = leaders;
    CDBG(GETDESC,ALL,"Bcast leaders complete; find my idx");
    if (lrank == 0) {
	/* Find my parent rank in leaders */
	for (idx=0; idx<hw->nDistinct; idx++)
	    if (leaders[idx] == p_rank) break;
	/* Sanity check */
	if (idx == hw->nDistinct) {
	    fprintf(stderr, "PANIC: Did not find leader\n");
	    MPI_Abort(comm, 1);
	    return 1;
	}
    }
    CDBGV(GETDESC,ALL,"Bcast my idx %d to others in my comm\n", idx);
    MPI_Bcast(&idx, 1, MPI_INT, 0, comm);
    hw->idx = idx;

    /* If there are as many comms as processes in the parent,
       they all have to be of size one.
       Note that "allsizeone" ALSO requires that these are leaves.
       This cannot be determined yet, so there must be a final update
       pass over the hw array */
    if (hw->nDistinct == p_size) {
	hw->allsizeone = 1;
    }
    else
	hw->allsizeone = 0;

    return 0;
}


/* See src/hwinfo/hwinfo.c for a use of this routine */
/*@
 BENV_HwdescGetCoordTuple - Given an HW desc, return a coordinate tuple
 for this process.

Input Parameters:
+ comm - Communicator of processes. Should be the same as used to create hw
. hwc   - HW description
- maxlevel - size of coords and sizes; the maximum number of elements
 in the output tuples coords and sizes

Output Parameters:
+ coords - Coordinate of this process at each level
. sizes  - Size of this level (e.g., coordinates range from 0 to
- nlevels - Number of levels, i.e., number of elements in the tuple
 size-1)

Notes:
 This routine is collective over 'comm'

 OPTION: could optionally provide pointers to names at each level.

 The most likely use is with 'comm == hw[0].comm == MPI_COMM_WORLD'.
  @*/
int BENV_HwdescGetCoordTuple(MPI_Comm comm, hwdescCtx_t *hwc, int maxlevel,
			     int coords[], int sizes[], int *nlevels)
{
    int i, lsize,
is, nl;
    hwdesc_t *hw = hwc->hw;
    int hwdepth = hwc->hwlevel;

    BENV_HwdescFindCommonLevel(comm, hwc, maxlevel, nlevels);
#if 0
    /* First, check for consistency in hw. Determine the maximum depth
       at which the values are consistent */
    d = hwdepth;
    if (d > maxlevel) d = maxlevel;

    /* Determine the level to which the HW decomp is consistent (same
     * name, same # of processes) */
    /* TODO: Make this a separate routine since this is a general need */
    for (i=0; i<d; i++) {
	int csame[2], flag;
	MPI_Comm_size(hw[i].comm, &lsize);
	csame[0] = lsize;
	csame[1] = -lsize;
	MPI_Allreduce(MPI_IN_PLACE, csame, 2, MPI_INT, MPI_MAX, comm);
	if (csame[0] != -csame[1]) {
	    /* Objects on this level aren't the same size for everyone */
	    *nlevels = i;
	    break;
	}
	/* Are the objects the same type (name)? */
	BENV_StringCheckSame(comm, hw[i].descstr, &flag);
	if (!flag) {
	    /* Objects on this level don't have the same name */
	    *nlevels = i;
	    break;
	}
    }
    if (i == d) *nlevels = d;
#endif
    /* Skip the top level if there is only a single communicator at this
       level */
    is = 0;
    nl = *nlevels;
    if (hw[0].nDistinct == 1) {
	is = 1;
	nl = nl - 1;
    }
    for (i=0; i<nl; i++) {
	coords[i] = hw[i+is].idx;
	sizes[i]  = hw[i+is].nDistinct;
    }
    /* if the bottom communicator has size > 1, add another coordinate */
    MPI_Comm_size(hw[nl-1+is].comm, &lsize);
    if (lsize > 1 && nl < maxlevel) {
	sizes[nl] = lsize;
	MPI_Comm_rank(hw[nl-1+is].comm, &coords[nl]);
	nl++;
    }
    *nlevels = nl;
    /* Another options is to also return a char * array of the descriptions */
    return 0;
}

/* TODO: given a coordinate tuple from an hwdesc, return the rank in the
   communicator that created the hwdesc.
   A brute force approach is to collect a tuple of (rankincomm, (coords))
   from all processes, then store in order. This is not scalable, but
   only requires modest space in most cases, and the memory used can be
   freed when no longer needed.

   A more sophisticated approach would be to try to compress the information
   assuming regularity in the assignement of processes.  For example,
   some common assignment approaches could be checked; a few Allreduces
   would indicate if the formula was corrext.

   An alternative is to use MPI RMA for a distributed table. For example,
   have each process host the mapping for one value, using an agreed
   function to map the coords to a hostrank, which would be initialized with
   the rank-in-communicator.  A backup (if RMA is poorly implemented)
   is to use a simple client/server approach and make the determination
   of ranks a collective operation. This will meet many applications
   of node-aware programming.

   Of course, an alternate approach is to decide on a mapping and then
   create a communicator that uses that mapping of rank from coords, moving
   the implementation issue to the MPI implementation.
 */

/* If we really go down this route, need to implement block round robin */
/* was nodefirst */
/* The real question is: do we need this? */

/* Used in hwinfo, but it isn't clear the value */
/*@ BENV_HwdescNodefirst - convert hwdesc coordinates to a rank

Input Parameters:
+ nl - Number of value (levels) in the coordinates
. coords - HW corrdinates given as 'nl' values
. sizes - Values in 'coords'[i] are between 0 and 'sizes[i]-1'
- order - Order of coordinates. Currently ignored, but could change the order

Return value:
The rank of this process with respect to the hw coordinates
  @*/
int BENV_HwdescNodefirst(int nl, const int coords[], const int sizes[],
			 int order)
{
    int i, r = 0;
    for (i=0; i<nl; i++) {
	r = r*sizes[i] + coords[i];
    }
    return r;
}

#if 0
/* was rr */
/* Round Robin only in the sense that matches that enumeration. */
int BENV_HwdescRoundRobin(int nl, const int coords[], const int sizes[],
			  int order)
{
    int i, r = 0;
    for (i=nl-1; i>=0; i--) {
	r = r*sizes[i] + coords[i];
    }
    return r;
}

#endif
#if 0
/*@ BENV_HwdescPrintCtx - Print an Hwdesc context

Input Parameters:
+ fp - file point for output
- hwc - Hwdesc context (created with 'BENV_HwdescGetCtx')

Prints the hwdesc contained in the Hwdesc context. This routine is collective
over all of the processes in the Hwdesc context (typically 'MPI_COMM_WORLD').

.seealso:
BENV_HwdescPrintAll
  @*/
int BENV_HwdescPrintCtx(FILE *fp, hwdescCtx_t *hwc)
{
    int rc;
    rc = BENV_HwdescPrintAll(fp, MPI_COMM_NULL, hwc, 0);
    return rc;
}
#endif

/*@ BENV_HwdescFreeCtx - Frees an hwdesc context

Input Parameter:
. hwc - Hwdesc context created by 'BENV_HwdescGetDescFromXXx'
  @*/
int BENV_HwdescFreeCtx(hwdescCtx_t *hwc)
{
    /* TODO: Need to free the communicators etc. in the hwdesc_t */
    free(hwc->hw);
    free(hwc);
    return 0;
}

/* Convenience routines to simplify adding hw information to program
   output */

/*@ BENV_HwdescPrintInfo - Print information about the hardware on which
 the parallel program is running to the named file

Input Parameters:
+ mapname - file name for output
- hwc - Hwdesc context (created with 'BENV_HwdescGetCtx'). May be null
 (see below)

Notes:
If 'hwc' is null, then this routine will create a context internally
using 'BENV_HwdescGetDescGeneral' over 'MPI_COMM_WORLD', print it out, and free
the created context.

.seealso:
BENV_HwdescPrintAll
  @*/
int BENV_HwdescPrintInfo(const char *mapname, hwdescCtx_t *hwc)
{
    FILE *fm = 0;
    int freehw = 0;

    CDBGV(PRINTHW,DETAIL,"In HwdescPrintInfo, with mapname %s\n", mapname ? mapname : "NULL");
    if (mapname) {
	fm = fopen(mapname, "w");
    }
    else return 1;
    if (!fm) return 1;
    if (!hwc) {
	/* Note that without sval and vals, some options aren't available */
	BENV_HwdescGetDescGeneral(MPI_COMM_WORLD, BENV_HWDESC_USE_ALL, 0,
				  &hwc);
	freehw = 1;
	CDBGV(PRINTHW,DETAIL,"In HwdescPrintInfo, created hw context %p\n", hwc);
    }
    CDBG(PRINTHW,BASIC,"Output Hwdesc map");
    BENV_HwdescPrintAll(fm, hwc->hw[0].comm, hwc, 0);
    fclose(fm);
    if (freehw) {
	BENV_HwdescFreeCtx(hwc);
    }
    return 0;
}

/* ------------------------------------------------------------------------ */
/* Argument processing for hwdesc */
/* Argument names. May be modified */
static const char *arg_pm = "-pm";
static const char *arg_no_pm = "-no-pm";
static const char *arg_pname = "-pname";
static const char *arg_policy = "-schedpolicy";
static const char *arg_nobjs[3] = {"-numnodes", "-numsocks", "-numnumas" };

static const char *default_policy_env = "BENV_HWDESC_SCHED_POLICY";

/*@ BENV_HwdescArg - Process command line arguments for HW description routines

Input Parameters:
+ argc - Argument count
. argv - Argument vector
- prefix - Arguments have this prefix; may be null. See below

Input/output Parameter:
+ argcnt - pointer to the index of the current argument. Will be updated
 if an hwdesc parameter is found by the number of values read, not counting
 the argument itself.
- parms - pointer to an 'hwdescParms_t' object that is updated based on any
  arguments found.

Return value:
Returns 1 if an argument was found, 0 if not, and -1 on an error in the
argument.

@*/
int BENV_HwdescArg(int argc, char **argv, int *argcnt, const char *prefix,
		   hwdescParms_t *parms)
{
    int rc;

    rc = BENV_HwdescArgCore(argc, argv, argcnt, prefix, &parms->printMap,
			    &parms->mapname);
    if (rc) return rc;
    rc = BENV_HwdescArgPolicy(argc, argv, argcnt, prefix,
			      default_policy_env, &parms->policy);
    if (rc) return rc;
    rc = BENV_HwdescArgDebugDecomp(argc, argv, argcnt, prefix,
				   &parms->nnobj, parms->nobjs,
				   &parms->forcedebug);
    if (rc) return rc;
    rc = BENV_HwdescArgDebug(argc, argv, argcnt, prefix);

    return rc;
}

/*@ BENV_HwdescArgCore - Process the core command line arguments for Hwdesc

Input Parameters:
+ argc - Argument count
. argv - Argument vector
- prefix - Arguments have this prefix; may be null. See below

Input/output Parameters:
+ argcnt - pointer to the index of the current argument. Will be updated
 if an hwdesc parameter is found by the number of values read, not counting
 the argument itself.
. printMap - Flag indicating if the process map should be output
- mapname - Allocated string containing the name of a file for the process map

Return value:
Returns 1 if an argument was found, 0 if not, and -1 on an error in the
argument.

Notes:
The parameter names may be modified with 'BENV_HwdescArgConfig'. If 'prefix'
is not null, then arguments `must` have the prefix in their name. E.g., if
prefix is '-hw' and the default name are used, then the value argument names
are '-hw-pm', '-hw-no-pm', and '-hw-pname'.

See also:
BENV_HwdescArg
  @*/
int BENV_HwdescArgCore(int argc, char **argv, int *argcnt, const char *prefix,
		       int *printMap, const char **mapname)
{
    int i = *argcnt, rc=0;
    char *ap = argv[i];

    /* If prefix defined, check and skip over it if found */
    if (prefix) {
	const char *p=prefix;
	while (*ap && *p && *ap == *p) {
	    ap++; p++;
	}
	/* if we did not reach the end of prefix, we're done */
	if (*p) return 0;
    }

    if (strcmp(ap, arg_pm) == 0) {
	*printMap = 1;
	rc = 1;
    }
    else if (strcmp(ap, arg_no_pm) == 0) {
	*printMap = 0;
	rc = 1;
    }
    else if (strcmp(ap, arg_pname) == 0) {
	i++;
	if (i < argc) {
	    *mapname =  strdup(argv[i]);
	    rc = 1;
	}
	else {
	    fprintf(stderr, "%s%s missing value\n", prefix ? prefix : "",
		    arg_pname);
	    fflush(stderr);
	    return -1;
	}
    }
    *argcnt = i;
    return rc;
}


/*@ BENV_HwdescArgPrintUsage - Print usage information for hwdesc command line
 arguments

Input Parameter:
. fp - File pointer for output
@*/
void BENV_HwdescArgPrintUsage(FILE *fp, const char *prefix)
{
    const char *p;
    if (prefix) p = prefix;
    else        p = "";
    fprintf(fp, "\
 %s%s - Print the process map\n\
 %s%s - Do not print process map\n\
 %s%s fname - Print the process map to file fname\n", p, arg_pm, p, arg_no_pm,
	    p, arg_pname);
    fprintf(fp, "\
 %s%s string - Use string as the scheduling policy\n", p, arg_policy);
    fprintf(fp, "\
 %s%s n - Number of nodes is n\n\
 %s%s n - Number of sockets on a node is n\n\
 %s%s n - Number of NUMA regions per socket is n\n", p, arg_nobjs[0],
	    p, arg_nobjs[1], p, arg_nobjs[2]);
    fflush(fp);
}

/*@
  BENV_HwdescArgConfig - Configure argument names for Hwdesc

Input Parameters:
+ arg - String matching defined names. See below
- newname - String with replacement argument name

Notes:
The known argument names are
.vb
   pm    - process map; default is "-pm"
   no_pm - no process map; default is "-no-pm"
   pname - process map file name; define is "-pname"
   policy - scheduler policy
   numnodes - For debugging, number of nodes
   numsocks - For debugging, number of sockets per node
   numnumas - For debugging, number of numa regions per socket
.ve
  Because scheduler policy and debug options are not always desired,
  these use a separate set of routines to process the arguments.
  @*/
int BENV_HwdescArgConfig(const char *arg, const char *newname)
{
    int rc = 0;
    if (strcmp(arg, "pm") == 0) {
	arg_pm    = strdup(newname);
    }
    else if (strcmp(arg, "no_pm") == 0) {
	arg_no_pm = strdup(newname);
    }
    else if (strcmp(arg, "pname") == 0) {
	arg_pname = strdup(newname);
    }
    else if (strcmp(arg, "schedpolicy") == 0) {
	arg_policy = strdup(newname);
    }
    else if (strcmp(arg, "numnodes") == 0) {
	arg_nobjs[0] = strdup(newname);
    }
    else if (strcmp(arg, "numsocks") == 0) {
	arg_nobjs[1] = strdup(newname);
    }
    else if (strcmp(arg, "numnumas") == 0) {
	arg_nobjs[2] = strdup(newname);
    }
    else {
	rc = 1;
    }
    return rc;
}

/* Standard way to access scheduler policy string */

/*@ BENV_HwdescArgPolicy - Get the scheduler policy from argument or environment variable

Input Parameters:
+ argc - Argument count
. argv - Argument vector
- prefix - Arguments have this prefix; may be null. See below

Input/output Parameters:
+ argcnt - pointer to the index of the current argument. Will be updated
 if an hwdesc parameter is found by the number of values read, not counting
 the argument itself.
- policy - Pointer to policy string, if available.  Allocated with 'malloc'.
 Unchanged if no policy available. It shoiuld be initialized as null.

Return Values:
Returns 1 if an argument was found, 0 if not, and -1 on an error in the
argument.

Notes:
The parameter names may be modified with 'BENV_HwdescArgConfig'. If 'prefix'
is not null, then arguments `must` have the prefix in their name. E.g., if
prefix is '-hw' and the default name are used, then the valid argument name
is '-hw-schedpolicy'.
 @*/
int BENV_HwdescArgPolicy(int argc, char **argv, int *argcnt,
			 const char *prefix, const char *envstr,
			 const char **policy)
{
    int i = *argcnt, rc=0;
    char *ap = argv[i];

    /* If prefix defined, check and skip over it if found */
    if (prefix) {
	const char *p=prefix;
	while (*ap && *p && *ap == *p) {
	    ap++; p++;
	}
	/* if we did not reach the end of prefix, we're done */
	if (*p) return 0;
    }

    if (strcmp(ap, arg_policy) == 0) {
	i++;
	if (i < argc) {
	    *policy =  strdup(argv[i]);
	    CDBGV(GETDESC,ALL,"Found schedpolicy = %s\n", *policy);
	    rc = 1;
	}
	else {
	    fprintf(stderr, "%s%s missing value\n", prefix ? prefix : "",
		    arg_policy);
	    fflush(stderr);
	    return -1;
	}
    }
    *argcnt = i;

    if (!*policy && envstr) {
	/* See if there is an environment value */
	const char *envval = getenv(envstr);
	if (envval) *policy = strdup(envval);
    }

    return rc;

}

/*@ BENV_HwdescArgDebugDecomp - Get arguments for debugging hwdesc usage

Input Parameters:
+ argc - Argument count
. argv - Argument vector
- prefix - Arguments have this prefix; may be null. See below

Input/output Parameters:
+ argcnt - pointer to the index of the current argument. Will be updated
 if an hwdesc parameter is found by the number of values read, not counting
 the argument itself.
. nnobj - Number of valid entries in nobjs
- nobjs - Array of number of objects, for nodes, sockets, and numa regions.
 Values not specified by an argument are unchaged. Should be initialized to
 all ones before the first call.


Output Parameters:
- forcedebug - True if 'BENV_HwdescGetDescGeneral' should use the 'nobjs'
 values rather than trying to determine the hardward configuration.

Return Values:
Returns 1 if an argument was found, 0 if not, and -1 on an error in the
argument.

Notes:
The parameter names may be modified with 'BENV_HwdescArgConfig'. If 'prefix'
is not null, then arguments `must` have the prefix in their name. E.g., if
prefix is '-hw' and the default name are used, then the valid argument name
is '-hw-numnodes'.
 @*/
int BENV_HwdescArgDebugDecomp(int argc, char **argv, int *argcnt,
			      const char *prefix,
			      int *nnobj, int nobjs[], int *forcedebug)
{
    int i = *argcnt, rc=0;
    char *ap = argv[i];

    /* If prefix defined, check and skip over it if found */
    if (prefix) {
	const char *p=prefix;
	while (*ap && *p && *ap == *p) {
	    ap++; p++;
	}
	/* if we did not reach the end of prefix, we're done */
	if (*p) return 0;
    }

    for (int j=0; j<3; j++) {
	if (strcmp(ap, arg_nobjs[j]) == 0) {
	    i++;
	    if (i < argc) {
		nobjs[j] =  atoi(argv[i]);
		*nnobj = j+1; /* FIXME: Only if > input value? */
		rc = 1;
		break;
	    }
	    else {
		fprintf(stderr, "%s%s missing value\n", prefix ? prefix : "",
			arg_nobjs[j]);
		fflush(stderr);
		rc = -1;
	    }
	}
	else if (strcmp(ap, "-forcedebug") == 0) {
	    *forcedebug = 1;
	    rc = 1;
	}
    }

    *argcnt = i;

    return rc;
}

/*@ BENV_HwdescArgDebug - Look for debug options for hwdesc routines

Input Parameters:
+ argc - Argument count
. argv - Argument vector
- prefix - Arguments have this prefix; may be null. See below

Input/Output Parameter:
. argcnt - pointer to the index of the current argument. Will be updated
 if an hwdesc parameter is found by the number of values read, not counting
 the argument itself.

Return Value:
Returns 1 if a know arghument value is found, zero otherwise.

Notes:
Recognizes two debug classes - 'getdesc' and 'printhw'. Recognizes
'-debugclass' as the argument name. Currently, the prefix is ignored.
The class may be followed with ':b', ':d', or ':a' for basic, detail, or all
debug information respectively.

See also:
BENV_DebugArgClass, BENV_DebugArgRank
  @*/
int BENV_HwdescArgDebug(int argc, char **argv, int *argcnt,
			const char *prefix)
{
    int rc=0;
    static const char *classes[] = { "getdesc", "printhw" };
    static int *classval[] = { &cvar_benv_GETDESC_verbose,
			       &cvar_benv_PRINTHW_verbose };

    /* FIXME: Ignore prefix or allow but not require? */
    rc = BENV_DebugArgClass(argc, argv, argcnt, 2, classes, classval);
    if (rc == 0) {
	rc = BENV_DebugArgRank(argc, argv, argcnt);
    }

    return rc;
}

/* ------------------------------------------------------------------------ */
/* Routines to initialize an hwdescParms_t, including from the environment */
/*@ BENV_HwdescParmInit - Initialize an 'hwdescParms_t' structure

Output Parameter:
. hwparm - Initialized 'hwdescParms_t' structure

Notes:
Returns 0 on success. Does `not` use values from the environment to initialize
the structure.

See also:
BENV_HwdescParmInitFromEnv
@*/
int BENV_HwdescParmInit(hwdescParms_t *hwparm)
{
    hwparm->policy     = 0;
    hwparm->printMap   = 0;
    hwparm->mapname    = 0;
    hwparm->forcedebug = 0;
    for (int i=0; i<3; i++) hwparm->nobjs[i] = 1;
    return 0;
}

/*@ BENV_HwdescParmInitFromEnv - Initialize and hwdescParms_t from the environment

Input Parameter:
. envbase - Environment base name. Currently ignored

Output Parameter:
. hwparm - Initialized 'hwdescParms_t'

Notes:
This routine currectly uses and cvar values for the number of objects; see
'BENV_HwdescCvarInit'. That routine is called to ensure that the cvars used
have been initialized.  It also looks at these environment variables:

. BENV_HWDESC_SCHEDULER_POLICY - Scheduler policy string, e.g., "B:C"

Other values are set to defaults. Returns 0 on success.
 @*/
int BENV_HwdescParmInitFromEnv(hwdescParms_t *hwparm, const char *envbase)
{
    int np;
    const char *envstr;

    /* Fixme: if envbase is not null, use that instead of the cvars */
    BENV_HwdescCvarInit();
    MPI_Comm_size(MPI_COMM_WORLD, &np);
    if (cvar_hwdesc_ppn > 0)
	hwparm->nobjs[0] = np / cvar_hwdesc_ppn;
    else
	hwparm->nobjs[0] = np; /* 1 process per node */
    hwparm->nobjs[1] = cvar_hwdesc_spn;
    hwparm->nobjs[2] = cvar_hwdesc_numaps;

    envstr = getenv("BENV_HWDESC_SCHEDULER_POLICY");
    if (envstr)
	hwparm->policy = strdup(envstr);
    else
	hwparm->policy = 0;
    hwparm->printMap = 0;
    hwparm->mapname = 0;

    return 0;
}

/*@ BENV_HwdescParmSetFromCvar - Set relevant fields in a parms structure from cvars

Output Parameter:
. hwparms - HW Parms structure to set

Notes:
If any of the cvars 'cvar_hwdesc_ppn', 'cvar_hwdesc_spn', or
 'cvar_hwdesc_numaps' are greater than zero, use these to set the 'nobjs'
 array in 'hwparms'
@*/
int BENV_HwdescParmSetFromCvar(hwdescParms_t *hwparms)
{
    if (cvar_hwdesc_ppn > 0) {
	int np;
	MPI_Comm_size(MPI_COMM_WORLD, &np);
	hwparms->nobjs[0] = np / cvar_hwdesc_ppn;
    }
    if (cvar_hwdesc_spn > 0) {
	hwparms->nobjs[1] = cvar_hwdesc_spn;
    }
    if (cvar_hwdesc_numaps > 0) {
	hwparms->nobjs[2] = cvar_hwdesc_numaps;
    }
    return 0;
}

/* ------------------------------------------------------------------------ */
/* Internal routines */
#include <ctype.h> /* needed for isdigit */

/* Given a scheduler policy for assigning tasks to nodes and sockets, as
   well as the rank of a process in MPI_COMM_WORLD and the number of nodes
   nobjs[0] and sockets/node nobjs[1], return the node and socket of that
   process

   Given a character string 'policy', number of processes 'np', rank of
   this process 'rank', and an array 'nobjs' with the number of nodes and
   the number of sockets on each node, return the node number 'node', the
   socket number 'socket', and rank in socket (core) in 'rins'
*/

/* FIXME: use nodenum, socketnum, rins (rank in socket) */
/* Note that this requires having the numebr of nodes and sockets
   available in nobjs */
/* FIXME: separate routines for node and socket from policy. Return pointer
   to unused policy (at least from node) */
/* Given a policy for distributing process/threads (blocksize), the
   number of threads, the index (rank) of this thread, and the number of
   objects across which to distribute, return which object the thread is
   assigned to, the rank of that thread on that object, and the number
   of processes/threads assigned to that object (needed to recursively
   apply this routine)
   If blocksize is -1, instead use np/nobj as the size. Threads are
   distributed cyclically (a block distribution is just cyclic with size
   np/nobj)
 */
int BENVi_DistribRankByPolicy(int np, int rank, int nobj,
			      int blocksize, int *objidx, int *rankinobj,
			      int *npinobj)
{
    int idx, lrank, blocknum, npobj, k ;

    if (blocksize == -1) blocksize = np / nobj;
    /* cyclically distribute to nobj in blocks of blocksize */
    blocknum = rank / blocksize;
    idx      = blocknum % nobj;
    /* Determine my rank on the object */
    lrank = ((blocknum - idx) / nobj) * blocksize;
    lrank += (rank -idx * blocksize) - lrank*nobj;
    /* Determine the number of elements on the object.
       total number of blocks on obj with idx is given by:
       k = ((np-1)/blocksize-idx)/nobj */
    k = ((np-1)/blocksize - idx)/nobj;
    /* Number on object is (k-1)*bs + last block */
    if (k >= 0) {
        int firstrank, lastrank;
        npobj = (k)*blocksize;
        /* Rank of first thread in the last block is
        (idx+(k-1))*blocksize. Rank of the last thread is the min of
        (idx+(k-1))*blocksize+blocksize-1,np) and the number in the
        block is the last */
        firstrank = (idx + k*nobj)*blocksize;
        lastrank  = firstrank + blocksize - 1;
        if (lastrank >= np) lastrank = np - 1;
        CDBGV(GETDESC,DETAIL,"rank = %d, firstrank = %d, lastrank = %d\n", rank, firstrank, lastrank);
        npobj += lastrank - firstrank + 1;
    } else {
        /* This is the case when there are no threads at all on an object */
        npobj = 0;
    }

    *objidx = idx;
    *rankinobj = lrank;
    *npinobj = npobj;
    return 0;
}

/*
  Given a string of the form B or C(n), extract the block size:
  If B, blocksize = defblock
  If C, blocksize = n
  If unrecognized, return -1 (error)
  Read policy[*loc...]. On return, *loc points to the next character to
  process (should be either ':' or NULL)

  FIXME(?): skip over leading :
 */
int BENVi_GetBlocksizeFromString(const char *policy, int *loc, int defblock)
{
    int l = *loc, block;
    if (policy[l] == 'B') {
	l++;
	block = defblock;
    } else if (policy[l] == 'C') {
        l++;
        if (policy[l] == '(') {
            block = 0;
            l++;
            while (isdigit(policy[l])) {
            block = block * 10 + policy[l]-'0';
            l++;
            }
            if (policy[l] != ')') {
            return -1;
            }
            else
            l++;
	    } else {
	        block = 1;
	    }
    }
    else {
	return -1;
    }
    *loc = l;
    return block;
}


/* Policy-driven unguided split
   This is an implementation of MPIX_Comm_split_unguided that works with
   a scheduler policy string instead of the MPI split types.
   Eventually, we should merge with MPIX_Comm_split_unguided

   Steps:
   Unpack policy into node, socket, and core for the calling process
   Note Policy applies to comm_world or a communicator congruent with
   MPI_COMM_WORLD. It could apply to a communicator similar to MPI_COMM_WORLD,
   but would need to be careful with correspondance between processes,
   particularly rank order.

   Note: policy driven values in MPI_Comm_world can be globals. They are
   fixed for the process.

   Split needs to know level of parent in this hierarchy. Here's an
   implementation:
   1. Unpack policy into node/socket/core (etc. - could include NUMA)
   2. Add attribute to COMM_WORLD for policydriven-hw-level (0)
   3. In split_unguided_policy,
       a. Get policydriven-hw-level from parent (if any)
       b. Increment and used to index into global table
       c. If index valid
             Split and update attribute to level+1
	     if size < size of parent, return
          else
	     return COMM_NULL
*/

/* Routine to create a string of the process ranks in a communicator,
   relative to another, in the order that they occur in the first one.
   Process 0 in the communicator returns the string

   This routine can use grouptranslateranks
   Query: Can we use the same approach in HwdescPrintAll?
*/
static const char *hwdescGetRankList(MPI_Comm comm, MPI_Comm refcomm,
				     int depth, const char *desc)
{
    int crank;
    const char *str = 0;

    MPI_Comm_rank(comm, &crank);
    if (crank == 0) {
	int range[3];
	int *rranks, *cranks, csize;
	MPI_Group cgroup, rgroup;

	MPI_Comm_group(comm, &cgroup);
	MPI_Comm_group(refcomm, &rgroup);
	MPI_Comm_size(comm, &csize);
	cranks = (int *)malloc(csize*sizeof(int));
	rranks = (int *)malloc(csize*sizeof(int));
	if (!cranks || !rranks) {
	    BENVi_MallocErr("get rank list", csize, "int");
	}
	for (int i=0; i<csize; i++) cranks[i] = i;
	MPI_Group_translate_ranks(cgroup, csize, cranks, rgroup, rranks);
	if (compressListToRange(csize, rranks, range) == 0) {
	    str = hwdescrange(depth, range, desc);
	}
	else {
	    str = hwdesclist(depth, csize, rranks, desc);
	}
	free(rranks);
	free(cranks);
	MPI_Group_free(&rgroup);
	MPI_Group_free(&cgroup);
    }
    return str;
}

/* Improved HwdescPrintAll

   Algorithm
   Given: hwdesc structure, #levels, and a current index
   Return: string containing a description of all processes in the hwdesc
   structure
   Note: The hwdesc structure may be a subset of a larger one

   if crank != 0
       // Note may communicate in lower levels, but no string returned
       // at this level
       descend into hwdesc; return

   Get the description of the top element (hw[0].descstr)
       Special case: If that is node, get node name and append it
   Create a description line for this level:
       Special case: If this element has an all size 1 comm AND all at this
           element are leaves, then create list with range/list
       else use description

   if there are children,
       Get the description of the children:
       str = hwdesctostr(hw+1)
   else if size of current > 1,
       Get a range/list of the ranks in the current comm

   Append that string to the top element

   Return string. Note that any process that isn't root in hw[0].comm will
   return null.

   Print routine: Get the string from all processes and then print it.
   Free when done.
 */

/*
 * Convert (part of) an hwdesc_t to a string.
 *
 * For the most part, at each level, return the description of the
 * process with rank 0 in the hw[].comm, concatenated with the description
 * of the children. A special case is to handle the case where the lowest
 * level consists of communicators of all size one. An example is a entries
 * for "core" - there's no real value in giving each of these a separate
 * line in the description; it is better to identify type as a range (or list)
 * of ranks in COMM_WORLD.
 *
 * Algorithm:
 * 1. rank in hw[0].comm is crank.
 * 2. If crank != 0, recurse into hw[1..]; return. Note that this process
 *    may need to communicate or create a description at a lower level
 * 3. Get the description of the children into cblock
 */
static const char *hwdescToStr(MPI_Comm pcomm, hwdesc_t *hw, int hwdepth,
			       int depth)
{
    const char *sblock=0, *rmsg=0, *cmsg=0, *desc=0;
    int csize, crank, wrank, allleaf;

    CDBGV(PRINTHW,DETAIL,"HwdescToStr(%d): hwlevels=%d\n", depth, hwdepth);
    /* return a null pointer for an empty hwdesc list */
    if (hwdepth <= 0) return 0;

    MPI_Comm_size(hw[0].comm, &csize);
    MPI_Comm_rank(hw[0].comm, &crank);
    MPI_Comm_rank(MPI_COMM_WORLD, &wrank);

    CDBGV(PRINTHW,DETAIL,"HwdescToStr(%d): crank=%d csize=%d\n", depth, crank, csize);

    /* If we're not a lead process (rank 0 in hw[0].comm) in this level, just
       descend into the structure; that may result in some communication to
       siblings and/or parents at lower levels */
    if (crank != 0) {
	(void)hwdescToStr(hw[0].comm, hw+1, hwdepth-1, depth+1);
	return 0;
    }

    /* crank == 0 for the rest of this routine */

    /* Before looking at children or description, are we an allleaf level */
    allleaf = 0;
    if (hw[0].allsizeone) {
	int isleaf;
	/* Is every process a leaf */
	isleaf = hwdepth == 1;
	MPI_Allreduce(&isleaf, &allleaf, 1, MPI_INT, MPI_LAND, hw[0].comm);
	CDBGV(PRINTHW,ALL,"HwdescToStr(%d): isleaf=%d and allleaf=%d\n", depth, isleaf, allleaf);
    }

    /* For lead process, get the description of the top element.
       There are two special cases:
       1. Handle the special case of "node", where we append the value of
       MPI_Get_processor_name.
       2. If all communicators at this level have size 1, gather up the
       information on all siblings as well. This improves the readability
       of the output where there is one MPI process per core.
       Note that the tests are done in this order. In the case of 1
       process per node, we still want the node names, rather than
       collecting all of the siblings.
    */
    CDBGV(PRINTHW,DETAIL,"HwdescToStr(%d): get description for %s\n", depth, hw[0].descstr);
    if (cvar_hwdesc_addNodeName && descIsNode(hw[0].descstr)) {
	desc = getNodeName(hw[0].descstr, hw[0].comm);
	sblock = hwdescline(depth, csize, wrank, hw[0].idx, desc);
	free((void *)desc);
    }
    else if (hw[0].allsizeone && allleaf && pcomm != MPI_COMM_NULL) {
	/* Get the ranks in world of all of the siblings, in the sibling
	   order */
	CDBGV(PRINTHW,DETAIL,"HwdescToStr(%d): getSiblingRankList with comm=%ld for %s\n", depth, (long)pcomm, hw[0].descstr);
	sblock = getSiblingRankList(depth, hw[0].descstr, pcomm);
	if (!sblock || hw[0].idx > 0) {
	    CDBGV(PRINTHW,ALL,"HwdescToStr(%d): **Returning in all size one with idx = %d (or memory null)\n",depth,hw[0].idx);
	    return 0;
	}
    }
    else {
	sblock = hwdescline(depth, csize, wrank, hw[0].idx, hw[0].descstr);
    }

    CDBGV(PRINTHW,DETAIL,"HwdescToStr(%d): got description for %s\n", depth, sblock);

    /* Get a description of the children and append that to rmsg */
    cmsg = 0;
    if (hwdepth > 1)
	cmsg = hwdescToStr(hw[0].comm, hw+1, hwdepth-1, depth+1);
    else if (csize > 1) {
	/* bottom since hwdepth == 1 in this case
	   (< 1 already handled above) */
	/* bottom comm has size > 1 and there are no children: generate a
	   list of the ranks in this "leaf" */
	/* Make relative to COMM_WORLD. */
	cmsg = hwdescGetRankList(hw[0].comm, MPI_COMM_WORLD, depth, "Contains (WORLD)");
    }
    // else Nothing more to do.

    /* Append the description of the children */
    if (cmsg) {
	CDBGV(PRINTHW,DETAIL,"HwdescToStr(%d): child description for %s\n", depth, cmsg);
	sblock = BENV_StringConcatFree(sblock, cmsg);
    }

    /* Gather sibling data to the lead process of the siblings - the process
       with idx 0 and rank 0 in hw[0].comm. Note that we've already
       handled the case of all siblings have size one */
    if ((!hw[0].allsizeone || !allleaf) && hw[0].nDistinct > 1) {
	int token=0;
	CDBGV(PRINTHW,DETAIL,"HwdescToStr(%d): Get Sibling description (pcomm=%ld)\n", depth, (long)pcomm);
	if (hw[0].idx > 0) {
	    /* Note crank == 0 already, so only the lead process in each
	       sibling is communicating */
	    /* Wait for request to send, then send to the level leader */
	    CDBGV(PRINTHW,DETAIL,"HwdescToStr(%d): about to send string %s\n", depth, sblock);
	    MPI_Recv(&token, 1, MPI_INT, hw[0].leaders[0], 0, pcomm,
		     MPI_STATUS_IGNORE);
	    BENV_StringSend(sblock, hw[0].leaders[0], 0, pcomm);
	    free((void *)sblock);
	    sblock = 0;
	}
	else if (hw[0].idx == 0) {
	    CDBGV(PRINTHW,DETAIL,"HwdescToStr(%d): start receiving from %d siblings\n", depth, hw[0].nDistinct-1);
	    for (int i=1; i<hw[0].nDistinct; i++) {
		MPI_Send(&token, 1, MPI_INT, hw[0].leaders[i], 0, pcomm);
		rmsg = BENV_StringRecv(hw[0].leaders[i], 0, pcomm);
		CDBGV(PRINTHW,DETAIL,"HwdescToStr(%d): received string %s\n", depth, rmsg);
		sblock = BENV_StringConcatFree(sblock, rmsg);
	    }
	}
    }
    else if (sblock) {
	CDBGV(PRINTHW,ALL,"HwdescToStr(%d): **Have sblock %s but did not send to parent\n", depth, sblock);
    }

    CDBGV(PRINTHW,BASIC,"HwdescToStr(%d): returing description %s\n", depth, sblock);

    /* Return the string pointer */
    return sblock;
}

/*@ BENV_HwdescToStr - Create a string the describes the hardware hierarchy

Input Parameter:
. hwc - Pointer to hwdescCtx_t describing the hardware hierarchy

Return Value:
String describing the hardware hierarchy described by 'hwc'.

Notes:
This is a collective routine over the processes in 'hwc'
@*/
const char *BENV_HwdescToStr(hwdescCtx_t *hwc)
{
    return hwdescToStr(MPI_COMM_NULL, hwc->hw, hwc->hwlevel, 0);
}

/* FIXME: Replace with free of context, or make this internal routine */
/*@
  BENV_HwdescFree - Free the elements of an hwdesc structure

Input Parameters:
+ hw - The hwdesc structure.
. hwlevel - The number of valid levels in the hwdesc structure
- freetop - If true, free the communicator in the top ('hw[0]') level

Notes:
This does not free the 'hw' array itself, as that may have been allocated
in the program without 'malloc'.
  @*/
void BENV_HwdescFree(hwdesc_t *hw, int hwlevel, int freetop)
{
    int i;
    for (i=hwlevel-1; i>=0; i--) {
	if (hw[i].descstr)
	    free((void*)hw[i].descstr);
	if (hw[i].leaders)
	    free(hw[i].leaders);
	if ((i > 0 || freetop) && hw[i].comm != MPI_COMM_NULL)
	    MPI_Comm_free(&hw[i].comm);
    }
}

/*
 * Routines to manage selecting processes within a subset of processes,
 * particularly within a node.
 *
 * Routines
 *    HwdescCheckConsistentSizes - Checks that the number of processes in
 *     the objects at each level are the same. For example, checks that
 *     in a two-socket node, each socket has the same number of processes.
 *     This is needed for some methods for assigning processes to roles in
 *     some algorithms.
 */

/*@ BENV_HwdescCheckConsistentSizes - Check whether the number of processes
 in the objects at each level are the same

Input Parameters:
+ hwc - hwdescCtx_t pointer
- hwlevel - Number of levels to check

Output Parmaeter:
. nvalid - Pointer to int giving the number of valid levels. See below

  Notes:
This routine checks that all of the processes in the top level of 'hw' (i.e.,
'hw[0].comm') have the same number of processes in the elements of 'hw' at
each level. I.e., that all processes have the same size for the communciators
in 'hw[i].comm'. The routine returns in 'nvalid' the number of valid levels.
For example, if 'hw[0].comm' is 'MPI_COMM_WORLD', and 'hwlevel' is '3', with
'hw[0].comm' being 'MPI_COMM_WORLD', 'hw[1].comm' the communicator for the
node, and 'hw[2].comm' being the communicator for the socket, this will
return '3' in 'nvalid' if each node has the same number of sockets and each
socket has the same number of processes. It will return '2' in 'nvalid' if
each node has the same number of sockets but not the same number of processes.

To perform a check on each node separately, simple pass that level of 'hw'
as the first argument. I.e., if 'hw[1]' describes the node, pass '&hw[1]'
and 'hwlevel-1' as the first and second arguments.
  @*/
int BENV_HwdescCheckConsistentSizes(hwdescCtx_t *hwc, int hwlevel, int *nvalid)
{
    int i, sz[2];
    hwdesc_t *hw = hwc->hw;

    for (i=1; i<hwlevel; i++) {
	/* Check size of this level (relative to what?) */
	MPI_Comm_size(hw[i].comm, &sz[0]);
	sz[1] = -sz[0];
	MPI_Allreduce(MPI_IN_PLACE, sz, 2, MPI_INT, MPI_MAX, hw[0].comm);
	if (sz[0] != -sz[1]) {
	    /* Not all processes in hw[0].comm have the same size
	       object at level i, so number of valid levels is i */
	    *nvalid = i;
	    return 0;
	}
    }
    *nvalid = hwlevel;
    return 0;
}

/* Internal routine to create a hwdescCtx_t */
hwdescCtx_t *BENVi_HwdescCreateCtx(int maxlevel)
{
    hwdescCtx_t *hwcnew;

    hwcnew     = (hwdescCtx_t *)malloc(sizeof(hwdescCtx_t));
    if (!hwcnew) BENVi_MallocErr("hwcnew", sizeof(hwdescCtx_t), "hwdescCtx_t");
    hwcnew->hw = (hwdesc_t *)malloc(maxlevel*sizeof(hwdesc_t));
    if (!hwcnew->hw) BENVi_MallocErr("hwcnew->hw", maxlevel*sizeof(hwdesc_t),
				     "hwdesc_t");
    hwcnew->hwlevel = 0;
    hwcnew->source  = 0;
    return hwcnew;
}

/* Internal routines to help format an hwdescCtx_t for printing */
/* Given an array of integer values, try to compress it to a range
   or a strided range, and return that. Return 0 on success and 1 on failure.
   An enhancement would be to return the index of the first entry that
   did not belong in a range. E.g., if vec[] was { 1, 3, 5, 8, 9, 10 },
   this routine could return 3. That would allow using this routine to
   strip off leading ranges, so that a list made up of a range and a few
   other elements, or several ranges with different starts and/or strides,
   could be represented. In the example above, this vec can be represented
   as two ranges: 1:2:5 and 8:1:10.
*/
static int compressListToRange(int n, int vec[], int range[3])
{
    int s, stride;

    if (n <= 1) return 1;
    s  = vec[0];
    stride = vec[1] - s;
    s = vec[1];
    for (int i=2; i<n; i++) {
	if (s + stride != vec[i]) return 1;
	s = vec[i];
    }
    range[0] = vec[0];
    range[1] = stride;
    range[2] = vec[n-1];

    return 0;
}

/* Return a string (allocated with malloc) with description of entry.
   Used in BENV_HwdescPrintAll */
static const char *hwdescline(int indent, int csize, int wrank, int idx,
			      const char *descstr)
{
    int dlen = strlen(descstr), totlen, rc;
    char *str, *p;

    /* This length is an estimate -
       21 char + 2 ints + 15 char + int + descstr + null */
    totlen = 21 + 10 + 10 + 15 + 10 + dlen + 1;
    str = (char *)malloc(totlen*sizeof(char));
    if (!str) {
	BENVi_MallocErr("hwdescline", totlen, "char");
	return 0;
    }

    p = str;
    for (int i=0; i<indent; i++)
	*p++ = ' ';
    rc = snprintf(p, totlen-indent,
		  "comm(size=%d,wrank=%d,idx in parent=%d) %s\n",
		  csize, wrank, idx, descstr);
    if (rc < 0) return 0;

    return (const char *)str;
}

/* Return a string (allocated with malloc) describing a range (start:end:incr),
   terminated with an newline.  Used in BENV_HwdescPrintAll */
static const char *hwdescrange(int indent, int range[3], const char *descstr)
{
    int dlen = strlen(descstr), totlen, rc;
    char *str, *p;

    /* This length is an estimate - 10 char + 3 ints + descstr + null */
    totlen = 10 + 3*10 + dlen + 1;
    str = (char *)malloc(totlen*sizeof(char));
    if (!str) {
	BENVi_MallocErr("hwdescrange", totlen, "char");
	return 0;
    }
    p = str;
    for (int i=0; i<indent; i++)
	*p++ = ' ';
    rc = snprintf(p, totlen-indent, "range: %d:%d:%d %s\n",
		  range[0], range[1], range[2], descstr);
    if (rc < 0) return 0;

    return (const char *)str;

}

/* Return a string (allocated with malloc) with a list of integers, terminated
   with a newline. Used in BENV_HwdescPrintAll */
static const char *hwdesclist(int indent, int n, int vec[], const char *descstr)
{
    int dlen = strlen(descstr), totlen, rc;
    char *str, *p;

    /* This length is an estimate -
       10 char + n ints and commas + descstr + null */
    totlen = 10 + n*(10+1) + dlen + 1;
    str = (char *)malloc(totlen*sizeof(char));
    if (!str) {
	BENVi_MallocErr("hwdesclist", totlen, "char");
	return 0;
    }

    p = str;
    for (int i=0; i<indent; i++)
	*p++ = ' ';
    totlen -= indent;
    for (int i=0; i<n-1; i++) {
	rc = snprintf(p, totlen, "%d,", vec[i]);
	if (rc < 0) return 0;
	p += rc;
	totlen -= rc;
    }
    rc = snprintf(p, totlen, "%d %s\n", vec[n-1], descstr);
    if (rc < 0) return 0;

    return (const char *)str;
}
/* End of routines to help format hwdescCtx_t for printing */

/* Internal routine to return a copy, allocated with malloc, of the value
   associated with the key in the info object */
static char *getInfoString(MPI_Info info, const char *key)
{
#ifdef HAVE_MPI_INFO_GET_STRING
    char tmpstr[2];
#endif
    char *value=0;
    int flag, buflen;

    /* MPICH requires a non-null location for the output string,
       even when buflen is 0. So we provide tmpstr and ignore it */
#ifdef HAVE_MPI_INFO_GET_STRING
    buflen = 0;
    MPI_Info_get_string(info, key, &buflen, tmpstr, &flag);
#else
    MPI_Info_get_valuelen(info, key, &buflen, &flag);
#endif

    if (flag && buflen > 0) {
	/* Allocate buffer for value */
	value = (char *)malloc(buflen);
	if (!value) {
	    BENVi_MallocErr("get info string", buflen, "char");
	    MPI_Abort(MPI_COMM_WORLD, 1);
	}
#ifdef HAVE_MPI_INFO_GET_STRING
	MPI_Info_get_string(info, key, &buflen, value, &flag);
#else
	MPI_Info_get(info, key, buflen, value, &flag);
#endif
    }

    return value;
}

/* Get the name from a communicator; if none, use defname */
int BENVi_GetCommName(MPI_Comm comm, const char *defname, const char **cname)
{
    char *ccname;
    int  ccnameLen;

    ccname = (char *)malloc(MPI_MAX_OBJECT_NAME+1);
    MPI_Comm_get_name(comm, ccname, &ccnameLen);
    if (ccnameLen > 0) {
        /* Create a shortened copy */
        char *scname;
        scname = (char *)malloc(ccnameLen+1);
        strncpy(scname, ccname, ccnameLen+1);
        *cname = (const char *)scname;
    }
    else {
	    *cname = strdup(defname);
    }
    free(ccname);
    return 0;
}


/* Determine the level to which the HW decomp is consistent (same
 * name, same # of processes) */
/* TODO: Make this a separate routine since this is a general need */
int BENV_HwdescFindCommonLevel(MPI_Comm comm, hwdescCtx_t *hwc, int maxlevel,
			       int *nlevels)
{
    hwdesc_t *hw = hwc->hw;
    int hwdepth = hwc->hwlevel;
    int i, d;

    *nlevels = -1; /* set the default */
    d = hwdepth;
    if (d > maxlevel) d = maxlevel;
    
    for (i=0; i<d; i++) {
	int csame[2], flag, lsize;
	MPI_Comm_size(hw[i].comm, &lsize);
	csame[0] = lsize;
	csame[1] = -lsize;
	MPI_Allreduce(MPI_IN_PLACE, csame, 2, MPI_INT, MPI_MAX, comm);
	if (csame[0] != -csame[1]) {
	    /* Objects on this level aren't the same size for everyone */
	    *nlevels = i;
	    break;
	}
	/* Are the objects the same type (name)? */
	BENV_StringCheckSame(comm, hw[i].descstr, &flag);
	if (!flag) {
	    /* Objects on this level don't have the same name */
	    *nlevels = i;
	    break;
	}
    }
    if (i == d) *nlevels = d;
    return 0;
}
