/*
 * Test for DOS character I/O functions: FGetC, FPutC, UnGetC, PutStr, WriteChars, FGets, FPuts
 */

#include <exec/types.h>
#include <dos/dos.h>
#include <clib/dos_protos.h>
#include <clib/exec_protos.h>

#include <stdio.h>
#include <string.h>

static int errors = 0;

static void check(BOOL right, const char *what)
{
    if (!right) {
        errors++;
        printf("FAIL: %s\n", what);
    }
}

/* `what' passed if nothing has failed since there were `before' errors */
static void passed(const char *what, int before)
{
    printf("%s test %s\n", what, errors == before ? "PASSED" : "FAILED");
}

/* Test FPutC and FGetC */
void test_fputc_fgetc(void)
{
    int before = errors;
    BPTR fh;
    LONG ch;
    int got = 0;
    
    printf("=== FPutC/FGetC Tests ===\n");
    
    /* Write characters to file */
    fh = Open((CONST_STRPTR)"T:testfile.txt", MODE_NEWFILE);
    if (!fh)
    {
        check(FALSE, "Cannot open file for writing");
        return;
    }
    
    /* Write individual characters */
    check(FPutC(fh, 'H') == 'H', "FPutC");
    check(FPutC(fh, 'e') == 'e', "FPutC");
    check(FPutC(fh, 'l') == 'l', "FPutC");
    check(FPutC(fh, 'l') == 'l', "FPutC");
    check(FPutC(fh, 'o') == 'o', "FPutC");
    check(FPutC(fh, '\n') == '\n', "FPutC");
    
    Close(fh);
    printf("Wrote 'Hello\\n' using FPutC\n");
    
    /* Read characters back */
    fh = Open((CONST_STRPTR)"T:testfile.txt", MODE_OLDFILE);
    if (!fh)
    {
        check(FALSE, "Cannot open file for reading");
        return;
    }
    
    printf("Reading back with FGetC: ");
    while ((ch = FGetC(fh)) != -1)
    {
        check(got < 6 && ch == "Hello\n"[got], "another character than the one written");
        got++;
        if (ch == '\n')
            printf("\\n");
        else
            printf("%c", (char)ch);
    }
    printf("\n");
    check(got == 6, "not as many characters as written");
    
    Close(fh);
    passed("FPutC/FGetC", before);
}

/* Test UnGetC */
void test_ungetc(void)
{
    int before = errors;
    BPTR fh;
    LONG ch;
    
    printf("\n=== UnGetC Tests ===\n");
    
    /* Create a test file */
    fh = Open((CONST_STRPTR)"T:testfile.txt", MODE_NEWFILE);
    if (!fh)
    {
        check(FALSE, "Cannot create test file");
        return;
    }
    check(FPuts(fh, (CONST_STRPTR)"ABC") == 0, "FPuts");
    Close(fh);
    
    /* Read and unget */
    fh = Open((CONST_STRPTR)"T:testfile.txt", MODE_OLDFILE);
    if (!fh)
    {
        check(FALSE, "Cannot open test file");
        return;
    }
    
    /* Read first char */
    ch = FGetC(fh);
    printf("First FGetC: %c\n", (char)ch);
    check(ch == 'A', "FGetC");
    
    /* Push it back */
    check(UnGetC(fh, ch) != 0, "UnGetC");
    printf("UnGetC(%c) called\n", (char)ch);
    
    /* Read again - should get the same char */
    ch = FGetC(fh);
    printf("FGetC after UnGetC: %c\n", (char)ch);
    check(ch == 'A', "FGetC after UnGetC");
    
    /* Continue reading */
    ch = FGetC(fh);
    printf("Next FGetC: %c\n", (char)ch);
    check(ch == 'B', "FGetC of the second character");
    
    ch = FGetC(fh);
    printf("Next FGetC: %c\n", (char)ch);
    check(ch == 'C', "FGetC of the third character");
    check(FGetC(fh) == -1, "FGetC at the end");
    
    Close(fh);
    passed("UnGetC", before);
}

/* Test PutStr and WriteChars */
void test_putstr_writechars(void)
{
    int before = errors;
    printf("\n=== PutStr/WriteChars Tests ===\n");
    
    /* PutStr/WriteChars use dos.library's buffered Output(); printf uses
     * its own stdio buffer.  Flush both so the order is deterministic. */
    fflush(stdout);

    /* PutStr writes to Output() */
    check(PutStr((CONST_STRPTR)"PutStr output line\n") == 0, "PutStr");
    
    /* WriteChars writes specified number of chars to Output() */
    check(WriteChars((CONST_STRPTR)"WriteChars: ", 12) == 12, "WriteChars");
    check(WriteChars((CONST_STRPTR)"Hello World!\n", 13) == 13, "WriteChars");
    Flush(Output());
    
    passed("PutStr/WriteChars", before);
}

/* Test FGets and FPuts (already implemented but verify) */
void test_fgets_fputs(void)
{
    int before = errors;
    BPTR fh;
    UBYTE buffer[256];
    static const char *lines[] = { "Line one", "Line two", "Line three" };
    int got = 0;
    
    printf("\n=== FGets/FPuts Tests ===\n");
    
    /* Write multiple lines */
    fh = Open((CONST_STRPTR)"T:testfile.txt", MODE_NEWFILE);
    if (!fh)
    {
        check(FALSE, "Cannot create test file");
        return;
    }
    
    check(FPuts(fh, (CONST_STRPTR)"Line one\n") == 0, "FPuts");
    check(FPuts(fh, (CONST_STRPTR)"Line two\n") == 0, "FPuts");
    check(FPuts(fh, (CONST_STRPTR)"Line three\n") == 0, "FPuts");
    Close(fh);
    printf("Wrote 3 lines using FPuts\n");
    
    /* Read lines back */
    fh = Open((CONST_STRPTR)"T:testfile.txt", MODE_OLDFILE);
    if (!fh)
    {
        check(FALSE, "Cannot open test file");
        return;
    }
    
    printf("Reading back with FGets:\n");
    while (FGets(fh, buffer, sizeof(buffer)))
    {
        /* Remove newline for display */
        int len = strlen((char *)buffer);
        if (len > 0 && buffer[len-1] == '\n')
            buffer[len-1] = '\0';
        printf("  Got: '%s'\n", buffer);
        check(got < 3 && strcmp((char *)buffer, lines[got]) == 0, "another line than the one written");
        got++;
    }
    check(got == 3, "not as many lines as written");
    
    Close(fh);
    passed("FGets/FPuts", before);
}

int main(int argc, char **argv)
{
    test_fputc_fgetc();
    test_ungetc();
    test_putstr_writechars();
    test_fgets_fputs();
    
    /* Cleanup */
    check(DeleteFile((CONST_STRPTR)"T:testfile.txt"), "DeleteFile");
    
    printf("\nAll character I/O tests completed.\n");
    return errors ? 10 : 0;
}
