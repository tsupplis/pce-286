; Reset ROM fragment for test_ibmpc_startup.py. The harness supplies
; independent expectations for controls, configuration export and media.
bits 16
cpu 8086
%include "pce.inc"

%macro check_status 1
; Keep going on error so the host can check both file writes independently.
%if %1
    jnc %%ok
%else
    jnc %%error
    cmp ax,1
    je %%ok
%endif
%%error:
    inc bp
%%ok:
%endmacro

xor bp,bp
mov ax,cs
mov ds,ax
mov es,ax

; The harness appends four zero-terminated names in 256-byte slots.
mov si,save
mov di,names
pce PCE_HOOK_SET_MSG
check_status SAVE
mov si,short_save
mov di,names+256
db 66h,66h,05h,00h             ; PCEH_MSG
check_status SAVE

mov si,screen
mov di,names+768
pce PCE_HOOK_SET_MSG
check_status SCREEN

; PCEMNT selects a floppy before requesting insertion.
mov si,disk_id
mov di,zero
pce PCE_HOOK_SET_MSG
check_status STORAGE
mov si,disk_id
mov di,fixed
pce PCE_HOOK_SET_MSG
check_status 0
mov si,insert
mov di,names+512
pce PCE_HOOK_SET_MSG
check_status INSERT

; Read sector one through the BIOS service to identify the mounted floppy.
xor ax,ax
mov es,ax
mov bx,0600h
mov cx,1
xor dx,dx
mov ax,0201h
db 66h,66h,0cdh,13h            ; PCEH_INT 13h
jc fail
cmp byte [es:bx],'A' + INSERT
jne fail

%if INSERT
; Exercise the actual write protection on the new disk. The host checks
; the second sector after ejection, independent of the BIOS status.
mov byte [es:bx],'W'
mov cx,2
xor dx,dx
mov ax,0301h
db 66h,66h,0cdh,13h            ; PCEH_INT 13h
%if WRITABLE
    jc fail
%else
    jnc fail
    cmp ah,03h                  ; write protected
    jne fail
%endif
%endif

mov si,eject
push cs
pop es
mov di,zero
pce PCE_HOOK_SET_MSG
check_status STORAGE

; Check controls last so failures cannot suppress the disk write test.
mov si,boot
mov di,zero
pce PCE_HOOK_SET_MSG
check_status CONTROL
pce PCE_HOOK_GET_BOOT
jc fail
%if CONTROL
    cmp al,0
%else
    cmp al,128
%endif
jne fail

; Direct legacy setters also have to respect the host's policy.
mov al,1
db 66h,66h,01h,00h             ; PCEH_SET_BOOT
check_status CONTROL
pce PCE_HOOK_GET_BOOT
jc fail
%if CONTROL
    cmp al,1
%else
    cmp al,128
%endif
jne fail

mov dx,003fh
mov ax,0ffffh
db 66h,66h,01h,06h             ; PCEH_SET_AMSK
check_status CONTROL
db 66h,66h,02h,06h             ; PCEH_GET_AMSK
cmp dx,003fh
%if CONTROL
    jne fail
%else
    je fail
%endif

mov bx,bp
jmp done
fail:
mov bx,1
done:
pce PCE_HOOK_ABORT
hlt

save       db 'emu.config.save',0
short_save db 'save',0
screen     db 'term.screenshot',0
disk_id    db 'disk.id',0
fixed      db '128',0
insert     db 'disk.insert',0
eject      db 'disk.eject',0
boot       db 'emu.disk.boot',0
zero       db '0',0
names:
