    .section __DATA,__data
    .globl _g_int
    .p2align 2
_g_int:
    .byte 42,0,0,0
    .section __DATA,__bss
    .globl _g_tentative
    .p2align 2
_g_tentative:
    .zero 4
    .section __DATA,__data
    .p2align 2
_g_static:
    .byte 7,0,0,0
    .section __DATA,__data
    .globl _g_string
    .p2align 3
_g_string:
    .quad ___str.0+0
    .section __DATA,__data
    .globl _g_array
    .p2align 0
_g_array:
    .byte 97,98,99,0,0,0
    .section __DATA,__data
    .globl _g_table
    .p2align 2
_g_table:
    .byte 1,0,0,0,2,0,0,0,3,0,0,0,0,0,0,0
    .byte 0,0,0,0
    .section __DATA,__data
    .globl _g_matrix
    .p2align 2
_g_matrix:
    .byte 1,0,0,0,2,0,0,0,3,0,0,0,4,0,0,0
    .byte 5,0,0,0,6,0,0,0
    .section __DATA,__data
    .globl _g_designated
    .p2align 2
_g_designated:
    .byte 0,0,0,0,4,0,0,0,0,0,0,0,0,0,0,0
    .byte 0,0,0,0,9,0,0,0
    .section __DATA,__data
    .globl _g_pi
    .p2align 3
_g_pi:
    .byte 0,0,0,0,0,0,10,64
    .section __DATA,__data
    .globl _g_rec
    .p2align 3
_g_rec:
    .byte 3,0,0,0,0,0,0,0
    .quad ___str.2+0
    .section __DATA,__data
    .globl _g_recs
    .p2align 3
_g_recs:
    .byte 1,0,0,0,0,0,0,0
    .quad ___str.3+0
    .byte 2,0,0,0,0,0,0,0
    .quad ___str.4+0
    .section __TEXT,__const
    .globl _g_const
    .p2align 2
_g_const:
    .byte 5,0,0,0
    .section __DATA,__data
    .globl _g_pointer
    .p2align 3
_g_pointer:
    .quad _g_int+0
    .section __TEXT,__const
    .p2align 0
_g_message:
    .byte 109,101,115,115,97,103,101,0
    .section __DATA,__data
    .p2align 2
_next_id.id.0:
    .byte 100,0,0,0
    .section __TEXT,__cstring
    .p2align 0
___str.0:
    .byte 110,99,99,0
    .section __TEXT,__cstring
    .p2align 0
___str.1:
    .byte 97,98,99,0
    .section __TEXT,__cstring
    .p2align 0
___str.2:
    .byte 116,104,114,101,101,0
    .section __TEXT,__cstring
    .p2align 0
___str.3:
    .byte 111,110,101,0
    .section __TEXT,__cstring
    .p2align 0
___str.4:
    .byte 116,119,111,0
    .section __TEXT,__cstring
    .p2align 0
___str.5:
    .byte 109,101,115,115,97,103,101,0
    .section __TEXT,__text
    .globl _next_id
    .p2align 4
_next_id:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
.L0:
    movl _next_id.id.0(%rip), %esi
    movl $1, %edi
    movl %esi, %r8d
    addl %edi, %r8d
    movl %r8d, _next_id.id.0(%rip)
    movl %esi, %eax
    leave
    retq
.L1:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _main
    .p2align 4
_main:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
.L2:
    movl $0, -4(%rbp)
    movl _g_int(%rip), %esi
    cmpl $42, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L3
    jmp .L7
.L3:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L5
.L4:
    jmp .L5
.L5:
    leaq _g_array(%rip), %rsi
    movl $0, %edi
    movq $1, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movzbl (%rsi), %esi
    movsbl %sil, %esi
    cmpl $97, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L8
    jmp .L11
.L6:
    movl _g_static(%rip), %esi
    cmpl $7, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L3
    jmp .L4
.L7:
    movl _g_tentative(%rip), %esi
    cmpl $0, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L3
    jmp .L6
.L8:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L10
.L9:
    jmp .L10
.L10:
    leaq _g_table(%rip), %rsi
    movl $0, %edi
    movq $4, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movl (%rsi), %esi
    cmpl $1, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L12
    jmp .L16
.L11:
    leaq _g_array(%rip), %rsi
    movl $3, %edi
    movq $1, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movzbl (%rsi), %esi
    movsbl %sil, %esi
    cmpl $0, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L8
    jmp .L9
.L12:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L14
.L13:
    jmp .L14
