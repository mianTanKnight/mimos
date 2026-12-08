bits 64
default rel

section .text
global print_char
global print_string
global print_string_c

; Microsoft x64 ABI
print_char:
    mov al, cl
    out 0xE9, al
    xor rax, rax
    ret

; RCX -> string point
print_string_c:
print_string_c_loop:
    mov al , [rcx]
    cmp al , 0  ; *p = '0'
    je print_string_c_out  ;  goto out if true
    out 0xE9, al
    add rcx, 1
    jmp print_string_c_loop
print_string_c_out:
    xor rax, rax
    ret

; RCX -> string point
; RDX -> string len
print_string:
print_string_loop:
    cmp rdx, 0
    je print_string_out
    mov al, [rcx]
    out 0xE9, al
    add rcx, 1
    sub rdx, 1
    jmp print_string_loop
print_string_out:
    xor rax, rax
    ret