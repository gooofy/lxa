/*
 * Test for DOS path utility functions: FilePart, PathPart, AddPart
 */

#include <exec/types.h>
#include <dos/dos.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>

#include <stdio.h>
#include <string.h>

static int errors = 0;

/* `what' gave `result'; wanted: what AmigaOS 3.1 gives */
static void show(const char *what, STRPTR result, const char *wanted)
{
    printf("%s = \"%s\"\n", what, result);
    if (strcmp((char *)result, wanted) != 0) {
        errors++;
        printf("FAIL: \"%s\" expected\n", wanted);
    }
}

static void show_added(const char *what, BOOL result, UBYTE *buffer, const char *wanted)
{
    printf("%s = %s, result=\"%s\"\n", what, result ? "TRUE" : "FALSE", buffer);
    if (!result || strcmp((char *)buffer, wanted) != 0) {
        errors++;
        printf("FAIL: TRUE and \"%s\" expected\n", wanted);
    }
}

/* Test FilePart */
void test_filepart(void)
{
    STRPTR result;
    
    printf("=== FilePart Tests ===\n");
    
    /* Simple filename */
    result = FilePart((CONST_STRPTR)"foo");
    show("FilePart(\"foo\")", result, "foo");
    
    /* Path with slash */
    result = FilePart((CONST_STRPTR)"dir/file");
    show("FilePart(\"dir/file\")", result, "file");
    
    /* Path with multiple slashes */
    result = FilePart((CONST_STRPTR)"a/b/c/file.txt");
    show("FilePart(\"a/b/c/file.txt\")", result, "file.txt");
    
    /* Path with volume */
    result = FilePart((CONST_STRPTR)"SYS:C/dir");
    show("FilePart(\"SYS:C/dir\")", result, "dir");
    
    /* Just volume */
    result = FilePart((CONST_STRPTR)"SYS:");
    show("FilePart(\"SYS:\")", result, "");
    
    /* Volume and file */
    result = FilePart((CONST_STRPTR)"SYS:file");
    show("FilePart(\"SYS:file\")", result, "file");
    
    /* Trailing slash */
    result = FilePart((CONST_STRPTR)"dir/subdir/");
    show("FilePart(\"dir/subdir/\")", result, "");
    
    /* Empty string */
    result = FilePart((CONST_STRPTR)"");
    show("FilePart(\"\")", result, "");
}

/* Test PathPart */
void test_pathpart(void)
{
    STRPTR result;
    
    printf("\n=== PathPart Tests ===\n");
    
    /* Simple filename - returns start (whole thing is filename) */
    result = PathPart((CONST_STRPTR)"foo");
    show("PathPart(\"foo\")", result, "foo");
    
    /* Path with slash - returns pointer to slash */
    result = PathPart((CONST_STRPTR)"dir/file");
    show("PathPart(\"dir/file\")", result, "/file");
    
    /* Multiple slashes - returns pointer to last slash */
    result = PathPart((CONST_STRPTR)"a/b/c/file.txt");
    show("PathPart(\"a/b/c/file.txt\")", result, "/file.txt");
    
    /* Volume path */
    result = PathPart((CONST_STRPTR)"SYS:file");
    show("PathPart(\"SYS:file\")", result, "file");
    
    /* Volume with subdirs */
    result = PathPart((CONST_STRPTR)"SYS:C/dir/file");
    show("PathPart(\"SYS:C/dir/file\")", result, "/file");
    
    /* Just volume */
    result = PathPart((CONST_STRPTR)"SYS:");
    show("PathPart(\"SYS:\")", result, "");
}

/* Test AddPart */
void test_addpart(void)
{
    UBYTE buffer[256];
    BOOL result;
    
    printf("\n=== AddPart Tests ===\n");
    
    /* Simple path + filename */
    strcpy((char *)buffer, "dir");
    result = AddPart(buffer, (CONST_STRPTR)"file", sizeof(buffer));
    show_added("AddPart(\"dir\", \"file\")", result, buffer, "dir/file");
    
    /* Path with trailing slash */
    strcpy((char *)buffer, "dir/");
    result = AddPart(buffer, (CONST_STRPTR)"file", sizeof(buffer));
    show_added("AddPart(\"dir/\", \"file\")", result, buffer, "dir/file");
    
    /* Volume alone */
    strcpy((char *)buffer, "SYS:");
    result = AddPart(buffer, (CONST_STRPTR)"file", sizeof(buffer));
    show_added("AddPart(\"SYS:\", \"file\")", result, buffer, "SYS:file");
    
    /* Empty dirname */
    strcpy((char *)buffer, "");
    result = AddPart(buffer, (CONST_STRPTR)"file", sizeof(buffer));
    show_added("AddPart(\"\", \"file\")", result, buffer, "file");
    
    /* Nested path */
    strcpy((char *)buffer, "SYS:C/Dir");
    result = AddPart(buffer, (CONST_STRPTR)"subfile.txt", sizeof(buffer));
    show_added("AddPart(\"SYS:C/Dir\", \"subfile.txt\")", result, buffer, "SYS:C/Dir/subfile.txt");
    
    /* Buffer too small */
    strcpy((char *)buffer, "path");
    result = AddPart(buffer, (CONST_STRPTR)"very_long_filename_that_wont_fit", 10);
    printf("AddPart(\"path\", \"very_long...\", 10) = %s (expected FALSE)\n",
           result ? "TRUE" : "FALSE");
    if (result || strcmp((char *)buffer, "path") != 0) {
        errors++;
        printf("FAIL: FALSE and an unchanged buffer expected\n");
    }
}

int main(int argc, char **argv)
{
    test_filepart();
    test_pathpart();
    test_addpart();
    
    printf("\nDone.\n");
    return errors ? 10 : 0;
}
