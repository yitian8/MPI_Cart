#ifndef HWDESC_H_INCLUDED
#define HWDESC_H_INCLUDED 1

/* HW description (hwdesc/hwdescutil.c) */
/* This is a distributed data structure for each process that identifies
   the process in a hierarchy of communicators, and provides information
   for communicating with the sibling communicators at each level

   A typical description is:
   hw[0].comm       MPI_COMM_WORLD
        .nDistrinct 1
        .idx        0
        .leaders    0
        allsizeone  0
   hw[1].comm       Result from split COMM_TYPE_SHARED or unguided from comm
        .nDistinct  number of nodes
        .idx        number of this node (node of calling process)
        .leaders    array of size nDistinct with ranks in the parent (comm
	            world in this case) of the processes that have rank 0
		    in some hw[1].comm
        allsizeone  probably 0 (but may be 1 if heavily multithreaded code)
   And so on for NUMA (optional) and core

   Normally, users should work with the hwdescCtx_t, accessing the
   hwdesc_t element within that structure.
*/

typedef enum { BENV_HWDESCNODE_SOCKET=1, BENV_HWDESCNODE_NUMA,
	       BENV_HWDESCNODE_CORE, BEMNV_HWDESCNODE_OTHER }
    hwdescNodeKind;
typedef struct {
    int nobj,            /* Number of objects at this level, e.g., number of
			    sockets */
	idx;             /* Index (rank) of the object that this process/thread
			    is running on. In [0,nobj) */
    const char *descstr; /* String description of objects at this level,
			    e.g., "Socket" */
    hwdescNodeKind kind; /* Kind (should match description, but this allows
			    description to be more verbose) */
} hwdescNode_t;

/* Information on where the current process/thread is running */
typedef struct {
    int sockidx,
	numaidx,
	coreidx;
    int numarel,
	corerel;
} hwdescNodeIdx_t;

/* To Do: Consider using hwdescNode_t in the hwdesc_t, or generalize
   hwdescNodeKind */

typedef struct {
    MPI_Comm comm;          /* Communicator for all processes in the same
			       grouping at this level */
    const char *descstr;    /* Name of this level */
    int      nDistinct;     /* Number of distinct communicators at this level */
    int      idx;           /* Index of this communicator relative to leaders.
			       That is, this process belongs to the same comm
			       whose leader process (rank 0 in comm) has
			       rank leaders[idx] in the parent communicator */
    int      *leaders;      /* ranks in the parent of the leaders (processes
			       with rank 0) of the communicators at this
			       level */
    int      allsizeone;    /* True if all communicators at this level are
			       size 1 AND all are leaves (no elements
			       "below" this one); common for "core" hw type */
} hwdesc_t;


/* This is the preferred access to the hardware description. */
typedef struct {
    hwdesc_t *hw;   /* Query: do we need to know number of allocated elms? */
    int hwlevel;    /* Number of defined entries in hw. That is, hw[0]...
		       hw[hwlevel-1] are valid */
    const char *source; /* String describing how (hw,hwlevel) determined */
} hwdescCtx_t;

/* This is a structure that can be set by Args initialization routine (or
s   from environment variables) and then passed to the GetDescGeneral routine
*/
typedef struct {
    const char *policy;    /* Scheduler policy string */
    int   nnobj;           /* Number of valid entris in nobjs */
    int   nobjs[3];        /* Number of objects: node/sockets/numa/core,
			      relative to the level above */
    int   forcedebug;      /* true if hw routines should create hwdesc from
			      nobjs and/or policy */
    int   printMap;        /* True if process map should be printed */
    const char *mapname;   /* Name of file for process map */
} hwdescParms_t;

/* An hwdesc_t array of this size will always be large enough */
#define MAX_HW_DEPTH 16

/* Use these to control which methods BENV_Hwdesc_GetDescGeneral uses */
#define BENV_HWDESC_USE_DEBUG 0x1
#define BENV_HWDESC_USE_POLICY 0x2
#define BENV_HWDESC_USE_MPI4 0x4
#define BENV_HWDESC_USE_NODENAME 0x8
#define BENV_HWDESC_USE_ALL -1

int BENV_HwdescCvarInit(void);
void BENV_HwdescCvarSet(const char *name, int value);
int BENV_HwdescGetDescFromDebug(MPI_Comm comm, int nvals, const int vals[],
				hwdescCtx_t **hwc);
int BENV_HwdescGetDescFromMPI(MPI_Comm comm, hwdescCtx_t **hwc);
int BENV_HwdescGetDescFromShared(MPI_Comm comm, hwdescCtx_t **hwc);
int BENV_HwdescPrintCtxLocal(FILE *fp, hwdescCtx_t *hwc, const char *prefix);
int BENV_HwdescGetDescGeneral(MPI_Comm, int flags, hwdescParms_t *parms,
			      hwdescCtx_t **hwc);

