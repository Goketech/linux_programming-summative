/*
 * program.c - Simple bank transaction processing system
 * Linux Programming Summative, Project 1 (ELF investigation target)
 *
 * Build (exactly as required by the assessment):
 *   gcc -Wall -O0 -fno-inline -o program program.c && strip program
 *   gcc -Wall -O0 -g -fno-inline -o program_debug program.c
 *
 * Structure: main() + exactly three user-defined functions:
 *   1. load_transactions()    - heap-allocates and fills the transaction records
 *   2. process_transactions() - loops over the records, if/else on the type
 *   3. print_summary()        - prints the totals kept in global variables
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NUM_TRANSACTIONS 8

/* One bank transaction. type is 'D' (deposit) or 'W' (withdrawal). */
typedef struct Transaction {
    int    id;
    double amount;
    char   type;
} Transaction;

/* ---- Global variables ----------------------------------------------- */
/* Initialised globals -> .data section */
double      g_opening_balance = 1000.00;
const char *g_bank_name       = "ALU Community Bank";   /* pointer in .data, text in .rodata */

/* Uninitialised globals -> .bss section (zero-filled by the loader) */
int    g_processed_count;
int    g_rejected_count;
double g_total_deposits;
double g_total_withdrawals;

/*
 * load_transactions: allocate NUM_TRANSACTIONS records on the heap with
 * calloc() and fill them from constant tables. Returns NULL on failure.
 * The number of records is returned through *count.
 */
Transaction *load_transactions(int *count)
{
    static const double amounts[NUM_TRANSACTIONS] = {
        500.00, 200.00, 250.75, 150.25, 1200.00, 5000.00, 300.00, 400.00
    };
    static const char types[] = "DWDWDWDW";

    Transaction *txs = calloc(NUM_TRANSACTIONS, sizeof(Transaction));
    if (txs == NULL)
        return NULL;

    for (int i = 0; i < NUM_TRANSACTIONS; i++) {
        txs[i].id     = 1001 + i;
        txs[i].amount = amounts[i];
        txs[i].type   = types[i];
    }
    *count = NUM_TRANSACTIONS;
    return txs;
}

/*
 * process_transactions: walk the array with a for loop. Deposits are added,
 * withdrawals are subtracted only if the running balance covers them
 * (otherwise they are rejected). Totals are accumulated in globals.
 */
void process_transactions(const Transaction *txs, int count)
{
    double balance = g_opening_balance;     /* local variable on the stack */

    for (int i = 0; i < count; i++) {
        if (txs[i].type == 'D') {
            balance          += txs[i].amount;
            g_total_deposits += txs[i].amount;
            printf("  #%d  DEPOSIT     %9.2f  -> balance %9.2f\n",
                   txs[i].id, txs[i].amount, balance);
        } else {
            if (txs[i].amount <= balance) {
                balance             -= txs[i].amount;
                g_total_withdrawals += txs[i].amount;
                printf("  #%d  WITHDRAWAL  %9.2f  -> balance %9.2f\n",
                       txs[i].id, txs[i].amount, balance);
            } else {
                g_rejected_count++;
                printf("  #%d  WITHDRAWAL  %9.2f  REJECTED (insufficient funds)\n",
                       txs[i].id, txs[i].amount);
            }
        }
        g_processed_count++;
    }
}

/* print_summary: report the totals held in the global variables. */
void print_summary(void)
{
    double final_balance = g_opening_balance + g_total_deposits - g_total_withdrawals;
    size_t width = strlen(g_bank_name);

    puts("");
    printf("%s - Summary\n", g_bank_name);
    for (size_t i = 0; i < width + 10; i++)
        putchar('=');
    putchar('\n');
    printf("Transactions processed : %d\n", g_processed_count);
    printf("Rejected withdrawals   : %d\n", g_rejected_count);
    printf("Opening balance        : %10.2f\n", g_opening_balance);
    printf("Total deposits         : %10.2f\n", g_total_deposits);
    printf("Total withdrawals      : %10.2f\n", g_total_withdrawals);
    printf("Final balance          : %10.2f\n", final_balance);
}

int main(void)
{
    int count = 0;

    printf("%s - transaction processing\n", g_bank_name);

    Transaction *txs = load_transactions(&count);
    if (txs == NULL) {
        perror("calloc");
        return EXIT_FAILURE;
    }

    process_transactions(txs, count);
    print_summary();

    free(txs);
    return EXIT_SUCCESS;
}
