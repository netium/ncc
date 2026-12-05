    .section __TEXT,__text
    .globl _dmul
    .p2align 4
_dmul:
    pushq %rbp
    movq %rsp, %rbp
    subq $64, %rsp
    movsd %xmm0, -8(%rbp)
    movsd %xmm1, -16(%rbp)
.L0:
    movsd -8(%rbp), %xmm8
    movsd -16(%rbp), %xmm9
    movsd %xmm8, %xmm8
    mulsd %xmm9, %xmm8
    movsd %xmm8, %xmm0
    leave
    retq
.L1:
    movsd .L2(%rip), %xmm8
    movsd %xmm8, %xmm0
    leave
    retq
    .section __TEXT,__const
    .p2align 3
.L2:
    .quad 0
    .section __TEXT,__text
    .section __TEXT,__text
    .globl _fadd
    .p2align 4
_fadd:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movss %xmm0, -4(%rbp)
    movss %xmm1, -8(%rbp)
.L3:
    movss -4(%rbp), %xmm8
    movss -8(%rbp), %xmm9
    movss %xmm8, %xmm8
    addss %xmm9, %xmm8
    movss %xmm8, %xmm0
    leave
    retq
.L4:
    movss .L5(%rip), %xmm8
    movss %xmm8, %xmm0
    leave
    retq
    .section __TEXT,__const
    .p2align 2
.L5:
    .long 0
    .section __TEXT,__text
    .section __TEXT,__text
    .globl _from_int
    .p2align 4
_from_int:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movl %edi, -4(%rbp)
.L6:
    movl -4(%rbp), %esi
    cvtsi2sdl %esi, %xmm8
    movsd %xmm8, %xmm0
    leave
    retq
.L7:
    movsd .L8(%rip), %xmm8
    movsd %xmm8, %xmm0
    leave
    retq
    .section __TEXT,__const
    .p2align 3
.L8:
    .quad 0
    .section __TEXT,__text
    .section __TEXT,__text
    .globl _from_unsigned
    .p2align 4
_from_unsigned:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movl %edi, -4(%rbp)
.L9:
    movl -4(%rbp), %esi
    movl %esi, %esi
    cvtsi2ssq %rsi, %xmm8
    movss %xmm8, %xmm0
    leave
    retq
.L10:
    movss .L11(%rip), %xmm8
    movss %xmm8, %xmm0
    leave
    retq
    .section __TEXT,__const
    .p2align 2
.L11:
    .long 0
    .section __TEXT,__text
    .section __TEXT,__text
    .globl _to_int
    .p2align 4
_to_int:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movsd %xmm0, -8(%rbp)
.L12:
    movsd -8(%rbp), %xmm8
    cvttsd2sil %xmm8, %esi
    movl %esi, %eax
    leave
    retq
.L13:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _to_unsigned
    .p2align 4
_to_unsigned:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movsd %xmm0, -8(%rbp)
.L14:
    movsd -8(%rbp), %xmm8
    cvttsd2siq %xmm8, %rax
    movl %eax, %esi
    movl %esi, %eax
    leave
    retq
.L15:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _negate
    .p2align 4
_negate:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movsd %xmm0, -8(%rbp)
.L16:
    movsd -8(%rbp), %xmm8
    movsd .L18(%rip), %xmm9
    subsd %xmm8, %xmm9
    movsd %xmm9, %xmm0
    leave
    retq
.L17:
    movsd .L18(%rip), %xmm8
    movsd %xmm8, %xmm0
    leave
    retq
    .section __TEXT,__const
    .p2align 3
.L18:
    .quad 0
    .section __TEXT,__text
    .section __TEXT,__text
    .globl _less
    .p2align 4
_less:
    pushq %rbp
    movq %rsp, %rbp
    subq $64, %rsp
    movsd %xmm0, -8(%rbp)
    movsd %xmm1, -16(%rbp)
.L19:
    movsd -8(%rbp), %xmm8
    movsd -16(%rbp), %xmm9
    ucomisd %xmm8, %xmm9
    seta %r10b
    movzbl %r10b, %esi
    movl %esi, %eax
    leave
    retq
.L20:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _equal
    .p2align 4
_equal:
    pushq %rbp
    movq %rsp, %rbp
    subq $64, %rsp
    movsd %xmm0, -8(%rbp)
    movsd %xmm1, -16(%rbp)
.L21:
    movsd -8(%rbp), %xmm8
    movsd -16(%rbp), %xmm9
    ucomisd %xmm9, %xmm8
    sete %r10b
    setnp %r11b
    andb %r11b, %r10b
    movzbl %r10b, %esi
    movl %esi, %eax
    leave
    retq
.L22:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _accumulate
    .p2align 4
_accumulate:
    pushq %rbp
    movq %rsp, %rbp
    subq $64, %rsp
    movl %edi, -4(%rbp)
