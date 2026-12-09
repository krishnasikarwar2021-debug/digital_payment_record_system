/*
 * ============================================================================
 *  Digital Payment Record System   (Project 292, DCSE0151 - C Programming)
 *  SDG 8 (Decent Work and Economic Growth) / SDG 9 (Industry, Innovation
 *  and Infrastructure)
 *
 *  ACADEMIC SIMULATION ONLY.  No real payment, UPI, card, bank or network
 *  service is used.  The program only keeps RECORDS of simulated payments.
 *
 *  WALLET BALANCE RULE (used everywhere, documented once here):
 *    - The simulated wallet starts with INITIAL_WALLET_BALANCE.
 *    - Only payments whose method is "Digital Wallet" AND whose status is
 *      "Successful" reduce the wallet balance.
 *    - UPI / Debit Card payments and ALL failed payments never change it.
 *    - The balance is never stored.  It is CALCULATED from the transaction
 *      history each time it is needed, so displaying, searching or loading
 *      records can never deduct money a second time.
 *
 *  Build:  gcc -std=c11 -Wall -Wextra -pedantic -o dprs digital_payment_records.c
 *  Run  :  ./dprs
 * ============================================================================
 */

#include <stdio.h>    /* printf, fgets, fopen, fseek, ftell, rewind ...   */
#include <stdlib.h>   /* malloc, calloc, realloc, free, strtol, strtod    */
#include <string.h>   /* strlen, strcmp, strstr, strspn, snprintf helpers */
#include <ctype.h>    /* isdigit, isalnum, isprint, tolower               */
#include <math.h>     /* isfinite                                         */
#include <time.h>     /* time, localtime, strftime (default date/time)    */
#include <errno.h>    /* errno, ENOENT (missing-file detection)           */

/* ---------------------------- constants --------------------------------- */
#define ID_LEN               16      /* 15 characters + '\0'               */
#define NAME_LEN             41      /* 40 characters + '\0'               */
#define DESC_LEN             61
#define DATE_LEN             11      /* YYYY-MM-DD + '\0'                  */
#define TIME_LEN              6      /* HH:MM + '\0'                       */
#define LINE_LEN            512
#define INITIAL_CAPACITY      4      /* starting size of the dynamic array */
#define MAX_AMOUNT      1000000.00   /* upper limit for one payment        */
#define INITIAL_WALLET_BALANCE 10000.00
#define DATA_FILE   "transactions.txt"
#define TEMP_FILE   "transactions.tmp"
#define FIELD_SEP   '|'              /* separator in the text data file    */
#define FIELD_COUNT  10
#define TABLE_WIDTH  98
#define MONEY_EPS    0.005           /* tolerance for comparing money      */

/* ------------------- user-defined data types (Module 4) ----------------- */

/* enum: a named set of fixed choices instead of "magic numbers" */
typedef enum {
    METHOD_UPI        = 1,   /* simulated UPI                */
    METHOD_DEBIT_CARD = 2,   /* simulated debit card         */
    METHOD_WALLET     = 3    /* simulated digital wallet     */
} PaymentMethod;

typedef enum {
    STATUS_SUCCESS = 1,
    STATUS_FAILED  = 2
} TxnStatus;

/*
 * union: all members share the SAME memory, so only ONE is meaningful at a
 * time.  A payment uses exactly one method, so it needs exactly one kind of
 * reference.  (A struct would reserve memory for all three at once.)
 * Which member is "active" is decided by PaymentMethod.
 */
typedef union {
    char upiId[33];        /* when method == METHOD_UPI        e.g. asha@bank */
    char cardLast4[5];     /* when method == METHOD_DEBIT_CARD e.g. 4821      */
    char walletId[17];     /* when method == METHOD_WALLET     e.g. W1001     */
} PaymentRef;

/* struct: one payment record */
typedef struct {
    char          id[ID_LEN];
    char          payer[NAME_LEN];
    char          recipient[NAME_LEN];
    double        amount;
    PaymentMethod method;
    TxnStatus     status;
    char          date[DATE_LEN];
    char          time[TIME_LEN];
    PaymentRef    ref;            /* method-specific reference (union)      */
    char          description[DESC_LEN];
} Transaction;

/* Growable collection: a dynamic array of Transaction records */
typedef struct {
    Transaction *items;     /* heap memory                                  */
    int          count;     /* records currently stored                     */
    int          capacity;  /* records that fit before realloc is needed    */
    int          unsaved;   /* 1 if changes have not been written to file   */
} TransactionStore;

/* File-scope variable with internal linkage (storage class: static).
 * Set to 1 when the keyboard input stream ends (EOF) so loops cannot spin. */
static int inputClosed = 0;

