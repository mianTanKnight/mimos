bits 64
default rel

extern PrintMemoryMap
extern KernelMain


section .bss

align 16

global kernel_stack_bottom
global kernel_stack_top

kernel_stack_bottom:
    resb 16 * 1024
kernel_stack_top:

boot_info:
    resb 1024

m_descriptor:
   resb 2 * 1024

section .text
        global efi_main

;  Microsoft x64 ABI
;
; typedef struct {
;    EFI_TABLE_HEADER                  Hdr;
;    CHAR16                            *FirmwareVendor;
;    UINT32                            FirmwareRevision;
;    EFI_HANDLE                        ConsoleInHandle;
;    EFI_SIMPLE_TEXT_INPUT_PROTOCOL    *ConIn;
;    EFI_HANDLE                        ConsoleOutHandle;
;    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL   *ConOut;
;    // more..
; } EFI_SYSTEM_TABLE;


; struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
;    EFI_TEXT_RESET               Reset;
;    EFI_TEXT_STRING              OutputString;
;    EFI_TEXT_TEST_STRING         TestString;
;    EFI_TEXT_QUERY_MODE          QueryMode;
;    EFI_TEXT_SET_MODE            SetMode;
;    EFI_TEXT_SET_ATTRIBUTE       SetAttribute;
;    EFI_TEXT_CLEAR_SCREEN        ClearScreen;
;    EFI_TEXT_SET_CURSOR_POSITION SetCursorPosition;
;    EFI_TEXT_ENABLE_CURSOR       EnableCursor;
;    EFI_SIMPLE_TEXT_OUTPUT_MODE  *Mode;
; };


; typedef EFI_STATUS (EFIAPI *EFI_TEXT_STRING)(
;    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,
;    CHAR16 *String
; );

; EFI_STATUS EFIAPI efi_main(
;    EFI_HANDLE ImageHandle,
;    EFI_SYSTEM_TABLE *SystemTable
; );
; ImageHandle in RCX
; SystemTable in RDX

efi_main:

   ; rdx is function value passing  -> EFI_SYSTEM_TABLE *SystemTable
   ; rdx It stores the address value of the pointer.
   mov r8, rdx
   ; r8 now stores the header address of the EFI_SYSTEM_TABLE structure in memory.
   ; Here's an important distinction: * (C, except int * p ) and [] (NASM except lea ) are access operations based on the address value you provide (of course, invalid address values,also exist),
   ; while pointer content stores the address value and does not include the decryption operation. They are independent of each other.
   mov r9, [r8 + 0x40]  ; * Conout is ponit
   mov rax, [r9 + 0x08] ; EFI_TEXT_STRING Function

   ; RCX -> ImageHandle Point
   ; RDX -> SystemTable Point
   ; r8 -> r9 -> ConOut
   ; r9 -> rax -> EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This
   mov r8,  r9
   mov r9,  rax

   sub rsp, 0x28

   ; param 5
   lea r12, [rel + boot_info]  ; get  boot_info address
   mov qword [rsp + 0x20], r12 ; set param 5

   call PrintMemoryMap  ; call
   add rsp, 0x28

   cmp rax, 0
   jne  exit

   ;; use kernel stack
   lea rsp, [rel + kernel_stack_top] ; set rsp

   lea r12, [rel + boot_info]
   lea r13, [rel + m_descriptor]
   lea r14, [rel + kernel_stack_bottom]
   lea r15, [rel + kernel_stack_top]
   mov rcx, r12   ; set boot_info to param1
   mov rdx, r13
   mov r8, r14
   mov r9, r15
   sub rsp, 0x20  ; shadow space 32
   call KernelMain
   add rsp, 0x20

.kernel_halt:
    cli
    hlt
    jmp .kernel_halt

exit:
   ; efi_main is also a function, which means that when it is called, the return address is first pushed onto the stack.
   ; use ret
   ret
