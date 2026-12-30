/*
 *  The Regina Rexx Interpreter
 *  Copyright (C) 1992-1994  Anders Christensen <anders@pvv.unit.no>
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Library General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Library General Public License for more details.
 *
 *  You should have received a copy of the GNU Library General Public
 *  License along with this library; if not, write to the Free
 *  Software Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 */

/*
 * Bug in LCC complier wchar.h that incorrectly says it defines stat struct
 * but doesn't
 */
#if defined(__LCC__)
# include <sys/stat.h>
#endif

#include "regina_c.h"

#if defined(WIN32) && defined(__IBMC__)
#include <windows.h>
#pragma warning(default: 4115 4201 4214)
#else
# ifdef RXLIB
#  define APIENTRY
#  if defined(__WATCOMC__) && defined(__NT__)
#   undef APIENTRY
#   include <windows.h>
#  endif
#  if defined(__MINGW32__) || defined(__LCC__)
#   undef APIENTRY
#   include <windows.h>
#  endif
#  if defined(WIN32) && defined(__BORLANDC__)
#   undef APIENTRY
#   include <windows.h>
#  endif

#  if defined(_MSC_VER)
#   undef APIENTRY
#   if _MSC_VER >= 1100
/* Stupid MSC can't compile own headers without warning at least in VC 5.0 */
#    pragma warning(disable: 4115 4201 4214 4514)
#   endif
#   include <windows.h>
#   if _MSC_VER >= 1100
#    pragma warning(default: 4115 4201 4214)
#   endif
#  endif
# else /* not RXLIB */
#  if defined(__WATCOMC__) && defined(__NT__)
#   include <windows.h>
# endif
#  if defined(__MINGW32__) || defined(__LCC__)
#   include <windows.h>
#  endif
#  if defined(WIN32) && defined(__BORLANDC__)
#   include <windows.h>
#  endif

#  if defined(_MSC_VER) && !defined(__WINS__)
#   if _MSC_VER >= 1100
/* Stupid MSC can't compile own headers without warning at least in VC 5.0 */
#    pragma warning(disable: 4115 4201 4214 4514)
#   endif
#   include <windows.h>
#   if _MSC_VER >= 1100
#    pragma warning(default: 4115 4201 4214)
#   endif
#  endif
# endif
#endif

#if defined(OS2) || defined(__EMX__)
# if defined(__WATCOMC__) && defined(RXLIB)
#  undef APIENTRY
# elif defined(__INNOTEK_LIBC__)
#  undef APIENTRY
#  define APIENTRY _System
# endif
# define INCL_BASE
# include <os2.h>
# define DONT_TYPEDEF_PFN
#endif

#include "rexx.h"
#include <string.h>
#include <stdio.h>
#include <assert.h>

#ifdef VMS
# include <stat.h>
#elif defined(MAC)
# include "mac.h"
#else
# include <sys/stat.h>
#endif

#if defined(DJGPP) || defined(__EMX__) || defined(_MSC_VER) || (defined(__WATCOMC__) && !defined(__QNX__)) || defined(__EPOC32__)
# include <fcntl.h>
# if !defined(__WINS__) && !defined(__EPOC32__)
#  include <io.h>
# endif
#endif

#ifdef HAVE_UNISTD_H
# include <unistd.h>
#endif

#ifdef __APPLE__
# include <mach-o/dyld.h>
#endif

/*
 * Since development of Ultrix has ceased, and they never managed to
 * fix a few things, we want to define a few things, just in order
 * to kill a few warnings ...
 */
#if defined(FIX_PROTOS) && defined(FIX_ALL_PROTOS) && defined(ultrix)
   int fstat( int fd, struct stat *buf ) ;
   int stat( char *path, struct stat *buf ) ;
#endif


/* Don't terminate the following lines by a semicolon */
GLOBAL_PROTECTION_VAR(regina_globals)


/*
 * Note: must match the settings of NUM_FORM_* in flags.h
 */
const char *numeric_forms[] = { "SCIENTIFIC", "ENGINEERING" } ;

/*
 * Note: these must match the definitions of INVO_* in defs.h
 */
const char *invo_strings[] = { "COMMAND", "FUNCTION", "SUBROUTINE" } ;

const char *argv0 = NULL;

/*
 * The following global is to store the TSD of the currently running
 * interpreter instance.
 * Each API call checks this variable, and if not NULL, this is used
 * as the TSD to use.
 * This enables multiple threads to run within the one interpreter instance.
 * Set by OPTIONS SINGLE_INTERPRETER
 */
