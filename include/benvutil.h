#ifndef BENVUTIL_H_INCLUDED
#define BENVUTIL_H_INCLUDED 1

#include "getsizes.h"
#ifndef NO_MPI_INCLUDE
#include "mstring.h"
#endif

/* Error messages (print or save) */
/* TODO: Provide way to suppress printing and save message */
#define BENV_ERRMSGV(...) do {\
    fprintf(stderr, "%s: ", __func__);\
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr);fflush(stderr);	\
    } while(0)

void BENVi_MallocErr(const char *item, size_t len, const char *basetype);

void BENV_PrintRunInfo(FILE *fp, int argc, char **argv);

/* Provide a common error message for missing attributes. _attrname is
   const char * */
#ifdef NO_MPI_INCLUDE
#define BENVi_Abort() abort()
#else
#define BENVi_Abort() MPI_Abort(MPI_COMM_WORLD,1)
int BENV_CheckSameInts(MPI_Comm comm, const int *arr, int n);
void BENV_MPIFileErr(int rc, const char *msg);
#endif

#define BENVi_ErrAttr(_attrname) \
    do {\
    fprintf(stderr, "Unable to access attribute %s on comm\n",_attrname); \
    fflush(stderr); BENVi_Abort();					\
    } while(0)

/* Print a vector as a list of values (a tuple) */
void BENV_PrintIntTuple(FILE *fp, int n, const int vals[], int withEOL);
void BENV_PrintIntList(FILE *fp, int n, const int vals[], int withEOL);

/* Convert command line argument into a value */
int BENV_ArgGetint(int i, int argc, char **argv, int *val);
int BENV_ArgGetdouble(int i, int argc, char **argv, double *val);

/* Convenience routine for standard checking of args with values */
int BENV_ArgCheckEnoughArgs(int curarg, int argc, const char *argname,
			    int needed, void (*printUsage)(FILE*));

/* Standard arg/env variable handling for debug options */
int BENV_DebugArg(int argc, char **argv, int *argcnt,
		  const char *name, int *val);
int BENV_DebugArgClass(int argc, char **argv, int *argcnt, int nclass,
		       const char *(classes[]), int *(classvals[]));
#ifndef NO_MPI_INCLUDE
int BENV_DebugArgRank(int argc, char **argv, int *argcnt);
#endif
int BENV_DebugFromEnv(const char *rootname, const char *subname,
		      int *debugval);
int BENV_DebugIntFromEnv(const char *rootname, const char *subname,
			 int *debugval);
int BENV_DebugInit(void);

/* Carefully get an integer value from the environment */
int BENV_GetIntFromEnv(const char *envname, int *value);
int BENV_GetBooleanFromEnv(const char *envname, int *value);

char *BENV_StringCat2(const char *s1, const char *x2);

/* Filename from rank */
#ifndef NO_MPI_INCLUDE
const char *BENV_PerRankFilename(const char *pattern, MPI_Comm comm);
#endif
#endif
