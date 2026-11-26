; =============================================================================
; sensor.asm - Sensor data validation in x86-64 assembly (NASM, Linux)
; Linux Programming Summative, Project 2
;
; Reads "sensor_readings.txt" (or argv[1] if given), one reading per line,
; validates each record and prints statistics. No libc: raw Linux syscalls.
;
; Build:  nasm -f elf64 -g -F dwarf sensor.asm -o sensor.o
;         ld -o sensor sensor.o
; Run:    ./sensor                 (reads ./sensor_readings.txt)
;         ./sensor other_file.txt  (optional argument)
;
; Validation rules
;   * a record is one line; '\n' terminates it, a trailing '\r' is stripped
;     (so Windows CRLF files work). The last line may lack a '\n'.
;   * VALID  = one or more ASCII digits '0'..'9' only, value 0..100 inclusive.
;              Leading zeros are allowed ("007" = 7).
;   * INVALID = anything else: empty line, letters, sign (+5, -5), decimal
;              point (3.5), any whitespace (" 5", "5 "), value > 100.
;   * No trailing empty record is produced when the file ends with '\n';
;     an empty line in the middle IS a record (and is invalid).
;   * With no valid record, Minimum/Maximum are printed as "N/A".
;
; Exit codes: 0 ok, 1 cannot open file, 2 read error.
;
; Register conventions (System V style, applied to our own subroutines)
;   arguments in rdi, rsi; return in rax; rax rcx rdx rsi rdi r8-r11 are
;   scratch (clobbered by calls and by `syscall`, which also destroys rcx and
;   r11). rbx, r12, r13 are callee-saved: main loop state lives there and our
;   subroutines never modify them.
; =============================================================================

BITS 64
DEFAULT REL                         ; RIP-relative addressing for all labels

%define SYS_READ    0
%define SYS_WRITE   1
%define SYS_OPEN    2
%define SYS_CLOSE   3
%define SYS_EXIT    60
%define O_RDONLY    0
%define STDOUT      1
%define STDERR      2
%define BUF_SIZE    4096            ; chunk size for read()
%define MAX_VALID   100             ; largest valid measurement

; -----------------------------------------------------------------------------
section .data                       ; initialised, read/write data
; -----------------------------------------------------------------------------
default_file    db  "sensor_readings.txt", 0

msg_total       db  "Total records: ", 0
msg_valid       db  "Valid measurements: ", 0
msg_invalid     db  "Invalid measurements: ", 0
msg_sum         db  "Sum of valid measurements: ", 0
msg_min         db  "Minimum measurement: ", 0
msg_max         db  "Maximum measurement: ", 0
msg_na          db  "N/A", 0
msg_newline     db  10, 0

err_open        db  "Error: cannot open ", 0
err_read        db  "Error: failed to read ", 0

min_value       dq  0xFFFFFFFFFFFFFFFF  ; "+infinity" for unsigned compares

; -----------------------------------------------------------------------------
section .bss                        ; zero-initialised data (no file space)
; -----------------------------------------------------------------------------
buffer          resb BUF_SIZE       ; read() chunk
numbuf          resb 32             ; scratch for integer -> ASCII
file_name       resq 1              ; pointer to the file name in use
fd              resq 1              ; file descriptor from open()

total_count     resq 1              ; statistics
valid_count     resq 1
invalid_count   resq 1
sum_value       resq 1
max_value       resq 1

cur_value       resq 1              ; record state machine (survives chunks)
cur_digits      resq 1              ; number of digits seen in this record
cur_bad         resb 1              ; 1 = record contains an invalid char
in_record       resb 1              ; 1 = at least one byte since last '\n'
cr_pending      resb 1              ; 1 = last byte was '\r' (maybe CRLF)

; -----------------------------------------------------------------------------
section .text
global _start
; -----------------------------------------------------------------------------

_start:
    ; ---- choose the file name: argv[1] if present, else the default ----
    ; At entry the kernel leaves [rsp] = argc, [rsp+8] = argv[0], [rsp+16] = argv[1]
    lea     rbx, [default_file]
    cmp     qword [rsp], 2          ; argc >= 2 ?
    jb      .have_name
    mov     rbx, [rsp + 16]         ; rbx = argv[1]
.have_name:
    mov     [file_name], rbx

    ; ---- FILE OPEN: fd = open(name, O_RDONLY) ----
    mov     eax, SYS_OPEN
    mov     rdi, rbx                ; arg1: path
    mov     esi, O_RDONLY           ; arg2: flags
    xor     edx, edx                ; arg3: mode (unused)
    syscall                         ; rax = fd, or -errno on failure
    test    rax, rax
    js      .open_failed            ; negative -> error
    mov     [fd], rax

    ; ---- FILE READ: loop over 4 KB chunks until read() returns 0 ----
