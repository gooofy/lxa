/*
 * Phase 3 Integration Test: Lock and Examine APIs
 * 
 * Tests:
 *   - Lock() / UnLock()
 *   - Examine()
 *   - ExNext()
 *   - DupLock()
 *   - ParentDir()
 *   - CurrentDir()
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

/* entries of our own, so that the directory has some wherever the program runs */
static CONST_STRPTR entries[] = { (CONST_STRPTR)"lock_examine.1", (CONST_STRPTR)"lock_examine.2", (CONST_STRPTR)"lock_examine.3" };
#define ENTRIES 3

static BOOL is_entry(const char *name, int i)
{
    const char *entry = (const char *)entries[i];

    while (*name && *name == *entry) {
        name++;
        entry++;
    }
    return *name == *entry;
}

int main(void)
{
    struct FileInfoBlock *fib;
    BPTR lock, dupLock, parentLock;
    LONG found[ENTRIES] = { 0, 0, 0 };
    BOOL each_once = TRUE;
    int i;
    
    print("Lock/Examine Test\n");
    print("=================\n\n");
    
    /* Allocate FileInfoBlock - must be longword aligned */
    fib = (struct FileInfoBlock *)AllocMem(sizeof(struct FileInfoBlock), MEMF_CLEAR);
    if (!fib) {
        print("ERROR: Failed to allocate FileInfoBlock\n");
        return 1;
    }
    
    /* Test 1: Lock the current directory ("" - "." is an ordinary name in AmigaDOS) */
    print("Test 1: Lock(\"\") - the current directory\n");
    lock = Lock((CONST_STRPTR)"", SHARED_LOCK);
    if (!lock) {
        print("ERROR: Lock(\"\") failed\n");
        FreeMem(fib, sizeof(struct FileInfoBlock));
        return 1;
    }
    print("  Lock obtained: OK\n");
    
    /* Test 2: Examine the lock */
    print("\nTest 2: Examine()\n");
    if (!Examine(lock, fib)) {
        print("ERROR: Examine() failed\n");
        UnLock(lock);
        FreeMem(fib, sizeof(struct FileInfoBlock));
        return 1;
    }
    
    print("  Type: ");
    if (fib->fib_DirEntryType > 0) {
        print("Directory\n");
    } else {
        fail("File\n  ERROR: The current directory is no directory\n");
    }
    
    print("  Name: ");
    /* fib_FileName is a null-terminated C string (not BSTR despite historical confusion) */
    print((char *)fib->fib_FileName);
    print("\n");
    print("  Examine: OK\n");
    
    /* Test 3: ExNext - iterate directory entries */
    print("\nTest 3: ExNext() - Directory listing:\n");
    for (i = 0; i < ENTRIES; i++) {
        BPTR fh = Open(entries[i], MODE_NEWFILE);

        if (fh) {
            Close(fh);
        } else {
            fail("  ERROR: Could not create a file\n");
        }
    }
    /* the order is the file system's */
    while (ExNext(lock, fib)) {
        for (i = 0; i < ENTRIES; i++) {
            if (is_entry((char *)fib->fib_FileName, i)) {
                found[i]++;
            }
        }
    }
    if (IoErr() != ERROR_NO_MORE_ENTRIES) {
        fail("  ERROR: ExNext() did not end with ERROR_NO_MORE_ENTRIES\n");
    }
    for (i = 0; i < ENTRIES; i++) {
        DeleteFile(entries[i]);
        if (found[i] != 1) {
            each_once = FALSE;
        }
    }
    if (each_once) {
        print("  Found multiple entries: OK\n");
    } else {
        fail("  ERROR: Not each of our files was found once\n");
    }
    print("  ExNext: OK\n");
    
    /* Test 4: DupLock */
    print("\nTest 4: DupLock()\n");
    dupLock = DupLock(lock);
    if (!dupLock) {
        fail("  ERROR: DupLock() failed\n");
    } else {
        print("  Duplicate lock obtained: OK\n");
        UnLock(dupLock);
        print("  Duplicate unlocked: OK\n");
    }
    
    /* Test 5: ParentDir */
    print("\nTest 5: ParentDir()\n");
    parentLock = ParentDir(lock);
    if (!parentLock) {
        fail("  ERROR: ParentDir() failed\n");
    } else {
        print("  Parent lock obtained: OK\n");
        
        /* Examine the parent */
        if (Examine(parentLock, fib)) {
            print("  Parent name: ");
            if (fib->fib_FileName[0]) {
                print((char *)fib->fib_FileName);
            } else {
                print("(root)");
            }
            print("\n");
        } else {
            fail("  ERROR: Examine() of the parent failed\n");
        }
        UnLock(parentLock);
    }
    
    /* Test 6: CurrentDir */
    print("\nTest 6: CurrentDir()\n");
    {
        BPTR oldDir;
        
        /* Set current directory to our lock */
        oldDir = CurrentDir(lock);
        print("  CurrentDir set: OK\n");
        
        /* Restore old dir */
        if (CurrentDir(oldDir) == lock) {
            print("  CurrentDir restored: OK\n");
        } else {
            fail("  ERROR: CurrentDir() did not return our lock\n");
        }
    }
    
    /* Cleanup */
    UnLock(lock);
    FreeMem(fib, sizeof(struct FileInfoBlock));
    
    if (errors) {
        print("\nSOME TESTS FAILED!\n");
        return 10;
    }
    print("\nAll tests passed!\n");
    return 0;
}