/* Lower level routines to determine information within a node */
#ifdef HAVE_HWLOC
int BENV_HwdescNode_config_hwloc(void *context, int *nlevel, hwdescNode_t **hwnode);
#endif
#ifdef HAVE_SYSCTLBYNAME
int BENV_HwdescNode_config_sysctl(void *context, int *nlevel, hwdescNode_t **hwnode);
#endif
#ifdef HAVE_CPUINFO
int BENV_HwdescNode_config_cpuinfo(void *context, int *nlevel, hwdescNode_t **hwnode);
#endif
int BENV_HwdescNode_config_env(void *context, int *nlevel, hwdescNode_t **hwnode);
#ifdef HAVE_GETCPU
int BENV_HwdescNode_info_getcpu(void *context, hwdescNodeIdx_t *nidx);
#endif
#ifdef HAVE_SCHED_GETCPU
int BENV_HwdescNode_info_schedgetcpu(void *context, hwdescNodeIdx_t *nidx);
#endif
//int BENV_HwdescNode_info_policy(void *context, hwdescNodeIdx_t *nidx);
int BENV_HwdescNode_info_policy(void *context, const char *policy,
				int rank, int nonnode, int nsocket, int nnuma,
				hwdescNodeIdx_t *nidx);
int BENV_HwdescNode_free(int nlevel, hwdescNode_t *hwnode);
int BENV_HwdescNodeCombine(int nlevel, hwdescNode_t *hwnode,
			   hwdescNodeIdx_t *nidx);

int BENV_HwdescNode_print(FILE *fp, int nlevel, hwdescNode_t *hwnode);
int BENV_HwdescNode_printRinfo(FILE *fp, hwdescNodeIdx_t *nidx);

/* Standardized command line handling */
int BENV_HwdescArg(int argc, char **argv, int *argcnt, const char *prefix,
		   hwdescParms_t *parms);
int BENV_HwdescArgCore(int argc, char **argv, int *argcnt, const char *prefix,
		       int *printMap, const char **mapname);
void BENV_HwdescArgPrintUsage(FILE *fp, const char *prefix);
int BENV_HwdescArgConfig(const char *arg, const char *newname);
int BENV_HwdescArgPolicy(int argc, char **argv, int *argcnt,
			 const char *prefix, const char *envstr,
			 const char **policy);
int BENV_HwdescArgDebug(int argc, char **argv, int *argcnt,
			const char *prefix);
void BENV_HwdescGetPolicyArgUsage(FILE *fp, const char *prefix);

int BENV_HwdescArgDebugDecomp(int argc, char **argv, int *argcnt,
			      const char *prefix,
			      int *nnobj, int nobjs[], int *forcedebug);
void BENV_HwdescArgDebugDecompUsage(FILE *fp, const char *prefix);

int BENV_HwdescPrintAll(FILE *fp, MPI_Comm pcomm, hwdescCtx_t *hwc, int depth);
const char *BENV_HwdescToStr(hwdescCtx_t *hwc);

int BENV_HwdescParmInit(hwdescParms_t *hwparm);
int BENV_HwdescParmInitFromEnv(hwdescParms_t *hwparm, const char *envbase);
int BENV_HwdescParmSetFromCvar(hwdescParms_t *hwparms);

/* An alternative for creating an hwdesc */
int BENV_HwdescGetDescFromPolicy(MPI_Comm comm, const char *policy,
				 int np, int rank, int nnobj,
				 const int nobjs[], hwdescCtx_t **hwc);
int BENV_HwdescCreateHWhierarchyFromPolicy(const char *policy);
void BENV_HwdescFree(hwdesc_t *hw, int hwlevel, int freetop);

/* Slightly higher level routines to make it easier to get and print HW info */
hwdescCtx_t *BENV_HwdescGetCtx(MPI_Comm);
int BENV_HwdescPrintCtx(FILE *, hwdescCtx_t *);
int BENV_HwdescPrintCtxArray(FILE *, hwdescCtx_t *);
int BENV_HwdescFreeCtx(hwdescCtx_t *);
int BENV_HwdescPrintInfo(const char *, hwdescCtx_t *);

/* Convert coords into a rank */
int BENV_HwdescNodefirst(int nl, const int coords[], const int sizes[],
			 int order);
int BENV_HwdescRoundRobin(int nl, const int coords[], const int sizes[],
			  int order);

int BENV_HwdescGetCoordTuple(MPI_Comm comm, hwdescCtx_t *hwc, int maxlevel,
			     int coords[], int sizes[], int *nlevels);


/* Routines to help with working with hwdescCtx_t objects */
#if 0
int BENV_HwdescCheckConsistentSizes(hwdesc_t *hw, int hwlevel, int *nvalid);
#else
int BENV_HwdescCheckConsistentSizes(hwdescCtx_t *hwc, int hwlevel, int *nvalid);
#endif
/* FIXME: Need to compare the above with this: */
int BENV_HwdescFindCommonLevel(MPI_Comm comm, hwdescCtx_t *hwc, int maxlevel,
			       int *nlevels);

/* A version of MPI_Comm_split_unguided that may work even if MPI doesn't
   implment MPI_Comm_split_unguided */
int MPIX_Comm_split_unguided(MPI_Comm comm, int nrank, const char**desc,
			     MPI_Comm *newcomm);
const char *MPIX_Comm_split_method(void);

#endif
