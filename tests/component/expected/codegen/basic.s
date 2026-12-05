    .section __DATA,__data
    .globl _g_count
    .p2align 2
_g_count:
    .byte 3,0,0,0
    .section __TEXT,__text
    .globl _add
    .p2align 4
_add:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movl %edi, -4(%rbp)
    movl %esi, -8(%rbp)
.L0:
    movl -4(%rbp), %esi
    movl -8(%rbp), %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, %eax
    leave
    retq
.L1:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _widen
    .p2align 4
_widen:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movl %edi, -4(%rbp)
.L2:
    movl -4(%rbp), %esi
    movslq %esi, %rsi
    movl $1000, %edi
    movslq %edi, %rdi
    movq %rsi, %rsi
    imulq %rdi, %rsi
    movq %rsi, %rax
    leave
    retq
.L3:
    movq $0, %rax
    leave
    retq
    .section __TEXT,__text
    .globl _udiv
    .p2align 4
_udiv:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movl %edi, -4(%rbp)
    movl %esi, -8(%rbp)
.L4:
    movl -4(%rbp), %esi
    movl -8(%rbp), %edi
    movl %esi, %eax
    xorl %edx, %edx
    movl %edi, %r11d
    divl %r11d
    movl %eax, %esi
    movl %esi, %eax
    leave
    retq
.L5:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _srem
    .p2align 4
_srem:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movl %edi, -4(%rbp)
    movl %esi, -8(%rbp)
.L6:
    movl -4(%rbp), %esi
    movl -8(%rbp), %edi
    movl %esi, %eax
    cltd
    movl %edi, %r11d
    idivl %r11d
    movl %edx, %esi
    movl %esi, %eax
    leave
    retq
.L7:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _shifts
    .p2align 4
_shifts:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movl %edi, -4(%rbp)
    movl %esi, -8(%rbp)
.L8:
    movl -4(%rbp), %esi
    movl -8(%rbp), %edi
    movl %edi, %ecx
    movl %esi, %esi
    shll %cl, %esi
    movl -4(%rbp), %edi
    movl -8(%rbp), %r8d
    movl %r8d, %ecx
    movl %edi, %edi
    sarl %cl, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, %eax
    leave
    retq
.L9:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .p2align 4
_helper:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movl %edi, -4(%rbp)
.L10:
    movl -4(%rbp), %esi
    movl -4(%rbp), %edi
    movl %esi, %esi
    imull %edi, %esi
    movl %esi, %esi
    addl $1, %esi
    movl %esi, %eax
    leave
    retq
.L11:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _sum_to
    .p2align 4
_sum_to:
    pushq %rbp
    movq %rsp, %rbp
    subq $64, %rsp
    movl %edi, -4(%rbp)
.L12:
    movl $0, -8(%rbp)
    movl $1, -12(%rbp)
    jmp .L13
.L13:
    movl -12(%rbp), %esi
    movl -4(%rbp), %edi
    cmpl %edi, %esi
    setle %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L14
    jmp .L16
.L14:
    movl -8(%rbp), %esi
    movl -12(%rbp), %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -8(%rbp)
    jmp .L15
