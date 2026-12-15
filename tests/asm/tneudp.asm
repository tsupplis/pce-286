; 8088 test ROM. Send the first 301 bytes of a known frame, then verify
; the entire 1514-byte broadcast returned by the host, via ISA ports only.
; SPDX-License-Identifier: GPL-2.0-or-later
cpu 8086
bits 16
org 0

%macro wr 2
	mov dx, 300h + %1
	mov al, %2
	out dx, al
%endmacro

start:
	cli
	cld
	mov ax, cs
	mov ds, ax
	wr 0, 21h
	wr 14, 48h              ; byte transfers
	wr 1, 46h
	wr 2, 80h
	wr 3, 46h
	wr 0, 61h
	wr 7, 47h               ; receive page
	wr 0, 22h
	wr 12, 6                ; accept broadcasts and runts for transport test
	wr 8, 0
	wr 9, 40h
	wr 10, 301 & 255
	wr 11, 301 >> 8
	wr 0, 12h
	mov dx, 310h
	mov si, frame
	mov cx, 301
.write:
	lodsb
	out dx, al
	loop .write
	wr 4, 40h
	wr 5, 301 & 255
	wr 6, 301 >> 8
	wr 0, 26h
	mov dx, 307h
.wait:
	in al, dx
	test al, 1
	jz .wait                 ; host enforces timeout

	wr 8, 2                  ; skip receive status and next page
	wr 9, 47h
	wr 10, 1516 & 255
	wr 11, 1516 >> 8
	wr 0, 0ah
	mov dx, 310h
	mov bx, 2
	in al, dx
	cmp al, 1518 & 255       ; includes four FCS bytes
	jne .exit
	in al, dx
	cmp al, 1518 >> 8
	jne .exit
	inc bx
	mov si, frame
	mov cx, 1514
.read:
	in al, dx
	cmp al, [si]
	jne .exit
	inc si
	loop .read
	xor bx, bx
.exit:
	mov ax, 0101h            ; PCE abort with result in BX
	db 0d5h, 0
	hlt

frame:
	times 6 db 0ffh
	db 2, 50h, 43h, 45h, 0, 1, 88h, 0b5h
%rep 1500
	db ($-frame) & 255
%endrep

	times 0fff0h-($-$$) db 0ffh
	jmp 0f000h:start
	times 10000h-($-$$) db 0ffh