.read_chunk:
    mov     eax, SYS_READ
    mov     rdi, [fd]               ; arg1: fd
    lea     rsi, [buffer]           ; arg2: destination buffer
    mov     edx, BUF_SIZE           ; arg3: max bytes
    syscall                         ; rax = bytes read, 0 = EOF, <0 = error
    test    rax, rax
    js      .read_failed
    jz      .end_of_file

    ; ---- RECORD EXTRACTION: feed every byte to the state machine ----
    mov     r12, rax                ; r12 = bytes in this chunk
    xor     r13d, r13d              ; r13 = index into buffer
    lea     rbx, [buffer]           ; rbx = buffer base
.next_byte:
    cmp     r13, r12                ; processed the whole chunk?
    jae     .read_chunk             ; yes -> read the next one
    movzx   edi, byte [rbx + r13]   ; arg1: current character
    call    parse_char
    inc     r13
    jmp     .next_byte

.end_of_file:
    ; A last line without '\n' is still a record. If the file ended with
    ; '\n', in_record is 0 here and no extra empty record is counted.
    cmp     byte [in_record], 0
    je      .close_file
    call    finish_record

.close_file:
    mov     eax, SYS_CLOSE
    mov     rdi, [fd]
    syscall

    call    print_report

    mov     eax, SYS_EXIT
    xor     edi, edi                ; exit status 0
    syscall

; ---- error paths ----
.open_failed:
    lea     rdi, [err_open]
    call    print_error_with_name
    mov     eax, SYS_EXIT
    mov     edi, 1                  ; exit status 1
    syscall

.read_failed:
    lea     rdi, [err_read]
    call    print_error_with_name
    mov     eax, SYS_CLOSE          ; still release the descriptor
    mov     rdi, [fd]
    syscall
    mov     eax, SYS_EXIT
    mov     edi, 2                  ; exit status 2
    syscall

; =============================================================================
; parse_char - advance the record state machine by one byte
;   in : dil = character
;   clobbers: rax, rcx
; States are kept in memory so a record may span two read() chunks.
; =============================================================================
parse_char:
    ; --- was the previous byte a '\r'? decide now whether it was CRLF ---
    cmp     byte [cr_pending], 0
    je      .no_cr
    mov     byte [cr_pending], 0
    cmp     dil, 10                 ; '\r' followed by '\n' -> line ending
    je      .end_of_line
    mov     byte [cur_bad], 1       ; lone '\r' inside a line -> invalid
.no_cr:
    cmp     dil, 10                 ; '\n' ends the record
    je      .end_of_line

    mov     byte [in_record], 1     ; some byte belongs to this record
    cmp     dil, 13                 ; '\r' : postpone, may be CRLF
    jne     .not_cr
    mov     byte [cr_pending], 1
    ret
.not_cr:
    ; --- NUMERIC CONVERSION / VALIDATION: only '0'..'9' are allowed ---
    cmp     dil, '0'
    jb      .bad_char               ; below '0' (space, '-', '+', '.', ...)
    cmp     dil, '9'
    ja      .bad_char               ; above '9' (letters, ...)

    inc     qword [cur_digits]
    mov     rax, [cur_value]
    cmp     rax, MAX_VALID          ; already > 100? then it is invalid
    ja      .done                   ; anyway: stop accumulating so a huge
                                    ; number can never overflow 64 bits
    imul    rax, rax, 10            ; value = value * 10 + digit
    movzx   ecx, dil
    sub     ecx, '0'
    add     rax, rcx                ; max here is 100*10+9 = 1009
    mov     [cur_value], rax
.done:
    ret
.bad_char:
    mov     byte [cur_bad], 1
    ret
.end_of_line:
    call    finish_record
    ret

; =============================================================================
; finish_record - classify the current record and update the statistics,
;                 then reset the record state.
;   clobbers: rax
; =============================================================================
finish_record:
    inc     qword [total_count]     ; every line is a record

    ; --- validation: no bad char, at least one digit, value <= 100 ---
    cmp     byte [cur_bad], 0
    jne     .invalid
    cmp     qword [cur_digits], 0   ; empty line -> invalid
    je      .invalid
    mov     rax, [cur_value]
    cmp     rax, MAX_VALID
    ja      .invalid

    ; --- STATISTICS for a valid reading (unsigned compares) ---
    inc     qword [valid_count]
    add     [sum_value], rax        ; sum += value
    cmp     rax, [min_value]
    jae     .check_max
    mov     [min_value], rax        ; new minimum