.L14:
    leaq _g_matrix(%rip), %rsi
    movl $0, %edi
    movq $12, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    leaq (%rsi), %rsi
    movl $2, %edi
    movq $4, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movl (%rsi), %esi
    cmpl $3, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L17
    jmp .L20
.L15:
    leaq _g_table(%rip), %rsi
    movl $4, %edi
    movq $4, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movl (%rsi), %esi
    cmpl $0, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L12
    jmp .L13
.L16:
    leaq _g_table(%rip), %rsi
    movl $2, %edi
    movq $4, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movl (%rsi), %esi
    cmpl $3, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L12
    jmp .L15
.L17:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L19
.L18:
    jmp .L19
.L19:
    leaq _g_designated(%rip), %rsi
    movl $1, %edi
    movq $4, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movl (%rsi), %esi
    cmpl $4, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L21
    jmp .L25
.L20:
    leaq _g_matrix(%rip), %rsi
    movl $1, %edi
    movq $12, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    leaq (%rsi), %rsi
    movl $0, %edi
    movq $4, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movl (%rsi), %esi
    cmpl $4, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L17
    jmp .L18
.L21:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L23
.L22:
    jmp .L23
.L23:
    movsd _g_pi(%rip), %xmm8
    movsd .L55(%rip), %xmm9
    ucomisd %xmm9, %xmm8
    setne %r10b
    setp %r11b
    orb %r11b, %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L26
    jmp .L27
.L24:
    leaq _g_designated(%rip), %rsi
    movl $0, %edi
    movq $4, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movl (%rsi), %esi
    cmpl $0, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L21
    jmp .L22
.L25:
    leaq _g_designated(%rip), %rsi
    movl $5, %edi
    movq $4, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movl (%rsi), %esi
    cmpl $9, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L21
    jmp .L24
.L26:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L28
.L27:
    jmp .L28
.L28:
    movl _g_rec(%rip), %esi
    cmpl $3, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L29
    jmp .L32
.L29:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L31
.L30:
    jmp .L31
.L31:
    leaq _g_recs(%rip), %rsi
    movl $1, %edi
    movq $16, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movl (%rsi), %esi
    cmpl $2, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L33
    jmp .L36
.L32:
    movq _g_rec+8(%rip), %rsi
    movl $0, %edi
    movq $1, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movzbl (%rsi), %esi
    movsbl %sil, %esi
    cmpl $116, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L29
    jmp .L30
.L33:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L35
.L34:
    jmp .L35
.L35:
    movl _g_const(%rip), %esi
    cmpl $5, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L37
    jmp .L40
.L36:
    leaq _g_recs(%rip), %rsi
    movl $1, %edi
    movq $16, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movq 8(%rsi), %rsi
    movl $1, %edi
    movq $1, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movzbl (%rsi), %esi
    movsbl %sil, %esi
    cmpl $119, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L33
    jmp .L34
.L37:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L39
.L38:
    jmp .L39
.L39:
    leaq _g_message(%rip), %rsi
    movl $0, %edi
    movq $1, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movzbl (%rsi), %esi
    movsbl %sil, %esi
    cmpl $109, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L41
    jmp .L44
.L40:
    movq _g_pointer(%rip), %rsi
    movl (%rsi), %esi
    cmpl $42, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L37
    jmp .L38
.L41:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L43
.L42:
    jmp .L43
.L43:
    movq _g_string(%rip), %rsi
    movl $0, %edi
    movq $1, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movzbl (%rsi), %esi
    movsbl %sil, %esi
    cmpl $110, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L45
    jmp .L48
.L44:
    leaq _g_message(%rip), %rsi
    movl $7, %edi
    movq $1, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movzbl (%rsi), %esi
    movsbl %sil, %esi
    cmpl $0, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L41
    jmp .L42
.L45:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L47
.L46:
    jmp .L47
.L47:
    callq _next_id
    movl %eax, %esi
    cmpl $100, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L49
    jmp .L53
.L48:
    movq _g_string(%rip), %rsi
    movl $2, %edi
    movq $1, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movzbl (%rsi), %esi
    movsbl %sil, %esi
    cmpl $99, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L45
    jmp .L46
.L49:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L51
.L50:
    jmp .L51
.L51:
    movl -4(%rbp), %esi
    movl %esi, %eax
    leave
    retq
.L52:
    callq _next_id
    movl %eax, %esi
    cmpl $102, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L49
    jmp .L50
.L53:
    callq _next_id
    movl %eax, %esi
    cmpl $101, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L49
    jmp .L52
.L54:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__const
    .p2align 3
.L55:
    .quad 4614500768194494464
    .section __TEXT,__text
