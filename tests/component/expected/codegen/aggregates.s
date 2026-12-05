    .section __TEXT,__text
    .globl _make_point
    .p2align 4
_make_point:
    pushq %rbp
    movq %rsp, %rbp
    subq $64, %rsp
    movl %edi, -12(%rbp)
    movl %esi, -16(%rbp)
.L0:
    movl -12(%rbp), %esi
    movl %esi, -24(%rbp)
    movl -16(%rbp), %esi
    movl %esi, -20(%rbp)
    movq -24(%rbp), %r10
    movq %r10, -8(%rbp)
    movq -8(%rbp), %rax
    leave
    retq
.L1:
    movq -8(%rbp), %rax
    leave
    retq
    .section __TEXT,__text
    .globl _point_sum
    .p2align 4
_point_sum:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movq %rdi, -8(%rbp)
.L2:
    movl -8(%rbp), %esi
    movl -4(%rbp), %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, %eax
    leave
    retq
.L3:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _make_pair
    .p2align 4
_make_pair:
    pushq %rbp
    movq %rsp, %rbp
    subq $96, %rsp
    movsd %xmm0, -24(%rbp)
    movsd %xmm1, -32(%rbp)
.L4:
    movq $0, -48(%rbp)
    movq $0, -40(%rbp)
    movsd -24(%rbp), %xmm8
    movsd %xmm8, -48(%rbp)
    movsd -32(%rbp), %xmm8
    movsd %xmm8, -40(%rbp)
    movq -48(%rbp), %r10
    movq %r10, -16(%rbp)
    movq -40(%rbp), %r10
    movq %r10, -8(%rbp)
    movsd -16(%rbp), %xmm0
    movsd -8(%rbp), %xmm1
    leave
    retq
.L5:
    movsd -16(%rbp), %xmm0
    movsd -8(%rbp), %xmm1
    leave
    retq
    .section __TEXT,__text
    .globl _pair_sum
    .p2align 4
_pair_sum:
    pushq %rbp
    movq %rsp, %rbp
    subq $64, %rsp
    movsd %xmm0, -16(%rbp)
    movsd %xmm1, -8(%rbp)
.L6:
    movsd -16(%rbp), %xmm8
    movsd -8(%rbp), %xmm9
    movsd %xmm8, %xmm8
    addsd %xmm9, %xmm8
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
    .globl _make_mixed
    .p2align 4
_make_mixed:
    pushq %rbp
    movq %rsp, %rbp
    subq $96, %rsp
    movl %edi, -20(%rbp)
    movsd %xmm0, -32(%rbp)
.L9:
    movq $0, -48(%rbp)
    movq $0, -40(%rbp)
    movl -20(%rbp), %esi
    movl %esi, -48(%rbp)
    movsd -32(%rbp), %xmm8
    movsd %xmm8, -40(%rbp)
    movq -48(%rbp), %r10
    movq %r10, -16(%rbp)
    movq -40(%rbp), %r10
    movq %r10, -8(%rbp)
    movq -16(%rbp), %rax
    movsd -8(%rbp), %xmm0
    leave
    retq
.L10:
    movq -16(%rbp), %rax
    movsd -8(%rbp), %xmm0
    leave
    retq
    .section __TEXT,__text
    .globl _mixed_sum
    .p2align 4
_mixed_sum:
    pushq %rbp
    movq %rsp, %rbp
    subq $64, %rsp
    movq %rdi, -16(%rbp)
    movsd %xmm0, -8(%rbp)
.L11:
    movl -16(%rbp), %esi
    cvtsi2sdl %esi, %xmm8
    movsd -8(%rbp), %xmm9
    movsd %xmm8, %xmm8
    addsd %xmm9, %xmm8
    movsd %xmm8, %xmm0
    leave
    retq
.L12:
    movsd .L13(%rip), %xmm8
    movsd %xmm8, %xmm0
    leave
    retq
    .section __TEXT,__const
    .p2align 3
.L13:
    .quad 0
    .section __TEXT,__text
    .section __TEXT,__text
    .globl _make_small
    .p2align 4
_make_small:
    pushq %rbp
    movq %rsp, %rbp
    subq $64, %rsp
    movb %dil, -4(%rbp)
    movb %sil, -5(%rbp)
    movb %dl, -6(%rbp)
.L14:
    movw $0, -9(%rbp)
    movb $0, -7(%rbp)
    movzbl -4(%rbp), %esi
    movb %sil, -9(%rbp)
    movzbl -5(%rbp), %esi
    movb %sil, -8(%rbp)
    movzbl -6(%rbp), %esi
    movb %sil, -7(%rbp)
    movw -9(%rbp), %r10w
    movw %r10w, -3(%rbp)
    movb -7(%rbp), %r10b
    movb %r10b, -1(%rbp)
    movw -3(%rbp), %ax
    movzbl -1(%rbp), %r10d
    shlq $16, %r10
    orq %r10, %rax
    leave
    retq
