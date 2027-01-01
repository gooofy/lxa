/*
 * Path Navigation Test
 * 
 * Tests Amiga path navigation semantics:
 *   - Relative paths (no colon)
 *   - Parent directory navigation with /
 *   - Multiple parent levels with //
 *   - Lock() resolution with current directory context
 *   - NameFromLock() returning correct Amiga paths
 */

#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <inline/exec.h>
#include <inline/dos.h>

extern struct DosLibrary *DOSBase;
extern struct ExecBase *SysBase;

/* Helper to print a string */
static void print(const char *s)
{
    BPTR out = Output();
    LONG len = 0;
    const char *p = s;
    while (*p++) len++;
    Write(out, (CONST APTR)s, len);
}

static int errors = 0;

static void fail(const char *s)
{
    errors++;
    print(s);
}

/* The SYS: volume is called "SYS" on lxa and "System" on AmigaOS: print
 * NameFromLock() results relative to the volume root (":dir/sub"). */
static void print_path(const char *path)
{
    const char *p = path;
    while (*p && *p != ':') p++;
    print(*p ? p : path);
}

static BOOL is_path(const char *path, const char *wanted)
{
    while (*path && *path != ':') path++;
    while (*path && *path == *wanted) {
        path++;
        wanted++;
    }
    return *path == *wanted;
}

/* Prints the current directory's path, which has to be `wanted` */
static void print_curdir(const char *prefix, const char *wanted)
{
    BPTR lock = CurrentDir(0);
    CurrentDir(lock);  /* Restore */
    
    print(prefix);
    
    if (lock) {
        char buf[256];
        if (NameFromLock(lock, (STRPTR)buf, sizeof(buf))) {
            print_path(buf);
            print("\n");
            if (!is_path(buf, wanted))
                fail("  FAIL: This is another directory\n");
        } else {
            fail("  FAIL: NameFromLock failed\n");
        }
    } else {
        fail("  FAIL: no current directory\n");
    }
}

/* each of them, whatever is left of the others; FALSE if one is still there */
static BOOL delete_all(void)
{
    BOOL deleted = DeleteFile((CONST_STRPTR)"SYS:TestDir/SubDir") != 0;

    if (!DeleteFile((CONST_STRPTR)"SYS:TestDir"))
        deleted = FALSE;
    if (!DeleteFile((CONST_STRPTR)"SYS:SiblingDir"))
        deleted = FALSE;
    return deleted;
}