/* --------------------------- prototypes --------------------------------- */
/* text helpers */
static void   trimText(char *s);
static int    equalsIgnoreCase(const char *a, const char *b);
static void   lowerCopy(char *dest, size_t size, const char *src);
static int    containsIgnoreCase(const char *text, const char *part);
/* validation */
static int    isValidText(const char *s, int required);
static int    isValidId(const char *s);
static int    isLeapYear(int year);
static int    isValidDate(const char *s);
static int    isValidTime(const char *s);
static int    isValidReference(PaymentMethod m, const char *s);
/* input */
static int    readLine(const char *prompt, char *buf, size_t size);
static int    promptLine(const char *prompt, char *buf, size_t size);
static int    readInt(const char *prompt, int *out);
static int    inputChoice(const char *prompt, int lo, int hi, int *out);
static int    inputText(const char *prompt, char *dest, size_t size, int required);
static int    inputAmount(double *out);
/* names */
static const char *methodName(PaymentMethod m);
static const char *statusName(TxnStatus s);
static const char *getReference(const Transaction *t);
static void   setReference(Transaction *t, const char *text);
/* money (call-by-value and call-by-reference) */
static double roundToCents(double value);
static void   applyToBalance(double *balance, const Transaction *t);
static double calculateWalletBalance(const TransactionStore *s);
static double calculateTotalPayments(const TransactionStore *s);
static int    countByStatus(const TransactionStore *s, TxnStatus st);
/* store (dynamic memory) */
static TransactionStore *createStore(void);
static int    growStore(TransactionStore *s);
static int    appendTransaction(TransactionStore *s, const Transaction *t);
static void   destroyStore(TransactionStore *s);
static int    findIndexById(const TransactionStore *s, const char *id);
static void   generateId(const TransactionStore *s, char *out);
static void   getCurrentDateTime(char *date, char *timeText);
/* display */
static void   displayMenu(void);
static void   printLine(void);
static void   printTableHeader(void);
static void   printTableRow(int number, const Transaction *t);
static void   printTransactionDetails(int number, const Transaction *t);
static void   printHistoryRecursive(const Transaction *items, int index, int count);
/* menu actions */
static void   addTransaction(TransactionStore *s);
static void   displayAllTransactions(const TransactionStore *s);
static void   searchTransactionById(const TransactionStore *s);
static void   searchTransactionByName(const TransactionStore *s);
static void   viewTransactionDetails(const TransactionStore *s);
static void   displayTransactionHistory(const TransactionStore *s);
static void   filterTransactions(const TransactionStore *s);
static void   displayWalletBalance(const TransactionStore *s);
static void   displaySummary(const TransactionStore *s);
/* files */
static int    saveTransactions(TransactionStore *s);
static int    parseRecordLine(char *line, Transaction *t);
static int    loadTransactions(TransactionStore *s);
static int    confirmExit(TransactionStore *s);

/* =========================================================================
 *  TEXT HELPERS  (Module 2: strings)
 * ========================================================================= */

/* Remove leading and trailing spaces/tabs/newlines from s (in place). */
static void trimText(char *s)
{
    size_t len = strlen(s);
    size_t start = 0;

    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    while (s[start] != '\0' && isspace((unsigned char)s[start])) {
        start++;
    }
    if (start > 0) {
        memmove(s, s + start, strlen(s + start) + 1);
    }
}

/* Case-insensitive equality (strcasecmp is not standard C, so we write it). */
static int equalsIgnoreCase(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return 0;
        }
        a++;
        b++;
    }
    return *a == *b;
}

/* Copy src into dest converted to lower case (dest never overflows). */
static void lowerCopy(char *dest, size_t size, const char *src)
{
    size_t i;
    for (i = 0; i + 1 < size && src[i] != '\0'; i++) {
        dest[i] = (char)tolower((unsigned char)src[i]);
    }
    dest[i] = '\0';
}

/* 1 if 'part' occurs anywhere inside 'text', ignoring case. */
static int containsIgnoreCase(const char *text, const char *part)
{
    char t[LINE_LEN];
    char p[LINE_LEN];

    if (part[0] == '\0') {
        return 0;
    }
    lowerCopy(t, sizeof t, text);
    lowerCopy(p, sizeof p, part);
    return strstr(t, p) != NULL;
}

/* =========================================================================
 *  VALIDATION  (Module 2: decisions, loops, logical operators)
 * ========================================================================= */

/* Text must be printable and must not contain the file separator '|'. */
static int isValidText(const char *s, int required)
{
    size_t i;

    if (required && s[0] == '\0') {
        return 0;
    }
    for (i = 0; s[i] != '\0'; i++) {
        if (!isprint((unsigned char)s[i]) || s[i] == FIELD_SEP) {
            return 0;
        }
    }
    return 1;
}

/* Transaction ID: 1-15 letters, digits, '-' or '_'. */
static int isValidId(const char *s)
{
    size_t i;
    size_t len = strlen(s);

    if (len == 0 || len >= ID_LEN) {
        return 0;
    }
    for (i = 0; i < len; i++) {
        if (!isalnum((unsigned char)s[i]) && s[i] != '-' && s[i] != '_') {
            return 0;
        }
    }
    return 1;
}