.L23:
    movsd .L29(%rip), %xmm8
    movsd %xmm8, -16(%rbp)
    movl $0, -20(%rbp)
    jmp .L24
.L24:
    movl -20(%rbp), %esi
    movl -4(%rbp), %edi
    cmpl %edi, %esi
    setl %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L25
    jmp .L27
.L25:
    movsd -16(%rbp), %xmm8
    movl -20(%rbp), %esi
    cvtsi2sdl %esi, %xmm9
    movsd .L30(%rip), %xmm10
    movsd %xmm9, %xmm9
    mulsd %xmm10, %xmm9
    movsd %xmm8, %xmm8
    addsd %xmm9, %xmm8
    movsd %xmm8, -16(%rbp)
    jmp .L26
.L26:
    movl -20(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -20(%rbp)
    jmp .L24
.L27:
    movsd -16(%rbp), %xmm8
    movsd %xmm8, %xmm0
    leave
    retq
.L28:
    movsd .L29(%rip), %xmm8
    movsd %xmm8, %xmm0
    leave
    retq
    .section __TEXT,__const
    .p2align 3
.L29:
    .quad 0
    .p2align 3
.L30:
    .quad 4602678819172646912
    .section __TEXT,__text
    .section __TEXT,__text
    .globl _mixed
    .p2align 4
_mixed:
    pushq %rbp
    movq %rsp, %rbp
    subq $64, %rsp
    movss %xmm0, -4(%rbp)
    movsd %xmm1, -16(%rbp)
    movl %edi, -20(%rbp)
.L31:
    movss -4(%rbp), %xmm8
    movsd -16(%rbp), %xmm9
    cvtsd2ss %xmm9, %xmm9
    movss %xmm8, %xmm8
    addss %xmm9, %xmm8
    movl -20(%rbp), %esi
    cvtsi2ssl %esi, %xmm9
    movss %xmm8, %xmm8
    addss %xmm9, %xmm8
    movss %xmm8, %xmm0
    leave
    retq
.L32:
    movss .L33(%rip), %xmm8
    movss %xmm8, %xmm0
    leave
    retq
    .section __TEXT,__const
    .p2align 2
.L33:
    .long 0
    .section __TEXT,__text
    .section __TEXT,__text
    .globl _main
    .p2align 4
_main:
    pushq %rbp
    movq %rsp, %rbp
    subq $64, %rsp
.L34:
    movl $0, -4(%rbp)
    movsd .L75(%rip), %xmm8
    movsd .L76(%rip), %xmm9
    movq %xmm8, %xmm0
    movq %xmm9, %xmm1
    callq _dmul
    movsd %xmm0, %xmm8
    movsd .L77(%rip), %xmm9
    ucomisd %xmm9, %xmm8
    setne %r10b
    setp %r11b
    orb %r11b, %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L35
    jmp .L36
.L35:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L37
.L36:
    jmp .L37
.L37:
    movss .L78(%rip), %xmm8
    movss .L79(%rip), %xmm9
    movq %xmm8, %xmm0
    movq %xmm9, %xmm1
    callq _fadd
    movss %xmm0, %xmm8
    movss .L80(%rip), %xmm9
    ucomiss %xmm9, %xmm8
    setne %r10b
    setp %r11b
    orb %r11b, %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L38
    jmp .L39
.L38:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L40
.L39:
    jmp .L40
.L40:
    movl $7, %esi
    negl %esi
    movq %rsi, %rdi
    callq _from_int
    movsd %xmm0, %xmm8
    movsd .L81(%rip), %xmm9
    movsd .L82(%rip), %xmm10
    subsd %xmm9, %xmm10
    ucomisd %xmm10, %xmm8
    setne %r10b
    setp %r11b
    orb %r11b, %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L41
    jmp .L42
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
    movq $4000000000, %rdi
    callq _from_unsigned
    movss %xmm0, %xmm8
    movss .L83(%rip), %xmm9
    ucomiss %xmm9, %xmm8
    setne %r10b
    setp %r11b
    orb %r11b, %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L44
    jmp .L45
.L44:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L46
.L45:
    jmp .L46
.L46:
    movsd .L84(%rip), %xmm8
    movq %xmm8, %xmm0
    callq _to_int
    movl %eax, %esi
    cmpl $3, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L47
    jmp .L50
.L47:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L49
.L48:
    jmp .L49
.L49:
    movsd .L85(%rip), %xmm8
    movq %xmm8, %xmm0
    callq _to_unsigned
    movl %eax, %esi
    cmpl $4294967295, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L51
    jmp .L52
.L50:
    movsd .L84(%rip), %xmm8
    movsd .L82(%rip), %xmm9
    subsd %xmm8, %xmm9
    movq %xmm9, %xmm0
    callq _to_int
    movl %eax, %esi
    movl $3, %edi
    negl %edi
    cmpl %edi, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L47
    jmp .L48
.L51:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L53
.L52:
    jmp .L53
.L53:
    movsd .L75(%rip), %xmm8
    movq %xmm8, %xmm0
    callq _negate
    movsd %xmm0, %xmm8
    movsd .L75(%rip), %xmm9
    movsd .L82(%rip), %xmm10
    subsd %xmm9, %xmm10
    ucomisd %xmm10, %xmm8
    setne %r10b
    setp %r11b
    orb %r11b, %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L54
    jmp .L55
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
    movsd .L86(%rip), %xmm8
    movsd .L87(%rip), %xmm9
    movq %xmm8, %xmm0
    movq %xmm9, %xmm1
    callq _less
    movl %eax, %esi
    cmpl $0, %esi
    jne .L60
    jmp .L57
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
    movsd .L88(%rip), %xmm8
    movsd .L88(%rip), %xmm9
    movq %xmm8, %xmm0
    movq %xmm9, %xmm1
    callq _equal
    movl %eax, %esi
    cmpl $0, %esi
    jne .L64
    jmp .L61
.L60:
    movsd .L87(%rip), %xmm8
    movsd .L86(%rip), %xmm9
    movq %xmm8, %xmm0
    movq %xmm9, %xmm1
    callq _less
    movl %eax, %esi
    cmpl $0, %esi
    jne .L57
    jmp .L58
.L61:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L63
.L62:
    jmp .L63
.L63:
    movq $4, %rdi
    callq _accumulate
    movsd %xmm0, %xmm8
    movsd .L82(%rip), %xmm9
    movsd .L89(%rip), %xmm10
    movsd %xmm9, %xmm9
    addsd %xmm10, %xmm9
    movsd .L86(%rip), %xmm10
    movsd %xmm9, %xmm9
    addsd %xmm10, %xmm9
    movsd .L88(%rip), %xmm10
    movsd %xmm9, %xmm9
    addsd %xmm10, %xmm9
    ucomisd %xmm9, %xmm8
    setne %r10b
    setp %r11b
    orb %r11b, %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L65
    jmp .L66
.L64:
    movsd .L88(%rip), %xmm8
    movsd .L75(%rip), %xmm9
    movq %xmm8, %xmm0
    movq %xmm9, %xmm1
    callq _equal
    movl %eax, %esi
    cmpl $0, %esi
    jne .L61
    jmp .L62
.L65:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L67
.L66:
    jmp .L67
.L67:
    movss .L90(%rip), %xmm8
    movsd .L87(%rip), %xmm9
    movq %xmm8, %xmm0
    movq %xmm9, %xmm1
    movq $3, %rdi
    callq _mixed
    movss %xmm0, %xmm8
    movss .L91(%rip), %xmm9
    ucomiss %xmm9, %xmm8
    setne %r10b
    setp %r11b
    orb %r11b, %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L68
    jmp .L69
.L68:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L70
.L69:
    jmp .L70
.L70:
    movsd .L82(%rip), %xmm8
    movsd %xmm8, -16(%rbp)
    movsd -16(%rbp), %xmm8
    movsd -16(%rbp), %xmm9
    movsd %xmm8, %xmm8
    divsd %xmm9, %xmm8
    movsd -16(%rbp), %xmm9
    movsd -16(%rbp), %xmm10
    movsd %xmm9, %xmm9
    divsd %xmm10, %xmm9
    ucomisd %xmm9, %xmm8
    sete %r10b
    setnp %r11b
    andb %r11b, %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L71
    jmp .L72
.L71:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L73
.L72:
    jmp .L73
.L73:
    movl -4(%rbp), %esi
    movl %esi, %eax
    leave
    retq
.L74:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__const
    .p2align 3
.L75:
    .quad 4612811918334230528
    .p2align 3
.L76:
    .quad 4616189618054758400
    .p2align 3
.L77:
    .quad 4621819117588971520
    .p2align 2
.L78:
    .long 1069547520
    .p2align 2
.L79:
    .long 1074790400
    .p2align 2
.L80:
    .long 1081081856
    .p2align 3
.L81:
    .quad 4619567317775286272
    .p2align 3
.L82:
    .quad 0
    .p2align 2
.L83:
    .long 1332636456
    .p2align 3
.L84:
    .quad 4616167100056621548
    .p2align 3
.L85:
    .quad 4751297606873776128
    .p2align 3
.L86:
    .quad 4607182418800017408
    .p2align 3
.L87:
    .quad 4611686018427387904
    .p2align 3
.L88:
    .quad 4609434218613702656
    .p2align 3
.L89:
    .quad 4602678819172646912
    .p2align 2
.L90:
    .long 1065353216
    .p2align 2
.L91:
    .long 1086324736
    .section __TEXT,__text