.L15:
    movw -3(%rbp), %ax
    movzbl -1(%rbp), %r10d
    shlq $16, %r10
    orq %r10, %rax
    leave
    retq
    .section __TEXT,__text
    .globl _small_sum
    .p2align 4
_small_sum:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movw %di, -3(%rbp)
    movq %rdi, %r10
    shrq $16, %r10
    movb %r10b, -1(%rbp)
.L16:
    movzbl -3(%rbp), %esi
    movsbl %sil, %esi
    movzbl -2(%rbp), %edi
    movsbl %dil, %edi
    movl %esi, %esi
    addl %edi, %esi
    movzbl -1(%rbp), %edi
    movsbl %dil, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, %eax
    leave
    retq
.L17:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _make_big
    .p2align 4
_make_big:
    pushq %rbp
    movq %rsp, %rbp
    subq $128, %rsp
    movq %rdi, -80(%rbp)
    movl %esi, -36(%rbp)
.L18:
    movl $0, -72(%rbp)
    jmp .L19
.L19:
    movl -72(%rbp), %esi
    cmpl $8, %esi
    setl %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L20
    jmp .L22
.L20:
    movl -72(%rbp), %esi
    leaq -68(%rbp), %rdi
    movq $4, %r8
    movslq %esi, %rsi
    movq %rsi, %rsi
    imulq %r8, %rsi
    movq %rdi, %rdi
    addq %rsi, %rdi
    movl -36(%rbp), %esi
    movl -72(%rbp), %r8d
    movl %esi, %esi
    addl %r8d, %esi
    movl %esi, (%rdi)
    jmp .L21