.check_max:
    cmp     rax, [max_value]
    jbe     .reset
    mov     [max_value], rax        ; new maximum
    jmp     .reset

.invalid:
    inc     qword [invalid_count]

.reset:
    mov     qword [cur_value], 0
    mov     qword [cur_digits], 0
    mov     byte [cur_bad], 0
    mov     byte [in_record], 0
    mov     byte [cr_pending], 0
    ret

; =============================================================================
; print_report - write the six result lines to stdout
; =============================================================================
print_report:
    lea     rdi, [msg_total]
    mov     rsi, [total_count]
    call    print_labeled_number

    lea     rdi, [msg_valid]
    mov     rsi, [valid_count]
    call    print_labeled_number

    lea     rdi, [msg_invalid]
    mov     rsi, [invalid_count]
    call    print_labeled_number

    lea     rdi, [msg_sum]
    mov     rsi, [sum_value]
    call    print_labeled_number

    cmp     qword [valid_count], 0  ; no valid data -> min/max undefined
    je      .not_available

    lea     rdi, [msg_min]
    mov     rsi, [min_value]
    call    print_labeled_number
    lea     rdi, [msg_max]
    mov     rsi, [max_value]
    call    print_labeled_number
    ret

.not_available:
    lea     rdi, [msg_min]
    call    print_labeled_na
    lea     rdi, [msg_max]
    call    print_labeled_na
    ret

; print_labeled_number: rdi = label, rsi = value  ->  "label<value>\n"
print_labeled_number:
    push    rsi                     ; keep value across the first call
    mov     esi, STDOUT
    call    print_string
    pop     rdi                     ; arg1 of print_number = value
    call    print_number
    lea     rdi, [msg_newline]
    mov     esi, STDOUT
    call    print_string
    ret

; print_labeled_na: rdi = label  ->  "labelN/A\n"
print_labeled_na:
    mov     esi, STDOUT
    call    print_string
    lea     rdi, [msg_na]
    mov     esi, STDOUT
    call    print_string
    lea     rdi, [msg_newline]
    mov     esi, STDOUT
    call    print_string
    ret

; print_error_with_name: rdi = message prefix -> stderr "prefix<file>\n"
print_error_with_name:
    mov     esi, STDERR
    call    print_string
    mov     rdi, [file_name]
    mov     esi, STDERR
    call    print_string
    lea     rdi, [msg_newline]
    mov     esi, STDERR
    call    print_string
    ret

; =============================================================================
; print_number - convert an unsigned 64-bit integer to decimal ASCII
;   in : rdi = value
; Repeated division by 10: each remainder is the next digit from the right,
; so digits are stored backwards from the end of numbuf.
; =============================================================================
print_number:
    mov     rax, rdi                ; dividend
    lea     rsi, [numbuf + 31]      ; write position (end of buffer)
    mov     byte [rsi], 0           ; NUL terminator
    mov     ecx, 10                 ; divisor
.digit:
    xor     edx, edx                ; rdx:rax / rcx
    div     rcx                     ; rax = quotient, rdx = remainder 0..9
    add     dl, '0'                 ; remainder -> ASCII digit
    dec     rsi
    mov     [rsi], dl
    test    rax, rax                ; more digits?  (loop runs at least
    jnz     .digit                  ; once, so 0 prints as "0")
    mov     rdi, rsi
    mov     esi, STDOUT
    call    print_string
    ret

; =============================================================================
; print_string - write a NUL-terminated string
;   in : rdi = string, esi = file descriptor
; Computes the length, then loops on write() until every byte is written
; (write may legally write fewer bytes than requested).
; =============================================================================
print_string:
    mov     r8, rdi                 ; r8 = string
    mov     r9d, esi                ; r9 = fd
    xor     ecx, ecx
.len:
    cmp     byte [r8 + rcx], 0
    je      .write
    inc     rcx
    jmp     .len
.write:
    mov     rdx, rcx                ; rdx = bytes remaining
.write_loop:
    test    rdx, rdx
    jz      .ret
    mov     eax, SYS_WRITE
    mov     edi, r9d                ; arg1: fd
    mov     rsi, r8                 ; arg2: buffer
    push    rdx
    syscall                         ; rax = bytes written (rcx, r11 trashed)
    pop     rdx
    test    rax, rax
    jle     .ret                    ; error: give up silently
    add     r8, rax                 ; advance past the written bytes
    sub     rdx, rax
    jmp     .write_loop
.ret:
    ret
