    .section __TEXT,__text
    .globl _dense_switch
    .p2align 4
_dense_switch:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movl %edi, -4(%rbp)
.L0:
    movl -4(%rbp), %esi
    jmp .L1
.L1:
    movl %esi, %ecx
    cmpl $7, %ecx
    ja .L11
    leaq .L16(%rip), %r11
    movslq (%r11,%rcx,4), %rcx
    addq %r11, %rcx
    jmp *%rcx
.L2:
    movl $0, %eax
    leave
    retq
.L3:
    movl $1, %eax
    leave
    retq
.L4:
    jmp .L3
.L5:
    jmp .L4
.L6:
    movl $2, %eax
    leave
    retq
.L7:
    jmp .L6
.L8:
    jmp .L7
.L9:
    movl $3, %eax
    leave
    retq
.L10:
    jmp .L9
.L11:
    movl $0, %eax
    leave
    retq
.L12:
    jmp .L8
.L13:
    jmp .L10
.L14:
    jmp .L11
.L15:
    jmp .L2
    .section __TEXT,__const
    .p2align 2
.L16:
    .long .L5 - .L16
    .long .L4 - .L16
    .long .L3 - .L16
    .long .L8 - .L16
    .long .L7 - .L16
    .long .L6 - .L16
    .long .L10 - .L16
    .long .L9 - .L16
    .section __TEXT,__text
    .section __TEXT,__text
    .globl _sparse_switch
    .p2align 4
_sparse_switch:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movl %edi, -4(%rbp)
.L17:
    movl -4(%rbp), %esi
    jmp .L18
.L18:
    cmpl $1, %esi
    je .L20
    cmpl $1000, %esi
    je .L21
    cmpl $4294967291, %esi
    je .L22
    jmp .L23
.L19:
    movl $0, %eax
    leave
    retq
.L20:
    movl $10, %eax
    leave
    retq
.L21:
    movl $20, %eax
    leave
    retq
.L22:
    movl $30, %eax
    leave
    retq
.L23:
    movl $40, %eax
    leave
    retq
.L24:
    jmp .L21
.L25:
    jmp .L22
.L26:
    jmp .L23
.L27:
    jmp .L19
    .section __TEXT,__text
    .globl _fallthrough
    .p2align 4
_fallthrough:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movl %edi, -4(%rbp)
.L28:
    movl $0, -8(%rbp)
    movl -4(%rbp), %esi
    jmp .L29
.L29:
    cmpl $1, %esi
    je .L31
    cmpl $2, %esi
    je .L32
    cmpl $3, %esi
    je .L33
    jmp .L30
.L30:
    movl -8(%rbp), %esi
    movl %esi, %eax
    leave
    retq
.L31:
    movl -8(%rbp), %esi
    movl %esi, %esi
    addl $1, %esi
    movl %esi, -8(%rbp)
    jmp .L32
.L32:
    movl -8(%rbp), %esi
    movl %esi, %esi
    addl $2, %esi
    movl %esi, -8(%rbp)
    jmp .L30
.L33:
    movl -8(%rbp), %esi
    movl %esi, %esi
    addl $4, %esi
    movl %esi, -8(%rbp)
    jmp .L30
.L34:
    jmp .L33
.L35:
    jmp .L30
.L36:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _loops
    .p2align 4
_loops:
    pushq %rbp
    movq %rsp, %rbp
    subq $64, %rsp
    movl %edi, -4(%rbp)
.L37:
    movl $0, -8(%rbp)
    movl $0, -12(%rbp)
    jmp .L38
.L38:
    movl -12(%rbp), %esi
    movl -4(%rbp), %edi
    cmpl %edi, %esi
    setl %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L39
    jmp .L41
.L39:
    movl -12(%rbp), %esi
    cmpl $2, %esi
    sete %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L42
    jmp .L43