.L15:
    movl -12(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -12(%rbp)
    jmp .L13
.L16:
    movl -8(%rbp), %esi
    movl %esi, %eax
    leave
    retq
.L17:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _classify
    .p2align 4
_classify:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movl %edi, -4(%rbp)
.L18:
    movl -4(%rbp), %esi
    cmpl $0, %esi
    setl %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L19
    jmp .L20
.L19:
    movl $1, %esi
    negl %esi
    movl %esi, %eax
    leave
    retq
.L20:
    jmp .L21
.L21:
    movl -4(%rbp), %esi
    cmpl $0, %esi
    sete %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L23
    jmp .L24
.L22:
    jmp .L21
.L23:
    movl $0, %eax
    leave
    retq
.L24:
    jmp .L25
.L25:
    movl $1, %eax
    leave
    retq
.L26:
    jmp .L25
.L27:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _call_chain
    .p2align 4
_call_chain:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movq %rbx, -48(%rbp)
    movl %edi, -4(%rbp)
.L28:
    movl -4(%rbp), %esi
    movq %rsi, %rdi
    movq $1, %rsi
    callq _add
    movl %eax, %esi
    movq %rsi, %rdi
    callq _helper
    movl %eax, %ebx
    movl -4(%rbp), %esi
    movq %rsi, %rdi
    callq _classify
    movl %eax, %esi
    movl %ebx, %ebx
    addl %esi, %ebx
    movl -4(%rbp), %esi
    movq %rsi, %rdi
    callq _widen
    movq %rax, %rsi
    movl %esi, %esi
    movl %esi, %eax
    cltd
    movl $7, %r11d
    idivl %r11d
    movl %edx, %esi
    movl %ebx, %edi
    addl %esi, %edi
    movl %edi, %eax
    movq -48(%rbp), %rbx
    leave
    retq
.L29:
    movl $0, %eax
    movq -48(%rbp), %rbx
    leave
    retq
    .section __TEXT,__text
    .globl _main
    .p2align 4
_main:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
.L30:
    movl $0, -4(%rbp)
    movq $2, %rdi
    movq $3, %rsi
    callq _add
    movl %eax, %esi
    cmpl $5, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L31
    jmp .L32
.L31:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L33
.L32:
    jmp .L33
.L33:
    movq $4, %rdi
    callq _widen
    movq %rax, %rsi
    movl $4000, %edi
    movslq %edi, %rdi
    cmpq %rdi, %rsi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L34
    jmp .L35
.L34:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L36
.L35:
    jmp .L36
.L36:
    movq $4000000000, %rdi
    movq $4, %rsi
    callq _udiv
    movl %eax, %esi
    cmpl $1000000000, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L37
    jmp .L38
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
    movl $7, %esi
    negl %esi
    movq %rsi, %rdi
    movq $2, %rsi
    callq _srem
    movl %eax, %esi
    movl $1, %edi
    negl %edi
    cmpl %edi, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L40
    jmp .L41
.L40:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L42
.L41:
    jmp .L42
.L42:
    movq $1, %rdi
    movq $3, %rsi
    callq _shifts
    movl %eax, %esi
    cmpl $8, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L43
    jmp .L44
.L43:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L45
.L44:
    jmp .L45
.L45:
    movq $10, %rdi
    callq _sum_to
    movl %eax, %esi
    cmpl $55, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L46
    jmp .L47
.L46:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L48
.L47:
    jmp .L48
.L48:
    movl $5, %esi
    negl %esi
    movq %rsi, %rdi
    callq _classify
    movl %eax, %esi
    movl $1, %edi
    negl %edi
    cmpl %edi, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L49
    jmp .L53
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
    movq $2, %rdi
    callq _call_chain
    movl %eax, %esi
    movl $10, %edi
    addl $1, %edi
    movl %edi, %edi
    addl $0, %edi
    movl $2000, %eax
    cltd
    movl $7, %r11d
    idivl %r11d
    movl %edx, %r8d
    movl %edi, %edi
    addl %r8d, %edi
    cmpl %edi, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L54
    jmp .L55
.L52:
    movq $7, %rdi
    callq _classify
    movl %eax, %esi
    cmpl $1, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L49
    jmp .L50
.L53:
    movq $0, %rdi
    callq _classify
    movl %eax, %esi
    cmpl $0, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L49
    jmp .L52
.L54:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L56
.L55:
    jmp .L56
.L56:
    movl _g_count(%rip), %esi
    cmpl $3, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L57
    jmp .L58
.L57:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L59
.L58:
    jmp .L59
.L59:
    movl -4(%rbp), %esi
    movl %esi, %eax
    leave
    retq
.L60:
    movl $0, %eax
    leave
    retq
