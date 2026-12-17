; Game-free local functions. Check the two register/branch contracts and returns.
option casemap:none
PUBLIC ProbeResult, ResultSite, ProbeUpdate, UpdateSite
.code
ProbeResult PROC FRAME
    push rdi
    .pushreg rdi
    push rsi
    .pushreg rsi
    sub rsp, 28h
    .allocstack 28h
    .endprolog
    mov rdi,rcx
    mov eax,edx
    mov esi,1
ResultSite LABEL BYTE
    cmp eax,esi
    ja near ptr good
    xor eax,eax
    jmp done
good:
    mov eax,1
done:
    add rsp,28h
    pop rsi
    pop rdi
    ret
ProbeResult ENDP

ProbeUpdate PROC FRAME
    sub rsp,48h
    .allocstack 48h
    movaps xmmword ptr [rsp+20h],xmm6
    .savexmm128 xmm6,20h
    movaps xmmword ptr [rsp+30h],xmm7
    .savexmm128 xmm7,30h
    .endprolog
    movaps xmm6,xmm0
    xorps xmm7,xmm7
UpdateSite LABEL BYTE
    movaps xmm2,xmm7
    movaps xmm1,xmm6
    addss xmm1,xmm2
    movaps xmm0,xmm1
    movaps xmm6,xmmword ptr [rsp+20h]
    movaps xmm7,xmmword ptr [rsp+30h]
    add rsp,48h
    ret
ProbeUpdate ENDP
END