.L40:
    movl -12(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -12(%rbp)
    jmp .L38
.L41:
    movl $0, -16(%rbp)
    jmp .L50
.L42:
    jmp .L40
.L43:
    jmp .L44
.L44:
    movl -12(%rbp), %esi
    movl -4(%rbp), %edi
    movl %edi, %edi
    subl $1, %edi
    cmpl %edi, %esi
    sete %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L46
    jmp .L47
.L45:
    jmp .L44
.L46:
    jmp .L41
.L47:
    jmp .L48
.L48:
    movl -8(%rbp), %esi
    movl -12(%rbp), %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -8(%rbp)
    jmp .L40
.L49:
    jmp .L48
.L50:
    movl -16(%rbp), %esi
    cmpl $3, %esi
    setl %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L51
    jmp .L52
.L51:
    movl -8(%rbp), %esi
    movl %esi, %esi
    addl $10, %esi
    movl %esi, -8(%rbp)
    movl -16(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -16(%rbp)
    jmp .L50
.L52:
    movl $0, -20(%rbp)
    jmp .L53
.L53:
    movl -8(%rbp), %esi
    movl %esi, %esi
    addl $100, %esi
    movl %esi, -8(%rbp)
    movl -20(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -20(%rbp)
    jmp .L54
.L54:
    movl -20(%rbp), %esi
    cmpl $2, %esi
    setl %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L53
    jmp .L55
.L55:
    movl -8(%rbp), %esi
    movl %esi, %eax
    leave
    retq
.L56:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _gotos
    .p2align 4
_gotos:
    pushq %rbp
    movq %rsp, %rbp
    subq $64, %rsp
    movl %edi, -4(%rbp)
.L57:
    movl $0, -8(%rbp)
    movl $0, -12(%rbp)
    jmp .L58
.L58:
    movl -12(%rbp), %esi
    movl -4(%rbp), %edi
    cmpl %edi, %esi
    setl %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L59
    jmp .L61
.L59:
    movl $0, -16(%rbp)
    jmp .L62
.L60:
    movl -12(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -12(%rbp)
    jmp .L58
.L61:
    jmp .L69
.L62:
    movl -16(%rbp), %esi
    movl -4(%rbp), %edi
    cmpl %edi, %esi
    setl %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L63
    jmp .L65
.L63:
    movl -12(%rbp), %esi
    movl -16(%rbp), %edi
    movl %esi, %esi
    imull %edi, %esi
    cmpl $6, %esi
    sete %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L66
    jmp .L67
.L64:
    movl -16(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -16(%rbp)
    jmp .L62
.L65:
    jmp .L60
.L66:
    jmp .L69
.L67:
    jmp .L68
.L68:
    movl -8(%rbp), %esi
    movl %esi, %esi
    addl $1, %esi
    movl %esi, -8(%rbp)
    jmp .L64
.L69:
    movl -8(%rbp), %esi
    movl %esi, %eax
    leave
    retq
.L70:
    jmp .L68
.L71:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _shortcircuit
    .p2align 4
_shortcircuit:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movl %edi, -4(%rbp)
.L72:
    movl $0, -8(%rbp)
    movl -4(%rbp), %esi
    cmpl $0, %esi
    setg %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L76
    jmp .L74
.L73:
    movl -8(%rbp), %esi
    movl %esi, %esi
    addl $10, %esi
    movl %esi, -8(%rbp)
    jmp .L75
.L74:
    jmp .L75
.L75:
    movl -4(%rbp), %esi
    cmpl $0, %esi
    setl %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L77
    jmp .L80
.L76:
    movl -8(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -8(%rbp)
    cmpl $0, %esi
    setg %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L73
    jmp .L74
.L77:
    movl -8(%rbp), %esi
    movl %esi, %esi
    addl $100, %esi
    movl %esi, -8(%rbp)
    jmp .L79
.L78:
    jmp .L79
.L79:
    movl -8(%rbp), %esi
    movl %esi, %eax
    leave
    retq
.L80:
    movl -8(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -8(%rbp)
    cmpl $100, %esi
    setg %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L77
    jmp .L78
.L81:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _main
    .p2align 4
_main:
    pushq %rbp
    movq %rsp, %rbp
    subq $64, %rsp
    movq %rbx, -56(%rbp)
.L82:
    movl $0, -4(%rbp)
    movl $0, -8(%rbp)
    jmp .L83
.L83:
    movl -8(%rbp), %esi
    cmpl $10, %esi
    setl %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L84
    jmp .L86
.L84:
    movl -8(%rbp), %esi
    cmpl $2, %esi
    setle %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L87
    jmp .L88
.L85:
    movl -8(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -8(%rbp)
    jmp .L83
.L86:
    movq $1, %rdi
    callq _sparse_switch
    movl %eax, %esi
    cmpl $10, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L99
    jmp .L104
.L87:
    movl $1, %ebx
    jmp .L89
.L88:
    movl -8(%rbp), %esi
    cmpl $5, %esi
    setle %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L90
    jmp .L91
.L89:
    movl %ebx, -12(%rbp)
    movl -8(%rbp), %esi
    movq %rsi, %rdi
    callq _dense_switch
    movl %eax, %esi
    movl -12(%rbp), %edi
    cmpl %edi, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L96
    jmp .L97
.L90:
    movl $2, %esi
    jmp .L92
.L91:
    movl -8(%rbp), %edi
    cmpl $7, %edi
    setle %r10b
    movzbl %r10b, %edi
    cmpl $0, %edi
    jne .L93
    jmp .L94
.L92:
    movl %esi, %ebx
    jmp .L89
.L93:
    movl $3, %edi
    jmp .L95
.L94:
    movl $0, %edi
    jmp .L95
.L95:
    movl %edi, %esi
    jmp .L92
.L96:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L98
.L97:
    jmp .L98
.L98:
    jmp .L85
.L99:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L101
.L100:
    jmp .L101
.L101:
    movq $1, %rdi
    callq _fallthrough
    movl %eax, %esi
    cmpl $3, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L105
    jmp .L110
.L102:
    movq $7, %rdi
    callq _sparse_switch
    movl %eax, %esi
    cmpl $40, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L99
    jmp .L100
.L103:
    movl $5, %esi
    negl %esi
    movq %rsi, %rdi
    callq _sparse_switch
    movl %eax, %esi
    cmpl $30, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L99
    jmp .L102
.L104:
    movq $1000, %rdi
    callq _sparse_switch
    movl %eax, %esi
    cmpl $20, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L99
    jmp .L103
.L105:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L107
.L106:
    jmp .L107
.L107:
    movq $5, %rdi
    callq _loops
    movl %eax, %esi
    movl $0, %edi
    addl $1, %edi
    movl %edi, %edi
    addl $3, %edi
    movl %edi, %edi
    addl $30, %edi
    movl %edi, %edi
    addl $200, %edi
    cmpl %edi, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L111
    jmp .L112
.L108:
    movq $9, %rdi
    callq _fallthrough
    movl %eax, %esi
    cmpl $0, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L105
    jmp .L106
.L109:
    movq $3, %rdi
    callq _fallthrough
    movl %eax, %esi
    cmpl $4, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L105
    jmp .L108
.L110:
    movq $2, %rdi
    callq _fallthrough
    movl %eax, %esi
    cmpl $2, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L105
    jmp .L109
.L111:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L113
.L112:
    jmp .L113
.L113:
    movq $5, %rdi
    callq _gotos
    movl %eax, %esi
    cmpl $13, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L114
    jmp .L115
.L114:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L116
.L115:
    jmp .L116
.L116:
    movq $1, %rdi
    callq _shortcircuit
    movl %eax, %esi
    cmpl $12, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L117
    jmp .L120
.L117:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L119
.L118:
    jmp .L119
.L119:
    movl -4(%rbp), %esi
    movl %esi, %eax
    movq -56(%rbp), %rbx
    leave
    retq
.L120:
    movl $1, %esi
    negl %esi
    movq %rsi, %rdi
    callq _shortcircuit
    movl %eax, %esi
    cmpl $100, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L117
    jmp .L118
.L121:
    movl $0, %eax
    movq -56(%rbp), %rbx
    leave
    retq