const tsd_t *__regina_global_TSD = NULL;

#ifdef TRACEMEM
void marksubtree( nodeptr ptr )
{
   unsigned i;

   while ( ptr )
   {
      markmemory( ptr, TRC_TREENODE );

      if ( ptr->name )
         markmemory( ptr->name, TRC_TREENODE );

      for ( i = 0; i < sizeof( ptr->p ) / sizeof( ptr->p[0] ); i++ )
         marksubtree( ptr->p[i] );


      if ( ( ptr->type == X_STRING ) || ( ptr->type == X_CON_SYMBOL ) )
      {
         if ( ptr->u.number )
         {
            markmemory( ptr->u.number, TRC_TREENODE );
            markmemory( ptr->u.number->num, TRC_TREENODE );
         }
      }
      else if ( ptr->type == X_CEXPRLIST )
      {
         if ( ptr->u.strng )
            markmemory( ptr->u.strng, TRC_TREENODE );
      }

      ptr = ptr->next;
   }
}
#endif /* TRACEMEM */


/*
 * setup_system sets up some basics which are needed to use parts of the
 * interpreter.
 * This is a common routine of rexx's or regina's main() and every
 * SAA function.
 * isclient should be set to 1 if called from the SAA interface, 0 otherwise.
 *
 * Note that you have to set TSD->currlevel->script_exit as fast as possible.
 * Otherwise you are at high risk that an error will stop the whole process,
 * which is fatal if an application uses us via SAA API.
 */
void setup_system( tsd_t *TSD, int isclient )
{
   TSD->stddump = stderr;

   TSD->systeminfo = creat_sysinfo( TSD, Str_creTSD( "SYSTEM" ) );

   TSD->systeminfo->currlevel0 = TSD->currlevel = newlevel( TSD, NULL );
   TSD->systeminfo->trace_override = 0;
   TSD->isclient = isclient;
   /*
    * Under DJGPP setmode screws up Parse Pull and entering code
    * interactively :-(
    */
#if defined(__EMX__) || (defined(_MSC_VER) && !defined(__WINS__)) || (defined(__WATCOMC__) && !defined(__QNX__))
   fflush( stdin );
   fflush( stdout );
   fflush( stderr );
   setmode( fileno( stdin ), O_BINARY );
   setmode( fileno( stdout ), O_BINARY );
   setmode( fileno( stderr ), O_BINARY );
# ifdef _MSC_VER
   /* set binary mode for pipes as well! */
   _set_fmode(_O_BINARY);
# endif
#endif
}

/* LXA: Regina's own main() and what only that needs (its options, reading a
 * script from the command line, tokenised scripts) are left out: the program
 * starts in sys/System/ARexx.c, which calls RexxStart(). */

#ifdef TRACEMEM
void mark_systeminfo( const tsd_t *TSD )
{
   sysinfo sinfo=NULL ;
   labelbox *lptr=NULL ;
   lineboxptr llptr=NULL ;

   for (sinfo=TSD->systeminfo; sinfo; sinfo=sinfo->previous)
   {
      markmemory(sinfo, TRC_SYSINFO) ;
      markmemory(sinfo->input_file, TRC_SYSINFO) ;
      markmemory(sinfo->environment, TRC_SYSINFO) ;
      markmemory(sinfo->callstack, TRC_SYSINFO) ;

      markvariables( TSD, sinfo->currlevel0 ) ;
      marksource( sinfo->tree.first_source_line ) ;
      /* FGC, FIXME: rewrite this: marksubtree( sinfo->tree.root ) ; */

      for (lptr=sinfo->tree.first_label; lptr; lptr=lptr->next )
      {
         markmemory( lptr, TRC_SYSINFO ) ;
      }

      for (llptr=sinfo->tree.first_source_line; llptr; llptr=llptr->next )
      {
         markmemory( llptr, TRC_SYSINFO ) ;
         markmemory( llptr->line, TRC_SYSINFO ) ;
      }
   }

   markmemory( TSD->mem_tsd, TRC_SYSINFO );
   markmemory( TSD->var_tsd, TRC_SYSINFO );
   markmemory( TSD->stk_tsd, TRC_SYSINFO );
   markmemory( TSD->fil_tsd, TRC_SYSINFO );
   markmemory( TSD->itp_tsd, TRC_SYSINFO );
   markmemory( TSD->tra_tsd, TRC_SYSINFO );
   markmemory( TSD->err_tsd, TRC_SYSINFO );
   if (TSD->vms_tsd )
      markmemory( TSD->vms_tsd, TRC_SYSINFO );
   markmemory( TSD->bui_tsd, TRC_SYSINFO );
   if (TSD->vmf_tsd )
      markmemory( TSD->vmf_tsd, TRC_SYSINFO );
   markmemory( TSD->lib_tsd, TRC_SYSINFO );
   if (TSD->rex_tsd )
      markmemory( TSD->rex_tsd, TRC_SYSINFO );
   markmemory( TSD->shl_tsd, TRC_SYSINFO );
   markmemory( TSD->mat_tsd, TRC_SYSINFO );
   if (TSD->cli_tsd )
      markmemory( TSD->cli_tsd, TRC_SYSINFO );
   markmemory( TSD->arx_tsd, TRC_SYSINFO );
   markmemory( TSD->mt_tsd, TRC_SYSINFO );
}
#endif