.L21:
    movl -72(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -72(%rbp)
    jmp .L19
.L22:
    leaq -32(%rbp), %rsi
    movq %rsi, %rdi
    leaq -68(%rbp), %rsi
    movq %rsi, %rsi
    movq $32, %rdx
    callq _memcpy
    movq -80(%rbp), %r11
    movq -32(%rbp), %r10
    movq %r10, (%r11)
    movq -24(%rbp), %r10
    movq %r10, 8(%r11)
    movq -16(%rbp), %r10
    movq %r10, 16(%r11)
    movq -8(%rbp), %r10
    movq %r10, 24(%r11)
    movq -80(%rbp), %rax
    leave
    retq
.L23:
    movq -80(%rbp), %r11
    movq -32(%rbp), %r10
    movq %r10, (%r11)
    movq -24(%rbp), %r10
    movq %r10, 8(%r11)
    movq -16(%rbp), %r10
    movq %r10, 16(%r11)
    movq -8(%rbp), %r10
    movq %r10, 24(%r11)
    movq -80(%rbp), %rax
    leave
    retq
    .section __TEXT,__text
    .globl _big_sum
    .p2align 4
_big_sum:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
.L24:
    movl $0, -4(%rbp)
    movl $0, -8(%rbp)
    jmp .L25
.L25:
    movl -8(%rbp), %esi
    cmpl $8, %esi
    setl %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L26
    jmp .L28
.L26:
    movl -4(%rbp), %esi
    movl -8(%rbp), %edi
    leaq 16(%rbp), %r8
    movq $4, %r9
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r9, %rdi
    movq %r8, %r8
    addq %rdi, %r8
    movl (%r8), %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L27
.L27:
    movl -8(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -8(%rbp)
    jmp .L25
.L28:
    movl -4(%rbp), %esi
    movl %esi, %eax
    leave
    retq
.L29:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _bits_total
    .p2align 4
_bits_total:
    pushq %rbp
    movq %rsp, %rbp
    subq $48, %rsp
    movl %edi, -4(%rbp)
.L30:
    movl -4(%rbp), %esi
    movl %esi, %esi
    movq %rsi, %rsi
    shlq $61, %rsi
    movq %rsi, %rsi
    shrq $61, %rsi
    movl -4(%rbp), %edi
    movl %edi, %edi
    movq %rdi, %rdi
    shlq $56, %rdi
    movq %rdi, %rdi
    shrq $59, %rdi
    movl %esi, %esi
    movl %edi, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl -4(%rbp), %edi
    movslq %edi, %rdi
    movq %rdi, %rdi
    shlq $52, %rdi
    movq %rdi, %rdi
    sarq $60, %rdi
    movl %edi, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, %eax
    leave
    retq
.L31:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__text
    .globl _main
    .p2align 4
_main:
    pushq %rbp
    movq %rsp, %rbp
    subq $208, %rsp
.L32:
    movl $0, -4(%rbp)
    movq $0, -12(%rbp)
    movq $3, %rdi
    movq $4, %rsi
    callq _make_point
    movq %rax, -20(%rbp)
    movq -20(%rbp), %r10
    movq %r10, -12(%rbp)
    movl -12(%rbp), %esi
    cmpl $3, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L33
    jmp .L37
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
    movq $0, -40(%rbp)
    movq $0, -32(%rbp)
    movsd .L65(%rip), %xmm8
    movsd .L66(%rip), %xmm9
    movq %xmm8, %xmm0
    movq %xmm9, %xmm1
    callq _make_pair
    movsd %xmm0, -56(%rbp)
    movsd %xmm1, -48(%rbp)
    movq -56(%rbp), %r10
    movq %r10, -40(%rbp)
    movq -48(%rbp), %r10
    movq %r10, -32(%rbp)
    movsd -40(%rbp), %xmm8
    movsd .L65(%rip), %xmm9
    ucomisd %xmm9, %xmm8
    setne %r10b
    setp %r11b
    orb %r11b, %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L38
    jmp .L42
.L36:
    movq -12(%rbp), %rsi
    movq %rsi, %rdi
    callq _point_sum
    movl %eax, %esi
    cmpl $7, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L33
    jmp .L34
.L37:
    movl -8(%rbp), %esi
    cmpl $4, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L33
    jmp .L36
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
    movq $0, -72(%rbp)
    movq $0, -64(%rbp)
    movsd .L67(%rip), %xmm8
    movq $2, %rdi
    movq %xmm8, %xmm0
    callq _make_mixed
    movq %rax, -88(%rbp)
    movsd %xmm0, -80(%rbp)
    movq -88(%rbp), %r10
    movq %r10, -72(%rbp)
    movq -80(%rbp), %r10
    movq %r10, -64(%rbp)
    movl -72(%rbp), %esi
    cmpl $2, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L43
    jmp .L47
.L41:
    movsd -40(%rbp), %xmm8
    movsd -32(%rbp), %xmm9
    movq %xmm8, %xmm0
    movq %xmm9, %xmm1
    callq _pair_sum
    movsd %xmm0, %xmm8
    movsd .L68(%rip), %xmm9
    ucomisd %xmm9, %xmm8
    setne %r10b
    setp %r11b
    orb %r11b, %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L38
    jmp .L39
.L42:
    movsd -32(%rbp), %xmm8
    movsd .L66(%rip), %xmm9
    ucomisd %xmm9, %xmm8
    setne %r10b
    setp %r11b
    orb %r11b, %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L38
    jmp .L41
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
    movw $0, -91(%rbp)
    movb $0, -89(%rbp)
    movl $1, %esi
    movb %sil, %sil
    movl $2, %edi
    movb %dil, %dil
    movl $3, %r8d
    movb %r8b, %r8b
    movq %r8, %rdx
    movq %rdi, %r10
    movq %rsi, %rdi
    movq %r10, %rsi
    callq _make_small
    movw %ax, -94(%rbp)
    movq %rax, %r10
    shrq $16, %r10
    movb %r10b, -92(%rbp)
    movw -94(%rbp), %r10w
    movw %r10w, -91(%rbp)
    movb -92(%rbp), %r10b
    movb %r10b, -89(%rbp)
    movzbl -91(%rbp), %esi
    movsbl %sil, %esi
    cmpl $1, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L48
    jmp .L53
.L46:
    movq -72(%rbp), %rsi
    movsd -64(%rbp), %xmm8
    movq %rsi, %rdi
    movq %xmm8, %xmm0
    callq _mixed_sum
    movsd %xmm0, %xmm8
    movsd .L69(%rip), %xmm9
    ucomisd %xmm9, %xmm8
    setne %r10b
    setp %r11b
    orb %r11b, %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L43
    jmp .L44
.L47:
    movsd -64(%rbp), %xmm8
    movsd .L67(%rip), %xmm9
    ucomisd %xmm9, %xmm8
    setne %r10b
    setp %r11b
    orb %r11b, %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L43
    jmp .L46
.L48:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L50
.L49:
    jmp .L50
.L50:
    leaq -128(%rbp), %rsi
    movq %rsi, %rdi
    movl $0, %esi
    movq $32, %rdx
    callq _memset
    movq $10, %rsi
    leaq -160(%rbp), %rdi
    callq _make_big
    leaq -128(%rbp), %rsi
    movq %rsi, %rdi
    leaq -160(%rbp), %rsi
    movq %rsi, %rsi
    movq $32, %rdx
    callq _memcpy
    subq $32, %rsp
    movq -128(%rbp), %r10
    movq %r10, (%rsp)
    movq -120(%rbp), %r10
    movq %r10, 8(%rsp)
    movq -112(%rbp), %r10
    movq %r10, 16(%rsp)
    movq -104(%rbp), %r10
    movq %r10, 24(%rsp)
    callq _big_sum
    addq $32, %rsp
    movl %eax, %esi
    movl $10, %edi
    addl $11, %edi
    movl %edi, %edi
    addl $12, %edi
    movl %edi, %edi
    addl $13, %edi
    movl %edi, %edi
    addl $14, %edi
    movl %edi, %edi
    addl $15, %edi
    movl %edi, %edi
    addl $16, %edi
    movl %edi, %edi
    addl $17, %edi
    cmpl %edi, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L54
    jmp .L55
.L51:
    movzwq -91(%rbp), %rsi
    movzbq -89(%rbp), %r10
    shlq $16, %r10
    orq %r10, %rsi
    movq %rsi, %rdi
    callq _small_sum
    movl %eax, %esi
    cmpl $6, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L48
    jmp .L49
.L52:
    movzbl -89(%rbp), %esi
    movsbl %sil, %esi
    cmpl $3, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L48
    jmp .L51
.L53:
    movzbl -90(%rbp), %esi
    movsbl %sil, %esi
    cmpl $2, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L48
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
    movl $5, %esi
    movl -164(%rbp), %edi
    movl %edi, %edi
    movq %rdi, %rdi
    andq $-8, %rdi
    movl %esi, %esi
    movq %rsi, %rsi
    andq $7, %rsi
    movq %rdi, %rdi
    orq %rsi, %rdi
    movl %edi, %esi
    movl %esi, -164(%rbp)
    movl $20, %esi
    movl -164(%rbp), %edi
    movl %edi, %edi
    movq %rdi, %rdi
    andq $-249, %rdi
    movl %esi, %esi
    movq %rsi, %rsi
    andq $31, %rsi
    movq %rsi, %rsi
    shlq $3, %rsi
    movq %rdi, %rdi
    orq %rsi, %rdi
    movl %edi, %esi
    movl %esi, -164(%rbp)
    movl $3, %esi
    negl %esi
    movl -164(%rbp), %edi
    movl %edi, %edi
    movq %rdi, %rdi
    andq $-3841, %rdi
    movslq %esi, %rsi
    movq %rsi, %rsi
    andq $15, %rsi
    movq %rsi, %rsi
    shlq $8, %rsi
    movq %rdi, %rdi
    orq %rsi, %rdi
    movl %edi, %esi
    movl %esi, -164(%rbp)
    movl -164(%rbp), %esi
    movq %rsi, %rdi
    callq _bits_total
    movl %eax, %esi
    movl $5, %edi
    addl $20, %edi
    movl %edi, %edi
    subl $3, %edi
    cmpl %edi, %esi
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
    movl $0, -168(%rbp)
    movss .L70(%rip), %xmm8
    movss %xmm8, -168(%rbp)
    leaq -168(%rbp), %rsi
    movl $3, %edi
    movq $1, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movzbl (%rsi), %esi
    movsbl %sil, %esi
    cmpl $63, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L60
    jmp .L63
.L60:
    movl -4(%rbp), %esi
    movl $1, %edi
    movl %esi, %esi
    addl %edi, %esi
    movl %esi, -4(%rbp)
    jmp .L62
.L61:
    jmp .L62
.L62:
    movl -4(%rbp), %esi
    movl %esi, %eax
    leave
    retq
.L63:
    leaq -168(%rbp), %rsi
    movl $2, %edi
    movq $1, %r8
    movslq %edi, %rdi
    movq %rdi, %rdi
    imulq %r8, %rdi
    movq %rsi, %rsi
    addq %rdi, %rsi
    movzbl (%rsi), %esi
    movsbl %sil, %esi
    movl $128, %edi
    movb %dil, %dil
    movsbl %dil, %edi
    cmpl %edi, %esi
    setne %r10b
    movzbl %r10b, %esi
    cmpl $0, %esi
    jne .L60
    jmp .L61
.L64:
    movl $0, %eax
    leave
    retq
    .section __TEXT,__const
    .p2align 3
.L65:
    .quad 4609434218613702656
    .p2align 3
.L66:
    .quad 4612248968380809216
    .p2align 3
.L67:
    .quad 4602678819172646912
    .p2align 3
.L68:
    .quad 4615626668101337088
    .p2align 3
.L69:
    .quad 4612811918334230528
    .p2align 2
.L70:
    .long 1065353216
    .section __TEXT,__text