int main(void)
{
    BPTR lock, oldDir;
    char buf[256];
    
    print("Path Navigation Test\n");
    print("====================\n\n");
    
    /* Start at SYS: */
    lock = Lock((CONST_STRPTR)"SYS:", SHARED_LOCK);
    if (!lock) {
        print("ERROR: Could not lock SYS:\n");
        return 1;
    }
    oldDir = CurrentDir(lock);
    UnLock(oldDir);  /* Release old dir */
    
    print_curdir("Initial directory: ", ":");
    delete_all();       /* what a run that was ended has left */
    
    /* Test 1: Create a test directory structure */
    print("\nTest 1: Creating test directories...\n");
    lock = CreateDir((CONST_STRPTR)"TestDir");
    if (lock) {
        UnLock(lock);
        print("  Created TestDir\n");
    } else {
        fail("  ERROR: Could not create TestDir\n");
    }
    
    lock = Lock((CONST_STRPTR)"TestDir", SHARED_LOCK);
    if (lock) {
        oldDir = CurrentDir(lock);
        UnLock(oldDir);
        
        BPTR sub = CreateDir((CONST_STRPTR)"SubDir");
        if (sub) {
            UnLock(sub);
            print("  Created TestDir/SubDir\n");
        } else {
            fail("  ERROR: Could not create TestDir/SubDir\n");
        }
        
        /* Go back to SYS: */
        lock = Lock((CONST_STRPTR)"SYS:", SHARED_LOCK);
        if (lock) {
            oldDir = CurrentDir(lock);
            UnLock(oldDir);
        }
    }
    
    /* Test 2: Navigate down with relative paths */
    print("\nTest 2: Navigate down (relative paths)...\n");
    print_curdir("  Start: ", ":");
    
    lock = Lock((CONST_STRPTR)"TestDir", SHARED_LOCK);
    if (lock) {
        oldDir = CurrentDir(lock);
        UnLock(oldDir);
        print_curdir("  After cd TestDir: ", ":TestDir");
        
        lock = Lock((CONST_STRPTR)"SubDir", SHARED_LOCK);
        if (lock) {
            oldDir = CurrentDir(lock);
            UnLock(oldDir);
            print_curdir("  After cd SubDir: ", ":TestDir/SubDir");
        } else {
            fail("  ERROR: Could not Lock SubDir\n");
        }
    } else {
        fail("  ERROR: Could not Lock TestDir\n");
    }
    
    /* Test 3: Navigate up with single / */
    print("\nTest 3: Navigate up with / (single parent)...\n");
    print_curdir("  Start: ", ":TestDir/SubDir");
    
    lock = Lock((CONST_STRPTR)"/", SHARED_LOCK);
    if (lock) {
        if (NameFromLock(lock, (STRPTR)buf, sizeof(buf))) {
            print("  Lock(\"/\") => ");
            print_path(buf);
            print("\n");
            
            if (is_path(buf, ":TestDir")) {
                print("  PASS: Path is absolute\n");
            } else {
                fail("  FAIL: Path should be that of TestDir\n");
            }
        } else {
            fail("  FAIL: NameFromLock failed\n");
        }
        oldDir = CurrentDir(lock);
        UnLock(oldDir);
        print_curdir("  After cd /: ", ":TestDir");
    } else {
        fail("  ERROR: Could not Lock /\n");
    }
    
    /* Test 4: Navigate up with // (two levels) */
    print("\nTest 4: Navigate up with // (two parents)...\n");
    
    /* First go to TestDir/SubDir */
    lock = Lock((CONST_STRPTR)"SYS:TestDir/SubDir", SHARED_LOCK);
    if (lock) {
        oldDir = CurrentDir(lock);
        UnLock(oldDir);
        print_curdir("  Start: ", ":TestDir/SubDir");
        
        lock = Lock((CONST_STRPTR)"//", SHARED_LOCK);
        if (lock) {
            if (NameFromLock(lock, (STRPTR)buf, sizeof(buf))) {
                print("  Lock(\"//\") => ");
                print_path(buf);
                print("\n");
                
                if (is_path(buf, ":")) {
                    print("  PASS: At volume root\n");
                } else {
                    fail("  FAIL: Path should be the volume's root\n");
                }
            } else {
                fail("  FAIL: NameFromLock failed\n");
            }
            oldDir = CurrentDir(lock);
            UnLock(oldDir);
            print_curdir("  After cd //: ", ":");
        } else {
            fail("  ERROR: Could not Lock //\n");
        }
    } else {
        fail("  ERROR: Could not Lock SYS:TestDir/SubDir\n");
    }
    
    /* Test 5: Navigate with combined path (/ + relative) */
    print("\nTest 5: Combined path (/Sibling)...\n");
    
    /* Go to TestDir */
    lock = Lock((CONST_STRPTR)"SYS:TestDir", SHARED_LOCK);
    if (lock) {
        oldDir = CurrentDir(lock);
        UnLock(oldDir);
        print_curdir("  Start: ", ":TestDir");
        
        /* Create a sibling */
        lock = Lock((CONST_STRPTR)"SYS:", SHARED_LOCK);
        if (lock) {
            oldDir = CurrentDir(lock);
            UnLock(oldDir);
            
            BPTR sibling = CreateDir((CONST_STRPTR)"SiblingDir");
            if (sibling) {
                UnLock(sibling);
                print("  Created SiblingDir\n");
            } else {
                fail("  ERROR: Could not create SiblingDir\n");
            }
            
            /* Go back to TestDir */
            lock = Lock((CONST_STRPTR)"TestDir", SHARED_LOCK);
            if (lock) {
                oldDir = CurrentDir(lock);
                UnLock(oldDir);
            }
        }
        
        /* Now try /SiblingDir (go up one, then into SiblingDir) */
        lock = Lock((CONST_STRPTR)"/SiblingDir", SHARED_LOCK);
        if (lock) {
            if (NameFromLock(lock, (STRPTR)buf, sizeof(buf))) {
                print("  Lock(\"/SiblingDir\") => ");
                print_path(buf);
                print("\n");
                if (is_path(buf, ":SiblingDir")) {
                    print("  PASS: Combined parent + relative path works\n");
                } else {
                    fail("  FAIL: Path should be that of SiblingDir\n");
                }
            } else {
                fail("  FAIL: NameFromLock failed\n");
            }
            UnLock(lock);
        } else {
            fail("  ERROR: Could not Lock /SiblingDir\n");
        }
    } else {
        fail("  ERROR: Could not Lock SYS:TestDir\n");
    }
    
    /* Cleanup */
    print("\nCleanup...\n");
    lock = Lock((CONST_STRPTR)"SYS:", SHARED_LOCK);
    if (lock) {
        oldDir = CurrentDir(lock);
        UnLock(oldDir);
    }
    
    if (!delete_all()) {
        fail("  ERROR: Could not delete the directories\n");
    }
    
    if (errors) {
        print("\nFAIL\n");
        return 10;
    }
    print("\nPASS\n");
    return 0;
}
