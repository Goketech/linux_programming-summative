# commands.gdb - reproducible GDB session for Project 1 (Part D)
# Usage:  gdb -q -batch -x commands.gdb ./program_debug > ../evidence/p1/gdb_output.txt 2>&1
set pagination off
set confirm off
set print pretty on
set disassembly-flavor intel
set disable-randomization on

echo \n===== D1. Breakpoints: _start, main, process_transactions, loop body =====\n
break _start
break main
break process_transactions
# line 90 = "g_processed_count++;" inside the loop; stop on the 3rd iteration (i == 2)
break program.c:90 if i == 2
info breakpoints

echo \n===== Run -> first stop: _start of the DYNAMIC LOADER (ld-linux-x86-64.so.2) =====\n
echo -- 'break _start' matched two locations: ld.so's _start and the program's _start.\n
echo -- The kernel jumps to the INTERP (ld.so) entry first, so this one is hit first.\n
run
info registers rip rsp
x/3i $pc
info sharedlibrary

echo \n===== continue -> second stop: _start of OUR program (entry point 0x1140 + PIE base) =====\n
continue
info registers rip rsp rdx
x/13i $pc
echo \n-- At the program's _start the stack holds argc, argv[0], NULL, envp[0] ... (set up by the kernel):\n
x/4gx $rsp
x/s *(char **)($rsp + 8)
info proc mappings

echo \n===== continue -> main =====\n
continue
bt
info frame
info locals
print &count

echo \n===== continue -> process_transactions (user function) =====\n
continue
echo \n-- D2. Call stack inside the user function:\n
bt
info frame
info args
disassemble /s process_transactions,+40

echo \n===== continue -> loop body, iteration i == 2 =====\n
continue
echo \n-- D3a. Local stack variables of process_transactions:\n
info locals
print balance
print &balance
print &i
print $rbp
print $rsp
x/6gx $rsp
echo \n-- D3b. Heap transaction records (calloc'ed array):\n
print txs
print sizeof(Transaction)
print *txs@count
print txs[2]
print &txs[2]
x/24gx txs
echo \n-- D3c. Global variables (.data / .bss):\n
print g_opening_balance
print &g_opening_balance
info symbol &g_opening_balance
print g_bank_name
print &g_bank_name
print g_processed_count
print &g_processed_count
info symbol &g_processed_count
print g_total_deposits
print &g_total_deposits
info address g_total_deposits
x/gx &g_total_deposits
x/2gx &g_total_deposits
info symbol &g_total_withdrawals
echo \n-- D4. Process memory map (shows where stack / heap / .data / .bss live):\n
info proc mappings
echo \n-- Which mapping each address falls in:\n
info symbol txs
print (void*)txs
print (void*)&balance
print (void*)&g_total_deposits
print (void*)load_transactions

echo \n===== Finish process_transactions, back in main =====\n
delete 4
finish
print g_processed_count
print g_total_deposits
print g_total_withdrawals
print g_rejected_count
continue
echo \n===== Program exited =====\n
info inferiors
