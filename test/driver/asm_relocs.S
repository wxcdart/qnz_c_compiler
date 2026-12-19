.file "asm_relocs.S"
.text
.p2align 4
.globl asm_relocs
.hidden asm_relocs
.type asm_relocs,@function
.Lcode:
asm_relocs:
    call pending@PLT
    jmp pending
.size asm_relocs,.-asm_relocs

.section .asm_data,"a",@progbits
.align 8
.Lstart:
    .quad .Lcode
    .long .Lafter-.Lstart
    .long pending-.
    .uleb128 129
    .sleb128 -65
    .string "a;#b"
.Lafter:
    .byte 0, 0xff
.section .note.GNU-stack,"",@progbits
.ident "ZeroCC assembler fixture"