sysinfobox *creat_sysinfo( const tsd_t *TSD, streng *envir )
{
   sysinfobox *sinfo;

   sinfo = (sysinfobox *)MallocTSD( sizeof(sysinfobox) );
   sinfo->environment = envir;
   sinfo->tracing = DEFAULT_TRACING;
   sinfo->interactive = DEFAULT_INT_TRACING;
   sinfo->previous = NULL;
   sinfo->invoked = INVO_COMMAND;
   sinfo->input_file = NULL;
   sinfo->input_fp = NULL;
   sinfo->script_exit = NULL ;
   sinfo->hooks = 0;
   sinfo->callstack = (nodeptr *)MallocTSD( sizeof( nodeptr ) * 10 );
   sinfo->result = NULL;
   sinfo->cstackcnt = 0;
   sinfo->cstackmax = 10;
   sinfo->trace_override = 0;
   sinfo->ctrlcounter = 0;
   memset( &sinfo->tree, 0, sizeof( sinfo->tree ) );

   return sinfo;
}
/*
 * The following two functions are used to set and retrieve the value of
 * the global TSD
 */
void setGlobalTSD( const tsd_t *TSD)
{
   __regina_global_TSD = TSD;
}

const tsd_t *getGlobalTSD( void )
{
   return __regina_global_TSD;
}

#if !defined(RXLIB) && !defined(VMS)

static void NoAPI( void )
{
   fprintf (stderr, "Warning: SAA API not compiled into interpreter\n" ) ;
}

int hookup( tsd_t *TSD, int dummy )
{
   /* This should never happen, if we don't have support for SAA API,
    * Then we should never get a system exit!
    */
   assert( 0 ) ;
   return 1 ;  /* to keep compiler happy */
}
int hookup_input( tsd_t *TSD, int dummy1, streng **dummy2 )
{
   /* This should never happen, if we don't have support for SAA API,
    * Then we should never get a system exit!
    */
   assert( 0 ) ;
   return 1 ;  /* to keep compiler happy */
}
int hookup_input_output( tsd_t *TSD, int dummy1, const streng *dummy2, streng **dummy3 )
{
   /* This should never happen, if we don't have support for SAA API,
    * Then we should never get a system exit!
    */
   assert( 0 ) ;
   return 1 ;  /* to keep compiler happy */
}
int hookup_output( tsd_t *TSD, int dummy1, const streng *dummy2 )
{
   /* This should never happen, if we don't have support for SAA API,
    * Then we should never get a system exit!
    */
   assert( 0 ) ;
   return 1 ;  /* to keep compiler happy */
}
int hookup_output2( tsd_t *TSD, int dummy1, const streng *dummy2, const streng *dummy3 )
{
   /* This should never happen, if we don't have support for SAA API,
    * Then we should never get a system exit!
    */
   assert( 0 ) ;
   return 1 ;  /* to keep compiler happy */
}

static void Exit( const tsd_t *TSD )
{
   /*
    * cheat about the const, we go away anyway :-)
    */
   jump_interpreter_exit( ( tsd_t * ) TSD, 1 );
}

streng *call_unknown_external( tsd_t *TSD, const streng *dummy1, cparamboxptr dummy2, char dummy3 )
{
   NoAPI();
   Exit( TSD ) ;
   return NULL;
}

streng *call_known_external( tsd_t *TSD, const struct entry_point *dummy1, cparamboxptr dummy2, char dummy3 )
{
   NoAPI();
   Exit( TSD ) ;
   return NULL;
}


streng *SubCom( tsd_t *TSD, const streng *dummy1, const streng *dummy2, int *dummy3 )
{
   NoAPI();
   Exit( TSD ) ;
   return NULL;
}

int IfcHaveFunctionExit(const tsd_t *TSD)
{
   return(0);
}

#endif
