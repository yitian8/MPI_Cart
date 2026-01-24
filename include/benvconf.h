/* include/benvconf.h.  Generated from benvconf.h.in by configure.  */
/* include/benvconf.h.in.  Generated from configure.ac by autoheader.  */

/* Define to dummy 'main' function (if any) required to link to the Fortran
   libraries. */
/* #undef FC_DUMMY_MAIN */

/* Define if F77 and FC dummy 'main' functions are identical. */
/* #undef FC_DUMMY_MAIN_EQ_F77 */

/* Define to a macro mangling the given C identifier (in lower and upper
   case), which must not contain underscores, for linking with Fortran. */
#define FC_FUNC(name,NAME) name ## _

/* As FC_FUNC, but for C identifiers containing underscores. */
#define FC_FUNC_(name,NAME) name ## _

/* Has MPI split type for HW */
/* #undef HAS_MPI_COMM_TYPE_HW_UNGUIDED */

/* Has MPI_COMM_TYPE_SHARED */
/* #undef HAS_MPI_COMM_TYPE_SHARED */

/* Open MPI names for hw types */
/* #undef HAS_OMPI_HWSPLITTYPES */

/* Defined if CUDA can be used */
/* #undef HAVE_CUDA */

/* Define to 1 if you have the <dlfcn.h> header file. */
#define HAVE_DLFCN_H 1

/* Define to 1 if you have the 'getcpu' function. */
#define HAVE_GETCPU 1

/* Defined if HIP can be used */
/* #undef HAVE_HIP */

/* Define if the hwloc library can be used */
#define HAVE_HWLOC 1

/* Define to 1 if you have the <hwloc.h> header file. */
#define HAVE_HWLOC_H 1

/* Define to 1 if you have the <inttypes.h> header file. */
#define HAVE_INTTYPES_H 1

/* Define to 1 if you have the <mpi.h> header file. */
/* #undef HAVE_MPI_H */

/* Define to 1 if you have the 'MPI_Info_get_string' function. */
/* #undef HAVE_MPI_INFO_GET_STRING */

/* Define to 1 if you have the 'MPI_T_event_get_info' function. */
/* #undef HAVE_MPI_T_EVENT_GET_INFO */

/* Define to 1 if you have the 'MPI_T_event_get_num' function. */
/* #undef HAVE_MPI_T_EVENT_GET_NUM */

/* Define if /proc/cpuinfo is readable */
#define HAVE_PROC_CPUINFO 1

/* Define to 1 if you have the 'sched_getaffinity' function. */
#define HAVE_SCHED_GETAFFINITY 1

/* Define to 1 if you have the 'sched_getcpu' function. */
#define HAVE_SCHED_GETCPU 1

/* Define to 1 if you have the <stdint.h> header file. */
#define HAVE_STDINT_H 1

/* Define to 1 if you have the <stdio.h> header file. */
#define HAVE_STDIO_H 1

/* Define to 1 if you have the <stdlib.h> header file. */
#define HAVE_STDLIB_H 1

/* Define to 1 if you have the <strings.h> header file. */
#define HAVE_STRINGS_H 1

/* Define to 1 if you have the <string.h> header file. */
#define HAVE_STRING_H 1

/* Defined if SYCL can be used */
/* #undef HAVE_SYCL */

/* Define to 1 if you have the 'sysctlbyname' function. */
/* #undef HAVE_SYSCTLBYNAME */

/* Define to 1 if you have the <sys/stat.h> header file. */
#define HAVE_SYS_STAT_H 1

/* Define to 1 if you have the <sys/types.h> header file. */
#define HAVE_SYS_TYPES_H 1

/* Define to 1 if you have the <unistd.h> header file. */
#define HAVE_UNISTD_H 1

/* Define to 1 if you have the <utmpx.h> header file. */
#define HAVE_UTMPX_H 1

/* Define to the sub-directory where libtool stores uninstalled libraries. */
#define LT_OBJDIR ".libs/"

/* Name of package */
#define PACKAGE "benv"

/* Define to the address where bug reports for this package should be sent. */
#define PACKAGE_BUGREPORT "wgropp@illinois.edu"

/* Define to the full name of this package. */
#define PACKAGE_NAME "Benv"

/* Define to the full name and version of this package. */
#define PACKAGE_STRING "Benv 0.1"

/* Define to the one symbol short name of this package. */
#define PACKAGE_TARNAME "benv"

/* Define to the home page for this package. */
#define PACKAGE_URL "wgropp.cs.illinois.edu/benv"

/* Define to the version of this package. */
#define PACKAGE_VERSION "0.1"

/* Define to 1 if all of the C89 standard headers exist (not just the ones
   required in a freestanding environment). This macro is provided for
   backward compatibility; new code need not use it. */
#define STDC_HEADERS 1

/* Version number of package */
#define VERSION "0.1"

/* Define to empty if 'const' does not conform to ANSI C. */
/* #undef const */

/* Define to the equivalent of the C99 'restrict' keyword, or to
   nothing if this is not supported.  Do not define if restrict is
   supported only directly.  */
#define restrict __restrict__
/* Work around a bug in older versions of Sun C++, which did not
   #define __restrict__ or support _Restrict or __restrict__
   even though the corresponding Sun C compiler ended up with
   "#define restrict _Restrict" or "#define restrict __restrict__"
   in the previous line.  This workaround can be removed once
   we assume Oracle Developer Studio 12.5 (2016) or later.  */
#if defined __SUNPRO_CC && !defined __RESTRICT && !defined __restrict__
# define _Restrict
# define __restrict__
#endif