static int isLeapYear(int year)
{
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

/* Date must look like YYYY-MM-DD and be a real calendar date. */
static int isValidDate(const char *s)
{
    static const int daysInMonth[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int y, m, d, maxDay, i;

    if (strlen(s) != 10 || s[4] != '-' || s[7] != '-') {
        return 0;
    }
    for (i = 0; i < 10; i++) {
        if (i != 4 && i != 7 && !isdigit((unsigned char)s[i])) {
            return 0;
        }
    }
    if (sscanf(s, "%4d-%2d-%2d", &y, &m, &d) != 3) {
        return 0;
    }
    if (y < 2000 || y > 2100 || m < 1 || m > 12 || d < 1) {
        return 0;
    }
    maxDay = daysInMonth[m - 1];
    if (m == 2 && isLeapYear(y)) {
        maxDay = 29;
    }
    return d <= maxDay;
}

/* Time must look like HH:MM (24-hour clock). */
static int isValidTime(const char *s)
{
    int h, m;

    if (strlen(s) != 5 || s[2] != ':' ||
        !isdigit((unsigned char)s[0]) || !isdigit((unsigned char)s[1]) ||
        !isdigit((unsigned char)s[3]) || !isdigit((unsigned char)s[4])) {
        return 0;
    }
    if (sscanf(s, "%2d:%2d", &h, &m) != 2) {
        return 0;
    }
    return h >= 0 && h <= 23 && m >= 0 && m <= 59;
}

/* Reference is optional (empty is fine); otherwise it must match the method. */
static int isValidReference(PaymentMethod m, const char *s)
{
    size_t i;
    size_t len = strlen(s);

    if (len == 0) {
        return 1;
    }
    if (!isValidText(s, 0)) {
        return 0;
    }
    switch (m) {
    case METHOD_UPI:                           /* e.g. name@bank, max 32     */
        return len <= 32 && strchr(s, '@') != NULL && s[0] != '@';
    case METHOD_DEBIT_CARD:                    /* exactly 4 digits           */
        if (len != 4) {
            return 0;
        }
        for (i = 0; i < len; i++) {
            if (!isdigit((unsigned char)s[i])) {
                return 0;
            }
        }
        return 1;
    case METHOD_WALLET:                        /* letters/digits, max 16     */
        if (len > 16) {
            return 0;
        }
        for (i = 0; i < len; i++) {
            if (!isalnum((unsigned char)s[i])) {
                return 0;
            }
        }
        return 1;
    }
    return 0;
}

/* =========================================================================
 *  SAFE INPUT  (no gets(); bounded fgets; no infinite loops on bad input)
 * ========================================================================= */

/*
 * Read one line into buf (at most size-1 characters).
 * Returns  1 = OK,   0 = line was too long (discarded),   -1 = end of input.
 */
static int readLine(const char *prompt, char *buf, size_t size)
{
    size_t len;

    if (prompt != NULL) {
        printf("%s", prompt);
        fflush(stdout);
    }
    if (fgets(buf, (int)size, stdin) == NULL) {
        buf[0] = '\0';
        return -1;
    }
    len = strlen(buf);
    if (len > 0 && buf[len - 1] == '\n') {
        buf[len - 1] = '\0';
    } else {
        /* No newline: either the line was too long or the file ended. */
        int ch;
        int extra = 0;
        while ((ch = getchar()) != '\n' && ch != EOF) {
            extra = 1;
        }
        if (extra) {
            buf[0] = '\0';
            printf("Error: input too long (maximum %zu characters).\n", size - 1);
            return 0;
        }
    }
    trimText(buf);
    return 1;
}

/* Like readLine but repeats on "too long" and lets the user type "cancel".
 * Returns 1 = got text, 0 = cancelled or input closed. */
static int promptLine(const char *prompt, char *buf, size_t size)
{
    for (;;) {
        int r = readLine(prompt, buf, size);
        if (r < 0) {
            inputClosed = 1;
            return 0;
        }
        if (r == 0) {
            continue;
        }
        if (equalsIgnoreCase(buf, "cancel")) {
            printf("Cancelled.\n");
            return 0;
        }
        return 1;
    }
}

/* Read a non-negative whole number (used for the main menu).
 * Pointer parameter 'out' = call-by-reference.  Returns 1 on success. */
static int readInt(const char *prompt, int *out)
{
    char buf[32];
    char *end;
    long v;
    int r = readLine(prompt, buf, sizeof buf);

    if (r < 0) {
        inputClosed = 1;
        return 0;
    }
    if (r == 0 || buf[0] == '\0') {
        return 0;
    }
    v = strtol(buf, &end, 10);
    if (*end != '\0' || v < 0 || v > 1000000L) {
        return 0;
    }
    *out = (int)v;
    return 1;
}

/* Ask until the user enters a whole number between lo and hi. */
static int inputChoice(const char *prompt, int lo, int hi, int *out)
{
    char buf[16];
    char *end;
    long v;

    for (;;) {
        if (!promptLine(prompt, buf, sizeof buf)) {
            return 0;
        }
        v = strtol(buf, &end, 10);
        if (buf[0] != '\0' && *end == '\0' && v >= lo && v <= hi) {
            *out = (int)v;
            return 1;
        }
        printf("Error: please enter a number from %d to %d.\n", lo, hi);
    }
}

/* Ask for text until valid. */
static int inputText(const char *prompt, char *dest, size_t size, int required)
{
    for (;;) {
        if (!promptLine(prompt, dest, size)) {
            return 0;
        }
        if (isValidText(dest, required)) {
            return 1;
        }
        if (required && dest[0] == '\0') {
            printf("Error: this field cannot be empty.\n");
        } else {
            printf("Error: use printable characters only, and not '%c'.\n", FIELD_SEP);
        }
    }
}

/* Ask for a positive amount, at most MAX_AMOUNT, rounded to 2 decimals. */
static int inputAmount(double *out)
{
    char buf[32];
    char *end;
    double v;

    for (;;) {
        if (!promptLine("Amount (Rs.): ", buf, sizeof buf)) {
            return 0;
        }
        if (buf[0] == '\0' || strspn(buf, "0123456789.+-") != strlen(buf)) {
            printf("Error: amount must be a number such as 250.50.\n");
            continue;
        }
        v = strtod(buf, &end);
        if (*end != '\0' || !isfinite(v)) {
            printf("Error: amount must be a number such as 250.50.\n");
            continue;
        }
        v = roundToCents(v);
        if (v <= 0.0) {
            printf("Error: amount must be greater than zero.\n");
            continue;
        }
        if (v > MAX_AMOUNT) {
            printf("Error: amount cannot exceed Rs. %.2f.\n", MAX_AMOUNT);
            continue;
        }
        *out = v;
        return 1;
    }
}

/* =========================================================================
 *  SMALL HELPERS FOR ENUMS / UNION
 * ========================================================================= */

static const char *methodName(PaymentMethod m)
{
    switch (m) {
    case METHOD_UPI:        return "UPI";
    case METHOD_DEBIT_CARD: return "Debit Card";
    case METHOD_WALLET:     return "Wallet";
    }
    return "Unknown";
}

static const char *statusName(TxnStatus s)
{
    switch (s) {
    case STATUS_SUCCESS: return "SUCCESS";
    case STATUS_FAILED:  return "FAILED";
    }
    return "Unknown";
}

/* Read the ACTIVE union member for this payment method. */
static const char *getReference(const Transaction *t)
{
    switch (t->method) {
    case METHOD_UPI:        return t->ref.upiId;
    case METHOD_DEBIT_CARD: return t->ref.cardLast4;
    case METHOD_WALLET:     return t->ref.walletId;
    }
    return "";
}

/* Write into the ACTIVE union member (the text was validated before). */
static void setReference(Transaction *t, const char *text)
{
    memset(&t->ref, 0, sizeof t->ref);
    switch (t->method) {
    case METHOD_UPI:
        snprintf(t->ref.upiId, sizeof t->ref.upiId, "%s", text);
        break;
    case METHOD_DEBIT_CARD:
        snprintf(t->ref.cardLast4, sizeof t->ref.cardLast4, "%s", text);
        break;
    case METHOD_WALLET:
        snprintf(t->ref.walletId, sizeof t->ref.walletId, "%s", text);
        break;
    }
}

/* =========================================================================
 *  MONEY CALCULATIONS  (Module 3: call-by-value / call-by-reference)
 * ========================================================================= */

/* CALL-BY-VALUE: receives a copy of 'value' and returns a new number. */
static double roundToCents(double value)
{
    long cents;

    if (value < 0) {
        return -roundToCents(-value);
    }
    if (value > 1.0e12) {          /* avoid overflow of long for huge input */
        return value;
    }
    cents = (long)(value * 100.0 + 0.5);
    return (double)cents / 100.0;
}

/* CALL-BY-REFERENCE: 'balance' is a pointer, so the caller's variable
 * itself is changed.  This is the single place where the wallet rule lives. */
static void applyToBalance(double *balance, const Transaction *t)
{
    if (t->status == STATUS_SUCCESS && t->method == METHOD_WALLET) {
        *balance -= t->amount;
    }
}

/* Balance = starting balance minus all successful wallet payments. */
static double calculateWalletBalance(const TransactionStore *s)
{
    double balance = INITIAL_WALLET_BALANCE;
    int i;

    for (i = 0; i < s->count; i++) {
        applyToBalance(&balance, &s->items[i]);
    }
    return roundToCents(balance);
}

/* Sum of all SUCCESSFUL payments (any method). */
static double calculateTotalPayments(const TransactionStore *s)
{
    double total = 0.0;
    int i;

    for (i = 0; i < s->count; i++) {
        if (s->items[i].status == STATUS_SUCCESS) {
            total += s->items[i].amount;
        }
    }
    return roundToCents(total);
}

static int countByStatus(const TransactionStore *s, TxnStatus st)
{
    int n = 0;
    int i;

    for (i = 0; i < s->count; i++) {
        if (s->items[i].status == st) {
            n++;
        }
    }
    return n;
}

/* =========================================================================
 *  DYNAMIC STORE  (Module 5: malloc, calloc, realloc, free)
 * ========================================================================= */

/* malloc for the store itself, calloc for the zero-filled record array. */
static TransactionStore *createStore(void)
{
    TransactionStore *s = malloc(sizeof *s);

    if (s == NULL) {
        return NULL;
    }
    s->items = calloc(INITIAL_CAPACITY, sizeof(Transaction));
    if (s->items == NULL) {
        free(s);                       /* clean up the partial allocation   */
        return NULL;
    }
    s->count = 0;
    s->capacity = INITIAL_CAPACITY;
    s->unsaved = 0;
    return s;
}

/* realloc: double the capacity.  The old pointer is kept until success so
 * the existing records are not lost if realloc fails. */
static int growStore(TransactionStore *s)
{
    int newCapacity = s->capacity * 2;
    Transaction *bigger = realloc(s->items, (size_t)newCapacity * sizeof(Transaction));

    if (bigger == NULL) {
        return 0;
    }
    s->items = bigger;
    s->capacity = newCapacity;
    return 1;
}

/* Copy one record to the end of the array (growing it when full). */
static int appendTransaction(TransactionStore *s, const Transaction *t)
{
    if (s->count == s->capacity && !growStore(s)) {
        return 0;
    }
    s->items[s->count] = *t;
    s->count++;
    return 1;
}

/* free: release every heap block. */
static void destroyStore(TransactionStore *s)
{
    if (s != NULL) {
        free(s->items);
        free(s);
    }
}

/* Linear search by ID (case-insensitive). Returns index or -1. */
static int findIndexById(const TransactionStore *s, const char *id)
{
    int i;

    for (i = 0; i < s->count; i++) {
        if (equalsIgnoreCase(s->items[i].id, id)) {
            return i;
        }
    }
    return -1;
}

/* Make IDs like TXN0001, TXN0002 ... skipping any that already exist.
 * 'counter' is a static local: it keeps its value between calls. */
static void generateId(const TransactionStore *s, char *out)
{
    static int counter = 0;

    do {
        counter++;
        snprintf(out, ID_LEN, "TXN%04d", counter);
    } while (findIndexById(s, out) >= 0);
}

/* Today's date and time from the computer clock (used as defaults). */
static void getCurrentDateTime(char *date, char *timeText)
{
    time_t now = time(NULL);
    struct tm *local = localtime(&now);

    if (local == NULL ||
        strftime(date, DATE_LEN, "%Y-%m-%d", local) == 0 ||
        strftime(timeText, TIME_LEN, "%H:%M", local) == 0) {
        snprintf(date, DATE_LEN, "2000-01-01");
        snprintf(timeText, TIME_LEN, "00:00");
    }
}

/* =========================================================================
 *  DISPLAY
 * ========================================================================= */

static void displayMenu(void)
{
    printf("\n===== DIGITAL PAYMENT RECORD SYSTEM (simulation) =====\n");
    printf(" 1. Add a new payment record\n");
    printf(" 2. Display all payment records\n");
    printf(" 3. Search transaction by ID\n");
    printf(" 4. Search transactions by payer/recipient name\n");
    printf(" 5. View complete details of a transaction\n");
    printf(" 6. Display transaction history (table)\n");
    printf(" 7. Filter by payment method or status\n");
    printf(" 8. Display simulated wallet balance\n");
    printf(" 9. Display transaction summary\n");
    printf("10. Save transaction records to file\n");
    printf("11. Load transaction records from file\n");
    printf("12. Exit\n");
}

static void printLine(void)
{
    int i;
    for (i = 0; i < TABLE_WIDTH; i++) {
        putchar('-');
    }
    putchar('\n');
}

static void printTableHeader(void)
{
    printLine();
    printf("%-4s %-15s %-14s %-14s %10s %-11s %-10s %-5s %-7s\n",
           "No.", "ID", "Payer", "Recipient", "Amount", "Method",
           "Date", "Time", "Status");
    printLine();
}

static void printTableRow(int number, const Transaction *t)
{
    printf("%-4d %-15s %-14.14s %-14.14s %10.2f %-11s %-10s %-5s %-7s\n",
           number, t->id, t->payer, t->recipient, t->amount,
           methodName(t->method), t->date, t->time, statusName(t->status));
}

static void printTransactionDetails(int number, const Transaction *t)
{
    printf("\n  Record No.    : %d\n", number);
    printf("  Transaction ID: %s\n", t->id);
    printf("  Payer         : %s\n", t->payer);
    printf("  Recipient     : %s\n", t->recipient);
    printf("  Amount        : Rs. %.2f\n", t->amount);
    printf("  Method        : %s (simulated)\n", methodName(t->method));
    printf("  Reference     : %s\n", getReference(t)[0] ? getReference(t) : "(none)");
    printf("  Date / Time   : %s %s\n", t->date, t->time);
    printf("  Status        : %s\n", statusName(t->status));
    printf("  Description   : %s\n", t->description[0] ? t->description : "(none)");
}

/*
 * RECURSION: print row 'index', then ask the same function to print the
 * rest.  Base case: index >= count (nothing left).  Each call moves one
 * step closer to the base case, so it always stops.
 * (Depth equals the number of records - fine for a student project.)
 */
static void printHistoryRecursive(const Transaction *items, int index, int count)
{
    if (index >= count) {
        return;
    }
    printTableRow(index + 1, &items[index]);
    printHistoryRecursive(items, index + 1, count);
}

/* =========================================================================
 *  MENU ACTIONS
 * ========================================================================= */

/* 1. Add a payment record.  'store' is a pointer so the caller's data changes. */
static void addTransaction(TransactionStore *store)
{
    Transaction t;
    char idText[64];
    char refText[64];
    char defDate[DATE_LEN], defTime[TIME_LEN];
    int choice;
    double balance;

    memset(&t, 0, sizeof t);
    getCurrentDateTime(defDate, defTime);
    printf("\n--- Add payment record (type 'cancel' at any prompt to stop) ---\n");
    printf("Note: this only RECORDS a simulated payment; no money moves.\n");

    /* 1. Transaction ID: typed (checked for duplicates) or auto-generated */
    for (;;) {
        if (!promptLine("Transaction ID (Enter = auto-generate): ", idText, sizeof idText)) {
            return;
        }
        if (idText[0] == '\0') {
            generateId(store, t.id);
            printf("Generated ID: %s\n", t.id);
            break;
        }
        if (!isValidId(idText)) {
            printf("Error: ID must be 1-%d letters, digits, '-' or '_'.\n", ID_LEN - 1);
        } else if (findIndexById(store, idText) >= 0) {
            printf("Error: transaction ID '%s' already exists.\n", idText);
        } else {
            snprintf(t.id, sizeof t.id, "%.15s", idText);
            break;
        }
    }

    /* 2. Names, amount */
    if (!inputText("Payer name: ", t.payer, sizeof t.payer, 1)) return;
    if (!inputText("Recipient name: ", t.recipient, sizeof t.recipient, 1)) return;
    if (!inputAmount(&t.amount)) return;

    /* 3. Method and status are chosen from predefined options */
    printf("Payment method: 1) UPI  2) Debit Card  3) Wallet\n");
    if (!inputChoice("Choose method (1-3): ", 1, 3, &choice)) return;
    t.method = (PaymentMethod)choice;
    printf("Status: 1) Successful  2) Failed\n");
    if (!inputChoice("Choose status (1-2): ", 1, 2, &choice)) return;
    t.status = (TxnStatus)choice;

    /* 4. Method-specific reference (stored in the union) */
    for (;;) {
        const char *hint =
            t.method == METHOD_UPI        ? "UPI ID like name@bank (Enter to skip): " :
            t.method == METHOD_DEBIT_CARD ? "Card last 4 digits (Enter to skip): "    :
                                            "Wallet ID, letters/digits (Enter to skip): ";
        if (!promptLine(hint, refText, sizeof refText)) {
            return;
        }
        if (isValidReference(t.method, refText)) {
            break;
        }
        printf("Error: reference does not match the chosen payment method.\n");
    }
    setReference(&t, refText);

    /* 5. Date and time (Enter = use the computer clock) */
    for (;;) {
        if (!promptLine("Date YYYY-MM-DD (Enter = today): ", idText, sizeof idText)) return;
        if (idText[0] == '\0') { snprintf(t.date, sizeof t.date, "%s", defDate); break; }
        if (isValidDate(idText)) { snprintf(t.date, sizeof t.date, "%.10s", idText); break; }
        printf("Error: invalid date. Example: 2026-10-24.\n");
    }
    for (;;) {
        if (!promptLine("Time HH:MM (Enter = now): ", idText, sizeof idText)) return;
        if (idText[0] == '\0') { snprintf(t.time, sizeof t.time, "%s", defTime); break; }
        if (isValidTime(idText)) { snprintf(t.time, sizeof t.time, "%.5s", idText); break; }
        printf("Error: invalid time. Example: 14:30.\n");
    }
    if (!inputText("Description (optional): ", t.description, sizeof t.description, 0)) return;

    /* 6. Business rule: a successful WALLET payment needs enough balance */
    if (t.status == STATUS_SUCCESS && t.method == METHOD_WALLET) {
        balance = calculateWalletBalance(store);
        if (t.amount > balance + MONEY_EPS) {
            printf("Error: insufficient wallet balance. Available Rs. %.2f, "
                   "required Rs. %.2f.\n", balance, t.amount);
            printf("Nothing was recorded. (You may record it with status 'Failed'.)\n");
            return;
        }
    }

    /* 7. Store the record */
    if (!appendTransaction(store, &t)) {
        printf("Error: out of memory - the record could not be stored.\n");
        return;
    }
    store->unsaved = 1;
    printf("Record %s added (%s, Rs. %.2f).\n", t.id, statusName(t.status), t.amount);
    if (t.status == STATUS_FAILED) {
        printf("Failed payment: wallet balance unchanged.\n");
    }
    printf("Wallet balance is now Rs. %.2f.\n", calculateWalletBalance(store));
}

/* 2. Display every record in full (a loop). */
static void displayAllTransactions(const TransactionStore *s)
{
    int i;

    if (s->count == 0) {
        printf("\nNo transaction records to display.\n");
        return;
    }
    printf("\n--- All payment records (%d) ---", s->count);
    for (i = 0; i < s->count; i++) {
        printTransactionDetails(i + 1, &s->items[i]);
    }
}

/* 3. Search by transaction ID. */
static void searchTransactionById(const TransactionStore *s)
{
    char id[64];
    int idx;

    if (!promptLine("Enter transaction ID to search: ", id, sizeof id)) {
        return;
    }
    if (id[0] == '\0') {
        printf("Error: ID cannot be empty.\n");
        return;
    }
    idx = findIndexById(s, id);
    if (idx < 0) {
        printf("No transaction found with ID '%s'.\n", id);
        return;
    }
    printf("\nTransaction found:\n");
    printTableHeader();
    printTableRow(idx + 1, &s->items[idx]);
    printLine();
}

/* 4. Search by part of payer or recipient name (case-insensitive). */
static void searchTransactionByName(const TransactionStore *s)
{
    char name[NAME_LEN];
    int i, found = 0;

    if (!inputText("Enter payer/recipient name (or part of it): ", name, sizeof name, 1)) {
        return;
    }
    for (i = 0; i < s->count; i++) {
        if (containsIgnoreCase(s->items[i].payer, name) ||
            containsIgnoreCase(s->items[i].recipient, name)) {
            if (found == 0) {
                printf("\nMatching transactions:\n");
                printTableHeader();
            }
            printTableRow(i + 1, &s->items[i]);
            found++;
        }
    }
    if (found == 0) {
        printf("No transactions found for name '%s'.\n", name);
    } else {
        printLine();
        printf("%d record(s) found.\n", found);
    }
}

/* 5. Full details of one record, chosen by its record number. */
static void viewTransactionDetails(const TransactionStore *s)
{
    int no;
    char prompt[64];

    if (s->count == 0) {
        printf("\nNo transaction records yet.\n");
        return;
    }
    snprintf(prompt, sizeof prompt, "Record number (1-%d, see option 6): ", s->count);
    if (!inputChoice(prompt, 1, s->count, &no)) {
        return;
    }
    printTransactionDetails(no, &s->items[no - 1]);
}

/* 6. History table (uses recursion). */
static void displayTransactionHistory(const TransactionStore *s)
{
    if (s->count == 0) {
        printf("\nTransaction history is empty.\n");
        return;
    }
    printf("\nTransaction history (%d record(s)):\n", s->count);
    printTableHeader();
    printHistoryRecursive(s->items, 0, s->count);
    printLine();
}

/* 7. Filter by method or by status. */
static void filterTransactions(const TransactionStore *s)
{
    int kind, value, i, found = 0;

    printf("\nFilter by: 1) Payment method  2) Transaction status\n");
    if (!inputChoice("Choose (1-2): ", 1, 2, &kind)) return;
    if (kind == 1) {
        printf("1) UPI  2) Debit Card  3) Wallet\n");
        if (!inputChoice("Method (1-3): ", 1, 3, &value)) return;
    } else {
        printf("1) Successful  2) Failed\n");
        if (!inputChoice("Status (1-2): ", 1, 2, &value)) return;
    }

    for (i = 0; i < s->count; i++) {
        int match = (kind == 1) ? ((int)s->items[i].method == value)
                                : ((int)s->items[i].status == value);
        if (match) {
            if (found == 0) {
                printTableHeader();
            }
            printTableRow(i + 1, &s->items[i]);
            found++;
        }
    }
    if (found == 0) {
        printf("No transactions match that filter.\n");
    } else {
        printLine();
        printf("%d record(s) match.\n", found);
    }
}

/* 8. Wallet balance (calculated from history; display never changes it). */
static void displayWalletBalance(const TransactionStore *s)
{
    double balance = calculateWalletBalance(s);

    printf("\n--- Simulated wallet balance ---\n");
    printf("Starting balance (fixed)     : Rs. %.2f\n", INITIAL_WALLET_BALANCE);
    printf("Successful wallet payments   : Rs. %.2f\n", roundToCents(INITIAL_WALLET_BALANCE - balance));
    printf("Available balance            : Rs. %.2f\n", balance);
    printf("Rule: only SUCCESSFUL payments made by the WALLET method reduce the balance.\n");
    if (balance < -MONEY_EPS) {
        printf("Warning: balance is negative - the data file may have been edited by hand.\n");
    }
}

/* 9. Summary. */
static void displaySummary(const TransactionStore *s)
{
    printf("\n--- Transaction summary ---\n");
    printf("Total transactions            : %d\n", s->count);
    printf("Successful transactions       : %d\n", countByStatus(s, STATUS_SUCCESS));
    printf("Failed transactions           : %d\n", countByStatus(s, STATUS_FAILED));
    printf("Total successful payment amt  : Rs. %.2f\n", calculateTotalPayments(s));
    printf("Current wallet balance        : Rs. %.2f\n", calculateWalletBalance(s));
}

/* =========================================================================
 *  FILE HANDLING  (Module 5)
 *  Text file format (one record per line, fields separated by '|'):
 *    id|payer|recipient|amount|method(1-3)|date|time|status(1-2)|reference|description
 *  Lines beginning with '#' are comments.  '|' is not allowed inside any
 *  field (input validation rejects it), so each line splits unambiguously.
 * ========================================================================= */

/* 10. Save all records.  Writes a temporary file first so a failed write
 *     cannot destroy the previous good file. */
static int saveTransactions(TransactionStore *s)
{
    FILE *fp = fopen(TEMP_FILE, "w");
    int ok = 1;
    int i;

    if (fp == NULL) {
        printf("Error: cannot create '%s' for writing.\n", TEMP_FILE);
        return 0;
    }
    if (fputs("#DPRS_V1\n"
              "#id|payer|recipient|amount|method|date|time|status|reference|description\n",
              fp) < 0) {
        ok = 0;
    }
    for (i = 0; ok && i < s->count; i++) {
        const Transaction *t = &s->items[i];
        if (fprintf(fp, "%s|%s|%s|%.2f|%d|%s|%s|%d|%s|%s\n",
                    t->id, t->payer, t->recipient, t->amount, (int)t->method,
                    t->date, t->time, (int)t->status,
                    getReference(t), t->description) < 0) {
            ok = 0;
        }
    }
    if (fclose(fp) != 0) {
        ok = 0;
    }
    if (!ok) {
        remove(TEMP_FILE);
        printf("Error: writing to file failed. Previous saved file is unchanged.\n");
        return 0;
    }
    remove(DATA_FILE);                       /* ignore result: may not exist */
    if (rename(TEMP_FILE, DATA_FILE) != 0) {
        printf("Error: could not replace '%s'. Your data is in '%s'.\n", DATA_FILE, TEMP_FILE);
        return 0;
    }
    s->unsaved = 0;
    printf("Saved %d record(s) to '%s'.\n", s->count, DATA_FILE);
    return 1;
}

/* Split one line at '|' and check every field.  Returns 1 if the line is a
 * valid record (stored in *t), otherwise 0.  The line is modified. */
static int parseRecordLine(char *line, Transaction *t)
{
    char *field[FIELD_COUNT];
    char *p = line;
    char *end;
    int n = 0, m, st;
    double amount;

    field[n++] = p;
    for (; *p != '\0'; p++) {
        if (*p == FIELD_SEP) {
            *p = '\0';
            if (n >= FIELD_COUNT) {
                return 0;                      /* too many fields */
            }
            field[n++] = p + 1;
        }
    }
    if (n != FIELD_COUNT) {
        return 0;
    }

    memset(t, 0, sizeof *t);
    if (!isValidId(field[0])) return 0;
    if (!isValidText(field[1], 1) || strlen(field[1]) >= NAME_LEN) return 0;
    if (!isValidText(field[2], 1) || strlen(field[2]) >= NAME_LEN) return 0;

    amount = strtod(field[3], &end);
    if (field[3][0] == '\0' || *end != '\0' || !isfinite(amount) ||
        amount <= 0.0 || amount > MAX_AMOUNT) return 0;

    m = (int)strtol(field[4], &end, 10);
    if (field[4][0] == '\0' || *end != '\0' || m < 1 || m > 3) return 0;
    st = (int)strtol(field[7], &end, 10);
    if (field[7][0] == '\0' || *end != '\0' || st < 1 || st > 2) return 0;

    if (!isValidDate(field[5]) || !isValidTime(field[6])) return 0;
    if (!isValidReference((PaymentMethod)m, field[8])) return 0;
    if (!isValidText(field[9], 0) || strlen(field[9]) >= DESC_LEN) return 0;

    snprintf(t->id, sizeof t->id, "%s", field[0]);
    snprintf(t->payer, sizeof t->payer, "%s", field[1]);
    snprintf(t->recipient, sizeof t->recipient, "%s", field[2]);
    t->amount = roundToCents(amount);
    t->method = (PaymentMethod)m;
    t->status = (TxnStatus)st;
    snprintf(t->date, sizeof t->date, "%s", field[5]);
    snprintf(t->time, sizeof t->time, "%s", field[6]);
    setReference(t, field[8]);
    snprintf(t->description, sizeof t->description, "%s", field[9]);
    return 1;
}

/* 11. Load records from the data file (also called at startup).
 * Returns number of records loaded, or -1 on a file error.
 * Loading only fills the array; it NEVER changes any balance, because the
 * balance is always calculated from the records. */
static int loadTransactions(TransactionStore *s)
{
    FILE *fp = fopen(DATA_FILE, "r");
    char line[LINE_LEN];
    long size;
    int loaded = 0, skipped = 0, lineNo = 0;
    Transaction t;

    if (fp == NULL) {
        if (errno == ENOENT) {
            printf("No saved data file ('%s') found. Starting with an empty history.\n", DATA_FILE);
            return 0;
        }
        printf("Error: cannot open '%s' for reading.\n", DATA_FILE);
        return -1;
    }

    /* File positioning: jump to the end, ask the position (= file size),
     * then rewind to the start. */
    if (fseek(fp, 0L, SEEK_END) != 0 || (size = ftell(fp)) < 0) {
        printf("Error: cannot determine the size of '%s'.\n", DATA_FILE);
        fclose(fp);
        return -1;
    }
    rewind(fp);
    if (size == 0) {
        printf("Data file '%s' is empty. Starting with an empty history.\n", DATA_FILE);
        fclose(fp);
        return 0;
    }

    while (fgets(line, sizeof line, fp) != NULL) {
        size_t len = strlen(line);
        lineNo++;
        if (len > 0 && line[len - 1] != '\n' && !feof(fp)) {
            int ch;                                  /* over-long line: skip */
            while ((ch = fgetc(fp)) != '\n' && ch != EOF) { }
            printf("Warning: line %d is too long - skipped.\n", lineNo);
            skipped++;
            continue;
        }
        trimText(line);
        if (line[0] == '\0' || line[0] == '#') {
            continue;                                /* blank or comment */
        }
        if (!parseRecordLine(line, &t)) {
            printf("Warning: line %d is not a valid record - skipped.\n", lineNo);
            skipped++;
        } else if (findIndexById(s, t.id) >= 0) {
            printf("Warning: line %d repeats ID '%s' - skipped.\n", lineNo, t.id);
            skipped++;
        } else if (!appendTransaction(s, &t)) {
            printf("Error: out of memory while loading.\n");
            fclose(fp);
            return -1;
        } else {
            loaded++;
        }
    }
    if (ferror(fp)) {
        printf("Error: a read error occurred while loading '%s'.\n", DATA_FILE);
        fclose(fp);
        return -1;
    }
    fclose(fp);

    printf("Loaded %d record(s) from '%s'", loaded, DATA_FILE);
    if (skipped > 0) {
        printf(" (%d line(s) skipped)", skipped);
    }
    printf(".\n");
    if (calculateWalletBalance(s) < -MONEY_EPS) {
        printf("Warning: loaded wallet payments exceed the starting balance.\n");
    }
    return loaded;
}

/* On exit: save any unsaved changes.  Returns 1 if it is OK to exit. */
static int confirmExit(TransactionStore *s)
{
    char answer[8];

    if (!s->unsaved) {
        return 1;
    }
    printf("Saving unsaved changes before exit...\n");
    if (saveTransactions(s)) {
        return 1;
    }
    if (inputClosed) {
        return 1;
    }
    if (readLine("Save failed. Exit WITHOUT saving? (y/n): ", answer, sizeof answer) < 0) {
        inputClosed = 1;
        return 1;
    }
    return answer[0] == 'y' || answer[0] == 'Y';
}

/* =========================================================================
 *  MAIN
 * ========================================================================= */
int main(void)
{
    TransactionStore *store = createStore();
    int choice;

    if (store == NULL) {
        fprintf(stderr, "Fatal: could not allocate memory.\n");
        return EXIT_FAILURE;
    }

    printf("=============================================================\n");
    printf(" Digital Payment Record System - ACADEMIC SIMULATION ONLY\n");
    printf(" No real payments are made. Starting wallet: Rs. %.2f\n", INITIAL_WALLET_BALANCE);
    printf("=============================================================\n");
    loadTransactions(store);                 /* load saved records at startup */

    for (;;) {
        displayMenu();
        if (!readInt("Enter your choice (1-12): ", &choice)) {
            if (inputClosed) {
                printf("\nInput closed. Exiting.\n");
                choice = 12;
            } else {
                printf("Invalid input. Please enter a number from 1 to 12.\n");
                continue;
            }
        }

        switch (choice) {
        case 1:  addTransaction(store);            break;
        case 2:  displayAllTransactions(store);    break;
        case 3:  searchTransactionById(store);     break;
        case 4:  searchTransactionByName(store);   break;
        case 5:  viewTransactionDetails(store);    break;
        case 6:  displayTransactionHistory(store); break;
        case 7:  filterTransactions(store);        break;
        case 8:  displayWalletBalance(store);      break;
        case 9:  displaySummary(store);            break;
        case 10: saveTransactions(store);          break;
        case 11:
            if (store->unsaved) {
                printf("You have unsaved changes; loading is blocked so they are not lost.\n"
                       "Save first (option 10).\n");
            } else {
                /* Reload from scratch: empty the array, then read the file. */
                store->count = 0;
                loadTransactions(store);
            }
            break;
        case 12:
            if (confirmExit(store)) {
                destroyStore(store);
                printf("Goodbye.\n");
                return EXIT_SUCCESS;
            }
            break;
        default:
            printf("Invalid choice. Please enter a number from 1 to 12.\n");
        }
    }
}
